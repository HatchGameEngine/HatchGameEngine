#include <Engine/ResourceTypes/SceneFormats/TiledMapReader.h>

#include <Engine/Diagnostics/Log.h>
#include <Engine/Diagnostics/Memory.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#include <Engine/Scene.h>
#include <Engine/Scene/SceneLayer.h>
#include <Engine/Scene/TileLayer.h>
#include <Engine/TextFormats/XML/XMLParser.h>
#include <Engine/Types/Entity.h>
#include <Engine/Utilities/StringUtils.h>

#ifdef USE_ZLIB
#include <Engine/IO/Compression/ZLibStream.h>
#endif

#define TILE_FLIPX_MASK 0x80000000U
#define TILE_FLIPY_MASK 0x40000000U
#define TILE_COLLA_MASK 0x30000000U
#define TILE_COLLB_MASK 0x0C000000U
#define TILE_COLLC_MASK 0x03000000U
#define TILE_IDENT_MASK 0x00FFFFFFU

static const int decoding[] = {62,
	-1,
	-1,
	-1,
	63,
	52,
	53,
	54,
	55,
	56,
	57,
	58,
	59,
	60,
	61,
	-1,
	-1,
	-1,
	-2,
	-1,
	-1,
	-1,
	0,
	1,
	2,
	3,
	4,
	5,
	6,
	7,
	8,
	9,
	10,
	11,
	12,
	13,
	14,
	15,
	16,
	17,
	18,
	19,
	20,
	21,
	22,
	23,
	24,
	25,
	-1,
	-1,
	-1,
	-1,
	-1,
	-1,
	26,
	27,
	28,
	29,
	30,
	31,
	32,
	33,
	34,
	35,
	36,
	37,
	38,
	39,
	40,
	41,
	42,
	43,
	44,
	45,
	46,
	47,
	48,
	49,
	50,
	51};
int base64_decode_value(int8_t value_in) {
	value_in -= 43;
	if (value_in < 0 || value_in >= 80) {
		return -1;
	}
	return decoding[(int)value_in];
}
size_t base64_decode_block(const char* code_in, const int length_in, char* plaintext_out) {
	const char* codechar = code_in;
	int8_t* plainchar = (int8_t*)plaintext_out;
	int8_t fragment;

	int _step = 0;
	int8_t _plainchar = 0;

	*plainchar = _plainchar;

	switch (_step) {
		while (1) {
		case 0:
			do {
				if (codechar >= code_in + length_in) {
					_step = 0;
					_plainchar = *plainchar;
					return (int)(plainchar - (int8_t*)plaintext_out);
				}
				fragment = (char)base64_decode_value(*codechar++);
			} while (fragment < 0);
			*plainchar = (fragment & 0x03f) << 2;
			[[fallthrough]];
		case 1:
			do {
				if (codechar >= code_in + length_in) {
					_step = 1;
					_plainchar = *plainchar;
					return (int)(plainchar - (int8_t*)plaintext_out);
				}
				fragment = (char)base64_decode_value(*codechar++);
			} while (fragment < 0);
			*plainchar++ |= (fragment & 0x030) >> 4;
			*plainchar = (fragment & 0x00f) << 4;
			[[fallthrough]];
		case 2:
			do {
				if (codechar >= code_in + length_in) {
					_step = 2;
					_plainchar = *plainchar;
					return (int)(plainchar - (int8_t*)plaintext_out);
				}
				fragment = (char)base64_decode_value(*codechar++);
			} while (fragment < 0);
			*plainchar++ |= (fragment & 0x03c) >> 2;
			*plainchar = (fragment & 0x003) << 6;
			[[fallthrough]];
		case 3:
			do {
				if (codechar >= code_in + length_in) {
					_step = 3;
					_plainchar = *plainchar;
					return (int)(plainchar - (int8_t*)plaintext_out);
				}
				fragment = (char)base64_decode_value(*codechar++);
			} while (fragment < 0);
			*plainchar++ |= (fragment & 0x03f);
		}
	}
	/* control should not reach here */
	return (int)(plainchar - (int8_t*)plaintext_out);
}

