// MCGameScreens.h: every page that lies over the world, one at a time: it draws the one that is open and gives it mouse and keys.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Gui/MCPauseScreen.h"
#include "Gui/MCStatsScreen.h"
#include "Gui/MCInBedScreen.h"
#include "Gui/MCDisconnectScreen.h"
#include "Gui/MCOptionsScreens.h"
#include "Gui/MCKeyBindsScreen.h"
#include "Gui/MCSocialScreen.h"
#include "Gui/MCWorldOptionsScreen.h"
#include "Gui/MCBlockForms.h"
#include "Gui/MCDialogScreen.h"
#include "Gui/MCWinScreen.h"
#include "Gui/MCGameRulesScreen.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCLoadingScreens.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCServerNotices.h"           // FMCRestrictionsScreen, the restrictions button of the world options (WOS:284-290)
#include "Gui/MCFriendsExtra.h"            // FMCLinkPage: the trusted and the privacy link screen
#include "Gui/MCEnvAttributeScreen.h"

class UMCConnection;
struct FNbtTag;

struct FMCGameScreens
{
	enum class EKind : uint8 { None, Pause, Stats, InBed, Options, Social, WorldOptions, BlockForm, Dialog, Waiting, Win, GameRules, GameRulesDiscard, ConfirmLink, ConfirmCommand, Connect, LevelLoading, DebugOptions, EnvAttributes, Friends, Restrictions };
	EKind Kind;
	EKind EnvAttrPrevKind = EKind::None;
	FMCPauseScreen Pause;                   // PauseScreen (PS:99-175 layout)
	FMCStatsScreen Stats;
	FMCInBedScreen InBed;                   // InBedChatScreen (IB:10-44)
	FMCDisconnectScreen Disconnect;
	FMCOptionsScreens Options;
	FMCKeyBindsScreen KeyBinds;
	FMCSocialScreen Social;
	FMCWorldOptionsScreen WorldOptions;
	FMCGameRulesScreen GameRules;
	FMCConfirmScreen RulesDiscard;
	FMCConfirmLinkScreen LinkScreen;
	FMCPopupPage PopupPage;                 // while bOpen, Kind ConfirmLink shows this one: the demo introduction
	void OpenDemoIntro();
	FMCLinkPage LinkPage;                   // while bOpen, Kind ConfirmLink shows this one: ConfirmLinkScreen with trusted true, or PrivacyConfirmLinkScreen
	FMCRestrictionsScreen Restrictions;     // RestrictionsScreen opened from the world options
	EKind FriendsPrevKind = EKind::None;    // the backgroundScreen of the friends overlay (GMCMenuFriends): the pause menu or nothing
	EKind LinkPrevKind = EKind::None;
	FMCConfirmScreen CmdConfirm;
	EKind CmdConfirmPrevKind = EKind::None; // the currentScreen the callback returns to (CPL:2520,2528-2530); None = setScreen(null)
	FString CmdConfirmChatText;             // the chat input while the screen lies over it, restored like gui.setScreen(currentScreen) (CPL:2529)
	bool CmdConfirmBookWasOpen = false;     // a book lies under the question: "no" shows it again, "yes" does not
	bool CmdConfirmChatWasOpen = false;     // GMCChatOpen when the screen opened: the restore reopens the chat with its text (MCMainMenu.cpp:2492-2496)
	TSharedPtr<FMCBlockForm> Form; void OpenForm(const TSharedRef<FMCBlockForm>& F); // blocks that operators set up
	FMCDialogScreen Dialog;
	FMCWaitScreen Waiting;
	FMCWinScreen Win;
	bool bWinOpen = false;                  // the Win screen is the open screen
	int32 OptGuiW = 427, OptGuiH = 240;
	bool bAdvFromPause = false;
	bool bJoinFailed = false;               // a join ended without the player leaving it: the menu shows the DisconnectedScreen (CS:108-114)
	bool bDisconnected = false;             // true while the DisconnectedScreen is the open screen
	int32 WorldDifficulty = 2;
	bool WorldDifficultyLocked = false;     // the locked flag of the same packet (CPL:1737-1740)
	EKind DialogPrevKind = EKind::None;
	bool bDialogCleared = false;
	bool bWarnCleared = false;
	double LastMx = 0.0, LastMy = 0.0;      // last mouse position, for Click/Wheel/Drag routing into the screens
	FString CmdClipboard;                   // system clipboard for CommandBlock.Key (FPlatformApplicationMisc)
	UMCConnection* Conn = nullptr;          // minecraft.player.connection: REQUEST_STATS send + in-bed wake-up (wired by FMCHud::Tick like Chat.Conn, MCHud.cpp:562)
	FMCLevelLoadingScreen LevelLoad;
	bool bLevelLoadWaitingServer = false;   // WaitingForServer state (LLT:42-44)
	bool bLevelLoadWaitingChunks = false;   // WaitingForPlayerChunk state, entered on the first loading packet (LLT:56-60,130-135)
	bool bLevelLoadSectionReady = false;    // the playerSectionReady flag (LLT:93-97): P's first meshed chunks stand in for the compiled player section
	bool bLevelLoadReady = false;           // ClientLevelReady state reached (LLT:115-117)
	int64 LevelLoadTimeoutMs = 0;           // timeoutAfter = start + CLIENT_WAIT_TIMEOUT_MS 30 s (LLT:22,43)
	int64 LevelLoadReadyAtMs = 0;
	void OpenLevelLoad(EMCLoadingReason Reason);
	void LevelLoadPacketsReceived();               // loadingPacketsReceived (LLT:56-60) on game event 13 LEVEL_CHUNKS_LOAD_START (CPL:1506-1507)
	void TickLevelLoad(double NowMs);              // tickClientLoad (CPL:2588-2592) + the tracker ticks (LLT:46-50,115-126)

	void Open(EKind K);
	void GameRulesValues(const TMap<FString,FString>& FromServer); // onGameRuleValuesUpdated (IWGS:88-107): forwarded to GameRules only while it is the open screen
	void Close();
	void OpenSocial();
	void OpenLinkConfirm(const FString& Url);
	void OpenLinkTrusted(const FString& Url, bool bPrivacy);
	void OpenRestrictions();                // WOS:284-290
	bool FriendsClosed();                   // the friends overlay has closed itself: back to the screen it lay over
	void OpenCommandConfirm(const FString& Command, const FString& MessageKey, bool bSignature, bool bCanOpenChatScreen, UMCConnection* Connection);
	void OpenMinecartCommand(UMCConnection* C, int32 Eid);
	void Draw(FMCGuiList& L, int32 W, int32 H, double Mx, double My);
	bool Click(double Mx, double My, int32 Button, bool bShift = false);
	void Drag(double Mx, double My, double DY = 0.0);
	void Release();
	void Wheel(double Delta);
	bool Key(FKey Key, bool bShift, bool bCtrl);
	bool Char(TCHAR C);                     // charTyped: CommandBlock.Char / Dialog.Char / Social.Char
	void ShowDialog(FMCDialogData Dlg);
	void ClearDialog();
	void OpenWin();                         // CPL:1457-1461
	void FinishWin();                       // respawn: PERFORM_RESPAWN client command + setScreen(null) (CPL:1458-1460; WS:122-128)
};
extern FMCGameScreens GMCGameScreens;