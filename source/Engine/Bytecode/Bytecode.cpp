#include <Engine/Bytecode/Bytecode.h>
#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/IO/MemoryStream.h>
#include <Engine/Utilities/StringUtils.h>

#define BYTECODE_VERSION 0x0006

Uint32 Bytecode::LatestVersion = BYTECODE_VERSION;
vector<const char*> Bytecode::FunctionNames{"<anonymous-fn>", "main"};

const char* Bytecode::OpcodeNames[OP_LAST] = {"OP_NOP",
	"OP_CONSTANT",
	"OP_DEFINE_GLOBAL",
	"OP_GET_PROPERTY",
	"OP_SET_PROPERTY",
	"OP_GET_GLOBAL",
	"OP_SET_GLOBAL",
	"OP_GET_LOCAL",
	"OP_SET_LOCAL",
	"OP_PRINT_STACK",
	"OP_INHERIT",
	"OP_RETURN",
	"OP_METHOD_V4",
	"OP_CLASS",
	"OP_CALL",
	"OP_UNUSED_1",
	"OP_INVOKE_V3",
	"OP_JUMP",
	"OP_JUMP_IF_FALSE",
	"OP_JUMP_BACK",
	"OP_POP",
	"OP_COPY",
	"OP_ADD",
	"OP_SUBTRACT",
	"OP_MULTIPLY",
	"OP_DIVIDE",
	"OP_MODULO",
	"OP_NEGATE",
	"OP_INCREMENT",
	"OP_DECREMENT",
	"OP_BITSHIFT_LEFT",
	"OP_BITSHIFT_RIGHT",
	"OP_NULL",
	"OP_TRUE",
	"OP_FALSE",
	"OP_BW_NOT",
	"OP_BW_AND",
	"OP_BW_OR",
	"OP_BW_XOR",
	"OP_LG_NOT",
	"OP_LG_AND",
	"OP_LG_OR",
	"OP_EQUAL",
	"OP_EQUAL_NOT",
	"OP_GREATER",
	"OP_GREATER_EQUAL",
	"OP_LESS",
	"OP_LESS_EQUAL",
	"OP_PRINT",
	"OP_ENUM_NEXT",
	"OP_SAVE_VALUE",
	"OP_LOAD_VALUE",
	"OP_WITH",
	"OP_GET_ELEMENT",
	"OP_SET_ELEMENT",
	"OP_NEW_ARRAY",
	"OP_NEW_MAP",
	"OP_SWITCH_TABLE",
	"OP_SET_ARGUMENT_SLOT",
	"OP_EVENT_V4",
	"OP_TYPEOF",
	"OP_NEW",
	"OP_IMPORT",
	"OP_SWITCH",
	"OP_POPN",
	"OP_HAS_PROPERTY",
	"OP_IMPORT_MODULE",
	"OP_ADD_ENUM",
	"OP_NEW_ENUM",
	"OP_GET_SUPERCLASS",
	"OP_GET_MODULE_LOCAL",
	"OP_SET_MODULE_LOCAL",
	"OP_DEFINE_MODULE_LOCAL",
	"OP_USE_NAMESPACE",
	"OP_DEFINE_CONSTANT",
	"OP_INTEGER",
	"OP_DECIMAL",
	"OP_INVOKE",
	"OP_SUPER_INVOKE",
	"OP_EVENT",
	"OP_METHOD",
	"OP_NEW_HITBOX",
	"OP_LOCATION_STACK",
	"OP_LOCATION_MODULE_LOCAL",
	"OP_LOCATION_GLOBAL",
	"OP_LOCATION_PROPERTY",
	"OP_LOCATION_SUPER_PROPERTY",
	"OP_LOCATION_ELEMENT",
	"OP_LOAD_INDIRECT",
	"OP_STORE_INDIRECT",
	"OP_COPY_AND_LOAD_INDIRECT"};

OpCodeInfo* Bytecode::OpcodeInfo = NULL;

#define OPERAND_I32 sizeof(Uint32)
#define OPERAND_I16 sizeof(Uint16)
#define OPERAND_I8 sizeof(Uint8)

