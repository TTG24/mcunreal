// Q132: the game-side screens of the Gui screen stack — PauseScreen (CL/gui/screens/PauseScreen.java),
// StatsScreen (.../achievement/StatsScreen.java), InBedChatScreen (.../InBedChatScreen.java) and
// DisconnectedScreen (.../DisconnectedScreen.java), opened/closed by Gui.tick (CL/gui/Gui.java:99-127).
// One static instance GMCGameScreens; MCHud draws it and the controller routes input to it.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Gui/MCPauseScreen.h"
#include "Gui/MCStatsScreen.h"
#include "Gui/MCInBedScreen.h"
#include "Gui/MCDisconnectScreen.h"
#include "Gui/MCOptionsScreens.h"          // Q142: OptionsScreen opened from the pause menu (PauseScreen.java:152)
#include "Gui/MCKeyBindsScreen.h"          // Q142: KeyBindsScreen from ControlsScreen (ControlsScreen.java:46)
#include "Gui/MCSocialScreen.h"            // Q150: SocialInteractionsScreen, pause "other players" + the P key (Gui.java:388-398)
#include "Gui/MCWorldOptionsScreen.h"      // Q150: WorldOptionsScreen from the pause menu (PauseScreen.java:110-122)
#include "Gui/MCCommandBlockScreen.h"      // Q150: CommandBlockEditScreen via LocalPlayer.openCommandBlock (LP:637-643)
#include "Gui/MCStructureScreens.h"        // Q150: StructureBlockEditScreen / JigsawBlockEditScreen (LP:645-657)
#include "Gui/MCTestBlockScreens.h"        // Q200: TestBlockEditScreen / TestInstanceBlockEditScreen (m264 TestBlock.java:59-73, TestInstanceBlock.java:25-39)
#include "Gui/MCDialogScreen.h"            // Q150: DialogScreen / WaitingForResponseScreen / WarningScreen (ClientboundShowDialogPacket)
#include "Gui/MCWinScreen.h"               // Q150: WinScreen on the WIN_GAME game event (ClientPacketListener.java:1457-1461)
#include "Gui/MCGameRulesScreen.h"         // Q188: InWorldGameRulesScreen (IWGS) from the world options game rules button (WOS:216-224)
#include "Gui/MCConfirmScreens.h"          // Q188: ConfirmScreen for the in-world discard confirmation (IWGS:66-78)
#include "Gui/MCLoadingScreens.h"          // Q199: FMCLevelLoadingScreen + EMCLoadingReason (LevelLoadingScreen.java / LevelLoadTracker.java)
#include "Gui/MCDebugOptionsScreen.h"      // Q362b: GMCDebugOptionsScreen (DOSC), the F6 debug options screen (KeyboardHandler.java:259-271)
#include "Gui/MCServerNotices.h"           // FMCRestrictionsScreen, the restrictions button of the world options (WOS:284-290)
#include "Gui/MCFriendsExtra.h"            // FMCLinkPage: the trusted and the privacy link screen
#include "Gui/MCEnvAttributeScreen.h"      // Q393-f3: GMCEnvAttributeScreen (DEAOSS), the F3+5 environment attribute screen (KeyboardHandler.java:273-281)

class UMCConnection;
struct FNbtTag;

