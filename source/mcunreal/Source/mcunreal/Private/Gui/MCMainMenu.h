// MCMainMenu.h — P6M (TASK-P6M): main menu / server list / direct connect / bundled server boot.
//
// Screens (JOB 1): vanilla TitleScreen layout (c264/net/minecraft/client/gui/screens/
// TitleScreen.java:117-165: spacing 24, topPos = height/4+48, Singleplayer/Multiplayer/Realms
// 200x20 at width/2-100, icon row, Options 98x20 at width/2-100 + Quit 98x20 at width/2+2 after
// topPos += 48, version text at (2, height-10) :370). Background = block/dirt tile 4x4 repeat
// (panorama sprites are 1x1 placeholders in the 26.4 jar — TASK-P6M allowance).
//
// Server list screen (JOB 2): JoinMultiplayerScreen.java:29-31 (header 33, footer 60, top row
// buttons width 100 :69-82 Join/Direct Connection/Add Server, bottom row width 74 :83-106
// Edit/Delete/Refresh/Back, spacing 4 :65-68) + ServerSelectionList entry layout (:325 name at
// contentX+32+3/contentY+1 white, :329-330 MOTD <= 2 lines at contentY+12+9i color -8355712,
// :350-352 status icon 10x8 at contentRight-15, :359-361 status text right-aligned before it,
// :69-70 CANT_RESOLVE/CANT_CONNECT red -65536 as MOTD). Entry height 36 (:63 JoinMultiplayer).
//
// Ping (JOB 2): Net/MCServerPinger.h FMCServerPinger — exact 26.4 SLS (Handshake intent 1 ->
// Status Request -> JSON -> latency ping); Q204: Net/MCPing.h FMCLegacyPinger is the
// LegacyServerPinger.java fallback for pre-1.7 servers. Persisted list: Saved/MCServerList.ini.
//
// The own worlds run on Minecraft's own server code (tools/ownserver, Net/MCOwnServer.h). What follows is the Paper fallback, -mcpaper:
// Bundled server (JOB 3): copies paper-26.4.jar from the read-only reference dir into
// Saved/BundledServer/, writes eula.txt + server.properties (online-mode=false, port 25600),
// spawns the JDK 25 java with stdout/stderr piped, polls for "Done (" in stdout, connects
// :25600. Kill on quit (stdin "stop", fallback taskkill /F /T).
//
// Chat input (JOB 4): T opens the vanilla-style edit line (GMCChatInput); the widget's Slate
// leaf takes keyboard focus; Enter submits (SendChat / SendChatCommand for '/'), Esc closes.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gui/MCOptionsScreens.h"   // Q142: the title screen's OptionsScreen (TitleScreen.java:149)
#include "Gui/MCKeyBindsScreen.h"   // Q142: KeyBindsScreen from ControlsScreen (ControlsScreen.java:46)
#include "Gui/MCTitleScreen.h"      // Q168: FMCTitleScreen (TitleScreen.java port)
#include "Gui/MCServerListScreen.h" // Q168: FMCServerListScreen (JoinMultiplayerScreen.java port)
#include "Gui/MCWorldListScreen.h"  // Q177: FMCWorldListScreen (SelectWorldScreen.java port)
#include "Gui/MCCreateWorldScreen.h" // Q197: FMCCreateWorldScreen (CreateWorldScreen.java port)
#include "Gui/MCEditWorldScreen.h"   // Q198: FMCEditWorldScreen + FMCBackupConfirmScreen (EditWorldScreen.java port)
#include "Gui/MCConfirmScreens.h"    // Q198: FMCConfirmScreen for the world delete question (ConfirmScreen.java)
#include "Gui/MCGameRulesScreen.h"   // Q197: FMCGameRulesScreen as the WorldCreationGameRulesScreen overlay (CreateWorldScreen.java:720-731)
#include "Gui/MCFlatWorldScreens.h"  // Q218: FMCFlatWorldScreen / FMCFlatPresetScreen (CreateFlatWorldScreen.java / PresetFlatWorldScreen.java)
#include "Gui/MCBuffetWorldScreen.h" // Q218: FMCBuffetWorldScreen (CreateBuffetWorldScreen.java)
#include "Gui/MCExperimentsScreen.h" // Q218: FMCExperimentsScreen + FMCExpPack (ExperimentsScreen.java)
#include "Gui/MCServerForms.h"      // Q168: FMCManageServerScreen / FMCDirectJoinScreen / FMCDeleteConfirm
#include "Gui/MCServerNotices.h"    // Q189: FMCMultiplayerWarning (SafetyScreen.java) / FMCCodeOfConductScreen (CodeOfConductScreen.java)
#include "Gui/MCDisconnectScreen.h" // Q214: FMCDisconnectScreen (DisconnectedScreen.java) for failed menu-side joins
#include "Gui/MCFriendsScreen.h"   // Q227: FMCFriendsScreen (FriendsOverlayScreen.java port), opened by the title Friends button
#include "Net/MCServerPinger.h"     // Q168: FMCServerPinger (ServerStatusPinger.java port)
#include "Net/MCPing.h"             // Q204: FMCLegacyPinger (LegacyServerPinger.java port)
#include "Gui/MCLoadingOverlay.h"   // Q234: FMCLoadingOverlay (LoadingOverlay.java port) + FMCGuiList, drawn over the first title page
#include "Gui/MCErrorScreens.h"     // Q276: FMCErrorScreen / FMCDatapackLoadFailureScreen / FMCOutOfMemoryScreen / FMCAccessibilityOnboardingScreen
#include "MCMainMenu.generated.h"

