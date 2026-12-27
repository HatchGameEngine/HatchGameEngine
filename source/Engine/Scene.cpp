#include <Engine/Scene.h>

#include <Engine/Audio/AudioManager.h>
#include <Engine/Bytecode/ScriptEntity.h>
#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Diagnostics/Clock.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Diagnostics/Memory.h>
#include <Engine/Diagnostics/MemoryPools.h>
#include <Engine/Error.h>
#include <Engine/Filesystem/File.h>
#include <Engine/Hashing/CRC32.h>
#include <Engine/Hashing/CombinedHash.h>
#include <Engine/Hashing/FNV1A.h>
#include <Engine/Hashing/MD5.h>
#include <Engine/IO/FileStream.h>
#include <Engine/IO/MemoryStream.h>
#include <Engine/IO/ResourceStream.h>
#include <Engine/Includes/HashMap.h>
#include <Engine/Math/Math.h>
#include <Engine/Rendering/SDL2/SDL2Renderer.h>
#include <Engine/ResourceTypes/ISound.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#include <Engine/ResourceTypes/SceneFormats/HatchSceneReader.h>
#include <Engine/ResourceTypes/SceneFormats/RSDKSceneReader.h>
#include <Engine/ResourceTypes/SceneFormats/TiledMapReader.h>
#include <Engine/Scene/SceneInfo.h>
#include <Engine/TextFormats/XML/XMLNode.h>
#include <Engine/TextFormats/XML/XMLParser.h>
#include <Engine/Types/EntityTypes.h>
#include <Engine/Types/ObjectList.h>
#include <Engine/Types/ObjectRegistry.h>
#include <Engine/Utilities/StringUtils.h>

// General
int Scene::Frame = 0;
bool Scene::Paused = false;
bool Scene::Loaded = false;
bool Scene::Initializing = false;
bool Scene::NeedEntitySort = false;
int Scene::TileAnimationEnabled = 1;
bool Scene::RefreshTileAnimations = false;
bool Scene::RefreshTileSprites = false;

// Layering variables
vector<SceneLayer*> Scene::Layers;
bool Scene::AnyLayerTileChange = false;
int Scene::PriorityPerLayer = 0;
DrawGroupList** Scene::PriorityLists = nullptr;

// Rendering variables
int Scene::ShowTileCollisionFlag = 0;
int Scene::ShowObjectRegions = 0;
bool Scene::UseRenderRegions = true;

// Property variables
PropertyMap* Scene::Properties = NULL;

// Object variables
OrderedHashMap<ObjectList*>* Scene::ObjectLists = NULL;
HashMap<ObjectRegistry*>* Scene::ObjectRegistries = NULL;
ObjectRegistry* Scene::AllObjects = NULL;
ObjectRegistry* Scene::OnScreenObjects = NULL;

HashMap<ObjectList*>* Scene::StaticObjectLists = NULL;

int Scene::ReservedSlotIDs = 0;

int Scene::StaticObjectCount = 0;
Entity* Scene::StaticObjectFirst = NULL;
Entity* Scene::StaticObjectLast = NULL;
int Scene::DynamicObjectCount = 0;
Entity* Scene::DynamicObjectFirst = NULL;
Entity* Scene::DynamicObjectLast = NULL;

int Scene::ObjectCount = 0;
Entity* Scene::ObjectFirst = NULL;
Entity* Scene::ObjectLast = NULL;

// Tile variables
vector<Tileset> Scene::Tilesets;
vector<TileSpriteInfo> Scene::TileSpriteInfos;
size_t Scene::TileCount = 0;
int Scene::TileWidth = 16;
int Scene::TileHeight = 16;
size_t Scene::BaseTileCount = 0;
size_t Scene::BaseTilesetCount = 0;
bool Scene::TileCfgLoaded = false;
vector<TileConfig*> Scene::TileCfg;
Uint16 Scene::EmptyTile = 0x000;

// View variables
View Scene::Views[MAX_SCENE_VIEWS];
int Scene::ViewCurrent = 0;
int Scene::ViewsActive = 1;
int Scene::CurrentDrawGroup = -1;
int Scene::ObjectViewRenderFlag;
int Scene::TileViewRenderFlag;
Perf_ViewRender Scene::PERF_ViewRender[MAX_SCENE_VIEWS];

char Scene::NextScene[MAX_RESOURCE_PATH_LENGTH];
char Scene::CurrentScene[MAX_RESOURCE_PATH_LENGTH];
int Scene::SceneType = SCENETYPE_NONE;
bool Scene::DoRestart = false;
bool Scene::NoPersistency = false;

// Time variables
int Scene::TimeEnabled = 0;
int Scene::TimeCounter = 0;
int Scene::Milliseconds = 0;
int Scene::Seconds = 0;
int Scene::Minutes = 0;

int Scene::Filter = 0xFF;

// Scene list variables
int Scene::CurrentSceneInList;
char Scene::CurrentFolder[256];
char Scene::CurrentID[256];
char Scene::CurrentResourceFolder[256];
char Scene::PreviousResourceFolder[256];
char Scene::CurrentCategory[256];
int Scene::ActiveCategory;

// Debug mode variables
int Scene::DebugMode;

// Resource managing variables
vector<ResourceType*> Scene::SpriteList;
vector<ResourceType*> Scene::ImageList;
vector<ResourceType*> Scene::SoundList;
vector<ResourceType*> Scene::MusicList;
vector<ResourceType*> Scene::ModelList;
vector<ResourceType*> Scene::MediaList;
vector<Animator*> Scene::AnimatorList;

Entity* StaticObject = NULL;
ObjectList* StaticObjectList = NULL;
bool DEV_NoTiles = false;
bool DEV_NoObjectRender = false;

int ViewRenderList[MAX_SCENE_VIEWS];

// Collision variables
int Scene::CollisionTolerance = 0;
bool Scene::UseCollisionOffset = false;
float Scene::CollisionOffset = 4.0f;
CollisionBox Scene::CollisionOuter;
CollisionBox Scene::CollisionInner;
Entity* Scene::CollisionEntity = NULL;
CollisionSensor Scene::Sensors[6];
float Scene::CollisionMinimumDistance = 14.0f;
int Scene::LowCollisionTolerance = 8;
int Scene::HighCollisionTolerance = 15;
int Scene::FloorAngleTolerance = 0x20;
int Scene::WallAngleTolerance = 0x20;
int Scene::RoofAngleTolerance = 0x20;
bool Scene::ShowHitboxes = false;
int Scene::ViewableHitboxCount = 0;
std::vector<ViewableHitbox> Scene::ViewableHitboxList;
bool Scene::ShowSensors = false;
std::vector<ViewableSensor> Scene::ViewableSensorList;

void ObjectList_CallLoads(Uint32 key, ObjectList* list) {
	// This is called before object lists are cleared, so we need
	// to check if there are any entities in the list.
	if (!list->Count() && !Scene::StaticObjectLists->Exists(key)) {
		return;
	}

	Application::GlobalScriptManager->CallGlobalFunction(list->LoadFunctionName.c_str());
}
void ObjectList_CallUpdateFunction(ObjectList* list, const char* functionName) {
	if (list->Activity == ACTIVE_ALWAYS ||
		(list->Activity == ACTIVE_NORMAL && !Scene::Paused) ||
		(list->Activity == ACTIVE_PAUSED && Scene::Paused)) {
		Application::GlobalScriptManager->CallGlobalFunction(functionName);
	}
}
void ObjectList_CallGlobalUpdates(Uint32, ObjectList* list) {
	ObjectList_CallUpdateFunction(list, list->GlobalUpdateFunctionName.c_str());
}
void ObjectList_CallGlobalFixedUpdates(Uint32, ObjectList* list) {
	ObjectList_CallUpdateFunction(list, list->GlobalFixedUpdateFunctionName.c_str());
}
bool CanUpdateEntity(Entity* ent) {
	if (!ent->Active) {
		return false;
	}

	if (Scene::Paused && ent->Pauseable && ent->Activity != ACTIVE_PAUSED &&
		ent->Activity != ACTIVE_ALWAYS) {
		return false;
	}

	return true;
}
bool Scene::DetermineEntityIsOnScreen(Entity* ent) {
	bool onScreenX = false;
	bool onScreenY = false;

	float entX1, entX2;
	float entY1, entY2;

	if (ent->OnScreenRegionLeft || ent->OnScreenRegionRight) {
		entX1 = ent->X - ent->OnScreenRegionLeft;
		entX2 = ent->X + ent->OnScreenRegionRight;
	}
	else {
		onScreenX = ent->OnScreenHitboxW == 0.0f;
		entX1 = ent->X - ent->OnScreenHitboxW * 0.5f;
		entX2 = ent->X + ent->OnScreenHitboxW * 0.5f;
	}

	if (ent->OnScreenRegionTop || ent->OnScreenRegionBottom) {
		entY1 = ent->Y - ent->OnScreenRegionTop;
		entY2 = ent->Y + ent->OnScreenRegionBottom;
	}
	else {
		onScreenY = ent->OnScreenHitboxH == 0.0f;
		entY1 = ent->Y - ent->OnScreenHitboxH * 0.5f;
		entY2 = ent->Y + ent->OnScreenHitboxH * 0.5f;
	}

	switch (ent->Activity) {
	case ACTIVE_DISABLED:
		return ent->InRange;

	case ACTIVE_NEVER:
	case ACTIVE_PAUSED:
		return false;

	case ACTIVE_ALWAYS:
	case ACTIVE_NORMAL:
		return true;

	case ACTIVE_BOUNDS:
		if (onScreenX && onScreenY) {
			return true;
		}

		for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
			if (!Scene::Views[i].Active) {
				continue;
			}

			if (!onScreenX) {
				onScreenX = entX2 >= Scene::Views[i].X &&
					entX1 < Scene::Views[i].X +
							Scene::Views[i].GetScaledWidth();
			}
			if (!onScreenY) {
				onScreenY = entY2 >= Scene::Views[i].Y &&
					entY1 < Scene::Views[i].Y +
							Scene::Views[i].GetScaledHeight();
			}

			if (onScreenX && onScreenY) {
				return true;
			}
		}
		break;

	case ACTIVE_XBOUNDS:
		if (onScreenX) {
			return true;
		}

		for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
			if (!Scene::Views[i].Active) {
				continue;
			}

			if (entX2 >= Scene::Views[i].X &&
				entX1 < Scene::Views[i].X + Scene::Views[i].GetScaledWidth()) {
				return true;
			}
		}
		break;

	case ACTIVE_YBOUNDS:
		if (onScreenY) {
			return true;
		}

		for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
			if (!Scene::Views[i].Active) {
				continue;
			}

			if (entY2 >= Scene::Views[i].Y &&
				entY1 < Scene::Views[i].Y + Scene::Views[i].GetScaledHeight()) {
				return true;
			}
		}
		break;

	case ACTIVE_RBOUNDS:
		if (ent->OnScreenHitboxW == 0.0f) {
			return true;
		}

		for (int v = 0; v < MAX_SCENE_VIEWS; v++) {
			if (!Scene::Views[v].Active) {
				continue;
			}

			float halfWidth = Scene::Views[v].GetScaledWidth() * 0.5f;
			float halfHeight = Scene::Views[v].GetScaledHeight() * 0.5f;
			Sint64 sx = (Sint64)fabs(ent->X - (Scene::Views[v].X + halfWidth));
			Sint64 sy = (Sint64)fabs(ent->Y - (Scene::Views[v].Y + halfHeight));
			Sint64 range = (Sint64)ent->OnScreenHitboxW + ((Sint64)halfWidth << 16);

			if (sx * sx + sy * sy <= range) {
				return true;
			}
		}
		break;
	}

	return false;
}
void UpdateObjectEarly(Entity* ent) {
	if (!CanUpdateEntity(ent)) {
		return;
	}

	double elapsed = Clock::GetTicks();

	ent->UpdateEarly();

	elapsed = Clock::GetTicks() - elapsed;

	if (ent->List) {
		ent->List->Performance.EarlyUpdate.DoAverage(elapsed);
	}
}
void CheckObjectOnScreen(Entity* ent) {
	if (!ent->Active) {
		return;
	}

	bool onScreen = Scene::DetermineEntityIsOnScreen(ent);

	if (onScreen) {
		Scene::OnScreenObjects->Add(ent);
	}
	else {
		ent->WasOffScreen = true;
	}

	ent->OnScreen = ent->InRange = onScreen;
}
void UpdateObject(Entity* ent) {
	if (!CanUpdateEntity(ent) || !ent->OnScreen) {
		return;
	}

	double elapsed = Clock::GetTicks();

	ent->Update();

	elapsed = Clock::GetTicks() - elapsed;

	if (ent->List) {
		ent->List->Performance.Update.DoAverage(elapsed);
	}

	ent->WasOffScreen = false;

	ent->CheckDrawGroupChanges();
	ent->CheckDepthChanges();
}
void UpdateObjectLate(Entity* ent) {
	// Activity can change after Update, so this should call CanUpdateEntity again.
	if (!CanUpdateEntity(ent) || !ent->OnScreen) {
		return;
	}

	double elapsed = Clock::GetTicks();

	ent->UpdateLate();

	elapsed = Clock::GetTicks() - elapsed;

	if (ent->List) {
		ent->List->Performance.LateUpdate.DoAverage(elapsed);
	}
}

void FixedUpdateObjectEarly(Entity* ent) {
	if (!CanUpdateEntity(ent)) {
		return;
	}

	double elapsed = Clock::GetTicks();

	ent->FixedUpdateEarly();

	elapsed = Clock::GetTicks() - elapsed;

	if (ent->List) {
		ent->List->Performance.EarlyUpdate.DoAverage(elapsed);
	}
}
void FixedUpdateObject(Entity* ent) {
	if (!CanUpdateEntity(ent) || !ent->OnScreen) {
		return;
	}

	double elapsed = Clock::GetTicks();

	ent->FixedUpdate();

	elapsed = Clock::GetTicks() - elapsed;

	if (ent->List) {
		ent->List->Performance.Update.DoAverage(elapsed);
	}

	ent->WasOffScreen = false;

	ent->CheckDrawGroupChanges();
	ent->CheckDepthChanges();
}
void FixedUpdateObjectLate(Entity* ent) {
	// Activity can change after FixedUpdate, so this should call CanUpdateEntity again.
	if (!CanUpdateEntity(ent) || !ent->OnScreen) {
		return;
	}

	double elapsed = Clock::GetTicks();

	ent->FixedUpdateLate();

	elapsed = Clock::GetTicks() - elapsed;

	if (ent->List) {
		ent->List->Performance.LateUpdate.DoAverage(elapsed);
	}
}

// Double linked-list functions
void Scene::Add(Entity** first, Entity** last, int* count, Entity* obj) {
	// Set "prev" of obj to last
	obj->PrevEntity = (*last);
	obj->NextEntity = NULL;

	// If the last exists, set that ones "next" to obj
	if ((*last)) {
		(*last)->NextEntity = obj;
	}

	// Set obj as the first if there is not one
	if (!(*first)) {
		(*first) = obj;
	}

	(*last) = obj;

	(*count)++;

	Scene::AddToScene(obj);
}
void Scene::Remove(Entity** first, Entity** last, int* count, Entity* obj) {
	if (obj == NULL) {
		return;
	}
	if (obj->Removed) {
		return;
	}

	if ((*first) == obj) {
		(*first) = obj->NextEntity;
	}

	if ((*last) == obj) {
		(*last) = obj->PrevEntity;
	}

	if (obj->PrevEntity) {
		obj->PrevEntity->NextEntity = obj->NextEntity;
	}

	if (obj->NextEntity) {
		obj->NextEntity->PrevEntity = obj->PrevEntity;
	}

	(*count)--;

	Scene::RemoveObject(obj);
}
void Scene::AddToScene(Entity* obj) {
	// When the scene is loading, all entities are added to the end, because they will be sorted later.
	// Also added to the end if NeedEntitySort is already set anyway.
	if (NeedEntitySort || Initializing || Scene::ObjectFirst == nullptr ||
		(Scene::ObjectLast != nullptr &&
			Scene::ObjectLast->UpdatePriority == obj->UpdatePriority)) {
		obj->PrevSceneEntity = Scene::ObjectLast;
		obj->NextSceneEntity = nullptr;

		if (obj->PrevSceneEntity) {
			obj->PrevSceneEntity->NextSceneEntity = obj;
		}
		if (!Scene::ObjectFirst) {
			Scene::ObjectFirst = obj;
		}

		Scene::ObjectLast = obj;
	}
	else {
		Entity* prevObj = Scene::ObjectLast;

		// Special case for a priority of zero (which is the default)
		if (obj->UpdatePriority == 0) {
			while (prevObj->PrevSceneEntity != nullptr && prevObj->UpdatePriority < 0) {
				prevObj = prevObj->PrevSceneEntity;
			}
		}
		else if (obj->UpdatePriority > 0) {
			prevObj = Scene::ObjectFirst;

			while (prevObj->NextSceneEntity != nullptr &&
				prevObj->NextSceneEntity->UpdatePriority > obj->UpdatePriority) {
				prevObj = prevObj->NextSceneEntity;
			}
		}
		else {
			while (prevObj->PrevSceneEntity != nullptr &&
				prevObj->PrevSceneEntity->UpdatePriority < obj->UpdatePriority) {
				prevObj = prevObj->PrevSceneEntity;
			}
		}

		if (prevObj->NextSceneEntity) {
			obj->NextSceneEntity = prevObj->NextSceneEntity;
			prevObj->NextSceneEntity->PrevSceneEntity = obj;
		}
		else {
			Scene::ObjectLast = obj;
			obj->NextSceneEntity = nullptr;
		}

		prevObj->NextSceneEntity = obj;
		obj->PrevSceneEntity = prevObj;
	}

	if (!Initializing) {
		obj->OnScreen = Scene::DetermineEntityIsOnScreen(obj);

		if (obj->OnScreen) {
			Scene::OnScreenObjects->Add(obj);
		}

		obj->InRange = obj->OnScreen;
	}

	Scene::ObjectCount++;
}
void Scene::RemoveFromScene(Entity* obj) {
	if (Scene::ObjectFirst == obj) {
		Scene::ObjectFirst = obj->NextSceneEntity;
	}
	if (Scene::ObjectLast == obj) {
		Scene::ObjectLast = obj->PrevSceneEntity;
	}

	if (obj->PrevSceneEntity) {
		obj->PrevSceneEntity->NextSceneEntity = obj->NextSceneEntity;
	}
	if (obj->NextSceneEntity) {
		obj->NextSceneEntity->PrevSceneEntity = obj->PrevSceneEntity;
	}

	obj->PrevSceneEntity = obj->NextSceneEntity = NULL;

	Scene::ObjectCount--;
}
void Scene::RemoveObject(Entity* obj) {
	// Remove from proper list
	if (obj->List) {
		obj->List->Remove(obj);
	}

	// Remove from registries
	if (Scene::ObjectRegistries) {
		Scene::ObjectRegistries->WithAll([obj](Uint32, ObjectRegistry* registry) -> void {
			registry->Remove(obj);
		});
	}

	// Remove from AllObjects
    Scene::AllObjects->Remove(obj);

	// Remove from OnScreenObjects
	if (obj->OnScreen) {
		Scene::OnScreenObjects->Remove(obj);
	}

	// Remove from draw groups
	for (int l = 0; l < Scene::PriorityPerLayer; l++) {
		DrawGroupList* list = PriorityLists[l];
		if (list) {
			list->Remove(obj);
		}
	}

	// Stop all sounds
	AudioManager::StopAllOriginSounds((void*)obj);

	// Remove it from the scene
	Scene::RemoveFromScene(obj);

	// Delete it
	obj->Dispose();
	delete obj;
}
void Scene::Clear(Entity** first, Entity** last, int* count) {
	(*first) = NULL;
	(*last) = NULL;
	(*count) = 0;
}

// Object management
bool Scene::AddStatic(ObjectList* objectList, Entity* obj) {
	Scene::Add(&Scene::StaticObjectFirst,
		&Scene::StaticObjectLast,
		&Scene::StaticObjectCount,
		obj);

	obj->Dynamic = false;

	// Add to proper list
	if (obj->List) {
		obj->List->Add(obj);
	}
	else {
		Log::Print(Log::LOG_ERROR, "Entity %d has no list!", obj->SlotID);

		Scene::Remove(&Scene::StaticObjectFirst,
			&Scene::StaticObjectLast,
			&Scene::StaticObjectCount,
			obj);

		return false;
	}

	return true;
}
void Scene::AddDynamic(ObjectList* objectList, Entity* obj) {
	Scene::Add(&Scene::DynamicObjectFirst,
		&Scene::DynamicObjectLast,
		&Scene::DynamicObjectCount,
		obj);

	obj->Dynamic = true;
}

void Scene::OnEvent(Uint32 event) {
	switch (event) {
	case SDL_APP_TERMINATING:
	case SDL_APP_LOWMEMORY:
	case SDL_APP_WILLENTERBACKGROUND:
	case SDL_APP_DIDENTERBACKGROUND:
	case SDL_APP_WILLENTERFOREGROUND:
	case SDL_APP_DIDENTERFOREGROUND:
		// Call "WindowFocusLost" event on all objects
		break;
	default:
		break;
	}
}

// Scene List Functions
void Scene::SetCurrent(const char* categoryName, const char* sceneName) {
	int categoryID = SceneInfo::GetCategoryID(categoryName);
	if (!SceneInfo::CategoryHasEntries(categoryID)) {
		return;
	}

	Scene::ActiveCategory = categoryID;

	int entryID = SceneInfo::GetEntryID(categoryID, sceneName);
	if (entryID != -1) {
		Scene::CurrentSceneInList = entryID;
	}
	else {
		Scene::CurrentSceneInList = 0;
	}
}
void Scene::SetInfoFromCurrentID() {
	if (!SceneInfo::IsEntryValid(Scene::ActiveCategory, Scene::CurrentSceneInList)) {
		return;
	}

	SceneListCategory& category = SceneInfo::Categories[Scene::ActiveCategory];
	SceneListEntry& scene = category.Entries[Scene::CurrentSceneInList];

	strcpy(Scene::CurrentID, scene.ID);
	strcpy(Scene::CurrentCategory, category.Name);

	if (scene.Folder != nullptr) {
		strcpy(Scene::CurrentFolder, scene.Folder);
	}
	else {
		Scene::CurrentFolder[0] = '\0';
	}

	// Resource folder and filter are set in Scene::LoadScene
}

// Scene Lifecycle
void Scene::Init() {
	Scene::NextScene[0] = '\0';
	Scene::CurrentScene[0] = '\0';

	Scene::ReservedSlotIDs = 0;
	Scene::UseRenderRegions = true;

	Application::Settings->GetBool("dev", "noTiles", &DEV_NoTiles);
	Application::Settings->GetBool("dev", "noObjectRender", &DEV_NoObjectRender);
	Application::Settings->GetInteger("dev", "viewCollision", &ShowTileCollisionFlag);

	Graphics::SetTextureInterpolation(false);

	Scene::ViewCurrent = 0;
	for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
		Scene::Views[i].Active = false;
		Scene::Views[i].Software = Graphics::UseSoftwareRenderer;
		Scene::Views[i].Priority = 0;
		Scene::Views[i].Width = Application::WindowWidth;
		Scene::Views[i].Height = Application::WindowHeight;
		Scene::Views[i].OutputWidth = Application::WindowWidth;
		Scene::Views[i].OutputHeight = Application::WindowHeight;
		Scene::Views[i].AspectMode = ASPECTMODE_FIT;
		Scene::Views[i].Stride = Math::CeilPOT(Scene::Views[i].Width);
		Scene::Views[i].FOV = 45.0f;
		Scene::Views[i].UsePerspective = false;
		Scene::Views[i].DrawTarget = Graphics::CreateTexture(Graphics::TextureFormat,
			TextureAccess_RENDERTARGET,
			Scene::Views[i].Width,
			Scene::Views[i].Height);
		Scene::Views[i].UseDrawTarget = true;
		Scene::Views[i].ProjectionMatrix = Matrix4x4::Create();
		Scene::Views[i].ViewMatrix = Matrix4x4::Create();
		Scene::Views[i].CurrentShader = nullptr;
	}
	Scene::Views[0].Active = true;
	Scene::ViewsActive = 1;

	Scene::ObjectViewRenderFlag = 0xFFFFFFFF;
	Scene::TileViewRenderFlag = 0xFFFFFFFF;
}
void Scene::InitObjectListsAndRegistries() {
	if (Scene::ObjectLists == NULL) {
		Scene::ObjectLists = new OrderedHashMap<ObjectList*>(CombinedHash::EncryptData, 4);
	}
	if (Scene::ObjectRegistries == NULL) {
		Scene::ObjectRegistries =
			new HashMap<ObjectRegistry*>(CombinedHash::EncryptData, 16);
	}
	if (Scene::AllObjects == NULL) {
		Scene::AllObjects = new ObjectRegistry();
	}
	if (Scene::OnScreenObjects == NULL) {
		Scene::OnScreenObjects = new ObjectRegistry();
	}
	if (Scene::StaticObjectLists == NULL) {
		Scene::StaticObjectLists = new HashMap<ObjectList*>(CombinedHash::EncryptData, 4);
	}

	Scene::ObjectRegistries->Put(ALL_REGISTRY, Scene::AllObjects);
	Scene::ObjectRegistries->Put(ONSCREEN_REGISTRY, Scene::OnScreenObjects);
}

