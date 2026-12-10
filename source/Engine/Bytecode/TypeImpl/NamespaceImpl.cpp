#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/StandardLibrary.h>
#include <Engine/Bytecode/TypeImpl/NamespaceImpl.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>
#include <Engine/Bytecode/Value.h>

ObjClass* NamespaceImpl::Class = nullptr;

void NamespaceImpl::Init() {
	Class = NewClass("Namespace");
	Class->NewFn = Constructor;

	TypeImpl::RegisterClass(Class);
}

Obj* NamespaceImpl::New(Uint32 hash) {
	ObjNamespace* ns = (ObjNamespace*)AllocateObject(sizeof(ObjNamespace), OBJ_NAMESPACE);
	Memory::Track(ns, "NewNamespace");
	ns->Object.Class = Class;
	ns->Fields = new Table(NULL, 16);
	ns->Name = StringUtils::Create(GetClassName(hash));
	return (Obj*)ns;
}
Obj* NamespaceImpl::New(const char* name) {
	ObjNamespace* ns = (ObjNamespace*)AllocateObject(sizeof(ObjNamespace), OBJ_NAMESPACE);
	Memory::Track(ns, "NewNamespace");
	ns->Object.Class = Class;
	ns->Fields = new Table(NULL, 16);
	ns->Name = StringUtils::Duplicate(name);
	return (Obj*)ns;
}

Obj* NamespaceImpl::Constructor() {
	throw ScriptException("Cannot directly construct Namespace!");
}

void NamespaceImpl::Dispose(Obj* object) {
	ObjNamespace* ns = (ObjNamespace*)object;

	Memory::Free(ns->Name);

	delete ns->Fields;
}