struct FMCGameScreens
{
	enum class EKind : uint8 { None, Pause, Stats, InBed, Options, Social, WorldOptions, CommandBlock, Structure, Jigsaw, Dialog, Waiting, Win, GameRules, GameRulesDiscard, ConfirmLink, ConfirmCommand, TestBlock, TestInstance, Connect, LevelLoading, DebugOptions, EnvAttributes, Friends, Restrictions }; // the setScreen values this card wires; DisconnectedScreen is bDisconnected (not a Gui screen while connected); GameRulesDiscard = the ConfirmScreen of IWGS:66-78; ConfirmLink = the ConfirmLinkScreen of clickUrlAction (Screen.java:360-378); ConfirmCommand = Q510 the ConfirmScreen of sendUnattendedCommand (ClientPacketListener.java:2508-2515,2519-2538); TestBlock/TestInstance = Q200 openTestBlock / openTestInstanceBlock; Connect/LevelLoading = Q199 ConnectScreen (ConnectScreen.java:26) and LevelLoadingScreen (LevelLoadingScreen.java:26); DebugOptions = Q362b DebugOptionsScreen (DOSC) from key.debug.debugOptions F6 (KeyboardHandler.java:259-271)
	EKind Kind;
	EKind EnvAttrPrevKind = EKind::None;      // Q393-f3: the screen the F3+5 environment attribute screen was opened over (KeyboardHandler.java KeyboardHandler.java:277
	FMCPauseScreen Pause;                   // PauseScreen (PS:99-175 layout)
	FMCStatsScreen Stats;                   // StatsScreen (StatsScreen.java:70-96)
	FMCInBedScreen InBed;                   // InBedChatScreen (IB:10-44)
	FMCDisconnectScreen Disconnect;         // DisconnectedScreen (DS:23-63), shown when the connection drops in play (ClientCommonPacketListenerImpl.java:382-383)
	FMCOptionsScreens Options;              // Q142: OptionsScreen (OptionsScreen.java:28-52); the KeyBinds page delegates to KeyBinds (KeyBindsScreen.java:39-49)
	FMCKeyBindsScreen KeyBinds;             // Q142: KeyBindsScreen while Options.Page == KeyBinds
	FMCSocialScreen Social;                 // Q150: SocialInteractionsScreen (SIS); opened from the pause PlayerReporting icon (PS:30,51,73) or the P key (Gui.java:388-398)
	FMCWorldOptionsScreen WorldOptions;     // Q150: WorldOptionsScreen (WOS); opened from the pause menu (PS:110-122)
	FMCGameRulesScreen GameRules;           // Q188: InWorldGameRulesScreen (IWGS), opened by the WOS game rules button (WOS:216-224)
	FMCConfirmScreen RulesDiscard;          // Q188: the discard-confirmation ConfirmScreen shown by IWGS.onClose (IWGS:66-78)
	FMCConfirmLinkScreen LinkScreen;        // Q187: the ConfirmLinkScreen of the dialog open_url action (Screen.java:366-372), trusted false (Screen.java:372)
	FMCPopupPage PopupPage;                 // while bOpen, Kind ConfirmLink shows this one: the demo introduction
	void OpenDemoIntro();                   // ClientPacketListener.openDemoIntroScreen (:1511-1542)
	FMCLinkPage LinkPage;                   // while bOpen, Kind ConfirmLink shows this one: ConfirmLinkScreen with trusted true, or PrivacyConfirmLinkScreen
	FMCRestrictionsScreen Restrictions;     // RestrictionsScreen opened from the world options
	EKind FriendsPrevKind = EKind::None;    // the backgroundScreen of the friends overlay (GMCMenuFriends): the pause menu or nothing
	EKind LinkPrevKind = EKind::None;       // the screen the open_url click came from: the callback's gui.setScreen(screen) (Screen.java:371); None = setScreen(null)
	FMCConfirmScreen CmdConfirm;            // Q510: the sendUnattendedCommand ConfirmScreen (ClientPacketListener.java:2519-2538)
	EKind CmdConfirmPrevKind = EKind::None; // the currentScreen the callback returns to (CPL:2520,2528-2530); None = setScreen(null)
	FString CmdConfirmChatText;             // the chat input while the screen lies over it, restored like gui.setScreen(currentScreen) (CPL:2529)
	bool CmdConfirmBookWasOpen = false;     // a book lies under the question: "no" shows it again, "yes" does not
	bool CmdConfirmChatWasOpen = false;     // GMCChatOpen when the screen opened: the restore reopens the chat with its text (MCMainMenu.cpp:2492-2496)
	FMCCommandBlockScreen CommandBlock;     // Q150: CommandBlockEditScreen (CBES) from CommandBlock.useWithoutItem (CommandBlock.java:117-124)
	FMCStructureBlockScreen StructureScreen; // Q150: StructureBlockEditScreen (SBES) from openStructureBlock (LP:645-650); Open returns by value
	FMCJigsawBlockScreen JigsawScreen;      // Q150: JigsawBlockEditScreen (JBES) from openJigsawBlock (LP:652-657); Open returns by value
	bool bStructureOpen = false, bJigsawOpen = false; // Open returns the screen by value; these track that Kind is open
	FMCStructureBlockScreen::EHit StructFocus = FMCStructureBlockScreen::EHit::None; // the focused widget, a box gets Char/Key (SBES:97-223)
	FMCJigsawBlockScreen::EHit JigsawFocus = FMCJigsawBlockScreen::EHit::None;      // same for JBES:96-124
	FMCTestBlockScreen TestBlockScreen;         // Q200: TestBlockEditScreen (TBES) from TestBlock.useWithoutItem (m264 TestBlock.java:59-73) -> openTestBlock; Open returns by value
	FMCTestInstanceBlockScreen TestInstanceScreen; // Q200: TestInstanceBlockEditScreen (TIBES) from TestInstanceBlock.useWithoutItem (m264 TestInstanceBlock.java:25-39) -> openTestInstanceBlock
	bool bTestBlockOpen = false, bTestInstanceOpen = false; // Open sets these; they track that the Kind is open, as bStructureOpen/bJigsawOpen do
	FString TestInstanceId; // IdEdit value at the last INIT/QUERY: idEdit's responder sends QUERY on a change (TIBES:62, 163-170)
	FMCDialogScreen Dialog;                 // Q150: DialogScreen (DS:35-264) from ClientboundShowDialogPacket (CCPLI.java:258-267)
	FMCMCWaitingScreen Waiting;             // Q150: WaitingForResponseScreen (WFR:11-84) after a WAIT_FOR_RESPONSE action (DS:165)
	FMCWarningScreen Warning;               // Q150: DialogScreen.WarningScreen (DS:232-263), the overlay while Dialog.bShowWarning
	FMCWinScreen Win;                       // Q150: WinScreen (WS) on WIN_GAME (CPL:1457-1461)
	bool bWinOpen = false;                  // the Win screen is the open screen
	int32 OptGuiW = 427, OptGuiH = 240;     // gui size from the last Draw: the Done rectangles in Click (OptionsScreen.java:79; KeyBindsScreen.java:39-49) and Structure/Jigsaw Hit (SBES:97-223)
	bool bAdvFromPause = false;             // AdvancementsScreen.lastScreen is the pause screen (PauseScreen.java:107)
	bool bJoinFailed = false;               // a join ended without the player leaving it: the menu shows the DisconnectedScreen (CS:108-114)
	bool bDisconnected = false;             // true while the DisconnectedScreen is the open screen
	int32 WorldDifficulty = 2;              // ClientPacketListener.difficulty default NORMAL (CPL:471); set by ClientboundChangeDifficultyPacket (CPL:1737-1740)
	bool WorldDifficultyLocked = false;     // the locked flag of the same packet (CPL:1737-1740)
	EKind DialogPrevKind = EKind::None;     // the dialog chain's previousScreen (CCPLI.java:269-296): None = setScreen(null) after a dialog close
	bool bDialogNeedsOpen = false;          // DialogScreen.Open needs the FMCGuiList (MCDialogLayout.cpp:49-55) — deferred to the first Draw after ShowDialog
	bool bDialogCleared = false;            // clearDialog while the DialogScreen is open: close to DialogPrevKind (CCPLI.java:309-310)
	bool bWarnCleared = false;              // clearDialog while the warning screen is open: its returnScreen becomes the dialog's previousScreen (CCPLI.java:303-308)
	double LastMx = 0.0, LastMy = 0.0;      // last mouse position, for Click/Wheel/Drag routing into the screens
	TArray<uint8> CmdOutBody;               // ServerboundSetCommandBlock/CommandMinecart packet body from CommandBlock Done/Key/Click (no packet id)
	FString CmdClipboard;                   // system clipboard for CommandBlock.Key (FPlatformApplicationMisc)
	UMCConnection* Conn = nullptr;          // minecraft.player.connection: REQUEST_STATS send + in-bed wake-up (wired by FMCHud::Tick like Chat.Conn, MCHud.cpp:562)
	// Q199: the level loading state between login/respawn and the first drawn terrain (LevelLoadTracker.java).
	FMCLevelLoadingScreen LevelLoad;        // the LevelLoadingScreen itself (LevelLoadingScreen.java:26-198), setScreen at CPL:1554
	bool bLevelLoadWaitingServer = false;   // WaitingForServer state (LLT:42-44)
	bool bLevelLoadWaitingChunks = false;   // WaitingForPlayerChunk state, entered on the first loading packet (LLT:56-60,130-135)
	bool bLevelLoadSectionReady = false;    // the playerSectionReady flag (LLT:93-97): P's first meshed chunks stand in for the compiled player section
	bool bLevelLoadReady = false;           // ClientLevelReady state reached (LLT:115-117)
	int64 LevelLoadTimeoutMs = 0;           // timeoutAfter = start + CLIENT_WAIT_TIMEOUT_MS 30 s (LLT:22,43)
	int64 LevelLoadReadyAtMs = 0;           // ClientLevelReady readyAt = Util.getMillis() (LLT:116)
	void OpenLevelLoad(EMCLoadingReason Reason);   // startWaitingForNewLevel (ClientPacketListener.java:1544-1556)
	void LevelLoadPacketsReceived();               // loadingPacketsReceived (LLT:56-60) on game event 13 LEVEL_CHUNKS_LOAD_START (CPL:1506-1507)
	void TickLevelLoad(double NowMs);              // tickClientLoad (CPL:2588-2592) + the tracker ticks (LLT:46-50,115-126)

