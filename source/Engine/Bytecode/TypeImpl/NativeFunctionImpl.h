#ifndef ENGINE_BYTECODE_TYPEIMPL_NATIVEFUNCTIONIMPL_H
#define ENGINE_BYTECODE_TYPEIMPL_NATIVEFUNCTIONIMPL_H

#include <Engine/Bytecode/Types.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>

class ScriptManager;

class NativeFunctionImpl : public TypeImpl {
public:
	NativeFunctionImpl(ScriptManager* manager);

	static Obj* Constructor(VMThread* thread);
	Obj* New(NativeFn function);

#ifdef HSL_VM
	static VMValue VM_Bind(int argCount, VMValue* args, VMThread* thread);
	static VMValue VM_BindArguments(int argCount, VMValue* args, VMThread* thread);
#endif
};

#endif /* ENGINE_BYTECODE_TYPEIMPL_NATIVEFUNCTIONIMPL_H */
