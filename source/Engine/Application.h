#ifndef ENGINE_APPLICATION_H
#define ENGINE_APPLICATION_H

#include <Engine/Audio/AudioManager.h>
#include <Engine/DeveloperMenu.h>
#include <Engine/Diagnostics/PerformanceTypes.h>
#include <Engine/Filesystem/Path.h>
#include <Engine/Includes/Operation.h>
#include <Engine/Includes/Standard.h>
#include <Engine/Includes/Version.h>
#include <Engine/InputManager.h>
#include <Engine/Math/Math.h>
#include <Engine/Platforms/Capability.h>
#include <Engine/ResourceTypes/Font.h>
#include <Engine/Scene.h>
#include <Engine/TextFormats/INI/INI.h>
#include <Engine/TextFormats/XML/XMLNode.h>
#include <Engine/TextFormats/XML/XMLParser.h>

#define DEFAULT_GAME_TITLE "Hatch Game Engine"
#define DEFAULT_GAME_SHORT_TITLE DEFAULT_GAME_TITLE
#define DEFAULT_GAME_VERSION "1.0"
#define DEFAULT_GAME_DESCRIPTION "Cluck cluck I'm a chicken"
#define DEFAULT_GAME_IDENTIFIER "hatch"

#define DEFAULT_SETTINGS_FILENAME "config://config.ini"

#define DEFAULT_SAVES_DIR "saves"

class ScriptManager;

class Application {
private:
	static char GameIdentifier[256];
	static char DeveloperIdentifier[256];
	static char SavesDir[256];
	static char ScreenshotsPath[256];
	static char PreferencesDir[256];

	static std::unordered_map<std::string, Capability> CapabilityMap;

	static void LogEngineVersion();
	static void LogSystemInfo();
	static void ResetTimestepVariables();
	static void MakeEngineVersion();
	static void InitPerformanceMetrics();
	static void AddPerformanceMetric(PerformanceMeasure* dest,
		const char* name,
		float r,
		float g,
		float b,
		bool* isVisible);
	static void
	AddPerformanceMetric(PerformanceMeasure* dest, const char* name, float r, float g, float b);
	static void RemoveCapability(std::string capability);
	static bool ValidateIdentifier(const char* string);
	static char* GenerateIdentifier(const char* string);
	static bool
	ValidateAndSetIdentifier(const char* name, const char* id, char* dest, size_t destSize);
	static void UnloadDefaultFont();
	static void GetPerformanceSnapshot();
	static void CreateWindow();
	static void EndGame();
	static void UnloadGame();
	static void Restart(bool keepScene);
	static void StopAudioAndRumble();
	static void LoadVideoSettings();
	static void LoadAudioSettings();
	static void LoadKeyBinds();
	static void LoadDevSettings();
	static bool ValidateAndSetIdentifier(const char* name, const char* id, char* dest);
	static void PollEvents();
	static void RunFrame(int runFrames);
	static void MainLoop();
	static void MainLoopCallback(void* p);
	static void TakeScreenshotCallback(OperationResult result);
	static void DrawPerformance();
	static void DrawPaletteViewer();
	static void DelayFrame();
	static void SetUseFixedTimestep(bool useFixedTimestep);
	static void StartGame(const char* startingScene);
	static void LoadGameConfig();
	static void DisposeGameConfig();
	static string ParseGameVersion(XMLNode* versionNode);
	static void InitGameInfo();
	static void LoadGameInfo();
	static void DisposeSettings();
	static int HandleAppEvents(void* data, SDL_Event* event);
	static bool IsResourcesBrowserAvailable();
	static void DrawDevString(const char* string, int x, int y, int align, bool isSelected);
	static float MeasureDevString(const char* string);
	static std::string FitDevString(std::string string, float maxWidth);
	static void OpenDevMenu();
	static void CloseDevMenu();
	static void SetBlendColor(int color);
	static void
	DrawRectangle(float x, float y, float width, float height, int color, int alpha);
	static void RunDevMenu();
	static void DevMenu_DrawMainMenu();
	static void DevMenu_DrawTitleBar();
	static void DevMenu_ScrollToSelection();
	static bool DevMenu_IsActionPressed(const char* action);
	static bool DevMenu_IsActionHeld(const char* action);
	static bool DevMenu_IsActionRepeated(const char* action);
	static bool DevMenu_IsConfirmPressed();
	static void DevMenu_UpdateTimer();
	static bool DevMenu_MoveSelection(int& selection, int count);
	static void DevMenu_MainMenu();
	static void DevMenu_CategorySelectMenu();
	static void DevMenu_OpenResourcesBrowser();
	static bool DevMenu_ResourcesBrowserTryGoToPaths(std::vector<std::string> paths);
	static bool DevMenu_ResourcesBrowserGoToPath(std::string path, std::string parentPath);
	static bool DevMenu_GetDirectories(const char* path);
	static void DevMenu_ResourcesBrowserMenu();
	static void DevMenu_CloseResourcesBrowser();
	static void DevMenu_SceneSelectMenu();
	static void DevMenu_SettingsMenu();
	static void DevMenu_VideoMenu();
	static void DevMenu_AudioMenu();
#ifdef ENABLE_MODS
	static void DevMenu_ModsMenu();
#endif

public:
	static vector<std::string> CmdLineArgs;
	static std::vector<std::string> DefaultFontList;
	static INI* Settings;
	static char SettingsFile[MAX_PATH_LENGTH];
	static XMLNode* GameConfig;
	static Font* DefaultFont;
	static int TargetFPS;
	static float CurrentFPS;
	static bool Running;
	static bool FirstFrame;
	static bool ShowFPS;
	static SDL_Window* Window;
	static char WindowTitle[256];
	static int WindowWidth;
	static int WindowHeight;
	static int WindowScale;
	static bool WindowResizable;
	static bool WindowFullscreen;
	static bool WindowBorderless;
	static int DefaultMonitor;
	static Platforms Platform;
	static char EngineVersion[256];
	static char GameTitle[256];
	static char GameTitleShort[256];
	static char GameVersion[256];
	static char GameDescription[256];
	static char GameDeveloper[256];
	static bool UseFixedTimestep;
	static bool ShouldUseFixedTimestep;
	static double DeltaTime;
	static float ActualDeltaTime;
	static double FixedUpdateCounter;
	static int UpdatesPerFrame;
	static int FrameSkip;
	static bool Stepper;
	static bool Step;
	static int MasterVolume;
	static int MusicVolume;
	static int SoundVolume;
	static ScriptManager* GlobalScriptManager;
	static bool DevMode;
	static bool DevConvertModels;
	static bool AllowCmdLineSceneLoad;
	static bool DisableDefaultActions;
	static bool EngineMenuEnabled;

