// MCPlaces.cpp: see MCPlaces.h.
#include "Util/MCPlaces.h"
#include "MCUnreal.h"
#include "Net/MCAccount.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

const TCHAR* MCJava()
{
	static const FString Java = [] { FString J; if (FParse::Value(FCommandLine::Get(), TEXT("-mcjava="), J) && !J.IsEmpty()) return J;
#if MC_PUBLIC
		return FString(TEXT("java.exe"));
#else
		return FString(TEXT("C:/java/jdk-25/bin/java.exe"));
#endif
	}(); return *Java;
}

void MCPlaces_Start()
{
	FString Dir; if (FParse::Value(FCommandLine::Get(), TEXT("-mcdata="), Dir) && !Dir.IsEmpty()) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.data.dir"))) V->Set(*Dir, ECVF_SetByCode);
	if (!MCOwner_NameIsFree() && !IsRunningCommandlet())
	{
	// The launcher checks that the player owns Minecraft: Java Edition and passes the account on. Without that there is nothing to start.
	FString Account; if (!FParse::Value(FCommandLine::Get(), TEXT("-mcaccount="), Account)) { FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, TEXT("Please start MCUnreal with its launcher."), TEXT("MCUnreal")); FPlatformMisc::RequestExitWithStatus(true, 0); }
	}
}
