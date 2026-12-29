// MCMainMenu.cpp — P6M (TASK-P6M): main menu / server list / direct connect / bundled server.
//
// Layout cites (all c264 = <java-source>/c264/):
//   Title screen: net/minecraft/client/gui/screens/TitleScreen.java — spacing 24 (:117),
//   topPos = height/4 + 48 (:118), Singleplayer 200x20 at (width/2-100, topPos) (:188),
//   Multiplayer topPos+24 (:206), Realms topPos+48 (:209), Options 98x20 at (width/2-100,
//   topPos+96) (:151-153), Quit 98x20 at (width/2+2, topPos+96) (:154-164), version text at
//   (2, height-10) (:370), copyright right-aligned at height-10 (:115-116, :166-169).
//   Logo: components/LogoRenderer.java:35,38 (width/2-128, 30, src 256x44 -> dst 256x64),
//   edition :39-41 (width/2-64, 30+44-7=67, src 128x14 -> dst 128x16).
//   Icon row (friends/language/accessibility, TitleScreen.java:127,:180-183) SKIPPED — the
//   20x20 icon sprites are not in the mcmenu atlas (documented approximation).
//   Server list: screens/multiplayer/JoinMultiplayerScreen.java — header 33 / footer 60
//   (:29-31), entry height 36 (:63), footer spacing 4 (:65-68), top row Join/Direct Connection/
//   Add Server width 100 (:69-82), bottom row Edit/Delete/Refresh/Back width 74 (:83-106).
//   Entries: ServerSelectionList.java — name at (contentX+32+3, contentY+1) white (:325),
//   MOTD <= 2 lines at (contentX+35, contentY+12+9i) color -8355712 (:329-330), icon 32x32 at
//   (contentX, contentY) (:334), statusIconX = contentRight-10-5 (:350), status icon blit 10x8
//   (:352), status text right-aligned at (statusIconX-width-5, contentY+1) (:359-361),
//   CANT_RESOLVE "Can't resolve hostname" / CANT_CONNECT "Can't connect to server" red -65536
//   set as the MOTD on ping failure (:69-70, :309-316), ping bars SUCCESSFUL <150ms ping_5,
//   <300 ping_4, <600 ping_3, <1000 ping_2, else ping_1 (:408-441 refreshStatus), UNREACHABLE
//   -> unreachable sprite, PINGING -> pinging_1..5 animation (:336-348).
//   Status string "n/m players" DARK_GRAY: multiplayer/ServerStatusPinger.java:190-193.
//   Chat layout constants: components/ChatComponent.java:45-52, :136-148 (HUD side).
//
// Bundled server (JOB 3): JDK 25 java spawned via cmd.exe /c "<java> ... > bundled_server.log
// 2>&1" (FPlatformProcess::CreateProc, stdin = inheritable pipe re-armed with
// SetHandleInformation — UE 5.9 CreatePipe clears INHERIT on the read end); every tick the log
// tail is polled for the "Done (" line and FPlatformProcess::IsProcRunning detects exit
// (FProcHandle::IsValid never does). Kill = stdin "stop\n" then taskkill /F /T /PID fallback.
#include "Gui/MCMainMenu.h"
#include "Util/MCPlaces.h"
#include "Render/MCEnter.h"
#include "Net/MCProtocol.h"
#include "Gui/MCPanorama.h"
#include "Sound/MCSoundManager.h"
#include "Gui/MCHud.h"
#include "Gui/MCChat.h"
#include "Gui/MCGameScreens.h"    // Q199: GMCGameScreens Kind Connect/LevelLoading (MCGameScreens.h) + MCConnect_Draw via MCDisconnectScreen.h
#include "Gui/MCLoadingScreens.h" // Q199: FMCLevelLoadingScreen for the bundled-server boot picture (LevelLoadingScreen.java)
#include "Gui/MCGuiDraw.h"     // Q142: MCGui_List / MCGui_Paint — the options screen draws through the same gui list path
#include "Gui/MCDeathScreen.h" // GMCDeathOpen
#include "Gui/MCScreen.h"      // Q455: GMCScr.Kind for the screen-open gate of the cursor hide (KeyboardHandler.java:478-489)
#include "Gui/MCTooltip.h"     // Q168: MCLang(const TCHAR*)
#include "Gui/MCNarrator.h"    // Q405: GMCNarrator.SaySystemQueued — SSL:134 narrator.saySystemQueued for newly found LAN servers
#include "Gui/MCRichText.h"    // Q204: MCRichText_FromLegacy — the legacy ping's §-coded motd/version to runs
#include "Gui/MCTooltipBox.h"  // Q168: MCTooltip_Draw for the server list hover tooltip (MCTooltipBox.h:35)
#include "Gui/MCQuickPlay.h"     // --quickPlay... and the log of the last played world
#include "Gui/MCRealms.h"        // the Realms page
#include "Gui/MCReportScreens.h" // the draft question of the Quit button
#include "Gui/MCStartNotices.h"  // the notices before the first title page, the disabled reason of Multiplayer
#include "Gui/MCWorldRepair.h"   // opening, backup, upgrade, optimize and recovery of the own worlds
#include "Net/MCReport.h"        // Minecraft.updateReportEnvironment
#include "Player/MCOptions.h"  // Q142: GMCOptions save when the options screen closes
#include "Net/MCServerAddress.h" // Q171: typed address parsing (ServerAddress.parseString)
#include "Net/MCLanFinder.h"     // Q349: LAN server detection (LanServerDetection.java)
#include "Net/MCServerPacks.h"   // MCOwnWorldPort
#include "Net/MCPackAtlas.h"     // MCPackRes_Get
#include "Net/MCFriendsService.h" // GMCSocial
#include "Net/MCOwnServer.h"     // -mcpaper, the link to the own server
#include "Net/MCLanShare.h"      // Q389: GMCLanShare.Stop() at program end (IntegratedServer.stopServer -> teardownPublishedState)
#include "Net/MCConnection.h"
#include "MCUnreal.h"
#include "Render/MCTextureUtil.h"
#include "Generated/MCMenuSprites.generated.h"
#include "Generated/MCFont.generated.h"
#include "Rendering/DrawElementTypes.h"
#include "Layout/PaintGeometry.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SLeafWidget.h"
#include "Input/Reply.h"
#include "Input/Events.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h" // Q437b: FMD5::HashAnsiString for the offline UUID (MCConnection.cpp:48 pattern)
#include "Misc/CommandLine.h" // Q234: FParse::Param for -mcshowlogo / -mcnoinput (MCMenu_ShowLoadingOverlay)
#include "Misc/ConfigCacheIni.h" // UE 5.9: FConfigFile/FConfigSection live here
#include "Misc/Paths.h"
#include "HAL/ConsoleManager.h"
#include "Engine/Engine.h"             // Q362: GEngine->GameViewport->GetWorld (MCStructureBoxes.cpp:12 precedent)
#include "Engine/World.h"              // Q362: UWorld::GetFirstPlayerController (MCStructureBoxes.cpp:13 precedent)
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "Net/MCAccount.h"
#include "zlib.h" // Q198: gzip deflate for the rewritten level.dat (same direct-zlib path as MCWorldListScreen.cpp:5)
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h" // complete UTexture2D: TObjectPtr<UTexture2D> -> UObject* qualification conversion at the SetResourceObject sites (same as MCScreenWidget.cpp)
#include "Player/MCUnrealPlayerController.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

using namespace MCMenuSprites;
using namespace MCGFont;

// Q362: the global key handlers defined in MCUnrealPlayerController.cpp (Minecraft.java:2420-2437
// handleGlobalKeyPress) — the menu widget shares them so F2 screenshot / O friends work over every menu page.
bool MCMCKeyMatchesOption(const FKey& Key, const TCHAR* OptionName);
void MCScreenshotGrab(bool bCaptureCmd);
void MCToggleFullscreen(); // MCUnrealPlayerController.cpp
void MCToggleFriendsKey();

// ---------------------------------------------------------------------------
// Globals (MCMainMenu.h)
// ---------------------------------------------------------------------------
EMCMenuScreen GMCMenuScreen = EMCMenuScreen::Title;
TArray<FMCServerEntry> GMCServerList;
int32 GMCMenuSelected = -1;
bool GMCChatOpen = false;
bool MCChatTakesInput() { return GMCChatOpen && GMCGameScreens.Kind != FMCGameScreens::EKind::ConfirmLink; }
FString GMCChatInput;
bool GMCDirectConnectMode = false;
FString GMCConnectStatusKey = TEXT("connect.connecting"); // ConnectScreen status default (ConnectScreen.java:47)
UMCConnection* GMCMenuConnection = nullptr;
FMCOptionsScreens GMCMenuOptions;   // Q142: the title screen's OptionsScreen (TitleScreen.java:149)
FMCKeyBindsScreen GMCMenuKeyBinds;  // Q142: KeyBindsScreen while GMCMenuOptions.Page == KeyBinds (ControlsScreen.java:46)
bool GMCMenuOptionsOpen = false;    // Q142: true while the options screen is the open menu screen
FMCTitleScreen GMCMenuTitle;             // Q168: one title screen, opened once in NativeTick (TitleScreen.java:63-65)
FMCLoadingOverlay GMCMenuLoading;        // Q234: the Mojang Studios overlay over the first title page (LoadingOverlay.java)
FMCServerListScreen GMCMenuServerScreen; // Q168: the ported JoinMultiplayerScreen list (ServerSelectionList.java children)
FMCManageServerScreen GMCMenuAddScreen;  // Q168: ManageServerScreen for Add and Edit (JoinMultiplayerScreen.java:81,89)
FMCDirectJoinScreen GMCMenuDirect;       // Q168: DirectJoinServerScreen (JoinMultiplayerScreen.java:71)
FMCServerPinger GMCMenuPinger;           // Q168: non-blocking list ping (ServerStatusPinger.java), Tick()ed while the page is open
FCMLanFinder GCMLanFinder;               // Q349: JoinMultiplayerScreen.java:40,53-60 lanServerList + lanServerDetector, started while the page is open
FMCLegacyPinger GMCMenuLegacyPinger;     // Q204: LegacyServerPinger.java fallback for pre-1.7 servers, Tick()ed while the page is open
bool GMCMenuDeleteConfirmOpen = false;   // Q168: the delete question ConfirmScreen (JoinMultiplayerScreen.java:92-104)
FMCWorldListScreen GMCMenuWorldScreen;   // Q177: the SelectWorldScreen page (world list)
FString GMCMenuJoinFolder;               // Q177: level-name folder Join selected
FMCCreateWorldScreen GMCMenuCreateScreen;        // Q197: the CreateWorldScreen page
FMCGameRulesScreen GMCMenuGameRules;             // Q197: the WorldCreationGameRulesScreen overlay
bool GMCMenuGameRulesOpen = false;               // Q197: true while the overlay replaces the create world page
FString GMCMenuCreateClipboard;                  // Q197: clipboard buffer for the create screen edit boxes
TMap<FString,FString> GMCMenuGameRulesApplied;   // Q197: rules applied from the overlay (CreateWorldScreen.java:726-727)
FMCFlatWorldScreen GMCMenuFlatScreen;         // Q218: CreateFlatWorldScreen overlay (PresetEditor.java:36-42)
FMCFlatPresetScreen GMCMenuFlatPresetScreen;  // Q218: PresetFlatWorldScreen overlay (CreateFlatWorldScreen.java:77-81)
FMCBuffetWorldScreen GMCMenuBuffetScreen;     // Q218: CreateBuffetWorldScreen overlay (PresetEditor.java:45)
FMCExperimentsScreen GMCMenuExperiments;      // Q218: ExperimentsScreen overlay (CreateWorldScreen.java:417-421)
bool GMCMenuFlatOpen = false;                 // Q218: true while CreateFlatWorldScreen replaces the create world page
bool GMCMenuFlatPresetOpen = false;           // Q218: true while PresetFlatWorldScreen replaces the flat screen
bool GMCMenuBuffetOpen = false;               // Q218: true while CreateBuffetWorldScreen replaces the create world page
bool GMCMenuExperimentsOpen = false;          // Q218: true while ExperimentsScreen replaces the create world page
FMCFlatWorldResult GMCMenuFlatSettings;       // Q218: the applied flat settings; empty layers = getDefault not loaded yet
FString GMCMenuSingleBiome;                    // Q218: the applied single biome; empty = plains (WorldPresets.java:149)
TArray<FMCExpPack> GMCMenuExpPacks;            // Q218: the FEATURE packs with their toggle state
FMCEditWorldScreen GMCMenuEditScreen;            // Q198: the EditWorldScreen page (EditWorldScreen.java:60-63 create)
bool GMCMenuWorldDeleteOpen = false;             // Q198: true while the delete question ConfirmScreen replaces the world list (WorldSelectionList.java:620-637)
FMCConfirmScreen GMCMenuWorldDelete;             // Q198: ConfirmScreen of deleteWorld (WorldSelectionList.java:619-638)
FString GMCMenuDeleteFolder;                     // Q198: folder the delete question targets (LevelSummary.levelId)
FMCBackupConfirmScreen GMCMenuBackupConfirm;     // Q198: BackupConfirmScreen of the Optimize button (EditWorldScreen.java:101-123)
bool GMCMenuBackupConfirmOpen = false;           // Q198: true while the backup question overlay replaces the edit page (EditWorldScreen.java:105-119)
FString GMCMenuEditClipboard;                    // Q198: clipboard buffer for the edit page name box
bool GMCMenuBundledRunning = false;              // Q198: refreshed every tick/paint; gates the world list footer buttons (MCWorldListScreen.cpp FooterButtons)
FMCMultiplayerWarning GMCMenuWarning;        // Q189: SafetyScreen (TitleScreen.java:204)
bool GMCMenuWarningOpen = false;             // Q189: true while the SafetyScreen replaces the title screen
FMCCodeOfConductScreen GMCMenuCodeOfConduct; // Q189: CodeOfConductScreen (ClientConfigurationPacketListenerImpl.java:147-155)
bool GMCMenuCodeOfConductOpen = false;       // Q189: true while the configuration phase waits for the answer
bool GMCMenuDisconnectOpen = false;          // Q214: true while the DisconnectedScreen replaces the menu page (DisconnectedScreen.java:23-66)
FMCDisconnectScreen GMCMenuDisconnect;       // Q214: the disconnected page for failed menu-side joins (CS:108-114,174-181)
FMCFriendsScreen GMCMenuFriends;             // Q227: FriendsOverlayScreen (TitleScreen.java TitleScreen.java:132
static bool GMCMenuOptionsFromTitle = false; // Q227: true while the options screen was opened straight from the title icon (lastScreen = title, TitleScreen.java:140,145)
FMCPackScreen GMCMenuDataPackScreen;      // Q344: the data pack PackSelectionScreen (CreateWorldScreen.java:431-437)
bool GMCMenuDataPacksOpen = false;        // Q344: true while the data pack screen replaces the create world page
TArray<FString> GMCMenuDataPacksEnabled;  // Q344: the enabled pack ids in selection order (dataConfiguration.dataPacks().getEnabled, CreateWorldScreen.java:443-446,624-627)
TArray<FString> GMCMenuDataPacksDisabled; // Q344: the available but unselected ids (getAvailableIds minus enabled, CreateWorldScreen.java:447-452)
FString GMCMenuTempDataPackDir;           // Q344: getOrCreateTempDataPackDir, Files.createTempDirectory("mcworld-") (CreateWorldScreen.java:400-412)
FString GMCMenuInitialDisabledPacks;      // Q344: the initial-disabled-packs= value written into server.properties (DedicatedServerProperties.java:158)
double GMCMenuDataPackReloadAt = 0;       // Q350: FPlatformTime::Seconds() when the temp folder is listed again; the watcher reloads about once a second (PackSelectionScreen.java:69 RELOAD_COOLDOWN 20 ticks, :177-192 tick)

// Q168: GMCMenuSelected follows the screen selection when it lands on an online entry.
void MCMenu_SyncSelection()
{
	GMCMenuSelected = GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
		&& GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind == FMCServerListScreen::EKind::Online
		? GMCMenuServerScreen.Selected : -1;
}

// Q437b: allow-commands of a bundled-server world folder. Java singleplayer reads worldData.isAllowCommands()
// (PlayerList.isOp, m264 PlayerList.java:584-590: the owner is op exactly when it is true). This port stores the
// flag in the one-line sidecar mcunreal_allow_commands.txt beside level.dat ("1"/"0"); a missing sidecar falls
// back to level.dat Data.allowCommands, read exactly like MCWorldListScreen.cpp:487-488 (Byte tag; missing =
// creative GameType). Unreadable level.dat = the same creative default the parse falls back to.
bool MCWorld_AllowCommands(const FString& Folder)
{
	const FString Sidecar = Folder / TEXT("mcunreal_allow_commands.txt");
	FString SidecarText;
	if (FFileHelper::LoadFileToString(SidecarText, *Sidecar))
	{
		SidecarText.TrimStartAndEndInline();
		return SidecarText == TEXT("1");
	}
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	const FString LevelPath = Folder / TEXT("level.dat");
	if (!PF.FileExists(*LevelPath)) return true; // no world data yet -> the level.dat default (creative, MCWorldListScreen.cpp:487-488)
	TArray<uint8> Q437Gz;
	FMCWorldListScreen::FEntry Q437Entry;
	if (FFileHelper::LoadFileToArray(Q437Gz, *LevelPath) && MCWorldList_ReadLevelDat(Q437Gz, Q437Entry)) return Q437Entry.bCheats;
	return true; // unreadable level.dat -> the same creative default
}

// Q437b: write the sidecar. CreateDirectoryTree first: the create-world flow writes this before the bundled
// server has ever booted (MCMenu_OpenCreateWorld OnCreate), exactly like mcunreal_name.txt already does there.
void MCWorld_SetAllowCommands(const FString& Folder, bool bAllowed)
{
	FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*Folder);
	FFileHelper::SaveStringToFile(bAllowed ? TEXT("1\n") : TEXT("0\n"), *(Folder / TEXT("mcunreal_allow_commands.txt")));
}

