#include <Engine/ResourceTypes/SceneFormats/RSDKSceneReader.h>

#include <Engine/Diagnostics/Clock.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Diagnostics/Memory.h>
#include <Engine/Error.h>
#include <Engine/Hashing/CRC32.h>
#include <Engine/Hashing/CombinedHash.h>
#include <Engine/IO/Compression/ZLibStream.h>
#include <Engine/IO/MemoryStream.h>
#include <Engine/IO/ResourceStream.h>
#include <Engine/Includes/HashMap.h>
#include <Engine/ResourceTypes/ImageFormats/GIF.h>
#include <Engine/ResourceTypes/ModLoader.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#include <Engine/Scene.h>
#include <Engine/Scene/SceneLayer.h>
#include <Engine/Scene/TileLayer.h>
#include <Engine/Types/Entity.h>

#define TILE_FLIPX_MASK 0x80000000U
#define TILE_FLIPY_MASK 0x40000000U
#define TILE_COLLA_MASK 0x30000000U
#define TILE_COLLB_MASK 0x0C000000U
#define TILE_COLLC_MASK 0x03000000U
#define TILE_IDENT_MASK 0x00FFFFFFU

Uint32 RSDKSceneReader::Magic = 0x474643;
bool RSDKSceneReader::Initialized = false;

static char* ObjectNames = NULL;
static char* PropertyNames = NULL;
static std::vector<char*> NameBuffers;
static HashMap<const char*>* ObjectHashes = NULL;
static HashMap<const char*>* PropertyHashes = NULL;

static Uint32 HACK_PlayerNameHash = 0;
static Uint32 FilterHash = 0;

