// MCGameScreens.cpp — Q132: the game-side screen stack wiring (Gui.java:99-127 tick, :367-372 setPauseScreen).
#include "Gui/MCGameScreens.h"
#include "Render/MCEnter.h"
#include "Misc/ScopeExit.h"
#include "Gui/MCChat.h"       // GMCBootState (MCChat.h:21-33)
#include "Gui/MCPanorama.h"
#include "Gui/MCTooltip.h"    // MCLang (MCTooltip.h:27)
#include "Entity/MCEntityKeys.generated.h" // MCKey::MinecartCommandBlock
#include "Gui/MCDeathScreen.h" // GMCDeathOpen
#include "Gui/MCReportScreens.h" // draftReportHandled
#include "Gui/MCHud.h"        // GMCHud.OpenAdvancements / bAdvOpen (MCHud.h:79,63), GMCHud.Chat.Add (MCHud.h:40), MCHud_Text (MCHud.h:122)
#include "Net/MCFriendsService.h" // GMCSocial.Flags: the account's chat permissions on the restrictions screen
#include "Net/MCConnection.h" // UMCConnection::SendClientCommand / Disconnect (MCConnection.h:171,57)
#include "Net/MCServerPacks.h" // Q379: GMCServerPacks.ServerKey — the connection's "host:port" key, the WorldOptions host test (MCServerPacks.h:97,121)
#include "Net/MCOwnServer.h"
#include "Net/MCLanShare.h"    // Q389: GMCLanShare — the LAN publish of the own world behind the WorldOptions LAN row; Q437b: MCLocalConsole (MCLanShare.h:63)
#include "Async/Async.h"       // Q437b: AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, ...) for the blocking `op`/`deop` console call
#include "Net/MCGameRulePackets.h" // Q188: MCGameRules_Request/Write + the game rule packet ids (MCGameRulePackets.h:12-14,21-30)
#include "Gui/MCMainMenu.h"     // Q199: GMCConnectStatusKey for the ConnectScreen status text (MCMainMenu.h)
#include "Player/MCPhysics.h"   // Q199: GMCPlayer spectator/alive/build-height checks of LevelLoadTracker.isReady (LLT:124-125)
#include "World/MCWorldManager.h" // Q199: GetMeshedChunkCount — P's "first chunks meshed" signal for playerSectionReady (LLT:93-97; MCWorldManager.h:39)
#include "Net/MCTagStore.h"   // GMCTags.Find: the minecraft:dialog tag behind a dialog_list "dialogs": #tag (DialogListDialog.java:14)
#include "Player/MCOptions.h" // GMCOptions save on options close (MCOptions.h)
#include "Player/MCUnrealPlayerController.h" // MCApplyMcOptions (Q142)
#include "Gui/MCWorldListScreen.h" // MCWorldList_ReadLevelDat: the default game mode of the own world
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"       // FPaths::ProjectSavedDir / ProjectContentDir (the Win text files, MCEnvironment.cpp:55)
#include "HAL/PlatformApplicationMisc.h" // FPlatformApplicationMisc::ClipboardCopy (copy_to_clipboard, ClickEvent.java:78)
#include "HAL/PlatformProcess.h"  // FPlatformProcess::LaunchURL — Blaze3D.openUri (Screen.java:368,374)
#include "MCUnreal.h" // Q178: LogMCUnreal (the Q187 open_url confirm screen replaced its dialog log)
#include "Sound/MCSoundManager.h" // Q416: MCSoundManager::PlayUi — the button click sound when Enter/Space presses the focused button (AbstractButton.onPress playDownSound, AB:64-67)
#include "Gui/MCNarrator.h" // Q458: GMCNarrator.SaySystemNow — LevelLoadingScreen.onClose narrator.ready_to_play (LLS:183-185)
#include "Gui/MCHudChatShared.h" // Q510: MCHC_SendUnattended — the dialog run_command action goes through sendUnattendedCommand like the chat/book click (MCHudChatShared.h)

// Q416: winuser.h's UNICODE macro renames MessageBox to MessageBoxW, but MCTestBlockScreens.h:36 parsed before
// windows.h (MinWindows.h arrives via the HAL includes above), so EHit kept the plain enumerator name — drop the macro.
#ifdef MessageBox
#undef MessageBox
#endif

FMCGameScreens GMCGameScreens;

// Q458 disconnectFromWorld leave screens (Minecraft.java:2236 / :2244): GenericMessageScreen(Gui.SAVING_LEVEL) for the own world,
// PS:61-67
FMCGenericMessageScreen GMCLeaveSavingScreen;
FMCProgressScreen GMCLeaveProgressScreen;

namespace
{
	// One dialog holder tag: string = minecraft:dialog registry name (a bare name gets the "minecraft:" prefix),
	// compound = inline dialog (Dialog.java:20-22; same rule as MCD_ParseDialogHolder MCDialog.cpp:281-292).
	bool MCDScreenHolder(const FNbtTag& Tag, FMCMCServerDialog& Out, UMCConnection* Conn)
	{
		const FMCRecipeBook::FRegistries* Regs = Conn ? &Conn->Registries : nullptr;
		if (Tag.Type == ENbtType::String)
		{
			if (!Conn) return false;
			const FString Name = Tag.Str.Contains(TEXT(":")) ? Tag.Str : TEXT("minecraft:") + Tag.Str;
			const TArray<TPair<FString, FNbtTag>>* Reg = Conn->Registries.Find(TEXT("minecraft:dialog"));
			if (!Reg) return false;
			for (const TPair<FString, FNbtTag>& KV : *Reg)
				if (KV.Key == Name) return FMCDialog::ParseDialog(KV.Value, Out, Regs, MCHud_Text);
			return false;
		}
		return FMCDialog::ParseDialog(Tag, Out, Regs, MCHud_Text);
	}

	// DialogListDialogScreen.init: a "dialogs": "#tag" entry is the tag of the minecraft:dialog registry
	// (DialogListDialog.java:14; Dialog.java:23-25); its ids are network ids of that registry (TagNetworkSerialization).
	void MCDResolveDialogsTag(FMCMCServerDialog& D, UMCConnection* Conn)
	{
		if (D.DialogsTag.IsEmpty() || !Conn) return;
		const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), D.DialogsTag);
		const TArray<TPair<FString, FNbtTag>>* Reg = Conn->Registries.Find(TEXT("minecraft:dialog"));
		D.DialogsTag.Empty();
		if (!Ids || !Reg) return;
		for (int32 Id : *Ids)
			if (Reg->IsValidIndex(Id))
			{
				FMCMCServerDialog Sub;
				FMCDialog::ParseDialog((*Reg)[Id].Value, Sub, &Conn->Registries, MCHud_Text);
				D.Dialogs.Add(MoveTemp(Sub));
			}
	}

	// Q200: the edit-key Vk table of the test screens, the same as the controller's MCBoxVk (MCUnrealPlayerController.cpp:1524-1541)
	// and the GameRules branch below (:465-480). Escape 41 closes (TBES:82-85 onClose -> onCancel; TIBES:203-205 default onClose).
	int32 MCTestScreenVk(FKey Key, bool bCtrl)
	{
		if (Key == EKeys::Escape) return 41;
		if (Key == EKeys::Tab) return 9;                                        // tab navigation (Screen.java:144-145)
		if (Key == EKeys::Enter) return 40;                                      // RETURN (the edit box takes it; no button holds the focus)
		if (Key == EKeys::SpaceBar) return 44;                                   // SPACE
		if (bCtrl && (Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X))
			return Key == EKeys::A ? 97 : Key == EKeys::C ? 99 : Key == EKeys::V ? 118 : 120; // EditBox shortcuts (MCUnrealPlayerController.cpp:1538-1539)
		if (Key == EKeys::BackSpace) return 8;
		if (Key == EKeys::Delete) return 127;
		if (Key == EKeys::Home) return 1073741898;
		if (Key == EKeys::End) return 1073741901;
		if (Key == EKeys::Right) return 1073741903;
		if (Key == EKeys::Left) return 1073741904;
		if (Key == EKeys::Down) return 1073741905;
		if (Key == EKeys::Up) return 1073741906;
		if (Key == EKeys::PageUp) return 1073741899;
		if (Key == EKeys::PageDown) return 1073741902;
		return -1;
	}
}

// SocialInteractionsScreen opened from the pause "other players" icon (PS:118 PS:118-123
// backgroundScreen = the pause screen, SIS:240-242 onClose -> setScreen(backgroundScreen)) or from the P key
// (Gui.java:388 Gui.java:388-398
void MCDScreenOpenSocial(FMCGameScreens& S, FMCGameScreens::EKind Background)
{
	S.Social.LocalId = S.Conn ? S.Conn->GetProfileId() : FGuid(); // isLocalPlayer is removed from every list (SIPL:61,164)
	S.Social.OnClose = [&S, Background]() { if (Background == FMCGameScreens::EKind::None) S.Close(); else S.Open(Background); };
	S.Social.Open(); // init (SIS:82-90)
	S.Kind = FMCGameScreens::EKind::Social;
}

// Q389: Component.translatable("menu.multiplayerOptions.publish.started.lan", port) (WOS:583-584): the single %s takes the port
// (same build as MCWorldOptionsScreen.cpp:24-32 MCDifficultyLabel).
static FString MCDS_PublishStartedLan(int32 LanPort)
{
	FString S = MCLang(TEXT("menu.multiplayerOptions.publish.started.lan"));
	const int32 PercentPos = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (PercentPos != INDEX_NONE) S = S.Left(PercentPos) + FString::FromInt(LanPort) + S.RightChop(PercentPos + 2);
	return S;
}

// Only with -mcpaper, down to MCWo_TickGuests; the own server keeps and does all of this itself (Net/MCOwnServer.h).
// What the world options keep of the own world: the console commands of the running apply, the force that lasts while the world is open, and the default game modes set
// since level.dat was last written.
static TArray<FString> GMCWoCommands; static bool GMCWoForce = true; static TMap<FString, int32> GMCWoDefaults;
static int32 MCWo_DefaultMode() // worldData.getGameType()
{
	if (const int32* Set = GMCWoDefaults.Find(GMCMenuJoinFolder)) return *Set;
	TArray<uint8> Gz; FMCWorldListScreen::FEntry E; const FString Dat = FPaths::ProjectSavedDir() / TEXT("BundledServer") / (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder) / TEXT("level.dat");
	if (!FFileHelper::LoadFileToArray(Gz, *Dat, FILEREAD_Silent) || !MCWorldList_ReadLevelDat(Gz, E)) return 0;
	return E.GameMode == TEXT("creative") ? 1 : E.GameMode == TEXT("adventure") ? 2 : E.GameMode == TEXT("spectator") ? 3 : 0;
}

// IntegratedServer.updateGameModeBasedOnPermission (:318-335) for guests that join while the force is on: PlayerList places them with the mode their player file
// names, so the first look at a new player corrects it.
static void MCWo_TickGuests(UMCConnection* Conn)
{
	static TSet<FGuid> Known; if (!Conn || !GMCLanShare.bIsOpen || !MCOwnServer::IsPaper()) { Known.Reset(); return; }
	for (auto It = Known.CreateIterator(); It; ++It) if (!GMCHud.Tab.Entries.ContainsByPredicate([&](const FMCTabList::FEntry& E) { return E.Id == *It; })) It.RemoveCurrent(); // left: the next visit counts again
	TArray<FString> Run; for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries)
	{
		if (E.Id == Conn->GetProfileId() || Known.Contains(E.Id)) continue; Known.Add(E.Id); if (!GMCWoForce) continue;
		bool bPlain = E.Name.Len() > 0 && E.Name.Len() <= 16; for (const TCHAR C : E.Name) bPlain &= FChar::IsAlnum(C) || C == TEXT('_'); // it becomes part of a console command
		if (const int32 Mode = MCWo_DefaultMode(); bPlain && E.GameMode != Mode) Run.Add(FString::Printf(TEXT("gamemode %s %s"), MCWO_ModeName(Mode), *E.Name));
	}
	if (Run.Num()) AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Run = MoveTemp(Run)]() { for (const FString& C : Run) MCLocalConsole(MCOwnWorldPort() + 1, "test", FTCHARToUTF8(*C).Get()); });
}

