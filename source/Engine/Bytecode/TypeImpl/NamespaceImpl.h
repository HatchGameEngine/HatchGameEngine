#ifndef ENGINE_BYTECODE_TYPEIMPL_NAMESPACEIMPL_H
#define ENGINE_BYTECODE_TYPEIMPL_NAMESPACEIMPL_H

#include <Engine/Bytecode/Types.h>
#include <Engine/Includes/Standard.h>

class NamespaceImpl {
public:
	static ObjClass* Class;

	static void Init();
	static Obj* Constructor();

	static Obj* New(Uint32 hash);
	static Obj* New(const char* name);

	static void Dispose(Obj* object);
};

#endif /* ENGINE_BYTECODE_TYPEIMPL_NAMESPACEIMPL_H */