static FString MCMenu_WorldDir(const FString& Folder); // below
static FString MCMenu_EntryDisplayName(const FMCWorldListScreen::FEntry& E);
// DirectoryLock.isLocked: somebody else (a server, another game, the world tool) has the world open. Java's FileChannel.tryLock is LockFileEx over the whole file.
static bool MCMenu_WorldLocked(const FString& Folder)
{
	const HANDLE F = ::CreateFileW(*FPaths::ConvertRelativePathToFull(MCMenu_WorldDir(Folder) / TEXT("session.lock")), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (F == INVALID_HANDLE_VALUE) return ::GetLastError() == ERROR_SHARING_VIOLATION || ::GetLastError() == ERROR_ACCESS_DENIED; // no file: never opened
	OVERLAPPED O; FMemory::Memzero(&O, sizeof(O)); const bool bFree = ::LockFileEx(F, LOCKFILE_FAIL_IMMEDIATELY | LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &O) != 0;
	if (bFree) ::UnlockFileEx(F, 0, MAXDWORD, MAXDWORD, &O); ::CloseHandle(F); return !bFree;
}
static bool MCMenu_WorldInUse(const FString& Folder) { return MCMenu_OwnServerRunning() || MCWorldRepair_Busy() || MCMenu_WorldLocked(Folder); } // no change to its files now

// Q177: fill AllWorlds from the bundled server's world root — Saved/BundledServer, the dir
// MCMenu_StartSingleplayer boots in (:589); its level-name=world lives there
// (Saved/BundledServer/server.properties:32). One entry per sub-folder with a level.dat.
// Read-only scan: nothing in the folder is written, moved or deleted here.
void MCMenu_FillWorldList()
{
	GMCMenuWorldScreen.AllWorlds.Reset();
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	const FString Root = FPaths::ProjectSavedDir() / TEXT("BundledServer"); // MCMenu_StartSingleplayer ServerDir (:589)
	const bool bCheckLocks = !MCMenu_OwnServerRunning() && MCLocalPortFree(MCOwnWorldPort()); // the own server still saves its world, or one left over from a crash is stopped by the next join: neither locks the player out
	// Q276: findLevelCandidates throws LevelStorageException(LOAD_FOLDER_ACCESS_MESSAGE) when the base dir cannot be
	// created, is not a directory, or cannot be listed (LevelStorageSource.java:205-224); loadLevels catches it and
	// opens ErrorScreen(selectWorld.unable_to_load, message) (WorldSelectionList.java:196-204,242-244).
	bool bOk = PF.DirectoryExists(*Root);
	if (!bOk && !PF.FileExists(*Root)) bOk = PF.CreateDirectory(*Root);         // createDirectory failure -> throw (:206-210); a file in place of the dir -> throw (:212-213)
	const bool bListed = bOk && PF.IterateDirectory(*Root, [&PF, bCheckLocks](const TCHAR* Name, bool bIsDirectory) // Files.list failure -> throw (:216-224)
	{
		if (!bIsDirectory) return true;
		const FString Dir = Name; // IterateDirectory hands over the whole path
		const FString LevelPath = Dir / TEXT("level.dat"); // gzip Nbt (LevelStorageSource.java:271-273)
		if (!PF.FileExists(*LevelPath) && !PF.FileExists(*(Dir / TEXT("level.dat_old")))) return true; // findLevelCandidates: either file makes it a world, the second one can be restored
		FMCWorldListScreen::FEntry E;
		E.Folder = FPaths::GetCleanFilename(Dir); // levelId = the folder name (LevelSummary.java)
		TArray<uint8> Gz;
		if (FFileHelper::LoadFileToArray(Gz, *LevelPath) && MCWorldList_ReadLevelDat(Gz, E))
		{
			// parsed Data.Version.* + levelVersion.lastPlayed into E
			// Q437b: the sidecar mcunreal_allow_commands.txt wins over the level.dat value the parse just read;
			// MCWorld_AllowCommands falls back to level.dat itself when the sidecar is missing.
			E.bCheats = MCWorld_AllowCommands(Dir);
		}
		else
		{
			E.Kind = FMCWorldListScreen::EKind::Corrupted; // unreadable level.dat -> CorruptedLevelSummary (LevelStorageSource.java:288-296)
			const FDateTime FT = PF.GetTimeStamp(*LevelPath); // IPlatformFile::GetTimeStamp(FilePath) -> FDateTime, invalid on failure
			if (FT.GetTicks() != 0) E.LastPlayedMs = FT.ToUnixTimestamp() * 1000; // FDateTime has no IsValid(); invalid = zero ticks (MinDateTime)
		}
		// Q205 gap 1: the typed world name lives in mcunreal_name.txt inside the world folder (the server names the
		// world after its folder); read it first, it wins over the level.dat LevelName. MCMenu_SaveLevelName keeps it in sync.
		const FString NameFile = Dir / TEXT("mcunreal_name.txt");
		if (PF.FileExists(*NameFile))
		{
			FString TypedName;
			if (FFileHelper::LoadFileToString(TypedName, *NameFile)) { TypedName.TrimStartAndEndInline(); if (!TypedName.IsEmpty()) E.Name = TypedName; }
		}
		if (bCheckLocks) E.bLocked = MCMenu_WorldLocked(E.Folder); // DirectoryLock.isLocked (LevelStorageSource.java:275)
		GMCMenuWorldScreen.AllWorlds.Add(MoveTemp(E));
		return true;
	});
	// Q276: listing failed -> ErrorScreen with the title selectWorld.unable_to_load and the LOAD_FOLDER_ACCESS_MESSAGE.
	if (!bListed)
	{
		GMCMenuError.Title = MCPlainText(MCLang(TEXT("selectWorld.unable_to_load")));             // handleLevelLoadFailure title (WorldSelectionList.java:242-244)
		GMCMenuError.MessageText = MCPlainText(MCLang(TEXT("selectWorld.load_folder_access")));   // LOAD_FOLDER_ACCESS_MESSAGE (LevelStorageSource.java:96)
		GMCMenuError.OnCancel = []() { GMCMenuErrorOpen = false; };                               // GUI_CANCEL -> setScreen(null) (ErrorScreen.java:29): the menu page behind shows again
		GMCMenuErrorOpen = true;                                                                  // :243
	}
	// newest first: LastPlayed down, then Folder up (LevelSummary.compareTo)
	GMCMenuWorldScreen.AllWorlds.Sort([](const FMCWorldListScreen::FEntry& A, const FMCWorldListScreen::FEntry& B)
	{
		if (A.LastPlayedMs != B.LastPlayedMs) return A.LastPlayedMs > B.LastPlayedMs;
		return A.Folder < B.Folder;
	});
	GMCMenuWorldScreen.bLoading = false; // the levels arrived (WorldSelectionList.java:117)
	GMCMenuWorldScreen.Refilter();       // fillLevels with the empty filter (WorldSelectionList.java:188-194,212-231)
}

void MCMenu_EnterWorldList()
{
	MCMenu_FillWorldList();
	GMCMenuScreen = EMCMenuScreen::WorldList;
	UE_LOG(LogMCUnreal, Log, TEXT("Q177: entered world list (%d worlds)"), GMCMenuWorldScreen.AllWorlds.Num());
}

// WorldOpenFlows.openWorld: MCWorldRepair asks what Java asks (recovery, backup, upgrade, low disk space), then the bundled server gets the folder as its level-name.
void MCMenu_OpenWorld(const FString& Folder, TFunction<void()> OnCancel)
{
	GMCMenuGameRulesApplied.Reset(); // Q205 gap 2: an existing world carries no create-screen rules; only the create page fills the map
	GMCMenuInitialDisabledPacks.Empty(); // Q344: an existing world's server.properties keeps no create-screen pack choice (its own initial-disabled-packs stays untouched)
	MCWorldRepair_OpenWorld(Folder, [Folder](bool bSafeMode)
	{
		FMCWorldProps P; P.LevelName = GMCMenuJoinFolder = P.DisplayName = Folder; P.bSafeMode = bSafeMode; // LevelSummary.levelId
		// Q205 gap 3: joining an existing world writes its level.dat settings into server.properties, so the bundled server does not force its defaults (same keys as
		// the create screen: CreateWorldScreen.java:357-358). Read now: an upgrade or a recovery has changed the file since the list was made.
		TArray<uint8> Gz; FMCWorldListScreen::FEntry E; E.Folder = Folder;
		if (FFileHelper::LoadFileToArray(Gz, *(MCMenu_WorldDir(Folder) / TEXT("level.dat")), FILEREAD_Silent) && MCWorldList_ReadLevelDat(Gz, E))
		{
			FString Typed; if (FFileHelper::LoadFileToString(Typed, *(MCMenu_WorldDir(Folder) / TEXT("mcunreal_name.txt")), FFileHelper::EHashOptions::None, FILEREAD_Silent) && !Typed.TrimStartAndEnd().IsEmpty()) E.Name = Typed.TrimStartAndEnd();
			P.DisplayName = MCMenu_EntryDisplayName(E);
			P.GameMode = E.GameMode;                                       // GameType name of Data.GameType (LevelSettings.java:12; accepts names, DedicatedServerProperties.java:70-71)
			P.Difficulty = E.Difficulty;                                   // difficulty_settings.difficulty string (LevelSettings.java:62; accepts names, DedicatedServerProperties.java:67-68)
			P.Hardcore = E.bHardcore ? TEXT("true") : TEXT("false");       // difficulty_settings.hardcore byte (LevelSettings.java:63; DedicatedServerProperties.java:89)
		}
		GMCMenuScreen = EMCMenuScreen::Title; // the boot status line draws on the title page (:1362 gate)
		MCMenu_StartSingleplayer(P);
	}, MoveTemp(OnCancel));
}
static void MCMenu_JoinWorld() // WorldListEntry.joinWorld (WorldSelectionList.java:609-617)
{
	if (GMCMenuWorldScreen.Worlds.IsValidIndex(GMCMenuWorldScreen.Selected)) MCMenu_OpenWorld(GMCMenuWorldScreen.Worlds[GMCMenuWorldScreen.Selected].Folder, [] { MCMenu_EnterWorldList(); }); // list::returnToScreen
}

// Q218: the three FEATURE packs in FeatureFlags registry order (FF:34-37), the server's built-in packs (Main.java:159-183).
static TArray<FMCExpPack> MCMenu_FeaturePacks()
{
	static const TCHAR* Ids[3] = { TEXT("trade_rebalance"), TEXT("redstone_experiments"), TEXT("minecart_improvements") }; // FeatureFlags.java:35-37
	TArray<FMCExpPack> Packs;
	for (const TCHAR* Id : Ids)
	{
		FMCExpPack Pk;
		Pk.Id = Id;
		Pk.Title = Id; // pack title = the location title, Component.literal(id) (ServerPacksSource.java:57-59, Pack.java:78-80)
		Pk.Description = MCLang(*FString::Printf(TEXT("dataPack.%s.description"), Id)); // translatable("dataPack.<id>.description") (Main.java:167,175,181; Pack.java:82-84)
		Pk.MissingFlags = Id; // printMissingFlags(VANILLA_SET, requested): each pack requests its own flag (Main.java:167,175,181); VANILLA_SET = {vanilla} (FeatureFlags.java:40)
		Packs.Add(Pk);
	}
	return Packs;
}

// Q344: tryApplyNewDataPacks (CreateWorldScreen.java:441-462): the enabled config takes the selected ids; the disabled
// config takes the repository's available ids minus the enabled ones (getAvailableIds is the TreeMap keySet,
// PackRepository.java:39-47,98-100, so sorted); the experiment toggles follow the selection; back to the create page.
static void MCMenu_ApplyDataPacks(const TArray<FString>& EnabledIds)
{
	GMCMenuDataPacksEnabled = EnabledIds;
	// The repository ids (ServerPacksSource.createPackRepository :71-73): vanilla (:31-34), the FEATURE packs
	// (Main.java:159-183) and the temporary datapacks folder packs (FolderRepositorySource).
	TArray<FString> RepoIds;
	RepoIds.Add(TEXT("vanilla"));
	for (const FMCExpPack& Pk : GMCMenuExpPacks) RepoIds.Add(Pk.Id);
	if (!GMCMenuTempDataPackDir.IsEmpty()) // Q350: the folder packs carry their repository id "file/" + name (FolderRepositorySource.java:61-64)
	{
		TArray<FMCPackScreen::FPack> FolderPacks;
		MCPack_ListDataFolder(GMCMenuTempDataPackDir, FolderPacks);
		for (const FMCPackScreen::FPack& P : FolderPacks) RepoIds.Add(P.Id);
	}
	RepoIds.Sort(); // TreeMap key order (PackRepository.java:41)
	GMCMenuDataPacksDisabled.Reset();
	for (const FString& Id : RepoIds)
		if (!EnabledIds.Contains(Id)) GMCMenuDataPacksDisabled.Add(Id); // :447-452
	for (FMCExpPack& Pk : GMCMenuExpPacks)
		Pk.bSelected = EnabledIds.Contains(Pk.Id); // uiState.tryUpdateDataConfiguration keeps the toggles in sync (:453-457)
	GMCMenuDataPacksOpen = false; // on success setScreen(this) (:448)
}

// Q350: the data pack repository listing (ServerPacksSource.createPackRepository :71-73 + FolderRepositorySource.loadPacks
// :46-59): vanilla (BUILT_IN source, ServerPacksSource.java:31-34), the FEATURE packs (PackSource.java:11, literal-id title
// ServerPacksSource.java:57-59) and the temporary folder packs (folders with pack.mcmeta / .zip holding one), sorted by id
// like the TreeMap (PackRepository.discoverAvailable :39-47). Used by openDataPackSelectionScreen and the once-a-second reload.
static TArray<FMCPackScreen::FPack> MCMenu_DataRepoPacks()
{
	TArray<FMCPackScreen::FPack> Repo;
	Repo.Add(MCPack_DataBuiltIn(TEXT("vanilla"), MCPlainText(MCLang(TEXT("dataPack.vanilla.name"))), MCLang(TEXT("dataPack.vanilla.description")), /*bFeature=*/false, /*bBottom=*/true)); // ServerPacksSource.java:24-26,32,34
	for (const FMCExpPack& Pk : GMCMenuExpPacks)
		Repo.Add(MCPack_DataBuiltIn(Pk.Id, MCPlainText(Pk.Title), Pk.Description, /*bFeature=*/true, /*bBottom=*/false)); // FEATURE, Position.TOP (ServerPacksSource.java:35)
	if (!GMCMenuTempDataPackDir.IsEmpty()) MCPack_ListDataFolder(GMCMenuTempDataPackDir, Repo); // FolderRepositorySource.java:46-64
	Repo.Sort([](const FMCPackScreen::FPack& A, const FMCPackScreen::FPack& B) { return A.Id < B.Id; }); // TreeMap key order (PackRepository.java:41)
	return Repo;
}

// GenericMessageScreen before a step that Java waits for (setScreenAndShow; CreateWorldScreen.queueLoadScreen): the page is on screen for at least one frame, then the step runs.
static FMCGenericMessageScreen GMCMenuStepPage; static TFunction<void()> GMCMenuStep; static int32 GMCMenuStepFrames = 0; static double GMCMenuStepSince = 0;
static void MCMenu_MessageStep(const TCHAR* Key, TFunction<void()> Step) { GMCMenuStepPage.Title = MCPlainText(MCLang(Key)); GMCMenuStep = MoveTemp(Step); GMCMenuStepFrames = 0; GMCMenuStepSince = FPlatformTime::Seconds(); }
static void MCMenu_TickMessageStep() // a window that is not painted must not hold the step up
{
	if (!GMCMenuStep || (GMCMenuStepFrames == 0 && FPlatformTime::Seconds() - GMCMenuStepSince < 0.5)) return; const TFunction<void()> Step = MoveTemp(GMCMenuStep); GMCMenuStep = nullptr; Step();
}

// tryApplyNewDataPacks (CreateWorldScreen.java:441-462): the question before experimental features only from the data pack screen, the message while the packs are applied (:465).
static FMCConfirmExperimentsScreen GMCMenuAskExp; static FMCConfirmDetailsScreen GMCMenuAskExpDetails; static int32 GMCMenuAskExpPage = 0; // 1 = the question, 2 = its details
static void MCMenu_TryDataPacks(const TArray<FString>& Ids, bool bDataPackScreen)
{
	if (Ids == GMCMenuDataPacksEnabled) { MCMenu_ApplyDataPacks(Ids); return; } // tryUpdateDataConfiguration: nothing has changed
	const auto Apply = [Ids] { MCMenu_MessageStep(TEXT("dataPack.validation.working"), [Ids] { MCMenu_ApplyDataPacks(Ids); }); };
	TArray<FMCExpPack> Packs; bool bExperimental = false; const TArray<FMCPackScreen::FPack> Repo = MCMenu_DataRepoPacks();
	for (const FString& Id : Ids) if (const FMCPackScreen::FPack* R = Repo.FindByPredicate([&Id](const FMCPackScreen::FPack& K) { return K.Id == Id; }))
	{
		FMCExpPack K; K.Id = Id; K.Title = MCTextString(R->Title); K.MissingFlags = R->Features; K.bSelected = true; if (GMCMenuExpPacks.ContainsByPredicate([&Id](const FMCExpPack& E) { return E.Id == Id; })) K.MissingFlags = Id;
		bExperimental |= !K.MissingFlags.IsEmpty(); Packs.Add(K);
	}
	if (!bExperimental || !bDataPackScreen) { Apply(); return; } // FeatureFlags.isExperimental
	GMCMenuAskExp.Open(Packs); GMCMenuAskExpDetails.Open(Packs); GMCMenuAskExpPage = 1; GMCMenuAskExp.OnDetails = [] { GMCMenuAskExpPage = 2; }; GMCMenuAskExpDetails.OnBack = [] { GMCMenuAskExpPage = 1; };
	GMCMenuAskExp.OnResult = [Apply](bool bYes) { GMCMenuAskExpPage = 0; if (bYes) Apply(); else if (GMCMenuCreateScreen.OnDataPacks) GMCMenuCreateScreen.OnDataPacks(); }; // onAbort: the data pack screen again, with the packs that are in use
}

// Q344: createNewWorldDirectory (CreateWorldScreen.java:564-585): walk the temporary datapacks dir and copy every
// entry into the new world's datapacks folder; removeTempDataPackDir (:537-553) then deletes the temp tree.
static void MCMenu_CopyTempDataPacks(const FString& Dst)
{
	if (GMCMenuTempDataPackDir.IsEmpty()) return;
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	const FString SrcRoot = GMCMenuTempDataPackDir;
	if (PF.DirectoryExists(*SrcRoot))
	{
		PF.CreateDirectoryTree(*Dst);
		PF.IterateDirectoryRecursively(*SrcRoot, [&PF, &SrcRoot, &Dst](const TCHAR* Filename, bool bIsDirectory)
		{
			FString Rel = Filename;
			FPaths::MakePathRelativeTo(Rel, *(SrcRoot / TEXT(""))); // the path below the temp root, kept for the world folder
			const FString Target = Dst / Rel;
			if (bIsDirectory) PF.CreateDirectoryTree(*Target);
			else PF.CopyFile(*Target, Filename, EPlatformFileRead::None, EPlatformFileWrite::AttemptDeleteAndCreate); // CopyFile(To, From, ReadFlags=None, WriteFlags): the write flags replace an existing target
			return true;
		});
		PF.DeleteDirectoryRecursively(*SrcRoot); // removeTempDataPackDir (CreateWorldScreen.java:537-553)
	}
	GMCMenuTempDataPackDir.Empty();
}

// Q218: scroll amount of a flat screen's scrollbar drag while grabbed (AbstractScrollArea.java:38-55,
// same math as FMCGameRulesScreen::Drag, MCGameRulesScreen.cpp:638-645).
static double MCMenu_FlatDragY(double My, double DY, double Current, int32 Max, int32 LY, int32 LH, int32 SH)
{
	if (My < LY) return 0.0;                          // mouseDragged above the list -> top (ASA:44-46)
	if (My > LY + LH) return (double)Max;             // below the list -> bottom (ASA:47-49)
	return Current + DY * FMath::Max(1, Max) / (double)FMath::Max(1, LH - SH); // (ASA:50-54)
}

// Q197: open the create world page (CreateWorldScreen.openFresh). SavesFolder = the bundled server's world
// root, so TargetFolder is a new folder name below Saved/BundledServer probed with FileUtil.findAvailableName
// rules (WorldCreationUiState.java:94-114 findResultFolder).
static TFunction<void(const FMCRealmsNewWorld&)> GMCMenuRealmCreate; static TFunction<void()> GMCMenuRealmCancel; // set while the page makes a world for a realm
static void MCMenu_OpenCreateWorld()
{
	GMCMenuGameRulesApplied.Reset(); // openFresh starts with the uiState default (empty) game rules (CreateWorldScreen.java:169-198)
	GMCMenuFlatSettings = FMCFlatWorldResult(); GMCMenuSingleBiome.Empty(); GMCMenuExpPacks.Reset(); // and with the presets' own generators and the default packs
	GMCMenuGameRulesOpen = false;
	GMCMenuFlatOpen = false; GMCMenuFlatPresetOpen = false; GMCMenuBuffetOpen = false; GMCMenuExperimentsOpen = false; // Q218: openFresh starts on the create page itself
	GMCMenuDataPacksOpen = false; GMCMenuDataPacksEnabled = { TEXT("vanilla") }; GMCMenuDataPacksDisabled.Reset(); GMCMenuInitialDisabledPacks.Empty(); // Q344: DataPackConfig DEFAULT = (["vanilla"], []) (DataPackConfig.java:9)
	GMCMenuCreateScreen.SavesFolder = FPaths::ProjectSavedDir() / TEXT("BundledServer"); // the bundled server's world root (MCMenu_StartSingleplayer ServerDir)
	GMCMenuCreateScreen.Open(); // init + uiState defaults; SetName probes an available folder name in SavesFolder (WorldCreationUiState.java:88-92)
	static const TFunction<void()> CreateNow = []()
	{
		// createNewWorld (CreateWorldScreen.java:333-349): the world folder
		// server creates it on first boot, so level-name is that name below Saved/BundledServer. createLevelSettings
		// (:351-362): gameMode.gameType, DifficultySettings(difficulty, hardcore), options().generateStructures().
		FMCWorldProps P;
		P.LevelName = GMCMenuCreateScreen.TargetFolder;                                       // :336 getTargetFolder (findAvailableName result, WorldCreationUiState.java:94-114)
		P.LevelSeed = GMCMenuCreateScreen.Seed.TrimStartAndEnd();                             // the seed text as typed; empty keeps today's level-seed=
		P.GameMode = MCCreateWorld_GameModeName(GMCMenuCreateScreen.GetGameMode());           // :357 getGameMode().gameType (WorldCreationUiState.java:292-311)
		P.Difficulty = FString::FromInt(GMCMenuCreateScreen.GetDifficulty());                 // :358 getDifficulty (0 peaceful .. 3 hard, Difficulty.java:11-14)
		P.Hardcore = GMCMenuCreateScreen.IsHardcore() ? TEXT("true") : TEXT("false");         // :358 isHardcore
		P.GenerateStructures = GMCMenuCreateScreen.IsGenerateStructures() ? TEXT("true") : TEXT("false"); // :360 options().generateStructures()
		const bool bDebugWorld = GMCMenuCreateScreen.bDebug; // createLevelSettings(isDebug) (:351-354): spectator, peaceful, not hardcore, commands allowed, the default packs
		if (bDebugWorld) { P.Difficulty = TEXT("0"); GMCMenuGameRulesApplied.Reset(); GMCMenuGameRulesApplied.Add(TEXT("advance_time"), TEXT("false")); GMCMenuDataPacksEnabled = { TEXT("vanilla") }; GMCMenuDataPacksDisabled.Reset(); } // :307-309 the default rules with ADVANCE_TIME off
		P.bBonusChest = GMCMenuCreateScreen.IsBonusChest(); P.DisplayName = GMCMenuCreateScreen.Name.TrimStartAndEnd();
		static const TCHAR* TypeKeys[6] = { TEXT("minecraft:normal"), TEXT("minecraft:flat"), TEXT("minecraft:large_biomes"), TEXT("minecraft:amplified"), TEXT("minecraft:single_biome_surface"), TEXT("minecraft:debug_all_block_states") }; // NORMAL preset order (WorldPresetTagsProvider.java:18-23; WorldType index, MCCreateWorldScreen.h:26)
		P.LevelType = TypeKeys[FMath::Clamp(GMCMenuCreateScreen.WorldType, 0, 5)];
		if (GMCMenuCreateScreen.WorldType == 1) // Q218: the flat settings are the uiState overworld generator (PresetEditor.java:38,50-55)
		{
			if (GMCMenuFlatSettings.Layers.Num() == 0) GMCMenuFlatSettings = MCFlat_FromString(TEXT("")); // never opened -> FlatLevelGeneratorSettings.getDefault (FlatLevelGeneratorSettings.java:207-219)
			P.GeneratorSettings = MCFlatGeneratorSettingsLine(GMCMenuFlatSettings); // the full generator-settings= line (DedicatedServerProperties.java:145, parsed only for FLAT at :286-293)
		}
		// Q344: initial-enabled-packs = the enabled pack ids joined "," (DedicatedServerProperties.java:156-159);
		// the default is "vanilla" until the data pack screen changes it (DataPackConfig.java:9).
		FString PacksLine;
		for (const FString& Id : GMCMenuDataPacksEnabled)
		{
			if (!PacksLine.IsEmpty()) PacksLine += TEXT(",");
			PacksLine += Id;
		}
		P.InitialEnabledPacks = PacksLine;
		// Q344: initial-disabled-packs = the available but unselected ids joined "," (DedicatedServerProperties.java:158).
		FString DisabledLine;
		for (const FString& Id : GMCMenuDataPacksDisabled)
		{
			if (!DisabledLine.IsEmpty()) DisabledLine += TEXT(",");
			DisabledLine += Id;
		}
		GMCMenuInitialDisabledPacks = DisabledLine;
		if (GMCMenuRealmCreate) // RealmsCreateWorldFlow.createWorld: the level data go to the realm
		{
			FMCRealmsNewWorld N; const bool bHard = GMCMenuCreateScreen.IsHardcore(); FString Biome = GMCMenuCreateScreen.WorldType == 4 ? (GMCMenuSingleBiome.IsEmpty() ? FString(TEXT("minecraft:plains")) : GMCMenuSingleBiome) : FString(); if (!Biome.IsEmpty() && !Biome.Contains(TEXT(":"))) Biome = TEXT("minecraft:") + Biome;
			N.Values = { P.DisplayName, bHard ? FString(TEXT("survival")) : P.GameMode, P.Difficulty, bHard ? TEXT("1") : TEXT("0"), GMCMenuCreateScreen.IsAllowCommands() ? TEXT("1") : TEXT("0"), P.LevelSeed, GMCMenuCreateScreen.IsGenerateStructures() ? TEXT("1") : TEXT("0"), P.bBonusChest ? TEXT("1") : TEXT("0"), P.LevelType, Biome, P.InitialEnabledPacks, GMCMenuInitialDisabledPacks };
			N.Rules = GMCMenuGameRulesApplied; if (GMCMenuCreateScreen.WorldType == 1) N.Values.Add(P.GeneratorSettings.RightChop(19)); /* the JSON after "generator-settings=" */ N.CopyPacks = [](const FString& To) { MCMenu_CopyTempDataPacks(To); };
			const TFunction<void(const FMCRealmsNewWorld&)> Give = MoveTemp(GMCMenuRealmCreate); GMCMenuRealmCreate = nullptr; GMCMenuRealmCancel = nullptr; GMCMenuGameRulesApplied.Reset(); GMCMenuScreen = EMCMenuScreen::Title; Give(N); return;
		}
		// Q205 gap 1: keep the typed world name — the server names the world after its folder, so the name goes into
		// mcunreal_name.txt inside the new world folder; MCMenu_FillWorldList reads it first (new folder, nothing overwritten).
		const FString TypedWorldName = GMCMenuCreateScreen.Name.TrimStartAndEnd(); // uiState name as typed (WorldCreationUiState.java:33)
		const FString NewWorldDir = FPaths::ProjectSavedDir() / TEXT("BundledServer") / P.LevelName; // the world root of MCMenu_FillWorldList
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*NewWorldDir);
		if (!TypedWorldName.IsEmpty()) FFileHelper::SaveStringToFile(TypedWorldName, *(NewWorldDir / TEXT("mcunreal_name.txt")));
		// Q437b: store the allow-commands flag of the new world (uiState.isAllowCommands, WorldCreationUiState.java:151-159: debug true, hardcore false,
		// null -> gameMode == CREATIVE). The folder was just created above like mcunreal_name.txt, so the server boot finds it.
		MCWorld_SetAllowCommands(NewWorldDir, GMCMenuCreateScreen.IsAllowCommands());
		MCMenu_CopyTempDataPacks(NewWorldDir / TEXT("datapacks")); // createNewWorldDirectory copies the temp datapacks into the new world (CreateWorldScreen.java:564-585)
		GMCMenuJoinFolder = P.LevelName; // same route as MCMenu_JoinWorld: the level-name MCMenu_StartSingleplayer writes
		const auto Start = [P] { GMCMenuScreen = EMCMenuScreen::Title; /* the boot status line draws on the title page, as MCMenu_OpenWorld does */ MCMenu_StartSingleplayer(P); };
		if (GMCMenuCreateScreen.WorldType != 4 || GMCMenuSingleBiome.IsEmpty() || GMCMenuSingleBiome == TEXT("minecraft:plains")) { MCMenu_MessageStep(TEXT("createWorld.preparing"), Start); return; } // createNewWorld (:338)
		// The server's properties have no word for the biome of a single biome world: the world tool writes the level data first, the server then opens it.
		MCWorldRepair_Create(P.LevelName, { P.DisplayName.IsEmpty() ? P.LevelName : P.DisplayName, GMCMenuCreateScreen.IsHardcore() ? FString(TEXT("survival")) : P.GameMode, P.Difficulty, GMCMenuCreateScreen.IsHardcore() ? TEXT("1") : TEXT("0"), GMCMenuCreateScreen.IsAllowCommands() ? TEXT("1") : TEXT("0"),
			P.LevelSeed, GMCMenuCreateScreen.IsGenerateStructures() ? TEXT("1") : TEXT("0"), P.bBonusChest ? TEXT("1") : TEXT("0"), P.LevelType, GMCMenuSingleBiome.Contains(TEXT(":")) ? GMCMenuSingleBiome : TEXT("minecraft:") + GMCMenuSingleBiome, P.InitialEnabledPacks, GMCMenuInitialDisabledPacks },
			[Start, Folder = P.LevelName](bool bOk) { if (bOk) Start(); else UE_LOG(LogMCUnreal, Error, TEXT("create world '%s': the level data could not be written"), *Folder); }); // else popScreen: the create page is still there
	};
	GMCMenuCreateScreen.OnCreate = []()
	{
		// WorldOpenFlows.confirmWorldCreation (:275-304): skipWarning = !recreated && stable registries; the features of the experiments make the settings experimental.
		bool bExperimental = false; for (const FMCExpPack& Pk : GMCMenuExpPacks) bExperimental |= GMCMenuDataPacksEnabled.Contains(Pk.Id);
		if (!GMCMenuCreateScreen.bRecreated || !bExperimental || GMCMenuCreateScreen.bDebug) { CreateNow(); return; }
		MCWorldRepair_Confirm(MCPlainText(MCLang(TEXT("selectWorld.warning.experimental.title"))), MCPlainText(MCLang(TEXT("selectWorld.warning.experimental.question"))), TEXT("gui.yes"), TEXT("gui.no"), [](bool bYes) { if (bYes) CreateNow(); });
	};
	GMCMenuCreateScreen.OnCancel = []()
	{
		// popScreen (CreateWorldScreen.java:383-386): onClose from the world list is returnToScreen
		// (SelectWorldScreen.java:86); from Singleplayer with no worlds it is setScreen(null) -> title (WorldSelectionList.java:175).
		GMCMenuGameRulesApplied.Reset(); // Q205 gap 2: the discarded create page takes its rules with it, they must not leak into a later join
		if (!GMCMenuTempDataPackDir.IsEmpty()) { FPlatformFileManager::Get().GetPlatformFile().DeleteDirectoryRecursively(*GMCMenuTempDataPackDir); GMCMenuTempDataPackDir.Empty(); } // Q344: removeTempDataPackDir on popScreen (CreateWorldScreen.java:383-386,537-553)
		if (GMCMenuRealmCancel) { const TFunction<void()> Back = MoveTemp(GMCMenuRealmCancel); GMCMenuRealmCreate = nullptr; GMCMenuRealmCancel = nullptr; GMCMenuScreen = EMCMenuScreen::Title; Back(); return; } // back to the reset screen of the realm
		GMCMenuScreen = GMCMenuWorldScreen.AllWorlds.Num() > 0 ? EMCMenuScreen::WorldList : EMCMenuScreen::Title;
	};
	GMCMenuCreateScreen.OnGameRules = []()
	{
		// openGameRulesScreen (CreateWorldScreen.java:720-731): a copy of the uiState game rules into a
		// WorldCreationGameRulesScreen; usable outside a world — Open(false) lists the defaults at once (WCS:12-15).
		GMCMenuGameRules.Open(/*bInWorld=*/false);
		GMCMenuGameRules.Preset(GMCMenuGameRulesApplied); // the rules changed earlier on the create world screen (MCGameRulesScreen.h Preset)
		GMCMenuGameRules.OnDone = [](const TMap<FString,FString>& Changed)
		{
			// closeAndApplyChanges (WorldCreationGameRulesScreen.java:18-20) + gameRules.ifPresent(uiState::setGameRules)
			// (CreateWorldScreen.java:726-727): back to the create screen with the rules applied.
			GMCMenuGameRulesOpen = false;
			GMCMenuGameRulesApplied = Changed;
		};
		GMCMenuGameRules.OnCancel = []() { GMCMenuGameRulesOpen = false; }; // onClose -> closeAndDiscardChanges (WorldCreationGameRulesScreen.java:22-25)
		GMCMenuGameRulesOpen = true;
	};
	GMCMenuCreateScreen.OnCustomise = []()
	{
		// openPresetEditor (CreateWorldScreen.java:788-793 -> PresetEditor.java:28-46): FLAT opens CreateFlatWorldScreen
		// with the current flat settings (default FlatLevelGeneratorSettings.getDefault, PE:39-41); SINGLE_BIOME_SURFACE
		// opens CreateBuffetWorldScreen seeded with the applied biome (CBWS:48-49; the preset default is
		// FixedBiomeSource(plains), WorldPresets.java:149).
		if (GMCMenuCreateScreen.WorldType == 1)
		{
			if (GMCMenuFlatSettings.Layers.Num() == 0) GMCMenuFlatSettings = MCFlat_FromString(TEXT("")); // getDefault (FlatLevelGeneratorSettings.java:207-219)
			GMCMenuFlatScreen.Open(GMCMenuFlatSettings.Layers, GMCMenuFlatSettings.Biome); static_cast<FMCFlatExtras&>(GMCMenuFlatScreen) = GMCMenuFlatSettings; // init (CreateFlatWorldScreen.java:91-92)
			GMCMenuFlatPresetOpen = false;
			GMCMenuFlatOpen = true;
		}
		else if (GMCMenuCreateScreen.WorldType == 4)
		{
			GMCMenuBuffetScreen.Open(GMCMenuSingleBiome); // init (CreateBuffetWorldScreen.java:58-76); empty falls back to plains (CBWS:48)
			GMCMenuBuffetOpen = true;
		}
	};
	GMCMenuCreateScreen.OnExperiments = []()
	{
		// the experiments button (CreateWorldScreen.java:414-423 openExperimentsScreen); from here isDataPackScreen =
		// false (:420), so the confirm screen never appears (:451). Packs seeded in FeatureFlags registry order (FF:34-37).
		if (GMCMenuExpPacks.Num() == 0) GMCMenuExpPacks = MCMenu_FeaturePacks();
		GMCMenuExperiments.Open(GMCMenuExpPacks); // ES:43-49: repository order with the current selected state
		GMCMenuExperimentsOpen = true;
	};
	GMCMenuCreateScreen.OnDataPacks = []()
	{
		// the Data Packs button (CreateWorldScreen.java:713-717) -> openDataPackSelectionScreen (:425-439): a
		// PackSelectionScreen titled dataPack.title (:435) over a repository of the temporary datapacks dir (:615-628).
		if (GMCMenuTempDataPackDir.IsEmpty()) // getOrCreateTempDataPackDir (:400-412): Files.createTempDirectory("mcworld-")
		{
			GMCMenuTempDataPackDir = FString(FPlatformProcess::UserTempDir()) / FString::Printf(TEXT("mcworld-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*GMCMenuTempDataPackDir);
		}
		if (GMCMenuExpPacks.Num() == 0) GMCMenuExpPacks = MCMenu_FeaturePacks(); // the FEATURE packs (Main.java:159-183)
		// The repository listing: vanilla, the FEATURE packs and the temp folder packs, sorted by id (MCMenu_DataRepoPacks).
		const TArray<FMCPackScreen::FPack> Repo = MCMenu_DataRepoPacks();
		TArray<FMCPackScreen::FPack> Avail = Repo, Sel;
		for (const FString& Id : GMCMenuDataPacksEnabled) // setSelected keeps the enabled order (CreateWorldScreen.java:624-627; PackRepository.java:82-92 rebuildSelected)
			for (int32 I = 0; I < Avail.Num(); ++I)
				if (Avail[I].Id == Id) { Sel.Add(Avail[I]); Avail.RemoveAt(I); break; }
		GMCMenuDataPackScreen.PackDir = GMCMenuTempDataPackDir; GMCMenuDataPackScreen.Open(Avail, Sel); // init (PackSelectionScreen.java:109-126); init reloads the repository once (:125)
		GMCMenuDataPackScreen.OnOpenFolder = []() { FPlatformProcess::ExploreFolder(*GMCMenuTempDataPackDir); }; // Blaze3D.openPath(packDir) (PackSelectionScreen.java:121)
		GMCMenuDataPackScreen.OnDone = [](const TArray<FString>& Ids) { MCMenu_TryDataPacks(Ids, true); }; // onClose -> commit -> output = tryApplyNewDataPacks (PackSelectionScreen.java:92-96, CreateWorldScreen.java:433)
		GMCMenuDataPacksOpen = true;
		GMCMenuDataPackReloadAt = FPlatformTime::Seconds() + 1.0; // Q350: the watcher reloads the folder about once a second while the screen is open (PackSelectionScreen.java:69,177-192)
	};
	GMCMenuExperiments.OnDone = [](const TArray<FMCExpPack>& Selected)
	{
		// onDone (ES:97-108) -> tryApplyNewDataPacks (CreateWorldScreen.java:441-462): the enabled config takes vanilla
		// when it is selected plus the selected experiment ids; the toggle state follows the selection.
		TArray<FString> Enabled;
		if (GMCMenuDataPacksEnabled.Contains(TEXT("vanilla"))) Enabled.Add(TEXT("vanilla")); // DataPackConfig DEFAULT (DataPackConfig.java:9)
		for (const FMCExpPack& Pk : Selected) Enabled.Add(Pk.Id);
		MCMenu_TryDataPacks(Enabled, false);
		GMCMenuExperimentsOpen = false;
	};
	GMCMenuExperiments.OnCancel = []() { GMCMenuExperimentsOpen = false; }; // onClose (ES:69,93-95) -> back to the create screen
	GMCMenuBuffetScreen.OnDone = [](const FString& Biome)
	{
		// done (CreateBuffetWorldScreen.java:68-71): applySettings.accept(biome) -> uiState.updateDimensions
		// (fixedBiomeConfigurator, PresetEditor.java:45,57-64), then onClose.
		GMCMenuSingleBiome = Biome;
		GMCMenuBuffetOpen = false;
	};
	GMCMenuBuffetScreen.OnCancel = []() { GMCMenuBuffetOpen = false; }; // cancel / escape -> onClose (CBWS:53-55,72)
	GMCMenuScreen = EMCMenuScreen::CreateWorld;
}

// UE EKeys -> the GLFW/vk codes the screens use (MCEditBox KeyEvent.java:9-18 convention).
static int32 MCMenu_Vk(const FKey& Key, bool bCtrl)
{
	if (Key == EKeys::Escape) return 41;
	if (Key == EKeys::Enter) return 40;          // KEY_RETURN (InputConstants.java)
	if (Key == EKeys::SpaceBar) return 44;       // KEY_SPACE
	if (Key == EKeys::X) return bCtrl ? 120 : 0; // isCut; Unreal reports the keypad Enter as EKeys::Enter
	if (Key == EKeys::Tab) return 9;             // KEYCODE_TAB (InputConstants.java:191)
	if (Key == EKeys::Up) return 1073741906;
	if (Key == EKeys::Down) return 1073741905;
	if (Key == EKeys::Left) return 1073741904;
	if (Key == EKeys::Right) return 1073741903;
	if (Key == EKeys::BackSpace) return 8;
	if (Key == EKeys::Delete) return 127;
	if (Key == EKeys::Home) return 1073741898;
	if (Key == EKeys::End) return 1073741901;
	if (Key == EKeys::F5) return 1073741886;     // refreshServerList shortcut (JoinMultiplayerScreen.java:230-233)
	if (Key == EKeys::A) return 97;              // ctrl A/C/V/X edit-box shortcuts (EditBox.java:327-346)
	if (Key == EKeys::C) return 99;
	if (Key == EKeys::V) return 118;
	return 0;
}

// ---------------------------------------------------------------------------
// Bundled server state (JOB 3)
// ---------------------------------------------------------------------------
#if MC_PUBLIC
static const TCHAR* GBundledJarSource = TEXT("");
#else
static const TCHAR* GBundledJarSource =
	TEXT("C:/paper-server/versions/26.4.1/paper-26.4.1.jar");
#endif
// Everything about Paper from here on is the fallback behind -mcpaper; the own worlds run on Minecraft's own server code (tools/ownserver, Net/MCOwnServer.h).
// The patched server jar has NO Class-Path manifest (checked run-42: Main-Class only), so it
// needs paperclip's runtime library tree (nested, so an explicit recursive @argfile classpath —
// see MCMenu_StartSingleplayer). Copy the 84M libraries/ out of the reference root (read-only).
#if MC_PUBLIC
static const TCHAR* GBundledLibSource = TEXT("");
#else
static const TCHAR* GBundledLibSource =
	TEXT("C:/paper-server/libraries");
#endif
static FProcHandle GBundledProc;
static uint32 GBundledPid = 0;
static void* GBundledStdOut = nullptr; // parent read end (child stdout)
static void* GBundledStdIn = nullptr;  // parent write end (child stdin)
static FString GBundledOutBuffer;
static FString GBundledLogPath; // cmd /c redirect target: java stdout+stderr land here
static bool GBundledDoneLogged = false;
static double GBundledStartMs = 0.0;

// Q460: the own-world boot's LevelLoadingScreen — ONE object from doWorldLoad's setScreen (Minecraft.java:2156-2157) that stays up
// through ServerStarting and Joining, so the page never swaps or jumps back between the two boot states.
FMCLevelLoadingScreen GMCBootLoadingScreen;
float GMCBootProgressTarget = 0; // serverProgress stand-in: "Preparing spawn area: N%" / 100 (LoggingLevelLoadListener.java:62-63)
bool GMCBootOwnWorld = false;    // MCMenu_StartSingleplayer owns the Joining page with the boot screen, not the ConnectScreen
static int64 GMCBootLastNarrationMs = -1; // LevelLoadingScreen.lastNarration starts at -1 (LLS:33)

// Q460: a fresh boot screen (ctor: smoothedProgress 0, lastNarration -1, LLS:32-33) for a new own-world start.
static void MCMenu_ResetBootLoad()
{
	GMCBootLoadingScreen = FMCLevelLoadingScreen();
	GMCBootLoadingScreen.Reason = MCLoadingOther; // Reason.OTHER of the integrated-server boot (Minecraft.java:2156)
	GMCBootProgressTarget = 0;
	GMCBootOwnWorld = true;
	GMCBootLastNarrationMs = -1;
}

// Q460: the boot screen's title narration (LevelLoadingScreen.java:91-95): every 2000 ms it triggers an immediate narration of the
// title "loading.progress" = Mth.floor(serverProgress() * 100.0F) (LLS:73-77), spoken via Screen.runNarration -> saySystemNow (Screen.java:619).
static void MCMenu_NarrateBootLoad(const int64 NowMs)
{
	if (!GMCBootLoadingScreen.bHasProgress) return;               // updateNarratedWidget stays silent while serverStage is null (LLS:74)
	if (NowMs - GMCBootLastNarrationMs > 2000)                    // :92 current - lastNarration > NARRATION_DELAY_MS (:29)
	{
		GMCBootLastNarrationMs = NowMs;                           // :93
		FString Narr = MCLang(TEXT("loading.progress"));          // "%s%%" (MCLang.generated.h:5435)
		Narr.ReplaceInline(TEXT("%s"), *FString::Printf(TEXT("%d"), FMath::FloorToInt(GMCBootProgressTarget * 100.0F))); // :75 Mth.floor(serverProgress() * 100.0F)
		GMCNarrator.SaySystemNow(Narr);                           // Screen.java:619 narrator.saySystemNow(narration)
	}
}

void MCMenu_KillBundledServer(); // defined below; used by the OnExit shutdown hook
static void MCMenu_BundledShutdown()
{
	// Run-60: a graceful exit that races the world-meshing storm can skip this hook entirely
	// (log ended mid-mesh, no 'stop' line, java orphaned). Never gate on IsValid — KillBundledServer
	// falls back to a raw tree taskkill on GBundledPid when the handle is gone.
	GMCLanShare.Stop(); // Q389: the LAN share ends with the program (IntegratedServer.stopServer -> teardownPublishedState, IntegratedServer.java:412-415,377-381)
	if (GBundledPid != 0)
		MCMenu_KillBundledServer();
}

static void MCMenu_CloseBundledHandles()
{
	if (GBundledStdOut) { ::CloseHandle((HANDLE)GBundledStdOut); GBundledStdOut = nullptr; }
	if (GBundledStdIn)  { ::CloseHandle((HANDLE)GBundledStdIn);  GBundledStdIn = nullptr; }
	GBundledProc = FProcHandle();
	GBundledPid = 0;
}

// Q384: the title action switch, shared by mouse and keyboard. The mouse path is UMCMainMenuWidget::
// HandleMenuClick below; the keyboard path is FMCMenuLeaf::OnKeyDown — vanilla Screen.keyPressed
// (Screen.java:134-165) gives the selection keys to the focused button, whose onPress runs the same
// TitleScreen.java:172-236 branches as a click. PC = the controller for Quit; GuiW/GuiH = the GUI size
// of the last paint (the SafetyScreen rect, GMCMenuWarning.Open).
static void MCMenu_RunTitleAction(EMCTitleAction A, APlayerController* PC, int32 GuiW, int32 GuiH)
{
	if ((A == EMCTitleAction::Multiplayer || A == EMCTitleAction::Realms) && !MCStartNotices_MultiplayerDisabledKey().IsEmpty()) return; // active = multiplayerAllowed (TitleScreen.java:200-213)
	switch (A)
	{
	case EMCTitleAction::Realms:
		MCRealms_Open(); // TitleScreen.java:207-213
		return;
	case EMCTitleAction::Singleplayer:
		// Q177: TitleScreen.java:188-204 singleplayer -> SelectWorldScreen; Q197: with no world at
		// all the list opens CreateWorldScreen instead (WorldSelectionList.java:170-176 handleNewLevels).
		{ FMCWorldListScreen& S = GMCMenuWorldScreen; S.SearchBox.Value.Reset(); S.SearchBox.Cursor = S.SearchBox.Highlight = S.SearchBox.DisplayPos = 0; S.bEditFocus = true; S.Selected = -1; S.ScrollAmount = 0; } // a new SelectWorldScreen each time (TitleScreen.java:187): empty search, nothing chosen
		MCMenu_FillWorldList();
		if (GMCMenuErrorOpen) return; // Q276: the ErrorScreen replaces the world list when the folder cannot be listed (WorldSelectionList.java:200-204,242-244)
		if (GMCMenuWorldScreen.AllWorlds.Num() == 0) MCMenu_MessageStep(TEXT("createWorld.preparing"), [] { MCMenu_OpenCreateWorld(); }); // openCreateWorldScreen (:177)
		else GMCMenuScreen = EMCMenuScreen::WorldList;
		return;
	case EMCTitleAction::Multiplayer:
		// TitleScreen.java:203-206: skipMultiplayerWarning ? JoinMultiplayerScreen : SafetyScreen. The console
		// paths (MCMenuGo serverlist, mc.connect.*) call MCMenu_EnterServerList directly and never show it.
		if (GMCOptions.Get(TEXT("skipMultiplayerWarning")) != 0.0) MCMenu_EnterServerList();
		else
		{
			GMCMenuWarning.Open(GuiW, GuiH);
			GMCMenuWarning.Accept = [](bool bChecked)
			{
				if (!bChecked) return; // stopShowing not selected (SafetyScreen.java:27-31)
				GMCOptions.Set(TEXT("skipMultiplayerWarning"), 1.0); // options.skipMultiplayerWarning = true (SS:29)
				GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); // options.save() (SS:30)
			};
			GMCMenuWarning.Proceed = []()
			{
				GMCMenuWarningOpen = false; // SS:32
				MCMenu_EnterServerList();
			};
			GMCMenuWarning.Back = []() { GMCMenuWarningOpen = false; }; // onClose -> setScreen(previous) = title (SS:39-41)
			GMCMenuWarningOpen = true;
		}
		return;
	case EMCTitleAction::Options:
		// TitleScreen.java:149
		GMCMenuOptionsFromTitle = false; // Q227: the grid, not the title-icon Language/Accessibility page
		GMCMenuOptionsOpen = true;
		GMCMenuOptions.Open(FMCOptionsScreens::EPage::Main);
		return;
	case EMCTitleAction::Quit:
	{
		const auto Stop = [PC = TWeakObjectPtr<APlayerController>(PC)] { MCMenu_KillBundledServer(); if (PC.IsValid()) PC->ConsoleCommand(TEXT("Quit")); };
		if (!GMCReportUi.AskDraft(/*bQuit=*/true, /*bOnlyUnreportableLater=*/false, Stop, [] {})) Stop(); // draftReportHandled(minecraft, this, minecraft::stop, true) (TitleScreen.java:161)
		return;
	}
	case EMCTitleAction::Friends:
		// TitleScreen.java:128-137: the FriendsButton onPress runs OnlineOptionsScreen.confirmFriendsListEnabled
		// (OOS:49-53): the friend list is enabled (the project default, MCOptionsScreens.h:40, like the Online
		// page's friendsList row) ->
		// ported, so the accepted path applies directly (as MCOptionsScreens.cpp:538).
		GMCMenuFriends.OnClose = []() { GMCMenuFriends.bOpen = false; }; // onClose -> setScreen(backgroundScreen) = the title (FOS:212-214)
		GMCMenuFriends.Open(); // FOS:94-116 init + refreshLists; no account service in P, the lists stay empty (MCFriendsScreen.h)
		return;
	case EMCTitleAction::Language:
		// TitleScreen.java:138-143
		// options screen's Language page; lastScreen = the title (:140).
		GMCMenuOptionsFromTitle = true;
		GMCMenuOptionsOpen = true;
		GMCMenuOptions.Open(FMCOptionsScreens::EPage::Language);
		return;
	case EMCTitleAction::Accessibility:
		// TitleScreen.java:144-147 :145
		GMCMenuOptionsFromTitle = true;
		GMCMenuOptionsOpen = true;
		GMCMenuOptions.Open(FMCOptionsScreens::EPage::Accessibility);
		return;
	case EMCTitleAction::Copyright:
		// Q338: TitleScreen.java:166-169: the copyright PlainTextButton opens CreditsAndAttributionScreen(this). The port is the
		// options' Credits page (MCOptionsScreens.cpp:44); Done/Escape there land on Main, which closes back to the title (:2000-2006).
		GMCMenuOptionsFromTitle = true;
		GMCMenuOptionsOpen = true;
		GMCMenuOptions.Open(FMCOptionsScreens::EPage::Credits);
		return;
	default:
		return;
	}
}

// ---------------------------------------------------------------------------
// Q198: world list Edit / Delete / Recreate (WorldSelectionList.java:619-737, EditWorldScreen.java).
// ---------------------------------------------------------------------------
static bool MCMenu_BundledRunning()
{
	// Same convention as MCMenu_TickBundledServer (:992): only IsProcRunning reports death —
	// FProcHandle::IsValid stays true after the child exited.
	return GBundledPid != 0 && GBundledProc.IsValid() && FPlatformProcess::IsProcRunning(GBundledProc);
}

static bool GBundledStopAsked = false;    // "stop" was sent, it is saving
bool MCMenu_OwnServerEnd(int32& OutCode, FString& OutLog) // for Gui/MCOwnCrash.cpp: has the server that this game started ended, with which code, and where is what it wrote
{
	OutLog = GBundledLogPath; OutCode = 0; if (!GBundledProc.IsValid() || FPlatformProcess::IsProcRunning(GBundledProc)) return false; FPlatformProcess::GetProcReturnCode(GBundledProc, &OutCode); return true;
}
static FMCWorldProps GBundledWaitProps;   // the world to start once the last server is gone
static double GBundledWaitUntil = 0.0;
static FMCWorldProps GBundledProps;       // what the server was started with
static bool GBundledConverted = false;    // the message about the backup of a world from Paper has been shown
static void MCMenu_AskBundledStop()
{
	const uint8 Stop[] = { 's', 't', 'o', 'p', '\n' };
	if (GBundledStdIn && !GBundledStopAsked) FPlatformProcess::WritePipe(GBundledStdIn, Stop, 5);
	if (!GBundledStopAsked) UE_LOG(LogMCUnreal, Log, TEXT("P6M bundled server: world left, sent 'stop' to PID %u"), GBundledPid);
	GBundledStopAsked = true;
}

bool MCMenu_OwnServerRunning() { return MCMenu_BundledRunning(); }

static FString MCMenu_ServerDir() { return FPaths::ProjectSavedDir() / TEXT("BundledServer"); }
// Mojang's official server jar (mc264-data/server-26.4.1.jar, beside the client's) holds the server and its libraries; mcownserver.jar takes them out once and runs them.
static bool MCMenu_OwnServerFiles(FString& OutJava, FString& OutClasspath)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); OutJava = MCJava(); const FString Own = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcownserver.jar")), Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("OwnServer/") MC_VERSION_NAME), List = Dir / TEXT("classpath.txt");
	const auto Whole = [&] { FString First, Rest; return FFileHelper::LoadFileToString(OutClasspath, *List, FFileHelper::EHashOptions::None, FILEREAD_Silent) && OutClasspath.Split(TEXT(";"), &First, &Rest) && PF.FileExists(*First); };
	if (!PF.FileExists(MCJava()) || !PF.FileExists(*Own)) { UE_LOG(LogMCUnreal, Error, TEXT("P6M own server: %s or %s is missing"), MCJava(), *Own); return false; }
	if (!Whole())
	{
		const IConsoleVariable* DataDir = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.data.dir")); const FString Src = (DataDir ? DataDir->GetString() : FString(TEXT("G:/minecraftunreal/mc264-data"))) / TEXT("server-") MC_VERSION_NAME TEXT(".jar");
		int32 Ret = -1; FString Out, Err; FPlatformProcess::ExecProcess(MCJava(), *FString::Printf(TEXT("-cp \"%s\" mcunreal.Unpack \"%s\" \"%s\""), *Own, *Src, *Dir), &Ret, &Out, &Err); // a second or two, once
		UE_LOG(LogMCUnreal, Log, TEXT("P6M own server: unpacked %s -> %s (%d) %s"), *Src, *Dir, Ret, *Err.Left(400)); if (Ret != 0 || !Whole()) return false;
	}
	OutClasspath = Own + TEXT(";") + OutClasspath.TrimStartAndEnd(); return true;
}
bool MCMenu_ServerFiles(FString& OutJava, FString& OutClasspath)
{
	const FString ServerDir = MCMenu_ServerDir(); IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); PF.CreateDirectoryTree(*ServerDir);
	if (!MCOwnServer::IsPaper()) return MCMenu_OwnServerFiles(OutJava, OutClasspath);
	// Copy the jar out of the read-only reference dir (TASK-P6M: reference dir untouched).
	const FString JarPath = ServerDir / TEXT("paper-") MC_VERSION_NAME TEXT(".jar");
	if (!PF.FileExists(*JarPath))
	{
		if (!PF.CopyFile(*JarPath, GBundledJarSource)) { UE_LOG(LogMCUnreal, Error, TEXT("P6M bundled server: cannot copy jar from %s"), GBundledJarSource); return false; }
		UE_LOG(LogMCUnreal, Log, TEXT("P6M bundled server: copied jar %s -> %s"), GBundledJarSource, *JarPath);
	}
	// Runtime libraries (joptsimple, log4j, guava, netty, ...): one-time recursive copy.
	const FString LibDir = ServerDir / TEXT("libraries");
	if (!PF.DirectoryExists(*LibDir))
	{
		// Signature (GenericPlatformFile.h:947): CopyDirectoryTree(Destination, Source, Overwrite).
		if (!PF.CopyDirectoryTree(*LibDir, GBundledLibSource, /*bOverwriteAllExisting=*/true)) { UE_LOG(LogMCUnreal, Warning, TEXT("P6M bundled server: libraries copy incomplete from %s"), GBundledLibSource); }
		else { UE_LOG(LogMCUnreal, Log, TEXT("P6M bundled server: copied libraries %s -> %s"), GBundledLibSource, *LibDir); }
	}
	// java's wildcard `libraries/*` only matches jars DIRECTLY under libraries/, but paperclip's tree nests them (libraries/net/sf/jopt-simple/jopt-simple/5.0.4/...).
	// Run-44 symptom: NoClassDefFoundError: joptsimple/OptionException despite all 106 jars copied. The callers pass the list in a JDK @argfile: 106 absolute paths
	// (~12.5KB) exceed cmd.exe's 8191-char command line limit.
	OutJava = MCJava(); OutClasspath = FPaths::ConvertRelativePathToFull(JarPath);
	PF.IterateDirectoryRecursively(*LibDir, [&OutClasspath](const TCHAR* Filename, bool bIsDirectory) { if (!bIsDirectory && FPaths::GetExtension(Filename).Equals(TEXT("jar"), ESearchCase::IgnoreCase)) OutClasspath += TEXT(";") + FPaths::ConvertRelativePathToFull(Filename); return true; });
	return PF.FileExists(MCJava());
}
void MCMenu_StopOwnServer() { if (MCMenu_BundledRunning()) MCMenu_AskBundledStop(); }

