#include <Engine/Bytecode/ScriptEntity.h>
#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/SourceFileMap.h>
#include <Engine/Bytecode/StandardLibrary.h>
#include <Engine/Application.h>
#include <Engine/Audio/AudioManager.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Filesystem/File.h>
#include <Engine/Hashing/CombinedHash.h>
#include <Engine/Includes/StandardSDL2.h>
#include <Engine/IO/ResourceStream.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#include <Engine/Scene.h>

#include <HSL/GarbageCollector.h>
#include <HSL/TypeImpl/TypeImpl.h>

// #region Life Cycle
ScriptManager::ScriptManager() {
	ImplAnimator = new AnimatorImpl(this);
	ImplFont = new FontImpl(this);
	ImplEntity = new EntityImpl(this);
	ImplMaterial = new MaterialImpl(this);
	ImplShader = new ShaderImpl(this);
	ImplTexture = new TextureImpl(this);

	hsl::TypeImpl::ExposeClass(this, ImplFunction->Class);
	hsl::TypeImpl::ExposeClass(this, ImplMap->Class);
	hsl::TypeImpl::ExposeClass(this, ImplStream->Class);

#if defined(DEVELOPER_MODE) && defined(VM_DEBUG)
#if defined(WIN32) || defined(LINUX) || defined(MACOSX)
	BreakpointsEnabled = true;
#endif
	Application::Settings->GetBool("dev", "enableScriptBreakpoints", &BreakpointsEnabled);
#endif
}
ScriptManager::~ScriptManager() {
	Registry.clear();
	UserdataMap.clear();

	// This has to be done here because it uses functions that are overridden by this class
	Clear();

	if (ImplAnimator) {
		delete ImplAnimator;
		ImplAnimator = nullptr;
	}
	if (ImplFont) {
		delete ImplFont;
		ImplFont = nullptr;
	}
	if (ImplEntity) {
		delete ImplEntity;
		ImplEntity = nullptr;
	}
	if (ImplMaterial) {
		delete ImplMaterial;
		ImplMaterial = nullptr;
	}
	if (ImplShader) {
		delete ImplShader;
		ImplShader = nullptr;
	}
	if (ImplTexture) {
		delete ImplTexture;
		ImplTexture = nullptr;
	}
}
void ScriptManager::Init() {
	hsl::ScriptManager::Init();

	ScriptEntity::Init();

#ifdef HSL_STDLIB
	StandardLibrary::Init();
#endif
}
void ScriptManager::Dispose() {
	hsl::ScriptManager::Dispose();
}
bool ScriptManager::ShouldLogGarbageCollection() {
	return true;
}
void ScriptManager::LogGarbageCollection(size_t startSize) {
	Log::Print(Log::LOG_INFO,
		"%04X: Freed garbage from %u to %u (%d), next GC at %d",
		Scene::Frame,
		(Uint32)startSize,
		(Uint32)GC->GarbageSize,
		(int)(GC->GarbageSize - startSize),
		(int)GC->NextGC);
}
void ScriptManager::MarkRoots(hsl::GarbageCollector* gc) {
	// Mark objects
	for (Entity* ent = Scene::ObjectFirst; ent; ent = ent->NextSceneEntity) {
		ScriptEntity* scriptEntity = (ScriptEntity*)ent;
		gc->GrayObject(scriptEntity->Instance);
	}

	// Mark model materials
	for (size_t i = 0; i < Material::List.size(); i++) {
		gc->GrayObject(Material::List[i]->Object);
	}
}
void ScriptManager::MarkEntity(hsl::GarbageCollector* gc, Obj* object) {
	ObjEntity* entity = (ObjEntity*)object;
	if (entity->EntityPtr) {
		((ScriptEntity*)entity->EntityPtr)->MarkForGarbageCollection();
	}
}
// #endregion

