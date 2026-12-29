#include "Net/MCWorldServer.h"
#include "Dom/JsonObject.h"
#include "Gui/MCChat.h"
#include "Gui/MCErrorScreens.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCLoadingScreens.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCQuickPlay.h"
#include "Gui/MCWorldFiles.h"
#include "Gui/MCWorldRepair.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Net/MCAccount.h"
#include "Net/MCConnection.h"
#include "Net/MCLanShare.h"
#include "Net/MCOwnServer.h"
#include "Net/MCProtocol.h"
#include "Net/MCReport.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Util/MCPlaces.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

FString GMCMenuJoinFolder; FMCLevelLoadingScreen GMCBootLoadingScreen; float GMCBootProgressTarget = 0; bool GMCBootOwnWorld = false;
namespace
{
#if MC_PUBLIC
const TCHAR* const TestServer = TEXT("");
#else
const TCHAR* const TestServer = TEXT("C:/paper-server/"); // only copied from, for the tests with -mcpaper
#endif
struct FRun { FProcHandle Proc; uint32 Pid = 0; void* Keys = nullptr; FString Log; FMCWorldStart World; double Since = 0; bool bStopAsked = false, bChangedSaid = false; } Srv; // Keys: what is written here is typed into the program
FMCWorldStart Next; double WaitUntil = 0; bool bOldIgnored = false; int64 LastSaidMs = -1; // Next: waits until the server before it has ended
bool Told(const TCHAR* Switch) { return FParse::Param(FCommandLine::Get(), Switch); } bool TestHosts() { FString H; return Told(TEXT("mcnoinput")) || FParse::Value(FCommandLine::Get(), TEXT("-mcserviceshost="), H) || FParse::Value(FCommandLine::Get(), TEXT("-mcsessionhost="), H); } const TCHAR* YesNo(bool b) { return b ? TEXT("true") : TEXT("false"); } FString Full(const FString& P) { return FPaths::ConvertRelativePathToFull(P); }
FString ServerLog() { return MCWorldFiles::Root() / TEXT("bundled_server.log"); } bool OldGone() { return !FPaths::FileExists(ServerLog()) || IFileManager::Get().Delete(*ServerLog(), false, true, true); } // a server that still runs keeps its log open
void Forget() { if (Srv.Keys) ::CloseHandle((HANDLE)Srv.Keys); Srv.Keys = nullptr; Srv.Proc = FProcHandle(); Srv.Pid = 0; }
void AskStop() { if (Srv.bStopAsked) return; Srv.bStopAsked = true; const uint8 Stop[] = { 's', 't', 'o', 'p', '\n' }; if (Srv.Keys) FPlatformProcess::WritePipe(Srv.Keys, Stop, 5); UE_LOG(LogMCUnreal, Log, TEXT("WORLD SERVER: asked %u to stop"), Srv.Pid); }
void Loading() { GMCBootLoadingScreen = FMCLevelLoadingScreen(); GMCBootLoadingScreen.Reason = MCLoadingOther; GMCBootProgressTarget = 0; GMCBootOwnWorld = true; LastSaidMs = -1; GMCBootState = EMCBootState::ServerStarting; GMCBootStatus = TEXT("Starting server..."); }
void Fail(const TCHAR* Status) { GMCBootState = EMCBootState::Menu; GMCBootStatus = Status; }
void SaveText(const FString& Text, const FString& File) { FFileHelper::SaveStringToFile(Text, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); }

FString MyName() { const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.username")); const FString N = V ? V->GetString().TrimStartAndEnd() : FString(); return N.IsEmpty() ? FString(TEXT("Player")) : N; }
FString Safe(const FString& S) { return S.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" ")); }
void WriteSettings(const FMCWorldStart& W, bool bPaper) // server.properties
{
	const bool bGuests = !bPaper && MCAccount().IsValid() && !TestHosts(); UE_LOG(LogMCUnreal, Log, TEXT("GUESTS: %s"), bGuests ? TEXT("checked with Mojang") : TEXT("not checked, nobody is signed in")); TArray<FString> Lines; auto Set = [&Lines](const TCHAR* Key, const FString& Value) { Lines.Add(FString(Key) + TEXT("=") + Value); }; auto SetIf = [&Set](const TCHAR* Key, const FString& Value) { if (Value.Len()) Set(Key, Value); };
	Set(TEXT("online-mode"), YesNo(bGuests)); Set(TEXT("server-ip"), TEXT("127.0.0.1")); Set(TEXT("server-port"), LexToString(MCOwnWorldPort())); Set(TEXT("enable-rcon"), TEXT("true")); Set(TEXT("rcon.port"), LexToString(MCOwnWorldPort() + 1)); Set(TEXT("rcon.password"), TEXT("test")); Set(TEXT("broadcast-rcon-to-ops"), TEXT("false")); Set(TEXT("spawn-protection"), TEXT("0")); Set(TEXT("white-list"), TEXT("false")); Set(TEXT("allow-flight"), TEXT("true")); Set(TEXT("level-name"), W.Folder); Set(TEXT("level-seed"), W.Seed);
	Set(TEXT("view-distance"), LexToString(FMath::Clamp((int32)GMCOptions.Get(TEXT("renderDistance")), 2, 32))); Set(TEXT("simulation-distance"), LexToString(FMath::Max(2, (int32)GMCOptions.Get(TEXT("simulationDistance"))))); Set(TEXT("sync-chunk-writes"), YesNo(GMCOptions.Get(TEXT("syncChunkWrites")) != 0)); SetIf(TEXT("gamemode"), W.Mode); SetIf(TEXT("difficulty"), W.Difficulty); if (W.Hardcore >= 0) Set(TEXT("hardcore"), YesNo(W.Hardcore > 0)); if (W.Structures >= 0) Set(TEXT("generate-structures"), YesNo(W.Structures > 0));
	SetIf(TEXT("level-type"), W.Type); if (W.Generator.Len()) Lines.Add(W.Generator); SetIf(TEXT("initial-enabled-packs"), FString::Join(W.PacksOn, TEXT(","))); SetIf(TEXT("initial-disabled-packs"), FString::Join(W.PacksOff, TEXT(","))); if (!bPaper)
	{
		TArray<FString> Rules; for (const auto& One : W.Rules) Rules.Add(One.Key + TEXT("=") + One.Value); Set(TEXT("mcunreal-owner"), MyName()); Set(TEXT("mcunreal-allow-commands"), YesNo(MCWorld_AllowCommands(MCWorldFiles::Dir(W.Folder)))); Set(TEXT("mcunreal-level-display-name"), Safe(W.Name)); Set(TEXT("mcunreal-gamerules"), Safe(FString::Join(Rules, TEXT(",")))); Set(TEXT("mcunreal-entity-distance-scaling"), FString::Printf(TEXT("%.3f"), GMCOptions.Get(TEXT("entityDistanceScaling")))); Set(TEXT("mcunreal-services"), YesNo(!TestHosts())); Set(TEXT("mcunreal-stop-with-input"), TEXT("true"));
	}
	SaveText(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), MCWorldFiles::Root() / TEXT("server.properties"));
}
void WriteOperators(const FMCWorldStart& W) // the test server only: who may use commands stands in ops.json; the others in it stay
{
	const FString File = MCWorldFiles::Root() / TEXT("ops.json"), Me = MyName(); FMD5 Hash; const FTCHARToUTF8 Raw(*(TEXT("OfflinePlayer:") + Me)); Hash.Update((const uint8*)Raw.Get(), Raw.Length()); uint8 D[16]; Hash.Final(D); D[6] = (D[6] & 15) | 0x30; D[8] = (D[8] & 0x3F) | 0x80; FString Id = BytesToHexLower(D, 16); for (const int32 At : { 20, 16, 12, 8 }) Id.InsertAt(At, TEXT("-"));
	FString Text; TArray<TSharedPtr<FJsonValue>> Was, Now; if (FFileHelper::LoadFileToString(Text, *File, FFileHelper::EHashOptions::None, FILEREAD_Silent)) FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Was); else if (FPaths::FileExists(File)) return; if (MCWorld_AllowCommands(MCWorldFiles::Dir(W.Folder))) { const TSharedRef<FJsonObject> O = MakeShared<FJsonObject>(); O->SetStringField(TEXT("uuid"), Id); O->SetStringField(TEXT("name"), Me); O->SetNumberField(TEXT("level"), 4); O->SetBoolField(TEXT("bypassesPlayerLimit"), false); Now.Add(MakeShared<FJsonValueObject>(O)); }
	for (const auto& One : Was) { FString N, U; if (const TSharedPtr<FJsonObject> O = One->AsObject()) { O->TryGetStringField(TEXT("name"), N); O->TryGetStringField(TEXT("uuid"), U); } if (!N.Equals(Me, ESearchCase::IgnoreCase) && !U.Equals(Id, ESearchCase::IgnoreCase)) Now.Add(One); } FString Out; FJsonSerializer::Serialize(Now, TJsonWriterFactory<>::Create(&Out)); FFileHelper::SaveStringToFile(Out, *File);
}
bool OwnFiles(FString& Java, FString& Classpath) // our helper beside Minecraft's server, which is unpacked once
{
	Java = MCJava(); const FString Own = Full(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcownserver.jar")), Dir = Full(FPaths::ProjectSavedDir() / TEXT("OwnServer/") MC_VERSION_NAME), List = Dir / TEXT("classpath.txt"); if (!FPaths::FileExists(Java) || !FPaths::FileExists(Own)) { UE_LOG(LogMCUnreal, Error, TEXT("WORLD SERVER: %s or %s is missing"), *Java, *Own); return false; }
	auto Whole = [&] { FString First, Rest; return FFileHelper::LoadFileToString(Classpath, *List, FFileHelper::EHashOptions::None, FILEREAD_Silent) && Classpath.Split(TEXT(";"), &First, &Rest) && FPaths::FileExists(First); }; if (!Whole())
	{
		const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.data.dir")); const FString From = (V ? V->GetString() : FString(TEXT("G:/minecraftunreal/mc264-data"))) / TEXT("server-") MC_VERSION_NAME TEXT(".jar"); int32 Code = -1; FString Said, Wrong; FPlatformProcess::ExecProcess(*Java, *FString::Printf(TEXT("-cp \"%s\" mcunreal.Unpack \"%s\" \"%s\""), *Own, *From, *Dir), &Code, &Said, &Wrong); UE_LOG(LogMCUnreal, Log, TEXT("WORLD SERVER: unpacked %s: %d %s"), *From, Code, *Wrong.Left(400)); if (Code || !Whole()) return false;
	}
	Classpath = Own + TEXT(";") + Classpath.TrimStartAndEnd(); return true;
}
bool PaperFiles(FString& Java, FString& Classpath)
{
	IPlatformFile& Disk = IPlatformFile::GetPlatformPhysical(); const FString Jar = MCWorldFiles::Root() / TEXT("paper-") MC_VERSION_NAME TEXT(".jar"), Parts = MCWorldFiles::Root() / TEXT("libraries"); if (!Disk.FileExists(*Jar) && !Disk.CopyFile(*Jar, *(FString(TestServer) + TEXT("versions/") MC_VERSION_NAME TEXT("/paper-") MC_VERSION_NAME TEXT(".jar")))) { UE_LOG(LogMCUnreal, Error, TEXT("WORLD SERVER: the test server could not be copied")); return false; } if (!Disk.DirectoryExists(*Parts)) Disk.CopyDirectoryTree(*Parts, *(FString(TestServer) + TEXT("libraries")), true);
	Java = MCJava(); Classpath = Full(Jar); Disk.IterateDirectoryRecursively(*Parts, [&Classpath](const TCHAR* File, bool bFolder) { if (!bFolder && FString(File).EndsWith(TEXT(".jar"))) Classpath += TEXT(";") + Full(File); return true; }); return Disk.FileExists(*Java);
}
FString Command(const FMCWorldStart& W, bool bPaper, const FString& Java, const FString& Classpath) // how much memory it may take depends on the computer and on how far the player wants to see
{
	const FString Extra = FString(W.bChest ? TEXT(" --bonusChest") : TEXT("")) + (W.bSafe ? TEXT(" --safeMode") : TEXT("")), Args = MCWorldFiles::Root() / TEXT("java_args.txt"); if (bPaper) { const FString Helper = Full(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcserverdebug.jar")); FFileHelper::SaveStringToFile(FString::Printf(TEXT("-Dpaper.disableMigrationDelay=true -cp \"%s\" org.bukkit.craftbukkit.Main --nogui%s%s"), *Classpath, *Extra, FPaths::FileExists(Helper) ? *FString::Printf(TEXT(" --add-plugin=\"%s\""), *Helper) : TEXT("")), *Args); }
	else SaveText(FString::Printf(TEXT("--enable-native-access=ALL-UNNAMED --sun-misc-unsafe-memory-access=allow -cp \"%s\" mcunreal.OwnServer%s"), *Classpath.Replace(TEXT("\\"), TEXT("/")), *Extra), Args); // it reads this file: the line would be too long for Windows
	const bool bSmall = MCOptions_Potato(), bFar = !bPaper && !bSmall && GMCOptions.Get(TEXT("extendedRenderDistance")) > 0; const int32 Has = (int32)FPlatformMemory::GetConstants().TotalPhysicalGB; int32 Asked = 0; if (FParse::Value(FCommandLine::Get(), TEXT("-mc.world.ram="), Asked)) Asked = FMath::Clamp(Asked, 2, FMath::Max(2, Has / 2)); const int32 GB = bPaper ? 1 : Asked ? Asked : bSmall ? 2 : FMath::Clamp(Has / (bFar ? 4 : 8), 2, bFar ? 14 : 6); const bool bTiny = bSmall && !Asked;
	FString J = FString::Printf(TEXT(" -Xms%s -Xmx%s -XX:+ExitOnOutOfMemoryError"), bSmall ? TEXT("128M") : TEXT("256M"), bTiny ? TEXT("1280M") : *FString::Printf(TEXT("%dG"), GB)); if (bTiny) J += TEXT(" -XX:+UseSerialGC -XX:MaxMetaspaceSize=256M -Xss512k"); else if (!bPaper && GB >= 4) J += TEXT(" -XX:+UseZGC -XX:+UseCompactObjectHeaders -XX:ZUncommitDelay=20 -Dmcunreal.keepheap=true"); if (bFar) J += TEXT(" -Dmcunreal.far=true"); return FString::Printf(TEXT("/c \"\"%s\"%s @java_args.txt > \"%s\" 2>&1\""), *Java, *J, *ServerLog());
}
FString Tail() // the last lines that the server has said
{
	constexpr int64 Most = 8192; TUniquePtr<IFileHandle> F(IPlatformFile::GetPlatformPhysical().OpenRead(*Srv.Log, true)); if (!F) return FString(); const int64 Size = F->Size(), Take = FMath::Min(Size, Most); TArray<uint8> Raw; Raw.SetNumUninitialized(Take); if (!F->Seek(Size - Take) || !F->Read(Raw.GetData(), Take)) return FString(); const FUTF8ToTCHAR C((const ANSICHAR*)Raw.GetData(), (int32)Take); FString S = FString::ConstructFromPtrSize(C.Get(), C.Length()); int32 At; if (Size > Take && S.FindChar('\n', At)) S.RightChopInline(At + 1); return S;
}
TArray<FString> Report(const FString& Of, const TCHAR* What) { TArray<FString> Parts; const int32 At = Of.Find(What, ESearchCase::CaseSensitive); if (At < 0) return Parts; FString L = Of.Mid(At); int32 End; if (L.FindChar('\n', End)) L.LeftInline(End); L.TrimEndInline(); L.ParseIntoArray(Parts, TEXT("\t")); return Parts; } // a line of our helper: what it is, then its parts
const FString& NameOf(const FMCWorldStart& W) { return W.Name.IsEmpty() ? W.Folder : W.Name; }
void Ended(const FString& Said) // before the world was ready
{
	UE_LOG(LogMCUnreal, Warning, TEXT("WORLD SERVER: %u ended too early: %s"), Srv.Pid, *Said.Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" | ")).Right(600)); Fail(TEXT("Bundled server failed to start - see Saved/BundledServer/bundled_server.log")); const FMCWorldStart W = Srv.World; Forget(); if (const TArray<FString> F = Report(Said, TEXT("MCOWN CONVERTFAILED\t")); F.Num() >= 2) { GMCBootStatus.Empty(); MCWorldRepair_Notice(MCPlainText(TEXT("This world could not be converted")), MCPlainText(FString::Printf(TEXT("It was made with the old Paper server and has to be converted once. That failed, and the world was left exactly as it was.\n\n%s"), *F[1])), TEXT("gui.back"), [] { MCMenu_EnterWorldList(); }); return; }
	if (W.bSafe) { FMCAlertScreen& S = GMCMenuSafeModeFailed; S.Title = MCPlainText(MCLang(TEXT("datapackFailure.safeMode.failed.title"))); S.Message = MCPlainText(MCLang(TEXT("datapackFailure.safeMode.failed.description"))); S.bShouldCloseOnEsc = true; S.Callback = S.OnClose = [] { GMCMenuSafeModeFailedOpen = false; }; GMCMenuSafeModeFailedOpen = true; return; }
	FMCDatapackLoadFailureScreen& S = GMCMenuDatapackFailure; S.Message = MCPlainText(MCLang(TEXT("datapackFailure.title"))); S.bInWorld = false; S.OnCancel = [] { GMCMenuDatapackFailureOpen = false; }; S.OnSafeMode = [W] { GMCMenuDatapackFailureOpen = false; FMCWorldStart Again = W; Again.bSafe = true; MCWorldServer_Start(Again); }; GMCMenuDatapackFailureOpen = true;
}
void KillNow() { FString Said, Wrong; int32 Code = -1; FPlatformProcess::ExecProcess(TEXT("taskkill.exe"), *FString::Printf(TEXT("/F /T /PID %u"), Srv.Pid), &Code, &Said, &Wrong); UE_LOG(LogMCUnreal, Log, TEXT("WORLD SERVER: ended %u by force: %d"), Srv.Pid, Code); }
}
bool MCMenu_OwnServerRunning() { return Srv.Pid && Srv.Proc.IsValid() && FPlatformProcess::IsProcRunning(Srv.Proc); }
void MCMenu_StopOwnServer() { if (MCMenu_OwnServerRunning()) AskStop(); }
bool MCMenu_OwnServerEnd(int32& Code, FString& Log) { Code = 0; Log = Srv.Log; return Srv.Proc.IsValid() && !FPlatformProcess::IsProcRunning(Srv.Proc) && (FPlatformProcess::GetProcReturnCode(Srv.Proc, &Code), true); }
bool MCMenu_ServerFiles(FString& Java, FString& Classpath) { IFileManager::Get().MakeDirectory(*MCWorldFiles::Root(), true); return MCOwnServer::IsPaper() ? PaperFiles(Java, Classpath) : OwnFiles(Java, Classpath); }