static FString MCMenu_WorldDir(const FString& Folder)
{
	return FPaths::ProjectSavedDir() / TEXT("BundledServer") / Folder; // the world root of MCMenu_FillWorldList (:117)
}

static FString MCMenu_EntryDisplayName(const FMCWorldListScreen::FEntry& E)
{
	return E.Name.IsEmpty() ? E.Folder : E.Name; // getLevelName (LevelSummary.java:54-56)
}

// Q198: NBT serializer — the project has no writer (grep FMCNbt_Write: nothing), so this mirrors
// NbtIo.writeCompressed: big-endian [type][short name length][name][payload].
static void MCNbt_WU16(TArray<uint8>& Out, uint16 V) { Out.Add((uint8)(V >> 8)); Out.Add((uint8)V); }
static void MCNbt_WI32(TArray<uint8>& Out, int32 V)
{
	const uint32 U = (uint32)V;
	for (int32 I = 0; I < 4; ++I) Out.Add((uint8)(U >> (24 - I * 8)));
}
static void MCNbt_WI64(TArray<uint8>& Out, int64 V)
{
	const uint64 U = (uint64)V;
	for (int32 I = 0; I < 8; ++I) Out.Add((uint8)(U >> (56 - I * 8)));
}
static void MCNbt_WStr(TArray<uint8>& Out, const FString& S) // NBT string = short UTF-8 byte length + bytes (NbtIo.writeUtf)
{
	const FTCHARToUTF8 Conv(*S);
	MCNbt_WU16(Out, (uint16)Conv.Length());
	Out.Append(reinterpret_cast<const uint8*>(Conv.Get()), Conv.Length());
}
static void MCNbt_WTag(TArray<uint8>& Out, const FNbtTag& Tag) // payload only, no type/name prefix
{
	switch (Tag.Type)
	{
	case ENbtType::End: break;
	case ENbtType::Byte: Out.Add((uint8)Tag.B); break;
	case ENbtType::Short: MCNbt_WU16(Out, (uint16)Tag.S); break;
	case ENbtType::Int: MCNbt_WI32(Out, Tag.I); break;
	case ENbtType::Long: MCNbt_WI64(Out, Tag.L); break;
	case ENbtType::Float: { uint32 Bits; FMemory::Memcpy(&Bits, &Tag.F, 4); MCNbt_WI32(Out, (int32)Bits); } break;
	case ENbtType::Double: { uint64 Bits; FMemory::Memcpy(&Bits, &Tag.D, 8); MCNbt_WI64(Out, (int64)Bits); } break;
	case ENbtType::ByteArray: MCNbt_WI32(Out, Tag.ByteArray.Num()); Out.Append(Tag.ByteArray); break;
	case ENbtType::String: MCNbt_WStr(Out, Tag.Str); break;
	case ENbtType::List:
		Out.Add((uint8)(Tag.List.Num() > 0 && Tag.List[0] ? (uint8)Tag.List[0]->Type : (uint8)ENbtType::End)); // element type byte
		MCNbt_WI32(Out, Tag.List.Num());
		for (const TUniquePtr<FNbtTag>& Child : Tag.List) if (Child) MCNbt_WTag(Out, *Child);
		break;
	case ENbtType::Compound:
		for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : Tag.Compound)
		{
			if (!KV.Value) continue;
			Out.Add((uint8)KV.Value->Type); // entry type, then the name, then the payload
			MCNbt_WStr(Out, KV.Key);
			MCNbt_WTag(Out, *KV.Value);
		}
		Out.Add((uint8)ENbtType::End); // CompoundTag.write closes every compound with a zero byte
		break;
	case ENbtType::IntArray:
		MCNbt_WI32(Out, Tag.IntArray.Num());
		for (int32 V : Tag.IntArray) MCNbt_WI32(Out, V);
		break;
	case ENbtType::LongArray:
		MCNbt_WI32(Out, Tag.LongArray.Num());
		for (int64 V : Tag.LongArray) MCNbt_WI64(Out, V);
		break;
	}
}

// Q198: gzip deflate for the rewritten level.dat — the same direct zlib path as the inflate in
// MCWorldListScreen.cpp:445-456; deflateInit2 with 16 + MAX_WBITS (gzip wrapper, NbtIo.writeCompressed).
static bool MCMenu_GzipDeflate(const TArray<uint8>& Plain, TArray<uint8>& OutGz)
{
	OutGz.SetNumUninitialized(Plain.Num() + Plain.Num() / 3 + 128); // deflate stored-block bound + gzip header/footer
	z_stream Stream;
	FMemory::Memzero(&Stream, sizeof(Stream));
	Stream.next_in = const_cast<Bytef*>(Plain.GetData());
	Stream.avail_in = Plain.Num();
	Stream.next_out = OutGz.GetData();
	Stream.avail_out = OutGz.Num();
	const int InitResult = deflateInit2(&Stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
	const int RunResult = InitResult == Z_OK ? deflate(&Stream, Z_FINISH) : InitResult;
	const int32 OutLen = RunResult == Z_STREAM_END ? (int32)Stream.total_out : 0; // total_out is the truth, as in MCWorldListScreen.cpp:454
	deflateEnd(&Stream);
	if (OutLen <= 0) return false;
	OutGz.SetNum(OutLen);
	return true;
}

// Q198: the Save button — modifyLevelDataWithoutDatafix (LevelStorageSource.java:647-663): read the
// raw level.dat, putString("LevelName", newName.trim()) in the Data compound, then saveLevelData
// (:580-592) writes a temp file and Util.safeReplaceFile. Card: temp = level.dat_new, then the old
// file renames to level.dat_old and the new one to level.dat.
static bool MCMenu_SaveLevelName(const FString& Folder, const FString& NewName)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	if (MCMenu_WorldInUse(Folder)) return false; // the session lock: a world that is being played cannot be edited
	const FString WorldPath = MCMenu_WorldDir(Folder);
	const FString DataFile = WorldPath / TEXT("level.dat"); // LevelResource.LEVEL_DATA_FILE (LevelResource.java:8)
	TArray<uint8> Gz;
	if (!FFileHelper::LoadFileToArray(Gz, *DataFile)) return false;
	TArray<uint8> Raw;
	Raw.SetNumUninitialized(16 * 1024 * 1024); // the same 16MB scratch as MCWorldList_ReadLevelDat (MCWorldListScreen.cpp:444)
	z_stream Stream;
	FMemory::Memzero(&Stream, sizeof(Stream));
	Stream.next_in = const_cast<Bytef*>(Gz.GetData());
	Stream.avail_in = Gz.Num();
	Stream.next_out = Raw.GetData();
	Stream.avail_out = Raw.Num();
	const int InitResult = inflateInit2(&Stream, 16 + MAX_WBITS); // gzip wrapper, as MCWorldListScreen.cpp:451
	const int RunResult = InitResult == Z_OK ? inflate(&Stream, Z_FINISH) : InitResult;
	if (InitResult == Z_OK) inflateEnd(&Stream);
	const int32 RawLen = RunResult >= Z_OK ? (int32)Stream.total_out : 0;
	if (RawLen <= 0) return false;
	Raw.SetNum(RawLen);
	if (RawLen > 3 && Raw[0] == 10) { const int32 NameLen = (Raw[1] << 8) | Raw[2]; if (3 + NameLen >= RawLen) return false; Raw.RemoveAt(1, 2 + NameLen); } // strip the file-root name, as MCWorldListScreen.cpp:457
	FNbtTag Root;
	FMCReader Reader(Raw);
	if (!FMCNbt_ReadTag(Reader, Root, true)) return false;
	{
		// A save file is only rewritten when the writer gives back exactly the bytes that were read.
		TArray<uint8> Same;
		Same.Add((uint8)ENbtType::Compound);
		MCNbt_WTag(Same, Root);
		if (Same != Raw)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("rename '%s': level.dat does not survive a round trip (%d -> %d bytes), left as it is"), *Folder, Raw.Num(), Same.Num());
			return false;
		}
	}
	const FNbtTag* DataTag = Root.Find(TEXT("Data")); // root.getCompoundOrEmpty("Data") (LevelStorageSource.java:661)
	if (!DataTag || DataTag->Type != ENbtType::Compound) return false;
	TUniquePtr<FNbtTag>& DataSlot = Root.Compound.FindChecked(TEXT("Data"));
	FNbtTag NameTag;
	NameTag.Type = ENbtType::String;
	NameTag.Str = NewName.TrimStartAndEnd(); // tag.putString("LevelName", newName.trim()) (:648)
	DataSlot->Compound.Add(TEXT("LevelName"), MakeUnique<FNbtTag>(MoveTemp(NameTag))); // CompoundTag.put replaces the existing key (MakeUnique pattern as MCBuffer.h:283)
	TArray<uint8> Plain;
	Plain.Add((uint8)ENbtType::Compound); // root tag type + empty name, NbtIo.writeCompressed writes the root unnamed
	MCNbt_WU16(Plain, 0);
	MCNbt_WTag(Plain, Root);
	TArray<uint8> OutGz;
	if (!MCMenu_GzipDeflate(Plain, OutGz)) return false;
	const FString NewFile = WorldPath / TEXT("level.dat_new");
	const FString OldFile = WorldPath / TEXT("level.dat_old"); // LevelResource.OLD_LEVEL_DATA_FILE (LevelResource.java:9)
	if (!FFileHelper::SaveArrayToFile(OutGz, *NewFile)) return false; // saveLevelData writes the new file (:580-588)
	// Util.safeReplaceFile (:589-590): the old file becomes level.dat_old, the new one level.dat; without a good level.dat_old nothing is replaced.
	if (IFileManager::Get().Copy(*OldFile, *DataFile, /*Replace=*/true, /*EvenIfReadOnly=*/true) != COPY_OK) { PF.DeleteFile(*NewFile); return false; }
	const bool bMoved = IFileManager::Get().Move(*DataFile, *NewFile, /*Replace=*/true, /*EvenIfReadOnly=*/true);
	if (!bMoved && !PF.FileExists(*DataFile)) IFileManager::Get().Copy(*DataFile, *OldFile); // put the old one back
	UE_LOG(LogMCUnreal, Log, TEXT("Q198: renamed world '%s' to '%s' (moved=%d)"), *Folder, *NewName.TrimStartAndEnd(), bMoved ? 1 : 0);
	// Q205 gap 1: keep mcunreal_name.txt in sync, else MCMenu_FillWorldList reads the stale typed name over the rename.
	if (bMoved) FFileHelper::SaveStringToFile(NewName.TrimStartAndEnd(), *(WorldPath / TEXT("mcunreal_name.txt")));
	return bMoved;
}

// Q198: the Edit button — editWorld (WorldSelectionList.java:670-703): EditWorldScreen.create with
// the level name (:675-680); the callback closes the level access and calls list.returnToScreen (:694-701).
static void MCMenu_OpenEditWorld()
{
	if (!GMCMenuWorldScreen.Worlds.IsValidIndex(GMCMenuWorldScreen.Selected)) return; // getSelectedOpt (:258-261)
	const FMCWorldListScreen::FEntry E = GMCMenuWorldScreen.Worlds[GMCMenuWorldScreen.Selected];
	if (MCMenu_WorldInUse(E.Folder)) { MCWorldRepair_AccessFailure(E.Folder); MCMenu_FillWorldList(); return; } // validateAndCreateAccess throws: toast + reloadWorldList (:677-682)
	GMCMenuEditScreen.Open(E.Folder, MCMenu_EntryDisplayName(E)); // create(levelAccess, getLevelName()) (:676-679; EWS:65-127)
	GMCMenuEditScreen.GuiW = GMCMenuWorldScreen.GuiW; // the layout centres in the screen rectangle (EWS:140-143); paint refreshes these
	GMCMenuEditScreen.GuiH = GMCMenuWorldScreen.GuiH;
	GMCMenuEditScreen.ResetIconAction = []()
	{
		// resetIcon (EWS:78-80): FileUtils.deleteQuietly on the icon file.
		IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
		const FString Icon = MCMenu_WorldDir(GMCMenuEditScreen.Folder) / TEXT("icon.png"); // LevelResource.ICON_FILE (:10)
		if (PF.FileExists(*Icon)) PF.DeleteFile(*Icon);
	};
	GMCMenuEditScreen.HasIcon = []()
	{
		return FPlatformFileManager::Get().GetPlatformFile().FileExists(*(MCMenu_WorldDir(GMCMenuEditScreen.Folder) / TEXT("icon.png"))); // EWS:81 Files.isRegularFile
	};
	GMCMenuEditScreen.OpenFolderAction = []()
	{
		FPlatformProcess::ExploreFolder(*MCMenu_WorldDir(GMCMenuEditScreen.Folder)); // Blaze3D.openPath(levelPath(ROOT)) (EWS:82)
	};
	GMCMenuEditScreen.BackupAction = []()
	{
		// makeBackupAndShowToast then callback.accept(!success) (EWS:83-88,176-200): the chain always
		// reaches the callback, and editWorld's callback calls returnToScreen (WorldSelectionList.java:694-700).
		MCWorldRepair_Backup(GMCMenuEditScreen.Folder, [](bool) { MCMenu_EnterWorldList(); }); // returnToScreen (:263-266)
	};
	GMCMenuEditScreen.OpenBackupFolderAction = []()
	{
		// EWS:89-100: FileUtil.createDirectoriesSafe(getBackupPath) then Blaze3D.openPath.
		const FString Backups = FPaths::ProjectSavedDir() / TEXT("BundledServer") / TEXT("backups");
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*Backups);
		FPlatformProcess::ExploreFolder(*Backups);
	};
	GMCMenuEditScreen.OptimizeAction = [Name = MCMenu_EntryDisplayName(E)]()
	{
		// EWS:101-123,114-116
		GMCMenuBackupConfirm.Open(GMCMenuEditScreen.GuiW, GMCMenuEditScreen.GuiH,
			MCPlainText(MCLang(TEXT("optimizeWorld.confirm.title"))),
			MCPlainText(MCLang(TEXT("optimizeWorld.confirm.description"))),
			MCPlainText(MCLang(TEXT("optimizeWorld.confirm.proceed"))),
			/*bPrompt=*/true); // promptForCacheErase (EWS:105-119)
		GMCMenuBackupConfirm.CancelAction = []() { GMCMenuBackupConfirmOpen = false; }; // onCancel -> setScreen(this) (EWS:108)
		GMCMenuBackupConfirm.ProceedAction = [Name](bool bBackup, bool bEraseCache)
		{
			GMCMenuBackupConfirmOpen = false; // conditionallyMakeBackupAndShowToast, then setScreen(OptimizeWorldScreen.create(...)) (EWS:109-111,172-174); its callback is the one of the edit screen
			MCWorldRepair_Optimize(GMCMenuEditScreen.Folder, Name, bBackup, bEraseCache, [] { MCMenu_EnterWorldList(); });
		};
		GMCMenuBackupConfirmOpen = true;
	};
	GMCMenuEditScreen.SaveAction = [](const FString& NewName)
	{
		// onRename (EWS:75,161-170): renameLevel writes LevelName, then callback.accept(true) -> returnToScreen.
		const FString Folder = GMCMenuEditScreen.Folder;
		if (!MCMenu_SaveLevelName(Folder, NewName))
			UE_LOG(LogMCUnreal, Warning, TEXT("Q198: failed to rename world '%s' to '%s'"), *Folder, *NewName);
		GMCMenuScreen = EMCMenuScreen::WorldList;
		MCMenu_FillWorldList(); // returnToScreen (WorldSelectionList.java:263-266,694-700)
	};
	GMCMenuEditScreen.CancelAction = []()
	{
		// onClose -> callback(false) (EWS:76,157-159) -> returnToScreen (WorldSelectionList.java:694-700).
		GMCMenuScreen = EMCMenuScreen::WorldList;
		MCMenu_FillWorldList();
	};
	GMCMenuBackupConfirmOpen = false;
	GMCMenuScreen = EMCMenuScreen::EditWorld; // setScreen(editScreen) (WorldSelectionList.java:702)
}

// Q198: doDeleteWorld (WorldSelectionList.java:640-668) minus the progress screen: the folder must be
// a non-empty direct child of Saved/BundledServer and hold a level.dat, else nothing happens (card).
static void MCMenu_DeleteWorldFolder(const FString& Folder)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	if (Folder.IsEmpty() || Folder.StartsWith(TEXT(".")) || Folder.Contains(TEXT("/")) || Folder.Contains(TEXT("\\")) || Folder.Contains(TEXT(":")) || MCMenu_WorldInUse(Folder))
	{
		MCWorldRepair_DeleteFailure(Folder); // SystemToast.onWorldDeleteFailure (WorldSelectionList.java:664-666)
		UE_LOG(LogMCUnreal, Warning, TEXT("Q198: refusing to delete '%s' (in use, or not a direct child folder)"), *Folder);
		return;
	}
	const FString WorldPath = MCMenu_WorldDir(Folder);
	if (!PF.DirectoryExists(*WorldPath)) { UE_LOG(LogMCUnreal, Warning, TEXT("Q198: no world folder %s"), *WorldPath); return; }
	if (!PF.FileExists(*(WorldPath / TEXT("level.dat"))) && !PF.FileExists(*(WorldPath / TEXT("level.dat_old")))) { UE_LOG(LogMCUnreal, Warning, TEXT("Q198: world folder %s has no level.dat"), *WorldPath); return; }
	if (!PF.DeleteDirectoryRecursively(*WorldPath)) MCWorldRepair_DeleteFailure(Folder); // deleteLevel removes the whole tree (LevelStorageSource.java:598-645)
	UE_LOG(LogMCUnreal, Log, TEXT("Q198: deleted world '%s' (%s)"), *Folder, *WorldPath);
}

// Q198: the Delete button — deleteWorld (WorldSelectionList.java:619-638): ConfirmScreen titled
// selectWorld.deleteQuestion (:632), message selectWorld.deleteWarning(levelName) (:633), yes
// selectWorld.deleteButton (:634), no CommonComponents.GUI_CANCEL = gui.cancel (:635,
// CommonComponents.java:11); result -> doDeleteWorld, then list.returnToScreen (:624-631).
static void MCMenu_OpenWorldDeleteConfirm()
{
	if (!GMCMenuWorldScreen.Worlds.IsValidIndex(GMCMenuWorldScreen.Selected)) return; // getSelectedOpt (:258-261)
	const FMCWorldListScreen::FEntry E = GMCMenuWorldScreen.Worlds[GMCMenuWorldScreen.Selected];
	GMCMenuDeleteFolder = E.Folder; // the folder the question targets (LevelSummary.levelId)
	GMCMenuWorldDelete.Open(GMCMenuWorldScreen.GuiW, GMCMenuWorldScreen.GuiH); // :620
	GMCMenuWorldDelete.Title = MCPlainText(MCLang(TEXT("selectWorld.deleteQuestion")));   // :632
	GMCMenuWorldDelete.Message = MCPlainText(MCLang(TEXT("selectWorld.deleteWarning")).Replace(TEXT("%s"), *MCMenu_EntryDisplayName(E))); // :633 deleteWarning(getLevelName())
	GMCMenuWorldDelete.YesText = MCPlainText(MCLang(TEXT("selectWorld.deleteButton")));  // :634
	GMCMenuWorldDelete.NoText = MCPlainText(MCLang(TEXT("gui.cancel")));                 // :635 GUI_CANCEL (CommonComponents.java:11)
	GMCMenuWorldDelete.Callback = [](bool bResult)
	{
		// :624-631: if result doDeleteWorld, then list.returnToScreen (reload + setScreen(this)).
		GMCMenuWorldDeleteOpen = false;
		if (bResult) MCMenu_DeleteWorldFolder(GMCMenuDeleteFolder);
		GMCMenuScreen = EMCMenuScreen::WorldList;
		MCMenu_FillWorldList();
	};
	GMCMenuWorldDeleteOpen = true; // setScreen(confirmScreen) (:637)
}

// The Recreate button: recreateWorld (WorldSelectionList.java:705-757): recreateWorldData, then CreateWorldScreen.createFromExisting (CreateWorldScreen.java:200-232).
static const bool GMCMenuRealmPage = (MCRealms_CreatePage() = [](TFunction<void(const FMCRealmsNewWorld&)> Create, TFunction<void()> Cancel) { MCMenu_MessageStep(TEXT("createWorld.preparing"), [Create, Cancel] { MCMenu_OpenCreateWorld(); GMCMenuRealmCreate = Create; GMCMenuRealmCancel = Cancel; }); }, true);
static void MCMenu_CreateFromExisting(const FString& Folder, const FMCRecreateData& D)
{
	MCMenu_OpenCreateWorld(); FMCCreateWorldScreen& C = GMCMenuCreateScreen; C.bRecreated = true;
	static const TCHAR* const Types[6] = { TEXT("minecraft:normal"), TEXT("minecraft:flat"), TEXT("minecraft:large_biomes"), TEXT("minecraft:amplified"), TEXT("minecraft:single_biome_surface"), TEXT("minecraft:debug_all_block_states") };
	for (int32 i = 0; i < 6; ++i) if (D.LevelType == Types[i]) C.SetWorldType(i); // WorldPresets.fromSettings
	if (C.WorldType == 1) GMCMenuFlatSettings = MCFlat_FromRecreate(D.Extra); else if (C.WorldType == 4) GMCMenuSingleBiome = D.Extra; // the generator itself
	const FString Name = D.Name.IsEmpty() ? Folder : D.Name; C.SetName(Name); C.NameEdit.Value = Name; C.NameEdit.DisplayPos = 0; C.NameEdit.Cursor = C.NameEdit.Highlight = Name.Len();
	C.SetSeed(D.Seed); C.SeedEdit.Value = D.Seed; C.SeedEdit.DisplayPos = 0; C.SeedEdit.Cursor = C.SeedEdit.Highlight = D.Seed.Len();
	C.bGenerateStructures = D.bStructures; C.bBonusChest = D.bBonusChest; C.bAllowCommandsSet = true; C.bAllowCommandsValue = D.bAllowCommands; C.Difficulty = FMath::Clamp(D.Difficulty, 0, 3);
	if (D.bHardcore) C.GameMode = 1; else if (D.GameMode == TEXT("survival") || D.GameMode == TEXT("adventure")) C.GameMode = 0; else if (D.GameMode == TEXT("creative")) C.GameMode = 2; // GameType.isSurvival: also adventure
	for (const TPair<FString, FString>& R : D.GameRules) { FString Id = R.Key; Id.RemoveFromStart(TEXT("minecraft:")); GMCMenuGameRulesApplied.Add(Id, R.Value); }
	// createTempDataPackDirFromExistingWorld (:587-613): the world's data packs go into the new one. "bukkit" is the server's own folder and is made again.
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); const FString Packs = MCMenu_WorldDir(Folder) / TEXT("datapacks"); TArray<FString> Names;
	PF.IterateDirectory(*Packs, [&Names](const TCHAR* P, bool) { const FString N = FPaths::GetCleanFilename(P); if (N != TEXT("bukkit")) Names.Add(N); return true; });
	if (Names.Num())
	{
		if (GMCMenuTempDataPackDir.IsEmpty()) GMCMenuTempDataPackDir = FString(FPlatformProcess::UserTempDir()) / FString::Printf(TEXT("mcworld-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		PF.CreateDirectoryTree(*GMCMenuTempDataPackDir); for (const FString& N : Names) { if (PF.DirectoryExists(*(Packs / N))) PF.CopyDirectoryTree(*(GMCMenuTempDataPackDir / N), *(Packs / N), true); else PF.CopyFile(*(GMCMenuTempDataPackDir / N), *(Packs / N)); }
	}
	if (GMCMenuExpPacks.Num() == 0) GMCMenuExpPacks = MCMenu_FeaturePacks();
	TArray<FString> Enabled; const TArray<FMCPackScreen::FPack> Repo = MCMenu_DataRepoPacks(); for (const FString& Id : D.EnabledPacks) if (Repo.ContainsByPredicate([&Id](const FMCPackScreen::FPack& P) { return P.Id == Id; })) Enabled.Add(Id); // the server's own packs ("paper", "file/bukkit") are not a choice
	if (Enabled.Num()) MCMenu_ApplyDataPacks(Enabled);
}
static void MCMenu_OpenRecreateWorld()
{
	if (!GMCMenuWorldScreen.Worlds.IsValidIndex(GMCMenuWorldScreen.Selected)) return; const FString Folder = GMCMenuWorldScreen.Worlds[GMCMenuWorldScreen.Selected].Folder;
	MCWorldRepair_Recreate(Folder, [Folder](const FMCRecreateData* D)
	{
		if (!D) { MCWorldRepair_Notice(MCPlainText(MCLang(TEXT("selectWorld.recreate.error.title"))), MCPlainText(MCLang(TEXT("selectWorld.recreate.error.text"))), TEXT("gui.back"), [] {}); return; }
		if (!D->bOldCustomized) { MCMenu_CreateFromExisting(Folder, *D); return; }
		MCWorldRepair_Confirm(MCPlainText(MCLang(TEXT("selectWorld.recreate.customized.title"))), MCPlainText(MCLang(TEXT("selectWorld.recreate.customized.text"))), TEXT("gui.proceed"), TEXT("gui.cancel"), [Folder, Data = *D](bool bYes) { if (bYes) MCMenu_CreateFromExisting(Folder, Data); });
	});
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static void MCMenu_ParseHostPort(const FString& In, FString& OutHost, int32& OutPort, int32 DefaultPort)
{
	// Q171: ServerAddress.parseString (SA:53-78) via MCServerAddress_Parse; invalid input ->
	// "server.invalid":25565 (SA:18), no port typed -> default 25565 (SA:72 withDefaultPort).
	// An entry with its own port keeps it; otherwise the port stored beside it counts.
	FString Host; uint16 Port = 0;
	MCServerAddress_Parse(In, Host, Port);
	OutHost = Host;
	OutPort = Host == TEXT("server.invalid") || In.Contains(TEXT(":")) ? (int32)Port : DefaultPort;
}

// Atlas loader — same proven path as MCHudWidget.cpp LoadHudAtlas (:99-118):
// PNG -> BGRA -> MCCreateTextureFromBGRA path A_ManualMipFill, bEotf=false (SRGB=1), TF_Nearest.
static UTexture2D* MCLoadMenuAtlasPNG(const FString& Path, const TCHAR* TexName)
{
	TArray<uint8> Png;
	if (!FFileHelper::LoadFileToArray(Png, *Path))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("P6M atlas: cannot read %s"), *Path);
		return nullptr;
	}
	int32 W = 0, H = 0;
	TArray<uint8> BGRA;
	if (!MCDecodePngToBGRA(Png, W, H, BGRA))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("P6M atlas: PNG decode failed (%s)"), *Path);
		return nullptr;
	}
	UTexture2D* Tex = MCCreateTextureFromBGRA(TexName, EMCVecTexPath::A_ManualMipFill,
		BGRA.GetData(), W, H, /*bEotf=*/false);
	UE_LOG(LogMCUnreal, Log, TEXT("P6M atlas loaded %dx%d from %s"), W, H, *Path);
	return Tex;
}

// ---------------------------------------------------------------------------
// Keyboard leaf (JOB 4): takes Slate focus so the chat / direct-connect edit line
// receives keys. Enter submits, Esc closes, Backspace deletes, mapped keys append.
// Unhandled keys fall through to the PC bindings (T closes chat, F3 debug, ...).
// ---------------------------------------------------------------------------
namespace
{
	struct FMCMenuKeyEntry { FKey Key; TCHAR Base; TCHAR Shifted; }; // EKeys members are FKeys in 5.9
	const FMCMenuKeyEntry GKeyTable[] = {
		{ EKeys::A, TEXT('a'), TEXT('A') }, { EKeys::B, TEXT('b'), TEXT('B') }, { EKeys::C, TEXT('c'), TEXT('C') },
		{ EKeys::D, TEXT('d'), TEXT('D') }, { EKeys::E, TEXT('e'), TEXT('E') }, { EKeys::F, TEXT('f'), TEXT('F') },
		{ EKeys::G, TEXT('g'), TEXT('G') }, { EKeys::H, TEXT('h'), TEXT('H') }, { EKeys::I, TEXT('i'), TEXT('I') },
		{ EKeys::J, TEXT('j'), TEXT('J') }, { EKeys::K, TEXT('k'), TEXT('K') }, { EKeys::L, TEXT('l'), TEXT('L') },
		{ EKeys::M, TEXT('m'), TEXT('M') }, { EKeys::N, TEXT('n'), TEXT('N') }, { EKeys::O, TEXT('o'), TEXT('O') },
		{ EKeys::P, TEXT('p'), TEXT('P') }, { EKeys::Q, TEXT('q'), TEXT('Q') }, { EKeys::R, TEXT('r'), TEXT('R') },
		{ EKeys::S, TEXT('s'), TEXT('S') }, { EKeys::T, TEXT('t'), TEXT('T') }, { EKeys::U, TEXT('u'), TEXT('U') },
		{ EKeys::V, TEXT('v'), TEXT('V') }, { EKeys::W, TEXT('w'), TEXT('W') }, { EKeys::X, TEXT('x'), TEXT('X') },
		{ EKeys::Y, TEXT('y'), TEXT('Y') }, { EKeys::Z, TEXT('z'), TEXT('Z') },
		{ EKeys::Zero, TEXT('0'), TEXT(')') }, { EKeys::One, TEXT('1'), TEXT('!') }, { EKeys::Two, TEXT('2'), TEXT('@') },
		{ EKeys::Three, TEXT('3'), TEXT('#') }, { EKeys::Four, TEXT('4'), TEXT('$') }, { EKeys::Five, TEXT('5'), TEXT('%') },
		{ EKeys::Six, TEXT('6'), TEXT('^') }, { EKeys::Seven, TEXT('7'), TEXT('&') }, { EKeys::Eight, TEXT('8'), TEXT('*') },
		{ EKeys::Nine, TEXT('9'), TEXT('(') },
		{ EKeys::SpaceBar, TEXT(' '), TEXT(' ') },
		{ EKeys::Slash, TEXT('/'), TEXT('?') }, { EKeys::Period, TEXT('.'), TEXT('>') }, { EKeys::Comma, TEXT(','), TEXT('<') },
		{ EKeys::Hyphen, TEXT('-'), TEXT('_') }, { EKeys::Equals, TEXT('='), TEXT('+') }, { EKeys::Semicolon, TEXT(';'), TEXT(':') },
		{ EKeys::Apostrophe, TEXT('\''), TEXT('"') }, { EKeys::Backslash, TEXT('\\'), TEXT('|') },
		{ EKeys::LeftBracket, TEXT('['), TEXT('{') }, { EKeys::RightBracket, TEXT(']'), TEXT('}') },
		{ EKeys::Exclamation, TEXT('!'), TEXT('1') }, { EKeys::Underscore, TEXT('_'), TEXT('-') },
	};

	bool MCMenu_KeyToChar(const FKeyEvent& KE, TCHAR& OutCh)
	{
		const bool bShift = KE.IsShiftDown(); // FInputEvent::IsShiftDown (Events.h:221)
		const FKey K = KE.GetKey();
		for (const FMCMenuKeyEntry& E : GKeyTable)
		{
			if (K == E.Key) { OutCh = bShift ? E.Shifted : E.Base; return true; }
		}
		return false;
	}
}

// Q189: gui scale + last mouse position for the notice screens' wheel/drag (leaf mouse events arrive in Slate units;
// the scale is cached from NativePaint, same value as LastScale).
static int32 GMenLeafScale = 1;
static FVector2D GMenLeafMouse = FVector2D::ZeroVector;
bool MCGui_AnyScreen()
{
	return GMCBootState != EMCBootState::Playing || GMCMenuCodeOfConductOpen || GMCChatOpen || GMCScr.Kind != MC_SCR_CLOSED || GMCDeathOpen
		|| GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCHud.bBookOpen || GMCHud.bSignOpen || GMCHud.bAdvOpen;
}
FCursorReply MCGui_CursorReply()
{
	if (!MCGui_AnyScreen()) return FCursorReply::Unhandled(); // the game has the mouse: the viewport decides
	if (GMCursorHidden) return FCursorReply::Cursor(EMouseCursor::None); // MouseHandler.java:260-271: the keyboard was the last input, hidden until the mouse moves
	if (GMCOptions.Get(TEXT("allowCursorChanges")) == 0.0) return FCursorReply::Cursor(EMouseCursor::Default); // Window.java:753-758
	return FCursorReply::Cursor(MCGui_CursorShape(GMCursorApplied)); // Gui.java:252: the finished frame's last request
}
static FAutoConsoleCommand GMCTestCursor(TEXT("mc.test.cursor"), TEXT("Log the pointer shape of the last finished frame."), FConsoleCommandDelegate::CreateStatic([] { UE_LOG(LogMCUnreal, Log, TEXT("CURSOR shape %d hidden %d screen %d"), (int32)GMCursorApplied, GMCursorHidden ? 1 : 0, MCGui_AnyScreen() ? 1 : 0); }));
static FVector2D GMenCursorAnchor = FVector2D::ZeroVector; // Q455: MouseHandler.java:255-258 resetInputTypeAnchor — the anchor (Slate px) the cursor-hide distance is measured from

// The screens of other files that take the place of the whole menu page: they are drawn instead of it and get all input. Playing never shows one.
enum class EMCMenuCover : uint8 { None, Notice, Report, World, Realms, Starting, Message, Experiments };
static bool GMCMenuQuickPlayWaits = false; // --quickPlay...: no title page comes first, only the notices do (Gui.buildInitialScreens)
static EMCMenuCover MCMenu_Cover()
{
	if (GMCBootState == EMCBootState::Menu)
	{
		if (GMCMenuDisconnectOpen) return EMCMenuCover::None; // the page over the Realms or world list it goes back to
		if (GMCMenuStep) return EMCMenuCover::Message;
		if (GMCMenuAskExpPage) return EMCMenuCover::Experiments;
		if (MCStartNotices_IsOpen()) return EMCMenuCover::Notice;
		if (GMCReportUi.IsOpen()) return EMCMenuCover::Report;
		if (MCWorldRepair_IsOpen()) return EMCMenuCover::World;
		if (MCRealms_IsOpen()) return EMCMenuCover::Realms;
		return GMCMenuQuickPlayWaits && !GMCMenuOptionsOpen ? EMCMenuCover::Starting : EMCMenuCover::None; // the options opened from the onboarding screen stay usable
	}
	// RealmsConnect: the long running task screen stays until the login, but not over a question of the configuration phase.
	if (GMCBootState == EMCBootState::Joining && !GMCMenuCodeOfConductOpen && (GMCGameScreens.Kind == FMCGameScreens::EKind::None || GMCGameScreens.Kind == FMCGameScreens::EKind::Connect) && MCRealms_IsOpen()) return EMCMenuCover::Realms;
	return EMCMenuCover::None;
}
static bool bGMenLeafTookEsc = false; // the key leaf handled the Escape press that is still down
bool MCMenu_WantsKeys() { return GMCBootState == EMCBootState::Menu || GMCMenuCodeOfConductOpen || (GMCBootState == EMCBootState::Joining && MCMenu_Cover() == EMCMenuCover::Realms); }
static void MCMenu_CoverKey(EMCMenuCover C, int32 Vk, bool bShift, bool bCtrl)
{
	if (C == EMCMenuCover::Notice) MCStartNotices_Key(Vk, bShift); else if (C == EMCMenuCover::World) MCWorldRepair_Key(Vk, bShift, bCtrl); else if (C == EMCMenuCover::Realms) MCRealms_Key(Vk, bShift, bCtrl);
	else if (C == EMCMenuCover::Experiments) { if (GMCMenuAskExpPage == 2) GMCMenuAskExpDetails.Key(Vk, bShift, bCtrl, GMCMenuCreateClipboard); else GMCMenuAskExp.Key(Vk, bShift, bCtrl, GMCMenuCreateClipboard); }
	else if (C == EMCMenuCover::Report && Vk != 44) GMCReportUi.Key(Vk, bShift, bCtrl); // the space bar comes as a character (FMCReportUi::Char)
}