void FMCGameScreens::Open(EKind K)
{
	if (K == EKind::Pause) MCMenu_CloseChat(); // Gui.setScreen: one screen takes the place of the other
	// The controller's Escape chain has no GameRules case, so Escape on either rules screen falls through to
	// Open(Pause) (MCUnrealPlayerController.cpp:1253). Route it to the screen's own escape (Screen.keyPressed
	// :135-138 -> onClose): the rules screen asks the discard question (IWGS:66-78), the confirm screen answers no.
	if (K == EKind::Pause && Kind == EKind::Friends && GMCMenuFriends.bOpen) { GMCMenuFriends.Key(41, false, false); FriendsClosed(); return; }
	if (K == EKind::Pause && Kind == EKind::Restrictions) { Restrictions.Key(41); return; } // onClose -> setScreen(worldOptionsScreen) (RS:112-114)
	if (K == EKind::Pause && Kind == EKind::ConfirmLink && PopupPage.bOpen) { PopupPage.Key(41, false); return; }
	if (K == EKind::Pause && Kind == EKind::ConfirmLink && LinkPage.bOpen) { LinkPage.Key(41, false); return; }
	if (K == EKind::Pause && (Kind == EKind::GameRules || Kind == EKind::GameRulesDiscard || Kind == EKind::ConfirmLink || Kind == EKind::ConfirmCommand))
	{
		if (Kind == EKind::ConfirmLink) { LinkScreen.Key(41); return; }        // escape -> callback.accept(false) -> setScreen(screen) (ConfirmLinkScreen.java:97-104; Screen.java:371)
		if (Kind == EKind::GameRulesDiscard) { RulesDiscard.Key(41); return; } // escape -> callback.accept(false) (ConfirmScreen.java:97-108)
		if (Kind == EKind::ConfirmCommand) { CmdConfirm.Key(41); return; }     // escape -> callback.accept(false) -> setScreen(currentScreen) (ConfirmScreen.java:97-108; CPL:2528-2530)
		FString EscClip = CmdClipboard;
		GameRules.Key(41, false, false, EscClip); // Vk 41 = Escape -> OnCancel (MCGameRulesScreen.cpp:558-562)
		CmdClipboard = EscClip;
		return;
	}
	// Q199: the controller's Escape chain has no LevelLoading case, so Escape falls through to Open(Pause)
	// (MCUnrealPlayerController.cpp:1253). LevelLoadingScreen.isPauseScreen() is false (LLS:189-191): no pause menu.
	if (K == EKind::Pause && Kind == EKind::LevelLoading) return;
	const EKind PrevKind = Kind;
	if (PrevKind == EKind::Friends && K != EKind::Friends) GMCMenuFriends.Leave();
	Kind = K;
	if (K == EKind::Friends) FriendsPrevKind = PrevKind == EKind::Pause ? EKind::Pause : EKind::None;
	if (K == EKind::Stats)
	{
		// StatsScreen.init (:95) sends ServerboundClientCommandPacket REQUEST_STATS; ordinal 1 = REQUEST_STATS (m264 ServerboundClientCommandPacket.java:40-41)
		if (Conn) Conn->SendClientCommand(1);
		Stats.Open(); // init (StatsScreen.java:77-96): bLoading = true, tab 0, scroll reset
	}
	if (K == EKind::Options) Options.Open(FMCOptionsScreens::EPage::Main); // OptionsScreen.java:28-46
	if (K == EKind::DebugOptions) GMCDebugOptionsScreen.Open(); // KeyboardHandler.java:267, DOSC:62, :97-103
	if (K == EKind::EnvAttributes) GMCEnvAttributeScreen.Open(); // KeyboardHandler.java:277, :190, :122-123
	if (K == EKind::WorldOptions && Conn)
	{
		// PauseScreen.java:153
		// (WOS:662-663,670-671); isDifficultyLocked = levelData.isDifficultyLocked() || isHardcore() (WOS:732-734).
		// Q379: bHost — the own server is the "singleplayer server" (WOS:140-142); GMCServerPacks.ServerKey is the connection's "host:port" key set by
		// BeginConnection in UMCConnection::ConnectToServer (MCConnection.cpp:544-545). What Java's screen reads from it is in MCOwnServer::State.
		const bool bWoHost = GMCServerPacks.ServerKey == MCOwnWorldKey(), bWoPaper = MCOwnServer::IsPaper(); const MCOwnServer::FState Own = MCOwnServer::State();
		WorldOptions.Open(WorldDifficulty, WorldDifficultyLocked || GMCHud.bHardcore, Conn->JoinGameGameType, Conn->PermLevel, GMCHud.bHardcore,
			bWoHost,
			GMCLanShare.bIsOpen,                                         // bLanIn: getMultiplayerScope (IntegratedServer.java:70: OFF until it is published)
			GMCLanShare.bIsOpen ? GMCLanShare.Port : MCOwnWorldPort(),   // PortIn: server.getPort() (IntegratedServer.java:440) = the published port
			!bWoPaper ? Own.bCommands : MCWorld_AllowCommands(FPaths::ProjectSavedDir() / TEXT("BundledServer") / (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder)),
			// bAllowCmdIn: wantedAllowCommands = worldData.isAllowCommands() (WOS:206-207) — Q437b reads the world folder itself
			// (sidecar or level.dat; MCMainMenu.cpp MCWorld_AllowCommands). The folder falls back to "world" like MCMenu_StartSingleplayer's
			// level-name default (MCMainMenu.cpp:1877).
			!bWoPaper && Own.bGuests,                // bGuestCmdIn: getGuestCommandAccess (WOS:327)
			bWoPaper ? GMCWoForce : Own.bForce,      // bForceGmIn: forceGameMode, true for every newly opened world (:72)
			bWoPaper ? MCWo_DefaultMode() : Own.Mode); // worldData.getGameType()
		// applyChanges(null) (WOS:401-412): ServerboundChangeDifficultyPacket(wanted) (WOS:402-404), id GameProtocols.java:67 CHANGE_DIFFICULTY
		// With -mcpaper: Paper ignores that packet, operator or not (its handleChangeDifficulty ends after the permission check), and keeps a difficulty per dimension: in the own world it goes through the console
		WorldOptions.OnDifficulty = [this, bWoHost, bWoPaper](int32 D2) { if (bWoHost && bWoPaper) { static const TCHAR* N[4] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") }; for (const TCHAR* Dim : { TEXT("overworld"), TEXT("the_nether"), TEXT("the_end") }) GMCWoCommands.Add(FString::Printf(TEXT("execute in minecraft:%s run difficulty %s"), Dim, N[FMath::Clamp(D2, 0, 3)])); return; } if (Conn) { FMCWriter W; W.WriteVarInt(D2); Conn->SendPlayPacket(0x04, W.Data); } };
		// ServerboundLockDifficultyPacket(true) (WOS:406-408), id GameProtocols.java:98 LOCK_DIFFICULTY
		WorldOptions.OnLock = [this](bool) { if (Conn) { FMCWriter W; W.WriteBool(true); Conn->SendPlayPacket(0x1D, W.Data); } };
		// WOS:216-224 createGameRulesButton: the gamerule button opens InWorldGameRulesScreen with the exitCallback
		// setScreen(this) (WOS:219); the restrictions button opens the RestrictionsScreen (WOS:284-290).
		WorldOptions.OnCommand = [this](const FString& Cmd) { if (Cmd == TEXT("gamerule")) Open(EKind::GameRules); else if (Cmd == TEXT("restrictions")) OpenRestrictions(); };
		// Q389: changeMultiplayerScope (WOS:567-577) behind GMCLanShare: unpublish -> "menu.multiplayerOptions.publish.stopped" (:569-571),
		// then publish when wanted != OFF (:573-575); publish (WOS:579-588): failure -> "commands.publish.failed" (:581), LAN success ->
		// "menu.multiplayerOptions.publish.started.lan" with the port (:583-584). The chat line goes through GMCHud.Chat like
		// MCPlayerOptionsScreen.cpp:185 (sendPublishMessage -> addClientSystemMessage, WOS:590-594).
		WorldOptions.OnLanScope = [this](bool bWantedLanScope, int32 LanPort)
		{
			if (GMCLanShare.bIsOpen) // unpublishServer (IntegratedServer.java:390-410): isPublished gate + teardownPublishedState (:377-381)
			{
				if (!MCOwnServer::IsPaper()) MCOwnServer::Call(TEXT("@unpublish")); GMCLanShare.Stop();
				GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("menu.multiplayerOptions.publish.stopped"))), FMCChat::System); // WOS:570
			}
			if (bWantedLanScope) // wanted != MultiplayerScope.OFF (WOS:573), so publishServer(scope, port) (IntegratedServer.java:269-287)
			{
				// the motd is for -mcpaper only: Paper's default (DedicatedServerProperties.java:61)
				if (GMCLanShare.Start(LanPort, TEXT("A Minecraft Server")))
					GMCHud.Chat.Add(MCPlainText(MCDS_PublishStartedLan(LanPort)), FMCChat::System); // WOS:583-586
				else
					GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("commands.publish.failed"))), FMCChat::System); // WOS:581
			}
		};
		// Q437b setWorldAllowCommands(wanted) (WOS:415-417): store the wanted value in the world folder's sidecar (MCWorld_SetAllowCommands),
		// then `op NAME` / `deop NAME` on the bundled server console (OnApplied: MCLocalConsole, MCLanShare.h:63 — rcon = MCOwnWorldPort() + 1, password
		// "test", the same pair MCMenu_StartSingleplayer's rcon wiring uses). MCLocalConsole blocks up to 2s on the socket, so the call runs on
		// a background thread (the card: never the game thread); the strings are copied into the lambda by value. The join name is
		// Conn->GetUsername() (MCConnection.h:63), the same name MCMenu_StartSingleplayer keys the ops.json entry by.
		WorldOptions.OnAllowCommands = [this](bool bAllowWanted)
		{
			const FString Q437Folder = FPaths::ProjectSavedDir() / TEXT("BundledServer") / (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder);
			MCWorld_SetAllowCommands(Q437Folder, bAllowWanted); // mcunreal_allow_commands.txt, read back at every server start (MCMainMenu.cpp)
			if (!MCOwnServer::IsPaper()) { MCOwnServer::Call(bAllowWanted ? TEXT("@commands 1") : TEXT("@commands 0")); return; }
			const FString Q437Name = Conn ? Conn->GetUsername() : FString();
			if (Q437Name.IsEmpty()) return; // no connection to name
			GMCWoCommands.Add(FString::Printf(TEXT("%s %s"), bAllowWanted ? TEXT("op") : TEXT("deop"), *Q437Name));
			if (!bAllowWanted && GMCWoForce) GMCWoCommands.Add(FString::Printf(TEXT("gamemode %s %s"), MCWO_ModeName(MCWo_DefaultMode()), *Q437Name)); // updateGameModeBasedOnPermission (IntegratedServer.java:306-335): the owner without commands plays the world's mode too
		};
		// setForceGameMode, setWorldGameType and setPersonalGameType (IntegratedServer.java:289-301, 476-479) through the same console. The force lasts while the world is
		// open, as in Java. Every other player is a guest without commands, so updateGameModeBasedOnPermission is `gamemode` for all but the owner.
		const auto ForceGuests = [this]() { if (GMCWoForce && GMCLanShare.bIsOpen && Conn) GMCWoCommands.Add(FString::Printf(TEXT("gamemode %s @a[name=!%s]"), MCWO_ModeName(MCWo_DefaultMode()), *Conn->GetUsername())); };
		WorldOptions.OnForceGameMode = [ForceGuests](bool bForce) { if (!MCOwnServer::IsPaper()) { MCOwnServer::Call(bForce ? TEXT("@force 1") : TEXT("@force 0")); return; } GMCWoForce = bForce; ForceGuests(); };
		WorldOptions.OnDefaultGameMode = [ForceGuests](int32 Mode) { if (!MCOwnServer::IsPaper()) { MCOwnServer::Call(FString::Printf(TEXT("@mode %d"), Mode)); return; } GMCWoDefaults.Add(GMCMenuJoinFolder, Mode); GMCWoCommands.Add(FString(TEXT("defaultgamemode ")) + MCWO_ModeName(Mode)); ForceGuests(); };
		WorldOptions.OnPersonalGameMode = [this](int32 Mode) { if (!MCOwnServer::IsPaper()) { MCOwnServer::Call(FString::Printf(TEXT("@ownmode %d"), Mode)); return; } if (Conn) GMCWoCommands.Add(FString::Printf(TEXT("gamemode %s %s"), MCWO_ModeName(Mode), *Conn->GetUsername())); };
		WorldOptions.OnApplied = []() // one task, so that the commands arrive in the order of applyChanges
		{
			if (!GMCWoCommands.Num()) return;
			AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Run = MoveTemp(GMCWoCommands)]() { for (const FString& C : Run) MCLocalConsole(MCOwnWorldPort() + 1, "test", FTCHARToUTF8(*C).Get()); });
			GMCWoCommands.Reset();
		};
		// setGuestCommandAccess: guests get GAMEMASTER (level 2). Paper's console can only make somebody a full operator, so there the row stays inactive.
		WorldOptions.OnGuestAccess = [](bool bAccess) { if (!MCOwnServer::IsPaper()) MCOwnServer::Call(bAccess ? TEXT("@guests 1") : TEXT("@guests 0")); };
	}
	if (K == EKind::GameRules && Conn && PrevKind != EKind::GameRules)
	{
		// WOS:219
		GameRules.Open(true);
		// initContent sends ServerboundClientCommandPacket(REQUEST_GAMERULE_VALUES) (IWGS:44); the body is the action
		// ordinal 2 (MCGameRulePackets.h:27-30), packet id GMC_CLIENT_COMMAND_PACKET (GameProtocols.java:75).
		FMCWriter GRq;
		MCGameRules_Request(GRq);
		Conn->SendPlayPacket(GMC_CLIENT_COMMAND_PACKET, GRq.Data);
		// onDone (IWGS:48-56): ServerboundSetGameRulePacket with the changed entries, only when any changed; then
		// closeAndApplyChanges (AGRS:121-123) -> exitCallback.accept(gameRules) = setScreen(worldOptionsScreen) (WOS:219).
		GameRules.OnDone = [this](const TMap<FString, FString>& Changed)
		{
			if (Changed.Num() && Conn)
			{
				FMCWriter GW; // ServerboundSetGameRulePacket body (MCGameRulePackets.h:23-25), id GameProtocols.java:127
				MCGameRules_Write(GW, Changed);
				Conn->SendPlayPacket(GMC_SET_GAME_RULE_PACKET, GW.Data);
			}
			Open(EKind::WorldOptions);
		};
		// onClose (IWGS:66-78): with pending changes a ConfirmScreen asks first (title/message IWGS:74) — confirmed ->
		// closeAndDiscardChanges (AGRS:117-119) -> exitCallback.accept(empty) = setScreen(worldOptionsScreen), else
		// setScreen(this) (IWGS:72) keeps the screen instance and its state.
		GameRules.OnCancel = [this]()
		{
			if (GameRules.HasPendingChanges())
			{
				RulesDiscard.Title = MCPlainText(MCLang(TEXT("editGamerule.inGame.discardChanges.title")));    // IWGS:74
				RulesDiscard.Message = MCPlainText(MCLang(TEXT("editGamerule.inGame.discardChanges.message"))); // IWGS:74
				RulesDiscard.Callback = [this](bool bYes)
				{
					if (bYes) Open(EKind::WorldOptions);          // confirmed: closeAndDiscardChanges -> exitCallback (IWGS:69-70)
					else Kind = EKind::GameRules;                 // setScreen(this): the same instance keeps its edits (IWGS:72)
				};
				RulesDiscard.Open(OptGuiW, OptGuiH);              // size + default gui.yes / gui.no labels (ConfirmScreen.java:26)
				Kind = EKind::GameRulesDiscard;                   // setScreen(confirmScreen) (IWGS:68,74)
			}
			else Open(EKind::WorldOptions);                       // no changes: closeAndDiscardChanges directly (IWGS:75-77)
		};
	}
}

void FMCGameScreens::Close() { if (Kind == EKind::Friends) GMCMenuFriends.Leave(); Kind = EKind::None; GMCDebugOptionsScreen.bOpen = false; GMCEnvAttributeScreen.bOpen = false; } // setScreen(null) (Gui.java:367-372); the debug screens' own flags go with it (their Click Done / Key ESC set bOpen = false the same way)

// Q497: ClientPacketListener.clientLoaded (CPL.java:399), extern-declared in Net/MCConnection.cpp: false initially
// (Java field default); setClientLoaded(false) at handleLogin (:485) and handleRespawn (:1217) re-arm it, and
// notifyPlayerLoaded (:2597-2601) sends ServerboundPlayerLoadedPacket once per level load and sets it true.
bool GMCLevelLoadClientLoaded = false;

// Q199: startWaitingForNewLevel (ClientPacketListener.java:1544-1556): a fresh LevelLoadTracker per level,
// startClientLoad -> WaitingForServer with the 30 s timeout (LLT:22,42-44) :1554
void FMCGameScreens::OpenLevelLoad(const EMCLoadingReason Reason)
{
	LevelLoad.Reason = Reason;
	LevelLoad.bEndPortalEffect = Reason == MCLoadingEndPortal; // the caller sets it for the END_PORTAL pipeline (MCLoadingScreens.h:32-34, LLS:155-160)
	LevelLoad.bHasStatusView = false;  // no ChunkLoadStatusView in P: statusView() null -> the text sits at yCenter - 50 (LLS:99-107)
	LevelLoad.bHasProgress = false;    // hasProgress = serverStage != null (LLT:89-91); P has no server progress
	LevelLoad.SmoothedProgress = 0;    // a new screen starts at 0 (LLS:32)
	if (GMCBootState == EMCBootState::Joining && GMCBootOwnWorld)
	{
		// Q460: the own-world boot hands its LevelLoadingScreen over here at login (MCConnection.cpp:2908 handleLogin) — Java keeps
		// the SAME screen object through the handshake (Minecraft.java:2156-2202), so carry the bar across instead of jumping back.
		LevelLoad.bHasProgress = GMCBootLoadingScreen.bHasProgress;
		LevelLoad.SmoothedProgress = GMCBootLoadingScreen.SmoothedProgress;
	}
	bLevelLoadWaitingServer = true;    // WaitingForServer (LLT:42-44)
	bLevelLoadWaitingChunks = false;
	bLevelLoadSectionReady = false;
	bLevelLoadReady = false;
	LevelLoadTimeoutMs = (int64)(FPlatformTime::Seconds() * 1000.0) + 30000; // timeoutAfter = now + CLIENT_WAIT_TIMEOUT_MS (LLT:22,43)
	Kind = EKind::LevelLoading;        // CPL:1554
}

// Q199: loadingPacketsReceived (LLT:56-60): the first loading packet moves WaitingForServer -> WaitingForPlayerChunk (:130-135).
// Sent by game event 13 LEVEL_CHUNKS_LOAD_START (CPL:1506-1507).
void FMCGameScreens::LevelLoadPacketsReceived()
{
	if (bLevelLoadWaitingServer && Kind == EKind::LevelLoading)
	{
		bLevelLoadWaitingServer = false;
		bLevelLoadWaitingChunks = true; // WaitingForPlayerChunk (LLT:130-135)
	}
}