class UMCConnection;
class UTexture2D;

void MCMenu_Dragged(double Mx, double My, double DX, double DY); // the left button is held over the menu, every frame, GUI pixels
void MCMenu_Released(double Mx, double My);
bool MCMenu_WantsKeys(); // a page of the menu is open, so its key widget needs the keyboard focus (MCMenu_TestKey calls it directly)
bool MCMenu_Wheel(double ScrollY); // the wheel over any page that is not in a world (ScrollY as MouseHandler.java:168-169 scales it); false: in a world
UENUM()
enum class EMCMenuScreen : uint8
{
	Title,
	ServerList,
	WorldList, // Q177: SelectWorldScreen page opened by the Singleplayer button
	CreateWorld, // Q197: CreateWorldScreen page opened by the world list Create and by Singleplayer with no worlds (WorldSelectionList.java:170-176)
	EditWorld, // Q198: EditWorldScreen page opened by the world list Edit (WorldSelectionList.java:670-703)
};

// Q197: create world screen values passed to MCMenu_StartSingleplayer for a new world.
// Defaults equal what was written before Q197, so joining an existing world stays as it is.
struct FMCWorldProps
{
	FString LevelName;            // new world folder; empty = GMCMenuJoinFolder else "world" (today's rule)
	FString LevelSeed;            // trimmed seed text; empty = today's level-seed=
	FString GameMode;             // survival/hardcore/creative/spectator (WorldCreationUiState.java:292-311); empty = omitted
	FString Difficulty;           // 0 peaceful .. 3 hard (Difficulty.java:11-14); empty = omitted
	FString Hardcore;             // "true"/"false" (CreateWorldScreen.java:358); empty = omitted
	FString GenerateStructures;   // "true"/"false" (CreateWorldScreen.java:360 options().generateStructures()); empty = omitted
	FString LevelType;            // minecraft:normal/flat/large_biomes/amplified/single_biome_surface; empty = omitted
	FString GeneratorSettings;    // Q218: the full "generator-settings={...}" line of the flat world (DedicatedServerProperties.java:145); empty = omitted
	FString InitialEnabledPacks;  // Q218: the enabled experiment pack ids joined "," (DedicatedServerProperties.java:156-159); empty = omitted
	bool bBonusChest = false;     // options().generateBonusChest(): the server's --bonusChest
	bool bSafeMode = false;       // openWorldLoadLevelStem(..., safeMode = true): the server's --safeMode, only the vanilla data pack
	FString DisplayName;          // LevelSettings.levelName, for the quick play log; empty = the folder
};

// One server-list entry (ServerData replica: c264 .../multiplayer/ServerData.java name/ip/motd/status).
struct FMCServerEntry
{
	FString Name;
	FString Host;      // "ip" or "ip:port"
	int32 Port = 25577;
	FString Motd;      // §-coded; on ping failure holds the red error text (ServerSelectionList.java:311-316)
	bool bPinged = false;
	bool bOk = false;
	bool bDeadPort = false;
	bool bCantResolve = false;
	int32 MaxPlayers = 0;
	int32 OnlinePlayers = 0;
	int32 LatencyMs = -1;
	FString VersionName;
	int32 VersionProtocol = 0;
	int32 AcceptedCoC = 0; // accepted code-of-conduct hash (ServerData.acceptedCodeOfConduct, ServerData.java:34; 0 = none)
	FString Icon;          // file name of the stored favicon (ServerData.iconBytes, ServerData.java:47, :66)
	uint8 PackStatus = 2;  // resource pack choice, index into ServerPackStatus.values() [ENABLED, DISABLED, PROMPT] (ServerData.java:31 default PROMPT, :139-142)
	bool bHidden = false;  // servers.dat "hidden" bool -> hiddenServerList (ServerList.java:24, :41-45); hidden rows stay off the screen list
};