class FMCMenuLeaf : public SLeafWidget
{
public:
	FMCMenuLeaf() = default;

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		return LayerId; // invisible: the menu widget paints everything
	}

	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override
	{
		return MCGui_CursorReply();
	}

	virtual bool SupportsKeyboardFocus() const override { return true; } // UE 5.9 focus override (SWidget.h:931)

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
	{
		return FVector2D(1.0f, 1.0f);
	}

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		const FKey Key = InKeyEvent.GetKey();
		if (GMCBootState == EMCBootState::Playing && MCChatTakesInput() && !InKeyEvent.IsRepeat() && Key == MCBoundKey(TEXT("key.togglePerspective")) && GMCOptions.Get(TEXT("perspectiveWhileTyping")) != 0.0) if (UWorld* Wv = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr) if (auto* Pv = Cast<AMCUnrealPlayerController>(Wv->GetFirstPlayerController())) { Pv->MCTogglePerspective(); return FReply::Handled(); } // our own option: the chat keeps every key for itself, this one goes through
		// Q455: KeyboardHandler.java:478-489 — while a screen is open (gui.screen() != null, :478) the last input type becomes
		// KEYBOARD_TAB on Tab (always, press and release), else, when the screen does not capture input (:482) and the event
		// is no repeat: KEYBOARD_SELECTION on Enter/Space/NumpadEnter (isSelection, InputWithModifiers.java:18-20: 40, 44, 88 —
		// UE reports the keypad Enter as EKeys::Enter, MCMenu_Vk :543) or KEYBOARD_ARROW on the arrows (:485-486: 80, 79, 82, 81).
		// An input type that isKeyboard hides the cursor (MouseHandler.java:260-271) and resets the anchor (:255-258) on the
		// transition only (hide != cursorHidden, :262). The open-screen list is the one MCHudWidget.cpp:161 uses: the HUD-drawn
		// book/sign/advancements and the game screens (dialogs) are gui screens in Java too.
		const bool bQ455ScreenOpen = MCGui_AnyScreen();
		if (bQ455ScreenOpen)
		{
			// screen.isInputCaptured (Screen.java:199-202): the focused leaf capturesInput (EditBox.java:364-365). The sign screen is
			// always captured (AbstractSignEditScreen.java:137-138); the book screen by its focused box; creative by its search box
			// (CreativeModeInventoryScreen.java:520-521, ported as FMCCreativeScreen::CapturesInput, MCCreativeScreen.h:46).
			const bool bQ455Captured = MCChatTakesInput() || GMCHud.bSignOpen
				|| (GMCHud.bBookOpen && (GMCHud.BookTitleBox.bFocused || GMCHud.BookPageBox.bFocused))
				|| (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Creative.CapturesInput());
			bool bQ455Keyboard = Key == EKeys::Tab; // isCycleFocus (43, InputWithModifiers.java:46-48), always KEYBOARD_TAB (:480-481)
			if (!bQ455Keyboard && !bQ455Captured && !InKeyEvent.IsRepeat()) // :482
			{
				if (Key == EKeys::Enter || Key == EKeys::SpaceBar) bQ455Keyboard = true; // isSelection (:483-484)
				else if (Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Up || Key == EKeys::Down) bQ455Keyboard = true; // :485-486
			}
			if (bQ455Keyboard && !GMCursorHidden) { GMCursorHidden = true; GMenCursorAnchor = GMenLeafMouse; } // onInputTypeChanged (MouseHandler.java:262-266): hide + resetInputTypeAnchor on the transition only
		}
		// Q362: the global keys over the menu (Minecraft.java:2420-2437 handleGlobalKeyPress runs in every
		// boot state; holding the debug modifier suppresses all of them :2421-2422). Java runs the screenshot
		// (:2426-2428) BEFORE the input-captured screen check (:2430-2432) and the friends key (:2434) after it,
		// so the two checks sit on either side of the chat block below; the friends screen gating lives in
		// MCToggleFriendsKey (toggleFriendsScreen :2448-2465). Menu boot states only: in the world the PC's
		// own input bindings run the same two handlers (MCUnrealPlayerController.cpp MCWorldActivatorKey),
		// and firing both would grab the screen twice.
		const bool bQ362Menu = GMCBootState != EMCBootState::Playing;
		const FMCKeyMapping* Q362ModMap = bQ362Menu ? GMCOptions.FindKey(TEXT("key.debug.modifier")) : nullptr;
		UWorld* Q362World = (bQ362Menu && GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr; // MCStructureBoxes.cpp:50 pattern; UEngine has no GetFirstPlayerController
		APlayerController* Q362PC = Q362World ? Q362World->GetFirstPlayerController() : nullptr; // the leaf is an SWidget: the held-key state comes from the controller (Java reads the GLFW state, Minecraft.java:2421)
		const bool bQ362ModHeld = bQ362Menu && (!Q362ModMap || Q362ModMap->Key == TEXT("key.keyboard.f3")) && Q362PC && Q362PC->IsInputKeyDown(EKeys::F3);
		if (bQ362Menu && !MCMenu_WantsKeys()) return SLeafWidget::OnKeyDown(MyGeometry, InKeyEvent); // connecting: the page below must not be operated
		if (bQ362Menu && (bQ362ModHeld || Key == EKeys::F3) && !(GMCMenuOptionsOpen && GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0)) return SLeafWidget::OnKeyDown(MyGeometry, InKeyEvent); // the debug keys are the player controller's
		if (bQ362Menu && !bQ362ModHeld && MCMCKeyMatchesOption(Key, TEXT("key.fullscreen"))) { MCToggleFullscreen(); return FReply::Handled(); } // Minecraft.java:2423-2425: works on every screen
		if (bQ362Menu && !bQ362ModHeld && MCMCKeyMatchesOption(Key, TEXT("key.screenshot"))) { MCScreenshotGrab(InKeyEvent.IsControlDown()); return FReply::Handled(); } // :2426-2428 (f2, MCOptions.cpp:284)
		if (MCChatTakesInput() && !GMCDirectConnectMode)
		{
			if (Key == EKeys::Escape && !GMCHud.Chat.bSuggest) { MCMenu_CloseChat(); return FReply::Handled(); }
			FString Out; if (GMCHud.Chat.Key(Key, InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown(), Out)) MCMenu_ChatSubmit(Out);
			return FReply::Handled(); // letters arrive in OnKeyChar
		}
		const EMCMenuCover Cover = MCMenu_Cover(); if (Key == EKeys::Escape) bGMenLeafTookEsc = true;
		if (bQ362Menu && !bQ362ModHeld && Cover == EMCMenuCover::None && MCMCKeyMatchesOption(Key, TEXT("key.friends"))) { MCToggleFriendsKey(); return FReply::Handled(); } // :2430-2432 input-captured screens swallow it, :2434 -> toggleFriendsScreen (o, MCOptions.cpp:280)
		// Q189: the open notice screens take every key (Screen.keyPressed, Screen.java:135-165).
		if (GMCMenuCodeOfConductOpen)
		{
			GMCMenuCodeOfConduct.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown())); // escape does nothing: shouldCloseOnEsc false (CCS:60-62)
			return FReply::Handled();
		}
		if (GMCMenuWarningOpen)
		{
			GMCMenuWarning.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown())); // escape -> Back -> title (SS:39-41); enter/space hit no focused button
			return FReply::Handled();
		}
		if (Cover == EMCMenuCover::Report) { MCMenu_CoverKey(Cover, MCMenu_Vk(Key, InKeyEvent.IsControlDown()), InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown()); return FReply::Handled(); } // also over the player options of the friends page
		if (GMCMenuFriends.bOpen) // Q227: the friends page takes every key (FOS:207-209 keyPressed: tab bar, then super = Screen.keyPressed, Screen.java:135-165)
		{
			// Q227: FOS wants the vanilla GLFW codes (escape 27 FOS:212-214, enter 13 AFW:43-48, digits 48-57 TabNavigationBar.java:247);
			// MCMenu_Vk gives UE codes 41/40/0 for them, so convert like FMCOptionsScreens::Key does (MCOptionsScreens.cpp:703-709).
			int32 Fvk = MCMenu_Vk(Key, InKeyEvent.IsControlDown());
			if (Fvk == 44 && GMCMenuFriends.TypingNow()) return FReply::Handled(); // a space typed into a box arrives as a character
			if (Fvk == 41) Fvk = 27;
			else if (Fvk == 40) Fvk = 13;
			else if (Fvk == 0)
			{
				static const FKey GMenFriendsDigits[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
				for (int32 D = 0; D < 10; ++D) if (Key == GMenFriendsDigits[D]) { Fvk = 48 + D; break; }
			}
			GMCMenuFriends.Key(Fvk, InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown());
			return FReply::Handled();
		}
		if (GMCMenuDisconnectOpen && GMCBootState == EMCBootState::Menu) return FReply::Handled(); // shouldCloseOnEsc false (DisconnectedScreen.java:80-82): every key is swallowed
		// Q276: the error/onboarding screens replace the screen behind them and take every key (Screen.keyPressed, Screen.java:135-165).
		if (GMCMenuOnboardingOpen)
		{
			GMCMenuOnboarding.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown())); // escape -> the onClose override starts the fade out (AOS:111-115)
			return FReply::Handled();
		}
		if (GMCMenuSafeModeFailedOpen)
		{
			GMCMenuSafeModeFailed.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown()), InKeyEvent.IsShiftDown()); // escape closes when bShouldCloseOnEsc (AlertScreen.java:55-57); Q401: Tab/arrows/selection reach the ok button (Screen.java:134-165)
			return FReply::Handled();
		}
		if (GMCMenuErrorOpen || GMCMenuDatapackFailureOpen || GMCMenuOutOfMemoryOpen)
		{
			// shouldCloseOnEsc false on all three (ErrorScreen.java:46-48, DatapackLoadFailureScreen.java:44-46, OutOfMemoryScreen.java:37-39): every key is swallowed.
			if (GMCMenuErrorOpen) GMCMenuError.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown()));
			else if (GMCMenuDatapackFailureOpen) GMCMenuDatapackFailure.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown()));
			else GMCMenuOutOfMemory.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown()));
			return FReply::Handled();
		}
		if (Cover != EMCMenuCover::None) { MCMenu_CoverKey(Cover, MCMenu_Vk(Key, InKeyEvent.IsControlDown()), InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown()); return FReply::Handled(); }
		// Q384: the title screen's keyboard nav (Screen.java:144-165 keyPressed: Tab/Shift+Tab cycle the buttons,
		// the arrows move to the nearest button in that direction, Enter/Space/keypad Enter press the focused one;
		// a Tab with a null focus path clears focus and retries once :152-161). The options page is a different
		// screen and keeps its own keys; escape falls through to the generic handler below.
		if (GMCMenuScreen == EMCMenuScreen::Title && GMCMenuOptionsOpen)
		{
			const auto Leave = [] { GMCMenuOptionsOpen = false; GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); }; // OptionsScreen.onClose -> setScreen(lastScreen), as HandleMenuClick does
			if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(Key); // KeyBindsScreen.java:88-108, Escape included
			else if (Key == EKeys::Escape) { if (!GMCMenuOptions.Back()) Leave(); }
			else if (GMCMenuOptions.Page != FMCOptionsScreens::EPage::KeyBinds && !GMCMenuOptions.KeyPress(Key, InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown())) return FReply::Unhandled(); // F3 and the like
			if (GMCMenuOptions.bLeave) { GMCMenuOptions.bLeave = false; Leave(); }
			return FReply::Handled();
		}
		if (GMCMenuScreen == EMCMenuScreen::Title && !GMCMenuOptionsOpen)
		{
			const int32 Tvk = MCMenu_Vk(Key, InKeyEvent.IsControlDown());
			GMCMenuTitle.bKeyboardNav = true; // the last input was the keyboard: the focused button draws highlighted (AW:223-230)
			if (Tvk == 9) GMCMenuTitle.Nav.Tab(!InKeyEvent.IsShiftDown()); // shortcutKey 9 = key.keyboard.tab, forward = !shift (Screen.java:144-145)
			else if (Tvk == 1073741903 || Tvk == 1073741904 || Tvk == 1073741905 || Tvk == 1073741906 || Tvk == 79 || Tvk == 80 || Tvk == 81 || Tvk == 82)
			{
				int32 TDir = 3;                                                    // the arrows (Screen.java:146-149); 0 UP 1 DOWN 2 LEFT 3 RIGHT
				if (Tvk == 1073741904 || Tvk == 80) TDir = 2;
				else if (Tvk == 1073741905 || Tvk == 81) TDir = 1;
				else if (Tvk == 1073741906 || Tvk == 82) TDir = 0;
				GMCMenuTitle.Nav.Arrow(TDir);
			}
			else if (Tvk == 40 || Tvk == 44 || Tvk == 88)                          // isSelection: enter / space / kp enter (InputWithModifiers.java:18-20; AbstractButton.java:61-71)
			{
				const int32 TIdx = GMCMenuTitle.Nav.PressSelection();
				if (TIdx >= 0)
				{
					MCSoundManager::PlayUi();                                      // playDownSound(UI_BUTTON_CLICK) + onPress (AB:64-67)
					const EMCTitleAction TA = (EMCTitleAction)GMCMenuTitle.Nav.Items[TIdx].Payload;
					if (TA != EMCTitleAction::None) MCMenu_RunTitleAction(TA, Q362PC, GMCMenuTitle.Nav.ScreenW, GMCMenuTitle.Nav.ScreenH);
				}
			}
			return FReply::Handled();                                              // the screen consumes every key it sees (Screen.keyPressed)
		}
		// Q177: the world list page routes keys to SelectWorldScreen (Screen.keyPressed, Screen.java:135-165).
		if (GMCMenuScreen == EMCMenuScreen::WorldList)
		{
			if (GMCMenuWorldDeleteOpen) // Q198: the delete question replaces the list (WorldSelectionList.java:637): escape = no (:99)
			{
				GMCMenuWorldDelete.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown()), InKeyEvent.IsShiftDown()); // Q401: Tab/arrows move the focus, enter/space press the marked button (Screen.java:134-165); Callback(false) -> returnToScreen (:624-631)
				return FReply::Handled();
			}
			const FMCWorldListScreen::EAction WA = GMCMenuWorldScreen.Key(MCMenu_Vk(Key, InKeyEvent.IsControlDown()), InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown());
			if (WA == FMCWorldListScreen::EAction::Join) { MCSoundManager::PlayUi(); MCMenu_JoinWorld(); } // the click sound (WorldSelectionList.java:594); enter/space on a joinable entry (WorldSelectionList.java:591-603)
			else if (WA == FMCWorldListScreen::EAction::Back || WA == FMCWorldListScreen::EAction::Close)
				GMCMenuScreen = EMCMenuScreen::Title; // gui.back / escape -> setScreen(lastScreen) (SelectWorldScreen.java:103,142-145)
			return FReply::Handled();
		}
		// Q198: the edit world page routes keys to the backup question overlay first, then to EditWorldScreen
		// (keyPressed, EWS:146-154 over Screen.keyPressed). Characters arrive in OnKeyChar.
		if (GMCMenuScreen == EMCMenuScreen::EditWorld)
		{
			const int32 Vk = MCMenu_Vk(Key, InKeyEvent.IsControlDown());
			if (GMCMenuBackupConfirmOpen) GMCMenuBackupConfirm.Key(Vk, InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown()); // escape cancels (BCS:87-99)
			else GMCMenuEditScreen.Key(Vk, InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown());
			return FReply::Handled();
		}
		// Q197: the create world page routes keys to the open overlay first, then to CreateWorldScreen
		// (keyPressed, CreateWorldScreen.java:364-376). Characters arrive in OnKeyChar. Q218 adds the
		// preset / flat / buffet / experiments overlays on top of the game rules one.
		if (GMCMenuScreen == EMCMenuScreen::CreateWorld)
		{
			const int32 Vk = MCMenu_Vk(Key, InKeyEvent.IsControlDown());
			const bool bShift = InKeyEvent.IsShiftDown(), bCtrl = InKeyEvent.IsControlDown();
			if (GMCMenuFlatPresetOpen) // Q218: PresetFlatWorldScreen (PFWS.keyPressed :268-279 over Screen.keyPressed)
			{
				const FMCFlatPresetScreen::EAction PA = GMCMenuFlatPresetScreen.Key(Vk, bShift, bCtrl);
				if (PA == FMCFlatPresetScreen::EAction::Select) // select (:194-198): fromString(export), parent.setConfig, setScreen(parent)
				{
					const FMCFlatWorldResult R = GMCMenuFlatPresetScreen.MakeResult();
					GMCMenuFlatScreen.SetConfig(R.Layers, R.Biome); static_cast<FMCFlatExtras&>(GMCMenuFlatScreen) = R;
					GMCMenuFlatPresetOpen = false;
				}
				else if (PA == FMCFlatPresetScreen::EAction::Cancel || PA == FMCFlatPresetScreen::EAction::Close)
					GMCMenuFlatPresetOpen = false; // :200, :221
			}
			else if (GMCMenuFlatOpen) // Q218: CreateFlatWorldScreen (keyPressed: escape closes, arrows move the selection, CFWS :240-248)
			{
				const FMCFlatWorldScreen::EAction FA = GMCMenuFlatScreen.Key(Vk);
				if (FA == FMCFlatWorldScreen::EAction::Done) // :82-86 applySettings(generator) + onClose
				{
					GMCMenuFlatSettings.Layers = GMCMenuFlatScreen.Layers;
					GMCMenuFlatSettings.Biome = GMCMenuFlatScreen.Biome; static_cast<FMCFlatExtras&>(GMCMenuFlatSettings) = GMCMenuFlatScreen;
					GMCMenuFlatOpen = false;
				}
				else if (FA == FMCFlatWorldScreen::EAction::Cancel || FA == FMCFlatWorldScreen::EAction::Close)
					GMCMenuFlatOpen = false; // onClose (:88, :116-119)
			}
			else if (GMCMenuBuffetOpen) GMCMenuBuffetScreen.Key(Vk, bShift, bCtrl, GMCMenuCreateClipboard); // Q218: the search box takes the keys (CBWS init :62); escape fires OnCancel (CBWS:53-55)
			else if (GMCMenuExperimentsOpen) GMCMenuExperiments.Key(Vk, bShift, bCtrl, GMCMenuCreateClipboard); // Q218: ES keyPressed; escape fires OnCancel (ES:93-95)
			else if (GMCMenuDataPacksOpen) // Q344: PackSelectionScreen keyPressed; escape -> onClose -> commit + setScreen(this) (PackSelectionScreen.java:92-96)
			{
				if (Vk == 41 && GMCMenuDataPackScreen.Escape()) {} // the question or notice over it
				else if (Vk == 41)
				{
					TArray<FString> Ids;
					for (const FMCPackScreen::FPack& P : GMCMenuDataPackScreen.Selected) Ids.Add(P.Id); // commit -> selected ids (PackSelectionModel.java:52-59)
					MCMenu_TryDataPacks(Ids, true);
				}
				else GMCMenuDataPackScreen.Key(Vk, bShift, bCtrl);
			}
			else if (GMCMenuGameRulesOpen) GMCMenuGameRules.Key(Vk, bShift, bCtrl, GMCMenuCreateClipboard);
			else GMCMenuCreateScreen.Key(Vk, bShift, bCtrl, GMCMenuCreateClipboard);
			return FReply::Handled();
		}
		// Q168: the server list page routes keys to the open form first, then to the list screen
		// (Screen.keyPressed, Screen.java:135-165). Letters arrive in OnKeyChar.
		if (GMCMenuScreen == EMCMenuScreen::ServerList)
		{
			const bool bShift = InKeyEvent.IsShiftDown(), bCtrl = InKeyEvent.IsControlDown();
			if (GMCMenuDirect.bOpen) { GMCMenuDirect.Key(MCMenu_Vk(Key, bCtrl), bShift, bCtrl); return FReply::Handled(); }
			if (GMCMenuAddScreen.bOpen) { GMCMenuAddScreen.Key(MCMenu_Vk(Key, bCtrl), bShift, bCtrl); return FReply::Handled(); }
			if (GMCMenuDeleteConfirmOpen)
			{
				if (Key == EKeys::Escape) GMCMenuDeleteConfirmOpen = false; // ConfirmScreen escape = noButton (ConfirmScreen.java:97-108)
				return FReply::Handled();
			}
			const FMCServerListScreen::EAction A = GMCMenuServerScreen.Key(MCMenu_Vk(Key, bCtrl), bShift, bCtrl);
			MCMenu_SyncSelection();
			if (A == FMCServerListScreen::EAction::Close) // escape: JoinMultiplayerScreen.onClose -> back to the title
			{
				GMCMenuScreen = EMCMenuScreen::Title;
				GMCMenuPinger.Cancel();
				GMCDirectConnectMode = false;
			}
			return FReply::Handled();
		}
		if (Key == EKeys::Enter) // numpad enter also reports EKeys::Enter on Windows
		{
			MCMenu_SubmitInput();
			return FReply::Handled();
		}
		if (Key == EKeys::Escape)
		{
			GMCChatOpen = false;
			GMCDirectConnectMode = false;
			GMCChatInput.Empty();
			return FReply::Handled();
		}
		if (Key == EKeys::BackSpace)
		{
			GMCChatInput.LeftChopInline(1);
			return FReply::Handled();
		}
		TCHAR Ch = 0;
		if (MCMenu_KeyToChar(InKeyEvent, Ch))
		{
			GMCChatInput.AppendChar(Ch);
			return FReply::Handled();
		}
		return SLeafWidget::OnKeyDown(MyGeometry, InKeyEvent); // unhandled -> PC bindings (T, F3, ...)
	}

	virtual FReply OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& E) override
	{
		if (MCPacks_OverlayUp()) return FReply::Handled(); // KeyboardHandler.charTyped: no text while the reload overlay is up
		// The chat comes first, as in OnKeyDown: GMCMenuScreen keeps the page of the title from which the world was opened, and that page used to swallow every letter (the user could not type in the chat, 2026-12-27).
		// Ctrl + letter arrives as a control character, which Char leaves out.
		if (GMCBootState == EMCBootState::Playing && MCChatTakesInput() && !GMCDirectConnectMode) { GMCHud.Chat.Char(E.GetCharacter()); return FReply::Handled(); }
		if (const EMCMenuCover Cover = MCMenu_Cover(); Cover != EMCMenuCover::None)
		{
			if (!E.IsControlDown() || E.IsAltDown()) { if (Cover == EMCMenuCover::Realms) MCRealms_Char(E.GetCharacter()); else if (Cover == EMCMenuCover::Report) GMCReportUi.Char(E.GetCharacter()); } // AltGr is ctrl + alt
			return FReply::Handled();
		}
		if (GMCMenuFriends.bOpen) // Q227: characters typed into the add-friend box (EditBox.charTyped, EditBox.java:369-383; FOS:207-209 via super)
		{
			if (!E.IsControlDown() || E.IsAltDown()) GMCMenuFriends.Char(E.GetCharacter()); // AltGr is ctrl + alt
			return FReply::Handled();
		}
		if (GMCMenuScreen == EMCMenuScreen::Title) { if (GMCMenuOptionsOpen && (!E.IsControlDown() || E.IsAltDown())) GMCMenuOptions.Char(E.GetCharacter()); return FReply::Handled(); } // the search boxes of the language and pack pages
		if (GMCMenuScreen == EMCMenuScreen::WorldList) // Q177: characters typed into the search box (EditBox.charTyped, SelectWorldScreen.java:56-60)
		{
			if (!E.IsControlDown() || E.IsAltDown()) // AltGr is ctrl + alt
			{
				GMCMenuWorldScreen.Char(E.GetCharacter());
				return FReply::Handled();
			}
			return FReply::Handled();
		}
		if (GMCMenuScreen == EMCMenuScreen::EditWorld) // Q198: characters typed into the world name edit box (EditBox.charTyped, EWS:73)
		{
			if (!E.IsControlDown() || E.IsAltDown()) // AltGr is ctrl + alt
			{
				if (!GMCMenuBackupConfirmOpen) GMCMenuEditScreen.Char(E.GetCharacter()); // the backup question has no edit box (BCS:76)
				return FReply::Handled();
			}
			return FReply::Handled();
		}
		if (GMCMenuScreen == EMCMenuScreen::CreateWorld) // Q197: characters typed into the name/seed edit boxes (EditBox.charTyped)
		{
			if (!E.IsControlDown() || E.IsAltDown()) // AltGr is ctrl + alt
			{
				if (GMCMenuFlatPresetOpen) GMCMenuFlatPresetScreen.Char(E.GetCharacter()); // Q218: into the export box while focused (PFWS :232-235)
				else if (GMCMenuFlatOpen) GMCMenuFlatScreen.Char(E.GetCharacter()); // Q218: no widget takes characters (CFWS init :64-95)
				else if (GMCMenuBuffetOpen) GMCMenuBuffetScreen.Char(E.GetCharacter()); // Q218: into the search box (CBWS init :62)
				else if (GMCMenuExperimentsOpen) GMCMenuExperiments.Char(E.GetCharacter()); // Q218: nothing takes characters (ES init :51-72)
				else if (GMCMenuDataPacksOpen) GMCMenuDataPackScreen.Char(E.GetCharacter()); // Q344: into the search box (PackSelectionScreen.java:49-54)
				else if (GMCMenuGameRulesOpen) GMCMenuGameRules.Char(E.GetCharacter());
				else GMCMenuCreateScreen.Char(E.GetCharacter());
				return FReply::Handled();
			}
			return FReply::Handled();
		}
		if (GMCMenuScreen == EMCMenuScreen::ServerList) // Q168: characters typed into the open form (EditBox.charTyped)
		{
			if (!E.IsControlDown() || E.IsAltDown()) // AltGr is ctrl + alt
			{
				if (GMCMenuDirect.bOpen) { GMCMenuDirect.Char(E.GetCharacter()); return FReply::Handled(); }
				if (GMCMenuAddScreen.bOpen) { GMCMenuAddScreen.Char(E.GetCharacter()); return FReply::Handled(); }
			}
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

	// The wheel: this widget leaves it to the viewport, so that MCMenu_Wheel gets it from the player controller with the options of the wheel applied.
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& InMouseEvent) override
	{
		const FVector2D L(InMouseEvent.GetScreenSpacePosition()); // desktop pixels: the widget's own units follow the DPI curve
		// dragging: MCMenu_Dragged, called every frame by the player controller; a pressed button gives the mouse to the viewport, so this widget sees no moves then
		// Q455: MouseHandler.java:242-243 — a mouse move away from the input-type anchor shows the cursor again: the
		// distance is in scaled gui px (getScaledXPos/YPos :324-326 = px * guiScaledWidth / screenWidth = px / gui scale)
		// and must exceed 7 (hasMovedAwayFromInputTypeAnchor :249-253: Mth.lengthSquared > Mth.square(7.0)).
		if (GMCursorHidden)
		{
			const double Q455DX = (double)(L.X - GMenCursorAnchor.X) / (double)FMath::Max(1, GMenLeafScale);
			const double Q455DY = (double)(L.Y - GMenCursorAnchor.Y) / (double)FMath::Max(1, GMenLeafScale);
			if (Q455DX * Q455DX + Q455DY * Q455DY > 49.0) GMCursorHidden = false; // setLastInputType(MOUSE) (:243) -> onInputTypeChanged shows the cursor (:268)
		}
		GMenLeafMouse = L;
		return SLeafWidget::OnMouseMove(MyGeometry, InMouseEvent);
	}
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& InMouseEvent) override
	{
		return SLeafWidget::OnMouseButtonUp(MyGeometry, InMouseEvent);
	}
};

// ---- the wheel, and dragging, on the pages of the menu: Screen.mouseScrolled / mouseDragged / mouseReleased go to the page on top ----
bool MCMenu_Wheel(double ScrollY)
{
	if (GMCBootState == EMCBootState::Playing) return false;
	double Mx = -1, My = -1; MCGui_MouseNow(Mx, My);
	if (GMCMenuCodeOfConductOpen) { GMCMenuCodeOfConduct.Wheel(Mx, My, ScrollY); return true; }
	const EMCMenuCover Cover = MCMenu_Cover();
	if (GMCBootState != EMCBootState::Menu) { if (Cover == EMCMenuCover::Realms) MCRealms_Scroll(Mx, My, ScrollY); else if (GMCBootState == EMCBootState::Joining) GMCGameScreens.Wheel(ScrollY); return true; } // a dialog of the configuration phase
	if (GMCMenuOnboardingOpen || GMCMenuSafeModeFailedOpen || GMCMenuErrorOpen || GMCMenuDatapackFailureOpen || GMCMenuOutOfMemoryOpen || GMCMenuDisconnectOpen) return true; // nothing scrolls there
	if (Cover != EMCMenuCover::None) { if (Cover == EMCMenuCover::Realms) MCRealms_Scroll(Mx, My, ScrollY); else if (Cover == EMCMenuCover::Report) GMCReportUi.Wheel(ScrollY); return true; }
	switch (GMCMenuScreen)
	{
	case EMCMenuScreen::Title:
		if (GMCMenuWarningOpen) GMCMenuWarning.Wheel(Mx, My, ScrollY); else if (GMCMenuFriends.bOpen) GMCMenuFriends.Wheel(ScrollY); // FOS via AbstractScrollArea.mouseScrolled (:28-35)
		else if (GMCMenuOptionsOpen) { if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds) GMCMenuKeyBinds.Wheel(ScrollY); else GMCMenuOptions.Wheel(ScrollY); }
		break;
	case EMCMenuScreen::ServerList:
		if (GMCMenuAddScreen.bOpen) { if (ScrollY != 0 && MCOptions_WheelCycles() && GMCMenuAddScreen.CycleBtn.Hit(Mx, My)) GMCMenuAddScreen.PackIndex = (GMCMenuAddScreen.PackIndex + (ScrollY > 0 ? 2 : 1)) % 3; } // AbstractCycleButton.mouseScrolled (:82-90)
		else if (!GMCMenuDirect.bOpen && !GMCMenuDeleteConfirmOpen) GMCMenuServerScreen.Wheel(ScrollY);
		break;
	case EMCMenuScreen::WorldList: if (!GMCMenuWorldDeleteOpen) GMCMenuWorldScreen.Wheel(ScrollY); break;
	case EMCMenuScreen::CreateWorld:
		// Q197: the game rules list scrolls, else the create screen's cycle buttons (AbstractCycleButton.mouseScrolled :82-90). Q218: the overlay lists
		// scroll too (flat/preset scrollRate 12, ASL:40; buffet 7, ASL:40; experiments 10, SL:34).
		if (GMCMenuFlatPresetOpen) GMCMenuFlatPresetScreen.Wheel(ScrollY); // PFWS.mouseScrolled :207-210
		else if (GMCMenuFlatOpen) GMCMenuFlatScreen.Wheel(ScrollY); // CFWS via ASL.mouseScrolled :30
		else if (GMCMenuBuffetOpen) GMCMenuBuffetScreen.Wheel(ScrollY); // CBWS via ASL:40
		else if (GMCMenuExperimentsOpen) GMCMenuExperiments.Wheel(ScrollY); // ES via ASA:28-35
		else if (GMCMenuDataPacksOpen) GMCMenuDataPackScreen.Wheel(ScrollY); // Q344: the list scrolls via ASA.mouseScrolled :28-35
		else if (GMCMenuGameRulesOpen) GMCMenuGameRules.Wheel(ScrollY);
		else GMCMenuCreateScreen.Wheel(Mx, My, ScrollY);
		break;
	default: break;
	}
	return true;
}
void MCMenu_Dragged(double Mx, double My, double DX, double DY)
{
	const int32 X = (int32)Mx, Y = (int32)My;
	if (GMCMenuCodeOfConductOpen) { GMCMenuCodeOfConduct.Drag(My, DY); return; }
	if (GMCBootState != EMCBootState::Menu) { if (MCMenu_Cover() == EMCMenuCover::Realms) MCRealms_Drag(Mx, My, DX, DY); else if (GMCBootState == EMCBootState::Joining) GMCGameScreens.Drag(Mx, My, DY); return; } // a dialog of the configuration phase
	if (GMCMenuWarningOpen) { GMCMenuWarning.Drag(My, DY); return; }
	switch (MCMenu_Cover()) { case EMCMenuCover::Realms: MCRealms_Drag(Mx, My, DX, DY); return; case EMCMenuCover::Report: GMCReportUi.Drag(Mx, My, DY); return; case EMCMenuCover::None: break; default: return; }
	if (GMCMenuDisconnectOpen) return;
	if (GMCMenuFriends.bOpen) { GMCMenuFriends.Drag(Mx, My, DY); return; }
	if (GMCMenuOptionsOpen) { if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds) GMCMenuKeyBinds.Drag(X, Y, DY); else GMCMenuOptions.Drag(X, Y, DY); return; }
	if (GMCMenuScreen == EMCMenuScreen::ServerList) { GMCMenuServerScreen.Drag(X, Y, DY); return; }
	if (GMCMenuScreen == EMCMenuScreen::WorldList) { GMCMenuWorldScreen.Drag(X, Y, DY); return; }
	if (GMCMenuScreen != EMCMenuScreen::CreateWorld) return;
	if (GMCMenuFlatPresetOpen) { if (GMCMenuFlatPresetScreen.bScrolling) GMCMenuFlatPresetScreen.SetScrollAmount(MCMenu_FlatDragY(My, DY, GMCMenuFlatPresetScreen.ScrollAmount, GMCMenuFlatPresetScreen.MaxScroll(), GMCMenuFlatPresetScreen.ListY(), GMCMenuFlatPresetScreen.ListH(), GMCMenuFlatPresetScreen.ScrollerHeight())); }
	else if (GMCMenuFlatOpen) { if (GMCMenuFlatScreen.bScrolling) GMCMenuFlatScreen.SetScrollAmount(MCMenu_FlatDragY(My, DY, GMCMenuFlatScreen.ScrollAmount, GMCMenuFlatScreen.MaxScroll(), GMCMenuFlatScreen.ListY(), GMCMenuFlatScreen.ListH(), GMCMenuFlatScreen.ScrollerHeight())); }
	else if (GMCMenuBuffetOpen) GMCMenuBuffetScreen.Drag(My, DY);
	else if (GMCMenuExperimentsOpen) GMCMenuExperiments.Drag(My, DY);
	else if (GMCMenuDataPacksOpen) GMCMenuDataPackScreen.Drag(X, Y, DY);
	else if (GMCMenuGameRulesOpen) GMCMenuGameRules.Drag(My, DY);
}
void MCMenu_Released(double Mx, double My) // every page, open or not: nothing may stay grabbed
{
	if (GMCBootState == EMCBootState::Joining) GMCGameScreens.Release();
	GMCMenuCodeOfConduct.Release(); GMCMenuWarning.Release(); if (MCMenu_Cover() == EMCMenuCover::Realms) MCRealms_Release((int32)Mx, (int32)My); else if (MCMenu_Cover() == EMCMenuCover::Report) GMCReportUi.Release();
	if (GMCMenuFriends.bOpen) GMCMenuFriends.Release(); GMCMenuOptions.Release(); GMCMenuKeyBinds.Release(); GMCMenuServerScreen.Release(); GMCMenuWorldScreen.Release();
	GMCMenuFlatScreen.bScrolling = GMCMenuFlatPresetScreen.bScrolling = false; GMCMenuBuffetScreen.Release(); GMCMenuExperiments.Release(); GMCMenuDataPackScreen.Release(); GMCMenuGameRules.Release();
}

// ---------------------------------------------------------------------------
// Menu actions
// ---------------------------------------------------------------------------
void MCMenu_LoadServerList()
{
	GMCServerList.Empty();
	const FString Path = FPaths::ProjectSavedDir() / TEXT("MCServerList.ini");
	if (FPaths::FileExists(*Path))
	{
		// UE 5.9: FConfigFile lives in Misc/ConfigCacheIni.h; Read() is void, sections are
		// FConfigSection (TMultiMap<FName, FConfigValue>) fetched via FindSection.
		FConfigFile Cfg;
		Cfg.Read(*Path);
		for (int32 i = 0; i < 64; ++i)
		{
			const FString Section = FString::Printf(TEXT("Server%d"), i);
			const FConfigSection* Sec = Cfg.FindSection(*Section);
			if (!Sec) break;
			FMCServerEntry E;
			E.Name = TEXT("Server");
			Sec->GetString(TEXT("Name"), E.Name);
			FString HostRaw;
			Sec->GetString(TEXT("Host"), HostRaw);
			int32 Port = 25565;
			Sec->GetInt(TEXT("Port"), Port);
			MCMenu_ParseHostPort(HostRaw, E.Host, Port, Port);
			E.Port = Port;
			Sec->GetInt(TEXT("AcceptedCoC"), E.AcceptedCoC); // ServerData.java:68 getIntOr(..., 0); 0 stays the default when absent
			int32 Hidden = 0;
			Sec->GetInt(TEXT("Hidden"), Hidden); // servers.dat "hidden" bool (ServerList.java:41); absent = visible, old lists load unchanged
			E.bHidden = Hidden != 0;
			int32 PackStatus = 2;
			Sec->GetInt(TEXT("PackStatus"), PackStatus); // ServerData.java:67 read(...).orElse(PROMPT); absent stays the 2 = PROMPT default (:31)
			E.PackStatus = (uint8)FMath::Clamp(PackStatus, 0, 2);
			Sec->GetString(TEXT("Icon"), E.Icon); E.Icon = FPaths::GetCleanFilename(E.Icon); if (!E.Icon.StartsWith(TEXT("servericon_"))) E.Icon.Reset();
			GMCServerList.Add(E);
		}
	}
	UE_LOG(LogMCUnreal, Log, TEXT("P6M server list loaded %d entries from %s"), GMCServerList.Num(), *Path); // a new player has none, as in Java
}