void Scene::ResetPerf() {
	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAll([](Uint32, ObjectList* list) -> void {
			list->ResetPerf();
		});
	}
}
void Scene::FrameUpdate() {
	// Clear debug hitboxes from the previous frame
	ViewableHitboxList.clear();
	ViewableSensorList.clear();

	// Sort entities if needed
	Scene::SortEntities();
}
void Scene::Update() {
	// Clear AllObjects
	Scene::AllObjects->Clear();
	// Clear OnScreenObjects
	Scene::OnScreenObjects->Clear();

	// Call Scene.UpdateStart
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateStart");

	// Call global updates
	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAllOrdered(ObjectList_CallGlobalUpdates);
	}

	// Call Scene.UpdateEarly
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateEarly");

    // Early Update and populate AllObjects
	for (Entity *ent = Scene::ObjectFirst, *next; ent; ent = next) {
		next = ent->NextSceneEntity;

		Scene::AllObjects->Add(ent);

		UpdateObjectEarly(ent);
	}

	// Check if objects are on screen
	for (Entity *ent = Scene::ObjectFirst; ent; ent = ent->NextSceneEntity) {
		CheckObjectOnScreen(ent);
	}

	// Call Scene.Update
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "Update");

	// Update objects
	for (Entity *ent = Scene::ObjectFirst, *next; ent; ent = next) {
		// Store the "next" so that when/if the current is removed,
		// it can still be used to point at the end of the loop.
		next = ent->NextSceneEntity;

		// Call "Update" on the object
		UpdateObject(ent);
	}

	// Call Scene.UpdateLate
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateLate");

	// Late Update
	for (Entity *ent = Scene::ObjectFirst, *next; ent; ent = next) {
		next = ent->NextSceneEntity;
		UpdateObjectLate(ent);
	}

	// Call Scene.UpdateFinish
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateFinish");
}
void Scene::FixedUpdate() {
	// Clear AllObjects
	Scene::AllObjects->Clear();
	// Clear OnScreenObjects
	Scene::OnScreenObjects->Clear();

	// Call Scene.FixedUpdateStart
	if (!Application::UseFixedTimestep) {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "FixedUpdateStart");
	}
	else {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateStart");
	}

	// Animate tiles
	Scene::RunTileAnimations();

	// Call global updates
	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAllOrdered(Application::UseFixedTimestep
				? ObjectList_CallGlobalUpdates
				: ObjectList_CallGlobalFixedUpdates);
	}

	// Call Scene.FixedUpdateEarly
	if (!Application::UseFixedTimestep) {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "FixedUpdateEarly");
	}
	else {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateEarly");
	}

    // Early Update and populate AllObjects
	for (Entity *ent = Scene::ObjectFirst, *next; ent; ent = next) {
		next = ent->NextSceneEntity;

		Scene::AllObjects->Add(ent);

		FixedUpdateObjectEarly(ent);
	}

	// Check if objects are on screen
	for (Entity *ent = Scene::ObjectFirst; ent; ent = ent->NextSceneEntity) {
		CheckObjectOnScreen(ent);
	}

	// Call Scene.FixedUpdate
	if (!Application::UseFixedTimestep) {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "FixedUpdate");
	}
	else {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "Update");
	}

	// Update objects
	for (Entity *ent = Scene::ObjectFirst, *next; ent; ent = next) {
		// Store the "next" so that when/if the current is removed,
		// it can still be used to point at the end of the loop.
		next = ent->NextSceneEntity;

		// Call "Update" or "FixedUpdate" on the object
		FixedUpdateObject(ent);
	}

	// Call Scene.FixedUpdateLate
	if (!Application::UseFixedTimestep) {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "FixedUpdateLate");
	}
	else {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateLate");
	}

	// Late Update
	for (Entity *ent = Scene::ObjectFirst, *next; ent; ent = next) {
		next = ent->NextSceneEntity;
		FixedUpdateObjectLate(ent);

		// Removes the object from the scene, and deletes it.
		if (ent->Dynamic && !ent->Active) {
			Scene::Remove(&Scene::DynamicObjectFirst,
				&Scene::DynamicObjectLast,
				&Scene::DynamicObjectCount,
				ent);
		}
	}

	if (!Scene::Paused) {
		Scene::Frame++;
		Scene::ProcessSceneTimer();
	}

	// Call Scene.FixedUpdateFinish
	if (!Application::UseFixedTimestep) {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "FixedUpdateFinish");
	}
	else {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "UpdateFinish");
	}
}
void Scene::RunTileAnimations() {
	if (Scene::RefreshTileSprites) {
		for (Tileset& tileset : Scene::Tilesets) {
			if (tileset.Sprite) {
				tileset.Sprite->RefreshGraphicsID();
			}
		}

		Scene::RefreshTileSprites = false;
	}

	if ((Scene::TileAnimationEnabled == 1 && !Scene::Paused) ||
		Scene::TileAnimationEnabled == 2) {
		for (Tileset& tileset : Scene::Tilesets) {
			tileset.RunAnimations();
		}
	}

	if (Scene::RefreshTileAnimations) {
		for (size_t i = 0; i < Scene::Layers.size(); i++) {
			if (Scene::Layers[i]->Type != SceneLayer::TYPE_TILE) {
				continue;
			}

			TileLayer* tileLayer = (TileLayer*)Scene::Layers[i];
			if (tileLayer->UsingTileBuffers) {
				Graphics::RefreshLayerTileAnimations(tileLayer);
			}
		}

		Scene::RefreshTileAnimations = false;
	}
}
Tileset* Scene::GetTileset(int tileID) {
	// TODO: Optimize this.
	for (size_t i = Scene::Tilesets.size(); i > 0; i--) {
		Tileset* tileset = &Scene::Tilesets[i - 1];
		if (tileID >= (int)tileset->StartTile) {
			return tileset;
		}
	}

	return nullptr;
}
TileAnimator* Scene::GetTileAnimator(int tileID) {
	for (Tileset& tileset : Scene::Tilesets) {
		TileAnimator* animator = tileset.GetTileAnimSequence(tileID);
		if (animator) {
			return animator;
		}
	}
	return nullptr;
}
void Scene::SetViewActive(int viewIndex, bool active) {
	if (Scene::Views[viewIndex].Active == active) {
		return;
	}

	Scene::Views[viewIndex].Active = active;
	if (active) {
		Scene::ViewsActive++;
	}
	else {
		Scene::ViewsActive--;
	}

	Scene::SortViews();
}
void Scene::SetViewPriority(int viewIndex, int priority) {
	Scene::Views[viewIndex].Priority = priority;
	Scene::SortViews();
}

void Scene::ResetViews() {
	Scene::ViewsActive = 0;

	// Deactivate extra views
	for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
		Scene::Views[i].Active = false;
		Scene::Views[i].Priority = 0;
	}

	Scene::SetViewActive(0, true);
}

void Scene::SortViews() {
	int count = 0;

	for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
		if (Scene::Views[i].Active) {
			ViewRenderList[count++] = i;
		}
	}

	if (count > 1) {
		std::stable_sort(ViewRenderList, ViewRenderList + count, [](int a, int b) {
			View* viewA = &Scene::Views[a];
			View* viewB = &Scene::Views[b];
			return viewA->Priority < viewB->Priority;
		});
	}
}

bool Scene::SetView(int viewIndex) {
	View* currentView = &Scene::Views[viewIndex];

	Graphics::CurrentView = currentView;

	if (currentView->IsUsingDrawTarget()) {
		float view_w = currentView->Width;
		float view_h = currentView->Height;
		Texture* tar = currentView->DrawTarget;

		size_t stride = currentView->Software ? (size_t)currentView->Stride : view_w;
		int format;
		if (currentView->Software) {
			format = TextureFormat_RGBA8888;
		}
		else {
			format = Graphics::TextureFormat;
		}
		if (tar->Width != stride || tar->Height != view_h || tar->Format != format) {
			Graphics::GfxFunctions = &Graphics::Internal;
			Graphics::SetTextureInterpolation(false);
			if (!Graphics::ReinitializeTexture(tar, format, tar->Access, stride, view_h)) {
				return false;
			}
		}

		if (!Graphics::SetRenderTarget(tar)) {
			return false;
		}

		if (currentView->Software) {
			Graphics::SoftwareStart(viewIndex);
		}
		else {
			Graphics::Clear();
		}
	}

	Scene::ViewCurrent = viewIndex;

	return true;
}

bool Scene::CheckPosOnScreen(float posX, float posY, float rangeX, float rangeY) {
	for (int s = 0; s < MAX_SCENE_VIEWS; ++s) {
		if (Scene::Views[s].Active && posX + (rangeX * 0.5f) >= Scene::Views[s].X &&
			posY + (rangeY * 0.5f) >= Scene::Views[s].Y &&
			posX - (rangeX * 0.5f) < Scene::Views[s].X + Scene::Views[s].Width &&
			posY - (rangeY * 0.5f) < Scene::Views[s].Y + Scene::Views[s].Height) {
			return true;
		}
	}

	return false;
}

#define PERF_START(n) \
	if (viewPerf) \
	viewPerf->n = Clock::GetTicks()
#define PERF_END(n) \
	if (viewPerf) \
	viewPerf->n = Clock::GetTicks() - viewPerf->n

void Scene::RenderView(int viewIndex, bool doPerf) {
	View* currentView = &Scene::Views[viewIndex];
	Perf_ViewRender* viewPerf = doPerf ? &Scene::PERF_ViewRender[viewIndex] : NULL;

	if (viewPerf) {
		viewPerf->RecreatedDrawTarget = false;
	}

	bool viewValid;
	bool useDrawTarget = false;
	Texture* drawTarget = currentView->DrawTarget;

	PERF_START(RenderSetupTime);
	if (currentView->IsUsingDrawTarget()) {
		useDrawTarget = true;
	}
	else if (!currentView->Visible) {
		PERF_END(RenderSetupTime);
		return;
	}

	// If a shader is active before rendering the view, for some reason.
	if (Graphics::CurrentShader != nullptr) {
		Graphics::SetUserShader(nullptr);
	}

	viewValid = Scene::SetView(viewIndex);
	PERF_END(RenderSetupTime);

	if (!viewValid) {
		return;
	}

	if (viewPerf && drawTarget != currentView->DrawTarget) {
		viewPerf->RecreatedDrawTarget = true;
	}

	DrawGroupList* drawGroupList;
	int viewRenderFlag = 1 << viewIndex;

	std::vector<VMValue> args;
	args.push_back(NULL_VAL);

	// Adjust projection
	PERF_START(ProjectionSetupTime);
	SetupViewMatrices(currentView, currentView->X, currentView->Y, currentView->Z);
	PERF_END(ProjectionSetupTime);

	// RenderEarly
	PERF_START(ObjectRenderEarlyTime);
	// Call Scene.RenderStart
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderStart");
	for (int l = 0; l < Scene::PriorityPerLayer; l++) {
		Scene::CurrentDrawGroup = l;

		// Call Scene.RenderEarlyDrawGroupStart
		args[0] = INTEGER_VAL(Scene::CurrentDrawGroup);
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderEarlyDrawGroupStart", args);

		if (!DEV_NoObjectRender) {
			drawGroupList = PriorityLists[l];
			if (drawGroupList) {
				if (drawGroupList->NeedsSorting) {
					drawGroupList->Sort();
				}

				for (Entity* ent : *drawGroupList->Entities) {
					if (ent->Active && ent->Activity != ACTIVE_NEVER) {
						ent->RenderEarly();
					}
				}
			}
		}

		// Call Scene.RenderEarlyDrawGroupFinish
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderEarlyDrawGroupFinish", args);
	}
	PERF_END(ObjectRenderEarlyTime);

	bool showObjectRegions = Scene::ShowObjectRegions;

	// Render Objects and Layer Tiles
	float _vx = currentView->X;
	float _vy = currentView->Y;
	float _vw = currentView->GetScaledWidth();
	float _vh = currentView->GetScaledHeight();
	double objectTimeTotal = 0.0;
	for (int l = 0; l < Scene::PriorityPerLayer; l++) {
		Scene::CurrentDrawGroup = l;

		// Call Scene.RenderDrawGroupStart
		args[0] = INTEGER_VAL(Scene::CurrentDrawGroup);
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderDrawGroupStart", args);

		if (DEV_NoObjectRender) {
			goto DEV_NoTilesCheck;
		}

		double elapsed;
		double objectTime;
		float _ox;
		float _oy;
		float entX1, entX2;
		float entY1, entY2;
		bool texBlend;
		objectTime = Clock::GetTicks();

		drawGroupList = PriorityLists[l];
		if (drawGroupList) {
			for (Entity* ent : *drawGroupList->Entities) {
				if (!ent->Active || ent->Activity == ACTIVE_NEVER) {
					continue;
				}

				_ox = ent->X - _vx;
				_oy = ent->Y - _vy;

				if (ent->Activity == ACTIVE_ALWAYS || ent->Activity == ACTIVE_NORMAL || (Scene::Paused && ent->Activity == ACTIVE_PAUSED))
					goto DoCheckRender;

				// A width-only or radius region can't be checked as a box
				if (!Scene::UseRenderRegions && (ent->Activity == ACTIVE_XBOUNDS || ent->Activity == ACTIVE_RBOUNDS)) {
					if (!ent->OnScreen) {
						continue;
					}
					goto DoCheckRender;
				}

				if (Scene::UseRenderRegions) {
					if (ent->RenderRegionLeft || ent->RenderRegionRight) {
						if (ent->RenderRegionLeft == 0.0f &&
							ent->RenderRegionRight == 0.0f) {
							goto DoCheckRender;
						}

						entX1 = _ox - ent->RenderRegionLeft;
						entX2 = _ox + ent->RenderRegionRight;
					}
					else {
						if (ent->RenderRegionW == 0.0f) {
							goto DoCheckRender;
						}

						entX1 = _ox - ent->RenderRegionW * 0.5f;
						entX2 = _ox + ent->RenderRegionW * 0.5f;
					}

					if (ent->RenderRegionTop || ent->RenderRegionBottom) {
						if (ent->RenderRegionTop == 0.0f &&
							ent->RenderRegionBottom == 0.0f) {
							goto DoCheckRender;
						}

						entY1 = _oy - ent->RenderRegionTop;
						entY2 = _oy + ent->RenderRegionBottom;
					}
					else {
						if (ent->RenderRegionH == 0.0f) {
							goto DoCheckRender;
						}

						entY1 = _oy - ent->RenderRegionH * 0.5f;
						entY2 = _oy + ent->RenderRegionH * 0.5f;
					}
				}
				else {
					if (ent->OnScreenRegionLeft || ent->OnScreenRegionRight) {
						if (ent->OnScreenRegionLeft == 0.0f &&
							ent->OnScreenRegionRight == 0.0f) {
							goto DoCheckRender;
						}

						entX1 = _ox - ent->OnScreenRegionLeft;
						entX2 = _ox + ent->OnScreenRegionRight;
					}
					else {
						if (ent->OnScreenHitboxW == 0.0f) {
							goto DoCheckRender;
						}

						entX1 = _ox - ent->OnScreenHitboxW * 0.5f;
						entX2 = _ox + ent->OnScreenHitboxW * 0.5f;
					}

					if (ent->OnScreenRegionTop || ent->OnScreenRegionBottom) {
						if (ent->OnScreenRegionTop == 0.0f &&
							ent->OnScreenRegionBottom == 0.0f) {
							goto DoCheckRender;
						}

						entY1 = _oy - ent->OnScreenRegionTop;
						entY2 = _oy + ent->OnScreenRegionBottom;
					}
					else {
						if (ent->OnScreenHitboxH == 0.0f) {
							goto DoCheckRender;
						}

						entY1 = _oy - ent->OnScreenHitboxH * 0.5f;
						entY2 = _oy + ent->OnScreenHitboxH * 0.5f;
					}
				}

				if (entX2 < 0.0f || entX1 >= _vw || entY2 < 0.0f || entY1 >= _vh) {
					continue;
				}

				// Show render region
				if (showObjectRegions && Scene::UseRenderRegions) {
					Graphics::SetBlendColor(0.0f, 0.0f, 1.0f, 0.5f);
					Graphics::FillRectangle(entX1 + _vx,
						entY1 + _vy,
						entX2 - entX1,
						entY2 - entY1);
				}

			DoCheckRender:
				// Show update region
				if (showObjectRegions) {
					if (ent->OnScreenRegionLeft || ent->OnScreenRegionRight) {
						entX1 = ent->X - ent->OnScreenRegionLeft;
						entX2 = ent->X + ent->OnScreenRegionRight;
					}
					else {
						entX1 = ent->X - ent->OnScreenHitboxW * 0.5f;
						entX2 = ent->X + ent->OnScreenHitboxW * 0.5f;
					}

					if (ent->OnScreenRegionTop || ent->OnScreenRegionBottom) {
						entY1 = ent->Y - ent->OnScreenRegionTop;
						entY2 = ent->Y + ent->OnScreenRegionBottom;
					}
					else {
						entY1 = ent->Y - ent->OnScreenHitboxH * 0.5f;
						entY2 = ent->Y + ent->OnScreenHitboxH * 0.5f;
					}

					Graphics::SetBlendColor(1.0f, 0.0f, 0.0f, 0.5f);
					Graphics::FillRectangle(
						entX1, entY1, entX2 - entX1, entY2 - entY1);
				}

				if (!ent->Visible || (ent->ViewRenderFlag & viewRenderFlag) == 0) {
					continue;
				}
				if ((ent->ViewOverrideFlag & viewRenderFlag) == 0 &&
					(Scene::ObjectViewRenderFlag & viewRenderFlag) == 0) {
					continue;
				}

				elapsed = Clock::GetTicks();

				ent->Render();

				elapsed = Clock::GetTicks() - elapsed;

				if (ent->List) {
					ent->List->Performance.Render.DoAverage(elapsed);
				}
			}
		}
		objectTime = Clock::GetTicks() - objectTime;
		objectTimeTotal += objectTime;

	DEV_NoTilesCheck:
		if (DEV_NoTiles) {
			goto finish_tile_render;
		}

		if ((Scene::TileViewRenderFlag & viewRenderFlag) == 0) {
			goto finish_tile_render;
		}

		texBlend = Graphics::TextureBlend;
		for (size_t li = 0; li < Layers.size(); li++) {
			SceneLayer* layer = Layers[li];
			// Skip layer tile render if already rendered
			if (layer->GetDrawGroupInView(viewIndex) != l) {
				continue;
			}

			// Draw Tiles
			if (layer->IsVisibleInView(viewIndex)) {
				PERF_START(LayerTileRenderTime[li]);

				Graphics::TextureBlend = layer->UseBlending;
				if (Graphics::TextureBlend) {
					Graphics::SetBlendColor(1.0, 1.0, 1.0, layer->Opacity);
					Graphics::SetBlendMode(layer->BlendMode);
				}
				else {
					Graphics::SetBlendColor(1.0, 1.0, 1.0, 1.0);
					Graphics::SetBlendMode(BlendMode_NORMAL);
				}

				Graphics::DrawSceneLayer(layer, currentView, (int)li, true);

				Graphics::SetBlendColor(1.0, 1.0, 1.0, 1.0);
				Graphics::SetBlendMode(BlendMode_NORMAL);
				Graphics::ClearClip();

				PERF_END(LayerTileRenderTime[li]);
			}
		}
		Graphics::TextureBlend = texBlend;

	finish_tile_render:
		// Call Scene.RenderDrawGroupFinish
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderDrawGroupFinish", args);
	}
	if (viewPerf) {
		viewPerf->ObjectRenderTime = objectTimeTotal;
	}

	// RenderLate
	PERF_START(ObjectRenderLateTime);
	for (int l = 0; l < Scene::PriorityPerLayer; l++) {
		Scene::CurrentDrawGroup = l;

		// Call Scene.RenderLateDrawGroupStart
		args[0] = INTEGER_VAL(Scene::CurrentDrawGroup);
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderLateDrawGroupStart", args);

		if (!DEV_NoObjectRender) {
			drawGroupList = PriorityLists[l];
			if (drawGroupList) {
				if (drawGroupList->NeedsSorting) {
					drawGroupList->Sort();
				}

				for (Entity* ent : *drawGroupList->Entities) {
					if (ent->Active && ent->Activity != ACTIVE_NEVER) {
						ent->RenderLate();
					}
				}
			}
		}

		// Call Scene.RenderLateDrawGroupFinish
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderLateDrawGroupFinish", args);
	}
	// Call Scene.RenderFinish
	Application::GlobalScriptManager->CallStaticClassFunction("Scene", "RenderFinish");

	DrawDebugHitboxes();
	DrawDebugSensors();
	Scene::CurrentDrawGroup = -1;
	PERF_END(ObjectRenderLateTime);

	PERF_START(RenderFinishTime);
	if (useDrawTarget && currentView->Software) {
		Graphics::SoftwareEnd(viewIndex);
	}
	PERF_END(RenderFinishTime);

	// If a shader is still active after rendering the view, for some reason.
	if (Graphics::CurrentShader != nullptr) {
		Graphics::SetUserShader(nullptr);
	}
}

void Scene::SetupViewMatrices(View* currentView, float viewX, float viewY, float viewZ) {
	Matrix4x4::Identity(currentView->ViewMatrix);

	if (currentView->UsePerspective) {
		Scene::SetupView3D(currentView, viewX, viewY, viewZ);
	}
	else {
		Scene::SetupView2D(currentView, viewX, viewY, viewZ);
	}

	Matrix4x4::Copy(Graphics::ViewMatrix, currentView->ViewMatrix);

	Scene::SetupViewProjection(currentView);
}

void Scene::SetupViewProjection(View* currentView) {
	if (currentView->UsePerspective) {
		Graphics::UpdatePerspective(currentView->FOV,
			currentView->Width / currentView->Height,
			currentView->NearPlane,
			currentView->FarPlane);
	}
	else if (currentView->UseDrawTarget || currentView->Software) {
		Graphics::UpdateOrtho(currentView->Width, currentView->Height);
	}
	else {
		Graphics::UpdateOrthoFlipped(currentView->Width, currentView->Height);
	}

	Graphics::UpdateProjectionMatrix();
}

void Scene::SetupView2D(View* currentView, float viewX, float viewY, float viewZ) {
	// Scale
	bool isScaled = currentView->IsScaled();
	if (isScaled) {
		Matrix4x4::Scale(currentView->ViewMatrix,
			currentView->ViewMatrix,
			currentView->ScaleX,
			currentView->ScaleY,
			currentView->ScaleZ);
	}

	// Rotate
	bool isRotated = currentView->IsRotated();
	if (isRotated) {
		Matrix4x4::Translate(currentView->ViewMatrix,
			currentView->ViewMatrix,
			currentView->Width / 2.0,
			currentView->Height / 2.0,
			0.0);
		if (currentView->RotateX) {
			Matrix4x4::Rotate(currentView->ViewMatrix,
				currentView->ViewMatrix,
				currentView->RotateX,
				1.0,
				0.0,
				0.0);
		}
		if (currentView->RotateY) {
			Matrix4x4::Rotate(currentView->ViewMatrix,
				currentView->ViewMatrix,
				currentView->RotateY,
				0.0,
				1.0,
				0.0);
		}
		if (currentView->RotateZ) {
			Matrix4x4::Rotate(currentView->ViewMatrix,
				currentView->ViewMatrix,
				currentView->RotateZ,
				0.0,
				0.0,
				1.0);
		}
		Matrix4x4::Translate(currentView->ViewMatrix,
			currentView->ViewMatrix,
			-currentView->Width / 2.0,
			-currentView->Height / 2.0,
			0.0);
	}

	// Translate
	if (!isScaled && !isRotated) {
		viewX = std::floor(viewX);
		viewY = std::floor(viewY);
		viewZ = std::floor(viewZ);
	}

	Matrix4x4::Translate(currentView->ViewMatrix, currentView->ViewMatrix, -viewX, -viewY, -viewZ);
}

void Scene::SetupView3D(View* currentView, float viewX, float viewY, float viewZ) {
	// Scale
	Matrix4x4::Scale(currentView->ViewMatrix,
		currentView->ViewMatrix,
		currentView->ScaleX,
		currentView->ScaleY,
		currentView->ScaleZ);

	// Rotate
	Matrix4x4::Rotate(currentView->ViewMatrix,
		currentView->ViewMatrix,
		currentView->RotateX,
		1.0,
		0.0,
		0.0);
	Matrix4x4::Rotate(currentView->ViewMatrix,
		currentView->ViewMatrix,
		currentView->RotateY,
		0.0,
		1.0,
		0.0);
	Matrix4x4::Rotate(currentView->ViewMatrix,
		currentView->ViewMatrix,
		currentView->RotateZ,
		0.0,
		0.0,
		1.0);

	// Translate
	Matrix4x4::Translate(currentView->ViewMatrix,
		currentView->ViewMatrix,
		-viewX,
		-viewY,
		-viewZ);
}