// #region Registry
Obj* ScriptManager::RegistryAdd(void* ptr, Obj* obj) {
	if (ptr == nullptr || obj == nullptr) {
		return nullptr;
	}

	if (Registry.count(ptr)) {
		return RegistryGet(ptr);
	}

	Registry[ptr] = obj;
	UserdataMap[obj] = ptr;

	return obj;
}
Obj* ScriptManager::RegistryGet(void* ptr) {
	if (ptr == nullptr || Registry.count(ptr) == 0) {
		return nullptr;
	}

	return Registry[ptr];
}
void* ScriptManager::RegistryGet(Obj* obj) {
	if (obj == nullptr || UserdataMap.count(obj) == 0) {
		return nullptr;
	}

	return UserdataMap[obj];
}
void ScriptManager::RegistryRemove(void* ptr) {
	if (ptr != nullptr && Registry.count(ptr)) {
		UserdataMap.erase(Registry[ptr]);
		Registry.erase(ptr);
	}
}
void ScriptManager::RegistryRemove(Obj* obj) {
	if (obj != nullptr && UserdataMap.count(obj)) {
		Registry.erase(UserdataMap[obj]);
		UserdataMap.erase(obj);
	}
}
void ScriptManager::OnDestroyObject(Obj* object) {
	RegistryRemove(object);
}
// #endregion