void Bytecode::MakeOpcodeInfo() {
	OpcodeInfo = (OpCodeInfo*)Memory::TrackedCalloc("Bytecode::OpcodeInfo", OP_LAST, sizeof(OpCodeInfo));

#define OP(op, operandSize, stackOperation, stackEffect) OpcodeInfo[op] = OpCodeInfo{operandSize, stackOperation, stackEffect}

	// OperandSize is how many bytes must be read after the opcode. This value plus one this gets the total size of the opcode
	// StackOp is whether the opcode does something to the stack.
	// StackEffect is the amount of values added or removed from the stack when this opcode executes.

    //                              OperandSize                         StackOp StackEffect
    OP(OP_CONSTANT,                 OPERAND_I32,                        true,   1);

    OP(OP_DEFINE_GLOBAL,            OPERAND_I32,                        false,  0);
    OP(OP_GET_PROPERTY,             OPERAND_I32,                        true,   0);
    OP(OP_SET_PROPERTY,             OPERAND_I32,                        false,  0);
    OP(OP_GET_GLOBAL,               OPERAND_I32,                        true,   1);
    OP(OP_SET_GLOBAL,               OPERAND_I32,                        false,  0);
    OP(OP_GET_LOCAL,                OPERAND_I8,                         true,   1);
    OP(OP_SET_LOCAL,                OPERAND_I8,                         false,  0);

    OP(OP_PRINT_STACK,              0,                                  false,  0);

    OP(OP_INHERIT,                  OPERAND_I32,                        false,  0);
    OP(OP_RETURN,                   0,                                  false,  0);
    OP(OP_METHOD_V4,                OPERAND_I8 + OPERAND_I32,           false,  0);
    OP(OP_CLASS,                    OPERAND_I32 + OPERAND_I8,           false,  0);

    OP(OP_CALL,                     OPERAND_I8,                         false,  0);

    OP(OP_INVOKE_V3,                (OPERAND_I8 * 2) + OPERAND_I32,     false,  0);

    OP(OP_JUMP,                     OPERAND_I16,                        false,  0);
    OP(OP_JUMP_IF_FALSE,            OPERAND_I16,                        false,  0);
    OP(OP_JUMP_BACK,                OPERAND_I16,                        false,  0);

    OP(OP_POP,                      0,                                  true,   -1);
    OP(OP_COPY,                     OPERAND_I8,                         false,  0);

    OP(OP_ADD,                      0,                                  true,   -1);
    OP(OP_SUBTRACT,                 0,                                  true,   -1);
    OP(OP_MULTIPLY,                 0,                                  true,   -1);
    OP(OP_DIVIDE,                   0,                                  true,   -1);
    OP(OP_MODULO,                   0,                                  true,   -1);
    OP(OP_NEGATE,                   0,                                  true,   0);
    OP(OP_INCREMENT,                0,                                  true,   0);
    OP(OP_DECREMENT,                0,                                  true,   0);

    OP(OP_BITSHIFT_LEFT,            0,                                  true,   -1);
    OP(OP_BITSHIFT_RIGHT,           0,                                  true,   -1);

    OP(OP_NULL,                     0,                                  true,   1);
    OP(OP_TRUE,                     0,                                  true,   1);
    OP(OP_FALSE,                    0,                                  true,   1);

    OP(OP_BW_NOT,                   0,                                  true,   0);
    OP(OP_BW_AND,                   0,                                  true,   -1);
    OP(OP_BW_OR,                    0,                                  true,   -1);
    OP(OP_BW_XOR,                   0,                                  true,   -1);

    OP(OP_LG_NOT,                   0,                                  true,   0);
    OP(OP_LG_AND,                   0,                                  true,   -1);
    OP(OP_LG_OR,                    0,                                  true,   -1);

    OP(OP_EQUAL,                    0,                                  true,   -1);
    OP(OP_EQUAL_NOT,                0,                                  true,   -1);
    OP(OP_GREATER,                  0,                                  true,   -1);
    OP(OP_GREATER_EQUAL,            0,                                  true,   -1);
    OP(OP_LESS,                     0,                                  true,   -1);
    OP(OP_LESS_EQUAL,               0,                                  true,   -1);

    OP(OP_PRINT,                    0,                                  false,  0);
    OP(OP_ENUM_NEXT,                0,                                  false,  0);
    OP(OP_SAVE_VALUE,               0,                                  false,  0);
    OP(OP_LOAD_VALUE,               0,                                  false,  0);
    OP(OP_WITH,                     OPERAND_I8 + OPERAND_I16,           false,  0); // NOTE: This one is variable sized
    OP(OP_GET_ELEMENT,              0,                                  true,   -1);
    OP(OP_SET_ELEMENT,              0,                                  false,  0);
    OP(OP_NEW_ARRAY,                OPERAND_I32,                        false,  0);
    OP(OP_NEW_MAP,                  OPERAND_I32,                        false,  0);

    OP(OP_SWITCH_TABLE,             0,                                  false,  0); // NOTE: This too is variable sized
    OP(OP_SET_ARGUMENT_SLOT,        OPERAND_I8,                         false,  0);
    OP(OP_EVENT_V4,                 OPERAND_I8,                         false,  0);
    OP(OP_TYPEOF,                   0,                                  true,   0);
    OP(OP_NEW,                      OPERAND_I8,                         false,  0);
    OP(OP_IMPORT,                   OPERAND_I32,                        false,  0);
    OP(OP_SWITCH,                   OPERAND_I16 * 2,                    false,  0); // NOTE: This too is variable sized
    OP(OP_POPN,                     OPERAND_I8,                         false,  0);
    OP(OP_HAS_PROPERTY,             OPERAND_I32,                        true,   0);
    OP(OP_IMPORT_MODULE,            OPERAND_I32,                        false,  0);
    OP(OP_ADD_ENUM,                 OPERAND_I32,                        false,  0);
    OP(OP_NEW_ENUM,                 OPERAND_I32,                        false,  0);
    OP(OP_GET_SUPERCLASS,           0,                                  true,   0);
    OP(OP_GET_MODULE_LOCAL,         OPERAND_I16,                        true,   1);
    OP(OP_SET_MODULE_LOCAL,         OPERAND_I16,                        false,  0);
    OP(OP_DEFINE_MODULE_LOCAL,      0,                                  false,  0);
    OP(OP_USE_NAMESPACE,            OPERAND_I32,                        false,  0);
    OP(OP_DEFINE_CONSTANT,          OPERAND_I32,                        false,  0);
    OP(OP_INTEGER,                  OPERAND_I32,                        true,   1);
    OP(OP_DECIMAL,                  OPERAND_I32,                        true,   1);
    OP(OP_INVOKE,                   OPERAND_I8 + OPERAND_I32,           false,  0);
    OP(OP_SUPER_INVOKE,             OPERAND_I8 + OPERAND_I32,           false,  0);
    OP(OP_EVENT,                    OPERAND_I16,                        false,  0);
    OP(OP_METHOD,                   OPERAND_I16 + OPERAND_I32,          false,  0);
    OP(OP_NEW_HITBOX,               0,                                  true,   -3);

    OP(OP_LOCATION_STACK,           OPERAND_I8,                         true,   1);
    OP(OP_LOCATION_MODULE_LOCAL,    OPERAND_I16,                        true,   1);
    OP(OP_LOCATION_GLOBAL,          OPERAND_I32,                        true,   1);
    OP(OP_LOCATION_PROPERTY,        OPERAND_I32,                        false,  0);
    OP(OP_LOCATION_SUPER_PROPERTY,  OPERAND_I32,                        false,  0);
    OP(OP_LOCATION_ELEMENT,         0,                                  false,  0);
    OP(OP_LOAD_INDIRECT,            0,                                  false,  0);
    OP(OP_STORE_INDIRECT,           0,                                  false,  0);
    OP(OP_COPY_AND_LOAD_INDIRECT,   0,                                  false,  0);

#undef OP
}
void Bytecode::FreeOpcodeInfo() {
	Memory::Free(OpcodeInfo);
	OpcodeInfo = nullptr;
}