void Scene::Render() {
	if (!Scene::PriorityLists) {
		return;
	}

	Graphics::ResetViewport();

	if (Graphics::PaletteUpdated) {
		Graphics::UpdateGlobalPalette();
		Graphics::PaletteUpdated = false;
	}

	if (Graphics::PaletteIndexLinesUpdated) {
		Graphics::UpdatePaletteIndexTable();
		Graphics::PaletteIndexLinesUpdated = false;
	}

	int win_w, win_h, ren_w, ren_h;
	SDL_GetWindowSize(Application::Window, &win_w, &win_h);
	SDL_GL_GetDrawableSize(Application::Window, &ren_w, &ren_h);
#ifdef IOS
	SDL2Renderer::GetMetalSize(&ren_w, &ren_h);
#endif

	bool isFullscreen = Application::GetWindowFullscreen();

	int viewCount = Scene::ViewsActive;
	for (int i = 0; i < viewCount; i++) {
		int viewIndex = ViewRenderList[i];
		View* currentView = &Scene::Views[viewIndex];
		Perf_ViewRender* viewPerf = &Scene::PERF_ViewRender[viewIndex];

		PERF_START(RenderTime);

		Scene::RenderView(viewIndex, true);

		double renderFinishTime = Clock::GetTicks();
		if (currentView->IsUsingDrawTarget()) {
			Graphics::SetRenderTarget(NULL);
			if (currentView->Visible) {
				Matrix4x4::Identity(Graphics::ViewMatrix);
				Graphics::UpdateOrthoFlipped(win_w, win_h);
				Graphics::UpdateProjectionMatrix();
				Graphics::SetDepthTesting(false);

				float out_x = 0.0f;
				float out_y = 0.0f;
				float out_w = 0.0f, out_h = 0.0f;
				switch (currentView->AspectMode) {
				// None
				case ASPECTMODE_NONE:
					out_x = currentView->OutputX;
					out_y = currentView->OutputY;
					out_w = currentView->OutputWidth;
					out_h = currentView->OutputHeight;

					if (!isFullscreen) {
						float scale = Application::WindowScale;
						out_x *= scale;
						out_y *= scale;
						out_w *= scale;
						out_h *= scale;
					}
					break;
				// Stretch
				case ASPECTMODE_STRETCH:
					out_w = win_w;
					out_h = win_h;
					break;
				// Fit to aspect ratio
				// This is the default.
				case ASPECTMODE_FIT:
					if (win_w / currentView->Width <
						win_h / currentView->Height) {
						out_w = win_w;
						out_h = win_w * currentView->Height /
							currentView->Width;
					}
					else {
						out_w = win_h * currentView->Width /
							currentView->Height;
						out_h = win_h;
					}
					out_x = (win_w - out_w) * 0.5f;
					out_y = (win_h - out_h) * 0.5f;
					break;
				// Fill to aspect ratio
				case ASPECTMODE_FILL:
					if (win_w / currentView->Width >
						win_h / currentView->Height) {
						out_w = win_w;
						out_h = win_w * currentView->Height /
							currentView->Width;
					}
					else {
						out_w = win_h * currentView->Width /
							currentView->Height;
						out_h = win_h;
					}
					out_x = (win_w - out_w) * 0.5f;
					out_y = (win_h - out_h) * 0.5f;
					break;
				}

				Shader* shader = Scene::Views[i].CurrentShader;

				Graphics::TextureBlend = false;
				Graphics::SetBlendMode(BlendMode_NORMAL);
				Graphics::SetUserShader(shader);
				Graphics::DrawTexture(currentView->DrawTarget,
					0.0,
					0.0,
					currentView->Width,
					currentView->Height,
					out_x,
					out_y + Graphics::PixelOffset,
					out_w,
					out_h + Graphics::PixelOffset);
				if (Graphics::CurrentShader != nullptr) {
					Graphics::SetUserShader(nullptr);
				}
				Graphics::SetDepthTesting(Graphics::UseDepthTesting);
			}
		}
		renderFinishTime = Clock::GetTicks() - renderFinishTime;
		viewPerf->RenderFinishTime += renderFinishTime;
		PERF_END(RenderTime);
	}

	Matrix4x4::Identity(Graphics::ViewMatrix);

	Graphics::CurrentView = NULL;

	Scene::ViewCurrent = 0;
}

void Scene::AfterScene() {
	Application::GlobalScriptManager->ResetStack();
	Application::GlobalScriptManager->RequestGarbageCollection(true);

	bool& doRestart = Scene::DoRestart;

	if (Scene::NextScene[0]) {
		// Call Scene.OnChange
		std::vector<VMValue> args;
		if (Application::GlobalScriptManager->Lock()) {
			args.push_back(OBJECT_VAL(Application::GlobalScriptManager->CopyString(Scene::NextScene)));
		}
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "OnChange", args);

		Application::GlobalScriptManager->ForceGarbageCollection(true);

		Scene::LoadScene(Scene::NextScene);
		Scene::NextScene[0] = '\0';

		doRestart = true;
	}

	if (doRestart) {
		Scene::Restart();
		Scene::NoPersistency = false;

		doRestart = false;
	}
}

void Scene::Iterate(Entity* first, std::function<void(Entity* e)> func) {
	for (Entity *ent = first, *next; ent; ent = next) {
		next = ent->NextEntity;
		func(ent);
	}
}
void Scene::IterateAll(Entity* first, std::function<void(Entity* e)> func) {
	for (Entity *ent = first, *next; ent; ent = next) {
		next = ent->NextSceneEntity;
		func(ent);
	}
}
void Scene::ResetPriorityListIndex(Entity* first) {
	Scene::Iterate(first, [](Entity* ent) -> void {
		ent->PriorityListIndex = -1;
	});
}

void Scene::SortEntities() {
	if (!Scene::NeedEntitySort) {
		return;
	}

	Scene::ObjectFirst = SortEntityList(ObjectFirst);
	Scene::ObjectLast = nullptr;

	// Tail points to nowhere, but we'll fix that here.
	for (Entity* ent = Scene::ObjectFirst; ent != nullptr; ent = ent->NextSceneEntity) {
		Scene::ObjectLast = ent;
	}

	Scene::NeedEntitySort = false;
}
Entity* Scene::SortEntityList(Entity* head) {
	Entity *left, *right;

	if (head == nullptr || head->NextSceneEntity == nullptr) {
		return head;
	}

	SplitEntityList(head, &left, &right);

	return MergeEntityList(SortEntityList(left), SortEntityList(right));
}
bool Scene::SplitEntityList(Entity* head, Entity** left, Entity** right) {
	Entity *a = head, *b;

	if (a == nullptr || a->NextSceneEntity == nullptr) {
		*left = a;
		*right = nullptr;
		return false;
	}

	b = head->NextSceneEntity;
	while (b != nullptr) {
		b = b->NextSceneEntity;
		if (b != nullptr) {
			b = b->NextSceneEntity;
			a = a->NextSceneEntity;
		}
	}

	*left = head;
	*right = a->NextSceneEntity;

	a->NextSceneEntity = nullptr;

	return true;
}
Entity* Scene::MergeEntityList(Entity* left, Entity* right) {
	if (left == nullptr) {
		return right;
	}
	else if (right == nullptr) {
		return left;
	}

	// Left side
	if (left->UpdatePriority >= right->UpdatePriority) {
		left->NextSceneEntity = MergeEntityList(left->NextSceneEntity, right);

		if (left->NextSceneEntity) {
			left->NextSceneEntity->PrevSceneEntity = left;
		}
		left->PrevSceneEntity = nullptr;

		return left;
	}

	// Right side
	right->NextSceneEntity = MergeEntityList(left, right->NextSceneEntity);

	if (right->NextSceneEntity) {
		right->NextSceneEntity->PrevSceneEntity = right;
	}
	right->PrevSceneEntity = nullptr;

	return right;
}

int Scene::GetPersistenceScopeForObjectDeletion() {
	return Scene::NoPersistency ? Persistence_SCENE : Persistence_NONE;
}

void Scene::Initialize() {
	Scene::ViewCurrent = 0;
	Graphics::CurrentView = NULL;

	View* currentView = &Scene::Views[Scene::ViewCurrent];
	currentView->X = 0.0f;
	currentView->Y = 0.0f;
	currentView->Z = 0.0f;
	Scene::Frame = 0;
	Scene::Paused = false;
	Scene::Initializing = true;
	Scene::TileAnimationEnabled = 1;

	Scene::TimeCounter = 0;
	Scene::Minutes = 0;
	Scene::Seconds = 0;
	Scene::Milliseconds = 0;

	Scene::DebugMode = 0;

	Scene::ResetViews();

	Scene::ObjectViewRenderFlag = 0xFFFFFFFF;
	Scene::TileViewRenderFlag = 0xFFFFFFFF;
}

void Scene::Restart() {
	Initialize();

	Graphics::UnloadSceneData();

	if (Scene::AnyLayerTileChange) {
		// Copy backup tiles into main tiles
		for (int l = 0; l < (int)Layers.size(); l++) {
			if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
				continue;
			}

			TileLayer* layer = (TileLayer*)Layers[l];
			memcpy(layer->Tiles, layer->TilesBackup, layer->DataSize);
		}
		Scene::AnyLayerTileChange = false;
	}

	Scene::ClearPriorityLists();

	// Remove all non-persistent objects from lists
	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAll([](Uint32, ObjectList* list) -> void {
			list->RemoveNonPersistentFromLinkedList(Scene::DynamicObjectFirst,
				Scene::GetPersistenceScopeForObjectDeletion());
		});
	}

	// Remove all non-persistent objects from registries
	if (Scene::ObjectRegistries) {
		Scene::ObjectRegistries->ForAll([](Uint32, ObjectRegistry* registry) -> void {
			registry->RemoveNonPersistentFromLinkedList(Scene::DynamicObjectFirst,
				Scene::GetPersistenceScopeForObjectDeletion());
		});
	}

	// Clear AllObjects
	Scene::AllObjects->Clear();

	// Clear OnScreenObjects
	Scene::OnScreenObjects->Clear();

	// Dispose of all dynamic objects
	Scene::RemoveNonPersistentObjects(
		&Scene::DynamicObjectFirst, &Scene::DynamicObjectLast, &Scene::DynamicObjectCount);

	if (Scene::BaseTilesetCount != Scene::Tilesets.size()) {
		while (Scene::Tilesets.size() > Scene::BaseTilesetCount) {
			size_t i = Scene::Tilesets.size() - 1;

			Scene::Tilesets[i].Dispose();

			Scene::Tilesets.erase(Scene::Tilesets.begin() + i);
		}
	}

	if (Scene::BaseTileCount != Scene::TileCount) {
		Scene::TileSpriteInfos.resize(Scene::BaseTileCount);
		Scene::SetTileCount(Scene::BaseTileCount);
	}

	// Restart tile animations
	for (size_t i = 0; i < Scene::TileSpriteInfos.size(); i++) {
		Scene::TileSpriteInfos[i].IsAnimated = false;
	}

	for (Tileset& tileset : Scene::Tilesets) {
		tileset.RestartAnimations();
	}

	// On a scene restart, static entities are
	// generally subject to having their
	// constructors called again, along with having
	// their positions set to their initial
	// positions. On top of that, their Create
	// event is called. Of course, none of this
	// should be done if the entity is persistent.
	// We do this before running "Load" on all
	// object classes, as some Load methods may
	// depend on the entities being set to Active.
	Scene::Iterate(Scene::StaticObjectFirst, [](Entity* ent) -> void {
		if (ent->Persistence == Persistence_NONE) {
			// Reset Lifecycle
			ent->Created = false;
			ent->PostCreated = false;
			ent->Removed = false;

			ent->Active = true;
			ent->Visible = true;

			ent->X = ent->InitialX;
			ent->Y = ent->InitialY;
		}
	});

	// Run "Load" on all object classes
	// This is done (on purpose) before object lists are cleared.
	// See the comments in ObjectList_CallLoads
	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAllOrdered(ObjectList_CallLoads);
	}

	// Run "Initialize" on all objects
	Scene::Iterate(Scene::StaticObjectFirst, [](Entity* ent) -> void {
		if (!ent->Created) {
			ent->Initialize();
		}
	});

	// Run "Create" on all objects
	Scene::Iterate(Scene::StaticObjectFirst, [](Entity* ent) -> void {
		if (!ent->Created) {
			// ent->Created gets set when Create()
			// is called.
			ent->Create();
		}
	});

	// Clean up object lists
	// Done after all objects are created.
	if (Scene::ObjectLists && Scene::StaticObjectLists) {
		Scene::ObjectLists->EraseIf([](Uint32 key, ObjectList* list) -> bool {
			if (!list->Count() && !Scene::StaticObjectLists->Exists(key)) {
				delete list;
				return true;
			}
			return false;
		});
	}

	// Run "PostCreate" on all objects
	Scene::IterateAll(Scene::ObjectFirst, [](Entity* ent) -> void {
		if (!ent->PostCreated) {
			// ent->PostCreated gets set when
			// PostCreate() is called.
			ent->PostCreate();
		}
	});

	// Make layer tile buffers
	if (Graphics::LayerTileBufferingEnabled) {
		for (int l = 0; l < (int)Layers.size(); l++) {
			Graphics::MakeLayerTileBuffers(Layers[l]);
		}
	}

	Scene::RefreshTileAnimations = false;

	FinishLoad();
}
void Scene::FinishLoad() {
	// Call Scene.OnLoad or Scene.OnRestart
	std::vector<VMValue> args;
	if (Scene::CurrentScene[0] && Application::GlobalScriptManager->Lock()) {
		args.push_back(OBJECT_VAL(Application::GlobalScriptManager->CopyString(Scene::CurrentScene)));
	}
	else {
		args.push_back(NULL_VAL);
	}

	if (Scene::Loaded) {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "OnRestart", args);
	}
	else {
		Application::GlobalScriptManager->CallStaticClassFunction("Scene", "OnLoad", args);
	}

	// Run "OnSceneLoad" or "OnSceneRestart" on all objects
	Scene::IterateAll(Scene::ObjectFirst, [](Entity* ent) -> void {
		if (Scene::Loaded) {
			ent->OnSceneRestart();
		}
		else {
			ent->OnSceneLoad();
		}
	});

	Scene::Loaded = true;
	Scene::Initializing = false;

	Application::GlobalScriptManager->ResetStack();
	Application::GlobalScriptManager->RequestGarbageCollection(true);

	Application::FirstFrame = true;
}
void Scene::ClearPriorityLists() {
	if (!Scene::PriorityLists) {
		return;
	}

	int layerSize = Scene::PriorityPerLayer;
	for (int l = 0; l < layerSize; l++) {
		DrawGroupList* list = Scene::PriorityLists[l];
		if (list) {
			list->Clear();
		}
	}

	// Reset the priority list indexes of all persistent objects
	ResetPriorityListIndex(Scene::StaticObjectFirst);
	ResetPriorityListIndex(Scene::DynamicObjectFirst);
}
void Scene::DeleteObjects(Entity** first, Entity** last, int* count) {
	Scene::Iterate(*first, [](Entity* ent) -> void {
		Scene::RemoveObject(ent);
	});
	Scene::Clear(first, last, count);
}
void Scene::RemoveNonPersistentObjects(Entity** first, Entity** last, int* count) {
	int persistencyScope = Scene::GetPersistenceScopeForObjectDeletion();
	for (Entity *ent = *first, *next; ent; ent = next) {
		next = ent->NextEntity;
		if (ent->Persistence <= persistencyScope) {
			Scene::Remove(first, last, count, ent);
		}
	}
}
void Scene::Unload() {
	// Remove non-persistent objects from lists
	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAll([](Uint32, ObjectList* list) -> void {
			int persistencyScope = Scene::GetPersistenceScopeForObjectDeletion();
			list->RemoveNonPersistentFromLinkedList(
				Scene::StaticObjectFirst, persistencyScope);
			list->RemoveNonPersistentFromLinkedList(
				Scene::DynamicObjectFirst, persistencyScope);
		});
	}

	// Remove non-persistent objects from registries
	if (Scene::ObjectRegistries) {
		Scene::ObjectRegistries->ForAll([](Uint32, ObjectRegistry* list) -> void {
			int persistencyScope = Scene::GetPersistenceScopeForObjectDeletion();
			list->RemoveNonPersistentFromLinkedList(
				Scene::StaticObjectFirst, persistencyScope);
			list->RemoveNonPersistentFromLinkedList(
				Scene::DynamicObjectFirst, persistencyScope);
		});
	}

	// Clear AllObjects
	if (Scene::AllObjects) {
		Scene::AllObjects->Clear();
	}

	// Clear OnScreenObjects
	if (Scene::OnScreenObjects) {
		Scene::OnScreenObjects->Clear();
	}

	// Dispose of resources in SCOPE_SCENE
	Scene::DisposeInScope(SCOPE_SCENE);

	// Clear and dispose of non-persistent objects
	Scene::RemoveNonPersistentObjects(
		&Scene::StaticObjectFirst, &Scene::StaticObjectLast, &Scene::StaticObjectCount);
	Scene::RemoveNonPersistentObjects(
		&Scene::DynamicObjectFirst, &Scene::DynamicObjectLast, &Scene::DynamicObjectCount);

	// Clear static object lists (but don't delete them)
	if (Scene::StaticObjectLists) {
		Scene::StaticObjectLists->Clear();
	}

	// Clear priority lists
	Scene::ClearPriorityLists();

	// Dispose of layers
	for (size_t i = 0; i < Scene::Layers.size(); i++) {
		Graphics::DeleteLayerTileBuffers(Scene::Layers[i]);
		delete Scene::Layers[i];
	}
	Scene::Layers.clear();

	// Dispose of TileConfigs
	Scene::UnloadTileCollisions();

	// Dispose of properties
	if (Scene::Properties) {
		delete Scene::Properties;
	}
	Scene::Properties = NULL;

	Scene::UnloadTilesets();
	Scene::FreePriorityLists();

	for (size_t i = 0; i < Scene::Layers.size(); i++) {
		Graphics::DeleteLayerTileBuffers(Scene::Layers[i]);
		delete Scene::Layers[i];
	}
	Scene::Layers.clear();

	Scene::Loaded = false;
}
void Scene::Prepare() {
	Scene::TileWidth = Scene::TileHeight = 16;
	Scene::EmptyTile = 0;
	Scene::PriorityPerLayer = 0;

	Scene::InitObjectListsAndRegistries();
	Scene::InitPriorityLists();

	memset(Scene::CurrentScene, '\0', sizeof Scene::CurrentScene);
}
void Scene::LoadScene(const char* sceneFilename) {
	Scene::Unload();

	// Force garbage collect
	Application::GlobalScriptManager->ResetStack();
	Application::GlobalScriptManager->ForceGarbageCollection(true);

#if 0
    MemoryPools::RunGC(MemoryPools::MEMPOOL_HASHMAP);
    MemoryPools::RunGC(MemoryPools::MEMPOOL_STRING);
    MemoryPools::RunGC(MemoryPools::MEMPOOL_SUBOBJECT);
#endif

	Scene::Prepare();

    // Clear the existing palette index lines
	memset(Graphics::PaletteIndexLines, 0, sizeof(Graphics::PaletteIndexLines));
	Graphics::PaletteIndexLinesUpdated = true;
	Graphics::UsePaletteIndexLines = false;

	if (sceneFilename == nullptr || sceneFilename[0] == '\0') {
		return;
	}

	char* filename = StringUtils::NormalizePath(sceneFilename);
	size_t filenameLength = strlen(filename);
	if (filenameLength >= MAX_RESOURCE_PATH_LENGTH) {
		Log::Print(Log::LOG_ERROR,
			"Path '%s' is too long! (%d bytes, maximum is %d)",
			filename,
			filenameLength,
			MAX_RESOURCE_PATH_LENGTH);
		Memory::Free(filename);
		return;
	}

	StringUtils::Copy(Scene::CurrentScene, filename, sizeof Scene::CurrentScene);

	if (SceneInfo::IsEntryValid(Scene::ActiveCategory, Scene::CurrentSceneInList)) {
		StringUtils::Copy(Scene::PreviousResourceFolder, Scene::CurrentResourceFolder, sizeof Scene::PreviousResourceFolder);

		std::string nextResourceFolder = SceneInfo::GetResourceFolder(Scene::ActiveCategory, Scene::CurrentSceneInList);
		if (!nextResourceFolder.empty()) {
			StringUtils::Copy(Scene::CurrentResourceFolder, nextResourceFolder.c_str(), sizeof Scene::CurrentResourceFolder);
		}
		else {
			Scene::CurrentResourceFolder[0] = '\0';
		}
	}

	if (strcmp(Scene::PreviousResourceFolder, Scene::CurrentResourceFolder)) {
		Scene::DisposeInScope(SCOPE_GROUP);
	}

	Scene::Filter = SceneInfo::GetFilter(Scene::ActiveCategory, Scene::CurrentSceneInList);

	Scene::ReadSceneFile(filename);

	Memory::Free(filename);
}
void Scene::ReadSceneFile(const char* filename) {
	Log::Print(Log::LOG_INFO, "Starting scene \"%s\"...", filename);

	// Get parent path of scene filename
	// TODO: Just move this to the functions that actually read the scene file?
	char pathParent[MAX_RESOURCE_PATH_LENGTH];
	const char* sep = strrchr(filename, '/');
	if (sep != nullptr) {
		size_t length = (sep - filename) + 1;
		memcpy(pathParent, filename, length);
		pathParent[length] = '\0';
	}
	else {
		pathParent[0] = '\0';
	}

	Scene::SceneType = SCENETYPE_NONE;

	Stream* r = ResourceStream::New(filename);
	if (r) {
		// Guess from the header first
		Uint32 magic = r->ReadUInt32();

		if (magic == HatchSceneReader::Magic) {
			r->Seek(0);
			HatchSceneReader::Read(r, pathParent);
		}
		else if (magic == RSDKSceneReader::Magic) {
			r->Seek(0);
			RSDKSceneReader::Read(r, pathParent);
		}
		else {
			r->Close();

			// Guess from the filename
			if (StringUtils::StrCaseStr(filename, ".bin")) {
				RSDKSceneReader::Read(filename, pathParent);
			}
			else if (StringUtils::StrCaseStr(filename, ".hscn")) {
				HatchSceneReader::Read(filename, pathParent);
			}
			else {
				TiledMapReader::Read(filename, pathParent);
			}
		}

		InitTileCollisions();
		SetInfoFromCurrentID();

		if (SceneInfo::IsEntryValid(ActiveCategory, CurrentSceneInList)) {
			std::string cfgFilename = SceneInfo::GetTileConfigFilename(
				ActiveCategory, CurrentSceneInList);
			Scene::LoadTileCollisions(cfgFilename.c_str(), 0);
		}
	}
	else {
		Log::Print(Log::LOG_ERROR, "Couldn't open file '%s'!", filename);
	}
}

bool Scene::ChangeFromPath(const char* path, int filter) {
	for (size_t i = 0; i < SceneInfo::Categories.size(); i++) {
		SceneListCategory& category = SceneInfo::Categories[i];

		for (size_t j = 0; j < category.Entries.size(); j++) {
			SceneListEntry& scene = category.Entries[j];

			if (!strcmp(path, SceneInfo::GetFilename(i, j).c_str())) {
				if (filter != -1 && !(scene.Filter & filter)) {
					continue;
				}

				Scene::SetCurrent(category.Name, scene.Name);
				return true;
			}
		}
	}

	return false;
}

void Scene::ProcessSceneTimer() {
	if (Scene::TimeEnabled) {
		Scene::TimeCounter += 100;

		if (Scene::TimeCounter >= 6000) {
			Scene::TimeCounter -= 6025;

			Scene::Seconds++;
			if (Scene::Seconds >= 60) {
				Scene::Seconds = 0;

				Scene::Minutes++;
				if (Scene::Minutes >= 60) {
					Scene::Minutes = 0;
				}
			}
		}

		Scene::Milliseconds = Scene::TimeCounter / 60; // Refresh rate
	}
}

// Spawns an object using a given list.
// Entity spawning flow:
// - Scene::SpawnObject calls Spawn() on the object list (see Scene::NewObjectList)
// - If SCRIPTABLE_ENTITY is defined:
//   - Call ScriptEntity::SpawnNamed:
//     - Call Entity::SpawnNamed:
//       - If there is a spawn function for a native entity, call it:
//         - Construct the entity
//         - Call ScriptEntity::SpawnForClass (see below for what it does)
//     - If it returns nullptr, call ScriptEntity::SpawnForClass:
//       - Get the ObjClass
//       - Call NewEntity()
//       - Call Link()
//  - else, call Entity::SpawnNamed:
//    - If there is a spawn function:
//      - Call it, and return the entity
//    - else, return nullptr
Entity* Scene::SpawnObject(ObjectList* list, float x, float y) {
	Entity* entity = list->Spawn(Application::GlobalScriptManager);
	if (!entity) {
		char error[128];
		snprintf(error,
			sizeof error,
			"Could not spawn object of class \"%s\"!",
			list->ObjectName);
		throw std::runtime_error(std::string(error));
	}

	entity->X = x;
	entity->Y = y;
	entity->InitialX = x;
	entity->InitialY = y;
	entity->List = list;

	return entity;
}

// Finds an object list through its name, and attempts to spawn one.
Entity* Scene::SpawnObject(const char* objectName, float x, float y) {
	ObjectList* objectList = Scene::GetObjectList(objectName);
	if (!objectList) {
		char error[128];
		snprintf(error, sizeof error, "Object class \"%s\" does not exist.", objectName);
		throw std::runtime_error(std::string(error));
	}

	return Scene::SpawnObject(objectList, x, y);
}

// Non-throwing version of SpawnObject(objectList, x, y)
Entity* Scene::TrySpawnObject(ObjectList* list, float x, float y) {
	try {
		return Scene::SpawnObject(list, x, y);
	} catch (const std::runtime_error&) {
		return nullptr;
	}
}

// Non-throwing version of SpawnObject(objectName, x, y)
Entity* Scene::TrySpawnObject(const char* objectName, float x, float y) {
	try {
		return Scene::SpawnObject(objectName, x, y);
	} catch (const std::runtime_error&) {
		return nullptr;
	}
}

