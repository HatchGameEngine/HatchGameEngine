#ifndef ENGINE_BYTECODE_SCRIPTMANAGER_H
#define ENGINE_BYTECODE_SCRIPTMANAGER_H

#include <Engine/Bytecode/Types.h>
#include <Engine/Bytecode/TypeImpl/AnimatorImpl.h>
#include <Engine/Bytecode/TypeImpl/EntityImpl.h>
#include <Engine/Bytecode/TypeImpl/FontImpl.h>
#include <Engine/Bytecode/TypeImpl/MaterialImpl.h>
#include <Engine/Bytecode/TypeImpl/ShaderImpl.h>
#include <Engine/Bytecode/TypeImpl/TextureImpl.h>
#include <Engine/Includes/HashMap.h>
#include <Engine/Includes/Standard.h>
#include <Engine/IO/MemoryStream.h>
#include <Engine/IO/Stream.h>
#include <Engine/ResourceTypes/ISound.h>
#include <Engine/ResourceTypes/ISprite.h>
#include <Engine/Types/Entity.h>
#include <Engine/Types/Property.h>

#include <HSL/ScriptManager.h>

class ScriptManager : public hsl::ScriptManager {
private:
	std::unordered_map<void*, Obj*> Registry;
	std::unordered_map<Obj*, void*> UserdataMap;

#ifdef VM_DEBUG
	bool WasInterrupted = false;
#endif

	bool StartWithIterator(VMThread* thread, VMValue receiver, WithIter* it, VMValue* newReceiver);
	bool AdvanceWithIterator(WithIter* it, VMValue* newReceiver);

protected:
	void OnDestroyObject(Obj* object) override;
	bool ShouldLogGarbageCollection() override;
	void LogGarbageCollection(size_t startSize) override;
	Uint32 GetFilenameHash(const char* filename) override;
#ifdef VM_DEBUG
	Uint32 GetBranchLimit() override;
	char* ReadSourceFile(const char* sourceFilename) override;
#endif

public:
	AnimatorImpl* ImplAnimator = nullptr;
	FontImpl* ImplFont = nullptr;
	EntityImpl* ImplEntity = nullptr;
	MaterialImpl* ImplMaterial = nullptr;
	ShaderImpl* ImplShader = nullptr;
	TextureImpl* ImplTexture = nullptr;

	ScriptManager();
	~ScriptManager();

	static void Init();
	static void Dispose();

	Obj* RegistryAdd(void* ptr, Obj* obj);
	Obj* RegistryGet(void* ptr);
	void* RegistryGet(Obj* obj);
	void RegistryRemove(void* ptr);
	void RegistryRemove(Obj* obj);

	void MarkRoots(hsl::GarbageCollector* gc) override;
	void MarkEntity(hsl::GarbageCollector* gc, Obj* object) override;
	void Print(const char* text) override;
	hsl_ErrorResponse HandleRuntimeError(VMThread* thread, hsl_Result error, const char* text) override;
#ifdef VM_DEBUG
	void OnBreakpointEnter(VMThread* thread) override;
	void OnBreakpointExit(VMThread* thread) override;
#endif
	void OnImportFailure(VMThread* thread, const char* scriptName) override;
	bool IterateWith(VMThread* thread, int state, VMValue receiver, WithIter* it, VMValue* newReceiver) override;

	ObjClass* GetClassParent(Obj* object, ObjClass* klass) override;
	void LinkHatchStandardLibrary();

	using hsl::ScriptManager::RunBytecode;
	using hsl::ScriptManager::IsScriptLoaded;
	using hsl::ScriptManager::GetScriptModule;