Property TiledMapReader::ParseProperty(XMLNode* property) {
	Token property_type = property->attributes.Get("type");
	if (XMLParser::MatchToken(property_type, "list")) {
		PropertyArray array;
		PropertyArray::Init(&array);

		for (size_t pr = 0; pr < property->children.size(); pr++) {
			if (XMLParser::MatchToken(property->children[pr]->name, "item")) {
				AddPropertyToArray(&array, ParseProperty(property->children[pr]));
			}
		}

		return Property::MakeArray(array);
	}

	// If the property has no value (for example, a multiline
	// string), the value is assumed to be in the content
	if (!property->attributes.Exists("value")) {
		// FIXME: check if this is needed
		if (property->children.size() == 0) {
			return Property::MakeNull();
		}

		XMLNode* text = property->children[0];
		return Property::MakeString(text->name.Start, (int)text->name.Length);
	}

	Token property_value = property->attributes.Get("value");

	float fx, fy;
	Property val = Property::MakeNull();
	if (XMLParser::MatchToken(property_type, "int")) {
		val = Property::MakeInteger((int)XMLParser::TokenToNumber(property_value));
	}
	else if (XMLParser::MatchToken(property_type, "float")) {
		val = Property::MakeDecimal(XMLParser::TokenToNumber(property_value));
	}
	else if (XMLParser::MatchToken(property_type, "bool")) {
		if (XMLParser::MatchToken(property_value, "false")) {
			val = Property::MakeBool(false);
		}
		else {
			val = Property::MakeBool(true);
		}
	}
	else if (XMLParser::MatchToken(property_type, "color")) {
		/*
		property_value:
		In "#AARRGGBB" hex format, can also be "" empty
		*/
		int hexCol;
		if (property_value.Length == 0) {
			val = Property::MakeInteger(0);
		}
		else if (sscanf(property_value.Start, "#%X", &hexCol) == 1) {
			val = Property::MakeInteger(hexCol);
		}
		else {
			val = Property::MakeInteger(0);
		}
	}
	else if (XMLParser::MatchToken(property_type, "file")) {
		/*
		property_value:
		just a string
		*/
		val = Property::MakeString(property_value.Start, property_value.Length);
	}
	else if (XMLParser::MatchToken(property_type, "object")) {
		/*
		property_value:
		an integer
		*/
		val = Property::MakeInteger((int)XMLParser::TokenToNumber(property_value));
	}
	else if (sscanf(property_value.Start, "vec2 %f,%f", &fx, &fy) == 2) {
		PropertyArray array;
		PropertyArray::Init(&array);
		AddPropertyToArray(&array, Property::MakeDecimal(fx));
		AddPropertyToArray(&array, Property::MakeDecimal(fy));
		val = Property::MakeArray(array);
	}
	else { // implied as string
		val = Property::MakeString(property_value.Start, property_value.Length);
	}

	return val;
}

void TiledMapReader::ParsePropertyNode(XMLNode* node, PropertyMap* properties) {
	if (!node->attributes.Exists("name")) {
		return;
	}

	Token property_name = node->attributes.Get("name");

	properties->Put(property_name.ToString().c_str(), TiledMapReader::ParseProperty(node));
}

PropertyArray TiledMapReader::ParsePolyPoints(XMLNode* node) {
	PropertyArray array;
	PropertyArray::Init(&array);

	if (!node->attributes.Exists("points")) {
		return array;
	}

	Token points_token = node->attributes.Get("points");
	char* points_text = StringUtils::Create(points_token);

	char* token = strtok(points_text, " ");
	while (token != NULL) {
		float fx, fy;
		if (sscanf(token, "%f,%f", &fx, &fy) != 2) {
			break;
		}

		PropertyArray sub;
		PropertyArray::Init(&sub);
		AddPropertyToArray(&sub, Property::MakeDecimal(fx));
		AddPropertyToArray(&sub, Property::MakeDecimal(fy));
		AddPropertyToArray(&array, Property::MakeArray(sub));

		token = strtok(NULL, " ");
	}

	Memory::Free(points_text);

	return array;
}

bool TiledMapReader::GetRelativeResourcePath(Token source, const char* parentFolder, char *resourcePath, size_t length) {
	char path[MAX_RESOURCE_PATH_LENGTH];
	snprintf(path, sizeof(path), "%s%.*s", parentFolder, (int)source.Length, source.Start);

	StringUtils::NormalizePath(path, resourcePath, length);

	// If it starts with "../"
	if (StringUtils::StartsWith(resourcePath, "../")) {
		if (Application::DevMode) {
			Log::Print(Log::LOG_WARN, "Path \"%s\" is outside of Resources.", resourcePath);
		}
		return false;
	}

	// If it does not exist
	if (!ResourceManager::ResourceExists(resourcePath)) {
		Log::Print(Log::LOG_ERROR, "Resource \"%s\" does not exist!", resourcePath);
		return false;
	}

	return true;
}