Bytecode::Bytecode() {
	Version = LatestVersion;
}

Bytecode::~Bytecode() {
	Memory::Free(SourceFilename);
}

bool Bytecode::Read(Stream* stream, ScriptManager* manager, HashMap<char*>* tokens) {
	Uint8 magic[4];
	stream->ReadBytes(magic, 4);
	if (memcmp(BYTECODE_MAGIC, magic, 4) != 0) {
		Log::Print(Log::LOG_ERROR, "Incorrect magic!");
		return false;
	}

	Version = stream->ReadByte();

	if (Version > BYTECODE_VERSION) {
		Log::Print(Log::LOG_ERROR, "Unsupported bytecode version 0x%02X!", Version);
		return false;
	}

	Flags = stream->ReadByte();
	stream->Skip(1);
	stream->Skip(1);

	HasDebugInfo = Flags & BYTECODE_FLAG_DEBUGINFO;
	bool hasSourceFilename = Flags & BYTECODE_FLAG_SOURCEFILENAME;

	int chunkCount = stream->ReadInt32();
	if (!chunkCount) {
		Log::Print(Log::LOG_ERROR, "Bytecode contains no chunks!");
		return false;
	}

	std::vector<Uint32>* functionHashes = new std::vector<Uint32>();

	for (int i = 0; i < chunkCount; i++) {
		ObjFunction* function = ReadChunk(stream, manager, functionHashes);

		function->Index = (size_t)i;

		Functions.push_back(function);
	}

	if (HasDebugInfo) {
		int tokenCount = stream->ReadInt32();
		if (tokens) {
			for (int t = 0; t < tokenCount; t++) {
				char* string = stream->ReadString();
				Uint32 hash = Murmur::EncryptString(string);
				if (!tokens->Exists(hash)) {
					tokens->Put(hash, string);
				}
				else {
					Memory::Free(string);
				}
			}

			for (size_t i = 0; i < Functions.size(); i++) {
				Uint32 hash = (*functionHashes)[i];
				if (tokens->Exists(hash)) {
					Functions[i]->Name = StringUtils::Duplicate(tokens->Get(hash));
				}
			}
		}
		else {
			for (int t = 0; t < tokenCount; t++) {
				stream->SkipString();
			}
		}
	}
	else {
		char fnHash[9];
		for (size_t i = 0; i < Functions.size(); i++) {
			snprintf(fnHash, sizeof(fnHash), "%08X", (*functionHashes)[i]);
			Functions[i]->Name = StringUtils::Duplicate(fnHash);
		}
	}

	delete functionHashes;

	if (hasSourceFilename) {
		SourceFilename = stream->ReadString();
	}

	return true;
}
bool Bytecode::Read(BytecodeContainer bytecode, ScriptManager* manager, HashMap<char*>* tokens) {
	MemoryStream* stream = MemoryStream::New(bytecode.Data, bytecode.Size);
	if (!stream) {
		return false;
	}

	bool success = Read(stream, manager, tokens);
	stream->Close();
	return success;
}
ObjFunction* Bytecode::ReadChunk(Stream* stream, ScriptManager* manager, std::vector<Uint32>* functionHashes) {
	int length = stream->ReadInt32();
	Uint8 arity, minArity;
	int opcodeCount = 0;

	if (Version < 0x0001) {
		arity = (Uint8)stream->ReadInt32();
		minArity = arity;
	}
	else {
		arity = stream->ReadByte();
		minArity = stream->ReadByte();
	}

	if (Version > 0x0002) {
		opcodeCount = stream->ReadUInt32();
	}

	Uint32 hash = stream->ReadUInt32();
	if (functionHashes) {
		functionHashes->push_back(hash);
	}

	ObjFunction* function = manager->NewFunction();
	function->Arity = arity;
	function->MinArity = minArity;

	Chunk* chunk = &function->Chunk;
	chunk->Count = length;
	chunk->OpcodeCount = opcodeCount;
	chunk->OwnsMemory = true;

	chunk->Code = (Uint8*)Memory::Malloc(length * sizeof(Uint8));
	stream->ReadBytes(chunk->Code, length * sizeof(Uint8));

	if (HasDebugInfo) {
		chunk->Lines = (int*)Memory::Malloc(length * sizeof(int));
		stream->ReadBytes(chunk->Lines, length * sizeof(int));
	}

	int constantCount = stream->ReadInt32();
	chunk->Constants->reserve(constantCount);
	for (int c = 0; c < constantCount; c++) {
		Uint8 type = stream->ReadByte();
		switch (type) {
		case Bytecode::VALUE_TYPE_INTEGER:
			chunk->AddConstant(INTEGER_VAL(stream->ReadInt32()));
			break;
		case Bytecode::VALUE_TYPE_DECIMAL:
			chunk->AddConstant(DECIMAL_VAL(stream->ReadFloat()));
			break;
		case Bytecode::VALUE_TYPE_HITBOX: {
			Sint16 left = stream->ReadInt16();
			Sint16 top = stream->ReadInt16();
			Sint16 right = stream->ReadInt16();
			Sint16 bottom = stream->ReadInt16();
			chunk->AddConstant(HITBOX_VAL(left, top, right, bottom));
			break;
		}
		case Bytecode::VALUE_TYPE_STRING: {
			char* chars = stream->ReadString();
			ObjString* string = manager->TakeString(chars);
			chunk->AddConstant(OBJECT_VAL(string));
			break;
		}
		default:
			chunk->AddConstant(NULL_VAL);
			break;
		}
	}

	if (Flags & BYTECODE_FLAG_VARNAMES) {
		Uint16 numLocals = stream->ReadUInt16();
		if (numLocals) {
			chunk->Locals = new vector<ChunkLocal>;
			ReadLocals(stream, chunk->Locals, numLocals);
		}

		Uint16 numModuleLocals = stream->ReadUInt16();
		if (numModuleLocals) {
			chunk->ModuleLocals = new vector<ChunkLocal>;
			ReadLocals(stream, chunk->ModuleLocals, numModuleLocals);
		}
	}

	if (Flags & BYTECODE_FLAG_BREAKPOINTS) {
		chunk->BreakpointCount = stream->ReadUInt16();
		if (chunk->BreakpointCount) {
			chunk->Breakpoints = (Uint32*)Memory::Calloc(chunk->BreakpointCount, sizeof(Uint32));
			for (Uint16 i = 0; i < chunk->BreakpointCount; i++) {
				chunk->Breakpoints[i] = stream->ReadUInt32();
			}
		}
	}

	return function;
}
void Bytecode::ReadLocals(Stream* stream, vector<ChunkLocal>* locals, int numLocals) {
	for (int i = 0; i < numLocals; i++) {
		char* name = stream->ReadString();
		Uint8 flags = stream->ReadByte();

		ChunkLocal local;
		local.Name = name;
		local.Resolved = flags & CHUNKLOCAL_FLAG_RESOLVED;
		local.Constant = flags & CHUNKLOCAL_FLAG_CONST;
		local.Index = stream->ReadUInt32();
		local.Position = stream->ReadUInt32();

		locals->push_back(local);
	}
}