	bool RunBytecode(VMThread* thread, BytecodeContainer bytecodeContainer, Uint32 filenameHash);
	bool CallGlobalFunction(const char* functionName);
	bool CallStaticClassFunction(ObjClass* klass, const char* functionName);
	bool CallStaticClassFunction(const char* className, const char* functionName);
	bool CallStaticClassFunction(ObjClass* klass, const char* functionName, std::vector<VMValue> args);
	bool CallStaticClassFunction(const char* className, const char* functionName, std::vector<VMValue> args);
	BytecodeContainer GetBytecodeFromFilenameHash(Uint32 filenameHash);
	bool BytecodeForFilenameHashExists(Uint32 filenameHash);
	bool ScriptExists(const char* name) override;
	bool ClassExists(const char* objectName) override;
	bool ClassExists(Uint32 hash) override;
	bool LoadScript(VMThread* thread, const char* filename) override;
	bool IsScriptLoaded(Uint32 filenameHash);
	ObjModule* GetScriptModule(Uint32 filenameHash);
	bool LoadObjectClass(VMThread* thread, const char* objectName) override;
	ObjClass* GetGlobalClass(const char* className);
	void LoadClasses();
	static Uint32 MakeFilenameHash(const char* filename);
	static std::string GetBytecodeFilenameForHash(Uint32 filenameHash);

	int GetInteger(VMValue* args, int index, VMThread* thread);
	float GetDecimal(VMValue* args, int index, VMThread* thread);
	char* GetString(VMValue* args, int index, VMThread* thread);
	ObjString* GetVMString(VMValue* args, int index, VMThread* thread);
	ISprite* GetSprite(VMValue* args, int index, VMThread* thread);
	Image* GetImage(VMValue* args, int index, VMThread* thread);
	ISound* GetSound(VMValue* args, int index, VMThread* thread);
	ObjEntity* GetEntity(VMValue* args, int index, VMThread* thread);
	ObjShader* GetShader(VMValue* args, int index, VMThread* thread);
	ObjFont* GetFont(VMValue* args, int index, VMThread* thread);
	ObjTexture* GetTexture(VMValue* args, int index, VMThread* thread);
	Texture* GetDrawable(VMValue* args, int index, VMThread* thread);
	static void CheckArgCount(int argCount, int expects, VMThread* thread);
	static void CheckAtLeastArgCount(int argCount, int expects, VMThread* thread);

	ObjEntity* NewEntity(ObjClass* klass);

	VMValue ValueFromProperty(Property property);
};

// Every thread in the engine belongs to an engine ScriptManager
static inline ScriptManager* GetScriptManager(VMThread* thread) {
	return (ScriptManager*)thread->Manager;
}

#define VM_THROW_ERROR(...) thread->ThrowRuntimeError(__VA_ARGS__)

namespace ScriptTypes {
int GetInteger(VMValue* args, int index, VMThread* thread);
float GetDecimal(VMValue* args, int index, VMThread* thread);
char* GetString(VMValue* args, int index, VMThread* thread);
ObjString* GetVMString(VMValue* args, int index, VMThread* thread);
ObjArray* GetArray(VMValue* args, int index, VMThread* thread);
ObjMap* GetMap(VMValue* args, int index, VMThread* thread);
ObjBoundMethod* GetBoundMethod(VMValue* args, int index, VMThread* thread);
ObjFunction* GetFunction(VMValue* args, int index, VMThread* thread);
ObjNativeFunction* GetNativeFunction(VMValue* args, int index, VMThread* thread);
VMValue GetCallable(VMValue* args, int index, VMThread* thread);
ObjInstance* GetInstance(VMValue* args, int index, VMThread* thread);
ObjStream* GetStream(VMValue* args, int index, VMThread* thread);
CollisionBox GetHitbox(VMValue* args, int index, VMThread* thread);
ObjEntity* GetEntity(VMValue* args, int index, VMThread* thread);
ObjShader* GetShader(VMValue* args, int index, VMThread* thread);
ObjFont* GetFont(VMValue* args, int index, VMThread* thread);
ISprite* GetSpriteIndex(int where, VMThread* thread);
ISprite* GetSprite(VMValue* args, int index, VMThread* thread);
Image* GetImage(VMValue* args, int index, VMThread* thread);
ObjTexture* GetTexture(VMValue* args, int index, VMThread* thread);
Texture* GetDrawable(VMValue* args, int index, VMThread* thread);
ISound* GetSound(VMValue* args, int index, VMThread* thread);
ISound* GetMusic(VMValue* args, int index, VMThread* thread);
IModel* GetModel(VMValue* args, int index, VMThread* thread);
MediaBag* GetVideo(VMValue* args, int index, VMThread* thread);
Animator* GetAnimator(VMValue* args, int index, VMThread* thread);
} // namespace ScriptTypes

#endif /* ENGINE_BYTECODE_SCRIPTMANAGER_H */