void MCMenu_SaveServerList()
{
	const FString Path = FPaths::ProjectSavedDir() / TEXT("MCServerList.ini");
	FConfigFile Cfg;
	for (int32 i = 0; i < GMCServerList.Num(); ++i)
	{
		const FString Section = FString::Printf(TEXT("Server%d"), i);
		const FMCServerEntry& E = GMCServerList[i];
		FConfigSection Sec;
		Sec.Add(FName(TEXT("Name")), FConfigValue(*E.Name));
		Sec.Add(FName(TEXT("Host")), FConfigValue(*E.Host));
		Sec.Add(FName(TEXT("Port")), FConfigValue(*FString::FromInt(E.Port)));
		if (E.AcceptedCoC != 0) Sec.Add(FName(TEXT("AcceptedCoC")), FConfigValue(*FString::FromInt(E.AcceptedCoC))); // ServerData.java:49-51: putInt only when != 0
		if (E.bHidden) Sec.Add(FName(TEXT("Hidden")), FConfigValue(TEXT("1"))); // ServerList.save :62-65 writes hidden=true after the visible ones; absent = visible
		if (E.PackStatus != 2) Sec.Add(FName(TEXT("PackStatus")), FConfigValue(*FString::FromInt(E.PackStatus))); // ServerData.java:48 + :144-152: "acceptTextures" optional, PROMPT writes nothing
		if (!E.Icon.IsEmpty()) Sec.Add(FName(TEXT("Icon")), FConfigValue(*E.Icon)); // ServerData.java:47
		Cfg.Add(*Section, MoveTemp(Sec));
	}
	Cfg.Dirty = true; // without it Write does nothing and still says true: until 1.0.0 every added server was forgotten at the next start
	const bool bSaved = Cfg.Write(*Path) && (GMCServerList.Num() == 0 || FPaths::FileExists(*Path));
	UE_CLOG(bSaved, LogMCUnreal, Log, TEXT("P6M server list saved %d entries -> %s"), GMCServerList.Num(), *Path);
	UE_CLOG(!bSaved, LogMCUnreal, Error, TEXT("P6M server list could not be saved -> %s"), *Path);
}

// Q168: SplashManager.prepare (SM:29-46) — one splash per non-empty trimmed line of the file.
static const TArray<FString>& MCMenu_Splashes()
{
	static TArray<FString> Lines;
	static int32 Of = -1; // SplashManager is a reload listener: a resource pack may bring its own list
	if (Of != MCPacks_Version())
	{
		Of = MCPacks_Version(); Lines.Reset();
		FString Raw; TArray<uint8> Pk;
		if (MCPackRes_Get(TEXT("minecraft:texts/splashes.txt"), Pk)) Raw = FString::ConstructFromPtrSize((const UTF8CHAR*)Pk.GetData(), Pk.Num());
		else FFileHelper::LoadFileToString(Raw, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/texts/splashes.txt")));
		Raw.ParseIntoArrayLines(Lines, /*bTrim=*/false);
		for (FString& L : Lines) L = L.TrimStartAndEnd(); // SM:38 trim
		Lines.RemoveAll([](const FString& S) { return S.IsEmpty(); }); // SM:39-44 blank lines skipped
	}
	return Lines;
}

// Q204: the status favicon -> a gui texture file. ServerSelectionList.java:457-480 refreshIcon
// writes the decoded png (SSP:112-117 only when the bytes differ from the stored one); validity is
// ServerData.validateIcon (ServerData.java:124-134: PngInfo decodes, width <= 1024 && height <= 1024).
// The file lands in the gui texture dir the painter resolves by base name (MCGuiDraw.cpp:36-47);
// the name is the FNV-1a hash of the bytes, so the same icon never rewrites (the SSP:113 check)
// and a changed icon gets a fresh name (no stale painter cache). Empty = keep unknown_server.png.
static FString MCMenu_StoreIcon(const TArray<uint8>& Bytes)
{
	if (Bytes.Num() < 24 || Bytes[0] != 0x89 || Bytes[1] != 'P' || Bytes[2] != 'N' || Bytes[3] != 'G') return FString(); // PngInfo signature (ServerData.java:126)
	const uint32 W = ((uint32)Bytes[16] << 24) | ((uint32)Bytes[17] << 16) | ((uint32)Bytes[18] << 8) | Bytes[19];       // IHDR width, BE (ServerData.java:128-131)
	const uint32 H = ((uint32)Bytes[20] << 24) | ((uint32)Bytes[21] << 16) | ((uint32)Bytes[22] << 8) | Bytes[23];       // IHDR height, BE
	if (W != 64 || H != 64) return FString(); // validateIcon takes up to 1024 (ServerData.java:132-133), but only 64x64 can be shown and anything else is dropped (FaviconTexture.java:42-44, ServerSelectionList.java:457-471)
	uint32 Hash = 2166136261u;
	for (const uint8 B : Bytes) { Hash ^= B; Hash *= 16777619u; } // FNV-1a 32
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/gui") / FString::Printf(TEXT("servericon_%08X.png"), Hash);
	if (!FPaths::FileExists(Path) && !FFileHelper::SaveArrayToFile(Bytes, *Path)) return FString(); // write failure: leave the unknown icon
	return Path;
}

// Q168: one ping answer into the screen entry + the persisted list. ServerStatusPinger.java:
// motd = description (:78); version present -> literal name + protocol, absent ->
// multiplayer.status.old + protocol 0 (:79-85); players (:86-111) with formatPlayerCount
// (:190-193: online + "/" + max, the "/" run DARK_GRAY 0x555555, counts GRAY 0xAAAAAA);
// sample names anonymous when the profile is anonymous (:94-98), "and_more" for the rest (:104-108);
// players absent -> unknown DARK_GRAY (:111). Failure: motd = cannot_connect red -65536 (:46, :162-166).
static void MCMenu_ApplyPing(int32 Idx, const FMCServerStatus& St)
{
	if (!GMCServerList.IsValidIndex(Idx)) return;
	FMCServerEntry& E = GMCServerList[Idx];
	FMCServerListScreen::FEntry* FEPtr = GMCMenuServerScreen.Servers.IsValidIndex(Idx) ? &GMCMenuServerScreen.Servers[Idx] : nullptr;
	if (St.bOk)
	{
		if (FEPtr)
		{
			FMCServerListScreen::FEntry& FE = *FEPtr;
			FE.Motd = St.Description;                                                                       // SSP:78
			FE.Version = St.bHasVersion ? MCPlainText(St.VersionName) : MCPlainText(MCLang(TEXT("multiplayer.status.old"))); // SSP:79-85
			FE.Protocol = St.bHasVersion ? St.VersionProtocol : 0;                                          // SSP:84
			FE.Ping = St.PingMs;                                                                            // pong :133-139
			FE.PlayerCount.Empty(); FE.PlayerNames.Empty();
			if (St.bHasPlayers)
			{
				FMCTextRun ROn; ROn.Text = FString::FromInt(St.OnlinePlayers); ROn.Color = 0xAAAAAA; ROn.bHasColor = true; // SSP:191 GRAY
				FMCTextRun RSlash; RSlash.Text = TEXT("/"); RSlash.Color = 0x555555; RSlash.bHasColor = true;              // SSP:192 DARK_GRAY
				FMCTextRun RMax; RMax.Text = FString::FromInt(St.MaxPlayers); RMax.Color = 0xAAAAAA; RMax.bHasColor = true; // SSP:193 GRAY
				FE.PlayerCount.Add(ROn); FE.PlayerCount.Add(RSlash); FE.PlayerCount.Add(RMax);
				for (const FMCStatusSample& S : St.Sample)                                                  // SSP:92-99 playerList
					FE.PlayerNames.Add(MCPlainText(S.Name.IsEmpty() ? MCLang(TEXT("multiplayer.status.anonymous_player")) : S.Name));
				if (St.Sample.Num() < St.OnlinePlayers)                                                     // SSP:104-108 "and_more"
					FE.PlayerNames.Add(MCPlainText(MCLang(TEXT("multiplayer.status.and_more")).Replace(TEXT("%s"), *FString::FromInt(St.OnlinePlayers - St.Sample.Num()))));
			}
			else
			{
				FMCTextRun RUn; RUn.Text = MCLang(TEXT("multiplayer.status.unknown")); RUn.Color = 0x555555; RUn.bHasColor = true; // SSP:111
				FE.PlayerCount.Add(RUn);
			}
			// Switch at ServerSelectionList.java:410-440: SUCCESSFUL when the protocol is the
			// current one (778 = 26.4, MCServerPinger.cpp:213), else INCOMPATIBLE; PingMs still -1 -> PINGING.
			FE.State = FE.Ping < 0 ? FMCServerListScreen::PINGING
				: (FE.Protocol == MC264::ProtocolVersion ? FMCServerListScreen::SUCCESSFUL : FMCServerListScreen::INCOMPATIBLE);
			if (St.Favicon.Num()) { FE.IconKey = MCMenu_StoreIcon(St.Favicon); const FString Icon = FPaths::GetCleanFilename(FE.IconKey); if (E.Icon != Icon) { E.Icon = Icon; MCMenu_SaveServerList(); } }                  // SSP:112-117 favicon -> icon (validateIcon ServerData.java:124-134)
		}
		E.bPinged = true; E.bOk = true;
		E.Motd = MCTextString(St.Description);
		E.VersionName = St.bHasVersion ? St.VersionName : FString();
		E.VersionProtocol = St.bHasVersion ? St.VersionProtocol : 0;
		E.MaxPlayers = St.bHasPlayers ? St.MaxPlayers : 0;
		E.OnlinePlayers = St.bHasPlayers ? St.OnlinePlayers : 0;
		E.LatencyMs = (int32)St.PingMs;
		E.bCantResolve = false; E.bDeadPort = false;
		UE_LOG(LogMCUnreal, Log, TEXT("P6M ping %s OK: %d/%d players, %dms, protocol %d"),
			*E.Host, E.OnlinePlayers, E.MaxPlayers, E.LatencyMs, E.VersionProtocol);
	}
	else
	{
		// SSP:162-166 onPingFailed: motd = CANT_CONNECT (-65536), status emptied; state UNREACHABLE
		// only when the connect itself failed, else Java leaves it at PINGING.
		if (FEPtr)
		{
			FMCServerListScreen::FEntry& FE = *FEPtr;
			FMCTextRun R; R.Text = MCLang(TEXT("multiplayer.status.cannot_connect")); R.Color = 0xFF0000; R.bHasColor = true; // -65536 = 0xFF0000 (SSP:46)
			FE.Motd.Empty(); FE.Motd.Add(R);
			FE.Version.Empty(); FE.Protocol = 0; FE.Ping = -1;
			FE.PlayerCount.Empty(); FE.PlayerNames.Empty();
			FE.State = St.bUnreachable ? FMCServerListScreen::UNREACHABLE : FMCServerListScreen::PINGING;
			// Q204: SSP:141-146 onDisconnect(!success): onPingFailed ran above, then pingLegacyServer
			// (SSP:168-188) pings the pre-1.7 protocol on its own connection. The callback (SSP:179-185)
			// flips the row to INCOMPATIBLE with the legacy answer; the protocol is NOT set (Java doesn't
			// touch data.protocol). A failed legacy ping changes nothing (SSP:185-186 no else).
			const FString Addr = FE.Address;
			GMCMenuLegacyPinger.Ping(Addr, [Idx, Addr](const FMCLegacyPingResult& R)
			{
				if (!GMCServerList.IsValidIndex(Idx)) return;
				if (!GMCMenuServerScreen.Servers.IsValidIndex(Idx) || GMCMenuServerScreen.Servers[Idx].Address != Addr) return; // the list was rebuilt meanwhile
				FMCServerEntry& LE = GMCServerList[Idx];
				FMCServerListScreen::FEntry& FE = GMCMenuServerScreen.Servers[Idx];
				if (!R.bOk) return;                                                        // SSP:185-186: silent
				FE.State = FMCServerListScreen::INCOMPATIBLE;                              // SSP:180 setState(INCOMPATIBLE)
				FMCTextRun Base;                                                           // SSP:181-182 Component.literal: default style, the § codes still colour (MCRichText_FromLegacy)
				FE.Version = MCRichText_FromLegacy(R.Version, Base);
				FE.Motd = MCRichText_FromLegacy(R.Motd, Base);
				FE.PlayerCount.Empty(); FE.PlayerNames.Empty();
				FMCTextRun ROn; ROn.Text = FString::FromInt(R.Players); ROn.Color = 0xAAAAAA; ROn.bHasColor = true; // formatPlayerCount (SSP:190-193): counts GRAY, "/" DARK_GRAY
				FMCTextRun RSlash; RSlash.Text = TEXT("/"); RSlash.Color = 0x555555; RSlash.bHasColor = true;
				FMCTextRun RMax; RMax.Text = FString::FromInt(R.MaxPlayers); RMax.Color = 0xAAAAAA; RMax.bHasColor = true;
				FE.PlayerCount.Add(ROn); FE.PlayerCount.Add(RSlash); FE.PlayerCount.Add(RMax);
				// SSP:184 SSP:184:
				LE.VersionName = R.Version; LE.Motd = R.Motd;
				LE.MaxPlayers = R.MaxPlayers; LE.OnlinePlayers = R.Players;
			});
		}
		E.bPinged = true; E.bOk = false; E.LatencyMs = -1;
		E.Motd = MCLang(TEXT("multiplayer.status.cannot_connect"));
		E.bCantResolve = St.bUnreachable; E.bDeadPort = !St.bUnreachable;
		UE_LOG(LogMCUnreal, Warning, TEXT("P6M ping %s FAILED (unreachable=%d)"), *E.Host, St.bUnreachable ? 1 : 0);
	}
}

// Q168: rebuild the screen list from the saved one — online servers, then ONE LAN header, then
// LAN servers (ServerSelectionList.refreshEntries SSL:85-99; the header label lanServer.scanning
// is drawn by the screen, SSL:68,:170-193; no LAN discovery here). The previous selection is
// restored by matching address (SSL:91-98). bRepingAll = the page opened or Refresh was pressed.
static void MCMenu_RebuildServerScreen(bool bRepingAll)
{
	GMCMenuPinger.Cancel(); // removeAll drops the in-flight pings without callbacks (SSP:212-224)
	const FString PrevAddr = GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
		? GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Address : FString();
	const TArray<FMCServerListScreen::FEntry> Old = MoveTemp(GMCMenuServerScreen.Servers); // answered rows keep their state (ServerData lives on, SSL:85-99)
	GMCMenuServerScreen.Servers.Reset();
	for (const FMCServerEntry& E : GMCServerList)
	{
		if (E.bHidden) continue; // ServerList.java: hidden servers never reach the screen list (serverList vs hiddenServerList, :23-24)
		FMCServerListScreen::FEntry FE;
		FE.Name = E.Name;
		FE.Address = FString::Printf(TEXT("%s:%d"), *E.Host, E.Port); // the pinger parses host:port itself (MCServerPinger.h:56)
		FE.Motd = MCPlainText(MCLang(TEXT("multiplayer.status.pinging"))); // ping start motd (SSP:65-66)
		if (!E.Icon.IsEmpty()) if (const FString Icon = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/gui") / E.Icon; FPaths::FileExists(Icon)) FE.IconKey = Icon; // the icon of the last visit, until the ping brings another
		const FMCServerListScreen::FEntry* Was = bRepingAll ? nullptr : Old.FindByPredicate([&FE](const FMCServerListScreen::FEntry& O)
			{ return O.Kind == FE.Kind && O.Address == FE.Address && O.State != FMCServerListScreen::INITIAL && O.State != FMCServerListScreen::PINGING; });
		if (Was) { const FString KeepName = FE.Name; FE = *Was; FE.Name = KeepName; }
		GMCMenuServerScreen.Servers.Add(FE);
		if (!Was)
		{
			const FString Addr = FE.Address;
			const int32 Idx = GMCMenuServerScreen.Servers.Num() - 1; // online entries keep the GMCServerList index
			GMCMenuPinger.Ping(Addr, [Idx](const FMCServerStatus& St) { MCMenu_ApplyPing(Idx, St); });
		}
	}
	FMCServerListScreen::FEntry Header;
	Header.Kind = FMCServerListScreen::EKind::LANHeader;
	GMCMenuServerScreen.Servers.Add(Header); // SSL:170-193: the header is one entry of the children list
	const TArray<FMCLanServerEntry> LanAll = GCMLanFinder.GetAll(); // refreshEntries keeps the LAN rows (SSL:87-89), the rebuild re-adds them from the detector list
	for (const FMCLanServerEntry& L : LanAll)
	{
		FMCServerListScreen::FEntry LanFE;
		LanFE.Kind = FMCServerListScreen::EKind::Network;
		LanFE.Motd = MCPlainText(L.Motd);   // serverData.getMotd (SSL:212)
		LanFE.Address = L.Address;          // serverData.getAddress (SSL:216)
		GMCMenuServerScreen.Servers.Add(MoveTemp(LanFE));
	}
	GMCMenuServerScreen.Selected = -1; // refreshEntries (SSL:85-99): only a previous selection comes back
	for (int32 i = 0; i < GMCMenuServerScreen.Servers.Num(); ++i)
		if (!PrevAddr.IsEmpty() && GMCMenuServerScreen.Servers[i].Address == PrevAddr) { GMCMenuServerScreen.Selected = i; break; }
	MCMenu_SyncSelection();
	GMCMenuServerScreen.ScrollToSelected();
}

// Q349: JoinMultiplayerScreen.tick:130-134 — takeDirtyServers, and when the detector list changed the
// LAN rows are rebuilt from it (ServerSelectionList.updateNetworkServers SSL:117-125: clear, re-add
// every found server, refreshEntries). The selection follows the row by its LAN position, like
// matches() keeps the entry (SSL:91-98, :186-188).
static void MCMenu_ApplyLanTick()
{
	const TArray<FMCLanServerEntry> Found = GCMLanFinder.TakeDirtyServers(); // takeDirtyServers (LSD:71-79), null when clean
	if (Found.Num() == 0) return;                                            // JMS:131-134: only a non-null list updates the rows
	const bool bSelWasNet = GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
		&& GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind == FMCServerListScreen::EKind::Network;
	int32 SelNetIdx = 0;
	if (bSelWasNet)
		for (int32 i = 0; i < GMCMenuServerScreen.Selected; ++i)
			if (GMCMenuServerScreen.Servers[i].Kind == FMCServerListScreen::EKind::Network) ++SelNetIdx;
	int32 OldNetCount = 0; // SSL:118 newServerCount = dirty.size() - old networkServers.size(): only NEW servers get narrated (SSL:127-135)
	for (int32 i = GMCMenuServerScreen.Servers.Num() - 1; i >= 0; --i)
		if (GMCMenuServerScreen.Servers[i].Kind == FMCServerListScreen::EKind::Network) { ++OldNetCount; GMCMenuServerScreen.Servers.RemoveAt(i); } // networkServers.clear() (SSL:119)
	int32 HeaderIdx = INDEX_NONE;
	for (int32 i = 0; i < GMCMenuServerScreen.Servers.Num(); ++i)
		if (GMCMenuServerScreen.Servers[i].Kind == FMCServerListScreen::EKind::LANHeader) { HeaderIdx = i; break; }
	const int32 At = HeaderIdx == INDEX_NONE ? GMCMenuServerScreen.Servers.Num() : HeaderIdx + 1; // the rows sit below the LAN header (SSL:87-89)
	for (int32 i = 0; i < Found.Num(); ++i)
	{
		FMCServerListScreen::FEntry LanFE;
		LanFE.Kind = FMCServerListScreen::EKind::Network;
		LanFE.Motd = MCPlainText(Found[i].Motd); // serverData.getMotd (SSL:212)
		LanFE.Address = Found[i].Address;        // serverData.getAddress (SSL:216)
		GMCMenuServerScreen.Servers.Insert(MoveTemp(LanFE), At + i);
	}
	// SSL:127-135: a NEWLY found server whose row lies in the viewport is narrated multiplayer.lan.server_found
	// (narrator.saySystemQueued, SSL:134); the narration text is getServerNarration (SSL:253-255) = lanServer.title + SPACE + motd.
	for (int32 i = OldNetCount; i < Found.Num(); ++i)
	{
		const int32 RowTop = GMCMenuServerScreen.RowTop(At + i);
		const int32 RowBottom = RowTop + 36; // item height 36 (JoinMultiplayerScreen.java:63)
		if (RowBottom >= GMCMenuServerScreen.ListY() && RowTop <= GMCMenuServerScreen.ListBottom()) // viewport test (SSL:132 rowBottom >= getY() && rowTop <= getBottom())
		{
			const FString Narr = MCLang(TEXT("lanServer.title")) + TEXT(" ") + Found[i].Motd;
			FString Line = MCLang(TEXT("multiplayer.lan.server_found")); // "New server found: %s" (MCLang.generated.h:5907)
			Line.ReplaceInline(TEXT("%s"), *Narr);
			GMCNarrator.SaySystemQueued(Line);
		}
	}
	GMCMenuServerScreen.Selected = -1;
	if (bSelWasNet) // the selected row is re-found by its LAN position; a vanished server leaves nothing selected
	{
		int32 Net = 0;
		for (int32 i = 0; i < GMCMenuServerScreen.Servers.Num(); ++i)
			if (GMCMenuServerScreen.Servers[i].Kind == FMCServerListScreen::EKind::Network)
			{
				if (Net == SelNetIdx) { GMCMenuServerScreen.Selected = i; break; }
				++Net;
			}
	}
	MCMenu_SyncSelection();
}

// Q168: after a swap the screen reordered its entries (AbstractSelectionList.java:74-78); mirror
// the online order into the saved list so the move persists (card: "Swap must also be done in the
// saved list"). Entries are matched by their address, consumed in screen order.
static void MCMenu_MirrorListOrder()
{
	TArray<FMCServerEntry> Ordered;
	TArray<bool> Used;
	Used.Init(false, GMCServerList.Num());
	for (const FMCServerListScreen::FEntry& FE : GMCMenuServerScreen.Servers)
	{
		if (FE.Kind != FMCServerListScreen::EKind::Online) continue;
		for (int32 i = 0; i < GMCServerList.Num(); ++i)
		{
			if (Used[i]) continue;
			const FMCServerEntry& E = GMCServerList[i];
			if (FE.Address == FString::Printf(TEXT("%s:%d"), *E.Host, E.Port)) { Used[i] = true; Ordered.Add(E); break; }
		}
	}
	for (int32 i = 0; i < GMCServerList.Num(); ++i) if (!Used[i]) Ordered.Add(GMCServerList[i]);
	GMCServerList = MoveTemp(Ordered);
	MCMenu_SaveServerList();
}

// Q168: the delete question's ConfirmScreen layout — MCWarningPos (MCDialogWait.cpp:42-73) with
// the question's own title + message; message max width GuiW - 50 (ConfirmScreen.java:68).
struct FMCMenuConfirmPos { int32 TitleX = 0, TitleY = 0, MsgX = 0, MsgY = 0, MsgWid = 0, MsgH = 0, YesX = 0, YesY = 0, NoX = 0, NoY = 0; TArray<FMCRichText> Lines; };
static FMCMenuConfirmPos MCMenu_ConfirmPos(int32 GuiW, int32 GuiH, const FMCDeleteConfirm& C)
{
	FMCMenuConfirmPos P;
	TArray<FMCRichText> All;
	MCGui_Split(C.Message, GuiW - 50, All);                                  // setMaxWidth(width - 50) (ConfirmScreen.java:68)
	const int32 MaxLines = 15;                                               // setMaxRows(15) (ConfirmScreen.java:68)
	if (All.Num() > MaxLines)
	{
		FMCRichText Last = MCGui_Head(All[MaxLines - 1], MCGui_Width(All[MaxLines - 1]) - MCGui_Width(MCPlainText(TEXT("...")))); // MultiLineLabel.java:85-86
		FMCTextRun Ell; Ell.Text = TEXT("..."); Last.Add(Ell);               // MultiLineLabel.java:87-90
		All[MaxLines - 1] = MoveTemp(Last);
		All.RemoveAt(MaxLines, All.Num() - MaxLines);
	}
	P.Lines = MoveTemp(All);
	int32 Widest = 0;
	for (const FMCRichText& Ln : P.Lines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
	P.MsgWid = FMath::Min(GuiW - 50, Widest);                                // MultiLineTextWidget.java:104-107
	P.MsgH = P.Lines.Num() * 9;                                              // MultiLineTextWidget.java:52-54
	const int32 TitleW = MCGui_Width(C.Title);
	const int32 RowW = 150 + 4 + 150;                                        // two 150-wide buttons, spacing 4 (ConfirmScreen.java:51,72-73)
	const int32 ColW = FMath::Max(TitleW, FMath::Max(P.MsgWid, RowW));       // GridLayout.java:87
	const int32 LayoutH = P.MsgH + 9 + 8 + 8 + 16 + 20;                      // ConfirmScreen.java:17,48-52
	const int32 LX = (int32)(0.5f * (float)(GuiW - ColW));                   // ConfirmScreen.java:60-61
	const int32 LY = (int32)(0.5f * (float)(GuiH - LayoutH));
	P.TitleX = LX + (int32)(0.5f * (float)(ColW - TitleW));
	P.TitleY = LY;
	P.MsgX = LX + (int32)(0.5f * (float)(ColW - P.MsgWid));
	P.MsgY = LY + 9 + 8;
	P.YesX = LX + (int32)(0.5f * (float)(ColW - RowW));
	P.YesY = LY + 9 + 8 + P.MsgH + 8 + 16;
	P.NoX = P.YesX + 150 + 4; P.NoY = P.YesY;
	return P;
}

static bool GMCMenuOldServerIgnored = false; // waited long enough for it
// A stopping server gives its port back before it has saved the world and ended. Until then it holds the world and the file its output goes to, and
// a "Done" of the old one in that file would pass for the new one's.
static bool MCMenu_OldServerGone()
{
	const FString Out = MCMenu_ServerDir() / TEXT("bundled_server.log"); IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	return !PF.FileExists(*Out) || PF.DeleteFile(*Out);
}

static FString MCMenu_PropEscape(const FString& S) { return S.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" ")); } // java.util.Properties
static TMap<FString, FString> GBundledRules; // the create page's rules of the running start
void MCMenu_StartSingleplayer(const FMCWorldProps& Props)
{
	if (!MCOwner_Ok()) { UE_LOG(LogMCUnreal, Warning, TEXT("OWNER: no world without an account that owns the game")); return; }
	UE_LOG(LogMCUnreal, Log, TEXT("P6M single: enter state=%d"), (int8)GMCBootState);
	if (GMCBootState != EMCBootState::Menu) return;
	if (MCWorldRepair_Busy()) { UE_LOG(LogMCUnreal, Warning, TEXT("P6M single: the world tool is still at work")); return; } // it has a world open
	// The last world's server has to be gone first: it holds the port, and the client would join that world instead of this one.
	// One left over from a game that was cut off (crash, power) is asked over its console, unless somebody plays on it.
	if (!MCLocalPortFree(MCOwnWorldPort()) || MCMenu_BundledRunning() || (!GMCMenuOldServerIgnored && !MCMenu_OldServerGone()))
	{
		if (MCMenu_BundledRunning()) MCMenu_AskBundledStop();
		else if (MCLocalConsole(MCOwnWorldPort() + 1, "test", "list").Contains(TEXT("There are 0 of"))) { UE_LOG(LogMCUnreal, Log, TEXT("P6M single: stopping a leftover world server")); MCLocalConsole(MCOwnWorldPort() + 1, "test", "stop"); }
		GBundledWaitProps = Props; GBundledWaitUntil = FPlatformTime::Seconds() + 40.0;
		MCMenu_ResetBootLoad(); // Q460: doWorldLoad shows the LevelLoadingScreen from the start of the boot (Minecraft.java:2155-2157)
		GMCBootState = EMCBootState::ServerStarting; GMCBootStatus = TEXT("Starting server...");
		return;
	}
	GBundledStopAsked = false; GBundledWaitUntil = 0.0; GMCMenuOldServerIgnored = false;
	GMCBootState = EMCBootState::ServerStarting;
	GMCMenuOptionsOpen = false; // Q142: console MCMenuGo single can leave the title options screen open — the game screens own Escape from here on
	GMCMenuOptionsFromTitle = false; // Q227: the options screen is gone, the title-icon flag with it
	MCMenu_ResetBootLoad(); // Q460: doWorldLoad shows the LevelLoadingScreen from the start of the boot (Minecraft.java:2155-2157)
	GMCBootStatus = TEXT("Starting server...");

	const FString ServerDir = FPaths::ProjectSavedDir() / TEXT("BundledServer");
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	PF.CreateDirectoryTree(*ServerDir);

	FString JavaExe, Classpath;
	if (!MCMenu_ServerFiles(JavaExe, Classpath)) { GMCBootState = EMCBootState::Menu; GMCBootStatus.Empty(); return; }
	GBundledProps = Props; const bool bPaper = MCOwnServer::IsPaper();

	// The rest up to server.properties: with -mcpaper.
	// eula auto-accept + minimal server.properties (TASK-P6M JOB 3 spec).
	// white-list=false is explicit: Paper's first-boot config merge (run-46) wrote
	// white-list=true into the properties even though we never asked for it, and the join
	// was rejected with "You are not white-listed on this server!".
	if (bPaper) FFileHelper::SaveStringToFile(TEXT("eula=true\n"), *(ServerDir / TEXT("eula.txt")));
	// Q177: level-name = the folder the world list Join selected; empty keeps the default "world"
	// (Saved/BundledServer/server.properties:32, Paper's merge of the properties below).
	// Q197: Props.LevelName (the new world's findAvailableName folder) wins; the create screen's extra values are
	// appended only when set, so joining an existing world keeps today's file exactly.
	const FString LevelName = !Props.LevelName.IsEmpty() ? Props.LevelName : (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder);
	// Q409: view-distance / simulation-distance follow the options — IntegratedServer.tickServer hands
	// Math.max(2, options.renderDistance()/simulationDistance()) to the integrated server (:164-175).
	const int32 Q409ViewDist = FMath::Clamp((int32)GMCOptions.Get(TEXT("renderDistance")), 2, 32);          // IntegratedServer.java:164
	const int32 Q409SimDist = FMath::Max(2, (int32)GMCOptions.Get(TEXT("simulationDistance")));        // IntegratedServer.java:170
	// IntegratedServer.java:106 setUsesAuthentication(true): guests are checked with Mojang, the owner is let in by name before that is asked. Only when the owner is signed in for real: two players without an account could not play together otherwise. Test runs ask no real service
	FString GuestHost; const bool bCheckGuests = !bPaper && MCAccount().IsValid() && !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Value(FCommandLine::Get(), TEXT("-mcserviceshost="), GuestHost) && !FParse::Value(FCommandLine::Get(), TEXT("-mcsessionhost="), GuestHost); UE_LOG(LogMCUnreal, Log, TEXT("GUESTS: %s"), bCheckGuests ? TEXT("checked with Mojang") : TEXT("not checked, nobody is signed in"));
	FString PropsText = FString::Printf(TEXT("online-mode=%s\nserver-ip=127.0.0.1\nserver-port=%d\nspawn-protection=0\nlevel-seed=%s\nview-distance=%d\nsimulation-distance=%d\n"
		"white-list=false\nallow-flight=true\nbroadcast-rcon-to-ops=false\nenable-rcon=true\nrcon.port=%d\nrcon.password=test\nlevel-name=%s"), bCheckGuests ? TEXT("true") : TEXT("false"), MCOwnWorldPort(), *Props.LevelSeed, Q409ViewDist, Q409SimDist, MCOwnWorldPort() + 1, *LevelName);
	PropsText += FString::Printf(TEXT("\nsync-chunk-writes=%s"), GMCOptions.Get(TEXT("syncChunkWrites")) != 0.0 ? TEXT("true") : TEXT("false")); // IntegratedServer.forceSynchronousWrites (:464-466): options.syncWrites
	if (!Props.GameMode.IsEmpty()) PropsText += FString::Printf(TEXT("\ngamemode=%s"), *Props.GameMode);                                       // CreateWorldScreen.java:357 gameMode.gameType
	if (!Props.Difficulty.IsEmpty()) PropsText += FString::Printf(TEXT("\ndifficulty=%s"), *Props.Difficulty);                                 // :358 DifficultySettings.difficulty (0 peaceful .. 3 hard)
	if (!Props.Hardcore.IsEmpty()) PropsText += FString::Printf(TEXT("\nhardcore=%s"), *Props.Hardcore);                                       // :358 DifficultySettings.hardcore
	if (!Props.GenerateStructures.IsEmpty()) PropsText += FString::Printf(TEXT("\ngenerate-structures=%s"), *Props.GenerateStructures);         // :360 options().generateStructures()
	if (!Props.LevelType.IsEmpty()) PropsText += FString::Printf(TEXT("\nlevel-type=%s"), *Props.LevelType);                                   // WorldGenSettings preset (minecraft:normal by default)
	if (!Props.GeneratorSettings.IsEmpty()) PropsText += FString::Printf(TEXT("\n%s"), *Props.GeneratorSettings);                              // Q218: the flat generator-settings line (DedicatedServerProperties.java:145)
	if (!Props.InitialEnabledPacks.IsEmpty()) PropsText += FString::Printf(TEXT("\ninitial-enabled-packs=%s"), *Props.InitialEnabledPacks);     // Q218: the enabled experiment pack ids (DedicatedServerProperties.java:156-159)
	if (!GMCMenuInitialDisabledPacks.IsEmpty()) PropsText += FString::Printf(TEXT("\ninitial-disabled-packs=%s"), *GMCMenuInitialDisabledPacks); // Q344: the available but unselected pack ids (DedicatedServerProperties.java:158)
	// The REAL join name: mc.username is what MCMenu_RequestConnect hands ConnectToMinecraftServer
	// (MCUnrealPlayerController.cpp:106-108 CVarMCUsername, :517-529) — test clients are not named "Player".
	FString Q437JoinName = TEXT("Player");
	if (const IConsoleVariable* Q437NameCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.username")))
	{
		FString Q437CVarName(Q437NameCVar->GetString());
		Q437CVarName.TrimStartAndEndInline();
		if (!Q437CVarName.IsEmpty()) Q437JoinName = Q437CVarName;
	}
	if (!bPaper) // what IntegratedServer takes from the client (OwnServer.Settings); an existing world keeps its own values, those above are for a new one
	{
		if (!GMCMenuGameRulesApplied.IsEmpty()) GBundledRules = MoveTemp(GMCMenuGameRulesApplied); else if (PF.FileExists(*(ServerDir / LevelName / TEXT("level.dat")))) GBundledRules.Reset(); // kept for the safe mode start of a world that was not made yet
		GMCMenuGameRulesApplied.Reset(); FString Rules, H; for (const TPair<FString, FString>& R : GBundledRules) Rules += (Rules.IsEmpty() ? TEXT("") : TEXT(",")) + R.Key + TEXT("=") + R.Value; // doWorldLoad(..., Optional<GameRules>)
		const bool bTest = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) || FParse::Value(FCommandLine::Get(), TEXT("-mcserviceshost="), H) || FParse::Value(FCommandLine::Get(), TEXT("-mcsessionhost="), H); // as MCFs_TestHost: a test run asks no real service
		PropsText += FString::Printf(TEXT("\nmcunreal-owner=%s\nmcunreal-allow-commands=%s\nmcunreal-level-display-name=%s\nmcunreal-gamerules=%s\nmcunreal-entity-distance-scaling=%.3f\nmcunreal-services=%s\nmcunreal-stop-with-input=true\n"),
			*Q437JoinName, MCWorld_AllowCommands(ServerDir / LevelName) ? TEXT("true") : TEXT("false"), *MCMenu_PropEscape(Props.DisplayName), *MCMenu_PropEscape(Rules), GMCOptions.Get(TEXT("entityDistanceScaling")), bTest ? TEXT("false") : TEXT("true"));
	}
	FFileHelper::SaveStringToFile(PropsText, *(ServerDir / TEXT("server.properties")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	if (bPaper)
	{
	// Q437b: ops.json must carry the joiner's entry before java starts, on EVERY start. Java reads the key "level"
	// (ServerOpListEntry.java:19-21; a missing "level" = PermissionLevel.ALL = id 0, PermissionLevel.java:9) — the old
	// block wrote "permissions", a key Minecraft never reads, and only when the file was missing. PlayerList.isOp
	// (m264 PlayerList.java:584-590): the bundled server's joiner is op exactly when the world allows commands.
	const FString OpsPath = ServerDir / TEXT("ops.json");
	// Offline UUID = version 3 UUID of MD5("OfflinePlayer:"+name), same bits as UMCConnection::DeriveOfflineProfileId
	// (MCConnection.cpp:505-529), formatted like java.util.UUID.toString (8-4-4-4-12 hex).
	const FString Q437OfflineInput = FString::Printf(TEXT("OfflinePlayer:%s"), *Q437JoinName);
	const FString Q437Md5Hex = FMD5::HashAnsiString(*Q437OfflineInput);
	uint8 Q437Md5[16];
	for (int32 Q437I = 0; Q437I < 16; ++Q437I) Q437Md5[Q437I] = (uint8)FParse::HexNumber(*Q437Md5Hex.Mid(Q437I * 2, 2));
	uint64 Q437Most = 0, Q437Least = 0;
	for (int32 Q437I = 0; Q437I < 8; ++Q437I) Q437Most = (Q437Most << 8) | Q437Md5[Q437I];
	for (int32 Q437I = 8; Q437I < 16; ++Q437I) Q437Least = (Q437Least << 8) | Q437Md5[Q437I];
	Q437Most = (Q437Most & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000003000ULL;   // version 3 (MCConnection.cpp:520)
	Q437Least = (Q437Least & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL; // IETF variant (MCConnection.cpp:521)
	const FString Q437OpsUuid = FString::Printf(TEXT("%08x-%04x-%04x-%04x-%012llx"),
		(uint32)(Q437Most >> 32), (uint32)((Q437Most >> 16) & 0xFFFFULL), (uint32)(Q437Most & 0xFFFFULL),
		(uint32)((Q437Least >> 48) & 0xFFFFULL), Q437Least & 0xFFFFFFFFFFFFULL); // the last 48 bits
	// Rewrite: keep every other entry verbatim, take out the joiner's entry (name or uuid match) and put it back
	// with "level":4 only when the world allows commands. An unreadable existing ops.json is left alone.
	const bool Q437Allow = MCWorld_AllowCommands(ServerDir / LevelName);
	FString Q437OpsText;
	bool Q437OpsOk = true;
	if (PF.FileExists(*OpsPath)) Q437OpsOk = FFileHelper::LoadFileToString(Q437OpsText, *OpsPath);
	if (!Q437OpsOk)
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("Q437b: ops.json unreadable, left alone: %s"), *OpsPath);
	}
	else
	{
		// Split the top-level array into {...} objects by brace depth (string contents skipped). Fields per
		// ServerOpListEntry.java:17-39 and NameAndId.java:41-44 ("uuid" + "name").
		TArray<FString> Q437Entries;
		int32 Q437Depth = 0, Q437ObjStart = -1;
		bool Q437InString = false;
		for (int32 Q437I = 0; Q437I < Q437OpsText.Len(); ++Q437I)
		{
			const TCHAR Q437C = Q437OpsText[Q437I];
			if (Q437InString)
			{
				if (Q437C == TEXT('\\')) ++Q437I;
				else if (Q437C == TEXT('"')) Q437InString = false;
				continue;
			}
			if (Q437C == TEXT('"')) { Q437InString = true; continue; }
			if (Q437C == TEXT('{')) { if (Q437Depth == 0) Q437ObjStart = Q437I; ++Q437Depth; }
			else if (Q437C == TEXT('}'))
			{
				--Q437Depth;
				if (Q437Depth == 0 && Q437ObjStart >= 0) { Q437Entries.Add(Q437OpsText.Mid(Q437ObjStart, Q437I - Q437ObjStart + 1)); Q437ObjStart = -1; }
			}
		}
		auto Q437Field = [](const FString& Json, const TCHAR* Key, FString& Out)
		{
			const FString Q437Keyed = FString::Printf(TEXT("\"%s\""), Key);
			const int32 Q437K = Json.Find(Q437Keyed);
			if (Q437K == INDEX_NONE) return;
			const int32 Q437Q1 = Json.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, Q437K + Q437Keyed.Len());
			if (Q437Q1 == INDEX_NONE) return;
			const int32 Q437Q2 = Json.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, Q437Q1 + 1);
			if (Q437Q2 == INDEX_NONE) return;
			Out = Json.Mid(Q437Q1 + 1, Q437Q2 - Q437Q1 - 1);
		};
		TArray<FString> Q437Kept;
		for (const FString& Q437Entry : Q437Entries)
		{
			FString Q437EntryName, Q437EntryUuid;
			Q437Field(Q437Entry, TEXT("name"), Q437EntryName);
			Q437Field(Q437Entry, TEXT("uuid"), Q437EntryUuid);
			if (Q437EntryName.Equals(Q437JoinName, ESearchCase::IgnoreCase)
				|| (!Q437EntryUuid.IsEmpty() && Q437EntryUuid.Equals(Q437OpsUuid, ESearchCase::IgnoreCase))) continue; // replaced below
			Q437Kept.Add(Q437Entry);
		}
		Q437OpsText.Reset();
		Q437OpsText = TEXT("[");
		if (Q437Allow) // level 4 = PermissionLevel.OWNERS (PermissionLevel.java:13); field order per ServerOpListEntry.java:17-39
			Q437OpsText += FString::Printf(TEXT("{\"uuid\":\"%s\",\"name\":\"%s\",\"level\":4,\"bypassesPlayerLimit\":false}"), *Q437OpsUuid, *Q437JoinName);
		for (const FString& Q437Keep : Q437Kept)
		{
			if (Q437OpsText.Len() > 1) Q437OpsText += TEXT(",");
			Q437OpsText += Q437Keep;
		}
		Q437OpsText += TEXT("]");
		FFileHelper::SaveStringToFile(Q437OpsText, *OpsPath);
	}
	} // bPaper

	void* StdInRead = nullptr, *StdInWrite = nullptr;
	FPlatformProcess::CreatePipe(StdInRead, StdInWrite, /*bWritePipeLocal=*/true); // the server must not hold the writing end itself: it saves and stops when this program is gone and the pipe ends
	// UE 5.9 CreatePipe clears HANDLE_FLAG_INHERIT on the READ end when bWritePipeLocal=false
	// (WindowsPlatformProcess.cpp:2260-2274), and CreateProc's VerifyHandleIsInheritable
	// (:256-272, called :760-761) then NULLS a non-inheritable PipeReadChild. Run-42 symptom:
	// "PipeReadChild passed to CreateProc is not inheritable" -> java got a NULL stdin, died
	// instantly with zero stdout. Re-arm the inherit flag before handing it over.
	::SetHandleInformation((HANDLE)StdInRead, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

	// java stdout+stderr -> bundled_server.log via cmd /c redirection. The old direct-pipe
	// stdout capture saw ZERO bytes for 8.5 minutes: JVM/launcher fatal errors go to stderr
	// (uncaptured), and FProcHandle::IsValid() (GenericPlatformProcess.h:150) only tests the
	// handle — it never reports child exit, so the dead java looked alive forever.
	const FString BundledLogPath = ServerDir / TEXT("bundled_server.log");
	PF.DeleteFile(*BundledLogPath);

	const FString Helper = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcserverdebug.jar")), HelperArg = PF.FileExists(*Helper) ? FString::Printf(TEXT(" --add-plugin=\"%s\""), *Helper) : FString(); // the F3 values of the server (Gui/MCServerDebug.h); nothing is put into the server's folder
	const FString ArgFilePath = ServerDir / TEXT("java_args.txt");
	if (!bPaper) FFileHelper::SaveStringToFile(FString::Printf(TEXT("--enable-native-access=ALL-UNNAMED --sun-misc-unsafe-memory-access=allow -cp \"%s\" mcunreal.OwnServer%s%s"), *Classpath.Replace(TEXT("\\"), TEXT("/")), Props.bBonusChest ? TEXT(" --bonusChest") : TEXT(""), Props.bSafeMode ? TEXT(" --safeMode") : TEXT("")), *ArgFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	else FFileHelper::SaveStringToFile(
		FString::Printf(TEXT("-Dpaper.disableMigrationDelay=true -cp \"%s\" org.bukkit.craftbukkit.Main --nogui%s%s%s"), *Classpath, Props.bBonusChest ? TEXT(" --bonusChest") : TEXT(""), Props.bSafeMode ? TEXT(" --safeMode") : TEXT(""), *HelperArg), // the delay: a world in Java's folder layout is moved at once, the player was asked before
		*ArgFilePath);

	const bool bPotato = MCOptions_Potato(), bFar = !bPaper && !bPotato && GMCOptions.Get(TEXT("extendedRenderDistance")) > 0; // up to 128 chunks: more memory, and chunks are written without waiting for the disk each time
	int32 Ram = 0; if (FParse::Value(FCommandLine::Get(), TEXT("-mc.world.ram="), Ram)) Ram = FMath::Clamp(Ram, 2, FMath::Max(2, (int32)FPlatformMemory::GetConstants().TotalPhysicalGB / 2)); // chosen in the launcher; never more than half of the computer
	const int32 HeapGB = bPaper ? 1 : Ram > 0 ? Ram : bPotato ? 2 : FMath::Clamp((int32)(FPlatformMemory::GetConstants().TotalPhysicalGB / (bFar ? 4 : 8)), 2, bFar ? 14 : 6);
	// Java's usual collector stops the world for up to a quarter of a second when tens of thousands of chunks are in memory; this one for about a millisecond, but it wants some room to work in.
	const FString Collector = !bPaper && HeapGB >= 4 ? FString(TEXT(" -XX:+UseZGC -XX:+UseCompactObjectHeaders -XX:ZUncommitDelay=20 -Dmcunreal.keepheap=true")) : FString();
	const FString JavaCmd = FString::Printf(
		TEXT("/c \"\"%s\" -Xms%s -Xmx%s -XX:+ExitOnOutOfMemoryError%s%s @java_args.txt > \"%s\" 2>&1\""), // by its name, in the working folder: with its whole path no world started in a folder with a space (until 1.0.1)
		*JavaExe, bPotato ? TEXT("128M") : TEXT("256M"), bPotato && Ram <= 0 ? TEXT("1280M") : *FString::Printf(TEXT("%dG"), HeapGB), bPotato && Ram <= 0 ? TEXT(" -XX:+UseSerialGC -XX:MaxMetaspaceSize=256M -Xss512k") : *Collector, bFar ? TEXT(" -Dmcunreal.far=true") : TEXT(""), *BundledLogPath);

	uint32 Pid = 0;
	GBundledProc = FPlatformProcess::CreateProc(TEXT("cmd.exe"), *JavaCmd,
		/*bLaunchDetached=*/false, /*bLaunchHidden=*/true, /*bLaunchReallyHidden=*/false,
		&Pid, /*PriorityModifier=*/0.0f, *ServerDir, /*PipeWriteChild=*/nullptr, StdInRead);

	FPlatformProcess::ClosePipe(StdInRead, nullptr); // the child has its own
	GBundledStdIn = StdInWrite; GBundledConverted = false;
	GBundledLogPath = BundledLogPath;
	GBundledPid = Pid;
	// The UE agent job only contains cmd.exe — on editor exit the job kills cmd but java is
	// orphaned (run-46: java 10904 survived taskkill //F of the editor). Kill the whole tree
	// on normal shutdown instead.
	FCoreDelegates::OnExit.AddStatic(&MCMenu_BundledShutdown);
	GBundledOutBuffer.Empty();
	GBundledDoneLogged = false;
	GBundledStartMs = FPlatformTime::Seconds() * 1000.0;
	UE_LOG(LogMCUnreal, Log,
		TEXT("P6M bundled server spawned: PID %u cmd='cmd.exe %s' dir='%s'"),
		Pid, *JavaCmd, *ServerDir);
}

void MCMenu_TickBundledServer()
{
	if (GMCBootState == EMCBootState::Menu) { if (!GBundledStopAsked && MCMenu_BundledRunning()) MCMenu_AskBundledStop(); return; } // left the world: IntegratedServer.halt saves and ends it
	if (GMCBootState != EMCBootState::ServerStarting) return;
	if (GBundledWaitUntil > 0.0)
	{
		static double Next = 0.0; const double Now = FPlatformTime::Seconds(); if (Now < Next) return; Next = Now + 0.25;
		const bool bGone = !MCMenu_BundledRunning() && MCLocalPortFree(MCOwnWorldPort()); // the port is free again
		if ((!bGone || !MCMenu_OldServerGone()) && Now < GBundledWaitUntil) return;
		GMCMenuOldServerIgnored = bGone;
		GBundledWaitUntil = 0.0; GMCBootState = EMCBootState::Menu;
		if (bGone) { MCMenu_CloseBundledHandles(); const FMCWorldProps P = GBundledWaitProps; MCMenu_StartSingleplayer(P); }
		else { GMCBootStatus = TEXT("Another world is still running"); UE_LOG(LogMCUnreal, Warning, TEXT("P6M single: port %d stays in use"), MCOwnWorldPort()); }
		return;
	}

	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();

	// Poll the redirected stdout+stderr file (cmd /c ... > bundled_server.log 2>&1).
	// cmd.exe holds the log open for WRITING for the server's whole life, and
	// FWindowsPlatformFile::OpenRead (WindowsPlatformFile.cpp:1528-1533) shares only
	// FILE_SHARE_READ unless AllowWrite is set — so IFileManager/LoadFileToString hit a
	// sharing violation every tick (run-46: 3914 consecutive failures, 'Done' never seen).
	// Read the tail 8KB directly with bAllowWrite=true instead.
	FString Tail;
	if (!GBundledLogPath.IsEmpty())
	{
		TUniquePtr<IFileHandle> Handle(PF.OpenRead(*GBundledLogPath, /*bAllowWrite=*/true));
		if (!Handle)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("P6M bundled: cannot open %s (not created yet?)"), *GBundledLogPath);
		}
		else
		{
			const int64 FileSize = Handle->Size();
			const int64 ReadSize = FMath::Min<int64>(FileSize, 8192);
			TArray<uint8> Buf;
			Buf.SetNumZeroed(ReadSize + 1);
			Handle->Seek(FileSize - ReadSize);
			// IFileHandle::Read returns BOOL (GenericPlatformFile.h:149), not a byte count —
			// run-48 captured `true` as 1 and read a single byte per tick.
			const bool bReadOk = Handle->Read(Buf.GetData(), ReadSize);
			Buf[ReadSize] = 0;
			const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Buf.GetData()), (int32)ReadSize);
			Tail = bReadOk ? FString::ConstructFromPtrSize(Conv.Get(), Conv.Length()) : FString(); // with a length given the converted text has no end mark: read as a plain string it went on into foreign memory, a crash in one of some twenty starts of a world (2026-12-28)
			// The 8KB window may start mid-line/mid-UTF8-char: drop the partial first line.
			const int32 FirstNl = Tail.Find(TEXT("\n"));
			if (FirstNl != INDEX_NONE && FileSize > ReadSize) // a short log is read from its start: its first line is whole, and it is where the conversion of a world is told
				Tail = Tail.Right(Tail.Len() - FirstNl - 1);
			// Q460: the server's own world-gen progress: LoggingLevelLoadListener logs "Preparing spawn area: N%" every 500 ms
			// (LoggingLevelLoadListener.java:60-63, menu.preparingSpawn MCLang.generated.h:5829), N = Mth.floor(serverProgress() * 100).
			const int32 SpawnAt = Tail.Find(TEXT("Preparing spawn area: "), ESearchCase::CaseSensitive, ESearchDir::FromEnd); // UE 5.9: FString::FindLast is gone; Find(..., FromEnd) is the same last-occurrence search (UnrealString.h.inl:1094)
			if (SpawnAt != INDEX_NONE)
			{
				const FString SpawnRest = Tail.Mid(SpawnAt + 22); // skip "Preparing spawn area: " (22 chars)
				const int32 PctAt = SpawnRest.Find(TEXT("%"));
				if (PctAt > 0)
				{
					const int32 SpawnPct = FCString::Atoi(*SpawnRest.Left(PctAt)); // the log writes Mth.floor(percent), plain digits
					GMCBootLoadingScreen.bHasProgress = true;                                  // serverStage != null from the first stage update on (LLT:89-91)
					GMCBootProgressTarget = FMath::Max(GMCBootProgressTarget, (float)SpawnPct / 100.0F); // the bar never grows backwards
				}
			}
		}
	}

	// OwnServer.main: a world that Paper has kept was backed up and changed into Minecraft's own layout; the backup's message is the one of the edit page (EditWorldScreen.java:176-200).
	const auto Told = [&Tail](const TCHAR* What) { TArray<FString> F; const int32 At = Tail.Find(What, ESearchCase::CaseSensitive); if (At == INDEX_NONE) return F; FString L = Tail.Mid(At); int32 End = 0; if (L.FindChar(TEXT('\n'), End)) L.LeftInline(End); L.TrimEndInline(); L.ParseIntoArray(F, TEXT("\t")); return F; };
	if (!GBundledConverted) if (const TArray<FString> F = Told(TEXT("MCOWN CONVERTED\t")); F.Num() >= 3)
	{
		GBundledConverted = true; UE_LOG(LogMCUnreal, Log, TEXT("P6M own server: the world was changed from Paper's layout, backup %s"), *F[1]);
		GMCHud.Toasts.AddSystemToast(MCToastId::WorldBackup, MCRichArgs(TEXT("selectWorld.edit.backupCreated"), { MCPlainText(GBundledProps.DisplayName.IsEmpty() ? GBundledProps.LevelName : GBundledProps.DisplayName) }), MCRichArgs(TEXT("selectWorld.edit.backupSize"), { MCPlainText(LexToString((int64)FMath::CeilToDouble(FCString::Atod(*F[2]) / 1048576.0))) }), -1);
	}

	if (!GBundledDoneLogged && Tail.Contains(TEXT("Done (")))
	{
		GBundledDoneLogged = true;
		FString DoneLine;
		TArray<FString> Lines;
		Tail.ParseIntoArrayLines(Lines);
		for (const FString& L : Lines)
			if (L.Contains(TEXT("Done ("))) { DoneLine = L; break; }
		const double ElapsedS = (FPlatformTime::Seconds() * 1000.0 - GBundledStartMs) / 1000.0;
		UE_LOG(LogMCUnreal, Log,
			TEXT("P6M bundled server PID %u ready after %.1fs: %s"), GBundledPid, ElapsedS, *DoneLine);
		GMCBootStatus = DoneLine;
		GMCBootState = EMCBootState::Joining;
		GMCBootLoadingScreen.bHasProgress = true; // the server's stages ran since world generation began (LLT:89-91)
		GMCBootProgressTarget = 1.0F;             // "Done (" = the server is ready, the last stage finished (LevelLoadProgressTracker.java:54-64)
		MCReport_Local(); MCQuickPlayLog_SetWorldData(EMCQuickPlayType::Singleplayer, GBundledProps.LevelName, GBundledProps.DisplayName.IsEmpty() ? GBundledProps.LevelName : GBundledProps.DisplayName); // doWorldLoad (Minecraft.java:2168-2169)
		MCMenu_RequestConnect(TEXT("127.0.0.1"), MCOwnWorldPort());
		return;
	}

	// IsProcRunning = WaitForSingleObject(handle, 0) != WAIT_TIMEOUT (WindowsPlatformProcess.cpp
	// IsProcRunning). FProcHandle::IsValid() stays true after the child exits, so it can never
	// report death — that is why run-42's dead java logged nothing for 8.5 minutes.
	if (GBundledProc.IsValid() && !FPlatformProcess::IsProcRunning(GBundledProc))
	{
		FString Flat = Tail;
		Flat.ReplaceInline(TEXT("\r\n"), TEXT(" | "));
		Flat.ReplaceInline(TEXT("\n"), TEXT(" | "));
		UE_LOG(LogMCUnreal, Warning,
			TEXT("P6M bundled server PID %u exited before 'Done'; bundled_server.log tail: %s"),
			GBundledPid, *Flat.Right(600));
		GMCBootState = EMCBootState::Menu;
		GMCBootStatus = TEXT("Bundled server failed to start — see Saved/BundledServer/bundled_server.log");
		MCMenu_CloseBundledHandles();
		if (const TArray<FString> F = Told(TEXT("MCOWN CONVERTFAILED\t")); F.Num() >= 2) // Java has no such step and no words for it
		{
			GMCBootStatus.Empty(); MCWorldRepair_Notice(MCPlainText(TEXT("This world could not be converted")), MCPlainText(FString::Printf(TEXT("It was made with the old Paper server and has to be converted once. That failed, and the world was left exactly as it was.\n\n%s"), *F[1])), TEXT("gui.back"), [] { MCMenu_EnterWorldList(); }); return;
		}
		// Q276: world-load failure analog (WorldOpenFlows.java:495-515): the first failure opens the
		// DatapackLoadFailureScreen with a safe-mode retry; the failure after a retry opens the AlertScreen.
		if (GBundledProps.bSafeMode)
		{
			GMCMenuSafeModeFailed.Title = MCPlainText(MCLang(TEXT("datapackFailure.safeMode.failed.title")));         // AlertScreen title (WOF:509)
			GMCMenuSafeModeFailed.Message = MCPlainText(MCLang(TEXT("datapackFailure.safeMode.failed.description"))); // description (WOF:510)
			GMCMenuSafeModeFailed.bShouldCloseOnEsc = true;                                                           // AlertScreen(..., GUI_BACK, true) (WOF:511-512)
			GMCMenuSafeModeFailed.Callback = []() { GMCMenuSafeModeFailedOpen = false; };                            // GUI_BACK -> onCancel (WOF:508)
			GMCMenuSafeModeFailed.OnClose = []() { GMCMenuSafeModeFailedOpen = false; };                             // escape -> Screen.onClose -> setScreen (AlertScreen.java:55-57; Screen.java:214-216)
			GMCMenuSafeModeFailedOpen = true;
		}
		else
		{
			GMCMenuDatapackFailure.bInWorld = false; // the menu is behind the screen, no world load is pending (Screen.java:446-456)
			GMCMenuDatapackFailure.OnSafeMode = []()
			{
				GMCMenuDatapackFailureOpen = false;
				FMCWorldProps P = GBundledProps; P.bSafeMode = true; MCMenu_StartSingleplayer(P); // retry openWorldLoadLevelStem(..., safeMode = true, ...) (WOF:501)
			};
			GMCMenuDatapackFailure.OnCancel = []() { GMCMenuDatapackFailureOpen = false; }; // safeClose + onCancel.run() (WOF:499-500): stay on the menu
			GMCMenuDatapackFailureOpen = true;
		}
	}
}

