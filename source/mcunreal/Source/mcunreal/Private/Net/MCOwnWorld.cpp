#include "Net/MCOwnWorld.h"
#include "Async/Async.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCWorldListScreen.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCLanShare.h"
#include "Net/MCOwnServer.h"
#include "Net/MCServerPacks.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

namespace
{
enum { PacketDifficulty = 0x04, PacketLock = 0x1D }; const TCHAR* const Hard[] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") }; const TCHAR* const Modes[] = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") };
FString Folder() { return FPaths::ProjectSavedDir() / TEXT("BundledServer") / (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder); } void Say(const FString& Text) { GMCHud.Chat.Add(MCPlainText(Text), FMCChat::System); } void Tell(const TCHAR* What, int32 Value) { MCOwnServer::Call(FString::Printf(TEXT("@%s %d"), What, Value)); }
// The test server (-mcpaper) knows none of our own calls: it gets commands through its console, and these two are remembered here.
bool bForce = true; TMap<FString, int32> SetModes; void Console(TArray<FString>&& Lines) { if (Lines.Num()) AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Lines = MoveTemp(Lines)] { for (const FString& One : Lines) MCLocalConsole(MCOwnWorldPort() + 1, "test", FTCHARToUTF8(*One).Get()); }); }
int32 SavedMode() { if (const int32* Set = SetModes.Find(GMCMenuJoinFolder)) return *Set; TArray<uint8> Raw; FMCWorldListScreen::FEntry E; if (FFileHelper::LoadFileToArray(Raw, *(Folder() / TEXT("level.dat")), FILEREAD_Silent) && MCWorldList_ReadLevelDat(Raw, E)) for (int32 I = 0; I < 4; ++I) if (E.GameMode == Modes[I]) return I; return 0; }
void ByConsole(UMCConnection& C, const FMCWorldSettings& Was, const FMCWorldSettings& Now)
{
	TArray<FString> Run; const FString Me = C.GetUsername(); auto Mode = [&Run](int32 To, const FString& Who) { Run.Add(FString::Printf(TEXT("gamemode %s %s"), Modes[To], *Who)); }; if (Now.Difficulty != Was.Difficulty) for (const TCHAR* Place : { TEXT("overworld"), TEXT("the_nether"), TEXT("the_end") }) Run.Add(FString::Printf(TEXT("execute in minecraft:%s run difficulty %s"), Place, Hard[Now.Difficulty]));
	if (Now.bCommands != Was.bCommands) { Run.Add((Now.bCommands ? TEXT("op ") : TEXT("deop ")) + Me); if (!Now.bCommands && Now.bForced) Mode(Now.Mode, Me); } if (Now.Mode != Was.Mode) { SetModes.Add(GMCMenuJoinFolder, Now.Mode); Run.Add(FString(TEXT("defaultgamemode ")) + Modes[Now.Mode]); } bForce = Now.bForced; if (bForce && GMCLanShare.bIsOpen && (Now.Mode != Was.Mode || !Was.bForced)) Mode(Now.Mode, TEXT("@a[name=!") + Me + TEXT("]")); if (Now.OwnMode != Was.OwnMode) Mode(Now.OwnMode, Me); Console(MoveTemp(Run));
}
void Share(const FMCWorldSettings& Now)
{
	if (GMCLanShare.bIsOpen) { if (!MCOwnServer::IsPaper()) MCOwnServer::Call(TEXT("@unpublish")); GMCLanShare.Stop(); Say(MCLang(TEXT("menu.multiplayerOptions.publish.stopped"))); } if (Now.bShared) Say(GMCLanShare.Start(Now.Port, TEXT("A Minecraft Server")) ? MCLang(TEXT("menu.multiplayerOptions.publish.started.lan"), { LexToString(Now.Port) }) : MCLang(TEXT("commands.publish.failed")));
}
}
bool MCOwnWorld::IsHere() { return GMCServerPacks.ServerKey == MCOwnWorldKey(); } const TCHAR* MCOwnWorld::ModeName(int32 Mode) { return Modes[FMath::Clamp(Mode, 0, 3)]; } void MCOwnWorld::Left() { bForce = true; SetModes.Reset(); }
int32 MCOwnWorld::FreePort(int32 Wanted)
{
	ISocketSubsystem* Net = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM); const TSharedRef<FInternetAddr> Any = Net->CreateInternetAddr(); Any->SetAnyAddress(); Any->SetPort(Wanted); FSocket* S = Net->CreateSocket(NAME_Stream, TEXT("a free port"), Any->GetProtocolType()); if (!S) return -1; const int32 Port = S->Bind(*Any) ? S->GetPortNo() : -1; Net->DestroySocket(S); return Port;
}
FMCWorldSettings MCOwnWorld::Read(const UMCConnection& C, int32 Difficulty, bool bLocked)
{
	const bool bPaper = MCOwnServer::IsPaper(); const MCOwnServer::FState Own = MCOwnServer::State(); FMCWorldSettings R; R.Difficulty = FMath::Clamp(Difficulty, 0, 3); R.bLocked = bLocked; R.OwnMode = FMath::Clamp(C.JoinGameGameType, 0, 3); R.bShared = GMCLanShare.bIsOpen; R.Port = R.bShared ? GMCLanShare.Port : MCOwnWorldPort(); R.Mode = FMath::Clamp(bPaper ? SavedMode() : Own.Mode, 0, 3); R.bCommands = bPaper ? MCWorld_AllowCommands(Folder()) : Own.bCommands; R.bGuests = !bPaper && Own.bGuests; R.bForced = bPaper ? bForce : Own.bForce; return R;
}
void MCOwnWorld::Apply(UMCConnection& C, const FMCWorldSettings& Was, const FMCWorldSettings& Now)
{
	const bool bHere = IsHere(), bPaper = MCOwnServer::IsPaper(); if (Now.Difficulty != Was.Difficulty && !(bHere && bPaper)) { FMCWriter W; W.WriteVarInt(Now.Difficulty); C.SendPlayPacket(PacketDifficulty, W.Data); } if (Now.bLocked && !Was.bLocked) { FMCWriter W; W.WriteBool(true); C.SendPlayPacket(PacketLock, W.Data); } if (!bHere) return; if (Now.bCommands != Was.bCommands) MCWorld_SetAllowCommands(Folder(), Now.bCommands);
	if (bPaper) ByConsole(C, Was, Now); else { if (Now.bCommands != Was.bCommands) Tell(TEXT("commands"), Now.bCommands); if (Now.bForced != Was.bForced) Tell(TEXT("force"), Now.bForced); if (Now.Mode != Was.Mode) Tell(TEXT("mode"), Now.Mode); if (Now.OwnMode != Was.OwnMode) Tell(TEXT("ownmode"), Now.OwnMode); if (Now.bGuests != Was.bGuests) Tell(TEXT("guests"), Now.bGuests); } if (Now.bShared != Was.bShared || (Now.bShared && Now.Port != Was.Port)) Share(Now);
}
void MCOwnWorld::Tick(UMCConnection* C) // the test server gives a new guest the mode of their last visit: put right here
{
	static TSet<FGuid> Seen; if (!C || !GMCLanShare.bIsOpen || !MCOwnServer::IsPaper()) { Seen.Reset(); return; } TSet<FGuid> Here; TArray<FString> Run; for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries)
	{
		Here.Add(E.Id); if (Seen.Contains(E.Id) || E.Id == C->GetProfileId() || !bForce) continue; bool bPlain = E.Name.Len() > 0 && E.Name.Len() <= 16; for (const TCHAR Ch : E.Name) bPlain &= FChar::IsAlnum(Ch) || Ch == '_'; if (const int32 Mode = SavedMode(); bPlain && E.GameMode != Mode) Run.Add(FString::Printf(TEXT("gamemode %s %s"), Modes[Mode], *E.Name));
	}
	Seen = MoveTemp(Here); Console(MoveTemp(Run));
}
