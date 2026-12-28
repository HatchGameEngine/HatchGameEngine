#ifndef ENGINE_BYTECODE_TYPES_H
#define ENGINE_BYTECODE_TYPES_H

#include <Engine/Includes/Standard.h>

#include <HSL/API.h>
#include <HSL/Exceptions/ScriptException.h>
#include <HSL/TypeImpl/InstanceImpl.h>
#include <HSL/TypeImpl/TypeImpl.h>
#include <HSL/Types.h>
#include <HSL/Value.h>
#include <HSL/ValuePrinter.h>
#include <HSL/VMThread.h>
#include <Utilities/PrintBuffer.h>

#include <Engine/Rendering/Material.h>

#include <Engine/ResourceTypes/Font.h>

struct Animator;

// These come from the hsl library.
// The library also has its own versions of classes such as Log, Memory, and Stream.
// Those are not here because the engine's are the ones that should be used.
using hsl::Value;
using hsl::ValuePrinter;
using hsl::ScriptException;
using hsl::PrintBuffer;
using hsl::VMThread;
using hsl::VMValue;
using hsl::Chunk;
using hsl::ChunkLocal;
using hsl::BytecodeContainer;
using hsl::CallFrame;
using hsl::WithIter;
using hsl::VMThreadCallback;
using hsl::Obj;
using hsl::ObjString;
using hsl::ObjModule;
using hsl::ObjFunction;
using hsl::ObjAPINative;
using hsl::ObjNative;
using hsl::ObjClass;
using hsl::ObjInstance;
using hsl::ObjBoundMethod;
using hsl::ObjArray;
using hsl::ObjMap;
using hsl::ObjNamespace;
using hsl::ObjEnum;
using hsl::ObjStream;
using hsl::Table;
using hsl::NativeFn;
using hsl::ValueGetFn;
using hsl::ValueSetFn;
using hsl::ObjType;
using hsl::TypeImpl;
using hsl::InstanceImpl;

using hsl::GetTypeString;
using hsl::GetObjectTypeString;
using hsl::GetValueTypeString;
using hsl::IsObjectType;
using hsl::IsNativeInstance;
using hsl::HasInitializer;
using hsl::HITBOX_VAL;
using hsl::buffer_printf;
using hsl::buffer_write;
#ifdef WIN32
using hsl::INTEGER_VAL;
using hsl::DECIMAL_VAL;
using hsl::OBJECT_VAL;
using hsl::INTEGER_LINK_VAL;
using hsl::DECIMAL_LINK_VAL;
#endif

using hsl::VAL_NULL;
using hsl::VAL_INTEGER;
using hsl::VAL_DECIMAL;
using hsl::VAL_OBJECT;
using hsl::VAL_LINKED_INTEGER;
using hsl::VAL_LINKED_DECIMAL;
using hsl::VAL_HITBOX;
using hsl::VAL_LOCATION;
using hsl::VAL_ERROR;
using hsl::ERROR_RES_EXIT;
using hsl::ERROR_RES_CONTINUE;
using hsl::INVOKE_OK;
using hsl::INVOKE_FAIL;
using hsl::INVOKE_DOES_NOT_EXIST;
using hsl::WITH_STATE_INIT;
using hsl::WITH_STATE_ITERATE;
using hsl::WITH_STATE_FINISH;
using hsl::WITH_STATE_INIT_SLOTTED;
using hsl::OBJ_STRING;
using hsl::OBJ_ARRAY;
using hsl::OBJ_MAP;
using hsl::OBJ_FUNCTION;
using hsl::OBJ_BOUND_METHOD;
using hsl::OBJ_MODULE;
using hsl::OBJ_CLOSURE;
using hsl::OBJ_UPVALUE;
using hsl::OBJ_CLASS;
using hsl::OBJ_NAMESPACE;
using hsl::OBJ_ENUM;
using hsl::OBJ_INSTANCE;
using hsl::OBJ_ENTITY;
using hsl::OBJ_NATIVE_FUNCTION;
using hsl::OBJ_API_NATIVE_FUNCTION;
using hsl::OBJ_NATIVE_INSTANCE;

typedef hsl::ObjNative ObjNativeFunction;

// The engine has its own versions of these macros
#undef GET_ARG
#undef GET_ARG_OPT

#define UNION_INSTANCEABLE \
	union { \
		ObjInstance InstanceObj; \
		Obj Object; \
	}

struct ObjEntity {
	UNION_INSTANCEABLE;
	void* EntityPtr;
};
struct ObjMaterial {
	UNION_INSTANCEABLE;
	Material* MaterialPtr;
};
struct ObjShader {
	UNION_INSTANCEABLE;
	void* ShaderPtr;
};
struct ObjFont {
	UNION_INSTANCEABLE;
	Font* FontPtr;
};
struct ObjTexture {
	UNION_INSTANCEABLE;
	bool IsViewTexture;
};
struct ObjAnimator {
	UNION_INSTANCEABLE;
	Animator* AnimatorPtr;
};

#undef UNION_INSTANCEABLE

#endif /* ENGINE_BYTECODE_TYPES_H */
