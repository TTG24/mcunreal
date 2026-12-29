// Console commands for our tests: they do what a key or a click would do. A published game has no console.
#include "Engine/World.h"
#include "Gui/MCCommandParse.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCScreen.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCUnrealPlayerController.h"

void MCMCResetToggleKeys(); void MCMenu_RequestConnect(const FString& Host, int32 Port);
namespace
{
using FArgs = TArray<FString>; int32 Num(const FArgs& A, int32 I = 0, int32 Otherwise = 0) { return A.IsValidIndex(I) ? FCString::Atoi(*A[I]) : Otherwise; } int32 Button = 0, Input = 0; // for the next click
struct FTest : FAutoConsoleCommandWithWorldAndArgs // Do: only while there is a connection
{
	FTest(const TCHAR* Name, const TCHAR* Help, void (*Do)(AMCUnrealPlayerController& P, UMCConnection& C, const FArgs& A)) : FAutoConsoleCommandWithWorldAndArgs(Name, Help, FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([Do](const FArgs& A, UWorld* W) { AMCUnrealPlayerController* P = W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr; if (P && P->Connection) Do(*P, *P->Connection, A); })) {}
};
using FPlayer = AMCUnrealPlayerController; using FLine = UMCConnection;
const FTest Chat(TEXT("mc.test.chat"), TEXT("Says it, or runs it when it begins with a slash."), [](FPlayer&, FLine& C, const FArgs& A) { const FString T = FString::Join(A, TEXT(" ")); if (T.StartsWith(TEXT("/"))) C.SendChatCommand(T.Mid(1)); else if (!T.IsEmpty()) C.SendChat(T); });
const FTest Command(TEXT("mc.test.cmd"), TEXT("Runs a command without asking."), [](FPlayer&, FLine& C, const FArgs& A) { FString T = FString::Join(A, TEXT(" ")); T.RemoveFromStart(TEXT("/")); if (!T.IsEmpty()) C.SendChatCommand(T, true); });
const FTest Respawn(TEXT("mc.test.respawn"), TEXT("Asks to come back to life."), [](FPlayer&, FLine& C, const FArgs& A) { if (Num(A, 0, 1)) { C.SendClientCommand(0); MCMCResetToggleKeys(); } });
const FTest Again(TEXT("mc.net.reconnect"), TEXT("Joins the test server of the command line again, and no other."), [](FPlayer&, FLine& C, const FArgs& A) { int32 Port = 0; if (Num(A) && !C.IsInPlay() && FParse::Value(FCommandLine::Get(), TEXT("mc.connect.port="), Port) && Port > 1) MCMenu_RequestConnect(TEXT("127.0.0.1"), Port); });
const FTest Hotbar(TEXT("mc.combat.slot"), TEXT("Takes a slot of the hotbar, 0 to 8."), [](FPlayer& P, FLine&, const FArgs& A) { P.MCCombatSelectSlot(Num(A)); }); const FTest Hotbar2(TEXT("mc.test.slot"), TEXT("The same."), [](FPlayer& P, FLine&, const FArgs& A) { P.MCCombatSelectSlot(Num(A)); });
const FTest Turn(TEXT("mc.test.spin"), TEXT("Turns by so many degrees in a second until it is told 0."), [](FPlayer& P, FLine&, const FArgs& A) { P.TestSpin = A.Num() ? FCString::Atof(*A[0]) : 0; });
const FTest Open(TEXT("mc.inv.open"), TEXT("Opens the inventory."), [](FPlayer&, FLine&, const FArgs&) { if (GMCScr.Kind == MC_SCR_CLOSED) MCScreen_OpenInventory(); }); const FTest Close(TEXT("mc.inv.close"), TEXT("Closes the container."), [](FPlayer&, FLine& C, const FArgs&) { if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, &C); });
const FTest WithButton(TEXT("mc.inv.button"), TEXT("Which button the next click uses."), [](FPlayer&, FLine&, const FArgs& A) { Button = Num(A); }); const FTest WithInput(TEXT("mc.inv.input"), TEXT("Which kind of click the next one is: 0 plain, 1 with Shift ..."), [](FPlayer&, FLine&, const FArgs& A) { Input = Num(A); });
const FTest Click(TEXT("mc.inv.clickslot"), TEXT("Clicks a slot, -999 beside the window, -2 what lies under the test pointer."), [](FPlayer&, FLine& C, const FArgs& A) { int32 S = Num(A, 0, -1); if (S == -1 || GMCScr.Kind == MC_SCR_CLOSED) return; if (S == -2) S = MCScreen_HitTestSlot(); MCScreen_Click(S == -1000 ? -999 : S, Button, Input, &C); });
const FAutoConsoleCommand Reads(TEXT("mc.test.cmdparse"), TEXT("Shows how a command is read."), FConsoleCommandWithArgsDelegate::CreateLambda([](const FArgs& A)
{
	const FString T = FString::Join(A, TEXT(" ")); const bool bSlash = T.StartsWith(TEXT("/")); FMCParseResult R; GMC_ParseCommand(GMCCommandTree, bSlash ? T.Mid(1) : T, R, bSlash); UE_LOG(LogMCUnreal, Log, TEXT("mc.test.cmdparse: input='%s' nodes=%d"), *T, R.Nodes.Num());
	for (int32 I = 0; I < R.Nodes.Num(); ++I) { const FMCParseNode& N = R.Nodes[I]; UE_LOG(LogMCUnreal, Log, TEXT(" node[%d] start=%d end=%d kind=%d argType=%d nodeIndex=%d text='%s'"), I, N.Start, N.End, (int32)N.Kind, N.ArgTypeId, N.NodeIndex, *N.Text); } UE_LOG(LogMCUnreal, Log, TEXT(" stopPos=%d stopNode=%d"), R.StopPos, R.StopNode); if (R.bHasError) UE_LOG(LogMCUnreal, Log, TEXT(" error at %d: %s"), R.ErrorPos, *R.Error); for (int32 I = 0; I < R.Usage.Num(); ++I) UE_LOG(LogMCUnreal, Log, TEXT(" usage[%d]: %s"), I, *R.Usage[I]);
}));
}
