#include <Engine/Scene/SceneInfo.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Utilities/StringUtils.h>

vector<SceneListCategory> SceneInfo::Categories;
int SceneInfo::NumTotalScenes;

void SceneInfo::Dispose() {
	for (size_t i = 0; i < Categories.size(); i++) {
		Categories[i].Dispose();
	}
	Categories.clear();

	NumTotalScenes = 0;
}

int SceneInfo::InitGlobalCategory() {
	size_t gid;

	NewCategory(std::string(SCENEINFO_GLOBAL_CATEGORY_NAME));

	gid = Categories.size() - 1;

	return (int)gid;
}

SceneListCategory* SceneInfo::NewCategory(std::string name) {
	SceneListCategory newCategory;
	Categories.push_back(std::move(newCategory));

	SceneListCategory* category = &Categories[Categories.size() - 1];
	category->Name = StringUtils::Create(name);

	category->Properties = new HashMap<char*>(NULL, 8);
	category->Properties->Put("name", category->Name);

	return category;
}

bool SceneInfo::IsCategoryValid(int categoryID) {
	return categoryID >= 0 && categoryID < (int)Categories.size();
}

bool SceneInfo::CategoryHasEntries(int categoryID) {
	if (!IsCategoryValid(categoryID)) {
		return false;
	}

	return Categories[categoryID].Entries.size() > 0;
}

bool SceneInfo::IsEntryValid(int categoryID, int entryID) {
	if (!CategoryHasEntries(categoryID)) {
		return false;
	}

	return entryID >= 0 && (size_t)entryID < Categories[categoryID].Entries.size();
}

int SceneInfo::GetCategoryID(const char* categoryName) {
	if (categoryName != nullptr) {
		for (size_t i = 0; i < Categories.size(); i++) {
			if (!strcmp(Categories[i].Name, categoryName)) {
				return i;
			}
		}
	}

	return -1;
}

int SceneInfo::GetEntryID(const char* categoryName, const char* entryName) {
	int categoryID = GetCategoryID(categoryName);
	if (categoryID < 0) {
		return -1;
	}

	return GetEntryID(categoryID, entryName);
}

int SceneInfo::GetEntryID(int categoryID, const char* entryName) {
	if (!entryName || !IsCategoryValid(categoryID)) {
		return -1;
	}

	SceneListCategory& category = Categories[categoryID];
	for (size_t i = 0; i < category.Entries.size(); i++) {
		if (!strcmp(category.Entries[i].Name, entryName)) {
			return (int)i;
		}
	}

	return -1;
}

std::string SceneInfo::GetParentPath(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return "";
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];

	std::string filePath;

	if (entry.Filetype != nullptr && strcmp(entry.Filetype, "bin") == 0) {
		filePath += "Stages/";
	}
	else {
		filePath += "Scenes/";
	}

	if (entry.Folder != nullptr) {
		filePath += std::string(entry.Folder) + "/";
	}

	return filePath;
}

std::string SceneInfo::GetFilename(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return "";
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];

	if (entry.Path != nullptr) {
		return std::string(entry.Path);
	}

	std::string parentPath = GetParentPath(categoryID, entryID);

	std::string id = entry.ID != nullptr ? std::string(entry.ID) : std::string(entry.Name);

	std::string filePath = "";

	// RSDK compatibility.
	if (entry.Filetype != nullptr && strcmp(entry.Filetype, "bin") == 0) {
		filePath = "Scene";
	}

	filePath += id;

	if (entry.Filetype != nullptr) {
		filePath += "." + std::string(entry.Filetype);
	}

	parentPath += std::string(filePath);

	return parentPath;
}

std::string SceneInfo::GetName(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return "";
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];

	if (entry.Name == nullptr) {
		return "";
	}

	return std::string(entry.Name);
}

std::string SceneInfo::GetFolder(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return "";
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];

	if (entry.Folder == nullptr) {
		return "";
	}

	return std::string(entry.Folder);
}

std::string SceneInfo::GetID(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return "";
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];

	if (entry.ID == nullptr) {
		return "";
	}

	return std::string(entry.ID);
}

std::string SceneInfo::GetResourceFolder(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return "";
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];
	if (entry.ResourceFolder == nullptr) {
		return "";
	}

	return entry.ResourceFolder;
}

int SceneInfo::GetFilter(int categoryID, int entryID) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return 0xFF;
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];

	return entry.Filter;
}

std::string SceneInfo::GetTileConfigFilename(int categoryID, int entryID) {
	return GetParentPath(categoryID, entryID) + "TileConfig.bin";
}

