// MCQuickPlay.cpp, see MCQuickPlay.h.
#include "Gui/MCQuickPlay.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCRealms.h"
#include "Gui/MCTooltip.h" // MCLang
#include "MCUnreal.h"
#include "Async/Async.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

static FString MCQP_Unescape(const FString& S) // StringEscapeUtils.unescapeJava (Main.unescapeJavaArgument)
{
	FString R; for (int32 i = 0; i < S.Len(); ++i)
	{
		if (S[i] != TEXT('\\') || i + 1 >= S.Len()) { R.AppendChar(S[i]); continue; }
		const TCHAR C = S[++i];
		if (C == TEXT('u')) { while (i + 1 < S.Len() && S[i + 1] == TEXT('u')) ++i; if (i + 4 < S.Len()) { R.AppendChar((TCHAR)FParse::HexNumber(*S.Mid(i + 1, 4))); i += 4; } }
		else if (C >= TEXT('0') && C <= TEXT('7')) { int32 V = C - TEXT('0'); const int32 Max = V <= 3 ? 2 : 1; for (int32 k = 0; k < Max && i + 1 < S.Len() && S[i + 1] >= TEXT('0') && S[i + 1] <= TEXT('7'); ++k) V = V * 8 + (S[++i] - TEXT('0')); R.AppendChar((TCHAR)V); }
		else R.AppendChar(C == TEXT('n') ? TEXT('\n') : C == TEXT('t') ? TEXT('\t') : C == TEXT('r') ? TEXT('\r') : C == TEXT('b') ? TEXT('\b') : C == TEXT('f') ? TEXT('\f') : C);
	}
	return R;
}
static FString MCQP_Escape(const FString& S) // StringEscapeUtils.escapeJava (ExtraCodecs.ESCAPED_STRING)
{
	FString R; for (const TCHAR C : S)
	{
		if (C == TEXT('"') || C == TEXT('\\')) { R.AppendChar(TEXT('\\')); R.AppendChar(C); } else if (C == TEXT('\n')) R += TEXT("\\n"); else if (C == TEXT('\t')) R += TEXT("\\t"); else if (C == TEXT('\r')) R += TEXT("\\r"); else if (C == TEXT('\b')) R += TEXT("\\b"); else if (C == TEXT('\f')) R += TEXT("\\f");
		else if (C < 32 || C > 127) R += FString::Printf(TEXT("\\u%04X"), (uint32)C); else R.AppendChar(C);
	}
	return R;
}
static FString MCQP_Json(const FString& S) // Gson's strings, HTML characters escaped
{
	FString R = TEXT("\""); for (const TCHAR C : S)
	{
		if (C == TEXT('"') || C == TEXT('\\')) { R.AppendChar(TEXT('\\')); R.AppendChar(C); } else if (C == TEXT('\n')) R += TEXT("\\n"); else if (C == TEXT('\t')) R += TEXT("\\t"); else if (C == TEXT('\r')) R += TEXT("\\r"); else if (C == TEXT('\b')) R += TEXT("\\b"); else if (C == TEXT('\f')) R += TEXT("\\f");
		else if (C < 32 || C == TEXT('<') || C == TEXT('>') || C == TEXT('&') || C == TEXT('=') || C == TEXT('\'') || C == 0x2028 || C == 0x2029) R += FString::Printf(TEXT("\\u%04x"), (uint32)C); else R.AppendChar(C);
	}
	return R + TEXT("\"");
}

struct FMCQPArgs { bool bSet[3] = {}, bPath = false; FString Value[3], Path; };
static const FMCQPArgs& MCQP_Args()
{
	static FMCQPArgs A; static bool bRead = false; if (bRead) return A; bRead = true;
	static const TCHAR* const Names[4] = { TEXT("quickPlaySingleplayer"), TEXT("quickPlayMultiplayer"), TEXT("quickPlayRealms"), TEXT("quickPlayPath") };
	TArray<FString> T; const TCHAR* P = FCommandLine::Get(); FString S; while (FParse::Token(P, S, false)) T.Add(S);
	for (int32 i = 0; i < T.Num(); ++i)
	{
		FString Name = T[i], Value; if (!Name.RemoveFromStart(TEXT("-"))) continue; Name.RemoveFromStart(TEXT("-")); const bool bEquals = Name.Split(TEXT("="), &Name, &Value);
		int32 K = INDEX_NONE; for (int32 n = 0; n < 4; ++n) if (Name.Equals(Names[n], ESearchCase::IgnoreCase)) K = n; if (K == INDEX_NONE) continue;
		if (!bEquals && i + 1 < T.Num() && !T[i + 1].StartsWith(TEXT("-"))) Value = T[++i];
		Value = Value.TrimQuotes(); if (Value.IsEmpty() && K != 0) { UE_LOG(LogMCUnreal, Error, TEXT("Option %s requires an argument"), Names[K]); continue; } // OptionMissingRequiredArgumentException
		if (K == 3) { A.bPath = true; A.Path = Value; } else { A.bSet[K] = true; A.Value[K] = MCQP_Unescape(Value); }
	}
	if ((A.bSet[0] ? 1 : 0) + (A.bSet[1] ? 1 : 0) + (A.bSet[2] ? 1 : 0) > 1) { UE_LOG(LogMCUnreal, Error, TEXT("Only one quick play option can be specified")); A.bSet[0] = A.bSet[1] = A.bSet[2] = false; } // Java does not start at all with this mistake
	return A;
}

