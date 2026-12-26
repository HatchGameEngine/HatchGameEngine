#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/TypeImpl/FunctionImpl.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>

/***
* \class Function
* \desc A function, defined in a HSL script.
*/

FunctionImpl::FunctionImpl(ScriptManager* manager) {
	Manager = manager;
	Class = Manager->NewClass("Function");
	Class->NewFn = Constructor;

#ifdef HSL_VM
	Manager->DefineNative(Class, "Bind", VM_Bind);
	Manager->DefineNative(Class, "bind", VM_Bind);
	Manager->DefineNative(Class, "BindArguments", VM_BindArguments);
#endif

	TypeImpl::RegisterClass(manager, Class);
	TypeImpl::ExposeClass(manager, Class);
}

Obj* FunctionImpl::Constructor(VMThread* thread) {
	throw ScriptException("Cannot directly construct Function!");
	return nullptr;
}

Obj* FunctionImpl::New() {
	ObjFunction* function = (ObjFunction*)Manager->AllocateObject(sizeof(ObjFunction), OBJ_FUNCTION);
	Memory::Track(function, "NewFunction");
	function->Object.Class = Class;
	function->Chunk.Init();
	return (Obj*)function;
}

#ifdef HSL_VM
#define GET_ARG(argIndex, argFunction) (ScriptTypes::argFunction(args, argIndex, thread))

#define THROW_ERROR(...) thread->ThrowRuntimeError(false, __VA_ARGS__)

/***
 * \method Bind
 * \desc Binds a receiver, and optionally arguments, to the method.
 * \param receiver (value): The receiver to bind.
 * \paramOpt ... (varargs): The arguments to bind.
 * \return <ref BoundMethod> Returns a bound method.
 * \ns Function
 */
VMValue FunctionImpl::VM_Bind(int argCount, VMValue* args, VMThread* thread) {
	if (argCount < 1) {
		ScriptManager::CheckAtLeastArgCount(argCount, 1, thread);
		return NULL_VAL;
	}

	ObjFunction* function = GET_ARG(0, GetFunction);

	if (argCount > 2) {
		if (argCount - 2 > function->Arity) {
			THROW_ERROR("Expected at most %d arguments, but received %d.",
				function->Arity + 1,
				argCount - 1);
			return NULL_VAL;
		}
		else if (argCount - 2 < function->MinArity) {
			THROW_ERROR("Expected at least %d arguments, but received only %d.",
				function->MinArity + 1,
				argCount - 1);
			return NULL_VAL;
		}
	}

	ObjBoundMethod* bound = thread->Manager->NewBoundMethod((Obj*)function, args + 1, argCount - 1);
	bound->HasReceiver = true;
	return OBJECT_VAL(bound);
}

/***
 * \method BindArguments
 * \desc Binds arguments to the method.
 * \param ... (varargs): The arguments to bind.
 * \return <ref BoundMethod> Returns a bound method.
 * \ns Function
 */
VMValue FunctionImpl::VM_BindArguments(int argCount, VMValue* args, VMThread* thread) {
	if (argCount < 1) {
		ScriptManager::CheckAtLeastArgCount(argCount, 1, thread);
		return NULL_VAL;
	}

	ObjFunction* function = GET_ARG(0, GetFunction);

	if (argCount - 1 > function->Arity) {
		THROW_ERROR("Expected at most %d arguments, but received %d.",
			function->Arity,
			argCount - 1);
		return NULL_VAL;
	}
	else if (argCount - 1 < function->MinArity) {
		THROW_ERROR("Expected at least %d arguments, but received only %d.",
			function->MinArity,
			argCount - 1);
		return NULL_VAL;
	}

	return OBJECT_VAL(thread->Manager->NewBoundMethod((Obj*)function, args + 1, argCount - 1));
}
#endif
