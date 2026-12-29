// Q144: WorldOptionsScreen for a player ON A SERVER (singleplayerServer == null, WorldOptionsScreen.java:135,140), ported from S/c264/net/minecraft/client/gui/screens/WorldOptionsScreen.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h" // Q379: the LAN portEdit field (WOS:113,314-323)
#include "Gui/MCTooltip.h" // Q379: MCLang for the portEdit hint in Open (MCTooltip.h:28)

// Q379: HttpUtil.getAvailablePort / isPortAvailable (m264 util/HttpUtil.java:199-217), defined in MCWorldOptionsScreen.cpp outside any
// anonymous namespace: bind a ServerSocket(0) and read the assigned port, bind failure -> 25564; available = in 0..65535 and binds to it.
int32 MCWO_AvailablePort();
bool MCWO_IsPortAvailable(int32 Port);
const TCHAR* MCWO_ModeName(int32 GameType); // GameType.getName

struct FMCWorldOptionsScreen
{
	// init (WOS:133-174): wanted/initial difficulty and lock come from the level (WOS:662-663,670-671,732-734). The two game mode buttons only exist in
	// the singleplayer host branch (WOS:185-208): GameModeIn = getPersonalGameMode, DefaultModeIn = worldData.getGameType.
	// Q379: bHostIn = singleplayerServer != null (WOS:140-142); the scope/port/commands inits are the IntegratedServer defaults
	// (IntegratedServer.java:70-72: scope OFF, guest commands false, force game mode true) and getPort() (:440); bAllowCmdIn =
	// worldData.isAllowCommands() (WOS:206-207), whose LevelSettings default is gameType == CREATIVE (m264 LevelSettings.java:17).
	void Open(int32 Difficulty, bool bLocked, int32 GameModeIn, int32 PermissionLevelIn, bool bHardcoreIn, bool bHostIn, bool bLanIn, int32 PortIn, bool bAllowCmdIn, bool bGuestCmdIn, bool bForceGmIn, int32 DefaultModeIn = 0)
	{
		Diff = InitDiff = Difficulty;
		bLock = bInitLock = bLocked;
		WantedPersonal = InitPersonal = FMath::Clamp(GameModeIn, 0, 3); WantedDefault = InitDefault = FMath::Clamp(DefaultModeIn, 0, 3); // WOS:186-201
		PermLevel = PermissionLevelIn;
		bHardcore = bHardcoreIn;
		bPopup = false;
		bClosed = false;
		bHost = bHostIn;
		bWantedLan = bInitialLan = bLanIn;                       // wanted/initialMultiplayerScope (WOS:297-298)
		Port = MCWO_AvailablePort();                             // port = HttpUtil.getAvailablePort() (WOS:111)
		InitialPort = 0;                                         // initialPort int default (WOS:114)
		if (bLanIn) { Port = PortIn; InitialPort = Port; }       // WOS:309-312: initial scope LAN -> server.getPort()
		bPortValid = true;                                       // portValid (WOS:112)
		bAllowCmd = bInitialAllowCmd = bAllowCmdIn;               // wantedAllowCommands = initialAllowCommands (WOS:206-207)
		bWantedGuest = bInitialGuest = bGuestCmdIn;              // WOS:327-328
		bWantedForce = bInitialForce = bForceGmIn;               // WOS:336-337
		// portEdit (WOS:314-323): EditBox(font, PORT_INFO_TEXT) = 150x20 (EditBox.java:65-67), hint = lanServer.port (WOS:88); no initial focus.
		PortEdit = FMCEditBox();
		PortEdit.W = 150;
		PortEdit.H = 20;
		PortEdit.Hint = MCLang(TEXT("lanServer.port"));
		PortEdit.Value = bLanIn ? FString::FromInt(Port) : FString(); // setValue(String.valueOf(port)) when the initial scope is LAN (WOS:321-323)
		PortLastValue = PortEdit.Value;
		PortTooltip = MCLang(TEXT("lanServer.port"));            // setTooltip(PORT_INFO_TEXT) (WOS:320); setPortError replaces it on errors (:640-646)
		// setPortError's colour port (WOS:638-647): invalid = -2142128 (0xFFD50450), valid = the EditBox default -2039584 (MCEditBox.cpp:8).
		PortEdit.Formatters.Add([this](const FString& T, int32) -> FMCRichText
		{
			if (bPortValid) return FMCRichText(); // empty FMCRichText = Java null, try the next formatter (MCEditBox.h:21)
			FMCTextRun R; R.Text = T; R.bHasColor = true; R.Color = 0xD50450;
			FMCRichText Out; Out.Add(R);
			return Out;
		});
		UpdateGuestAccess(); // WOS:346: sets the wanted value, tooltip and active state of both guest and force buttons
	}
	void DefaultGameModeChanged(int32 Mode) { if (bHost) WantedDefault = InitDefault = FMath::Clamp(Mode, 0, 3); } // onDefaultGameModeChanged (WOS:540-545): /defaultgamemode while this screen is open
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool PortFocused() const { return PortEdit.bFocused; }
	bool Click(int32 Mx, int32 My, bool bShift);   // mouseClicked walks the renderables in visitWidgets order (WOS:172; Screen.java:127-131)
	void Wheel(int32 Mx, int32 My, double ScrollY); // mouseScrolled: the container scrolls when scrollable (AbstractScrollArea.java:28-35), else the difficulty CycleButton under the mouse cycles (AbstractCycleButton.java:82-90)
	void Drag(int32 Mx, int32 My, double dY);       // mouseDragged while the scroll bar is grabbed (AbstractScrollArea.java:38-55)
	void Tab(bool bForward);                        // tab navigation (Screen.java:144-145); Container.setFocused scrolls the focused widget into view (ScrollableLayout.java:241-255)
	bool bClosed = false;                           // setScreen(lastScreen) after apply or cancel (WOS:156,163,171; onClose WOS:480-482)
	bool bScrolling = false;                        // scrolling (AbstractScrollArea.java:18): set by updateScrolling (:70-73) when a click lands on the scroll bar; public like the sibling screens' bScrolling (MCDebugOptionsScreen.h:61) so FMCGameScreens::Release can clear it (AbstractScrollArea.onRelease :57-59)
	// Server-bound things, named after the packets Java sends:
	TFunction<void(int32)> OnDifficulty;                          // applyChanges(null): ServerboundChangeDifficultyPacket(wanted) (WOS:402-404)
	TFunction<void(bool)> OnLock;                                 // applyChanges(null): ServerboundLockDifficultyPacket(true) (WOS:406-408)
	TFunction<void(const FString&)> OnCommand;                    // gameRules opens InWorldGameRulesScreen whose edits go out as ServerboundSetGameRulePacket (WOS:217-221; InWorldGameRulesScreen.java:16); restrictions opens RestrictionsScreen (chat commands, WOS:285-289)
	// Q379 host-only applyChanges setters (WOS:414-438), wired in MCGameScreens.cpp to the own server (Net/MCOwnServer.h). With -mcpaper they go through its console and the guest setter
	// stays null with an inactive row.
	TFunction<void(bool)> OnGuestAccess;                          // singleplayerServer.setGuestCommandAccess(wanted) (WOS:431-433)
	TFunction<void(bool)> OnForceGameMode;                        // singleplayerServer.setForceGameMode(wanted) (WOS:419-421)
	TFunction<void(bool, int32)> OnLanScope;                      // changeMultiplayerScope (WOS:435-437,567-577): unpublish, then publish when wanted != OFF (:579-588)
	// Q437b: setWorldAllowCommands(wanted) (WOS:415-417) on Apply when wanted != initial; wired in MCGameScreens.cpp to the
	// mcunreal_allow_commands.txt sidecar (MCWorld_SetAllowCommands) plus the own server's setWorldAllowCommands.
	TFunction<void(bool)> OnAllowCommands;
	TFunction<void(int32)> OnDefaultGameMode;                     // singleplayerServer.setWorldGameType(wanted) (WOS:423-425)
	TFunction<void(int32)> OnPersonalGameMode;                    // singleplayerServer.setPersonalGameType(wanted) (WOS:427-429)
	TFunction<void()> OnApplied;                                  // every setter of this apply has run: the owner sends its console commands in this order
private:
	bool HasChanges() const // hasChanges (WOS:397-399) = hasSettingsChanges (:551-561) && (!portIsRequired (:547-549) || portValid)
	{
		if (bHost && bWantedLan && !bPortValid) return false;
		return Diff != InitDiff || bLock != bInitLock || (bHost && (WantedDefault != InitDefault || WantedPersonal != InitPersonal // without the host buttons those values stay null and equal
			|| bAllowCmd != bInitialAllowCmd || bWantedLan != bInitialLan || bWantedGuest != bInitialGuest || bWantedForce != bInitialForce || LanPortChanged()));
	}
	bool LanPortChanged() const { return bHost && bWantedLan && bInitialLan && Port != InitialPort; } // lanPortChanged (WOS:563-565)
	bool DiffActive() const { return (PermLevel >= 2 || bHost) && !bInitLock; } // updateDifficultyButtonsState (WOS:704-730): gamemaster or the owner of the world, and the level itself neither locked nor hardcore
	void ApplyChanges();                                          // applyChanges(null) (WOS:401-412); the singleplayerServer block (:414-438) runs when bHost
	void UpdateGuestAccess();                                     // updateGuestCommandAccessButton (WOS:349-370), ends with updateForceGameModeButton (:368)
	void UpdateForceGameMode();                                   // updateForceGameModeButton (WOS:372-395)
	void UpdateModes(); void CycleMode(int32 Which, int32 Step); int32 ModeAt(int32 Mx, int32 My) const; // 0 the default, 1 the personal game mode button
	void UpdatePortControls();                                    // updatePortControlsState (WOS:596-612)
	FString TryParsePort(const FString& Value);                   // tryParsePort (WOS:614-636): the error lang key, "" = null
	void SetPortError(const FString& ErrorKey);                   // setPortError (WOS:638-647)
	void PortResponder();                                         // the portEdit responder (WOS:315-319)
	void PortSync();                                              // EditBox.setValue fires the responder only on change (EditBox.java:119-124)
	int32 Diff = 0, InitDiff = 0;                                 // wanted/initial difficulty (WOS:662-663)
	bool bLock = false, bInitLock = false;                        // wanted/initial difficulty lock (WOS:670-671)
	int32 WantedDefault = 0, InitDefault = 0, WantedPersonal = 0, InitPersonal = 0; // wanted/initial default and personal game mode, GameType ids (WOS:186-195)
	int32 PermLevel = 0;                                          // player permission level 0..4 (PermissionLevel.java:11-15)
	bool bHardcore = false;                                       // stored: level data, only reachable through the bLock branch on a server (WOS:712-719,732-734)
	bool bPopup = false;                                          // lock changed: the apply button opens the PopupScreen confirmation (WOS:147-160)
	// Q379 multiplayer state (WOS:109-120,297-345):
	bool bHost = false;                                           // singleplayerServer != null (WOS:140-142): the multiplayer grid exists
	bool bWantedLan = false, bInitialLan = false;                 // wanted/initialMultiplayerScope == LAN (WOS:297-298)
	int32 Port = 0, InitialPort = 0;                              // port (WOS:111,310) and initialPort (WOS:114,311)
	bool bPortValid = true;                                       // portValid (WOS:112,639)
	bool bAllowCmd = false, bInitialAllowCmd = false;             // wanted/initialAllowCommands (WOS:206-207); Q437b: the host row (WOS:208,244-266) cycles wanted, Apply stores it (WOS:415-417)
	bool bWantedGuest = false, bInitialGuest = false;             // wanted/initialGuestCommandAccess (WOS:327-328)
	bool bWantedForce = false, bInitialForce = false;             // wanted/initialForceGameMode (WOS:336-337)
	bool bGuestActive = false, bForceActive = false;              // active states from updateGuestCommandAccessButton (:367) / updateForceGameModeButton (:393)
	FString GuestTipKey, ForceTipKey;                             // the tooltip lang keys set by the two update methods (:354-362,377-388)
	FString PortTooltip;                                          // the port box tooltip text: PORT_INFO_TEXT or the resolved error (WOS:320,640-646)
	FMCEditBox PortEdit;                                          // portEdit (WOS:113,314)
	FString PortLastValue;                                        // the value the responder last saw, so Key/Char edits can fire it like setValue does
	// Layout cache from Draw, so Click/Wheel see the same geometry:
	int32 ScreenW = 0, ScreenH = 0;
	int32 GridX = 0, GridY = 41, ColWidth = 150;                  // grid origin and column width (WOS:453; GridLayout.java:46-51,87)
	int32 MpGridX = 0, MpColW = 150;                              // Q379: the multiplayer grid origin and column width (WOS:293-296)
	int32 PopYesX = 0, PopNoX = 0, PopBtnY = 0, PopBtnW = 104;    // popup button row (PopupScreen.java:78-89)
	// Q406 scroll state: repositionElements pins the container's min/max height to layout.getContentHeight (WOS:450-451), so vanilla maxScrollAmount
	// stays 0 and the host's 218px content hangs over the footer at GuiH 240; this port clips the container at GuiH - 33 and scrolls inside the
	// GuiH - 66 visible area between header and footer.
	double ScrollAmount = 0.0;                                    // scrollAmount (AbstractScrollArea.java:17), a double moved by the wheel/drag and clamped 0..maxScrollAmount (:66-68)
	int32 TabFocus = -1;                                          // index into TabRects of the Tab-focused widget, -1 = none (handleTabNavigation, ContainerEventHandler.java:148-176)
	int32 ScrollContX = 0, ScrollContW = 0;                       // the container x/width cached from Draw, so Click can grab the scroll bar
	int32 TabRects[15][4] = {};                                   // x,y,w,h of the focusable widgets in visitWidgets order (WOS:172): filled by Draw; host = 13 content widgets + 2 footer
	int32 ModeRows() const { return bHost ? 48 : 0; }             // the two game mode rows of the host, 20 + rowSpacing 4 each (WOS:188-203)
	bool ModesActive() const { return !bHardcore && bAllowCmd; }  // updateButton (WOS:268-282) with wantedAllowCommands
	int32 ContentH() const { return bHost ? 218 : 81; }           // layout.getContentHeight (WOS:136-142): host = general cell 129 (the two game mode rows 48, padding 16 + header 17 + 4 + 20 + 4 + 20; the Q437b allow-commands button joins the difficulty row, WOS:208,211, so the row count is unchanged) + spacing 8 + mp cell 105 (grid 89 + padding 16), server = 81
	int32 MaxScroll() const { return FMath::Max(0, ContentH() - (ScreenH - 66)); } // maxScrollAmount = contentHeight - height (AbstractScrollArea.java:83-85), height = the GuiH - 66 visible area
	int32 ScrollerHeight() const { const int32 ContH = ScreenH - 66; return FMath::Clamp((int32)((float)(ContH * ContH) / ContentH()), 32, FMath::Max(ContH - 8, 32)); } // scrollerHeight (AbstractScrollArea.java:99-103); the (int) cast truncates
	void SetScrollAmount(double V) { ScrollAmount = FMath::Clamp(V, 0.0, (double)MaxScroll()); } // setScrollAmount clamps to 0..maxScrollAmount (AbstractScrollArea.java:66-68)
};