ObjectList* Scene::NewObjectList(const char* objectName) {
#ifdef SCRIPTABLE_ENTITY
	ScriptManager* manager = Application::GlobalScriptManager;

	// Load the bytecode for this class if it exists
	if (manager->ClassExists(objectName) && !manager->IsClassLoaded(objectName)) {
		manager->LoadObjectClass(&manager->Threads[0], objectName);
	}

	// The above must have loaded the given scripted class if there is one.
	// If there is still no class, then it doesn't exist natively or script-side.
	if (!manager->GetObjectClass(objectName)) {
		return nullptr;
	}
#endif

	ObjectList* objectList = new (std::nothrow) ObjectList(objectName);
	if (!objectList) {
		return nullptr;
	}

#ifdef SCRIPTABLE_ENTITY
	objectList->SpawnFunction = ScriptEntity::SpawnNamed;
#else
	objectList->SpawnFunction = Entity::SpawnNamed;
#endif

	return objectList;
}
void Scene::AddStaticClass() {
	ScriptManager* manager = Application::GlobalScriptManager;
	if (StaticObject != nullptr || !manager->ClassExists("Static")) {
		return;
	}

	StaticObjectList = Scene::NewObjectList("Static");
	if (!StaticObjectList) {
		return;
	}

	Entity* obj = StaticObjectList->Spawn(manager);
	if (obj) {
		obj->X = 0.0f;
		obj->Y = 0.0f;
		obj->InitialX = obj->X;
		obj->InitialY = obj->Y;
		obj->List = StaticObjectList;
		obj->Persistence = Persistence_GAME;

		manager->Globals->Put("global", OBJECT_VAL(((ScriptEntity*)obj)->Instance));
	}

	StaticObject = obj;
}
void Scene::CallGameStart() {
	ObjClass* klass = Application::GlobalScriptManager->GetGlobalClass("Application");
	if (Application::GlobalScriptManager->CallStaticClassFunction(klass, "OnGameStart")) {
		return;
	}

	if (StaticObject) {
		StaticObject->GameStart();
	}
}
ObjectList* Scene::GetObjectList(const char* objectName, bool callListLoadFunction) {
	Uint32 objectNameHash = Scene::ObjectLists->HashFunction(objectName, strlen(objectName));

	ObjectList* objectList;
	if (Scene::ObjectLists->Exists(objectNameHash)) {
		objectList = Scene::ObjectLists->Get(objectNameHash);
	}
	else {
		objectList = Scene::NewObjectList(objectName);
		if (!objectList) {
			return nullptr;
		}

		Scene::ObjectLists->Put(objectNameHash, objectList);

		if (callListLoadFunction) {
			Application::GlobalScriptManager->CallGlobalFunction(objectList->LoadFunctionName.c_str());
		}
	}

	return objectList;
}
ObjectList* Scene::GetObjectList(const char* objectName) {
	return GetObjectList(objectName, true);
}
ObjectList* Scene::GetStaticObjectList(const char* objectName) {
	ObjectList* objectList;

	if (Scene::StaticObjectLists->Exists(objectName)) {
		objectList = Scene::StaticObjectLists->Get(objectName);
	}
	else if (Scene::ObjectLists->Exists(objectName)) {
		// There isn't a static object list with this name, but
		// we can check if there's a regular one. If so, we
		// just use it, and then put it in the static object
		// list hash map. This is all so that object
		// persistency can work.
		objectList = Scene::ObjectLists->Get(objectName);
		Scene::StaticObjectLists->Put(objectName, objectList);
	}
	else {
		// Create a new object list
		objectList = Scene::NewObjectList(objectName);
		if (objectList) {
			Scene::StaticObjectLists->Put(objectName, objectList);
			Scene::ObjectLists->Put(objectName, objectList);
		}
	}

	return objectList;
}
void Scene::SpawnStaticObject(const char* objectName) {
	ObjectList* objectList = Scene::GetObjectList(objectName, false);
	if (!objectList) {
		return;
	}

	Entity* obj = Scene::SpawnObject(objectList, 0.0f, 0.0f);
	if (obj) {
		Scene::AddStatic(objectList, obj);
	}
}
void Scene::AddManagers() {
	Scene::SpawnStaticObject("WindowManager");
	Scene::SpawnStaticObject("InputManager");
	Scene::SpawnStaticObject("FadeManager");
}
std::vector<ObjectList*> Scene::GetObjectListPerformance() {
	std::vector<ObjectList*> ListList;

	if (ObjectLists) {
		ObjectLists->WithAll([&ListList](Uint32, ObjectList* list) -> void {
			if ((list->Performance.Update.AverageTime > 0.0 &&
				    list->Performance.Update.AverageItemCount > 0) ||
				(list->Performance.Render.AverageTime > 0.0 &&
					list->Performance.Render.AverageItemCount > 0)) {
				ListList.push_back(list);
			}
		});
		std::sort(
			ListList.begin(), ListList.end(), [](ObjectList* a, ObjectList* b) -> bool {
				ObjectListPerformanceStats& updatePerfA = a->Performance.Update;
				ObjectListPerformanceStats& updatePerfB = b->Performance.Update;
				ObjectListPerformanceStats& renderPerfA = a->Performance.Render;
				ObjectListPerformanceStats& renderPerfB = b->Performance.Render;
				return updatePerfA.AverageTime * updatePerfA.AverageItemCount +
					renderPerfA.AverageTime * renderPerfA.AverageItemCount >
					updatePerfB.AverageTime * updatePerfB.AverageItemCount +
					renderPerfB.AverageTime * renderPerfB.AverageItemCount;
			});
	}

	return ListList;
}

void Scene::AddLayer(SceneLayer* layer) {
	Scene::Layers.push_back(layer);
}

void Scene::InitPriorityLists() {
	if (Scene::PriorityLists) {
		Scene::FreePriorityLists();
		Scene::PriorityPerLayer = BASE_PRIORITY_PER_LAYER;
	}

	Scene::PriorityLists = (DrawGroupList**)Memory::TrackedCalloc(
		"Scene::PriorityLists", Scene::PriorityPerLayer, sizeof(DrawGroupList*));
	if (Scene::PriorityLists == nullptr) {
		Error::Fatal("Couldn't allocate Scene::PriorityLists!");
	}
}
void Scene::FreePriorityLists() {
	if (Scene::PriorityLists) {
		for (int i = 0; i < Scene::PriorityPerLayer; i++) {
			if (Scene::PriorityLists[i]) {
				delete Scene::PriorityLists[i];
			}
		}

		Memory::Free(Scene::PriorityLists);
	}

	Scene::PriorityLists = nullptr;
	Scene::PriorityPerLayer = 0;
}
void Scene::SetPriorityPerLayer(int count) {
	if (count < 1) {
		count = 1;
	}
	else if (count >= MAX_PRIORITY_PER_LAYER) {
		count = MAX_PRIORITY_PER_LAYER - 1;
	}

	int currentCount = Scene::PriorityPerLayer;
	if (count == currentCount) {
		return;
	}

	if (count < currentCount) {
		for (int i = count; i < currentCount; i++) {
			DrawGroupList* drawGroupList = Scene::PriorityLists[i];
			if (!drawGroupList) {
				continue;
			}

			for (Entity* ent : *drawGroupList->Entities) {
				if (ent->Priority == i) {
					// Force the entity to be placed in a draw group next Update()
					ent->PriorityListIndex = -1;
				}
			}

			delete drawGroupList;
		}
	}

	Scene::PriorityPerLayer = count;
	Scene::PriorityLists = (DrawGroupList**)Memory::Realloc(
		Scene::PriorityLists, Scene::PriorityPerLayer * sizeof(DrawGroupList*));

	if (!Scene::PriorityLists) {
		Error::Fatal("Couldn't reallocate Scene::PriorityLists!");
	}

	for (int i = currentCount; i < count; i++) {
		Scene::PriorityLists[i] = nullptr;
	}
}
DrawGroupList* Scene::GetDrawGroup(int index) {
	if (index < 0 || index >= MAX_PRIORITY_PER_LAYER) {
		return nullptr;
	}

	int count = index + 1;
	if (count > Scene::PriorityPerLayer) {
		Scene::SetPriorityPerLayer(count);
	}
	else if (Scene::PriorityLists == nullptr) {
		if (count > Scene::PriorityPerLayer) {
			Scene::PriorityPerLayer = count;
		}

		Scene::InitPriorityLists();
	}

	DrawGroupList* drawGroup = Scene::PriorityLists[index];
	if (drawGroup == nullptr) {
		drawGroup = new (std::nothrow) DrawGroupList();
		if (drawGroup == nullptr) {
			Error::Fatal("Couldn't allocate draw group!");
		}

		Scene::PriorityLists[index] = drawGroup;
	}

	return drawGroup;
}
DrawGroupList* Scene::GetDrawGroupNoCheck(int index) {
	if (index < 0 || index >= Scene::PriorityPerLayer) {
		return nullptr;
	}

	return Scene::PriorityLists[index];
}

#define FLIP_COLLISION_MASK(mask) ((mask) == 0xFF ? 0xFF : ((mask) ^ 15))

void Scene::ReadRSDKTile(TileConfig* tile, Uint8* line) {
	int bufferPos = 0;

	Uint8 collisionHeights[16];
	Uint8 collisionActive[16];

	TileConfig *tileDest, *tileLast;

	// Copy collision
	memcpy(collisionHeights, &line[bufferPos], 16);
	bufferPos += 16;
	memcpy(collisionActive, &line[bufferPos], 16);
	bufferPos += 16;

	bool isCeiling;
	tile->IsCeiling = isCeiling = line[bufferPos++];
	tile->AngleTop = line[bufferPos++];
	tile->AngleLeft = line[bufferPos++];
	tile->AngleRight = line[bufferPos++];
	tile->AngleBottom = line[bufferPos++];
	tile->Behavior = line[bufferPos++];

	Uint8* col;
	// Interpret up/down collision
	if (isCeiling) {
		col = &collisionHeights[0];
		for (int c = 0; c < 16; c++) {
			if (collisionActive[c]) {
				tile->CollisionTop[c] = 0x00;
				tile->CollisionBottom[c] = *col;
			}
			else {
				tile->CollisionTop[c] = 0xFF;
				tile->CollisionBottom[c] = 0xFF;
			}
			col++;
		}

		// Left Wall rotations
		for (int c = 0; c < 16; ++c) {
			int h = 0;
			while (true) {
				if (h == 16) {
					tile->CollisionLeft[c] = 0xFF;
					break;
				}
				Uint8 m = tile->CollisionBottom[h];
				if (m != 0xFF && c <= m) {
					tile->CollisionLeft[c] = h;
					break;
				}
				else {
					++h;
					if (h <= -1) {
						break;
					}
				}
			}
		}

		// Right Wall rotations
		for (int c = 0; c < 16; ++c) {
			int h = 15;
			while (true) {
				if (h == -1) {
					tile->CollisionRight[c] = 0xFF;
					break;
				}

				Uint8 m = tile->CollisionBottom[h];
				if (m != 0xFF && c <= m) {
					tile->CollisionRight[c] = h;
					break;
				}
				else {
					--h;
					if (h >= 16) {
						break;
					}
				}
			}
		}
	}
	else {
		col = &collisionHeights[0];
		for (int c = 0; c < 16; c++) {
			if (collisionActive[c]) {
				tile->CollisionTop[c] = *col;
				tile->CollisionBottom[c] = 0x0F;
			}
			else {
				tile->CollisionTop[c] = 0xFF;
				tile->CollisionBottom[c] = 0xFF;
			}
			col++;
		}

		// Left Wall rotations
		for (int c = 0; c < 16; ++c) {
			int h = 0;
			while (true) {
				if (h == 16) {
					tile->CollisionLeft[c] = 0xFF;
					break;
				}
				Uint8 m = tile->CollisionTop[h];
				if (m != 0xFF && c >= m) {
					tile->CollisionLeft[c] = h;
					break;
				}
				else {
					++h;
					if (h <= -1) {
						break;
					}
				}
			}
		}

		// Right Wall rotations
		for (int c = 0; c < 16; ++c) {
			int h = 15;
			while (true) {
				if (h == -1) {
					tile->CollisionRight[c] = 0xFF;
					break;
				}

				Uint8 m = tile->CollisionTop[h];
				if (m != 0xFF && c >= m) {
					tile->CollisionRight[c] = h;
					break;
				}
				else {
					--h;
					if (h >= 16) {
						break;
					}
				}
			}
		}
	}

	// Flip X
	tileDest = tile + Scene::TileCount;
	tileDest->AngleTop = -tile->AngleTop;
	tileDest->AngleLeft = -tile->AngleRight;
	tileDest->AngleRight = -tile->AngleLeft;
	tileDest->AngleBottom = -tile->AngleBottom;
	for (int xD = 0, xS = 15; xD <= 15; xD++, xS--) {
		tileDest->CollisionTop[xD] = tile->CollisionTop[xS];
		tileDest->CollisionBottom[xD] = tile->CollisionBottom[xS];
		// Swaps
		tileDest->CollisionLeft[xD] = FLIP_COLLISION_MASK(tile->CollisionRight[xD]);
		tileDest->CollisionRight[xD] = FLIP_COLLISION_MASK(tile->CollisionLeft[xD]);
	}

	// Flip Y
	tileDest = tile + (Scene::TileCount << 1);
	tileDest->AngleTop = 0x80 - tile->AngleBottom;
	tileDest->AngleLeft = 0x80 - tile->AngleLeft;
	tileDest->AngleRight = 0x80 - tile->AngleRight;
	tileDest->AngleBottom = 0x80 - tile->AngleTop;
	for (int xD = 0, xS = 15; xD <= 15; xD++, xS--) {
		tileDest->CollisionLeft[xD] = tile->CollisionLeft[xS];
		tileDest->CollisionRight[xD] = tile->CollisionRight[xS];
		// Swaps
		tileDest->CollisionTop[xD] = FLIP_COLLISION_MASK(tile->CollisionBottom[xD]);
		tileDest->CollisionBottom[xD] = FLIP_COLLISION_MASK(tile->CollisionTop[xD]);
	}

	// Flip XY
	tileLast = tileDest;
	tileDest = tile + (Scene::TileCount << 1) + Scene::TileCount;
	tileDest->AngleTop = -tileLast->AngleTop;
	tileDest->AngleLeft = -tileLast->AngleRight;
	tileDest->AngleRight = -tileLast->AngleLeft;
	tileDest->AngleBottom = -tileLast->AngleBottom;
	for (int xD = 0, xS = 15; xD <= 15; xD++, xS--) {
		tileDest->CollisionTop[xD] = FLIP_COLLISION_MASK(tile->CollisionBottom[xS]);
		tileDest->CollisionLeft[xD] = FLIP_COLLISION_MASK(tile->CollisionRight[xS]);
		tileDest->CollisionRight[xD] = FLIP_COLLISION_MASK(tile->CollisionLeft[xS]);
		tileDest->CollisionBottom[xD] = FLIP_COLLISION_MASK(tile->CollisionTop[xS]);
	}
}
void Scene::LoadRSDKTileConfig(int tilesetID, Stream* tileColReader) {
	if (Scene::Tilesets[tilesetID].TileWidth != 16 ||
		Scene::Tilesets[tilesetID].TileHeight != 16) {
		Log::Print(Log::LOG_ERROR,
			"Tile size mismatch! (Expected 16x16, was %dx%d)",
			Scene::Tilesets[tilesetID].TileWidth,
			Scene::Tilesets[tilesetID].TileHeight);
		return;
	}

	Uint32 tileCount = 0x400;

	Uint8* tileData = (Uint8*)Memory::TrackedCalloc("Scene::LoadRSDKTileConfig.tileData", 1, tileCount * 2 * 0x26);
	Uint8* tileInfo = tileData;
	tileColReader->ReadCompressed(tileInfo);

	Scene::TileCfgLoaded = true;

	// Read plane A
	TileConfig* tile = &Scene::TileCfg[0][0];

	for (Uint32 i = 0; i < tileCount; i++) {
		Uint8* line = &tileInfo[i * 38];

		ReadRSDKTile(tile, line);

		tile++;
	}

	// Read plane B
	tileInfo += tileCount * 38;
	tile = &Scene::TileCfg[1][0];

	for (Uint32 i = 0; i < tileCount; i++) {
		Uint8* line = &tileInfo[i * 38];

		ReadRSDKTile(tile, line);

		tile++;
	}

	Memory::Free(tileData);
}
void Scene::LoadHCOLTileConfig(size_t tilesetID, Stream* tileColReader) {
	if (!Scene::Tilesets.size()) {
		Log::Print(Log::LOG_ERROR,
			"Cannot load tile collisions because there are no tilesets!");
		return;
	}

	if (tilesetID >= Scene::Tilesets.size()) {
		Log::Print(Log::LOG_ERROR,
			"Invalid tileset ID %d when trying to load tile collisions!",
			tilesetID);
		return;
	}

	Uint32 tileCount = tileColReader->ReadUInt32();
	Uint8 tileWidth = tileColReader->ReadByte();
	Uint8 tileHeight = tileColReader->ReadByte();
	if (tileHeight == 0) {
		tileHeight = tileWidth;
	}

	if (Scene::Tilesets[tilesetID].TileWidth != tileWidth ||
		Scene::Tilesets[tilesetID].TileHeight != tileHeight) {
		Log::Print(Log::LOG_ERROR,
			"Tile size mismatch! (Expected %dx%d, was %dx%d)",
			tileWidth,
			tileHeight,
			Scene::Tilesets[tilesetID].TileWidth,
			Scene::Tilesets[tilesetID].TileHeight);
		return;
	}

	tileColReader->ReadByte();
	tileColReader->ReadByte();
	tileColReader->ReadUInt32();

	size_t tileStart = Scene::Tilesets[tilesetID].StartTile;
	size_t numTiles = Scene::Tilesets[tilesetID].TileCount;
	size_t tilesToRead = tileCount;

	if (tileCount < numTiles - 1) {
		if (tileCount != numTiles) {
			Log::Print(Log::LOG_WARN,
				"There are less tile collisions (%d) than actual tiles! (%d)",
				tileCount,
				numTiles);
		}
		tileCount = numTiles - 1;
	}
	else if (tileCount >= numTiles) {
		if (tileCount != numTiles) {
			Log::Print(Log::LOG_WARN,
				"There are more tile collisions (%d) than actual tiles! (%d)",
				tileCount,
				numTiles);
		}
		tileCount = numTiles - 1;
	}

	if (tilesToRead >= numTiles) {
		tilesToRead = numTiles - 1;
	}

	Scene::TileCfgLoaded = true;

	// Read it now
	Uint8* collisionBuffer = (Uint8*)Memory::TrackedMalloc("Scene::LoadHCOLTileConfig.collisionBuffer", tileWidth);
	TileConfig *tile, *tileDest, *tileLast;
	TileConfig* tileBase = &Scene::TileCfg[0][tileStart];
	TileConfig* maxTile = &Scene::TileCfg[0][tileStart + tilesToRead];

	// Skip dummy tile
	tileColReader->Skip(3 + tileWidth);

	for (tile = tileBase; tile < maxTile; tile++) {
		tile->IsCeiling = tileColReader->ReadByte();
		tile->AngleTop = tileColReader->ReadByte();
		bool hasCollision = tileColReader->ReadByte();

		// Read collision
		tileColReader->ReadBytes(collisionBuffer, tileWidth);

		Uint8* col;
		// Interpret up/down collision
		if (tile->IsCeiling) {
			col = &collisionBuffer[0];
			for (int c = 0; c < tileWidth; c++) {
				if (hasCollision && *col < tileHeight) {
					tile->CollisionTop[c] = 0;
					tile->CollisionBottom[c] = tileHeight - 1 - (*col);
				}
				else {
					tile->CollisionTop[c] = tile->CollisionBottom[c] = 0xFF;
				}
				col++;
			}

			// Interpret left/right collision
			for (int y = tileHeight - 1; y >= 0; y--) {
				// Left-to-right check
				for (int x = 0; x < tileWidth; x++) {
					Uint8 data = tile->CollisionBottom[x];
					if (data != 0xFF && data >= y) {
						tile->CollisionLeft[y] = x;
						goto HCOL_COLLISION_LINE_LEFT_BOTTOMUP_FOUND;
					}
				}
				tile->CollisionLeft[y] = 0xFF;

			HCOL_COLLISION_LINE_LEFT_BOTTOMUP_FOUND:

				// Right-to-left check
				for (int x = tileWidth - 1; x >= 0; x--) {
					Uint8 data = tile->CollisionBottom[x];
					if (data != 0xFF && data >= y) {
						tile->CollisionRight[y] = x;
						goto HCOL_COLLISION_LINE_RIGHT_BOTTOMUP_FOUND;
					}
				}
				tile->CollisionRight[y] = 0xFF;

			HCOL_COLLISION_LINE_RIGHT_BOTTOMUP_FOUND:;
			}
		}
		else {
			col = &collisionBuffer[0];
			for (int c = 0; c < tileWidth; c++) {
				if (hasCollision && *col < tileHeight) {
					tile->CollisionTop[c] = *col;
					tile->CollisionBottom[c] = tileHeight - 1;
				}
				else {
					tile->CollisionTop[c] = tile->CollisionBottom[c] = 0xFF;
				}
				col++;
			}

			// Interpret left/right collision
			for (int y = 0; y < tileHeight; y++) {
				// Left-to-right check
				for (int x = 0; x < tileWidth; x++) {
					Uint8 data = tile->CollisionTop[x];
					if (data != 0xFF && data <= y) {
						tile->CollisionLeft[y] = x;
						goto HCOL_COLLISION_LINE_LEFT_TOPDOWN_FOUND;
					}
				}
				tile->CollisionLeft[y] = 0xFF;

			HCOL_COLLISION_LINE_LEFT_TOPDOWN_FOUND:

				// Right-to-left check
				for (int x = tileWidth - 1; x >= 0; x--) {
					Uint8 data = tile->CollisionTop[x];
					if (data != 0xFF && data <= y) {
						tile->CollisionRight[y] = x;
						goto HCOL_COLLISION_LINE_RIGHT_TOPDOWN_FOUND;
					}
				}
				tile->CollisionRight[y] = 0xFF;

			HCOL_COLLISION_LINE_RIGHT_TOPDOWN_FOUND:;
			}
		}

		// Interpret angles
		Uint8 angle = tile->AngleTop;
		if (angle == 0xFF) {
			tile->AngleTop = 0x00; // Top
			tile->AngleLeft = 0xC0; // Left
			tile->AngleRight = 0x40; // Right
			tile->AngleBottom = 0x80; // Bottom
		}
		else {
			if (tile->IsCeiling) {
				tile->AngleTop = 0x00;
				tile->AngleLeft = angle >= 0x81 && angle <= 0xB6 ? angle : 0xC0;
				tile->AngleRight = angle >= 0x4A && angle <= 0x7F ? angle : 0x40;
				tile->AngleBottom = angle;
			}
			else {
				tile->AngleTop = angle;
				tile->AngleLeft = angle >= 0xCA && angle <= 0xF6 ? angle : 0xC0;
				tile->AngleRight = angle >= 0x0A && angle <= 0x36 ? angle : 0x40;
				tile->AngleBottom = 0x80;
			}
		}

		// Flip X
		tileDest = tile + Scene::TileCount;
		tileDest->AngleTop = -tile->AngleTop;
		tileDest->AngleLeft = -tile->AngleRight;
		tileDest->AngleRight = -tile->AngleLeft;
		tileDest->AngleBottom = -tile->AngleBottom;
		for (int xD = 0, xS = tileWidth - 1; xD < tileWidth; xD++, xS--) {
			tileDest->CollisionTop[xD] = tile->CollisionTop[xS];
			tileDest->CollisionBottom[xD] = tile->CollisionBottom[xS];
		}
		for (int xD = 0; xD < tileHeight; xD++) {
			// Swaps
			if (tile->CollisionRight[xD] >= 0xFF) {
				tileDest->CollisionLeft[xD] = 0xFF;
			}
			else {
				tileDest->CollisionLeft[xD] =
					tileWidth - 1 - tile->CollisionRight[xD];
			}
			if (tile->CollisionLeft[xD] >= 0xFF) {
				tileDest->CollisionRight[xD] = 0xFF;
			}
			else {
				tileDest->CollisionRight[xD] =
					tileWidth - 1 - tile->CollisionLeft[xD];
			}
		}
		// Flip Y
		tileDest = tile + (Scene::TileCount << 1);
		tileDest->AngleTop = 0x80 - tile->AngleBottom;
		tileDest->AngleLeft = 0x80 - tile->AngleLeft;
		tileDest->AngleRight = 0x80 - tile->AngleRight;
		tileDest->AngleBottom = 0x80 - tile->AngleTop;
		for (int xD = 0, xS = tileWidth - 1; xD < tileWidth; xD++, xS--) {
			tileDest->CollisionLeft[xD] = tile->CollisionLeft[xS];
			tileDest->CollisionRight[xD] = tile->CollisionRight[xS];
		}
		for (int xD = 0; xD < tileHeight; xD++) {
			// Swaps
			if (tile->CollisionBottom[xD] >= 0xFF) {
				tileDest->CollisionTop[xD] = 0xFF;
			}
			else {
				tileDest->CollisionTop[xD] =
					tileHeight - 1 - tile->CollisionBottom[xD];
			}
			if (tile->CollisionTop[xD] >= 0xFF) {
				tileDest->CollisionBottom[xD] = 0xFF;
			}
			else {
				tileDest->CollisionBottom[xD] =
					tileHeight - 1 - tile->CollisionTop[xD];
			}
		}
		// Flip XY
		tileLast = tileDest;
		tileDest = tile + (Scene::TileCount << 1) + Scene::TileCount;
		tileDest->AngleTop = -tileLast->AngleTop;
		tileDest->AngleLeft = -tileLast->AngleRight;
		tileDest->AngleRight = -tileLast->AngleLeft;
		tileDest->AngleBottom = -tileLast->AngleBottom;
		for (int xD = 0, xS = tileWidth - 1; xD < tileWidth; xD++, xS--) {
			if (tile->CollisionBottom[xS] >= 0xFF) {
				tileDest->CollisionTop[xD] = 0xFF;
			}
			else {
				tileDest->CollisionTop[xD] =
					tileHeight - 1 - tile->CollisionBottom[xS];
			}
			if (tile->CollisionTop[xS] >= 0xFF) {
				tileDest->CollisionBottom[xD] = 0xFF;
			}
			else {
				tileDest->CollisionBottom[xD] =
					tileHeight - 1 - tile->CollisionTop[xS];
			}
		}
		for (int xD = 0, xS = tileHeight - 1; xD < tileHeight; xD++, xS--) {
			if (tile->CollisionRight[xS] >= 0xFF) {
				tileDest->CollisionLeft[xD] = 0xFF;
			}
			else {
				tileDest->CollisionLeft[xD] =
					tileWidth - 1 - tile->CollisionRight[xS];
			}
			if (tile->CollisionLeft[xS] >= 0xFF) {
				tileDest->CollisionRight[xD] = 0xFF;
			}
			else {
				tileDest->CollisionRight[xD] =
					tileWidth - 1 - tile->CollisionLeft[xS];
			}
		}
	}

	// Copy over to the other planes
	for (size_t i = 1; i < Scene::TileCfg.size(); i++) {
		TileConfig* cfgA = &Scene::TileCfg[0][tileStart];
		TileConfig* cfgB = &Scene::TileCfg[i][tileStart];
		for (size_t j = 0; j < 4; j++) {
			memcpy(cfgB, cfgA, tileCount * sizeof(TileConfig));
			cfgA += Scene::TileCount;
			cfgB += Scene::TileCount;
		}
	}

	Memory::Free(collisionBuffer);
}
void Scene::InitTileCollisions() {
	if (Scene::TileCount == 0) {
		size_t tileCount = 0x400;

		if (Scene::TileSpriteInfos.size()) {
			tileCount = Scene::TileSpriteInfos.size();
		}

		Scene::TileCount = tileCount;
	}

	Scene::BaseTileCount = Scene::TileCount;
	Scene::BaseTilesetCount = Scene::Tilesets.size();

	// multiplied by 4: For all combinations of tile flipping
	size_t totalTileVariantCount = Scene::TileCount << 2;

	TileConfig* tileCfgA = (TileConfig*)Memory::TrackedCalloc(
		"Scene::TileCfgA", totalTileVariantCount, sizeof(TileConfig));
	TileConfig* tileCfgB = (TileConfig*)Memory::TrackedCalloc(
		"Scene::TileCfgB", totalTileVariantCount, sizeof(TileConfig));

	ClearTileCollisions(tileCfgA, totalTileVariantCount);

	memcpy(tileCfgB, tileCfgA, totalTileVariantCount * sizeof(TileConfig));

	Scene::TileCfg.push_back(tileCfgA);
	Scene::TileCfg.push_back(tileCfgB);
}
void Scene::ClearTileCollisions(TileConfig* cfg, size_t numTiles) {
	for (size_t i = 0; i < numTiles; i++) {
		TileConfig* tile = &cfg[i];
		memset(tile->CollisionTop, Scene::TileHeight, TILE_SIZE_MAX);
		memset(tile->CollisionBottom, Scene::TileHeight, TILE_SIZE_MAX);
		memset(tile->CollisionLeft, Scene::TileWidth, TILE_SIZE_MAX);
		memset(tile->CollisionRight, Scene::TileWidth, TILE_SIZE_MAX);
	}
}
void Scene::SetTileGraphics(ISprite* sprite, int animation, int frame, int tileID) {
	AnimFrame* animFrame = &sprite->Animations[animation].Frames[frame];
	if (animFrame->SheetNumber >= sprite->SpritesheetFilenames.size()) {
		return;
	}

	Scene::SetTileGraphics(sprite->SpritesheetFilenames[animFrame->SheetNumber].c_str(), tileID, animFrame->X, animFrame->Y, animFrame->Width, animFrame->Height);
}
void Scene::SetTileGraphics(const char* sheetFilename, int tileID, int srcX, int srcY, int width, int height) {
	int cols = (width + Scene::TileWidth - 1) / Scene::TileWidth;
	int rows = (height + Scene::TileHeight - 1) / Scene::TileHeight;
	for (int y = 0; y < rows; y++) {
		for (int x = 0; x < cols; x++) {
			int id = tileID + (y * cols) + x;
			if (id < 0 || (size_t)id >= Scene::TileSpriteInfos.size()) {
				continue;
			}

			Tileset* tileset = Scene::GetTileset(id);
			if (!tileset || !tileset->Sprite) {
				continue;
			}

			ISprite* tileSprite = tileset->Sprite;
			char nameBuf[16];
			snprintf(nameBuf, sizeof(nameBuf), "%d", id);
			int animID = tileSprite->FindAnimation(nameBuf);
			if (animID == -1) {
				tileSprite->AddAnimation(nameBuf, 1, 0);
				animID = (int)tileSprite->Animations.size() - 1;
			}

			int sheetID = (int)tileSprite->FindOrAddSpriteSheet(sheetFilename);
			tileSprite->RemoveFrames(animID);
			tileSprite->AddFrame(animID, 0, srcX + (x * Scene::TileWidth), srcY + (y * Scene::TileHeight), Scene::TileWidth, Scene::TileHeight, -Scene::TileWidth / 2, -Scene::TileHeight / 2, 0, sheetID);
			tileset->AnimatorMap.erase(id);

			TileSpriteInfo* info = &Scene::TileSpriteInfos[id];
			if (!info->IsAnimated) {
				info->IsAnimated = true;
				Scene::RefreshTileAnimations = true;
			}

			info->Sprite = tileSprite;
			info->AnimationIndex = animID;
			info->FrameIndex = 0;
		}
	}

	Scene::RefreshTileSprites = true;
}
bool Scene::AddTileset(char* path) {
	ISprite* tileSprite = new ISprite();
	Texture* spriteSheet = tileSprite->AddSpriteSheet(path);
	if (!spriteSheet) {
		delete tileSprite;
		return false;
	}

	int cols = spriteSheet->Width / Scene::TileWidth;
	int rows = spriteSheet->Height / Scene::TileHeight;

	tileSprite->ReserveAnimationCount(1);
	tileSprite->AddAnimation("TileSprite", 0, 0, cols * rows);

	Tileset sceneTileset(tileSprite,
		Scene::TileWidth,
		Scene::TileHeight,
		0,
		Scene::TileSpriteInfos.size(),
		cols * rows,
		path);
	Scene::Tilesets.push_back(sceneTileset);

	// Add tiles
	TileSpriteInfo info;
	for (int i = 0; i < cols * rows; i++) {
		info.Sprite = tileSprite;
		info.AnimationIndex = 0;
		info.FrameIndex = (int)tileSprite->Animations[0].Frames.size();
		info.TilesetID = Scene::Tilesets.size() - 1;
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

	Scene::SetTileCount(Scene::TileCount + (cols * rows));

	// Remake layer tile buffers
	if (Graphics::LayerTileBufferingEnabled) {
		for (int l = 0; l < (int)Layers.size(); l++) {
			if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
				continue;
			}

			TileLayer* layer = (TileLayer*)Layers[l];
			if (layer->UsingTileBuffers) {
				layer->RemakeTileBuffers = true;
			}
		}
	}

	return true;
}
void Scene::SetTileCount(size_t tileCount) {
	size_t copyCount = (tileCount > Scene::TileCount) ? Scene::TileCount : tileCount;
	size_t copySize = copyCount * sizeof(TileConfig);
	size_t totalTileVariantCount = tileCount << 2;

	TileConfig* backup = nullptr;
	if (copySize) {
		backup = (TileConfig*)Memory::TrackedMalloc("Scene::SetTileCount.backup", copySize * 4);
	}

	for (size_t i = 0; i < Scene::TileCfg.size(); i++) {
		if (backup) {
			for (size_t v = 0; v < 4; v++) {
				memcpy(backup + (copyCount * v), Scene::TileCfg[i] + (Scene::TileCount * v), copySize);
			}
		}

		Scene::TileCfg[i] = (TileConfig*)Memory::Realloc(Scene::TileCfg[i], totalTileVariantCount * sizeof(TileConfig));

		TileConfig* destCfg = Scene::TileCfg[i];

		ClearTileCollisions(destCfg, totalTileVariantCount);

		if (backup) {
			for (size_t v = 0; v < 4; v++) {
				memcpy(destCfg + (tileCount * v), backup + (copyCount * v), copySize);
			}
		}
	}

	if (backup) {
		Memory::Free(backup);
	}

	Scene::TileCount = tileCount;
}
void Scene::LoadTileCollisions(const char* filename, size_t tilesetID) {
	if (tilesetID >= Scene::Tilesets.size()) {
		Log::Print(Log::LOG_ERROR,
			"Tileset %zu out of range for loading \"%s\" collisions! (Size: %zu)",
			tilesetID,
			filename,
			Scene::Tilesets.size());
		return;
	}

	if (!ResourceManager::ResourceExists(filename)) {
		Log::Print(Log::LOG_WARN, "Could not find tile collision file \"%s\"!", filename);
		return;
	}

	Stream* tileColReader = ResourceStream::New(filename);
	if (!tileColReader) {
		Log::Print(Log::LOG_ERROR, "Could not load tile collision file \"%s\"!", filename);
		return;
	}

	Uint32 magic = tileColReader->ReadUInt32();
	// RSDK TileConfig
	if (magic == 0x004C4954U) {
		Scene::LoadRSDKTileConfig(tilesetID, tileColReader);
	}
	// HCOL TileConfig
	else if (magic == 0x4C4F4354U) {
		Scene::LoadHCOLTileConfig(tilesetID, tileColReader);
	}
	else {
		Log::Print(Log::LOG_ERROR, "Unknown tile collision format! (%X)", magic);
	}

	tileColReader->Close();
}
void Scene::UnloadTileCollisions() {
	for (size_t i = 0; i < Scene::TileCfg.size(); i++) {
		Memory::Free(Scene::TileCfg[i]);
	}

	Scene::TileCfg.clear();
	Scene::TileCfgLoaded = false;
	Scene::TileCount = 0;
}

