#include <Engine/Bytecode/Bytecode.h>
#include <Engine/Bytecode/GarbageCollector.h>
#include <Engine/Bytecode/ScriptEntity.h>
#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/SourceFileMap.h>
#include <Engine/Bytecode/StandardLibrary.h>
#include <Engine/Bytecode/TypeImpl/ArrayImpl.h>
#include <Engine/Bytecode/TypeImpl/EntityImpl.h>
#include <Engine/Bytecode/TypeImpl/FunctionImpl.h>
#include <Engine/Bytecode/TypeImpl/InstanceImpl.h>
#include <Engine/Bytecode/TypeImpl/MapImpl.h>
#include <Engine/Bytecode/TypeImpl/StringImpl.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>
#include <Engine/Bytecode/Value.h>
#include <Engine/Bytecode/ValuePrinter.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Filesystem/File.h>
#include <Engine/Hashing/CombinedHash.h>
#include <Engine/Hashing/FNV1A.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#include <Engine/TextFormats/XML/XMLParser.h>

#include <Engine/Bytecode/Compiler.h>

bool ScriptManager::LoadAllClasses = false;
#ifdef VM_DEBUG
bool ScriptManager::BreakpointsEnabled = false;
#endif

VMThread ScriptManager::Threads[8];
Uint32 ScriptManager::ThreadCount = 1;

HashMap<VMValue>* ScriptManager::Globals = NULL;
HashMap<VMValue>* ScriptManager::Constants = NULL;
ankerl::unordered_dense::map<std::string_view, ObjString*>* ScriptManager::Strings = NULL;

vector<ObjModule*> ScriptManager::ModuleList;
vector<ObjModule*> ScriptManager::TempModuleList;

HashMap<BytecodeContainer>* ScriptManager::Sources = NULL;
HashMap<ObjClass*>* ScriptManager::Classes = NULL;
HashMap<ObjModule*>* ScriptManager::Modules = NULL;
HashMap<char*>* ScriptManager::Tokens = NULL;
vector<ObjNamespace*> ScriptManager::AllNamespaces;
vector<ObjClass*> ScriptManager::ClassImplList;

std::unordered_map<void*, Obj*> ScriptManager::Registry;
std::unordered_map<Obj*, void*> ScriptManager::UserdataMap;

SDL_mutex* ScriptManager::GlobalLock = NULL;

#ifdef VM_DEBUG
static HashMap<SourceFile*>* SourceFiles = nullptr;
#endif

// #define DEBUG_STRESS_GC

void ScriptManager::RequestGarbageCollection() {
#ifndef DEBUG_STRESS_GC
	if (GarbageCollector::GarbageSize > GarbageCollector::NextGC)
#endif
	{
		size_t startSize = GarbageCollector::GarbageSize;

		ForceGarbageCollection();

		// startSize = GarbageCollector::GarbageSize -
		// startSize;
		Log::Print(Log::LOG_INFO,
			"%04X: Freed garbage from %u to %u (%d), next GC at %d",
			Scene::Frame,
			(Uint32)startSize,
			(Uint32)GarbageCollector::GarbageSize,
			GarbageCollector::GarbageSize - startSize,
			GarbageCollector::NextGC);
	}
}
void ScriptManager::ForceGarbageCollection() {
	if (ScriptManager::Lock()) {
		if (ScriptManager::ThreadCount > 1) {
			ScriptManager::Unlock();
			return;
		}

		GarbageCollector::Collect();

		ScriptManager::Unlock();
	}
}

void ScriptManager::ResetStack() {
	Threads[0].ResetStack();
}

