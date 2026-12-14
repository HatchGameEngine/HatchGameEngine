#ifndef ENGINE_BYTECODE_TYPEIMPL_ANIMATORIMPL_H
#define ENGINE_BYTECODE_TYPEIMPL_ANIMATORIMPL_H

#include <Engine/Bytecode/Types.h>
#include <Engine/Includes/Standard.h>
#include <Engine/Sprites/Animation.h>

#define CLASS_ANIMATOR "Animator"

#define IS_ANIMATOR(value) (IS_OBJECT(value) && OBJECT_TYPE(value) == OBJ_NATIVE_INSTANCE && AS_OBJECT(value)->Class == AnimatorImpl::Class)
#define AS_ANIMATOR(value) ((ObjAnimator*)AS_OBJECT(value))

class AnimatorImpl {
public:
	static ObjClass* Class;

	static void Init();

	static Obj* Constructor();
	static ObjAnimator* New(Animator* animator);
	static void Dispose(Obj* object);

	static VMValue VM_Initializer(int argCount, VMValue* args, Uint32 threadID);
	static bool VM_PropertyGet(Obj* object, Uint32 hash, VMValue* result, Uint32 threadID);
	static bool VM_PropertySet(Obj* object, Uint32 hash, VMValue value, Uint32 threadID);

	static void ApplyAnimation(Animator* animator, int spriteIndex, int animationID, int frameID, bool forceApply);
};

#endif /* ENGINE_BYTECODE_TYPEIMPL_ANIMATORIMPL_H */