// #region Errors and Debugging
void ScriptManager::Print(const char* text) {
	Log::Print(Log::LOG_INFO, "%s", text);
}
hsl_ErrorResponse ScriptManager::HandleRuntimeError(VMThread* thread, hsl_Result error, const char* text) {
	bool isBranchLimit = error == HSL_HIT_BRANCH_LIMIT;

	Log::Print(isBranchLimit ? Log::LOG_WARN : Log::LOG_ERROR, "%s", text);

	if (thread->InREPL()) {
		return HSL_ERROR_RES_CONTINUE;
	}

	if (error != HSL_SCRIPT_ERROR) {
		thread->PrintStack();

		if (thread->InstructionIgnoreMap[isBranchLimit ? 1 : 0]) {
			return isBranchLimit ? HSL_ERROR_RES_EXIT : HSL_ERROR_RES_CONTINUE;
		}
	}

	const SDL_MessageBoxButtonData buttonsError[] = {
		{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Exit Game"},
		{0, 2, "Ignore All"},
		{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Continue"},
	};
	const SDL_MessageBoxButtonData buttonsFatal[] = {
		{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Exit Game"},
	};
	const SDL_MessageBoxButtonData buttonsScriptError[] = {
		{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Exit Game"},
		{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Continue"},
	};
	const SDL_MessageBoxButtonData buttonsBranchLimit[] = {
		{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "Exit Game"},
		{0, 2, "Ignore All"},
		{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Exit Frame"},
	};

	SDL_MessageBoxData messageBoxData = {SDL_MESSAGEBOX_ERROR,
		nullptr,
		"Script Error",
		text,
		(int)SDL_arraysize(buttonsError),
		buttonsError,
		nullptr};

	int defaultButton = 2;

	switch (error) {
	case HSL_FATAL_ERROR:
		messageBoxData.numbuttons = (int)SDL_arraysize(buttonsFatal);
		messageBoxData.buttons = buttonsFatal;
		break;
	case HSL_SCRIPT_ERROR:
		messageBoxData.numbuttons = (int)SDL_arraysize(buttonsScriptError);
		messageBoxData.buttons = buttonsScriptError;
		defaultButton = 0;
		break;
	case HSL_HIT_BRANCH_LIMIT:
		messageBoxData.title = "VM Debug";
		messageBoxData.numbuttons = (int)SDL_arraysize(buttonsBranchLimit);
		messageBoxData.buttons = buttonsBranchLimit;
		defaultButton = 0;
		break;
	default:
		break;
	}

	int buttonClicked;
	if (SDL_ShowMessageBox(&messageBoxData, &buttonClicked) < 0) {
		buttonClicked = defaultButton;
	}

	switch (buttonClicked) {
	// Exit Game
	case 1:
		Application::Cleanup();
		exit(-1);
		// NOTE: This is for later, this doesn't actually execute.
		return HSL_ERROR_RES_EXIT;
	// Ignore All
	case 2:
		thread->InstructionIgnoreMap[isBranchLimit ? 1 : 0] = true;
		break;
	}

	// For the branch limit, this exits the frame
	return isBranchLimit ? HSL_ERROR_RES_EXIT : HSL_ERROR_RES_CONTINUE;
}
void ScriptManager::OnImportFailure(VMThread* thread, const char* scriptName) {
	Log::Print(Log::LOG_ERROR, "Could not import \"%s\"!", scriptName);
}
#ifdef VM_DEBUG
void ScriptManager::OnBreakpointEnter(VMThread* thread) {
	WasInterrupted = AudioManager::Interrupted;
	if (!WasInterrupted) {
		AudioManager::SetInterrupted(true);
	}
}
void ScriptManager::OnBreakpointExit(VMThread* thread) {
	if (!WasInterrupted) {
		AudioManager::SetInterrupted(false);
	}
}
Uint32 ScriptManager::GetBranchLimit() {
	int branchLimit = 0;

	if (Application::Settings->GetInteger("dev", "branchLimit", &branchLimit) == true) {
		if (branchLimit < 0) {
			branchLimit = 0;
		}
	}
	else {
		bool useBranchLimit = false;
		if (Application::Settings->GetBool("dev", "branchLimit", &useBranchLimit) &&
			useBranchLimit == true) {
			branchLimit = DEFAULT_BRANCH_LIMIT;
		}
	}

	return (Uint32)branchLimit;
}
char* ScriptManager::ReadSourceFile(const char* sourceFilename) {
	if (!File::Exists(sourceFilename)) {
		return nullptr;
	}

	Stream* stream = File::Open(sourceFilename, File::READ_ACCESS);
	if (!stream) {
		return nullptr;
	}

	size_t size = stream->Length();
	char* text = (char*)Memory::Calloc(size + 1, sizeof(char));
	stream->ReadBytes(text, size);
	stream->Close();

	return text;
}
#endif
// #endregion

// #region With Iteration
bool ScriptManager::IterateWith(VMThread* thread, int state, VMValue receiver, WithIter* it, VMValue* newReceiver) {
	switch (state) {
	case WITH_STATE_INIT:
		return StartWithIterator(thread, receiver, it, newReceiver);
	case WITH_STATE_ITERATE:
		return AdvanceWithIterator(it, newReceiver);
	default:
		return false;
	}
}
bool ScriptManager::StartWithIterator(VMThread* thread, VMValue receiver, WithIter* it, VMValue* newReceiver) {
	if (IS_NULL(receiver)) {
		return false;
	}

	if (!IS_STRING(receiver)) {
		thread->ThrowRuntimeError("Not a valid value for 'with'!");
		return false;
	}

	// iterate through objectlist
	char* objectNameChar = AS_CSTRING(receiver);
	ObjectList* objectList = NULL;
	ObjectRegistry* registry = NULL;
	if (Scene::ObjectRegistries->Exists(objectNameChar)) {
		registry = Scene::ObjectRegistries->Get(objectNameChar);
	}
	else if (Scene::ObjectLists->Exists(objectNameChar)) {
		objectList = Scene::ObjectLists->Get(objectNameChar);
	}

	ScriptEntity* objectStart = NULL;

	// If in list,
	if (objectList) {
		for (Entity* ent = objectList->EntityFirst; ent; ent = ent->NextEntityInList) {
			if (ent->Active && ent->Interactable) {
				objectStart = (ScriptEntity*)ent;
				break;
			}
		}

		if (objectStart) {
			it->entity = objectStart;
			it->entityNext = objectStart->NextEntityInList;
		}
	}
	// Otherwise in registry,
	else if (registry) {
		int count = registry->Count();
		for (int o = 0; o < count; o++) {
			Entity* ent = registry->GetNth(o);
			if (ent && ent->Active && ent->Interactable) {
				objectStart = (ScriptEntity*)ent;
				it->index = o;
				it->registry = registry;
				break;
			}
		}
	}

	if (!objectStart) {
		return false;
	}

	*newReceiver = OBJECT_VAL(objectStart->Instance);

	return true;
}
bool ScriptManager::AdvanceWithIterator(WithIter* it, VMValue* newReceiver) {
	// If in list,
	if (it->entity) {
		for (Entity* ent = (Entity*)it->entityNext; ent; ent = ent->NextEntityInList) {
			if (ent->Active && ent->Interactable) {
				it->entity = ent;
				it->entityNext = ent->NextEntityInList;

				*newReceiver = OBJECT_VAL(((ScriptEntity*)ent)->Instance);
				return true;
			}
		}
	}
	// Otherwise in registry,
	else if (it->registry) {
		ObjectRegistry* registry = (ObjectRegistry*)it->registry;
		if (++it->index < registry->Count()) {
			ScriptEntity* object = (ScriptEntity*)registry->GetNth(it->index);

			*newReceiver = OBJECT_VAL(object->Instance);
			return true;
		}
	}

	return false;
}
// #endregion

// #region GlobalFuncs
ObjClass* ScriptManager::GetClassParent(Obj* object, ObjClass* klass) {
	if (klass->Parent == nullptr && object->Type == OBJ_ENTITY) {
		ObjEntity* entity = (ObjEntity*)object;
		if (entity->EntityPtr && klass != ImplEntity->ParentClass) {
			return ImplEntity->Class;
		}
	}
	return klass->Parent;
}
void ScriptManager::LinkStandardLibrary() {
#ifdef HSL_STDLIB
	StandardLibrary::Link(this);
#endif
}
// #endregion

// #region ObjectFuncs
bool ScriptManager::RunBytecode(VMThread* thread, BytecodeContainer bytecodeContainer, Uint32 filenameHash) {
	hsl::Bytecode* bytecode = ReadBytecode(bytecodeContainer);
	if (!bytecode) {
		return false;
	}

	char filename[13];
	snprintf(filename, sizeof(filename), "%08X.ibc", filenameHash);

	bool succeeded = hsl::ScriptManager::RunBytecode(thread, bytecode, filename, filenameHash);

	delete bytecode;

	return succeeded;
}
bool ScriptManager::CallGlobalFunction(const char* functionName) {
	VMValue callable;
	if (!Globals->GetIfExists(functionName, &callable)) {
		return false;
	}

	if (!IS_CALLABLE(callable)) {
		return false;
	}

	Threads[0].RunValue(callable, 0);
	return true;
}
bool ScriptManager::CallStaticClassFunction(ObjClass* klass, const char* functionName) {
	VMValue callable;
	if (!klass || !klass->Methods->GetIfExists(functionName, &callable)) {
		return false;
	}

	VMThread* thread = &Threads[0];
	VMValue* stackTop = thread->StackTop;
	thread->RunValue(callable, 0);
	thread->StackTop = stackTop;

	return true;
}
bool ScriptManager::CallStaticClassFunction(const char* className, const char* functionName) {
	return CallStaticClassFunction(GetGlobalClass(className), functionName);
}
bool ScriptManager::CallStaticClassFunction(ObjClass* klass, const char* functionName, std::vector<VMValue> args) {
	VMValue callable;
	if (!klass || !klass->Methods->GetIfExists(functionName, &callable)) {
		return false;
	}

	VMThread* thread = &Threads[0];
	VMValue* stackTop = thread->StackTop;

	for (size_t i = 0; i < args.size(); i++) {
		thread->Push(args[i]);
	}

	int numArgs = thread->StackTop - stackTop;
	int minArity, maxArity;
	if (GetArity(callable, minArity, maxArity) && numArgs > maxArity) {
		numArgs = maxArity;
		thread->StackTop = stackTop + numArgs;
	}

	thread->RunValue(callable, numArgs);
	thread->StackTop = stackTop;

	return true;
}
bool ScriptManager::CallStaticClassFunction(const char* className, const char* functionName, std::vector<VMValue> args) {
	return CallStaticClassFunction(GetGlobalClass(className), functionName, args);
}
BytecodeContainer ScriptManager::GetBytecodeFromFilenameHash(Uint32 filenameHash) {
	if (Sources->Exists(filenameHash)) {
		return Sources->Get(filenameHash);
	}

	BytecodeContainer bytecode;
	bytecode.Data = nullptr;
	bytecode.Size = 0;

	std::string filenameForHash = GetBytecodeFilenameForHash(filenameHash);
	const char* filename = filenameForHash.c_str();

	if (!ResourceManager::ResourceExists(filename)) {
		return bytecode;
	}

	ResourceStream* stream = ResourceStream::New(filename);
	if (!stream) {
		// Object doesn't exist?
		return bytecode;
	}

	bytecode.Size = stream->Length();
	bytecode.Data = (Uint8*)Memory::TrackedMalloc("Bytecode::Data", bytecode.Size);
	stream->ReadBytes(bytecode.Data, bytecode.Size);
	stream->Close();

	Sources->Put(filenameHash, bytecode);

	return bytecode;
}
bool ScriptManager::BytecodeForFilenameHashExists(Uint32 filenameHash) {
	if (Sources->Exists(filenameHash)) {
		return true;
	}

	std::string filenameForHash = GetBytecodeFilenameForHash(filenameHash);
	const char* filename = filenameForHash.c_str();

	if (!ResourceManager::ResourceExists(filename)) {
		return false;
	}

	ResourceStream* stream = ResourceStream::New(filename);
	if (!stream) {
		return false;
	}

	stream->Close();

	return true;
}
bool ScriptManager::ScriptExists(const char* name) {
	return BytecodeForFilenameHashExists(MakeFilenameHash(name));
}
bool ScriptManager::ClassExists(const char* objectName) {
	return SourceFileMap::ClassMap->Exists(objectName);
}
bool ScriptManager::ClassExists(Uint32 hash) {
	return SourceFileMap::ClassMap->Exists(hash);
}
bool ScriptManager::LoadScript(VMThread* thread, const char* filename) {
	if (!filename || !*filename) {
		return false;
	}

	Uint32 hash = MakeFilenameHash(filename);
	if (!Sources->Exists(hash)) {
		BytecodeContainer bytecode = GetBytecodeFromFilenameHash(hash);
		if (!bytecode.Data) {
			return false;
		}

		return RunBytecode(thread, bytecode, hash);
	}

	return true;
}
bool ScriptManager::IsScriptLoaded(Uint32 filenameHash) {
	return Sources->Exists(filenameHash);
}
ObjModule* ScriptManager::GetScriptModule(Uint32 filenameHash) {
	if (Modules->Exists(filenameHash)) {
		return Modules->Get(filenameHash);
	}
	return nullptr;
}
bool ScriptManager::LoadObjectClass(VMThread* thread, const char* objectName) {
	if (IsClassLoaded(objectName)) {
		return true;
	}

	if (!ClassExists(objectName)) {
		return false;
	}

	vector<Uint32>* filenameHashList = SourceFileMap::ClassMap->Get(objectName);

	for (size_t fn = 0; fn < filenameHashList->size(); fn++) {
		Uint32 filenameHash = (*filenameHashList)[fn];

		if (!Sources->Exists(filenameHash)) {
			BytecodeContainer bytecode = GetBytecodeFromFilenameHash(filenameHash);
			if (!bytecode.Data) {
				Log::Print(Log::LOG_WARN,
					"Code for the object class \"%s\" does not exist!",
					objectName);
				return false;
			}

			if (fn == 0) {
				Log::Print(Log::LOG_VERBOSE,
					"Loading class %s, %d filename(s)...",
					objectName,
					(int)filenameHashList->size());
			}

			RunBytecode(thread, bytecode, filenameHash);
		}
	}

	if (!IsStandardLibraryClass(objectName) && !Classes->Exists(objectName)) {
		ObjClass* klass = GetObjectClass(objectName);
		if (!klass) {
			Log::Print(Log::LOG_ERROR, "Could not find class of %s!", objectName);
			return false;
		}
		Classes->Put(objectName, klass);
	}

	return true;
}
ObjClass* ScriptManager::GetGlobalClass(const char* className) {
	ObjClass* klass = GetObjectClass(className);
	if (klass) {
		return klass;
	}

	VMValue value = Constants->Get(className);
	if (IS_CLASS(value)) {
		return AS_CLASS(value);
	}

	return nullptr;
}
void ScriptManager::LoadClasses() {
	SourceFileMap::ClassMap->WithAll([this](Uint32, vector<Uint32>* filenameHashList) -> void {
		for (size_t fn = 0; fn < filenameHashList->size(); fn++) {
			Uint32 filenameHash = (*filenameHashList)[fn];

			BytecodeContainer bytecode = GetBytecodeFromFilenameHash(filenameHash);
			if (!bytecode.Data) {
				Log::Print(
					Log::LOG_WARN, "Class %08X does not exist!", filenameHash);
				continue;
			}

			RunBytecode(&Threads[0], bytecode, filenameHash);
		}
	});

	ForceGarbageCollection(false);
}
Uint32 ScriptManager::MakeFilenameHash(const char* filename) {
	size_t length = strlen(filename);
	const char* dot = strrchr(filename, '.');
	if (dot) {
		length = dot - filename;
	}
	return CombinedHash::EncryptData((const void*)filename, length);
}
Uint32 ScriptManager::GetFilenameHash(const char* filename) {
	return MakeFilenameHash(filename);
}
std::string ScriptManager::GetBytecodeFilenameForHash(Uint32 filenameHash) {
	char filename[sizeof(OBJECTS_DIR_NAME) + 12];
	snprintf(filename, sizeof filename, "%s%08X.ibc", OBJECTS_DIR_NAME, filenameHash);
	return std::string(filename);
}
// #endregion

namespace ScriptTypes {
int GetInteger(VMValue* args, int index, VMThread* thread) {
	return thread->GetInteger(args, index);
}
float GetDecimal(VMValue* args, int index, VMThread* thread) {
	return thread->GetDecimal(args, index);
}
char* GetString(VMValue* args, int index, VMThread* thread) {
	return thread->GetString(args, index);
}
ObjString* GetVMString(VMValue* args, int index, VMThread* thread) {
	return thread->GetVMString(args, index);
}
ObjArray* GetArray(VMValue* args, int index, VMThread* thread) {
	return thread->GetArray(args, index);
}
ObjMap* GetMap(VMValue* args, int index, VMThread* thread) {
	return thread->GetMap(args, index);
}
ObjBoundMethod* GetBoundMethod(VMValue* args, int index, VMThread* thread) {
	return thread->GetBoundMethod(args, index);
}
ObjFunction* GetFunction(VMValue* args, int index, VMThread* thread) {
	return thread->GetFunction(args, index);
}
ObjNativeFunction* GetNativeFunction(VMValue* args, int index, VMThread* thread) {
	return thread->GetNativeFunction(args, index);
}
VMValue GetCallable(VMValue* args, int index, VMThread* thread) {
	return thread->GetCallable(args, index);
}
ObjInstance* GetInstance(VMValue* args, int index, VMThread* thread) {
	return thread->GetInstance(args, index);
}
ObjStream* GetStream(VMValue* args, int index, VMThread* thread) {
	return thread->GetStream(args, index);
}
CollisionBox GetHitbox(VMValue* args, int index, VMThread* thread) {
	CollisionBox box;
	if (IS_HITBOX(args[index])) {
		Sint16* values = AS_HITBOX(args[index]);
		box.Left = values[HITBOX_LEFT];
		box.Top = values[HITBOX_TOP];
		box.Right = values[HITBOX_RIGHT];
		box.Bottom = values[HITBOX_BOTTOM];
	}
	else if (IS_ARRAY(args[index])) {
		if (thread->Manager->Lock()) {
			Sint16 values[NUM_HITBOX_SIDES];

			ObjArray* array = AS_ARRAY(args[index]);

			if (array->Values->size() != NUM_HITBOX_SIDES) {
				VM_THROW_ERROR("Expected array to have %d elements instead of %d.",
					    NUM_HITBOX_SIDES,
					    array->Values->size());
				thread->Manager->Unlock();
				return box;
			}

			for (int i = 0; i < NUM_HITBOX_SIDES; i++) {
				VMValue value = (*array->Values)[i];
				if (!IS_INTEGER(value)) {
					VM_THROW_ERROR(
						"Expected value at index %d to be of type %s instead of %s.",
						i,
						GetTypeString(VAL_INTEGER),
						GetValueTypeString(value));
					thread->Manager->Unlock();
					return box;
				}
				values[i] = AS_INTEGER(value);
			}

			box.Left = values[HITBOX_LEFT];
			box.Top = values[HITBOX_TOP];
			box.Right = values[HITBOX_RIGHT];
			box.Bottom = values[HITBOX_BOTTOM];

			thread->Manager->Unlock();
		}
	}
	else {
		VM_THROW_ERROR("Expected argument %d to be of type %s instead of %s.",
			    index + 1,
			    GetTypeString(VAL_HITBOX),
			    GetValueTypeString(args[index]));
	}
	return box;
}
ObjEntity* GetEntity(VMValue* args, int index, VMThread* thread) {
	ObjEntity* value = NULL;
	if (thread->Manager->Lock()) {
		if (IS_ENTITY(args[index])) {
			value = AS_ENTITY(args[index]);
		}
		else {
			VM_THROW_ERROR("Expected argument %d to be of type %s instead of %s.",
				    index + 1,
				    GetObjectTypeString(OBJ_ENTITY),
				    GetValueTypeString(args[index]));
		}
		thread->Manager->Unlock();
	}
	return value;
}
ObjShader* GetShader(VMValue* args, int index, VMThread* thread) {
	ObjShader* value = nullptr;
	if (thread->Manager->Lock()) {
		if (IS_SHADER(args[index])) {
			value = AS_SHADER(args[index]);
		}
		else {
			VM_THROW_ERROR("Expected argument %d to be of type %s instead of %s.",
				    index + 1,
				    Value::GetClassObjectName(GetScriptManager(thread)->ImplShader->Class),
				    GetValueTypeString(args[index]));
		}
		thread->Manager->Unlock();
	}
	return value;
}
ObjFont* GetFont(VMValue* args, int index, VMThread* thread) {
	ObjFont* value = nullptr;
	if (thread->Manager->Lock()) {
		if (IS_FONT(args[index])) {
			value = AS_FONT(args[index]);
		}
		else {
			VM_THROW_ERROR("Expected argument %d to be of type %s instead of %s.",
				    index + 1,
				    Value::GetClassObjectName(GetScriptManager(thread)->ImplFont->Class),
				    GetValueTypeString(args[index]));
		}
		thread->Manager->Unlock();
	}
	return value;
}
ISprite* GetSpriteIndex(int where, VMThread* thread) {
	if (where < 0 || where >= (int)Scene::SpriteList.size()) {
		VM_THROW_ERROR("Sprite index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::SpriteList[where]) {
		return NULL;
	}

	return Scene::SpriteList[where]->AsSprite;
}
ISprite* GetSprite(VMValue* args, int index, VMThread* thread) {
	int where = GetInteger(args, index, thread);
	return GetSpriteIndex(where, thread);
}
Image* GetImage(VMValue* args, int index, VMThread* thread) {
	int where = GetInteger(args, index, thread);
	if (where < 0 || where >= (int)Scene::ImageList.size()) {
		VM_THROW_ERROR("Image index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::ImageList[where]) {
		return NULL;
	}

	return Scene::ImageList[where]->AsImage;
}
ObjTexture* GetTexture(VMValue* args, int index, VMThread* thread) {
	ObjTexture* value = nullptr;
	if (thread->Manager->Lock()) {
		if (IS_TEXTURE(args[index])) {
			value = AS_TEXTURE(args[index]);
		}
		else {
			VM_THROW_ERROR("Expected argument %d to be of type %s instead of %s.",
				    index + 1,
				    Value::GetClassObjectName(GetScriptManager(thread)->ImplTexture->Class),
				    GetValueTypeString(args[index]));
		}
		thread->Manager->Unlock();
	}
	return value;
}
Texture* GetDrawable(VMValue* args, int index, VMThread* thread) {
	Texture* texture = nullptr;
	if (thread->Manager->Lock()) {
		if (IS_TEXTURE(args[index])) {
			ObjTexture* textureObj = AS_TEXTURE(args[index]);

			texture = (Texture*)GetScriptManager(thread)->ImplTexture->GetTexture(textureObj);

			if (texture == nullptr) {
				VM_THROW_ERROR("Texture is no longer valid!");
			}
		}
		else if (IS_INTEGER(args[index])) {
			thread->Manager->Unlock();

			Image* image = GetImage(args, index, thread);
			if (!image) {
				return nullptr;
			}

			return image->TexturePtr;
		}
		else {
			VM_THROW_ERROR("Expected argument %d to be of type %s instead of %s.",
				    index + 1,
				    Value::GetClassObjectName(GetScriptManager(thread)->ImplTexture->Class),
				    GetValueTypeString(args[index]));
		}
		thread->Manager->Unlock();
	}
	return texture;
}
ISound* GetSound(VMValue* args, int index, VMThread* thread) {
	int where = GetInteger(args, index, thread);
	if (where < 0 || where >= (int)Scene::SoundList.size()) {
		VM_THROW_ERROR("Sound index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::SoundList[where]) {
		return NULL;
	}

	return Scene::SoundList[where]->AsSound;
}
ISound* GetMusic(VMValue* args, int index, VMThread* thread) {
	int where = GetInteger(args, index, thread);
	if (where < 0 || where >= (int)Scene::MusicList.size()) {
		VM_THROW_ERROR("Music index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::MusicList[where]) {
		return NULL;
	}

	return Scene::MusicList[where]->AsMusic;
}
IModel* GetModel(VMValue* args, int index, VMThread* thread) {
	int where = GetInteger(args, index, thread);
	if (where < 0 || where >= (int)Scene::ModelList.size()) {
		VM_THROW_ERROR("Model index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::ModelList[where]) {
		return NULL;
	}

	return Scene::ModelList[where]->AsModel;
}
MediaBag* GetVideo(VMValue* args, int index, VMThread* thread) {
	int where = GetInteger(args, index, thread);
	if (where < 0 || where >= (int)Scene::MediaList.size()) {
		VM_THROW_ERROR("Video index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::MediaList[where]) {
		return NULL;
	}

	return Scene::MediaList[where]->AsMedia;
}
Animator* GetAnimator(VMValue* args, int index, VMThread* thread) {
	if (IS_ANIMATOR(args[index])) {
		return AS_ANIMATOR(args[index])->AnimatorPtr;
	}

	int where = GetInteger(args, index, thread);
	if (where < 0 || where >= (int)Scene::AnimatorList.size()) {
		VM_THROW_ERROR("Animator index \"%d\" outside bounds of list.", where);

		return NULL;
	}

	if (!Scene::AnimatorList[where]) {
		return NULL;
	}

	return Scene::AnimatorList[where];
}
} // namespace ScriptTypes

int ScriptManager::GetInteger(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetInteger(args, index, thread);
}
float ScriptManager::GetDecimal(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetDecimal(args, index, thread);
}
char* ScriptManager::GetString(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetString(args, index, thread);
}
ObjString* ScriptManager::GetVMString(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetVMString(args, index, thread);
}
ISprite* ScriptManager::GetSprite(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetSprite(args, index, thread);
}
Image* ScriptManager::GetImage(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetImage(args, index, thread);
}
ISound* ScriptManager::GetSound(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetSound(args, index, thread);
}
ObjEntity* ScriptManager::GetEntity(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetEntity(args, index, thread);
}
ObjShader* ScriptManager::GetShader(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetShader(args, index, thread);
}
ObjFont* ScriptManager::GetFont(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetFont(args, index, thread);
}
ObjTexture* ScriptManager::GetTexture(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetTexture(args, index, thread);
}
Texture* ScriptManager::GetDrawable(VMValue* args, int index, VMThread* thread) {
	return ScriptTypes::GetDrawable(args, index, thread);
}

void ScriptManager::CheckArgCount(int argCount, int expects, VMThread* thread) {
	thread->CheckArgCount(argCount, expects);
}
void ScriptManager::CheckAtLeastArgCount(int argCount, int expects, VMThread* thread) {
	thread->CheckAtLeastArgCount(argCount, expects);
}

ObjEntity* ScriptManager::NewEntity(ObjClass* klass) {
	return (ObjEntity*)ImplEntity->New(klass);
}

VMValue ScriptManager::ValueFromProperty(Property property) {
	switch (property.Type) {
	case PROPERTY_NULL:
		return NULL_VAL;
	case PROPERTY_INTEGER:
		return INTEGER_VAL(property.as.Integer);
	case PROPERTY_DECIMAL:
		return DECIMAL_VAL(property.as.Decimal);
	case PROPERTY_BOOL:
		return INTEGER_VAL(property.as.Bool ? 1 : 0);
	case PROPERTY_STRING:
		return OBJECT_VAL(CopyString(property.as.String));
	case PROPERTY_ARRAY: {
		if (Lock()) {
			ObjArray* array = NewArray();
			for (size_t i = 0; i < property.as.Array.Count; i++) {
				Property* data = (Property*)property.as.Array.Data;
				array->Values->push_back(ValueFromProperty(data[i]));
			}
			Unlock();
			return OBJECT_VAL(array);
		}
		return NULL_VAL;
	}
	default:
		break;
	}

	return NULL_VAL;
}
