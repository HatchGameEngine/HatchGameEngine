#ifndef ENGINE_BYTECODE_TYPEIMPL_TYPEIMPL_H
#define ENGINE_BYTECODE_TYPEIMPL_TYPEIMPL_H

class ScriptManager;

#include <Engine/Bytecode/Types.h>
#include <Engine/Includes/Standard.h>

class TypeImpl {
public:
	ScriptManager* Manager;
	ObjClass* Class;

	static void RegisterClass(ScriptManager* manager, ObjClass* klass);
	static void ExposeClass(ScriptManager* manager, ObjClass* klass);
};

#endif /* ENGINE_BYTECODE_TYPEIMPL_TYPEIMPL_H */
