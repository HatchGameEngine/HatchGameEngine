#ifndef ENGINE_BYTECODE_TYPEIMPL_ANIMATORIMPL_H
#define ENGINE_BYTECODE_TYPEIMPL_ANIMATORIMPL_H

#include <Engine/Bytecode/Types.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>
#include <Engine/Sprites/Animation.h>

#define CLASS_ANIMATOR "Animator"

#define IS_ANIMATOR(value) IsNativeInstance(value, CLASS_ANIMATOR)
#define AS_ANIMATOR(value) ((ObjAnimator*)AS_OBJECT(value))

class ScriptManager;

class AnimatorImpl : public TypeImpl {
public:
	AnimatorImpl(ScriptManager* manager);

	static Obj* Constructor(VMThread* thread);
	ObjAnimator* New(Animator* animator);
	static void Dispose(Obj* object);

	static VMValue VM_Initializer(int argCount, VMValue* args, VMThread* thread);
	static bool VM_PropertyGet(Obj* object, Uint32 hash, VMValue* result, VMThread* thread);
	static bool VM_PropertySet(Obj* object, Uint32 hash, VMValue value, VMThread* thread);

	static void ApplyAnimation(Animator* animator, int spriteIndex, int animationID, int frameID, bool forceApply);
};

#endif /* ENGINE_BYTECODE_TYPEIMPL_ANIMATORIMPL_H */
