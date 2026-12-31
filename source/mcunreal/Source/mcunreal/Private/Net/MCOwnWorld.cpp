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
void Share(const FMCWorldSettings& Now)
{
	if (GMCLanShare.bIsOpen) { MCOwnServer::Call(TEXT("@unpublish")); GMCLanShare.Stop(); Say(MCLang(TEXT("menu.multiplayerOptions.publish.stopped"))); } if (Now.bShared) Say(GMCLanShare.Start(Now.Port) ? MCLang(TEXT("menu.multiplayerOptions.publish.started.lan"), { LexToString(Now.Port) }) : MCLang(TEXT("commands.publish.failed")));
}
}
bool MCOwnWorld::IsHere() { return GMCServerPacks.ServerKey == MCOwnWorldKey(); } const TCHAR* MCOwnWorld::ModeName(int32 Mode) { return Modes[FMath::Clamp(Mode, 0, 3)]; }
int32 MCOwnWorld::FreePort(int32 Wanted)
{
	ISocketSubsystem* Net = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM); const TSharedRef<FInternetAddr> Any = Net->CreateInternetAddr(); Any->SetAnyAddress(); Any->SetPort(Wanted); FSocket* S = Net->CreateSocket(NAME_Stream, TEXT("a free port"), Any->GetProtocolType()); if (!S) return -1; const int32 Port = S->Bind(*Any) ? S->GetPortNo() : -1; Net->DestroySocket(S); return Port;
}
FMCWorldSettings MCOwnWorld::Read(const UMCConnection& C, int32 Difficulty, bool bLocked)
{
	const MCOwnServer::FState Own = MCOwnServer::State(); FMCWorldSettings R; R.Difficulty = FMath::Clamp(Difficulty, 0, 3); R.bLocked = bLocked; R.OwnMode = FMath::Clamp(C.JoinGameGameType, 0, 3); R.bShared = GMCLanShare.bIsOpen; R.Port = R.bShared ? GMCLanShare.Port : MCOwnWorldPort(); R.Mode = FMath::Clamp(Own.Mode, 0, 3); R.bCommands = Own.bCommands; R.bGuests = Own.bGuests; R.bForced = Own.bForce; return R;
}
void MCOwnWorld::Apply(UMCConnection& C, const FMCWorldSettings& Was, const FMCWorldSettings& Now)
{
	const bool bHere = IsHere(); if (Now.Difficulty != Was.Difficulty) { FMCWriter W; W.WriteVarInt(Now.Difficulty); C.SendPlayPacket(PacketDifficulty, W.Data); } if (Now.bLocked && !Was.bLocked) { FMCWriter W; W.WriteBool(true); C.SendPlayPacket(PacketLock, W.Data); } if (!bHere) return; if (Now.bCommands != Was.bCommands) MCWorld_SetAllowCommands(Folder(), Now.bCommands);
	if (Now.bCommands != Was.bCommands) Tell(TEXT("commands"), Now.bCommands); if (Now.bForced != Was.bForced) Tell(TEXT("force"), Now.bForced); if (Now.Mode != Was.Mode) Tell(TEXT("mode"), Now.Mode); if (Now.OwnMode != Was.OwnMode) Tell(TEXT("ownmode"), Now.OwnMode); if (Now.bGuests != Was.bGuests) Tell(TEXT("guests"), Now.bGuests); if (Now.bShared != Was.bShared || (Now.bShared && Now.Port != Was.Port)) Share(Now);
}
