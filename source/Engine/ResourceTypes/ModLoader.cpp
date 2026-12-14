#ifdef ENABLE_MODS
#include <Engine/ResourceTypes/ModLoader.h>

#include <Engine/Diagnostics/Log.h>
#include <Engine/Filesystem/Directory.h>
#include <Engine/Filesystem/File.h>
#include <Engine/Filesystem/Path.h>
#include <Engine/Filesystem/VFS/VirtualFileSystem.h>
#include <Engine/IO/Stream.h>
#include <Engine/ResourceTypes/ResourceManager.h>
#include <Engine/TextFormats/INI/INI.h>
#include <Engine/Utilities/StringUtils.h>

std::vector<ModInfo> ModLoader::Mods;
std::string ModLoader::ModsPath = MODLOADER_DIR_NAME;
std::string ModLoader::CustomUserFileDir = "";

static INI* LoadModINI(const char* filename) {
	Stream* stream = File::Open(filename, File::READ_ACCESS);
	if (!stream) {
		return nullptr;
	}

	INI* ini = INI::New(filename);
	ini->Read(stream);
	stream->Close();

	return ini;
}
static std::string GetModINIString(INI* ini, const char* key, const char* defaultValue) {
	const char* value = ini->GetProperty(nullptr, key);
	return value ? value : defaultValue;
}
void ModLoader::Init() {
	std::string resolved = "";
	if (Path::FromURL(PATHLOCATION_GAME_URL MODLOADER_DIR_NAME, resolved)) {
		ModsPath = Path::Normalize(resolved);
	}
	else {
		ModsPath = MODLOADER_DIR_NAME;
	}

	if (!ModsPath.empty() && ModsPath.back() == '/') {
		ModsPath.pop_back();
	}

	LoadMods(false);

	int activeCount = GetModCount(true);
	if (Mods.size() > 0) {
		Log::Print(Log::LOG_INFO, "[MOD] %d of %d mod(s) active.", activeCount, (int)Mods.size());
	}
	VirtualFileSystem* vfs = ResourceManager::GetVFS();
	for (size_t i = 0; i < Mods.size(); i++) {
		if (Mods[i].Active) {
			// The mod's folder is its first mount if it has one, and the rest are its packs
			int fileCount = 0;
			int packCount = (int)Mods[i].Mounts.size();
			VFSProvider* folder = vfs ? vfs->Get((MODLOADER_MOUNT_PREFIX + Mods[i].FolderName).c_str()) : nullptr;
			if (folder) {
				fileCount = (int)folder->EnumerateFiles(nullptr, VFSEnumerationOptions()).Entries.size();
				packCount--;
			}

			Log::Print(Log::LOG_INFO, "[MOD] #%d: %s (%s) v%s by %s, %d file(s), %d data pack(s)", (int)i + 1, Mods[i].Name.c_str(), Mods[i].FolderName.c_str(), Mods[i].Version.c_str(), Mods[i].Author.c_str(), fileCount, packCount);
		}
	}
}

void ModLoader::LoadMods(bool newOnly) {
	if (!newOnly) {
		UnloadMods();
	}

	if (Directory::Exists(ModsPath.c_str())) {
		std::string modConfig = ModsPath + "/" + MODLOADER_CONFIG_NAME;
		INI* ini = LoadModINI(modConfig.c_str());
		INISection* section = ini ? ini->FindSection("Mods") : nullptr;
		if (section) {
			for (size_t m = 0; m < section->Properties.size(); m++) {
				std::string folder = section->Properties[m]->Name;

				if (newOnly) {
					bool alreadyLoaded = false;
					for (size_t i = 0; i < Mods.size(); i++) {
						if (Mods[i].FolderName == folder) {
							alreadyLoaded = true;
							break;
						}
					}
					if (alreadyLoaded) {
						continue;
					}
				}

				ModInfo info;
				bool active = false;
				ini->GetBool("Mods", folder.c_str(), &active);
				if (!LoadMod(&info, ModsPath, folder, active)) {
					Log::Print(Log::LOG_WARN, "[MOD] Mod %s doesn't exist!", folder.c_str());
					continue;
				}
				Log::Print(Log::LOG_INFO, "[MOD] Loaded mod %s! Active: %s", info.ID.c_str(), active ? "Y" : "N");
				Mods.push_back(info);
			}
		}
		if (ini) {
			ini->Dispose();
		}

		std::vector<std::filesystem::path> folderList;
		Directory::GetDirectories(&folderList, ModsPath.c_str(), "*", false);
		Directory::SortEntries(&folderList);

		for (size_t f = 0; f < folderList.size(); f++) {
			std::string folder = Path::ToString(folderList[f].filename());

			bool listed = false;
			for (size_t i = 0; i < Mods.size(); i++) {
				if (Mods[i].FolderName == folder) {
					listed = true;
					break;
				}
			}
			if (listed) {
				continue;
			}

			std::string modIni = ModsPath + "/" + folder + "/" + MODLOADER_INFO_NAME;
			if (File::Exists(modIni.c_str())) {
				ModInfo info;
				LoadMod(&info, ModsPath, folder, false);
				Mods.push_back(info);
			}
		}
	}

	MountMods();
	LoadModSettings();
}