// Live menu state (globals, MCHudState pattern). Written by the widget + player controller.
extern EMCMenuScreen GMCMenuScreen;
extern TArray<FMCServerEntry> GMCServerList;
extern int32 GMCMenuSelected;        // selected server-list entry index, -1 = none
bool MCChatTakesInput(); // the chat is open and no link question lies over it
extern bool GMCChatOpen;             // chat/direct-connect edit line visible
extern FString GMCChatInput;         // active edit-line buffer
extern bool GMCDirectConnectMode;    // server list: DirectJoinServerScreen approximation (edit field + Join)
extern UMCConnection* GMCMenuConnection; // set by the PC at widget creation; used by the key leaf to send
extern FMCOptionsScreens GMCMenuOptions;  // Q142: the title screen's OptionsScreen (TitleScreen.java:149
extern FMCKeyBindsScreen GMCMenuKeyBinds; // Q142: KeyBindsScreen while GMCMenuOptions.Page == KeyBinds (ControlsScreen.java:46)
extern bool GMCMenuOptionsOpen;           // Q142: true while the options screen is the open menu screen (set by the Options button, cleared by Done/Escape)
// Q168: the connected screens. One FMCTitleScreen, opened once after start (TitleScreen.java:63-65 no re-open on page close).
extern FMCTitleScreen GMCMenuTitle;
extern FMCServerListScreen GMCMenuServerScreen; // the ported JoinMultiplayerScreen list (ServerSelectionList.java children)
extern FMCManageServerScreen GMCMenuAddScreen;  // ManageServerScreen for Add and Edit (JoinMultiplayerScreen.java:81,89)
extern FMCDirectJoinScreen GMCMenuDirect;       // DirectJoinServerScreen (JoinMultiplayerScreen.java:71)
extern FMCServerPinger GMCMenuPinger;           // the non-blocking list ping (ServerStatusPinger.java), Tick()ed while the page is open
extern FMCLegacyPinger GMCMenuLegacyPinger;     // Q204: LegacyServerPinger.java fallback for pre-1.7 servers, Tick()ed while the page is open
extern bool GMCMenuDeleteConfirmOpen;           // the delete question ConfirmScreen (JoinMultiplayerScreen.java:92-104)
extern FMCWorldListScreen GMCMenuWorldScreen;   // Q177: the SelectWorldScreen page (world list)
extern FString GMCMenuJoinFolder;               // Q177: folder the Join pressed; written to server.properties level-name by MCMenu_StartSingleplayer
// Q197: the create world page and its game rules overlay.
extern FMCCreateWorldScreen GMCMenuCreateScreen;        // CreateWorldScreen, opened by the world list Create and by Singleplayer with no worlds
extern FMCGameRulesScreen GMCMenuGameRules;             // WorldCreationGameRulesScreen overlay (CreateWorldScreen.java:720-731)
extern bool GMCMenuGameRulesOpen;                       // true while the game rules overlay replaces the create world page
extern FString GMCMenuCreateClipboard;                  // clipboard buffer for the create screen edit boxes (Key takes FString&)
extern TMap<FString,FString> GMCMenuGameRulesApplied;   // rules applied from the overlay: uiState.setGameRules (CreateWorldScreen.java:726-727)
// Q218: the create world page's world-type editors and the experiments screen (PresetEditor.java:28-46, CreateWorldScreen.java:414-423).
extern FMCFlatWorldScreen GMCMenuFlatScreen;         // CreateFlatWorldScreen overlay (PresetEditor.java:36-42)
extern FMCFlatPresetScreen GMCMenuFlatPresetScreen;  // PresetFlatWorldScreen overlay (CreateFlatWorldScreen.java:77-81 Presets button)
extern FMCBuffetWorldScreen GMCMenuBuffetScreen;     // CreateBuffetWorldScreen overlay (PresetEditor.java:45)
extern FMCExperimentsScreen GMCMenuExperiments;      // ExperimentsScreen overlay (CreateWorldScreen.java:417-421)
extern bool GMCMenuFlatOpen;                         // true while CreateFlatWorldScreen replaces the create world page
extern bool GMCMenuFlatPresetOpen;                   // true while PresetFlatWorldScreen replaces the flat screen
extern bool GMCMenuBuffetOpen;                       // true while CreateBuffetWorldScreen replaces the create world page
extern bool GMCMenuExperimentsOpen;                  // true while ExperimentsScreen replaces the create world page
extern FMCFlatWorldResult GMCMenuFlatSettings;      // the flat settings applied from the screen; empty layers = getDefault not loaded yet (FlatLevelGeneratorSettings.java:207-219)
extern FString GMCMenuSingleBiome;                   // the biome applied from the buffet screen; empty = plains (WorldPresets.java:149 FixedBiomeSource default)
extern TArray<FMCExpPack> GMCMenuExpPacks;           // the FEATURE packs with their toggle state (FeatureFlags.java:34-37 registry order)
// Q198: the edit world page and its overlays.
extern FMCEditWorldScreen GMCMenuEditScreen;     // EditWorldScreen opened by the world list Edit (EditWorldScreen.java:60-63 create)
extern bool GMCMenuWorldDeleteOpen;              // true while the delete question ConfirmScreen replaces the world list (WorldSelectionList.java:620-637)
extern FMCConfirmScreen GMCMenuWorldDelete;      // ConfirmScreen of deleteWorld: selectWorld.deleteQuestion / deleteWarning / deleteButton
extern FString GMCMenuDeleteFolder;              // folder the delete question targets (LevelSummary.levelId)
extern FMCBackupConfirmScreen GMCMenuBackupConfirm; // BackupConfirmScreen of the Optimize button (EditWorldScreen.java:101-123)
extern bool GMCMenuBackupConfirmOpen;            // true while the backup question overlay replaces the edit page (EditWorldScreen.java:105-119)
extern FString GMCMenuEditClipboard;              // clipboard buffer for the edit page name box
// Q189: the connect notices (Gui/MCServerNotices.h).
extern FMCMultiplayerWarning GMCMenuWarning;        // SafetyScreen (TitleScreen.java TitleScreen.java:204
extern bool GMCMenuWarningOpen;                     // true while the SafetyScreen replaces the title screen
extern FMCFriendsScreen GMCMenuFriends;             // Q227: FriendsOverlayScreen (TitleScreen.java:132); bOpen is the open flag (Open sets it, OnClose clears it)
extern FMCCodeOfConductScreen GMCMenuCodeOfConduct; // CodeOfConductScreen (ClientConfigurationPacketListenerImpl.java:147-155)
extern bool GMCMenuCodeOfConductOpen;               // true while the configuration phase waits for the answer
// Q199: ConnectScreen status text (ConnectScreen.java:47 status default; set by ClientHandshakePacketListenerImpl
// switchState CHPLI:115-124 from the State enum :310-315). MCConnection.cpp updates it per login packet.
extern FString GMCConnectStatusKey;
extern bool GMCMenuJoinWasTransfer; // CS:68-75: transferState != null -> connectFailedTitle = connect.failed.transfer; set by ConnectToServer (MCConnection.cpp)
// Q214: the disconnected page for failed menu-side joins (unknown host, refused, timed out, kicked during login or
// configuration): DisconnectedScreen.java replaces the menu screen (DS:63-66), opened on the Joining -> Menu drop.
extern bool GMCMenuDisconnectOpen;
extern FMCDisconnectScreen GMCMenuDisconnect;