void MCMenu_KillBundledServer()
{
	MCOwnServer::Frame(false, false); // the link ends before the server does
	// Run-60 orphan path: handle already reset (failed-start poll or double call) but the tree
	// is still alive — taskkill it by PID directly.
	if (!GBundledProc.IsValid() && GBundledPid != 0)
	{
		const FString Args = FString::Printf(TEXT("/F /T /PID %u"), GBundledPid);
		FString Out, Err;
		int32 Ret = -1;
		FPlatformProcess::ExecProcess(TEXT("taskkill.exe"), *Args, &Ret, &Out, &Err);
		UE_LOG(LogMCUnreal, Log, TEXT("P6M bundled server: no handle, taskkill %s ret=%d out='%s' err='%s'"),
			*Args, Ret, *Out.TrimStartAndEnd(), *Err.TrimStartAndEnd());
		GBundledPid = 0;
		MCMenu_CloseBundledHandles();
		return;
	}
	if (GBundledProc.IsValid())
	{
		// Graceful stop through the server console on stdin.
		if (GBundledStdIn)
		{
			const uint8 StopCmd[] = { 's', 't', 'o', 'p', '\n' };
			FPlatformProcess::WritePipe(GBundledStdIn, StopCmd, 5);
		}
		UE_LOG(LogMCUnreal, Log, TEXT("P6M bundled server: sent 'stop' to PID %u, waiting up to 30s"), GBundledPid);
		for (int32 i = 0; i < 300 && FPlatformProcess::IsProcRunning(GBundledProc); ++i) // IsValid only tests the handle: this always took the whole time
			FPlatformProcess::Sleep(0.1f);
		if (FPlatformProcess::IsProcRunning(GBundledProc))
		{
			// /T: kill the whole tree — GBundledPid is cmd.exe, java is its child.
			const FString Args = FString::Printf(TEXT("/F /T /PID %u"), GBundledPid);
			FString Out, Err;
			int32 Ret = -1;
			FPlatformProcess::ExecProcess(TEXT("taskkill.exe"), *Args, &Ret, &Out, &Err);
			UE_LOG(LogMCUnreal, Log, TEXT("P6M bundled server: taskkill %s ret=%d out='%s' err='%s'"),
				*Args, Ret, *Out.TrimStartAndEnd(), *Err.TrimStartAndEnd());
		}
	}
	MCMenu_CloseBundledHandles();
}

void MCMenu_EnterServerList()
{
	GMCMenuScreen = EMCMenuScreen::ServerList;
	if (GMCServerList.Num() == 0) MCMenu_LoadServerList();
	GCMLanFinder.Start(); // JoinMultiplayerScreen.init:53-60: new LanServerList + LanServerDetector, started with the screen
	MCMenu_RebuildServerScreen(/*bRepingAll=*/true); // the card: pinged when the page opens
	UE_LOG(LogMCUnreal, Log, TEXT("P6M: entered server list (%d entries)"), GMCServerList.Num());
}

// Q189: ClientboundCodeOfConductPacket opens the screen with the literal text (ClientConfigurationPacketListenerImpl.java:147-155).
void MCMenu_OpenCodeOfConduct(const FString& Text)
{
	GMCMenuCodeOfConduct.Open(GMCMenuServerScreen.GuiW, GMCMenuServerScreen.GuiH); // Open keeps Message (MCServerNotices.h:47)
	GMCMenuCodeOfConduct.Message = MCPlainText(Text); // contents = Component.literal(codeOfConductText) (CodeOfConductScreen.java:35)
	GMCMenuCodeOfConduct.Accept = [](bool bAccepted)
	{
		const bool bCheck = GMCMenuCodeOfConduct.bChecked; // stopShowing.selected() read by onResult (CCS:49)
		GMCMenuCodeOfConductOpen = false;                  // setScreen(lastScreen) (CCPLI:151); the decline path lands on the disconnect screen
		if (GMCMenuConnection) GMCMenuConnection->ResolveCodeOfConduct(bAccepted, bCheck);
	};
	GMCMenuCodeOfConductOpen = true;
}

// Q234: the Mojang Studios loading overlay (LoadingOverlay.java), shown once when the title page
// opens for the first time after the start. Skipped with mc.net.autojoin 1 or -mcnoinput so the
// tests stay the same; -mcshowlogo on the command line always shows it.
void MCMenu_ShowLoadingOverlay()
{
	const bool bForce = FParse::Param(FCommandLine::Get(), TEXT("mcshowlogo")); // -mcshowlogo forces it
	if (!bForce)
	{
		const IConsoleVariable* AutoJoin = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.net.autojoin"));
		if (AutoJoin && AutoJoin->GetInt() != 0) return;                    // mc.net.autojoin 1: skip
		if (FParse::Param(FCommandLine::Get(), TEXT("mcnoinput"))) return;  // -mcnoinput: skip
	}
	// The GUI painter loads the logo as a raw file from Content/MCUnreal/Textures/gui/mojangstudios.png
	// (MCGuiDraw.cpp SmoothFile :36-47); copy it from the extracted jar assets when it is not there yet.
	const FString Dst = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/gui/mojangstudios.png");
	if (!FPaths::FileExists(Dst))
	{
		const IConsoleVariable* DataDir = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.data.dir")); // MCUnrealGameMode.cpp:10-12
		const FString Src = (DataDir ? DataDir->GetString() : FString(TEXT("G:/minecraftunreal/mc264-data")))
			/ TEXT("client-assets/textures/gui/title/mojangstudios.png");
		TArray<uint8> Png;
		if (FFileHelper::LoadFileToArray(Png, *Src)) FFileHelper::SaveArrayToFile(Png, *Dst);
	}
	GMCMenuLoading.Start(FPlatformTime::Seconds() * 1000.0, /*bFadeIn=*/true); // Util.getMillis base (LoadingOverlay.java:63)
}

void MCMenu_DrawLoadingOverlay(FMCGuiList& L, const int32 GuiW, const int32 GuiH, const double NowMs, const bool bDark)
{
	if (!GMCMenuLoading.Active()) return;
	// Progress = 1 as soon as the menu textures are loaded: both atlases load in NativeTick before the
	// first paint (MCMainMenu.cpp:1811-1814), so the overlay starts at full progress and only fades.
	// With an account the answers of the service come first: buildInitialScreens waits for them (Minecraft.multiplayerBan -> userPropertiesFuture.join).
	GMCMenuLoading.Draw(L, GuiW, GuiH, NowMs, MCStartNotices_Pending() ? 0.95f : 1.0f, bDark);
}

// Q168: DirectJoinServerScreen (JoinMultiplayerScreen.java:71). onSelect reads ipEdit.getValue()
// (DJSS:68-71); removed writes lastServer back into the options (DJSS:78-82).
static void MCMenu_StartConnecting(const FString& Host, int32 Port, const FString& Ip, const FString& Name, bool bQuickPlay); // below
static FMCServerEntry MCMenu_FindOrAddHidden(const FString& Host, int32 Port);
void MCMenu_OpenDirectConnect()
{
	GMCMenuPinger.Cancel(); // the list is covered by the form; its pings stop (SSP:212-224)
	const int32 W = GMCMenuServerScreen.GuiW, H = GMCMenuServerScreen.GuiH;
	GMCMenuDirect.OnClose = []()
	{
		GMCMenuDirect.bOpen = false;
		GMCMenuDirect.Removed();                          // DJSS:78-82: lastServer back into the options
		GMCDirectConnectMode = false;
		MCMenu_RebuildServerScreen(false);
	};
	GMCMenuDirect.OnCallback = [](bool bOk)
	{
		const FString Addr = GMCMenuDirect.IpEdit.Value;  // onSelect (DJSS:68-71) reads the edit value
		GMCMenuDirect.bOpen = false;
		GMCMenuDirect.Removed();                          // DJSS:78-82
		GMCDirectConnectMode = false;
		if (!bOk) { MCMenu_RebuildServerScreen(false); return; }
		FString Host;
		int32 Port = 0;
		MCMenu_ParseHostPort(Addr, Host, Port, 25565);    // ServerAddress.parseString default port (SA:72)
		if (Host.IsEmpty()) { MCMenu_RebuildServerScreen(false); return; }
		// JMS:211-224 directJoinCallback: servers.get(ip) (ServerList.java:85-99, visible then hidden); a miss adds a
		// HIDDEN entry named selectServer.defaultName (JMS:76 editingServer; ServerList.add(server, true) :120-126:
		// hidden index 0 = newest, capped at 16 dropping the oldest). Hidden entries live at the END of GMCServerList
		// so the online rows keep the GMCServerList index ("online entries keep the GMCServerList index" in MCMenu_RebuildServerScreen).
		const FMCServerEntry Entry = MCMenu_FindOrAddHidden(Host, Port);
		UE_LOG(LogMCUnreal, Log, TEXT("P6M: direct connect -> %s:%d"), *Host, Port);
		MCMenu_StartConnecting(Host, Port, Addr, Entry.Name, false);
	};
	GMCMenuDirect.Open(W, H);
	GMCDirectConnectMode = true;
	GMCChatInput.Empty();
	UE_LOG(LogMCUnreal, Log, TEXT("P6M: direct connect field open"));
}

// ConnectScreen.startConnecting (:58-93). Ip = ServerData.ip as it was typed or saved, for the report environment and the quick play log.
static void MCMenu_StartConnecting(const FString& Host, int32 Port, const FString& Ip, const FString& Name, bool bQuickPlay)
{
	GMCMenuJoinedLan = false; if (!bQuickPlay) MCQuickPlay_JoinOver();
	GMCBootStatus = FString::Printf(TEXT("Connecting to %s:%d..."), *Host, Port);
	GMCBootOwnWorld = false; // Q460: a remote join keeps the ConnectScreen, the own-world boot page belongs to MCMenu_StartSingleplayer only
	MCReport_ThirdParty(Ip); MCQuickPlayLog_SetWorldData(EMCQuickPlayType::Multiplayer, Ip, Name);
	MCMenu_RequestConnect(Host, Port);
}
static FString MCMenu_EntryIp(const FMCServerEntry& E) { return E.Port == 25565 || E.Host.Contains(TEXT(":")) ? E.Host : FString::Printf(TEXT("%s:%d"), *E.Host, E.Port); }
// servers.get(ip) (ServerList.java:85-99, visible then hidden); a miss adds a HIDDEN entry named selectServer.defaultName (servers.add(server, true) :120-126) and saves.
static FMCServerEntry MCMenu_FindOrAddHidden(const FString& Host, int32 Port)
{
	for (const FMCServerEntry& E : GMCServerList) if (E.Host == Host && E.Port == Port) return E;
	FMCServerEntry E;
	E.Name = MCLang(TEXT("selectServer.defaultName")); // JMS:76 I18n.get("selectServer.defaultName")
	E.Host = Host;
	E.Port = Port;
	E.bHidden = true;                                   // JMS:215 servers.add(this.editingServer, true)
	int32 InsAt = GMCServerList.Num();
	for (int32 i = 0; i < GMCServerList.Num(); ++i) if (GMCServerList[i].bHidden) { InsAt = i; break; } // newest first inside the hidden tail (ServerList.java:122 add(0, server))
	GMCServerList.Insert(E, InsAt);
	while (GMCServerList.Num() - InsAt > 16) GMCServerList.RemoveAt(GMCServerList.Num() - 1); // ServerList.java:124-126: cap 16, drop the oldest
	MCMenu_SaveServerList(); return E;
}
void MCMenu_JoinAddress(const FString& Address) // QuickPlay.joinMultiplayerWorld (:96-109)
{
	if (GMCServerList.Num() == 0) MCMenu_LoadServerList();
	FString Host; int32 Port = 0; MCMenu_ParseHostPort(Address, Host, Port, 25565); const FMCServerEntry E = MCMenu_FindOrAddHidden(Host, Port);
	UE_LOG(LogMCUnreal, Log, TEXT("P6M: joining address %s:%d"), *Host, Port); MCMenu_StartConnecting(Host, Port, Address, E.Name, true);
}

void MCMenu_JoinSelected()
{
	if (!GMCServerList.IsValidIndex(GMCMenuSelected)) return;
	const FMCServerEntry& E = GMCServerList[GMCMenuSelected];
	FString Host;
	int32 Port = 0;
	MCMenu_ParseHostPort(E.Host, Host, Port, E.Port);
	if (Host.IsEmpty()) return;
	UE_LOG(LogMCUnreal, Log, TEXT("P6M: joining selected server %s:%d"), *Host, Port);
	MCMenu_StartConnecting(Host, Port, MCMenu_EntryIp(E), FString(E.Name), false);
}

// Q349: NetworkServerEntry.join (ServerSelectionList.java:244-246): ServerData(motd, address, Type.LAN)
// connects to the row's address. The row keeps its LanServer by its LAN position in the list (SSL:201);
// the address is read from the detector list because hideServerAddress may have replaced it on screen.
bool GMCMenuJoinedLan = false;
static void MCMenu_JoinLanSelected()
{
	if (!GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)) return;
	if (GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind != FMCServerListScreen::EKind::Network) return;
	int32 LanIdx = 0;
	for (int32 i = 0; i < GMCMenuServerScreen.Selected; ++i)
		if (GMCMenuServerScreen.Servers[i].Kind == FMCServerListScreen::EKind::Network) ++LanIdx;
	const TArray<FMCLanServerEntry> LanAll = GCMLanFinder.GetAll();
	if (!LanAll.IsValidIndex(LanIdx)) return;
	const FString Addr = LanAll[LanIdx].Address; // "host:port" from the ping (LanServerDetection.java:85)
	FString Host;
	int32 Port = 0;
	MCMenu_ParseHostPort(Addr, Host, Port, 25565); // ServerAddress.parseString (SA:72)
	if (Host.IsEmpty()) return;
	UE_LOG(LogMCUnreal, Log, TEXT("Q349: joining LAN server %s:%d"), *Host, Port);
	MCMenu_StartConnecting(Host, Port, Addr, LanAll[LanIdx].Motd, false); GMCMenuJoinedLan = true; // ServerData(motd, address, Type.LAN)
}

void MCMenu_SubmitInput()
{
	if (GMCDirectConnectMode)
	{
		FString Host;
		int32 Port = 0;
		MCMenu_ParseHostPort(GMCChatInput, Host, Port, 25565); // ServerAddress.parseString default port (SA:72)
		GMCDirectConnectMode = false;
		GMCChatInput.Empty();
		if (!Host.IsEmpty())
		{
			UE_LOG(LogMCUnreal, Log, TEXT("P6M: direct connect -> %s:%d"), *Host, Port);
			MCMenu_StartConnecting(Host, Port, Host, MCLang(TEXT("selectServer.defaultName")), false);
		}
		return;
	}
	if (GMCChatOpen) MCMenu_ChatSubmit(GMCChatInput);
}

// ChatScreen.handleChatInput, then the screen closes. The server sends the line back, so nothing is added here.
void MCMenu_ChatSubmit(const FString& Line)
{
	const FString Msg = FMCChat::Normalize(Line); UMCConnection* Conn = GMCMenuConnection;
	GMCChatInput.Empty(); GMCHud.Chat.Close(false); GMCChatOpen = false;
	if (Msg.IsEmpty() || !Conn || !Conn->IsInPlay()) return;
	MCMCChatAddRecent(Msg); // addRecentChat (ChatComponent.java:352-363): Recent dedupe/cap-100 + command_history.txt for '/' lines
	if (Msg.StartsWith(TEXT("/"))) Conn->SendChatCommand(Msg.RightChop(1)); else Conn->SendChat(Msg); // sendCommand(msg.substring(1)) / sendChat(msg) (ChatScreen.java:323-326)
	UE_LOG(LogMCUnreal, Log, TEXT("P6M chat: sent '%s'"), *Msg);
}

void MCMenu_OpenChat(const FString& Initial)
{
	if (GMCBootState != EMCBootState::Playing || GMCChatOpen) return;
	GMCChatOpen = true; GMCHud.Chat.Open(Initial);
}
void MCMenu_CloseChat() { if (GMCChatOpen) { GMCHud.Chat.Close(false); GMCChatOpen = false; } }

// ---------------------------------------------------------------------------
// UMCMainMenuWidget
// ---------------------------------------------------------------------------
void UMCMainMenuWidget::SetConnection(UMCConnection* InConnection)
{
	Connection = InConnection;
	GMCMenuConnection = InConnection;
}

void UMCMainMenuWidget::WinToGui(float WinX, float WinY, int32& GuiX, int32& GuiY) const
{
	// Window px -> physical fb px (*DPF, DPF = fb/window) -> gui px (/S). Same math the
	// paint applies in reverse (MCHudWidget.cpp:262-264).
	const float S = LastScale > 0 ? (float)LastScale : 1.0f;
	GuiX = FMath::FloorToInt(WinX * LastDPF / S);
	GuiY = FMath::FloorToInt(WinY * LastDPF / S);
}

// Tests (mc.test.key / mc.test.type): the same leaf functions Slate calls while a menu is open; false in the world.
static TWeakPtr<FMCMenuLeaf> GMCMenuTestLeaf;
bool MCMenu_TestKey(const FKey& Key)
{
	TSharedPtr<FMCMenuLeaf> Leaf = GMCMenuTestLeaf.Pin();
	if (!Leaf || GMCBootState == EMCBootState::Playing) return false;
	Leaf->OnKeyDown(FGeometry(), FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0)); return true;
}
bool MCMenu_TestChars(const FString& Text)
{
	TSharedPtr<FMCMenuLeaf> Leaf = GMCMenuTestLeaf.Pin();
	if (!Leaf || GMCBootState == EMCBootState::Playing) return false;
	for (int32 i = 0; i < Text.Len(); ++i) Leaf->OnKeyChar(FGeometry(), FCharacterEvent(Text[i], FModifierKeysState(), 0, false));
	return true;
}