bool ModLoader::LoadMod(ModInfo* info, std::string modsPath, std::string folder, bool active) {
	if (!info) {
		return false;
	}

	Log::Print(Log::LOG_VERBOSE, "[MOD] Trying to load mod %s...", folder.c_str());

	info->Name = "";
	info->Description = "";
	info->Author = "";
	info->Version = "";
	info->ID = "";
	info->Active = false;
	info->RedirectSave = false;

	std::string modDir = modsPath + "/" + folder;
	std::string modIniPath = modDir + "/" + MODLOADER_INFO_NAME;

	if (!File::Exists(modIniPath.c_str())) {
		return false;
	}

	INI* modIni = LoadModINI(modIniPath.c_str());
	if (!modIni) {
		return false;
	}

	info->Path = modDir;
	info->FolderName = folder;
	info->ID = GetModINIString(modIni, "ModID", folder.c_str());
	info->Active = active;

	info->Name = GetModINIString(modIni, "Name", "Unnamed Mod");
	info->Description = GetModINIString(modIni, "Description", "");
	info->Author = GetModINIString(modIni, "Author", "Unknown Author");
	info->Version = GetModINIString(modIni, "Version", "1.0.0");
	modIni->GetBool(nullptr, "RedirectSave", &info->RedirectSave);

	modIni->Dispose();

	return true;
}

void ModLoader::MountMod(ModInfo* info) {
	VirtualFileSystem* vfs = ResourceManager::GetVFS();
	if (!vfs || !Directory::Exists(info->Path.c_str())) {
		return;
	}

	std::vector<std::filesystem::path> packList;
	Directory::GetFiles(&packList, info->Path.c_str(), MODLOADER_PACK_PATTERN, false);
	Directory::SortEntries(&packList);

	std::vector<VFSMountStatus> packStatus(packList.size());
	for (int i = (int)packList.size() - 1; i >= 0; i--) {
		std::string packPath = Path::ToString(packList[i]);
		std::string name = MODLOADER_MOUNT_PREFIX + info->FolderName + ":" + StringUtils::GetFilename(packPath.c_str());
		packStatus[i] = vfs->Mount(name.c_str(), packPath.c_str(), nullptr, VFSType::HATCH, VFS_READABLE);
		if (packStatus[i] == VFSMountStatus::MOUNTED) {
			info->Mounts.insert(info->Mounts.begin(), name);
		}
	}

	for (size_t i = 0; i < packList.size(); i++) {
		std::string packPath = Path::ToString(packList[i]);
		if (packStatus[i] == VFSMountStatus::MOUNTED) {
			Log::Print(Log::LOG_VERBOSE, "[MOD] Opened data pack %s", StringUtils::GetFilename(packPath.c_str()));
		}
		else if (packStatus[i] == VFSMountStatus::NOT_FOUND) {
			Log::Print(Log::LOG_ERROR, "[MOD] Couldn't open \"%s\"!", packPath.c_str());
		}
		else {
			Log::Print(Log::LOG_ERROR, "[MOD] \"%s\" isn't a valid data pack!", packPath.c_str());
		}
	}

	std::string dataPath = info->Path + "/" + MODLOADER_RESOURCES_DIR_NAME;
	if (Directory::Exists(dataPath.c_str())) {
		std::string name = MODLOADER_MOUNT_PREFIX + info->FolderName;
		if (vfs->Mount(name.c_str(), dataPath.c_str(), nullptr, VFSType::FILESYSTEM, VFS_READABLE) == VFSMountStatus::MOUNTED) {
			info->Mounts.insert(info->Mounts.begin(), name);
		}
	}
}
void ModLoader::MountMods() {
	UnmountMods();

	for (int m = (int)Mods.size() - 1; m >= 0; m--) {
		if (Mods[m].Active) {
			MountMod(&Mods[m]);
		}
	}
}
void ModLoader::UnmountMods() {
	for (size_t m = 0; m < Mods.size(); m++) {
		for (size_t i = 0; i < Mods[m].Mounts.size(); i++) {
			if (!ResourceManager::Unmount(Mods[m].Mounts[i].c_str())) {
				Log::Print(Log::LOG_WARN, "[MOD] Couldn't unmount \"%s\"!", Mods[m].Mounts[i].c_str());
			}
		}
		Mods[m].Mounts.clear();
	}
}
void ModLoader::RescanMods() {
	MountMods();
}
void ModLoader::LoadModSettings() {
	CustomUserFileDir = "";

	for (int i = (int)Mods.size() - 1; i >= 0; i--) {
		ModInfo* mod = &Mods[i];
		if (!mod->Active) {
			continue;
		}

		if (mod->RedirectSave) {
			CustomUserFileDir = ModsPath + "/" + mod->FolderName + "/";
		}
	}
}