void RSDKSceneReader::StageConfig_GetColors(const char* filename) {
	MemoryStream* memoryReader;
	ResourceStream* stageConfigReader;
	if ((stageConfigReader = ResourceStream::New(filename))) {
		if ((memoryReader = MemoryStream::New(stageConfigReader))) {
			do {
				Uint32 magic = memoryReader->ReadUInt32();
				if (magic != RSDKSceneReader::Magic) {
					break;
				}

				memoryReader->ReadByte(); // useGameObjects

				int objectNameCount = memoryReader->ReadByte();
				for (int i = 0; i < objectNameCount; i++) {
					Memory::Free(memoryReader->ReadHeaderedString());
				}

				int paletteCount = 8;

				Uint8 Color[3];
				for (int i = 0; i < paletteCount; i++) {
					// Palette Set
					int bitmap = memoryReader->ReadUInt16();
					for (int col = 0; col < 16; col++) {
						if ((bitmap & (1 << col)) != 0) {
							for (int d = 0; d < 16; d++) {
								memoryReader->ReadBytes(Color, 3);
								Graphics::PaletteColors[i][(col << 4) | d] = 0xFF000000U | Color[0] | Color[1] << 8 | Color[2] << 16;
							}
							Graphics::ConvertFromARGBtoNative(
								&Graphics::PaletteColors[i][(
									col << 4)],
								16);
							Graphics::PaletteUpdated = true;
						}
					}
				}

				int wavConfigCount = memoryReader->ReadByte();
				for (int i = 0; i < wavConfigCount; i++) {
					Memory::Free(memoryReader->ReadHeaderedString());
					memoryReader->ReadByte();
				}
			} while (false);

			memoryReader->Close();
		}
		stageConfigReader->Close();
	}
}
void RSDKSceneReader::GameConfig_GetColors(const char* filename) {
	MemoryStream* memoryReader;
	ResourceStream* gameConfigReader;
	if ((gameConfigReader = ResourceStream::New(filename))) {
		if ((memoryReader = MemoryStream::New(gameConfigReader))) {
			do {
				Uint32 magic = memoryReader->ReadUInt32();
				if (magic != 0x474643) {
					break;
				}

				Memory::Free(memoryReader->ReadHeaderedString());
				Memory::Free(memoryReader->ReadHeaderedString());
				Memory::Free(memoryReader->ReadHeaderedString());

				memoryReader->ReadByte(); // useGameObjects
				memoryReader->ReadUInt16();

				// Common config
				int objectNameCount = memoryReader->ReadByte();
				for (int i = 0; i < objectNameCount; i++) {
					Memory::Free(memoryReader->ReadHeaderedString());
				}

				int paletteCount = 8;

				Uint8 Color[3];
				for (int i = 0; i < paletteCount; i++) {
					// Palette Set
					int bitmap = memoryReader->ReadUInt16();
					for (int col = 0; col < 16; col++) {
						if ((bitmap & (1 << col)) != 0) {
							for (int d = 0; d < 16; d++) {
								memoryReader->ReadBytes(Color, 3);
								Graphics::PaletteColors[i][(col << 4) | d] = 0xFF000000U | Color[0] | Color[1] << 8 | Color[2] << 16;
							}
							Graphics::ConvertFromARGBtoNative(
								&Graphics::PaletteColors[i][(
									col << 4)],
								16);
							Graphics::PaletteUpdated = true;
						}
					}
				}

				int wavConfigCount = memoryReader->ReadByte();
				for (int i = 0; i < wavConfigCount; i++) {
					Memory::Free(memoryReader->ReadHeaderedString());
					memoryReader->ReadByte();
				}
			} while (false);

			memoryReader->Close();
		}
		gameConfigReader->Close();
	}
}
// Reads a name list into a null-terminated buffer, from the game's own resources (mod is null) or from one mod
static char* ReadNameList(ModInfo* mod, const char* filename) {
	Uint8* data = NULL;
	size_t size = 0;
	if (mod) {
#ifdef ENABLE_MODS
		if (!ModLoader::LoadModFile(mod, filename, &data, &size)) {
			return NULL;
		}
#else
		return NULL;
#endif
	}
	else {
#ifdef ENABLE_MODS
		if (!ModLoader::LoadGameFile(filename, &data, &size)) {
			return NULL;
		}
#else
		if (!ResourceManager::LoadResource(filename, &data, &size)) {
			return NULL;
		}
#endif
	}

	if (size == 0) {
		Memory::Free(data);
		return NULL;
	}

	char* names = (char*)malloc(size + 1);
	memcpy(names, data, size);
	names[size] = 0;
	Memory::Free(data);

	NameBuffers.push_back(names);
	return names;
}
static void AddObjectNames(char* names) {
	char* nameHead = names;
	char* nameStart = names;
	while (*nameHead) {
		if (*nameHead == '\r') {
			*nameHead = 0;
			nameHead++;
		}
		if (*nameHead == '\n') {
			*nameHead = 0;

			if (strcmp(nameStart, "Blank Object") == 0) {
				ObjectHashes->Put(nameStart, "Blank_Object");
			}
			else if (strcmp(nameStart, "Music") == 0) {
				ObjectHashes->Put(nameStart, "MusicObject");
			}
			else {
				ObjectHashes->Put(nameStart, nameStart);
			}

			nameHead++;
			nameStart = nameHead;
			continue;
		}
		nameHead++;
	}
	ObjectHashes->Put(nameStart, nameStart);
}
static void AddPropertyNames(char* names) {
	char* nameHead = names;
	char* nameStart = names;
	while (*nameHead) {
		if (*nameHead == '\r') {
			*nameHead = 0;
			nameHead++;
		}
		if (*nameHead == '\n') {
			*nameHead = 0;
			PropertyHashes->Put(nameStart, nameStart);
			nameHead++;
			nameStart = nameHead;
			continue;
		}
		nameHead++;
	}
	PropertyHashes->Put(nameStart, nameStart);
}
// The game's ObjectList.txt, plus the ObjectList.txt of every active mod, so mods can add their own objects
void RSDKSceneReader::LoadObjectList() {
	ObjectHashes = new HashMap<const char*>(CombinedHash::EncryptData, 1024);

	ObjectNames = ReadNameList(NULL, "ObjectList.txt");
	if (ObjectNames) {
		AddObjectNames(ObjectNames);
	}

#ifdef ENABLE_MODS
	for (size_t m = 0; m < ModLoader::Mods.size(); m++) {
		if (!ModLoader::Mods[m].Active) {
			continue;
		}

		char* modNames = ReadNameList(&ModLoader::Mods[m], "ObjectList.txt");
		if (modNames) {
			AddObjectNames(modNames);
			if (!ObjectNames) {
				ObjectNames = modNames;
			}
		}
	}
#endif

	HACK_PlayerNameHash = ObjectHashes->HashFunction("Player", 6);
}
// The game's PropertyList.txt, plus the PropertyList.txt of every active mod, so mods can add their own properties
void RSDKSceneReader::LoadPropertyList() {
	PropertyHashes = new HashMap<const char*>(CombinedHash::EncryptData, 512);

	PropertyNames = ReadNameList(NULL, "PropertyList.txt");
	if (PropertyNames) {
		AddPropertyNames(PropertyNames);
	}

#ifdef ENABLE_MODS
	for (size_t m = 0; m < ModLoader::Mods.size(); m++) {
		if (!ModLoader::Mods[m].Active) {
			continue;
		}

		char* modNames = ReadNameList(&ModLoader::Mods[m], "PropertyList.txt");
		if (modNames) {
			AddPropertyNames(modNames);
			if (!PropertyNames) {
				PropertyNames = modNames;
			}
		}
	}
#endif

	FilterHash = PropertyHashes->HashFunction("filter", 6);
}
// Frees the name lists, so they're read again (with the active mods' names) the next time an RSDK scene loads
void RSDKSceneReader::UnloadNameLists() {
	for (size_t i = 0; i < NameBuffers.size(); i++) {
		free(NameBuffers[i]);
	}
	NameBuffers.clear();

	delete ObjectHashes;
	delete PropertyHashes;
	ObjectHashes = NULL;
	PropertyHashes = NULL;
	ObjectNames = NULL;
	PropertyNames = NULL;
	RSDKSceneReader::Initialized = false;
}
bool RSDKSceneReader::Read(const char* filename, const char* parentFolder) {
	Stream* r = ResourceStream::New(filename);
	if (!r) {
		Log::Print(Log::LOG_ERROR, "Couldn't open file '%s'!", filename);
		return false;
	}

	return RSDKSceneReader::Read(r, parentFolder);
}
TileLayer* RSDKSceneReader::ReadLayer(Stream* r) {
	r->ReadByte(); // Ignored Byte

	char* Name = r->ReadHeaderedString();
	Uint8 layerDrawBehavior = r->ReadByte();
	int DrawGroup = r->ReadByte();
	int Width = (int)r->ReadUInt16();
	int Height = (int)r->ReadUInt16();
	Uint16 relativeY = r->ReadInt16();
	Uint16 constantY = r->ReadInt16();

	TileLayer* layer = new TileLayer(Width, Height);
	if (layerDrawBehavior == 3) {
		layer->DrawBehavior = DrawBehavior_HorizontalParallax;
	}
	else {
		layer->DrawBehavior = layerDrawBehavior;
	}

	layer->Name = Name;

	layer->RelativeY = (float)relativeY / 0x100;
	layer->ConstantY = (float)constantY / 0x100;

	if (layer->Name[0] == 'F' && layer->Name[1] == 'G') {
		layer->Flags |= SceneLayer::FLAGS_COLLIDEABLE;
	}

	if (strcmp(layer->Name, "Move") != 0) {
		layer->Flags |= SceneLayer::FLAGS_REPEAT_X | SceneLayer::FLAGS_REPEAT_Y;
	}

	layer->UsePaletteIndexLines = true;

	layer->DrawGroup = DrawGroup & 0xF;
	if (DrawGroup & 0x10) {
		layer->Visible = false;
	}

	layer->UsingScrollIndexes = true;
	layer->ScrollIndexes = (Uint8*)Memory::Malloc(layer->ScrollIndexCount * 16);
	layer->ScrollInfoCount = (int)r->ReadUInt16();
	layer->ScrollInfos =
		(ScrollingInfo*)Memory::Malloc(layer->ScrollInfoCount * sizeof(ScrollingInfo));
	for (int g = 0; g < layer->ScrollInfoCount; g++) {
		Sint16 relativeParallax = r->ReadInt16();
		Sint16 constantParallax = r->ReadInt16();

		layer->ScrollInfos[g].RelativeParallax = (float)relativeParallax / 0x100;
		layer->ScrollInfos[g].ConstantParallax = (float)constantParallax / 0x100;

		layer->ScrollInfos[g].CanDeform = (bool)r->ReadByte();
		r->ReadByte();

		layer->ScrollInfos[g].Offset = 0.0f;
	}

	Uint16* tileBoys = (Uint16*)malloc(sizeof(Uint16) * Width * Height);

	Uint32 scrollIndexRead = r->ReadCompressed(layer->ScrollIndexes, layer->ScrollIndexCount * 16);
	if (scrollIndexRead > layer->ScrollIndexCount * 16) {
		Log::Print(Log::LOG_ERROR,
			"Read more parallax indexes (%u) than buffer (%d) allows!",
			scrollIndexRead,
			layer->ScrollIndexCount * 16);
	}
	Uint32 tileBoysRead = r->ReadCompressed(tileBoys, sizeof(Uint16) * Width * Height);
	if (tileBoysRead > sizeof(Uint16) * Width * Height) {
		Log::Print(Log::LOG_ERROR,
			"Read more tile data (%u) than buffer (%d) allows!",
			tileBoysRead,
			sizeof(Uint16) * Width * Height);
	}

	// Convert to Hatch tiles
	int t = 0;
	Uint32* tileRow = &layer->Tiles[0];
	for (int y = 0; y < layer->Height; y++) {
		for (int x = 0; x < layer->Width; x++) {
			tileRow[x] = (tileBoys[t] == 0xFFFF) ? Scene::EmptyTile : (tileBoys[t] & 0x3FF);
			tileRow[x] |= (tileBoys[t] & 0x400) << 21; // Flip X
			tileRow[x] |= (tileBoys[t] & 0x800) << 19; // Flip Y
			tileRow[x] |= (tileBoys[t] & 0xC000) << 12; // Collision B
			tileRow[x] |= (tileBoys[t] & 0x3000) << 16; // Collision A
			t++;
		}
		tileRow += layer->WidthData;
	}
	memcpy(layer->TilesBackup, layer->Tiles, layer->DataSize);

	free(tileBoys);

	return layer;
}
bool RSDKSceneReader::ReadObjectDefinition(Stream* r, Entity** objSlots, const int maxObjSlots) {
	Uint8 hashTemp[16];
	r->ReadBytes(hashTemp, 16);

	Uint32 objectNameHash = CRC32::EncryptData(hashTemp, 16);
	Uint32 objectNameHash2 = objectNameHash;

	const char* objectName = NULL;
	if (ObjectHashes->Exists(objectNameHash)) {
		objectName = ObjectHashes->Get(objectNameHash);
		objectNameHash2 = ObjectHashes->HashFunction(objectName, strlen(objectName));
	}
	else {
		Log::Print(Log::LOG_VERBOSE,
			"Could not find object name with hash: 0x%08X",
			objectNameHash);
	}

	ObjectList* objectList = nullptr;
	if (objectName) {
		objectList = Scene::GetStaticObjectList(objectName);
	}
	if (!objectList) {
		if (objectName != NULL) {
			Log::Print(Log::LOG_WARN, "Class \"%s\" does not exist!", objectName);
		}
		else {
			Log::Print(Log::LOG_WARN,
				"Class for hash 0x%08X does not exist!",
				objectNameHash);
		}
	}

	// Read arguments
	int argumentCount = r->ReadByte();
	int argumentTypes[0x100];
	Uint32 argumentHashes[0x100];

	argumentTypes[0] = 8;
	argumentHashes[0] = 0x00000000U;
	for (int a = 1; a < argumentCount; a++) {
		r->ReadBytes(hashTemp, 16);
		argumentTypes[a] = r->ReadByte();
		argumentHashes[a] = CRC32::EncryptData(hashTemp, 16);
	}

#if 0
    if (objectList) {
        Log::Print(Log::LOG_VERBOSE, "Object Hash: 0x%08XU (0x%08XU) Count: %d Argument Count: %d (%s)", objectNameHash, 3, entityCount, argumentCount, objectName);

        for (int a = 1; a < argumentCount; a++) {
            if (PropertyHashes->Exists(argumentHashes[a]) && argumentHashes[a] != 0x7CEA5BB0U) {
                const char* argType;
                switch (argumentTypes[a]) {
                    case 0: argType = "uint8"; break;
                    case 1: argType = "uint16"; break;
                    case 2: argType = "uint32"; break;
                    case 3: argType = "int8"; break;
                    case 4: argType = "int16"; break;
                    case 5: argType = "int32"; break;
                    case 6: argType = "int32"; break;
                    case 7: argType = "bool"; break;
                    case 8: argType = "string"; break;
                    case 9: argType = "vector2"; break;
                    case 11: argType = "color"; break;
                    default: argType = "undefined"; break;
                }
                Log::Print(Log::LOG_VERBOSE, "Property: %s    Type: %s", PropertyHashes->Get(argumentHashes[a]), argType);
            }
        }
    }
#endif

	int entityCount = r->ReadUInt16();
	for (int n = 0; n < entityCount; n++) {
		bool doAdd = objectList != nullptr;
		int slotID = r->ReadUInt16();
		if (doAdd && slotID >= maxObjSlots && objectNameHash2 != HACK_PlayerNameHash) {
			Log::Print(Log::LOG_ERROR,
				"Too many objects in scene! (ID: %d, Max: %d)",
				slotID,
				maxObjSlots);
			doAdd = false;
		}

		// Read positions
		Sint32 posX = r->ReadInt32();
		Sint32 posY = r->ReadInt32();

		// Read all properties
		// No need to allocate the HashMap if the entity won't be added.
		// We still have to keep reading the stream though.
		HashMap<Property>* properties = nullptr;

		if (doAdd) {
			properties = new HashMap<Property>();

			for (int a = 1; a < argumentCount; a++) {
				Property val = Property::MakeNull();
				switch (argumentTypes[a]) {
				case 0x0:
					val = Property::MakeInteger(r->ReadByte());
					break;
				case 0x1:
					val = Property::MakeInteger(r->ReadUInt16());
					break;
				case 0x2:
					val = Property::MakeInteger((int)r->ReadUInt32());
					break;
				case 0x3:
					val = Property::MakeInteger((Sint8)r->ReadByte());
					break;
				case 0x4:
					val = Property::MakeInteger(r->ReadInt16());
					break;
				case 0x5:
					val = Property::MakeInteger(r->ReadInt32());
					break;
				// Var
				case 0x6:
					val = Property::MakeInteger(r->ReadInt32());
					break;
				// Bool
				case 0x7:
					val = Property::MakeBool((bool)r->ReadUInt32());
					break;
				// String
				case 0x8: {
					Uint16 strLength = r->ReadUInt16();
					char* strVar = (char*)malloc(strLength);
					if (!strVar) {
						Error::Fatal(
							"Out of memory in HatchSceneReader::ReadEntities!");
					}

					for (size_t i = 0; i < strLength; i++) {
						strVar[i] = r->ReadInt16();
					}

					val = Property::MakeString(strVar, strLength);
					free(strVar);
					break;
				}
				// Position
				case 0x9: {
					float fx = r->ReadInt32() / 65536.f;
					float fy = r->ReadInt32() / 65536.f;

					PropertyArray array;
					PropertyArray::Init(&array);
					AddPropertyToArray(&array, Property::MakeDecimal(fx));
					AddPropertyToArray(&array, Property::MakeDecimal(fy));

					val = Property::MakeArray(array);
					break;
				}
				// Float
				case 0xA:
					val = Property::MakeDecimal(r->ReadFloat());
					break;
				// Color
				case 0xB:
					val = Property::MakeInteger((int)r->ReadUInt32());
					break;
				}

				if (PropertyHashes->Exists(argumentHashes[a])) {
					properties->Put(
						PropertyHashes->Get(argumentHashes[a]), val);
				}
			}
		}
		else {
			int len;
			for (int a = 1; a < argumentCount; a++) {
				switch (argumentTypes[a]) {
				case 0x0:
					r->Skip(1);
					break;
				case 0x1:
					r->Skip(2);
					break;
				case 0x2:
					r->Skip(4);
					break;
				case 0x3:
					r->Skip(1);
					break;
				case 0x4:
					r->Skip(2);
					break;
				case 0x5:
					r->Skip(4);
					break;
				// Var
				case 0x6:
					r->Skip(4);
					break;
				// Bool
				case 0x7:
					r->Skip(4);
					break;
				// String
				case 0x8:
					len = r->ReadUInt16();
					r->Skip(len << 1);
					break;
				// Position
				case 0x9:
					r->Skip(8);
					break;
				// Float
				case 0xA:
					r->Skip(4);
					break;
				// Color
				case 0xB:
					r->Skip(4);
					break;
				}
			}

			// Can't add this entity
			continue;
		}

		// Determine whether to spawn the entity
		int filter = 0xFF;
		if (PropertyHashes->Exists(FilterHash)) {
			Property prop = properties->Get("filter");
			if (prop.Type == PROPERTY_INTEGER) {
				filter = prop.as.Integer;
			}
		}

		if (!filter) {
			filter = 0xFF;
		}

		// Can't spawn in this scene
		if (!(filter & Scene::Filter)) {
			properties->ForAll([](Uint32, Property property) -> void {
				Property::Delete(property);
			});
			delete properties;
			continue;
		}

		// Spawn the entity
		Entity* obj = Scene::TrySpawnObject(objectList, posX / 65536.f, posY / 65536.f);
		if (obj != nullptr) {
			obj->SlotID = slotID + Scene::ReservedSlotIDs;
			obj->Filter = filter;
			obj->Properties = properties;

			// HACK: This is so Player ends up in the current SlotID, since this currently cannot be changed during runtime.
			if (objectNameHash2 == HACK_PlayerNameHash) {
				Scene::AddStatic(obj->List, obj);
			}
			else {
				objSlots[slotID] = obj;
			}
		}
		else {
			properties->ForAll([](Uint32, Property property) -> void {
				Property::Delete(property);
			});
			delete properties;
		}
	}

	return true;
}
static void MoveObjectListsToEnd(MemoryStream* memoryReader) {
	int objectNameCount = memoryReader->ReadByte();
	for (int i = 0; i < objectNameCount; i++) {
		char* objectName = memoryReader->ReadHeaderedString();
		ObjectList* objectList = Scene::GetStaticObjectList(objectName);
		if (objectList) {
			Uint32 objectNameHash = Scene::ObjectLists->HashFunction(objectName, strlen(objectName));
			Scene::ObjectLists->Remove(objectNameHash);
			Scene::ObjectLists->Put(objectNameHash, objectList);
		}
		Memory::Free(objectName);
	}
}
static void SortObjectLists(const char* parentFolder) {
	char stageConfigFilename[MAX_RESOURCE_PATH_LENGTH];
	snprintf(stageConfigFilename, sizeof stageConfigFilename, "%sStageConfig.bin", parentFolder);

	ResourceStream* stageConfigReader = ResourceStream::New(stageConfigFilename);
	if (!stageConfigReader) {
		return;
	}

	MemoryStream* stageReader = MemoryStream::New(stageConfigReader);
	if (stageReader && stageReader->ReadUInt32() == RSDKSceneReader::Magic) {
		bool useGameObjects = stageReader->ReadByte();
		if (useGameObjects) {
			ResourceStream* gameConfigReader = ResourceStream::New("Game/GameConfig.bin");
			if (gameConfigReader) {
				MemoryStream* gameReader = MemoryStream::New(gameConfigReader);
				if (gameReader && gameReader->ReadUInt32() == RSDKSceneReader::Magic) {
					Memory::Free(gameReader->ReadHeaderedString());
					Memory::Free(gameReader->ReadHeaderedString());
					Memory::Free(gameReader->ReadHeaderedString());
					gameReader->ReadByte();
					gameReader->ReadUInt16();
					MoveObjectListsToEnd(gameReader);
				}
				if (gameReader) {
					gameReader->Close();
				}
				gameConfigReader->Close();
			}
		}

		MoveObjectListsToEnd(stageReader);
	}
	if (stageReader) {
		stageReader->Close();
	}
	stageConfigReader->Close();
}
bool RSDKSceneReader::Read(Stream* r, const char* parentFolder) {
	// Load PropertyList and ObjectList and others
	// (use regular malloc and calloc as this is technically a hack
	// outside the scope of the engine)
	if (!RSDKSceneReader::Initialized) {
		RSDKSceneReader::LoadObjectList();
		RSDKSceneReader::LoadPropertyList();
		RSDKSceneReader::Initialized = true;
	}

	if (r->ReadUInt32BE() != 0x53434E00) {
		Log::Print(Log::LOG_ERROR, "Not an RSDKv5 scene!");
		r->Close();
		return false;
	}

	if (!ObjectNames) {
		Log::Print(Log::LOG_ERROR, "ObjectList.txt missing or empty!");
		r->Close();
		return false;
	}

	Scene::SceneType = SCENETYPE_RSDK;

	Scene::TileCount = 0x400;
	Scene::EmptyTile = 0xFFFF;

	Scene::FreePriorityLists();
	Scene::PriorityPerLayer = 16;
	Scene::InitPriorityLists();

	r->Skip(16); // 16 bytes
	r->Skip(r->ReadByte()); // RSDKString

	r->ReadByte();

	double ticks = Clock::GetTicks();

	// Read layers
	Uint32 layerCount = r->ReadByte();
	for (Uint32 i = 0; i < layerCount; i++) {
		TileLayer* layer = RSDKSceneReader::ReadLayer(r);

		Log::Print(Log::LOG_VERBOSE,
			"Layer %d (%s): Width (%d) Height (%d) DrawGroup (%d)",
			i,
			layer->Name,
			layer->Width,
			layer->Height,
			layer->DrawGroup);

		Scene::AddLayer(layer);
	}

	ticks = Clock::GetTicks() - ticks;
	Log::Print(Log::LOG_VERBOSE, "Scene Layer load took %.3f milliseconds.", ticks);

	// Read objects
	ticks = Clock::GetTicks();

	int objectDefinitionCount = r->ReadByte();
	Log::Print(Log::LOG_VERBOSE, "Object Definition Count: %d", objectDefinitionCount);

	Scene::AddManagers();

	int maxObjSlots = 0x940;
	Entity** objSlots = (Entity**)calloc(maxObjSlots, sizeof(Entity*));
	if (!objSlots) {
		Log::Print(Log::LOG_ERROR, "Could not allocate memory for object slots!");
		r->Close();
		return false;
	}

	// Read each object definition
	for (int i = 0; i < objectDefinitionCount; i++) {
		if (!ReadObjectDefinition(r, objSlots, maxObjSlots)) {
			free(objSlots);
			return false;
		}
	}

	// Add all objects to the static object list
	for (int i = 0; i < maxObjSlots; i++) {
		if (objSlots[i]) {
			Scene::AddStatic(objSlots[i]->List, objSlots[i]);
		}
	}

	free(objSlots);

	SortObjectLists(parentFolder);

	ticks = Clock::GetTicks() - ticks;
	Log::Print(Log::LOG_VERBOSE, "Scene Object load took %.3f milliseconds.", ticks);

	r->Close();

	// Load Tileset and copy palette
	LoadTileset(parentFolder);

	const char* gameConfigFilename = "Game/GameConfig.bin";
	// Load GameConfig palettes
	if (ResourceManager::ResourceExists(gameConfigFilename)) {
		GameConfig_GetColors(gameConfigFilename);
	}
	else {
		Log::Print(Log::LOG_WARN, "No GameConfig at '%s'!", gameConfigFilename);
	}

	// Load StageConfig palettes
	char stageConfigFilename[MAX_RESOURCE_PATH_LENGTH];
	snprintf(
		stageConfigFilename, sizeof stageConfigFilename, "%sStageConfig.bin", parentFolder);
	if (ResourceManager::ResourceExists(stageConfigFilename)) {
		StageConfig_GetColors(stageConfigFilename);
	}
	else {
		Log::Print(Log::LOG_WARN, "No StageConfig at '%s'!", stageConfigFilename);
	}

	return true;
}
bool RSDKSceneReader::LoadTileset(const char* parentFolder) {
	Graphics::UsePalettes = true;

	char filename16x16Tiles[MAX_RESOURCE_PATH_LENGTH];
	snprintf(filename16x16Tiles, sizeof(filename16x16Tiles), "%s16x16Tiles.gif", parentFolder);

	Stream* resourceStream = ResourceStream::New(filename16x16Tiles);
	if (resourceStream != nullptr) {
		GIF* gif;
		bool loadPalette = Graphics::UsePalettes;

		Graphics::UsePalettes = false;
		gif = GIF::Load(resourceStream);
		Graphics::UsePalettes = loadPalette;

		if (gif) {
			if (gif->Colors) {
				for (int p = 0; p < 256; p++) {
					Graphics::PaletteColors[0][p] = gif->Colors[p];
				}
				Graphics::PaletteUpdated = true;
			}
			delete gif;
		}

		resourceStream->Close();
	}

	ISprite* tileSprite = new ISprite();
	Texture* spriteSheet = tileSprite->AddSpriteSheet(filename16x16Tiles);
	if (!spriteSheet) {
		delete tileSprite;
		return false;
	}

	int cols = spriteSheet->Width / Scene::TileWidth;
	int rows = spriteSheet->Height / Scene::TileHeight;

	tileSprite->ReserveAnimationCount(1);
	tileSprite->AddAnimation("TileSprite", 0, 0, cols * rows);
	for (int i = 0; i < cols * rows; i++) {
		tileSprite->AddFrame(0,
			(i % cols) * Scene::TileWidth,
			(i / cols) * Scene::TileHeight,
			Scene::TileWidth,
			Scene::TileHeight,
			-Scene::TileWidth / 2,
			-Scene::TileHeight / 2);
	}

	TileSpriteInfo info;
	Scene::TileSpriteInfos.clear();
	for (int i = 0; i < cols * rows; i++) {
		info.Sprite = tileSprite;
		info.AnimationIndex = 0;
		info.FrameIndex = i;
		info.TilesetID = Scene::Tilesets.size();
		Scene::TileSpriteInfos.push_back(info);
	}

	tileSprite->RefreshGraphicsID();

	Tileset sceneTileset(tileSprite,
		Scene::TileWidth,
		Scene::TileHeight,
		0,
		0,
		Scene::TileSpriteInfos.size(),
		filename16x16Tiles);
	Scene::Tilesets.push_back(sceneTileset);

	return true;
}