Tileset* TiledMapReader::ParseTilesetImage(XMLNode* node, int firstgid, int tileCount, const char* parentFolder) {
	if (tileCount == 0) {
		return nullptr;
	}

	char resourcePath[MAX_RESOURCE_PATH_LENGTH];

	Token image_source = node->attributes.Get("source");
	if (!GetRelativeResourcePath(image_source, parentFolder, resourcePath, MAX_RESOURCE_PATH_LENGTH)) {
		return nullptr;
	}

	ISprite* tileSprite = new ISprite();
	Texture* spriteSheet = tileSprite->AddSpriteSheet(resourcePath);

	if (!spriteSheet) {
		delete tileSprite;
		return nullptr;
	}

	int cols = spriteSheet->Width / Scene::TileWidth;
	int rows = spriteSheet->Height / Scene::TileHeight;

	tileSprite->ReserveAnimationCount(1);
	tileSprite->AddAnimation("TileSprite", 0, 0, cols * rows);

	size_t curTileCount = Scene::TileSpriteInfos.size();
	int numEmptyTiles = std::max((int)(firstgid - curTileCount), 0);

	int realTileCount = cols * rows;
	if (realTileCount > tileCount) {
		tileCount = realTileCount;
	}

	// Add empty tiles
	TileSpriteInfo info;
	for (int i = 0; i < numEmptyTiles; i++) {
		info.Sprite = tileSprite;
		info.AnimationIndex = 0;
		info.FrameIndex = (int)tileSprite->Animations[0].Frames.size();
		info.TilesetID = Scene::Tilesets.size();
		Scene::TileSpriteInfos.push_back(info);

		tileSprite->AddFrame(0, 0, 0, 1, 1, 0, 0);
	}

	// Add tiles
	for (int i = 0; i < tileCount; i++) {
		info.Sprite = tileSprite;
		info.AnimationIndex = 0;
		info.FrameIndex = (int)tileSprite->Animations[0].Frames.size();
		info.TilesetID = Scene::Tilesets.size();
		Scene::TileSpriteInfos.push_back(info);

		tileSprite->AddFrame(0,
			(i % cols) * Scene::TileWidth,
			(i / cols) * Scene::TileHeight,
			Scene::TileWidth,
			Scene::TileHeight,
			-Scene::TileWidth / 2,
			-Scene::TileHeight / 2);
	}

	tileSprite->RefreshGraphicsID();

	Tileset sceneTileset(tileSprite,
		Scene::TileWidth,
		Scene::TileHeight,
		firstgid,
		curTileCount + numEmptyTiles,
		tileCount,
		resourcePath);
	Scene::Tilesets.push_back(sceneTileset);

	return &Scene::Tilesets.back();
}

void TiledMapReader::ParseTileAnimation(int tileID,
	int firstgid,
	Tileset* tilesetPtr,
	XMLNode* node) {
	vector<int> tileIDs;
	vector<int> frameDurations;

	for (size_t e = 0; e < node->children.size(); e++) {
		if (XMLParser::MatchToken(node->children[e]->name, "frame")) {
			XMLNode* child = node->children[e];
			int otherTileID =
				(int)XMLParser::TokenToNumber(child->attributes.Get("tileid")) +
				firstgid;
			float duration =
				ceil(XMLParser::TokenToNumber(child->attributes.Get("duration")) /
					(1000.0 / 60));
			if ((size_t)otherTileID < Scene::TileSpriteInfos.size()) {
				tileIDs.push_back(otherTileID);
				frameDurations.push_back((int)duration);
			}
		}
	}

	tilesetPtr->AddTileAnimSequence(
		tileID, &Scene::TileSpriteInfos[tileID], tileIDs, frameDurations);
}

void TiledMapReader::ParseTile(Tileset* tilesetPtr, XMLNode* node) {
	if (!tilesetPtr) {
		return;
	}

	int tileID = (int)XMLParser::TokenToNumber(node->attributes.Get("id"));
	if (tileID < 0 || (size_t)tileID >= tilesetPtr->TileCount) {
		return;
	}

	int firstgid = tilesetPtr->FirstGlobalTileID;
	int globalTileID = tileID + firstgid;
	if (globalTileID < 0 || (size_t)globalTileID >= Scene::TileSpriteInfos.size()) {
		return;
	}

	if (node->attributes.Exists("type")) {
		Token name = node->attributes.Get("type");
		SetTileProperty(tilesetPtr, tileID, "Class", Property::MakeString(name.Start, (int)name.Length));
	}

	if (node->attributes.Exists("probability")) {
		float val = XMLParser::TokenToNumber(node->attributes.Get("probability"));
		SetTileProperty(tilesetPtr, tileID, "Probability", Property::MakeDecimal(val));
	}

	for (size_t e = 0; e < node->children.size(); e++) {
		if (XMLParser::MatchToken(node->children[e]->name, "properties")) {
			XMLNode* properties = node->children[e];
			for (size_t pr = 0; pr < properties->children.size(); pr++) {
				if (!XMLParser::MatchToken(
					    properties->children[pr]->name, "property")) {
					continue;
				}

				if (tilesetPtr->PropertiesPerTile[tileID] == nullptr) {
					tilesetPtr->PropertiesPerTile[tileID] = new PropertyMap();
				}

				TiledMapReader::ParsePropertyNode(
					properties->children[pr], tilesetPtr->PropertiesPerTile[tileID]);
			}
		}
		else if (XMLParser::MatchToken(node->children[e]->name, "animation")) {
			ParseTileAnimation(globalTileID, firstgid, tilesetPtr, node->children[e]);
		}
	}
}

