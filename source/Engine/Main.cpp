#include <Engine/Application.h>
#include <Engine/Diagnostics/Log.h>

#if defined(WIN32) && !defined(WINDOWS_CONSOLE_APP) && !defined(_MSC_VER)
int WinMain(int argc, char* argv[]) {
#else
int main(int argc, char* argv[]) {
#endif
	int result = 0;

#if SWITCH
	Log::Init();
	socketInitializeDefault();
	nxlinkStdio();
#if defined(SWITCH_ROMFS)
	romfsInit();
#endif
#endif

	Application::Run(argc, argv);

#if SWITCH
#if defined(SWITCH_ROMFS)
	romfsExit();
#endif
	socketExit();
#endif

	return result;
}
