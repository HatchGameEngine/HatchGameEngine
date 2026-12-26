#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/TypeImpl/StringImpl.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>

/***
* \class String
* \desc A sequence of characters. All string literals are instances of String.
*/

StringImpl::StringImpl(ScriptManager* manager) {
	Manager = manager;
	Class = Manager->NewClass("String");
	Class->NewFn = Constructor;
#ifdef HSL_VM
	Class->ElementGet = VM_ElementGet;
#endif

	TypeImpl::RegisterClass(manager, Class);
	TypeImpl::ExposeClass(manager, Class);
}

Obj* StringImpl::Constructor(VMThread* thread) {
	throw ScriptException("Cannot directly construct String!");
	return nullptr;
}

Obj* StringImpl::New(char* chars, size_t length) {
	ObjString* string = (ObjString*)Manager->AllocateObject(sizeof(ObjString), OBJ_STRING);
	Memory::Track(string, "NewString");
	string->Object.Class = Class;
	string->Length = length;
	string->Chars = chars;
	return (Obj*)string;
}

void StringImpl::Dispose(Obj* object) {
	ObjString* string = (ObjString*)object;

	Memory::Free(string->Chars);
}

#ifdef HSL_VM
#define THROW_ERROR(...) thread->ThrowRuntimeError(false, __VA_ARGS__)

bool StringImpl::VM_ElementGet(Obj* object, VMValue at, VMValue* result, VMThread* thread) {
	ObjString* string = (ObjString*)object;

	if (!IS_INTEGER(at)) {
		THROW_ERROR("Cannot get value from array using non-Integer value as an index.");
		if (result) {
			*result = NULL_VAL;
		}
		return true;
	}

	int index = AS_INTEGER(at);
	if (index < 0) {
		index = string->Length + index;
	}

	if (index >= (int)string->Length) {
		THROW_ERROR("Index %d is out of bounds of string of length %d.",
			index,
			(int)string->Length);
		if (result) {
			*result = NULL_VAL;
		}
		return true;
	}

	if (result) {
		*result = OBJECT_VAL(thread->Manager->CopyString(&string->Chars[index], 1));
	}
	return true;
}
#endif