// Q199: tickClientLoad (CPL:2588-2592) with the tracker's own ticks. playerSectionReady (LLT:93-97, passed to the level
// render state at LevelExtractor.java:229) stands in for P's "first chunks meshed" signal (UMCWorldManager::GetMeshedChunkCount,
// MCWorldManager.h:39, ++MeshedChunks MCWorldManager.cpp:191). WaitingForPlayerChunk.isReady (LLT:119-126): timeout first
// (:120-122), else the camera check `!isOutsideBuildHeight(y) && !spectator && alive ? playerSectionReady : true` (:124-125)
// -> ClientLevelReady(Util.getMillis()) (:115-117). Card override: WaitingForServer also closes at the 30 s cap — Java's
// WaitingForServer.tick is the default and would stay forever (LLT:46-50).
void FMCGameScreens::TickLevelLoad(const double NowMs)
{
	if (Kind != EKind::LevelLoading) return;
	// Q460: the LevelLoadingScreen.tick easing (LLS:82) for the carried own-world boot bar: serverProgress is 1.0 once the server
	// logged "Done (" (LevelLoadProgressTracker.java:54-64). bHasProgress is only ever true via the OpenLevelLoad handover above.
	if (LevelLoad.bHasProgress) LevelLoad.Tick(1.0F);
	if (!bLevelLoadSectionReady && Conn && Conn->GetWorld())
	{
		if (const UMCWorldManager* WM = Conn->GetWorld()->GetSubsystem<UMCWorldManager>(); WM && WM->GetMeshedChunkCount() > 0)
			bLevelLoadSectionReady = true; // playerSectionReady.set(true) (LLT:96)
	}
	if (!bLevelLoadReady)
	{
		if (bLevelLoadWaitingServer)
		{
			if (NowMs > (double)LevelLoadTimeoutMs) bLevelLoadReady = true; // card: the screen closes on its own after 30 s, never stays
		}
		else if (bLevelLoadWaitingChunks)
		{
			if (NowMs > (double)LevelLoadTimeoutMs) bLevelLoadReady = true;                       // now > timeoutAfter -> ready (LLT:120-122)
			else
			{
				const bool bOutside = GMCPlayer.Pos.Y < -64.0 || GMCPlayer.Pos.Y >= 320.0;        // level.isOutsideBuildHeight(cameraPos.getY()) (LLT:124)
				const bool bChecked = !bOutside && !GMCPlayer.bSpectator && !GMCPlayer.bDead;     // !player.isSpectator() && player.isAlive() (LLT:124-125)
				if (!bChecked || bLevelLoadSectionReady) bLevelLoadReady = true;                  // the ternary's true branch: ready without the section (LLT:124-125)
			}
		}
		if (bLevelLoadReady) LevelLoadReadyAtMs = (int64)NowMs; // ClientLevelReady(Util.getMillis()) (LLT:116)
	}
	// isLevelReady (LLT:52-54) with LEVEL_LOAD_CLOSE_DELAY_MS = 500 (LLT:23): the screen closes (CPL:2588-2592 nulls the tracker).
	if (MCLevelLoad_IsLevelReady(bLevelLoadReady, LevelLoadReadyAtMs, 500, (int64)NowMs))
	{
		// notifyPlayerLoaded (CPL:2597-2601): if (!hasClientLoaded()) send ServerboundPlayerLoadedPacket, then
		// setClientLoaded(true). Runs at login and again after a respawn (handleRespawn :1217 re-arms the flag).
		if (!GMCLevelLoadClientLoaded && Conn && !MCEnter_Waits()) { Conn->SendPlayerLoaded(); GMCLevelLoadClientLoaded = true; }
		Kind = EKind::None; if (Conn) MCEnter_Arrive(*Conn, GMCPlayer.Pos, GMCPlayer.Pos.Y + 1.62);
		// Q458 (4): onClose says narrator.ready_to_play (LevelLoadingScreen.java:183-185; READY_TO_PLAY_TEXT :28)
		GMCNarrator.SaySystemNow(MCLang(TEXT("narrator.ready_to_play")));
	}
}

// onGameRuleValuesUpdated (IWGS:88-107): the clientbound values feed the screen only while it is the open one;
// Values itself applies the first packet only (MCGameRulesScreen.cpp:196-220 bWaitingServer guard, IWGS:89-90).
void FMCGameScreens::GameRulesValues(const TMap<FString, FString>& FromServer)
{
	if (Kind == EKind::GameRules) GameRules.Values(FromServer);
}

// The P keybind (Gui.java:392-397 keyOtherPlayers): no background screen, onClose -> setScreen(null).
void FMCGameScreens::OpenSocial()
{
	// The social interactions tutorial toast (Gui.java:353-365 addSocialInteractionsToast) is added once by the game
	// tick on the first server join (Minecraft.java:1957-1960, AMCUnrealPlayerController.cpp TickMcGame); the P key
	// only hides it here, Gui.java:393-396 (hide() + socialInteractionsToast = null). The controller only calls this
	// when Connection != null (MCUnrealPlayerController.cpp:1750-1751), the multiplayer branch of Gui.java:389-392.
	if (GMCHud.Toasts.SocialToastLive) GMCHud.Toasts.HideSocialInteractionsToast();
	MCDScreenOpenSocial(*this, EKind::None);
}

// ServerboundSetStructureBlockPacket (SSB.write :93-127), sent on Done/Save/Load/Detect with the screen's UpdateType (SBES:78-82,106-174); id GameProtocols.java:129.
void FMCGameScreens::SendStructure(int32 U)
{
	if (U < 0 || !Conn) return;
	FMCWriter W;
	FMCStructureBlockScreen::Write(W, FIntVector(StructureScreen.BlockX, StructureScreen.BlockY, StructureScreen.BlockZ), (EMCStructureUpdate)U,
		StructureScreen.Mode, StructureScreen.NameEdit.Value,
		FIntVector(StructureScreen.OffsetX, StructureScreen.OffsetY, StructureScreen.OffsetZ),
		FIntVector(StructureScreen.SizeX, StructureScreen.SizeY, StructureScreen.SizeZ),
		StructureScreen.Mirror, StructureScreen.Rotation, StructureScreen.DataEdit.Value,
		StructureScreen.bIgnoreEntities, StructureScreen.bStrict, StructureScreen.bShowAir, StructureScreen.bShowBoundingBox,
		StructureScreen.Integrity, StructureScreen.Seed);
	Conn->SendPlayPacket(0x3C, W.Data); // SET_STRUCTURE_BLOCK (GameProtocols.java:129)
}

// Jigsaw buttons (JBES.onDone :51-54, Generate :154-157): mask 1 = set-jigsaw packet, 2 = generate packet.
void FMCGameScreens::SendJigsaw(int32 Mask)
{
	const FIntVector Pos(JigsawScreen.BlockX, JigsawScreen.BlockY, JigsawScreen.BlockZ);
	if (Mask & 1 && Conn)
	{
		// ServerboundSetJigsawBlockPacket.write (SJB:55-64), id GameProtocols.java:128 SET_JIGSAW_BLOCK
		FMCWriter W;
		FMCJigsawBlockScreen::WriteSet(W, Pos, JigsawScreen.NameEdit.Value, JigsawScreen.TargetEdit.Value, JigsawScreen.PoolEdit.Value,
			JigsawScreen.FinalStateEdit.Value, JigsawScreen.Joint, JigsawScreen.SelectionPriority, JigsawScreen.PlacementPriority);
		Conn->SendPlayPacket(0x3B, W.Data);
	}
	if (Mask & 2 && Conn)
	{
		// ServerboundJigsawGeneratePacket.write (SJG:29-33), id GameProtocols.java:96 JIGSAW_GENERATE
		FMCWriter W;
		FMCJigsawBlockScreen::WriteGenerate(W, Pos, JigsawScreen.Levels, JigsawScreen.bKeepJigsaws);
		Conn->SendPlayPacket(0x1B, W.Data);
	}
}

// Q416: the focused widget payload of the test screens' Tab/arrow focus nav (Screen.java:144-162); open resets it to the initial focus.
static int32 GMCTestBlockNavFocus = (int32)FMCTestBlockScreen::EHit::MessageBox;       // setInitialFocus(messageEdit) (TBES:52-58)
static int32 GMCTestInstanceNavFocus = (int32)FMCTestInstanceBlockScreen::EHit::IdBox; // idEdit is the first widget and takes the initial focus (TIBES:63; Screen.java:175-183)

// Q200: openTestBlock — the screen takes position, mode and message from the block entity (TBES:27-32; TBE.loadAdditional :40-44).
void FMCGameScreens::OpenTestBlock(const FNbtTag& Nbt, const FIntVector& Pos)
{
	TestBlockScreen = FMCTestBlockScreen::Open(Nbt, Pos); // Open returns by value, as the structure screen's does (MCUnrealPlayerController.cpp:3194)
	bTestBlockOpen = true;
	GMCTestBlockNavFocus = (int32)FMCTestBlockScreen::EHit::MessageBox; // Q416: the new screen's initial focus is messageEdit (TBES:52-58)
	Kind = EKind::TestBlock;                              // TestBlock.java:69-70
}

void FMCGameScreens::OpenMinecartCommand(UMCConnection* C, int32 Eid)
{
	const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; if (!E) return;
	const FMCMetaValue* Cmd = E->Metadata.Find(MCKey::MinecartCommandBlock::DATA_ID_COMMAND_NAME); const FMCMetaValue* Last = E->Metadata.Find(MCKey::MinecartCommandBlock::DATA_ID_LAST_OUTPUT); // MinecartCommandBlock.java:101-112
	CommandBlock.Conn = C; CommandBlock.OpenMinecart(Eid, Cmd ? Cmd->Str : FString(), Last && Last->Rich ? MCTextString(*Last->Rich) : FString());
	Kind = EKind::CommandBlock;
}

// Q200: openTestInstanceBlock + init: updateTestInfo(true) sends INIT with the current edits (TIBES:111,163-164), then the invalid-id note.
void FMCGameScreens::OpenTestInstance(const FNbtTag& Nbt, const FIntVector& Pos)
{
	TestInstanceScreen = FMCTestInstanceBlockScreen::Open(Nbt, Pos, MCHud_Text); // TIBE.loadAdditional (:159-163) + TIBES.init values (:50-112)
	bTestInstanceOpen = true;
	GMCTestInstanceNavFocus = (int32)FMCTestInstanceBlockScreen::EHit::IdBox; // Q416: the new screen's initial focus is idEdit, the first widget (TIBES:63)
	TestInstanceScreen.Focus = (int32)FMCTestInstanceBlockScreen::EHit::IdBox; TestInstanceScreen.SyncFocus(); // setInitialFocus gives the focus to idEdit, the first child (Screen.java:175-183; TIBES:55-63)
	TestInstanceId = TestInstanceScreen.IdEdit.Value;     // the responder baseline: a change sends QUERY (TIBES:62,163-170)
	Kind = EKind::TestInstance;                           // TestInstanceBlock.java:35-36
	SendTestInstance((int32)EMCTestInstanceAction::Init); // updateTestInfo(true) -> sendToServer(INIT) (TIBES:111,164)
	TestInstanceScreen.UpdateTestInfo();                  // the red invalid-id note when the id does not parse (TIBES:165-167)
}

// Done (TBES:76-80): ServerboundSetTestBlockPacket with the mode and the MessageEdit value; id GameProtocols.java:130.
void FMCGameScreens::SendTestBlock()
{
	if (!Conn) return;
	FMCWriter W;
	FMCTestBlockScreen::Write(W, FIntVector(TestBlockScreen.BlockX, TestBlockScreen.BlockY, TestBlockScreen.BlockZ), TestBlockScreen.Mode, TestBlockScreen.MessageEdit.Value);
	Conn->SendPlayPacket(MCPacketServerboundSetTestBlock, W.Data);
}

// sendToServer (TIBES:177-186): pos, action, the optional test id (Identifier.tryParse of IdEdit), the parseSize of the three
// edits, the rotation cycle value and !includeEntities; id GameProtocols.java:134.
void FMCGameScreens::SendTestInstance(int32 Action)
{
	if (!Conn) return;
	FMCWriter W;
	FMCTestInstanceBlockScreen::WriteAction(W, FIntVector(TestInstanceScreen.BlockX, TestInstanceScreen.BlockY, TestInstanceScreen.BlockZ),
		(EMCTestInstanceAction)Action, TestInstanceScreen.IdValid(), TestInstanceScreen.IdEdit.Value,
		FMCTestInstanceBlockScreen::ParseSize(TestInstanceScreen.SizeXEdit.Value), FMCTestInstanceBlockScreen::ParseSize(TestInstanceScreen.SizeYEdit.Value),
		FMCTestInstanceBlockScreen::ParseSize(TestInstanceScreen.SizeZEdit.Value), TestInstanceScreen.Rotation, !TestInstanceScreen.bIncludeEntities);
	Conn->SendPlayPacket(MCPacketServerboundTestInstanceBlockAction, W.Data);
}

// handleTestInstanceBlockStatus (c264 ClientPacketListener.java:2326-2331): only while the test instance screen is open.
void FMCGameScreens::TestInstanceStatus(const FMCRichText& Status, bool bHasSize, int32 SX, int32 SY, int32 SZ)
{
	if (Kind != EKind::TestInstance || !bTestInstanceOpen) return; // screen() instanceof TestInstanceBlockEditScreen (:2328)
	TestInstanceScreen.SetStatus(Status, bHasSize, SX, SY, SZ);    // setStatus (TIBES:188-201): the error prefix + the status; a present size updates the edits (:132-136)
}