void TiledMapReader::SetTileProperty(Tileset* tileset, int tileID, const char* name, Property value) {
	if (tileset->PropertiesPerTile[tileID] == nullptr) {
		tileset->PropertiesPerTile[tileID] = new PropertyMap();
	}

	tileset->PropertiesPerTile[tileID]->Put(name, value);
}

void TiledMapReader::LoadTileset(XMLNode* tileset, const char* parentFolder) {
	int firstgid = (int)XMLParser::TokenToNumber(tileset->attributes.Get("firstgid"));

	XMLNode* tilesetXML = NULL;
	XMLNode* tilesetNode = NULL;

	char tilesetParentFolder[MAX_RESOURCE_PATH_LENGTH];

	// If this is an external tileset, read the XML from that file.
	if (tileset->attributes.Exists("source")) {
		char resourcePath[MAX_RESOURCE_PATH_LENGTH];

		Token source = tileset->attributes.Get("source");
		if (!GetRelativeResourcePath(source, parentFolder, resourcePath, MAX_RESOURCE_PATH_LENGTH)) {
			return;
		}

		// Use the external tileset's location as the parent path for ParseTilesetImage
		memcpy(tilesetParentFolder, resourcePath, MAX_RESOURCE_PATH_LENGTH);
		StringUtils::GetPathInPlace(tilesetParentFolder);

		tilesetXML = XMLParser::ParseFromResource(resourcePath);
		if (!tilesetXML) {
			return;
		}
		tilesetNode = tilesetXML->children[0];
	}
	else {
		tilesetNode = tileset;

		// Use the .tmx's location as the parent path for ParseTilesetImage
		StringUtils::Copy(tilesetParentFolder, parentFolder, sizeof(tilesetParentFolder));
	}

	Tileset* tilesetPtr = nullptr;

	int tileCount = (int)XMLParser::TokenToNumber(tilesetNode->attributes.Get("tilecount"));

	for (size_t e = 0; e < tilesetNode->children.size(); e++) {
		if (XMLParser::MatchToken(tilesetNode->children[e]->name, "image")) {
			tilesetPtr =
				ParseTilesetImage(tilesetNode->children[e], firstgid, tileCount, tilesetParentFolder);
		}
		else if (XMLParser::MatchToken(tilesetNode->children[e]->name, "tile")) {
			ParseTile(tilesetPtr, tilesetNode->children[e]);
		}
	}

	if (tilesetXML) {
		XMLParser::Free(tilesetXML);
	}
}

void TiledMapReader::ParseSharedLayerFields(TiledLayer* layer, XMLNode* node) {
	for (size_t e = 0; e < node->children.size(); e++) {
		if (XMLParser::MatchToken(node->children[e]->name, "properties")) {
			XMLNode* properties = node->children[e];
			for (size_t pr = 0; pr < properties->children.size(); pr++) {
				if (!XMLParser::MatchToken(
					    properties->children[pr]->name, "property")) {
					continue;
				}

				if (layer->Properties == NULL) {
					layer->Properties = new PropertyMap();
				}

				TiledMapReader::ParsePropertyNode(
					properties->children[pr], layer->Properties);
			}
		}
	}

	if (node->attributes.Exists("visible") &&
		XMLParser::MatchToken(node->attributes.Get("visible"), "0")) {
		layer->Visible = false;
	}
	if (node->attributes.Exists("opacity")) {
		layer->Opacity = XMLParser::TokenToNumber(node->attributes.Get("opacity"));
	}

	if (node->attributes.Exists("offsetx")) {
		layer->OffsetX = XMLParser::TokenToNumber(node->attributes.Get("offsetx"));
	}
	if (node->attributes.Exists("offsety")) {
		layer->OffsetY = XMLParser::TokenToNumber(node->attributes.Get("offsety"));
	}

	if (node->attributes.Exists("parallaxx")) {
		layer->ParallaxX = XMLParser::TokenToNumber(node->attributes.Get("parallaxx"));
	}
	if (node->attributes.Exists("parallaxy")) {
		layer->ParallaxY = XMLParser::TokenToNumber(node->attributes.Get("parallaxy"));
	}

	if (layer->Properties) {
		Property prop;
		if (layer->Properties->GetIfExists("ConstantScrollX", &prop) && PROPERTY_IS_NUMBER(prop)) {
			layer->ConstantScrollX = PROPERTY_AS_NUMBER(prop);
		}
		if (layer->Properties->GetIfExists("ConstantScrollY", &prop) && PROPERTY_IS_NUMBER(prop)) {
			layer->ConstantScrollY = PROPERTY_AS_NUMBER(prop);
		}
	}
}

