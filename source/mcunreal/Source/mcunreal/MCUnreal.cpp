#include "MCUnreal.h"
#include "Modules/ModuleManager.h"
#include "Private/Thread/MCCrashNotes.h"
#include "Private/Util/MCPlaces.h"
#if !WITH_EDITOR
#include "Misc/CoreDelegates.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#include <cstdlib>
#endif

DEFINE_LOG_CATEGORY(LogMCUnreal);
DEFINE_LOG_CATEGORY(LogMCNoise);

class FMCUnrealModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE_LOG(LogMCUnreal, Log, TEXT("MCUnreal module loaded — Minecraft Java 26.4.1 client (protocol 779, data 5141)"));
		MCPlaces_Start(); MCCrashNotes::Start();
#if !WITH_EDITOR
		// When the engine has shut down in order and closed its log, main returns and C++ takes apart
		// a resource pack or a world. Whatever is registered last runs first, so this ends the process before that; Windows takes back what is left. A crash does not come here.
		FCoreDelegates::OnEnginePreExit.AddLambda([] { std::atexit([] { TerminateProcess(GetCurrentProcess(), 0); }); });
#endif
	}

	virtual void ShutdownModule() override
	{
	}
};

#if !WITH_EDITOR
// Monolithic game builds: primary game module macro provides GInternalProjectName,
// GForeignEngineDir, FMemory_Malloc bootstrap, etc. (see ModuleManager.h)
IMPLEMENT_PRIMARY_GAME_MODULE(FMCUnrealModule, MCUnreal, mcunreal)
#else
IMPLEMENT_MODULE(FMCUnrealModule, MCUnreal)
#endif