static bool GMCQPJoining = false;
bool MCQuickPlay_IsEnabled() { const FMCQPArgs& A = MCQP_Args(); return A.bSet[0] || A.bSet[1] || A.bSet[2]; }
bool MCQuickPlay_IsJoining() { return GMCQPJoining; }
void MCQuickPlay_JoinOver() { GMCQPJoining = false; }

static void MCQP_Error(const TCHAR* Reason, const TCHAR* Back)
{
	GMCMenuDisconnect.Title = MCPlainText(MCLang(TEXT("quickplay.error.title"))); GMCMenuDisconnect.Reason = MCPlainText(MCLang(Reason)); GMCMenuDisconnect.BackKey = Back; GMCMenuDisconnect.ReportDir.Empty(); GMCMenuDisconnect.BugReportLink.Empty(); GMCMenuDisconnectOpen = true;
}

void MCQuickPlay_Connect()
{
	const FMCQPArgs& A = MCQP_Args(); UE_LOG(LogMCUnreal, Log, TEXT("QUICK PLAY: %s"), A.bSet[0] ? TEXT("singleplayer") : A.bSet[1] ? TEXT("multiplayer") : A.bSet[2] ? TEXT("realms") : TEXT("disabled"));
	if (A.bSet[0])
	{
		MCMenu_FillWorldList(); FString World = A.Value[0]; if (World.TrimStartAndEnd().IsEmpty()) World = GMCMenuWorldScreen.AllWorlds.Num() ? GMCMenuWorldScreen.AllWorlds[0].Folder : FString(); // getLatestSingleplayerWorld: the list is sorted newest first
		const bool bName = !World.TrimStartAndEnd().IsEmpty() && !World.Contains(TEXT("/")) && !World.Contains(TEXT("\\")) && !World.Contains(TEXT(":")) && !World.StartsWith(TEXT(".")); // a folder of the worlds, nothing outside of them
		if (bName && FPlatformFileManager::Get().GetPlatformFile().DirectoryExists(*(FPaths::ProjectSavedDir() / TEXT("BundledServer") / World))) { GMCMenuScreen = EMCMenuScreen::Title; MCMenu_OpenWorld(World, [] { GMCMenuScreen = EMCMenuScreen::Title; }); }
		else { GMCMenuScreen = EMCMenuScreen::WorldList; MCQP_Error(TEXT("quickplay.error.invalid_identifier"), TEXT("gui.toWorld")); }
	}
	else if (A.bSet[1]) { MCMenu_EnterServerList(); GMCQPJoining = true; MCMenu_JoinAddress(A.Value[1]); }
	else if (A.bSet[2]) MCRealms_QuickPlay(A.Value[2]); // the Realms client asks for the list and shows its own errors
}

// ---------- QuickPlayLog ----------
static bool GMCQPHasWorld = false; static EMCQuickPlayType GMCQPType = EMCQuickPlayType::Singleplayer; static FString GMCQPId, GMCQPName;
void MCQuickPlayLog_SetWorldData(EMCQuickPlayType Type, const FString& Id, const FString& Name) { GMCQPHasWorld = true; GMCQPType = Type; GMCQPId = Id; GMCQPName = Name; }
void MCQuickPlayLog_Login(int32 GameMode)
{
	const FMCQPArgs& A = MCQP_Args(); if (!A.bPath) return;
	if (!GMCQPHasWorld || GameMode < 0 || GameMode > 3) { UE_LOG(LogMCUnreal, Error, TEXT("Failed to log session for quickplay. Missing world data or gamemode")); return; }
	static const TCHAR* const Types[3] = { TEXT("singleplayer"), TEXT("multiplayer"), TEXT("realms") }; static const TCHAR* const Modes[4] = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") };
	const FString Text = FString::Printf(TEXT("[{\"type\":\"%s\",\"id\":%s,\"name\":%s,\"lastPlayedTime\":\"%s\",\"gamemode\":\"%s\"}]"), Types[(int32)GMCQPType], *MCQP_Json(MCQP_Escape(GMCQPId)), *MCQP_Json(GMCQPName), *FDateTime::UtcNow().ToIso8601(), Modes[GameMode]);
	const FString File = FPaths::IsRelative(A.Path) ? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / A.Path) : A.Path; // gameDirectory.resolve(path): options.txt and the worlds are in Saved
	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [File, Text] { if (!FFileHelper::SaveStringToFile(Text, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) UE_LOG(LogMCUnreal, Error, TEXT("Failed to write to quickplay log file %s"), *File); });
}
