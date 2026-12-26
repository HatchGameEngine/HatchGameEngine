#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/TypeImpl/NativeFunctionImpl.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>

/***
* \class NativeFunction
* \desc A function implemented natively, rather than in HSL.
*/

NativeFunctionImpl::NativeFunctionImpl(ScriptManager* manager) {
	Manager = manager;
	Class = nullptr;

	// Creating the class already needs this, because classes have native methods
	Manager->ImplNativeFunction = this;

	Class = Manager->NewClass("NativeFunction");
	Class->NewFn = Constructor;

#ifdef HSL_VM
	Manager->DefineNative(Class, "Bind", VM_Bind);
	Manager->DefineNative(Class, "BindArguments", VM_BindArguments);
#endif

	TypeImpl::RegisterClass(manager, Class);
	TypeImpl::ExposeClass(manager, Class);
}

Obj* NativeFunctionImpl::Constructor(VMThread* thread) {
	throw ScriptException("Cannot directly construct NativeFunction!");
	return nullptr;
}

Obj* NativeFunctionImpl::New(NativeFn function) {
	ObjNativeFunction* native = (ObjNativeFunction*)Manager->AllocateObject(sizeof(ObjNativeFunction), OBJ_NATIVE_FUNCTION);
	Memory::Track(native, "NewNative");
	native->Object.Class = Class;
	native->Function = function;
	return (Obj*)native;
}

#ifdef HSL_VM
#define GET_ARG(argIndex, argFunction) (ScriptTypes::argFunction(args, argIndex, thread))

#define THROW_ERROR(...) thread->ThrowRuntimeError(false, __VA_ARGS__)

/***
 * \method Bind
 * \desc Binds a receiver, and optionally arguments, to the native function.
 * \param receiver (value): The receiver to bind.
 * \paramOpt ... (varargs): The arguments to bind.
 * \return <ref BoundMethod> Returns a bound method.
 * \ns NativeFunction
 */
VMValue NativeFunctionImpl::VM_Bind(int argCount, VMValue* args, VMThread* thread) {
	if (argCount < 1) {
		ScriptManager::CheckAtLeastArgCount(argCount, 1, thread);
		return NULL_VAL;
	}
	else if (argCount > 255) {
		THROW_ERROR("Cannot bind more than 255 arguments.");
		return NULL_VAL;
	}

	ObjNativeFunction* native = GET_ARG(0, GetNativeFunction);
	ObjBoundMethod* bound = thread->Manager->NewBoundMethod((Obj*)native, args + 1, argCount - 1);
	bound->HasReceiver = true;
	return OBJECT_VAL(bound);
}

/***
 * \method BindArguments
 * \desc Binds arguments to the native function.
 * \param ... (varargs): The arguments to bind.
 * \return <ref BoundMethod> Returns a bound method.
 * \ns Function
 */
VMValue NativeFunctionImpl::VM_BindArguments(int argCount, VMValue* args, VMThread* thread) {
	if (argCount < 1) {
		ScriptManager::CheckAtLeastArgCount(argCount, 1, thread);
		return NULL_VAL;
	}
	else if (argCount > 255) {
		THROW_ERROR("Cannot bind more than 255 arguments.");
		return NULL_VAL;
	}

	ObjNativeFunction* native = GET_ARG(0, GetNativeFunction);
	return OBJECT_VAL(thread->Manager->NewBoundMethod((Obj*)native, args + 1, argCount - 1));
}
#endif