static bool GMCLeaveNow = false; static FVector2D GMCLeaveAt = FVector2D::ZeroVector;
extern bool GMCPauseSilent; // MCUnrealPlayerController.cpp: F3 + Escape
void FMCGameScreens::Draw(FMCGuiList& L, int32 W, int32 H, double Mx, double My)
{
	const double NowMs = FPlatformTime::Seconds() * 1000.0;
	if (Conn && !GMCLevelLoadClientLoaded && !MCEnter_Waits() /* until then the server lets nothing hurt the player */ && Kind != EKind::LevelLoading && GMCPlayer.bValid && !bDisconnected) if (const UWorld* Lw = Conn->GetWorld()) if (const UMCWorldManager* Lm = Lw->GetSubsystem<UMCWorldManager>(); Lm && Lm->GetMeshedChunkCount() > 0) { Conn->SendPlayerLoaded(); GMCLevelLoadClientLoaded = true; } // a portal shows no loading screen: the server hears of it as soon as the first land is there
	SyncOpFocus();
	OptGuiW = W; OptGuiH = H; LastMx = Mx; LastMy = My; // gui size + mouse for the Click/Wheel/Drag routing of every screen (Screen.java:127-131 mouse events are gui-scaled)
	MCWo_TickGuests(Conn);
	if (GMCPauseSilent && Kind == EKind::None && !bDisconnected) L.Centered(MCPlainText(MCLang(TEXT("menu.paused"))), W / 2, 10, -1); // PauseScreen(false) (PauseScreen.java:63, :89-97): only its title
	if (bDisconnected)
	{
		if (Kind == EKind::Friends) Close(); // the overlay must not stay behind for the title screen
		// there is no level any more: the menu picture (the title screen's panorama), blur and menu background (Screen.java:446-456)
		const int32 OutFrom = L.Ops.Num(); const float Out = MCEnter_Out(); ON_SCOPE_EXIT { MCEnter_Fade(L, OutFrom, Out); }; // the way out goes on under the leave screen, which comes over it slowly
		MCPanorama_Draw(L, W, H); L.MenuBackground(W, H, false);
		if (Disconnect.bLeaving)
		{
			// Q458: disconnectFromWorld (Minecraft.java:2212-2232). The own world waits for the bundled server to save and stop
			// (halt + the waitForServer render loop, :2280-2288); the card asks at least one DRAWN frame of the leave screen,
			// so frame 1 draws it and the target screen comes from frame 2 on (once the port is free for the own world).
			++Disconnect.LeaveFrames;
			const bool bLocal = Disconnect.bLeavingLocal;
			if (Disconnect.LeaveFrames >= 2 && Out >= 1.0f && (!bLocal || !MCMenu_OwnServerRunning())) // the port frees once the server has saved and ended (MCMainMenu.cpp:2116 pattern)
			{
				Disconnect.bLeaving = false; bDisconnected = false;
				GMCBootState = EMCBootState::Menu;
				GMCMenuScreen = Disconnect.bBackToServerList ? EMCMenuScreen::ServerList : EMCMenuScreen::Title; // :2226-2231 title screen /
			}
			else if (bLocal) GMCLeaveSavingScreen.Draw(L, W, H);   // GenericMessageScreen(Gui.SAVING_LEVEL) (:2236)
			else GMCLeaveProgressScreen.Draw(L, W, H, false);     // :2244, :2278
			return;
		}
		Disconnect.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); return;
	} // DisconnectedScreen replaces the screen on connection loss (ClientCommonPacketListenerImpl.java:382-383)
	if (Kind == EKind::None && MCEnter_Hides()) // the rest of the loading screen melts away over the arrival
	{
		if (const float Bk = MCEnter_Back(); Bk > 0.0f) { const int32 N0 = L.Ops.Num(); LevelLoad.DrawBackground(L, W, H); MCEnter_Fade(L, N0, Bk); }
		if (const float Tx = MCEnter_Text(); Tx > 0.0f) { const int32 N0 = L.Ops.Num(); LevelLoad.Draw(L, W, H); MCEnter_Fade(L, N0, Tx); }
	}
	switch (Kind)
	{
	case EKind::Pause:
		if (MCEnter_Leaving()) { if (const float Pa = MCEnter_Pause(); Pa > 0.0f) { const int32 N0 = L.Ops.Num(); Pause.Layout(W, H); Pause.Draw(L, W, H, -1, -1, NowMs, [](const FString& Key2) { return MCLang(*Key2); }); MCEnter_Fade(L, N0, Pa); } if (MCEnter_Left()) { Pause.bKeyboardNav = true; GMCLeaveNow = true; Click(GMCLeaveAt.X, GMCLeaveAt.Y, 0, false); GMCLeaveNow = false; } break; } // the way out plays, then the button does its work
		Pause.Layout(W, H); // createPauseMenu (PauseScreen.java:99-175)
		Pause.Draw(L, W, H, (int32)Mx, (int32)My, NowMs, [](const FString& Key2) { return MCLang(*Key2); });
		if (GMCOptions.Get(TEXT("musicToast")) != 0.0 && GMCOptions.Get(TEXT("soundCategory_music")) * GMCOptions.Get(TEXT("soundCategory_master")) > 0.0) GMCHud.Toasts.DrawNowPlaying(L, true); // rendersNowPlayingToast (PauseScreen.java:238-241)
		break;
	case EKind::Stats:
		Stats.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // extractRenderState (StatsScreen.java:150-153)
		break;
	case EKind::InBed:
		GMCHud.Chat.DrawScreen(L, W, H, NowMs); // InBedChatScreen is a ChatScreen: the input line and the full chat (ChatScreen.java:280-285)
		InBed.Layout(W, H); // init (InBedChatScreen.java:19-22)
		InBed.Draw(L, (int32)Mx, (int32)My, NowMs); // the widget over the chat (Screen.extractRenderState :127-131)
		break;
	case EKind::Options:
		if (!Options.DrawsOwnBackground()) L.MenuBackground(W, H); // Screen.renderBackground: blur + menu background (Screen.java:446-456), as the pause screen's extractBackground (PS:221-230); the Q194/Q195 screens draw their own (MCOptionsExtra.cpp:322,414; WinScreen extractBackground :287-297)
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds)
		{
			KeyBinds.Layout(W, H); // repositionElements + refreshEntries (KeyBindsScreen.java:53-60)
			KeyBinds.Draw(L, (int32)Mx, (int32)My, NowMs); // title + list (:30) + Reset/Done footer (:38-50) (KeyBindsScreen.java)
		}
		else Options.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // OptionsScreen.renderWithTooltip / OptionsSubScreen (:27-53)
		break;
	case EKind::Social:
		Social.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // SocialInteractionsScreen.renderWithTooltip (SIS:269-278)
		break;
	case EKind::DebugOptions:
		GMCDebugOptionsScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // the screen's render (MCDebugOptionsScreen.cpp:373-500): extractBlurredBackground (DOSC:81-84) — the debug overlay keeps drawing behind, then blur + menu background
		break;
	case EKind::EnvAttributes:
		GMCEnvAttributeScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // the screen's render: extractBlurredBackground (DEAOSS:78-81) — the debug overlay keeps drawing behind, then blur + menu background
		break;
	case EKind::WorldOptions:
		WorldOptions.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // WorldOptionsScreen.renderWithTooltip (WOS:176-183), its own background included
		break;
	case EKind::GameRules:
		// onGamemasterPermissionChanged (IWGS:117-123): without gamemaster permission (PermLevel >= 2,
		// PermissionLevel.java:11-15) the screen closes to the exitCallback screen (WOS:219). The controller has no
		// permission hook, so poll Conn->PermLevel (set by ClientboundEntityEvent, MCConnection.cpp:3084) each frame.
		if (Conn && Conn->PermLevel < 2) { Open(EKind::WorldOptions); break; }
		GameRules.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // the rules list render (MCGameRulesScreen.cpp:442-498); the screen draws its own menu background (:446)
		break;
	case EKind::GameRulesDiscard:
		RulesDiscard.GuiW = W; RulesDiscard.GuiH = H; RulesDiscard.Draw(L, (int32)Mx, (int32)My, NowMs); // ConfirmScreen.renderWithTooltip (ConfirmScreen.java:45-62)
		break;
	case EKind::ConfirmLink:
		if (PopupPage.bOpen) { PopupPage.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); break; }
		if (LinkPage.bOpen) { LinkPage.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); break; }
		LinkScreen.GuiW = W; LinkScreen.GuiH = H; LinkScreen.Draw(L, (int32)Mx, (int32)My, NowMs); // ConfirmLinkScreen over ConfirmScreen.renderWithTooltip (ConfirmLinkScreen.java:53-68; ConfirmScreen.java:45-62)
		break;
	case EKind::ConfirmCommand:
		CmdConfirm.GuiW = W; CmdConfirm.GuiH = H; CmdConfirm.Draw(L, (int32)Mx, (int32)My, NowMs); // the sendUnattendedCommand ConfirmScreen (ClientPacketListener.java:2519-2538; ConfirmScreen.java:45-62)
		break;
	case EKind::Restrictions:
		Restrictions.GuiW = W; Restrictions.GuiH = H; Restrictions.Draw(L, (int32)Mx, (int32)My, NowMs); // RestrictionsScreen, its own background included
		break;
	case EKind::Friends:
		if (FriendsClosed()) { if (Kind != EKind::None) Draw(L, W, H, Mx, My); return; }
		if (!GMCMenuFriends.CoversBackground()) // extractBackground: the screen below without a mouse, then the blur (FriendsOverlayScreen.java:176-191)
		{
			if (FriendsPrevKind == EKind::Pause) { Pause.Layout(W, H); Pause.Draw(L, W, H, -1, -1, NowMs, [](const FString& Key2) { return MCLang(*Key2); }); L.Blur(W, H); }
			else L.MenuBackground(W, H);
		}
		GMCMenuFriends.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::CommandBlock:
		CommandBlock.GuiW = W; CommandBlock.GuiH = H; CommandBlock.Draw(L, NowMs, (int32)Mx, (int32)My); // AbstractCommandBlockEditScreen.extractRenderState (ACE:153-166)
		break;
	case EKind::Structure:
		if (bStructureOpen) StructureScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // StructureBlockEditScreen.renderWithTooltip (SBES:228-235)
		break;
	case EKind::Jigsaw:
		if (bJigsawOpen) JigsawScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // JigsawBlockEditScreen.renderWithTooltip (JBES:165-172)
		break;
	case EKind::TestBlock:
		if (bTestBlockOpen) TestBlockScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // TestBlockEditScreen.renderWithTooltip (TBES.extractRenderState :61-69)
		break;
	case EKind::TestInstance:
		if (bTestInstanceOpen) TestInstanceScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // TIBES.extractRenderState :153-161
		break;
	case EKind::Dialog:
		if (!bDialogNeedsOpen && (Dialog.GuiW != W || Dialog.GuiH != H)) Dialog.Resize(W, H); // DialogScreen.repositionElements: the widgets stay, with what was typed and chosen
		if (bDialogNeedsOpen) { bDialogNeedsOpen = false; Dialog.Open(L, W, H); } // init needs the FMCGuiList to measure (MCDialogLayout.cpp:49-55) — deferred from ShowDialog to here
		if (Dialog.bShowWarning)
		{
			// the warning IS the open screen; the dialog under it is only its returnScreen and is not drawn
			// (DialogScreen.java:135,232-263). Open is idempotent so the geometry follows the window size.
			Warning.Open(W, H, false); // yes label = CommonComponents.disconnectButtonLabel(isLocalServer) (DialogScreen.java:250); P is never an integrated server
			Warning.Draw(L, (int32)Mx, (int32)My, NowMs);
		}
		else Dialog.Draw(L, (int32)Mx, (int32)My, NowMs); // DialogScreen.renderWithTooltip (DialogScreen.java:94-101)
		break;
	case EKind::Waiting:
		Waiting.GuiW = W; Waiting.GuiH = H; Waiting.Draw(L, (int32)Mx, (int32)My, NowMs); // WaitingForResponseScreen.renderWithTooltip (WFR:22-37); tick runs in MCTickCombat
		break;
	case EKind::Win:
		Win.Draw((double)W, (double)H, L); // WinScreen.extractBackground (:287-297) + extractRenderState (:246-280); tick runs in MCTickCombat
		break;
	case EKind::LevelLoading:
		// Q199: tickClientLoad runs from the draw (CPL:2588-2592 ticks every tick); the background is extractBackground
		// (LLS:150-167: nether portal / end portal / panorama+blur+menu by Reason) and the render extractRenderState (LLS:89-113).
		TickLevelLoad(NowMs);
		if (const float Bk = MCEnter_Back(); Bk > 0.0f || !MCEnter_Hides()) { const int32 N0 = L.Ops.Num(); LevelLoad.DrawBackground(L, W, H); if (MCEnter_Hides()) MCEnter_Fade(L, N0, Bk); } // the menu melts into the way in
		LevelLoad.Draw(L, W, H);
		break;
	default: break;
	}
}