// Resource Management
// return true if we found it in the list
bool Scene::GetResourceListSpace(vector<ResourceType*>* list,
	ResourceType* resource,
	size_t& index,
	bool& foundEmpty) {
	foundEmpty = false;
	index = list->size();
	for (size_t i = 0, listSz = list->size(); i < listSz; i++) {
		if (!(*list)[i]) {
			if (!foundEmpty) {
				foundEmpty = true;
				index = i;
			}
			continue;
		}
		if ((*list)[i]->FilenameHash == resource->FilenameHash) {
			index = i;
			delete resource;
			return true;
		}
	}
	return false;
}

bool Scene::GetResource(vector<ResourceType*>* list, ResourceType* resource, size_t& index) {
	bool foundEmpty = false;
	if (GetResourceListSpace(list, resource, index, foundEmpty)) {
		return true;
	}
	else if (foundEmpty) {
		(*list)[index] = resource;
	}
	else {
		list->push_back(resource);
	}
	return false;
}

int Scene::LoadSpriteResource(const char* filename, int unloadPolicy) {
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::SpriteList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	resource->AsSprite = new (std::nothrow) ISprite(filename);
	if (resource->AsSprite->LoadFailed) {
		delete resource->AsSprite;
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	return (int)index;
}
int Scene::LoadImageResource(const char* filename, int unloadPolicy) {
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::ImageList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	resource->AsImage = new (std::nothrow) Image(filename);
	if (!resource->AsImage->TexturePtr) {
		delete resource->AsImage;
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	resource->AsImage->ID = (int)index;

	return (int)index;
}
int Scene::AddImageResource(Image* image, const char* filename, int unloadPolicy) {
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::ImageList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	resource->AsImage = image;

	return (int)index;
}
int Scene::LoadModelResource(const char* filename, int unloadPolicy) {
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::ModelList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	resource->AsModel = new (std::nothrow) IModel(filename);
	if (resource->AsModel->LoadFailed) {
		delete resource->AsModel;
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	return (int)index;
}
int Scene::LoadMusicResource(const char* filename, int unloadPolicy) {
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::MusicList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	resource->AsMusic = new (std::nothrow) ISound(filename);
	if (resource->AsMusic->LoadFailed) {
		delete resource->AsMusic;
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	return (int)index;
}
int Scene::LoadSoundResource(const char* filename, int unloadPolicy) {
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::SoundList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	resource->AsSound = new (std::nothrow) ISound(filename);
	if (resource->AsSound->LoadFailed) {
		delete resource->AsSound;
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	return (int)index;
}
int Scene::LoadVideoResource(const char* filename, int unloadPolicy) {
#ifdef USING_FFMPEG
	ResourceType* resource = new (std::nothrow) ResourceType();
	resource->FilenameHash = CRC32::EncryptString(filename);
	resource->UnloadPolicy = unloadPolicy;

	size_t index = 0;
	vector<ResourceType*>* list = &Scene::MediaList;
	if (Scene::GetResource(list, resource, index)) {
		return (int)index;
	}

	Texture* VideoTexture = NULL;
	MediaSource* Source = NULL;
	MediaPlayer* Player = NULL;

	Stream* stream = ResourceStream::New(filename);
	if (!stream) {
		Log::Print(Log::LOG_ERROR, "Couldn't open file '%s'!", filename);
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	Source = MediaSource::CreateSourceFromStream(stream);
	if (!Source) {
		delete resource;
		stream->Close();
		(*list)[index] = NULL;
		return -1;
	}

	Player = MediaPlayer::Create(Source,
		Source->GetBestStream(MediaSource::STREAMTYPE_VIDEO),
		Source->GetBestStream(MediaSource::STREAMTYPE_AUDIO),
		Source->GetBestStream(MediaSource::STREAMTYPE_SUBTITLE),
		Scene::Views[0].Width,
		Scene::Views[0].Height);
	if (!Player) {
		Source->Close();
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	PlayerInfo playerInfo;
	Player->GetInfo(&playerInfo);
	VideoTexture = Graphics::CreateTexture(playerInfo.Video.Output.Format,
		TextureAccess_STREAMING,
		playerInfo.Video.Output.Width,
		playerInfo.Video.Output.Height);
	if (!VideoTexture) {
		Player->Close();
		Source->Close();
		delete resource;
		(*list)[index] = NULL;
		return -1;
	}

	if (Player->GetVideoStream() > -1) {
		Log::Print(Log::LOG_WARN, "VIDEO STREAM:");
		Log::Print(Log::LOG_INFO,
			"    Resolution:  %d x %d",
			playerInfo.Video.Output.Width,
			playerInfo.Video.Output.Height);
	}
	if (Player->GetAudioStream() > -1) {
		Log::Print(Log::LOG_WARN, "AUDIO STREAM:");
		Log::Print(
			Log::LOG_INFO, "    Sample Rate: %d", playerInfo.Audio.Output.SampleRate);
		Log::Print(Log::LOG_INFO,
			"    Bit Depth:   %d-bit",
			playerInfo.Audio.Output.Format & 0xFF);
		Log::Print(Log::LOG_INFO, "    Channels:    %d", playerInfo.Audio.Output.Channels);
	}

	MediaBag* newMediaBag = new (std::nothrow) MediaBag;
	newMediaBag->Source = Source;
	newMediaBag->Player = Player;
	newMediaBag->VideoTexture = VideoTexture;

	resource->AsMedia = newMediaBag;
	return (int)index;
#else
	return -1;
#endif
}

ResourceType* Scene::GetSpriteResource(int index) {
	if (index < 0 || index >= (int)Scene::SpriteList.size()) {
		return NULL;
	}

	if (!Scene::SpriteList[index]) {
		return NULL;
	}

	return Scene::SpriteList[index];
}
ResourceType* Scene::GetImageResource(int index) {
	if (index < 0 || index >= (int)Scene::ImageList.size()) {
		return NULL;
	}

	if (!Scene::ImageList[index]) {
		return NULL;
	}

	return Scene::ImageList[index];
}

void Scene::DisposeInScope(Uint32 scope) {
	// Models
	for (size_t i = 0, i_sz = Scene::ModelList.size(); i < i_sz; i++) {
		if (!Scene::ModelList[i]) {
			continue;
		}
		if (Scene::ModelList[i]->UnloadPolicy != scope) {
			continue;
		}

		delete Scene::ModelList[i]->AsModel;
		delete Scene::ModelList[i];
		Scene::ModelList[i] = NULL;
	}
	// Images
	for (size_t i = 0, i_sz = Scene::ImageList.size(); i < i_sz; i++) {
		if (!Scene::ImageList[i]) {
			continue;
		}
		if (Scene::ImageList[i]->UnloadPolicy != scope) {
			continue;
		}
		if (Scene::ImageList[i]->AsImage->References > 1) {
			continue;
		}

		delete Scene::ImageList[i]->AsImage;
		delete Scene::ImageList[i];
		Scene::ImageList[i] = NULL;
	}
	// Sprites
	for (size_t i = 0, i_sz = Scene::SpriteList.size(); i < i_sz; i++) {
		if (!Scene::SpriteList[i]) {
			continue;
		}
		if (Scene::SpriteList[i]->UnloadPolicy != scope) {
			continue;
		}

		delete Scene::SpriteList[i]->AsSprite;
		delete Scene::SpriteList[i];
		Scene::SpriteList[i] = NULL;
	}
	// Sounds
	for (size_t i = 0, i_sz = Scene::SoundList.size(); i < i_sz; i++) {
		if (!Scene::SoundList[i]) {
			continue;
		}
		if (Scene::SoundList[i]->UnloadPolicy != scope) {
			continue;
		}

		AudioManager::AudioRemove(Scene::SoundList[i]->AsSound);

		Scene::SoundList[i]->AsSound->Dispose();
		delete Scene::SoundList[i]->AsSound;
		delete Scene::SoundList[i];
		Scene::SoundList[i] = NULL;
	}
	// Music
	for (size_t i = 0, i_sz = Scene::MusicList.size(); i < i_sz; i++) {
		if (!Scene::MusicList[i]) {
			continue;
		}
		if (Scene::MusicList[i]->UnloadPolicy != scope) {
			continue;
		}

		AudioManager::RemoveMusic(Scene::MusicList[i]->AsMusic);

		Scene::MusicList[i]->AsMusic->Dispose();
		delete Scene::MusicList[i]->AsMusic;
		delete Scene::MusicList[i];
		Scene::MusicList[i] = NULL;
	}
	// Media
	AudioManager::Lock();
	for (size_t i = 0, i_sz = Scene::MediaList.size(); i < i_sz; i++) {
		if (!Scene::MediaList[i]) {
			continue;
		}
		if (Scene::MediaList[i]->UnloadPolicy != scope) {
			continue;
		}

#ifdef USING_FFMPEG
		Scene::MediaList[i]->AsMedia->Player->Close();
		Scene::MediaList[i]->AsMedia->Source->Close();
#endif
		delete Scene::MediaList[i]->AsMedia;

		delete Scene::MediaList[i];
		Scene::MediaList[i] = NULL;
	}
	AudioManager::Unlock();
	// Animators
	for (size_t i = 0, i_sz = Scene::AnimatorList.size(); i < i_sz; i++) {
		if (!Scene::AnimatorList[i]) {
			continue;
		}
		if (Scene::AnimatorList[i]->UnloadPolicy != scope) {
			continue;
		}

		delete Scene::AnimatorList[i];
		Scene::AnimatorList[i] = NULL;
	}
}
void Scene::Dispose() {
	Graphics::UnloadData();

	for (int i = 0; i < MAX_SCENE_VIEWS; i++) {
		if (Scene::Views[i].DrawTarget) {
			Graphics::DisposeTexture(Scene::Views[i].DrawTarget);
			Scene::Views[i].DrawTarget = NULL;
		}

		if (Scene::Views[i].ProjectionMatrix) {
			delete Scene::Views[i].ProjectionMatrix;
			Scene::Views[i].ProjectionMatrix = NULL;
		}

		if (Scene::Views[i].ViewMatrix) {
			delete Scene::Views[i].ViewMatrix;
			Scene::Views[i].ViewMatrix = NULL;
		}

		if (Scene::Views[i].UseStencil) {
			Scene::Views[i].DeleteStencil();
			Scene::Views[i].UseStencil = false;
		}
	}

	Scene::DisposeInScope(SCOPE_SCENE);
	Scene::DisposeInScope(SCOPE_GROUP);
	Scene::DisposeInScope(SCOPE_GAME);
	// Dispose of all resources
	Scene::ImageList.clear();
	Scene::SpriteList.clear();
	Scene::SoundList.clear();
	Scene::MusicList.clear();
	Scene::ModelList.clear();
	Scene::MediaList.clear();
	Scene::AnimatorList.clear();

	// Dispose of StaticObject
	if (StaticObject) {
		StaticObject->Active = false;
		StaticObject->Removed = true;
		StaticObject = NULL;
	}

	// Dispose and clear Static objects
	Scene::DeleteObjects(
		&Scene::StaticObjectFirst, &Scene::StaticObjectLast, &Scene::StaticObjectCount);

	// Dispose and clear Dynamic objects
	Scene::DeleteObjects(
		&Scene::DynamicObjectFirst, &Scene::DynamicObjectLast, &Scene::DynamicObjectCount);

	// Initialize the list that contains all of the scene's objects
	// (they have already been removed from it before this)
	Scene::ObjectCount = 0;
	Scene::ObjectFirst = NULL;
	Scene::ObjectLast = NULL;

	// Free Priority Lists
	Scene::FreePriorityLists();

	for (size_t i = 0; i < Scene::Layers.size(); i++) {
		Graphics::DeleteLayerTileBuffers(Scene::Layers[i]);
		delete Scene::Layers[i];
	}
	Scene::Layers.clear();

	Scene::UnloadTilesets();

	if (Scene::ObjectLists) {
		Scene::ObjectLists->ForAll([](Uint32, ObjectList* list) -> void {
			delete list;
		});
		delete Scene::ObjectLists;
	}
	Scene::ObjectLists = NULL;

	if (Scene::StaticObjectLists) {
		delete Scene::StaticObjectLists;
	}
	Scene::StaticObjectLists = NULL;

	if (Scene::ObjectRegistries) {
		Scene::ObjectRegistries->Remove(ALL_REGISTRY);
		Scene::ObjectRegistries->Remove(ONSCREEN_REGISTRY);
		Scene::ObjectRegistries->ForAll([](Uint32, ObjectRegistry* registry) -> void {
			delete registry;
		});
		delete Scene::ObjectRegistries;
	}
	Scene::ObjectRegistries = NULL;

	// Clear AllObjects
	if (Scene::AllObjects) {
		delete Scene::AllObjects;
		Scene::AllObjects = NULL;
	}

	// Clear OnScreenObjects
	if (Scene::OnScreenObjects) {
		delete Scene::OnScreenObjects;
		Scene::OnScreenObjects = NULL;
	}

	if (StaticObjectList) {
		delete StaticObjectList;
		StaticObjectList = NULL;
	}

	Scene::UnloadTileCollisions();

	// Dispose of properties
	if (Scene::Properties) {
		delete Scene::Properties;
	}
	Scene::Properties = NULL;

	Scene::Loaded = false;
}

void Scene::UnloadTilesets() {
	for (size_t i = 0; i < Scene::Tilesets.size(); i++) {
		Scene::Tilesets[i].Dispose();
	}
	Scene::Tilesets.clear();
	Scene::TileSpriteInfos.clear();
}

// Tile Batching
void Scene::SetTile(int layerIndex,
	int x,
	int y,
	int tileID,
	int flip_x,
	int flip_y,
	int collA,
	int collB) {
	if (Layers[layerIndex]->Type != SceneLayer::TYPE_TILE) {
		return;
	}

	TileLayer* layer = (TileLayer*)Layers[layerIndex];
	Uint32* tile = &layer->Tiles[x + (y << layer->WidthInBits)];
	Uint32 oldTileData = (*tile) & (TILE_IDENT_MASK | TILE_FLIPX_MASK | TILE_FLIPY_MASK);

	*tile = tileID & TILE_IDENT_MASK;
	if (flip_x) {
		*tile |= TILE_FLIPX_MASK;
	}
	if (flip_y) {
		*tile |= TILE_FLIPY_MASK;
	}
	*tile |= collA << 28;
	*tile |= collB << 26;

	Uint32 newTileData = (*tile) & (TILE_IDENT_MASK | TILE_FLIPX_MASK | TILE_FLIPY_MASK);
	if (oldTileData != newTileData && Graphics::LayerTileBufferingEnabled) {
		Graphics::UpdateBufferedLayerTile(layer, x, y);
	}

	Scene::AnyLayerTileChange = true;
}

// Tile Collision
int Scene::CollisionAt(int x, int y, int collisionField, int collideSide) {
	if (collisionField < 0 || (size_t)collisionField >= Scene::TileCfg.size()) {
		return -1;
	}

	int temp;
	int checkX;
	int probeXOG = x;
	int probeYOG = y;
	int tileX, tileY, tileID, tileAngle;
	int collisionA, collisionB, collision;

	bool check;
	TileConfig* tileCfgBase = Scene::TileCfg[collisionField];

	bool wallAsFloorFlag = collideSide & 0x10;

	collideSide &= 0xF;

	int configIndex = 0;
	switch (collideSide) {
	case CollideSide::TOP:
		configIndex = 0;
		break;
	case CollideSide::LEFT:
		configIndex = 1;
		break;
	case CollideSide::RIGHT:
		configIndex = 2;
		break;
	case CollideSide::BOTTOM:
		configIndex = 3;
		break;
	}

	for (size_t l = 0, lSz = Layers.size(); l < lSz; l++) {
		if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
			continue;
		}

		TileLayer* layer = (TileLayer*)Layers[l];
		if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE)) {
			continue;
		}

		x = probeXOG;
		y = probeYOG;

		x += layer->OffsetX;
		y += layer->OffsetY;

		// Check Layer Width
		temp = layer->Width * TileWidth;
		if (x < 0 || x >= temp) {
			continue;
		}
		x &= layer->WidthMask << 4 | 0xF; // x = ((x % temp) + temp) % temp;

		// Check Layer Height
		temp = layer->Height * TileHeight;
		if ((y < 0 || y >= temp)) {
			continue;
		}
		y &= layer->HeightMask << 4 | 0xF; // y = ((y % temp) + temp) % temp;

		tileX = x / Scene::TileWidth;
		tileY = y / Scene::TileHeight;

		tileID = layer->Tiles[tileX + (tileY << layer->WidthInBits)];
		if ((tileID & TILE_IDENT_MASK) != EmptyTile) {
			int tileFlipOffset = (((!!(tileID & TILE_FLIPY_MASK)) << 1) |
						     (!!(tileID & TILE_FLIPX_MASK))) *
				Scene::TileCount;

			collisionA = (tileID & TILE_COLLA_MASK) >> 28;
			collisionB = (tileID & TILE_COLLB_MASK) >> 26;
			collision = collisionField ? collisionB : collisionA;
			tileID = tileID & TILE_IDENT_MASK;

			// Check tile config
			TileConfig* tileCfg = &tileCfgBase[tileID + tileFlipOffset];
			Uint8* colT = tileCfg->CollisionTop;
			Uint8* colB = tileCfg->CollisionBottom;

			checkX = x % Scene::TileWidth;
			if (colT[checkX] >= 0xF0 || colB[checkX] >= 0xF0) {
				continue;
			}

			// Check if we can collide with the tile side
			check = ((collision & 1) && (collideSide & CollideSide::TOP)) ||
				(wallAsFloorFlag &&
					((collision & 1) &&
						(collideSide &
							(CollideSide::LEFT |
								CollideSide::RIGHT)))) ||
				((collision & 2) && (collideSide & CollideSide::BOTTOM_SIDES));
			if (!check) {
				continue;
			}

			// Check Y
			tileY *= Scene::TileHeight;
			check = (y >= tileY + colT[checkX] && y <= tileY + colB[checkX]);
			if (!check) {
				continue;
			}

			// Return angle
			tileAngle = (&tileCfg->AngleTop)[configIndex];
			return tileAngle & 0xFF;
		}
	}

	return -1;
}

int Scene::CollisionInLine(int x,
	int y,
	int angleMode,
	int checkLen,
	int collisionField,
	bool compareAngle,
	Sensor* sensor) {
	if (checkLen < 0 || collisionField < 0 || (size_t)collisionField >= Scene::TileCfg.size()) {
		return -1;
	}

	int probeXOG = x;
	int probeYOG = y;
	int probeDeltaX = 0;
	int probeDeltaY = 1;
	int tileX, tileY, tileID;
	int tileFlipOffset, collisionA, collisionB, collision, collisionMask;
	TileConfig* tileCfg;
	TileConfig* tileCfgBase = Scene::TileCfg[collisionField];

	int maxTileCheck;
	int minLength = 0x7FFFFFFF, sensedLength;

	collisionMask = 3;
	switch (angleMode) {
	case 0:
		probeDeltaX = 0;
		probeDeltaY = 1;
		collisionMask = 1;
		break;
	case 1:
		probeDeltaX = 1;
		probeDeltaY = 0;
		collisionMask = 2;
		break;
	case 2:
		probeDeltaX = 0;
		probeDeltaY = -1;
		collisionMask = 2;
		break;
	case 3:
		probeDeltaX = -1;
		probeDeltaY = 0;
		collisionMask = 2;
		break;
	}

	if (probeDeltaX) {
		maxTileCheck = (checkLen + (TileWidth - 1)) / TileWidth;
	}
	else {
		maxTileCheck = (checkLen + (TileHeight - 1)) / TileHeight;
	}

	maxTileCheck++;

	switch (collisionField) {
	case 0:
		collisionMask <<= 28;
		break;
	case 1:
		collisionMask <<= 26;
		break;
	case 2:
		collisionMask <<= 24;
		break;
	}

	sensor->Collided = false;
	for (size_t l = 0, lSz = Layers.size(); l < lSz; l++) {
		if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
			continue;
		}

		TileLayer* layer = (TileLayer*)Layers[l];
		if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE)) {
			continue;
		}

		x = probeXOG;
		y = probeYOG;
		x += layer->OffsetX;
		y += layer->OffsetY;

		tileX = x / Scene::TileWidth;
		tileY = y / Scene::TileHeight;

		int xCol = x % Scene::TileWidth;
		int yCol = y % Scene::TileHeight;

		for (int sl = 0; sl < maxTileCheck; sl++) {
			if (tileX < 0 || tileX >= layer->Width) {
				goto NEXT_TILE;
			}
			if (tileY < 0 || tileY >= layer->Height) {
				goto NEXT_TILE;
			}

			tileID = layer->Tiles[tileX + (tileY << layer->WidthInBits)];
			if ((tileID & TILE_IDENT_MASK) != EmptyTile) {
				tileFlipOffset = (((!!(tileID & TILE_FLIPY_MASK)) << 1) |
							 (!!(tileID & TILE_FLIPX_MASK))) *
					Scene::TileCount;

				collisionA = ((tileID & TILE_COLLA_MASK & collisionMask) >> 28);
				collisionB = ((tileID & TILE_COLLB_MASK & collisionMask) >> 26);
				tileID = tileID & TILE_IDENT_MASK;

				tileCfg = &tileCfgBase[tileID] + tileFlipOffset;
				if (!(collisionB | collisionA)) {
					goto NEXT_TILE;
				}

				switch (angleMode) {
				case 0:
					collision = tileCfg->CollisionTop[xCol];
					if (collision >= 0xF0) {
						break;
					}

					collision += tileY * Scene::TileHeight;
					sensedLength = collision - y;
					if ((Uint32)sensedLength <= (Uint32)checkLen) {
						if (!compareAngle ||
							abs((int)tileCfg->AngleTop -
								sensor->Angle) <= 0x20) {
							if (minLength > sensedLength) {
								minLength = sensedLength;
								sensor->Angle = tileCfg->AngleTop;
								sensor->Collided = true;
								sensor->X = x;
								sensor->Y = collision;
								sensor->X -= layer->OffsetX;
								sensor->Y -= layer->OffsetY;
								sl = maxTileCheck;
							}
						}
					}
					break;
				case 1:
					collision = tileCfg->CollisionLeft[yCol];
					if (collision >= 0xF0) {
						break;
					}

					collision += tileX * Scene::TileWidth;
					sensedLength = collision - x;
					if ((Uint32)sensedLength <= (Uint32)checkLen) {
						if (!compareAngle ||
							abs((int)tileCfg->AngleLeft -
								sensor->Angle) <= 0x20) {
							if (minLength > sensedLength) {
								minLength = sensedLength;
								sensor->Angle = tileCfg->AngleLeft;
								sensor->Collided = true;
								sensor->X = collision;
								sensor->Y = y;
								sensor->X -= layer->OffsetX;
								sensor->Y -= layer->OffsetY;
							}
						}
					}
					break;
				case 2:
					collision = tileCfg->CollisionBottom[xCol];
					if (collision >= 0xF0) {
						break;
					}

					collision += tileY * Scene::TileHeight;
					sensedLength = y - collision;
					if ((Uint32)sensedLength <= (Uint32)checkLen) {
						if (!compareAngle ||
							abs((int)tileCfg->AngleBottom -
								sensor->Angle) <= 0x20) {
							if (minLength > sensedLength) {
								minLength = sensedLength;
								sensor->Angle =
									tileCfg->AngleBottom;
								sensor->Collided = true;
								sensor->X = x;
								sensor->Y = collision;
								sensor->X -= layer->OffsetX;
								sensor->Y -= layer->OffsetY;
							}
						}
					}
					break;
				case 3:
					collision = tileCfg->CollisionRight[yCol];
					if (collision >= 0xF0) {
						break;
					}

					collision += tileX * Scene::TileWidth;
					sensedLength = x - collision;
					if ((Uint32)sensedLength <= (Uint32)checkLen) {
						if (!compareAngle ||
							abs((int)tileCfg->AngleRight -
								sensor->Angle) <= 0x20) {
							if (minLength > sensedLength) {
								minLength = sensedLength;
								sensor->Angle = tileCfg->AngleRight;
								sensor->Collided = true;
								sensor->X = collision;
								sensor->Y = y;
								sensor->X -= layer->OffsetX;
								sensor->Y -= layer->OffsetY;
							}
						}
					}
					break;
				}
			}

		NEXT_TILE:
			tileX += probeDeltaX;
			tileY += probeDeltaY;
		}
	}

	if (sensor->Collided) {
		return sensor->Angle;
	}

	return -1;
}

int Scene::RegisterHitbox(int type, int dir, Entity* entity, CollisionBox* hitbox) {
	CollisionBox oriented;
	OrientHitbox(hitbox, dir, &oriented);

	for (size_t i = 0; i < ViewableHitboxList.size(); ++i) {
		ViewableHitbox& entry = ViewableHitboxList[i];
		if (entry.Instance == entity && entry.Type == type && entry.Hitbox.Left == oriented.Left && entry.Hitbox.Top == oriented.Top
			&& entry.Hitbox.Right == oriented.Right && entry.Hitbox.Bottom == oriented.Bottom && entry.X == entity->X && entry.Y == entity->Y) {
			return (int)i;
		}
	}

	if (ViewableHitboxList.size() >= VIEWABLE_HITBOX_COUNT) {
		return -1;
	}

	ViewableHitbox box;
	box.Type = type;
	box.Collision = 0;
	box.Instance = entity;
	box.X = entity->X;
	box.Y = entity->Y;
	box.Hitbox = oriented;

	ViewableHitboxList.push_back(box);
	return (int)ViewableHitboxList.size() - 1;
}

void Scene::DrawDebugHitboxes() {
	if (!ShowHitboxes || ViewableHitboxList.empty()) {
		return;
	}

	const float fillAlpha = 0x60 / 255.0f;
	const float edgeAlpha = 0xC0 / 255.0f;

	Graphics::SetBlendMode(BlendMode_NORMAL);

	for (ViewableHitbox& info : ViewableHitboxList) {
		float x = std::floor(info.X) + info.Hitbox.Left;
		float y = std::floor(info.Y) + info.Hitbox.Top;
		float w = (float)abs(info.Hitbox.Right - info.Hitbox.Left);
		float h = (float)abs(info.Hitbox.Bottom - info.Hitbox.Top);

		switch (info.Type) {
		case H_TYPE_TOUCH:
			if (info.Collision) {
				Graphics::SetBlendColor(0x80 / 255.0f, 0x80 / 255.0f, 0.0f, fillAlpha);
			}
			else {
				Graphics::SetBlendColor(1.0f, 0.0f, 0.0f, fillAlpha);
			}
			Graphics::FillRectangle(x, y, w, h);
			break;

		case H_TYPE_CIRCLE:
			if (info.Collision) {
				Graphics::SetBlendColor(0x80 / 255.0f, 0x80 / 255.0f, 0.0f, fillAlpha);
			}
			else {
				Graphics::SetBlendColor(1.0f, 0.0f, 0.0f, fillAlpha);
			}
			Graphics::FillCircle(std::floor(info.X), std::floor(info.Y), (float)info.Hitbox.Left);
			break;

		case H_TYPE_BOX:
		case H_TYPE_PLAT: {
			if (info.Type == H_TYPE_BOX) {
				Graphics::SetBlendColor(0.0f, 0.0f, 1.0f, fillAlpha);
			}
			else {
				Graphics::SetBlendColor(0.0f, 1.0f, 0.0f, fillAlpha);
			}
			Graphics::FillRectangle(x, y, w, h);

			Graphics::SetBlendColor(1.0f, 1.0f, 0.0f, edgeAlpha);
			if (info.Collision & 1) {
				Graphics::FillRectangle(x, y, w, 1.0f);
			}
			if (info.Collision & 8) {
				Graphics::FillRectangle(x, y + h, w, 1.0f);
			}

			if (info.Type == H_TYPE_BOX && (info.Collision & (2 | 4))) {
				float sy = y;
				float sh = h;
				if (info.Collision & 1) {
					sy += 1.0f;
					sh -= 1.0f;
				}
				if (info.Collision & 8) {
					sh -= 1.0f;
				}

				if (info.Collision & 2) {
					Graphics::FillRectangle(x, sy, 1.0f, sh);
				}
				if (info.Collision & 4) {
					Graphics::FillRectangle(x + w, sy, 1.0f, sh);
				}
			}
			break;
		}
		}
	}

	Graphics::SetBlendColor(1.0f, 1.0f, 1.0f, 1.0f);
}


static void AddViewableSensor(int type, bool collided, float startX, float startY, float endX, float endY) {
	if (Scene::ViewableSensorList.size() >= VIEWABLE_SENSOR_COUNT) {
		return;
	}

	ViewableSensor sensor;
	sensor.Type = type;
	sensor.Collided = collided;
	sensor.StartX = startX;
	sensor.StartY = startY;
	sensor.EndX = endX;
	sensor.EndY = endY;
	Scene::ViewableSensorList.push_back(sensor);
}

void Scene::AddViewableEntitySensors(Entity* entity, bool wasOnGround) {
	float x = entity->X;
	float y = entity->Y;

	bool sameState = false;
	if (wasOnGround == entity->OnGround) {
		sameState = true;
	}

	if (entity->OnGround) {
		// Copy the sensors so we don't overwrite the original results
		CollisionSensor layout[6];
		for (int i = 0; i < 6; i++) {
			layout[i] = Sensors[i];
		}
		layout[4].X = x;
		layout[4].Y = y;
		SetPathGripSensors(layout);

		bool isVertical = (entity->CollisionMode == CMODE_FLOOR || entity->CollisionMode == CMODE_ROOF);
		for (int i = 0; i < 3; i++) {
			if (isVertical) {
				AddViewableSensor(H_SENSOR_FLOOR, sameState && Sensors[i].Collided, layout[i].X, y, layout[i].X, layout[i].Y);
			}
			else {
				AddViewableSensor(H_SENSOR_FLOOR, sameState && Sensors[i].Collided, x, layout[i].Y, layout[i].X, layout[i].Y);
			}
		}

		if (entity->GroundSpeed != 0.0f) {
			if (isVertical) {
				AddViewableSensor(H_SENSOR_WALL, sameState && Sensors[3].Collided, x, layout[3].Y, layout[3].X, layout[3].Y);
			}
			else {
				AddViewableSensor(H_SENSOR_WALL, sameState && Sensors[3].Collided, layout[3].X, y, layout[3].X, layout[3].Y);
			}
		}
		return;
	}

	bool isUp = (entity->TileCollisions == TILECOLLISION_UP);
	float offset = UseCollisionOffset ? (isUp ? -CollisionOffset : CollisionOffset) : 0.0f;
	float wallY = y + offset;
	AddViewableSensor(H_SENSOR_WALL, sameState && Sensors[0].Collided, x, wallY, x + CollisionOuter.Right, wallY);
	AddViewableSensor(H_SENSOR_WALL, sameState && Sensors[1].Collided, x, wallY, x + CollisionOuter.Left - 1.0f, wallY);

	float leftX = x + CollisionOuter.Left + 1.0f;
	float rightX = x + CollisionOuter.Right - 2.0f;
	float floorY = y + (isUp ? CollisionOuter.Top - 1.0f : CollisionOuter.Bottom);
	float roofY = y + (isUp ? CollisionOuter.Bottom : CollisionOuter.Top - 1.0f);
	int floorSensor = isUp ? 4 : 2;
	int roofSensor = isUp ? 2 : 4;
	AddViewableSensor(H_SENSOR_FLOOR, sameState && Sensors[floorSensor].Collided, leftX, y, leftX, floorY);
	AddViewableSensor(H_SENSOR_FLOOR, sameState && Sensors[floorSensor + 1].Collided, rightX, y, rightX, floorY);
	AddViewableSensor(H_SENSOR_ROOF, sameState && Sensors[roofSensor].Collided, leftX, y, leftX, roofY);
	AddViewableSensor(H_SENSOR_ROOF, sameState && Sensors[roofSensor + 1].Collided, rightX, y, rightX, roofY);
}

void Scene::DrawDebugSensors() {
	if (!ShowSensors || ViewableSensorList.empty()) {
		return;
	}

	Graphics::SetBlendMode(BlendMode_NORMAL);

	for (ViewableSensor& sensor : ViewableSensorList) {
		Uint32 color = 0x00E000;
		if (sensor.Type == H_SENSOR_WALL) {
			color = 0xFF3880;
		}
		else if (sensor.Type == H_SENSOR_ROOF) {
			color = 0x2090FF;
		}

		float x1 = std::floor(std::min(sensor.StartX, sensor.EndX));
		float y1 = std::floor(std::min(sensor.StartY, sensor.EndY));
		float x2 = std::floor(std::max(sensor.StartX, sensor.EndX));
		float y2 = std::floor(std::max(sensor.StartY, sensor.EndY));
		Graphics::SetBlendColor(((color >> 16) & 0xFF) / 255.0f, ((color >> 8) & 0xFF) / 255.0f, (color & 0xFF) / 255.0f, 1.0f);
		Graphics::FillRectangle(x1, y1, x2 - x1 + 1.0f, y2 - y1 + 1.0f);

		if (sensor.Collided) {
			Graphics::SetBlendColor(1.0f, 1.0f, 1.0f, 1.0f);
			Graphics::FillRectangle(std::floor(sensor.EndX), std::floor(sensor.EndY), 1.0f, 1.0f);
		}
	}

	Graphics::SetBlendColor(1.0f, 1.0f, 1.0f, 1.0f);
}

#define ENTITY_PIXEL_POS(value) ((int)std::floor(value))

bool Scene::CheckEntityTouch(Entity* thisEntity,
	CollisionBox* thisHitbox,
	Entity* otherEntity,
	CollisionBox* otherHitbox) {
	if (!thisEntity || !otherEntity || !thisHitbox || !otherHitbox) {
		return false;
	}

	CollisionBox thisBox, otherBox;
	OrientHitbox(thisHitbox, thisEntity->Direction, &thisBox);
	OrientHitbox(otherHitbox,
		thisEntity->Direction,
		&otherBox); // NOTE: This is intentionally using thisEntity's direction

	int thisIX = ENTITY_PIXEL_POS(thisEntity->X);
	int thisIY = ENTITY_PIXEL_POS(thisEntity->Y);
	int otherIX = ENTITY_PIXEL_POS(otherEntity->X);
	int otherIY = ENTITY_PIXEL_POS(otherEntity->Y);

	bool collided = thisIX + thisBox.Left < otherIX + otherBox.Right &&
		thisIX + thisBox.Right > otherIX + otherBox.Left &&
		thisIY + thisBox.Top < otherIY + otherBox.Bottom &&
		thisIY + thisBox.Bottom > otherIY + otherBox.Top;

	if (ShowHitboxes) {
		int thisHitboxID =
			RegisterHitbox(H_TYPE_TOUCH, thisEntity->Direction, thisEntity, thisHitbox);
		int otherHitboxID = RegisterHitbox(
			H_TYPE_TOUCH, otherEntity->Direction, otherEntity, otherHitbox);
		if (thisHitboxID >= 0 && collided) {
			ViewableHitboxList[thisHitboxID].Collision |= 1 << (collided - 1);
		}
		if (otherHitboxID >= 0 && collided) {
			ViewableHitboxList[otherHitboxID].Collision |= 1 << (collided - 1);
		}
	}
	return collided;
}

bool Scene::CheckEntityCircle(Entity* thisEntity,
	float thisRadius,
	Entity* otherEntity,
	float otherRadius) {
	if (!thisEntity || !otherEntity) {
		return false;
	}

	int x = ENTITY_PIXEL_POS(thisEntity->X - otherEntity->X);
	int y = ENTITY_PIXEL_POS(thisEntity->Y - otherEntity->Y);
	int r = ENTITY_PIXEL_POS(thisRadius + otherRadius);
	bool collided = (x * x + y * y) < (r * r);

	if (ShowHitboxes) {
		CollisionBox thisBox, otherBox;
		thisBox.Left = (int)thisRadius;
		otherBox.Left = (int)otherRadius;

		int thisHitboxID = RegisterHitbox(H_TYPE_CIRCLE, FLIP_NONE, thisEntity, &thisBox);
		int otherHitboxID =
			RegisterHitbox(H_TYPE_CIRCLE, FLIP_NONE, otherEntity, &otherBox);

		if (thisHitboxID >= 0 && collided) {
			ViewableHitboxList[thisHitboxID].Collision |= 1 << (collided - 1);
		}
		if (otherHitboxID >= 0 && collided) {
			ViewableHitboxList[otherHitboxID].Collision |= 1 << (collided - 1);
		}
	}
	return collided;
}

int Scene::CheckEntityBox(Entity* thisEntity,
	CollisionBox* thisHitbox,
	Entity* otherEntity,
	CollisionBox* otherHitbox,
	bool setValues) {
	if (!thisEntity || !otherEntity || !thisHitbox || !otherHitbox) {
		return C_NONE;
	}

	CollisionBox thisBox, otherBox;
	OrientHitbox(thisHitbox, thisEntity->Direction, &thisBox);
	OrientHitbox(otherHitbox,
		thisEntity->Direction,
		&otherBox); // NOTE: This is intentionally using thisEntity's direction

	int collisionSideH = C_NONE;
	int collisionSideV = C_NONE;

	float collideX = otherEntity->X;
	float collideY = otherEntity->Y;

	int thisIX = ENTITY_PIXEL_POS(thisEntity->X);
	int thisIY = ENTITY_PIXEL_POS(thisEntity->Y);
	int otherIX = ENTITY_PIXEL_POS(otherEntity->X);
	int otherIY = ENTITY_PIXEL_POS(otherEntity->Y);

	otherBox.Top++;
	otherBox.Bottom--;

	if (otherIX <= (thisBox.Right + thisBox.Left + 2 * thisIX) >> 1) {
		if (otherIX + otherBox.Right >= thisIX + thisBox.Left &&
			thisIY + thisBox.Top < otherIY + otherBox.Bottom &&
			thisIY + thisBox.Bottom > otherIY + otherBox.Top) {
			collisionSideH = C_LEFT;
			collideX = thisEntity->X + (thisBox.Left - otherBox.Right);
		}
	}
	else if (otherIX + otherBox.Left < thisIX + thisBox.Right &&
		thisIY + thisBox.Top < otherIY + otherBox.Bottom &&
		thisIY + thisBox.Bottom > otherIY + otherBox.Top) {
		collisionSideH = C_RIGHT;
		collideX = thisEntity->X + (thisBox.Right - otherBox.Left);
	}

	otherBox.Top--;
	otherBox.Bottom++;
	otherBox.Left++;
	otherBox.Right--;

	if (otherIY < (thisBox.Top + thisBox.Bottom + 2 * thisIY) >> 1) {
		if (otherIY + otherBox.Bottom >= thisIY + thisBox.Top &&
			thisIX + thisBox.Left < otherIX + otherBox.Right &&
			thisIX + thisBox.Right > otherIX + otherBox.Left) {
			collisionSideV = C_TOP;
			collideY = thisEntity->Y + (thisBox.Top - otherBox.Bottom);
		}
	}
	else if (otherIY + otherBox.Top < thisIY + thisBox.Bottom &&
		thisIX + thisBox.Left < otherIX + otherBox.Right &&
		thisIX + thisBox.Right > otherIX + otherBox.Left) {
		collisionSideV = C_BOTTOM;
		collideY = thisEntity->Y + (thisBox.Bottom - otherBox.Top);
	}

	otherBox.Left--;
	otherBox.Right++;

	int side = C_NONE;

	int deltaX = ENTITY_PIXEL_POS(collideX - otherEntity->X);
	int deltaY = ENTITY_PIXEL_POS(collideY - otherEntity->Y);

	if ((deltaX * deltaX >= deltaY * deltaY && (collisionSideV || !collisionSideH)) ||
		(!collisionSideH && collisionSideV)) {
		side = collisionSideV;
	}
	else {
		side = collisionSideH;
	}

	if (!setValues) {
		if (side == C_TOP || side == C_BOTTOM) {
			otherEntity->Y = collideY;
		}
		else if (side == C_LEFT || side == C_RIGHT) {
			otherEntity->X = collideX;
		}
	}
	else if (side != C_NONE) {
		if (side == C_TOP || side == C_BOTTOM) {
			otherEntity->Y = collideY;

			if (side == C_TOP) {
				if (otherEntity->SpeedY > 0.0f) {
					otherEntity->SpeedY = 0.0f;
				}

				if (otherEntity->TileCollisions != TILECOLLISION_UP &&
					!otherEntity->OnGround && otherEntity->SpeedY >= 0.0f) {
					otherEntity->GroundSpeed = otherEntity->SpeedX;
					otherEntity->Angle = 0x00;
					otherEntity->OnGround = true;
				}
			}
			else {
				if (otherEntity->SpeedY < 0.0f) {
					otherEntity->SpeedY = 0.0f;
				}

				if (otherEntity->TileCollisions == TILECOLLISION_UP &&
					!otherEntity->OnGround && otherEntity->SpeedY <= 0.0f) {
					otherEntity->Angle = 0x80;
					otherEntity->GroundSpeed = -otherEntity->SpeedX;
					otherEntity->OnGround = true;
				}
			}
		}
		else {
			otherEntity->X = collideX;

			float entityVelX = otherEntity->OnGround
				? (otherEntity->CollisionMode == CMODE_ROOF
						  ? -otherEntity->GroundSpeed
						  : otherEntity->GroundSpeed)
				: otherEntity->SpeedX;

			if ((side == C_LEFT && entityVelX > 0.0f) ||
				(side == C_RIGHT && entityVelX < 0.0f)) {
				otherEntity->SpeedX = 0.0f;
				otherEntity->GroundSpeed = 0.0f;
			}
		}
	}

	if (ShowHitboxes) {
		int thisID =
			RegisterHitbox(H_TYPE_BOX, thisEntity->Direction, thisEntity, thisHitbox);
		int otherID = RegisterHitbox(
			H_TYPE_BOX, otherEntity->Direction, otherEntity, otherHitbox);

		if (thisID >= 0 && side) {
			ViewableHitboxList[thisID].Collision |= 1 << (side - 1);
		}
		if (otherID >= 0 && side) {
			ViewableHitboxList[otherID].Collision |= 1 << (4 - side);
		}
	}

	return side;
}

bool Scene::CheckEntityPlatform(Entity* thisEntity,
	CollisionBox* thisHitbox,
	Entity* otherEntity,
	CollisionBox* otherHitbox,
	bool setValues) {
	if (!thisEntity || !otherEntity || !thisHitbox || !otherHitbox) {
		return false;
	}

	CollisionBox thisBox, otherBox;
	OrientHitbox(thisHitbox, thisEntity->Direction, &thisBox);
	OrientHitbox(otherHitbox,
		thisEntity->Direction,
		&otherBox); // NOTE: This is intentionally using thisEntity's direction

	bool isUp = (otherEntity->TileCollisions == TILECOLLISION_UP);

	int thisIX = ENTITY_PIXEL_POS(thisEntity->X);
	int thisIY = ENTITY_PIXEL_POS(thisEntity->Y);
	int otherIX = ENTITY_PIXEL_POS(otherEntity->X);
	int otherIY = ENTITY_PIXEL_POS(otherEntity->Y);
	int otherMoveY = ENTITY_PIXEL_POS(otherEntity->Y - otherEntity->SpeedY);

	bool inRangeX = thisIX + thisBox.Left < otherIX + otherBox.Right &&
		thisIX + thisBox.Right > otherIX + otherBox.Left;

	bool isColliding;
	if (isUp) {
		isColliding = otherIY + otherBox.Top <= thisIY + thisBox.Bottom &&
			otherMoveY + otherBox.Top >= thisIY + thisBox.Top && inRangeX &&
			otherEntity->SpeedY <= 0.0f;
	}
	else {
		isColliding = otherIY + otherBox.Bottom >= thisIY + thisBox.Top &&
			otherMoveY + otherBox.Bottom <= thisIY + thisBox.Bottom && inRangeX &&
			otherEntity->SpeedY >= 0.0f;
	}

	if (isColliding) {
		otherEntity->Y = isUp ? (thisEntity->Y + (thisBox.Bottom - otherBox.Top)) : (thisEntity->Y + (thisBox.Top - otherBox.Bottom));

		if (setValues) {
			otherEntity->SpeedY = 0.0f;
			if (!otherEntity->OnGround) {
				otherEntity->OnGround = true;
				otherEntity->Angle = isUp ? 0x80 : 0x00;
				otherEntity->GroundSpeed =
					isUp ? -otherEntity->SpeedX : otherEntity->SpeedX;
			}
		}
	}

	if (ShowHitboxes) {
		int thisID =
			RegisterHitbox(H_TYPE_PLAT, thisEntity->Direction, thisEntity, thisHitbox);
		int otherID = RegisterHitbox(
			H_TYPE_PLAT, otherEntity->Direction, otherEntity, otherHitbox);

		if (isColliding && thisID >= 0) {
			ViewableHitboxList[thisID].Collision |= isUp ? (1 << 3) : (1 << 0);
		}
		if (isColliding && otherID >= 0) {
			ViewableHitboxList[otherID].Collision |= isUp ? (1 << 0) : (1 << 3);
		}
	}

	return isColliding;
}

bool Scene::CheckTileCollision(Entity* entity,
	int cLayers,
	int cMode,
	int cPlane,
	int xOffset,
	int yOffset,
	bool setPos) {
	if (cPlane < 0 || (size_t)cPlane >= Scene::TileCfg.size()) {
		return false;
	}

	bool collided = false;
	int posX = (int)std::floor(entity->X + xOffset);
	int posY = (int)std::floor(entity->Y + yOffset);
	TileConfig* tileCfgBase = Scene::TileCfg[cPlane];

	bool isVertical = (cMode == CMODE_FLOOR || cMode == CMODE_ROOF);
	bool isPositive = (cMode == CMODE_FLOOR || cMode == CMODE_LWALL);
	int targetBit = (cMode == CMODE_FLOOR) ? 1 : 2;

	int mainTileSize = isVertical ? TileHeight : TileWidth;
	int crossTileSize = isVertical ? TileWidth : TileHeight;
	int step = isPositive ? mainTileSize : -mainTileSize;

	int layerID = 1;
	for (size_t l = 0; l < Layers.size(); ++l, layerID <<= 1) {
		if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
			continue;
		}

		TileLayer* layer = (TileLayer*)Layers[l];
		if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE) || !(cLayers & layerID)) {
			continue;
		}

		int colX = posX + layer->OffsetX;
		int colY = posY + layer->OffsetY;

		int mainCoord = isVertical ? colY : colX;
		int crossCoord = isVertical ? colX : colY;
		int crossMax = (isVertical ? layer->Width : layer->Height) * crossTileSize;

		if (crossCoord >= 0 && crossCoord < crossMax) {
			int curTilePos = Math::RoundDown(mainCoord, mainTileSize) +
				(isPositive ? -mainTileSize : mainTileSize);
			int mainMax = (isVertical ? layer->Height : layer->Width) * mainTileSize;

			for (int i = 0; i < 3; ++i, curTilePos += step) {
				if (curTilePos < 0 || curTilePos >= mainMax) {
					continue;
				}

				int tx = isVertical ? (colX / TileWidth) : (curTilePos / TileWidth);
				int ty = isVertical ? (curTilePos / TileHeight)
						    : (colY / TileHeight);
				int tileID = layer->Tiles[tx + (ty << layer->WidthInBits)];

				int collBits = (cPlane == 0) ? ((tileID & TILE_COLLA_MASK) >> 28)
							     : ((tileID & TILE_COLLB_MASK) >> 26);

				if ((tileID & TILE_IDENT_MASK) != EmptyTile &&
					(collBits & targetBit)) {
					int flipOffset = (((!!(tileID & TILE_FLIPY_MASK)) << 1) |
								 (!!(tileID & TILE_FLIPX_MASK))) *
						TileCount;
					TileConfig* tileCfg =
						&tileCfgBase[(tileID & TILE_IDENT_MASK) +
							flipOffset];

					Uint8* maskDir;
					int crossWrap;
					switch (cMode) {
					case CMODE_FLOOR:
						maskDir = tileCfg->CollisionTop;
						crossWrap = Scene::TileWidth;
						break;
					case CMODE_ROOF:
						maskDir = tileCfg->CollisionBottom;
						crossWrap = Scene::TileWidth;
						break;
					case CMODE_LWALL:
						maskDir = tileCfg->CollisionLeft;
						crossWrap = Scene::TileHeight;
						break;
					case CMODE_RWALL:
						maskDir = tileCfg->CollisionRight;
						crossWrap = Scene::TileHeight;
						break;
					default:
						maskDir = nullptr;
						break;
					}

					int mask = maskDir ? maskDir[crossCoord % crossWrap] : 0xFF;
					if (mask < 0xFF) {
						int snapPos = curTilePos + mask;

						bool isPenetrating = isPositive
							? (mainCoord >= snapPos)
							: (mainCoord <= snapPos);
						if (isPenetrating &&
							abs(mainCoord - snapPos) <= 14) {
							collided = true;
							if (isVertical) {
								colY = snapPos;
							}
							else {
								colX = snapPos;
							}
							break;
						}
					}
				}
			}
		}

		if (setPos && collided) {
			if (isVertical) {
				entity->Y = (float)(colY - layer->OffsetY) - yOffset;
			}
			else {
				entity->X = (float)(colX - layer->OffsetX) - xOffset;
			}
		}

		posX = colX - layer->OffsetX;
		posY = colY - layer->OffsetY;
	}
	return collided;
}