// The widget that reads the keys. UWidget::GetCachedWidget() is no use for it: for a user widget that is the engine's wrapper (SObjectWidget), which takes no focus, so the focus went to the viewport and typed letters were lost.
TSharedPtr<SWidget> MCMenu_KeyLeaf() { return GMCMenuTestLeaf.Pin(); }

TSharedRef<SWidget> UMCMainMenuWidget::RebuildWidget()
{
	TSharedRef<FMCMenuLeaf> Leaf = MakeShared<FMCMenuLeaf>(); GMCMenuTestLeaf = Leaf; return Leaf; // plain leaf, no SNew FArguments machinery needed
}

void UMCMainMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!MenuAtlasTexture)
		MenuAtlasTexture = MCLoadMenuAtlasPNG(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcmenu.png"), TEXT("mcmenu"));
	if (!FontAtlasTexture)
		FontAtlasTexture = MCLoadMenuAtlasPNG(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcfont.png"), TEXT("mcmenufont"));

	// Q168: ONE FMCTitleScreen, opened once after the start; a page close never re-opens it
	// (TitleScreen.java:63-65). bFade only for this first screen (:337-352). The user name is the
	// offline-profile name the bundled boot writes to ops.json ("Player", MCMenu_StartSingleplayer).
	static bool bTitleOpened = false;
	if (!bTitleOpened)
	{
		bTitleOpened = true;
		const FDateTime Now = FDateTime::Now();
		GMCMenuTitle.Open(MCMenu_Splashes(), TEXT("Player"), Now.GetMonth(), Now.GetDay(), /*bFade=*/true);
		MCMenu_ShowLoadingOverlay(); // Q234: the Mojang Studios overlay over this first title page (LoadingOverlay.java)
		GMCSocial.Start(); // Minecraft.<init> (:433, :619-624): the account's properties and the friends list; nothing is sent without an account
		MCStartNotices_Begin(); GMCMenuQuickPlayWaits = MCQuickPlay_IsEnabled(); FCoreDelegates::OnExit.AddStatic(&MCWorldRepair_Shutdown);
		// Q276: onboarding is the first initial screen (Gui.java:424-448 buildInitialScreens/addInitialScreens); the
		// card gates it on the onboardAccessibility option AND the -mconboarding start parameter. Its onClose runnable
		// is the default next step: the title screen (Gui.java:427-433).
		if (GMCOptions.Get(TEXT("onboardAccessibility")) != 0.0 && FParse::Param(FCommandLine::Get(), TEXT("mconboarding")))
		{
			GMCMenuOnboarding.Open(LastGuiW, LastGuiH); // size is re-applied in NativePaint when the window resizes
			GMCMenuOnboarding.OnFinished = []() // close(true, ...): options.onboardingAccessibilityFinished() = onboardAccessibility false + save (AOS:121-124; Options.java:1498-1501)
			{
				GMCOptions.Set(TEXT("onboardAccessibility"), 0.0);
				GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
			};
			GMCMenuOnboarding.OnClose = []() { GMCMenuOnboardingOpen = false; }; // the ctor runnable Gui.java:431,435-438
			GMCMenuOnboarding.OnNarrator = []() // CycleButton onPress: instance.set(value) + options.save() (OptionInstance.java:213-222; MCOptionsScreens.cpp:563-566 pattern)
			{
				const FMCOption* Narr = GMCOptions.Find(TEXT("narrator"));
				if (MCOptionCycle(TEXT("narrator"), FMCBoxInput::Shift() ? -1 : 1)) GMCNarrator.UpdateNarratorStatus((int32)GMCOptions.Get(TEXT("narrator")));
				GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
				if (Narr) GMCMenuOnboarding.NarratorText = MCPlainText(MCGenericLabel(MCLang(*Narr->Caption), MCOptionValueText(*Narr))); // the cycle label shows the new value (AbstractCycleButton.java:122-124)
			};
			// closeAndSetScreen(screen): close(false, () -> setScreen(screen)) (AOS:117-119) — no option change, the
			// options page replaces the onboarding screen with lastScreen = it (Gui.java:435-438 chain).
			GMCMenuOnboarding.OnSound = []() { GMCMenuOnboardingOpen = false; GMCMenuOptionsFromTitle = true; GMCMenuOptionsOpen = true; GMCMenuOptions.Open(FMCOptionsScreens::EPage::Sound); }; // AOS:71-76
			GMCMenuOnboarding.OnAccessibility = []() { GMCMenuOnboardingOpen = false; GMCMenuOptionsFromTitle = true; GMCMenuOptionsOpen = true; GMCMenuOptions.Open(FMCOptionsScreens::EPage::Accessibility); }; // AOS:77
			GMCMenuOnboarding.OnLanguage = []() { GMCMenuOnboardingOpen = false; GMCMenuOptionsFromTitle = true; GMCMenuOptionsOpen = true; GMCMenuOptions.Open(FMCOptionsScreens::EPage::Language); }; // AOS:78-82
			GMCMenuOnboardingOpen = true;
		}
	}
	// Gui.buildInitialScreens / addInitialScreens (Gui.java:424-470): onboarding, the notices about a banned account, name or skin, then quick play or the title page.
	if (!GMCMenuOnboardingOpen && GMCBootState == EMCBootState::Menu)
	{
		MCStartNotices_Tick();
		if (GMCMenuQuickPlayWaits && !MCStartNotices_Pending() && MCMenu_Cover() == EMCMenuCover::Starting) { GMCMenuQuickPlayWaits = false; MCQuickPlay_Connect(); }
	}
	else if (GMCBootState == EMCBootState::Playing) { GMCMenuQuickPlayWaits = false; MCQuickPlay_JoinOver(); }
	MCWorldRepair_Tick(); MCRealms_Tick(); MCMenu_TickMessageStep();
	// Q276: the onboarding fade + narration delay tick while the screen is open (AccessibilityOnboardingScreen.java:131-134 tick, :137-170 update).
	if (GMCMenuOnboardingOpen) GMCMenuOnboarding.Tick(FPlatformTime::Seconds() * 1000.0);

	// Q350: PackSelectionScreen.tick (:177-192): the folder Watcher reloads the repository once a second (RELOAD_COOLDOWN
	// 20 ticks, :69) while the data pack screen is open. findNewPacks (PackSelectionModel.java:61-67): reload, then keep
	// the selected packs that are still available and move the rest of the repository to the available list.
	if (GMCMenuDataPacksOpen && FPlatformTime::Seconds() >= GMCMenuDataPackReloadAt)
	{
		GMCMenuDataPackReloadAt = FPlatformTime::Seconds() + 1.0; // the next reload is a second away (:181-186 ticksToReload countdown)
		const TArray<FMCPackScreen::FPack> Repo = MCMenu_DataRepoPacks();
		TArray<FMCPackScreen::FPack> Sel;
		for (const FMCPackScreen::FPack& S : GMCMenuDataPackScreen.Selected) // selected.retainAll(available) (PackSelectionModel.java:64)
			for (const FMCPackScreen::FPack& R : Repo)
				if (R.Id == S.Id) { Sel.Add(S); break; }
		TArray<FMCPackScreen::FPack> Avail;
		for (const FMCPackScreen::FPack& R : Repo) // unselected = available minus selected (:65-66)
			if (!Sel.ContainsByPredicate([&R](const FMCPackScreen::FPack& S) { return S.Id == R.Id; })) Avail.Add(R);
		GMCMenuDataPackScreen.Available = Avail;
		GMCMenuDataPackScreen.Selected = Sel;
	}

	// Hover tracking (UGameViewportClient::GetMousePosition, GameViewportClient.cpp:1096-1104 —
	// window-relative px, the space WinToGui converts from).
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D M;
		if (MCGui_MousePx(M)) { MouseWinX = M.X; MouseWinY = M.Y; }
	}

	// The loading page stays until the server is up, has stopped or was cancelled (Java waits forever as well, LevelLoadTracker.java:46-50):
	// generating a new world can take minutes. MCMenu_TickBundledServer reports a server that died.
	MCMenu_TickBundledServer();
	// Q460: LevelLoadingScreen.tick (LLS:80-86) while the boot page is the open screen: smoothedProgress eases toward
	// serverProgress by 0.2 per frame. During Joining the boot page holds the Connect slot (Kind Connect set at MCConnection.cpp:586)
	// until login hands the page over to the game-side LevelLoading (MCConnection.cpp:2908).
	if (GMCBootOwnWorld && (GMCBootState == EMCBootState::ServerStarting
		|| (GMCBootState == EMCBootState::Joining && (GMCGameScreens.Kind == FMCGameScreens::EKind::None || GMCGameScreens.Kind == FMCGameScreens::EKind::Connect))))
		GMCBootLoadingScreen.Tick(GMCBootProgressTarget);
	// Q199: the PC's Joining timeout (MCUnrealPlayerController.cpp:1003-1016) returns to Menu without closing the
	// Connect carrier; the screen must never stay (card).
	if (GMCBootState != EMCBootState::Joining && GMCGameScreens.Kind == FMCGameScreens::EKind::Connect)
		GMCGameScreens.Kind = FMCGameScreens::EKind::None;

	// Q214: every failed join ends on the DisconnectedScreen (CS:108-114 unknown host, :174-181 socket failure ->
	//
	// 20s Joining timeout (MCUnrealPlayerController.cpp:1004-1016) drops to Menu the same way.
	if (GMCGameScreens.bJoinFailed && GMCBootState == EMCBootState::Menu && !GMCMenuDisconnectOpen && !(Connection.IsValid() && Connection->IsInPlay()))
	{
		// CHPLI:221-228 onDisconnect / CS:68-75 startConnecting: a failed transfer titles connect.failed.transfer,
		// a plain join connect.failed (CommonComponents.java:26-27 TRANSFER_CONNECT_FAILED / CONNECT_FAILED).
		GMCMenuDisconnect.Title = MCPlainText(MCLang(GMCMenuJoinWasTransfer ? TEXT("connect.failed.transfer") : MCQuickPlay_IsJoining() ? TEXT("quickplay.error.title") : TEXT("connect.failed"))); MCQuickPlay_JoinOver();
		// Reason = the failure message wrapped in disconnect.genericReason ("%s" passthrough, MCLang.generated.h:3545):
		// OnConnectFailed stores the translated message in GMCBootStatus (MCConnection.cpp:538,556), as does the Joining
		// timeout (:1012); a kick during login/configuration leaves the reason component Disconnect() set (MCConnection.cpp:569,592).
		GMCMenuDisconnect.ReportDir = GMCGameScreens.Disconnect.ReportDir; GMCMenuDisconnect.BugReportLink = GMCGameScreens.Disconnect.BugReportLink; GMCGameScreens.Disconnect.ReportDir.Empty(); GMCGameScreens.Disconnect.BugReportLink.Empty();
		if (!GMCBootStatus.IsEmpty() && !GMCBootStatus.StartsWith(TEXT("Connecting to"))) GMCMenuDisconnect.Reason = MCPlainText(GMCBootStatus);
		else GMCMenuDisconnect.Reason = GMCGameScreens.Disconnect.Reason.Num() > 0 ? GMCGameScreens.Disconnect.Reason : MCPlainText(MCLang(TEXT("disconnect.endOfStream")));
		GMCBootStatus.Empty();                                                                   // the page replaces the title status line (MCMainMenu.cpp:2235-2238)
		GMCMenuDisconnect.BackKey = GMCMenuScreen == EMCMenuScreen::Title ? TEXT("gui.toTitle") : TEXT("gui.toMenu"); // TO_TITLE (DS:15,60) / TO_SERVER_LIST (DS:14,32)
		GMCMenuDisconnectOpen = true;
	}
	if (GMCBootState != EMCBootState::ServerStarting) GMCGameScreens.bJoinFailed = false;

	// Q168: the non-blocking list ping ticks every frame while the server list page is open
	// (ServerStatusPinger.java:52,63-64 — several pings at once, never blocks). The forms opened
	// from the list Cancel() the pinger when they open and MCMenu_RebuildServerScreen restarts it.
	if (GMCBootState == EMCBootState::Menu && GMCMenuScreen == EMCMenuScreen::ServerList && !GMCMenuDisconnectOpen) // the DisconnectedScreen replaces the list page, whose tick stops with it (Screen.java screen stack)
	{
		GMCMenuPinger.Tick();
		GMCMenuLegacyPinger.Tick(); // Q204: the pre-1.7 fallback pings tick too (SSP:168-188 own bootstrap; legacy pings survive GMCMenuPinger.Cancel like Java's separate channel)
		MCMenu_ApplyLanTick(); // Q349: JoinMultiplayerScreen.tick:130-134 takeDirtyServers -> updateNetworkServers
	}
	else GCMLanFinder.Stop(); // Q349: the detector thread dies with the screen, also when a join leaves the menu (JoinMultiplayerScreen.init:53-60)

	// Q227: Escape on the friends page — the PC's Escape binding is consumed before Slate (MCUnrealPlayerController.cpp:1098,
	// MCInvCloseKey has no friends branch), so the press edge is polled here: onClose -> setScreen(backgroundScreen) = the title (FOS:212-214).
	static bool bFriendsEscWasDown = false;
	const APlayerController* MCPC = GetOwningPlayer();
	const bool bFriendsEscDown = MCPC && MCPC->IsInputKeyDown(EKeys::Escape);
	// One press closes one page: when the leaf got the same press, it has done it already.
	if (GMCMenuFriends.bOpen && bFriendsEscDown && !bFriendsEscWasDown && !bGMenLeafTookEsc) { if (MCMenu_Cover() == EMCMenuCover::Report) GMCReportUi.Key(41, false, false); else GMCMenuFriends.Key(41, false, false); } // the open page over the list closes first
	if (!bFriendsEscDown) bGMenLeafTookEsc = false;
	bFriendsEscWasDown = bFriendsEscDown;
	// Q227: a Language/Accessibility page opened straight from the title icon has lastScreen = the title (TitleScreen.java:140,145).
	// Done or Escape on it lands back on the options main grid (Done MCOptionsExtra.cpp:193-206 / MCOptionsScreens.cpp:585-590,
	// Back MCOptionsScreens.cpp:62), which here closes the options screen back to the title like OptionsScreen.onClose (OptionsScreen.java:90-92).
	if (GMCMenuOptionsOpen && GMCMenuOptionsFromTitle && GMCMenuOptions.Page == FMCOptionsScreens::EPage::Main)
	{
		GMCMenuOptionsOpen = false;
		GMCMenuOptionsFromTitle = false;
		GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
		MCApplyMcOptions();
	}
}

bool UMCMainMenuWidget::HandleMenuClick(int32 GuiX, int32 GuiY, int32 Button)
{
	FMCPressSound PressSound(Button == 0);
	UE_LOG(LogMCUnreal, Verbose, TEXT("MENUCLICK %d,%d button %d state %d screen %d cover %d warning %d friends %d options %d disconnect %d"), GuiX, GuiY, Button, (int32)GMCBootState, (int32)GMCMenuScreen, (int32)MCMenu_Cover(), GMCMenuWarningOpen ? 1 : 0, GMCMenuFriends.bOpen ? 1 : 0, GMCMenuOptionsOpen ? 1 : 0, GMCMenuDisconnectOpen ? 1 : 0);
	if (GMCBootState != EMCBootState::Menu && GMCBootState != EMCBootState::ServerStarting)
	{
		// Q189: the code of conduct screen is the only menu surface during Joining (ClientConfigurationPacketListenerImpl.java:147-155).
		if (GMCMenuCodeOfConductOpen && GMCBootState == EMCBootState::Joining)
		{
			if (Button == 0) GMCMenuCodeOfConduct.Click(GuiX, GuiY); // acknowledge sends the packet, disconnect drops with the Java text (CCS:41-42, :46-57)
			return true;
		}
		if (MCMenu_Cover() == EMCMenuCover::Realms) { MCRealms_Click(GuiX, GuiY, Button); return true; }
		if (GMCBootState == EMCBootState::Joining && GMCGameScreens.Kind != FMCGameScreens::EKind::None) { GMCGameScreens.Click(GuiX, GuiY, Button, false); return true; } // the resource pack question or a dialog of the configuration phase
		return false;
	}
	if (GMCBootState == EMCBootState::ServerStarting) return true; // swallow clicks while booting

	// MouseHandler.java:98-105: a click within 250 ms of the previous one, on the same screen and with the same button, is a double click.
	static double McMenuLastClickMs = 0.0;
	static int32 McMenuLastClickButton = -1;
	static EMCMenuScreen McMenuLastClickScreen = EMCMenuScreen::Title;
	const double McMenuNowMs = FPlatformTime::Seconds() * 1000.0; // Util.getMillis() base, as MCUnrealPlayerController.cpp:1577
	const bool bMenuDouble = McMenuLastClickButton == Button && McMenuLastClickScreen == GMCMenuScreen && McMenuNowMs - McMenuLastClickMs < 250.0;
	McMenuLastClickMs = McMenuNowMs;
	McMenuLastClickButton = Button;
	McMenuLastClickScreen = GMCMenuScreen;

	// AbstractWidget.isValidClickButton (:149-151) and the list entries take the left button alone; the key binds page binds any (KeyBindsScreen.java:76-85), the Realms and report screens decide themselves.
	if (Button != 0 && !(GMCMenuOptionsOpen && GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds) && MCMenu_Cover() != EMCMenuCover::Realms && MCMenu_Cover() != EMCMenuCover::Report) return true;

	// Q276: the error/onboarding screens replace the screen behind them (Screen.setScreen) and consume every click.
	if (GMCMenuOnboardingOpen) { GMCMenuOnboarding.Click(GuiX, GuiY); return true; }
	if (GMCMenuSafeModeFailedOpen) { GMCMenuSafeModeFailed.Click(GuiX, GuiY); return true; }
	if (GMCMenuErrorOpen) { GMCMenuError.Click(GuiX, GuiY); return true; } // the cancel button runs OnCancel (ErrorScreen.java:28-30)
	if (GMCMenuDatapackFailureOpen) { GMCMenuDatapackFailure.Click(GuiX, GuiY); return true; } // safeMode / back run the callbacks (DatapackLoadFailureScreen.java:26-33)
	if (GMCMenuOutOfMemoryOpen) { GMCMenuOutOfMemory.Click(GuiX, GuiY); return true; }

	if (GMCMenuDisconnectOpen && GMCBootState == EMCBootState::Menu)
	{
		// The page replaces the menu screen and consumes every click (DS:63-66); back restores the parent screen (DS:58).
		const int32 DisId = GMCMenuDisconnect.ClickId((double)GuiX, (double)GuiY);
		if (DisId == 0) { GMCMenuDisconnectOpen = false; MCUi_Click(); } // backButton -> DS:58
		else if (DisId == 1 && !GMCMenuDisconnect.BugReportLink.IsEmpty() && GMCOptions.Get(TEXT("chatLinks")) > 0.5)
		{
			// ConfirmLinkScreen.confirmLink(this, bugReportLink, false) (DS:51): the menu opens http(s) links straight away (Q196 pattern, :1723).
			const FString Link = GMCMenuDisconnect.BugReportLink;
			if (Link.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) || Link.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)) FPlatformProcess::LaunchURL(*Link, nullptr, nullptr);
		}
		else if (DisId == 2 && !GMCMenuDisconnect.ReportDir.IsEmpty()) FPlatformProcess::ExploreFolder(*GMCMenuDisconnect.ReportDir); // Blaze3D.openPath(report.getParent()) (DS:55)
		return true;
	}

	if (const EMCMenuCover Cover = MCMenu_Cover(); Cover != EMCMenuCover::None)
	{
		if (Cover == EMCMenuCover::Realms) MCRealms_Click(GuiX, GuiY, Button); else if (Cover == EMCMenuCover::Report) GMCReportUi.Click(GuiX, GuiY, Button);
		else if (Button != 0) return true; else if (Cover == EMCMenuCover::Notice) MCStartNotices_Click(GuiX, GuiY); else if (Cover == EMCMenuCover::World) MCWorldRepair_Click(GuiX, GuiY);
		else if (Cover == EMCMenuCover::Experiments) { if (GMCMenuAskExpPage == 2) GMCMenuAskExpDetails.Click(GuiX, GuiY); else GMCMenuAskExp.Click(GuiX, GuiY); }
		return true;
	}

	if (GMCMenuScreen == EMCMenuScreen::Title)
	{
		if (GMCMenuWarningOpen)
		{
			// Q189: the SafetyScreen replaces the title screen and consumes every click (SafetyScreen.java:26-41).
			GMCMenuWarning.Click(GuiX, GuiY);
			return true;
		}
		if (GMCMenuFriends.bOpen)
		{
			// Q227: FriendsOverlayScreen replaces the title screen (TitleScreen.java:132) and consumes every click
			// (FOS:193-204 mouseClicked); a left click outside the content rect closes back to the title (FOS:196-201).
			GMCMenuFriends.Click((double)GuiX, (double)GuiY, Button);
			return true;
		}
		if (GMCMenuOptionsOpen)
		{
			// The options screen replaces the title screen and consumes every click (Gui.java screen stack).
			if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds)
			{
				const int32 RowX = LastGuiW / 2 - (150 + 8 + 150) / 2, FooterY = LastGuiH - 33 + (33 - 20) / 2; // footer layout (KeyBindsScreen.java:39-49)
				const bool bDone = GuiX >= RowX + 158 && GuiX < RowX + 308 && GuiY >= FooterY && GuiY < FooterY + 20; // Done (KeyBindsScreen.java:44-48)
				const bool bHit = GMCMenuKeyBinds.Click(GuiX, GuiY, Button); // mouseClicked binds the pressed mouse button (KeyBindsScreen.java:76-85)
				if (bHit && bDone) GMCMenuOptions.Open(FMCOptionsScreens::EPage::Controls); // onClose -> setScreen(lastScreen) = the Controls screen (KeyBindsScreen.java:44-48)
				return true;
			}
			const FMCOptionsScreens::EPage PrevPage = GMCMenuOptions.Page;
			const int32 Dx = (LastGuiW - 200) / 2, Dy = LastGuiH - 26; // Done: x = (int)(0.5 * (GuiW - 200)), y = GuiH - 26 (OptionsScreen.java:79; OptionsSubScreen.java:51-53)
			const bool bDone = GuiX >= Dx && GuiX < Dx + 200 && GuiY >= Dy && GuiY < Dy + 20;
			const bool bHit = GMCMenuOptions.Click(GuiX, GuiY);
			// Q196: the credits/telemetry link buttons run clickUrlAction (Screen.java:360-378). chatLinks off -> nothing (:361-363);
			// the menu side has no ConfirmLinkScreen copy, so prompt on launches straight away too (:365-375).
			if (GMCOptions.Get(TEXT("chatLinks")) > 0.5)
			{
				const FString LinkUrl = GMCMenuOptions.CreditsScreen.PendingLink.IsEmpty() ? GMCMenuOptions.TelemetryScreen.PendingLink : GMCMenuOptions.CreditsScreen.PendingLink;
				if (!LinkUrl.IsEmpty())
				{
					GMCMenuOptions.CreditsScreen.PendingLink.Empty();
					GMCMenuOptions.TelemetryScreen.PendingLink.Empty();
					if (LinkUrl.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) || LinkUrl.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)) FPlatformProcess::LaunchURL(*LinkUrl, nullptr, nullptr);
				}
			}
			if (bHit && bDone && PrevPage == FMCOptionsScreens::EPage::Main)
			{
				GMCMenuOptionsOpen = false; // OptionsScreen.onClose -> setScreen(lastScreen) = the title screen (OptionsScreen.java:90-92)
				GMCMenuOptionsFromTitle = false; // Q227: the options screen is no longer the title-icon page
				GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
				MCApplyMcOptions();
			}
			return true;
		}
		// Q168: FMCTitleScreen does the hit-testing itself (TitleScreen mouseClicked, TitleScreen.java:172-236).
		const EMCTitleAction A = (EMCTitleAction)GMCMenuTitle.Click(GuiX, GuiY);
		if (A == EMCTitleAction::None || ((A == EMCTitleAction::Multiplayer || A == EMCTitleAction::Realms) && !MCStartNotices_MultiplayerDisabledKey().IsEmpty())) return true; // an inactive button makes no sound
		MCUi_Click();
		MCMenu_RunTitleAction(A, GetOwningPlayer(), LastGuiW, LastGuiH); // Q384: the switch moved to a shared static (also the keyboard path)
		return true;
	}

	// --- World list page (Q177): SelectWorldScreen consumes every click while open. ---
	if (GMCMenuScreen == EMCMenuScreen::WorldList)
	{
		GMCMenuBundledRunning = MCMenu_BundledRunning(); // Q198: the footer buttons are inactive while the bundled server runs (card)
		if (GMCMenuWorldDeleteOpen) // Q198: the delete question replaces the list (WorldSelectionList.java:637)
		{
			GMCMenuWorldDelete.Click(GuiX, GuiY); // yes/no route Callback(true/false); any other click misses both buttons (:84-95)
			return true;
		}
		const FMCWorldListScreen::EAction A = GMCMenuWorldScreen.Click(GuiX, GuiY, bMenuDouble); // Q338: double click joins (WorldSelectionList.java:579, SelectWorldScreen.java:62,71)
		switch (A)
		{
		case FMCWorldListScreen::EAction::Join:
			MCMenu_JoinWorld(); // playWorldButton / joinWorld (SelectWorldScreen.java:84,175-186)
			return true;
		case FMCWorldListScreen::EAction::Back:
		case FMCWorldListScreen::EAction::Close:
			GMCMenuScreen = EMCMenuScreen::Title; // gui.back / escape -> setScreen(lastScreen) (SelectWorldScreen.java:103,142-145)
			return true;
		case FMCWorldListScreen::EAction::Create:
			MCMenu_MessageStep(TEXT("createWorld.preparing"), [] { MCMenu_OpenCreateWorld(); }); // createWorld (SelectWorldScreen.java:85-87): CreateWorldScreen.openFresh(minecraft, list::returnToScreen)
			return true;
		case FMCWorldListScreen::EAction::Edit:
			MCMenu_OpenEditWorld(); // editWorld (SelectWorldScreen.java:88-92; WorldSelectionList.java:670-703)
			return true;
		case FMCWorldListScreen::EAction::Delete:
			MCMenu_OpenWorldDeleteConfirm(); // deleteWorld (SelectWorldScreen.java:93-97; WorldSelectionList.java:619-638)
			return true;
		case FMCWorldListScreen::EAction::Recreate:
			MCMenu_OpenRecreateWorld(); // recreateWorld (SelectWorldScreen.java:98-102; WorldSelectionList.java:705-737)
			return true;
		default:
			return true; // None / SelectUp / SelectDown: the screen already moved its selection
		}
	}

	// --- Q198 edit world page: the backup question overlay takes the click first, then the screen itself. ---
	if (GMCMenuScreen == EMCMenuScreen::EditWorld)
	{
		GMCMenuEditScreen.GuiW = LastGuiW; // the layout centres in the screen rectangle (EWS:140-143)
		GMCMenuEditScreen.GuiH = LastGuiH;
		if (GMCMenuBackupConfirmOpen) GMCMenuBackupConfirm.Click(GuiX, GuiY); // EWS:105-119
		else GMCMenuEditScreen.Click(GuiX, GuiY);
		return true;
	}

	// --- Q197 create world page: the open overlay takes the click first (Q218 adds the flat/buffet/experiments
	// overlays), then the game rules overlay, then the screen itself. ---
	if (GMCMenuScreen == EMCMenuScreen::CreateWorld)
	{
		if (GMCMenuFlatPresetOpen) // Q218: PresetFlatWorldScreen replaces the flat screen (PFWS :194-203, :299-306)
		{
			const FMCFlatPresetScreen::EAction PA = GMCMenuFlatPresetScreen.Click(GuiX, GuiY);
			if (PA == FMCFlatPresetScreen::EAction::Select) // select (:194-198): fromString(export), parent.setConfig, setScreen(parent)
			{
				const FMCFlatWorldResult R = GMCMenuFlatPresetScreen.MakeResult();
				GMCMenuFlatScreen.SetConfig(R.Layers, R.Biome); static_cast<FMCFlatExtras&>(GMCMenuFlatScreen) = R;
				GMCMenuFlatPresetOpen = false;
			}
			else if (PA == FMCFlatPresetScreen::EAction::Cancel || PA == FMCFlatPresetScreen::EAction::Close)
				GMCMenuFlatPresetOpen = false; // :200, :221
			return true;
		}
		if (GMCMenuFlatOpen) // Q218: CreateFlatWorldScreen (CFWS footer buttons :72-90, list selection :250-258)
		{
			GMCMenuFlatScreen.GuiW = LastGuiW;
			GMCMenuFlatScreen.GuiH = LastGuiH;
			const FMCFlatWorldScreen::EAction FA = GMCMenuFlatScreen.Click(GuiX, GuiY);
			if (FA == FMCFlatWorldScreen::EAction::OpenPresets) // :77-81: PresetFlatWorldScreen(this), export seeded with the live settings
			{
				FMCFlatWorldResult R;
				R.Layers = GMCMenuFlatScreen.Layers;
				R.Biome = GMCMenuFlatScreen.Biome; static_cast<FMCFlatExtras&>(R) = GMCMenuFlatScreen;
				GMCMenuFlatPresetScreen.GuiW = LastGuiW;
				GMCMenuFlatPresetScreen.GuiH = LastGuiH;
				GMCMenuFlatPresetScreen.Open(R); // init (PFWS :178-205)
				GMCMenuFlatPresetOpen = true;
			}
			else if (FA == FMCFlatWorldScreen::EAction::Done) // :82-86 applySettings(generator) + onClose
			{
				GMCMenuFlatSettings.Layers = GMCMenuFlatScreen.Layers;
				GMCMenuFlatSettings.Biome = GMCMenuFlatScreen.Biome; static_cast<FMCFlatExtras&>(GMCMenuFlatSettings) = GMCMenuFlatScreen;
				GMCMenuFlatOpen = false;
			}
			else if (FA == FMCFlatWorldScreen::EAction::Cancel || FA == FMCFlatWorldScreen::EAction::Close)
				GMCMenuFlatOpen = false; // onClose (:88, :116-119)
			return true;
		}
		if (GMCMenuBuffetOpen) { GMCMenuBuffetScreen.Click((double)GuiX, (double)GuiY); return true; } // Q218: CBWS mouseClicked (search, rows, footer :68-73)
		if (GMCMenuExperimentsOpen) { GMCMenuExperiments.Click((double)GuiX, (double)GuiY); return true; } // Q218: ES mouseClicked (ES:68-70)
		if (GMCMenuDataPacksOpen) // Q344: PackSelectionScreen mouseClicked (search box, rows, footer PackSelectionScreen.java:115,121-122)
		{
			GMCMenuDataPackScreen.GuiW = LastGuiW;
			GMCMenuDataPackScreen.GuiH = LastGuiH;
			GMCMenuDataPackScreen.Click(GuiX, GuiY); // Done ran OnDone -> MCMenu_ApplyDataPacks, which closes the screen (PackSelectionScreen.java:92-96)
			return true;
		}
		if (GMCMenuGameRulesOpen) { GMCMenuGameRules.Click(GuiX, GuiY); return true; }
		GMCMenuCreateScreen.Click(GuiX, GuiY, FSlateApplication::Get().GetModifierKeys().IsShiftDown());
		return true;
	}

	// --- Server list screen (Q168): overlays take the click first, then the list screen itself. ---
	if (GMCMenuDirect.bOpen) { GMCMenuDirect.Click(GuiX, GuiY, FMCBoxInput::Shift()); return true; }
	if (GMCMenuAddScreen.bOpen) { GMCMenuAddScreen.Click(GuiX, GuiY, FMCBoxInput::Shift()); return true; }
	if (GMCMenuDeleteConfirmOpen)
	{
		// ConfirmScreen overlay; the Yes button is the 150x20 rect FMCWarningScreen::Draw paints (MCDialogWait.cpp:142-153).
		const FMCDeleteConfirm C = MCDeleteConfirmTexts(GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
			? GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Name : FString()); // JoinMultiplayerScreen.java:97-100
		const FMCMenuConfirmPos P = MCMenu_ConfirmPos(LastGuiW, LastGuiH, C);
		if (GuiX >= P.YesX && GuiX < P.YesX + 150 && GuiY >= P.YesY && GuiY < P.YesY + 20)
		{
			if (GMCServerList.IsValidIndex(GMCMenuSelected))
			{
				GMCServerList.RemoveAt(GMCMenuSelected); // :93-95
				GMCMenuSelected = GMCServerList.Num() > 0 ? FMath::Min(GMCMenuSelected, GMCServerList.Num() - 1) : -1;
				MCMenu_SaveServerList();
			}
			GMCMenuDeleteConfirmOpen = false;
			MCMenu_RebuildServerScreen(false);
		}
		else if (GuiX >= P.NoX && GuiX < P.NoX + 150 && GuiY >= P.NoY && GuiY < P.NoY + 20) GMCMenuDeleteConfirmOpen = false; // the No button; a click beside the two does nothing
		return true;
	}

	const FMCServerListScreen::EAction A = GMCMenuServerScreen.Click(GuiX, GuiY, bMenuDouble); // Q338: double click joins (ServerSelectionList.java:545-547, :220-231)
	MCMenu_SyncSelection(); // Click may have moved Selected (arrows / swap)
	switch (A)
	{
	case FMCServerListScreen::EAction::Join:
		// The LAN header row is not joinable (ServerSelectionList entry clicks only act on real servers).
		if (GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
			&& GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind == FMCServerListScreen::EKind::Online)
			MCMenu_JoinSelected();
		else if (GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
			&& GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind == FMCServerListScreen::EKind::Network)
			MCMenu_JoinLanSelected(); // Q349: NetworkServerEntry.join (SSL:220-231, :244-246)
		return true;
	case FMCServerListScreen::EAction::DirectConnect:
		MCMenu_OpenDirectConnect(); // JoinMultiplayerScreen.java:75
		return true;
	case FMCServerListScreen::EAction::Add:
	{
		GMCMenuPinger.Cancel(); // the form covers the list while it is open (:79-82)
		GMCMenuAddScreen.Open(TEXT("manageServer.add.title"), TEXT(""), TEXT(""), /*PackStatus=*/2,
			GMCMenuServerScreen.GuiW, GMCMenuServerScreen.GuiH); // MSS:20-28 add defaults
		GMCMenuAddScreen.OnCallback = [](bool bOk)
		{
			GMCMenuAddScreen.bOpen = false;
			if (bOk) // onAdd wrote Name/Ip; the done button saves the list (MSS:106-111, :129-137)
			{
				FMCServerEntry E;
				E.Name = GMCMenuAddScreen.Name.IsEmpty() ? MCLang(TEXT("selectServer.defaultName")) : GMCMenuAddScreen.Name; // MSS:78-80 onAdd default name
				E.PackStatus = (uint8)FMath::Clamp(GMCMenuAddScreen.PackIndex, 0, 2); // the CycleButton's choice (MSS:43-54 setResourcePackStatus)
				FString Host;
				int32 Port = 0;
				MCMenu_ParseHostPort(GMCMenuAddScreen.Ip, Host, Port, 25565); // ServerAddress.parseString default port (SA:72)
				E.Host = Host;
				E.Port = Port;
				if (!Host.IsEmpty())
				{
					// JMS:193-209 addServerCallback: unhide(ip) (ServerList.java:101-112) finds a HIDDEN entry with the
					// address and copyNameIconFrom's the form data (ServerData.java:104-108 ip/name/icon) into it; a miss
					// adds a new visible entry (JMS:200 servers.add(editingServer, false)).
					bool bUnhidden = false;
					for (int32 h = 0; h < GMCServerList.Num(); ++h)
						if (GMCServerList[h].bHidden && GMCServerList[h].Host == Host && GMCServerList[h].Port == Port)
						{
							FMCServerEntry Moved = GMCServerList[h]; GMCServerList.RemoveAt(h); int32 To = 0;
							while (To < GMCServerList.Num() && !GMCServerList[To].bHidden) ++To; // visible entries stay in front of the hidden ones
							GMCServerList.Insert(MoveTemp(Moved), To); FMCServerEntry& SE = GMCServerList[To];
							SE.bHidden = false; // ServerList.unhide :105-106: out of the hidden list, into the visible one
							SE.Name = E.Name;   // copyNameIconFrom (ServerData.java:104-108); the ip already matches
							bUnhidden = true;
							break;
						}
					if (!bUnhidden)
					{
						int32 InsAt = GMCServerList.Num();
						for (int32 i = 0; i < GMCServerList.Num(); ++i) if (GMCServerList[i].bHidden) { InsAt = i; break; } // visible entries stay ahead of the hidden tail (ServerList.java:23-24 two lists; add(server, false) :128 appends to the visible one)
						GMCServerList.Insert(MoveTemp(E), InsAt);
					}
					MCMenu_SaveServerList();
				}
			}
			MCMenu_RebuildServerScreen(false);
		};
		GMCMenuAddScreen.OnClose = []()
		{
			GMCMenuAddScreen.bOpen = false;
			MCMenu_RebuildServerScreen(false);
		};
		return true;
	}
	case FMCServerListScreen::EAction::Edit:
	{
		if (!GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
			|| GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind != FMCServerListScreen::EKind::Online) return true; // header not editable
		const int32 Idx = GMCMenuSelected; // the saved-list index SyncSelection kept
		const FMCServerListScreen::FEntry& E = GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected];
		GMCMenuPinger.Cancel();
		GMCMenuAddScreen.Open(TEXT("manageServer.edit.title"), E.Name, E.Address,
			GMCServerList.IsValidIndex(Idx) ? GMCServerList[Idx].PackStatus : 2,
			GMCMenuServerScreen.GuiW, GMCMenuServerScreen.GuiH); // :83-89 edit prefills name + address; copyFrom carries the pack status (ServerData.java:110-114, MSS:44 initial CycleButton value)
		GMCMenuAddScreen.OnCallback = [Idx](bool bOk)
		{
			GMCMenuAddScreen.bOpen = false;
			if (bOk && GMCServerList.IsValidIndex(Idx))
			{
				FMCServerEntry& Saved = GMCServerList[Idx];
				Saved.Name = GMCMenuAddScreen.Name;
				FString Host;
				int32 Port = 0;
				MCMenu_ParseHostPort(GMCMenuAddScreen.Ip, Host, Port, 25565); // SA:72
				Saved.Host = Host;
				Saved.Port = Port;
				Saved.bPinged = false; // a changed address must be pinged again
				Saved.PackStatus = (uint8)FMath::Clamp(GMCMenuAddScreen.PackIndex, 0, 2); // JMS:185 JMS:185
				MCMenu_SaveServerList();
			}
			MCMenu_RebuildServerScreen(false);
		};
		GMCMenuAddScreen.OnClose = []()
		{
			GMCMenuAddScreen.bOpen = false;
			MCMenu_RebuildServerScreen(false);
		};
		return true;
	}
	case FMCServerListScreen::EAction::Delete:
		GMCMenuDeleteConfirmOpen = GMCMenuServerScreen.Selected >= 0
			&& GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
			&& GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Kind == FMCServerListScreen::EKind::Online; // :92-95
		return true;
	case FMCServerListScreen::EAction::Refresh:
		MCMenu_RebuildServerScreen(true); // :105-108 ping every entry again
		return true;
	case FMCServerListScreen::EAction::SwapUp:
	case FMCServerListScreen::EAction::SwapDown:
		MCMenu_MirrorListOrder(); // the on-screen order is the saved order (ServerSelectionList move up/down)
		return true;
	case FMCServerListScreen::EAction::Back:
	case FMCServerListScreen::EAction::Close:
		GMCMenuScreen = EMCMenuScreen::Title; // JoinMultiplayerScreen.onClose -> title screen
		GMCMenuPinger.Cancel();
		GMCChatOpen = false;
		GMCDirectConnectMode = false;
		return true;
	default:
		return true; // SelectUp / SelectDown / None: the screen already moved its selection
	}
}