bool FMCGameScreens::Click(double Mx, double My, int32 Button, bool bShift)
{
	FMCPressSound PressSound(Button == 0);
	if (Kind == EKind::Options)
	{
		// The KeyBinds page is its own screen: mouseClicked takes the pressed mouse button for binding (KeyBindsScreen.java:76-85).
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds)
		{
			const int32 RowX = OptGuiW / 2 - (150 + 8 + 150) / 2, FooterY = OptGuiH - 33 + (33 - 20) / 2; // footer layout (KeyBindsScreen.java:39-49)
			const bool bDone = Mx >= RowX + 158 && Mx < RowX + 308 && My >= FooterY && My < FooterY + 20; // Done button (KeyBindsScreen.java:44-48)
			const bool bHit = KeyBinds.Click(Mx, My, Button);
			if (bHit && bDone) Options.Open(FMCOptionsScreens::EPage::Controls); // onClose -> setScreen(lastScreen) = the Controls screen (KeyBindsScreen.java:44-48)
			return bHit;
		}
		if (Button != 0) return false; // AbstractWidget.isValidClickButton (:149-151)
		const FMCOptionsScreens::EPage PrevPage = Options.Page;
		const int32 Dx = (OptGuiW - 200) / 2, Dy = OptGuiH - 26; // Done: x = (int)(0.5 * (GuiW - 200)), y = GuiH - 26 (OptionsScreen.java:79; OptionsSubScreen.java:51-53)
		const bool bDone = Mx >= Dx && Mx < Dx + 200 && My >= Dy && My < Dy + 20;
		const bool bHit = Options.Click((int32)Mx, (int32)My);
		if (bHit && bDone && PrevPage == FMCOptionsScreens::EPage::Main)
		{
			// OptionsScreen.onClose -> setScreen(lastScreen) = the pause screen (OptionsScreen.java:90-92); save options.txt and apply the values.
			Open(EKind::Pause);
			GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
			MCApplyMcOptions();
		}
		return bHit;
	}
	if (Button != 0) return false; // only the left button is routed here (Screen.mouseClicked)
	if (bDisconnected)
	{
		if (Disconnect.bLeaving) return false; // Q458: the leave screen (GenericMessageScreen / ProgressScreen) has no widgets (GMS:8-44 Click false, PS:54-69)
		if (const int32 Id = Disconnect.ReconfigSince < 0 ? Disconnect.ClickId(Mx, My) : -1; Id == 1) { OpenLinkConfirm(Disconnect.BugReportLink); return true; } else if (Id == 2) { FPlatformProcess::ExploreFolder(*Disconnect.ReportDir); return true; }
		const bool bHit = Disconnect.Click(Mx, My); // the back button (DisconnectedScreen.java:58)
		if (bHit) { GMCLanShare.Stop(); if (Disconnect.ReconfigSince >= 0 && Conn) Conn->Disconnect(TEXT("left while reconfiguring")); Disconnect.ReconfigSince = -1; bDisconnected = false; GMCBootState = EMCBootState::Menu; if (Disconnect.bBackToServerList) GMCMenuScreen = EMCMenuScreen::ServerList; } // toMenu: the level is already gone (DS:58-60); Q389: leave-world stops the LAN share (IntegratedServer.stopServer -> teardownPublishedState, IntegratedServer.java:412-415,377-381); Q458 item (3): serverData != null -> JoinMultiplayerScreen (CCPLI.java:378-380)
		return bHit;
	}
	switch (Kind)
	{
	case EKind::Pause:
	{
		if (MCEnter_Leaving()) return true;
		const bool bByKey = Pause.bKeyboardNav; // the key path has played the sound (MCUnrealPlayerController.cpp)
		const int32 A = Pause.Click(Mx, My); if (bByKey) PressSound.bDone = true; else if (A != (int32)EMCPauseAction::None) MCUi_Click(); // AbstractWidget.mouseClicked: playDownSound
		if (A == (int32)EMCPauseAction::ReturnToGame) Close();                                                          // PS:103-106 setScreen(null) + grabMouse
		else if (A == (int32)EMCPauseAction::Advancements) { Close(); GMCHud.OpenAdvancements(); GMCHud.bAdvOpen = true; bAdvFromPause = true; } // PS:107,247-249 openScreenButton ->
		else if (A == (int32)EMCPauseAction::Stats) { Close(); Open(EKind::Stats); }                                     // PS:108 PS:108
		else if (A == (int32)EMCPauseAction::Disconnect)
		{
			if (GMCReportUi.AskDraft(true, true, [this, Mx, My] { Open(EKind::Pause); Pause.bKeyboardNav = true; Click(Mx, My, 0, false); }, [this] { Open(EKind::Pause); })) { MCDScreenOpenSocial(*this, EKind::Pause); return true; } // the draft is gone when the click comes again
			if (!GMCLeaveNow && Conn && MCEnter_Leave(*Conn, Conn->JoinGameSpawnDimension)) { GMCLeaveAt = FVector2D(Mx, My); return true; }
			Close();
			// PS:156-171 disconnectFromWorld(ClientLevel.DEFAULT_QUIT_MESSAGE) (Minecraft.java:2212-2217); DEFAULT_QUIT_MESSAGE = translatable("multiplayer.status.quitting") (ClientLevel.java:152)
			GMCWoForce = true; GMCWoDefaults.Reset(); // they belong to the IntegratedServer that ends here
			GMCLanShare.Stop(); // Q389: leave-world stops the LAN share (IntegratedServer.stopServer -> teardownPublishedState, IntegratedServer.java:412-415,377-381)
			// Q458: the leave screen takes the place of the screen (:2219-2223): own world GenericMessageScreen menu.savingLevel (:2236), remote ProgressScreen (:2244)
			Disconnect.bLeaving = true; Disconnect.LeaveFrames = 0;
			Disconnect.bLeavingLocal = GMCServerPacks.ServerKey == MCOwnWorldKey() && MCMenu_OwnServerRunning(); // :2213 isLocalServer
			Disconnect.Title = MCPlainText(MCLang(TEXT("menu.savingLevel")));        // Gui.SAVING_LEVEL (:2236)
			Disconnect.bBackToServerList = GMCServerPacks.ServerKey != MCOwnWorldKey();                // CCPLI.java:378-380 serverData != null -> JoinMultiplayerScreen(title)
			Disconnect.BackKey = Disconnect.bBackToServerList ? TEXT("gui.toMenu") : TEXT("gui.toTitle"); // DS:14,32 TO_SERVER_LIST / DS:15,60 TO_TITLE
			bDisconnected = true; // the leave screen replaces the screen; also keeps the controller's disconnect.lost drop (MCUnrealPlayerController.cpp:1240) away
			if (Conn) Conn->Disconnect(MCLang(TEXT("multiplayer.status.quitting"))); // level.disconnect(message) (:2216)
			if (Disconnect.bLeavingLocal) MCMenu_StopOwnServer(); // server.halt(false) saves and ends the server (:2280); only one that this game started
			// GMCBootState stays Playing while the leave screen draws; Draw finishes the drop to the title / server list.
		}
		else if (A == (int32)EMCPauseAction::Options) { Close(); Open(EKind::Options); } // PS:152 openScreenButton(OPTIONS, ()
		else if (A == (int32)EMCPauseAction::PlayerReporting) { Close(); MCDScreenOpenSocial(*this, EKind::Pause); }  // PS:118-124 PS:118-124
		else if (A == (int32)EMCPauseAction::WorldOptions) { Close(); Open(EKind::WorldOptions); }                    // PS:153 openScreenButton(WORLD_OPTIONS, ()
		else if (A == (int32)EMCPauseAction::Friends) { GMCMenuFriends.OnClose = []() { GMCMenuFriends.bOpen = false; GMCGameScreens.FriendsClosed(); }; GMCMenuFriends.Open(); } // PS:110-116 confirmFriendsListEnabled -> FriendsOverlayScreen over this screen
		else if (A == (int32)EMCPauseAction::ReportBugs) OpenLinkTrusted(MCLinks::SnapshotBugs, false);     // PS:131-135 ConfirmLinkScreen.confirmLink(this, SNAPSHOT_BUGS_FEEDBACK), trusted true
		else if (A == (int32)EMCPauseAction::SendFeedback) OpenLinkTrusted(MCLinks::ReleaseFeedback, false); // PS:138-146, a stable version
		return A != (int32)EMCPauseAction::None;
	}
	case EKind::Stats:
	{
		const bool bHit = Stats.Click(Mx, My); // tabs, sort, scrollbar press, done (StatsScreen.java:85,162-164)
		if (Stats.bClosed) Open(EKind::Pause); // onClose -> setScreen(lastScreen) = the pause screen (StatsScreen.java:162-164)
		return bHit;
	}
	case EKind::InBed:
		return InBed.Click(Mx, My); // leaveBedButton onClick -> sendWakeUp (InBedChatScreen.java:19,30-33)
	case EKind::Social:
		return Social.Click(Mx, My, Button); // SocialInteractionsScreen.mouseClicked (SIS:244-267): tabs, entries, scrollbar
	case EKind::DebugOptions:
	{
		const bool bHit = GMCDebugOptionsScreen.Click(Mx, My, Button); // DebugOptionsScreen.mouseClicked (MCDebugOptionsScreen.cpp:502-566): profile buttons (:91-106), option rows, Done
		if (!GMCDebugOptionsScreen.bOpen) Close(); // Done: onClose has no override -> setScreen(null) (DOSC:75; Screen.java:214-216)
		return bHit;
	}
	case EKind::EnvAttributes:
	{
		const bool bHit = GMCEnvAttributeScreen.Click(Mx, My, Button); // mouseClicked: tab buttons (DEAOSS:65-70), search box (:190), attribute rows (:180-184), layer toggles (:255-257), Done (:71)
		if (!GMCEnvAttributeScreen.bOpen)
		{
			// Done/ESC -> onClose -> setScreen(parent) (DEAOSS:59-61): the screen was opened over this Kind
			// (KeyboardHandler.java KeyboardHandler.java:277
			// re-runs that screen's init, as a fresh setScreen would.
			const EKind Parent = EnvAttrPrevKind;
			Close();
			if (Parent != EKind::None) Open(Parent);
		}
		return bHit;
	}
	case EKind::WorldOptions:
	{
		const bool bHit = WorldOptions.Click((int32)Mx, (int32)My, bShift); if (bHit && !WorldOptions.bScrolling && !WorldOptions.PortFocused()) MCUi_Mark(); // WorldOptionsScreen.mouseClicked (WOS:185-215)
		if (WorldOptions.bClosed) Open(EKind::Pause); // onClose -> setScreen(lastScreen) = the pause screen (WOS:172-174, PS:153 passes this)
		return bHit;
	}
	case EKind::GameRules:
		return GameRules.Click(Mx, My); // mouseClicked (MCGameRulesScreen.cpp:501-551): Done/Cancel/rows/scrollbar; Done and Cancel run the OnDone/OnCancel lambdas set in Open
	case EKind::GameRulesDiscard:
		if (!RulesDiscard.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true; // yes/no buttons (ConfirmScreen.java:71-74); the Callback switches the screen (IWGS:68-77)
	case EKind::Friends: { const bool bHit = GMCMenuFriends.Click(Mx, My, Button); FriendsClosed(); return bHit; }
	case EKind::Restrictions: return Restrictions.Click((int32)Mx, (int32)My);
	case EKind::ConfirmLink:
		if (PopupPage.bOpen) return PopupPage.Click((int32)Mx, (int32)My);
		if (LinkPage.bOpen) return LinkPage.Click((int32)Mx, (int32)My);
		if (!LinkScreen.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true; // open/copy/no buttons (ConfirmLinkScreen.java:62-67); the callbacks open the url on yes and switch back to the screen (Screen.java:366-372)
	case EKind::ConfirmCommand:
		if (!CmdConfirm.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true; // yes/no buttons (ConfirmScreen.java:71-74); the Callback switches the screen (CPL:2525-2530,2541-2557)
	case EKind::CommandBlock:
	{
		// mouseClicked (ACE:196-224): the Done button runs Done() -> ServerboundSetCommandBlock/Minecart packet
		CmdOutBody.Empty();
		CommandBlock.Click(bShift, (int32)Mx, (int32)My, CmdOutBody);
		if (CmdOutBody.Num() && Conn) Conn->SendPlayPacket(CommandBlock.bMinecart ? 0x38 : 0x37, CmdOutBody); // SET_COMMAND_MINECART GameProtocols.java:125, SET_COMMAND_BLOCK :124
		if (!CommandBlock.bOpen) Close(); // onClose -> setScreen(null) (ACE:179-181)
		return true;
	}
	case EKind::Structure:
	{
		const FMCStructureBlockScreen::EHit H = StructureScreen.Hit(OptGuiW, Mx, My); // children in init order (SBES:97-223); mouseClicked routes each
		if (H == FMCStructureBlockScreen::EHit::None) return false;
		if (FMCEditBox* B = StructureScreen.Box(H)) { StructFocus = H; SyncOpFocus(); B->Click(Mx, bShift); return true; } // edit box click (SBES:175-223)
		MCUi_Mark(); StructFocus = H; const int32 U = StructureScreen.Click(H, bShift ? -1 : 1); // Done/Save/Load/Detect -> UpdateType, Cancel -> -1 (SBES:106-174)
		SendStructure(U); // U >= 0 sends ServerboundSetStructureBlockPacket (SSB:93-127)
		if (U >= 0 || H == FMCStructureBlockScreen::EHit::Cancel) { bStructureOpen = false; Close(); } // onDone/onCancel close (SBES:78-93)
		return true;
	}
	case EKind::Jigsaw:
	{
		const FMCJigsawBlockScreen::EHit H = JigsawScreen.Hit(OptGuiW, Mx, My); // children in init order (JBES:96-161)
		if (H == FMCJigsawBlockScreen::EHit::None) return false;
		if (H == FMCJigsawBlockScreen::EHit::Slider) { JigsawFocus = H; JigsawScreen.Slider()->Click(Mx); JigsawScreen.ApplySlider(); return true; } // levels slider (JBES:135-149; AbstractSliderButton.java:96-105)
		if (FMCEditBox* B = JigsawScreen.Box(H)) { JigsawFocus = H; SyncOpFocus(); B->Click(Mx, bShift); return true; } // edit box click (JBES:96-124)
		MCUi_Mark(); JigsawFocus = H; const int32 Mask = JigsawScreen.Click(H); // Done = 1, Generate = 3, others 0 (JBES:51-54,154-157)
		SendJigsaw(Mask);
		if (Mask || H == FMCJigsawBlockScreen::EHit::Cancel) { bJigsawOpen = false; Close(); } // onDone/onCancel close (JBES:51-56,160-162)
		return true;
	}
	case EKind::TestBlock:
	{
		const FMCTestBlockScreen::EHit H = TestBlockScreen.Hit(OptGuiW, Mx, My); // children in addRenderableWidget order (TBES:39-48)
		if (H == FMCTestBlockScreen::EHit::None) return false;
		GMCTestBlockNavFocus = (int32)H; SyncOpFocus();
		if (FMCEditBox* B = TestBlockScreen.Box(H)) { B->Click(Mx, bShift); return true; } // messageEdit click (TBES:36-39)
		MCUi_Mark(); const int32 U = TestBlockScreen.Click(H, bShift ? -1 : 1); // Done = 1, the Mode cycle and Cancel = -1 (TBES:76-89,91-94)
		if (U >= 0) SendTestBlock();              // onDone: ServerboundSetTestBlockPacket (TBES:78)
		if (U >= 0 || H == FMCTestBlockScreen::EHit::Cancel) { bTestBlockOpen = false; Close(); } // onDone/onCancel close (TBES:79,88)
		return true;
	}
	case EKind::TestInstance:
	{
		const FMCTestInstanceBlockScreen::EHit H = TestInstanceScreen.Hit(OptGuiW, Mx, My); // children in addRenderableWidget order (TIBES:63-110)
		if (H == FMCTestInstanceBlockScreen::EHit::None) return false;
		if (FMCEditBox* B = TestInstanceScreen.Box(H)) { GMCTestInstanceNavFocus = (int32)H; TestInstanceScreen.Focus = (int32)H; TestInstanceScreen.SyncFocus(); B->Click(Mx, bShift); return true; } // the edit boxes (TIBES:55-76); the click gives the box the focus (ContainerEventHandler.java:47-51 setFocused), as MCGameScreens.cpp:620 does for the structure screen
		if (H != FMCTestInstanceBlockScreen::EHit::InfoBox && H != FMCTestInstanceBlockScreen::EHit::InfoScroll) MCUi_Mark();
		const int32 Action = TestInstanceScreen.Click(H, bShift ? -1 : 1); // Reset/Save/Export/Run and Done = Set, -1 for the cycles, Cancel and the info widget (TIBES:90-110,172-175,203-205)
		if (Action >= 0) SendTestInstance(Action);  // sendToServer then close (:91-108,173-174)
		if (Action >= 0 || H == FMCTestInstanceBlockScreen::EHit::Cancel) { bTestInstanceOpen = false; Close(); } // setScreen(null) / onClose (:92,96,101,107,174,204)
		return true;
	}
	case EKind::Dialog:
		// the warning overlay takes the clicks; the dialog under it is not clickable (DialogScreen.java:135,232-263)
		if (Dialog.bShowWarning) return Warning.Click((int32)Mx, (int32)My);
		return Dialog.Click((int32)Mx, (int32)My, bShift); // DialogScreen.mouseClicked (DS:103-126)
	case EKind::Waiting:
		return Waiting.Click((int32)Mx, (int32)My); // WaitingForResponseScreen.click (WFR:45-63): the close button once active
	case EKind::Connect:
	{
		// Q199: ConnectScreen cancel (ConnectScreen.java:229-232 onClick): aborted, the channel is cancelled,
		// connection.disconnect(ABORT_CONNECTION), setScreen(parent) = the menu. ABORT_CONNECTION =
		// translatable("connect.aborted") (CS:39). The screen takes every click; Cancel is its only widget (CS:219-233).
		if (MCConnect_CancelButton(OptGuiW, OptGuiH).Hit(Mx, My))
		{
			if (Conn) Conn->Disconnect(MCLang(TEXT("connect.aborted")));
			GMCBootState = EMCBootState::Menu; bJoinFailed = false; // setScreen(parent): the menu is the parent screen, no reason page
			Kind = EKind::None;
		}
		return true;
	}
	default: return false;
	}
}

void FMCGameScreens::Drag(double Mx, double My, double DY)
{
	if (GMCDeathOpen && Kind == EKind::None) { GMCReportUi.Drag(Mx, My, DY); return; } // the question about a draft report lies over the death screen
	if (Kind == EKind::Stats) Stats.Drag(My); // AbstractScrollArea.mouseDragged while scrolling (:38-55); guarded internally by bScrolling
	if (Kind == EKind::Options)
	{
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds) KeyBinds.Drag((int32)Mx, (int32)My, DY); // the KeyBinds list scroll bar (AbstractScrollArea.java:38-55)
		else Options.Drag((int32)Mx, (int32)My, DY); // options list scroll bar / fov slider drag (AbstractScrollArea.java:38-55; AbstractSliderButton.java:139-161)
	}
	if (Kind == EKind::Social) Social.Drag((int32)Mx, (int32)My, DY); // the social list scroll bar while bScrolling (SIS:269-278; AbstractScrollArea.java:38-55)
	if (Kind == EKind::DebugOptions) GMCDebugOptionsScreen.Drag((int32)Mx, (int32)My, DY); // the options list scroll bar drag while bScrolling (MCDebugOptionsScreen.cpp:575-587; AbstractScrollArea.java:38-55)
	if (Kind == EKind::EnvAttributes) GMCEnvAttributeScreen.Drag((int32)Mx, (int32)My, DY); // the attribute/layer list scroll bar drag while bScrolling (MCEnvAttributeScreen.cpp; AbstractScrollArea.java:38-55)
	if (Kind == EKind::GameRules) GameRules.Drag(My, DY); // the rules list scroll bar drag while grabbed (ASA:38-55; MCGameRulesScreen.cpp:638)
	if (Kind == EKind::WorldOptions) WorldOptions.Drag((int32)Mx, (int32)My, DY); // Q406: the world options container scroll bar drag while bScrolling (AbstractScrollArea.java:38-55)
	if (Kind == EKind::Jigsaw && JigsawScreen.Slider()->bDragging) { JigsawScreen.Slider()->Drag(Mx); JigsawScreen.ApplySlider(); } // Q416: the levels slider drag (AbstractSliderButton.onDrag :139-143, setValueFromMouse :125-127); the Options fov slider gates the same way (MCOptionsScreens.cpp:989-993)
	if (Kind == EKind::Friends) GMCMenuFriends.Drag(Mx, My, DY);
	if (Kind == EKind::Dialog && !Dialog.bShowWarning) Dialog.Drag(Mx, My, DY, true); // scrollbar drag, else the focused child slider (MCDialogInput.cpp:156-184)
}

void FMCGameScreens::Release()
{
	// The button may have gone down on a screen that is closed now: a screen that is not open lets go without a sound, so that no slider or bar is still held when it opens again.
	if (Kind != EKind::Stats) Stats.bScrolling = false; if (Kind != EKind::Social) Social.bScrolling = false; if (Kind != EKind::DebugOptions) GMCDebugOptionsScreen.bScrolling = false; if (Kind != EKind::EnvAttributes) GMCEnvAttributeScreen.bScrolling = false;
	if (Kind != EKind::GameRules) GameRules.Release(); if (Kind != EKind::WorldOptions) WorldOptions.bScrolling = false; if (Kind != EKind::Jigsaw) JigsawScreen.Slider()->Release();
	if (Kind != EKind::Options) { KeyBinds.Release(); Options.Letgo(); }
	if (Kind == EKind::Stats) Stats.bScrolling = false; // AbstractScrollArea.onRelease (:57-60)
	if (Kind == EKind::Options) KeyBinds.Release();
	if (Kind == EKind::Options) Options.Release(); // AbstractScrollArea.onRelease (:57-60) + the fov slider release (AbstractSliderButton.java:149-153)
	if (Kind == EKind::Friends) GMCMenuFriends.Release();
	if (Kind == EKind::Dialog) Dialog.Release(); // AbstractScrollArea.onRelease + slider release (MCDialogInput.cpp:186-190)
	if (Kind == EKind::Social) Social.bScrolling = false; // AbstractScrollArea.onRelease (:57-60)
	if (Kind == EKind::DebugOptions) GMCDebugOptionsScreen.bScrolling = false; // AbstractScrollArea.onRelease (:57-60) releases the grabbed scroll bar
	if (Kind == EKind::EnvAttributes) GMCEnvAttributeScreen.bScrolling = false; // AbstractScrollArea.onRelease (:57-60) releases the grabbed scroll bar
	if (Kind == EKind::GameRules) GameRules.Release(); // AbstractScrollArea.onRelease (:57-60); MCGameRulesScreen.h:52 clears bScrolling
	if (Kind == EKind::WorldOptions) WorldOptions.bScrolling = false; // Q406: AbstractScrollArea.onRelease (:57-59) releases the grabbed scroll bar
	if (Kind == EKind::Jigsaw) MCUi_SliderRelease(*JigsawScreen.Slider()); // Q416: AbstractSliderButton.onRelease (:149-153) dragging = false
}

void FMCGameScreens::SyncOpFocus()
{
	if (Kind == EKind::Structure) StructureScreen.SyncFocus(StructFocus);
	if (Kind == EKind::Jigsaw)
	{
		JigsawScreen.SyncFocus(JigsawFocus); FMCSlider& S = *JigsawScreen.Slider(); const bool bSlider = JigsawFocus == FMCJigsawBlockScreen::EHit::Slider;
		if (S.bFocused != bSlider) S.SetFocused(bSlider, GMCArrowNavFrame != GFrameCounter); // only the mouse and Tab let it change at once (AbstractSliderButton.java:93-103)
	}
	if (Kind == EKind::TestBlock) TestBlockScreen.MessageEdit.bFocused = GMCTestBlockNavFocus == (int32)FMCTestBlockScreen::EHit::MessageBox;
}

void FMCGameScreens::Wheel(double Delta)
{
	if (GMCDeathOpen && Kind == EKind::None) { GMCReportUi.Wheel(Delta); return; }
	if (Kind == EKind::Stats) Stats.Scroll(Delta); // AbstractScrollArea.mouseScrolled (:28-35); wheel down = -1 (Java scrollY is negative down)
	if (Kind == EKind::Options)
	{
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds) KeyBinds.Wheel(Delta); // KeyBindsList scroll (AbstractSelectionList.java:28-40)
		else Options.Wheel(Delta); // options list scroll, cycle buttons under the mouse first (AbstractCycleButton.java:82-90)
	}
	if (Kind == EKind::Social) Social.Wheel(Delta); // the social list scroll (AbstractSelectionList.java:28-40)
	if (Kind == EKind::DebugOptions) GMCDebugOptionsScreen.Wheel(Delta); // the options list scroll (MCDebugOptionsScreen.cpp:568-573; AbstractScrollArea.mouseScrolled :28-35, scrollY negative down)
	if (Kind == EKind::EnvAttributes) GMCEnvAttributeScreen.Wheel(Delta); // the attribute/layer list scroll (AbstractScrollArea.mouseScrolled :28-35, scrollY negative down)
	if (Kind == EKind::WorldOptions) WorldOptions.Wheel((int32)LastMx, (int32)LastMy, Delta); // list scroll + cycle buttons under the mouse (WOS:217-224)
	if (Kind == EKind::Friends) GMCMenuFriends.Wheel(Delta);
	if (Kind == EKind::Restrictions) Restrictions.Wheel(LastMx, LastMy, Delta); // the scrollable layout (RS:82)
	if (Kind == EKind::GameRules) GameRules.Wheel(Delta); // mouseScrolled on the rules list (ASA:28-35; MCGameRulesScreen.cpp:633-636)
	if (Kind == EKind::CommandBlock) CommandBlock.Wheel(Delta > 0 ? 1 : -1, (int32)LastMx, (int32)LastMy); // command suggestions list scroll (ACE:226-233)
	if (Kind == EKind::Dialog && !Dialog.bShowWarning) Dialog.Wheel(LastMx, LastMy, Delta); // the scroll container under the mouse only (MCDialogInput.cpp:144-153)
	const int32 Step = Delta > 0 ? -1 : 1; // the cycle button under the mouse (AbstractCycleButton.java:81-90)
	if (Kind == EKind::TestInstance) TestInstanceScreen.Wheel(OptGuiW, LastMx, LastMy, Delta); // the info widget scroll (TIBES:64; AbstractScrollArea.mouseScrolled :28-35, wheel down = -1)
	if (!MCOptions_WheelCycles()) return;
	if (Kind == EKind::Structure) { const auto H = StructureScreen.Hit(OptGuiW, LastMx, LastMy); if (StructureScreen.Cycles(H)) StructureScreen.Click(H, Step); }
	if (Kind == EKind::Jigsaw) { const auto H = JigsawScreen.Hit(OptGuiW, LastMx, LastMy); if (JigsawScreen.Cycles(H)) JigsawScreen.Click(H, Step); }
	if (Kind == EKind::TestBlock) { const auto H = TestBlockScreen.Hit(OptGuiW, LastMx, LastMy); if (TestBlockScreen.Cycles(H)) TestBlockScreen.Click(H, Step); }
	if (Kind == EKind::TestInstance) { const auto H = TestInstanceScreen.Hit(OptGuiW, LastMx, LastMy); if (TestInstanceScreen.Cycles(H)) TestInstanceScreen.Click(H, Step); }
}