// Load/save Saved/MCServerList.ini (sections [Server N] Name/Host/Port).
void MCMenu_LoadServerList();
void MCMenu_SaveServerList();
// Title screen actions.
bool MCMenu_OwnServerRunning(); // the world server that this game started is still alive (it saves before it ends)
void MCMenu_StopOwnServer();
bool MCMenu_ServerFiles(FString& OutJava, FString& OutClasspath); // the bundled server's jar and libraries are in place (copied once); java.exe and the ";" class path. False = no jar
void MCMenu_OpenWorld(const FString& Folder, TFunction<void()> OnCancel); // WorldOpenFlows.openWorld: checks, backup and upgrade questions (Gui/MCWorldRepair.h), then the bundled server
void MCMenu_JoinAddress(const FString& Address); // QuickPlay.joinMultiplayerWorld: the saved entry with this address, else a new hidden one
void MCMenu_StartSingleplayer(const FMCWorldProps& Props = FMCWorldProps()); // boot bundled server -> Joining -> connect :25600; Q197 Props = create world screen values
void MCMenu_TickBundledServer();     // poll stdout for "Done ("; call every tick while ServerStarting
void MCMenu_KillBundledServer();     // stdin "stop" + taskkill /F /T fallback; safe to call twice
void MCMenu_EnterServerList();
void MCMenu_OpenCodeOfConduct(const FString& Text); // Q189: open the CodeOfConductScreen with the literal text (CodeOfConductScreen.java:35)
void MCMenu_FillWorldList();      // Q177: scan Saved/BundledServer sub-folders with a level.dat into GMCMenuWorldScreen.AllWorlds, newest first
// Q437b: the allow-commands flag of a bundled-server world folder (Java: worldData.isAllowCommands, PlayerList.isOp :584-590).
// One-line sidecar mcunreal_allow_commands.txt ("1"/"0") inside the world folder wins; missing = level.dat Data.allowCommands
// (read like MCWorldListScreen.cpp:487-488, missing = creative); unreadable level.dat = the creative default.
bool MCWorld_AllowCommands(const FString& Folder);
void MCWorld_SetAllowCommands(const FString& Folder, bool bAllowed);
void MCMenu_EnterWorldList();     // Q177: fill + open the world list page (SelectWorldScreen)
void MCMenu_OpenDirectConnect();
// Q234: the red Mojang Studios overlay (LoadingOverlay.java); shown once when the title page opens.
extern FMCLoadingOverlay GMCMenuLoading;
void MCMenu_ShowLoadingOverlay();   // start it unless autojoin / -mcnoinput (-mcshowlogo on the command line forces it)
void MCMenu_DrawLoadingOverlay(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, bool bDark); // Draw with Progress = 1 once the menu textures are loaded
void MCMenu_JoinSelected();
void MCMenu_SubmitInput();           // Enter in the edit line: chat send or direct connect
void MCMenu_OpenChat(const FString& Initial); // T or "/" in play (focus handled by PC)
extern bool GMCMenuJoinedLan; // the server was picked among the LAN worlds (ServerData.isLan)
void MCMenu_CloseChat();
void MCMenu_ChatSubmit(const FString& Line);
TSharedPtr<class SWidget> MCMenu_KeyLeaf(); // takes the keyboard focus for the chat and the pages of the title
void MCMenu_RequestConnect(const FString& Host, int32 Port); // implemented in MCUnrealPlayerController.cpp

