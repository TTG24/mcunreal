#include "Gui/MCOwnCrash.h"
#include "Gui/MCDisconnectScreen.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MCUnreal.h"

bool MCMenu_OwnServerEnd(int32& OutCode, FString& OutLog); // Gui/MCMainMenu.cpp

static FString MCOwnC_Log(const FString& Path) // the end of what the server wrote; it may still be writing
{
	const TUniquePtr<IFileHandle> F(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Path, true)); if (!F) return FString();
	const int64 Size = F->Size(), From = FMath::Max<int64>(0, Size - 256 * 1024); TArray<uint8> B; B.SetNumUninitialized((int32)(Size - From)); if (!F->Seek(From) || !F->Read(B.GetData(), B.Num())) return FString();
	const FUTF8ToTCHAR T(reinterpret_cast<const ANSICHAR*>(B.GetData()), B.Num()); return FString::ConstructFromPtrSize(T.Get(), T.Length());
}

void MCOwnCrash_Watch(FMCDisconnectScreen& Page, bool bJustLost)
{
	static bool bWatch = false, bTold = false; static double Since = 0, Next = 0; const double Now = FPlatformTime::Seconds(); if (bJustLost) { bWatch = true; bTold = false; Since = Now; Next = 0; } if (!bWatch || Now < Next) return; Next = Now + 0.25;
	int32 Code = 0; FString Path; const bool bEnded = MCMenu_OwnServerEnd(Code, Path); const FString Log = Path.IsEmpty() ? FString() : MCOwnC_Log(Path);
	const bool bThrown = Log.Contains(TEXT("Encountered an unexpected exception"), ESearchCase::CaseSensitive), bMemory = Log.Contains(TEXT("java.lang.OutOfMemoryError"), ESearchCase::CaseSensitive);
	if (!bThrown && !(bEnded && Code != 0)) { if (bEnded || Now - Since > 60.0) bWatch = false; return; } // it ended as asked, or it is alive and only the connection is gone: Java's page as it is
	if (!bTold)
	{
		bTold = true; FString Report, What; const FString Said = TEXT("This crash report has been saved to: "); // MinecraftServer.java:776
		if (const int32 At = Log.Find(Said, ESearchCase::CaseSensitive, ESearchDir::FromEnd); At != INDEX_NONE) { Report = Log.Mid(At + Said.Len()); int32 End = 0; if (Report.FindChar(TEXT('\n'), End)) Report.LeftInline(End); Report.TrimStartAndEndInline(); }
		FString Text; TArray<FString> Lines; if (!Report.IsEmpty() && FFileHelper::LoadFileToString(Text, *Report)) Text.ParseIntoArrayLines(Lines, false);
		for (int32 i = 0; i < Lines.Num(); ++i) if (Lines[i].StartsWith(TEXT("Description: "))) { What = Lines[i].Mid(13); for (++i; i < Lines.Num(); ++i) if (!Lines[i].TrimStartAndEnd().IsEmpty()) { What += TEXT("\n") + Lines[i].TrimStartAndEnd().Left(300); break; } break; }
		if (Report.IsEmpty()) // it was ended from outside or fell without a word: the report is ours (Minecraft.saveReport, :998-1024)
		{
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::GetPath(Path) / TEXT("crash-reports")); Report = Dir / FString::Printf(TEXT("crash-%s-client.txt"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H.%M.%S"))); IFileManager::Get().MakeDirectory(*Dir, true);
			What = FString::Printf(TEXT("The program of the server ended with code %d"), Code);
			const FString Out = FString::Printf(TEXT("---- Minecraft Crash Report ----\n\nTime: %s\nDescription: %s\n\nThe last lines of the server (bundled_server.log):\n%s\n"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")), *What, *Log.Right(32 * 1024)); if (!FFileHelper::SaveStringToFile(Out, *Report, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) Report.Empty();
		}
		if (bMemory) { Page.Title = MCPlainText(MCLang(TEXT("outOfMemory.title"))); What = TEXT("java.lang.OutOfMemoryError"); } // OutOfMemoryScreen
		else Page.Title = MCPlainText(TEXT("The server of this world has crashed"));                                              // Java's client has no words of its own: it ends
		Page.ReportDir = Report.IsEmpty() ? FString() : FPaths::GetPath(Report); Page.Reason = MCPlainText(What);
		UE_LOG(LogMCUnreal, Error, TEXT("OWNCRASH: %s; ended %d with code %d, report %s"), *What.Replace(TEXT("\n"), TEXT(" / ")), bEnded, Code, *Report);
	}
	if (!bEnded) return; bWatch = false; // MinecraftServer.stopServer has saved the world by now, or never will
	const bool bSaved = bThrown && Log.Contains(TEXT("The world is saved"), ESearchCase::CaseSensitive) && !Log.Contains(TEXT("Exception stopping the server"), ESearchCase::CaseSensitive); /* OwnServer.onServerExit */ FString R; for (const FMCTextRun& T : Page.Reason) R += T.Text;
	Page.Reason = MCPlainText(R + (bSaved ? TEXT("\n\nYour world was saved.") : TEXT("\n\nYour world is as it was at the last automatic save."))); UE_LOG(LogMCUnreal, Log, TEXT("OWNCRASH: saved %d"), bSaved);
}