char* SceneInfo::GetEntryProperty(int categoryID, int entryID, char* property) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return nullptr;
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];
	if (entry.Properties->Exists(property)) {
		return entry.Properties->Get(property);
	}

	return nullptr;
}
char* SceneInfo::GetCategoryProperty(int categoryID, char* property) {
	if (IsCategoryValid(categoryID)) {
		SceneListCategory& category = Categories[categoryID];
		if (category.Properties->Exists(property)) {
			return category.Properties->Get(property);
		}
	}
	return nullptr;
}

bool SceneInfo::HasEntryProperty(int categoryID, int entryID, char* property) {
	if (!SceneInfo::IsEntryValid(categoryID, entryID)) {
		return false;
	}

	SceneListEntry& entry = Categories[categoryID].Entries[entryID];
	return entry.Properties->Exists(property);
}
bool SceneInfo::HasCategoryProperty(int categoryID, char* property) {
	if (IsCategoryValid(categoryID)) {
		return Categories[categoryID].Properties->Exists(property);
	}
	return false;
}

void SceneInfo::FillAttributesHashMap(XMLAttributes* attr, HashMap<char*>* map) {
	for (size_t i = 0; i < attr->KeyVector.size(); i++) {
		char* key = attr->KeyVector[i];
		char* value = XMLParser::TokenToString(attr->ValueMap.Get(key));
		if (!map->Exists(key)) {
			map->Put(key, value);
		}
		else {
			Memory::Free(value);
		}
	}
}

SceneListEntry SceneInfo::ParseEntry(XMLNode* node, size_t id) {
	SceneListEntry entry;

	// Name
	if (node->attributes.Exists("name")) {
		entry.Name = XMLParser::TokenToString(node->attributes.Get("name"));
	}
	else {
		entry.Name = StringUtils::Duplicate("Unknown");
	}

	// Folder
	if (node->attributes.Exists("folder")) {
		entry.Folder = XMLParser::TokenToString(node->attributes.Get("folder"));
	}

	// Path
	if (node->attributes.Exists("path")) {
		entry.Path = XMLParser::TokenToString(node->attributes.Get("path"));
	}

	// Resource folder
	if (node->attributes.Exists("resourceFolder")) {
		entry.ResourceFolder =
			XMLParser::TokenToString(node->attributes.Get("resourceFolder"));
	}
	else if (entry.Folder) {
		entry.ResourceFolder = StringUtils::Duplicate(entry.Folder);
	}

	// Filter
	if (node->attributes.Exists("filter")) {
		entry.Filter = XMLParser::TokenToNumber(node->attributes.Get("filter"));
		if (entry.Filter == 0x00) {
			entry.Filter = 0xFF;
		}
	}

	// Filetype
	if (node->attributes.Exists("fileExtension")) {
		entry.Filetype = XMLParser::TokenToString(node->attributes.Get("fileExtension"));
	}
	else if (node->attributes.Exists("type")) {
		entry.Filetype = XMLParser::TokenToString(node->attributes.Get("type"));
	}

	// ID
	if (node->attributes.Exists("id")) {
		entry.ID = XMLParser::TokenToString(node->attributes.Get("id"));
	}
	else if (strcmp(entry.Filetype, "bin") == 0) {
		// RSDK compatibility.
		char buf[16];
		snprintf(buf, sizeof(buf), "%d", ((int)id) + 1);
		entry.ID = StringUtils::Duplicate(buf);
	}
	else {
		entry.ID = StringUtils::Duplicate(entry.Name);
	}

	// Fill properties
	entry.Properties = new HashMap<char*>(NULL, 8);
	entry.Properties->Put("name", entry.Name);
	entry.Properties->Put("folder", entry.Folder);
	entry.Properties->Put("id", entry.ID);
	entry.Properties->Put("resourceFolder", entry.ResourceFolder);
	entry.Properties->Put("fileExtension", entry.Filetype);

	FillAttributesHashMap(&node->attributes, entry.Properties);

	return entry;
}