UCLASS()
class UMCMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetConnection(UMCConnection* InConnection);
	// Gui-space click routed from the PC (mouse cursor visible in menu states). Returns true if consumed.
	// Button = raw mouse button (0 left / 1 right / 2 middle) for the KeyBinds page binding (KeyBindsScreen.java:76-85).
	bool HandleMenuClick(int32 GuiX, int32 GuiY, int32 Button = 0);
	// Window-px (UGameViewportClient::GetMousePosition space) -> gui px using the S/DPF math
	// cached from the last paint (same conversion MCHudWidget paints with).
	void WinToGui(float WinX, float WinY, int32& GuiX, int32& GuiY) const;

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	// Slate leaf that takes keyboard focus so the chat/direct-connect edit line receives keys.
	virtual TSharedRef<SWidget> RebuildWidget() override;

	UPROPERTY()
	TObjectPtr<UTexture2D> MenuAtlasTexture = nullptr;
	UPROPERTY()
	TObjectPtr<UTexture2D> FontAtlasTexture = nullptr;
	TWeakObjectPtr<UMCConnection> Connection;
	mutable int32 LastLoggedScale = -1;
	// Transform state cached from the last NativePaint (WinToGui + PC click routing).
	mutable float LastSS = 1.0f;
	mutable float LastDPF = 1.0f;
	mutable int32 LastScale = 1;
	mutable int32 LastGuiW = 427;
	mutable int32 LastGuiH = 240;
	mutable float MouseWinX = -1.0f;
	mutable float MouseWinY = -1.0f;
};

bool MCMenu_TestKey(const FKey& Key);          // tests: one key into the open menu, false in the world
bool MCMenu_TestChars(const FString& Text);