int32 UMCMainMenuWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// The menu covers the screen only in Menu / ServerStarting boot states (MCHudWidget draws
	// the in-game HUD only while Playing — mirrored gate). Q189: the code of conduct screen is the
	// exception during Joining (ClientConfigurationPacketListenerImpl.java:147-155). Q199: Joining
	// also paints here — the ConnectScreen replaces the title screen while the server is contacted.
	if (GMCBootState != EMCBootState::Menu && GMCBootState != EMCBootState::ServerStarting
		&& GMCBootState != EMCBootState::Joining && !GMCMenuCodeOfConductOpen)
		return LayerId;
	if (!MenuAtlasTexture || !FontAtlasTexture)
		return LayerId; // atlases load in NativeTick

	// GUI scale + draw-space math — identical to MCHudWidget.cpp:242-264 (Window.java:628-646
	// calculateScale, :720-723 setGuiScale; DPF = physical fb / window size).
	const FVector2D FB = FVector2D(MCGui_WindowSize(OutDrawElements)); // real window pixels as in MCHudWidget; the allotted size carries the UMG DPI curve (1280x720 -> 1920x1080 -> scale 4 instead of 3)
	const int32 FbW = FMath::RoundToInt32(FB.X);
	const int32 FbH = FMath::RoundToInt32(FB.Y);
	const FMCGuiScale Fit = MCGui_Scale(FB, FB); const int32 S = Fit.S, GuiW = Fit.GuiW, GuiH = Fit.GuiH;
	const FVector2D WinPx = MCGui_WindowSize(OutDrawElements);
	const float DPF = (WinPx.X > 0.f) ? (FB.X / (float)WinPx.X) : 1.f;
	const float SS = (float)S / DPF;

	// Cache for WinToGui / HandleMenuClick (PC routes window-px clicks through here).
	LastScale = S;
	GMenLeafScale = S; // Q189: the key leaf's wheel/drag convert Slate px with the same scale
	LastGuiW = GuiW;
	LastGuiH = GuiH;
	LastSS = SS;
	LastDPF = DPF;

	// Menu sprite draw (mcmenu.png atlas, UV sub-rects from MCMenuSprites.generated.h).
	auto DrawMenu = [&](const FCMenuSprite* Sp, int32 X, int32 Y, int32 W, int32 H,
		int32 SrcX = 0, int32 SrcY = 0, int32 SrcW = -1, int32 SrcH = -1,
		FLinearColor Tint = FLinearColor::White)
	{
		if (!Sp) return;
		if (SrcW < 0) SrcW = (int32)Sp->W;
		if (SrcH < 0) SrcH = (int32)Sp->H;
		FSlateBrush Brush;
		Brush.SetResourceObject(MenuAtlasTexture);
		Brush.ImageSize = FVector2D(Sp->W, Sp->H);
		const float DU = (Sp->U1 - Sp->U0) / (float)Sp->W;
		const float DV = (Sp->V1 - Sp->V0) / (float)Sp->H;
		const float U0 = Sp->U0 + (float)SrcX * DU;
		const float V0 = Sp->V0 + (float)SrcY * DV;
		Brush.SetUVRegion(FBox2f(FVector2f(U0, V0), FVector2f(U0 + (float)SrcW * DU, V0 + (float)SrcH * DV)));
		const FPaintGeometry Geo(FVector2f((float)X * SS, (float)Y * SS), FVector2f((float)W * SS, (float)H * SS), 1.0f);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo, &Brush, ESlateDrawEffect::None, Tint);
	};

	// Font text — MCHudWidget.cpp DrawText :332-384 transcribed (mcfont.png, per-glyph MakeBox,
	// shadow = RGB x GFontShadowScale at (+1,+1) per Font.java:345-352).
	auto DrawText = [&](const TCHAR* Str, int32 X, int32 Y, FColor Color, bool bShadow = true)
	{
		if (!FontAtlasTexture) return;
		if (bShadow)
		{
			const FColor ShadowColor(
				(uint8)(int32)(Color.R * GFontShadowScale),
				(uint8)(int32)(Color.G * GFontShadowScale),
				(uint8)(int32)(Color.B * GFontShadowScale),
				Color.A);
			int32 SX = X + 1, SY = Y + 1;
			for (const TCHAR* P = Str; *P; ++P)
			{
				const FCGFontGlyph* G = GFontFindGlyph((uint16)*P);
				if (!G) G = &GFontGlyphs[0x5F];
				if (G->Kind != FONT_GLYPH_SPACE)
				{
					FSlateBrush Brush;
					Brush.SetResourceObject(FontAtlasTexture);
					Brush.ImageSize = FVector2D((float)G->W, (float)G->H);
					Brush.SetUVRegion(FBox2f(FVector2f(G->U0, G->V0), FVector2f(G->U1, G->V1)));
					const FPaintGeometry Geo(FVector2f((float)SX * SS, (float)(SY + G->Top) * SS),
						FVector2f((float)G->W * SS, (float)G->H * SS), 1.0f);
					FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo, &Brush, ESlateDrawEffect::None,
						FLinearColor(ShadowColor));
				}
				SX += G->Advance;
			}
		}
		int32 MX = X;
		for (const TCHAR* P = Str; *P; ++P)
		{
			const FCGFontGlyph* G = GFontFindGlyph((uint16)*P);
			if (!G) G = &GFontGlyphs[0x5F];
			if (G->Kind != FONT_GLYPH_SPACE && G->W > 0)
			{
				FSlateBrush Brush;
				Brush.SetResourceObject(FontAtlasTexture);
				Brush.ImageSize = FVector2D((float)G->W, (float)G->H);
				Brush.SetUVRegion(FBox2f(FVector2f(G->U0, G->V0), FVector2f(G->U1, G->V1)));
				const FPaintGeometry Geo(FVector2f((float)MX * SS, (float)(Y + G->Top) * SS),
					FVector2f((float)G->W * SS, (float)G->H * SS), 1.0f);
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo, &Brush, ESlateDrawEffect::None,
					FLinearColor(Color));
			}
			MX += G->Advance;
		}
	};

	// Hover in gui space (NativeTick polls the window-px mouse position).
	int32 HoverX = -99999, HoverY = -99999;
	if (MouseWinX >= 0.0f)
		WinToGui(MouseWinX, MouseWinY, HoverX, HoverY);
	{ // tests point with mc.inv.cursorx / cursory (>= 0), as in the container screens
		static IConsoleVariable* TX = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursorx")); static IConsoleVariable* TY = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursory"));
		if (TX && TY && TX->GetFloat() >= 0 && TY->GetFloat() >= 0) { HoverX = (int32)TX->GetFloat(); HoverY = (int32)TY->GetFloat(); }
	}

	const double NowMs = FPlatformTime::Seconds() * 1000.0; // Util.getMillis() (Screen.java render)

	FMCGuiList GuiL = MCGui_List();
	GMCursorFrame = EMCCursor::Default; // Q455: GuiGraphicsExtractor.java:105 — the frame's pendingCursor starts at DEFAULT when the Gui list is filled

	MCPanorama_Draw(GuiL, GuiW, GuiH); // Screen.extractPanorama

	// Q276: the error/onboarding screens replace whatever is behind them (Screen.setScreen) and paint over the dirt tiles.
	if (GMCMenuOnboardingOpen)
	{
		if (GMCMenuOnboarding.GuiW != GuiW || GMCMenuOnboarding.GuiH != GuiH) { GMCMenuOnboarding.GuiW = GuiW; GMCMenuOnboarding.GuiH = GuiH; } // repositionElements on resize (AOS:88-95); Open's state reset is only for the first open
		GMCMenuOnboarding.Draw(GuiL, HoverX, HoverY, NowMs);
	}
	else if (GMCMenuSafeModeFailedOpen)
	{
		if (GMCMenuSafeModeFailed.GuiW != GuiW || GMCMenuSafeModeFailed.GuiH != GuiH) GMCMenuSafeModeFailed.Open(GuiW, GuiH);
		GMCMenuSafeModeFailed.Draw(GuiL, HoverX, HoverY, NowMs); // AlertScreen paints its own menu background (MCConfirmScreens.cpp:221-229)
	}
	else if (GMCMenuErrorOpen)
	{
		if (GMCMenuError.GuiW != GuiW || GMCMenuError.GuiH != GuiH) GMCMenuError.Open(GuiW, GuiH, GMCMenuError.Title, GMCMenuError.MessageText);
		GMCMenuError.Draw(GuiL, HoverX, HoverY, NowMs); // its own gradient background (ErrorScreen.java:41-43)
	}
	else if (GMCMenuDatapackFailureOpen)
	{
		if (GMCMenuDatapackFailure.GuiW != GuiW || GMCMenuDatapackFailure.GuiH != GuiH) GMCMenuDatapackFailure.Open(GuiW, GuiH);
		GMCMenuDatapackFailure.Draw(GuiL, HoverX, HoverY, NowMs);
	}
	else if (GMCMenuOutOfMemoryOpen)
	{
		if (GMCMenuOutOfMemory.GuiW != GuiW || GMCMenuOutOfMemory.GuiH != GuiH) GMCMenuOutOfMemory.Open(GuiW, GuiH);
		GMCMenuOutOfMemory.Draw(GuiL, HoverX, HoverY, NowMs);
	}
	else if (GMCMenuCodeOfConductOpen)
	{
		// Q189: CodeOfConductScreen during the configuration phase; it replaces the join screen
		// (ClientConfigurationPacketListenerImpl.java:148) and paints its own menu background (MCServerNotices.cpp:173).
		GMCMenuCodeOfConduct.GuiW = GuiW;
		GMCMenuCodeOfConduct.GuiH = GuiH;
		GMCMenuCodeOfConduct.Draw(GuiL, HoverX, HoverY, NowMs);
	}
	else if (GMCBootState == EMCBootState::Menu && GMCMenuDisconnectOpen)
	{
		// Q214: the DisconnectedScreen replaces the menu page (DS:63-66 setScreen); the dirt tiles above are its menu background.
		GuiL.MenuBackground(GuiW, GuiH, false); GMCMenuDisconnect.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
	}
	else if (const EMCMenuCover Cover = MCMenu_Cover(); Cover != EMCMenuCover::None)
	{
		if (Cover == EMCMenuCover::Notice) MCStartNotices_Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs); else if (Cover == EMCMenuCover::Report) GMCReportUi.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
		else if (Cover == EMCMenuCover::World) MCWorldRepair_Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs); else if (Cover == EMCMenuCover::Realms) MCRealms_Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
		else if (Cover == EMCMenuCover::Message) { GMCMenuStepPage.Draw(GuiL, GuiW, GuiH); ++GMCMenuStepFrames; }
		else if (Cover == EMCMenuCover::Experiments) { if (GMCMenuAskExpPage == 2) GMCMenuAskExpDetails.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs); else GMCMenuAskExp.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs); }
		if (Cover != EMCMenuCover::Realms) MCMenu_DrawLoadingOverlay(GuiL, GuiW, GuiH, NowMs, GMCOptions.Get(TEXT("darkMojangStudiosBackground")) != 0.0); // the first notice or the quick play start lies under the logo as well
	}
	else if (GMCBootState == EMCBootState::Joining)
	{
		// Q199: ConnectScreen while the server is contacted (ConnectScreen.java:26-247): the status text centred
		// at (width/2, height/2 - 50) (:245) and the working Cancel button (:219-233). Clicks are routed through
		// GMCGameScreens by the PC (MCUnrealPlayerController.cpp:1328-1336), so the gui size is written for its hit test.
		GMCGameScreens.OptGuiW = GuiW;
		GMCGameScreens.OptGuiH = GuiH;
		// setScreen in the configuration phase (ClientCommonPacketListenerImpl.java:404): the resource pack question or a dialog takes the place of the connect screen.
		if (GMCGameScreens.Kind == FMCGameScreens::EKind::None || GMCGameScreens.Kind == FMCGameScreens::EKind::Connect)
		{
			if (GMCBootOwnWorld)
			{
				// Q460: the own-world join keeps the SAME LevelLoadingScreen as ServerStarting — doWorldLoad's screen is never
				// replaced by a ConnectScreen (the handshake listener gets the tracker directly, Minecraft.java:2199-2202). The
				// shared object carries SmoothedProgress across, so the page neither flickers nor jumps back between the states.
				GMCBootLoadingScreen.Reason = MCLoadingOther; // Reason.OTHER of the integrated-server boot (Minecraft.java:2156)
				GMCBootLoadingScreen.DrawBackground(GuiL, GuiW, GuiH);
				GMCBootLoadingScreen.Draw(GuiL, GuiW, GuiH);
				MCMenu_NarrateBootLoad((int64)NowMs);
			}
			else { GuiL.MenuBackground(GuiW, GuiH, false); MCConnect_Draw(GuiL, GuiW, GuiH, GMCConnectStatusKey, NowMs); } // a remote join keeps the ConnectScreen (Q199)
		}
		else GMCGameScreens.Draw(GuiL, GuiW, GuiH, HoverX, HoverY);
	}
	else if (GMCBootState == EMCBootState::ServerStarting)
	{
		// Q199/Q460: the bundled server's level loading picture (LevelLoadingScreen.java:89-113) without the chunk map — the
		// bundled server is a separate process and hands out no ChunkLoadStatusView (Java's comes from the integrated server's
		// chunk source, Minecraft.java:2166), so statusView() stays null and the text sits at yCenter - 50 (LLS:99-107). The
		// progress bar (LLS:110-112) grows from the server log's "Preparing spawn area: N%" lines (MCMenu_TickBundledServer).
		GMCBootLoadingScreen.Reason = MCLoadingOther; // Reason.OTHER of the integrated-server boot (Minecraft.java:2156)
		GMCBootLoadingScreen.DrawBackground(GuiL, GuiW, GuiH);
		GMCBootLoadingScreen.Draw(GuiL, GuiW, GuiH);
		MCMenu_NarrateBootLoad((int64)NowMs);
	}
	else if (GMCMenuScreen == EMCMenuScreen::Title)
	{
		if (GMCMenuFriends.bOpen)
		{
			// Q227: FriendsOverlayScreen replaces the title screen (TitleScreen.java:132 setScreen). Java draws the title
			// background + blur behind it (FOS:157-177 extractBackgroundScreen + extractBlurredBackground + BACKGROUND_SPRITE);
			// the dirt tiles above are the title background and MenuBackground adds the blur + menu dirt, like the options page below.
			GuiL.MenuBackground(GuiW, GuiH, /*bInWorld=*/false);
			GMCMenuFriends.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
		}
		else if (GMCMenuWarningOpen)
		{
			// Q189: the SafetyScreen replaces the title screen (TitleScreen.java:204 setScreen);
			// own menu background (MCServerNotices.cpp:132).
			GMCMenuWarning.GuiW = GuiW;
			GMCMenuWarning.GuiH = GuiH;
			GMCMenuWarning.Draw(GuiL, HoverX, HoverY, NowMs);
		}
		else if (GMCMenuOptionsOpen)
		{
			// The options screen replaces the title screen (TitleScreen.java:149 setScreen); drawn through the same
			// FMCGuiList path as the game-side screens, on top of the menu background.
			if (!GMCMenuOptions.DrawsOwnBackground()) GuiL.MenuBackground(GuiW, GuiH, false); // Screen.renderBackground: blur + menu background (Screen.java:446-456); the Q194/Q195 screens draw their own (MCOptionsExtra.cpp:322,414; WinScreen extractBackground :287-297)
			if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds)
			{
				GMCMenuKeyBinds.Layout(GuiW, GuiH); // repositionElements + refreshEntries (KeyBindsScreen.java:53-60)
				GMCMenuKeyBinds.Draw(GuiL, HoverX, HoverY, NowMs); // title + list (:30) + Reset/Done footer (:38-50) (KeyBindsScreen.java)
			}
			else GMCMenuOptions.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs); // OptionsScreen / OptionsSubScreen (:27-53)
		}
		else
		{
			GMCMenuTitle.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs); // logo, buttons, icons, version, copyright + the splash pose (TitleScreen.java:118-236, :361-370)
			// Turned splash: the pose FMCTitleScreen::Draw set (SplashRenderer.java:31-36), rotation via MCGui_Splash.
			if (!GMCMenuTitle.SplashText.IsEmpty())
				MCGui_Splash(GuiL, GMCMenuTitle.SplashText, GMCMenuTitle.SplashX, GMCMenuTitle.SplashY,
					GMCMenuTitle.SplashAngle, GMCMenuTitle.SplashScale,
					FMath::Clamp((int32)(GMCMenuTitle.SplashAlpha * 255.0), 0, 255) << 24);
			// Icon-button hover tooltips (TitleScreen.java:121-133): friends / language / accessibility at
			// width/2-34 / -10 / +14, y = height/4+48+72. The proxies only feed MCWidgetTooltip — FMCTitleScreen draws the icons.
			FMCButton BFriends, BLanguage, BAccessibility;
			BFriends.Id = 1; BFriends.X = GuiW / 2 - 34; BFriends.Y = GuiH / 4 + 48 + 72; BFriends.W = 20; BFriends.H = 20;
			BFriends.TooltipKey = TEXT("gui.friends.open.tooltip"); // FriendsButton.java tooltip key
			BLanguage.Id = 2; BLanguage.X = GuiW / 2 - 10; BLanguage.Y = GuiH / 4 + 48 + 72; BLanguage.W = 20; BLanguage.H = 20;
			BLanguage.TooltipKey = TEXT("options.language.tooltip");
			BAccessibility.Id = 3; BAccessibility.X = GuiW / 2 + 14; BAccessibility.Y = GuiH / 4 + 48 + 72; BAccessibility.W = 20; BAccessibility.H = 20;
			BAccessibility.TooltipKey = TEXT("options.accessibility.tooltip");
			// The Quit DraftIconButton's tooltip: PauseScreen.DRAFT_REPORT_TOOLTIP (TS:154-164 :162) while a draft report exists (DIR:43-49).
			// Rect: width/2+2, topPos = height/4+48+72+24 (TS:152,156-159; MCTitleScreen.cpp:37), 98x20.
			FMCButton BQuit;
			BQuit.Id = 4; BQuit.X = GuiW / 2 + 2; BQuit.Y = GuiH / 4 + 48 + 72 + 24; BQuit.W = 98; BQuit.H = 20;
			BQuit.TooltipKey = MCReportUi_DraftMatters(false) ? TEXT("menu.disconnect.draft_report.tooltip") : TEXT("");
			// Multiplayer and Online carry the disabled-reason tooltip (TS:199-213): null while the account may play multiplayer.
			const FString Reason = MCStartNotices_MultiplayerDisabledKey();
			for (int32 i = 0; i < 2 && !Reason.IsEmpty(); ++i) { FMCButton B; B.Id = 5 + i; B.X = GuiW / 2 - 100; B.Y = GuiH / 4 + 48 + 24 * (i + 1); B.W = 200; B.H = 20; B.TooltipKey = Reason; MCWidgetTooltip(GuiL, B, HoverX, HoverY, NowMs, GuiW, GuiH); }
			static double FirstTitleMs = NowMs; if (NowMs - FirstTitleMs >= 2000.0 && !GMCMenuLoading.Active()) MCRealms_DrawTitleIcons(GuiL, GuiW, GuiH, NowMs); // realmsNotificationsEnabled && fade >= 1 (TS:371-373)
			// The TOOLTIP stratum draws over every widget: after all Draw calls (WidgetTooltipHolder.java:33-68).
			MCWidgetTooltip(GuiL, BFriends, HoverX, HoverY, NowMs, GuiW, GuiH);
			MCWidgetTooltip(GuiL, BLanguage, HoverX, HoverY, NowMs, GuiW, GuiH);
			MCWidgetTooltip(GuiL, BAccessibility, HoverX, HoverY, NowMs, GuiW, GuiH);
			if (!BQuit.TooltipKey.IsEmpty()) MCWidgetTooltip(GuiL, BQuit, HoverX, HoverY, NowMs, GuiW, GuiH);
			// Q234: the Mojang Studios overlay on top of the first title page (LoadingOverlay.java);
			// dark brand background per options.darkMojangStudiosBackground (BRAND_BACKGROUND :26-28).
			if (GMCMenuLoading.Active())
				MCMenu_DrawLoadingOverlay(GuiL, GuiW, GuiH, NowMs, GMCOptions.Get(TEXT("darkMojangStudiosBackground")) != 0.0);
		}
	}
	else if (GMCMenuScreen == EMCMenuScreen::WorldList)
	{
		// --- World list page (Q177): SelectWorldScreen.java. MenuBackground first: SelectWorldScreen is a
		// Screen, not an in-world GuiScreen (Screen.extractBackground, Screen.java:446-456). ---
		GMCMenuBundledRunning = MCMenu_BundledRunning(); // Q198: the footer buttons are inactive while the bundled server runs (card)
		GMCMenuWorldScreen.Layout(GuiW, GuiH); // repositionElements (SelectWorldScreen.java:126-133)
		if (!GMCMenuWorldDeleteOpen) GuiL.MenuBackground(GuiW, GuiH, /*bInWorld=*/false);
		if (!GMCMenuWorldDeleteOpen) GMCMenuWorldScreen.Draw(GuiL, HoverX, HoverY, NowMs); // title + search box + rows + footer, fills Tooltip
		if (!GMCMenuWorldDeleteOpen && GMCMenuWorldScreen.Tooltip.Num() > 0)
			MCTooltip_Draw(GuiL, GuiW, GuiH, HoverX, HoverY, GMCMenuWorldScreen.Tooltip); // same tooltip path as the server list (:1335-1336)
		GMCMenuWorldDelete.GuiW = GuiW; GMCMenuWorldDelete.GuiH = GuiH; GMCMenuWorldDelete.bInWorld = false;
		if (GMCMenuWorldDeleteOpen) GMCMenuWorldDelete.Draw(GuiL, HoverX, HoverY, NowMs); // Q198: the delete question replaces the list (WorldSelectionList.java:637); paints its own background (ConfirmScreen.java:45-62)
	}
	else if (GMCMenuScreen == EMCMenuScreen::EditWorld)
	{
		// --- Q198 edit world page: EditWorldScreen draws its own menu background (EWS:106, Screen.java:447,525-527);
		// the backup question overlay replaces it and paints its own (BCS:78-84). ---
		GMCMenuEditScreen.GuiW = GuiW;
		GMCMenuEditScreen.GuiH = GuiH;
		if (GMCMenuBackupConfirmOpen)
		{
			GMCMenuBackupConfirm.GuiW = GuiW;
			GMCMenuBackupConfirm.GuiH = GuiH;
			GMCMenuBackupConfirm.Draw(GuiL, HoverX, HoverY, NowMs);
		}
		else GMCMenuEditScreen.Draw(GuiL, HoverX, HoverY, NowMs);
	}
	else if (GMCMenuScreen == EMCMenuScreen::CreateWorld)
	{
		// --- Q197 create world page: CreateWorldScreen draws its own background (extractMenuBackground,
		// CreateWorldScreen.java:394-398); the game rules overlay replaces it and paints its own menu background
		// (MCGameRulesScreen.cpp:446, WorldCreationGameRulesScreen via CreateWorldScreen.java:720-731). Q218: the
		// flat/buffet/experiments overlays replace it too; buffet/experiments paint their own background, the flat
		// pair needs the caller's MenuBackground first (Screen.extractBackground, Screen.java:446-456). ---
		if (GMCMenuFlatPresetOpen)
		{
			GMCMenuFlatPresetScreen.GuiW = GuiW;
			GMCMenuFlatPresetScreen.GuiH = GuiH;
			GuiL.MenuBackground(GuiW, GuiH, /*bInWorld=*/false);
			GMCMenuFlatPresetScreen.Draw(GuiL, HoverX, HoverY, NowMs);
		}
		else if (GMCMenuFlatOpen)
		{
			GMCMenuFlatScreen.GuiW = GuiW;
			GMCMenuFlatScreen.GuiH = GuiH;
			GuiL.MenuBackground(GuiW, GuiH, /*bInWorld=*/false);
			GMCMenuFlatScreen.Draw(GuiL, HoverX, HoverY, NowMs);
		}
		else if (GMCMenuBuffetOpen) GMCMenuBuffetScreen.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
		else if (GMCMenuExperimentsOpen) GMCMenuExperiments.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
		else if (GMCMenuDataPacksOpen) // Q344: PackSelectionScreen replaces the create page (CreateWorldScreen.java:431-437); it needs the caller's MenuBackground first (MCPackScreen.h:39)
		{
			GMCMenuDataPackScreen.GuiW = GuiW;
			GMCMenuDataPackScreen.GuiH = GuiH;
			GuiL.MenuBackground(GuiW, GuiH, /*bInWorld=*/false);
			GMCMenuDataPackScreen.Draw(GuiL, HoverX, HoverY, NowMs);
		}
		else if (GMCMenuGameRulesOpen) GMCMenuGameRules.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
		else GMCMenuCreateScreen.Draw(GuiL, GuiW, GuiH, HoverX, HoverY, NowMs);
	}
	else
	{
		// --- Server list screen (JoinMultiplayerScreen.java) through the ported screen. ---
		GMCMenuServerScreen.Layout(GuiW, GuiH); // refreshScrollAmount (AbstractSelectionList.java:190)
		// the form pages and the delete question are screens of their own: they replace the list, nothing of it shows behind them
		const bool bServerListHidden = GMCMenuDirect.bOpen || GMCMenuAddScreen.bOpen || GMCMenuDeleteConfirmOpen;
		// Q338: ServerSelectionList.java:213-217: options.hideServerAddress replaces the LAN entry address with selectServer.hiddenAddress.
		if (GMCOptions.Get(TEXT("hideServerAddress")) != 0.0)
			for (FMCServerListScreen::FEntry& SE : GMCMenuServerScreen.Servers)
				if (SE.Kind == FMCServerListScreen::EKind::Network) SE.Address = MCLang(TEXT("selectServer.hiddenAddress"));
		if (!bServerListHidden) GuiL.MenuBackground(GuiW, GuiH, /*bInWorld=*/false); // Screen.extractBackground, as on the world list
		if (!bServerListHidden) GMCMenuServerScreen.Draw(GuiL, HoverX, HoverY, NowMs); // rows + footer + the tooltip lines it fills (ServerSelectionList.java:362-374)
		if (!bServerListHidden && GMCMenuServerScreen.Tooltip.Num() > 0)
			MCTooltip_Draw(GuiL, GuiW, GuiH, HoverX, HoverY, GMCMenuServerScreen.Tooltip);
		GMCMenuDirect.GuiW = GMCMenuAddScreen.GuiW = GuiW; GMCMenuDirect.GuiH = GMCMenuAddScreen.GuiH = GuiH; // resize (DJSS:61-66, MSS:69-76): what was typed stays
		if (GMCMenuDirect.bOpen) GMCMenuDirect.Draw(GuiL, HoverX, HoverY, NowMs); // DirectJoinServerScreen (DJSS:88-94)
		if (GMCMenuAddScreen.bOpen) GMCMenuAddScreen.Draw(GuiL, HoverX, HoverY, NowMs); // ManageServerScreen (MSS:94-102)
		if (GMCMenuDeleteConfirmOpen)
		{
			// ConfirmScreen overlay; layout as FMCWarningScreen::Draw (MCDialogWait.cpp:142-153).
			const FMCDeleteConfirm C = MCDeleteConfirmTexts(GMCMenuServerScreen.Servers.IsValidIndex(GMCMenuServerScreen.Selected)
				? GMCMenuServerScreen.Servers[GMCMenuServerScreen.Selected].Name : FString()); // JoinMultiplayerScreen.java:97-100
			const FMCMenuConfirmPos P = MCMenu_ConfirmPos(GuiW, GuiH, C);
			GuiL.MenuBackground(GuiW, GuiH, false);
			GuiL.String(C.Title, P.TitleX, P.TitleY, -1);
			const int32 MidX = P.MsgX + P.MsgWid / 2;
			int32 LineY = P.MsgY;
			for (const FMCRichText& Ln : P.Lines) { GuiL.Centered(Ln, MidX, LineY, -1); LineY += 9; }
			FMCButton Yes, No;
			Yes.Text = C.Yes; Yes.X = P.YesX; Yes.Y = P.YesY; Yes.W = 150; Yes.H = 20; // the two 150x20 buttons (MCDialogWait.cpp:150-152)
			No.Text = C.No; No.X = P.NoX; No.Y = P.NoY; No.W = 150; No.H = 20;
			Yes.Draw(GuiL, HoverX, HoverY, NowMs);
			No.Draw(GuiL, HoverX, HoverY, NowMs);
		}
	}

	const FMCGuiScale GS{ S, GuiW, GuiH, FbW, FbH, SS }; // SS = S / DPF = S * WinPx.X / Fb.W = PerPx (MCGuiDraw.cpp:352-357)
	if (GMCBootState != EMCBootState::Playing) { TArray<FString> Heard; GMCHud.Toasts.Tick(NowMs, Heard); for (const FString& T : Heard) MCSoundManager::PlayUi(T, 1.0f, 1.0f); GuiL.bClip = false; GMCHud.Toasts.Draw(GuiL, GuiW, NowMs); } // the pop-ups lie over the title page and its screens too (Gui.java:132, :224); in a world the HUD does this
	LayerId = MCGui_Paint(GuiL, GS, OutDrawElements, LayerId);
	GMCursorApplied = GMCursorFrame; // Q455: Gui.java:252 — the frame's last request is applied when the Gui render ends; the leaf's OnCursorQuery reads it

	// Boot status line under the buttons (bundled-server progress / errors), raw over the painted menu.
	// Q199: not during Joining — the ConnectScreen with its own status text replaces the title screen there (CS:245).
	if (GMCMenuScreen == EMCMenuScreen::Title && GMCBootState != EMCBootState::Joining && !GMCBootStatus.IsEmpty() && MCMenu_Cover() == EMCMenuCover::None)
	{
		const int32 Sw = (int32)GFontWidth(*GMCBootStatus);
		DrawText(*GMCBootStatus, (GuiW - Sw) / 2, GuiH / 4 + 48 + 96 + 28, FColor(0xFF, 0xFF, 0xFF, 0xFF));
	}

	return LayerId;
}
// ---------------------------------------------------------------------------
// P6M automation hooks: the gate harness drives the menu through Saved/mc_cmd.txt
// (console commands) since a headless run has no mouse. Same action paths the
// Slate buttons invoke on click.
// ---------------------------------------------------------------------------
static FAutoConsoleCommand MCMenuGoCmd(
	TEXT("MCMenuGo"),
	TEXT("MCMenuGo <title|serverlist|worldlist|direct|single> — jump the menu screen / kick bundled boot."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		const FString What = Args.Num() > 0 ? Args[0] : FString();
		if (What == TEXT("title"))
		{
			GMCMenuScreen = EMCMenuScreen::Title;
			GMCDirectConnectMode = false;
			GMCMenuDirect.bOpen = false; // Q168: back to the title closes every server-list overlay
			GMCMenuAddScreen.bOpen = false;
			GMCMenuDeleteConfirmOpen = false;
			GMCMenuPinger.Cancel();
			if (MCRealms_IsOpen()) MCRealms_Close();
		}
		else if (What == TEXT("serverlist")) MCMenu_EnterServerList();
		else if (What == TEXT("worldlist")) MCMenu_EnterWorldList(); // Q177: open the SelectWorldScreen page
		else if (What == TEXT("direct")) { MCMenu_EnterServerList(); MCMenu_OpenDirectConnect(); }
		else if (What == TEXT("single")) MCMenu_StartSingleplayer();
		else UE_LOG(LogMCUnreal, Warning, TEXT("MCMenuGo: unknown screen '%s'"), *What);
	}));

static FAutoConsoleCommand MCMenuSelectCmd(
	TEXT("MCMenuSelect"),
	TEXT("MCMenuSelect <index> — select a server-list entry (same as clicking its row)."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (Args.Num() > 0)
		{
			const int32 Idx = FCString::Atoi(*Args[0]);
			if (GMCMenuScreen == EMCMenuScreen::ServerList)
			{
				GMCMenuServerScreen.Selected = Idx; // the screen owns the selection now (Q168)
				GMCMenuServerScreen.ScrollToSelected();
				MCMenu_SyncSelection();
			}
			else GMCMenuSelected = Idx;
		}
		UE_LOG(LogMCUnreal, Log, TEXT("MCMenuSelect: index %d"), GMCMenuSelected);
	}));

static FAutoConsoleCommand MCMenuJoinCmd(
	TEXT("MCMenuJoin"),
	TEXT("MCMenuJoin — connect to the selected server-list entry (same as the Join button)."),
	FConsoleCommandDelegate::CreateStatic([]()
	{
		MCMenu_JoinSelected();
	}));

static FAutoConsoleCommand MCMenuAddCmd(
	TEXT("MCMenuAdd"),
	TEXT("MCMenuAdd <Name> <host[:port]> — append + persist a server-list entry (unpinged)."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (Args.Num() < 2) { UE_LOG(LogMCUnreal, Warning, TEXT("MCMenuAdd: need <Name> <host[:port]>")); return; }
		if (GMCServerList.Num() == 0) MCMenu_LoadServerList();
		FMCServerEntry E;
		E.Name = Args[0];
		MCMenu_ParseHostPort(Args[1], E.Host, E.Port, 25577);
		if (E.Host.IsEmpty()) E.Host = Args[1];
		int32 InsAt = GMCServerList.Num();
		for (int32 i = 0; i < GMCServerList.Num(); ++i) if (GMCServerList[i].bHidden) { InsAt = i; break; } // visible entries stay ahead of the hidden tail (ServerList.java:23-24 two lists)
		GMCServerList.Insert(MoveTemp(E), InsAt);
		MCMenu_SaveServerList();
		if (GMCMenuScreen == EMCMenuScreen::ServerList) MCMenu_RebuildServerScreen(false); // the open page shows the new entry (Q168)
		UE_LOG(LogMCUnreal, Log, TEXT("MCMenuAdd: '%s' %s:%d (list now %d)"), *Args[0], *E.Host, E.Port, GMCServerList.Num());
	}));

static FAutoConsoleCommand MCChatSendCmd(
	TEXT("MCChatSend"),
	TEXT("MCChatSend <text...> — open chat, fill the line and Enter (same path as T + type + Enter)."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		GMCChatOpen = true;
		GMCChatInput.Empty();
		for (const FString& A : Args) { if (!GMCChatInput.IsEmpty()) GMCChatInput.Append(TEXT(" ")); GMCChatInput.Append(A); }
		MCMenu_SubmitInput();
	}));

static FAutoConsoleCommand MCChatTypeCmd(
	TEXT("MCChatType"),
	TEXT("MCChatType <text...> - open the chat and type, without Enter. MCChatKey <key> presses a key there."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		MCMenu_OpenChat(FString()); const FString S = FString::Join(Args, TEXT(" ")); for (const TCHAR C : S) GMCHud.Chat.Char(C);
	}));

static FAutoConsoleCommand MCChatKeyCmd(
	TEXT("MCChatKey"),
	TEXT("MCChatKey <Unreal key name> - press a key in the open chat."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (!GMCChatOpen || Args.Num() == 0) return;
		const FKey K(*Args[0]); FString Out; if (K == EKeys::Escape && !GMCHud.Chat.bSuggest) { MCMenu_CloseChat(); return; }
		if (GMCHud.Chat.Key(K, false, false, Out)) MCMenu_ChatSubmit(Out);
	}));

bool MCLan_IsLanServer(const FString& Host, int32 Port) // the LAN rows of the multiplayer screen
{
	const FString A = FString::Printf(TEXT("%s:%d"), *Host, Port); for (const FMCServerListScreen::FEntry& E : GMCMenuServerScreen.Servers) if (E.Kind == FMCServerListScreen::EKind::Network && E.Address == A) return true; return false;
}