bool Scene::CheckTileGrip(Entity* entity,
	int cLayers,
	int cMode,
	int cPlane,
	int xOffset,
	int yOffset,
	float tolerance) {
	if (cPlane < 0 || (size_t)cPlane >= Scene::TileCfg.size()) {
		return false;
	}

	bool collided = false;
	int posX = (int)std::floor(xOffset + entity->X);
	int posY = (int)std::floor(yOffset + entity->Y);
	TileConfig* tileCfgBase = Scene::TileCfg[cPlane];

	bool isVertical = (cMode == CMODE_FLOOR || cMode == CMODE_ROOF);
	bool isPositive = (cMode == CMODE_FLOOR || cMode == CMODE_LWALL);
	int targetBit = (cMode == CMODE_FLOOR) ? 1 : 2;

	int mainTileSize = isVertical ? TileHeight : TileWidth;
	int crossTileSize = isVertical ? TileWidth : TileHeight;
	int step = isPositive ? mainTileSize : -mainTileSize;

	int layerID = 1;
	for (size_t l = 0; l < Layers.size(); ++l, layerID <<= 1) {
		if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
			continue;
		}

		TileLayer* layer = (TileLayer*)Layers[l];
		if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE) || !(cLayers & layerID)) {
			continue;
		}

		int colX = posX + layer->OffsetX;
		int colY = posY + layer->OffsetY;

		int mainCoord = isVertical ? colY : colX;
		int crossCoord = isVertical ? colX : colY;
		int crossMax = (isVertical ? layer->Width : layer->Height) * crossTileSize;

		if (crossCoord >= 0 && crossCoord < crossMax) {
			int curTilePos = Math::RoundDown(mainCoord, mainTileSize) +
				(isPositive ? -mainTileSize : mainTileSize);
			int mainMax = (isVertical ? layer->Height : layer->Width) * mainTileSize;

			for (int i = 0; i < 3; ++i, curTilePos += step) {
				if (curTilePos < 0 || curTilePos >= mainMax) {
					continue;
				}

				int tx = isVertical ? (colX / TileWidth) : (curTilePos / TileWidth);
				int ty = isVertical ? (curTilePos / TileHeight)
						    : (colY / TileHeight);
				int tileID = layer->Tiles[tx + (ty << layer->WidthInBits)];

				int collBits = (cPlane == 0) ? ((tileID & TILE_COLLA_MASK) >> 28)
							     : ((tileID & TILE_COLLB_MASK) >> 26);

				if ((tileID & TILE_IDENT_MASK) != EmptyTile &&
					(collBits & targetBit)) {
					int flipOffset = (((!!(tileID & TILE_FLIPY_MASK)) << 1) |
								 (!!(tileID & TILE_FLIPX_MASK))) *
						TileCount;
					TileConfig* tileCfg =
						&tileCfgBase[(tileID & TILE_IDENT_MASK) +
							flipOffset];

					Uint8* maskDir;
					int crossWrap;
					switch (cMode) {
					case CMODE_FLOOR:
						maskDir = tileCfg->CollisionTop;
						crossWrap = Scene::TileWidth;
						break;
					case CMODE_ROOF:
						maskDir = tileCfg->CollisionBottom;
						crossWrap = Scene::TileWidth;
						break;
					case CMODE_LWALL:
						maskDir = tileCfg->CollisionLeft;
						crossWrap = Scene::TileHeight;
						break;
					case CMODE_RWALL:
						maskDir = tileCfg->CollisionRight;
						crossWrap = Scene::TileHeight;
						break;
					default:
						maskDir = nullptr;
						break;
					}

					int mask = maskDir ? maskDir[crossCoord % crossWrap] : 0xFF;
					if (mask < 0xFF) {
						int snapPos = curTilePos + mask;
						if (abs(mainCoord - snapPos) <= tolerance) {
							collided = true;
							if (isVertical) {
								colY = snapPos;
							}
							else {
								colX = snapPos;
							}
						}
						break;
					}
				}
			}
		}

		if (collided) {
			if (isVertical) {
				entity->Y = (float)(colY - layer->OffsetY) - yOffset;
			}
			else {
				entity->X = (float)(colX - layer->OffsetX) - xOffset;
			}
		}

		posX = colX - layer->OffsetX;
		posY = colY - layer->OffsetY;
	}
	return collided;
}