void MCWorldServer_Start(const FMCWorldStart& What)
{
	if (!MCOwner_Ok()) { UE_LOG(LogMCUnreal, Warning, TEXT("OWNER: no world without an account that owns the game")); return; } if (GMCBootState != EMCBootState::Menu || MCWorldRepair_Busy()) return; const bool bRuns = MCMenu_OwnServerRunning(); if (bRuns || !MCLocalPortFree(MCOwnWorldPort()) || (!bOldIgnored && !OldGone())) // the world that was left a moment ago is still being saved
	{
		if (bRuns) AskStop(); else if (MCLocalConsole(MCOwnWorldPort() + 1, "test", "list").Contains(TEXT("There are 0 of"))) MCLocalConsole(MCOwnWorldPort() + 1, "test", "stop"); Next = What; WaitUntil = FPlatformTime::Seconds() + 40; Loading(); return; // the second: one that a crash has left behind
	}
	bOldIgnored = false; WaitUntil = 0; GMCMenuOptionsOpen = false; Loading(); FString Java, Classpath; if (!MCMenu_ServerFiles(Java, Classpath)) { Fail(TEXT("")); return; } const bool bPaper = MCOwnServer::IsPaper(); FMCWorldStart W = What; if (W.Folder.IsEmpty()) W.Folder = GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder; if (!bPaper && !W.Rules.Num() && !FPaths::FileExists(MCWorldFiles::Dir(W.Folder) / TEXT("level.dat"))) W.Rules = Srv.World.Rules; // a second try with a new world keeps its rules
	if (bPaper) { SaveText(TEXT("eula=true\n"), MCWorldFiles::Root() / TEXT("eula.txt")); WriteOperators(W); GMCMenuGameRulesApplied = W.Rules; } WriteSettings(W, bPaper); const FString Line = Command(W, bPaper, Java, Classpath); void* Theirs = nullptr; void* Ours = nullptr; FPlatformProcess::CreatePipe(Theirs, Ours, true); ::SetHandleInformation((HANDLE)Theirs, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
	IFileManager::Get().Delete(*ServerLog(), false, true, true); Srv = FRun(); Srv.World = W; Srv.Keys = Ours; Srv.Log = ServerLog(); Srv.Since = FPlatformTime::Seconds(); Srv.Proc = FPlatformProcess::CreateProc(TEXT("cmd.exe"), *Line, false, true, false, &Srv.Pid, 0, *MCWorldFiles::Root(), nullptr, Theirs); FPlatformProcess::ClosePipe(Theirs, nullptr); static bool bOnce = false; if (!bOnce) { bOnce = true; FCoreDelegates::OnExit.AddLambda([] { GMCLanShare.Stop(); if (Srv.Pid) MCWorldServer_Kill(); }); } UE_LOG(LogMCUnreal, Log, TEXT("WORLD SERVER: started %u: %s"), Srv.Pid, *Line);
}
void MCWorldServer_Tick()
{
	if (GMCBootState == EMCBootState::Menu) { if (MCMenu_OwnServerRunning()) AskStop(); return; } if (GMCBootState != EMCBootState::ServerStarting) return; if (WaitUntil > 0)
	{
		static double Look = 0; const double Now = FPlatformTime::Seconds(); if (Now < Look) return; Look = Now + 0.25; const bool bFree = !MCMenu_OwnServerRunning() && MCLocalPortFree(MCOwnWorldPort()); if ((!bFree || !OldGone()) && Now < WaitUntil) return; WaitUntil = 0; if (!bFree) { Fail(TEXT("Another world is still running")); return; } bOldIgnored = true; Forget(); GMCBootState = EMCBootState::Menu; const FMCWorldStart W = Next; MCWorldServer_Start(W); return;
	}
	const FString Said = Tail(); if (const int32 At = Said.Find(TEXT("Preparing spawn area: "), ESearchCase::CaseSensitive, ESearchDir::FromEnd); At >= 0 && Said.Mid(At).Contains(TEXT("%"))) { GMCBootLoadingScreen.bHasProgress = true; GMCBootProgressTarget = FMath::Max(GMCBootProgressTarget, FCString::Atoi(*Said.Mid(At + 22, 3)) / 100.0f); }
	if (!Srv.bChangedSaid) if (const TArray<FString> F = Report(Said, TEXT("MCOWN CONVERTED\t")); F.Num() >= 3) { Srv.bChangedSaid = true; UE_LOG(LogMCUnreal, Log, TEXT("WORLD SERVER: the world was changed from Paper's layout, backup %s"), *F[1]); GMCHud.Toasts.AddSystemToast(MCToastId::WorldBackup, MCRichArgs(TEXT("selectWorld.edit.backupCreated"), { MCPlainText(NameOf(Srv.World)) }), MCRichArgs(TEXT("selectWorld.edit.backupSize"), { MCPlainText(LexToString((int64)FMath::CeilToDouble(FCString::Atod(*F[2]) / 1048576))) }), -1); }
	if (Said.Contains(TEXT("Done ("))) { UE_LOG(LogMCUnreal, Log, TEXT("WORLD SERVER: %u ready after %.1f s"), Srv.Pid, FPlatformTime::Seconds() - Srv.Since); GMCBootStatus.Empty(); GMCBootLoadingScreen.bHasProgress = true; GMCBootProgressTarget = 1; MCReport_Local(); MCQuickPlayLog_SetWorldData(EMCQuickPlayType::Singleplayer, Srv.World.Folder, NameOf(Srv.World)); MCMenu_RequestConnect(TEXT("127.0.0.1"), MCOwnWorldPort()); } else if (Srv.Proc.IsValid() && !FPlatformProcess::IsProcRunning(Srv.Proc)) Ended(Said);
}
void MCWorldServer_Kill() { MCOwnServer::Frame(false, false); if (Srv.Proc.IsValid()) { Srv.bStopAsked = false; AskStop(); for (int32 I = 0; I < 300 && FPlatformProcess::IsProcRunning(Srv.Proc); ++I) FPlatformProcess::Sleep(0.1f); if (FPlatformProcess::IsProcRunning(Srv.Proc)) KillNow(); } else if (Srv.Pid) KillNow(); Forget(); } // half a minute to save the world

void MCWorldServer_TickLoading() { if (GMCBootOwnWorld && (GMCBootState == EMCBootState::ServerStarting || (GMCBootState == EMCBootState::Joining && (GMCGameScreens.Kind == FMCGameScreens::EKind::None || GMCGameScreens.Kind == FMCGameScreens::EKind::Connect)))) GMCBootLoadingScreen.Tick(GMCBootProgressTarget); }
void MCWorldServer_DrawLoading(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs)
{
	GMCBootLoadingScreen.Reason = MCLoadingOther; GMCBootLoadingScreen.DrawBackground(L, GuiW, GuiH); GMCBootLoadingScreen.Draw(L, GuiW, GuiH); if (GMCBootLoadingScreen.bHasProgress && (int64)NowMs - LastSaidMs > 2000) { LastSaidMs = (int64)NowMs; GMCNarrator.SaySystemNow(MCLang(TEXT("loading.progress"), { LexToString(FMath::FloorToInt32(GMCBootProgressTarget * 100)) })); }
}