// charTyped (Screen.java:133-135): routed to the screen that takes typed characters.
bool FMCGameScreens::Char(TCHAR C)
{
	switch (Kind)
	{
	case EKind::CommandBlock: CommandBlock.Char(C); return true; // the command text box (ACE:235-241)
	case EKind::Dialog: return Dialog.Char(C); // the focused dialog edit box (MCDialogInput.cpp:268-280)
	case EKind::Social: Social.Char(C); return true; // the search box while focused (SIS:247-252 area; FMCSocialScreen::Char)
	case EKind::DebugOptions: GMCDebugOptionsScreen.Char(C); return true; // charTyped goes to the search box while focused (DOSC:63 responder -> updateSearch :293-311; EditBox.java:369-383)
	case EKind::EnvAttributes: GMCEnvAttributeScreen.Char(C); return true; // charTyped goes to the search box while focused (DEAOSS:194 responder -> filterEntries; EditBox.java:369-383)
	case EKind::Friends: GMCMenuFriends.Char(C); return true;
	case EKind::GameRules: GameRules.Char(C); return true; // charTyped goes to the focused search / rule box (MCGameRulesScreen.cpp:616-629)
	case EKind::Structure: SyncOpFocus(); if (FMCEditBox* B = StructureScreen.Box(StructFocus)) { B->Char(C); return true; } return false;
	case EKind::Jigsaw: SyncOpFocus(); if (FMCEditBox* B = JigsawScreen.Box(JigsawFocus)) { B->Char(C); return true; } return false;
	case EKind::TestBlock: SyncOpFocus(); TestBlockScreen.Char(C); return true; // charTyped on the focused messageEdit (TBES:52-58; EditBox.java:369-383)
	case EKind::TestInstance:
	{
		// charTyped goes to the focused edit box (idEdit by default, TIBES:55-63; a size box after its click, ContainerEventHandler.java:47-51); an idEdit change fires its responder (TIBES:62).
		TestInstanceScreen.Char(C);
		if (TestInstanceScreen.IdEdit.Value != TestInstanceId) { TestInstanceId = TestInstanceScreen.IdEdit.Value; SendTestInstance((int32)EMCTestInstanceAction::Query); TestInstanceScreen.UpdateTestInfo(); } // updateTestInfo(false) (TIBES:163-170)
		return true;
	}
	case EKind::Options: Options.Char(C); return true; // Q196: charTyped (Screen.java:148-150) goes to the open options page's search box (LanguageSelectScreen.java:60-63; PackSelectionScreen.java:49-54)
	default: return false;
	}
}