bool SceneInfo::Load(XMLNode* node) {
	size_t numGlobalScenes = 0;

	for (size_t i = 0; i < node->children.size(); i++) {
		XMLNode* listElement = node->children[i];

		if (XMLParser::MatchToken(listElement->name, "category")) {
			SceneListCategory* category = nullptr;

			std::string categoryName = "";
			if (listElement->attributes.Exists("name")) {
				categoryName = XMLParser::TokenToStdString(
					listElement->attributes.Get("name"));
			}

			int categoryID = SceneInfo::GetCategoryID(categoryName.c_str());
			if (categoryID == -1) {
				if (categoryName == "") {
					char buf[32];
					snprintf(buf, sizeof(buf), "Category #%d", ((int)i) + 1);
					categoryName = std::string(buf);
				}

				category = SceneInfo::NewCategory(categoryName);
			}
			else {
				category = &Categories[categoryID];
			}

			// Fill properties
			FillAttributesHashMap(&listElement->attributes, category->Properties);

			for (size_t s = 0; s < listElement->children.size(); ++s) {
				XMLNode* listElementNode = listElement->children[s];
				if (XMLParser::MatchToken(listElementNode->name, "scene") ||
					XMLParser::MatchToken(listElementNode->name, "stage")) { // backwards compat
					SceneListEntry entry = ParseEntry(listElementNode, s);

					category->Entries.push_back(entry);

					NumTotalScenes++;
				}
			}
		}
		else if (XMLParser::MatchToken(listElement->name, "scene")) {
			SceneListEntry entry = ParseEntry(listElement, numGlobalScenes);

			int globalID = GetCategoryID(SCENEINFO_GLOBAL_CATEGORY_NAME);
			if (globalID == -1) {
				globalID = InitGlobalCategory();
			}

			Categories[globalID].Entries.push_back(entry);

			NumTotalScenes++;

			numGlobalScenes++;
		}
	}

	return Categories.size() > 0;
}

#ifdef ENABLE_MODS
int SceneInfo::MoveCategory(int categoryID, int index) {
	SceneListCategory category = std::move(Categories[categoryID]);
	Categories.erase(Categories.begin() + categoryID);
	if (index > categoryID) {
		index--;
	}
	Categories.insert(Categories.begin() + index, std::move(category));
	return index;
}

int SceneInfo::MoveEntry(int categoryID, int entryID, int index) {
	vector<SceneListEntry>& entries = Categories[categoryID].Entries;
	SceneListEntry entry = entries[entryID];
	entries.erase(entries.begin() + entryID);
	if (index > entryID) {
		index--;
	}
	entries.insert(entries.begin() + index, entry);
	return index;
}