void Scene::SetCollisionVariables(float minDistance,
	float lowTolerance,
	float highTolerance,
	int floorAngleTolerance,
	int wallAngleTolerance,
	int roofAngleTolerance) {
	CollisionMinimumDistance = minDistance;
	LowCollisionTolerance = lowTolerance;
	HighCollisionTolerance = highTolerance;
	FloorAngleTolerance = floorAngleTolerance;
	WallAngleTolerance = wallAngleTolerance;
	RoofAngleTolerance = roofAngleTolerance;
}

void Scene::ProcessEntityMovement(Entity* entity, CollisionBox* outerBox, CollisionBox* innerBox) {
	if (entity && outerBox && innerBox) {
		if (entity->TileCollisions) {
			entity->Angle &= 0xFF;
			bool wasOnGround = entity->OnGround;

			CollisionOuter = *outerBox;
			CollisionInner = *innerBox;
			CollisionEntity = entity;

			bool isUp = (entity->TileCollisions == TILECOLLISION_UP);

			int groundAngle = isUp ? 0x80 : 0x00;
			if (abs(entity->GroundSpeed) < 6.0f && entity->Angle == groundAngle) {
				CollisionTolerance = LowCollisionTolerance;
			}
			else {
				CollisionTolerance = HighCollisionTolerance;
			}

			UseCollisionOffset = CollisionOuter.Bottom >= 14;
			if (!UseCollisionOffset) {
				CollisionTolerance = HighCollisionTolerance;
			}

			if (entity->OnGround) {
				ProcessPathGrip();
			}
			else {
				ProcessAirCollision(isUp);
			}

			if (entity->OnGround) {
				entity->SpeedX = entity->GroundSpeed *
					Math::Cos256(entity->Angle & 0xFF) * (1.0f / 256);
				entity->SpeedY = entity->GroundSpeed *
					Math::Sin256(entity->Angle & 0xFF) * (1.0f / 256);
			}
			else {
				entity->GroundSpeed = entity->SpeedX;
			}

			if (ShowSensors) {
				AddViewableEntitySensors(entity, wasOnGround);
			}
		}
		else {
			entity->X += entity->SpeedX;
			entity->Y += entity->SpeedY;
		}
	}
}

void Scene::SetPathGripSensors(CollisionSensor* sensors) {
	float offset = UseCollisionOffset ? CollisionOffset : 0.0f;
	float GroundSpeed = CollisionEntity->GroundSpeed;
	float centerX = sensors[4].X;
	float centerY = sensors[4].Y;

	float left = CollisionInner.Left - 1.0f, right = CollisionInner.Right;

	switch (CollisionEntity->CollisionMode) {
	case CMODE_FLOOR:
		sensors[0].Y = sensors[1].Y = sensors[2].Y = centerY + CollisionOuter.Bottom;
		sensors[0].X = centerX + left;
		sensors[1].X = centerX;
		sensors[2].X = centerX + right;
		sensors[3].Y = centerY + offset;
		sensors[3].X = centerX +
			(GroundSpeed <= 0.0f ? CollisionOuter.Left - 1.0f : CollisionOuter.Right);
		break;

	case CMODE_LWALL:
		sensors[0].X = sensors[1].X = sensors[2].X = centerX + CollisionOuter.Bottom;
		sensors[0].Y = centerY + left;
		sensors[1].Y = centerY;
		sensors[2].Y = centerY + right;
		sensors[3].X = centerX;
		sensors[3].Y = centerY -
			(GroundSpeed <= 0.0f ? CollisionOuter.Left : CollisionOuter.Right + 1.0f);
		break;

	case CMODE_ROOF:
		sensors[0].Y = sensors[1].Y = sensors[2].Y = centerY - CollisionOuter.Bottom - 1.0f;
		sensors[0].X = centerX + left;
		sensors[1].X = centerX;
		sensors[2].X = centerX + right;
		sensors[3].Y = centerY - offset;
		sensors[3].X = centerX -
			(GroundSpeed <= 0.0f ? CollisionOuter.Left : CollisionOuter.Right + 1.0f);
		break;

	case CMODE_RWALL:
		sensors[0].X = sensors[1].X = sensors[2].X = centerX - CollisionOuter.Bottom - 1.0f;
		sensors[0].Y = centerY + left;
		sensors[1].Y = centerY;
		sensors[2].Y = centerY + right;
		sensors[3].X = centerX;
		sensors[3].Y = centerY +
			(GroundSpeed <= 0.0f ? CollisionOuter.Left - 1.0f : CollisionOuter.Right);
		break;
	}
}

static void PushOffWall(Entity* entity, float gripSpeed) {
	CollisionSensor* sensor = &Scene::Sensors[3];
	CollisionBox& outer = Scene::CollisionOuter;

	switch (entity->CollisionMode) {
	case CMODE_FLOOR:
		entity->X = sensor->X - (gripSpeed > 0.0f ? outer.Right : outer.Left - 1.0f);
		break;
	case CMODE_LWALL:
		entity->Y = sensor->Y + (gripSpeed > 0.0f ? outer.Right + 1.0f : outer.Left);
		break;
	case CMODE_ROOF:
		entity->X = sensor->X + (gripSpeed > 0.0f ? outer.Right + 1.0f : outer.Left);
		break;
	case CMODE_RWALL:
		entity->Y = sensor->Y - (gripSpeed > 0.0f ? outer.Right : outer.Left - 1.0f);
		break;
	}
}

static void SetAirborne(Entity* entity) {
	int newCollisionMode = entity->TileCollisions == TILECOLLISION_DOWN ? CMODE_FLOOR : CMODE_ROOF;

	entity->OnGround = false;
	entity->CollisionMode = newCollisionMode;
	entity->SpeedX = Math::Cos256(entity->Angle) * entity->GroundSpeed * (1.0f / 256);
	entity->SpeedY = Math::Sin256(entity->Angle) * entity->GroundSpeed * (1.0f / 256);
	if (entity->SpeedY < -16.0f) {
		entity->SpeedY = -16.0f;
	}
	else if (entity->SpeedY > 16.0f) {
		entity->SpeedY = 16.0f;
	}
	entity->GroundSpeed = entity->SpeedX;
	entity->Angle = newCollisionMode << 6;
}

void Scene::ProcessPathGrip() {
	float xVel = 0.0f;
	float yVel = 0.0f;

	Sensors[4].X = CollisionEntity->X;
	Sensors[4].Y = CollisionEntity->Y;
	for (int i = 0; i < 6; i++) {
		Sensors[i].Angle = CollisionEntity->Angle;
		Sensors[i].Collided = false;
	}
	SetPathGripSensors(Sensors);

	float absSpeed = abs(CollisionEntity->GroundSpeed);
	int checkDist = (int)(absSpeed / 4.0f);
	float remainder = fmod(absSpeed, 4.0f);

	while (checkDist > -1) {
		float stepSize = (checkDist >= 1) ? 4.0f : remainder;
		if (checkDist >= 1) {
			checkDist--;
		}
		else {
			checkDist = -1;
		}

		xVel = (Math::Cos256(CollisionEntity->Angle) * (1.0f / 256)) * stepSize;
		yVel = (Math::Sin256(CollisionEntity->Angle) * (1.0f / 256)) * stepSize;
		if (CollisionEntity->GroundSpeed < 0.0f) {
			xVel = -xVel;
			yVel = -yVel;
		}

		Sensors[0].Collided = Sensors[1].Collided = Sensors[2].Collided = false;
		Sensors[4].X += xVel;
		Sensors[4].Y += yVel;

		int tileDist = -1;
		switch (CollisionEntity->CollisionMode) {
		case CMODE_FLOOR:
			Sensors[3].X += xVel;
			Sensors[3].Y += yVel;
			if (CollisionEntity->GroundSpeed > 0.0f) {
				CheckHorizontalCollision(&Sensors[3], true);
			}
			else if (CollisionEntity->GroundSpeed < 0.0f) {
				CheckHorizontalCollision(&Sensors[3], false);
			}

			if (Sensors[3].Collided) {
				xVel = 0.0f;
				checkDist = -1;
			}
			for (int i = 0; i < 3; i++) {
				Sensors[i].X += xVel;
				Sensors[i].Y += yVel;
				CheckVerticalPosition(&Sensors[i], true);
				if (Sensors[i].Collided) {
					if (tileDist == -1 || Sensors[i].Y < Sensors[tileDist].Y ||
						((int)Sensors[i].Y == (int)Sensors[tileDist].Y &&
							(Sensors[i].Angle < 0x08 ||
								Sensors[i].Angle > 0xF8))) {
						tileDist = i;
					}
				}
			}
			if (tileDist <= -1) {
				checkDist = -1;
			}
			else {
				Sensors[0].Y = Sensors[1].Y = Sensors[2].Y = Sensors[tileDist].Y;
				Sensors[0].Angle = Sensors[1].Angle = Sensors[2].Angle =
					Sensors[tileDist].Angle;
				Sensors[4].X = Sensors[1].X;
				Sensors[4].Y = Sensors[0].Y - CollisionOuter.Bottom;
			}
			if (Sensors[0].Angle < 0xDE && Sensors[0].Angle > 0x80) {
				CollisionEntity->CollisionMode = CMODE_LWALL;
			}
			if (Sensors[0].Angle > 0x22 && Sensors[0].Angle < 0x80) {
				CollisionEntity->CollisionMode = CMODE_RWALL;
			}
			break;

		case CMODE_LWALL:
			Sensors[3].X += xVel;
			Sensors[3].Y += yVel;
			if (CollisionEntity->GroundSpeed != 0.0f) {
				CheckVerticalCollision(&Sensors[3], CollisionEntity->GroundSpeed < 0.0f);
			}
			if (Sensors[3].Collided) {
				yVel = 0.0f;
				checkDist = -1;
			}
			for (int i = 0; i < 3; i++) {
				Sensors[i].X += xVel;
				Sensors[i].Y += yVel;
				CheckHorizontalPosition(&Sensors[i], true);
				if (Sensors[i].Collided &&
					(tileDist == -1 || Sensors[i].X < Sensors[tileDist].X)) {
					tileDist = i;
				}
			}
			if (tileDist <= -1) {
				checkDist = -1;
			}
			else {
				Sensors[0].X = Sensors[1].X = Sensors[2].X = Sensors[tileDist].X;
				Sensors[0].Angle = Sensors[1].Angle = Sensors[2].Angle =
					Sensors[tileDist].Angle;
				Sensors[4].X = Sensors[0].X - CollisionOuter.Bottom;
				Sensors[4].Y = Sensors[1].Y;
			}
			if (Sensors[0].Angle > 0xE2) {
				CollisionEntity->CollisionMode = CMODE_FLOOR;
			}
			if (Sensors[0].Angle < 0x9E) {
				CollisionEntity->CollisionMode = CMODE_ROOF;
			}
			break;

		case CMODE_ROOF:
			Sensors[3].X += xVel;
			Sensors[3].Y += yVel;
			if (CollisionEntity->GroundSpeed > 0.0f) {
				CheckHorizontalCollision(&Sensors[3], false);
			}
			else if (CollisionEntity->GroundSpeed < 0.0f) {
				CheckHorizontalCollision(&Sensors[3], true);
			}

			if (Sensors[3].Collided) {
				xVel = 0.0f;
				checkDist = -1;
			}
			for (int i = 0; i < 3; i++) {
				Sensors[i].X += xVel;
				Sensors[i].Y += yVel;
				CheckVerticalPosition(&Sensors[i], false);
				if (Sensors[i].Collided &&
					(tileDist == -1 || Sensors[i].Y > Sensors[tileDist].Y)) {
					tileDist = i;
				}
			}
			if (tileDist <= -1) {
				checkDist = -1;
			}
			else {
				Sensors[0].Y = Sensors[1].Y = Sensors[2].Y = Sensors[tileDist].Y;
				Sensors[0].Angle = Sensors[1].Angle = Sensors[2].Angle =
					Sensors[tileDist].Angle;
				Sensors[4].X = Sensors[1].X;
				Sensors[4].Y = Sensors[0].Y + CollisionOuter.Bottom + 1.0f;
			}
			if (Sensors[0].Angle > 0xA2) {
				CollisionEntity->CollisionMode = CMODE_LWALL;
			}
			if (Sensors[0].Angle < 0x5E) {
				CollisionEntity->CollisionMode = CMODE_RWALL;
			}
			break;

		case CMODE_RWALL:
			Sensors[3].X += xVel;
			Sensors[3].Y += yVel;
			if (CollisionEntity->GroundSpeed != 0.0f) {
				CheckVerticalCollision(&Sensors[3], CollisionEntity->GroundSpeed > 0.0f);
			}
			if (Sensors[3].Collided) {
				yVel = 0.0f;
				checkDist = -1;
			}
			for (int i = 0; i < 3; i++) {
				Sensors[i].X += xVel;
				Sensors[i].Y += yVel;
				CheckHorizontalPosition(&Sensors[i], false);
				if (Sensors[i].Collided &&
					(tileDist == -1 || Sensors[i].X > Sensors[tileDist].X)) {
					tileDist = i;
				}
			}
			if (tileDist <= -1) {
				checkDist = -1;
			}
			else {
				Sensors[0].X = Sensors[1].X = Sensors[2].X = Sensors[tileDist].X;
				Sensors[0].Angle = Sensors[1].Angle = Sensors[2].Angle =
					Sensors[tileDist].Angle;
				Sensors[4].X = Sensors[0].X + CollisionOuter.Bottom + 1.0f;
				Sensors[4].Y = Sensors[1].Y;
			}
			if (Sensors[0].Angle < 0x1E) {
				CollisionEntity->CollisionMode = CMODE_FLOOR;
			}
			if (Sensors[0].Angle > 0x62) {
				CollisionEntity->CollisionMode = CMODE_ROOF;
			}
			break;
		}

		if (tileDist != -1) {
			CollisionEntity->Angle = Sensors[0].Angle;
		}
		if (!Sensors[3].Collided) {
			SetPathGripSensors(Sensors);
		}
		else {
			checkDist = -2;
		}
	}

	bool grounded = (Sensors[0].Collided || Sensors[1].Collided || Sensors[2].Collided);

	float gripSpeed = CollisionEntity->GroundSpeed;

	switch (CollisionEntity->CollisionMode) {
	case CMODE_FLOOR:
	case CMODE_ROOF: {
		bool isFloor = CollisionEntity->CollisionMode == CMODE_FLOOR;
		if (grounded) {
			CollisionEntity->Angle = Sensors[0].Angle;
			if (!Sensors[3].Collided) {
				CollisionEntity->X = Sensors[4].X;
			}
			else {
				PushOffWall(CollisionEntity, gripSpeed);
				CollisionEntity->GroundSpeed = CollisionEntity->SpeedX = 0.0f;
			}
			CollisionEntity->Y = Sensors[4].Y;
		}
		else {
			if (Sensors[3].Collided) {
				PushOffWall(CollisionEntity, gripSpeed);
			}
			SetAirborne(CollisionEntity);
			if (!Sensors[3].Collided) {
				CollisionEntity->X += CollisionEntity->SpeedX;
			}
			else {
				CollisionEntity->GroundSpeed = CollisionEntity->SpeedX = 0.0f;
			}

			if (isFloor) {
				CollisionEntity->Y += CollisionEntity->SpeedY;
			}
			else {
				CollisionEntity->Y = Sensors[4].Y;
			}
		}
		break;
	}

	case CMODE_LWALL:
	case CMODE_RWALL:
		if (Sensors[3].Collided) {
			PushOffWall(CollisionEntity, gripSpeed);
		}

		if (grounded) {
			CollisionEntity->Angle = Sensors[0].Angle;
		}
		else {
			SetAirborne(CollisionEntity);
		}

		if (!Sensors[3].Collided) {
			CollisionEntity->X = Sensors[4].X;
			CollisionEntity->Y = Sensors[4].Y;
		}
		else {
			CollisionEntity->GroundSpeed = 0.0f;
			CollisionEntity->X = Sensors[4].X;
		}
		break;
	}
}