bool FMCGameScreens::Key(FKey Key, bool bShift, bool bCtrl)
{
	// InBedChatScreen is a ChatScreen with closeOnSubmit = false (InBedChatScreen.java:13): Enter sends, clears, keeps the screen (ChatScreen.keyPressed :139-153)
	if (Kind == EKind::InBed && Key == EKeys::Enter) { InBed.KeyEnter(); return true; }
	if (Kind == EKind::Friends)
	{
		static const FKey Digits[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		int32 V = MCTestScreenVk(Key, bCtrl); if (bCtrl) for (int32 I = 0; I < 10; ++I) if (Key == Digits[I]) V = 48 + I; // Ctrl + number picks a tab
		if (V < 0 || (V == 44 && GMCMenuFriends.TypingNow())) return false; // a space typed into a box arrives as a character
		const bool bReport = GMCMenuFriends.Reporting(), bUsed = GMCMenuFriends.Key(V, bShift, bCtrl); FriendsClosed(); return bUsed || !bReport; // the comment box of a report wants the characters
	}
	if (Kind == EKind::ConfirmLink || Kind == EKind::Restrictions || Kind == EKind::GameRulesDiscard || Kind == EKind::ConfirmCommand) // Screen.keyPressed (Screen.java:134-165): Escape, Tab, arrows, Enter and Space; anything else does nothing
	{
		const int32 V = Key == EKeys::Escape ? 41 : Key == EKeys::Tab ? 9 : Key == EKeys::Enter ? 40 : Key == EKeys::SpaceBar ? 44 : Key == EKeys::Right ? 1073741903
			: Key == EKeys::Left ? 1073741904 : Key == EKeys::Down ? 1073741905 : Key == EKeys::Up ? 1073741906 : 0;
		if (!V) return false; const EKind Was = Kind; const bool bOwnSound = Kind == EKind::Restrictions || (Kind == EKind::ConfirmLink && (LinkPage.bOpen || PopupPage.bOpen));
		if (Kind == EKind::ConfirmLink && PopupPage.bOpen) PopupPage.Key(V, bShift); else if (Kind == EKind::ConfirmLink && LinkPage.bOpen) LinkPage.Key(V, bShift); else if (Kind == EKind::Restrictions) Restrictions.Key(V, bShift); else if (Kind == EKind::ConfirmLink) LinkScreen.Key(V, bShift); else if (Kind == EKind::ConfirmCommand) CmdConfirm.Key(V, bShift); else RulesDiscard.Key(V, bShift);
		if (Kind != Was && !bOwnSound && (V == 40 || V == 44)) MCSoundManager::PlayUi(); // AbstractButton.keyPressed
		return true;
	}
	if (Kind == EKind::GameRules)
	{
		// IWGS keys (MCGameRulesScreen.cpp:553-614): the confirm screen takes Escape only; on the rules screen
		// Escape cancels, Tab cycles the focus, Enter/Space press the focused button, the edit keys and the
		// Ctrl+a/c/v/x shortcuts go to the focused edit box, typing goes to Char. The Vk codes are the same
		// table as the controller's MCBoxVk (MCUnrealPlayerController.cpp:1524-1541).
		int32 Vk = -1;
		if (Key == EKeys::Escape) Vk = 41;                                          // Escape -> OnCancel (MCGameRulesScreen.cpp:558-562)
		else if (Key == EKeys::Tab) Vk = 9;                                         // tab navigation (Screen.java:144-145; MCGameRulesScreen.cpp:564)
		else if (Key == EKeys::Enter) Vk = 40;                                      // RETURN presses the focused button (MCGameRulesScreen.cpp:577), not the edit box 13
		else if (Key == EKeys::SpaceBar) Vk = 44;                                   // SPACE presses too (same line)
		else if (bCtrl && (Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X))
			Vk = Key == EKeys::A ? 97 : Key == EKeys::C ? 99 : Key == EKeys::V ? 118 : 120; // EditBox shortcuts (MCUnrealPlayerController.cpp:1538-1539)
		else if (Key == EKeys::BackSpace) Vk = 8;                                   // the edit-key table of MCBoxVk (MCUnrealPlayerController.cpp:1527-1537)
		else if (Key == EKeys::Delete) Vk = 127;
		else if (Key == EKeys::Home) Vk = 1073741898;
		else if (Key == EKeys::End) Vk = 1073741901;
		else if (Key == EKeys::Right) Vk = 1073741903;
		else if (Key == EKeys::Left) Vk = 1073741904;
		else if (Key == EKeys::Down) Vk = 1073741905;
		else if (Key == EKeys::Up) Vk = 1073741906;
		else if (Key == EKeys::PageUp) Vk = 1073741899;
		else if (Key == EKeys::PageDown) Vk = 1073741902;
		if (Vk < 0) return false;
		FString Clip = CmdClipboard;
		if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);              // EditBox.java:334-339 isPaste reads the system clipboard
		GameRules.Key(Vk, bShift, bCtrl, Clip);
		CmdClipboard = Clip;
		if (Vk == 99) FPlatformApplicationMisc::ClipboardCopy(*Clip);               // EditBox.java:331-333 isCopy writes the selection
		return true;
	}
	if (Kind == EKind::Options)
	{
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds) return true; // the controller rebinds keys itself
		const bool bUsed = Options.KeyPress(Key, bShift, bCtrl);
		if (Options.bLeave) { Options.bLeave = false; Open(EKind::Pause); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); } // Done of the main page, as in Click
		return bUsed;
	}
	if (Kind == EKind::TestBlock || Kind == EKind::TestInstance)
	{
		// Q200: the test screen keys (Screen.keyPressed :134-165): escape closes (TBES:82-85 onClose -> onCancel;
		// TIBES:203-205 default onClose -> setScreen(null)), the focused edit box takes the rest. The controller's
		// Structure/Jigsaw branch (MCUnrealPlayerController.cpp:1619-1651) does not cover these Kinds, so this is the routing.
		// Q416: Tab / Shift+Tab and the arrow keys move the focus between the widgets (Screen.java:144-162), Enter and
		// Space press the focused button (AbstractButton.keyPressed :61-71); the payloads are the screens' EHit values.
		static FMCFocusNav GMCTestBlockNav, GMCTestInstanceNav;
		FMCFocusNav& TNav = Kind == EKind::TestBlock ? GMCTestBlockNav : GMCTestInstanceNav;
		int32& TFocusPayload = Kind == EKind::TestBlock ? GMCTestBlockNavFocus : GMCTestInstanceNavFocus;
		const int32 TDir = Key == EKeys::Up ? 0 : Key == EKeys::Down ? 1 : Key == EKeys::Left ? 2 : Key == EKeys::Right ? 3 : -1; // ScreenDirection codes (Screen.java:146-149)
		const bool bTOnBox = Kind == EKind::TestBlock ? TFocusPayload == (int32)FMCTestBlockScreen::EHit::MessageBox
			: TFocusPayload == (int32)FMCTestInstanceBlockScreen::EHit::IdBox || TFocusPayload == (int32)FMCTestInstanceBlockScreen::EHit::SizeXBox
				|| TFocusPayload == (int32)FMCTestInstanceBlockScreen::EHit::SizeYBox || TFocusPayload == (int32)FMCTestInstanceBlockScreen::EHit::SizeZBox;
		// the focused edit box has Left/Right first, for its cursor (Screen.java:140; EditBox.java:310-325), unless an arrow key brought the focus (:571-578)
		SyncOpFocus(); if (Kind == EKind::TestInstance) { TestInstanceScreen.Focus = TFocusPayload; TestInstanceScreen.SyncFocus(); }
		FMCEditBox* const TBox = !bTOnBox ? nullptr : Kind == EKind::TestBlock ? TestBlockScreen.Box((FMCTestBlockScreen::EHit)TFocusPayload) : TestInstanceScreen.Box((FMCTestInstanceBlockScreen::EHit)TFocusPayload);
		if (TBox && TBox->TakeSelection(Key == EKeys::Enter || Key == EKeys::SpaceBar)) return true;
		if (Key == EKeys::Tab || (TDir >= 0 && !(TBox && !TBox->NavMode() && TDir >= 2)) || Key == EKeys::Enter || Key == EKeys::SpaceBar)
		{
			const int32 HW = OptGuiW / 2;
			TNav.Items.Reset(); TNav.ScreenW = OptGuiW; TNav.ScreenH = OptGuiH; // the screen rectangle (0, 0, width, height) (Screen.java:711-713)
			auto AddT = [&](int32 X, int32 Y, int32 W2, int32 H2, int32 Payload, bool bActive = true)
			{ FMCFocusItem I; I.X = X; I.Y = Y; I.W = W2; I.H = H2; I.bActive = bActive; I.Payload = Payload; TNav.Items.Add(I); };
			if (Kind == EKind::TestBlock)
			{
				// the children in addRenderableWidget order (TBES:39-48)
				AddT(HW - 152, 80, 240, 20, (int32)FMCTestBlockScreen::EHit::MessageBox, TestBlockScreen.Mode != EMCTestBlockMode::Start); // messageEdit (TBES:36-39), invisible in START (TBES:93)
				AddT(HW - 154, 185, 50, 20, (int32)FMCTestBlockScreen::EHit::Mode);   // the mode cycle (TBES:41-46)
				AddT(HW - 154, 210, 150, 20, (int32)FMCTestBlockScreen::EHit::Done);  // gui.done (TBES:47)
				AddT(HW + 4, 210, 150, 20, (int32)FMCTestBlockScreen::EHit::Cancel);  // gui.cancel (TBES:48)
			}
			else
			{
				const int32 LE = HW - 158;                                    // leftEdge (TIBES:51,139)
				const int32 AC = TestInstanceScreen.bIncludeExport ? 3 : 2;   // actionButtonCount (TIBES:52-53)
				const int32 BS = FMCTestInstanceBlockScreen::WidgetSize(AC);  // buttonSize (TIBES:54)
				const int32 W5 = FMCTestInstanceBlockScreen::WidgetSize(5);   // the five size-row widget widths (TIBES:68-88)
				const int32 W3 = FMCTestInstanceBlockScreen::WidgetSize(3);   // the bottom-row widget widths (TIBES:105-110)
				const bool bAllowSaving = TestInstanceScreen.AllowSaving();   // updateSaveState (TIBES:114-120): save and export active only with Rotation.NONE and a parseable id
				// the children in addRenderableWidget order (TIBES:63-110); the info widget is not focusable (AbstractScrollArea has no keyPressed)
				AddT(LE, 40, 316, 20, (int32)FMCTestInstanceBlockScreen::EHit::IdBox);                                                                        // idEdit (TIBES:55-63)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 0, 5), 160, W5, 20, (int32)FMCTestInstanceBlockScreen::EHit::SizeXBox);                    // sizeXEdit (TIBES:68-70)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 1, 5), 160, W5, 20, (int32)FMCTestInstanceBlockScreen::EHit::SizeYBox);                    // sizeYEdit (TIBES:71-73)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 2, 5), 160, W5, 20, (int32)FMCTestInstanceBlockScreen::EHit::SizeZBox);                    // sizeZEdit (TIBES:74-76)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 3, 5), 160, W5, 20, (int32)FMCTestInstanceBlockScreen::EHit::Rotation);                   // the rotation cycle (TIBES:78-83)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 4, 5), 160, W5, 20, (int32)FMCTestInstanceBlockScreen::EHit::IncludeEntities);          // the onOff (TIBES:84-88)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 0, AC), 185, BS, 20, (int32)FMCTestInstanceBlockScreen::EHit::Reset);                   // the reset button (TIBES:90-93)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 1, AC), 185, BS, 20, (int32)FMCTestInstanceBlockScreen::EHit::Save, bAllowSaving);      // the save button (TIBES:94-97,116)
				if (TestInstanceScreen.bIncludeExport) AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 2, AC), 185, BS, 20, (int32)FMCTestInstanceBlockScreen::EHit::Export, bAllowSaving); // the export button (TIBES:98-103,117-119)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 0, 3), 210, W3, 20, (int32)FMCTestInstanceBlockScreen::EHit::Run);                       // the run button (TIBES:105-108)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 1, 3), 210, W3, 20, (int32)FMCTestInstanceBlockScreen::EHit::Done);                      // gui.done (TIBES:109)
				AddT(FMCTestInstanceBlockScreen::WidgetX(OptGuiW, 2, 3), 210, W3, 20, (int32)FMCTestInstanceBlockScreen::EHit::Cancel);                    // gui.cancel (TIBES:110)
			}
			// sync the nav focus from the payload the last key or the open set (Tab/arrow walk it, CEH:148-273)
			TNav.Focused = -1;
			for (int32 I = 0; I < TNav.Items.Num(); ++I) if (TNav.Items[I].Payload == TFocusPayload) { TNav.Focused = I; break; }
			if (Key == EKeys::Tab) TNav.Tab(!bShift);  // handleTabNavigation (Screen.java:144-145; CEH:148-176)
			else if (TDir >= 0) TNav.Arrow(TDir);     // handleArrowNavigation (Screen.java:146-149; CEH:178-273)
			if (TNav.Focused >= 0 && TNav.Focused < TNav.Items.Num()) TFocusPayload = TNav.Items[TNav.Focused].Payload;
			(Kind == EKind::TestBlock ? TestBlockScreen.KeyFocus : TestInstanceScreen.KeyFocus).Key(TNav.Items.IsValidIndex(TNav.Focused) ? TNav.Items[TNav.Focused].X : -1, TNav.Items.IsValidIndex(TNav.Focused) ? TNav.Items[TNav.Focused].Y : -1, LastMx, LastMy);
			if (Key == EKeys::Enter || Key == EKeys::SpaceBar)
			{
				// Enter/Space press the focused button (AbstractButton.keyPressed :61-71); an edit box ignores them (EditBox.java:347-348 default -> false)
				const int32 TPIdx = TNav.PressSelection();
				if (TPIdx >= 0)
				{
					const FMCFocusItem TPItem = TNav.Items[TPIdx];
					const bool bBox = Kind == EKind::TestBlock
						? TPItem.Payload == (int32)FMCTestBlockScreen::EHit::MessageBox
						: TPItem.Payload == (int32)FMCTestInstanceBlockScreen::EHit::IdBox || TPItem.Payload == (int32)FMCTestInstanceBlockScreen::EHit::SizeXBox
							|| TPItem.Payload == (int32)FMCTestInstanceBlockScreen::EHit::SizeYBox || TPItem.Payload == (int32)FMCTestInstanceBlockScreen::EHit::SizeZBox;
					if (!bBox)
					{
						Click(TPItem.X + TPItem.W / 2.0, TPItem.Y + TPItem.H / 2.0, 0, bShift); // mouseClicked routes the pressed button through the same Click cases (:624-643)
						return true;
					}
				}
			}
			else return true; // Tab and the arrows only move the focus and return (Screen.java:152-164)
		}
		const int32 Vk = MCTestScreenVk(Key, bCtrl);
		if (Vk < 0) return false;
		FString Clip = CmdClipboard;
		if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);          // EditBox.java:334-339 isPaste reads the system clipboard
		if (Kind == EKind::TestBlock) TestBlockScreen.Key(Vk, bShift, bCtrl, Clip); // messageEdit takes the keys (TBES:52-58 initial focus; MCTestBlockScreens.cpp:144-151)
		else { TestInstanceScreen.Focus = TFocusPayload; TestInstanceScreen.Key(Vk, bShift, bCtrl, Clip); } // the box the nav landed on takes the keys (changeFocus, Screen.java:159-161; MCTestBlockScreens.cpp Key), as MCUnrealPlayerController.cpp:2375-2377 does for the structure screen; idEdit's responder is below
		CmdClipboard = Clip;
		if (Vk == 99) FPlatformApplicationMisc::ClipboardCopy(*Clip);          // EditBox.java:331-333 isCopy writes the selection
		if (Kind == EKind::TestInstance && TestInstanceScreen.IdEdit.Value != TestInstanceId) // the responder setResponder(s -> updateTestInfo(false)) (TIBES:62)
		{
			TestInstanceId = TestInstanceScreen.IdEdit.Value;
			SendTestInstance((int32)EMCTestInstanceAction::Query);              // updateTestInfo(false) -> sendToServer(QUERY) (TIBES:163-164)
			TestInstanceScreen.UpdateTestInfo();                                // the red invalid-id note when the id does not parse (TIBES:165-167)
		}
		if (Vk == 41) { bTestBlockOpen = false; bTestInstanceOpen = false; Close(); } // escape -> onClose -> setScreen(null)
		return true;
	}
	if (Kind == EKind::DebugOptions)
	{
		// Q362b: DebugOptionsScreen keys (Screen.keyPressed :134-165): escape closes (DOSC has no onClose override ->
		// Screen.onClose -> setScreen(null), Screen.java:214-216; the screen's own Key takes Vk 256 = GLFW ESC), the
		// initially focused search box (DOSC:87-89 setInitialFocus) takes the rest, same Vk table as MCTestScreenVk.
		const int32 Vk = Key == EKeys::Escape ? 256 : MCTestScreenVk(Key, bCtrl); // GLFW_KEY_ESCAPE 256 (MCDebugOptionsScreen.cpp:592)
		if (Vk < 0) return false;
		FString Clip = CmdClipboard;
		if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);             // EditBox.java:334-339 isPaste reads the system clipboard
		const bool bHit = GMCDebugOptionsScreen.Key(Vk, bShift, bCtrl, Clip);
		CmdClipboard = Clip;
		if (Vk == 99) FPlatformApplicationMisc::ClipboardCopy(*Clip);              // EditBox.java:331-333 isCopy writes the selection
		if (!GMCDebugOptionsScreen.bOpen) Close();                                 // escape set bOpen = false -> onClose -> setScreen(null) (Screen.java:214-216)
		return bHit;
	}
	if (Kind == EKind::EnvAttributes)
	{
		// Q393-f3: DebugEnvironmentAttributeOptionsScreen keys (Screen.keyPressed :134-165): escape closes via
		// onClose -> setScreen(parent) (DEAOSS:59-61; the screen's own Key takes Vk 256 = GLFW ESC), the initially
		// focused search box (DEAOSS:196) takes the rest, same Vk table as MCTestScreenVk.
		static const FKey Digits[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		int32 Digit = -1; if (bCtrl) for (int32 I = 0; I < 10; ++I) if (Key == Digits[I]) Digit = 48 + I; // Ctrl + number picks a tab
		const int32 Vk = Digit >= 0 ? Digit : Key == EKeys::Escape ? 256 : MCTestScreenVk(Key, bCtrl);
		if (Vk < 0) return false;
		FString Clip = CmdClipboard;
		if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);             // EditBox.java:334-339 isPaste reads the system clipboard
		const bool bHit = GMCEnvAttributeScreen.Key(Vk, bShift, bCtrl, Clip);
		CmdClipboard = Clip;
		if (Vk == 99) FPlatformApplicationMisc::ClipboardCopy(*Clip);              // EditBox.java:331-333 isCopy writes the selection
		if (!GMCEnvAttributeScreen.bOpen)                                          // escape set bOpen = false -> onClose -> setScreen(parent) (DEAOSS:59-61)
		{
			const EKind Parent = EnvAttrPrevKind; // the screen the F3+5 press opened it over (KeyboardHandler.java:277)
			Close();
			if (Parent != EKind::None) Open(Parent);
		}
		return bHit;
	}
	return false;
}

// handleShowDialog -> showDialog (ClientCommonPacketListenerImpl.java:258-261, :269-296).
void FMCGameScreens::ShowDialog(FMCMCServerDialog Dlg)
{
	MCDResolveDialogsTag(Dlg, Conn); // a "dialogs": #tag entry lists the minecraft:dialog registry by tag ids (DialogListDialog.java:14; Dialog.java:23-25)
	if (Dialog.bShowWarning)
	{
		// warning branch (:270-278): the warning stays open over a NEW dialog screen; its previousScreen is the hidden
		// dialog's previousScreen — in P both hidden-screen cases are exactly DialogPrevKind, so it is kept unchanged.
		Dialog.Dialog = MoveTemp(Dlg);
		Dialog.bShowWarning = true; // the warning screen is not replaced (CCPLI:270-278)
		Dialog.ScrollAmount = 0; Dialog.bScrolling = false; Dialog.Focused = -1;
		bDialogNeedsOpen = true;
	}
	else
	{
		// else branch (:279-295): previousScreen = activeDialog.previousScreen() / waitScreen.previousScreen() / activeScreen.
		DialogPrevKind = (Kind == EKind::Dialog || Kind == EKind::Waiting) ? DialogPrevKind : Kind;
		Dialog.Dialog = MoveTemp(Dlg);
		Dialog.bShowWarning = false;
		Dialog.ScrollAmount = 0; Dialog.bScrolling = false; Dialog.Focused = -1;
		bDialogNeedsOpen = true; // DialogScreen.Open needs the FMCGuiList — deferred to the next Draw
		Kind = EKind::Dialog;
	}
	bWarnCleared = false; // a fresh warning's returnScreen is the dialog's previousScreen again (CCPLI:270-278, :303-308)
	// server_links dialog: connectionAccess.serverLinks().entries() as ActionButtons (ServerLinksDialogScreen.java:19-25);
	// the host fills the list from the 0x8D packet (MCConnection.cpp HandlePlayCb case 0x8D) before Open runs.
	Dialog.ServerLinks = Conn ? Conn->ServerLinks : TArray<FMCMCActionButton>();

	Dialog.RunCommand = [this](const FString& Command)
	{
		// Config phase: createDialogAccess().runCommand only logs, no packet on the wire (ClientConfigurationPacketListenerImpl.java:226-228).
		if (!Conn || !Conn->IsInPlay()) return;
		MCHC_SendUnattended(Command, Conn); // runCommand trims the "/" prefix (MCDialogActions.cpp:10); sendUnattendedCommand(command, activeScreen) (ClientPacketListener.java:2622-2630)
	};
	Dialog.OpenUrl = [this](const FString& Url) { OpenLinkConfirm(Url); }; // open_url (ClickEvent.java:126) -> clickUrlAction (Screen.java:312,360-378): the confirm screen opens the address on yes
	Dialog.Copy = [this](const FString& Value) { FPlatformApplicationMisc::ClipboardCopy(*Value); Dialog.Clipboard = Value; }; // copy_to_clipboard (ClickEvent.java:78)
	Dialog.SendCustom = [this](const FString& Id, const FNbtTag* Payload)
	{
		// sendCustomAction (DialogScreen.java:194): ServerboundCustomClickActionPacket; the id is per-phase protocol —
		// configuration CFG_SB_CUSTOM_CLICK_ACTION = 0x08 (ConfigurationProtocols.java:45, 9th entry), play 0x44 (GameProtocols.java:124).
		if (!Conn) return;
		FMCWriter W;
		FMCDialog::WriteCustomClick(W, Id, Payload);
		Conn->SendPlayPacket(Conn->IsInPlay() ? 0x44 : MC264::CFG_SB_CUSTOM_CLICK_ACTION, W.Data);
	};
	Dialog.OpenDialog = [this](const FNbtTag& Tag)
	{
		// openDialog (DialogScreen.java:191): a new dialog screen on top, previousScreen stays this one (runAction :161-173)
		FMCMCServerDialog Sub;
		if (MCDScreenHolder(Tag, Sub, Conn)) ShowDialog(MoveTemp(Sub));
	};
	Dialog.LeaveToPrevious = [this]() { if (DialogPrevKind == EKind::None) Close(); else Open(DialogPrevKind); }; // runAction CLOSE -> setScreen(previousScreen) (DialogScreen.java:167-171)
	Dialog.OpenWaiting = [this]()
	{
		// runAction WAIT_FOR_RESPONSE (DialogScreen.java:163-166)
		Kind = EKind::Waiting;
		Waiting.Open(Dialog.GuiW, Dialog.GuiH);
		Waiting.LeaveToPrevious = Dialog.LeaveToPrevious;
	};
	// ChangePage left unwired: the pagination buttons are not ported (ClickEvent.java:66).

	Warning.Disconnect = [this]() // WarningScreen disconnect button (DialogScreen.java:236,242-243 connectionAccess.disconnect(DISCONNECT))
	{
		Close();
		// connectionAccess.disconnect(DialogScreen.DISCONNECT) (DialogScreen.java:242-243); DISCONNECT = translatable
		// "menu.custom_screen_info.disconnect" (DialogScreen.java:36); CommonDialogAccess.disconnect -> connection.disconnect (CCPLI:408-412).
		if (Conn) Conn->Disconnect(MCLang(TEXT("menu.custom_screen_info.disconnect")));
		GMCBootState = EMCBootState::Menu; // leaving to the title, as the menu error paths do (MCMainMenu.cpp:346,522)
	};
	Warning.GoBack = [this]()
	{
		// goBack: setScreen(returnScreen) (:245) — the dialog under the warning, or past it when CLEAR_DIALOG
		// arrived while the warning was open (CCPLI:303-308 updateReturnScreen(dialogScreen.previousScreen())).
		Dialog.bShowWarning = false;
		if (bWarnCleared) { bWarnCleared = false; if (DialogPrevKind == EKind::None) Close(); else Open(DialogPrevKind); }
	};
}