/* Applies a mod's SceneConfig over the scene list loaded so far. Its categories are matched to the list's by name:
- mode="replace", the default for a category that's already in the list; swaps out its scenes and properties
- mode="edit" or "append" keeps the category and changes its scenes, and adds any properties it doesn't have yet
- mode="delete" deletes the category
A category that isn't in the list yet goes after the category above it in the mod's file, or at the end if there isn't one.
before="Name" or after="Name" puts a category, new or not, next to that one instead.

In an edited category, scenes are matched to the category's by name, the same way:
- a scene that's already in the category replaces it, where it is
- mode="delete" deletes the scene
- a new scene goes after the scene above it in the mod's file, or at the end if there isn't one
- before="Name" or after="Name" puts a scene, new or not, next to that one instead

<sceneConfig replace="true"> clears the whole list first, for mods that replace all of the game's scenes. */
void SceneInfo::LoadMod(XMLNode* node, const char* modName) {
	if (node->attributes.Exists("replace") && XMLParser::MatchToken(node->attributes.Get("replace"), "true")) {
		SceneInfo::Dispose();
	}

	std::string previousName = "";
	for (size_t i = 0; i < node->children.size(); i++) {
		XMLNode* listElement = node->children[i];

		if (XMLParser::MatchToken(listElement->name, "scene")) {
			int globalID = GetCategoryID(SCENEINFO_GLOBAL_CATEGORY_NAME);
			if (globalID == -1) {
				globalID = InitGlobalCategory();
			}

			SceneListEntry entry = ParseEntry(listElement, Categories[globalID].Entries.size());
			Categories[globalID].Entries.push_back(entry);
			NumTotalScenes++;
			continue;
		}

		if (!XMLParser::MatchToken(listElement->name, "category")) {
			continue;
		}

		if (!listElement->attributes.Exists("name")) {
			Log::Print(Log::LOG_WARN, "Skipping a category without a name in mod \"%s\"'s scene list.", modName);
			continue;
		}

		std::string categoryName = XMLParser::TokenToStdString(listElement->attributes.Get("name"));
		std::string mode = "";
		if (listElement->attributes.Exists("mode")) {
			mode = XMLParser::TokenToStdString(listElement->attributes.Get("mode"));
		}

		int categoryID = GetCategoryID(categoryName.c_str());
		bool editing = false;

		if (mode == "delete") {
			if (categoryID != -1) {
				NumTotalScenes -= (int)Categories[categoryID].Entries.size();
				Categories[categoryID].Dispose();
				Categories.erase(Categories.begin() + categoryID);
			}
			continue;
		}

		if (categoryID == -1) {
			NewCategory(categoryName);
			categoryID = (int)Categories.size() - 1;

			int previousID = -1;
			if (previousName != "") {
				previousID = GetCategoryID(previousName.c_str());
			}
			if (previousID != -1) {
				categoryID = MoveCategory(categoryID, previousID + 1);
			}
		}
		else if (mode == "edit" || mode == "append") {
			editing = true;
		}
		else {
			if (mode != "" && mode != "replace") {
				Log::Print(Log::LOG_WARN, "Unknown mode \"%s\" for category \"%s\" in mod \"%s\"'s scene list; replacing it.", mode.c_str(), categoryName.c_str(), modName);
			}

			NumTotalScenes -= (int)Categories[categoryID].Entries.size();
			Categories[categoryID].Dispose();
			Categories[categoryID].Name = StringUtils::Create(categoryName);
			Categories[categoryID].Properties = new HashMap<char*>(NULL, 8);
			Categories[categoryID].Properties->Put("name", Categories[categoryID].Name);
		}

		bool hasBefore = listElement->attributes.Exists("before");
		bool hasAfter = listElement->attributes.Exists("after");
		if (hasBefore || hasAfter) {
			std::string targetName = XMLParser::TokenToStdString(listElement->attributes.Get(hasBefore ? "before" : "after"));
			int targetID = GetCategoryID(targetName.c_str());
			if (targetID == -1) {
				Log::Print(Log::LOG_WARN, "Category \"%s\" in mod \"%s\"'s scene list is placed next to \"%s\", which doesn't exist.", categoryName.c_str(), modName, targetName.c_str());
			}
			else if (targetID != categoryID) {
				categoryID = MoveCategory(categoryID, hasBefore ? targetID : targetID + 1);
			}
		}

		SceneListCategory* category = &Categories[categoryID];
		FillAttributesHashMap(&listElement->attributes, category->Properties);

		std::string previousScene = "";
		for (size_t s = 0; s < listElement->children.size(); s++) {
			XMLNode* sceneNode = listElement->children[s];
			if (!XMLParser::MatchToken(sceneNode->name, "scene") && !XMLParser::MatchToken(sceneNode->name, "stage")) {
				continue;
			}

			if (!editing) {
				SceneListEntry entry = ParseEntry(sceneNode, category->Entries.size());
				category->Entries.push_back(entry);
				NumTotalScenes++;
				continue;
			}

			if (!sceneNode->attributes.Exists("name")) {
				Log::Print(Log::LOG_WARN, "Skipping a scene without a name in category \"%s\" of mod \"%s\"'s scene list.", categoryName.c_str(), modName);
				continue;
			}

			std::string sceneName = XMLParser::TokenToStdString(sceneNode->attributes.Get("name"));
			std::string sceneMode = "";
			if (sceneNode->attributes.Exists("mode")) {
				sceneMode = XMLParser::TokenToStdString(sceneNode->attributes.Get("mode"));
			}

			int entryID = GetEntryID(categoryID, sceneName.c_str());

			if (sceneMode == "delete") {
				if (entryID != -1) {
					category->Entries[entryID].Dispose();
					category->Entries.erase(category->Entries.begin() + entryID);
					NumTotalScenes--;
				}
				continue;
			}

			if (entryID != -1) {
				SceneListEntry entry = ParseEntry(sceneNode, entryID);
				category->Entries[entryID].Dispose();
				category->Entries[entryID] = entry;
			}
			else {
				entryID = (int)category->Entries.size();

				int previousID = -1;
				if (previousScene != "") {
					previousID = GetEntryID(categoryID, previousScene.c_str());
				}
				if (previousID != -1) {
					entryID = previousID + 1;
				}

				SceneListEntry entry = ParseEntry(sceneNode, entryID);
				category->Entries.insert(category->Entries.begin() + entryID, entry);
				NumTotalScenes++;
			}

			bool sceneHasBefore = sceneNode->attributes.Exists("before");
			bool sceneHasAfter = sceneNode->attributes.Exists("after");
			if (sceneHasBefore || sceneHasAfter) {
				std::string targetName = XMLParser::TokenToStdString(sceneNode->attributes.Get(sceneHasBefore ? "before" : "after"));
				int targetID = GetEntryID(categoryID, targetName.c_str());
				if (targetID == -1) {
					Log::Print(Log::LOG_WARN, "Scene \"%s\" in category \"%s\" of mod \"%s\"'s scene list is placed next to \"%s\", which isn't in it.", sceneName.c_str(), categoryName.c_str(), modName, targetName.c_str());
				}
				else if (targetID != entryID) {
					MoveEntry(categoryID, entryID, sceneHasBefore ? targetID : targetID + 1);
				}
			}

			previousScene = sceneName;
		}

		previousName = categoryName;
	}
}
#endif