void Scene::ProcessAirCollision(bool isUp) {
	int movingDown = 0, movingUp = 0, movingLeft = 0, movingRight = 0;
	float offset = UseCollisionOffset ? (isUp ? -CollisionOffset : CollisionOffset) : 0.0f;

	if (CollisionEntity->SpeedX >= 0.0f) {
		movingRight = 1;
		Sensors[0].X = CollisionEntity->X + CollisionOuter.Right;
		Sensors[0].Y = CollisionEntity->Y + offset;
	}
	if (CollisionEntity->SpeedX <= 0.0f) {
		movingLeft = 1;
		Sensors[1].X = CollisionEntity->X + CollisionOuter.Left - 1.0f;
		Sensors[1].Y = CollisionEntity->Y + offset;
	}

	Sensors[2].X = CollisionEntity->X + CollisionOuter.Left + 1.0f;
	Sensors[3].X = CollisionEntity->X + CollisionOuter.Right - 2.0f;
	Sensors[4].X = Sensors[2].X;
	Sensors[5].X = Sensors[3].X;

	for (int i = 0; i < 6; i++) {
		Sensors[i].Collided = false;
	}

	const int floorSensor1 = isUp ? 4 : 2;
	const int floorSensor2 = isUp ? 5 : 3;
	const int roofSensor1 = isUp ? 2 : 4;
	const int roofSensor2 = isUp ? 3 : 5;

	if ((!isUp && CollisionEntity->SpeedY >= 0.0f) ||
		(isUp && CollisionEntity->SpeedY <= 0.0f)) {
		movingDown = 1;
		Sensors[floorSensor1].Y = CollisionEntity->Y +
			(isUp ? CollisionOuter.Top - 1.0f : CollisionOuter.Bottom);
		Sensors[floorSensor2].Y = Sensors[floorSensor1].Y;
	}

	if (abs(CollisionEntity->SpeedX) > 1.0f || (!isUp && CollisionEntity->SpeedY < 0.0f) ||
		(isUp && CollisionEntity->SpeedY > 0.0f)) {
		movingUp = 1;
		Sensors[roofSensor1].Y = CollisionEntity->Y +
			(isUp ? CollisionOuter.Bottom : CollisionOuter.Top - 1.0f);
		Sensors[roofSensor2].Y = Sensors[roofSensor1].Y;
	}

	// NOTE: If the hitbox is small, we need to check more often
	float stepSize = (CollisionOuter.Bottom >= 14) ? 8.0f : 2.0f;
	int cnt =
		(int)(fmax(abs(CollisionEntity->SpeedX), abs(CollisionEntity->SpeedY)) / stepSize) +
		1;

	float velX = CollisionEntity->SpeedX / (float)cnt;
	float velY = CollisionEntity->SpeedY / (float)cnt;
	float velX2 = CollisionEntity->SpeedX - velX * (cnt - 1);
	float velY2 = CollisionEntity->SpeedY - velY * (cnt - 1);

	while (cnt > 0) {
		if (cnt == 1) {
			velX = velX2;
			velY = velY2;
		}
		cnt--;

		if (movingRight == 1) {
			Sensors[0].X += velX;
			Sensors[0].Y += velY;
			CheckHorizontalCollision(&Sensors[0], true);

			if (Sensors[0].Collided) {
				movingRight = 2;
			}
			else if (CollisionEntity->SpeedX < 2.0f && offset != 0.0f) {
				Sensors[0].Y -= offset * 2.0f;
				CheckHorizontalCollision(&Sensors[0], true);
				if (Sensors[0].Collided) {
					movingRight = 2;
				}
				Sensors[0].Y += offset * 2.0f;
			}
		}
		if (movingLeft == 1) {
			Sensors[1].X += velX;
			Sensors[1].Y += velY;
			CheckHorizontalCollision(&Sensors[1], false);

			if (Sensors[1].Collided) {
				movingLeft = 2;
			}
			else if (CollisionEntity->SpeedX > -2.0f && offset != 0.0f) {
				Sensors[1].Y -= offset * 2.0f;
				CheckHorizontalCollision(&Sensors[1], false);
				if (Sensors[1].Collided) {
					movingLeft = 2;
				}
				Sensors[1].Y += offset * 2.0f;
			}
		}

		for (int side = 0; side < 2; side++) {
			int* moving = side ? &movingLeft : &movingRight;
			if (*moving != 2) {
				continue;
			}

			CollisionEntity->SpeedX = 0.0f;
			CollisionEntity->GroundSpeed = 0.0f;
			CollisionEntity->X = side ? (Sensors[1].X - CollisionOuter.Left + 1.0f)
						  : (Sensors[0].X - CollisionOuter.Right);

			Sensors[2].X = Sensors[4].X =
				(CollisionEntity->X + CollisionOuter.Left + 1.0f);
			Sensors[3].X = Sensors[5].X =
				(CollisionEntity->X + CollisionOuter.Right - 2.0f);

			velX = velX2 = 0.0f;
			*moving = 3;
		}

		if (movingDown == 1) {
			for (int i : {floorSensor1, floorSensor2}) {
				if (!Sensors[i].Collided) {
					Sensors[i].X += velX;
					Sensors[i].Y += velY;
					CheckVerticalCollision(&Sensors[i], !isUp);
				}
			}
			if (Sensors[floorSensor1].Collided || Sensors[floorSensor2].Collided) {
				movingDown = 2;
				cnt = 0;
			}
		}

		if (movingUp == 1) {
			for (int i : {roofSensor1, roofSensor2}) {
				if (!Sensors[i].Collided) {
					Sensors[i].X += velX;
					Sensors[i].Y += velY;
					CheckVerticalCollision(&Sensors[i], isUp);
				}
			}
			if (Sensors[roofSensor1].Collided || Sensors[roofSensor2].Collided) {
				movingUp = 2;
				cnt = 0;
			}
		}
	}

	if (movingRight < 2 && movingLeft < 2) {
		CollisionEntity->X += CollisionEntity->SpeedX;
	}

	if (movingUp < 2 && movingDown < 2) {
		CollisionEntity->Y += CollisionEntity->SpeedY;
		return;
	}

	if (movingDown == 2) {
		CollisionEntity->OnGround = true;

		bool both = Sensors[floorSensor1].Collided && Sensors[floorSensor2].Collided;
		bool useSensor2 =
			(both &&
				(isUp ? Sensors[floorSensor1].Y <= Sensors[floorSensor2].Y
				      : Sensors[floorSensor1].Y >= Sensors[floorSensor2].Y)) ||
			(!Sensors[floorSensor1].Collided);
		int finalSensor = useSensor2 ? floorSensor2 : floorSensor1;

		CollisionEntity->Y = Sensors[finalSensor].Y -
			(isUp ? (CollisionOuter.Top - 1.0f) : CollisionOuter.Bottom);
		CollisionEntity->Angle = Sensors[finalSensor].Angle;

		int ang = CollisionEntity->Angle & 0xFF;
		int lWallMin = isUp ? 0xA2 : 0xA0;
		int lWallMax = isUp ? 0xE0 : 0xDE;
		int rWallMin = isUp ? 0x20 : 0x22;
		int rWallMax = isUp ? 0x5E : 0x60;

		if (ang > lWallMin && ang < lWallMax &&
			CollisionEntity->CollisionMode != CMODE_LWALL) {
			CollisionEntity->CollisionMode = CMODE_LWALL;
			CollisionEntity->X -= 4.0f;
		}
		else if (ang > rWallMin && ang < rWallMax &&
			CollisionEntity->CollisionMode != CMODE_RWALL) {
			CollisionEntity->CollisionMode = CMODE_RWALL;
			CollisionEntity->X += 4.0f;
		}

		float speed = 0.0f;
		if (!isUp) {
			if (ang < 0x80) {
				if (ang < 0x10) {
					speed = CollisionEntity->SpeedX;
				}
				else {
					speed = (abs(CollisionEntity->SpeedX) <=
							abs(CollisionEntity->SpeedY /
								(ang >= 0x20 ? 1.0f : 2.0f)))
						? (CollisionEntity->SpeedY /
							  (ang >= 0x20 ? 1.0f : 2.0f))
						: CollisionEntity->SpeedX;
				}
			}
			else {
				if (ang > 0xF0) {
					speed = CollisionEntity->SpeedX;
				}
				else {
					speed = (abs(CollisionEntity->SpeedX) <=
							abs(CollisionEntity->SpeedY /
								(ang <= 0xE0 ? 1.0f : 2.0f)))
						? -(CollisionEntity->SpeedY /
							  (ang <= 0xE0 ? 1.0f : 2.0f))
						: CollisionEntity->SpeedX;
				}
			}
		}
		else {
			float speedX = CollisionEntity->SpeedX;
			float speedY = CollisionEntity->SpeedY;
			if (ang > 0x70 && ang < 0x90) {
				speed = -speedX;
			}
			else if (ang > 0x00 && ang <= 0x70) {
				float div = ang <= 0x60 ? 1.0f : 2.0f;
				speed = (abs(speedX) <= abs(speedY / div)) ? (speedY / div) : -speedX;
			}
			else {
				float div = (ang >= 0x90 && ang < 0xA0) ? 2.0f : 1.0f;
				speed = (abs(speedX) <= abs(speedY / div)) ? -(speedY / div) : -speedX;
			}
		}

		CollisionEntity->GroundSpeed = fmax(-24.0f, fmin(24.0f, speed));
		CollisionEntity->SpeedX = CollisionEntity->GroundSpeed;
		CollisionEntity->SpeedY = 0.0f;
	}

	if (movingUp == 2) {
		bool both = Sensors[roofSensor1].Collided && Sensors[roofSensor2].Collided;
		bool useSensor2 = (both ? (isUp ? Sensors[roofSensor1].Y >= Sensors[roofSensor2].Y
						: Sensors[roofSensor1].Y <= Sensors[roofSensor2].Y)
					: Sensors[roofSensor2].Collided);
		int finalS = useSensor2 ? roofSensor2 : roofSensor1;
		int sensorAngle = Sensors[finalS].Angle & 0xFF;

		CollisionEntity->Y = Sensors[finalS].Y -
			(isUp ? CollisionOuter.Bottom : CollisionOuter.Top - 1.0f);

		bool landLeft, landRight, velocityCheck;
		if (!isUp) {
			landLeft = (sensorAngle > 0x9E && sensorAngle < 0xC1);
			landRight = (sensorAngle < 0x62);
			velocityCheck = (CollisionEntity->SpeedY < -abs(CollisionEntity->SpeedX));
		}
		else {
			landLeft = (sensorAngle >= 0xC0 && sensorAngle < 0xE2);
			landRight = (sensorAngle > 0x1E && sensorAngle <= 0x40);
			velocityCheck = (CollisionEntity->SpeedY > abs(CollisionEntity->SpeedX));
		}

		if ((landLeft || landRight) && velocityCheck) {
			CollisionEntity->OnGround = true;
			CollisionEntity->Angle = sensorAngle;
			CollisionEntity->CollisionMode = landRight ? CMODE_RWALL : CMODE_LWALL;
			CollisionEntity->X += landRight ? 4.0f : -4.0f;
			CollisionEntity->Y += isUp ? 2.0f : -2.0f;

			float multi;
			if (!isUp) {
				multi = landRight ? (sensorAngle <= 0x60 ? 1.0f : 0.5f)
						  : (sensorAngle >= 0xA0 ? -1.0f : -0.5f);
			}
			else {
				multi = landRight ? (sensorAngle >= 0x20 ? 1.0f : 0.5f)
						  : (sensorAngle <= 0xE0 ? -1.0f : -0.5f);
			}

			CollisionEntity->GroundSpeed = CollisionEntity->SpeedY * multi;
		}

		if (!isUp ? CollisionEntity->SpeedY < 0.0f : CollisionEntity->SpeedY > 0.0f) {
			CollisionEntity->SpeedY = 0.0f;
		}
	}
}

void Scene::CheckVerticalPosition(CollisionSensor* sensor, bool isFloor) {
	int posX = (int)std::floor(sensor->X);
	int posY = (int)std::floor(sensor->Y);
	int startY = posY;

	if (CollisionEntity->CollisionPlane < 0 ||
		CollisionEntity->CollisionPlane >= (int)Scene::TileCfg.size()) {
		return;
	}

	TileConfig* tileCfgBase = Scene::TileCfg[CollisionEntity->CollisionPlane];
	int targetBit = (isFloor != (CollisionEntity->TileCollisions == TILECOLLISION_UP)) ? 1 : 2;

	int layerID = 1;
	for (size_t l = 0; l < Layers.size(); ++l, layerID <<= 1) {
		if (CollisionEntity->CollisionLayers & layerID) {
			if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
				continue;
			}

			TileLayer* layer = (TileLayer*)Layers[l];
			if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE)) {
				continue;
			}

			int colX = posX + layer->OffsetX;
			int colY = posY + layer->OffsetY;
			int cy = isFloor ? (Math::RoundDown(colY, TileHeight) - TileHeight)
					 : (Math::RoundDown(colY, TileHeight) + TileHeight);
			int step = isFloor ? TileHeight : -TileHeight;

			if (colX >= 0 && colX < TileWidth * layer->Width) {
				for (int i = 0; i < 3; ++i) {
					if (cy >= 0 && cy < TileHeight * layer->Height) {
						int tileID = layer->Tiles[(colX / TileWidth) +
							((cy / TileHeight) << layer->WidthInBits)];
						int collBits =
							(CollisionEntity->CollisionPlane == 0)
							? ((tileID & TILE_COLLA_MASK) >> 28)
							: ((tileID & TILE_COLLB_MASK) >> 26);

						if ((tileID & TILE_IDENT_MASK) != EmptyTile &&
							(collBits & targetBit)) {
							int tileFlipOffset =
								(((!!(tileID & TILE_FLIPY_MASK))
									 << 1) |
									(!!(tileID &
										TILE_FLIPX_MASK))) *
								TileCount;
							TileConfig* tileCfg =
								&tileCfgBase
									[(tileID &
										 TILE_IDENT_MASK) +
										tileFlipOffset];

							int mask = isFloor
								? tileCfg->CollisionTop[colX %
									  Scene::TileWidth]
								: tileCfg->CollisionBottom[colX %
									  Scene::TileWidth];
							int ty = cy + mask;
							int tileAngle = isFloor
								? tileCfg->AngleTop
								: tileCfg->AngleBottom;

							if (mask < 0xFF) {
								if (!sensor->Collided ||
									(isFloor ? startY >= ty - layer->OffsetY
										 : startY <= ty - layer->OffsetY)) {
									if (abs(colY - ty) <=
										CollisionTolerance) {
										bool angleValid =
											false;
										if (isFloor) {
											angleValid = (abs(sensor->Angle -
													      tileAngle) <=
													FloorAngleTolerance ||
												abs(sensor->Angle -
													tileAngle +
													0x100) <=
													FloorAngleTolerance ||
												abs(sensor->Angle -
													tileAngle -
													0x100) <=
													FloorAngleTolerance);
										}
										else {
											angleValid =
												(abs(sensor->Angle -
													 tileAngle) <=
													RoofAngleTolerance);
										}

										if (angleValid) {
											sensor->Collided =
												true;
											sensor->Angle =
												tileAngle;
											sensor->Y = (float)(ty -
												layer->OffsetY);
											startY = ty - layer->OffsetY;
											i = 3;
										}
									}
								}
							}
						}
					}
					cy += step;
				}
			}
		}
	}
}

void Scene::CheckHorizontalPosition(CollisionSensor* sensor, bool isLeft) {
	int posX = (int)std::floor(sensor->X);
	int posY = (int)std::floor(sensor->Y);
	int startX = posX;

	if (CollisionEntity->CollisionPlane < 0 ||
		CollisionEntity->CollisionPlane >= (int)Scene::TileCfg.size()) {
		return;
	}

	TileConfig* tileCfgBase = Scene::TileCfg[CollisionEntity->CollisionPlane];

	int layerID = 1;
	for (size_t l = 0; l < Layers.size(); ++l, layerID <<= 1) {
		if (CollisionEntity->CollisionLayers & layerID) {
			if (Layers[l]->Type != SceneLayer::TYPE_TILE) {
				continue;
			}

			TileLayer* layer = (TileLayer*)Layers[l];
			if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE)) {
				continue;
			}

			int colX = posX + layer->OffsetX;
			int colY = posY + layer->OffsetY;
			int cx = isLeft ? (Math::RoundDown(colX, TileWidth) - TileWidth)
					: (Math::RoundDown(colX, TileWidth) + TileWidth);
			int step = isLeft ? TileWidth : -TileWidth;

			if (colY >= 0 && colY < TileHeight * layer->Height) {
				for (int i = 0; i < 3; ++i) {
					if (cx >= 0 && cx < TileWidth * layer->Width) {
						int tileID = layer->Tiles[(cx / TileWidth) +
							((colY / TileHeight)
								<< layer->WidthInBits)];
						int collBits =
							(CollisionEntity->CollisionPlane == 0)
							? ((tileID & TILE_COLLA_MASK) >> 28)
							: ((tileID & TILE_COLLB_MASK) >> 26);

						if ((tileID & TILE_IDENT_MASK) != EmptyTile &&
							((collBits & 2) || (collBits & 1))) {
							int tileFlipOffset =
								(((!!(tileID & TILE_FLIPY_MASK))
									 << 1) |
									(!!(tileID &
										TILE_FLIPX_MASK))) *
								TileCount;
							TileConfig* tileCfg =
								&tileCfgBase
									[(tileID &
										 TILE_IDENT_MASK) +
										tileFlipOffset];

							int mask = isLeft
								? tileCfg->CollisionLeft[colY %
									  Scene::TileHeight]
								: tileCfg->CollisionRight[colY %
									  Scene::TileHeight];
							int tx = cx + mask;
							int tileAngle = isLeft
								? tileCfg->AngleLeft
								: tileCfg->AngleRight;

							if (mask < 0xFF) {
								if (!sensor->Collided ||
									(isLeft ? startX >= tx - layer->OffsetX
										: startX <= tx - layer->OffsetX)) {
									if (abs(colX - tx) <=
											CollisionTolerance &&
										abs(sensor->Angle -
											tileAngle) <=
											WallAngleTolerance) {
										sensor->Collided =
											true;
										sensor->Angle =
											tileAngle;
										sensor->X = (float)(tx -
											layer->OffsetX);
										startX = tx - layer->OffsetX;
										i = 3;
									}
								}
							}
						}
					}
					cx += step;
				}
			}
		}
	}
}

void Scene::CheckVerticalCollision(CollisionSensor* sensor, bool isFloor) {
	int posX = (int)std::floor(sensor->X);
	int posY = (int)std::floor(sensor->Y);

	if (CollisionEntity->CollisionPlane < 0 || CollisionEntity->CollisionPlane >= (int)Scene::TileCfg.size()) {
		return;
	}

	TileConfig* tileCfgBase = Scene::TileCfg[CollisionEntity->CollisionPlane];
	int targetBit = (isFloor != (CollisionEntity->TileCollisions == TILECOLLISION_UP)) ? 1 : 2;

	bool found = false;
	int collideAngle = 0;
	int collidePos = 0;

	int layerID = 1;
	for (size_t l = 0; l < Layers.size(); ++l, layerID <<= 1) {
		if (!(CollisionEntity->CollisionLayers & layerID) || Layers[l]->Type != SceneLayer::TYPE_TILE) {
			continue;
		}

		TileLayer* layer = (TileLayer*)Layers[l];
		if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE)) {
			continue;
		}

		int colX = posX + layer->OffsetX;
		int colY = posY + layer->OffsetY;
		if (colX < 0 || colX >= TileWidth * layer->Width) {
			continue;
		}

		int cy = isFloor ? (Math::RoundDown(colY, TileHeight) - TileHeight) : (Math::RoundDown(colY, TileHeight) + TileHeight);
		int step = isFloor ? TileHeight : -TileHeight;
		for (int i = 0; i < 3; ++i, cy += step) {
			if (cy < 0 || cy >= TileHeight * layer->Height) {
				continue;
			}

			int tileID = layer->Tiles[(colX / TileWidth) + ((cy / TileHeight) << layer->WidthInBits)];
			int collBits = (CollisionEntity->CollisionPlane == 0) ? ((tileID & TILE_COLLA_MASK) >> 28) : ((tileID & TILE_COLLB_MASK) >> 26);
			if ((tileID & TILE_IDENT_MASK) == EmptyTile || !(collBits & targetBit)) {
				continue;
			}

			int tileFlipOffset = (((!!(tileID & TILE_FLIPY_MASK)) << 1) | (!!(tileID & TILE_FLIPX_MASK))) * TileCount;
			TileConfig* tileCfg = &tileCfgBase[(tileID & TILE_IDENT_MASK) + tileFlipOffset];

			int mask = isFloor ? tileCfg->CollisionTop[colX & 0xF] : tileCfg->CollisionBottom[colX & 0xF];
			if (mask >= 0xFF) {
				continue;
			}

			int ty = cy + mask;
			bool isPast = isFloor ? (colY >= ty) : (colY < ty);
			if (!isPast || abs(colY - ty) > CollisionMinimumDistance) {
				continue;
			}

			int worldY = ty - layer->OffsetY;

			if (!found || (isFloor ? worldY < collidePos : worldY > collidePos)) {
				found = true;
				collidePos = worldY;
				collideAngle = isFloor ? tileCfg->AngleTop : tileCfg->AngleBottom;
			}
			break;
		}
	}

	if (found) {
		sensor->Collided = true;
		sensor->Angle = collideAngle;
		sensor->Y = (float)collidePos;
	}
}

void Scene::CheckHorizontalCollision(CollisionSensor* sensor, bool isLeft) {
	int posX = (int)std::floor(sensor->X);
	int posY = (int)std::floor(sensor->Y);

	if (CollisionEntity->CollisionPlane < 0 || CollisionEntity->CollisionPlane >= (int)Scene::TileCfg.size()) {
		return;
	}

	TileConfig* tileCfgBase = Scene::TileCfg[CollisionEntity->CollisionPlane];

	bool found = false;
	int collideAngle = 0;
	int collidePos = 0;

	int layerID = 1;
	for (size_t l = 0; l < Layers.size(); ++l, layerID <<= 1) {
		if (!(CollisionEntity->CollisionLayers & layerID) || Layers[l]->Type != SceneLayer::TYPE_TILE) {
			continue;
		}

		TileLayer* layer = (TileLayer*)Layers[l];
		if (!(layer->Flags & SceneLayer::FLAGS_COLLIDEABLE)) {
			continue;
		}

		int colX = posX + layer->OffsetX;
		int colY = posY + layer->OffsetY;
		if (colY < 0 || colY >= TileHeight * layer->Height) {
			continue;
		}

		int cx = isLeft ? (Math::RoundDown(colX, TileWidth) - TileWidth) : (Math::RoundDown(colX, TileWidth) + TileWidth);
		int step = isLeft ? TileWidth : -TileWidth;
		for (int i = 0; i < 3; ++i, cx += step) {
			if (cx < 0 || cx >= TileWidth * layer->Width) {
				continue;
			}

			int tileID = layer->Tiles[(cx / TileWidth) + ((colY / TileHeight) << layer->WidthInBits)];
			int collBits = (CollisionEntity->CollisionPlane == 0) ? ((tileID & TILE_COLLA_MASK) >> 28) : ((tileID & TILE_COLLB_MASK) >> 26);
			if ((tileID & TILE_IDENT_MASK) == EmptyTile || !(collBits & 2)) {
				continue;
			}

			int tileFlipOffset = (((!!(tileID & TILE_FLIPY_MASK)) << 1) | (!!(tileID & TILE_FLIPX_MASK))) * TileCount;
			TileConfig* tileCfg = &tileCfgBase[(tileID & TILE_IDENT_MASK) + tileFlipOffset];

			int mask = isLeft ? tileCfg->CollisionLeft[colY & 0xF] : tileCfg->CollisionRight[colY & 0xF];
			if (mask >= 0xFF) {
				continue;
			}

			int tx = cx + mask;
			bool isPast = isLeft ? (colX >= tx) : (colX <= tx);
			if (!isPast || abs(colX - tx) > 14) {
				continue;
			}

			int worldX = tx - layer->OffsetX;
			if (!found || (isLeft ? worldX < collidePos : worldX > collidePos)) {
				found = true;
				collidePos = worldX;
				collideAngle = isLeft ? tileCfg->AngleLeft : tileCfg->AngleRight;
			}
			break;
		}
	}

	if (found) {
		sensor->Collided = true;
		sensor->Angle = collideAngle;
		sensor->X = (float)collidePos;
	}
}