	void Open(EKind K);
	void GameRulesValues(const TMap<FString,FString>& FromServer); // onGameRuleValuesUpdated (IWGS:88-107): forwarded to GameRules only while it is the open screen
	void Close();
	void OpenSocial();                      // Gui.java:388-398 keyOtherPlayers from nowhere: backgroundScreen = null, onClose -> setScreen(null)
	void OpenLinkConfirm(const FString& Url); // clickUrlAction (Screen.java:360-378): chatLinks check, ConfirmLinkScreen trusted false, yes -> LaunchURL then back
	void OpenLinkTrusted(const FString& Url, bool bPrivacy); // ConfirmLinkScreen.confirmLinkNow(this, uri) with trusted true, or PrivacyConfirmLinkScreen.confirmLinkNow; both come back to this screen and ask whatever the chat link options say
	void OpenRestrictions();                // WOS:284-290
	bool FriendsClosed();                   // the friends overlay has closed itself: back to the screen it lay over
	void OpenCommandConfirm(const FString& Command, const FString& MessageKey, bool bSignature, bool bCanOpenChatScreen, UMCConnection* Connection); // Q510: openSendConfirmationWindow (ClientPacketListener.java:2519-2538): title, the yellow-command message, the yes button of the case (run_command / suggest_command / chat.copy, CPL:2540-2558) and its callback
	void SendStructure(int32 U);            // ServerboundSetStructureBlockPacket with the EMCStructureUpdate U (SSB:93-127), id GameProtocols.java:129
	void SendJigsaw(int32 Mask);            // bitmask: 1 = ServerboundSetJigsawBlockPacket (SJB:55-64), 2 = ServerboundJigsawGeneratePacket (SJG:29-33)
	void OpenTestBlock(const FNbtTag& Nbt, const FIntVector& Pos);   // Q200: openTestBlock — TestBlock.java:66-71
	void OpenMinecartCommand(UMCConnection* C, int32 Eid); // LocalPlayer.openMinecartCommandBlock (:633-635): command and last output from the cart's synched data
	void OpenTestInstance(const FNbtTag& Nbt, const FIntVector& Pos); // Q200: openTestInstanceBlock + init's updateTestInfo(true) sends INIT (TIBES:111,163-164)
	void SendTestBlock();                   // ServerboundSetTestBlockPacket with the Mode and the MessageEdit value (SSBT:12-20), id GameProtocols.java:130
	void SendTestInstance(int32 Action);    // ServerboundTestInstanceBlockActionPacket sendToServer (TIBES:177-186), id GameProtocols.java:134
	void TestInstanceStatus(const FMCRichText& Status, bool bHasSize, int32 SX, int32 SY, int32 SZ); // ClientboundTestInstanceBlockStatus (c264 ClientPacketListener.java:2326-2331) -> TIBES.setStatus (:188-201)
	void Draw(FMCGuiList& L, int32 W, int32 H, double Mx, double My);
	bool Click(double Mx, double My, int32 Button, bool bShift = false); // bShift: the modifiers of the mouse event (Screen.java:127-131); CommandBlock/Dialog/WorldOptions pass it on
	void Drag(double Mx, double My, double DY = 0.0); // Q142: DY = mouse drag delta for the options/keybinds scroll bar (AbstractScrollArea.java:38-55)
	void Release();
	void Wheel(double Delta);
	void SyncOpFocus(); // the edit boxes of the structure, jigsaw and test block screens get their focus flag from the focused widget
	bool Key(FKey Key, bool bShift, bool bCtrl);
	bool Char(TCHAR C);                     // charTyped: CommandBlock.Char / Dialog.Char / Social.Char
	void ShowDialog(struct FMCMCServerDialog Dlg); // CCPLI.showDialog (ClientCommonPacketListenerImpl.java:269-296); by value: FMCMCServerDialog holds FNbtTag (move-only)
	void ClearDialog();                     // CCPLI.clearDialog (:303-311)
	void OpenWin();                         // CPL:1457-1461
	void FinishWin();                       // respawn: PERFORM_RESPAWN client command + setScreen(null) (CPL:1458-1460; WS:122-128)
};
extern FMCGameScreens GMCGameScreens;