// handleClearDialog -> clearDialog (CCPLI.java:301-311).
void FMCGameScreens::ClearDialog()
{
	if (Dialog.bShowWarning) { bWarnCleared = true; return; } // warning open + returnScreen is a DialogScreen: updateReturnScreen (:303-308)
	if (Kind == EKind::Dialog) // else: an active DialogScreen -> setScreen(dialog.previousScreen()) (:309-310)
	{
		if (DialogPrevKind == EKind::None) Close();
		else Open(DialogPrevKind);
	}
}

// clickUrlAction (Screen.java:360-378), reached from the dialog open_url action (Screen.java:312): chatLinks off ->
// nothing (:361-363); prompt on -> ConfirmLinkScreen(uri, trusted false) whose callback opens the uri on yes and always
// returns to the clicked screen (:365-372); prompt off -> openUri straight away (:373-375). The address is never
// launched without the yes click.
void FMCGameScreens::OpenLinkConfirm(const FString& Url)
{
	if (GMCOptions.Get(TEXT("chatLinks")) <= 0.5) return; // !options.chatLinks().get() Screen.java:361-363
	if (!Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) && !Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)) return; // only http and https
	const EKind Prev = Kind; // activeScreen the callback returns to (Screen.java:366,371)
	if (GMCOptions.Get(TEXT("chatLinksPrompt")) <= 0.5)   // !options.chatLinksPrompt().get() (Screen.java:365); default true (MCOptions.cpp:139)
	{
		FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); // Blaze3D.openUri(uri) without the prompt (Screen.java:373-375); the screen does not change (shouldActivateScreen false, :313)
		return;
	}
	LinkPrevKind = Prev;
	LinkPage.bOpen = false; LinkScreen.Title = LinkScreen.Message = FMCRichText();
	LinkScreen.Open(OptGuiW, OptGuiH, Url, false); LinkScreen.Title = MCPlainText(MCLang(TEXT("chat.link.confirm"))); LinkScreen.Message = MCPlainText(Url); // this constructor: the question is the title, the address the message (ConfirmLinkScreen.java:21-23) // Screen.java:366-372, ConfirmLinkScreen.java:33-35
	auto Back = [this]() { if (LinkPrevKind == EKind::None) Close(); else Open(LinkPrevKind); }; // gui.setScreen(screen), null screen -> setScreen(null) (Screen.java:371)
	LinkScreen.OnOpen = [this, Url, Back]() { FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); Back(); }; // yes -> Blaze3D.openUri(uri) then setScreen(screen) (Screen.java:367-371)
	LinkScreen.OnCopy = Back; // copy button copies first, then callback.accept(false) (ConfirmLinkScreen.java:63-66)
	LinkScreen.OnNo = Back;   // no button and escape -> callback.accept(false) (ConfirmLinkScreen.java:67,97-104)
	Kind = EKind::ConfirmLink; // gui.setScreen(confirmLinkScreen) (Screen.java:366)
}

void FMCGameScreens::OpenLinkTrusted(const FString& Url, bool bPrivacy)
{
	if (Kind != EKind::ConfirmLink) LinkPrevKind = Kind;
	LinkPage.OnClose = [this]() { Kind = LinkPrevKind; }; // setScreen(parentScreen): the same screen instance keeps its state
	LinkPage.Open(Url, bPrivacy); Kind = EKind::ConfirmLink;
}

void FMCGameScreens::OpenDemoIntro()
{
	const auto Key = [](const TCHAR* Name) { const FMCKeyMapping* K = GMCOptions.FindKey(Name); return K ? MCTextString(MCBoundKeyMessage(K->Key)) : FString(); };
	const auto Fill = [](const TCHAR* Text, const TArray<FString>& Args) { FString S = MCLang(Text); for (int32 I = 0; I < Args.Num(); ++I) S.ReplaceInline(*FString::Printf(TEXT("%%%d$s"), I + 1), *Args[I], ESearchCase::CaseSensitive); return S; };
	FMCPopupPage& P = PopupPage; P = FMCPopupPage(); P.Title = MCPlainText(MCLang(TEXT("demo.help.title")));
	P.Messages.Add(MCPlainText(Fill(TEXT("demo.help.movementShort"), { Key(TEXT("key.forward")), Key(TEXT("key.left")), Key(TEXT("key.back")), Key(TEXT("key.right")) }) + TEXT("\n") + MCLang(TEXT("demo.help.movementMouse"))
		+ TEXT("\n") + Fill(TEXT("demo.help.jump"), { Key(TEXT("key.jump")) }) + TEXT("\n") + Fill(TEXT("demo.help.inventory"), { Key(TEXT("key.inventory")) })));
	P.Messages.Add(MCPlainText(MCLang(TEXT("demo.help.fullWrapped"))));
	P.OnClose = [this] { PopupPage.bOpen = false; Close(); };
	P.Choices.Add({ MCPlainText(MCLang(TEXT("demo.help.buy"))), [this] { PopupPage.bOpen = false; Kind = EKind::None; OpenLinkTrusted(MCLinks::BuyJava, false); } }); // confirmLinkNow(null, ...): the game follows it
	P.Choices.Add({ MCPlainText(MCLang(TEXT("demo.help.later"))), P.OnClose });
	P.bOpen = true; LinkPage.bOpen = false; Kind = EKind::ConfirmLink;
}

bool FMCGameScreens::FriendsClosed()
{
	if (Kind != EKind::Friends || GMCMenuFriends.bOpen) return false;
	if (FriendsPrevKind == EKind::None) Close(); else Kind = FriendsPrevKind; return true; // setScreen(backgroundScreen) (FriendsOverlayScreen.java:212-214)
}

// RestrictionsScreen over the world options, with Minecraft.computeChatAbilities (:2503-2522). The launcher's own switch (allowsChat) has no counterpart here.
void FMCGameScreens::OpenRestrictions()
{
	FMCRestrictionsScreen& R = Restrictions; R = FMCRestrictionsScreen(); const int32 Vis = (int32)GMCOptions.Get(TEXT("chatVisibility")); // FULL 0, SYSTEM 1, HIDDEN 2
	const bool bProfile = GMCServerPacks.ServerKey != MCOwnWorldKey() && !GMCSocial.Flags.bChatAllowed; // isMultiplayerServer && !flag(CHAT_ALLOWED)
	const auto Row = [&R](const TCHAR* Text, const TCHAR* Action) { FMCRestrictionsScreen::FRow W; W.Display = MCPlainText(MCLang(Text)); for (FMCTextRun& N : W.Display) { N.bBold = N.bHasColor = true; N.Color = 0xFF5555; } W.ActionTitle = MCPlainText(MCLang(Action)); W.bHasAction = true; R.Rows.Add(MoveTemp(W)); };
	if (Vis != 0) Row(Vis == 2 ? TEXT("chat_restriction.chat_and_commands_disabled_by_options") : TEXT("chat_restriction.chat_disabled_by_options"), TEXT("chat_restriction.chat_disabled_by_options.action"));
	if (bProfile) Row(TEXT("chat_restriction.disabled_by_profile"), TEXT("chat_restriction.disabled_by_profile.action"));
	R.bHasAnyRestrictions = R.Rows.Num() > 0; const bool bPlayers = Vis == 0 && !bProfile, bSystem = Vis != 2;
	const auto Status = [&R](const TCHAR* Key, int32 Color) { FMCTextRun N; N.Text = (R.PermissionStatus.Num() ? TEXT("\n") : TEXT("")) + MCLang(*(FString(TEXT("restrictions_screen.permission.")) + Key)); N.bHasColor = true; N.Color = Color; R.PermissionStatus.Add(N); }; // RS:68-73, 93-109
	const int32 Green = 0x55FF55, Red = 0xFF5555;
	Status(bPlayers ? TEXT("send_messages.allowed") : TEXT("send_messages.denied"), bPlayers ? Green : Red); Status(bSystem ? TEXT("send_commands.allowed") : TEXT("send_commands.denied"), bSystem ? Green : Red);
	Status(bSystem ? TEXT("receive_system_messages.allowed") : TEXT("receive_system_messages.denied"), bSystem ? Green : Red);
	if (!bPlayers) Status(TEXT("receive_player_messages.denied"), Red); else if (GMCSocial.Flags.bChatFriendsOnly) Status(TEXT("receive_player_messages.friends_only"), 0xFFFF55); else Status(TEXT("receive_player_messages.allowed"), Green);
	R.Back = [this]() { MCUi_Click(); Kind = EKind::WorldOptions; };                       // setScreen(previousScreen) (RS:112-114): the same world options with their pending values
	R.OpenSettings = [this]() { MCUi_Click(); OpenLinkTrusted(MCLinks::PrivacySettings, true); }; // RS:86
	R.RunRowAction = [this, Vis](int32 I) // ChatRestriction.Action
	{
		MCUi_Click(); if (I > 0 || Vis == 0) { Kind = EKind::WorldOptions; OpenLinkTrusted(MCLinks::AccountSettings, false); return; } // GO_TO_ACCOUNT, its parent is the previous screen
		Open(EKind::Options); Options.Open(FMCOptionsScreens::EPage::Chat);
		Options.LeaveTo = [this]() { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); Kind = EKind::WorldOptions; };
	};
	R.Open(OptGuiW, OptGuiH); Kind = EKind::Restrictions;
}

// Q510: openSendConfirmationWindow (ClientPacketListener.java:2519-2538), reached from sendUnattendedCommand's three
// problem cases (:2508-2515): title = COMMAND_SEND_CONFIRM_TITLE (:356), message = translatable(messageKey,
// [literal(command).withStyle(YELLOW)]) (:2533), no button = GUI_BACK while currentScreen != null (:2535), the yes
// button and callback of the case (openCommandSendConfirmationWindow :2540-2545, openSignedCommandSendConfirmationWindow :2547-2558).
void FMCGameScreens::OpenCommandConfirm(const FString& Command, const FString& MessageKey, bool bSignature, bool bCanOpenChatScreen, UMCConnection* Connection)
{
	const EKind Prev = Kind; // currentScreen = gui.screen() (CPL:2520)
	CmdConfirmPrevKind = Prev;
	// The chat screen is the currentScreen of a chat/book run_command click (Screen.java:283). MCChatTakesInput
	// (MCMainMenu.cpp:98) only yields to ConfirmLink, so the chat is closed while this screen lies over it and its
	// input text is restored on the callback, as gui.setScreen(currentScreen) restores the chat screen (CPL:2529).
	CmdConfirmBookWasOpen = GMCHud.bBookOpen; if (CmdConfirmBookWasOpen) GMCHud.CloseBook();
	CmdConfirmChatWasOpen = GMCChatOpen;
	CmdConfirmChatText = GMCChatOpen ? GMCHud.Chat.Box.Value : FString();
	if (GMCChatOpen) MCMenu_CloseChat(); // the chat edit line hides (MCMainMenu.cpp:2497)
	CmdConfirm.Title = MCPlainText(MCLang(TEXT("multiplayer.confirm_command.title"))); // COMMAND_SEND_CONFIRM_TITLE (CPL:356)
	// Component.translatable(messageKey, [literal(command).withStyle(ChatFormatting.YELLOW)]) (CPL:2533): the %s takes the command
	FMCRichText Msg;
	const FString Text = MCLang(*MessageKey);
	const int32 Percent = Text.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Percent == INDEX_NONE) Msg = MCPlainText(Text);
	else
	{
		FMCTextRun Pre; Pre.Text = Text.Left(Percent); Msg.Add(Pre);
		FMCTextRun CmdRun; CmdRun.Text = Command; CmdRun.bHasColor = true; CmdRun.Color = -171; Msg.Add(CmdRun); // 0xFFFFFF55 ChatFormatting.YELLOW (same ARGB convention as MCHC_Red, MCHudChat.cpp:92)
		FMCTextRun Post; Post.Text = Text.RightChop(Percent + 2); Msg.Add(Post);
	}
	CmdConfirm.Message = MoveTemp(Msg);
	auto Back = [this]() // setScreen(currentScreen) (CPL:2528-2530); Close() first so Open(Pause) does not route back into this screen's escape (:125)
	{
		Close();
		if (CmdConfirmPrevKind != EKind::None) Open(CmdConfirmPrevKind);
		if (CmdConfirmBookWasOpen) GMCHud.bBookOpen = true;
		if (CmdConfirmChatWasOpen) MCMenu_OpenChat(CmdConfirmChatText); // the chat screen is the open one again (MCMainMenu.cpp:2492-2496)
	};
	auto Send = [this, Command, Connection, Back](bool bYes) // yes -> onAccept.run() (CPL:2525-2527), no -> setScreen(currentScreen) (CPL:2528-2530)
	{
		if (bYes) CmdConfirmBookWasOpen = false; // screenAfterCommand null
		if (bYes && Connection) Connection->SendChatCommand(Command, true); // CPL:2542
		Back();                                           // setScreen(screenAfterCommand) (CPL:2543): the clicked screen stays the open one
	};
	CmdConfirm.Open(OptGuiW, OptGuiH); // size + default labels first: Open overwrites YesText/NoText (MCConfirmScreens.cpp:77-78)
	if (bSignature && bCanOpenChatScreen)
	{
		CmdConfirm.YesText = MCPlainText(MCLang(TEXT("multiplayer.confirm_command.suggest_command"))); // BUTTON_SUGGEST_COMMAND (CPL:358)
		CmdConfirm.Callback = [this, Command, Back](bool bYes)
		{
			if (bYes) { CmdConfirmBookWasOpen = false; MCMenu_OpenChat(TEXT("/") + Command); } // yes -> gui.openChatAndAddText(ChatMethod.COMMAND, command) (CPL:2551): the COMMAND chat opens with the "/" prefix (ChatComponent.java:509)
			Back(); // the chat screen replaces the confirm screen (Gui.java:417-421); no -> setScreen(currentScreen) (CPL:2528-2530)
		};
	}
	else if (bSignature)
	{
		CmdConfirm.YesText = MCPlainText(MCLang(TEXT("chat.copy"))); // GUI_COPY_TO_CLIPBOARD (CommonComponents.java:22; CPL:2554)
		CmdConfirm.Callback = [this, Command, Back](bool bYes)
		{
			if (bYes) { CmdConfirmBookWasOpen = false; FPlatformApplicationMisc::ClipboardCopy(*(TEXT("/") + Command)); } // yes -> keyboardHandler.setClipboard("/" + command) (CPL:2555)
			Back(); // setScreen(screenAfterCommand) (CPL:2556); no -> setScreen(currentScreen) (CPL:2528-2530)
		};
	}
	else
	{
		CmdConfirm.YesText = MCPlainText(MCLang(TEXT("multiplayer.confirm_command.run_command"))); // BUTTON_RUN_COMMAND (CPL:357)
		CmdConfirm.Callback = Send; // yes -> send + setScreen(screenAfterCommand) (CPL:2541-2544), no -> setScreen(currentScreen)
	}
	CmdConfirm.NoText = MCPlainText(MCLang(Prev != EKind::None || CmdConfirmBookWasOpen || CmdConfirmChatWasOpen ? TEXT("gui.back") : TEXT("gui.cancel"))); // currentScreen != null -> GUI_BACK (CPL:2535; CommonComponents.java:18)
	Kind = EKind::ConfirmCommand; // gui.setScreen(confirmScreen) (CPL:2521-2523)
}

// WIN_GAME (ClientPacketListener.handleGameEvent -> :1457-1461)
// under the project content dir like the other data files (MCEnvironment.cpp:55 pattern).
void FMCGameScreens::OpenWin()
{
	const FString DataDir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data");
	Win.Open(true, DataDir / TEXT("texts/end.txt"), DataDir / TEXT("texts/credits.json"), DataDir / TEXT("texts/postcredits.txt"),
		Conn ? Conn->GetUsername() : FString());
	bWinOpen = true;
	Kind = EKind::Win;
}

// onFinished (:1458-1460): send ServerboundClientCommandPacket(PERFORM_RESPAWN) — ordinal 0 (m264 ServerboundClientCommandPacket.java:40) — then setScreen(null).
void FMCGameScreens::FinishWin()
{
	if (Conn) Conn->SendClientCommand(0);
	bWinOpen = false;
	Close();
}

static FAutoConsoleCommand MCTestWinCmd(TEXT("mc.test.win"), TEXT("mc.test.win - opens the end poem"), FConsoleCommandDelegate::CreateLambda([] { GMCGameScreens.OpenWin(); }));