bool TiledMapReader::ParseTileLayer(XMLNode* mapLayer, LayerGroup* group) {
	int layer_width = (int)XMLParser::TokenToNumber(mapLayer->attributes.Get("width"));
	int layer_height = (int)XMLParser::TokenToNumber(mapLayer->attributes.Get("height"));

	size_t layer_size_in_bytes = layer_width * layer_height * sizeof(int);

	int* tile_buffer = NULL;

	TiledLayer tiledLayer;
	ParseSharedLayerFields(&tiledLayer, mapLayer);

	for (size_t e = 0; e < mapLayer->children.size(); e++) {
		if (XMLParser::MatchToken(mapLayer->children[e]->name, "data")) {
			XMLNode* data = mapLayer->children[e];
			XMLNode* data_text = data->children[0];

			size_t tile_buffer_len = 0;
			if (data->attributes.Exists("encoding")) {
				if (XMLParser::MatchToken(
					    data->attributes.Get("encoding"), "base64")) {
					size_t decoded_buffer_size = ((data_text->name.Length * 3) / 4) + 1;
					char* decoded_buffer = (char*)Memory::TrackedCalloc("TiledMapReader::ParseTileLayer.decoded_buffer", decoded_buffer_size, sizeof(char));

					tile_buffer_len = base64_decode_block(data_text->name.Start,
						(int)data_text->name.Length,
						decoded_buffer);

					tile_buffer = (int*)Memory::TrackedCalloc("TiledMapReader::ParseTileLayer.tile_buffer", layer_size_in_bytes, sizeof(Uint8));
					if (tile_buffer_len > layer_size_in_bytes) {
						tile_buffer_len = layer_size_in_bytes;
					}
					memcpy(tile_buffer, decoded_buffer, tile_buffer_len);

					Memory::Free(decoded_buffer);
				}
				else if (XMLParser::MatchToken(
						 data->attributes.Get("encoding"), "csv")) {
					Log::Print(Log::LOG_ERROR,
						"Unsupported tile layer format \"CSV\"!");
					return false;
				}
				else {
					Log::Print(
						Log::LOG_ERROR, "Unsupported tile layer format!");
					return false;
				}
			}
			else {
				Log::Print(
					Log::LOG_ERROR, "Unsupported tile layer format \"XML\"!");
				return false;
			}

			if (data->attributes.Exists("compression")) {
#ifdef USE_ZLIB
				if (XMLParser::MatchToken(
					    data->attributes.Get("compression"), "zlib")) {
					int* decomp_tile_buffer =
						(int*)Memory::TrackedMalloc("TiledMapReader::ParseLayer.decomp_tile_buffer", layer_size_in_bytes);
					ZLibStream::Decompress(decomp_tile_buffer,
						layer_size_in_bytes,
						tile_buffer,
						tile_buffer_len);
					Memory::Free(tile_buffer);

					tile_buffer = decomp_tile_buffer;
				}
				else
#endif
				{
					Log::Print(Log::LOG_ERROR,
						"Unsupported tile layer compression format!");
					return false;
				}
			}
		}
	}

	Token name = mapLayer->attributes.Get("name");

	TileLayer* layer = new TileLayer(layer_width, layer_height);
	layer->Name = StringUtils::Duplicate(name.Start, name.Length);
	layer->Flags = SceneLayer::FLAGS_COLLIDEABLE;
	layer->Properties = tiledLayer.Properties;
	layer->Visible = tiledLayer.Visible;
	layer->Opacity = tiledLayer.Opacity;
	layer->OffsetX = -tiledLayer.OffsetX;
	layer->OffsetY = -tiledLayer.OffsetY;
	layer->RelativeX = tiledLayer.ParallaxX;
	layer->RelativeY = tiledLayer.ParallaxY;
	layer->ConstantX = tiledLayer.ConstantScrollX;
	layer->ConstantY = tiledLayer.ConstantScrollY;

	if (layer->Opacity != 1.0) {
		layer->UseBlending = true;
	}

	if (group) {
		layer->OffsetX -= group->OffsetX;
		layer->OffsetY -= group->OffsetY;

		layer->RelativeX *= group->ParallaxX;
		layer->RelativeY *= group->ParallaxY;

		layer->ConstantX += group->ConstantScrollX;
		layer->ConstantY += group->ConstantScrollY;
	}

#if HATCH_BIG_ENDIAN
	// Compressed tmx layer data is an array of 32bit integers
	// stored as little endian, so we need to convert them first.
	for (size_t i = 0, iSz = layer_size_in_bytes / 4; i < iSz; i++) {
		tile_buffer[i] = FROM_LE32(tile_buffer[i]);
	}
#endif

	// NOTE: This makes all tiles Full Solid by default,
	//   so that they can be altered by an object later.
	int what_u_need = TILE_FLIPX_MASK | TILE_FLIPY_MASK | TILE_IDENT_MASK;
	for (size_t i = 0, iSz = layer_size_in_bytes / 4; i < iSz; i++) {
		tile_buffer[i] &= what_u_need;
		tile_buffer[i] |= TILE_COLLA_MASK;
		tile_buffer[i] |= TILE_COLLB_MASK;
	}

	// Fills the tiles from the buffer
	for (int i = 0, iH = 0; i < layer_height; i++) {
		memcpy(&layer->Tiles[iH], &tile_buffer[i * layer_width], layer_width * sizeof(int));
		iH += layer->WidthData;
	}
	memcpy(layer->TilesBackup, layer->Tiles, layer->DataSize);

	Scene::AddLayer(layer);

	Memory::Free(tile_buffer);

	return true;
}
bool TiledMapReader::ParseImageLayer(XMLNode* mapLayer, LayerGroup* group, const char* parentFolder) {
	int layer_width = 0;
	int layer_height = 0;

	TiledLayer tiledLayer;
	ParseSharedLayerFields(&tiledLayer, mapLayer);

	Image* image = nullptr;

	for (size_t e = 0; e < mapLayer->children.size(); e++) {
		if (XMLParser::MatchToken(mapLayer->children[e]->name, "image")) {
			XMLNode* node = mapLayer->children[e];
			if (node->attributes.Exists("source") && image == nullptr) {
				char resourcePath[MAX_RESOURCE_PATH_LENGTH];

				Token image_source = node->attributes.Get("source");
				if (!GetRelativeResourcePath(image_source, parentFolder, resourcePath, MAX_RESOURCE_PATH_LENGTH)) {
					continue;
				}

				image = new Image(resourcePath);

				if (image->TexturePtr) {
					layer_width = image->TexturePtr->Width;
					layer_height = image->TexturePtr->Height;
				}
				else {
					delete image;
					image = nullptr;
				}
			}
		}
	}

	Token name = mapLayer->attributes.Get("name");

	ImageLayer* layer = new ImageLayer(layer_width, layer_height);
	layer->Name = StringUtils::Duplicate(name.Start, name.Length);
	layer->ImagePtr = image;
	layer->Properties = tiledLayer.Properties;
	layer->Visible = tiledLayer.Visible;
	layer->Opacity = tiledLayer.Opacity;
	layer->OffsetX = -tiledLayer.OffsetX;
	layer->OffsetY = -tiledLayer.OffsetY;
	layer->RelativeX = tiledLayer.ParallaxX;
	layer->RelativeY = tiledLayer.ParallaxY;
	layer->ConstantX = tiledLayer.ConstantScrollX;
	layer->ConstantY = tiledLayer.ConstantScrollY;

	if (mapLayer->attributes.Exists("repeatx") &&
		XMLParser::MatchToken(mapLayer->attributes.Get("repeatx"), "1")) {
		layer->Flags |= SceneLayer::FLAGS_REPEAT_X;
	}
	if (mapLayer->attributes.Exists("repeaty") &&
		XMLParser::MatchToken(mapLayer->attributes.Get("repeaty"), "1")) {
		layer->Flags |= SceneLayer::FLAGS_REPEAT_Y;
	}

	if (group) {
		layer->OffsetX -= group->OffsetX;
		layer->OffsetY -= group->OffsetY;

		layer->RelativeX *= group->ParallaxX;
		layer->RelativeY *= group->ParallaxY;

		layer->ConstantX += group->ConstantScrollX;
		layer->ConstantY += group->ConstantScrollY;
	}

	Scene::Layers.push_back(layer);

	return true;
}
bool TiledMapReader::ParseObjectGroup(XMLNode* objectgroup, LayerGroup* group) {
	TiledLayer tiledLayer;
	ParseSharedLayerFields(&tiledLayer, objectgroup);

	float offsetX = tiledLayer.OffsetX;
	float offsetY = tiledLayer.OffsetY;

	if (group) {
		offsetX += group->OffsetX;
		offsetY += group->OffsetY;
	}

	// Entities in the "Classes" group are not instantiated, but are used to load classes into the scene
	bool isClassRegistry = false;
	if (objectgroup->attributes.Exists("name")) {
		Token groupName = objectgroup->attributes.Get("name");
		if (XMLParser::MatchToken(groupName, "Classes")) {
			isClassRegistry = true;
		}
	}

	for (size_t o = 0; o < objectgroup->children.size(); o++) {
		XMLNode* object = objectgroup->children[o];
		if (!XMLParser::MatchToken(object->name, "object")) {
			continue;
		}

		Token object_type = object->attributes.Get("name");
		if (object_type.Length == 0) {
			continue;
		}

		float object_x = XMLParser::TokenToNumber(object->attributes.Get("x"));
		float object_y = XMLParser::TokenToNumber(object->attributes.Get("y"));

		object_x += offsetX;
		object_y += offsetY;

		int filter = object->attributes.Exists(ENTITY_FILTER_PROPERTY_NAME)
			? (int)XMLParser::TokenToNumber(object->attributes.Get(ENTITY_FILTER_PROPERTY_NAME))
			: 0xFF;

		if (!filter) {
			filter = 0xFF;
		}

		if (!(filter & Scene::Filter)) {
			continue;
		}

		int slotID = -1;
		if (object->attributes.Exists("id")) {
			slotID = (int)XMLParser::TokenToNumber(object->attributes.Get("id"));
		}

		std::string asStr = object_type.ToString();
		const char* objectName = asStr.c_str();

		ObjectList* objectList = Scene::GetStaticObjectList(objectName);
		if (!objectList) {
			Log::Print(Log::LOG_WARN,
				"Class \"%s\" does not exist! (ID: %d, X: %f, Y: %f)",
				objectName,
				slotID,
				object_x,
				object_y);
			continue;
		}

		if (isClassRegistry) {
			continue;
		}

		Entity* obj = Scene::TrySpawnObject(objectList, object_x, object_y);
		if (!obj) {
			continue;
		}

		Scene::AddStatic(objectList, obj);

		obj->InitProperties();
		if (slotID != -1) {
			obj->SlotID = slotID + Scene::ReservedSlotIDs;
		}
		obj->Filter = filter;

		if (!object->attributes.Exists(ENTITY_FILTER_PROPERTY_NAME)) {
			obj->Properties->Put(ENTITY_FILTER_PROPERTY_NAME, Property::MakeInteger(filter));
		}

		if (object->attributes.Exists("width") && object->attributes.Exists("height")) {
			obj->Properties->Put("Width",
				Property::MakeInteger((int)XMLParser::TokenToNumber(
					object->attributes.Get("width"))));
			obj->Properties->Put("Height",
				Property::MakeInteger((int)XMLParser::TokenToNumber(
					object->attributes.Get("height"))));
		}
		if (object->attributes.Exists("rotation")) {
			obj->Properties->Put("Rotation",
				Property::MakeInteger((int)XMLParser::TokenToNumber(
					object->attributes.Get("rotation"))));
		}

		if (object->attributes.Exists("gid")) {
			Uint32 gid =
				(Uint32)XMLParser::TokenToNumber(object->attributes.Get("gid"));
			if (gid & TILE_FLIPX_MASK) {
				obj->Properties->Put("FlipX", Property::MakeBool(true));
			}
			else {
				obj->Properties->Put("FlipX", Property::MakeBool(false));
			}
			if (gid & TILE_FLIPY_MASK) {
				obj->Properties->Put("FlipY", Property::MakeBool(true));
			}
			else {
				obj->Properties->Put("FlipY", Property::MakeBool(false));
			}
		}

		for (size_t p = 0; p < object->children.size(); p++) {
			XMLNode* child = object->children[p];

			if (XMLParser::MatchToken(child->name, "properties")) {
				for (size_t pr = 0; pr < child->children.size(); pr++) {
					if (XMLParser::MatchToken(
						child->children[pr]->name, "property")) {
						TiledMapReader::ParsePropertyNode(
							child->children[pr], obj->Properties);
					}
				}
			}
			else if (XMLParser::MatchToken(child->name, "polygon")) {
				PropertyArray points = TiledMapReader::ParsePolyPoints(child);
				obj->Properties->Put("PolygonPoints", Property::MakeArray(points));
			}
			else if (XMLParser::MatchToken(child->name, "polyline")) {
				PropertyArray points = TiledMapReader::ParsePolyPoints(child);
				obj->Properties->Put("LinePoints", Property::MakeArray(points));
			}
		}
	}

	return true;
}
bool TiledMapReader::ParseGroupable(XMLNode* node, LayerGroup* group, const char* parentFolder) {
	if (XMLParser::MatchToken(node->name, "layer")) {
		if (!ParseTileLayer(node, group)) {
			return false;
		}
	}
	else if (XMLParser::MatchToken(node->name, "imagelayer")) {
		if (!ParseImageLayer(node, group, parentFolder)) {
			return false;
		}
	}
	else if (XMLParser::MatchToken(node->name, "objectgroup")) {
		if (!ParseObjectGroup(node, group)) {
			return false;
		}
	}
	else if (XMLParser::MatchToken(node->name, "group")) {
		// Groups can be nested
		if (!ParseGroup(node, group, parentFolder)) {
			return false;
		}
	}

	return true;
}
bool TiledMapReader::ParseGroup(XMLNode* node, LayerGroup* parent, const char* parentFolder) {
	TiledLayer tiledLayer;
	ParseSharedLayerFields(&tiledLayer, node);

	LayerGroup group;
	group.OffsetX = tiledLayer.OffsetX;
	group.OffsetY = tiledLayer.OffsetY;
	group.ParallaxX = tiledLayer.ParallaxX;
	group.ParallaxY = tiledLayer.ParallaxY;
	group.ConstantScrollX = tiledLayer.ConstantScrollX;
	group.ConstantScrollY = tiledLayer.ConstantScrollY;

	if (parent) {
		group.OffsetX += parent->OffsetX;
		group.OffsetY += parent->OffsetY;

		group.ParallaxX *= parent->ParallaxX;
		group.ParallaxY *= parent->ParallaxY;

		group.ConstantScrollX += parent->ConstantScrollX;
		group.ConstantScrollY += parent->ConstantScrollY;
	}

	if (tiledLayer.Properties) {
		delete tiledLayer.Properties;
	}

	for (size_t i = 0; i < node->children.size(); i++) {
		if (!ParseGroupable(node->children[i], &group, parentFolder)) {
			return false;
		}
	}

	return true;
}