void ModLoader::SaveMods() {
	Log::Print(Log::LOG_INFO, "[MOD] Saving mods...");

	if (!Directory::Exists(ModsPath.c_str())) {
		return;
	}

	std::string modConfig = ModsPath + "/" + MODLOADER_CONFIG_NAME;
	Stream* stream = File::Open(modConfig.c_str(), File::WRITE_ACCESS);
	if (!stream) {
		Log::Print(Log::LOG_ERROR, "[MOD] Couldn't open \"%s\" for writing!", modConfig.c_str());
		return;
	}

	INI* ini = INI::New(modConfig.c_str());
	ini->AddSection("Mods");
	for (size_t m = 0; m < Mods.size(); m++) {
		ini->SetBool("Mods", Mods[m].FolderName.c_str(), Mods[m].Active);
	}

	ini->Write(stream);
	stream->Close();
	ini->Dispose();
}

void ModLoader::UnloadMods() {
	UnmountMods();
	Mods.clear();
	CustomUserFileDir = "";
}

// Loads a file from one mod's mounts
bool ModLoader::LoadModFile(ModInfo* mod, const char* filename, Uint8** out, size_t* size) {
	VirtualFileSystem* vfs = ResourceManager::GetVFS();
	if (!vfs || !mod || !filename) {
		return false;
	}

	for (size_t i = 0; i < mod->Mounts.size(); i++) {
		VFSProvider* provider = vfs->Get(mod->Mounts[i].c_str());
		if (provider && provider->ReadFile(filename, out, size)) {
			return true;
		}
	}

	return false;
}

// Loads a file from the main game's own resources when we need to skip the mods' mounts
bool ModLoader::LoadGameFile(const char* filename, Uint8** out, size_t* size) {
	VirtualFileSystem* vfs = ResourceManager::GetVFS();
	if (!vfs || !filename) {
		return false;
	}

	for (int i = 0; i < vfs->NumMounted(); i++) {
		VFSProvider* provider = vfs->Get((size_t)i);

		bool isModMount = false;
		for (size_t m = 0; m < Mods.size() && !isModMount; m++) {
			for (size_t n = 0; n < Mods[m].Mounts.size(); n++) {
				if (vfs->Get(Mods[m].Mounts[n].c_str()) == provider) {
					isModMount = true;
					break;
				}
			}
		}

		if (!isModMount && provider->ReadFile(filename, out, size)) {
			return true;
		}
	}

	return false;
}

int ModLoader::GetModCount(bool active) {
	int count = 0;
	for (size_t m = 0; m < Mods.size(); m++) {
		if (!active || Mods[m].Active) {
			count++;
		}
	}
	return count;
}

void ModLoader::Dispose() {
	UnloadMods();
}
#endif
