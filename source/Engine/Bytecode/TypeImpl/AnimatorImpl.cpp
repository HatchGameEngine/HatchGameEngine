#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/StandardLibrary.h>
#include <Engine/Bytecode/TypeImpl/AnimatorImpl.h>
#include <Engine/Bytecode/TypeImpl/InstanceImpl.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>
#include <Engine/Bytecode/Types.h>
#include <Engine/ResourceTypes/ISprite.h>
#include <Engine/Scene.h>

/***
* \class Animator
* \desc Representation of a sprite animator.<br/>\
Every Animator function accepts either an animator object or an animator index from Animator.Create.
*/

ObjClass* AnimatorImpl::Class = nullptr;

static Uint32 Hash_Sprite = 0;
static Uint32 Hash_CurrentAnimation = 0;
static Uint32 Hash_CurrentFrame = 0;
static Uint32 Hash_PrevAnimation = 0;
static Uint32 Hash_AnimationSpeed = 0;
static Uint32 Hash_AnimationTimer = 0;
static Uint32 Hash_Duration = 0;
static Uint32 Hash_FrameCount = 0;
static Uint32 Hash_LoopIndex = 0;
static Uint32 Hash_RotationStyle = 0;
static Uint32 Hash_IsLooping = 0;
static Uint32 Hash_Ended = 0;
static Uint32 Hash_Update = 0;

void AnimatorImpl::Init() {
	Class = NewClass(CLASS_ANIMATOR);
	Class->NewFn = Constructor;
	Class->Initializer = OBJECT_VAL(NewNative(VM_Initializer));

	/***
    * \field Sprite
    * \type integer
    * \ns Animator
    * \desc The sprite index of the animator.
    */
	Hash_Sprite = Murmur::EncryptString("Sprite");
	/***
    * \field CurrentAnimation
    * \type integer
    * \ns Animator
    * \desc The current animation ID of the animator.
    */
	Hash_CurrentAnimation = Murmur::EncryptString("CurrentAnimation");
	/***
    * \field CurrentFrame
    * \type integer
    * \ns Animator
    * \desc The current frame ID of the animator.
    */
	Hash_CurrentFrame = Murmur::EncryptString("CurrentFrame");
	/***
    * \field PrevAnimation
    * \type integer
    * \ns Animator
    * \desc The previous animation ID of the animator.
    */
	Hash_PrevAnimation = Murmur::EncryptString("PrevAnimation");
	/***
    * \field AnimationSpeed
    * \type integer
    * \ns Animator
    * \desc The animation speed of the animator.
    */
	Hash_AnimationSpeed = Murmur::EncryptString("AnimationSpeed");
	/***
    * \field AnimationTimer
    * \type integer
    * \ns Animator
    * \desc The animation timer of the animator.
    */
	Hash_AnimationTimer = Murmur::EncryptString("AnimationTimer");
	/***
    * \field Duration
    * \type integer
    * \ns Animator
    * \desc The duration of the animator's current frame.
    */
	Hash_Duration = Murmur::EncryptString("Duration");
	/***
    * \field FrameCount
    * \type integer
    * \ns Animator
    * \desc The frame count of the animator's current animation.
    */
	Hash_FrameCount = Murmur::EncryptString("FrameCount");
	/***
    * \field LoopIndex
    * \type integer
    * \ns Animator
    * \desc The frame the animator loops back to.
    */
	Hash_LoopIndex = Murmur::EncryptString("LoopIndex");
	/***
	* \field RotationStyle
	* \type <ref ROTSTYLE_*>
	* \ns Animator
	* \desc The rotation style of the animator's current animation.
	*/
	Hash_RotationStyle = Murmur::EncryptString("RotationStyle");
	/***
	* \field IsLooping
	* \type boolean
	* \ns Animator
	* \desc The animation looping flag
	*/
	Hash_IsLooping = Murmur::EncryptString("IsLooping");
	/***
	* \field Ended
	* \type boolean
	* \ns Animator
	* \desc A flag that is being set when the animation has been finished playing.
	*/
	Hash_Ended = Murmur::EncryptString("Ended");
	/***
	* \field Update
	* \type boolean
	* \ns Animator
	* \desc The flag used for updating the animator.
	*/
	Hash_Update = Murmur::EncryptString("Update");

	TypeImpl::RegisterClass(Class);
	TypeImpl::ExposeClass(Class);
}

#define GET_ARG(argIndex, argFunction) (StandardLibrary::argFunction(args, argIndex, threadID))

Obj* AnimatorImpl::Constructor() {
	return (Obj*)New(new Animator());
}
ObjAnimator* AnimatorImpl::New(Animator* animator) {
	ObjAnimator* objAnimator = (ObjAnimator*)NewNativeInstance(sizeof(ObjAnimator));
	Memory::Track(objAnimator, "NewAnimator");
	objAnimator->Object.Class = Class;
	objAnimator->InstanceObj.PropertyGet = VM_PropertyGet;
	objAnimator->InstanceObj.PropertySet = VM_PropertySet;
	objAnimator->InstanceObj.Destructor = Dispose;
	objAnimator->AnimatorPtr = animator;
	return objAnimator;
}
void AnimatorImpl::Dispose(Obj* object) {
	ObjAnimator* objAnimator = (ObjAnimator*)object;

	delete objAnimator->AnimatorPtr;
	objAnimator->AnimatorPtr = nullptr;

	InstanceImpl::Dispose(object);
}

