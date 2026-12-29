#include "Thread/MCCrashNotes.h"
#include "GenericPlatform/GenericPlatformCrashContext.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <cstdio>
#include <string>

namespace
{
	// Saved/running/<pid>.txt exists while the game runs. It goes away with the last static of the process, after the engine's own clean-up, so a
	// marker without a process means the game died or was killed, also when no crash report was written.
	struct FMarker { std::string Path; ~FMarker() { if (!Path.empty()) remove(Path.c_str()); } } GMarker;
	FString GSteps[8]; int32 GStep = 0;
}

void MCCrashNotes::Set(const TCHAR* Key, const FString& Value) { FGenericCrashContext::SetGameData(FString(TEXT("MC_")) + Key, Value); }

void MCCrashNotes::Doing(const TCHAR* What)
{
	if (!IsInGameThread() || GSteps[(GStep + 7) % 8] == What) return;
	GSteps[GStep] = What; GStep = (GStep + 1) % 8; FString All; for (int32 i = 0; i < 8; ++i) if (const FString& S = GSteps[(GStep + i) % 8]; !S.IsEmpty()) All += (All.IsEmpty() ? TEXT("") : TEXT(" > ")) + S; Set(TEXT("steps"), All);
}

void MCCrashNotes::Start()
{
	Set(TEXT("build"), TEXT(__DATE__ " " __TIME__));
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()) / TEXT("running"), File = Dir / FString::Printf(TEXT("%u.txt"), FPlatformProcess::GetCurrentProcessId());
	IFileManager::Get().MakeDirectory(*Dir, true);
	if (FFileHelper::SaveStringToFile(FDateTime::Now().ToString() + TEXT("\n") + FCommandLine::GetOriginal(), *File)) GMarker.Path = TCHAR_TO_UTF8(*File);
	FCoreDelegates::OnHandleSystemEnsure.AddLambda([] { UE_LOG(LogMCUnreal, Error, TEXT("ENSURE failed, see the lines above")); });
}