void TiledMapReader::Read(const char* sourceF, const char* parentFolder) {
	XMLNode* tileMapXML = XMLParser::ParseFromResource(sourceF);
	if (!tileMapXML) {
		Log::Print(Log::LOG_ERROR, "Could not parse resource \"%s\"!", sourceF);
		return;
	}

	XMLNode* map = tileMapXML->children[0];

	// 'infinite' maps will not work
	if (XMLParser::MatchToken(map->attributes.Get("infinite"), "1")) {
		Log::Print(Log::LOG_ERROR,
			"Not compatible with infinite maps! (Map > Map Properties > Set \"Infinite\" to unchecked)");
		XMLParser::Free(tileMapXML);
		return;
	}

	Scene::SceneType = SCENETYPE_TILED;
	Scene::EmptyTile = 0;

	int tileWidth = (int)XMLParser::TokenToNumber(map->attributes.Get("tilewidth"));
	int tileHeight = (int)XMLParser::TokenToNumber(map->attributes.Get("tileheight"));

	if (tileWidth < TILE_SIZE_MIN || tileWidth > TILE_SIZE_MAX || tileHeight < TILE_SIZE_MIN ||
		tileHeight > TILE_SIZE_MAX) {
		Log::Print(Log::LOG_ERROR,
			"Unsupported tile size %dx%d! (Minimum is %dx%d, maximum is %dx%d)",
			tileWidth,
			tileHeight,
			TILE_SIZE_MIN,
			TILE_SIZE_MIN,
			TILE_SIZE_MAX,
			TILE_SIZE_MAX);
		XMLParser::Free(tileMapXML);
		return;
	}

	Scene::TileWidth = tileWidth;
	Scene::TileHeight = tileHeight;

	Scene::FreePriorityLists();
	Scene::PriorityPerLayer = BASE_PRIORITY_PER_LAYER;
	Scene::InitPriorityLists();

#if 0
    int layer_width = (int)XMLParser::TokenToNumber(map->attributes.Get("width"));
    int layer_height = (int)XMLParser::TokenToNumber(map->attributes.Get("height"));
#endif

	for (size_t i = 0; i < map->children.size(); i++) {
		if (XMLParser::MatchToken(map->children[i]->name, "tileset")) {
			XMLNode* tileset = map->children[i];
			TiledMapReader::LoadTileset(tileset, parentFolder);
		}
		else if (XMLParser::MatchToken(map->children[i]->name, "properties")) {
			XMLNode* properties = map->children[i];
			for (size_t pr = 0; pr < properties->children.size(); pr++) {
				if (!XMLParser::MatchToken(
					    properties->children[pr]->name, "property")) {
					continue;
				}

				if (Scene::Properties == NULL) {
					Scene::Properties = new PropertyMap();
				}

				TiledMapReader::ParsePropertyNode(
					properties->children[pr], Scene::Properties);
			}
		}
		else if (XMLParser::MatchToken(map->children[i]->name, "group")) {
			if (!ParseGroup(map->children[i], nullptr, parentFolder)) {
				goto FREE;
			}
		}
		else if (!ParseGroupable(map->children[i], nullptr, parentFolder)) {
			goto FREE;
		}
	}

FREE:
	XMLParser::Free(tileMapXML);
}