/***
 * \constructor
 * \desc Creates an animator object.
 * \paramOpt sprite (integer): The index of the sprite.
 * \paramOpt animationID (integer): Which animation to use.
 * \paramOpt frameID (integer): Which frame to use.
 * \ns Animator
 */
VMValue AnimatorImpl::VM_Initializer(int argCount, VMValue* args, Uint32 threadID) {
	StandardLibrary::CheckAtLeastArgCount(argCount, 1);

	ObjAnimator* objAnimator = AS_ANIMATOR(args[0]);
	int spriteIndex = argCount >= 2 ? GET_ARG(1, GetInteger) : -1;
	int animationID = argCount >= 3 ? GET_ARG(2, GetInteger) : 0;
	int frameID = argCount >= 4 ? GET_ARG(3, GetInteger) : 0;

	if (spriteIndex >= 0) {
		ApplyAnimation(objAnimator->AnimatorPtr, spriteIndex, animationID, frameID, true);
	}

	return OBJECT_VAL(objAnimator);
}

#undef GET_ARG

#define GET_FIELD(name) \
	if (hash == Hash_##name) { \
		if (result) \
			*result = INTEGER_VAL(animator->name); \
		return true; \
	}

bool AnimatorImpl::VM_PropertyGet(Obj* object, Uint32 hash, VMValue* result, Uint32 threadID) {
	Animator* animator = ((ObjAnimator*)object)->AnimatorPtr;
	if (animator == nullptr) {
		return false;
	}

	GET_FIELD(Sprite);
	GET_FIELD(CurrentAnimation);
	GET_FIELD(CurrentFrame);
	GET_FIELD(PrevAnimation);
	GET_FIELD(AnimationSpeed);
	GET_FIELD(AnimationTimer);
	GET_FIELD(Duration);
	GET_FIELD(FrameCount);
	GET_FIELD(LoopIndex);
	GET_FIELD(RotationStyle);
	GET_FIELD(IsLooping);
	GET_FIELD(Ended);
	GET_FIELD(Update);

	return false;
}

#undef GET_FIELD

#define SET_FIELD(name) \
	if (hash == Hash_##name) { \
		if (ScriptManager::DoIntegerConversion(value, threadID)) \
			animator->name = AS_INTEGER(value); \
		return true; \
	}

bool AnimatorImpl::VM_PropertySet(Obj* object, Uint32 hash, VMValue value, Uint32 threadID) {
	Animator* animator = ((ObjAnimator*)object)->AnimatorPtr;
	if (animator == nullptr) {
		return false;
	}

	SET_FIELD(Sprite);
	SET_FIELD(CurrentAnimation);
	SET_FIELD(CurrentFrame);
	SET_FIELD(PrevAnimation);
	SET_FIELD(AnimationSpeed);
	SET_FIELD(AnimationTimer);
	SET_FIELD(Duration);
	SET_FIELD(FrameCount);
	SET_FIELD(LoopIndex);
	SET_FIELD(RotationStyle);
	SET_FIELD(IsLooping);
	SET_FIELD(Ended);
	SET_FIELD(Update);

	return false;
}

#undef SET_FIELD

// Loads an animation's frame data into an animator
// Shared by Animator.Create, new Animator(), and Animator.SetAnimation
void AnimatorImpl::ApplyAnimation(Animator* animator, int spriteIndex, int animationID, int frameID, bool forceApply) {
	if (spriteIndex < 0 || spriteIndex >= (int)Scene::SpriteList.size() || !Scene::SpriteList[spriteIndex]) {
		animator->Frames.clear();
		animator->Sprite = -1;
		animator->CurrentAnimation = -1;
		animator->CurrentFrame = -1;
		return;
	}

	ISprite* sprite = Scene::SpriteList[spriteIndex]->AsSprite;
	if (!sprite || animationID < 0 || animationID >= (int)sprite->Animations.size()) {
		animator->CurrentAnimation = -1;
		return;
	}

	Animation& anim = sprite->Animations[animationID];
	if (frameID < 0 || frameID >= (int)anim.Frames.size()) {
		animator->CurrentFrame = -1;
		return;
	}

	if (animator->CurrentAnimation == animationID && !forceApply) {
		return;
	}

	animator->Frames = anim.Frames;
	animator->AnimationTimer = 0;
	animator->Sprite = spriteIndex;
	animator->CurrentFrame = frameID;
	animator->FrameCount = anim.FrameCount;
	animator->Duration = animator->Frames[frameID].Duration;
	animator->AnimationSpeed = anim.AnimationSpeed;
	animator->RotationStyle = anim.Flags;
	animator->LoopIndex = anim.FrameToLoop;
	animator->PrevAnimation = animator->CurrentAnimation;
	animator->CurrentAnimation = animationID;
	animator->IsLooping = true;
	animator->Update = true;
	animator->Ended = false;

	if (animator->RotationStyle == ROTSTYLE_STATICFRAMES) {
		animator->FrameCount >>= 1;
	}
}