void Bytecode::Write(Stream* stream, HashMap<Token>* tokenMap) {
	size_t chunkCount = Functions.size();

	Flags = 0;

	if (HasDebugInfo) {
		Flags |= BYTECODE_FLAG_DEBUGINFO;
		Flags |= BYTECODE_FLAG_VARNAMES;

		for (size_t c = 0; c < chunkCount; c++) {
			if (Functions[c]->Chunk.BreakpointCount) {
				Flags |= BYTECODE_FLAG_BREAKPOINTS;
				break;
			}
		}
	}
	if (SourceFilename) {
		Flags |= BYTECODE_FLAG_SOURCEFILENAME;
	}

	stream->WriteBytes((char*)BYTECODE_MAGIC, 4);
	stream->WriteByte(Version);
	stream->WriteByte(Flags);
	stream->WriteByte(0x00);
	stream->WriteByte(0x00);

	stream->WriteUInt32(chunkCount);

	for (size_t c = 0; c < chunkCount; c++) {
		WriteChunk(stream, Functions[c]);
	}

	// Add tokens
	if (HasDebugInfo && tokenMap) {
		stream->WriteUInt32(tokenMap->Count() + FunctionNames.size());
		std::for_each(
			FunctionNames.begin(), FunctionNames.end(), [stream](const char* name) {
				stream->WriteBytes((void*)name, strlen(name) + 1);
			});
		tokenMap->WithAll([stream](Uint32, Token t) -> void {
			stream->WriteBytes(t.Start, t.Length);
			stream->WriteByte(0); // NULL terminate
		});
	}

	if (SourceFilename) {
		stream->WriteBytes(SourceFilename, strlen(SourceFilename) + 1);
	}
}
void Bytecode::WriteChunk(Stream* stream, ObjFunction* function) {
	Chunk* chunk = &function->Chunk;

	stream->WriteUInt32(chunk->Count);
	if (Version >= 0x0001) {
		stream->WriteByte(function->Arity);
		stream->WriteByte(function->MinArity);
	}
	else {
		stream->WriteUInt32(function->Arity);
	}

	if (Version >= 0x0003) {
		stream->WriteUInt32(chunk->OpcodeCount);
	}

	stream->WriteUInt32(Murmur::EncryptString(function->Name));

	stream->WriteBytes(chunk->Code, chunk->Count);
	if (HasDebugInfo) {
		stream->WriteBytes(chunk->Lines, chunk->Count * sizeof(int));
	}

	int constSize = (int)chunk->Constants->size();
	stream->WriteUInt32(constSize);
	for (int i = 0; i < constSize; i++) {
		VMValue constt = (*chunk->Constants)[i];
		Uint8 type = (Uint8)constt.Type;

		switch (type) {
		case VAL_INTEGER:
			stream->WriteByte(Bytecode::VALUE_TYPE_INTEGER);
			stream->WriteBytes(&AS_INTEGER(constt), sizeof(int));
			break;
		case VAL_DECIMAL:
			stream->WriteByte(Bytecode::VALUE_TYPE_DECIMAL);
			stream->WriteBytes(&AS_DECIMAL(constt), sizeof(float));
			break;
		case VAL_HITBOX:
			stream->WriteByte(Bytecode::VALUE_TYPE_HITBOX);
			stream->WriteInt16(constt.as.Value.Hitbox[HITBOX_LEFT]);
			stream->WriteInt16(constt.as.Value.Hitbox[HITBOX_TOP]);
			stream->WriteInt16(constt.as.Value.Hitbox[HITBOX_RIGHT]);
			stream->WriteInt16(constt.as.Value.Hitbox[HITBOX_BOTTOM]);
			break;
		case VAL_OBJECT:
			if (OBJECT_TYPE(constt) == OBJ_STRING) {
				ObjString* str = AS_STRING(constt);
				stream->WriteByte(Bytecode::VALUE_TYPE_STRING);
				stream->WriteBytes(str->Chars, str->Length + 1);
			}
			else {
				printf("Unsupported object type...Chief. (%s)\n",
					GetObjectTypeString(OBJECT_TYPE(constt)));
				stream->WriteByte(Bytecode::VALUE_TYPE_NULL);
			}
			break;
		}
	}

	if (Flags & BYTECODE_FLAG_VARNAMES) {
		int numLocals = chunk->Locals ? std::min((int)chunk->Locals->size(), 0xFFFF) : 0;
		WriteLocals(stream, chunk->Locals, numLocals);

		numLocals = chunk->ModuleLocals ? std::min((int)chunk->ModuleLocals->size(), 0xFFFF) : 0;
		WriteLocals(stream, chunk->ModuleLocals, numLocals);
	}

	if (Flags & BYTECODE_FLAG_BREAKPOINTS) {
		stream->WriteUInt16(chunk->BreakpointCount);
		for (Uint16 i = 0; i < chunk->BreakpointCount; i++) {
			stream->WriteUInt32(chunk->Breakpoints[i]);
		}
	}
}
void Bytecode::WriteLocals(Stream* stream, vector<ChunkLocal>* locals, int numLocals) {
	if (!locals) {
		stream->WriteUInt16(0);
		return;
	}

	stream->WriteUInt16(numLocals);

	for (int i = 0; i < numLocals; i++) {
		ChunkLocal local = (*locals)[i];

		Uint8 flags = 0;
		if (local.Resolved) {
			flags |= CHUNKLOCAL_FLAG_RESOLVED;
		}
		if (local.Constant) {
			flags |= CHUNKLOCAL_FLAG_CONST;
		}

		stream->WriteBytes((void*)local.Name, strlen(local.Name) + 1);
		stream->WriteByte(flags);
		stream->WriteUInt32(local.Index);
		stream->WriteUInt32(local.Position);
	}
}

int Bytecode::GetTotalOpcodeSize(uint8_t* op) {
	switch (*op) {
	case OP_WITH:
		// This opcode is variable sized...
		if (*(op + 1) == 3) {
			return 5;
		}
		break;
		// OP_SWITCH_TABLE and OP_SWITCH aren't handled because they're very old opcodes (pre-v1)
		// that the compiler will never emit.
	}

	return OpcodeInfo[*op].OperandSize + 1;
}

bool Bytecode::IsConstantIndexOpcode(Uint8 opcode) {
	switch (opcode) {
	case OP_CONSTANT:
	case OP_IMPORT:
	case OP_IMPORT_MODULE:
		return true;
	default:
		return false;
	}
}
