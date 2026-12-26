#ifndef ENGINE_BYTECODE_TYPEIMPL_STREAMIMPL_H
#define ENGINE_BYTECODE_TYPEIMPL_STREAMIMPL_H

#include <Engine/Bytecode/Types.h>
#include <Engine/Bytecode/TypeImpl/TypeImpl.h>

#define CLASS_STREAM "Stream"

#define IS_STREAM(value) IsNativeInstance(value, CLASS_STREAM)
#define AS_STREAM(value) ((ObjStream*)AS_OBJECT(value))

class ScriptManager;

class StreamImpl : public TypeImpl {
public:
	StreamImpl(ScriptManager* manager);

	static Obj* Constructor(VMThread* thread);
	ObjStream* New(void* streamPtr, bool writable);
	static void Dispose(Obj* object);
};

#endif /* ENGINE_BYTECODE_TYPEIMPL_STREAMIMPL_H */