// #region Life Cycle
void ScriptManager::Init() {
	if (Globals == NULL) {
		Globals = new HashMap<VMValue>(NULL, 8);
	}
	if (Constants == NULL) {
		Constants = new HashMap<VMValue>(NULL, 8);
	}
	if (Strings == NULL) {
		Strings = new ankerl::unordered_dense::map<std::string_view, ObjString*>();
	}
	if (Sources == NULL) {
		Sources = new HashMap<BytecodeContainer>(NULL, 8);
	}
	if (Classes == NULL) {
		Classes = new HashMap<ObjClass*>(NULL, 8);
	}
	if (Modules == NULL) {
		Modules = new HashMap<ObjModule*>(NULL, 8);
	}
	if (Tokens == NULL) {
		Tokens = new HashMap<char*>(NULL, 64);
	}

	memset(VMThread::InstructionIgnoreMap, 0, sizeof(VMThread::InstructionIgnoreMap));

	GlobalLock = SDL_CreateMutex();

#ifdef VM_DEBUG
	int branchLimit = GetBranchLimit();
	SourceFiles = new HashMap<SourceFile*>(NULL, 8);
#endif

	for (Uint32 i = 0; i < sizeof(Threads) / sizeof(VMThread); i++) {
		memset(&Threads[i].Stack, 0, sizeof(Threads[i].Stack));
		memset(&Threads[i].RegisterValue, 0, sizeof(Threads[i].RegisterValue));
		memset(&Threads[i].Frames, 0, sizeof(Threads[i].Frames));
		memset(&Threads[i].Name, 0, sizeof(Threads[i].Name));

		Threads[i].FrameCount = 0;
		Threads[i].ReturnFrame = 0;

		Threads[i].ID = i;
		Threads[i].StackTop = Threads[i].Stack;

#ifdef VM_DEBUG
		Threads[i].DebugInfo = false;
		Threads[i].AttachedDebuggerCount = 0;
		Threads[i].CurrentBreakpointIndex = 0;
		Threads[i].BranchLimit = branchLimit;
#endif
	}
	ThreadCount = 1;

#if defined(DEVELOPER_MODE) && defined(VM_DEBUG)
#if defined(WIN32) || defined(LINUX) || defined(MACOSX)
	BreakpointsEnabled = true;
#endif
	Application::Settings->GetBool("dev", "enableScriptBreakpoints", &BreakpointsEnabled);
#endif

	ScriptEntity::Init();

	TypeImpl::Init();
}
#ifdef VM_DEBUG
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
#endif
void ScriptManager::Dispose() {
	if (Globals) {
		Globals->Clear();
		delete Globals;
		Globals = nullptr;
	}

	if (Constants) {
		Constants->Clear();
		delete Constants;
		Constants = nullptr;
	}

	if (Strings) {
		delete Strings;
		Strings = nullptr;
	}

	Registry.clear();
	UserdataMap.clear();
	ClassImplList.clear();
	AllNamespaces.clear();
	ModuleList.clear();
	TempModuleList.clear();

	if (ThreadCount) {
#ifdef VM_DEBUG
		for (Uint32 i = 0; i < ThreadCount; i++) {
			Threads[i].DisposeBreakpoints();
		}
#endif

		Threads[0].FrameCount = 0;
		Threads[0].ResetStack();
	}
	ThreadCount = 0;

	ForceGarbageCollection();

	if (Sources) {
		Sources->WithAll([](Uint32, BytecodeContainer bytecode) -> void {
			Memory::Free(bytecode.Data);
		});
		Sources->Clear();
		delete Sources;
		Sources = NULL;
	}
	if (Classes) {
		Classes->Clear();
		delete Classes;
		Classes = NULL;
	}
	if (Modules) {
		Modules->Clear();
		delete Modules;
		Modules = NULL;
	}
	if (Tokens) {
		Tokens->WithAll([](Uint32, char* token) -> void {
			Memory::Free(token);
		});
		Tokens->Clear();
		delete Tokens;
		Tokens = NULL;
	}

#ifdef VM_DEBUG
	if (SourceFiles) {
		SourceFiles->WithAll([](Uint32, SourceFile* sourceFile) -> void {
			Memory::Free(sourceFile->Text);
			delete sourceFile;
		});
		SourceFiles->Clear();
		delete SourceFiles;
		SourceFiles = NULL;
	}
#endif

	if (GlobalLock) {
		SDL_DestroyMutex(GlobalLock);
		GlobalLock = NULL;
	}
}
void ScriptManager::FreeFunction(Obj* object) {
	ObjFunction* function = (ObjFunction*)object;

	Memory::Free(function->Name);

	function->Chunk.Free();
}
void ScriptManager::FreeModule(Obj* object) {
	ObjModule* module = (ObjModule*)object;

	for (size_t i = 0; i < module->Functions->size(); i++) {
		FreeFunction((Obj*)(*module->Functions)[i]);
	}

	Memory::Free(module->SourceFilename);

	delete module->Functions;
	delete module->Locals;
}
void ScriptManager::FreeClass(Obj* object) {
	ObjClass* klass = (ObjClass*)object;

	Memory::Free(klass->Name);

	delete klass->Methods;
	delete klass->Fields;
}
void ScriptManager::FreeEnumeration(Obj* object) {
	ObjEnum* enumeration = (ObjEnum*)object;

	Memory::Free(enumeration->Name);

	delete enumeration->Fields;
}
void ScriptManager::FreeNamespace(Obj* object) {
	ObjNamespace* ns = (ObjNamespace*)object;

	Memory::Free(ns->Name);

	delete ns->Fields;
}
void ScriptManager::FreeBoundMethod(Obj* object) {
	ObjBoundMethod* boundMethod = (ObjBoundMethod*)object;

	Memory::Free(boundMethod->Arguments);
}
void ScriptManager::RemoveTemporaryModules() {
	for (size_t i = 0; i < TempModuleList.size(); i++) {
		ObjModule* module = TempModuleList[i];

#ifdef VM_DEBUG
		for (Uint32 j = 0; j < ThreadCount; j++) {
			Threads[j].RemoveBreakpointsForModule(module);
		}
#endif

		auto it = std::find(ModuleList.begin(), ModuleList.end(), module);
		if (it != ModuleList.end()) {
			ModuleList.erase(it);
		}
	}

	TempModuleList.clear();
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
// #endregion

// #region ValueFuncs
bool ScriptManager::DoIntegerConversion(VMValue& value, Uint32 threadID) {
	VMValue result = Value::CastAsInteger(value);
	if (IS_NULL(result)) {
		// Conversion failed
		ScriptManager::Threads[threadID].ThrowRuntimeError(false,
			"Expected value to be of type %s; value was of type %s.",
			GetTypeString(VAL_INTEGER),
			GetValueTypeString(value));
		return false;
	}
	value = result;
	return true;
}
bool ScriptManager::DoDecimalConversion(VMValue& value, Uint32 threadID) {
	VMValue result = Value::CastAsDecimal(value);
	if (IS_NULL(result)) {
		// Conversion failed
		ScriptManager::Threads[threadID].ThrowRuntimeError(false,
			"Expected value to be of type %s; value was of type %s.",
			GetTypeString(VAL_DECIMAL),
			GetValueTypeString(value));
		return false;
	}
	value = result;
	return true;
}
bool ScriptManager::DoIntegerConversion(VMValue& value, Uint32 hash, Uint32 threadID) {
	VMValue result = Value::CastAsInteger(value);
	if (IS_NULL(result)) {
		// Conversion failed
		VMThread* thread = &ScriptManager::Threads[threadID];
		const char* name = thread->GetVariableOrMethodName(hash);
		thread->ThrowRuntimeError(false,
			"Expected %s to be assigned a value of type %s; value was of type %s.",
			name,
			GetTypeString(VAL_INTEGER),
			GetValueTypeString(value));
		return false;
	}
	value = result;
	return true;
}
bool ScriptManager::DoDecimalConversion(VMValue& value, Uint32 hash, Uint32 threadID) {
	VMValue result = Value::CastAsDecimal(value);
	if (IS_NULL(result)) {
		// Conversion failed
		VMThread* thread = &ScriptManager::Threads[threadID];
		const char* name = thread->GetVariableOrMethodName(hash);
		thread->ThrowRuntimeError(false,
			"Expected %s to be assigned a value of type %s; value was of type %s.",
			name,
			GetTypeString(VAL_DECIMAL),
			GetValueTypeString(value));
		return false;
	}
	value = result;
	return true;
}

void ScriptManager::DestroyObject(Obj* object) {
	switch (object->Type) {
	case OBJ_STRING:
		StringImpl::Dispose(object);
		break;
	case OBJ_ARRAY:
		ArrayImpl::Dispose(object);
		break;
	case OBJ_MAP:
		MapImpl::Dispose(object);
		break;
	case OBJ_MODULE:
		FreeModule(object);
		break;
	case OBJ_CLASS:
		FreeClass(object);
		break;
	case OBJ_NAMESPACE:
		FreeNamespace(object);
		break;
	case OBJ_ENUM:
		FreeEnumeration(object);
		break;
	case OBJ_BOUND_METHOD:
		FreeBoundMethod(object);
		break;
	case OBJ_INSTANCE:
	case OBJ_NATIVE_INSTANCE:
	case OBJ_ENTITY: {
		ObjInstance* instance = (ObjInstance*)object;
		if (instance->Destructor != nullptr) {
			instance->Destructor(object);
		}
		break;
	}
	default:
		break;
	}

	ScriptManager::RegistryRemove(object);

	FREE_OBJ(object);
}
// #endregion

// #region GlobalFuncs
bool ScriptManager::Lock() {
	if (ScriptManager::ThreadCount == 1) {
		return true;
	}

	return SDL_LockMutex(GlobalLock) == 0;
}
void ScriptManager::Unlock() {
	if (ScriptManager::ThreadCount > 1) {
		SDL_UnlockMutex(GlobalLock);
	}
}

void ScriptManager::DefineMethod(VMThread* thread, ObjFunction* function, Uint32 hash) {
	VMValue methodValue = OBJECT_VAL(function);

	ObjClass* klass = AS_CLASS(thread->Peek(0));
	klass->Methods->Put(hash, methodValue);

	if (hash == klass->Hash) {
		klass->Initializer = methodValue;
	}

	function->Class = klass;

	thread->Pop();
}
void ScriptManager::DefineNative(ObjClass* klass, const char* name, NativeFn function) {
	if (function == NULL || klass == NULL || name == NULL) {
		return;
	}

	klass->Methods->Put(name, OBJECT_VAL(NewNative(function)));
}
void ScriptManager::GlobalLinkInteger(ObjClass* klass, const char* name, int* value) {
	if (name == NULL) {
		return;
	}

	if (klass == NULL) {
		Globals->Put(name, INTEGER_LINK_VAL(value));
	}
	else {
		klass->Methods->Put(name, INTEGER_LINK_VAL(value));
	}
}
void ScriptManager::GlobalLinkDecimal(ObjClass* klass, const char* name, float* value) {
	if (name == NULL) {
		return;
	}

	if (klass == NULL) {
		Globals->Put(name, DECIMAL_LINK_VAL(value));
	}
	else {
		klass->Methods->Put(name, DECIMAL_LINK_VAL(value));
	}
}
void ScriptManager::GlobalConstInteger(ObjClass* klass, const char* name, int value) {
	if (name == NULL) {
		return;
	}
	if (klass == NULL) {
		Constants->Put(name, INTEGER_VAL(value));
	}
	else {
		klass->Methods->Put(name, INTEGER_VAL(value));
	}
}
void ScriptManager::GlobalConstDecimal(ObjClass* klass, const char* name, float value) {
	if (name == NULL) {
		return;
	}
	if (klass == NULL) {
		Constants->Put(name, DECIMAL_VAL(value));
	}
	else {
		klass->Methods->Put(name, DECIMAL_VAL(value));
	}
}
bool ScriptManager::GetClassMethod(ObjClass* klass, Uint32 hash, VMValue* callable) {
	while (klass != nullptr) {
		// Look for a field in the class which may shadow a method.
		if (klass->Fields->GetIfExists(hash, callable)) {
			return true;
		}

		// There is no field with that name, so look for methods.
		if (klass->Methods->GetIfExists(hash, callable)) {
			return true;
		}

		// Otherwise, walk up the inheritance chain until we find the method.
		klass = klass->Parent;
	}

	return false;
}
bool ScriptManager::GetClassMethod(Obj* object, ObjClass* klass, Uint32 hash, VMValue* callable) {
	while (klass != nullptr) {
		// Look for a field in the class which may shadow a method.
		if (klass->Fields->GetIfExists(hash, callable)) {
			return true;
		}

		// There is no field with that name, so look for methods.
		if (klass->Methods->GetIfExists(hash, callable)) {
			return true;
		}

		// Otherwise, walk up the inheritance chain until we find the method.
		klass = GetClassParent(object, klass);
	}

	return false;
}
ObjClass* ScriptManager::GetClassParent(Obj* object, ObjClass* klass) {
	if (klass->Parent == nullptr && object->Type == OBJ_ENTITY) {
		ObjEntity* entity = (ObjEntity*)object;
		if (entity->EntityPtr && klass != EntityImpl::ParentClass) {
			return EntityImpl::Class;
		}
	}

	return klass->Parent;
}
bool ScriptManager::ClassHasMethod(ObjClass* klass, Uint32 hash) {
	VMValue callable;
	return GetClassMethod(klass, hash, &callable);
}

void ScriptManager::LinkStandardLibrary() {
	StandardLibrary::Link();
}
void ScriptManager::LinkExtensions() {}
// #endregion

// #region ObjectFuncs
ObjModule* ScriptManager::LoadBytecode(VMThread* thread, BytecodeContainer bytecodeContainer, Uint32 filenameHash) {
	Bytecode* bytecode = new Bytecode();
	if (!bytecode->Read(bytecodeContainer, Tokens)) {
		delete bytecode;
		return nullptr;
	}

	ObjModule* module = NewModule();

	for (size_t i = 0; i < bytecode->Functions.size(); i++) {
		ObjFunction* function = bytecode->Functions[i];
		Chunk* chunk = &function->Chunk;

		module->Functions->push_back(function);

		function->Module = module;
#if USING_VM_FUNCPTRS
		chunk->SetupOpfuncs();
#endif

#ifdef VM_DEBUG
		if (BreakpointsEnabled) {
			thread->AddFunctionBreakpoints(function);
		}
#endif
	}

	if (bytecode->SourceFilename) {
		module->SourceFilename = StringUtils::Duplicate(bytecode->SourceFilename);
	}
	else if (filenameHash) {
		char fnHash[13];
		snprintf(fnHash, sizeof(fnHash), "%08X.ibc", filenameHash);
		module->SourceFilename = StringUtils::Duplicate(fnHash);
	}

	ModuleList.push_back(module);

	if (filenameHash) {
		Modules->Put(filenameHash, module);
	}
	else {
		TempModuleList.push_back(module);
	}

	delete bytecode;

	return module;
}
bool ScriptManager::RunBytecode(VMThread* thread, BytecodeContainer bytecodeContainer, Uint32 filenameHash) {
	ObjModule* module = LoadBytecode(thread, bytecodeContainer, filenameHash);

	if (!module) {
		return false;
	}

	thread->RunFunction((*module->Functions)[0], 0);

	return true;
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

	VMThread* thread = &ScriptManager::Threads[0];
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

	VMThread* thread = &ScriptManager::Threads[0];
	VMValue* stackTop = thread->StackTop;

	for (size_t i = 0; i < args.size(); i++) {
		thread->Push(args[i]);
	}

	int numArgs = thread->StackTop - stackTop;
	int minArity, maxArity;
	if (thread->GetArity(callable, minArity, maxArity) && numArgs > maxArity) {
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
VMValue ScriptManager::FindFunction(const char* functionName) {
	VMValue callable;

	char* methodName = StringUtils::StrCaseStr(functionName, "::");
	if (methodName) {
		std::string name = std::string(functionName, methodName - functionName);

		methodName += 2;

		if (*methodName == '\0') {
			return NULL_VAL;
		}

		if (!Globals->Exists(name.c_str())) {
			return NULL_VAL;
		}

		VMValue value = Globals->Get(name.c_str());
		if (!IS_CLASS(value)) {
			return NULL_VAL;
		}

		ObjClass* klass = AS_CLASS(value);
		Uint32 hash = Murmur::EncryptString(methodName);
		if (!GetClassMethod(klass, hash, &callable)) {
			return NULL_VAL;
		}
	}
	else {
		if (!Globals->Exists(functionName)) {
			return NULL_VAL;
		}

		callable = Globals->Get(functionName);
	}

	if (!IS_CALLABLE(callable)) {
		return NULL_VAL;
	}

	return callable;
}
Uint32 ScriptManager::MakeFilenameHash(const char* filename) {
	size_t length = strlen(filename);
	const char* dot = strrchr(filename, '.');
	if (dot) {
		length = dot - filename;
	}
	return CombinedHash::EncryptData((const void*)filename, length);
}
std::string ScriptManager::GetBytecodeFilenameForHash(Uint32 filenameHash) {
	char filename[sizeof(OBJECTS_DIR_NAME) + 12];
	snprintf(filename, sizeof filename, "%s%08X.ibc", OBJECTS_DIR_NAME, filenameHash);
	return std::string(filename);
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
bool ScriptManager::ClassExists(const char* objectName) {
	return SourceFileMap::ClassMap->Exists(objectName);
}
bool ScriptManager::ClassExists(Uint32 hash) {
	return SourceFileMap::ClassMap->Exists(hash);
}
bool ScriptManager::IsClassLoaded(const char* className) {
	return ScriptManager::Classes->Exists(className);
}
bool ScriptManager::IsStandardLibraryClass(const char* className) {
	return IS_CLASS(Constants->Get(className));
}
bool ScriptManager::LoadScript(char* filename) {
	if (!filename || !*filename) {
		return false;
	}

	Uint32 hash = MakeFilenameHash(filename);
	return LoadScript(hash);
}
bool ScriptManager::LoadScript(const char* filename) {
	return LoadScript((char*)filename);
}
bool ScriptManager::LoadScript(Uint32 hash) {
	if (!Sources->Exists(hash)) {
		BytecodeContainer bytecode = ScriptManager::GetBytecodeFromFilenameHash(hash);
		if (!bytecode.Data) {
			return false;
		}

		return RunBytecode(&Threads[0], bytecode, hash);
	}

	return true;
}
bool ScriptManager::IsScriptLoaded(const char* filename) {
	Uint32 hash = MakeFilenameHash(filename);
	return IsScriptLoaded(hash);
}
bool ScriptManager::IsScriptLoaded(Uint32 filenameHash) {
	return Sources->Exists(filenameHash);
}
ObjModule* ScriptManager::GetScriptModule(const char* filename) {
	Uint32 hash = MakeFilenameHash(filename);
	return GetScriptModule(hash);
}
ObjModule* ScriptManager::GetScriptModule(Uint32 filenameHash) {
	if (Modules->Exists(filenameHash)) {
		return Modules->Get(filenameHash);
	}
	return nullptr;
}
ObjFunction* ScriptManager::GetFunctionAtScriptLine(ObjModule* module, int lineNum) {
	if (lineNum == 0) {
		return (*module->Functions)[0];
	}

	for (size_t i = 0; i < module->Functions->size(); i++) {
		ObjFunction* function = (*module->Functions)[i];
		Chunk* chunk = &function->Chunk;
		if (!chunk->Lines) {
			continue;
		}

		for (size_t offset = 0; offset < chunk->Count;) {
			int line = chunk->Lines[offset] & 0xFFFF;
			if (line == lineNum) {
				return function;
			}

			offset += Bytecode::GetTotalOpcodeSize(chunk->Code + offset);
		}
	}

	return nullptr;
}
bool ScriptManager::LoadObjectClass(const char* objectName) {
	if (ScriptManager::IsClassLoaded(objectName)) {
		return true;
	}

	if (!ScriptManager::ClassExists(objectName)) {
		return false;
	}

	// On first load:
	vector<Uint32>* filenameHashList = SourceFileMap::ClassMap->Get(objectName);

	for (size_t fn = 0; fn < filenameHashList->size(); fn++) {
		Uint32 filenameHash = (*filenameHashList)[fn];

		if (!Sources->Exists(filenameHash)) {
			BytecodeContainer bytecode =
				ScriptManager::GetBytecodeFromFilenameHash(filenameHash);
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

			RunBytecode(&Threads[0], bytecode, filenameHash);
		}
	}

	if (!IsStandardLibraryClass(objectName) && !Classes->Exists(objectName)) {
		ObjClass* klass = GetClass(objectName);
		if (!klass) {
			Log::Print(Log::LOG_ERROR, "Could not find class of %s!", objectName);
			return false;
		}
		Classes->Put(objectName, klass);
	}

	return true;
}
ObjClass* ScriptManager::GetClass(const char* className) {
	VMValue value = Globals->Get(className);

	if (IS_CLASS(value)) {
		return AS_CLASS(value);
	}

	return nullptr;
}
ObjClass* ScriptManager::GetGlobalClass(const char* className) {
	ObjClass* klass = GetClass(className);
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
	SourceFileMap::ClassMap->ForAll([](Uint32, vector<Uint32>* filenameHashList) -> void {
		for (size_t fn = 0; fn < filenameHashList->size(); fn++) {
			Uint32 filenameHash = (*filenameHashList)[fn];

			BytecodeContainer bytecode =
				ScriptManager::GetBytecodeFromFilenameHash(filenameHash);
			if (!bytecode.Data) {
				Log::Print(
					Log::LOG_WARN, "Class %08X does not exist!", filenameHash);
				continue;
			}

			RunBytecode(&Threads[0], bytecode, filenameHash);
		}
	});

	ScriptManager::ForceGarbageCollection();
}
#ifdef VM_DEBUG
void ScriptManager::LoadSourceCodeLines(SourceFile* sourceFile, char* text) {
	char* ptr = text;
	char* end = text + strlen(text);
	char* lineStart = ptr;

	while (true) {
		if (*ptr == '\n' || ptr == end) {
			sourceFile->Lines.push_back(lineStart);

			if (ptr == end) {
				break;
			}
			else {
				*ptr = '\0';
				lineStart = ptr + 1;
			}
		}

		ptr++;
	}

	sourceFile->Text = text;
	sourceFile->Exists = true;
}
void ScriptManager::LoadSourceCodeLines(SourceFile* sourceFile, const char* sourceFilename) {
	Stream* stream = File::Open(sourceFilename, File::READ_ACCESS);
	if (!stream) {
		return;
	}

	size_t size = stream->Length();
	char* text = (char*)Memory::Calloc(size + 1, sizeof(char));
	stream->ReadBytes(text, size);
	stream->Close();

	LoadSourceCodeLines(sourceFile, text);
}
char* ScriptManager::GetSourceCodeLine(const char* sourceFilename, int line) {
	SourceFile* sourceFile = nullptr;

	if (!SourceFiles->Exists(sourceFilename)) {
		sourceFile = new SourceFile;

		if (File::Exists(sourceFilename)) {
			LoadSourceCodeLines(sourceFile, sourceFilename);
		}

		if (!sourceFile->Exists) {
			Log::Print(Log::LOG_WARN, "Source file \"%s\" does not exist.", sourceFilename);
		}

		SourceFiles->Put(sourceFilename, sourceFile);
	}
	else {
		sourceFile = SourceFiles->Get(sourceFilename);
	}

	if (!sourceFile->Exists || line < 1 || (size_t)line > sourceFile->Lines.size()) {
		return nullptr;
	}

	return sourceFile->Lines[line - 1];
}
void ScriptManager::AddSourceFile(const char* sourceFilename, char* text) {
	SourceFile* sourceFile = new SourceFile;
	sourceFile->Exists = true;

	LoadSourceCodeLines(sourceFile, text);

	RemoveSourceFile(sourceFilename);
	SourceFiles->Put(sourceFilename, sourceFile);
}
void ScriptManager::RemoveSourceFile(const char* sourceFilename) {
	if (SourceFiles->Exists(sourceFilename)) {
		Memory::Free(SourceFiles->Get(sourceFilename));

		SourceFiles->Remove(sourceFilename);
	}
}
#endif
// #endregion
