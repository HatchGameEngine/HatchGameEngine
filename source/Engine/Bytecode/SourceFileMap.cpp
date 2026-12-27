#include <Engine/Bytecode/ScriptManager.h>
#include <Engine/Bytecode/SourceFileMap.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Exceptions/CompilerErrorException.h>
#include <Engine/Filesystem/Directory.h>
#include <Engine/Filesystem/File.h>
#include <Engine/Filesystem/Path.h>
#include <Engine/Hashing/CombinedHash.h>
#include <Engine/Hashing/FNV1A.h>
#include <Engine/IO/FileStream.h>
#include <Engine/IO/ResourceStream.h>
#include <Engine/Utilities/StringUtils.h>

#ifdef HSL_COMPILER
#include <Engine/Bytecode/Compiler.h>
#endif

#ifdef HSL_STANDALONE
#include <Engine/Bytecode/StandaloneMain.h>
#else
#include <Engine/Application.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#endif

#define SOURCEFILEMAP_NAME "cache://SourceFileMap.bin"

#define OBJECTS_HCM_NAME OBJECTS_DIR_NAME "Objects.hcm"

bool SourceFileMap::Initialized = false;
char SourceFileMap::Path[MAX_PATH_LENGTH];
bool SourceFileMap::Loaded = false;
bool SourceFileMap::AllowCompilation = false;
HashMap<Uint32>* SourceFileMap::Checksums = NULL;
HashMap<vector<Uint32>*>* SourceFileMap::ClassMap = NULL;
Uint32 SourceFileMap::DirectoryChecksum = 0;
Uint32 SourceFileMap::Magic = MAGIC_LE32("HMAP");

void SourceFileMap::Init() {
	if (SourceFileMap::Initialized) {
		return;
	}

	if (SourceFileMap::Checksums == NULL) {
		SourceFileMap::Checksums = new HashMap<Uint32>(CombinedHash::EncryptData, 16);
	}
	if (SourceFileMap::ClassMap == NULL) {
		SourceFileMap::ClassMap = new HashMap<vector<Uint32>*>(Murmur::EncryptData, 16);
	}

	#if __APPLE__
		Path::FromURL(PATHLOCATION_GAME_URL SCRIPTS_DIRECTORY_NAME, SourceFileMap::Path, sizeof SourceFileMap::Path);
	#else
		StringUtils::Copy(SourceFileMap::Path, SCRIPTS_DIRECTORY_NAME, sizeof SourceFileMap::Path);
	#endif

	SourceFileMap::Initialized = true;
}