	static bool DevMenuActivated;
	static DeveloperMenu DevMenu;

	static ApplicationMetrics Metrics;
	static std::vector<PerformanceMeasure*> AllMetrics;

	static void Init(int argc, char* args[]);
	static bool HasCmdLineArg(std::string match);
	static int GetCmdLineArgIndex(std::string match);
	static std::string GetCmdLineOption(std::string match);
	static std::string GetCmdLineOption(size_t index);
	static void ParseCommandLineArgs();
	static size_t ProcessCommandLineOption(std::string arg, size_t i);
#ifdef HSL_COMPILER
	static void InitScriptCompiler();
#endif
	static void InitScripting();
	static void SetTargetFrameRate(int targetFPS);
	static bool IsPC();
	static bool IsMobile();
	static void AddCapability(std::string capability, int value);
	static void AddCapability(std::string capability, float value);
	static void AddCapability(std::string capability, bool value);
	static void AddCapability(std::string capability, std::string value);
	static Capability GetCapability(std::string capability);
	static bool HasCapability(std::string capability);
	static const char* GetDeveloperIdentifier();
	static const char* GetGameIdentifier();
	static const char* GetSavesDir();
	static const char* GetScreenshotsPath();
	static const char* GetPreferencesDir();
	static std::string GetFilenameForScreenshot();
	static void TakeScreenshot(const char* path, Operation operation);
	static void TakeScreenshot();
	static void LoadDefaultFont();
	static double GetOverdelay();
	static void SetWindowTitle(const char* title);
	static void UpdateWindowTitle();
	static bool SetNextGame(const char* path,
		const char* startingScene,
		std::vector<std::string>* cmdLineArgs);
	static bool ChangeGame(const char* path);
	static void SetMasterVolume(int volume);
	static void SetMusicVolume(int volume);
	static void SetSoundVolume(int volume);
	static bool IsWindowResizable();
	static void SetWindowSize(int window_w, int window_h);
	static bool GetWindowFullscreen();
	static void SetWindowFullscreen(bool isFullscreen);
	static void SetWindowResizable(bool isResizable);
	static void SetWindowBorderless(bool isBorderless);
	static void SetWindowScale(int scale);
	static int GetKeyBind(int bind);
	static void SetKeyBind(int bind, int key);
	static void Run(int argc, char* args[]);
	static void Cleanup();
	static void TerminateScripting();
	static void LoadSceneInfo(int activeCategory, int currentSceneNum, bool keepScene);
	static void DevNavigateSceneList(bool previous);
	static void InitPlayerControls();
	static bool LoadSettings(const char* filename);
	static void ReadSettings();
	static void ReloadSettings();
	static void ReloadSettings(const char* filename);
	static void InitSettings();
	static void SaveSettings();
	static void SaveSettings(const char* filename);
	static void SetSettingsFilename(const char* filename);
};

#endif /* ENGINE_APPLICATION_H */
