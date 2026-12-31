// MCGameScreens.h: every page that lies over the world, one at a time. A table says for each kind how it is drawn and where mouse and keys go; the way from one page to the next is decided here.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Gui/MCBlockForms.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCDialogScreen.h"
#include "Gui/MCDisconnectScreen.h"
#include "Gui/MCEnvAttributeScreen.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCGameRulesScreen.h"
#include "Gui/MCInBedScreen.h"
#include "Gui/MCKeyBindsScreen.h"
#include "Gui/MCLoadingScreens.h"
#include "Gui/MCOptionsScreens.h"
#include "Gui/MCPauseScreen.h"
#include "Gui/MCServerNotices.h"
#include "Gui/MCSocialScreen.h"
#include "Gui/MCStatsScreen.h"
#include "Gui/MCWinScreen.h"
#include "Gui/MCWorldOptionsScreen.h"

class UMCConnection;

struct FMCGameScreens
{
	enum class EKind : uint8 { None, Pause, Stats, InBed, Options, Social, WorldOptions, BlockForm, Dialog, Waiting, Win, GameRules, GameRulesDiscard, ConfirmLink, ConfirmCommand, Connect, LevelLoading, DebugOptions, EnvAttributes, Friends, Restrictions, ModPage, Num };
	EKind Kind = EKind::None; UMCConnection* Conn = nullptr; int32 OptGuiW = 427, OptGuiH = 240;                       // the size of the last picture

	// ---- the pages ----
	FMCPauseScreen Pause; FMCStatsScreen Stats; FMCInBedScreen InBed; FMCDisconnectScreen Disconnect; FMCOptionsScreens Options; FMCKeyBindsScreen KeyBinds; FMCSocialScreen Social; FMCWorldOptionsScreen WorldOptions; FMCRestrictionsScreen Restrictions;
	FMCGameRulesScreen GameRules; FMCConfirmScreen RulesDiscard, CmdConfirm; FMCConfirmLinkScreen LinkScreen; FMCLinkPage LinkPage; FMCPopupPage PopupPage; TSharedPtr<FMCBlockForm> Form; FMCDialogScreen Dialog; FMCWaitScreen Waiting; FMCWinScreen Win; FMCLevelLoadingScreen LevelLoad;

	// ---- what the server and the rest of the game say ----
	int32 WorldDifficulty = 2; bool WorldDifficultyLocked = false, bAdvFromPause = false, bWinOpen = false;
	bool bJoinFailed = false, bDisconnected = false;                                                                 // a join ended by itself: the menu shows why; the page about the end of the connection is open

	void Open(EKind K); void Close(); void CloseAttributes() { Return(UnderAttributes); } void OpenWin(); void FinishWin(); void OpenDemoIntro(); void OpenSocial(); void OpenRestrictions(); void OpenForm(const TSharedRef<FMCBlockForm>& F); void OpenMinecartCommand(UMCConnection* C, int32 Eid);
	void ShowDialog(FMCDialogData Dlg); void ClearDialog(); void GameRulesValues(const TMap<FString, FString>& FromServer);
	void OpenLinkConfirm(const FString& Url); void OpenLinkTrusted(const FString& Url, bool bPrivacy);                  // the first asks about a link that somebody else gave, the second about one of the game's own
	void OpenCommandConfirm(const FString& Command, const FString& MessageKey, bool bSignature, bool bCanOpenChatScreen, UMCConnection* Connection); // a click on a text wants to run a command
	void OpenLevelLoad(EMCLoadingReason Reason); void LevelLoadPacketsReceived(); bool FriendsClosed();                 // FriendsClosed: the list of friends has closed itself, back to what was under it

	void Draw(FMCGuiList& L, int32 W, int32 H, double Mx, double My); bool Click(double Mx, double My, int32 Button, bool bShift = false); void Drag(double Mx, double My, double DY = 0); void Release(); void Wheel(double Delta); bool Key(FKey Key, bool bShift, bool bCtrl); bool Char(TCHAR C);

private:
	friend struct FMCPageTable; double LastMx = 0, LastMy = 0; FString Clipboard;
	EKind UnderFriends = EKind::None, UnderLink = EKind::None, UnderDialog = EKind::None, UnderCommand = EKind::None, UnderAttributes = EKind::None; void Return(EKind Under) { Close(); if (Under != EKind::None) Open(Under); } // what comes back when a page closes
	struct { bool bBook = false, bChat = false; FString Text; } Asked; bool bWarnCleared = false;                        // what lay under the question about a command; the server took a dialog back while the warning about it was in front
	struct { bool bComes = false, bLand = false; double Until = 0, ReadyAt = -1; } Arrival; void TickArrival(double NowMs);

	void Escape(); void OpenRules(); void LeaveOptions(); void LeaveWorld(double Mx, double My); bool PausePressed(double Mx, double My, FMCPressSound& Sound); void OpenSocialOver(EKind Under); void DrawGone(FMCGuiList& L, int32 W, int32 H, double Mx, double My, double NowMs); bool ClickGone(double Mx, double My); void TellLoaded();
};
extern FMCGameScreens GMCGameScreens;