void SourceFileMap::Load() {
	if (SourceFileMap::Loaded) {
		return;
	}

#ifndef HSL_STANDALONE
	if (ResourceManager::ResourceExists(OBJECTS_HCM_NAME)) {
		ResourceStream* stream = ResourceStream::New(OBJECTS_HCM_NAME);
		if (stream) {
			Uint32 magic_got;
			if ((magic_got = stream->ReadUInt32()) == SourceFileMap::Magic) {
				stream->ReadByte(); // Version
				stream->ReadByte(); // Version
				stream->ReadByte(); // Version
				stream->ReadByte(); // Version

				Uint32 count = stream->ReadUInt32();
				for (Uint32 ch = 0; ch < count; ch++) {
					Uint32 classHash = stream->ReadUInt32();
					Uint32 fnCount = stream->ReadUInt32();

					vector<Uint32>* fnList = new vector<Uint32>();
					for (Uint32 fn = 0; fn < fnCount; fn++) {
						fnList->push_back(stream->ReadUInt32());
					}

					SourceFileMap::ClassMap->Put(classHash, fnList);
				}
			}
			else {
				Log::Print(Log::LOG_ERROR,
					"Invalid ClassMap! (Expected %08X, was %08X)",
					SourceFileMap::Magic,
					magic_got);
			}
			stream->Close();
		}
	}
	else {
		Log::Print(Log::LOG_ERROR, "Could not find ClassMap!");
	}
#endif

#if defined(HSL_COMPILER) && !defined(NO_SCRIPT_COMPILING)
	SourceFileMap::AllowCompilation = true;
	SourceFileMap::ReadFileMap();
#endif

	SourceFileMap::Loaded = true;
}
void SourceFileMap::ReadFileMap() {
	Stream* stream = FileStream::New(SOURCEFILEMAP_NAME, FileStream::READ_ACCESS, true);
	if (!stream) {
		return;
	}

	size_t len = stream->Length();
	char* bytes = (char*)Memory::Malloc(len);
	if (!bytes) {
		stream->Close();
		return;
	}

	stream->ReadBytes(bytes, len);
	stream->Close();

	if (len >= sizeof(Uint32) * 3) {
		SourceFileMap::Checksums->FromBytes((Uint8*)bytes,
			(len - sizeof(Uint32)) / (sizeof(Uint32) + sizeof(Uint32)));
		SourceFileMap::DirectoryChecksum = *(Uint32*)(bytes + len - sizeof(Uint32));
	}
	else {
		SourceFileMap::DirectoryChecksum = 0;
	}

	Memory::Free(bytes);
}
bool SourceFileMap::CheckForUpdate() {
	SourceFileMap::Load();

#if defined(HSL_COMPILER) && !defined(NO_SCRIPT_COMPILING)
	if (!SourceFileMap::AllowCompilation) {
		return false;
	}

	VFSProvider* mainVfs = ResourceManager::GetMainResource();
	if (!mainVfs || !mainVfs->IsWritable()) {
		return false;
	}

	bool anyChanges = false;

	if (!Directory::Exists(SourceFileMap::Path)) {
		return false;
	}

	vector<std::filesystem::path> list;
	Directory::GetFiles(&list, SourceFileMap::Path, "*.hsl", true);

	if (list.size() == 0) {
		list.clear();
		list.shrink_to_fit();
		return false;
	}

	Directory::SortEntries(&list);

	if (!mainVfs->HasFile(OBJECTS_HCM_NAME)) {
		anyChanges = true;
	}

	size_t scriptFolderNameLen = strlen(SourceFileMap::Path);

	Uint32 oldDirectoryChecksum = SourceFileMap::DirectoryChecksum;

	SourceFileMap::DirectoryChecksum = 0x0;
	for (size_t i = 0; i < list.size(); i++) {
		std::string asStr = Path::ToString(list[i]);
		const char* listEntry = asStr.c_str();
		const char* filename = listEntry + scriptFolderNameLen;
		SourceFileMap::DirectoryChecksum = FNV1A::EncryptData(
			filename, (Uint32)strlen(filename), SourceFileMap::DirectoryChecksum);
	}

	if (oldDirectoryChecksum != SourceFileMap::DirectoryChecksum &&
		SourceFileMap::DirectoryChecksum) {
		Log::Print(Log::LOG_VERBOSE,
			"Detected new/deleted file: (%08X -> %08X)",
			oldDirectoryChecksum,
			SourceFileMap::DirectoryChecksum);
		anyChanges = true;

		SourceFileMap::Checksums->Clear();
		SourceFileMap::ClassMap->WithAll([](Uint32, vector<Uint32>* classList) -> void {
			classList->clear();
			classList->shrink_to_fit();
			delete classList;
		});
		SourceFileMap::ClassMap->Clear();
	}

	std::string scriptFolderPathStr = std::string(SourceFileMap::Path) + "/";
	const char* scriptFolderPath = scriptFolderPathStr.c_str();
	size_t scriptFolderPathLen = scriptFolderPathStr.size();

	for (size_t i = 0; i < list.size(); i++) {
		std::string asStr = Path::ToString(list[i]);
		const char* listEntry = asStr.c_str();
		const char* filename = strrchr(listEntry, '/');
		Uint32 filenameHash = 0;
		if (filename) {
			filenameHash = ScriptManager::MakeFilenameHash(
				listEntry + scriptFolderNameLen + 1);
		}
		if (!filenameHash) {
			continue;
		}

		Uint32 newChecksum = 0;
		Uint32 oldChecksum = 0;
		bool doRecompile = false;

		char* source = nullptr;

		// Read the script file
		Stream* stream = File::Open(listEntry, File::READ_ACCESS);
		if (stream) {
			size_t streamSize = stream->Length();
			if (streamSize > 0) {
				source = (char*)Memory::TrackedCalloc("SourceFileMap::SourceText", streamSize + 1, sizeof(char));
				if (source) {
					stream->ReadBytes(source, streamSize);
				}
				else {
					Log::Print(Log::LOG_ERROR, "Not enough memory for reading \"%s\"!", listEntry);
				}
			}
			stream->Close();
		}
		else {
			Log::Print(Log::LOG_ERROR, "Couldn't open \"%s\"!", listEntry);
		}

		if (source == nullptr) {
			continue;
		}

		newChecksum = Murmur::EncryptString(source);

		if (SourceFileMap::Checksums->Exists(filenameHash)) {
			oldChecksum = SourceFileMap::Checksums->Get(filenameHash);
		}
		doRecompile = newChecksum != oldChecksum;
		anyChanges |= doRecompile;

		std::string filenameForHash =
			ScriptManager::GetBytecodeFilenameForHash(filenameHash);
		const char* outFile = filenameForHash.c_str();

		// If changed, then compile.
		if (doRecompile || !mainVfs->HasFile(outFile)) {
			Compiler::PrepareCompiling();

			const char* scriptFilename = listEntry;
			if (StringUtils::StartsWith(scriptFilename, scriptFolderPath)) {
				scriptFilename += scriptFolderPathLen;
			}

			if (Compiler::DoLogging) {
				if (doRecompile) {
					Log::Print(Log::LOG_VERBOSE,
						"Recompiling %s...",
						scriptFilename);
				}
				else {
					Log::Print(Log::LOG_VERBOSE,
						"Compiling %s...",
						scriptFilename);
				}
			}

			MemoryStream* memStream = MemoryStream::New(0x100);
			if (memStream) {
				bool didCompile = false;

				Compiler* compiler = new Compiler(Application::GlobalScriptManager);
				compiler->CurrentSettings = Compiler::Settings;

				compiler->Initialize();
				compiler->SetupLocals();

				try {
					didCompile = compiler->Compile(scriptFilename, source, memStream);
				}
				catch (const CompilerErrorException& error) {
					compiler->ShowWarnings();

					HandleCompileError(error.what());
				}

				if (didCompile) {
					Stream* outStream = mainVfs->OpenWriteStream(outFile);
					if (outStream) {
						outStream->WriteBytes(memStream->pointer_start, memStream->Position());
						mainVfs->CloseStream(outStream);
					}
					else {
						Log::Print(Log::LOG_ERROR, "Couldn't open \"%s\"!", outFile);
					}

					// Add this file to the list
					AddToList(compiler, filenameHash);

					// Update checksum
					SourceFileMap::Checksums->Put(filenameHash, newChecksum);
				}

				memStream->Close();

				delete compiler;
			}
			else {
				Log::Print(Log::LOG_ERROR, "Not enough memory for compiling \"%s\"!", outFile);
			}

			Compiler::FinishCompiling();
		}

		Memory::Free(source);
	}

	if (anyChanges) {
		Stream* stream =
			FileStream::New(SOURCEFILEMAP_NAME, FileStream::WRITE_ACCESS, true);
		if (stream) {
			size_t size = SourceFileMap::Checksums->Count() *
				(sizeof(Uint32) + sizeof(Uint32));
			Uint8* data = (Uint8*)Memory::Malloc(size);
			if (data) {
				SourceFileMap::Checksums->GetBytes(data);
				stream->WriteBytes(data, size);
				Memory::Free(data);

				stream->WriteUInt32(SourceFileMap::DirectoryChecksum);
			}

			stream->Close();
		}

		stream = mainVfs->OpenWriteStream(OBJECTS_HCM_NAME);
		if (stream) {
			stream->WriteUInt32(SourceFileMap::Magic);
			stream->WriteByte(0x00); // Version
			stream->WriteByte(0x01); // Version
			stream->WriteByte(0x02); // Version
			stream->WriteByte(0x03); // Version

			stream->WriteUInt32((Uint32)SourceFileMap::ClassMap->Count()); // Count
			SourceFileMap::ClassMap->WithAll(
				[stream](Uint32 hash, vector<Uint32>* classList) -> void {
					stream->WriteUInt32(hash); // ClassHash
					stream->WriteUInt32((Uint32)classList->size()); // Count
					for (size_t fn = 0; fn < classList->size(); fn++) {
						stream->WriteUInt32((*classList)[fn]);
					}
				});

			mainVfs->CloseStream(stream);
		}
	}

	list.clear();
	list.shrink_to_fit();

	return anyChanges;
#else
	return false;
#endif
}
#ifdef HSL_COMPILER
void SourceFileMap::HandleCompileError(const char* error) {
	Log::Print(Log::LOG_ERROR, error);

#ifndef HSL_STANDALONE
	const SDL_MessageBoxButtonData buttons[] = {
		{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Exit"},
	};

	const SDL_MessageBoxData messageBoxData = {
		SDL_MESSAGEBOX_ERROR,
		NULL,
		"Compile Error",
		error,
		SDL_arraysize(buttons),
		buttons,
		NULL,
	};

	int buttonClicked;
	SDL_ShowMessageBox(&messageBoxData, &buttonClicked);

	Application::Cleanup();
	exit(-1);
#else
	StandaloneExit(std::string(error));
#endif
}
void SourceFileMap::AddToList(Compiler* compiler, Uint32 filenameHash) {
	for (size_t h = 0; h < compiler->ClassHashList.size(); h++) {
		Uint32 classHash = compiler->ClassHashList[h];
		Uint32 classExtended = compiler->ClassExtendedList[h];
		if (SourceFileMap::ClassMap->Exists(classHash)) {
			vector<Uint32>* filenameHashList = SourceFileMap::ClassMap->Get(classHash);
			if (std::count(filenameHashList->begin(),
				    filenameHashList->end(),
				    filenameHash) == 0) {
				// NOTE: We need a better way of sorting
				if (classExtended == 0) {
					filenameHashList->insert(
						filenameHashList->begin(), filenameHash);
				}
				else if (classExtended == 1) {
					filenameHashList->push_back(filenameHash);
				}
			}
		}
		else {
			vector<Uint32>* filenameHashList = new vector<Uint32>();
			filenameHashList->push_back(filenameHash);
			SourceFileMap::ClassMap->Put(classHash, filenameHashList);
		}
	}
}
#endif

void SourceFileMap::Dispose() {
	if (SourceFileMap::Checksums) {
		delete SourceFileMap::Checksums;
	}
	if (SourceFileMap::ClassMap) {
		SourceFileMap::ClassMap->WithAll([](Uint32, vector<Uint32>* list) -> void {
			list->clear();
			list->shrink_to_fit();
			delete list;
		});
		delete SourceFileMap::ClassMap;
	}

	SourceFileMap::Initialized = false;
	SourceFileMap::Loaded = false;
	SourceFileMap::Checksums = NULL;
	SourceFileMap::ClassMap = NULL;
}
