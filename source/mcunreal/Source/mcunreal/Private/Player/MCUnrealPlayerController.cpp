#include "MCUnrealPlayerController.h"
#include "MCMem.h"
#include "Render/MCEnter.h"
extern int32 GMCCameraFog;
#include "RHIGlobals.h"
#include "Net/MCProtocol.h"
#include "Render/MCLook.h"
#include "Render/MCPrepareShaders.h"
#include "Render/MCUpscale.h"
#include "Render/MCAtlasLayout.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Entity/MCGpuModels.h"
#include "GameFramework/GameUserSettings.h" // Q283: GetFullscreenMode — the launch window mode MCApplyMcOptions remembers
#include "Engine/GameViewportClient.h"
#include "Framework/Application/NavigationConfig.h"
#include "Net/MCAccount.h"
#include "Gui/MCOwnLogo.h"
#include "Render/MCHidden.h"
#include "Render/MCSectionGraph.h"
#include "Render/MCPlainView.h"
#include "Widgets/SWindow.h" // Q362: window title (SWindow::SetTitle, SWindow.h:458-464) + the focus handle (GetNativeWindow, :587)
#include "Engine/PostProcessVolume.h" // Q264: the spectated entity post effect rides an unbound APostProcessVolume
#include "HAL/FileManager.h"
#include "DynamicRHI.h"
#include "Misc/FileHelper.h"
#include "Misc/ConfigCacheIni.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "MCUnreal.h"
#include "Player/MCHand.h"
#include "Player/MCDebugKeys.h"   // Q239: F3 debug combos (handleDebugKeys), F4 game mode switcher, debug crash countdown
#include "Player/MCPhysics.h"
#include "Player/MCOwnRide.h"       // Q69: the own player rides a vehicle (boat/mount sim + sendChanges packets)
#include "Player/MCOwnBody.h"       // Q66: own body in third person (TickEntities + UpdateMcView)
#include "Entity/MCEntityKeys.generated.h"
#include "Thread/MCCrashNotes.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCSpecialBlocks.h" // Q150: MCSpecial::Data — the command/structure/jigsaw block entity data for the edit screens (LP:637-655)
#include "World/MCParticleHooks.h"
#include "World/MCParticles.h"
#include "World/MCBlockFx.h"
#include "World/MCEnvironment.h"
#include "World/MCBorderWall.h" // Q428: MCBorderWall_Update — the world border wall strips (WorldBorderRenderer.java)
#include "Render/MCChunkActor.h"
#include "Render/MCSkyRenderer.h"
#include "Render/MCOutline.h"
#include "Render/MCPostEffects.h" // Q307 item 2: the server-sent post effect list joins requestedPostEffects (GameRenderer.java:425-427)
#include "Render/MCTextureUtil.h" // Q375: MCEncodeBGRAtoPNG / MCAtlasPixels — the F3+S dynamic texture dump (KeyboardHandler.java:290-300)
#include "World/MCMapStore.h"     // Q375: MCMap_Find / MCMap_Pixels — the filled maps join the F3+S dump
#include "Containers/Ticker.h"    // Q375: FTSTicker — the F3+L 10s profiling recorder (Minecraft.java:1594-1650)
#include "Gui/MCTooltip.h" // GMCLEffects: active potion effects
#include "GameFramework/PlayerInput.h"
#include "GameFramework/InputSettings.h"
#include "Engine/Console.h"
#include "Gui/MCHudWidget.h" // P5H HUD widget creation (TASK-P5H)
#include "Gui/MCEditBox.h"   // FMCBoxInput: the held left button
#include "Engine/LocalPlayer.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Gui/MCGuiDraw.h"   // Q77: MCGui_Scale — window px -> gui px for book/sign/advancements clicks (same math as MCHudWidget.cpp:67)
#include "Gui/MCScreenWidget.h" // P5INV container screen widget (TASK-P5INV)
#include "Gui/MCWheel.h"
#include "Gui/MCOwnCrash.h"
#include "Gui/MCScreen.h" // P5INV GMCScr screen state + click/close API
#include "Gui/MCSpectatorGui.h"
#include "Gui/MCCreativeClicks.h" // Q134: MCCreative_Run carries the creative slotClicked calls out as ServerboundSetCreativeModeSlot packets
#include "Thread/MeshJobPool.h"
#include "Player/MCOptions.h"     // Q134: GMCOptions.operatorItemsTab — OP_BLOCKS tab gate (CMIS.java:222-224)
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"       // Q364: GMCNarrator — the Ctrl+B narrator cycle (KeyboardHandler.java:497-504)
#include "Gui/MCTutorial.h" // Q363: MCTutorialTick — the one tutorial.tick call per game tick (Minecraft.java:1963)
#include "HAL/PlatformApplicationMisc.h"
#include "Gui/MCIme.h" // MCIme_TypedChar
#include "Gui/MCLecternScreen.h" // Q135: FMCLecternScreen::ButtonAt — lectern Done / Take Book / page-arrow hit test (LS:56-76)
#include "UnrealEngine.h" // FSystemResolution
#include "Net/MCServerSleep.h"
#include "Net/MCOwnServer.h"
#include "Player/MCRegionalNotices.h"
#include "Net/MCLanShare.h"
#include "World/MCItemModels.h" // MCItemModels::TickSheet
#include "Net/MCServerPacks.h" // no join timeout while a pack downloads
#include "Gui/MCGameScreens.h" // Q132: pause / stats / in-bed screens + DisconnectedScreen (GMCGameScreens)
#include "Gui/MCHudState.h" // P5INV GMCHudState hotbar read for SWAP buttonNum + P7S hurt watch (Health drop)
#include "Gui/MCRealms.h" // MCRealms_InRealm
#include "UnrealEngine.h" // FSystemResolution
#include "Gui/MCMainMenu.h" // P6M boot states + menu widget (TASK-P6M)
#include "Gui/MCErrorScreens.h" // Q362: the menu notice-screen flags — MCToggleFriendsKey's Title/Pause gate (Minecraft.java:2455-2457)
#include "Gui/MCChat.h" // P6M chat store + F3 toggle (TASK-P6M)
#include "Gui/MCDebugCharts.h" // Q326: MCDChart_Toggle* for the F3+1/2/3 chart keys (KeyboardHandler.java:343-356)
#include "Gui/MCDebugOptionsScreen.h" // Q356: GMCDebugOptionsScreen — the F3+F6 debug options screen (KeyboardHandler.java:259-271)
#include "Framework/Application/SlateApplication.h" // P6M chat keyboard focus
#include "Net/MCConnection.h"
#include "Net/MCDialog.h"   // Q238: FMCDialog::ParseDialog — quick actions dialog (Minecraft.java:2115-2124)
#include "Net/MCTagStore.h" // Q238: GMCTags.Find — minecraft:dialog registry ids (DialogTags.java:8-9)
#include "Sound/MCSoundManager.h" // P7S: step/fall/hurt hooks + per-tick listener context
#include "Sound/MCSoundLoops.h" // Q279: MCSoundLoops::MusicToastIfNeeded (MusicManager.showNowPlayingToastIfNeeded, MusicManager.java:89-94)
#include "Generated/MCSoundMap.generated.h" // P7S: network->global state id + state name tables (step block underfoot)
#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityHitboxes.h"    // Q209: GMCRenderHitboxes toggle for F3+B
#include "Render/MCChunkBorders.h"      // Q267: MCChunkBorders_Draw for F3+G (GMCChunkBordersOn in MCDebugKeys.h)
#include "Gui/MCProfiler.h"
#include "Render/MCDebugOverlays.h"     // Q395: MCDebugOverlays_Draw — the F3+F6 water/heightmap/solid-face/collision-box overlays
#include "Entity/MCEntityMotion.h"      // Q51a: per-tick entity movement sim
#include "Entity/MCProjectileMotion.h"  // Q51a: projectile movement sim
#include "Entity/MCBabyDims.h"
#include "Entity/MCEyeHeight.h"     // Q485b: MCEntity_EyeHeight — the camera entity's eye height
#include "Player/MCSolids.h"
#include "Entity/MCSpearAnim.h" // Q297: MCSpear_Of — spears carry USE_EFFECTS (true, false, 1.0F) (Item.java:570)
#include "Entity/MCBodyPose.h"      // Q170: MCBody_BedOrientation — the sleeping camera's bed direction (LivingEntity.getBedOrientation :3851-3854)
#include "Entity/MCRiders.h"            // Q51a: Entity.rideTick passenger placement
#include "Entity/MCEntityPush.h"        // Q468: ClientLevel.getPushableEntities — mobs/boats/remote players shove the local player
#include "Entity/MCEntityParticlesA.h"  // Q51a: per-tick entity particles A
#include "Entity/MCEntityParticlesB.h"  // Q51a: per-tick entity particles B
#include "World/MCWorldManager.h"
#include "Player/MCPlaceState.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h" // Q317: UMaterialInstanceDynamic::Create for the spectator post blendable (UE 5.9: Engine/Public/Materials/)
#include "Render/MCTargeting.h" // TASK-COMBAT JOB 1: block selection outline
#include "Gui/MCDeathScreen.h"  // TASK-COMBAT JOB 4: death screen globals + widget
#include "Gui/MCHudChat.h"      // Q300 #14: FMCChatRunEv GMCDeathCauseEvs extern (MCHudChat.h:24-45)
#include "Generated/MCItemIcons.generated.h" // TASK-COMBAT: item wire-id -> name (attack/eat logs)
#if PLATFORM_WINDOWS
#include <Windows.h> // Q283: GetLastInputInfo + EnumWindows/IsIconified for the FramerateLimitTracker port
#endif

static int32 GEntTrace = 0; static FAutoConsoleVariableRef CVarEntTrace(TEXT("mc.test.enttrace"), GEntTrace, TEXT("Log every entity position for this many ticks (tests)."));
int32 GMCameraType = 0; // Q54: mirror of McCameraType for the HUD crosshair gate (Hud.java:434 isFirstPerson)
static TAutoConsoleVariable<FString> CVarMCConnectHost(
	TEXT("mc.connect.host"), TEXT("127.0.0.1"),
	TEXT("Server to auto-connect to on BeginPlay. Empty = don't connect."));

static TAutoConsoleVariable<FString> CVarMCConnectPort(
	TEXT("mc.connect.port"), TEXT("25599"),
	TEXT("Server port."));

static TAutoConsoleVariable<FString> CVarMCUsername(
	TEXT("mc.username"), TEXT("Player"),
	TEXT("Offline-mode username."));

static TAutoConsoleVariable<int32> CVarMCNetAutoJoin(
	TEXT("mc.net.autojoin"), 0,
	TEXT("P6M: 1 = old behavior — auto-connect on BeginPlay (lands in PLAY). 0 = default boot flow: "
	     "launch lands in MENU; Singleplayer boots the bundled Paper server -> Joining -> PLAY, "
	     "Multiplayer opens the server list (TASK-P6M JOB 1)."));

static TAutoConsoleVariable<int32> CVarMCNetReconnect(
	TEXT("mc.net.reconnect"), 0,
	TEXT("LANG2 run15: change-triggered mid-run reconnect (same poll pattern as mc.test.respawn). "
	     "Setting non-zero while not IsInPlay re-fires ConnectToMinecraftServer — recovers from a "
	     "ZFAIL-storm disconnect (run 14: the tp8 chunk burst stomped InBuf deflate bytes, the varint "
	     "desync killed the session at driver ~90.9s, and every later rcon said 'No entity was found')."));

static TAutoConsoleVariable<int32> CVarMCChatSpam(
	TEXT("mc.chat.spam"), 10,
	TEXT("P6M: number of chat lines kept on the HUD bottom-left (vanilla last-10 render window, "
	     "ChatComponent.java:136-153). Gate GP4 floods 11+ messages to prove the oldest scrolls off."));

static TAutoConsoleVariable<int32> CVarMCFly(
	TEXT("mc.fly"), 1,
	TEXT("1 = creative-style fly cam for the P2 world-render test (no collision yet)."));

static TAutoConsoleVariable<int32> CVarMCSnd(
	TEXT("mc.snd.enable"), 1,
	TEXT("P7S: 1 = vanilla sound playback (step/fall/hurt hooks + listener context). Packet-driven "
	     "break/hit/place sounds in MCSoundManager are independent of this cvar."));

// --- B123 test-harness debug cvars (documented per TASK-B: input-driven checks simulated) ---
static TAutoConsoleVariable<int32> CVarMcPhysics(
	TEXT("mc.physics"), 1, TEXT("1 = vanilla player physics (Player/MCPhysics), 0 = old ground-snap test movement."));
static TAutoConsoleVariable<FString> CVarMcKey(
	TEXT("mc.key"), TEXT(""), TEXT("Keys held for tests, space separated: w a s d jump sneak sprint attack use."));
static TAutoConsoleVariable<FString> CVarMcKeySeq(
	TEXT("mc.keyseq"), TEXT(""), TEXT("Timed key script for tests: \"jump*2 none*3 w+sprint*20\" (keys*ticks). Runs once, then mc.key applies again."));
static TAutoConsoleVariable<FString> CVarMcLook(
	TEXT("mc.look"), TEXT(""), TEXT("Set the look once: \"yaw pitch\" in Minecraft degrees."));
static TAutoConsoleVariable<float> CVarMcFov(TEXT("mc.fov"), 70.0f, TEXT("options.fov: vertical field of view in degrees."));
static TAutoConsoleVariable<float> CVarMcSensitivity(TEXT("mc.sensitivity"), 0.5f, TEXT("options.sensitivity, 0..1."));
static TAutoConsoleVariable<int32> CVarMcBob(TEXT("mc.bobview"), 1, TEXT("options.viewBobbing."));
static TAutoConsoleVariable<int32> CVarMcPhysLog(TEXT("mc.physics.log"), 0, TEXT("1 = log position, velocity and flags every tick."));

// Q408: the debug modifier follows key.debug.modifier (KeyboardHandler.java:465 options.keyDebugModifier.isDown());
// EKeys::Invalid when unbound, and IsInputKeyDown(Invalid) never matches — like KeyMapping.isDown on unknown.
static FKey MCDModifierKey() { return MCBoundKey(TEXT("key.debug.modifier")); }

static TAutoConsoleVariable<int32> CVarTestMove(
	TEXT("mc.test.move"), 0,
	TEXT("1 = simulate walking: advance MC position 0.05 blocks per 20Hz tick along the view direction."));

static TAutoConsoleVariable<float> CVarTestSpin(
	TEXT("mc.test.spin"), 0.0f,
	TEXT("Degrees per second of MC yaw rotation applied per game tick (rot packets)."));

static TAutoConsoleVariable<float> CVarTestPitch(
	TEXT("mc.test.pitch"), 0.0f,
	TEXT("Absolute MC pitch (degrees, + = down) applied when the value changes; for aiming "
	     "entity gates deterministically. Mirrors the mc.test.spin yaw harness."));

static TAutoConsoleVariable<int32> CVarInteract(
	TEXT("mc.interact"), 0,
	TEXT("0=off 1=break mode 2=place mode (FMCBlockInteractor, MultiPlayerGameMode replica)."));

static TAutoConsoleVariable<int32> CVarTestHold(
	TEXT("mc.test.hold"), 0,
	TEXT("1 = simulate primary-button held (drives destroy start/continue/abort)."));

static TAutoConsoleVariable<float> CVarTestDestroyRate(
	TEXT("mc.test.destroyrate"), 0.0066667f,
	TEXT("Per-tick getDestroyProgress delta. Default = bare-hand stone: 1.0/1.5/100 "
	     "(BlockBehaviour.getDestroyProgress :345-354) => ~150 ticks."));

static TAutoConsoleVariable<int32> CVarTestPlaceEvery(
	TEXT("mc.test.placeevery"), 20,
	TEXT("Ticks between USE_ITEM_ON packets in place mode (synthetic click rate)."));

static TAutoConsoleVariable<int32> CVarTestSlot(
	TEXT("mc.test.slot"), 0,
	TEXT("Hotbar slot sent via SET_CARRIED_ITEM before placing (ensureHasSentCarriedItem)."));

static TAutoConsoleVariable<int32> CVarTestCmdFile(
	TEXT("mc.test.cmdfile"), MC_PUBLIC ? 0 : 1,
	TEXT("1 = poll Saved/mc_cmd.txt; each changed line runs as a console command (test orchestration)."));

// P6M: which file inside Saved/ the harness polls. Parallel agent sessions share
// Saved/mc_cmd.txt and keep overwriting each other's lines; setting this to a per-run
// name (e.g. mc_cmd_p6m.txt) isolates one editor's command stream.
static TAutoConsoleVariable<FString> CVarTestCmdFilePath(
	TEXT("mc.test.cmdfile.path"), TEXT("mc_cmd.txt"),
	TEXT("Saved/-relative filename that mc.test.cmdfile polls for console commands."));

static TAutoConsoleVariable<int32> CVarTestDumpMove(
	TEXT("mc.test.dumpmove"), 0,
	TEXT("N = hex-dump the next N outbound frames to the log (wire debug)."));

static TAutoConsoleVariable<FString> CVarTestChat(
	TEXT("mc.test.chat"), TEXT(""),
	TEXT("Non-empty = send this exact text as ServerboundChatPacket (0x09) once, then clear. "
	     "Server echo '<Player> <text>' in server log proves serverbound play dispatch + ID mapping."));

static TAutoConsoleVariable<FString> CVarTestCmd(
	TEXT("mc.test.cmd"), TEXT(""),
	TEXT("Non-empty = send this exact string as ServerboundChatCommandPacket (SB 0x07, [utf command] only, "
	     "m264 ServerboundChatCommandPacket.java:10-20). handleChatCommand (ServerGamePacketListenerImpl "
	     ":1566-1571) is fully ungated (no lastSeen, no hasClientLoaded): '/list' executes and answers via "
	     "ClientboundSystemChatPacket (CB wire 0x7D) — cleanest end-to-end SB discriminator."));

static TAutoConsoleVariable<int32> CVarTestReLoaded(
	TEXT("mc.test.reloaded"), 0,
	TEXT("N = send N ServerboundPlayerLoadedPacket (0x2C) frames on change. The server gates movement on "
	     "hasClientLoaded() (clientLoadedTimeoutTimer starts at 60, only decremented by ServerPlayer.tick; "
	     "ServerGamePacketListenerImpl :2261-2277). If the join-time 0x2C is dropped, moves are silently "
	     "ignored forever; re-sending re-arms markClientLoaded (:567)."));

static TAutoConsoleVariable<int32> CVarTestPing(
	TEXT("mc.test.ping"), 0,
	TEXT("N = send N ServerboundPingRequestPacket (0x26, [long time]) with distinct timestamps. handlePingRequest "
	     "(ServerGamePacketListenerImpl :1839) replies ClientboundPongResponsePacket (CB play wire 0x40, per "
	     "GameProtocols CLIENTBOUND order). A received RXCB 0x40 proves serverbound PLAY packets are decoded AND "
	     "dispatched to listener handlers; silence means the drop is before handler dispatch."));

static TAutoConsoleVariable<int32> CVarTestRespawn(
	TEXT("mc.test.respawn"), 0,
	TEXT("N = send N ServerboundClientCommandPacket (0x0C, [varint action=0 PERFORM_RESPAWN]) frames on change. "
	     "Server handleClientCommand (ServerGamePacketListenerImpl :1929): if player Health<=0 -> "
	     "PlayerList.respawn + restartClientLoadTimerAfterRespawn (:2279: waitingForRespawn=false, "
	     "clientLoadedTimeoutTimer=60). Our join-time player has Health=0.0f persisted from a prior Phantom death; "
	     "if die()/markClientUnloadedAfterDeath ran (waitingForRespawn=true), hasClientLoaded() is false forever and "
	     "every move packet is silently ignored — Pos/Rotation frozen at spawn. PERFORM_RESPAWN clears the gate."));

// --- P5F font + inventory cvars (TASK-P5F) ---
static TAutoConsoleVariable<FString> CVarFontDebugText(
	TEXT("mc.font.debugtext"), TEXT(""),
	TEXT("GF1: non-empty = draw this string at gui (4,4) white with 4-neighborhood-free "
	     "shadow (MCHudWidget DrawText). Compare glyph widths against the font atlas "
	     "advances (Tools/build_font.py, BitmapProvider.java:157)."));

static TAutoConsoleVariable<int32> CVarInvIcons(
	TEXT("mc.inv.icons"), 1,
	TEXT("1 = draw hotbar/offhand item icons from GMCHudState.Inventory (0x13/0x15), "
	     "0 = hotbar sprites only (GF5 A/B regression). Icons gated additionally on "
	     "bInventoryEverArrived + mcitems.png load."));

static TAutoConsoleVariable<int32> CVarInvLog(
	TEXT("mc.inv.log"), 0,
	TEXT("1 = log every 0x13/0x14/0x15 container parse (GF4), independent of mc.test.reloaded."));

// --- P5INV container screen cvars (TASK-P5INV) ---
static TAutoConsoleVariable<int32> CVarInvClickSlot(
	TEXT("mc.inv.clickslot"), -1,
	TEXT("One-shot container click on change: slot index to click (0..N-1 for the open screen; "
	     "-999/-1000 = drop carried, AbstractContainerMenu.doClick :396-412; -2 = hit-test the "
	     "current cursor (mc.inv.cursorx/y override or live mouse) and click whatever slot is "
	     "under it). -1 = no fire."));

static TAutoConsoleVariable<int32> CVarInvButton(
	TEXT("mc.inv.button"), 0,
	TEXT("buttonNum for the mc.inv.clickslot fire: 0 = primary, 1 = secondary (both are "
	     "isContainerClickButton per AbstractContainerMenu.doClick :336-352). SWAP uses 0-8 = hotbar."));

static TAutoConsoleVariable<int32> CVarInvInput(
	TEXT("mc.inv.input"), 0,
	TEXT("containerInput for the mc.inv.clickslot fire: 0 = normal click, 1 = shift-click "
	     "(QUICK_MOVE, AbstractContainerMenu.ContainerInput enum)."));

static TAutoConsoleVariable<float> CVarInvCursorX(
	TEXT("mc.inv.cursorx"), -1.0f,
	TEXT("GUI-space cursor X override for the mc.inv.clickslot fire (>= 0 enables "
	     "GMCScr.bCursorGuiOverride so the simulated click lands where the gate wants it)."));

static TAutoConsoleVariable<float> CVarInvCursorY(
	TEXT("mc.inv.cursory"), -1.0f,
	TEXT("GUI-space cursor Y override (pair with mc.inv.cursorx)."));

static TAutoConsoleVariable<FString> CVarInvUseOnce(
	TEXT("mc.inv.useonce"), TEXT(""),
	TEXT("One-shot right-click (ServerboundUseItemOnPacket 0x42): 'X Y Z Face' = the chest block "
	     "pos + face index (0..5) read from the PLACE useItemOn log line; fires once per change, "
	     "then clears. Bypasses the interactor (MCBlockInteractor is not owned here) so a chest can "
	     "be opened at an exact pos/face regardless of camera."));

static TAutoConsoleVariable<FString> CVarInvAction(
	TEXT("mc.inv.action"), TEXT(""),
	TEXT("One-shot ServerboundPlayerActionPacket (0x29): 'Action X Y Z Dir [Seq]' — Action is the "
	     "enum ordinal (m264 ServerboundPlayerActionPacket.Action :69-77: 0 START_DESTROY_BLOCK, "
	     "4 DROP_ALL_ITEMS, 5 DROP_ITEM, 6 RELEASE_USE_ITEM), Dir = face 0..5, Seq optional. "
	     "DROP_ITEM drops the held stack (handlePlayerAction :1344-1347) — RCON-visible inventory "
	     "change used to discriminate play-phase dispatch."));

static TAutoConsoleVariable<int32> CVarInvOpen(
	TEXT("mc.inv.open"), 0,
	TEXT("N>0 on change = open the survival inventory screen client-side (container id 0; the "
	     "server player's containerMenu starts as InventoryMenu(cid 0), no open packet needed)."));

static TAutoConsoleVariable<int32> CVarInvClose(
	TEXT("mc.inv.close"), 0,
	TEXT("N>0 on change = close the open screen: ServerboundContainerClosePacket 0x13 (cid), "
	     "same as Esc (AbstractContainerScreen :563-565, :720-727)."));

// --- P5H HUD cvars (TASK-P5H) ---
static TAutoConsoleVariable<int32> CVarGuiScale(
	TEXT("mc.gui.scale"), 0,
	TEXT("Max GUI scale for the HudWidget scale loop (Window.java:628-646). 0 = auto (vanilla "
	     "guiScale default); N>0 caps the loop at N."));

static TAutoConsoleVariable<int32> CVarHudAir(
	TEXT("mc.hud.air"), -1,
	TEXT("Air bubbles: -1 = auto (client-compute: eye-in-water probed from chunk blocks each tick "
	     "+ local air decay/refill); 0..300 = override air ticks for drawing (gate G5)."));

static TAutoConsoleVariable<int32> CVarHudArmor(
	TEXT("mc.hud.armor"), 0,
	TEXT("Armor points override (Hud.java:787 draws only when > 0). 0 = derive from SET_EQUIPMENT "
	     "(0x69) piece count x mc.hud.armor.points."));

static TAutoConsoleVariable<int32> CVarHudArmorPoints(
	TEXT("mc.hud.armor.points"), 2,
	TEXT("Armor points per piece when derived from SET_EQUIPMENT — flat approximation; per-material "
	     "defense values would need the item registry (not synced to this client)."));

static TAutoConsoleVariable<int32> CVarHudSlot(
	TEXT("mc.hud.slot"), -1,
	TEXT("Hotbar selection override 0..8; -1 = use the SET_HELD_SLOT (0x6C) packet value (gate G6)."));

static TAutoConsoleVariable<int32> CVarHudHungerFood(
	TEXT("mc.hud.hungerfood"), 0,
	TEXT("1 = draw hunger-effect food sprites (food_*_hunger, Hud.java:929-937). The effect registry "
	     "is not synced; gate G3 drives this cvar while the hunger effect runs."));

static TAutoConsoleVariable<float> CVarHudAttackStrength(
	TEXT("mc.hud.attackstrength"), -1.0f,
	TEXT("Attack-indicator strength 0..1 (-1 = hidden). Vanilla derives it from the living-entity "
	     "crosshair target — not reachable from this client — so it is cvar-driven (gate G7)."));

static TAutoConsoleVariable<int32> CVarHudAttackIndicator(
	TEXT("mc.hud.attackindicator"), 0,
	TEXT("0 = crosshair attack variant (vanilla default), 1 = hotbar variant (Hud.java:591-603)."));

// P5H: deferred HUD widget creation. CreateWidget<UMCHudWidget> requires an owning PC that IsLocalPlayerController()
// with a ULocalPlayer attached; at frame-0 BeginPlay that does not hold yet in -game standalone (observed PIE error
// "Only Local Player Controllers can be assigned to widgets" — APlayerController::IsLocalPlayerController classifies
// via Cast<ULocalPlayer>(Player) when no net driver, PlayerController.cpp:337-345). Retry on the next tick until it
// does (bounded: 600 ticks = 10 s).
static void MCTryCreateHudWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { MCTryCreateHudWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCHudWidget* HudWidget = CreateWidget<UMCHudWidget>(Self, UMCHudWidget::StaticClass()))
	{
		HudWidget->SetConnection(Self->Connection);
		HudWidget->AddToViewport(0);
		if (UMCHudTopWidget* Top = CreateWidget<UMCHudTopWidget>(Self, UMCHudTopWidget::StaticClass())) { Top->SetConnection(Self->Connection); Top->AddToViewport(5); } // above every screen (Gui.java:220-244)
		UE_LOG(LogMCUnreal, Log, TEXT("P5H HUD widget created (%s) after %d tick retries"), *HudWidget->GetName(), RetryCount);
	}
}

// P5INV: same deferred pattern as MCTryCreateHudWidget (:163-179) for the container screen widget.
// ZOrder 1 = painted above the HUD (inventory covers the hotbar area; vanilla InventoryScreen
// draws its own hotbar row, AbstractContainerScreen.java).
static void MCTryCreateScreenWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->ScreenWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { MCTryCreateScreenWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCScreenWidget* Screen = CreateWidget<UMCScreenWidget>(Self, UMCScreenWidget::StaticClass()))
	{
		Screen->SetConnection(Self->Connection);
		Screen->AddToViewport(1);
		Self->ScreenWidget = Screen;
		UE_LOG(LogMCUnreal, Log, TEXT("P5INV screen widget created (%s) after %d tick retries"), *Screen->GetName(), RetryCount);
	}
}

// P6M: same deferred pattern for the main menu widget. ZOrder 2 = painted above the screen
// widget and HUD (the menu's NativePaint gates on GMCBootState == Menu/ServerStarting; the HUD
// gates on Playing — they never both draw).
static void MCTryCreateMenuWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->MenuWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { MCTryCreateMenuWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCMainMenuWidget* Menu = CreateWidget<UMCMainMenuWidget>(Self, UMCMainMenuWidget::StaticClass()))
	{
		Menu->SetConnection(Self->Connection);
		Menu->AddToViewport(2);
		Self->MenuWidget = Menu;
		UE_LOG(LogMCUnreal, Log, TEXT("P6M menu widget created (%s) after %d tick retries"), *Menu->GetName(), RetryCount);
		IFileManager::Get().Delete(*(FPaths::ProjectSavedDir() / TEXT("vulkan_starting")), false, true, true); UE_LOG(LogMCUnreal, Log, TEXT("GRAPHICS: %s"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none")); // play.bat: the chosen graphics API works
	}
}

// The title screen comes when Mojang has said that the account owns the game (Net/MCAccount.h MCOwner_*). A no ends the program there, so there is nothing to do here but wait.
static void MCWaitForOwner(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf)
{
	if (MCOwner_Ok()) { MCTryCreateMenuWidget(WeakSelf, 0); return; } AMCUnrealPlayerController* const Self = WeakSelf.Get(); if (!Self || !Self->GetWorld()) return;
	Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>([WeakSelf]() { MCWaitForOwner(WeakSelf); }));
}

// --- P4 entity debug cvars (TASK-P4 item 4) ---
static TAutoConsoleVariable<int32> CVarDebugEntities(
	TEXT("mc.debug.entities"), 0,
	TEXT("1 = log entity spawns/positions/teleports/removes/data to the log (FMCEntityStore.bDebugLog)."));

static TAutoConsoleVariable<int32> CVarDebugPlayerModel(
	TEXT("mc.debug.playermodel"), 0,
	TEXT("1 = client-side-only steve model actor 5 blocks ahead of the camera (TASK-P4 E4). "
	     "Not a server entity — pure local visual for model/UV verification."));

static TAutoConsoleVariable<FString> CVarTestTp(
	TEXT("mc.test.tp"), TEXT(""),
	TEXT("TEXA4 T4: one-shot teleport \"X Y Z [yaw pitch]\" (MC coords). Consumed and cleared "
	     "after each fire (consume-on-change, same pattern as mc.test.pitch)."));

// --- P4F entity test cvars (TASK-P4F GA1/GA3/GA4/GA5). All one-shot: consume-on-change,
// cleared after firing (mc.test.tp pattern :866-888). Synthetic spawns are needed because the
// Paper 26.4 server sends ZERO entity lifecycle packets to this client (wirebridge note,
// MCWorldManager.cpp:842-858) — RCON summon/tp/kill produce no ADD_ENTITY/MOVE/REMOVE.
static TAutoConsoleVariable<FString> CVarEntSpawnPig(
	TEXT("mc.ent.spawnpig"), TEXT(""),
	TEXT("P4F GA1/GA5: one-shot \"[X Y Z [yaw [type [ground]]]]\" (MC coords) synthesizes a mob "
	     "record into FMCEntityStore (eid 90000+) so the 20Hz anim tick walks it. Default pos = 5 "
	     "blocks in front of the eye, yaw = camera yaw, type pig, ground 1. GA2: type zombie = "
	     "raised arms (AnimationUtils.java:67-89), type chicken ground 0 = wing flap (Chicken.java:"
	     "121-133). Consumed after firing."));
static TAutoConsoleVariable<FString> CVarEntPigDrive(
	TEXT("mc.ent.pigdrive"), TEXT(""),
	TEXT("P4F GA1: one-shot \"[eid] [blocksPerTick]\" — drives the pig: every 20Hz tick moves it "
	     "`blocksPerTick` along its MC yaw dir (-sin yaw, 0, cos yaw), feeding updateWalkAnimation "
	     "distance (LivingEntity.java:2662-2665). Default eid = last mc.ent.spawnpig, speed 0.15 "
	     "(0 = stop). Consumed after firing."));
static TAutoConsoleVariable<FString> CVarEntHurt(
	TEXT("mc.ent.hurt"), TEXT(""),
	TEXT("P4F GA3: one-shot \"[eid]\" applies the ClientboundDamageEvent effect locally "
	     "(LivingEntity.java:2071-2082): hurtTime=10 (0.5s red tint), Anim.Speed=1.5, ambient "
	     "timer reset (-80, Mob.java:308-318), pig hurt sound. Default eid = last synth pig. "
	     "Consumed after firing."));
static TAutoConsoleVariable<FString> CVarEntSpawnItem(
	TEXT("mc.ent.spawnitem"), TEXT(""),
	TEXT("P4F GA4: one-shot \"[X Y Z [itemWireId [count]]]\" synthesizes an item entity "
	     "(TypeName \"item\", synched-data key 0 = ITEM_STACK serializer 7). Default itemWireId "
	     "1035 (diamond, Items.java declaration order), count 1, pos in front of eye. "
	     "Consumed after firing."));
static TAutoConsoleVariable<int32> CVarEntAnimLog(
	TEXT("mc.ent.animlog"), 0,
	TEXT("P4F GA1: 1 = per-20Hz-step log of walk state + applied right_hind_leg.xRot vs the "
	     "QuadrupedModel.java:68-71 formula cos(pos*0.6662)*1.4*speed (epsilon check)."));
static TAutoConsoleVariable<FString> CVarEntRemove(
	TEXT("mc.ent.remove"), TEXT(""),
	TEXT("P4F GA3: one-shot \"[eid]\" — FMCEntityStore.Remove + OnEntityRemove (same path as the "
	     "PLAY_CB_REMOVE_ENTITIES dispatch, MCConnection.cpp). The Paper 26.4 server sends zero "
	     "entity lifecycle packets, so this is the only way to exercise removal on a synth entity. "
	     "Default eid = last mc.ent.spawnpig. Consumed after firing."));
static TAutoConsoleVariable<FString> CVarEntSeedPad(
	TEXT("mc.ent.seedpad"), TEXT(""),
	TEXT("P4F GA6: one-shot — seeds the server-side-verified terrain into the Conn chunk copy "
	     "(raycast source; MCConnection GetBlockStateAt) AND WorldManager (visual mesh): 3x3 stone "
	     "pad y=72 MC X -475..-473 / Z 283..285 (state id 1) + chest (-472,72,284) (state id 5543). "
	     "Workaround: the Paper 26.4 server serializes every section of the join chunk (-30,17) as "
	     "empty (raw 0x2F: 24x8B `00 00 00 00 00 00 00 2a`, nonEmptyBlockCount=0) despite the blocks "
	     "existing server-side (RCON data get block finds the chest), and sends zero 0x09 "
	     "BLOCK_UPDATE. Consumed after firing."));
static TAutoConsoleVariable<FString> CVarEntSndBreak(
	TEXT("mc.ent.sndbreak"), TEXT(""),
	TEXT("P4F GA6: one-shot — synthesizes the block-break sound for the block under the crosshair "
	     "via MCSoundManager::OnLevelEvent(2001, stateId, pos) (LevelEventHandler.java:266-277: "
	     "volume (set.volume+1)/2, pitch set.pitch*0.8) and zeroes the same pos in the Conn chunk "
	     "copy (the interactor's local destroy only writes WorldManager). Workaround: the server "
	     "sends zero level events. Consumed after firing."));
static TAutoConsoleVariable<FString> CVarEntSndPlace(
	TEXT("mc.ent.sndplace"), TEXT(""),
	TEXT("P4F GA6: one-shot \"[stateId]\" — client-predicted place at hitPos + face normal "
	     "(ServerPlayerGameMode.useItemOn: BlockPos.relative(face)): writes stateId (default 1 = "
	     "stone) into Conn chunk copy + WorldManager, then plays the place sound via "
	     "MCSoundManager::OnBlockUpdate(pos, 0, stateId) (BlockItem.java:94-97 air->solid). "
	     "Workaround: interactor does no local place prediction and the server sends no 0x09. "
	     "Consumed after firing."));

// --- TASK-COMBAT cvars (JOB 1-4) ---
static TAutoConsoleVariable<int32> CVarCombatSlot(
	TEXT("mc.combat.slot"), -1,
	TEXT("Hotbar slot override for the viewmodel/eat FSM (-1 = GMCHudState.SelectedSlot from 0x6C)."));

// P4F synth state (file scope — MCUnrealPlayerController.h is off-limits per HARD CONSTRAINTS).
static int32 GP4FNextSynthEid = 90000;
static int32 GP4FLastPigEid = -1;
static float GP4FPigDriveSpeed = 0.0f; // >0 = drive pig each 20Hz tick; 0 = stopped

// P6M: the PC that owns the MC connection — set in BeginPlay, used by MCMenu_RequestConnect
// (Gui/MCMainMenu.cpp) so menu buttons can drive the connection without a widget->PC cycle.
static TWeakObjectPtr<AMCUnrealPlayerController> GMCConnectPC;

// The address of the last ConnectToMinecraftServer call, for the joinedFirstServer toast gate (TickMcGame):
// a world of the own bundled server (127.0.0.1:25600, MCMainMenu.cpp:1619) counts as single player.
static FString GMCConnectHost;
static int32 GMCConnectPort = 0;

// P6M (Gui/MCMainMenu.h): menu-initiated connect. Boot state -> Joining; the actual socket work
// goes through the owning PC's proven ConnectToMinecraftServer path.
void MCMenu_RequestConnect(const FString& Host, int32 Port)
{
	GMCBootState = EMCBootState::Joining;
	GMCMenuOptionsOpen = false; // Q142: the title options screen cannot stay open across the connect
	if (AMCUnrealPlayerController* PC = GMCConnectPC.Get())
	{
		PC->ConnectToMinecraftServer(Host, Port, CVarMCUsername.GetValueOnGameThread());
	}
	else
	{
		UE_LOG(LogMCUnreal, Error, TEXT("P6M: MCMenu_RequestConnect(%s:%d) — no connected PC"), *Host, Port);
	}
}

AMCUnrealPlayerController::AMCUnrealPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

static bool GMCTestMouseEvent = false; // an event of mc.test.mouse or mc.test.realkey is on its way
// -mcnoinput: automated tests ignore the real mouse and keyboard, so using the computer cannot disturb them.
class FMCNoInput : public IInputProcessor
{
public:
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent&, const FPointerEvent*) override { return !GMCTestMouseEvent; }
};

// The second press of a double click comes as its own event, on which the viewport does not take the mouse: the release of a drag that began with it and ended outside
// the window was lost and the button stayed down. It is a press like the first (MouseHandler.onButton :64-113 finds double clicks itself).
class FMCSecondPress : public IInputProcessor
{
public:
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& App, const FPointerEvent& E) override { App.ProcessMouseButtonDownEvent(nullptr, E); return true; } // the buttons are already marked, the window already has the mouse
};

// SDL_SetWindowMinimumSize(320, 240) (Window.java:148) in pixels; the engine wants its own units and forgets the window's border.
static void MCWindowMinimum()
{
#if PLATFORM_WINDOWS
	static float Last = 0.0f; const TSharedPtr<SWindow> Win = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; if (!Win || !Win->GetNativeWindow()) return;
	const float K = Win->GetDPIScaleFactor(); if (K <= 0.0f || K == Last) return; Last = K; // again on a monitor with another scale
	RECT Edge = { 0, 0, 0, 0 }; if (const HWND H = (HWND)Win->GetNativeWindow()->GetOSWindowHandle()) ::AdjustWindowRectEx(&Edge, ::GetWindowLong(H, GWL_STYLE), false, ::GetWindowLong(H, GWL_EXSTYLE));
	Win->SetSizeLimits(FWindowSizeLimits().SetMinWidth((320 + (Edge.right - Edge.left)) / K).SetMinHeight((240 + (Edge.bottom - Edge.top)) / K));
#endif
}

// Q142: mc.showSubtitles registers lazily inside the HUD draw (MCHud.cpp:790), so the cvar does
// not exist in the menu or before the first HUD paint — the value waits here and Tick applies it.
static double GMcSubsPending = -1.0;

// Q142: apply the loaded options (options.txt) to the game. Called from BeginPlay and when an
// options screen closes. Store-only keys (read at point of use): renderClouds, cloudRange,
// particles, chatVisibility/chatOpacity/chatColors/chatLinks/chatLineSpacing/chatScale/chatWidth/
// chatHeightFocused/chatHeightUnfocused/chatDelay, autoJump, toggleCrouch, toggleSprint,
// toggleAttack, toggleUse (TickMcPhysics sneak/sprint latch / MCActions.cpp:596-602), sprintWindow
// (MCPhysics.cpp:523), damageTiltStrength (camera, MCUnrealPlayerController.cpp Tick),
// mouseWheelSensitivity (MCHotbarNext/Prev), rotateWithMinecart (MCOwnRide), reducedDebugInfo
// (MCHudWidget.cpp DebugScreen), mainHand + modelPart_* (Self.Metadata below), fovEffectScale,
// narrator. Q283: enableVsync -> r.VSync, fullscreen/exclusiveFullscreen -> viewport window mode,
// maxFps + inactivityFpsLimit are applied per frame by MCTickFramerateLimit (FramerateLimitTracker port).
// Q280: gamma is read per tick (Env.Brightness in
// Tick), vignette + screenEffectScale are read in the HUD draw (MCHud.cpp), ao/cutoutLeaves/
// biomeBlendRadius sync to the mesher cvars + remesh-all below.
// The graphics API is chosen by the engine before any game code runs, from [D3DRHIPreference] PreferredRHI of GameUserSettings.ini: written here, used by the next start.
static void MCApplyGraphicsApi()
{
	{ // options.txt only, as in Java (GlDebug.java): how much the driver and the graphics code may write into the log. 0 nothing, 1 bad things (the default), 2 more, 3 all
		static int32 Told = -1; const int32 V = FMath::Clamp((int32)GMCOptions.Get(TEXT("glDebugVerbosity")), 0, 3);
		if (V != Told) { const bool bFirst = Told < 0; Told = V; if (GEngine && (V != 1 || !bFirst)) for (const TCHAR* Cat : { TEXT("LogRHI"), TEXT("LogD3D12RHI"), TEXT("LogVulkanRHI") }) GEngine->Exec(nullptr, *FString::Printf(TEXT("Log %s %s"), Cat, V == 0 ? TEXT("Off") : V == 1 ? TEXT("Warning") : V == 2 ? TEXT("Log") : TEXT("Verbose"))); }
	}
	const FString Want = GMCOptions.Get(TEXT("preferredGraphicsBackend")) != 0.0 && GMCOptions.Get(TEXT("preferDXGIPresent")) == 0.0 ? TEXT("vulkan") : TEXT("dx12"); /* Prefer DXGI Present: DirectX shows the picture. Unreal cannot draw with Vulkan and show with DirectX, so then it draws with DirectX as well */ FString Now; if (!GConfig) return;
	GConfig->GetString(TEXT("D3DRHIPreference"), TEXT("PreferredRHI"), Now, GGameUserSettingsIni); if (Now == Want || (Now.IsEmpty() && Want == TEXT("dx12"))) return;
	GConfig->SetString(TEXT("D3DRHIPreference"), TEXT("PreferredRHI"), *Want, GGameUserSettingsIni); GConfig->Flush(false, GGameUserSettingsIni);
	UE_LOG(LogMCUnreal, Log, TEXT("GRAPHICS: %s from the next start on"), *Want);
}

// Everything Minecraft draws is unlit, so the engine's own light, shadows and lens effects cost time and show nothing. Measured on 2026-12-26 with dev/tests/perf1.py: render thread 2.3 -> 1.4 ms,
// graphics card 0.97 -> 0.55 ms, picture unchanged (0.04 of 255). A ray traced preset will have to turn them on again here.
static void MCApplyEngineFeatures()
{
	static bool bDone = false; if (bDone) return; bDone = true;
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.0f, ECVF_SetByCode); // 0 lets the engine draw fewer pixels in a large window and stretch them: the picture was blurry (seen by the user on 2026-12-26)
	for (const TCHAR* Name : { TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"), TEXT("r.Shadow.Virtual.Enable"), TEXT("r.ShadowQuality"), TEXT("r.AmbientOcclusionLevels"), TEXT("r.DistanceFieldAO"), TEXT("r.VolumetricFog"),
		TEXT("r.SkyAtmosphere"), TEXT("r.BloomQuality"), TEXT("r.LensFlareQuality"), TEXT("r.DepthOfFieldQuality"), TEXT("r.MotionBlurQuality"), TEXT("r.SSR.Quality"), TEXT("r.Nanite") })
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) { if (V->GetInt() != 0) V->Set(0, ECVF_SetByCode); }
}

void MCApplyMcOptions()
{
	MCApplyEngineFeatures(); MCLook_Options(); MCUpscale_Options();
	{ // Potato: the world is drawn with three quarters of the pixels a side (the menus stay sharp), one worker, small stores of the engine. Everything goes back when another preset is chosen
		MCPlain_Hook(); static bool bWas = false; const bool bPotato = MCOptions_Potato() || MCPlain_On(); if (bPotato || bWas) { const auto Var = [](const TCHAR* N, float V) { if (IConsoleVariable* X = IConsoleManager::Get().FindConsoleVariable(N)) X->Set(V, ECVF_SetByCode); }; if (bPotato || !MCLook_On()) Var(TEXT("r.ScreenPercentage"), bPotato ? 75.0f : 100.0f); Var(TEXT("r.Streaming.PoolSize"), bPotato ? 128.0f : 1000.0f); Var(TEXT("r.RenderTargetPoolMin"), bPotato ? 64.0f : 400.0f); Var(TEXT("r.PSO.EvictionTime"), bPotato ? 30.0f : 60.0f); } bWas = bPotato;
	}
	{ // HDR: the engine's own output for such screens, only with the realistic look
		static int32 Now = 0; const FMCOption* Hd = GMCOptions.Find(TEXT("ultraHdr")); const int32 Want = Hd && Hd->Value > 0.0 && MCLook_On() && GRHISupportsHDROutput ? 1 : 0; if (Want != Now && GEngine && GEngine->GetGameUserSettings()) { Now = Want; GEngine->GetGameUserSettings()->EnableHDRDisplayOutput(Want != 0, 1000); UE_LOG(LogMCUnreal, Log, TEXT("HDR: %s"), Want ? TEXT("on") : TEXT("off")); }
	}
	MCApplyGraphicsApi(); GMCMeshJobPoolSetThreads(MCOptions_Potato() ? 1 : (int32)GMCOptions.Get(TEXT("workerThreads")));
	CVarMcFov.AsVariable()->Set((float)(GMCOptions.Get(TEXT("fov")) * 40.0 + 70.0), ECVF_SetByCode); // fov degrees = (int)(value * 40.0 + 70.0), slider 0..1 -> 70..110 (Options.java:819)
	CVarMcSensitivity.AsVariable()->Set((float)GMCOptions.Get(TEXT("mouseSensitivity")), ECVF_SetByCode); // options.mouseSensitivity (Options.java:1616)
	CVarMcBob.AsVariable()->Set(GMCOptions.Get(TEXT("bobView")) != 0.0 ? 1 : 0, ECVF_SetByCode); // options.viewBobbing, default true (Options.java:616)
	CVarGuiScale.AsVariable()->Set((int32)GMCOptions.Get(TEXT("guiScale")), ECVF_SetByCode); // options.guiScale, 0 = auto (Options.java:919-922)
	if (IConsoleVariable* RD = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.renderdistance")))
		RD->Set((int32)GMCOptions.Get(TEXT("renderDistance")), ECVF_SetByCode); // options.renderDistance chunks (Options.java:1515-1516, cvar MCConnection.cpp:1147)
	if (IConsoleVariable* Subs = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.showSubtitles")))
		Subs->Set(GMCOptions.Get(TEXT("showSubtitles")) != 0.0 ? 1 : 0, ECVF_SetByCode); // options.showSubtitles, default false (Options.java:573-575)
	else GMcSubsPending = GMCOptions.Get(TEXT("showSubtitles")); // HUD not painted yet — Tick applies it once the cvar exists
	if (IConsoleVariable* Clouds = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.env.clouds"))) Clouds->Set((int32)GMCOptions.Get(TEXT("renderClouds")), ECVF_SetByCode); // 0 off, 1 fast, 2 fancy
	if (IConsoleVariable* CloudRange = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.env.cloudrange"))) CloudRange->Set((int32)GMCOptions.Get(TEXT("cloudRange")), ECVF_SetByCode);
	// Q280: mesher options -> cvars (CVarMCAO MCChunkMesher.cpp:31-33, CVarMCCutoutLeaves +
	// CVarMCBiomeBlendRadius right below). ao/cutoutLeaves/biomeBlendRadius are baked at mesh
	// time, so a change remeshes every loaded chunk — Java rebuilds compiled geometry the same
	// way (LevelRenderer.java:1248-1270 invalidateCompiledGeometry; cutoutLeaves callback
	// Options.java:2032).
	const double AoOpt = GMCOptions.Get(TEXT("ao"));
	const double CutoutOpt = GMCOptions.Get(TEXT("cutoutLeaves"));
	const double BlendOpt = GMCOptions.Get(TEXT("biomeBlendRadius"));
	if (IConsoleVariable* AoC = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.render.ao"))) AoC->Set((int32)AoOpt, ECVF_SetByCode); // options.ao (Options.java:242-246, default 1)
	if (IConsoleVariable* CutC = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.render.cutoutleaves"))) CutC->Set((int32)CutoutOpt, ECVF_SetByCode); // options.cutoutLeaves (Options.java:221-226, default true)
	if (IConsoleVariable* BlendC = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.render.biomeblendradius"))) BlendC->Set((int32)BlendOpt, ECVF_SetByCode); // options.biomeBlendRadius (Options.java:475-478, 0..7 default 2)
	static double GMesherPrev[3] = { -1.0, -1.0, -1.0 }; // -1 = never applied; the BeginPlay call counts as changed but no chunks exist yet
	const bool bMeshOptsChanged = AoOpt != GMesherPrev[0] || CutoutOpt != GMesherPrev[1] || BlendOpt != GMesherPrev[2];
	GMesherPrev[0] = AoOpt; GMesherPrev[1] = CutoutOpt; GMesherPrev[2] = BlendOpt;
	if (bMeshOptsChanged)
	{
		const UMCConnection* OptConn = MCSound_Connection(); // GEngine->GetWorld() is null in the running game
		if (UWorld* OptW = OptConn ? OptConn->GetWorld() : nullptr)
		{
			if (UMCWorldManager* OptWM = OptW->GetSubsystem<UMCWorldManager>())
			{
				OptWM->RemeshAll(); // every chunk, also one that has no mesh at the moment, from the player outwards; far chunks are asked for again
			}
		}
	}
	// Q283: enableVsync -> r.VSync (options.vsync, default true, Options.java:527-529; the callback
	// invalidateSurfaceConfiguration re-picks the present mode — FIFO with vsync, IMMEDIATE/MAILBOX without,
	// Minecraft.java:1324-1327 + GpuSurface.java:37-41).
	if (IConsoleVariable* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))
		VSync->Set(GMCOptions.Get(TEXT("enableVsync")) != 0.0 ? 1 : 0, ECVF_SetByCode);
	// Q283: fullscreen / exclusiveFullscreen -> viewport window mode (Options.java:595-600 window.setFullscreen,
	// :603-608 window.setExclusiveFullscreen; Window.setMode :444-468 — exclusiveFullscreen false = borderless).
	// Never touched under -RenderOffscreen (headless, no window) or -mcnoinput (automated tests own the desktop).
	static const bool bMcWinMode = !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) && !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput"));
	if (bMcWinMode && GEngine && GEngine->GameViewport)
	{
		const bool bFull = GMCOptions.Get(TEXT("fullscreen")) != 0.0;          // options.fullscreen, default false (Options.java:595)
		const bool bExcl = GMCOptions.Get(TEXT("exclusiveFullscreen")) != 0.0; // options.exclusiveFullscreen, default false (Options.java:603-608)
		const int32 NewMode = bFull ? (bExcl ? (int32)EWindowMode::Fullscreen : (int32)EWindowMode::WindowedFullscreen) : (int32)EWindowMode::Windowed;
		static int32 GLastWinMode = -1; // -1 = remember the launch mode on the first call so the default option never overrides it
		if (GLastWinMode < 0 && GEngine->GameUserSettings)
		{
			const EWindowMode::Type Cur = GEngine->GameUserSettings->GetFullscreenMode(); // Fullscreen / WindowedFullscreen / Windowed (GameUserSettings.h:76 returns EWindowMode::Type)
			GLastWinMode = Cur == EWindowMode::Fullscreen ? (int32)EWindowMode::Fullscreen : Cur == EWindowMode::WindowedFullscreen ? (int32)EWindowMode::WindowedFullscreen : (int32)EWindowMode::Windowed;
		}
		// SWindow::SetWindowMode on the viewport's window is the live equivalent (same call the engine uses in SWindowTitleBar.cpp:475)
		static FIntVector GLastExclMode = FIntVector::ZeroValue; const FIntVector ExclMode = NewMode == (int32)EWindowMode::Fullscreen ? MCOptions_FullscreenMode() : FIntVector::ZeroValue; // Window.setMode: the preferred video mode, else the monitor's own (:524)
		static FIntPoint GWindowed = FIntPoint::ZeroValue; const TSharedPtr<SWindow> ModeWin = GEngine->GameViewport->GetWindow(); // Window.windowedWidth/Height (:446-450)
		if (ModeWin && NewMode != GLastWinMode && GLastWinMode == (int32)EWindowMode::Windowed) GWindowed = FVector2D(ModeWin->GetClientSizeInScreen()).IntPoint();
		if (GLastExclMode.X > 0 && NewMode == (int32)EWindowMode::Windowed && GWindowed.X > 0) { GLastWinMode = NewMode; GLastExclMode = ExclMode; FSystemResolution::RequestResolutionChange(GWindowed.X, GWindowed.Y, EWindowMode::Windowed); } // back from a resolution of its own: the window has its old size again
		else if (ExclMode.X > 0 && (NewMode != GLastWinMode || ExclMode != GLastExclMode)) { GLastWinMode = NewMode; GLastExclMode = ExclMode; FSystemResolution::RequestResolutionChange(ExclMode.X, ExclMode.Y, EWindowMode::Fullscreen); }
		else if (NewMode != GLastWinMode || ExclMode != GLastExclMode) { GLastWinMode = NewMode; GLastExclMode = ExclMode; if (auto Win = GEngine->GameViewport->GetWindow()) Win->SetWindowMode((EWindowMode::Type)NewMode); }
	}
	FMCGuiList::MenuBlur = (int32)GMCOptions.Get(TEXT("menuBackgroundBlurriness")); // options.menuBackgroundBlurriness 0..10 (Options.java:303, MCGuiOps.h:60)
	MCApplyTextureFiltering(); // Q394: textureFiltering + maxAnisotropyBit -> TexFilter on the living block materials and r.MaxAnisotropy (LevelRenderer.java:486-488, Options.java:1214-1215)
	// Q279 sound options. soundCategory_* sliders -> FMCSoundEngine::SetOption, the live equivalent of the Java slider
	// callback's refreshCategoryVolume (Options.java:1354-1366); the engine multiplies by master itself (Options.java:1342-1343).
	static const TCHAR* MCVolNames[] = { TEXT("master"), TEXT("music"), TEXT("record"), TEXT("weather"), TEXT("block"), TEXT("hostile"), TEXT("neutral"), TEXT("player"), TEXT("ambient"), TEXT("voice"), TEXT("ui") }; // SoundSource order (SoundSource.java:4-14), same list as MCOptions.cpp:328
	for (int32 Vi = 0; Vi < 11; Vi++) FMCSoundEngine::Get().SetOption((EMCSoundSource)Vi, (float)GMCOptions.Get(*FString::Printf(TEXT("soundCategory_%s"), MCVolNames[Vi])));
	GMCHud.Toasts.SetMusicToastDisplayState((int32)GMCOptions.Get(TEXT("musicToast"))); // the musicToast option change callback and the ToastManager constructor's initializeMusicToast (Options.java:1003, ToastManager.java:36,176-190)
	if (GMCOptions.Get(TEXT("soundCategory_master")) * GMCOptions.Get(TEXT("soundCategory_music")) > 0.0) MCSoundLoops::MusicToastIfNeeded(); // master/music slider callback: final music volume > 0 -> showNowPlayingToastIfNeeded (Options.java:1358-1359)
	// mainHand and the model parts reach the own player through the server: UMCConnection::TickConnection sends the client
	// information again when they change (Options.broadcastOptions), the server answers with entity data 15 and 16.
}

// Every option is applied when a world is entered, whatever was applied before, and every two seconds what is in use is compared with what the options say (asked for by the user on 2026-12-27).
// A value somebody has set in the console, as the tests do, is left alone.
static void MCOptions_Check(bool bInWorld)
{
	static bool bWas = false; static double Next = 0.0; const double Now = FPlatformTime::Seconds(); const bool bEnter = bInWorld && !bWas; bWas = bInWorld; if (!bInWorld) return;
	if (bEnter) { MCApplyMcOptions(); Next = Now + 2.0; UE_LOG(LogMCUnreal, Log, TEXT("OPTIONS: applied for this world, render distance %d, preset %d"), (int32)GMCOptions.Get(TEXT("renderDistance")), (int32)GMCOptions.Get(TEXT("graphicsPreset"))); return; }
	if (Now < Next) return; Next = Now + 2.0;
	{ static double Trim = 0.0; static bool bLow = false; const bool bPotato = MCOptions_Potato(); if (bPotato != bLow) { bLow = bPotato; Trim = Now + 15.0; } if (bPotato && Trim > 0.0 && Now >= Trim) { Trim = Now + 300.0; const uint64 T0 = FPlatformMemory::GetStats().UsedVirtual; FMemory::Trim(true); UE_LOG(LogMCUnreal, Log, TEXT("POTATO: %lld MB given back"), ((int64)T0 - (int64)FPlatformMemory::GetStats().UsedVirtual) / 1048576); } } // starting takes a lot of memory for a moment, and the engine keeps it
	struct FPair { const TCHAR* Var; const TCHAR* Key; double Mul, Add; IConsoleVariable* C; bool bGivenUp; };
	static FPair Pairs[] = { { TEXT("mc.renderdistance"), TEXT("renderDistance"), 1, 0 }, { TEXT("mc.fov"), TEXT("fov"), 40, 70 }, { TEXT("mc.sensitivity"), TEXT("mouseSensitivity"), 1, 0 }, { TEXT("mc.bobview"), TEXT("bobView"), 1, 0 }, { TEXT("mc.showSubtitles"), TEXT("showSubtitles"), 1, 0 },
		{ TEXT("mc.env.clouds"), TEXT("renderClouds"), 1, 0 }, { TEXT("mc.env.cloudrange"), TEXT("cloudRange"), 1, 0 }, { TEXT("mc.render.ao"), TEXT("ao"), 1, 0 }, { TEXT("mc.render.cutoutleaves"), TEXT("cutoutLeaves"), 1, 0 }, { TEXT("mc.render.biomeblendradius"), TEXT("biomeBlendRadius"), 1, 0 } };
	FString Wrong;
	for (FPair& P : Pairs)
	{
		if (!P.C) P.C = IConsoleManager::Get().FindConsoleVariable(P.Var); if (!P.C || P.bGivenUp || (P.C->GetFlags() & ECVF_SetByMask) > ECVF_SetByCode) continue;
		const double Want = GMCOptions.Get(P.Key) * P.Mul + P.Add; if (FMath::Abs(P.C->GetFloat() - Want) < 0.01) continue;
		Wrong += FString::Printf(TEXT(" %s %g instead of %g"), P.Var, P.C->GetFloat(), Want); P.bGivenUp = true; // once: what cannot be put right must not be tried for ever
	}
	if (!Wrong.IsEmpty()) { UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: in use was%s: applied again"), *Wrong); MCApplyMcOptions(); }
}

// Q283: FramerateLimitTracker port (com/mojang/blaze3d/platform/FramerateLimitTracker.java), applied per
// rendered frame like Java (Minecraft.java:1376 gameRenderState().framerateLimit = getFramerateLimit(),
// :1453-1455 limitDisplayFPS(limit) only when limit < 260 — 260 = unlimited, Options.java:121). Java's
// latestInputTime updates on every key event (KeyboardHandler.java:462) and mouse move/press/scroll/drag
// (MouseHandler.java:67, :165, :200, :281); the system-wide idle timer covers all of those.
#if PLATFORM_WINDOWS
static bool MCWindowIconified() // :38-40 window.isIconified (Window.java:668-670) — scan this process's top-level windows
{
	bool bIcon = false;
	EnumWindows([](HWND W, LPARAM Param) -> BOOL // captureless: the out-flag rides in Param
	{
		DWORD Pid = 0;
		GetWindowThreadProcessId(W, &Pid);
		if (Pid == GetCurrentProcessId() && IsWindowVisible(W) && IsIconic(W)) { *(bool*)Param = true; return 0; } // IsIconic = Win32 name (winuser.h); UE's HideWindowsPlatformTypes undefines TRUE/FALSE, so plain 0/1 for the BOOL returns
		return 1;
	}, (LPARAM)&bIcon);
	return bIcon;
}
static double MCAfkIdleMs() // Util.getMillis() - latestInputTime (FramerateLimitTracker.java:43; latestInputTime starts at 0, :18)
{
	LASTINPUTINFO Lii = {};
	Lii.cbSize = sizeof(Lii);
	return GetLastInputInfo(&Lii) ? (double)(GetTickCount64() - Lii.dwTime) : 0.0;
}
#else
static bool MCWindowIconified() { return false; }
static double MCAfkIdleMs() { return 0.0; }
#endif
static void MCTickFramerateLimit(bool bInLevel) // bInLevel = minecraft.level != null (FramerateLimitTracker.java:53)
{
	const int32 OptLimit = (int32)GMCOptions.Get(TEXT("maxFps")); // tracker.framerateLimit = options.framerateLimit (FramerateLimitTracker.java:23; Options.java:121-132 default 120, stored 10..260)
	static const bool bTest = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); // automated tests: nobody touches the mouse, and they must keep their steady rate
	bool bThrottled = !bTest && MCWindowIconified();
	int32 Limit = bThrottled ? 10 : OptLimit; // :29 WINDOW_ICONIFIED -> ICONIFIED_WINDOW_LIMIT 10 (:10)
	if (!bTest && !bThrottled && GMCOptions.Get(TEXT("inactivityFpsLimit")) == 1.0) // :42 AFK mode (default afk, Options.java:187; EnumKeys minimized/afk, MCOptions.cpp:98-100)
	{
		const double AfkMs = MCAfkIdleMs(); // :43
		if (AfkMs > 600000.0) { Limit = 10; bThrottled = true; }                       // :44-45 LONG_AFK (> 600000L, :14) -> 10 (:12, :30)
		else if (AfkMs > 60000.0) { Limit = FMath::Min(OptLimit, 30); bThrottled = true; } // :48-49 SHORT_AFK (> 60000L, :13) -> min(limit, 30) (:11, :31)
	}
	if (!bThrottled && !bInLevel) Limit = 60; // :53-55 OUT_OF_LEVEL_MENU (menu screen open, no level) -> fixed 60 (:9, :32); in-world is always NONE
	// Strict rule: t.MaxFPS at start (command line / play.bat) is the upper limit: only ever the smaller of the two. 260 = unlimited, no limiter at all
	// (Minecraft.java:1454, Options.java:121 UNLIMITED_FRAMERATE_CUTOFF): t.MaxFPS 0, unless the start gave a limit. Until 2026-12-26 it capped at 260.
	static IConsoleVariable* MF = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")); if (!MF) return;
	static int32 Cap = 0, LastSet = -1; const int32 Now = MF->GetInt();
	if (!bTest) { Cap = 0; if (GEngine && GEngine->GameUserSettings && GEngine->GameUserSettings->GetFrameRateLimit() != 0.0f) GEngine->GameUserSettings->SetFrameRateLimit(0.0f); } // somebody plays: only Max Framerate counts. The engine applies its settings file again with every new window size or mode, and the 30 fps for tests in it locked the game (2026-12-26)
	else if (Now != LastSet) Cap = Now; // anyone else's value (config, play.bat's -ExecCmds, which may run after the first frame, the console) is the new upper limit
	const bool bFree = Limit >= 260; const int32 Shown = MCUpscale_FitTo(bFree || bThrottled ? 0 : Limit); if (!bFree) Limit *= Shown; // the limiter counts the made-up pictures too: with 2X a limit of 120 left 60 real ones, less than without it
	const int32 Want = bFree ? FMath::Max(Cap, 0) : Cap > 0 ? FMath::Min(Cap, Limit) : Limit; LastSet = Want;
	if (Want != Now) { MF->SetWithCurrentPriority(Want); if (MF->GetInt() != Want) LastSet = MF->GetInt(); }
}

// Q362: window title — Minecraft.java:818-820 updateTitle / :822-846 createTitle: "Minecraft" + the version
// name (:823-829; "26.4" as MCHudWidget.cpp:43); the modified "*" (:824-826) has no P counterpart. While
// connected (:831) append " - " + the mode: the bundled server (127.0.0.1:25600, GMCConnectHost/GMCConnectPort
// :495-498) stands in for singleplayerServer (:834-841). bConnected = the P connection is in play.
static void MCUpdateWindowTitle(bool bConnected)
{
	if (!GEngine || !GEngine->GameViewport) return;
	TSharedPtr<SWindow> Win = GEngine->GameViewport->GetWindow(); // GameViewportClient.h:369
	if (!Win) return;
	FString Title = MCUNREAL_WINDOW_TITLE MC_VERSION_NAME; // :823, :828-829
	if (bConnected)
	{
		Title += TEXT(" - "); // :832
		const bool bOwn = GMCConnectHost == TEXT("127.0.0.1") && GMCConnectPort == MCOwnWorldPort(); // singleplayerServer != null
		Title += MCLang(bOwn && !GMCLanShare.bIsOpen ? TEXT("title.singleplayer") : !bOwn && MCRealms_InRealm() ? TEXT("title.multiplayer.realms") : !bOwn && !GMCMenuJoinedLan ? TEXT("title.multiplayer.other") : TEXT("title.multiplayer.lan")); // :834-841
	}
	static FString MCLastWindowTitle;
	if (Title != MCLastWindowTitle) { MCLastWindowTitle = Title; Win->SetTitle(FText::FromString(Title)); } // :818-819 window.setTitle
}

// Q362: pauseIfInactive — Minecraft.java:1478-1486: window not focused and options.pauseOnLostFocus
// (MCOptions.cpp:191, toggled by F3+P) and unfocused for more than 500ms (:1480) -> pauseGame(false)
// (:1481, :1723-1729) -> Gui.setPauseScreen opens the PauseScreen only when no screen is open (Gui.java:367-374;
// the menu's title screen is never null there, and player.cancelUsingItem :1726-1728 has no P counterpart).
// The hidden tests never have focus, so the whole check is skipped under -mcnoinput / -RenderOffscreen (card).
#if PLATFORM_WINDOWS
static bool GMCMouseAway = false; // another window had the mouse while the player was in the world: it stays free until a click into the game, as in Java (MouseHandler.onButton). Another window that is minimized gives ours the keyboard, that is no reason to take the mouse from the second monitor (asked for by the user on 2026-12-28)
static bool MCWindowFocused() // Window.isFocused (Minecraft.java:1479) — the viewport window is the foreground window
{
	if (!GEngine || !GEngine->GameViewport) return true;
	TSharedPtr<SWindow> Win = GEngine->GameViewport->GetWindow();
	if (!Win || !Win->GetNativeWindow()) return true; // no window (offscreen) — nothing to lose focus from
	const HWND HWnd = (HWND)Win->GetNativeWindow()->GetOSWindowHandle(); // SWindow.h:587, GenericWindow.h:188 (FWindowsWindow returns the HWnd, WindowsWindow.h:133)
	return !HWnd || GetForegroundWindow() == HWnd;
}
#else
static bool MCWindowFocused() { return true; }
#endif
// Minecraft.pauseGame (:1723-1729): after gui.setPauseScreen, if (player != null && player.isUsingItem())
// :584-590
// (LivingEntity.stopUsingItem :3598-3610 useItem = EMPTY) and sends ServerboundPlayerActionPacket with
// Action.CANCEL_USE_ITEM (ordinal 7), BlockPos.ZERO, Direction.DOWN.
static void MCPauseCancelUsingItem(UMCConnection* Conn)
{
	if (!Conn || !Conn->IsInPlay() || !GMCHand.bUsing) return;
	GMCHand.StopUse();
	Conn->SendPlayerAction(7, 0, 0, 0, MC264::DIR_DOWN, 0); // Action.CANCEL_USE_ITEM (LocalPlayer.java:586-589)
}
// Q431 #11: the silent pause F3+Esc opens — Gui.setPauseScreen (Gui.java:367-375) builds PauseScreen(!suppress),
// and Escape with the debug modifier held passes suppress = debugModifierDown (KeyboardHandler.java:560-562
// pauseGame(debugModifierDown)): the game pauses without the menu. GMCGameScreens.Kind stays None; MCPausingScreen,
// McScreenAny and the bUICapture gate below treat this flag as the open screen.
bool GMCPauseSilent = false; // FMCGameScreens::Draw shows its title
static void MCPauseIfInactive()
{
	static const bool bMcPauseGate = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
	if (!bMcPauseGate) return;
	static double MCLastActiveTime = 0.0; // the Java field starts at 0 (Minecraft.java:1480, :1484)
	const double NowMs = MCDNowMs(); // Util.getMillis (:1480, :1484)
	if (!MCWindowFocused() && GMCOptions.Get(TEXT("pauseOnLostFocus")) != 0.0) // :1479
	{
		if (NowMs - MCLastActiveTime > 500.0) // :1480
		{
			if (GMCBootState == EMCBootState::Playing && GMCGameScreens.Kind == FMCGameScreens::EKind::None && !GMCPauseSilent && !GMCChatOpen && !GMCDeathOpen && GMCScr.Kind == MC_SCR_CLOSED && !GMCHud.bBookOpen && !GMCHud.bSignOpen && !GMCHud.bAdvOpen) // any open screen stays the only one: the chat is one too. Together with the menu it took all its clicks (seen by the user on 2026-12-26)
				GMCGameScreens.Open(FMCGameScreens::EKind::Pause); // :1725 -> Gui.java:368-373 screen == null -> new PauseScreen (same gate as the Escape path); Q431 #11: the silent pause already is that screen, setPauseScreen does nothing over it (Gui.java:368)
			// pauseGame (:1726-1728) cancels the used item on every pause, even when a screen is already open.
			if (const AMCUnrealPlayerController* PC = GMCConnectPC.Get()) MCPauseCancelUsingItem(PC->Connection);
		}
	}
	else MCLastActiveTime = NowMs; // :1483-1485 focused (or the option off) -> the timer restarts
}

// Q500: the ToggleKeyMapping sticky states of key.sneak/key.sprint (ToggleKeyMapping.java:34-42, Options.java:661-662)
// and releasedByScreenWhenDown (:8). MCActions.cpp MCMCReleaseAllToggleKeys/MCMCResetToggleKeys write them; the movement
// tick (TickMcPhysics area) reads them; the screen edge in Tick restores them (Gui.java:310-318).
bool GMCTgSneakDown = false, GMCTgSneakReleasedByScreen = false, GMCTgSprintDown = false, GMCTgSprintReleasedByScreen = false;
// MCActions.cpp: Gui.java:310-312 KeyMapping.releaseAll over all four toggles; LocalPlayer.java:353-356 KeyMapping.resetToggleKeys.
void MCMCReleaseAllToggleKeys();
void MCMCResetToggleKeys();

void AMCUnrealPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (ACharacter* Char = Cast<ACharacter>(InPawn)) if (UCharacterMovementComponent* MC = Char->GetCharacterMovement()) { MC->GravityScale = 0.0f; MC->DefaultLandMovementMode = MOVE_Flying; MC->SetMovementMode(MOVE_Flying); }
}

void AMCUnrealPlayerController::BeginPlay()
{ MC_MEM("Player");
	static const bool bNoInput = [] { const bool b = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && FSlateApplication::Get().RegisterInputPreProcessor(MakeShared<FMCNoInput>(), 0); return b; }();
	// No messages of the engine over the picture while somebody plays (asked for by the user on 2026-12-27). The tests show them: that is how they are found.
	static const bool bQuiet = [] { const bool b = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && GEngine; if (b) GEngine->Exec(nullptr, TEXT("DisableAllScreenMessages")); return b; }(); (void)bQuiet;
#if MC_PUBLIC // nobody but the player gives orders here: no console, no debug keys, no messages of the engine
	static const bool bShut = [] { UInputSettings* S = GetMutableDefault<UInputSettings>(); S->ConsoleKeys.Empty(); S->bShowConsoleOnFourFingerTap = false; if (GEngine) { GEngine->bEnableOnScreenDebugMessages = GEngine->bEnableOnScreenDebugMessagesDisplay = false; if (GEngine->GameViewport) GEngine->GameViewport->ViewportConsole = nullptr; } GAreScreenMessagesEnabled = false; return true; }(); (void)bShut; if (PlayerInput) PlayerInput->DebugExecBindings.Empty();
#endif
	static const bool bSecondPress = FSlateApplication::IsInitialized() && FSlateApplication::Get().RegisterInputPreProcessor(MakeShared<FMCSecondPress>()); (void)bSecondPress;
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetNavigationConfig(MakeShared<FNullNavigationConfig>()); // Tab, arrows and Enter belong to the game: Unreal took Tab (the player list) to go to the next widget, the window lost the keys and the player stood still. Our screens move their focus themselves
	Super::BeginPlay();
	GMCOptions.Load(FPaths::ProjectSavedDir() / TEXT("options.txt")); // Q142: options.txt at startup (OptionsScreen.java:28-46 loads via Minecraft.options)
	if (IConsoleVariable* AA = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"))) if (!MCLook_On()) AA->Set(0, ECVF_SetByCode); // the Java client draws without antialiasing. Not with the realistic look: started with it, the game had no smoothing, no upscaler and no DLSS until the preset was changed once (2026-12-27)
	MCApplyMcOptions();
	{ static bool bOnce = false; if (!bOnce) { bOnce = true; if (GMCOptions.Get(TEXT("highContrast")) > 0.0) MCPacks_Want(TEXT("high_contrast"), true); MCLang_Select(GMCOptions.Strings.FindRef(TEXT("lang"))); if (MCPacks_Selected().Num() || MCLang_Code() != TEXT("en_us")) MCPacks_LoadNow(); } } // LanguageManager + the first resource load

	// One MC connection per game — the engine may spawn extra controllers; only the first connects.
	static TWeakObjectPtr<AMCUnrealPlayerController> GConnectedPC;
	if (GConnectedPC.Get() != nullptr && GConnectedPC.Get() != this)
	{
		UE_LOG(LogMCUnreal, Verbose, TEXT("PC %s skipping connect — %s already owns the connection"), *GetName(), *GConnectedPC->GetName());
		return;
	}
	GConnectedPC = this;
	// P6M: file-scope handle for MCMenu_RequestConnect (menu buttons + bundled-server "Done"
	// drive the connection through here — no widget -> PC include cycle needed).
	GMCConnectPC = this;

	Connection = NewObject<UMCConnection>(this);
	Connection->OnJoinedGame.AddDynamic(this, &AMCUnrealPlayerController::HandleJoinedGame);
	Connection->OnTeleport.AddDynamic(this, &AMCUnrealPlayerController::HandleTeleport);

	// Q77: book/sign/advancements screen hooks -> Serverbound packets (MCHud.h:61-66). The sign
	// hook echoes the four edited box messages back with the position (AbstractSignEditScreen.java:155-163).
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfQ77(this);
	GMCHud.SendSeen = [WeakSelfQ77](const FString& Tab, bool bClosed)
	{
		if (AMCUnrealPlayerController* Self = WeakSelfQ77.Get()) if (Self->Connection) Self->Connection->SendSeenAdvancements(Tab, bClosed);
	};
	GMCHud.SendEditBook = [WeakSelfQ77](int32 Slot, const TArray<FString>& Pages, bool bHasTitle, const FString& Title)
	{
		if (AMCUnrealPlayerController* Self = WeakSelfQ77.Get()) if (Self->Connection) Self->Connection->SendEditBook(Slot, Pages, bHasTitle, Title);
	};
	GMCHud.SendLecternButton = [WeakSelfQ77](int32 Id) // Q135: LS:88-90 sendButtonClick -> handleInventoryButtonClick(menu.containerId, button) = ServerboundContainerButtonClickPacket
	{
		if (AMCUnrealPlayerController* Self = WeakSelfQ77.Get()) if (Self->Connection && GMCHud.LecternContainerId >= 0) Self->Connection->SendContainerButtonClick(GMCHud.LecternContainerId, Id);
	};
	GMCHud.SendSignUpdate = [WeakSelfQ77](int32 X, int32 Y, int32 Z, bool bFront)
	{
		AMCUnrealPlayerController* Self = WeakSelfQ77.Get();
		if (!Self || !Self->Connection) return;
		TArray<FString> Lines; for (int32 I = 0; I < 4; ++I) Lines.Add(GMCHud.Sign.Lines[I]); // AS:31,159: the box messages travel with the packet
		Self->Connection->SendSignUpdate(X, Y, Z, bFront, Lines);
	};

	// Wire chunk events into the world manager subsystem.
	UMCWorldManager* WorldManager = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	if (WorldManager)
	{
		TWeakObjectPtr<UMCWorldManager> WeakWM(WorldManager); WorldManager->ShareChunks();
		Connection->OnChunkReceived = FMCOnChunkReceived::CreateLambda([WeakWM](FMCChunk&& Chunk)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->AddChunk(MoveTemp(Chunk));
		});
		Connection->OnFarChunk = FMCOnFarChunk::CreateLambda([WeakWM](FMCChunk&& Chunk) { if (UMCWorldManager* WM = WeakWM.Get()) WM->AddFarChunk(MoveTemp(Chunk)); });
		Connection->OnLevelDropped = FMCOnLevelDropped::CreateLambda([WeakWM] { if (UMCWorldManager* WM = WeakWM.Get()) WM->FarReset(); });
		Connection->OnChunkForgotten = FMCOnChunkForgotten::CreateLambda([WeakWM](int32 CX, int32 CZ)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->ForgetChunk(CX, CZ);
		});
		Connection->OnBlockUpdated = FMCOnBlockUpdated::CreateLambda([WeakWM](int32 X, int32 Y, int32 Z, uint32 StateId)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->SetBlockState(X, Y, Z, StateId);
		});
		// WORLD GW5: standalone light updates (0x32) — apply the padded light-section arrays to
		// the stored chunk and remesh (torch/setblock block light).
		Connection->OnLightUpdated = FMCOnLightUpdated::CreateLambda([WeakWM](int32 CX, int32 CZ, const TArray<FMCSectionLight>& Sky, const TArray<FMCSectionLight>& Block)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->ApplyLightUpdate(CX, CZ, Sky, Block);
		});
	}
	else
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("No MCWorldManager subsystem — chunks will not render"));
	}

	// P4: wire entity events into per-eid AMCEntityActors. Poses are driven from the store each
	// 20Hz tick (TickEntities); position/teleport/head-rot delegates only need the store update
	// (done in MCConnection dispatch), so they stay no-ops here.
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfEnt(this);
	Connection->OnEntitySpawn.AddLambda([WeakSelfEnt](const FMCEntityRecord& E)
	{
		if (AMCUnrealPlayerController* Self = WeakSelfEnt.Get()) Self->SpawnEntityActor(E);
	});
	Connection->OnEntityPosition = FMCOnEntityPosition::CreateLambda([WeakSelfEnt](int32 Eid, const FVector& Pos, float HeadYaw)
	{
		// Store already updated in dispatch; TickEntities pushes the interpolated pose to the actor.
	});
	Connection->OnEntityTeleport = FMCOnEntityTeleport::CreateLambda([WeakSelfEnt](const FMCEntityRecord& E)
	{
		// Store already updated (snap or interpolation start); TickEntities covers it at 20Hz.
	});
	Connection->OnEntityRemove = FMCOnEntityRemove::CreateLambda([WeakSelfEnt](int32 Eid)
	{
		if (AMCUnrealPlayerController* Self = WeakSelfEnt.Get()) Self->RemoveEntityActor(Eid);
	});
	Connection->OnEntityData = FMCOnEntityData::CreateLambda([WeakSelfEnt](int32 Eid, const TMap<int32, FMCMetaValue>& Meta)
	{
		// E3 fallback for animated poses (zombie arms etc.): dump parsed metadata when debug is on.
		if (AMCUnrealPlayerController* Self = WeakSelfEnt.Get())
		{
			if (Self->Connection && Self->Connection->EntityStore.bDebugLog)
			{
				for (const TPair<int32, FMCMetaValue>& KV : Meta)
				{
					UE_LOG(LogMCUnreal, Log, TEXT("ENT META eid=%d key=%d ser=%d int=%d long=%lld str='%s'"),
						Eid, KV.Key, KV.Value.SerializerId, KV.Value.IntVal, KV.Value.LongVal, *KV.Value.Str);
				}
			}
		}
	});
	Connection->OnEntityHeadRot = FMCOnEntityHeadRot::CreateLambda([WeakSelfEnt](int32 Eid, float TargetHeadYaw)
	{
		// Store already lerping (LerpHeadTo, steps=3); TickEntities pushes HeadYaw to the actor.
	});

	// --- P5H HUD widget (TASK-P5H): raw Slate C++-only UUserWidget, created once per connected
	// controller. Reads GMCHudState (filled by MCConnection dispatch) + probes eye-in-water from
	// the chunk block store each tick. Deferred one tick — see MCTryCreateHudWidget. ---
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfHud(this);
	GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
		[WeakSelfHud]() { MCTryCreateHudWidget(WeakSelfHud, 0); }));

	// --- P5INV container screen widget (same deferred creation; ZOrder 1 above the HUD). ---
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfScr(this);
	GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
		[WeakSelfScr]() { MCTryCreateScreenWidget(WeakSelfScr, 0); }));

	// --- P6M main menu widget (same deferred creation; ZOrder 2, paints in Menu boot state). ---
	GMCMenuConnection = Connection;
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfMenu(this);
	GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
		[WeakSelfMenu]() { MCOwner_Ask(); MCWaitForOwner(WeakSelfMenu); })); // no title screen before Mojang has said that this account owns the game

	const FString Host = CVarMCConnectHost.GetValueOnGameThread();
	// Module CVars miss command-line overrides (registered after CVar init) and miss [ConsoleVariables]
	// ini application for the same reason — parse both sources directly.
	FString HostOverride = Host, PortOverride = CVarMCConnectPort.GetValueOnGameThread();
	if (FParse::Value(FCommandLine::Get(), TEXT("mc.connect.host="), HostOverride)) { }
	if (FParse::Value(FCommandLine::Get(), TEXT("mc.connect.port="), PortOverride)) { }
	FString IniVal;
	bool bIniOverride = false;
	if (GConfig && GConfig->GetString(TEXT("ConsoleVariables"), TEXT("mc.connect.host"), IniVal, GEngineIni) && !IniVal.IsEmpty()) { HostOverride = IniVal; bIniOverride = true; }
	if (GConfig && GConfig->GetString(TEXT("ConsoleVariables"), TEXT("mc.connect.port"), IniVal, GEngineIni) && !IniVal.IsEmpty()) { PortOverride = IniVal; bIniOverride = true; }
	// GConfig [ConsoleVariables] lookup proved unreliable here — parse Saved/Config/Windows/Engine.ini raw.
	{
		FString EngineIni;
		FFileHelper::LoadFileToString(EngineIni, *(FString(FPaths::ProjectSavedDir()) / TEXT("Config/Windows/Engine.ini")));
		TArray<FString> Lines;
		EngineIni.ParseIntoArrayWS(Lines, TEXT("\n"));
		for (FString Line : Lines)
		{
			Line.TrimStartAndEndInline();
			if (Line.StartsWith(TEXT("mc.connect.host="))) { HostOverride = Line.RightChop(16).TrimStartAndEnd(); bIniOverride = true; }
			else if (Line.StartsWith(TEXT("mc.connect.port="))) { PortOverride = Line.RightChop(16).TrimStartAndEnd(); bIniOverride = true; }
		}
	}
	// P6M JOB 1: default launch lands in MENU (no connection). mc.net.autojoin 1 preserves the
	// old auto-connect behavior; explicit command-line/ini host/port overrides also imply
	// autojoin so the existing gate recipes keep working.
	const bool bCmdlineOverride = FParse::Value(FCommandLine::Get(), TEXT("mc.connect.host="), HostOverride) ||
		FParse::Value(FCommandLine::Get(), TEXT("mc.connect.port="), PortOverride);
	// TASK-COMBAT run6g: -mc.username=X on the command line is NOT applied to the cvar by the
	// engine (run6e/run6f joined as the default "Player" and got Paper duplicate_login-kicked
	// when a parallel worker's editor claimed the same name). Parse it here like host/port and
	// push it into the cvar so every connect path (BeginPlay :606, late autojoin :809) uses it.
	FString UserOverride;
	if (FParse::Value(FCommandLine::Get(), TEXT("-mc.username="), UserOverride) && !UserOverride.IsEmpty())
	{
		if (MCOwner_NameIsFree()) CVarMCUsername.AsVariable()->Set(*UserOverride, ECVF_SetByConsole);
		UE_LOG(LogMCUnreal, Log, TEXT("mc.username cmdline override: '%s'"), *UserOverride);
	}
	const bool bAutoJoin = CVarMCNetAutoJoin.GetValueOnGameThread() != 0 || bCmdlineOverride || bIniOverride;
	UE_LOG(LogMCUnreal, Log, TEXT("connect params: cvar='%s' resolved='%s:%s' autojoin=%d"),
		*CVarMCConnectPort.GetValueOnGameThread(), *HostOverride, *PortOverride, bAutoJoin ? 1 : 0);
	if (!HostOverride.IsEmpty() && bAutoJoin)
	{
		UE_LOG(LogMCUnreal, Log, TEXT("PC %s connecting to %s:%s as %s"), *GetName(), *HostOverride, *PortOverride, *CVarMCUsername.GetValueOnGameThread());
		ConnectToMinecraftServer(HostOverride, FCString::Atoi(*PortOverride), CVarMCUsername.GetValueOnGameThread());
	}

	// P2 verification: grab screenshots once the world has had time to stream + mesh.
	// TASK-LANG2 item 9: behind mc.dbg.p2 (default 0) — a plain join must not auto-capture.
	if (const IConsoleVariable* P2CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.dbg.p2")))
	{
		if (P2CVar->GetInt() != 0)
		{
			TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf(this);
			GetWorldTimerManager().SetTimer(ScreenshotTimerHandle, [WeakSelf]()
			{
				if (AMCUnrealPlayerController* Self = WeakSelf.Get())
				{
					UE_LOG(LogMCUnreal, Log, TEXT("Auto screenshots"));
					FScreenshotRequest::RequestScreenshot(TEXT("MC_P2"), false, false);
				}
			}, 25.0f, true);
		}
	}
}

// ------------------------------------------------------------------ pausing the own world (Minecraft.java:1304-1308)
// Java stops the integrated server while a pausing screen is open. The own server does the same when this client says so (Net/MCOwnServer.h: IntegratedServer.tickServer),
// this client stops its own ticks. With -mcpaper the server's ticking is frozen with the tick command, it saves, and after that the whole program sleeps (Net/MCServerSleep).
static bool GMCPaused = false;
bool MCGamePaused() { return GMCPaused; }

// LocalPlayer.handlePortalTransitionEffect (:942-948): in a nether portal every screen goes, except the chat, the in-bed chat, the death
// screen and the credits (Screen.isAllowedInPortal).
static void MCUPC_PortalClosesScreens(UMCConnection* C)
{
	if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, C); // closeContainer
	if (GMCHud.bBookOpen)
	{
		if (GMCHud.Book.bLectern && GMCHud.LecternContainerId >= 0 && C) C->SendContainerClose(GMCHud.LecternContainerId);
		GMCHud.CloseBook(); GMCHud.LecternContainerId = -1;
	}
	if (GMCHud.bSignOpen) GMCHud.CloseSign();
	if (GMCHud.bAdvOpen) { GMCHud.bAdvOpen = false; GMCGameScreens.bAdvFromPause = false; if (GMCHud.SendSeen) GMCHud.SendSeen(FString(), true); }
	using EKind = FMCGameScreens::EKind; const EKind K = GMCGameScreens.Kind;
	if (K == EKind::None || K == EKind::Win || K == EKind::InBed) return;
	if (K == EKind::Options) { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); } // OptionsScreen.removed
	if (K == EKind::CommandBlock) GMCGameScreens.CommandBlock.Close();
	GMCGameScreens.bStructureOpen = GMCGameScreens.bJigsawOpen = false; GMCGameScreens.Close();
}

static bool MCPausingScreen() // Gui.isPausing: Screen.isPauseScreen is true unless a screen says otherwise
{
	if (GMCPauseSilent) return true; // Q431 #11: the silent pause is a PauseScreen (Gui.java:370 PauseScreen(!suppress)); isPauseScreen is true (Screen.java:521-523)
	if (GMCHud.bAdvOpen || (GMCHud.bBookOpen && !GMCHud.Book.bLectern)) return true; // the sign screen does not pause
	switch (GMCGameScreens.Kind)
	{
	case FMCGameScreens::EKind::None: case FMCGameScreens::EKind::InBed: case FMCGameScreens::EKind::Waiting: case FMCGameScreens::EKind::LevelLoading: case FMCGameScreens::EKind::Connect: return false;
	case FMCGameScreens::EKind::Dialog: return GMCGameScreens.Dialog.Dialog.Common.bPause; // CommonDialogData.pause
	case FMCGameScreens::EKind::Win: return GMCGameScreens.Win.IsPauseScreen();
	default: return true;
	}
}

static bool MCUpdatePause(bool bInPlay)
{
	static bool bFrozeServer = false; static std::atomic<bool> bWanted{ false }, bBusy{ false }, bTick{ false };
	const bool bOwn = bInPlay && GMCServerPacks.ServerKey == MCOwnWorldKey(); // hasSingleplayerServer
	if (!MCOwnServer::IsPaper())
	{
		const bool bPause = bOwn && !GMCLanShare.bIsOpen && MCPausingScreen();
		{ // the way into an own world: nothing may hurt whoever is not there yet. While the land is still coming in the world only stands still (a paused server sends no chunks), during the fall it is paused
			static bool bStill = false; const bool bAlone = bOwn && !GMCLanShare.bIsOpen; if (!bOwn) bStill = false; const bool bWait = bAlone && MCEnter_Waits(); if (bWait && !bStill && GMC264TickRateManager.RunsNormally() && MCOwnServer::Say(TEXT("tick freeze"))) bStill = true; else if (!bWait && bStill && MCOwnServer::Say(TEXT("tick unfreeze"))) bStill = false;
			MCOwnServer::Frame(bOwn, bPause || (bAlone && MCEnter_Falls()));
		}
		 if (bPause == GMCPaused) return bPause; // Minecraft.java:1304-1308
		GMCPaused = bPause; FMCSoundEngine::Get().SetPaused(bPause); UE_LOG(LogMCUnreal, Log, TEXT("PAUSE %s"), bPause ? TEXT("on") : TEXT("off")); return bPause;
	}
	const FString Marker = FPaths::ProjectSavedDir() / TEXT("own_world_paused");
	auto Send = [Marker](bool bPause, bool bWithTick) // the console call waits for its answer: never on the game thread; the last wish wins
	{
		bWanted = bPause; bTick = bWithTick; if (!bPause) MCServerSleep::Want(false); if (bBusy.exchange(true)) return;
		Async(EAsyncExecution::Thread, [Port = MCOwnWorldPort() + 1, Marker]
		{
			for (;;)
			{
				const bool bNow = bWanted; FString Answer;
				if (bTick)
				{
					if (bNow) FFileHelper::SaveStringToFile(TEXT("1"), *Marker);
					Answer = MCLocalConsole(Port, "test", bNow ? "tick freeze" : "tick unfreeze");
					if (!bNow) IFileManager::Get().Delete(*Marker, false, true, true);
				}
				if (bNow) { Answer += MCLocalConsole(Port, "test", "save-all"); if (bWanted) MCServerSleep::Want(true); if (!bWanted) MCServerSleep::Want(false); } // "Saving and pausing game..."
				UE_LOG(LogMCUnreal, Log, TEXT("PAUSE %s: %s"), bNow ? TEXT("on") : TEXT("off"), *Answer);
				bBusy = false; if (bWanted == bNow || bBusy.exchange(true)) return;
			}
		});
	};
	static bool bWasOwn = false; // the program ended while paused last time: the server program may still stand still
	if (bOwn && !bWasOwn && IFileManager::Get().FileExists(*Marker)) Send(false, true);
	bWasOwn = bOwn;

	const bool bNow = bOwn && !GMCLanShare.bIsOpen && MCPausingScreen();
	if (bNow == GMCPaused) return bNow;
	GMCPaused = bNow; FMCSoundEngine::Get().SetPaused(bNow);
	if (bNow) { bFrozeServer = !GMC264TickRateManager.bFrozen; Send(true, bFrozeServer); }
	else { Send(false, bFrozeServer); bFrozeServer = false; }
	return bNow;
}

float GMCTickPartial = 0.0f;
static float GMCRideYawLag = 0.0f; // Entity.yRot - yRotO while riding: a boat turns its rider once a tick, the camera goes there evenly (LocalPlayer.getViewYRot = getYRot(partialTicks)); the mouse moves both at once (Entity.turn)

void AMCUnrealPlayerController::Tick(float DeltaSeconds)
{ MC_MEM("Player");
	Super::Tick(DeltaSeconds);
	{
		const bool bPie = GMCF3Open && GMCChartProfilerOn; MCProfiler_Frame(bPie); static const FKey PieKeys[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		if (bPie && !IsInputKeyDown(MCBoundKey(TEXT("key.debug.modifier")))) for (int32 i = 0; i < 10; ++i) if (WasInputKeyJustPressed(PieKeys[i])) MCProfiler_Key(i); // KeyboardHandler.java:577-581
	}
	{ FMCZone Zs(TEXT("start"));
	MCTickFramerateLimit(Connection && Connection->IsInPlay()); // Q283: FramerateLimitTracker per rendered frame (Minecraft.java:1376, :1453-1455)
	MCOptions_Check(Connection && Connection->IsInPlay());
	MCUpdateWindowTitle(Connection && Connection->IsInPlay()); // Q362: updateTitle per frame (Minecraft.java:818-820, called from runTick :933 region)
	MCRegionalNotices_Tick(); MCPrepareShaders_Tick(this, Connection && Connection->IsInPlay());
	MCPauseIfInactive(); // Q362: pauseIfInactive per frame (Minecraft.java:1366, :1478-1486)
	MCRebuildKeyBindings(); // Q365b: rebuild the SetupInputComponent bindings when a key binding changed, was reset or options.txt loaded
	}
	// B123 debug: prove PC::Tick is alive (throttled 1Hz).
	{
		static int32 PCTickCount = 0;
		if (++PCTickCount % 100 == 1)
		{
			UE_LOG(LogMCUnreal, Log, TEXT("PCTICK #%d conn=%p play=%d mcvalid=%d move=%d"),
				PCTickCount, (void*)Connection, Connection && Connection->IsInPlay() ? 1 : 0,
				bMcStateValid ? 1 : 0, CVarTestMove.GetValueOnGameThread());
		}
	}
	if (Connection)
	{
		FMCZone Z(TEXT("scheduledPacketProcessing")); Connection->TickConnection();
	}
	// 20Hz MC game tick: movement sim + position packets + block interaction FSM.
	if (Connection && Connection->IsInPlay())
	{
		const bool bPaused = MCUpdatePause(true); MCServerSleep::Frame([this] { Connection->SendPausePing(); });
		if (bPaused) // Minecraft.tick with pause: only music and the menus go on; the partial tick stands still (DeltaTracker.updatePauseState)
		{
			MenuSoundAccum = FMath::Min(MenuSoundAccum + DeltaSeconds, 0.2);
			for (; MenuSoundAccum >= 0.05; MenuSoundAccum -= 0.05) { MCSoundLoops::TickMusic(true); FMCSoundEngine::Get().TickPaused(); if (GMCBootState == EMCBootState::Playing) { GMCHud.bPaused = true; GMCHud.Tick(*Connection, GetWorld()->GetSubsystem<UMCWorldManager>()); } }
		}
		else McTickAccum += DeltaSeconds;
		int32 Guard = 0;
		while (McTickAccum >= 0.05 && Guard++ < 10) // Minecraft.java:284,1236 MAX_TICKS_PER_UPDATE = 10 (Math.min(10, ticksToDo)) after a long hitch
		{
			McTickAccum -= 0.05; FMCZone Zt(TEXT("tick"));
			{ FMCZone Z(TEXT("level")); TickMcGame(); }
			// With its own clock in the HUD widget hurtTime went down in the middle between two partial ticks: hurtTime - partialTicks jumped back and forth 20 times a second, and the picture shook instead of tilting.
			if (GMCBootState == EMCBootState::Playing) { FMCZone Z(TEXT("gui")); GMCHud.bPaused = false; GMCHud.Tick(*Connection, GetWorld()->GetSubsystem<UMCWorldManager>()); }
			{ FMCZone Z(TEXT("sound")); MCSoundManager::Tick(Connection, true); }
			MCParticleHooks::OwnTick(*Connection); // player tick effects never freeze (TickRateManager.isEntityFrozen :63-65: instanceof Player)
			// Minecraft.tick:1981-1988: animateTick and particleEngine.tick are gated by isLevelRunningNormally (:2004-2006).
			if (GMC264TickRateManager.RunsNormally())
			{
				{ FMCZone Z(TEXT("animateTick")); MCAmbientParticles::Tick(*Connection, GetWorld()->GetSubsystem<UMCWorldManager>()); }
				{ FMCZone Z(TEXT("particles")); MCParticles::Tick(GetWorld(), Connection); }
			}
		}
		if (McTickAccum > 0.5) McTickAccum = 0.5; // the leftover after the 10-tick catch-up cap (10 x 0.05s, Minecraft.java:284)
		GMCTickPartial = (float)FMath::Clamp(McTickAccum / 0.05, 0.0, 1.0);
		FMCZone Zf(TEXT("frame"));
		{ FMCZone Z(TEXT("update")); UpdateMcView(); }
		const float PtLive = (float)FMath::Clamp(McTickAccum / 0.05, 0.0, 1.0);
		const float Pt = GMC264TickRateManager.RunsNormally() ? PtLive : 1.0f; FMCEnvironment::Get().PartialTick = Pt; // DeltaTracker.java:104-110 getGameTimeDeltaPartialTick(false): 1 while the world is frozen
		if (const UMCWorldManager* Hw = GetWorld()->GetSubsystem<UMCWorldManager>()) { FMCZone Z(TEXT("hidden")); MCHidden::Frame(*Connection, *Hw, MCView_CullFrustum(this).Eye); }
		{ FMCZone Z(TEXT("entities")); for (auto& E : EntityActors) if (E.Value && !MCEnter_Empty()) { MCGpuModels::Who((uint64)(uint32)E.Key + 1); const FMCEntityRecord* Fz = Connection->EntityStore.Find(E.Key); E.Value->DrawFrame(Fz && Connection->EntityStore.IsEntityFrozen(*Fz) ? 1.0f : PtLive); } // LevelExtractor.java:266: only a frozen entity is pinned
		MCGpuModels::Who(0); MCOutline_Frame(this); }
		{ FMCZone Z(TEXT("blockEntities")); AMCChunkActor::DrawAllSpecials(GetWorld(), Pt); }
		FMCZone Zp(TEXT("extract"));
		{ FMCZone Z(TEXT("MCBlockFxDraw")); MCBlockFx::Draw(GetWorld(), Pt); } { FMCZone Z(TEXT("MCChunkBorders_Draw")); MCChunkBorders_Draw(GetWorld()); } { FMCZone Z(TEXT("MCDebugOverlays_Draw")); MCDebugOverlays_Draw(GetWorld()); } { FMCZone Z(TEXT("MCParticlesDraw")); MCParticles::Draw(GetWorld(), Pt); } { FMCZone Z(TEXT("MCBorderWall_Update")); MCBorderWall_Update(GetWorld(), Pt); } // Q267: F3+G chunk borders after the block fx; Q395: the F3+F6 block debug overlays; Q428: the world border wall after the particles (LevelRenderer.java:719)
		MCPlain_Tick(GetWorld()); { FMCZone Z(TEXT("glint")); MCItemModels::TickGlint(); } MCGpuModels::Submit(GetWorld()); // mobs, items, particles: all handed over
	}
	else // the menu has music too
	{
		MCUpdatePause(false); MCServerSleep::Frame([] {});
		MenuSoundAccum = FMath::Min(MenuSoundAccum + DeltaSeconds, 0.2);
		for (; MenuSoundAccum >= 0.05; MenuSoundAccum -= 0.05) MCSoundManager::Tick(Connection, false);
	}

	FMCZone Zrest(TEXT("rest"));
	const bool bScreenOpen = GMCScr.Kind != MC_SCR_CLOSED;
	// Q473 gap4: ES:36 `random = RandomSource.create()` — a fresh unique seed for every opened screen
	// (RandomSource.java:14-16); flag the flip RNG for a clock reseed on the closed->enchanting edge,
	// consumed at the top of FMCEnchantScreen::Tick (MCEnchantScreen.cpp).
	{
		static int32 MCFlipReseedPrevKind = -1;
		if (GMCScr.Kind == MC_SCR_ENCHANT && MCFlipReseedPrevKind != MC_SCR_ENCHANT) GMCScr.Enchant.bFlipReseed = true;
		MCFlipReseedPrevKind = GMCScr.Kind;
		static int32 MCMousePrevKind = -1, MCMousePrevId = -1; // a new AbstractContainerScreen (:79-85, :101): nothing is dragged, and the release of the click that opened it does nothing
		if (GMCScr.Kind != MCMousePrevKind || GMCScr.ContainerId != MCMousePrevId)
		{
			GMCScr.bQuickCrafting = GMCScr.bDoubleClicked = false; GMCScr.QuickCraftSlots.Reset(); GMCScr.LastClickSlot = -1; GMCScr.bSkipNextRelease = true;
			GMCScr.Creative.bQuickCrafting = GMCScr.Creative.bScrolling = GMCScr.Creative.bDoubleClick = false; GMCScr.Creative.QuickCraftSlots.Reset(); GMCScr.Creative.LastClickSlot = -1; GMCScr.Creative.bSkipNextRelease = true;
		}
		MCMousePrevKind = GMCScr.Kind; MCMousePrevId = GMCScr.ContainerId;
	}
	// --- P5INV container screen integration (TASK-P5INV) ---
	{
		// Vanilla shows the OS cursor inside container screens and freezes camera look; the
		// widget converts MouseWinX/Y -> gui px with its own S/DPF (same math as MCHudWidget).
		// Run-60: cursor/input capture is owned by the P6M block below (bUICapture includes the
		// menu state). Setting it here with bScreenOpen alone flip-flopped it every frame while
		// the menu widget wanted the cursor (LogViewport spam ~30 lines/frame).
		if (bScreenOpen)
		{
			// UGameViewportClient::GetMousePosition (GameViewportClient.cpp:1096-1104) reads
			// FViewport::GetMousePos — window-relative px, the space the widget's S/DPF math expects.
			FVector2D MousePos;
			if (MCGui_MousePx(MousePos))
			{
				GMCScr.MouseWinX = MousePos.X;
				GMCScr.MouseWinY = MousePos.Y;
				GMCScr.bMouseValid = true;
			}
		}

		// One-shot cvar harness (consume-on-change, same pattern as mc.test.tp).
		if (const float HX = CVarInvCursorX.GetValueOnGameThread(), HY = CVarInvCursorY.GetValueOnGameThread(); HX >= 0.f && HY >= 0.f) // hover without a click
		{
			GMCScr.bCursorGuiOverride = true; GMCScr.CursorGuiX = HX; GMCScr.CursorGuiY = HY;
		}
		// mc.inv.clickslot: fire a click on change. -2 = hit-test the current cursor.
		static int32 LastClickSlot = -2;
		const int32 ClickSlotNow = CVarInvClickSlot.GetValueOnGameThread();
		if (ClickSlotNow != LastClickSlot)
		{
			LastClickSlot = ClickSlotNow;
			if (ClickSlotNow != -1 && Connection && GMCScr.Kind != MC_SCR_CLOSED)
			{
				const float CX = CVarInvCursorX.GetValueOnGameThread();
				const float CY = CVarInvCursorY.GetValueOnGameThread();
				if (CX >= 0.f && CY >= 0.f)
				{
					GMCScr.bCursorGuiOverride = true;
					GMCScr.CursorGuiX = CX;
					GMCScr.CursorGuiY = CY;
				}
				else
				{
					GMCScr.bCursorGuiOverride = false;
				}
				if (ClickSlotNow == -2)
				{
					int32 BgX = 0, BgY = 0;
					int32 Slot = MCScreen_HitTestSlot(BgX, BgY);
					if (Slot == -1000) Slot = -999;
					MCScreen_Click(Slot, CVarInvButton.GetValueOnGameThread(), CVarInvInput.GetValueOnGameThread(), Connection);
				}
				else
				{
					MCScreen_Click(ClickSlotNow, CVarInvButton.GetValueOnGameThread(), CVarInvInput.GetValueOnGameThread(), Connection);
				}
			}
		}

		// mc.inv.open / mc.inv.close one-shots.
		static int32 LastInvOpenVal = 0;
		const int32 InvOpenNow = CVarInvOpen.GetValueOnGameThread();
		if (InvOpenNow != LastInvOpenVal)
		{
			LastInvOpenVal = InvOpenNow;
			if (InvOpenNow > 0 && Connection && GMCScr.Kind == MC_SCR_CLOSED) MCScreen_OpenInventory();
		}
		static int32 LastInvCloseVal = 0;
		const int32 InvCloseNow = CVarInvClose.GetValueOnGameThread();
		if (InvCloseNow != LastInvCloseVal)
		{
			LastInvCloseVal = InvCloseNow;
			if (InvCloseNow > 0 && Connection && GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, Connection);
		}

		// mc.inv.useonce one-shot right-click at an exact chest pos/face ("X Y Z Face"),
		// bypassing the interactor so GI2 can open the chest regardless of camera aim.
		static FString LastUseOnce;
		const FString UseNow = CVarInvUseOnce.GetValueOnGameThread();
		if (!UseNow.IsEmpty() && UseNow != LastUseOnce && Connection)
		{
			LastUseOnce = UseNow;
			TArray<FString> Parts;
			UseNow.TrimStartAndEnd().ParseIntoArray(Parts, TEXT(" "));
			if (Parts.Num() >= 4)
			{
				const int32 UX = FCString::Atoi(*Parts[0]);
				const int32 UY = FCString::Atoi(*Parts[1]);
				const int32 UZ = FCString::Atoi(*Parts[2]);
				const int32 UFace = FMath::Clamp(FCString::Atoi(*Parts[3]), 0, 5);
				const int32 Seq = Connection->BeginPredictedAction();
				// Cursor = hitLoc - blockPos (c264 BlockHitResult): 1.0 on the clicked face axis,
				// 0.5 elsewhere. Chests ignore the cursor (rotation matters for stairs etc.).
				float CurX = 0.5f, CurY = 0.5f, CurZ = 0.5f;
				switch (UFace)
				{
				case MC264::DIR_DOWN: CurY = 0.0f; break;
				case MC264::DIR_UP: CurY = 1.0f; break;
				case MC264::DIR_NORTH: CurZ = 0.0f; break;
				case MC264::DIR_SOUTH: CurZ = 1.0f; break;
				case MC264::DIR_WEST: CurX = 0.0f; break;
				case MC264::DIR_EAST: CurX = 1.0f; break;
				}
				Connection->SendUseItemsOn(UX, UY, UZ, (int8)UFace, MC264::HAND_MAIN,
					CurX, CurY, CurZ, false, false, Seq);
				Connection->SendPunch(); // Minecraft.java:1826 startAttack-side punch on use (interactor parity)
				UE_LOG(LogMCUnreal, Log, TEXT("INV useonce: UseItemOn(0x42) pos=(%d,%d,%d) face=%d cursor=(%.2f,%.2f,%.2f) seq=%d"),
					UX, UY, UZ, UFace, CurX, CurY, CurZ, Seq);
			}
			CVarInvUseOnce.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
		}

		// mc.inv.action one-shot ServerboundPlayerAction (0x29) — GI2 dispatch discriminator:
		// DROP_ITEM (action 5) empties the held slot, visible via RCON /data get entity Player Inventory.
		static FString LastAction;
		const FString ActionNow = CVarInvAction.GetValueOnGameThread();
		if (!ActionNow.IsEmpty() && ActionNow != LastAction && Connection)
		{
			LastAction = ActionNow;
			TArray<FString> Parts;
			ActionNow.TrimStartAndEnd().ParseIntoArray(Parts, TEXT(" "));
			if (Parts.Num() >= 4)
			{
				// 26.4 ServerboundPlayerActionPacket.Action: 0=START_DESTROY 1=CHANGE_DESTROY_DIRECTION
			// 2=ABORT 3=STOP_DESTROY 4=DROP_ALL 5=DROP_ITEM 6=RELEASE_USE 7=CANCEL_USE 8=SWAP_OFFHAND 9=STAB
			const int32 AAction = FMath::Clamp(FCString::Atoi(*Parts[0]), 0, 9);
				const int32 AX = FCString::Atoi(*Parts[1]);
				const int32 AY = FCString::Atoi(*Parts[2]);
				const int32 AZ = FCString::Atoi(*Parts[3]);
				const int32 ADir = FMath::Clamp(Parts.Num() >= 5 ? FCString::Atoi(*Parts[4]) : 1, 0, 5);
				const int32 ASeq = Parts.Num() >= 6 ? FCString::Atoi(*Parts[5]) : Connection->BeginPredictedAction();
				Connection->SendPlayerAction((uint8)AAction, AX, AY, AZ, (int8)ADir, ASeq);
				UE_LOG(LogMCUnreal, Log, TEXT("INV action: PlayerAction(0x29) action=%d pos=(%d,%d,%d) dir=%d seq=%d"),
					AAction, AX, AY, AZ, ADir, ASeq);
			}
			CVarInvAction.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
		}
	}

	// --- P6M menu / boot-state integration (TASK-P6M) ---
	{
		const bool bMenuState = GMCBootState == EMCBootState::Menu || GMCBootState == EMCBootState::ServerStarting;
		const bool bEditing = GMCBootState == EMCBootState::Playing && (MCChatTakesInput() || GMCDirectConnectMode);
		// TASK-COMBAT JOB 4: the death screen is a Screen (DeathScreen.java isPauseScreen false
		// but the screen layer locks movement/look and shows the cursor — same capture as the
		// container screens; buttons need the cursor).
		const bool bDeath = GMCDeathOpen && GMCBootState == EMCBootState::Playing;
		// Q77: the three HUD screens (book/sign/advancements) are Screens too — cursor shows,
		// move/look ignored (Screen.java isPauseScreen path; same capture as the container screens).
		if (GMCBootState != EMCBootState::Playing) GMCPauseSilent = false; // the world is gone, so is its pause
		const bool bUICapture = bMenuState || bEditing || bScreenOpen || bDeath || GMCHud.bBookOpen || GMCHud.bSignOpen || GMCHud.bAdvOpen
			|| GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected || GMCPauseSilent; // Q132: the game screens capture like the HUD screens (Screen.java isPauseScreen path); Q431 #11: the silent pause is a screen too (Gui.java:310-313 releaseMouse, KeyMapping state dead while a screen is open)
		SetShowMouseCursor(bUICapture || GMCMouseAway);
		// MouseHandler.grabMouse / releaseMouse (:411-437): a screen that opens in the world gets a free mouse in the middle of the window; closing the last one takes the mouse back at
		// once. The engine alone would do both only with the next click. Automated tests never touch the mouse of the user.
		static bool bMcFreePrev = false; static const bool bMcGrab = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
		if (bUICapture != bMcFreePrev && (bUICapture || !GMCMouseAway) && FSlateApplication::IsInitialized() && (!bMcGrab || FSlateApplication::Get().IsActive())) // an inactive window grabs nothing (:412); it does when it is active again
		{
			bMcFreePrev = bUICapture; ULocalPlayer* const LP = Cast<ULocalPlayer>(Player);
			if (!bMcGrab) { if (!bUICapture) FSlateApplication::Get().SetAllUserFocusToGameViewport(); }
			else if (!bUICapture) SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false));
			else if (int32 Vw = 0, Vh = 0; LP && GMCBootState == EMCBootState::Playing) { GetViewportSize(Vw, Vh); if (Vw > 0 && Vh > 0) SetMouseLocation(Vw / 2, Vh / 2); }
		}
		MCMouseWatch(bUICapture);
		// The viewport takes the mouse at the start and whenever the window becomes active, also over a screen. With a button down it lets go by itself when that comes up.
		if (const TSharedPtr<SViewport> View = bMcGrab && bUICapture && GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetGameViewportWidget() : nullptr; View && View->HasMouseCapture() && FSlateApplication::Get().GetPressedMouseButtons().Num() == 0)
			if (ULocalPlayer* const LP = Cast<ULocalPlayer>(Player)) LP->GetSlateOperations().ReleaseMouseCapture().ReleaseMouseLock();
		MCWindowMinimum();
		// the engine COUNTS these calls: only call on a change, else the input stays dead after closing for as long as the screen was open
		const bool bHeld = bUICapture || MCEnter_Locks(); // on the way into a world and out of it one neither walks nor looks round
		if (IsMoveInputIgnored() != bHeld) SetIgnoreMoveInput(bHeld);
		if (IsLookInputIgnored() != bHeld) SetIgnoreLookInput(bHeld);

		// Q500: Gui.java:310-318 — opening a screen calls KeyMapping.releaseAll (KeyMapping.java:59-63): every toggle's
		// sticky goes off (MCMCReleaseAllToggleKeys, MCActions.cpp). Closing it with a level present calls
		// restoreToggleStatesOnScreenClosed (KeyMapping.java:65-71): only key.sneak/key.sprint restore (ToggleKeyMapping.java:53-60
		// needs shouldRestore true — Options.java:661-662 — and KEYBOARD type; key.attack is MOUSE, Options.java:668-670, and
		// key.use has shouldRestore=false, Options.java:667), and the setDown(true) at KeyMapping.java:68 flips the sticky back
		// on through ToggleKeyMapping.java:36-37. The flag clears whether or not the restore happens (ToggleKeyMapping.java:58).
		static bool bMcScreenPrev = false;
		if (bUICapture && !bMcScreenPrev) MCMCReleaseAllToggleKeys();
		else if (!bUICapture && bMcScreenPrev && Connection && Connection->IsInPlay()) // Gui.java Gui.java:316
		{
			if (GMCTgSneakReleasedByScreen) { GMCTgSneakReleasedByScreen = false; if (GMCOptions.Get(TEXT("toggleCrouch")) != 0.0) GMCTgSneakDown = true; } // needsToggle rechecked at ToggleKeyMapping.java:55
			if (GMCTgSprintReleasedByScreen) { GMCTgSprintReleasedByScreen = false; if (GMCOptions.Get(TEXT("toggleSprint")) != 0.0) GMCTgSprintDown = true; }
		}
		bMcScreenPrev = bUICapture;

		// Q132: connection lost in play -> DisconnectedScreen (ClientCommonPacketListenerImpl.java:339-341,382-383:
		// DisconnectedScreen(callbackScreen, GENERIC_DISCONNECT_MESSAGE = translatable("disconnect.lost") (:87), details)).
		// The ported Disconnect() only logs the reason (MCConnection.cpp:514-522), so Reason stays empty.
		static bool bWasInPlay = false;
		const bool bNowInPlay = Connection && Connection->IsInPlay();
		if (bWasInPlay && !bNowInPlay && GMCBootState == EMCBootState::Playing && !GMCGameScreens.bDisconnected)
		{
			GMCGameScreens.bDisconnected = true;
			GMCGameScreens.Disconnect.Title = MCPlainText(MCLang(TEXT("disconnect.lost"))); // DS:23 title component
			// Q458 item (3): createDisconnectScreen (CCPLI.java:377-383) — serverData != null (a remote server) -> JoinMultiplayerScreen(title), own world -> TitleScreen;
			// the back button text follows: TO_SERVER_LIST gui.toMenu (DS:14,32) vs TO_TITLE gui.toTitle (DS:15,60)
			GMCGameScreens.Disconnect.bBackToServerList = !(GMCServerPacks.ServerKey == MCOwnWorldKey());
			GMCGameScreens.Disconnect.BackKey = GMCGameScreens.Disconnect.bBackToServerList ? TEXT("gui.toMenu") : TEXT("gui.toTitle");
			if (!GMCGameScreens.Disconnect.bBackToServerList) MCOwnCrash_Watch(GMCGameScreens.Disconnect, true); // its server may have crashed
		}
		else if (GMCGameScreens.bDisconnected && !GMCGameScreens.Disconnect.bBackToServerList && !GMCGameScreens.Disconnect.bLeaving) MCOwnCrash_Watch(GMCGameScreens.Disconnect, false);
		if (bNowInPlay && !bWasInPlay) { GMCGameScreens.Disconnect.ReportDir.Empty(); GMCGameScreens.Disconnect.BugReportLink.Empty(); } // the buttons of an earlier page
		bWasInPlay = bNowInPlay;
		if (GMCGameScreens.bDisconnected && GMCGameScreens.Disconnect.ReconfigSince >= 0 && !(Connection && Connection->IsConnected())) // lost while reconfiguring: connection.handleDisconnection() (ServerReconfigScreen.java:54-58)
		{
			GMCGameScreens.Disconnect.ReconfigSince = -1; GMCGameScreens.Disconnect.Title = MCPlainText(MCLang(TEXT("disconnect.lost")));
		}

		// P6M run-60: -ExecCmds "mc.net.autojoin 1" is applied after BeginPlay already resolved
		// autojoin once (:560), so the GP7 recipe never connected. Re-check here, one-shot.
		static bool bAutoJoinLateFired = false;
		if (!bAutoJoinLateFired && CVarMCNetAutoJoin.GetValueOnGameThread() != 0 && bMenuState
			&& !(Connection && Connection->IsInPlay()))
		{
			bAutoJoinLateFired = true;
			FString H = CVarMCConnectHost.GetValueOnGameThread();
			if (H.IsEmpty()) H = TEXT("127.0.0.1");
			UE_LOG(LogMCUnreal, Log, TEXT("P6M autojoin (late cvar): connecting to %s:%s as %s"),
				*H, *CVarMCConnectPort.GetValueOnGameThread(), *CVarMCUsername.GetValueOnGameThread());
			ConnectToMinecraftServer(H, FCString::Atoi(*CVarMCConnectPort.GetValueOnGameThread()),
				CVarMCUsername.GetValueOnGameThread());
		}

		// LANG2 run15: mid-run reconnect. The late-autojoin one-shot above is spent after the first
		// join, so a disconnect leaves the client parked with no cvar-driven way back. Change-triggered
		// (mc.net.reconnect 0->non-zero, polled per tick like mc.test.respawn): fires
		// ConnectToMinecraftServer whenever the value changes and we are not in PLAY. ConnectToServer()
		// fully resets (InBuf.Empty, registries, Handshake state) so the re-join is clean; the server's
		// JoinGame re-sets GMCBootState=Playing. Gate driver uses this to recover from the run-14-class
		// ZFAIL-storm disconnect instead of losing G6/G7 to a dead session.
		static int32 LastReconnectVal = 0;
		const int32 ReconnectVal = CVarMCNetReconnect.GetValueOnGameThread();
		if (ReconnectVal != LastReconnectVal)
		{
			LastReconnectVal = ReconnectVal;
			if (ReconnectVal != 0 && !(Connection && Connection->IsInPlay()))
			{
				FString RH = CVarMCConnectHost.GetValueOnGameThread();
				if (RH.IsEmpty()) RH = TEXT("127.0.0.1");
				UE_LOG(LogMCUnreal, Log, TEXT("MC RECONNECT: connecting to %s:%s as %s (val=%d)"),
					*RH, *CVarMCConnectPort.GetValueOnGameThread(), *CVarMCUsername.GetValueOnGameThread(), ReconnectVal);
				GMCBootState = EMCBootState::Joining;
				ConnectToMinecraftServer(RH, FCString::Atoi(*CVarMCConnectPort.GetValueOnGameThread()),
					CVarMCUsername.GetValueOnGameThread());
			}
		}

		// Keyboard focus for the chat / direct-connect edit line: focus the menu leaf widget
		// when entering edit mode, clear on exit. FMCMenuLeaf consumes Enter/Esc/Backspace/chars;
		// unhandled keys (F3, E...) fall through to the BindKey handlers below.
		static bool bLastEditing = false;
		// The pages of the title take it as well: without it a real key never reached them, only the ones of the tests. Not while a button is down: every press gives the focus to the
		// viewport, and taking it away again lets the engine release the button in the middle of a drag (UGameViewportClient::LostFocus).
		const bool bLeafKeys = bEditing || MCMenu_WantsKeys();
		// In the chat only the left button drags anything. Whoever runs with a mouse button held (the user sprints with button 5) and opens the chat must be able to type at once.
		const bool bButtonDown = bEditing ? FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton) : FSlateApplication::Get().GetPressedMouseButtons().Num() > 0;
		const TSharedPtr<SWidget> EditLeaf = bLeafKeys && MenuWidget ? MCMenu_KeyLeaf() : nullptr;
		if (!bButtonDown && (bLeafKeys != bLastEditing || (EditLeaf && !EditLeaf->HasKeyboardFocus()))) // a click into the world takes the focus away
		{
			bLastEditing = bLeafKeys;
			if (bLeafKeys && MenuWidget)
			{
				if (TSharedPtr<SWidget> Leaf = MCMenu_KeyLeaf())
					FSlateApplication::Get().SetKeyboardFocus(Leaf.ToSharedRef(), EFocusCause::SetDirectly);
			}
			else
			{
				FSlateApplication::Get().SetAllUserFocusToGameViewport(); // the keys belong to the game again
			}
		}

		// Joining timeout: no JoinGame within 20s -> back to the menu with a status line.
		static double JoiningSince = -1.0;
		if (GMCBootState == EMCBootState::Joining)
		{
			// Connection.java: 30 s without an answer; reading a page of the join (code of conduct, dialog) does not count.
			if (JoiningSince < 0.0 || GMCMenuCodeOfConductOpen || GMCServerPacks.Packs.ContainsByPredicate([](const FMCGMCServerPack& K) { return K.bDownloading; }) || (GMCGameScreens.Kind != FMCGameScreens::EKind::Connect && GMCGameScreens.Kind != FMCGameScreens::EKind::None)) JoiningSince = FPlatformTime::Seconds();
			else if (FPlatformTime::Seconds() - JoiningSince > 30.0 && !(Connection && Connection->IsInPlay()))
			{
				if (Connection) Connection->Disconnect(TEXT("join timed out"));
				GMCGameScreens.Disconnect.Reason = MCPlainText(MCLang(TEXT("disconnect.timeout"))); GMCGameScreens.bJoinFailed = true;
				GMCBootState = EMCBootState::Menu;
				JoiningSince = -1.0;
				UE_LOG(LogMCUnreal, Warning, TEXT("P6M: Joining timed out after 30s - back to menu"));
			}
		}
		else JoiningSince = -1.0;
	}

	// Screen.mouseDragged and mouseReleased for every screen (MouseHandler.handleAccumulatedMovement :303, onButton :114-130): only when the mouse moved, with the way since the last
	// time, and the release also when the screen that was pressed is gone or the button came up outside the window. Text fields and some scroll bars follow by themselves (FMCBoxInput).
	{
		static bool bMcHeld = false; static uint32 McPress = 0; static double HeldX = 0, HeldY = 0; double MX = 0, MY = 0, PX = 0, PY = 0; int32 GW = 0, GH = 0;
		const bool bHeld = FMCBoxInput::Held(); if (const uint32 Press = FMCBoxInput::PressAt(PX, PY); Press != McPress) { McPress = Press; HeldX = PX; HeldY = PY; bMcHeld = true; } // also a click that began and ended in one frame is let go
		if (bHeld && MCMcGuiMouse(MX, MY, GW, GH) && (MX != HeldX || MY != HeldY))
		{
			const double DX = MX - HeldX, DY = MY - HeldY; HeldX = MX; HeldY = MY;
			if (GMCBootState != EMCBootState::Playing) MCMenu_Dragged(MX, MY, DX, DY);
			else if (GMCHud.bAdvOpen) GMCHud.AdvScreen.Drag(DX, DY); // AdvancementsScreen.mouseDragged (:165-178)
			else GMCGameScreens.Drag(MX, MY, DY);
		}
		if (bMcHeld && !bHeld) { GMCHud.AdvScreen.bScrolling = false; GMCGameScreens.Release(); MCMenu_Released(HeldX, HeldY); }
		bMcHeld = bHeld;
	}
	// A button that came up where the viewport did not hear of it must not stay down here: the next screen, or the game itself (mining, using), would see it held.
	if (PlayerInput && FSlateApplication::IsInitialized())
	{
		static int32 Lost[3] = { -1, -1, -1 }; static const FKey Buttons[3] = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton }; // -1: Slate has not seen it down (a simulated key)
		for (int32 i = 0; i < 3; ++i)
		{
			if (!IsInputKeyDown(Buttons[i])) { Lost[i] = -1; continue; } if (FSlateApplication::Get().GetPressedMouseButtons().Contains(Buttons[i])) { Lost[i] = 0; continue; }
			if (Lost[i] >= 0 && ++Lost[i] > 2) { Lost[i] = -1; InputKey(FInputKeyEventArgs::CreateSimulated(Buttons[i], IE_Released, 0.0f)); }
		}
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Win && GMCGameScreens.bWinOpen) // WinScreen.keyPressed / keyReleased (:91-119): MCScreenKey knows neither the releases nor the Ctrl keys
	{
		static bool WinDown[4] = {}; static const TPair<FKey, int32> WinKeys[4] = { { EKeys::Up, 82 }, { EKeys::SpaceBar, 32 }, { EKeys::LeftControl, 1073742048 }, { EKeys::RightControl, 1073742052 } };
		for (int32 i = 0; i < 4; ++i) { const bool b = IsInputKeyDown(WinKeys[i].Key); if (WinDown[i] != b) GMCGameScreens.Win.Key(WinKeys[i].Value, b); WinDown[i] = b; }
	}
	// The wheel: every notch of the frame (a key binding tells only that there was one), with the part of a notch that a touchpad or a fine wheel sends (MouseHandler.onScroll :162-197).
	if (PlayerInput)
	{
		const auto Notches = [this](const FKey& K) { const FKeyState* S = PlayerInput->GetKeyState(K); return S ? S->EventCounts[IE_Pressed].Num() : 0; };
		const int32 Up = Notches(EKeys::MouseScrollUp), Down = Notches(EKeys::MouseScrollDown);
		if (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0.0) { for (int32 i = 0; i < Up; ++i) MCWheelEvent(1.0); for (int32 i = 0; i < Down; ++i) MCWheelEvent(-1.0); }
		else if (Up + Down > 0) { const double Way = PlayerInput->GetRawKeyValue(EKeys::MouseWheelAxis); const int32 N = FMath::Min(Up + Down, 64); for (int32 i = 0; i < N; ++i) if (Way != 0.0) MCWheelEvent(Way / N); }
	}
	for (const double X : MCWheel_TakeX()) MCWheelEventX(X);
	TickMcScrQuickCraftDrag(); // Q253: survival container quick-craft drag add while a container mouse button is held

	// Q142: showSubtitles waits for the lazily registered cvar (MCHud.cpp:790) — apply it once the HUD painted.
	if (GMcSubsPending >= 0.0)
	{
		if (IConsoleVariable* Subs = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.showSubtitles")))
		{ Subs->Set(GMcSubsPending != 0.0 ? 1 : 0, ECVF_SetByCode); GMcSubsPending = -1.0; }
	}

	if (CVarTestCmdFile.GetValueOnGameThread() != 0)
	{
		PollCommandFile();
	}
	if (UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr)
	{
		FMCZone Z(TEXT("compileSections"));
		// Every frame, not only after a teleport (as it was until 2026-12-26): what is drawn, made first, thrown away and healed all counts from this chunk. After walking away from it, a smaller distance threw away the chunks around the player.
		static bool bWarm = false; if (!bWarm && Connection && Connection->IsInPlay()) { bWarm = true; MCPlace_Warm(); } // once, while the world loads
		if (Connection && Connection->IsInPlay()) WM->SetPlayerChunk(FMath::FloorToInt32(GMCPlayer.Pos.X / 16.0), FMath::FloorToInt32(GMCPlayer.Pos.Z / 16.0));
		WM->TickWorld(DeltaSeconds);
		static double LastDump = 0.0;
		const double Now = FPlatformTime::Seconds();
		if (Now - LastDump > 5.0)
		{
			LastDump = Now;
			WM->DebugDump(); MCCrashNotes::Set(TEXT("place"), FString::Printf(TEXT("%.1f %.1f %.1f in %s"), McX, McY, McZ, *FMCEnvironment::Get().DimensionType())); MCCrashNotes::Set(TEXT("world"), FString::Printf(TEXT("%d chunk actors, %d entities, screen %d"), WM->GetChunkActors().Num(), EntityActors.Num(), (int32)GMCScr.Kind));
			if (const APawn* P = GetPawn())
				UE_LOG(LogMCUnreal, Log, TEXT("Pawn loc=%s rot=%s cam=%s"),
					*P->GetActorLocation().ToString(), *P->GetActorRotation().ToString(),
					*GetControlRotation().ToString());
		}
	}
}

FString MCInputNameFromKey(const FKey& Key); // Gui/MCKeyBindsScreen.cpp: empty = Java has no name for it
void AMCUnrealPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;
	UE_LOG(LogMCUnreal, Log, TEXT("input setup: %s has %d key bindings, component %s"), *GetName(), InputComponent->KeyBindings.Num(), *InputComponent->GetName());
	if (InputComponent->KeyBindings.Num() > 0) return; // set up again on the same component: every key would count twice
	// Q365b: bind an action that has a KeyMapping (Options.java:656-702) to the key the user bound;
	// key.keyboard.unknown binds nothing (KeyMapping.java:118-120). The cache feeds MCRebuildKeyBindings.
	auto BindMcAction = [this](const TCHAR* OptionName, void (AMCUnrealPlayerController::*ActionFn)())
	{
		const FMCKeyMapping* Map = GMCOptions.FindKey(OptionName);
		McBoundBindings.Add(OptionName, Map ? Map->Key : FString(TEXT("key.keyboard.unknown")));
		const FKey BoundK = MCBoundKey(OptionName);
		if (BoundK == EKeys::Invalid) return;
		InputComponent->BindKey(BoundK, IE_Pressed, this, ActionFn); // a second action on the same key gets its own binding and both run
	};
	// --- P5INV input (TASK-P5INV) ---
	// E toggles the survival inventory screen (vanilla key.inventory; the server player's
	// containerMenu starts as InventoryMenu(cid 0), so opening is client-side — no packet).
	BindMcAction(TEXT("key.inventory"), &AMCUnrealPlayerController::MCInvToggleInventory);
	// Esc closes the open screen -> ServerboundContainerClosePacket(cid) (vanilla
	// AbstractContainerScreen.java:563-565, :720-727 -> player.closeContainer,
	// ServerPlayer.java:1493-1496).
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AMCUnrealPlayerController::MCInvCloseKey);
	// Mouse buttons route to container clicks while a screen is open. Left/Right = PICKUP
	// primary(0)/secondary(1) — the two isContainerClickButton values (AbstractContainerMenu.java
	// getClickAction :820-828). Middle = SWAP with buttonNum = selected hotbar slot (doClick :471-508).
	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AMCUnrealPlayerController::MCInvClickPrimary);
	InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AMCUnrealPlayerController::MCInvClickSecondary);
	InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AMCUnrealPlayerController::MCInvClickSwap);
	// Shift held -> QUICK_MOVE input (AbstractContainerScreen.mouseClicked :338-371).
	InputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AMCUnrealPlayerController::MCInvShiftPressed);
	InputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AMCUnrealPlayerController::MCInvShiftReleased);
	InputComponent->BindKey(EKeys::RightShift, IE_Pressed, this, &AMCUnrealPlayerController::MCInvShiftPressed);
	InputComponent->BindKey(EKeys::RightShift, IE_Released, this, &AMCUnrealPlayerController::MCInvShiftReleased);
	// --- P6M input (TASK-P6M) ---
	// T opens the chat input (vanilla key.chat; ChatScreen focus transfer via the menu leaf). Q365b: bound keys.
	BindMcAction(TEXT("key.chat"), &AMCUnrealPlayerController::MCChatToggleKey);
	BindMcAction(TEXT("key.command"), &AMCUnrealPlayerController::MCCommandKey);
	BindMcAction(TEXT("key.toggleGui"), &AMCUnrealPlayerController::MCHideHudKey); // F1 hides the HUD (Options.java:683 key.toggleGui)
	// F3 debug overlay. Q239: the overlay toggles when the modifier key is RELEASED and no debug combo
	// was used (KeyboardHandler.java:546-551); the press runs the debug-crash-key bookend (:464-476).
	// Q408: every debug key is bound from the options — Java asks options.keyDebugXxx.matches on every
	// key event (KeyboardHandler.java:459-596), so a rebind in Controls takes effect. Same tracking
	// pattern as BindMcAction above: MCRebuildKeyBindings re-runs this when a stored key changed.
	auto TrackMcDebugKey = [this](const TCHAR* OptionName) -> FKey
	{
		const FMCKeyMapping* Map = GMCOptions.FindKey(OptionName);
		McBoundBindings.Add(OptionName, Map ? Map->Key : FString(TEXT("key.keyboard.unknown")));
		return MCBoundKey(OptionName);
	};
	const FKey ModK = TrackMcDebugKey(TEXT("key.debug.modifier")); // :465 debugModifierDown (MCOptions.cpp:298, default f3)
	const FKey OvlK = TrackMcDebugKey(TEXT("key.debug.overlay"));  // :552-553 (MCOptions.cpp:297, default f3)
	if (ModK != EKeys::Invalid)
	{
		InputComponent->BindKey(ModK, IE_Pressed, this, &AMCUnrealPlayerController::MCF3PressKey);
		InputComponent->BindKey(ModK, IE_Released, this, &AMCUnrealPlayerController::MCF3ReleaseKey);
	}
	// :552-553: when the overlay key differs from the modifier, the overlay toggles on the OVERLAY key's
	// release; the bookend (:467) runs on that edge too. Same key -> MCF3ReleaseKey toggles on release.
	if (OvlK != EKeys::Invalid && OvlK != ModK)
	{
		FInputKeyBinding OvlB(FInputChord(OvlK), IE_Released); OvlB.bConsumeInput = false;
		OvlB.KeyDelegate.GetDelegateWithKeyForManualSet().BindLambda([this](FKey)
		{
			MCDebugCrashKeyEdge(); // :467-476 bookend on every key event
			const FMCKeyMapping* ModMap = GMCOptions.FindKey(TEXT("key.debug.modifier"));
			const FMCKeyMapping* OvlMap = GMCOptions.FindKey(TEXT("key.debug.overlay"));
			if (ModMap && OvlMap && ModMap->Key != OvlMap->Key) MCF3ToggleKey(); // :552-553 keys differ -> overlay release toggles
		});
		InputComponent->KeyBindings.Add(OvlB);
	}
	// Q239: F3+C debug crash countdown key (key.debug.crash, MCOptions.cpp:307) — Q408: follows the
	// option. The press and release edges feed the bookend (:466-476); the 10s countdown ticks in TickMcGame.
	const FKey CrashK = TrackMcDebugKey(TEXT("key.debug.crash"));
	if (CrashK != EKeys::Invalid)
	{
		InputComponent->BindKey(CrashK, IE_Pressed, this, &AMCUnrealPlayerController::MCDebugCrashKeyEdge);
		InputComponent->BindKey(CrashK, IE_Released, this, &AMCUnrealPlayerController::MCDebugCrashKeyEdge);
	}
	// Q239: F3 debug combos (handleDebugKeys :176-371) — A reload chunks (:198-202), C copy location
	// (:320-335), D clear chat (:210-213), G chunk borders (:215-219), H advanced tooltips (:221-226),
	// I copy recreate command (:228-234), N spectator toggle (:236-247), F4 game mode switcher
	// (:249-257), P pause on lost focus (:283-288), T reload resource packs (:302-306). Q has NO case
	// in handleDebugKeys — F3+Q falls through (:583-589) to the plain Q drop binding above. Q375 adds S
	// dump dynamic textures (:290-300), L profiling (:308-318) and 4 lightmap texture (:358-361).
	// Q408: the list is built from the options — every key.debug.* option (MCOptions.cpp:297-325), each
	// key once (the default f3/c collisions dedupe), bound IE_Pressed -> MCDebugComboKey.
	{
		TArray<FKey> DebugComboKeys;
		for (const FMCKeyMapping& DMap : GMCOptions.Keys)
		{
			if (!DMap.Name.StartsWith(TEXT("key.debug."))) continue;
			McBoundBindings.Add(*DMap.Name, DMap.Key); // tracked like BindMcAction — a rebind rebuilds the list
			const FKey K = MCBoundKey(*DMap.Name);
			if (K != EKeys::Invalid && !DebugComboKeys.Contains(K)) DebugComboKeys.Add(K);
		}
		for (const FKey& K : DebugComboKeys)
		{
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.bConsumeInput = false;
			B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCDebugComboKey);
			InputComponent->KeyBindings.Add(B);
		}
	}
	// B while the modifier is held toggles the entity hit boxes (key.debug.showHitboxes,
	// MCOptions.cpp:305; KeyboardHandler.java:204-208 runs from handleDebugKeys :563-564 only while the
	// debug modifier is down :465). Q408: follows the option. The ScreenKeys loop below still routes a
	// plain B to the book/sign.
	const FKey HitK = TrackMcDebugKey(TEXT("key.debug.showHitboxes"));
	if (HitK != EKeys::Invalid) InputComponent->BindKey(HitK, IE_Pressed, this, &AMCUnrealPlayerController::MCHitboxesKey);
	// F5 cycles the camera type (vanilla key.togglePerspective, Minecraft.java:2013). Q365b: bound key.
	BindMcAction(TEXT("key.togglePerspective"), &AMCUnrealPlayerController::MCTogglePerspective);
	// --- TASK-COMBAT input (JOB 1-4) ---
	// Left click = attack/swing (vanilla key.attack -> Minecraft.startAttack :1804). Also bound
	// above to MCInvClickPrimary for container clicks; the combat handler no-ops when a screen or
	// the death screen is open.
	BindMcAction(TEXT("key.attack"), &AMCUnrealPlayerController::MCCombatMouseLeft); // Q365b: key.attack is a KeyMapping (Options.java:668-670, MOUSE 1)
	// Right click = use/eat (vanilla key.use -> Minecraft.startUseItem :1830-1840; held state
	// rightClickHold drives the 32-tick eat). Q365b: bound key (Options.java:667, MOUSE 3).
	BindMcAction(TEXT("key.use"), &AMCUnrealPlayerController::MCCombatMouseRightPressed);
	// Hotbar 1-9 select slots (vanilla key.slot_1..9, InputMappings.java; selects locally +
	// ServerboundSetCarriedItemPacket).
	// The wheel itself is read in Tick (MCWheelEvent, MCWheelEventX).
	BindMcAction(TEXT("key.drop"), &AMCUnrealPlayerController::MCDropKey);             // Q365b: Options.java:665
	BindMcAction(TEXT("key.swapOffhand"), &AMCUnrealPlayerController::MCSwapHandsKey); // Q365b: Options.java:664
	// Q431 #1: KeyMapping.click fires on every OS auto-repeat press (KeyboardHandler.java:587-588 runs on each
	// press/repeat event) and handleKeybinds drains all clicks (Minecraft.java:2062-2072) — holding Q streams one
	// drop per repeat and holding F re-swaps, so the two keys bind IE_Repeat as well as IE_Pressed.
	const FKey McDropRepK = MCBoundKey(TEXT("key.drop"));
	const FKey McSwapRepK = MCBoundKey(TEXT("key.swapOffhand"));
	if (McDropRepK != EKeys::Invalid) InputComponent->BindKey(McDropRepK, IE_Repeat, this, &AMCUnrealPlayerController::MCDropKey);
	if (McSwapRepK != EKeys::Invalid) InputComponent->BindKey(McSwapRepK, IE_Repeat, this, &AMCUnrealPlayerController::MCSwapHandsKey);
	// Q365d: key.pickItem (Options.java:671, default middle mouse) — pickBlockOrEntity with no screen open
	// (Minecraft.java:2097-2099); the container/options middle-click branches stay on the raw button (:1335).
	BindMcAction(TEXT("key.pickItem"), &AMCUnrealPlayerController::MCPickItemKey);
	// Q365d: key.spectatorHotbar (Options.java:699, default middle mouse) — spectator hotbar action (Minecraft.java:2101-2105).
	BindMcAction(TEXT("key.spectatorHotbar"), &AMCUnrealPlayerController::MCSpectatorHotbarKey);
	// Hotbar 1-9 select slots (vanilla key.hotbar.1..9, Options.java:685-695; Q365b: bound keys).
	{
		void (AMCUnrealPlayerController::*SlotFns[9])() = {
			&AMCUnrealPlayerController::MCCombatSlotOne, &AMCUnrealPlayerController::MCCombatSlotTwo,
			&AMCUnrealPlayerController::MCCombatSlotThree, &AMCUnrealPlayerController::MCCombatSlotFour,
			&AMCUnrealPlayerController::MCCombatSlotFive, &AMCUnrealPlayerController::MCCombatSlotSix,
			&AMCUnrealPlayerController::MCCombatSlotSeven, &AMCUnrealPlayerController::MCCombatSlotEight,
			&AMCUnrealPlayerController::MCCombatSlotNine
		};
		for (int32 SlotI = 0; SlotI < 9; ++SlotI) BindMcAction(*FString::Printf(TEXT("key.hotbar.%d"), SlotI + 1), SlotFns[SlotI]);
	}
	// --- Q77 input: advancements (L) + book/sign key routing ---
	// L toggles the advancements screen (vanilla Options.keyAdvancements, Options.java:681 default GLFW_KEY_L). Q365b: bound key.
	BindMcAction(TEXT("key.advancements"), &AMCUnrealPlayerController::MCAdvToggleKey);
	// Typing keys -> the open book (GLFW Vk) or sign (Windows VK), same dispatch as MCHudChat.cpp:212-215.
	// T/E/Q/F/Slash/digits already bound above: the world handlers gate on McScreenAny / IsLookInputIgnored.
	{
		const FKey ScreenKeys[] = {
			EKeys::BackSpace, EKeys::Delete, EKeys::Home, EKeys::End, EKeys::Enter,
			EKeys::Tab, // Q150: tab navigation on the social / dialog screens (Screen.java:144-145); the other branches ignore it
			EKeys::PageUp, EKeys::PageDown, EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right,
			EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I,
			EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R,
			EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
			EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six,
			EKeys::Seven, EKeys::Eight, EKeys::Nine,
			EKeys::SpaceBar, EKeys::Slash, EKeys::Period, EKeys::Comma, EKeys::Hyphen, EKeys::Equals,
			EKeys::Semicolon, EKeys::Apostrophe, EKeys::Backslash, EKeys::LeftBracket, EKeys::RightBracket
		};
		for (const FKey& K : ScreenKeys) for (const EInputEvent Ev : { IE_Pressed, IE_Repeat }) // a held key repeats
		{
			FInputKeyBinding B(FInputChord(K), Ev); B.bConsumeInput = false;
			B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCScreenKey);
			InputComponent->KeyBindings.Add(B);
		}
	}
	// Every other key and button of the keyboard and the mouse for the Key Binds page (F keys, number pad, Shift, Ctrl, Alt, Caps Lock, mouse 4 and 5): the list above holds only what types or moves in screens.
	{
		TArray<FKey> All; EKeys::GetAllKeys(All); const TSet<FKey> Have = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton, EKeys::Escape, EKeys::Enter, EKeys::SpaceBar }; // these also choose the row that waits: MCScreenKey and the clicks bind them
		for (const FKey& K : All)
		{
			if (K.IsGamepadKey() || K.IsTouch() || K.IsGesture() || K.IsAxis1D() || K.IsAxis2D() || K.IsAxis3D() || Have.Contains(K) || MCInputNameFromKey(K).IsEmpty()) continue;
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.bConsumeInput = false; B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCBindAnyKey); InputComponent->KeyBindings.Add(B);
			WorldKeysMore.Add(K);
		}
	}
	// Q238: world activator keys — keyQuickActions (default g, Options.java:682) opens the quick actions
	// dialog (Minecraft.java:2058-2060, KeyMapping.consumeClick) and keySmoothCamera (default unknown,
	// Options.java:679) toggles options.smoothCamera (:2021-2023). IE_Pressed only = consumeClick fires
	// once per press (no auto-repeat, unlike the ScreenKeys loop above); MCWorldActivatorKey matches the
	// pressed key against the GMCOptions key bindings at runtime.
	{
		const FKey WorldKeys[] = {
			EKeys::Escape, EKeys::Tab, EKeys::SpaceBar, EKeys::Hyphen, EKeys::Equals,
			EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I,
			EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R,
			EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
			EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six,
			EKeys::Seven, EKeys::Eight, EKeys::Nine,
			EKeys::Semicolon, EKeys::Apostrophe, EKeys::Comma, EKeys::Period, EKeys::Slash,
			EKeys::LeftBracket, EKeys::RightBracket, EKeys::Backslash,
			EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5, EKeys::F6, EKeys::F7, EKeys::F8,
			EKeys::F9, EKeys::F10, EKeys::F11, EKeys::F12 // UE EKeys stops at F12 (Java InputConstants.java:455 has f13+, no UE key to bind)
		};
		TArray<FKey> WorldAll(WorldKeys, UE_ARRAY_COUNT(WorldKeys)); for (const FKey& K : WorldKeysMore) WorldAll.AddUnique(K); WorldKeysMore.Reset(); // a binding may lie on any key
		for (const FKey& K : WorldAll)
		{
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.bConsumeInput = false;
			B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCWorldActivatorKey);
			InputComponent->KeyBindings.Add(B);
		}
	}
	// Mouse release ends the advancements drag (AdvancementsScreen.mouseReleased :181-184, isScrolling=false).
	for (const FKey& K : { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton })
	{
		FInputKeyBinding B(FInputChord(K), IE_Released); // MouseButtonEvent.button() of the release is the button that came up, not the last one that went down
		B.KeyDelegate.GetDelegateWithKeyForManualSet().BindLambda([this](FKey Up) { McInvPressedButton = Up == EKeys::LeftMouseButton ? 0 : Up == EKeys::RightMouseButton ? 1 : 2; MCInvMouseReleased(); });
		InputComponent->KeyBindings.Add(B);
	}
}

// Q365b: a key binding changed or was reset in the options (MCKeyBindsScreen writes GMCOptions.Keys directly)
// or options.txt loaded (BeginPlay) — when the stored keys differ from what SetupInputComponent bound, the
// bindings are rebuilt on the next tick, not from inside the key delegate that made the change.
void AMCUnrealPlayerController::MCRebuildKeyBindings()
{
	if (!InputComponent) return;
	for (const TPair<FString, FString>& KV : McBoundBindings)
	{
		const FMCKeyMapping* Map = GMCOptions.FindKey(*KV.Key);
		const FString NowKey = Map ? Map->Key : FString(TEXT("key.keyboard.unknown"));
		if (NowKey != KV.Value)
		{
			InputComponent->KeyBindings.Empty(); // SetupInputComponent bails out while the count is > 0 (:1310)
			McBoundBindings.Reset();             // SetupInputComponent fills it again through BindMcAction
			SetupInputComponent();
			return;
		}
	}
}

// P5INV: E key — open the inventory when closed, close (with SB 0x13) when open.
void AMCUnrealPlayerController::MCInvToggleInventory()
{
	if (!Connection || !Connection->IsInPlay()) return;
	if (McScreenAny()) return; // Q77: book/sign/advancements screens own the keyboard (vanilla screens consume E)
	// A focused search box keeps the key (AbstractContainerScreen.keyPressed: isInputCaptured).
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative ? GMCScr.Creative.CapturesInput() : GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Book.bOpen && GMCScr.Book.SearchBox.bFocused) return;
	if (GMCScr.Kind == MC_SCR_ANVIL && GMCScr.AnvilBox.bFocused) return;
	if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, Connection);
	else MCScreen_OpenInventory(); // riding a horse sends OPEN_INVENTORY there
}

// P5INV: Esc — close the open screen with ServerboundContainerClosePacket.
// P6M: chat / direct-connect overlays close first (vanilla Esc priority: ChatScreen closes
// before the pause/inventory layer — the leaf also handles Esc when focused, this covers the
// unfocused case).
void AMCUnrealPlayerController::MCInvCloseKey()
{
	if (MCChatTakesInput()) { MCMenu_CloseChat(); return; }
	if (GMCDirectConnectMode) { GMCDirectConnectMode = false; GMCChatInput.Empty(); return; }
	// Q431 #11: the silent pause is the open screen; its Escape closes it like every screen (Screen.keyPressed
	// :134-138 -> onClose -> setScreen(null), Gui.java:314-322), before any other Escape handling.
	if (GMCPauseSilent) { GMCPauseSilent = false; return; }
	// Q142: Escape on the title-screen options screen — a rebinding takes Escape as the key
	// (KeyBindsScreen.java:88-108), otherwise Back() walks to the previous page; leaving the main page
	// closes the screen and saves (OptionsScreen.java:79-92 onClose -> setScreen(lastScreen)).
	if (GMCMenuOptionsOpen)
	{
		if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(EKeys::Escape);
		else if (!GMCMenuOptions.Back())
		{
			GMCMenuOptionsOpen = false;
			GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
			MCApplyMcOptions();
		}
		return;
	}
	// Q77: the three HUD screens close on Escape (vanilla screens handle Esc themselves:
	// AdvancementsScreen.keyPressed :129-142 -> removed() :93-100 sends closedScreen).
	if (GMCHud.bBookOpen) // Q135: the lectern's close sends ServerboundContainerClosePacket (LecternScreen.onClose LS:44-48 -> player.closeContainer); a plain book view closes with no packet (BVS:116-120)
	{
		if (GMCHud.Book.bLectern && GMCHud.LecternContainerId >= 0 && Connection) Connection->SendContainerClose(GMCHud.LecternContainerId);
		GMCHud.CloseBook(); GMCHud.LecternContainerId = -1;
		return;
	}
	if (GMCHud.bSignOpen) { GMCHud.CloseSign(); return; }
	if (GMCHud.bAdvOpen)
	{
		GMCHud.bAdvOpen = false;
		if (GMCHud.SendSeen) GMCHud.SendSeen(FString(), true); // removed(): Action.CLOSED_SCREEN
		if (GMCGameScreens.bAdvFromPause) { GMCGameScreens.bAdvFromPause = false; GMCGameScreens.Open(FMCGameScreens::EKind::Pause); } // onClose -> setScreen(lastScreen)
		return;
	}
	// Q132: the game screens close on Escape (Screen.keyPressed :135-138 -> onClose).
	if (GMCGameScreens.bDisconnected && GMCGameScreens.Disconnect.ReconfigSince >= 0) return; // ServerReconfigScreen.shouldCloseOnEsc = false
	if (MCEnter_Leaving()) return; // the way out only gets quicker
	if (GMCGameScreens.bDisconnected && GMCGameScreens.Disconnect.bLeaving) return; // Q458: the leave screen is up (ProgressScreen.shouldCloseOnEsc = false, PS:22-24); it ends on its own (Minecraft.java:2285-2293)
	if (GMCGameScreens.bDisconnected) { GMCGameScreens.bDisconnected = false; GMCBootState = EMCBootState::Menu; if (GMCGameScreens.Disconnect.bBackToServerList) GMCMenuScreen = EMCMenuScreen::ServerList; return; } // DisconnectedScreen back (DS:58-60); Q458 item (3): serverData != null -> JoinMultiplayerScreen (CCPLI.java:378-380), own world -> title (:379)
	// Q142: Escape on the in-game options screen (opened from pause, PauseScreen.java:152) — a rebinding
	// takes Escape (KeyBindsScreen.java:88-108), otherwise Back(); leaving the main page returns to the
	// pause menu and saves (OptionsScreen.java:79-92 onClose -> setScreen(lastScreen) = pause).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options)
	{
		if (GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds && GMCGameScreens.KeyBinds.SelectedKey >= 0) GMCGameScreens.KeyBinds.KeyPressed(EKeys::Escape);
		else if (!GMCGameScreens.Options.Back())
		{
			GMCGameScreens.Open(FMCGameScreens::EKind::Pause);
			GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
			MCApplyMcOptions();
		}
		return;
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Pause) { GMCGameScreens.Close(); return; }                          // Screen.keyPressed :134-138 Escape -> onClose -> setScreen(null) (Screen.java:214-216)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::InBed) { GMCGameScreens.InBed.KeyEscape(); return; }                // IB:26-28 onClose sends STOP_SLEEPING, the screen stays until the player wakes (Gui.java:106-108)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Stats) { GMCGameScreens.Close(); GMCGameScreens.Open(FMCGameScreens::EKind::Pause); return; } // onClose -> setScreen(lastScreen) = pause (StatsScreen.java:162-164)
	// Q150: the Q150 screens close on Escape (Screen.keyPressed :134-138 -> onClose).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Social) { if (GMCGameScreens.Social.OnClose) GMCGameScreens.Social.OnClose(); else GMCGameScreens.Close(); return; } // SIS.onClose -> setScreen(backgroundScreen) (SIS:240-242)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::EnvAttributes) { GMCGameScreens.Key(EKeys::Escape, false, false); return; } // closes to the screen it was opened over (DEAOSS:59-61)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::DebugOptions) { GMCGameScreens.Close(); return; } // Q362b: DOSC has no onClose override -> Screen.onClose -> setScreen(null) (Screen.java:214-216); Close clears bOpen
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::WorldOptions) { GMCGameScreens.Open(FMCGameScreens::EKind::Pause); return; } // WOS onClose -> setScreen(lastScreen) = pause (PauseScreen.java:153)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::CommandBlock) { GMCGameScreens.CommandBlock.Close(); GMCGameScreens.Close(); return; } // ACE.onClose -> setScreen(null) (ACE:114)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Structure) { GMCGameScreens.StructureScreen.Cancel(); GMCGameScreens.bStructureOpen = false; GMCGameScreens.Close(); return; } // onCancel restores the initial values (SBES:84-93)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Jigsaw) { GMCGameScreens.bJigsawOpen = false; GMCGameScreens.Close(); return; } // JBES onCancel -> setScreen(null)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::TestBlock || GMCGameScreens.Kind == FMCGameScreens::EKind::TestInstance) { GMCGameScreens.bTestBlockOpen = GMCGameScreens.bTestInstanceOpen = false; GMCGameScreens.Close(); return; } // TBES:82-85, TIBES:203-205
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Dialog)
	{
		if (GMCGameScreens.Dialog.bShowWarning) GMCGameScreens.Warning.Key(41); // the warning overlay is the open screen; its escape goes back (DS:255-262)
		else GMCGameScreens.Dialog.Key(41, false, false);                       // Screen.keyPressed :135-138 escape -> onClose (canCloseWithEscape inside)
		return;
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Waiting) { GMCGameScreens.Waiting.Key(41); return; } // WFR escape only when active (WFR:66-74)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Win) { GMCGameScreens.FinishWin(); return; } // no shouldCloseOnEsc override -> default true (WS:122-124 onClose -> respawn)
	if (GMCScr.Kind != MC_SCR_CLOSED && MCScreen_BookEscape()) return; // the recipe book takes this Escape
	if (Connection && GMCScr.Kind != MC_SCR_CLOSED) { MCScreen_Close(true, Connection); return; }
	// Q384: the death screen swallows Escape (DeathScreen.java:68-70 shouldCloseOnEsc false — Screen.keyPressed
	// :136-138 skips onClose and the key is consumed), so nothing opens behind the death screen.
	if (GMCDeathOpen) return;
	// Q132: Escape with no screen open opens the pause menu — setPauseScreen only when screen == null (Gui.java:367-372).
	// Q431 #11: KeyboardHandler.java:560-562 runs pauseGame(debugModifierDown) on the Escape press; pauseGame
	// (Minecraft.java:1723-1728) computes canGameReallyBePaused = hasSingleplayerServer() && !isPublished() and
	// Gui.setPauseScreen (Gui.java:367-375) opens PauseScreen(!suppress) — the debug modifier held suppresses the
	// menu, so F3+Esc pauses silently (the own-world test is MCUpdatePause's, MCUnrealPlayerController.cpp:994).
	const bool bMcCanPause = GMCServerPacks.ServerKey == MCOwnWorldKey() && !GMCLanShare.bIsOpen;
	if (GMCBootState == EMCBootState::Playing)
	{
		GMCPauseSilent = bMcCanPause && McKeyDown(MCDModifierKey(), TEXT("f3"));
		if (!GMCPauseSilent) GMCGameScreens.Open(FMCGameScreens::EKind::Pause);
	}
	// KeyboardHandler.java:560-561: Escape with no screen -> minecraft.pauseGame(...), and pauseGame
	// (Minecraft.java:1726-1728) cancels the used item right after setPauseScreen (:1725).
	MCPauseCancelUsingItem(Connection);
}

// Q134: run the creative screen's queued slotClicked calls out as ServerboundSetCreativeModeSlot packets
// (CreativeInventoryListener.java:15-17 -> MultiPlayerGameMode.handleCreativeModeItemAdd :499-503 sends
// (slot, stack); handleCreativeModeItemDrop :505-515 sends (-1, stack) when !clicked.isEmpty() — the
// creative screen being open makes hasOtherInventoryOpen false at :506-507, and hasInfiniteMaterials is
// the bCreative gate itself).
// Q238: the drop lambda also increments LocalPlayer.dropSpamThrottler (MultiPlayerGameMode.java:513
// getDropSpamThrottler().increment(), TickThrottler.java:13-15 count += 20).
static void MCCreativeSendRuns(AMCUnrealPlayerController* Self, UMCConnection* Conn)
{
	MCCreative_Run(GMCScr.Creative,
		[Conn](int32 Slot, const FMCHudState::FSlot& St) { Conn->SendSetCreativeModeSlot((int16)Slot, St); },
		// Q238: the throw gate of CreativeModeInventoryScreen.slotClicked (:297 THROW -> player.canDropItems(),
		// :304 outside drop) — evaluated once per click there, but that code is not editable here, so it gates
		// the handleCreativeModeItemDrop send itself (MultiPlayerGameMode.java:505-515).
		[Self, Conn](const FMCHudState::FSlot& St) { if (St.ItemId >= 0 && St.Count > 0 && Self->MCCanDropItems()) { Conn->SendSetCreativeModeSlot(-1, St); Self->MCIncrementDropSpam(); } });
}

// P5INV: route a physical mouse click to MCScreen_Click. Hit-test uses the live gui cursor
// (GMCScr.CursorGuiX/Y, refreshed by the screen widget each paint from MouseWinX/Y).
// Any click not over a slot maps to slotIndex -999 -> doClick drops the carried stack
// (AbstractContainerScreen.java:433-435, AbstractContainerMenu.java:396-412).
void AMCUnrealPlayerController::MCInvRouteClick(int32 ButtonNum, int32 Input)
{
	MCContainerMouse();
	// P6M: menu / boot-state clicks route to the menu widget (window px -> gui px via the
	// widget's cached S/DPF; same mouse source as the P5INV screen poll, GameViewportClient.cpp:1096-1104).
	const bool bJoinScreen = GMCBootState == EMCBootState::Joining && (GMCMenuCodeOfConductOpen || (GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Connect)); // drawn by the menu widget too
	if (GMCBootState == EMCBootState::Menu || GMCBootState == EMCBootState::ServerStarting || bJoinScreen)
	{
		if (MenuWidget)
		{
			FVector2D MousePos;
			if (TestMouse.X >= 0) MenuWidget->HandleMenuClick((int32)TestMouse.X, (int32)TestMouse.Y, ButtonNum); // mc.test.click
			else if (MCGui_MousePx(MousePos))
			{
				int32 GuiX = 0, GuiY = 0;
				MenuWidget->WinToGui(MousePos.X, MousePos.Y, GuiX, GuiY);
				MenuWidget->HandleMenuClick(GuiX, GuiY, ButtonNum); // Q142: the raw button reaches the KeyBinds page binding (KeyBindsScreen.java:76-85)
			}
		}
		return;
	}
	if (MCChatTakesInput()) { if (ButtonNum == 0) GMCHud.Chat.Click(IsInputKeyDown(EKeys::LeftShift)); return; }
	// Q77: book / sign / advancements clicks in gui px (same math as MCHudWidget.cpp:67-69).
	if (GMCHud.bBookOpen)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH))
		{
			if (GMCHud.Book.bLectern && GMCHud.LecternContainerId >= 0 && Connection)
			{
				// Q135: LecternScreen widgets (LS:56-76): Done / Take Book and the page arrows are container button clicks.
				const bool bMayBuild = Connection->JoinGameGameType != 2 && Connection->JoinGameGameType != 3; // Player.mayBuild (Player.java:1589-1591) = !isBlockPlacingRestricted: not ADVENTURE/SPECTATOR (GameType.java:83-88 via MultiPlayerGameMode.java:100)
				if (GMCHud.Book.TextHit(GW, GH, MX, MY)) return; // BVS.mouseClicked: the clickable words come before the widgets (:220-231)
				const int32 Id = FMCLecternScreen::ButtonAt(GMCHud.Book, GW, GH, MX, MY, GMCHud.Book.Page, GMCHud.BookPages.Num(), bMayBuild);
				if (Id == -2) { MCSoundManager::PlayUi(); Connection->SendContainerClose(GMCHud.LecternContainerId); GMCHud.CloseBook(); GMCHud.LecternContainerId = -1; } // Done -> onClose -> closeContainer (LS:44-48, 60-62); plain Button (LS:61) -> AW:130 playDownSound ui.button.click before onClick (AW:181-183)
				else if (Id >= 1) { if (Id == 3) MCSoundManager::PlayUi(); Connection->SendContainerButtonClick(GMCHud.LecternContainerId, Id); } // 1 prev / 2 next / 3 take book (LM:12-14 -> clickMenuButton LM:40-73); arrows are PageButtons but LecternScreen ctor (LS:30-32, no super call) is the implicit no-arg BVS:64-66 -> playTurnSound=false -> PB:43-48 has no else -> mouse click is SILENT; Take Book is a plain Button (LS:62) -> ui.button.click (AW:130, 181-183)
			}
			else GMCHud.BookClick(GW, GH, MX, MY, GMCScr.bShift); // EditBookScreen.mouseClicked
		}
		return;
	}
	if (GMCHud.bSignOpen)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH))
			GMCHud.SignClick(GW, GH, MX, MY); // SignScreen.mouseClicked
		return;
	}
	if (GMCHud.bAdvOpen)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH))
		{
			const int32 Tab = GMCHud.AdvScreen.HitTab(GW, GH, (int32)MX, (int32)MY);
			if (Tab >= 0) GMCHud.SelectTab(Tab); // AdvancementsScreen.mouseClicked :112-127
		}
		return;
	}
	// Q132: the game screens (pause / stats / in-bed) and the DisconnectedScreen take gui-px clicks.
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		// Q142: the options screen's KeyBinds page binds any pressed mouse button (KeyBindsScreen.java:76-85);
		// the other screens stay left-button only.
		if (MCMcGuiMouse(MX, MY, GW, GH) && (GMCGameScreens.Kind == FMCGameScreens::EKind::Options || ButtonNum == 0))
			GMCGameScreens.Click(MX, MY, ButtonNum, GMCScr.bShift); // Q150: bShift = the mouse event modifiers (Screen.java:127-131) — CommandBlock/Dialog/WorldOptions pass it on
		return;
	}
	// TASK-COMBAT JOB 4: death-screen clicks route to the death widget (Respawn / Title Screen
	// buttons, DeathScreen.java:47-61 bounds). The death screen only exists in Playing, so it
	// never collides with the menu branch above.
	if (GMCDeathOpen)
	{
		if (DeathWidget)
		{
			double MX = 0, MY = 0; int32 GW = 0, GH = 0;
			if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH)) DeathWidget->HandleDeathClick(FMath::FloorToInt32(MX), FMath::FloorToInt32(MY)); // the same gui mouse as every other screen
		}
		return;
	}
	// Q134: creative inventory — clicks go to FMCCreativeScreen (CMIS.mouseClicked :573-580 ->
	// ACS.mouseClicked :338-371). Middle mouse is the keyPickItem cloning button (Options.java:671,
	// ACS:340 cloning = keyPickItem.matchesMouse && hasInfiniteMaterials), carried in Input == 2.
	// Double click: same raw button within 250 ms (MouseHandler.java:98-105).
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative && Connection)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (!MCMcGuiMouse(MX, MY, GW, GH)) return;
		const bool bMiddle = McInvPressedButton == 2;
		const int32 ClickBtn = bMiddle ? 0 : ButtonNum; // Click takes 0 left / 1 right; bCtrl carries the clone role (MCCreativeScreen.cpp:433)
		const double NowMs = FPlatformTime::Seconds() * 1000.0;
		const bool bDouble = McInvLastClickButton == McInvPressedButton && NowMs - McInvLastClickMs < 250.0; // MouseHandler.java:98-105 raw GLFW button
		McInvLastClickMs = NowMs; McInvLastClickButton = McInvPressedButton;
		// OP_BLOCKS needs permission level 2 + the operatorItemsTab option (CMIS.java:222-224); without it
		// vanilla's tab bar has no OP button at all (CreativeModeTabs.tabs() :1866-1868 filters by
		// shouldDisplay), so a click on its rect is absorbed — no SelectTab, no slot click. Rect: OP_BLOCKS
		// is row 1, column 5, aligned right -> Left+142, Top+132, 26x32 (MCCTabX/MCCTabY, MCCreativeScreen.cpp:57-58).
		if (!bMiddle && !(Connection->IsInstabuild() && Connection->IsGameMaster() && GMCOptions.Get(TEXT("operatorItemsTab")) > 0.5))
		{
			const int32 Left = (GW - 195) / 2, Top = (GH - 136) / 2; // MCPosOf, MCCreativeScreen.cpp:49-53
			const int32 OX = Left + 142, OY = Top + 132;
			if ((int32)MX >= OX && (int32)MX < OX + 26 && (int32)MY >= OY && (int32)MY < OY + 32) return;
		}
		GMCScr.Creative.Click((int32)MX, (int32)MY, ClickBtn, GMCScr.bShift, bMiddle, bDouble, GW, GH);
		MCCreativeSendRuns(this, Connection);
		return;
	}
	if (!Connection || GMCScr.Kind == MC_SCR_CLOSED) return;
	int32 BgX = 0, BgY = 0;
	int32 Slot = MCScreen_HitTestSlot(BgX, BgY);
	if (Slot <= -1100) { MCScreen_Click(Slot, McInvPressedButton == 2 ? 0 : ButtonNum, GMCScr.bShift ? 1 : 0, Connection); return; } // CONT3 menu buttons (old routing)
	// Q253: survival container mouseClicked (AbstractContainerScreen.java:338-371) + tryPickUpItem
	// (:373-387) + setupQuickCrafting (:389-400). getContainerClickButton(mouse) :325-331: left 0 /
	// right 1 / middle 2 = the raw McInvPressedButton held by the press entry points. The old Input
	// (shift ? 1 : 0 = PICKUP/QUICK_MOVE) is superseded by the container input computed below.
	(void)Input;
	const bool bOutside = (Slot == -1000);
	const int32 SlotId = bOutside ? -999 : Slot; // ACS:353-355 hasClickedOutside -> slotIndex -999
	const int32 ClickBtn = McInvPressedButton;
	const double NowMs = FPlatformTime::Seconds() * 1000.0;
	const bool bDouble = McInvLastClickButton == McInvPressedButton && NowMs - McInvLastClickMs < 250.0; // MouseHandler.java:98-105
	McInvLastClickMs = NowMs; McInvLastClickButton = McInvPressedButton;
	const int32 HoverWidget = (Slot >= 0) ? Slot : -1; // lastClickSlotWidget: null for bg/outside
	GMCScr.bDoubleClicked = GMCScr.LastClickSlot == HoverWidget && bDouble; // ACS:342 doubleclick = lastClickSlotWidget == slotWidget
	GMCScr.LastClickSlot = HoverWidget;
	GMCScr.bSkipNextRelease = false; // ACS:344
	const bool bPickBtn = MCBoundKey(TEXT("key.pickItem")) == (ClickBtn == 0 ? EKeys::LeftMouseButton : ClickBtn == 1 ? EKeys::RightMouseButton : EKeys::MiddleMouseButton); // keyPickItem.matchesMouse, also when rebound
	if (ClickBtn == 2 && !(bPickBtn && Connection->IsInstabuild())) return; // survival middle click = no-op (ACS:345-346: checkHotbarSwap matches no key)
	if (!bOutside && Slot < 0) return;           // slotWidget == null (:357-359) — in the bg, no slot: consumed
	const bool bCloning = bPickBtn && Connection->IsInstabuild(); // ACS:340 keyPickItem.matchesMouse && hasInfiniteMaterials
	if (GMCScr.bQuickCrafting) return; // ACS:349-351: a spread drag is in progress, the press is ignored
	if (GMCScr.Carried.Count <= 0)
	{
		// tryPickUpItem (:373-387): CLONE (middle) / THROW (-999) / QUICK_MOVE (shift) / PICKUP.
		const int32 In = bCloning ? 3 : (bOutside ? 4 : (GMCScr.bShift ? 1 : 0));
		MCScreen_Click(SlotId, ClickBtn, In, Connection);
		GMCScr.bSkipNextRelease = true; // ACS:386: the release must not act on the picked-up stack
	}
	else
		MCScreen_QuickCraftSetup(ClickBtn == 0, ClickBtn == 1, bCloning, ClickBtn); // ACS:367,:389-400: drag spread, no packet
}

// The left button went down: where, for the drags and scroll bars that follow by themselves, and the container screens see the mouse where it is now, not where the last frame drew it.
void AMCUnrealPlayerController::MCPressed()
{
	double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (MCMcGuiMouse(MX, MY, GW, GH)) FMCBoxInput::Pressed(MX, MY);
}

static uint32 GMCClicksSeen = 0; // left presses that came through the engine
void AMCUnrealPlayerController::MCInvClickPrimary()
{
	++GMCClicksSeen;
	McInvPressedButton = 0; // Q134: raw button for the creative mouseReleased (ACS:450-487)
	MCPressed();
	MCInvRouteClick(0, GMCScr.bShift ? 1 : 0);
}

// The mouse over an open screen after the window was away: reported by the user on 2026-12-26, no button of the pause menu took a click any more. When the window comes back the viewport is put into the state it has after
// opening a screen. And a press that Windows saw inside the window but that never got here is carried out all the same, with a line in the log that says what the engine thought.
void AMCUnrealPlayerController::MCMouseWatch(bool bFree)
{
#if PLATFORM_WINDOWS
	static const bool bReal = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")); static bool bWasActive = true;
	UGameViewportClient* const G = GEngine ? GEngine->GameViewport : nullptr; if (!G || !FSlateApplication::IsInitialized()) return; const bool bActive = FSlateApplication::Get().IsActive() && MCWindowFocused();
	const auto Repair = [this, G]
	{
		G->SetIgnoreInput(false); G->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown); if (PlayerInput) PlayerInput->FlushPressedKeys();
		if (ULocalPlayer* const LP = Cast<ULocalPlayer>(Player)) LP->GetSlateOperations().ReleaseMouseCapture().ReleaseMouseLock(); FSlateApplication::Get().SetAllUserFocusToGameViewport();
	};
	if (bActive && !bWasActive && bFree) Repair(); bWasActive = bActive; if (!bReal) return;
	// MouseHandler.grabMouse: as long as no screen is open the mouse belongs to the game. The engine takes it only once, when the last screen closes; after another window had it, or a repair above, it could wander off to the
	// taskbar and the other monitor (reported by the user on 2026-12-26). So this is looked at in every frame, and Windows itself keeps the pointer inside the window, a little away from the edges, where a hidden taskbar waits.
	static bool bClipped = false; const TSharedPtr<SViewport> Own = G->GetGameViewportWidget(); const HWND W0 = G->GetWindow() && G->GetWindow()->GetNativeWindow() ? (HWND)G->GetWindow()->GetNativeWindow()->GetOSWindowHandle() : nullptr;
	if (bFree) GMCMouseAway = false;
	else if (!bActive && !GMCMouseAway) { GMCMouseAway = true; G->SetMouseCaptureMode(EMouseCaptureMode::NoCapture); G->SetMouseLockMode(EMouseLockMode::DoNotLock); if (ULocalPlayer* const LP = Cast<ULocalPlayer>(Player)) LP->GetSlateOperations().ReleaseMouseCapture().ReleaseMouseLock(); if (PlayerInput) PlayerInput->FlushPressedKeys(); }
	else if (bActive && GMCMouseAway)
	{
		POINT At; const bool bPress = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0; RECT Rc;
		if (bPress && GetCursorPos(&At) && W0 && WindowFromPoint(At) == W0 && GetClientRect(W0, &Rc) && ScreenToClient(W0, &At) && PtInRect(&Rc, At)) { GMCMouseAway = false; UE_LOG(LogMCUnreal, Log, TEXT("MOUSE: a click into the game, taken again")); }
	}
	if (bActive && !bFree && !GMCMouseAway && Own)
	{
		static double Next = 0.0; if (const double T = FPlatformTime::Seconds(); !Own->HasMouseCapture() && T >= Next && FSlateApplication::Get().GetPressedMouseButtons().Num() == 0)
		{
			Next = T + 0.25; static int32 Lines = 0; if (Lines++ < 50) UE_LOG(LogMCUnreal, Log, TEXT("MOUSE: not held while playing, taken back"));
			G->SetIgnoreInput(false); G->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown); G->SetMouseLockMode(EMouseLockMode::LockOnCapture); SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false)); FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
		const FSlateRect In = Own->GetTickSpaceGeometry().GetLayoutBoundingRect(); const RECT Want = { (LONG)In.Left + 8, (LONG)In.Top + 8, (LONG)In.Right - 8, (LONG)In.Bottom - 8 }; RECT Is;
		if (Want.right > Want.left && Want.bottom > Want.top && (!GetClipCursor(&Is) || Is.left < Want.left || Is.top < Want.top || Is.right > Want.right || Is.bottom > Want.bottom)) { ClipCursor(&Want); bClipped = true; }
	}
	else if (bActive && MCChatTakesInput() && Own && W0)
	{
		// The chat line lies at the very bottom, where a hidden taskbar comes up as soon as the pointer touches the last row: a click there goes to the taskbar and takes the keyboard along.
		// While the chat is open the pointer stays a little above that row. To the sides and upwards it is free.
		const FSlateRect In = Own->GetTickSpaceGeometry().GetLayoutBoundingRect(); const HMONITOR Mon = MonitorFromWindow(W0, MONITOR_DEFAULTTONEAREST); MONITORINFO Mi = { sizeof(Mi) };
		if (GetMonitorInfoW(Mon, &Mi) && (LONG)In.Bottom >= Mi.rcMonitor.bottom - 2)
		{
			const RECT Want = { GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN), Mi.rcMonitor.bottom - 4 }; RECT Is;
			if (!GetClipCursor(&Is) || Is.bottom != Want.bottom || Is.left != Want.left || Is.right != Want.right) { ClipCursor(&Want); bClipped = true; }
		}
	}
	else if (bClipped) { bClipped = false; ClipCursor(nullptr); }
	// A button whose release never arrived counts as held for Slate: the chat then gets no keyboard focus and the mouse is not taken back. Windows knows better, so the release is made up for.
	{
		const bool bSwap = GetSystemMetrics(SM_SWAPBUTTON) != 0; static int32 Up[5] = {}; const TPair<FKey, int32> All[5] = { { EKeys::LeftMouseButton, bSwap ? VK_RBUTTON : VK_LBUTTON }, { EKeys::RightMouseButton, bSwap ? VK_LBUTTON : VK_RBUTTON }, { EKeys::MiddleMouseButton, VK_MBUTTON }, { EKeys::ThumbMouseButton, VK_XBUTTON1 }, { EKeys::ThumbMouseButton2, VK_XBUTTON2 } };
		for (int32 i = 0; i < 5; ++i)
		{
			if (!FSlateApplication::Get().GetPressedMouseButtons().Contains(All[i].Key) || (GetAsyncKeyState(All[i].Value) & 0x8000)) { Up[i] = 0; continue; } if (++Up[i] < 10) continue; Up[i] = 0;
			UE_LOG(LogMCUnreal, Warning, TEXT("MOUSE: the release of %s never arrived, made up for"), *All[i].Key.ToString()); const FVector2D At = FSlateApplication::Get().GetCursorPos();
			FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0, 0, At, At, FSlateApplication::Get().GetPressedMouseButtons(), All[i].Key, 0.0f, FModifierKeysState()));
		}
	}
	static bool bDown = false; static int32 Wait = -1; static uint32 Seen = 0, SeenBefore = 0; static FVector2D Px;
	const TSharedPtr<SWindow> W = G->GetWindow(); const TSharedPtr<SViewport> V = G->GetGameViewportWidget(); const bool bNow = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
	if (bNow && !bDown && bFree && bActive && W && V)
	{
		POINT At; if (GetCursorPos(&At) && W0 && GetAncestor(WindowFromPoint(At), GA_ROOT) == W0) { /* a click on the taskbar or another window that lies over ours is not ours */ const FGeometry& Geo = V->GetTickSpaceGeometry(); const FVector2D In = Geo.AbsoluteToLocal(FVector2D(At.x, At.y)), Size = Geo.GetLocalSize(); FVector2D Win; G->GetViewportSize(Win); if (In.X >= 0 && In.Y >= 0 && In.X < Size.X && In.Y < Size.Y && Size.X > 0) { Wait = 4; Seen = SeenBefore; Px = In * (Win / Size); } }
	}
	bDown = bNow; SeenBefore = GMCClicksSeen;
	if (Wait > 0 && --Wait == 0)
	{
		Wait = -1; if (GMCClicksSeen != Seen || !bFree) return;
		UE_LOG(LogMCUnreal, Warning, TEXT("MOUSE: a click at %.0f,%.0f did not arrive: capture %d mode %d ignore %d attached %d held %d focus %s"), Px.X, Px.Y, V->HasMouseCapture() ? 1 : 0, (int32)G->GetMouseCaptureMode(), G->IgnoreInput() ? 1 : 0, FSlateApplication::Get().IsMouseAttached() ? 1 : 0, FSlateApplication::Get().GetPressedMouseButtons().Num(), FSlateApplication::Get().GetKeyboardFocusedWidget() ? *FSlateApplication::Get().GetKeyboardFocusedWidget()->GetTypeAsString() : TEXT("none"));
		Repair(); extern FVector2D GMCTestMousePx; const TGuardValue<FVector2D> There(GMCTestMousePx, Px); MCInvClickPrimary(); --GMCClicksSeen; MCInvMouseReleased();
	}
#endif
}

void AMCUnrealPlayerController::MCInvClickSecondary()
{
	McInvPressedButton = 1; // Q134: raw button for the creative mouseReleased (ACS:450-487)
	MCInvRouteClick(1, GMCScr.bShift ? 1 : 0);
}

void AMCUnrealPlayerController::MCInvClickSwap()
{
	McInvPressedButton = 2; // Q134: raw button for the creative mouseReleased (ACS:450-487)
	// Q142: middle click on an open options screen binds mouse button 2 (KeyBindsScreen.java:76-85);
	// the container gate below would swallow it (no container open in game / menu).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options || GMCMenuOptionsOpen) { MCInvRouteClick(2, 0); return; }
	if (!Connection) return;
	// Q365d: the spectator hotbar action moved to MCSpectatorHotbarKey (key.spectatorHotbar binding,
	// Minecraft.java:2101-2105) and the no-screen pick to MCPickItemKey (key.pickItem, :2097-2099);
	// both default to this same middle mouse button (Options.java:671, :699) on their own bindings.
	if (GMCScr.Kind == MC_SCR_CLOSED) return; // gui == null branch handled by the two key bindings
	// SWAP (ContainerInput 2): source = inventory.getItem(buttonNum) = hotbar slot 36+buttonNum
	// (AbstractContainerMenu.doClick :471-508). buttonNum = selected hotbar slot; mc.hud.slot
	// override wins when set (same source the HUD hotbar highlight uses).
	const int32 SlotOverride = CVarHudSlot.GetValueOnGameThread();
	const int32 ButtonNum = SlotOverride >= 0 ? SlotOverride : GMCHudState.SelectedSlot;
	MCInvRouteClick(ButtonNum, 2);
}

// Q365d: key.pickItem (Options.java:671, default middle mouse) — the gui == null branch
// (Minecraft.java:2097-2099) calls pickBlockOrEntity (:2541-2554); the container and options-screen
// middle-click branches stay on the real button in MCInvClickSwap.
void AMCUnrealPlayerController::MCPickItemKey()
{
	if (!Connection) return; // old MCInvClickSwap gate (:1745); MCPickBlockOrEntity checks IsInPlay itself (MCActions.cpp:608)
	if (GMCChatOpen || McScreenAny()) return; // the old no-screen pick gates (:1746-1750); Q431 #9: no spectator gate — Minecraft.java:2097-2099 pickBlockOrEntity runs for spectators too (the spectator hotbar is the separate key.spectatorHotbar binding, :2101-2105)
	if (GMCScr.Kind != MC_SCR_CLOSED) return; // gui == null only (Minecraft.java:2097-2099)
	if (GMCHand.bUsing) return; // Q431 #10: Minecraft.java:2086-2087 — while using an item the keyPickItem clicks are consumed and thrown away
	MCPickBlockOrEntity(this); // Player/MCActions.cpp:605 — pickBlockOrEntity (Minecraft.java:2541-2554)
}

// Q365d: key.spectatorHotbar (Options.java:699, default middle mouse) — Minecraft.java:2101-2105:
// consumeClick while the player is a spectator, then the spectator gui hotbar action.
void AMCUnrealPlayerController::MCSpectatorHotbarKey()
{
	if (!Connection || !Connection->IsInPlay()) return; // old MCInvClickSwap spectator branch gate (:1744)
	if (!GMCPlayer.bSpectator || GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || McScreenAny()) return;
	MCSpectatorGui_Action(*Connection); // Gui/MCSpectatorGui.cpp:395 — onHotbarActionKeyPressed (Minecraft.java:2103)
}

void AMCUnrealPlayerController::MCInvShiftPressed() { GMCScr.bShift = true; }
void AMCUnrealPlayerController::MCInvShiftReleased() { GMCScr.bShift = false; }

// --- Q77: advancements / book / sign input ---
bool AMCUnrealPlayerController::McScreenAny() const
{
	return GMCHud.bBookOpen || GMCHud.bSignOpen || GMCHud.bAdvOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected || GMCPauseSilent; // Q132: the game screens own the keyboard like the HUD screens; Q431 #11: the silent pause is a screen (gui.screen() != null, Minecraft.java:1927)
}

// L key: toggle the advancements screen (vanilla Options.keyAdvancements, Options.java:681 default
// GLFW_KEY_L; AdvancementsScreen.keyPressed :129-142 closes on it, removed() :93-100 sends closedScreen).
void AMCUnrealPlayerController::MCAdvToggleKey()
{
	if (GMCBootState != EMCBootState::Playing || GMCScr.Kind != MC_SCR_CLOSED) return;
	if (GMCHud.bAdvOpen)
	{
		GMCHud.bAdvOpen = false;
		if (GMCHud.SendSeen) GMCHud.SendSeen(FString(), true); // removed(): Action.CLOSED_SCREEN (AS:93-100)
		if (GMCGameScreens.bAdvFromPause) { GMCGameScreens.bAdvFromPause = false; GMCGameScreens.Open(FMCGameScreens::EKind::Pause); } // the key does the same as Escape (:129-142)
		return;
	}
	if (GMCHud.bBookOpen || GMCHud.bSignOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCPauseSilent) return; // setScreen is exclusive: the open screen consumes L (BES.keyPressed :194-206); Q431 #11: the silent pause is the open screen, L does nothing over it (Minecraft.java:1927 screen != null)
	GMCHud.OpenAdvancements(); // vanilla opens the screen regardless of tab count (Gui.java:384-386 setScreen)
	GMCHud.bAdvOpen = true;
}

// mouseReleased (AdvancementsScreen.java:181-184): drag end + isScrolling = false.
void AMCUnrealPlayerController::MCContainerMouse()
{
	double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (TestMouse.X >= 0 || !MCMcGuiMouse(MX, MY, GW, GH)) return;
	GMCHud.MouseX = MX; GMCHud.MouseY = MY; if (GMCScr.Kind == MC_SCR_CLOSED || GMCScr.bCursorGuiOverride) return; // the chat asks the HUD's mouse
	GMCScr.CursorGuiX = (float)MX; GMCScr.CursorGuiY = (float)MY; // MouseHandler.getScaledXPos at the event
}
void AMCUnrealPlayerController::MCInvMouseReleased()
{
	MCContainerMouse();
	// Q239: GameModeSwitcherScreen.mouseReleased :149-157 — a release while the debug modifier is
	// down switches to the hovered mode and closes the screen (setScreen(null) :152).
	if (GMCGameModeSwitcher.bOpen && Connection && McKeyDown(MCDModifierKey(), TEXT("f3")))
	{
		GMCGameModeSwitcher.CloseAndSwitch(Connection, Connection->JoinGameGameType);
		return;
	}
	// Q134: creative inventory mouseReleased (CMIS.java:583-592 + ACS:450-487): the released button ends
	// the quick-craft drag or drops the carried stack; a middle release keeps the cloning role (ACS:516
	// cloning = keyPickItem, Options.java:671). McInvPressedButton holds the raw button (0/1/2).
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative && Connection)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (MCMcGuiMouse(MX, MY, GW, GH))
		{
			GMCScr.Creative.Release((int32)MX, (int32)MY, McInvPressedButton, GMCScr.bShift, McInvPressedButton == 2, GW, GH);
			MCCreativeSendRuns(this, Connection);
		}
		return;
	}
	// Q253: survival container mouseReleased (AbstractContainerScreen.java:450-487): double press,
	// button-change cancel, skipNextRelease consume, quick-craft spread flush, releaseCarriedItem.
	if (GMCScr.Kind != MC_SCR_CLOSED && !(GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) && Connection)
	{
		int32 BgX = 0, BgY = 0;
		const int32 Hit = MCScreen_HitTestSlot(BgX, BgY);
		const bool bOutside = (Hit == -1000);
		const int32 SlotId = bOutside ? -999 : (Hit >= 0 ? Hit : -1); // ACS:452-459: -999 outside / slot index / -1 no slot
		const int32 ClickBtn = McInvPressedButton; // getContainerClickButton (ACS:325-331)
		if (MCScreen_HandleDoublePress(Hit >= 0 ? Hit : -1, GMCScr.bDoubleClicked, GMCScr.bShift, ClickBtn, Connection))
		{
			GMCScr.bDoubleClicked = false; // ACS:462 doubleclick = false
			GMCScr.bQuickCrafting = false; // ACS:463 setQuickCrafting(false)
			return;
		}
		if (GMCScr.bQuickCrafting && GMCScr.QuickCraftingButton != ClickBtn)
		{
			// ACS:467-471: released a different button mid-drag -> cancel the spread, consume the release.
			GMCScr.bQuickCrafting = false;
			GMCScr.QuickCraftSlots.Reset();
			GMCScr.bSkipNextRelease = true;
			return;
		}
		if (GMCScr.bSkipNextRelease) { GMCScr.bSkipNextRelease = false; return; } // ACS:474-477: consumed
		if (GMCScr.bQuickCrafting && GMCScr.QuickCraftSlots.Num() > 0)
			MCScreen_QuickCraftToSlots(Connection); // ACS:479-480: QUICK_CRAFT header/add/end packets
		else if (GMCScr.Carried.Count > 0)
		{
			// releaseCarriedItem (ACS:481-483,:514-525): cloning = keyPickItem on release with NO
			// instabuild gate here (:482 — doClick :510 applies hasInfiniteMaterials); slot + shift ->
			// QUICK_MOVE; else PICKUP.
			const bool bCloning = MCBoundKey(TEXT("key.pickItem")) == (ClickBtn == 0 ? EKeys::LeftMouseButton : ClickBtn == 1 ? EKeys::RightMouseButton : EKeys::MiddleMouseButton);
			const int32 In = bCloning ? 3 : ((!bOutside && GMCScr.bShift) ? 1 : 0);
			MCScreen_Click(SlotId, ClickBtn, In, Connection);
		}
		GMCScr.bQuickCrafting = false; // ACS:485 setQuickCrafting(false)
		return;
	}
	if (McInvPressedButton != 0) return; // the widgets know only the left button (ContainerEventHandler.mouseReleased :58-67)
	if (GMCHud.bAdvOpen) GMCHud.AdvScreen.bScrolling = false; // AS:182-183
	GMCGameScreens.Release(); // Q132: stats scrollbar release (AbstractScrollArea.onRelease :57-60)
}

// Q253: per-frame survival container quick-craft drag (AbstractContainerScreen.mouseDragged
// :438-447). Vanilla fires per mouse move; per-frame polling is equivalent because quickCraftSlots
// is a Set (:441) and shouldAddSlotToQuickCraft gates the add (:691-698, in MCScreen.cpp).
void AMCUnrealPlayerController::TickMcScrQuickCraftDrag()
{
	if (GMCScr.Kind == MC_SCR_CLOSED || !Connection) return;
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) return; // creative screen has its own drag
	if (!GMCScr.bQuickCrafting) return;
	if (!IsInputKeyDown(EKeys::LeftMouseButton) && !IsInputKeyDown(EKeys::RightMouseButton) && !IsInputKeyDown(EKeys::MiddleMouseButton)) return;
	int32 BgX = 0, BgY = 0;
	const int32 Hit = MCScreen_HitTestSlot(BgX, BgY); // hovered slot widget (:439-440)
	if (Hit >= 0) MCScreen_QuickCraftDragAdd(Hit);
}

// Window px -> gui px, same math as the HUD paint (MCHudWidget.cpp:67-69).
bool AMCUnrealPlayerController::MCMcGuiMouse(double& X, double& Y, int32& GuiW, int32& GuiH) const
{
	FVector2D MousePos(0, 0); const bool bCVar = TestMouse.X < 0 && CVarInvCursorX.GetValueOnGameThread() >= 0.f && CVarInvCursorY.GetValueOnGameThread() >= 0.f, bTest = bCVar || TestMouse.X >= 0;
	if (!GEngine || !GEngine->GameViewport || (!bTest && !MCGui_MousePx(MousePos))) return false;
	FVector2D WinSize; GEngine->GameViewport->GetViewportSize(WinSize);
	const FMCGuiScale S = MCGui_Scale(WinSize, WinSize);
	X = MousePos.X / S.PerPx; Y = MousePos.Y / S.PerPx;
	if (bTest) { X = bCVar ? CVarInvCursorX.GetValueOnGameThread() : TestMouse.X; Y = bCVar ? CVarInvCursorY.GetValueOnGameThread() : TestMouse.Y; }
	GuiW = S.GuiW; GuiH = S.GuiH;
	return true;
}

// Q77: mirror of MCMainMenu.cpp:168-188 GKeyTable (static there, in an anon namespace — not reusable).
namespace
{
	struct FMCScrKeyEntry { FKey Key; TCHAR Base; TCHAR Shifted; };
	const FMCScrKeyEntry GMCScrKeyTable[] = {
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
	};
}

// The FMCEditBox key code of an editing key, -1 for any other key.
static int32 MCBoxVk(const FKey& Key, bool bCtrl)
{
	int32 Vk = -1;
	if (Key == EKeys::BackSpace) Vk = 8;
	else if (Key == EKeys::Delete) Vk = 127;
	else if (Key == EKeys::Home) Vk = 1073741898;
	else if (Key == EKeys::End) Vk = 1073741901;
	else if (Key == EKeys::Right) Vk = 1073741903;
	else if (Key == EKeys::Left) Vk = 1073741904;
	else if (Key == EKeys::Down) Vk = 1073741905;
	else if (Key == EKeys::Up) Vk = 1073741906;
	else if (Key == EKeys::PageUp) Vk = 1073741899;
	else if (Key == EKeys::PageDown) Vk = 1073741902;
	else if (Key == EKeys::Enter) Vk = 13;
	else if (bCtrl && (Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X))
		Vk = Key == EKeys::A ? 97 : Key == EKeys::C ? 99 : Key == EKeys::V ? 118 : 120; // IWM:66-79 shortcutKeys 'a','c','v','x'
	return Vk;
}

bool MCMCKeyMatchesOption(const FKey& Key, const TCHAR* OptionName); // Q239 forward decl — defined below (MCScreenKey P gate, MCChatToggleKey, MCWorldActivatorKey, MCDebugComboKey); Q362: non-static, MCMainMenu.cpp externs it

// Key routing to the open book / sign. Book takes GLFW Vk codes (the FMCChat::Key mapping,
// MCHudChat.cpp:212-215, which FMCEditBox/BookKey speak); sign takes Windows VKs (FMCSignScreen::Key,
// MCSignScreen.cpp:236-264). Characters follow the chat leaf gate (MCMainMenu.cpp:256-260):
// Ctrl+key is a shortcut (handled above), Ctrl alone suppresses charTyped.
void AMCUnrealPlayerController::MCBindAnyKey(FKey Key) // the Key Binds page waits for a key: KeyBindsScreen.keyPressed / mouseClicked take every one
{
	if (GMCMenuOptionsOpen) { if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(Key); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options && GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds && GMCGameScreens.KeyBinds.SelectedKey >= 0) GMCGameScreens.KeyBinds.KeyPressed(Key);
}

void AMCUnrealPlayerController::MCScreenKey(FKey Key)
{
	// A key that just did a debug action (F3+5 opens a screen with a search box) neither presses nor types anything in the
	// screen it opened: the screen was asked before the debug keys (KeyboardHandler.java:524-534), and text input only starts with the box.
	if (McDebugKeyFrame == GFrameCounter) return;
	// Q142: key rebinding on the title options screen (KeyBindsScreen.java:88-108 keyPressed).
	if (GMCMenuOptionsOpen)
	{
		if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(Key);
		return;
	}
	if (GMCBootState != EMCBootState::Playing && !(GMCBootState == EMCBootState::Joining && GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Connect && !MCMenu_WantsKeys())) return; // the configuration phase has dialogs and the resource pack question
	const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl)) && !(IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt)); // AltGr is Ctrl+Alt and types a character: no shortcut has Alt (InputWithModifiers.java:66-79)
	// Q142: key rebinding on the in-game options screen (KeyBindsScreen.java:88-108 keyPressed).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options && GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds
		&& GMCGameScreens.KeyBinds.SelectedKey >= 0) { GMCGameScreens.KeyBinds.KeyPressed(Key); return; }
	// Q384: the death screen's keyboard nav (DeathScreen.java; Screen.keyPressed :135-165): Tab/Shift+Tab move the
	// focus between Respawn and Title Screen, the arrows likewise, Enter/Space/keypad Enter press the focused one.
	// shouldCloseOnEsc false (:68-70): escape does nothing; the screen swallows every key it sees.
	if (GMCDeathOpen)
	{
		if (DeathWidget) DeathWidget->HandleDeathKey(Key, bShift);
		return;
	}
	// Q384: the pause menu's keyboard nav (Screen.java:144-165 keyPressed). Escape stays with MCInvCloseKey
	// (:1564, Screen.keyPressed :136-138 -> onClose); every other key is consumed here.
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Pause)
	{
		FMCPauseScreen& PauseScr = GMCGameScreens.Pause;
		PauseScr.bKeyboardNav = true; // the last input type becomes keyboard (AW:223-230 isHighlighted)
		if (Key == EKeys::Tab) PauseScr.Nav.Tab(!bShift);                       // shortcutKey 9 = key.keyboard.tab, forward = !shift (Screen.java:144-145)
		else if (Key == EKeys::Right) PauseScr.Nav.Arrow(3);                    // the arrows (Screen.java:146-149); 0 UP 1 DOWN 2 LEFT 3 RIGHT
		else if (Key == EKeys::Left) PauseScr.Nav.Arrow(2);
		else if (Key == EKeys::Down) PauseScr.Nav.Arrow(1);
		else if (Key == EKeys::Up) PauseScr.Nav.Arrow(0);
		else if (Key == EKeys::Enter || Key == EKeys::SpaceBar) // isSelection (InputWithModifiers.java:18-20; AbstractButton.java:61-71; X->88 kp enter, MCMainMenu.cpp:499)
		{
			const int32 PIdx = PauseScr.Nav.PressSelection();
			if (PIdx >= 0)
			{
				MCSoundManager::PlayUi(); // playDownSound(UI_BUTTON_CLICK) + onPress (AB:64-67)
				const FMCFocusItem PItem = PauseScr.Nav.Items[PIdx];
				// Routed through the very click dispatch the mouse uses (FMCGameScreens::Click, MCGameScreens.cpp:496-514):
				// the focused button's centre lies inside its own rectangle and outside every other (the grid columns do not
				// overlap), so the same onPress runs — including the custom-options button's showDialog (PS:197).
				GMCGameScreens.Click((double)PItem.X + PItem.W / 2.0, (double)PItem.Y + PItem.H / 2.0, 0);
				PauseScr.bKeyboardNav = true; // the input was the keyboard, not a mouse click (AW:223-230); Click cleared it
			}
		}
		return; // the pause screen consumed the key (Screen.keyPressed)
	}
	// Q406: WorldOptions screen keys (Screen.keyPressed :144-145): Tab/Shift+Tab move the focus through the widgets in visitWidgets order
	// (WOS:172) and Container.setFocused scrolls the focused widget into view (ScrollableLayout.java:241-255). Escape stays with MCInvCloseKey
	// (:1573); the portEdit typing is edge-polled in Draw (MCWorldOptionsScreen.cpp:116-118).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::WorldOptions)
	{
		if (Key == EKeys::Tab) GMCGameScreens.WorldOptions.Tab(!bShift); // forward = !shift (Screen.java:144-145)
		return; // the screen consumed the key
	}
	// Q132: the in-bed chat screen takes typing (InBedChatScreen is a ChatScreen, IB:9-13): characters go to the
	// shared chat box (GMCHud.Chat), Enter sends without closing the screen (GMCGameScreens::Key -> InBed.KeyEnter).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::InBed)
	{
		if (Key == EKeys::Enter) { GMCGameScreens.Key(Key, bShift, bCtrl); return; } // CS.keyPressed :139-153, closeOnSubmit = false (IB:13)
		if (Key == EKeys::BackSpace || Key == EKeys::Delete || Key == EKeys::Home || Key == EKeys::End
			|| Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Up || Key == EKeys::Down
			|| Key == EKeys::PageUp || Key == EKeys::PageDown)
		{ FString Out; GMCHud.Chat.Key(Key, bShift, bCtrl, Out); return; } // EditBox keys via FMCChat::Key (MCHudChat.cpp)
		if (bCtrl) return; // Ctrl+char is a shortcut, not text (IWM:66-79)
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCHud.Chat.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
		return;
	}
	// Q150: the P keybind (Gui.java:388-398 keyOtherPlayers, handleKeybinds while no screen is open):
	// without a server the chat says multiplayer.other_players.not_available (Gui.java:70
	// OTHER_PLAYERS_NOT_AVAILABLE), otherwise the social interactions screen opens with backgroundScreen = null.
	if (Key == EKeys::P && GMCGameScreens.Kind == FMCGameScreens::EKind::None && !GMCChatOpen && GMCScr.Kind == MC_SCR_CLOSED
		&& !GMCHud.bBookOpen && !GMCHud.bSignOpen && !GMCHud.bAdvOpen && !GMCPauseSilent) // Q431 #11: the silent pause is the open screen, keyOtherPlayers does not run over it (Minecraft.java:1927)
	{
		// Q239: F3+P is the pause-on-lost-focus combo (KeyboardHandler.java:283-288) — the debug press
		// consumes the KeyMapping click (:583-589 didDebugAction), so the social screen does not open
		// while F3 is held and P is bound to the combo.
		if (McKeyDown(MCDModifierKey(), TEXT("f3")) && MCMCKeyMatchesOption(EKeys::P, TEXT("key.debug.focusPause"))) return;
		if (!Connection) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("multiplayer.other_players.not_available"))), FMCChat::System);
		else GMCGameScreens.OpenSocial();
		return;
	}
	// Q150: SocialInteractionsScreen keys (SIS.keyPressed :230-237 + the search box EditBox.java:285-357):
	// P closes when the search box has no focus, Tab cycles the tabs, Ctrl+digits jump to a tab
	// (TabNavigationBar.java:228-251); the focused search box takes the edit keys, typing goes to charTyped.
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Social)
	{
		int32 Svk = -1;
		if (Key == EKeys::Tab) Svk = 9;                                           // tab navigation (Screen.java:144-145)
		else if (Key == EKeys::P) Svk = 80;                                       // GLFW KEY_P = 80 (InputConstants)
		else if (bCtrl)
		{
			static const FKey MCMCSocialDigits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
			for (int32 d = 0; d < 10; ++d) if (Key == MCMCSocialDigits[d]) { Svk = 48 + d; break; } // Ctrl+0..9 (GLFW '0'..'9' = 48..57)
		}
		else Svk = MCBoxVk(Key, bCtrl);                                           // the search box edit keys
		if (Svk >= 0 && GMCGameScreens.Social.Key(Svk, bShift, bCtrl)) return;    // keyPressed true -> no charTyped (Minecraft.java:2044-2050)
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.Social.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	// Q362b: DebugOptionsScreen keys (Screen.keyPressed :134-165 + EditBox.java:285-357): Escape closes (DOSC has no
	// onClose override -> Screen.onClose -> setScreen(null), Screen.java:214-216), the initially focused search box
	// (DOSC:87-89 setInitialFocus) takes the edit keys, typing goes to charTyped. FMCGameScreens::Key/Char route it.
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::DebugOptions || GMCGameScreens.Kind == FMCGameScreens::EKind::EnvAttributes || GMCGameScreens.Kind == FMCGameScreens::EKind::Friends
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::Restrictions || GMCGameScreens.Kind == FMCGameScreens::EKind::ConfirmLink || GMCGameScreens.Kind == FMCGameScreens::EKind::ConfirmCommand
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::GameRules || GMCGameScreens.Kind == FMCGameScreens::EKind::GameRulesDiscard)
	{
		const FMCGameScreens::EKind Was = GMCGameScreens.Kind;
		if (GMCGameScreens.Key(Key, bShift, bCtrl) && (Key != EKeys::SpaceBar || GMCGameScreens.Kind != Was)) return; // keyPressed true -> no charTyped (Minecraft.java:2044-2050); the space bar presses a button or is typed into the box, whichever has the focus
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	// The options pages (focus with Tab and the arrows, the search boxes of the language and pack pages) and the test block screens.
	if ((GMCGameScreens.Kind == FMCGameScreens::EKind::Options && GMCGameScreens.Options.Page != FMCOptionsScreens::EPage::KeyBinds) || GMCGameScreens.Kind == FMCGameScreens::EKind::TestBlock || GMCGameScreens.Kind == FMCGameScreens::EKind::TestInstance)
	{
		if (Key == EKeys::Escape && GMCGameScreens.Kind != FMCGameScreens::EKind::Options) return; // the Escape action closes it; closed here, that action opened the pause menu as well
		const FMCGameScreens::EKind Was = GMCGameScreens.Kind; const bool bUsed = GMCGameScreens.Key(Key, bShift, bCtrl); if ((bUsed && Key != EKeys::SpaceBar) || bCtrl || GMCGameScreens.Kind != Was) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable) if (Key == E.Key) { GMCGameScreens.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; } // only a focused box takes it
		return;
	}
	// Q150: the command block screen (ACE.keyPressed :129-140): the edit keys go to the focused edit box,
	// Enter runs Done (the SB_SET_COMMAND_BLOCK/MINECART packet comes back in OutBody), typing goes to charTyped.
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::CommandBlock)
	{
		const int32 CBoxVk = MCBoxVk(Key, bCtrl);
		FString Clip = GMCGameScreens.CmdClipboard;
		if (CBoxVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);        // EditBox.java:334-339 isPaste reads the system clipboard
		if (GMCGameScreens.CommandBlock.Key(Key, bShift, bCtrl, Clip, GMCGameScreens.CmdOutBody)) GMCGameScreens.CmdClipboard = Clip;
		if (CBoxVk == 99) FPlatformApplicationMisc::ClipboardCopy(*Clip);         // EditBox.java:331-333 isCopy writes the selection
		if (GMCGameScreens.CmdOutBody.Num() && Connection) Connection->SendPlayPacket(GMCGameScreens.CommandBlock.bMinecart ? 0x38 : 0x37, GMCGameScreens.CmdOutBody); // GameProtocols.java:124-125
		GMCGameScreens.CmdOutBody.Empty();
		if (!GMCGameScreens.CommandBlock.bOpen) GMCGameScreens.Close();           // onClose -> setScreen(null) (Screen.java:214-216)
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.CommandBlock.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	// Q150: the structure / jigsaw block screens (Screen.keyPressed :134-165 dispatched to the focused edit box,
	// SBES.onCancel :84-93 / onDone :404-414, JBES.onDone :207-217): Escape cancels, Enter confirms (Done sends),
	// the focused edit box takes the edit keys and typing. Q416: Tab/Shift+Tab and the arrows move the focus through
	// FMCFocusNav (Screen.java:144-162), Enter and Space press the focused button (AbstractButton.java:61-71).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Structure || GMCGameScreens.Kind == FMCGameScreens::EKind::Jigsaw)
	{
		const bool bStructure = GMCGameScreens.Kind == FMCGameScreens::EKind::Structure;
		if (Key == EKeys::Escape)
		{
			if (bStructure) GMCGameScreens.StructureScreen.Cancel(); // onCancel restores the initial values (SBES:84-93)
			GMCGameScreens.bStructureOpen = false; GMCGameScreens.bJigsawOpen = false;
			GMCGameScreens.Close();
			return;
		}
		// Q416: the focus list holds every widget in init order (SBES:97-223 / JBES:96-161) with the same rectangles as Hit
		// (MCStructureScreens.cpp:334-362, :561-572); bActive = visible && active (AW:232-235), indices stay stable across mode changes.
		static FMCFocusNav GMCStructJigsawNav;
		const int32 SJHW = GMCGameScreens.OptGuiW / 2;
		const bool bSave = bStructure && GMCGameScreens.StructureScreen.Mode == EMCStructureMode::Save;   // updateMode visibility (SBES:278-340)
		const bool bLoad = bStructure && GMCGameScreens.StructureScreen.Mode == EMCStructureMode::Load;
		auto AddSJ = [&](const int32 NX, const int32 NY, const int32 NW, const bool bActive, const int32 Payload)
		{
			FMCFocusItem FI; FI.X = NX; FI.Y = NY; FI.W = NW; FI.H = 20; FI.bActive = bActive; FI.Payload = Payload; GMCStructJigsawNav.Items.Add(FI);
		};
		GMCStructJigsawNav.Items.Reset(); GMCStructJigsawNav.ScreenW = GMCGameScreens.OptGuiW; GMCStructJigsawNav.ScreenH = GMCGameScreens.OptGuiH;
		if (bStructure)
		{
			using SES = FMCStructureBlockScreen;
			AddSJ(SJHW - 4 - 150, 210, 150, true, (int32)SES::EHit::Done);            // SBES:97
			AddSJ(SJHW + 4, 210, 150, true, (int32)SES::EHit::Cancel);                // SBES:98
			AddSJ(SJHW + 4 + 100, 185, 50, bSave, (int32)SES::EHit::SaveLoad);        // save (SBES:106-111), load (SBES:112-117) share the rectangle
			AddSJ(SJHW + 4 + 100, 185, 50, bLoad, (int32)SES::EHit::SaveLoad);
			AddSJ(SJHW - 4 - 150, 185, 50, true, (int32)SES::EHit::Mode);             // mode cycle (SBES:118-126), never hidden
			AddSJ(SJHW + 4 + 100, 120, 50, bSave, (int32)SES::EHit::Detect);          // SBES:127-132
			AddSJ(SJHW + 4 + 100, 160, 50, bSave || bLoad, (int32)SES::EHit::IncludeEntities); // SBES:133-137
			AddSJ(SJHW + 4 + 100, 120, 50, bLoad, (int32)SES::EHit::Strict);          // SBES:138-142
			AddSJ(SJHW - 20, 185, 40, bLoad, (int32)SES::EHit::Mirror);               // SBES:143-148
			AddSJ(SJHW + 4 + 100, 80, 50, bSave, (int32)SES::EHit::ShowAir);          // SBES:149-153
			AddSJ(SJHW + 4 + 100, 80, 50, bLoad, (int32)SES::EHit::ShowBoundingBox);  // SBES:154-158
			// Rotation buttons: visible LOAD (SBES:327-330); the one matching the current rotation is inactive (updateDirectionButtons SBES:258-276)
			AddSJ(SJHW - 82, 185, 40, bLoad && GMCGameScreens.StructureScreen.Rotation != EMCStructureRotation::None, (int32)SES::EHit::Rot0);              // SBES:159-162
			AddSJ(SJHW - 61, 185, 40, bLoad && GMCGameScreens.StructureScreen.Rotation != EMCStructureRotation::Clockwise90, (int32)SES::EHit::Rot90);      // SBES:163-166
			AddSJ(SJHW + 21, 185, 40, bLoad && GMCGameScreens.StructureScreen.Rotation != EMCStructureRotation::Clockwise180, (int32)SES::EHit::Rot180);    // SBES:167-170
			AddSJ(SJHW + 62, 185, 40, bLoad && GMCGameScreens.StructureScreen.Rotation != EMCStructureRotation::Counterclockwise90, (int32)SES::EHit::Rot270); // SBES:171-174
			// Edit boxes (SBES:175-223), visible per updateMode (SBES:278-340)
			AddSJ(SJHW - 152, 40, 300, GMCGameScreens.StructureScreen.Mode != EMCStructureMode::Data, (int32)SES::EHit::NameBox);
			AddSJ(SJHW - 152, 80, 80, bSave || bLoad, (int32)SES::EHit::PosXBox);
			AddSJ(SJHW - 72, 80, 80, bSave || bLoad, (int32)SES::EHit::PosYBox);
			AddSJ(SJHW + 8, 80, 80, bSave || bLoad, (int32)SES::EHit::PosZBox);
			AddSJ(SJHW - 152, 120, 80, bSave, (int32)SES::EHit::SizeXBox);
			AddSJ(SJHW - 72, 120, 80, bSave, (int32)SES::EHit::SizeYBox);
			AddSJ(SJHW + 8, 120, 80, bSave, (int32)SES::EHit::SizeZBox);
			AddSJ(SJHW - 152, 120, 80, bLoad, (int32)SES::EHit::IntegrityBox);
			AddSJ(SJHW - 72, 120, 80, bLoad, (int32)SES::EHit::SeedBox);
			AddSJ(SJHW - 152, 120, 240, GMCGameScreens.StructureScreen.Mode == EMCStructureMode::Data, (int32)SES::EHit::DataBox);
		}
		else
		{
			using JEJ = FMCJigsawBlockScreen;
			const bool bValid = GMCGameScreens.JigsawScreen.Confirm() != 0; // updateValidity (JBES:174-178): done/generate active
			AddSJ(SJHW - 153, 20, 300, true, (int32)JEJ::EHit::PoolBox);           // JBES:96-100
			AddSJ(SJHW - 153, 55, 300, true, (int32)JEJ::EHit::NameBox);           // JBES:101-105
			AddSJ(SJHW - 153, 90, 300, true, (int32)JEJ::EHit::TargetBox);         // JBES:106-110
			AddSJ(SJHW - 153, 125, 300, true, (int32)JEJ::EHit::FinalStateBox);    // JBES:111-114
			AddSJ(SJHW - 153, 160, 98, true, (int32)JEJ::EHit::SelectionBox);      // JBES:115-119
			AddSJ(SJHW - 50, 160, 98, true, (int32)JEJ::EHit::PlacementBox);       // JBES:120-124
			AddSJ(SJHW + 54, 160, 100, GMCGameScreens.JigsawScreen.bJointVertical, (int32)JEJ::EHit::Joint); // active and visible only when vertical (JBES:126-134)
			AddSJ(SJHW - 154, 185, 100, true, (int32)JEJ::EHit::Slider);           // levels slider (JBES:135-149)
			AddSJ(SJHW - 50, 185, 100, true, (int32)JEJ::EHit::KeepJigsaws);       // JBES:150-153
			AddSJ(SJHW + 54, 185, 100, bValid, (int32)JEJ::EHit::Generate);        // JBES:154-157,177
			AddSJ(SJHW - 4 - 150, 210, 150, bValid, (int32)JEJ::EHit::Done);       // JBES:158-160,176
			AddSJ(SJHW + 4, 210, 150, true, (int32)JEJ::EHit::Cancel);             // JBES:161
		}
		// Keep the nav focus in step with the focused widget: the open gives it to nameEdit (SBES:229-231) / poolEdit (JBES:165-168), a mouse
		// click moves it (FMCGameScreens::Click). Save and Load share one id: the visible one counts.
		const int32 SJCurBox = bStructure ? (int32)GMCGameScreens.StructFocus : (int32)GMCGameScreens.JigsawFocus;
		GMCStructJigsawNav.Focused = -1;
		if (SJCurBox != 0) for (int32 N = 0; N < GMCStructJigsawNav.Items.Num(); ++N) if (GMCStructJigsawNav.Items[N].Payload == SJCurBox) { GMCStructJigsawNav.Focused = N; if (GMCStructJigsawNav.Items[N].bActive) break; }
		GMCGameScreens.SyncOpFocus();
		// The focused widget has the key first (Screen.java:140): an edit box keeps Left/Right for its cursor (EditBox.java:310-325)
		// and gets the space as text; the slider toggles with Enter/Space and then moves with Left/Right (AbstractSliderButton.java:106-123).
		const int32 SJFocused = GMCStructJigsawNav.Items.IsValidIndex(GMCStructJigsawNav.Focused) ? GMCStructJigsawNav.Items[GMCStructJigsawNav.Focused].Payload : -1;
		const bool bSJOnBox = bStructure ? (SJFocused >= (int32)FMCStructureBlockScreen::EHit::NameBox && SJFocused <= (int32)FMCStructureBlockScreen::EHit::DataBox)
			: (SJFocused >= (int32)FMCJigsawBlockScreen::EHit::PoolBox && SJFocused <= (int32)FMCJigsawBlockScreen::EHit::PlacementBox);
		const bool bSJSideKey = Key == EKeys::Left || Key == EKeys::Right;
		if (!bStructure && SJFocused == (int32)FMCJigsawBlockScreen::EHit::Slider
			&& GMCGameScreens.JigsawScreen.Slider()->KeyPress(Key == EKeys::Enter || Key == EKeys::SpaceBar, Key == EKeys::Left, Key == EKeys::Right))
		{
			GMCGameScreens.JigsawScreen.ApplySlider();
			return;
		}
		FMCEditBox* const SJNavBox = !bSJOnBox ? nullptr : bStructure ? GMCGameScreens.StructureScreen.Box(GMCGameScreens.StructFocus) : GMCGameScreens.JigsawScreen.Box(GMCGameScreens.JigsawFocus);
		if (SJNavBox && SJNavBox->TakeSelection(Key == EKeys::Enter || Key == EKeys::SpaceBar)) return; // a box an arrow key brought the focus to (EditBox.java:351-353, :571-578)
		if (Key == EKeys::Tab || (bSJSideKey && (!SJNavBox || SJNavBox->NavMode())) || Key == EKeys::Down || Key == EKeys::Up)
		{
			if (Key == EKeys::Tab) GMCStructJigsawNav.Tab(!bShift); // shortcutKey 9, forward unless shift (Screen.java:144-152)
			else GMCStructJigsawNav.Arrow(Key == EKeys::Up ? 0 : Key == EKeys::Down ? 1 : Key == EKeys::Left ? 2 : 3); // Screen.java:153-161
			const int32 SJPl = (GMCStructJigsawNav.Focused >= 0 && GMCStructJigsawNav.Focused < GMCStructJigsawNav.Items.Num()) ? GMCStructJigsawNav.Items[GMCStructJigsawNav.Focused].Payload : -1;
			// Landing on an edit box: the edit keys and typing follow (EditBox.java:285-357, :369-383)
			if (SJPl > 0) { if (bStructure) GMCGameScreens.StructFocus = (FMCStructureBlockScreen::EHit)SJPl; else GMCGameScreens.JigsawFocus = (FMCJigsawBlockScreen::EHit)SJPl; GMCGameScreens.SyncOpFocus(); }
			if (GMCStructJigsawNav.Items.IsValidIndex(GMCStructJigsawNav.Focused)) { const FMCFocusItem& At = GMCStructJigsawNav.Items[GMCStructJigsawNav.Focused]; (bStructure ? GMCGameScreens.StructureScreen.KeyFocus : GMCGameScreens.JigsawScreen.KeyFocus).Key(At.X, At.Y, GMCGameScreens.LastMx, GMCGameScreens.LastMy); }
			return; // Screen.java:164: a focus change consumes the key
		}
		auto ConfirmSJ = [&]() // onDone: structure sends UPDATE_DATA (SBES:404-414), jigsaw only while the done button is active (JBES:208-217)
		{
			if (bStructure) { const int32 U = GMCGameScreens.StructureScreen.Confirm(); GMCGameScreens.SendStructure(U); }
			else
			{
				const int32 Mask = GMCGameScreens.JigsawScreen.Confirm(); // doneButton.active gate (JBES:211; updateValidity :174-178)
				if (!Mask) return; // invalid identifiers: nothing happens, the screen and the text stay (JBES:214-215)
				GMCGameScreens.SendJigsaw(Mask);                          // onDone (JBES:51-54): sendToServer, then onClose
			}
			GMCGameScreens.bStructureOpen = false; GMCGameScreens.bJigsawOpen = false;
			GMCGameScreens.Close();
		};
		if (Key == EKeys::Enter || (Key == EKeys::SpaceBar && !bSJOnBox)) // isSelection (InputWithModifiers.java:18-20); AbstractButton.keyPressed :61-71
		{
			const int32 SJPIdx = GMCStructJigsawNav.PressSelection(); // !isActive -> nothing (AB:62-63)
			if (SJPIdx >= 0)
			{
				const FMCFocusItem SJPItem = GMCStructJigsawNav.Items[SJPIdx];
				const bool bSJEdit = bStructure ? (SJPItem.Payload >= (int32)FMCStructureBlockScreen::EHit::NameBox && SJPItem.Payload <= (int32)FMCStructureBlockScreen::EHit::DataBox)
					: (SJPItem.Payload >= (int32)FMCJigsawBlockScreen::EHit::PoolBox && SJPItem.Payload <= (int32)FMCJigsawBlockScreen::EHit::PlacementBox);
				if (bSJEdit)
				{
					ConfirmSJ(); // Enter on a focused edit box falls through to the screen confirmation (SBES:408 / JBES:211)
					return;
				}
				// Routed through the same click dispatch the mouse uses (FMCGameScreens::Click, which plays the click sound): the
				// focused button's centre lies inside its own rectangle, so the same onPress runs.
				GMCGameScreens.Click((double)SJPItem.X + SJPItem.W / 2.0, (double)SJPItem.Y + SJPItem.H / 2.0, 0, bShift);
				return;
			}
			if (Key == EKeys::Enter) ConfirmSJ(); // no focused button: the screen's own confirmation (SBES:408 / JBES:211)
			return; // Space without a focused button does nothing (the nav does not run for it, Screen.java:144-161)
		}
		FMCEditBox* Box = !bSJOnBox ? nullptr : bStructure ? GMCGameScreens.StructureScreen.Box(GMCGameScreens.StructFocus) : GMCGameScreens.JigsawScreen.Box(GMCGameScreens.JigsawFocus);
		const int32 BBoxVk = MCBoxVk(Key, bCtrl);
		if (BBoxVk >= 0 && Box)
		{
			FString Clip = GMCGameScreens.CmdClipboard;
			if (BBoxVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);    // EditBox.java:334-339 isPaste
			Box->Key(BBoxVk, bShift, bCtrl, Clip);
			GMCGameScreens.CmdClipboard = Clip;
			if (BBoxVk == 99) FPlatformApplicationMisc::ClipboardCopy(*Clip);     // EditBox.java:331-333 isCopy
			return;
		}
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key && Box) { Box->Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; } // charTyped -> the focused edit box (EditBox.java:369-383)
	}
	// Q150: DialogScreen keys (MCDialogInput.cpp:192-266 keyPressed): escape closes when canCloseWithEscape,
	// RETURN/SPACE/KP_ENTER select the focused widget, Tab navigates, the edit boxes take the GLFW edit keys;
	// unhandled keys type (charTyped). The warning overlay takes everything itself (DS:232-263).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Dialog && !GMCGameScreens.Dialog.bShowWarning)
	{
		int32 Dvk = -1;
		if (Key == EKeys::Tab) Dvk = 9;                                           // tab navigation (Screen.java:144-145)
		else if (Key == EKeys::Enter) Dvk = 40;                                   // RETURN is a selection key in the dialog (MCDialogInput.cpp:208), not the edit box 13
		else if (Key == EKeys::SpaceBar) Dvk = 44;                                // SPACE selects too (:208); in an edit box it also types (EditBox.java:347-348 false -> charTyped)
		else Dvk = MCBoxVk(Key, bCtrl);
		if (Dvk >= 0) GMCGameScreens.Dialog.Key(Dvk, bShift, bCtrl);
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.Dialog.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	// Q150: the win screen (WinScreen.java:93-98 keyPressed): Up reverses the scroll, Space and the Ctrl keys
	// speed it up. MCScreenKey only sees presses, so the released half of Key never fires here.
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Win && GMCGameScreens.bWinOpen)
	{
		int32 Wk = -1;
		if (Key == EKeys::Up) Wk = 82;                                            // GLFW KEY_UP (InputWithModifiers.java:38-40 isUp)
		else if (Key == EKeys::SpaceBar) Wk = 32;                                 // space -> speedupActive (WS:97-98)
		else if (Key == EKeys::LeftControl) Wk = 1073742048;                      // LCONTROL (WS:95-96)
		else if (Key == EKeys::RightControl) Wk = 1073742052;                     // RCONTROL
		if (Wk >= 0) { GMCGameScreens.Win.Key(Wk, true); return; }
	}
	// Q300 #8: StatsScreen.keyPressed (StatsScreen.java:145-147) -> TabNavigationBar.keyPressed (:228-251):
	// Ctrl+digits jump to floorMod(digit - 1, 10) (:247) clamped to the tab count (:232); Tab cycles the
	// current tab +/-1 (shift = backwards, :249), wrapping over the tabs (floorMod, :250) and skipping
	// inactive buttons (:251 recursion). Active state = setTabActiveStateAndTooltip (:119-129): tab 0
	// always, tabs 1/2 only with rows — the same test as the mouse click (MCStatsScreen.cpp:402).
	// Switching plays UI_BUTTON_CLICK (TabManager.java:61-63, selectTab playSound = true at :232).
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Stats)
	{
		FMCStatsScreen& St = GMCGameScreens.Stats;
		auto MCStatsTabActive = [&St](int32 StI) { return StI == 0 || (!St.bLoading && (StI == 1 ? St.ItemRows.Num() : St.MobRows.Num()) > 0); };
		static const FKey MCStatsDigits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		int32 StTarget = -1;
		if (bCtrl)
		{
			for (int32 StD = 0; StD < 10; ++StD) if (Key == MCStatsDigits[StD]) { StTarget = ((StD - 1) % 10 + 10) % 10; break; } // Math.floorMod(digit - 1, 10), digit 0 -> 9, 1 -> 0 ... 9 -> 8 (:247)
			if (StTarget >= 0) StTarget = FMath::Clamp(StTarget, 0, 2); // selectTab clamps to tabs.size() - 1 (:232); the stats bar has 3 tabs (:104-108)
		}
		if (bCtrl && Key == EKeys::Tab) // keyPressed (:228-238) only looks at the key while control is down
		{
			const int32 StStep = bShift ? -1 : 1;                    // :249 hasShiftDown ? currentTab - 1 : currentTab + 1
			int32 StIdx = ((St.Tab + StStep + 3) % 3 + 3) % 3;   // Math.floorMod(nextTabIndex, tabs.size()) (:250), 3 tabs
			while (StIdx != St.Tab && !MCStatsTabActive(StIdx)) StIdx = ((StIdx + StStep + 3) % 3 + 3) % 3; // skip inactive buttons (:251)
			if (MCStatsTabActive(StIdx)) StTarget = StIdx;
		}
		if (StTarget >= 0 && StTarget != St.Tab) { St.Tab = StTarget; MCSoundManager::PlayUi(); } // setCurrentTab only acts on a change (TabManager.java:46) and plays the click (:61-63)
		return; // the stats screen consumed the key (StatsScreen.java:146); other keys had no bindings before this block either
	}
	// Q134: creative inventory keys (CMIS.keyPressed :464-490, tryScrollGrid :492-511, ACS.keyPressed :557-616).
	// E (keyInventory) closes via MCInvToggleInventory (ACS:563-565) and types no char; T is keyChat -> search
	// tab (:471-475); digits hotbar-swap (ACS:568) and type into the search box (charTyped :446-451); Q is
	// keyDrop -> THROW on the focused/hovered slot (ACS:610-611) plus the handleKeybinds hotbar drop
	// (Minecraft.java:2068-2072) which the screen-open MCDropKey gate suppresses.
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (!MCMcGuiMouse(MX, MY, GW, GH)) return;
		const int32 GX = (int32)MX, GY = (int32)MY;
		int32 EK = -1;
		if (Key == EKeys::T) EK = FMCCreativeScreen::EK_CHAT;
		else if (Key == EKeys::One) EK = FMCCreativeScreen::EK_DIGIT_1;
		else if (Key == EKeys::Two) EK = FMCCreativeScreen::EK_DIGIT_2;
		else if (Key == EKeys::Three) EK = FMCCreativeScreen::EK_DIGIT_3;
		else if (Key == EKeys::Four) EK = FMCCreativeScreen::EK_DIGIT_4;
		else if (Key == EKeys::Five) EK = FMCCreativeScreen::EK_DIGIT_5;
		else if (Key == EKeys::Six) EK = FMCCreativeScreen::EK_DIGIT_6;
		else if (Key == EKeys::Seven) EK = FMCCreativeScreen::EK_DIGIT_7;
		else if (Key == EKeys::Eight) EK = FMCCreativeScreen::EK_DIGIT_8;
		else if (Key == EKeys::Nine) EK = FMCCreativeScreen::EK_DIGIT_9;
		else if (Key == EKeys::Up) EK = FMCCreativeScreen::EK_UP;
		else if (Key == EKeys::Down) EK = FMCCreativeScreen::EK_DOWN;
		else if (Key == EKeys::Q) EK = FMCCreativeScreen::EK_DROP;
		const bool bDown = Key == EKeys::Down; // tryScrollGrid event.isDown()/isUp() (CMIS:497,:502)
		if (EK >= 0) GMCScr.Creative.Key(EK, bDown, bCtrl, GX, GY, GW, GH);
		if (Connection) MCCreativeSendRuns(this, Connection); // runs queued THROW / hotbar-swap calls; empty otherwise
		FMCCreativeScreen& Cr = GMCScr.Creative;
		if (!Cr.CapturesInput()) return;
		if (const int32 BoxVk = MCBoxVk(Key, bCtrl); BoxVk >= 0 && BoxVk != 13)
		{
			FString Clip; if (BoxVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);
			const FString Had = Cr.Search.Value, HadClip = Clip;
			Cr.Search.Key(BoxVk, bShift, bCtrl, Clip);
			if (BoxVk != 118 && Clip != HadClip) FPlatformApplicationMisc::ClipboardCopy(*Clip);
			if (Cr.Search.Value != Had) Cr.ScrollOffs = 0.0f;
			return;
		}
		if (bCtrl) return; // Ctrl+char is a shortcut, not text (IWM:66-79)
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCScr.Creative.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
		return;
	}
	// Q253: survival container screen keys (AbstractContainerScreen.keyPressed :557-616). Digits and
	// F hotbar-swap the hovered slot (checkHotbarSwap :402-426 via checkHotbarKeyPressed :568,
	// slotClicked(..., SWAP) :535-546); F is keySwapOffhand (Options.java:673) = SWAP button 40.
	// Q throws from the hovered slot (keyDrop :610-611, getContainerClickButton(KeyEvent) :333-335:
	// ctrl = button 1 whole stack). The digit/Q keybind thunks still run afterwards like vanilla
	// handleKeybinds (ACS.keyPressed returns false -> the key is not consumed).
	if (GMCScr.Kind == MC_SCR_ANVIL && GMCScr.AnvilBox.bFocused) // the name of the anvil (AnvilScreen.java:32-47); a focused box captures every key (AbstractContainerScreen.java:558)
	{
		FMCEditBox& B = GMCScr.AnvilBox; const FString Had = B.Value; const int32 Vk = MCBoxVk(Key, bCtrl); FString Clip;
		if (Vk >= 0) { if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Was = Clip; B.Key(Vk, bShift, bCtrl, Clip); if (Vk != 118 && Clip != Was) FPlatformApplicationMisc::ClipboardCopy(*Clip); }
		else if (!bCtrl) for (const FMCScrKeyEntry& E : GMCScrKeyTable) if (Key == E.Key) { B.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); break; }
		if (!B.Value.Equals(Had, ESearchCase::CaseSensitive)) MCAnvil_NameChanged();
		return;
	}
	if (GMCScr.Kind != MC_SCR_CLOSED && Connection)
	{
		int32 SwapBtn = -1;
		if (Key == EKeys::One) SwapBtn = 0;
		else if (Key == EKeys::Two) SwapBtn = 1;
		else if (Key == EKeys::Three) SwapBtn = 2;
		else if (Key == EKeys::Four) SwapBtn = 3;
		else if (Key == EKeys::Five) SwapBtn = 4;
		else if (Key == EKeys::Six) SwapBtn = 5;
		else if (Key == EKeys::Seven) SwapBtn = 6;
		else if (Key == EKeys::Eight) SwapBtn = 7;
		else if (Key == EKeys::Nine) SwapBtn = 8;
		else if (Key == EKeys::F) SwapBtn = 40; // keySwapOffhand -> SWAP buttonNum 40 (ACS:413-415)
		if (SwapBtn >= 0)
		{
			// checkHotbarSwap (:402-426): carried must be empty; getSlotWidgetToMove (:428-431) —
			// no keyboard-focus model here, so the hovered slot only (null widget -> no swap).
			if (GMCScr.Carried.Count <= 0)
			{
				int32 Hx = 0, Hy = 0;
				const int32 Hover = MCScreen_HitTestSlot(Hx, Hy);
				if (Hover >= 0) MCScreen_Click(Hover, SwapBtn, 2, Connection);
			}
			return;
		}
		if (Key == EKeys::Q)
		{
			// keyDrop -> THROW from the hovered slot (:602-611): button 0 = 1 item, ctrl = whole stack.
			int32 Hx = 0, Hy = 0;
			const int32 Hover = MCScreen_HitTestSlot(Hx, Hy);
			if (Hover >= 0) MCScreen_Click(Hover, bCtrl ? 1 : 0, 4, Connection);
			return;
		}
	}
	int32 Vk = -1;
	if (GMCHud.bBookOpen)
	{
		Vk = MCBoxVk(Key, bCtrl);
		if (Vk >= 0) { GMCHud.BookKey(Vk, bShift, bCtrl); return; }
		if (bCtrl) return; // Ctrl+char is a shortcut, not text (IWM:66-79)
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCHud.BookChar(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
		return;
	}
	if (GMCHud.bSignOpen)
	{
		if (Key == EKeys::BackSpace) Vk = 8;
		else if (Key == EKeys::Delete) Vk = 46;
		else if (Key == EKeys::Home) Vk = 33;
		else if (Key == EKeys::End) Vk = 35;
		else if (Key == EKeys::Right) Vk = 39;
		else if (Key == EKeys::Left) Vk = 37;
		else if (Key == EKeys::Enter) Vk = 13;
		else if (Key == EKeys::Tab) Vk = 9;
		else if (Key == EKeys::Up) Vk = 1073741906;      // to the line above
		else if (Key == EKeys::Down) Vk = 1073741905;
		else if (Key == EKeys::PageUp) Vk = 1073741899;
		else if (Key == EKeys::PageDown) Vk = 1073741902;
		else if (bCtrl && (Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X))
			Vk = Key == EKeys::A ? 65 : Key == EKeys::C ? 67 : Key == EKeys::V ? 86 : 88; // VK_A/C/V/X (MCSignScreen.cpp:253-264)
		if (Vk >= 0) { GMCHud.SignKey(Vk, bShift, bCtrl); return; }
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCHud.SignChar(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
}

// Q77: mc.test.key — one key press through the same dispatch path as the BindKey bindings.
void AMCUnrealPlayerController::McTestSlotKey(int32 N)
{
	// Q365d: N == 11 is the middle mouse button — the same trio the real button runs on its bindings
	// (MCInvClickSwap :1335, MCPickItemKey key.pickItem, MCSpectatorHotbarKey key.spectatorHotbar).
	if (N == 9) MCHotbarNext(); else if (N == 10) MCHotbarPrev(); else if (N == 11) { MCInvClickSwap(); MCPickItemKey(); MCSpectatorHotbarKey(); } else MCCombatSelectSlot(N);
}

void AMCUnrealPlayerController::McTestKey(const FKey& Key)
{
	if (Key == EKeys::L) MCAdvToggleKey();
	else if (Key == EKeys::Escape) MCInvCloseKey();
	else if (Key == EKeys::E && !McScreenAny()) MCInvToggleInventory();
	else MCScreenKey(Key);
}

// P6M: T toggles the chat input. Tick moves Slate keyboard focus to the menu leaf when
// GMCChatOpen flips (vanilla ChatScreen.onKeyDown T transfer).
void AMCUnrealPlayerController::MCChatToggleKey()
{
	if (GMCBootState != EMCBootState::Playing) return;
	if (GMCScr.Kind != MC_SCR_CLOSED) return; // inventory screen owns the keyboard
	if (McScreenAny()) return; // Q77: T does nothing while book/sign/advancements is open
	// Q239: F3+T is the reload-resource-packs combo (KeyboardHandler.java:302-306) — handleDebugKeys
	// consumes the press (:583-589 didDebugAction suppresses the KeyMapping click), so chat does not
	// open while the debug modifier is held and T is bound to the combo.
	if (McKeyDown(MCDModifierKey(), TEXT("f3")) && MCMCKeyMatchesOption(EKeys::T, TEXT("key.debug.reloadResourcePacks"))) return;
	MCMenu_OpenChat(FString());
}
void AMCUnrealPlayerController::MCCommandKey()
{
	if (McScreenAny()) return; // Q77: / does nothing while a HUD screen is open
	if (GMCBootState == EMCBootState::Playing && GMCScr.Kind == MC_SCR_CLOSED) MCMenu_OpenChat(TEXT("/"));
}
void AMCUnrealPlayerController::MCHideHudKey() { if (GMCBootState == EMCBootState::Playing && !GMCChatOpen && !McScreenAny()) GMCHud.bHidden = !GMCHud.bHidden; } // Q431 #6: Gui.java:380-382 keyToggleGui runs only inside handleKeybinds, i.e. with no screen open (Minecraft.java:1927 gui.screen() == null)
// Q77: wheel on the advancements screen scrolls it (AdvancementsScreen.mouseScrolled :186-194,
// scroll(-scrollX*16, scrollY*16); scrollY is -1 down / +1 up). Vanilla mouseScrolled=false
// fallthrough keeps hotbar switching otherwise.
// Q132: wheel on the stats screen scrolls it (AbstractScrollArea.mouseScrolled :28-35, scrollY -1 down / +1 up).
// Q281: MouseHandler.onScroll (:162-197): mouseWheelSensitivity scales every scroll event (:167-169; discreteMouseScroll
// defaults false, Options.java:542, so one UE notch stays one Java yoffset of ±1 before the scaling). Screens take the scaled
// offset per event (:174); the no-screen path runs it through the ScrollWheelHandler accumulator (:177).
static FMCScrollWheel GMcWheel; // MouseHandler.scrollWheelHandler, for both directions
// The end of MouseHandler.onScroll: an open screen gets the wheel and the hotbar never does (:171-174); else whole notches turn the spectator menu, the fly speed or the hotbar (:176-196).
void AMCUnrealPlayerController::MCWheelTurned(double ScaledY)
{
	if (GMCScr.Kind != MC_SCR_CLOSED)
	{
		static double Rows = 0.0; Rows += ScaledY; const int32 Whole = (int32)Rows; Rows -= Whole; // the container lists scroll by whole rows of mc.gui.scroll, +1 = down (MCScreenWidget NativeTick)
		if (Whole) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.gui.scroll"))) V->SetWithCurrentPriority(V->GetInt() - Whole);
		return;
	}
	if (McScreenAny() || !Connection || !Connection->IsInPlay()) return;
	MCWheelNotches(0.0, ScaledY);
}
void AMCUnrealPlayerController::MCWheelNotches(double ScaledX, double ScaledY) // MouseHandler.java:177-195
{
	const FIntPoint N = GMcWheel.Add(ScaledX, ScaledY); if (N == FIntPoint::ZeroValue) return; const int32 Wheel = FMCScrollWheel::Turn(N);
	if (GMCPlayer.bSpectator)
	{
		if (!MCSpectatorGui_Wheel(*Connection, Wheel)) GMCPlayer.AbilityFlySpeed = FMath::Clamp(GMCPlayer.AbilityFlySpeed + N.Y * 0.005f, 0.0f, 0.2f); // :184-188
		return;
	}
	MCCombatSelectSlot((FMath::Max(0, McLastSlot) - FMath::Sign(Wheel) + 9) % 9); // ScrollWheelHandler.getNextScrollWheelSelection (:31-44)
}

void AMCUnrealPlayerController::MCHotbarNext() { MCWheelEvent(-1.0); }
void AMCUnrealPlayerController::MCHotbarPrev() { MCWheelEvent(1.0); }
void AMCUnrealPlayerController::MCWheelEventX(double XOffset) // onScroll(x, 0): of all screens only the advancements and a bundle under the mouse look at x
{
	const double ScaledX = (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0.0 ? FMath::Sign(XOffset) : XOffset) * GMCOptions.Get(TEXT("mouseWheelSensitivity")); if (ScaledX == 0.0 || !Connection || !Connection->IsInPlay()) return;
	if (GMCHud.bAdvOpen) { GMCHud.AdvScreen.Wheel(ScaledX, 0.0); return; }
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (MCMcGuiMouse(MX, MY, GW, GH)) GMCScr.Creative.WheelBundle((int32)MX, (int32)MY, ScaledX, 0.0, GW, GH); return; }
	if (GMCScr.Kind != MC_SCR_CLOSED) { GMCContainerWheelX += ScaledX; return; }
	if (!McScreenAny() && !GMCGameModeSwitcher.bOpen && !MCChatTakesInput()) MCWheelNotches(ScaledX, 0.0);
}
void AMCUnrealPlayerController::MCWheelEvent(double YOffset)
{
	const double ScaledY = (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0.0 ? FMath::Sign(YOffset) : YOffset) * GMCOptions.Get(TEXT("mouseWheelSensitivity")); // MouseHandler.java:166-169, for every screen
	if (MCMenu_Wheel(ScaledY)) return; // not in a world
	if (GMCGameModeSwitcher.bOpen) return; // a screen without a list: the hotbar stays (:171-175)
	if (MCChatTakesInput() || GMCGameScreens.Kind == FMCGameScreens::EKind::InBed) { GMCHud.Chat.Wheel(ScaledY, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)); return; } // Q500: ChatScreen.java:180-190; InBedChatScreen is one
	if (GMCHud.bAdvOpen) { GMCHud.AdvScreen.Wheel(0.0, ScaledY); return; } // Q300 #6: AdvancementsScreen.mouseScrolled (:187-194)
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCDeathOpen) { GMCGameScreens.Wheel(ScaledY); return; } // routes by Kind
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (MCMcGuiMouse(MX, MY, GW, GH) && GMCScr.Creative.WheelBundle((int32)MX, (int32)MY, 0.0, ScaledY, GW, GH)) return; } // super.mouseScrolled (CMIS:725): the bundle under the mouse comes first
	// Q134: creative inventory wheel (CMIS.mouseScrolled :724-736): scrolls the item grid when the tab can
	// scroll (:594-596 canScroll = !INVENTORY tab && items > 45, MCCreativeScreen.cpp:87); scrollY -1 down
	// (subtractInputFromScroll :733). Without canScroll vanilla returns false and the hotbar switch runs.
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative && GMCScr.Creative.Items
		&& GMCScr.Creative.Tab != FMCCreativeScreen::INVENTORY_TAB && GMCScr.Creative.Items(GMCScr.Creative.Tab).Num() > 45)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (MCMcGuiMouse(MX, MY, GW, GH)) { GMCScr.Creative.Scroll((int32)MX, (int32)MY, ScaledY, GW, GH); return; }
	}
	MCWheelTurned(ScaledY);
}

// P6M: F3 toggles the debug overlay (MCHudWidget draws it when GMCF3Open).
void AMCUnrealPlayerController::MCF3ToggleKey()
{
	GMCF3Open = !GMCF3Open;
	UE_LOG(LogMCUnreal, Log, TEXT("P6M: F3 debug overlay %s"), GMCF3Open ? TEXT("ON") : TEXT("OFF"));
}

// Q209 F3+B entity hit boxes: KeyboardHandler.java:204-208 — handleDebugKeys only runs while the debug
// modifier (key.debug.modifier = F3, MCOptions.cpp:297) is held (:465, :563-564); player != null -> in play;
// nothing with the reduced debug info (showOnlyReducedInfo, Minecraft.java:2891-2893). Chat feedback :153-158/:164-166:
// yellow bold "debug.prefix" + SPACE + "debug.show_hitboxes.on"/"off" (MCLang.generated.h:3514, :3519-3520).
void AMCUnrealPlayerController::MCHitboxesKey()
{
	if (!Connection || !Connection->IsInPlay()) return;
	if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) return; // the debug modifier must be down, as in Java
	if (GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0.0) return; // KeyboardHandler.java:204
	GMCRenderHitboxes = !GMCRenderHitboxes;
	GMCDebugUsedAsModifier = true; // letting F3 go does not open the overlay
	MCDDebugFeedbackTranslated(GMCRenderHitboxes ? TEXT("debug.show_hitboxes.on") : TEXT("debug.show_hitboxes.off"));
	UE_LOG(LogMCUnreal, Log, TEXT("Q209: entity hit boxes %s"), GMCRenderHitboxes ? TEXT("ON") : TEXT("OFF"));
}

// Q365b: FKey <-> InputConstants registered name pairs for every bindable non-letter key
// (InputConstants.java:346-433, 559-565). Letters are generated in MCMCInputNameForKey (:355-380).
struct FMCMCKeyNamePair { FKey Key; const TCHAR* Name; };
static const FMCMCKeyNamePair GMCMCKeyNamePairs[] = {
	{ EKeys::Zero, TEXT("key.keyboard.0") }, { EKeys::One, TEXT("key.keyboard.1") }, { EKeys::Two, TEXT("key.keyboard.2") },
	{ EKeys::Three, TEXT("key.keyboard.3") }, { EKeys::Four, TEXT("key.keyboard.4") }, { EKeys::Five, TEXT("key.keyboard.5") },
	{ EKeys::Six, TEXT("key.keyboard.6") }, { EKeys::Seven, TEXT("key.keyboard.7") }, { EKeys::Eight, TEXT("key.keyboard.8") },
	{ EKeys::Nine, TEXT("key.keyboard.9") },
	{ EKeys::Enter, TEXT("key.keyboard.enter") }, { EKeys::Escape, TEXT("key.keyboard.escape") }, { EKeys::BackSpace, TEXT("key.keyboard.backspace") },
	{ EKeys::Tab, TEXT("key.keyboard.tab") }, { EKeys::SpaceBar, TEXT("key.keyboard.space") }, { EKeys::Hyphen, TEXT("key.keyboard.minus") },
	{ EKeys::Equals, TEXT("key.keyboard.equal") }, { EKeys::LeftBracket, TEXT("key.keyboard.left.bracket") },
	{ EKeys::RightBracket, TEXT("key.keyboard.right.bracket") }, { EKeys::Backslash, TEXT("key.keyboard.backslash") },
	{ EKeys::Semicolon, TEXT("key.keyboard.semicolon") }, { EKeys::Apostrophe, TEXT("key.keyboard.apostrophe") },
	{ EKeys::Comma, TEXT("key.keyboard.comma") }, { EKeys::Period, TEXT("key.keyboard.period") }, { EKeys::Slash, TEXT("key.keyboard.slash") },
	{ EKeys::CapsLock, TEXT("key.keyboard.caps.lock") }, // :408
	{ EKeys::F1, TEXT("key.keyboard.f1") }, { EKeys::F2, TEXT("key.keyboard.f2") }, { EKeys::F3, TEXT("key.keyboard.f3") },
	{ EKeys::F4, TEXT("key.keyboard.f4") }, { EKeys::F5, TEXT("key.keyboard.f5") }, { EKeys::F6, TEXT("key.keyboard.f6") },
	{ EKeys::F7, TEXT("key.keyboard.f7") }, { EKeys::F8, TEXT("key.keyboard.f8") }, { EKeys::F9, TEXT("key.keyboard.f9") },
	{ EKeys::F10, TEXT("key.keyboard.f10") }, { EKeys::F11, TEXT("key.keyboard.f11") }, { EKeys::F12, TEXT("key.keyboard.f12") }, // UE has no keys past F12 (InputCoreTypes.h:439-450); f13+ (:455-466) stay unbindable
	{ EKeys::Insert, TEXT("key.keyboard.insert") }, { EKeys::Home, TEXT("key.keyboard.home") }, { EKeys::PageUp, TEXT("key.keyboard.page.up") },
	{ EKeys::Delete, TEXT("key.keyboard.delete") }, { EKeys::End, TEXT("key.keyboard.end") }, { EKeys::PageDown, TEXT("key.keyboard.page.down") },
	{ EKeys::Right, TEXT("key.keyboard.right") }, { EKeys::Left, TEXT("key.keyboard.left") }, { EKeys::Down, TEXT("key.keyboard.down") },
	{ EKeys::Up, TEXT("key.keyboard.up") }, // :430-433
	{ EKeys::Divide, TEXT("key.keyboard.keypad.divide") }, { EKeys::Multiply, TEXT("key.keyboard.keypad.multiply") },
	{ EKeys::Subtract, TEXT("key.keyboard.keypad.subtract") }, { EKeys::Add, TEXT("key.keyboard.keypad.add") },
	{ EKeys::NumPadZero, TEXT("key.keyboard.keypad.0") },
	{ EKeys::NumPadOne, TEXT("key.keyboard.keypad.1") }, { EKeys::NumPadTwo, TEXT("key.keyboard.keypad.2") },
	{ EKeys::NumPadThree, TEXT("key.keyboard.keypad.3") }, { EKeys::NumPadFour, TEXT("key.keyboard.keypad.4") },
	{ EKeys::NumPadFive, TEXT("key.keyboard.keypad.5") }, { EKeys::NumPadSix, TEXT("key.keyboard.keypad.6") },
	{ EKeys::NumPadSeven, TEXT("key.keyboard.keypad.7") }, { EKeys::NumPadEight, TEXT("key.keyboard.keypad.8") },
	{ EKeys::NumPadNine, TEXT("key.keyboard.keypad.9") }, { EKeys::Decimal, TEXT("key.keyboard.keypad.period") }, // keypad :434-450; UE has no keypad.enter/keypad.equal key (InputCoreTypes.h:422-437)
	{ EKeys::LeftShift, TEXT("key.keyboard.left.shift") }, { EKeys::LeftControl, TEXT("key.keyboard.left.control") },
	{ EKeys::LeftAlt, TEXT("key.keyboard.left.alt") }, { EKeys::RightShift, TEXT("key.keyboard.right.shift") },
	{ EKeys::RightControl, TEXT("key.keyboard.right.control") }, { EKeys::RightAlt, TEXT("key.keyboard.right.alt") }, // :559-565
	{ EKeys::LeftMouseButton, TEXT("key.mouse.left") }, { EKeys::RightMouseButton, TEXT("key.mouse.right") },
	{ EKeys::MiddleMouseButton, TEXT("key.mouse.middle") }, { EKeys::ThumbMouseButton, TEXT("key.mouse.4") },
	{ EKeys::ThumbMouseButton2, TEXT("key.mouse.5") } // :347-351
};

// Q365b: MCMCInputNameForKey reversed — the Unreal key of the binding's current InputConstants name.
// Every name of InputConstants.Key.NAME_MAP (InputConstants.java:346-566), those without an Unreal key included.
bool MCBoundKeyKnown(const FString& KeyName)
{
	static const TSet<FString> Names = []
	{
		TArray<FString> A; FString(
			TEXT("key.keyboard.unknown key.mouse.left key.mouse.right key.mouse.middle key.mouse.4 key.mouse.5 key.mouse.6 key.mouse.7 key.mouse.8 key.keyboard.a ")
			TEXT("key.keyboard.b key.keyboard.c key.keyboard.d key.keyboard.e key.keyboard.f key.keyboard.g key.keyboard.h key.keyboard.i key.keyboard.j key.keyboard.k ")
			TEXT("key.keyboard.l key.keyboard.m key.keyboard.n key.keyboard.o key.keyboard.p key.keyboard.q key.keyboard.r key.keyboard.s key.keyboard.t key.keyboard.u ")
			TEXT("key.keyboard.v key.keyboard.w key.keyboard.x key.keyboard.y key.keyboard.z key.keyboard.1 key.keyboard.2 key.keyboard.3 key.keyboard.4 key.keyboard.5 ")
			TEXT("key.keyboard.6 key.keyboard.7 key.keyboard.8 key.keyboard.9 key.keyboard.0 key.keyboard.enter key.keyboard.escape key.keyboard.backspace ")
			TEXT("key.keyboard.tab key.keyboard.space key.keyboard.minus key.keyboard.equal key.keyboard.left.bracket key.keyboard.right.bracket key.keyboard.backslash ")
			TEXT("key.keyboard.world.2 key.keyboard.semicolon key.keyboard.apostrophe key.keyboard.grave.accent key.keyboard.comma key.keyboard.period ")
			TEXT("key.keyboard.slash key.keyboard.caps.lock key.keyboard.f1 key.keyboard.f2 key.keyboard.f3 key.keyboard.f4 key.keyboard.f5 key.keyboard.f6 ")
			TEXT("key.keyboard.f7 key.keyboard.f8 key.keyboard.f9 key.keyboard.f10 key.keyboard.f11 key.keyboard.f12 key.keyboard.print.screen key.keyboard.scroll.lock ")
			TEXT("key.keyboard.pause key.keyboard.insert key.keyboard.home key.keyboard.page.up key.keyboard.delete key.keyboard.end key.keyboard.page.down ")
			TEXT("key.keyboard.right key.keyboard.left key.keyboard.down key.keyboard.up key.keyboard.num.lock key.keyboard.keypad.divide key.keyboard.keypad.multiply ")
			TEXT("key.keyboard.keypad.subtract key.keyboard.keypad.add key.keyboard.keypad.enter key.keyboard.keypad.1 key.keyboard.keypad.2 key.keyboard.keypad.3 ")
			TEXT("key.keyboard.keypad.4 key.keyboard.keypad.5 key.keyboard.keypad.6 key.keyboard.keypad.7 key.keyboard.keypad.8 key.keyboard.keypad.9 ")
			TEXT("key.keyboard.keypad.0 key.keyboard.keypad.period key.keyboard.world.1 key.keyboard.application key.keyboard.power key.keyboard.keypad.equal ")
			TEXT("key.keyboard.f13 key.keyboard.f14 key.keyboard.f15 key.keyboard.f16 key.keyboard.f17 key.keyboard.f18 key.keyboard.f19 key.keyboard.f20 ")
			TEXT("key.keyboard.f21 key.keyboard.f22 key.keyboard.f23 key.keyboard.f24 key.keyboard.execute key.keyboard.help key.keyboard.menu key.keyboard.select ")
			TEXT("key.keyboard.stop key.keyboard.again key.keyboard.undo key.keyboard.cut key.keyboard.copy key.keyboard.paste key.keyboard.find key.keyboard.mute ")
			TEXT("key.keyboard.volume.up key.keyboard.volume.down key.keyboard.keypad.comma key.keyboard.keypad.equals.as400 key.keyboard.international1 ")
			TEXT("key.keyboard.international2 key.keyboard.international3 key.keyboard.international4 key.keyboard.international5 key.keyboard.international6 ")
			TEXT("key.keyboard.international7 key.keyboard.international8 key.keyboard.international9 key.keyboard.lang1 key.keyboard.lang2 key.keyboard.lang3 ")
			TEXT("key.keyboard.lang4 key.keyboard.lang5 key.keyboard.lang6 key.keyboard.lang7 key.keyboard.lang8 key.keyboard.lang9 key.keyboard.alternate.erase ")
			TEXT("key.keyboard.sys.req key.keyboard.cancel key.keyboard.clear key.keyboard.prior key.keyboard.enter2 key.keyboard.separator key.keyboard.out ")
			TEXT("key.keyboard.oper key.keyboard.clear.again key.keyboard.crsel key.keyboard.exsel key.keyboard.keypad.00 key.keyboard.keypad.000 ")
			TEXT("key.keyboard.thousands.separator key.keyboard.decimal.separator key.keyboard.currency.unit key.keyboard.currency.subunit ")
			TEXT("key.keyboard.keypad.left.parenthesis key.keyboard.keypad.right.parenthesis key.keyboard.keypad.left.brace key.keyboard.keypad.right.brace ")
			TEXT("key.keyboard.keypad.tab key.keyboard.keypad.backspace key.keyboard.keypad.a key.keyboard.keypad.b key.keyboard.keypad.c key.keyboard.keypad.d ")
			TEXT("key.keyboard.keypad.e key.keyboard.keypad.f key.keyboard.keypad.xor key.keyboard.keypad.power key.keyboard.keypad.percent key.keyboard.keypad.less ")
			TEXT("key.keyboard.keypad.greater key.keyboard.keypad.ampersand key.keyboard.keypad.double.ampersand key.keyboard.keypad.vertical.bar ")
			TEXT("key.keyboard.keypad.double.vertical.bar key.keyboard.keypad.colon key.keyboard.keypad.hash key.keyboard.keypad.space key.keyboard.keypad.at ")
			TEXT("key.keyboard.keypad.exclamation key.keyboard.keypad.memory.store key.keyboard.keypad.memory.recall key.keyboard.keypad.memory.clear ")
			TEXT("key.keyboard.keypad.memory.add key.keyboard.keypad.memory.subtract key.keyboard.keypad.memory.multiply key.keyboard.keypad.memory.divide ")
			TEXT("key.keyboard.keypad.plus.minus key.keyboard.keypad.clear key.keyboard.keypad.clear.entry key.keyboard.keypad.binary key.keyboard.keypad.octal ")
			TEXT("key.keyboard.keypad.decimal key.keyboard.keypad.hexadecimal key.keyboard.left.control key.keyboard.left.shift key.keyboard.left.alt ")
			TEXT("key.keyboard.left.win key.keyboard.right.control key.keyboard.right.shift key.keyboard.right.alt key.keyboard.right.win key.keyboard.mode ")
			TEXT("key.keyboard.sleep key.keyboard.wake key.keyboard.channel.up key.keyboard.channel.down key.keyboard.media.play key.keyboard.media.pause ")
			TEXT("key.keyboard.media.record key.keyboard.media.fast.forward key.keyboard.media.rewind key.keyboard.media.next.track key.keyboard.media.previous.track ")
			TEXT("key.keyboard.media.stop key.keyboard.media.eject key.keyboard.media.play.pause key.keyboard.media.select key.keyboard.ac.new key.keyboard.ac.open ")
			TEXT("key.keyboard.ac.close key.keyboard.ac.exit key.keyboard.ac.save key.keyboard.ac.print key.keyboard.ac.properties key.keyboard.ac.search ")
			TEXT("key.keyboard.ac.home key.keyboard.ac.back key.keyboard.ac.forward key.keyboard.ac.stop key.keyboard.ac.refresh key.keyboard.ac.bookmarks ")
			TEXT("key.keyboard.soft.left key.keyboard.soft.right key.keyboard.call key.keyboard.end.call ")).ParseIntoArray(A, TEXT(" ")); return TSet<FString>(A);
	}();
	if (Names.Contains(KeyName)) return true;
	for (const TCHAR* Type : { TEXT("key.keyboard."), TEXT("key.mouse.") }) if (KeyName.StartsWith(Type, ESearchCase::CaseSensitive) && KeyName.RightChop(FCString::Strlen(Type)).IsNumeric()) return true; // a type prefix and a number (:206-212)
	return false;
}

FKey MCBoundKey(const TCHAR* OptionName) // non-static: declared in MCOptions.h, used by MCActions/MCHudWidget/MCTutorial (Q365b)
{
	const FMCKeyMapping* Map = GMCOptions.FindKey(OptionName);
	if (!Map || Map->Key == TEXT("key.keyboard.unknown")) return EKeys::Invalid; // KeyMapping.isDown never matches unknown (KeyMapping.java:118-120)
	if (Map->Key.StartsWith(TEXT("key.keyboard.")))
	{
		const FString Letter = Map->Key.RightChop(13); // :355-380 letters, MCMCInputNameForKey generates them the same way
		if (Letter.Len() == 1 && FChar::IsAlpha(Letter[0])) return FKey(FName(*Letter.ToUpper()));
	}
	for (const FMCMCKeyNamePair& Pair : GMCMCKeyNamePairs) if (FCString::Strcmp(Pair.Name, *Map->Key) == 0) return Pair.Key; // Strcmp: raw pointer == would compare addresses
	return EKeys::Invalid; // unregistered name (e.g. f17+ :455-466 has no UE key) never matches, like KeyMapping.isDown
}

// Q238: FKey -> InputConstants key name (the compact form of MCInputNameFromKey, MCKeyBindsScreen.cpp:44-114;
// InputConstants.java:355-461). Empty string = no registered name (never matches a binding).
FString MCMCInputNameForKey(const FKey& Key) // non-static: MCMainMenu.cpp externs it for the menu-side global keys (Q362)
{
	const FString Name = Key.GetFName().ToString();
	if (Name.Len() == 1 && FChar::IsAlpha(Name[0])) return FString::Printf(TEXT("key.keyboard.%c"), FChar::ToLower(Name[0])); // letters, InputConstants.java:355-380
	static const TCHAR* Digits[] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"), TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
	for (int32 I = 0; I < 10; ++I) if (Name == Digits[I]) return FString::Printf(TEXT("key.keyboard.%d"), I); // digits, :381-390
	if (Name.StartsWith(TEXT("F")) && Name.Len() > 1) // F1..: "key.keyboard.f<n>" (:409-420,455-461)
	{
		FString Num = Name.Right(Name.Len() - 1);
		if (Num.IsNumeric()) return FString::Printf(TEXT("key.keyboard.f%s"), *Num);
	}
	struct FPair { const TCHAR* UE; const TCHAR* Name; };
	static const FPair Table[] = { // InputConstants.java:391-407
		{ TEXT("Escape"), TEXT("key.keyboard.escape") }, { TEXT("SpaceBar"), TEXT("key.keyboard.space") },
		{ TEXT("Tab"), TEXT("key.keyboard.tab") }, { TEXT("Hyphen"), TEXT("key.keyboard.minus") },
		{ TEXT("Equals"), TEXT("key.keyboard.equal") }, { TEXT("LeftBracket"), TEXT("key.keyboard.left.bracket") },
		{ TEXT("RightBracket"), TEXT("key.keyboard.right.bracket") }, { TEXT("Backslash"), TEXT("key.keyboard.backslash") },
		{ TEXT("Semicolon"), TEXT("key.keyboard.semicolon") }, { TEXT("Apostrophe"), TEXT("key.keyboard.apostrophe") },
		{ TEXT("Comma"), TEXT("key.keyboard.comma") }, { TEXT("Period"), TEXT("key.keyboard.period") },
		{ TEXT("Slash"), TEXT("key.keyboard.slash") }
	};
	for (const FPair& P : Table) if (Name == P.UE) return P.Name;
	for (const FMCMCKeyNamePair& Pair : GMCMCKeyNamePairs) if (Pair.Key == Key) return Pair.Name; // Q365b: arrows, keypad, modifiers, mouse buttons (InputConstants.java:347-351,408,424-454,559-565)
	return FString();
}

// Q238: does the pressed key match the option's current binding? KeyMapping.consumeClick source key
// (Minecraft.java:2021, :2058); "key.keyboard.unknown" binding never matches (KeyMapping.java isDown :118-120).
bool MCMCKeyMatchesOption(const FKey& Key, const TCHAR* OptionName) // non-static: MCMainMenu.cpp externs it for the menu-side global keys (Q362)
{
	const FMCKeyMapping* Map = GMCOptions.FindKey(OptionName);
	if (!Map || Map->Key == TEXT("key.keyboard.unknown")) return false;
	return MCMCInputNameForKey(Key) == Map->Key;
}

// Q238: Minecraft.getQuickActionsDialog :2115-2124 — the minecraft:quick_actions dialog tag
// (DialogTags.java:8-9): 0 ids -> nothing (:2118-2119), 1 id -> that holder (:2121), else the builtin
// minecraft:quick_actions registry entry (Dialogs.java:17, a dialog_list). Opened by
// player.connection.showDialog(holder, gui.screen()) (:2059) -> GMCGameScreens.ShowDialog.
static void MCQuickActionsShowDialog(UMCConnection* Conn)
{
	const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), TEXT("minecraft:quick_actions"));
	const TArray<TPair<FString, FNbtTag>>* Reg = Conn->Registries.Find(TEXT("minecraft:dialog"));
	if (!Ids || !Reg || Ids->Num() == 0) return; // :2116-2119: no registry / no tag / empty tag
	FMCMCServerDialog Dlg;
	bool bParsed = false;
	if (Ids->Num() == 1)
		bParsed = Reg->IsValidIndex((*Ids)[0]) && FMCDialog::ParseDialog((*Reg)[(*Ids)[0]].Value, Dlg, &Conn->Registries, MCHud_Text); // :2121 single holder
	else
		for (const TPair<FString, FNbtTag>& KV : *Reg)
			if (KV.Key == TEXT("minecraft:quick_actions")) { bParsed = FMCDialog::ParseDialog(KV.Value, Dlg, &Conn->Registries, MCHud_Text); break; } // :2121 Dialogs.QUICK_ACTIONS (Dialogs.java:17)
	if (bParsed) GMCGameScreens.ShowDialog(MoveTemp(Dlg)); // :2059
}

// Q283: toggleFullscreen (Minecraft.java:2439-2446) — flip options.fullscreen, save it, and the option
// callback (Options.java:595-600 window.setFullscreen) re-applies the window mode through MCApplyMcOptions.
void MCToggleFullscreen()
{
	const bool bFull = GMCOptions.Get(TEXT("fullscreen")) == 0.0; // :2440 !options.fullscreen().get()
	GMCOptions.Set(TEXT("fullscreen"), bFull ? 1.0 : 0.0);        // :2441 options.fullscreen().set(fullscreen)
	GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); // :2442 options.save()
	MCApplyMcOptions(); // :595-600 callback -> window mode; :2443-2445 VideoSettingsScreen.updateFullscreenButton reads GMCOptions live
}

// Q362: Screenshot.grab (Screenshot.java:29-35, :37-70) via handleGlobalKeyPress (Minecraft.java:2426-2428):
// Saved/Screenshots (Java: gameDirectory/screenshots, :44-45 picDir.mkdir), dated file name (:129
// Util.getFilenameFormattedDateTime, vanilla format yyyy-MM-dd_HH.mm.ss) with the collision suffix (:130-139:
// "" for count 1, "_" + count after), the composited frame including the GUI (MCHudShot, MCHudWidget.cpp:31-37),
// then the chat line. bCaptureCmd = controlDown (:2427, KeyboardHandler.java:493 hasControlDownWithQuirk) — the
// panorama variant needs SharedConstants.DEBUG_PANORAMA_SCREENSHOT (SharedConstants.java:88, a debug flag, off
// by default), so :30-32 is not ported. The failure line (:62-65) has no synchronous counterpart: UE writes the
// PNG on a later frame.
void MCScreenshotGrab(bool bCaptureCmd)
{
	FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots"); // :44
	IFileManager::Get().MakeDirectory(*Dir, true);                 // :45
	FString Name = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H.%M.%S")); // :129
	int32 Count = 1;                                               // :130
	FString Stem;
	while (true) // :132-139 collision loop
	{
		Stem = Dir / (Count == 1 ? Name : FString::Printf(TEXT("%s_%d"), *Name, Count)); // :133 name + (count == 1 ? "" : "_" + count)
		if (!FPaths::FileExists(Stem + TEXT(".png"))) break; // :134 !file.exists()
		Count++; // :138
	}
	FScreenshotRequest::RequestScreenshot(Stem + TEXT(".png"), true, false); // :53-57
	// :58-61 translatable("screenshot.success") with the file name as an UNDERLINE component
	FString Msg = MCLang(TEXT("screenshot.success"));
	const int32 S = Msg.Find(TEXT("%s"));
	FMCRichText T;
	if (S >= 0)
	{
		T = MCPlainText(Msg.Left(S));
		FMCTextRun Nm; Nm.Text = FPaths::GetCleanFilename(Stem) + TEXT(".png"); Nm.bUnderlined = true; // :58-59 file.getName() + ChatFormatting.UNDERLINE
		T.Add(Nm);
		T.Append(MCPlainText(Msg.Mid(S + 2)));
	}
	else T = MCPlainText(Msg);
	GMCHud.Chat.Add(T, FMCChat::System); // :33, :61 showDebugChat (Minecraft.java:3145-3146: a plain system line)
	(void)bCaptureCmd; // :2427 controlDown only selects the panorama variant, which needs the off-by-default debug flag (SharedConstants.java:88)
}

// Q362: toggleFriendsScreen (Minecraft.java:2448-2465) via handleGlobalKeyPress (:2434): the open overlay
// closes (:2451-2453 friends.onClose()); a screen that is not Title/Pause swallows the press (:2455-2457);
// otherwise the overlay opens (:2459 OnlineOptionsScreen.confirmFriendsListEnabled -> setScreen(new
// FriendsOverlayScreen(this, current)) — P stand-in: GMCMenuFriends directly, no account service,
// MCFriendsScreen.h). The demo/offline-dev gate (:2449) has no P counterpart; the input-captured gate
// (:2430-2432) is the chat/book/sign/typing check below. The menu stands in for the title screen.
void MCToggleFriendsKey()
{
	if (GMCMenuFriends.bOpen) { if (GMCMenuFriends.TypingNow() || GMCMenuFriends.CoversBackground()) return; if (GMCMenuFriends.OnClose) GMCMenuFriends.OnClose(); else GMCMenuFriends.bOpen = false; return; } // :2430-2432 isInputCaptured, :2451-2457 onClose; the pages over the list are other screens
	if (GMCChatOpen || GMCHud.bBookOpen || GMCHud.bSignOpen || GMCScr.Kind != MC_SCR_CLOSED) return; // :2430-2432 the current screen captures input
	if (GMCBootState == EMCBootState::Playing)
	{
		if (GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Pause) return; // :2455-2457 not Title/Pause -> false
	}
	else if (GMCMenuScreen != EMCMenuScreen::Title) return; // the menu's title page stands in for TitleScreen (:2455)
	// The menu overlay screens replace the title (Java: currentScreen != TitleScreen -> false, :2455-2457): the
	// flags stand in for "a screen other than Title is open" (MCMainMenu.h:111,150,153,159; MCErrorScreens.h:122-130).
	if (GMCMenuOptionsOpen || GMCMenuWarningOpen || GMCMenuCodeOfConductOpen || GMCMenuDisconnectOpen || GMCMenuOnboardingOpen
		|| GMCMenuSafeModeFailedOpen || GMCMenuErrorOpen || GMCMenuDatapackFailureOpen || GMCMenuOutOfMemoryOpen) return;
	GMCMenuFriends.OnClose = []() { GMCMenuFriends.bOpen = false; }; // FOS:212-214 onClose (as MCMainMenu.cpp:2375)
	GMCMenuFriends.Open(); // :2459 FOS:94-116 init + refreshLists
}

// Q238: the world activator key handler (bound IE_Pressed only, SetupInputComponent): runs from
// handleKeybinds, which only runs while no screen/overlay is open (Minecraft.java:1927-1929) — the
// same gate as the P keybind (:1619-1620). keySmoothCamera toggles options.smoothCamera (:2021-2023),
// keyQuickActions shows the quick actions dialog (:2058-2060).
void AMCUnrealPlayerController::MCWorldActivatorKey(FKey Key)
{
	if (GMCBootState != EMCBootState::Playing) return;
	// Q283: keyFullscreen (default F11, Options.java:680, key.fullscreen MCOptions.cpp:287) — handleGlobalKeyPress
	// runs before screen processing and regardless of the death screen (KeyboardHandler.java:491-493,
	// Minecraft.java:2423-2425); holding the debug modifier (F3 by default, MCOptions.cpp:296) suppresses it (:2421-2422).
	if (MCMCKeyMatchesOption(Key, TEXT("key.fullscreen")))
	{
		if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) MCToggleFullscreen();
		return;
	}
	// Q362: keyScreenshot (default f2, MCOptions.cpp:284) — handleGlobalKeyPress runs before the screen
	// processing and regardless of the death screen (Minecraft.java:2426-2428; the debug modifier suppresses
	// every global key while held, :2421-2422, same as the fullscreen block above).
	if (MCMCKeyMatchesOption(Key, TEXT("key.screenshot")))
	{
		if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) MCScreenshotGrab(IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)); // :2427 controlDown = hasControlDownWithQuirk (KeyboardHandler.java:493)
		return;
	}
	// Q362: keyFriends (default o, MCOptions.cpp:280) — :2434; the screen/input-captured gating lives in
	// MCToggleFriendsKey (toggleFriendsScreen :2448-2465), because Java checks it here, before handleKeybinds.
	if (MCMCKeyMatchesOption(Key, TEXT("key.friends")))
	{
		if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) MCToggleFriendsKey(); // :2421-2422 debug modifier held -> the global key does nothing
		return;
	}
	// Q364: Ctrl+B narrator cycle (KeyboardHandler.java:497-504) — press-only (:494), no focused edit box
	// (:495-496 hasNoEditboxFocused; P stand-in: the chat line is closed and no anvil/recipe-book search box is
	// focused), narrator active and options.narratorHotkey (MCOptions.cpp:172) on. B is no global key, so the
	// :491-493 outer gate never skips it. wasDisabled (:498) only feeds Screen.updateNarratorStatus (:502,
	// Screen.java:688-696 narration scheduling), which has no P counterpart outside the onboarding screen.
	if (Key == EKeys::B && (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl))
		&& GMCNarrator.IsActive() && GMCOptions.Get(TEXT("narratorHotkey")) != 0.0
		&& !GMCChatOpen && !(GMCScr.Kind != MC_SCR_CLOSED && (GMCScr.AnvilBox.bFocused || GMCScr.Book.SearchBox.bFocused)))
	{
		FMCOption* Narr = GMCOptions.Find(TEXT("narrator"));
		if (Narr)
		{
			Narr->Value = FMath::Fmod(Narr->Value + 1.0, 4.0); // :499 byId(id + 1) wraps mod 4 (NarratorStatus.java:19-21)
			GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); // :500 options.save()
			GMCNarrator.UpdateNarratorStatus((int32)Narr->Value); // Options.java:958 onSet callback -> updateNarratorStatus
		}
	}
	if (GMCDeathOpen) return;
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCChatOpen || GMCScr.Kind != MC_SCR_CLOSED
		|| GMCHud.bBookOpen || GMCHud.bSignOpen || GMCHud.bAdvOpen || GMCPauseSilent || MCPacks_OverlayUp()) return; // :1927-1929 overlay/screen gates; Q431 #11: handleKeybinds only runs with gui.screen() == null, the silent pause is a screen
	// Q239: a debug combo press consumes the click (KeyboardHandler.java:583-589) — while F3 is held,
	// keys bound to a debug combo (A/C/D/G/H/I/N/P/T/F4, handleDebugKeys :176-371) do not run the
	// world activators (keyQuickActions default g would otherwise open the dialog alongside F3+G).
	if (McKeyDown(MCDModifierKey(), TEXT("f3")))
	{
		// Q408: every key.debug.* option consumes the press (Java :583-589 didDebugAction ->
		// KeyMapping.set(key, false)), not just the ten hard-coded here — the list follows
		// MCOptions.cpp:297-325 like the binding list in SetupInputComponent. modifier/overlay/crash
		// have NO handleDebugKeys case (:176-371), so they never set didDebugAction and are skipped.
		for (const FMCKeyMapping& DMap : GMCOptions.Keys)
		{
			if (!DMap.Name.StartsWith(TEXT("key.debug."))) continue;
			if (DMap.Name == TEXT("key.debug.modifier") || DMap.Name == TEXT("key.debug.overlay") || DMap.Name == TEXT("key.debug.crash")) continue;
			if (MCMCKeyMatchesOption(Key, *DMap.Name)) return;
		}
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.smoothCamera"))) bMcSmoothCamera = !bMcSmoothCamera; // :2021-2023 (default unknown, Options.java:679)
	if (MCMCKeyMatchesOption(Key, TEXT("key.toggleSpectatorShaderEffects"))) MCToggleSpectatorPostEffect(); // :2027-2029 consumeClick -> toggleSpectatorPostEffect (default f4, Options.java:684)
	if (MCMCKeyMatchesOption(Key, TEXT("key.quickActions")) && Connection && Connection->IsInPlay()) MCQuickActionsShowDialog(Connection); // :2058-2060 (default g, Options.java:682)
}

// ---- Q239: F3 debug combos (KeyboardHandler.java handleDebugKeys :176-371, keyPress :459-596) ----

// KeyboardHandler.java :464-476 bookend, run on the F3/C edges and combo presses (Java runs it on
// every key event :467; only the modifier/crash key edges change the outcome here).
void AMCUnrealPlayerController::MCDebugCrashKeyEdge()
{
	const bool bModifierDown = McKeyDown(MCDModifierKey(), TEXT("f3")); // :465 debugModifierDown
	const bool bCrashDown = McKeyDown(MCBoundKey(TEXT("key.debug.crash")), TEXT("c")); // :466 debugCrash — Q408: the key follows key.debug.crash (MCOptions.cpp:307)
	// :464 modifierAndOverlayIsSame = keyDebugModifier.key == keyDebugOverlay.key (both F3 by default, MCOptions.cpp:296-297)
	const FMCKeyMapping* ModMap = GMCOptions.FindKey(TEXT("key.debug.modifier"));
	const FMCKeyMapping* OvlMap = GMCOptions.FindKey(TEXT("key.debug.overlay"));
	const bool bSame = ModMap && OvlMap && ModMap->Key == OvlMap->Key;
	if (GMCDebugCrashKeyTime > 0.0)
	{
		if (!bCrashDown || !bModifierDown) GMCDebugCrashKeyTime = -1.0; // :468-469 either key up -> the countdown stops
	}
	else if (bCrashDown && bModifierDown) // :470-476 both held -> start the 10s crash countdown
	{
		GMCDebugUsedAsModifier = bSame;         // :471 usedDebugKeyAsModifier = modifierAndOverlayIsSame
		GMCDebugCrashKeyTime = MCDNowMs();      // :473
		GMCDebugCrashKeyReportedTime = MCDNowMs(); // :474
		GMCDebugCrashKeyReportedCount = 0;      // :475
	}
}

// Q239: F3 press — only the bookend (:464-476); the overlay toggle happens on release (:546-551).
void AMCUnrealPlayerController::MCF3PressKey() { MCDebugCrashKeyEdge(); }

// Q239: F3 release — screen routing first (:510-519), then the overlay toggle (:546-551).
void AMCUnrealPlayerController::MCF3ReleaseKey()
{
	MCDebugCrashKeyEdge(); // F3 is up now, so a running countdown cancels (:468-469)
	if (GMCGameModeSwitcher.bOpen && Connection)
	{
		// :513-519 screen.keyReleased -> GameModeSwitcherScreen.keyReleased :138-146: switch to the
		// hovered mode, setScreen(null), consumed; usedDebugKeyAsModifier = false (:515).
		GMCGameModeSwitcher.CloseAndSwitch(Connection, Connection->JoinGameGameType);
		GMCDebugUsedAsModifier = false;
		return;
	}
	// :546-551: toggle the debug overlay unless a debug combo used the modifier as one (:547-548).
	// The gate needs modifierAndOverlayIsSame (:464, both F3 by default); Q408 binds the modifier
	// key's release here, so matches(key) is trivially true.
	const FMCKeyMapping* ModMap = GMCOptions.FindKey(TEXT("key.debug.modifier"));
	const FMCKeyMapping* OvlMap = GMCOptions.FindKey(TEXT("key.debug.overlay"));
	if (ModMap && OvlMap && ModMap->Key == OvlMap->Key)
	{
		if (GMCDebugUsedAsModifier) { GMCDebugUsedAsModifier = false; return; }
		MCF3ToggleKey();
	}
}

// Q362: one VersionCommand.dumpVersion line (VersionCommand.java:31-42) — a translatable with its %s
// argument(s) filled in order, sent through showDebugChat as a plain system chat line
// (Minecraft.java:3145-3146), no debug prefix.
static void MCDVersionDumpLine(const TCHAR* Key, const TArray<FString>& Args)
{
	FString Msg = MCLang(Key);
	for (const FString& A : Args)
	{
		const int32 S = Msg.Find(TEXT("%s"));
		if (S == INDEX_NONE) break;
		Msg = Msg.Left(S) + A + Msg.Mid(S + 2);
	}
	GMCHud.Chat.Add(MCPlainText(Msg), FMCChat::System);
}

// Q375: KeyMapping.getTranslatedKeyMessage (KeyboardHandler.java:312-313) — the lang message of the
// mapping's key name. The lang table has no single-letter key.keyboard.<c> entries (only named keys,
// key.keyboard.f3 at MCLang.generated.h:5232) and MCLang returns the key itself when missing
// (MCTooltip.h:26-28), so a letter falls back to the uppercased name (key.keyboard.l -> "L").
static FString MCDKeyMessage(const FMCKeyMapping* Map)
{
	if (!Map) return FString();
	const FString S = MCLang(*Map->Key);
	if (S != Map->Key) return S;
	FString Name = Map->Key;
	Name.RemoveFromStart(TEXT("key.keyboard."));
	Name.ToUpperInline();
	return Name;
}

// Q375: F3+L profiling recorder (KeyboardHandler.java:308-318 -> Minecraft.debugClientMetricsStart
// :1594-1650). Java records for 10 seconds (the start-message argument, :312) and archives a zip
// (archiveProfilingReport :1677-1679, "%s-%s-%s" datetime-levelName-version); P writes the frame
// times as text into Saved/debug/profiling and reports the path in debug.profiling.stop (:1614-1619).
static bool GMCDebugProfilingRecording = false;
static double GMCDebugProfilingStartSec = 0.0, GMCDebugProfilingLastSec = 0.0;
static TArray<int64> GMCDebugProfilingFrames;
static bool GMCDebugProfilingTickerAdded = false;

static void MCDProfilingFinish() // debugClientMetricsStop (:1652-1657) -> metricsRecorder.end() (:1614-1619 onFinished)
{
	GMCDebugProfilingRecording = false; // :1652-1653 recording = false
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("debug/profiling"); // Saved/debug/profiling
	IFileManager::Get().MakeDirectory(*Dir, true);
	// Name follows archiveProfilingReport :1677 String.format("%s-%s-%s", getFilenameFormattedDateTime(),
	// levelName, version.id()); the levelName stand-in is the default world name "world" (MCMainMenu.h:70)
	// and the version matches the F3+V dump (:2783); Java zips (:1678-1679), P writes one text file.
	const FString Name = FString::Printf(TEXT("%s-%s-%s.txt"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H.%M.%S")), TEXT("world"), MC_VERSION_NAME);
	const FString Path = Dir / Name;
	FString Out; // one frame time per line, nanoseconds (frameDuration, Minecraft.java:1458-1466)
	for (const int64 Ns : GMCDebugProfilingFrames) Out += FString::Printf(TEXT("%lld\n"), Ns);
	FFileHelper::SaveStringToFile(Out, *Path);
	// :1618 debug.profiling.stop with the path as an UNDERLINE component (:1615-1616; the OpenFile click
	// (:1617) has no P chat counterpart). :1600-1613 commands.debug.stopped needs a tick count P has no
	// source for (Java metricsRecorder.ticks), so only the stop line is sent.
	FString Msg = MCLang(TEXT("debug.profiling.stop"));
	FMCRichText T;
	const int32 S = Msg.Find(TEXT("%s"));
	if (S >= 0)
	{
		T = MCPlainText(Msg.Left(S));
		FMCTextRun Pc; Pc.Text = Path; Pc.bUnderlined = true;
		T.Add(Pc);
		T.Append(MCPlainText(Msg.Mid(S + 2)));
	}
	else T = MCPlainText(Msg);
	GMCHud.Chat.Add(T, FMCChat::System); // debugFeedbackComponent -> showDebugChat (Minecraft.java:3145-3146)
}

static void MCDProfilingEnsureTicker() // :1638-1648 ActiveMetricsRecorder.createStarted — sample per frame while recording
{
	if (GMCDebugProfilingTickerAdded) return;
	GMCDebugProfilingTickerAdded = true;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
	{
		if (!GMCDebugProfilingRecording) return true;
		const double Now = FPlatformTime::Seconds();
		GMCDebugProfilingFrames.Add((int64)((Now - GMCDebugProfilingLastSec) * 1000000000.0)); // frameDuration (Minecraft.java:1458-1466)
		GMCDebugProfilingLastSec = Now;
		if (Now - GMCDebugProfilingStartSec >= 10.0) MCDProfilingFinish(); // the 10 seconds of the start message (KeyboardHandler.java:312)
		return true;
	}));
}

// Q239: the F3 combo dispatcher — handleDebugKeys :176-371, run from keyPress :563-564 while the
// debug modifier (F3) is down. didDebugAction suppresses the KeyMapping click (:583-589).
void AMCUnrealPlayerController::MCDebugComboKey(FKey Key)
{
	MCDebugCrashKeyEdge(); // :467-476 bookend runs on every key event
	if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) return; // :465 debugModifierDown
	// :510-529 screen routing runs before handleDebugKeys: chat / in-bed chat / book / sign consume the
	// press (the letter is typed into the input, Screen.keyPressed true), so no debug combo fires.
	if (GMCChatOpen || GMCHud.bBookOpen || GMCHud.bSignOpen || GMCGameScreens.Kind == FMCGameScreens::EKind::InBed) return;
	const FMCKeyMapping* ModMap = GMCOptions.FindKey(TEXT("key.debug.modifier"));
	const FMCKeyMapping* OvlMap = GMCOptions.FindKey(TEXT("key.debug.overlay"));
	const bool bSame = ModMap && OvlMap && ModMap->Key == OvlMap->Key; // :464 modifierAndOverlayIsSame (both F3 by default)
	if (GMCDebugCrashKeyTime > 0.0 && GMCDebugCrashKeyTime < MCDNowMs() - 100.0) { if (bSame) GMCDebugUsedAsModifier = true; return; } // :177-179 the crash gate swallows the combo; :573-574 OR only when the modifier and overlay keys are the same
	// SharedConstants.DEBUG_HOTKEYS (:181-183) defaults false; DEBUG_FEATURE_COUNT (:185-194) not ported.
	bool bDid = false;
	const bool bInPlay = Connection && Connection->IsInPlay();   // player != null
	const bool bReduced = GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0.0; // Minecraft.showOnlyReducedInfo (Minecraft.java:2891-2893): server flag OR the option
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.reloadChunk"))) // F3+A :198-202
	{
		// levelExtractor.allChanged() — P stand-in: a same-state SetBlockState per loaded chunk bumps
		// the chunk version and enqueues the full remesh (MCWorldManager.cpp:326-361).
		if (UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr)
			for (const int64 K : WM->ChunkKeys())
			{
				const int32 CX = (int32)(K >> 32), CZ = (int32)(K & 0xFFFFFFFF); // UMCWorldManager::ChunkKey (MCWorldManager.h:44)
				const int32 WX = CX * 16 + 8, WZ = CZ * 16 + 8, WY = FMath::FloorToInt32(McY);
				if (Connection) WM->SetBlockState(WX, WY, WZ, Connection->GetBlockStateAt(WX, WY, WZ));
			}
		MCDDebugFeedbackTranslated(TEXT("debug.reload_chunks.message")); // :200
		bDid = true; // :201
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.clearChat"))) // F3+D :210-213 — NO message
	{
		GMCHud.Chat.Reset(); // :211 chat.clearMessages(false)
		bDid = true; // :212
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.showChunkBorders")) && bInPlay && !bReduced) // F3+G :215-219
	{
		GMCChunkBordersOn = !GMCChunkBordersOn; // :216 toggleStatus(CHUNK_BORDERS), drives MCChunkBorders_Draw every frame (MCUnrealPlayerController.cpp Tick)
		MCDDebugFeedbackTranslated(GMCChunkBordersOn ? TEXT("debug.chunk_boundaries.on") : TEXT("debug.chunk_boundaries.off")); // :217
		bDid = true; // :218
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.showAdvancedTooltips"))) // F3+H :221-226
	{
		const bool bNew = GMCOptions.Get(TEXT("advancedItemTooltips")) <= 0.0; // :222 flip
		GMCOptions.Set(TEXT("advancedItemTooltips"), bNew ? 1.0 : 0.0);
		MCDDebugFeedbackTranslated(bNew ? TEXT("debug.advanced_tooltips.on") : TEXT("debug.advanced_tooltips.off")); // :223 message per NEW value
		GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); // :224 options.save()
		bDid = true; // :225
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.copyRecreateCommand"))) // F3+I :228-234
	{
		if (bInPlay && !bReduced) // :229 player != null && !showOnlyReducedInfo
		{
			const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift); // :230 event.hasShiftDown()
			MCCopyRecreateCommand(*Connection, Connection->IsGameMaster(), !bShift, this); // addNbt = COMMANDS_GAMEMASTER, pullFromServer = !shift
		}
		bDid = true; // :233 unconditional
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.dumpVersion"))) // F3+V :337-341 (key.debug.dumpVersion = v, MCOptions.cpp:318)
	{
		MCDDebugFeedbackTranslated(TEXT("debug.version.header")); // :338 debugFeedbackTranslated("debug.version.header")
		MCDVersionDumpLine(TEXT("commands.version.id"), { MC_VERSION_NAME });                  // :339 version.id() — the P version name (MCHudWidget.cpp:43)
		MCDVersionDumpLine(TEXT("commands.version.name"), { MC_VERSION_NAME });                 // :340 version.name()
		MCDVersionDumpLine(TEXT("commands.version.data"), { FString::FromInt(MC264::DataVersion) });                 // :341 dataVersion().version() (SharedConstants.java:16 WORLD_VERSION)
		MCDVersionDumpLine(TEXT("commands.version.series"), { TEXT("main") });               // :342 dataVersion().series() (SharedConstants.java:18 SERIES)
		MCDVersionDumpLine(TEXT("commands.version.protocol"), { FString::FromInt(MC264::ProtocolVersion), FString::Printf(TEXT("0x%x"), MC264::ProtocolVersion) }); // :343 protocolVersion (SharedConstants.java:20, SNAPSHOT false :14) + "0x" + Integer.toHexString (778 = 0x30a)
		MCDVersionDumpLine(TEXT("commands.version.build_time"), { FString::Printf(TEXT("%s %s"), TEXT(__DATE__), TEXT(__TIME__)) }); // :344 buildTime — no build date in the source tree; the UE compile stamp stands in
		MCDVersionDumpLine(TEXT("commands.version.pack.resource"), { TEXT("104.0") });       // :345 packVersion(CLIENT_RESOURCES) (SharedConstants.java:27-29)
		MCDVersionDumpLine(TEXT("commands.version.pack.data"), { TEXT("129.0") });           // :346 packVersion(SERVER_DATA) (:31-33)
		MCDVersionDumpLine(TEXT("commands.version.stable.yes"), {});                         // :347 version.stable() ? STABLE : UNSTABLE — SNAPSHOT false (SharedConstants.java:14, VersionCommand.java:15-16)
		bDid = true; // :340 debugAction
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.spectate"))) // F3+N :236-247
	{
		if (!bInPlay || !Connection->IsGameMaster()) MCDDebugFeedbackTranslated(TEXT("debug.creative_spectator.error")); // :237-238 player == null || !PERMISSION_CHECK (GameModeCommand.java:19)
		else if (!GMCPlayer.bSpectator) // :239-240 -> ServerboundChangeGameModePacket(SPECTATOR)
		{
			FMCWriter W; W.WriteVarInt(3); Connection->SendPlayPacket(0x05, W.Data); // GameType.SPECTATOR id 3 (GameType.java:18-25), packet id 0x05 (GameProtocols.java:63-68)
		}
		else // :241-243 firstNonNull(getPreviousPlayerMode(), CREATIVE)
		{
			FMCWriter W; W.WriteVarInt(McPrevGameMode >= 0 ? McPrevGameMode : 1); Connection->SendPlayPacket(0x05, W.Data);
		}
		bDid = true; // :246
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.switchGameMode"))) // F4 :249-257
	{
		if (GMCGameModeSwitcher.bOpen)
		{
			// GameModeSwitcherScreen.keyPressed :127-135 — F4 cycles the hover while the screen is open.
			// The screen consumes the press (:522-529 early return), so handleDebugKeys never runs and
			// usedDebugKeyAsModifier stays untouched (:573-574) — no bDid here.
			GMCGameModeSwitcher.bSetFirstMousePos = false; // :129
			GMCGameModeSwitcher.Hovered = GMCGameModeSwitcher.Next(); // :130 getNext :187-194
		}
		else if (bInPlay && GMCGameScreens.Kind == FMCGameScreens::EKind::None && !GMCChatOpen && GMCScr.Kind == MC_SCR_CLOSED
			&& !GMCHud.bBookOpen && !GMCHud.bSignOpen && !GMCHud.bAdvOpen) // :249 level != null && gui.screen() == null
		{
			if (Connection->IsGameMaster()) // :250 canSwitchGameMode + PERMISSION_CHECK
			{
				GMCGameModeSwitcher.Open(Connection->JoinGameGameType, McPrevGameMode); // :251
				MCTryCreateGameModeSwitcherWidget(TWeakObjectPtr<AMCUnrealPlayerController>(this), 0);
			}
			else MCDDebugFeedbackTranslated(TEXT("debug.gamemodes.error")); // :253
			bDid = true; // :256
		}
	}
	// Q: no case in handleDebugKeys — F3+Q falls through (:583-589) to the plain Q drop (MCDropKey).
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.focusPause"))) // F3+P :283-288 — save BEFORE the message (order differs from H)
	{
		const bool bNew = GMCOptions.Get(TEXT("pauseOnLostFocus")) <= 0.0; // :284 flip
		GMCOptions.Set(TEXT("pauseOnLostFocus"), bNew ? 1.0 : 0.0);
		GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); // :285
		MCDDebugFeedbackTranslated(bNew ? TEXT("debug.pause_focus.on") : TEXT("debug.pause_focus.off")); // :286
		bDid = true; // :287
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.dumpDynamicTextures"))) // Q375: F3+S :290-300 (keyDebugDumpDynamicTextures = s, MCOptions.cpp:314)
	{
		// :291-292 TextureUtil.getDebugTexturePath (TextureUtil.java:117-119): gameDirectory/screenshots/debug;
		// P screenshots live under Saved (MCScreenshotGrab :2541).
		const FString DumpDir = FPaths::ProjectSavedDir() / TEXT("Screenshots/debug");
		IFileManager::Get().MakeDirectory(*DumpDir, true); // :293 dumpTextures createDirectories (TextureManager.java:99-100)
		auto SaveDumpPng = [&DumpDir](const TCHAR* PngName, const uint8* Bgra, int32 W, int32 H) // one picture per texture (image.writeToFile, Screenshot.java:53)
		{
			TArray<uint8> Png;
			if (MCEncodeBGRAtoPNG(Bgra, W, H, Png)) FFileHelper::SaveArrayToFile(Png, *(DumpDir / PngName));
		};
		// :293 textureManager.dumpTextures — the block atlas mcatlas, 512x4096 BGRA top-down
		// (GMCAtlas::GAtlasWidth/GAtlasHeight, MCAtlas.generated.h:19-20); empty until the atlas packs (MCTextureUtil.cpp:398).
		if (const TArray<uint8>& Atlas = MCAtlasPixels(); Atlas.Num() >= (int32)(MCAtlas().W * MCAtlas().H * 4)) SaveDumpPng(TEXT("mcatlas.png"), Atlas.GetData(), MCAtlas().W, MCAtlas().H);
		// atlasManager.dumpAllSprites (:294) — the item sprite sheet the icon pipeline uses (mcitemsprites,
		// MCItemIcon.cpp:55); the baked sheet IS the texture file (MCScreenWidget.cpp:247), so its bytes are the dump.
		{
			TArray<uint8> ItemsPng;
			if (FFileHelper::LoadFileToArray(ItemsPng, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcitems.png"))))
				FFileHelper::SaveArrayToFile(ItemsPng, *(DumpDir / TEXT("mcitemsprites.png")));
		}
		// The lightmap texture (Lightmap.java:23 TEXTURE_SIZE 16): x = block light, y = sky light
		// (MCEnvTexture.cpp:34 GTexels[S*W+B]); same FMCEnvironment::Lightmap the renderer bakes with (MCEnvironment.h:48).
		{
			const FMCEnvironment& Env = FMCEnvironment::Get();
			const float LmNV = Env.NightVisionScale(); // MCEnvTexture.cpp:33
			uint8 LmPixels[16 * 16 * 4];
			for (int32 LmSky = 0; LmSky < 16; ++LmSky) for (int32 LmBlock = 0; LmBlock < 16; ++LmBlock)
			{
				const FVector3f LmC = Env.Lightmap(LmBlock, LmSky, LmNV); // core/lightmap.fsh (MCEnvironment.cpp:238-257), bytes / 255 (MCEnvironment.h:47)
				uint8* LmO = &LmPixels[(LmSky * 16 + LmBlock) * 4]; // FColor byte order B,G,R,A (MCEncodeBGRAtoPNG, MCTextureUtil.h:56)
				LmO[0] = (uint8)FMath::Clamp((int32)(FMath::Max(0.0f, LmC.Z) * 255.0f), 0, 255);
				LmO[1] = (uint8)FMath::Clamp((int32)(FMath::Max(0.0f, LmC.Y) * 255.0f), 0, 255);
				LmO[2] = (uint8)FMath::Clamp((int32)(FMath::Max(0.0f, LmC.X) * 255.0f), 0, 255);
				LmO[3] = 255;
			}
			SaveDumpPng(TEXT("lightmap.png"), LmPixels, 16, 16);
		}
		// The maps (MapTextureManager's dynamic textures). GMCMaps is file-static (MCMapStore.cpp:6) and not
		// enumerable, so the id space is scanned; MCMap_Pixels is 128x128 row-major x + y*128 (MCMapStore.h:41-42).
		for (int32 DumpMapId = 0; DumpMapId < 65536; ++DumpMapId)
			if (const FMCMap* DumpMap = MCMap_Find(DumpMapId))
			{
				TArray<FColor> DumpMapPx;
				MCMap_Pixels(*DumpMap, DumpMapPx);
				SaveDumpPng(*FString::Printf(TEXT("map-%d.png"), DumpMapId), (const uint8*)DumpMapPx.GetData(), 128, 128);
			}
		// :295-298 debug.dump_dynamic_textures with the relativized path as an UNDERLINE component
		// :296
		const FString DumpMsg = MCLang(TEXT("debug.dump_dynamic_textures"));
		FMCRichText DumpT;
		const int32 DumpS = DumpMsg.Find(TEXT("%s"));
		if (DumpS >= 0)
		{
			DumpT = MCPlainText(DumpMsg.Left(DumpS));
			FMCTextRun DumpRun; DumpRun.Text = FString(TEXT("Screenshots/debug")); DumpRun.bUnderlined = true;
			DumpT.Add(DumpRun);
			DumpT.Append(MCPlainText(DumpMsg.Mid(DumpS + 2)));
		}
		else DumpT = MCPlainText(DumpMsg);
		GMCHud.Chat.Add(DumpT, FMCChat::System); // :298 debugFeedbackComponent -> showDebugChat (Minecraft.java:3145-3146)
		bDid = true; // :299
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.reloadResourcePacks"))) // F3+T :302-306
	{
		MCDDebugFeedbackTranslated(TEXT("debug.reload_resourcepacks.message")); // :303 message FIRST
		MCPacks_Reload(); // :304 minecraft.reloadResourcePacks(), behind the loading overlay
		bDid = true; // :305
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.profiling"))) // Q375: F3+L :308-318 (keyDebugProfiling = l, MCOptions.cpp:316)
	{
		if (GMCDebugProfilingRecording) MCDProfilingFinish(); // :309 debugClientMetricsStart returns false while recording (:1595-1598): stop, no start message
		else // :310-314 start: debugClientMetricsStart -> ActiveMetricsRecorder (:1638-1648), then the start line
		{
			GMCDebugProfilingRecording = true;
			GMCDebugProfilingStartSec = GMCDebugProfilingLastSec = FPlatformTime::Seconds();
			GMCDebugProfilingFrames.Reset();
			MCDProfilingEnsureTicker();
			// :310-314 debug.profiling.start with {10, keyDebugModifier msg, keyDebugProfiling msg}
			MCDVersionDumpLine(TEXT("debug.profiling.start"), { TEXT("10"), MCDKeyMessage(GMCOptions.FindKey(TEXT("key.debug.modifier"))), MCDKeyMessage(GMCOptions.FindKey(TEXT("key.debug.profiling"))) });
		}
		bDid = true; // :317 unconditional
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.copyLocation")) && bInPlay && !bReduced) // F3+C :320-335 (the crash countdown runs from the bookend independently)
	{
		MCDDebugFeedbackTranslated(TEXT("debug.copy_location.message")); // :321 message first
		FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("/execute in %s run tp @s %.2f %.2f %.2f %.2f %.2f"),
			*FMCEnvironment::Get().DimensionType(), McX, McY, McZ, McYaw, McPitch)); // :322-333 setClipboard
		bDid = true; // :334
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.profilingChart"))) // F3+1 :343-346 — no message, only the toggle
	{
		MCDChart_ToggleProfiler(); // :344 toggleProfilerChart (DebugScreenOverlay.java:436-441)
		bDid = true; // :345
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.fpsCharts"))) // F3+2 :348-351
	{
		MCDChart_ToggleFps(); // :349 toggleFpsCharts (DebugScreenOverlay.java:419-425)
		bDid = true; // :350
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.networkCharts"))) // F3+3 :353-356
	{
		MCDChart_ToggleNetwork(); // :354 toggleNetworkCharts (DebugScreenOverlay.java:411-417)
		bDid = true; // :355
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.lightmapTexture"))) // Q375: F3+4 :358-361 (keyDebugLightmapTexture = 4, MCOptions.cpp:322) — NO chat message
	{
		// toggleLightmapTexture (DebugScreenOverlay.java:427-434). showLightmapTexture (:407-409) =
		// debugEntries.isCurrentlyEnabled (DebugScreenEntryList.java:96-98, rebuilt :155-166: ALWAYS_ON, or
		// the overlay visible with IN_OVERLAY); the entry is NEVER by default (not in the DEFAULT profile,
		// MCDebugOptionsScreen.cpp:121-132).
		const int32 LmStatus = GMCDebugEntries.GetStatus(TEXT("lightmap_texture"));
		const bool bShowLm = LmStatus == MCDEStatusAlwaysOn || (GMCF3Open && LmStatus == MCDEStatusInOverlay); // :407-409 + DebugScreenEntryList.java:160
		const bool bEnable = !bShowLm; // :429
		GMCDebugEntries.SetStatus(TEXT("lightmap_texture"), bEnable ? MCDEStatusInOverlay : MCDEStatusNever); // :430 (setStatus rebuilds + saves the profile, DebugScreenEntryList.java:100-105)
		if (bEnable) GMCF3Open = true; // :431-433 setOverlayVisible(true) — GMCF3Open mirrors debugEntries.isOverlayVisible (MCChat.cpp:35)
		bDid = true; // :360
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.improvedTransparency"))) // F3+X :363-368 (keyDebugSwitchTranslucencyMode = x, MCOptions.cpp:323)
	{
		const bool bNew = GMCOptions.Get(TEXT("improvedTransparency")) <= 0.0; // :364 flip (MCOptions.cpp:96, default false)
		GMCOptions.Set(TEXT("improvedTransparency"), bNew ? 1.0 : 0.0);
		GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); // :365 options.save() — save BEFORE the message, as in Java
		MCDDebugFeedbackTranslated(bNew ? TEXT("debug.improvedTransparency.on") : TEXT("debug.improvedTransparency.off")); // :366 message per NEW value
		bDid = true; // :367
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.debugOptions"))) // F6 :259-271 — the debug options screen (options.keyDebugDebugOptions, Options.java:715)
	{
		if (GMCGameScreens.Kind == FMCGameScreens::EKind::DebugOptions) GMCGameScreens.Close();            // :260-261 the screen is open -> onClose (Screen.java:214-216); Close clears bOpen
		else                                                                                              // :262-268 canInterruptScreen -> close the current one
		{
			if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) GMCGameScreens.Close();               // :263-265 close current screen if any
			GMCGameScreens.Open(FMCGameScreens::EKind::DebugOptions);
		}
		bDid = true; // :270
	}
	if (MCMCKeyMatchesOption(Key, TEXT("key.debug.environmentAttributeOptions")) && !bReduced) // F3+5 :273-281 — the environment attribute screen (options.keyDebugEnvironmentAttributeOptions, Options.java:733-735; P's binding MCOptions.cpp:325). :273 also gates canUseRestrictedDebugFeatures, which P defaults true (MCDebugOptionsScreen.h:21-22)
	{
		if (GMCGameScreens.Kind == FMCGameScreens::EKind::EnvAttributes)                                   // :274-275 the screen is open -> onClose -> setScreen(parent) (DEAOSS:59-61)
		{
			const FMCGameScreens::EKind Parent = GMCGameScreens.EnvAttrPrevKind; // the screen the press opened it over (:277)
			GMCGameScreens.Close();
			if (Parent != FMCGameScreens::EKind::None) GMCGameScreens.Open(Parent);
		}
		else                                                                                               // :276-278 canInterruptScreen -> :277
		{
			GMCGameScreens.EnvAttrPrevKind = GMCGameScreens.Kind;
			GMCGameScreens.Open(FMCGameScreens::EKind::EnvAttributes);                                     // Open -> GMCEnvAttributeScreen.Open (MCGameScreens.cpp:133)
		}
		bDid = true; // :280
	}
	if (bDid) McDebugKeyFrame = GFrameCounter; // :584-586 a key that did a debug action is not clicked as a game key
	if (bDid && bSame) GMCDebugUsedAsModifier = true; // :573-575 if (modifierAndOverlayIsSame) usedDebugKeyAsModifier |= didDebugAction
}

// Q54 F5: Minecraft.handleKeybinds :2013-2018 — cycle the camera type; when the first-person
// boundary is crossed, re-check the spectated entity post effect.
void AMCUnrealPlayerController::MCTogglePerspective()
{
	if (GMCBootState == EMCBootState::Playing && (GMCChatOpen || McScreenAny() || GMCScr.Kind != MC_SCR_CLOSED || GMCDeathOpen || MCPacks_OverlayUp())) // Minecraft.java:1927-1929: handleKeybinds runs only while no screen is open
	{
		if (GMCOptions.Get(TEXT("perspectiveWhileTyping")) == 0.0 || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected || GMCDeathOpen || MCPacks_OverlayUp()) return; const FMCKeyMapping* K = GMCOptions.FindKey(TEXT("key.togglePerspective")); // our own option: also in the chat, but never with a key that types something
		if (!K || !K->Key.StartsWith(TEXT("key.keyboard.f")) || !FChar::IsDigit(K->Key.Len() > 14 ? K->Key[14] : TEXT('x'))) return;
	}
	const bool PrevFirst = (McCameraType == 0); // CameraType.java:4-6 FIRST_PERSON is ordinal 0
	McCameraType = (McCameraType + 1) % 3;      // CameraType.cycle() :25-27 (ordinal + 1) % VALUES.length
	GMCameraType = McCameraType;                // HUD crosshair gate mirror (Hud.java:434 isFirstPerson)
	if (PrevFirst != (McCameraType == 0))       // Minecraft.java:2016-2017: the boundary crossing re-checks
	{
		// :2016-2017 checkEntityPostEffect(isFirstPerson() ? game.getCameraEntity() : null); the player
		// record itself (CameraEntityId 0 or the own id) lands in the default case -> clear (:236-238).
		const TCHAR* F5CamType = nullptr;
		if (McCameraType == 0 && Connection && GMCPlayer.CameraEntityId != 0)
		{
			const FMCEntityRecord* F5Ent = GMCPlayer.CameraEntityId == Connection->JoinGamePlayerId
				? &Connection->Self : Connection->EntityStore.Find(GMCPlayer.CameraEntityId);
			if (F5Ent) F5CamType = *F5Ent->TypeName;
		}
		MCCheckEntityPostEffect(F5CamType);
	}
	UE_LOG(LogMCUnreal, Log, TEXT("CAMERA type %d"), McCameraType);
}

// GameRenderer.toggleSpectatorPostEffect :221-223: flip the active flag (the F4 key, Minecraft.java:2027-2029).
void AMCUnrealPlayerController::MCToggleSpectatorPostEffect()
{
	bMcSpectatedPostEffectActive = !bMcSpectatedPostEffectActive; // :222 spectatedEntityEffectActive = !spectatedEntityEffectActive
}

// GameRenderer.checkEntityPostEffect :225-240: switch on the camera entity — Creeper -> "creeper"
// (:227-229), Spider -> "spider" (:230-232), Enderman -> "invert" (:233-235); null or any other
// entity lands in the default -> clearSpectatedEntityPostEffect :216-219 (null id, inactive).
void AMCUnrealPlayerController::MCCheckEntityPostEffect(const TCHAR* CamTypeName)
{
	if (!CamTypeName) { McSpectatedPostEffect.Empty(); bMcSpectatedPostEffectActive = false; return; } // :216-219
	// setSpectatedEntityPostEffect :242-245: id = the shader id, active = true. EndsWith matches the
	// Spider case for cave spiders too (instanceof Spider), like the :2796 TypeName pattern.
	if (FString(CamTypeName).EndsWith(TEXT("creeper"))) { McSpectatedPostEffect = TEXT("creeper"); bMcSpectatedPostEffectActive = true; }
	else if (FString(CamTypeName).EndsWith(TEXT("spider"))) { McSpectatedPostEffect = TEXT("spider"); bMcSpectatedPostEffectActive = true; }
	else if (FString(CamTypeName).EndsWith(TEXT("enderman"))) { McSpectatedPostEffect = TEXT("invert"); bMcSpectatedPostEffectActive = true; }
	else { McSpectatedPostEffect.Empty(); bMcSpectatedPostEffectActive = false; } // default :236-238
}

// The spectator post effect rides an unbound APostProcessVolume whose single blendable is the runtime
// MCPostEffects material (Q317): MD_PostProcess after tonemapping on PostProcessInput0, with the "Effect"
// scalar picking creeper / spider / invert — the exact port of post_effect/{creeper,spider,invert}.json
// and the shaders/post programs they name (client assets, MCPostEffects.cpp).
static TWeakObjectPtr<APostProcessVolume> GSMCSpectatorPostVolume;
static TWeakObjectPtr<UMaterialInstanceDynamic> GMCSPeBlendable; // the rooted instance carrying the Effect scalar

// GameRenderer.update :423-431: requestedPostEffects = end_of_frame (:424) + the player's
// server-sent active list (:425-427, CCPLI.handlePostEffects :203-210 -> LocalPlayer :1292-1295)
// + the spectated entity effect when active (:429-431). The volume carries one blendable, so the
// last requested id that exists here wins; ids without a reconstructed shader log once and are
// ignored (the failedPostEffects :138/:452 cache, warned once instead of per frame).
void AMCUnrealPlayerController::MCUpdateSpectatorPostEffect()
{
	static TSet<FString> McLoggedUnknownPostEffects; // the failedPostEffects (:138) counterpart, for the log-once rule
	// Identifier path of a wire id ("namespace:path"); "" when this project has no shader for it.
	auto McMapPostEffectId = [](const FString& FullId) -> FString // static set: no simple capture allowed (C3495), reachable directly
	{
		const int32 PeColon = FullId.Find(TEXT(":"));
		const FString PePath = PeColon != INDEX_NONE ? FullId.RightChop(PeColon + 1) : FullId;
		if (PePath == TEXT("creeper") || PePath == TEXT("spider") || PePath == TEXT("invert")) return PePath; // the effects below
		if (!McLoggedUnknownPostEffects.Contains(PePath))
		{
			McLoggedUnknownPostEffects.Add(PePath);
			UE_LOG(LogMCUnreal, Log, TEXT("POST_EFFECTS: no shader for '%s', ignored"), *PePath);
		}
		return FString();
	};
	FString McEffectId = McMapPostEffectId(TEXT("minecraft:end_of_frame")); // GameRenderer.java:424, no shader here -> ""
	for (const FString& McServerId : MCPostEffects::GetActive())            // LocalPlayer.getActivePostEffects :1297-1299
	{
		const FString McMapped = McMapPostEffectId(McServerId);             // :426 requestedPostEffects.addAll
		if (!McMapped.IsEmpty()) McEffectId = McMapped;
	}
	if (!McSpectatedPostEffect.IsEmpty() && bMcSpectatedPostEffectActive) McEffectId = McSpectatedPostEffect; // :429-431
	const bool bWant = !McEffectId.IsEmpty();
	UWorld* W = GetWorld();
	if (!bWant) { if (GSMCSpectatorPostVolume.IsValid()) GSMCSpectatorPostVolume->Destroy(); return; }
	if (!GSMCSpectatorPostVolume.IsValid() && W)
	{
		FActorSpawnParameters SP; SP.ObjectFlags = RF_Transient;
		GSMCSpectatorPostVolume = W->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SP);
		if (!GSMCSpectatorPostVolume.IsValid()) return;
		GSMCSpectatorPostVolume->bUnbound = true;   // applies everywhere like the vanilla post chain
		GSMCSpectatorPostVolume->bEnabled = true;   // PostProcessVolume.h:48
		GSMCSpectatorPostVolume->BlendWeight = 1.0f; // PostProcessVolume.h:44 full effect while the F4 flag is on
		if (!GMCSPeBlendable.IsValid())
		{
			if (UMaterialInterface* McPeMat = MCPostEffects::GetSpectatorMaterial())
			{
				GMCSPeBlendable = UMaterialInstanceDynamic::Create(McPeMat, GetTransientPackage());
				GMCSPeBlendable->AddToRoot();
			}
		}
		if (GMCSPeBlendable.IsValid()) GSMCSpectatorPostVolume->Settings.AddBlendable(GMCSPeBlendable.Get(), 1.0f); // the one blendable of the volume, MCOutline.cpp:82 precedent
	}
	if (!GSMCSpectatorPostVolume.IsValid() || !GMCSPeBlendable.IsValid()) return;
	const float McPeEffect = McEffectId == TEXT("creeper") ? 0.0f : McEffectId == TEXT("spider") ? 1.0f : 2.0f; // 0 creeper, 1 spider, 2 invert (MCPostEffects.h)
	static float McPeApplied = -1.0f; // the last Effect pushed into the instance; the blendable pointer itself never changes
	if (McPeApplied != McPeEffect) { GMCSPeBlendable->SetScalarParameterValue(TEXT("Effect"), McPeEffect); McPeApplied = McPeEffect; }
}

// Hidden test runs have no F5 key press.
static FAutoConsoleCommand MCTestHitboxCmd(TEXT("mc.test.hitboxes"), TEXT("Toggles the entity hit boxes like F3+B."), FConsoleCommandDelegate::CreateStatic([]() { GMCRenderHitboxes = !GMCRenderHitboxes; }));
static FAutoConsoleCommandWithWorld MCTestF5Cmd(TEXT("mc.test.f5"), TEXT("Cycles the camera type like the F5 key."),
	FConsoleCommandWithWorldDelegate::CreateStatic([](UWorld* W) { if (AMCUnrealPlayerController* PC = W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) PC->MCTogglePerspective(); }));

// Q77: test hooks — one key press / one typed string through the same dispatch path as the real keys.
static FAutoConsoleCommandWithWorldAndArgs MCTestComboCmd(TEXT("mc.test.combo"), TEXT("mc.test.combo F3 C - real key events: all go down in order, then up in reverse."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC) return;
		for (int32 i = 0; i < Args.Num(); ++i) PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*Args[i]), IE_Pressed, 1.0f));
		TArray<FString> Keys = Args; FTimerHandle H; // up a moment later, so that at least one input tick sees them down
		W->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(PC, [PC, Keys]() { for (int32 i = Keys.Num() - 1; i >= 0; --i) PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*Keys[i]), IE_Released, 0.0f)); }), 0.15f, false);
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestSeqCmd(TEXT("mc.test.seq"), TEXT("mc.test.seq @120,80 +LeftMouseButton @140,80 -LeftMouseButton - GUI cursor, key down, key up; one step every 70 ms."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC) return;
		for (int32 i = 0; i < Args.Num(); ++i)
		{
			const FString S = Args[i]; FTimerHandle H;
			W->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(PC, [PC, S]()
			{
				FString X, Y;
				if (S.StartsWith(TEXT("@")) && S.Mid(1).Split(TEXT(","), &X, &Y)) { CVarInvCursorX->Set(*X, ECVF_SetByConsole); CVarInvCursorY->Set(*Y, ECVF_SetByConsole); }
				else PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*S.Mid(1)), S[0] == TEXT('+') ? IE_Pressed : IE_Released, S[0] == TEXT('+') ? 1.0f : 0.0f));
			}), 0.07f * (i + 1), false);
		}
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestOptionCmd(TEXT("mc.test.option"), TEXT("mc.test.option NAME VALUE - sets one option for this run, without saving."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld*) { if (Args.Num() == 2) { GMCOptions.Set(*Args[0], FCString::Atod(*Args[1])); UE_LOG(LogMCUnreal, Log, TEXT("OPTION %s=%g preset=%g ao=%g view=%g leaves=%g"), *Args[0], GMCOptions.Get(*Args[0]), GMCOptions.Get(TEXT("graphicsPreset")), GMCOptions.Get(TEXT("ao")), GMCOptions.Get(TEXT("renderDistance")), GMCOptions.Get(TEXT("cutoutLeaves"))); MCApplyMcOptions(); } }));
static FAutoConsoleCommandWithWorldAndArgs MCTestJoinCmd(TEXT("mc.test.join"), TEXT("mc.test.join HOST PORT - joins as the menu does, with the connect screen."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld*) { if (Args.Num() == 2) MCMenu_RequestConnect(Args[0], FCString::Atoi(*Args[1])); }));
static FAutoConsoleCommandWithWorldAndArgs MCTestWheelCmd(TEXT("mc.test.wheel"), TEXT("mc.test.wheel N: N notches of the mouse wheel, down is positive"), FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
{
	AMCUnrealPlayerController* PC = W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr; const int32 N = A.Num() ? FCString::Atoi(*A[0]) : 1;
	for (int32 i = 0; PC && i < FMath::Abs(N); ++i) { if (N > 0) PC->MCHotbarNext(); else PC->MCHotbarPrev(); }
	UE_LOG(LogMCUnreal, Log, TEXT("WHEEL slot %d"), GMCHudState.SelectedSlot);
}));
static FAutoConsoleCommandWithWorldAndArgs MCTestKeyCmd(TEXT("mc.test.key"),
	TEXT("mc.test.key NAME — one key press (L, Escape, or any MCScreenKey key) into the Q77 screen path."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (Args.Num() < 1 || !W) return;
		AMCUnrealPlayerController* PC = Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController());
		if (!PC) return;
		const FKey Key(*Args[0]);
		if (!Key.IsValid()) { UE_LOG(LogMCUnreal, Warning, TEXT("mc.test.key: unknown key '%s'"), *Args[0]); return; }
		if (MCMenu_TestKey(Key)) return; // a menu is open: its keyboard leaf takes the key
		PC->McTestKey(Key);
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestSlotKeyCmd(TEXT("mc.test.slotkey"), TEXT("mc.test.slotkey 0-8 - the hotbar key of that slot; 9 wheel down, 10 wheel up, 11 middle mouse"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (AMCUnrealPlayerController* PC = W && Args.Num() > 0 ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) PC->McTestSlotKey(FCString::Atoi(*Args[0]));
	}));
// Mouse events of the window system at GUI pixels, through Slate like the ones of a real mouse; the user's own mouse is not touched.
static FAutoConsoleCommandWithWorldAndArgs MCTestMouseCmd(TEXT("mc.test.mouse"), TEXT("mc.test.mouse down|up|rdown|rup|xdown|xup|twice|move|wheel X Y [NOTCHES] - one mouse event at GUI pixels, on the way a real mouse takes. twice = the second press of a double click, as Windows sends it; wheel: up is positive. double X Y = both clicks, 100 ms apart."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* World)
	{
		if (A.Num() == 3 && A[0] == TEXT("double") && World)
		{
			const TCHAR* const Steps[4] = { TEXT("down"), TEXT("up"), TEXT("twice"), TEXT("up") }; for (int32 i = 0; i < 4; ++i) { const FString Line = FString::Printf(TEXT("mc.test.mouse %s %s %s"), Steps[i], *A[1], *A[2]); FTimerHandle H; World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(World, [World, Line] { GEngine->Exec(World, *Line); }), 0.05f * (i + 1), false); }
			return;
		}
		const TSharedPtr<SWindow> W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; if (A.Num() < 3 || !W || !FSlateApplication::IsInitialized()) return;
		FVector2D Win; GEngine->GameViewport->GetViewportSize(Win); const double K = MCGui_Scale(Win, Win).PerPx; static FVector2D Last(0, 0); static TSet<FKey> Held; const FString& Do = A[0];
		const FVector2D At = FVector2D(W->GetPositionInScreen()) + FVector2D(FCString::Atod(*A[1]), FCString::Atod(*A[2])) * K; const FKey B = Do.StartsWith(TEXT("r")) ? EKeys::RightMouseButton : Do.StartsWith(TEXT("x")) ? EKeys::ThumbMouseButton2 : EKeys::LeftMouseButton;
		const bool bPress = Do == TEXT("down") || Do == TEXT("rdown") || Do == TEXT("xdown") || Do == TEXT("twice"), bUp = Do == TEXT("up") || Do == TEXT("rup") || Do == TEXT("xup"), bWheel = Do == TEXT("wheel"); if (bPress) Held.Add(B); if (bUp) Held.Remove(B); FSlateApplication& S = FSlateApplication::Get();
		static const bool bHiddenTest = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); if (bHiddenTest) GMCTestMousePx = FVector2D(FCString::Atod(*A[1]), FCString::Atod(*A[2])) * K;
		const FPointerEvent E(0, 0, At, Last, Held, bPress || bUp ? B : bWheel ? EKeys::MouseWheelAxis : EKeys::Invalid, bWheel ? (A.Num() > 3 ? FCString::Atof(*A[3]) : 1.0f) : 0.0f, FModifierKeysState()); Last = At;
		TGuardValue<bool> Mine(GMCTestMouseEvent, true);
		const bool bUsed = Do == TEXT("twice") ? S.ProcessMouseButtonDoubleClickEvent(W->GetNativeWindow(), E) : bPress ? S.ProcessMouseButtonDownEvent(W->GetNativeWindow(), E) : bUp ? S.ProcessMouseButtonUpEvent(E) : bWheel ? S.ProcessMouseWheelOrGestureEvent(E, nullptr) : S.ProcessMouseMoveEvent(E);
		UE_LOG(LogMCUnreal, Log, TEXT("TESTMOUSE %s %s,%s used=%d attached=%d"), *A[0], *A[1], *A[2], bUsed ? 1 : 0, S.IsMouseAttached() ? 1 : 0);
	}));
// Key events of the window system, through Slate to the widget that has the keyboard focus; mc.test.key calls our own functions and proves nothing about the way there.
static FAutoConsoleCommandWithWorldAndArgs MCTestRealKeyCmd(TEXT("mc.test.realkey"), TEXT("mc.test.realkey tap|down|repeat|up KEY [shift] [ctrl], or mc.test.realkey type TEXT (\\s = a space; one letter every 50 ms, each with its key and its character) - on the way a real keyboard takes."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* World)
	{
		if (A.Num() < 2 || !FSlateApplication::IsInitialized()) return; FSlateApplication& S = FSlateApplication::Get(); TGuardValue<bool> Mine(GMCTestMouseEvent, true); bool bUsed = false;
		if (A[0] == TEXT("type"))
		{
			int32 i = 0; for (const TCHAR C : A[1].Replace(TEXT("\\s"), TEXT(" ")))
			{
				FTimerHandle H; if (World) World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([C]
				{
					static const TCHAR* const Digits[10] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"), TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
					const FKey K = C == ' ' ? EKeys::SpaceBar : C == '.' ? EKeys::Period : C == '/' ? EKeys::Slash : C == ':' ? EKeys::Semicolon : FChar::IsDigit(C) ? FKey(Digits[C - '0']) : FKey(*FString::Chr(FChar::ToUpper(C))); TGuardValue<bool> Now(GMCTestMouseEvent, true); FSlateApplication& T = FSlateApplication::Get();
					T.ProcessKeyDownEvent(FKeyEvent(K, FModifierKeysState(), 0, false, 0, 0)); T.ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false)); T.ProcessKeyUpEvent(FKeyEvent(K, FModifierKeysState(), 0, false, 0, 0));
				}), 0.05f * ++i, false);
			}
		}
		else
		{
			const FKey K(*A[1]); const FModifierKeysState M(A.Contains(TEXT("shift")), false, A.Contains(TEXT("ctrl")), false, false, false, false, false, false);
			if (A[0] != TEXT("up")) bUsed = S.ProcessKeyDownEvent(FKeyEvent(K, M, 0, A[0] == TEXT("repeat"), 0, 0)); if (A[0] == TEXT("up") || A[0] == TEXT("tap")) S.ProcessKeyUpEvent(FKeyEvent(K, M, 0, false, 0, 0));
		}
		const TSharedPtr<SWidget> F = S.GetKeyboardFocusedWidget(); UE_LOG(LogMCUnreal, Log, TEXT("TESTREALKEY %s %s used=%d focus=%s"), *A[0], *A[1], bUsed ? 1 : 0, F ? *F->GetTypeAsString() : TEXT("none"));
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestAwayCmd(TEXT("mc.test.away"), TEXT("mc.test.away 1|0 - the window loses (1) or gets back (0) its place in front, as Slate hears it"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld*)
	{
		const TSharedPtr<SWindow> W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; if (!A.Num() || !W || !FSlateApplication::IsInitialized()) return; const bool bAway = A[0] == TEXT("1"); FSlateApplication& S = FSlateApplication::Get();
		if (bAway) { S.ProcessWindowActivatedEvent(FWindowActivateEvent(FWindowActivateEvent::EA_Deactivate, W.ToSharedRef())); S.ProcessApplicationActivationEvent(false); }
		else { S.ProcessApplicationActivationEvent(true); S.ProcessWindowActivatedEvent(FWindowActivateEvent(A.Num() > 1 ? FWindowActivateEvent::EA_ActivateByMouse : FWindowActivateEvent::EA_Activate, W.ToSharedRef())); }
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestClickCmd(TEXT("mc.test.click"), TEXT("mc.test.click X Y [BUTTON] - one click at GUI pixels into the open book, sign or advancements screen."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (AMCUnrealPlayerController* PC = W && Args.Num() > 1 ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) PC->McTestClick(FCString::Atod(*Args[0]), FCString::Atod(*Args[1]), Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 0);
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestTypeCmd(TEXT("mc.test.type"),
	TEXT("mc.test.type TEXT — types text char by char into the open book, sign or chat."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (Args.Num() < 1 || !W) return;
		AMCUnrealPlayerController* PC = Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController());
		if (!PC) return;
		const FString Text = FString::Join(Args, TEXT(" ")); // same as the MCMainMenu.cpp:1255 char loop
		if (MCMenu_TestChars(Text)) return;
		if (GMCHud.bBookOpen) { for (int32 I = 0; I < Text.Len(); ++I) GMCHud.BookChar(Text[I]); }
		else if (GMCHud.bSignOpen) { for (int32 I = 0; I < Text.Len(); ++I) GMCHud.SignChar(Text[I]); }
		else if (GMCChatOpen) { for (int32 I = 0; I < Text.Len(); ++I) GMCHud.Chat.Char(Text[I]); }
		else if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) { for (int32 I = 0; I < Text.Len(); ++I) GMCGameScreens.Char(Text[I]); }
		else if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { for (int32 I = 0; I < Text.Len(); ++I) GMCScr.Creative.Char(Text[I]); }
		else if (GMCScr.Kind != MC_SCR_CLOSED) { for (int32 I = 0; I < Text.Len(); ++I) GMCScr.Book.Char(Text[I]); }
	}));

// P6M (GP6): headless harness toggle — headless runs have no F3 keypress.
static FAutoConsoleCommand MCF3ToggleCmd(
	TEXT("MCF3Toggle"),
	TEXT("MCF3Toggle — toggle the F3 debug overlay (same action path as the F3 key)."),
	FConsoleCommandDelegate::CreateStatic([]()
	{
		GMCF3Open = !GMCF3Open;
		UE_LOG(LogMCUnreal, Log, TEXT("P6M: F3 debug overlay %s"), GMCF3Open ? TEXT("ON") : TEXT("OFF"));
	}));

// P6M: quit / PIE end -> the bundled server process must not be orphaned (gate GP3).
void AMCUnrealPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	MCSoundManager::StopAll();
	MCMenu_KillBundledServer();
	Super::EndPlay(EndPlayReason);
}

void AMCUnrealPlayerController::ConnectToMinecraftServer(const FString& Host, int32 Port, const FString& AskedName)
{
	if (!MCOwner_Ok()) { UE_LOG(LogMCUnreal, Warning, TEXT("OWNER: no connection without an account that owns the game")); return; } const FString Username = MCOwner_NameIsFree() ? AskedName : MCAccount().Name;
	UE_LOG(LogMCUnreal, Log, TEXT("Connecting to %s:%d as %s..."), *Host, Port, *Username);
	GMCConnectHost = Host; GMCConnectPort = Port; // the social toast tick gate (TickMcGame) needs the address; UMCConnection::ServerHost/ServerPort are private (MCConnection.h:300-301)
	if (Connection->ConnectToServer(Host, (uint16)Port, Username))
	{
		// Pawn placement handled by the MC pawn once JoinGame arrives
	}
}

void AMCUnrealPlayerController::HandleJoinedGame(const FString& Info)
{
	UE_LOG(LogMCUnreal, Log, TEXT("%s"), *Info);
	// P6M: JoinGame received -> PLAY (menu widget stops painting, HUD takes over).
	GMCBootState = EMCBootState::Playing;
	GMCBootStatus.Empty();
}

void AMCUnrealPlayerController::HandleTeleport(double X, double Y, double Z, float Yaw, float Pitch)
{
	// Authoritative MC-space state (V4: prediction continues from the teleported position).
	McX = X; McY = Y; McZ = Z; McYaw = Yaw; McPitch = Pitch; bMcStateValid = true;
	McFallSpeed = 0.0f; // server-authoritative placement cancels client fall velocity
	McHoldY = Y;        // TEXA4 void-hold anchor (see TickMcGame gravity clamp)
	// ClientPacketListener.handleMovePlayer (:746-749): every position packet stops block destruction,
	// gameMode.stopDestroyBlock() (MultiPlayerGameMode.java:215-225) — unconditional, no pawn needed.
	McStopDestroy();

	APawn* MCPawn = GetPawn();
	if (!MCPawn)
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("HandleTeleport: no pawn to move"));
		return;
	}

	// MC coords (X=east, Y=up, Z=south) -> UE coords (X=east, Y=north, Z=up), 1 MC block = 100 uu:
	const FVector UELoc(X * 100.0, Z * 100.0, Y * 100.0);
	MCPawn->SetActorLocation(UELoc, false, nullptr, ETeleportType::TeleportPhysics);

	// MC YRot: 0=south(+Z), increasing clockwise (west). UE yaw: 0=east(+X), CCW (north=+Y).
	// MC forward (-sin(yaw), cos(yaw)) in (X,Z) maps to UE (cos, sin) in (X,Y=-Z):
	//   UE.Y dir = -MC.Z dir = -cos(yaw); UE.X dir = -sin(yaw)  =>  UE yaw = atan2(-cos(yaw), -sin(yaw))
	const double YR = FMath::DegreesToRadians((double)Yaw);
	const float UEEYaw = (float)FMath::Atan2(FMath::Cos(YR), -FMath::Sin(YR)) * (180.0 / PI);
	// MC XRot (pitch): positive = down. UE rotator pitch: positive = up (verified empirically:
	// UERot(pitch=-32) rendered looking down). Negate on the way into the rotator.
	const FRotator UERot((float)-FMath::Clamp(Pitch, -90.f, 90.f), UEEYaw, 0.f);
	SetControlRotation(UERot);
	MCPawn->SetActorRotation(UERot);

	// TASK-LANG2 item 9: with the P2 spot-tour gated off (mc.dbg.p2 default 0) this is the only
	// SetViewTarget on the join path — mirror MCWorldManager.cpp:1126-1144 so the camera manager
	// follows the pawn on a plain join (GameMode spawns pawn+controller without RestartPlayer's
	// SetViewTarget; PC->Player is null so bUseClientSideCameraUpdates must be bypassed).
	if (GetViewTarget() != MCPawn) SetViewTarget(MCPawn);
	if (PlayerCameraManager && PlayerCameraManager->bUseClientSideCameraUpdates)
		PlayerCameraManager->bUseClientSideCameraUpdates = false;

	// P2 world-render test: fly cam (chunks have no collision yet).
	if (CVarMCFly.GetValueOnGameThread() != 0)
	{
		if (ACharacter* Char = Cast<ACharacter>(MCPawn))
		{
			if (UCharacterMovementComponent* MC = Char->GetCharacterMovement())
			{
				MC->SetMovementMode(MOVE_Flying);
				MC->GravityScale = 0.0f;
				MC->SetMovementMode(MOVE_Flying);
			}
		}
	}

	// Track the player's chunk for actor culling.
	if (UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr)
	{
		WM->SetPlayerChunk(FMath::FloorToInt32(FMath::FloorToDouble(X) / 16.0), FMath::FloorToInt32(FMath::FloorToDouble(Z) / 16.0));
	}

	UE_LOG(LogMCUnreal, Log, TEXT("Pawn teleported to UE(%.1f, %.1f, %.1f) rot(p=%0.1f y=%0.1f)"), UELoc.X, UELoc.Y, UELoc.Z, UERot.Pitch, UERot.Yaw);
}

bool AMCUnrealPlayerController::McKeyDown(const FKey& Key, const TCHAR* Virtual) const
{
	const FString V = CVarMcKey.GetValueOnGameThread();
	if (!V.IsEmpty())
	{
		TArray<FString> Names; V.ParseIntoArrayWS(Names);
		if (Names.Contains(Virtual)) return true;
	}
	return !IsLookInputIgnored() && IsInputKeyDown(Key); // look input is ignored while a screen, chat or menu is open
}

void AMCUnrealPlayerController::TickMcPhysics()
{
	FMCPlayerPhysics& P = GMCPlayer;
	// Someone else moved the player (server teleport, test teleport): adopt that position.
	if (!P.bValid || P.Pos != FVector(McX, McY, McZ)) P.Place(FVector(McX, McY, McZ), FVector::ZeroVector);
	if (P.bLookFromServer) { McYaw = P.YRot; McPitch = P.XRot; P.bLookFromServer = false; }
	P.YRot = McYaw; P.XRot = McPitch;
	if (McDropSpamCount > 0) --McDropSpamCount; // LocalPlayer.java:243-246 tick(): dropSpamThrottler.tick() (TickThrottler.java:17-21 count > 0 -> count--)

	P.FoodLevel = GMCHudState.Food;
	P.AttrScale = Connection->Self.Scale(); // Attributes.SCALE (id 30, MCConnection.cpp:2776 fills Self.Attr): LivingEntity.getScale (:546-549) with the 0.0625..16 clamp (Attributes.java:90)
	P.bDead = GMCDeathOpen;
	P.bUsingItem = GMCHand.bUsing;
	P.bSleeping = GMCHud.bSleeping; // Player.java:873-875 + LivingEntity.java:2336-2338: a sleeping player is immobile (no jump, xxa/zza zeroed)
	{ // LocalPlayer.java:571-577: isSlowDueToUsingItem / itemUseSpeedMultiplier read the used item's USE_EFFECTS component
		P.bUseCanSprint = false; P.UseSpeedMultiplier = 0.2f; // UseEffects.java:10
		if (GMCHand.bUsing && MCSpear_Of(MCItemModels::NameOf(GMCHand.UseItemId))) { P.bUseCanSprint = true; P.UseSpeedMultiplier = 1.0f; } // Item.java:570 spear() = USE_EFFECTS(true, false, 1.0F); the seven spears are MCSpearAnim.cpp:5-19
	}
	P.Haste = P.MiningFatigue = P.ConduitPower = P.JumpBoost = P.SlowFalling = P.Levitation = P.DolphinsGrace = P.Blindness = P.Weaving = -1;
	for (const FMCLangEffect& E : GMCLEffects) switch (E.EffectId) // MobEffects.java registration order
	{
	case 2: P.Haste = E.Amplifier; break;
	case 3: P.MiningFatigue = E.Amplifier; break;
	case 28: P.ConduitPower = E.Amplifier; break;
	case 7: P.JumpBoost = E.Amplifier; break;
	case 14: P.Blindness = E.Amplifier; break;
	case 24: P.Levitation = E.Amplifier; break;
	case 27: P.SlowFalling = E.Amplifier; break;
	case 29: P.DolphinsGrace = E.Amplifier; break;
	case 36: P.Weaving = E.Amplifier; break;
	default: break;
	}

	// One step of mc.keyseq per tick, played through mc.key.
	{
		static TArray<FString> Seq; static int32 Left = 0; static bool bPlaying = false;
		const FString New = CVarMcKeySeq.GetValueOnGameThread();
		if (!New.IsEmpty()) { New.ParseIntoArrayWS(Seq); Left = 0; bPlaying = true; CVarMcKeySeq.AsVariable()->Set(TEXT(""), ECVF_SetByConsole); }
		if (bPlaying && Left-- <= 0)
		{
			FString Step = TEXT("none"), Ticks = TEXT("1");
			if (Seq.Num()) { if (!Seq[0].Split(TEXT("*"), &Step, &Ticks)) Step = Seq[0]; Seq.RemoveAt(0); } else bPlaying = false;
			Left = FMath::Max(1, FCString::Atoi(*Ticks)) - 1;
			CVarMcKey.AsVariable()->Set(*Step.Replace(TEXT("+"), TEXT(" ")), ECVF_SetByConsole);
		}
	}

	FMCKeys Keys;
	// Q365b: movement keys come from the KeyMappings (Options.java:656-662); the mc.key test names stay.
	Keys.bForward = McKeyDown(MCBoundKey(TEXT("key.forward")), TEXT("w")) || CVarTestMove.GetValueOnGameThread() != 0;
	Keys.bBack = McKeyDown(MCBoundKey(TEXT("key.back")), TEXT("s"));
	Keys.bLeft = McKeyDown(MCBoundKey(TEXT("key.left")), TEXT("a"));
	Keys.bRight = McKeyDown(MCBoundKey(TEXT("key.right")), TEXT("d"));
	Keys.bJump = McKeyDown(MCBoundKey(TEXT("key.jump")), TEXT("jump"));
	// ToggleKeyMapping.java:34-42: in toggle mode the press edge flips the sticky state (super.setDown(!isDown())) and release does nothing.
	// Q500: the screen edge in Tick releases the stickies on open and restores sneak/sprint on close (Gui.java:310-318,
	// KeyMapping.java:59-71); the respawn reset turns them off (LocalPlayer.java:353-356). The stickies are the file-scope
	// GMCTgSneakDown/GMCTgSprintDown (above BeginPlay); only the press-edge trackers stay local.
	static bool bSneakRawPrev = false, bSprintRawPrev = false;
	const bool bRawSneak = McKeyDown(MCBoundKey(TEXT("key.sneak")), TEXT("sneak")), bRawSprint = McKeyDown(MCBoundKey(TEXT("key.sprint")), TEXT("sprint")); // Q365b: Options.java:661-662
	if (GMCOptions.Get(TEXT("toggleCrouch")) != 0.0) { if (bRawSneak && !bSneakRawPrev) GMCTgSneakDown = !GMCTgSneakDown; Keys.bShift = GMCTgSneakDown; } else Keys.bShift = bRawSneak;
	if (GMCOptions.Get(TEXT("toggleSprint")) != 0.0) { if (bRawSprint && !bSprintRawPrev) GMCTgSprintDown = !GMCTgSprintDown; Keys.bSprint = GMCTgSprintDown; } else Keys.bSprint = bRawSprint;
	bSneakRawPrev = bRawSneak; bSprintRawPrev = bRawSprint;

	const UMCConnection* Conn = Connection;
	FMCPhysWorld W;
	W.GetState = [Conn](int32 X, int32 Y, int32 Z) { return Conn->GetBlockStateAt(X, Y, Z); };
	W.IsChunkLoaded = [Conn](int32 CX, int32 CZ) { return Conn->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };
	const bool bRiding = MCOwnRide_Tick(*Connection, Keys); // Q69: simulates the ridden vehicle, places the player, sends the riding packets
	if (const FMCMetaValue* SF = Connection->Self.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID)) P.bFallFlying = (SF->IntVal & 0x80) != 0; // shared flag 7 from the server (LocalPlayer.onSyncedDataUpdated :596-611)
	P.bPassenger = bRiding || Connection->Self.Vehicle != 0; // LivingEntity.canGlide (:3185) !isPassenger
	{ // the chest armor stack feeds CanGlideUsing (LivingEntity.java:4038-4045); slot 6 = chestplate (MCOwnBody.cpp:47-48)
		const FMCHudState::FSlot& Chest = GMCHudState.Inventory[6];
		P.ChestItemId = Chest.ItemId; P.ChestItemDamage = Chest.Damage; P.ChestItemMaxDamage = Chest.MaxDamage;
	}
	const bool bGlideBefore = P.bFallFlying;
	MCSolids_Fill(W, *Connection);
	FMCKeys BodyKeys = Keys; // LocalPlayer.isControlledCamera: while the camera is another entity the keys do not move the own body (:689, :867); they still go to the server
	if (P.CameraEntityId != 0 && P.CameraEntityId != Connection->JoinGamePlayerId) BodyKeys.bForward = BodyKeys.bBack = BodyKeys.bLeft = BodyKeys.bRight = BodyKeys.bJump = BodyKeys.bShift = false;
	GMCRideYawLag = bRiding ? P.YRot - McYaw : 0.0f;
	if (!bRiding) P.Tick(BodyKeys, W);
	else { P.RideTick(); McYaw = P.YRot; } // boat deltaRotation + clampRotation persist in GMCPlayer.YRot; the next tick copies McYaw back into P.YRot (:1259)
	if (bGlideBefore && !P.bFallFlying) Connection->Self.Metadata.FindOrAdd(MCKey::Entity::DATA_SHARED_FLAGS_ID).IntVal &= ~0x80; // physics stopped the glide on a climbable (LivingEntity.java:2572-2575 stopFallFlying :2588-2591): the local entityData bit clears at once (Entity.java:2882-2889)

	MCSolids_TickShulkers(W, *Connection);

	// Camera.tickFov (:165-179) with the LocalPlayer.applyInput xBob/yBob smoothing (:694-697) and the AbstractClientPlayer bob
	// target (:77-86). GMCPlayer already smooths the eye height (MCPhysics.cpp:452), so bHasEntity stays false while the own player
	// is the camera; it turns on for a spectated entity (Camera.java:83-87).
	FMCCameraInput CI;
	CI.XRot = P.XRot; CI.YRot = P.YRot;                                        // getXRot/getYRot smoothed into xBob/yBob (LocalPlayer.java:696-697)
	CI.TBob = P.bOnGround && !P.bDead && !P.bSwimming ? FMath::Min(0.1f, (float)FVector2D((float)P.Delta.X, (float)P.Delta.Z).Size()) : 0.0f; // updateBob target = min(0.1, hdistance) (AbstractClientPlayer.java:79-83)
	CI.WalkDist = P.WalkDist;                                                  // ClientAvatarState walk distance after this tick (:25-27)
	CI.bFlying = P.bFlying;                                                    // getAbilities().flying (AbstractClientPlayer.java:90)
	// The abilities packet walking speed is read and discarded (MCConnection.cpp:2745); the client default 0.1 stands (FMCCameraInput.WalkingSpeed).
	CI.MovementSpeed = (float)(P.AttrMovementSpeed * (P.bSprinting ? 1.0 + (double)0.3f : 1.0)); // getAttributeValue(MOVEMENT_SPEED) with the client's own sprint modifier (:96, MCPhysics.cpp:551)
	CI.bUsingItem = P.bUsingItem;                                              // isUsingItem (:100)
	static const int32 CamFovBowId = MCItemModels::IdOf(TEXT("bow")), CamFovSpyId = MCItemModels::IdOf(TEXT("spyglass")); // the MCHand.cpp:257 pattern
	CI.bBow = GMCHand.bUsing && GMCHand.UseItemId == CamFovBowId;              // getUseItem().is(Items.BOW) (:101)
	CI.bScoping = GMCHand.bUsing && GMCHand.UseItemId == CamFovSpyId;          // isScoping = isUsingItem && useItem is SPYGLASS (Player.java:1922-1924)
	bMcScoping = CI.bScoping;                                                  // Q238: MouseHandler.turnPlayer :351 reads player.isScoping; UpdateMcView runs per frame
	CI.TicksUsingItem = (float)GMCHand.UsedTicks();                            // getTicksUsingItem (:102)
	CI.bFirstPerson = McCameraType == 0;                                       // options.getCameraType().isFirstPerson() (Camera.java:169)
	CI.FovEffectScale = (float)GMCOptions.Get(TEXT("fovEffectScale"));         // options.fovEffectScale (Camera.java:170)
	CI.TargetFovModifier = FMCCameraFx::FieldOfViewModifier(CI);                // player.getFieldOfViewModifier (Camera.java:171)
	// Camera.tick (:83-87): the CAMERA ENTITY's eye height smooths 0.5/tick, and a spectated player's avatar bob smooths 0.4/tick
	// (RemotePlayer.aiStep :58 updateBob, AbstractClientPlayer.java:77-86 target).
	if (Connection && GMCPlayer.CameraEntityId != 0 && GMCPlayer.CameraEntityId != Connection->JoinGamePlayerId)
	{
		if (const FMCEntityRecord* CE = Connection->EntityStore.Find(GMCPlayer.CameraEntityId))
		{
			CI.bHasEntity = true;
			CI.EntityEyeHeight = MCEntity_EyeHeight(*CE); // Entity.getEyeHeight = getDimensions(pose).eyeHeight (Entity.java:3588)
			bool bCamSwimming = false;
			if (const FMCMetaValue* SF = CE->Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID)) bCamSwimming = (SF->IntVal & 0x10) != 0; // isSwimming = getSharedFlag(4) (Entity.java:2809-2811); the Player !flying/!spectator extra (Player.java:1662-1664) has no synced abilities in the record
			CI.CamTBob = CE->TypeName.EndsWith(TEXT("player")) && CE->bOnGround && CE->Health() > 0.0f && !bCamSwimming
				? FMath::Min(0.1f, (float)FVector2D((float)CE->Delta.X, (float)CE->Delta.Z).Size()) : 0.0f; // updateBob target (AbstractClientPlayer.java:79-83); isDeadOrDying = health <= 0 (LivingEntity.java:1167-1169)
			CI.CamWalkDist = 0.0f;                                              // a remote player never adds walk distance: addWalkDistance runs only in LocalPlayer.move (LocalPlayer.java:1000)
		}
	}
	CamFx.Tick(CI);
	CamFx.TickSpinning(GMCHud.Portal, GMCHud.Nausea);                             // LocalPlayer.tickSpinningEffect :964-965 with the NON-interpolated portalEffectIntensity and nausea blend factor

	McX = P.Pos.X; McY = P.Pos.Y; McZ = P.Pos.Z;
	bMcOnGround = P.bOnGround;

	// LocalPlayer.sendChanges: input flags, then sprint state, then position.
	const uint8 Packed = Keys.Packed();
	if (Packed != McSentInput) { Connection->SendPlayerInput(Packed); McSentInput = Packed; }
	if (P.bAbilitiesChanged) Connection->SendPlayerAbilities(P.bFlying);
	if (P.bSprinting != bMcSentSprint)
	{
		Connection->SendPlayerCommand(P.bSprinting ? UMCConnection::CMD_START_SPRINTING : UMCConnection::CMD_STOP_SPRINTING);
		bMcSentSprint = P.bSprinting;
	}
	if (P.bSendStartFallFlying) // LocalPlayer.java:851-853 ServerboundPlayerCommandPacket START_FALL_FLYING
	{
		Connection->SendPlayerCommand(UMCConnection::CMD_START_FALL_FLYING);
		P.bSendStartFallFlying = false;
		Connection->Self.Metadata.FindOrAdd(MCKey::Entity::DATA_SHARED_FLAGS_ID).IntVal |= 0x80; // startFallFlying = setSharedFlag(7, true) writes the local entityData at once (Player.java:1457-1459, Entity.java:2882-2889)
	}
	Connection->bExternalMoveTick = true;
	Connection->bClientHorizontalCollision = P.bHorizontalCollision;
	if (!bRiding && P.bOnGround && !P.bCrouching) // RedStoneOreBlock.stepOn (Entity.move :964-968, getOnPosLegacy = y - 0.2)
	{
		const int32 OX = FMath::FloorToInt32(P.Pos.X), OY = FMath::FloorToInt32(P.Pos.Y - 0.2), OZ = FMath::FloorToInt32(P.Pos.Z); const uint32 On = Connection->GetBlockStateAt(OX, OY, OZ);
		const FMCBlockState* OB = GMCBlockRegistry.GetState(On); if (OB && OB->Name.EndsWith(TEXT("redstone_ore"))) MCAmbientParticles::BlockUse(OX, OY, OZ, On);
	}
	if (!bRiding) // Q69: MCOwnRide_Tick sent Rot + MOVE_VEHICLE/PADDLE_BOAT + TICK_END; sendPosition is skipped while passenger (LocalPlayer.java:282-291)
	{
		Connection->SetClientTransform(McX, McY, McZ, McYaw, McPitch, bMcOnGround);
		Connection->TickSendPosition();
	}
	MCBlockFx::Tick(*Connection, P, W); McX = P.Pos.X; McY = P.Pos.Y; McZ = P.Pos.Z; // Level.tickBlockEntities follows the entities

	// FireworkRocketEntity.tick attached branch (FireworkRocketEntity.java:116-147): a rocket synched with
	// DATA_ATTACHED_TO_TARGET (key 9; OPTIONAL_UNSIGNED_INT: 0 = empty, else eid+1, EntityDataSerializers.java:107-117)
	// boosts the gliding player and follows the holding hand. Runs after P.Tick: the entity ticks follow the player physics here.
	for (auto& Pair : Connection->EntityStore.Entities)
	{
		FMCEntityRecord& Rocket = Pair.Value;
		FString FwType = Rocket.TypeName; FwType.RemoveFromStart(TEXT("minecraft:")); // records may carry the prefixed name (TickEntities :2945-2946)
		if (FwType != TEXT("firework_rocket")) continue;
		const FMCMetaValue* Att = Rocket.Metadata.Find(MCKey::FireworkRocketEntity::DATA_ATTACHED_TO_TARGET);
		if (!Att || Att->IntVal <= 0 || Att->IntVal - 1 != Connection->JoinGamePlayerId) continue; // :117-125 attached to the own player
		FVector HandAngle = FVector::ZeroVector; // :139-141 Vec3.ZERO while not gliding
		if (P.bFallFlying)
		{
			const double XRad = P.XRot * UE_DOUBLE_PI / 180.0, YRad = P.YRot * UE_DOUBLE_PI / 180.0;
			const FVector Look(-FMath::Sin(YRad) * FMath::Cos(XRad), -FMath::Sin(XRad), FMath::Cos(YRad) * FMath::Cos(XRad)); // getLookAngle = calculateViewVector (Entity.java:2012-2020)
			P.Delta.X += Look.X * 0.1 + (Look.X * 1.5 - P.Delta.X) * 0.5; // :127-137 addDeltaMovement(look * 0.1 + (look * 1.5 - movement) * 0.5)
			P.Delta.Y += Look.Y * 0.1 + (Look.Y * 1.5 - P.Delta.Y) * 0.5;
			P.Delta.Z += Look.Z * 0.1 + (Look.Z * 1.5 - P.Delta.Z) * 0.5;
			int32 MainArm = 1; if (const FMCMetaValue* HV = Connection->Self.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MAIN_HAND)) MainArm = HV->IntVal; // Avatar.java:14,48 default RIGHT (MCEntityActor.cpp:776)
			const int32 FwId = MCItemModels::IdOf(TEXT("firework_rocket"));
			const int32 MainSlotId = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)].ItemId; // main hand (MCOwnBody.cpp:46-48)
			const bool bRocketOffOnly = GMCHudState.Inventory[45].ItemId == FwId && MainSlotId != FwId; // Entity.java:2675 itemOnlyInOffhand
			const float HandYaw = P.YRot + (MainArm == 1 ? (bRocketOffOnly ? -80.0f : 80.0f) : (bRocketOffOnly ? 80.0f : -80.0f)); // :2676-2677 flipped arm, ±80
			const double YHand = -HandYaw * UE_DOUBLE_PI / 180.0; // calculateViewVector(0, yaw) uses realYRot = -yaw (Entity.java:2014)
			HandAngle = FVector(FMath::Sin(YHand), 0.0, FMath::Cos(YHand)) * 0.5; // (:2019) .scale(0.5) (Entity.java:2677)
		}
		Rocket.Pos = P.Pos + HandAngle; // :143 setPos(player pos + handAngle)
		Rocket.Delta = P.Delta; // :144 setDeltaMovement(player delta)
	}

	if (CVarMcPhysLog.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogMCUnreal, Log, TEXT("PHYSTICK pos=(%.5f,%.5f,%.5f) d=(%.5f,%.5f,%.5f) g=%d hc=%d spr=%d swim=%d pose=%d water=%d eyeW=%d keys=%02X"),
			P.Pos.X, P.Pos.Y, P.Pos.Z, P.Delta.X, P.Delta.Y, P.Delta.Z, P.bOnGround, P.bHorizontalCollision, P.bSprinting, P.bSwimming, (int32)P.Pose, P.bInWater, P.bEyeInWater, Packed);
	}
}

// mc.view.log N: the next N frames, what the camera and the own vehicle do in each of them (time, partial tick, camera, rotation, hurt tilt, vehicle), in one piece at the end. For judging whether something moves evenly.
static int32 GMCViewLogLeft = 0; static TArray<FString> GMCViewLogRows;
static FAutoConsoleCommand GMCViewLogCmd(TEXT("mc.view.log"), TEXT("Logs camera and own vehicle for the next N frames."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { GMCViewLogLeft = A.Num() ? FMath::Clamp(FCString::Atoi(*A[0]), 0, 5000) : 300; GMCViewLogRows.Reset(); }));

void AMCUnrealPlayerController::UpdateMcView()
{
	if (CVarMcPhysics.GetValueOnGameThread() == 0 || !GMCPlayer.bValid) return;
	const FString Look = CVarMcLook.GetValueOnGameThread();
	if (!Look.IsEmpty())
	{
		TArray<FString> A; Look.ParseIntoArrayWS(A);
		if (A.Num() >= 2) { McYaw = FCString::Atof(*A[0]); McPitch = FMath::Clamp(FCString::Atof(*A[1]), -90.0f, 90.0f); }
		CVarMcLook.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
	}
	else if (!IsLookInputIgnored() && PlayerInput)
	{
		// MouseHandler.turnPlayer :340-367: ss = s * 0.6 + 0.2, sensitivityMod = ss^3, sens = sensitivityMod * 8;
		// Entity.turn applies 0.15 degrees per unit. Raw pixels, no engine scaling.
		const double Ss = (double)CVarMcSensitivity.GetValueOnGameThread() * (double)0.6f + (double)0.2f, SensMod = Ss * Ss * Ss, Sens = SensMod * 8.0; // :341-343
		const double RawX = (double)PlayerInput->GetRawKeyValue(EKeys::MouseX), RawY = (double)PlayerInput->GetRawKeyValue(EKeys::MouseY);
		double Xo, Yo;
		if (bMcSmoothCamera) // :346 options.smoothCamera: SmoothDouble accumulation, no reset (:347-350; mousea = frame seconds, MouseHandler.java:274-276)
		{
			const double MouseA = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.0;
			Xo = McSmoothTurnX.GetNewDeltaValue(RawX * Sens, MouseA * Sens);
			Yo = McSmoothTurnY.GetNewDeltaValue(RawY * Sens, MouseA * Sens);
		}
		else if (McCameraType == 0 && bMcScoping) // :351 isFirstPerson() && player.isScoping (Player.java:1922-1924): slower turning while scoping
		{
			McSmoothTurnX.Reset(); McSmoothTurnY.Reset(); // :352-353
			Xo = RawX * SensMod; Yo = RawY * SensMod;     // :354-355 (sensitivityMod, not sens: no *8)
		}
		else
		{
			McSmoothTurnX.Reset(); McSmoothTurnY.Reset(); // :357-358
			Xo = RawX * Sens; Yo = RawY * Sens;           // :359-360
		}
		if (GMCOptions.Get(TEXT("invertXMouse")) != 0.0) Xo = -Xo; // MouseHandler.java:365 turn(invertMouseX() ? -xo : xo, invertMouseY() ? -yo : yo)
		if (GMCOptions.Get(TEXT("invertYMouse")) != 0.0) Yo = -Yo;
		McYaw += (float)Xo * 0.15f;
		McPitch = FMath::Clamp(McPitch - (float)Yo * 0.15f, -90.0f, 90.0f);
	}

	APawn* MCPawn = GetPawn();
	if (!MCPawn) return;
	const float A = (float)FMath::Clamp(McTickAccum / 0.05, 0.0, 1.0);
	FVector Cam = GMCPlayer.CameraPos(A); if (Connection && Connection->Self.Vehicle) Cam += Connection->EntityStore.CartOffset(Connection->Self.Vehicle, A); MCSoundManager::Frame(Cam, McYaw, McPitch);
	const FVector Feet = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)A);
	float Right = 0.0f, Up = 0.0f, Roll = 0.0f, BobPitch = 0.0f, HurtRoll = 0.0f, HurtPitch = 0.0f, HurtYaw = 0.0f;
	// The CAMERA entity (Camera.update :96-99 keeps the player when none is set); bCamSelf = the own player is the camera.
	const FMCEntityRecord* CamEnt = nullptr;
	bool bCamSelf = true;
	if (Connection && GMCPlayer.CameraEntityId != 0)
	{
		CamEnt = GMCPlayer.CameraEntityId == Connection->JoinGamePlayerId
			? &Connection->Self : Connection->EntityStore.Find(GMCPlayer.CameraEntityId);
		bCamSelf = GMCPlayer.CameraEntityId == Connection->JoinGamePlayerId;
	}
	// GameRenderer.bobView (:359-370) reads the CAMERA entity's avatar state and only when it is an AbstractClientPlayer
	// (Camera.java:153-160; a ClientMannequin is not one, :158-159 isPlayer false).
	if (CVarMcBob.GetValueOnGameThread() != 0)
	{
		if (bCamSelf) GMCPlayer.ViewBob(A, Right, Up, Roll, BobPitch);
		else if (CamEnt && CamEnt->TypeName.EndsWith(TEXT("player"))) CamFx.CamViewBob(A, Right, Up, Roll, BobPitch); // the spectated player's own walk distance and bob
	}

	// Q54 F5: Camera.java:275-295 detached setup — mirrored front view flips yaw+180 / -xRot (:277-279),
	// then move(-getMaxZoom(max(scale * distance, mountScale * mountDistance)), 0, 0) pulls the camera back (:295).
	float CamYaw = McYaw - GMCRideYawLag * (1.0f - A), CamPitch = McPitch;
	if (McCameraType == 2) { CamYaw += 180.0f; CamPitch = -McPitch; } // isMirrored (CameraType.java:6, Camera.java:277-279)
	// Q242 SET_CAMERA (0x60): handleSetCamera (ClientPacketListener.java:1746-1752) -> setCameraEntity;
	// Camera.alignWithEntity (:255-273): pos = entity render position + eyeHeight (:268-272; minecart lerp
	// positions land in E.Pos via TickMinecartLerp), rotation = entity.getViewYRot/getViewXRot (:270-272).
	if (CamEnt && !bCamSelf) // the own player keeps the interpolated CameraPos above
	{
		const FVector CamFeet = CamEnt->GetRenderPos();
		// Camera.tick (:84-85) smooths the camera ENTITY's eye height 0.5/tick (TickMcPhysics feeds it to CamFx); alignWithEntity
		// adds lerp(partial, eyeHeightOld, eyeHeight) (Camera.java:270). The own player keeps GMCPlayer's smoothing (MCPhysics.cpp:452).
		const float CamEye = CamFx.EyeHeight(A);
		Cam = CamFeet + FVector(0.0, (double)CamEye, 0.0); // Y is up here
		CamYaw = CamEnt->GetRenderYaw() + (McCameraType == 2 ? 180.0f : 0.0f);   // entity.getViewYRot (:264, :267)
		CamPitch = McCameraType == 2 ? -CamEnt->GetRenderPitch() : CamEnt->GetRenderPitch(); // entity.getViewXRot
	}
	// Q264: poll GMCPlayer.CameraEntityId — Minecraft.setCameraEntity :2845-2848 re-checks the post
	// effect on every camera entity change (the SET_CAMERA 0x60 handler lives in MCConnection.cpp).
	if (Connection && GMCPlayer.CameraEntityId != McLastCameraEntChecked)
	{
		McLastCameraEntChecked = GMCPlayer.CameraEntityId;
		if (GMCPlayer.CameraEntityId == 0) MCCheckEntityPostEffect(nullptr); // no spectated entity: default -> clear (:236-238)
		else
		{
			const FMCEntityRecord* PollEnt = GMCPlayer.CameraEntityId == Connection->JoinGamePlayerId
				? &Connection->Self : Connection->EntityStore.Find(GMCPlayer.CameraEntityId);
			MCCheckEntityPostEffect(PollEnt ? *PollEnt->TypeName : nullptr);
		}
	}
	MCUpdateSpectatorPostEffect(); // GameRenderer.update :429-431 applies the requested post effect
	// Camera.update :102 calculateFov runs before alignWithEntity :106, and its fluid factor uses the fog type of the
	// previous frame (:109 calculateFogType runs after align). FovAt = options fov * lerp(partial, oldFovModifier,
	// fovModifier) (:231) with death zoom (:241-244) and fluid factor (:247-250); this.fov feeds getMaxZoom (:304).
	CamFx.OptionsFov = (float)(int32)CVarMcFov.GetValueOnGameThread();           // options.fov().get().intValue() (Camera.java:231, :304)
	// Camera.extractRenderState (:138-151) takes isLiving/isDeadOrDying/hurtDir/hurtTime/deathTime/hurtDuration from the CAMERA
	// entity, so a spectated mob tilts and death-rolls on its own hurt; GameRenderer.bobHurt (:338) skips non-living entities.
	int32 CamHurtTime = 0, CamHurtDuration = 10;
	float CamHurtDir = 0.0f;
	if (bCamSelf)
	{
		CamFx.bIsLiving = true;                                                 // the own player is always a LivingEntity (Player extends LivingEntity)
		CamFx.bDeadOrDying = GMCPlayer.bDead;                                   // cameraEntity.isDeadOrDying (Camera.java:142, :241)
		CamFx.DeathTime = (float)MCHud_DeathTime;                               // living.deathTime (:242), counted by the HUD tick (the record of the own player never counted it: the picture trembled instead of falling over), FovAt adds the partial ticks
		CamHurtTime = GMCHud.HurtTime; CamHurtDuration = GMCHud.HurtDuration; CamHurtDir = GMCHud.HurtDir; // the own hurt packet state (MCConnection.cpp:4145)
	}
	else if (CamEnt)
	{
		CamFx.bIsLiving = CamEnt->IsLiving();                                   // entity instanceof LivingEntity (Camera.java:138, :147-151): a boat/minecart gets no hurt tilt
		CamFx.bDeadOrDying = CamEnt->IsLiving() && CamEnt->Health() <= 0.0f;    // isDeadOrDying = health <= 0 (LivingEntity.java:1167-1169)
		CamFx.DeathTime = (float)CamEnt->DeathTime;                             // livingEntity.deathTime (Camera.java:145)
		CamHurtTime = CamEnt->HurtTime;                                         // livingEntity.hurtTime (Camera.java:144); animateHurt sets it to 10 (LivingEntity.java:1894-1898)
		CamHurtDuration = 10;                                                   // animateHurt sets hurtDuration = 10 (LivingEntity.java:1894-1898)
		CamHurtDir = 0.0f;                                                      // LivingEntity.getHurtDir returns 0.0F (LivingEntity.java:1711-1713); a spectated player's animateHurt yaw is not kept in the record
	}
	// Q281: GameRenderer.bobHurt (:337-356) rides the same world pose as bobView (:635-638): a death tilt and a hurt tilt about ZP
	// plus a YP(-rr)/YP(rr) wobble about the vertical. The angles come off the hurt pose matrix (MCCameraFx.cpp:56-76) the same way
	// the bob angles feed Rot below.
	{
		const FMCPose HurtPose = CamFx.HurtTilt(A, (float)CamHurtTime, (float)CamHurtDuration, CamHurtDir, (float)GMCOptions.Get(TEXT("damageTiltStrength")), CamFx.DeathTime);
		GMCHand.HurtPose = HurtPose; // the hand tilts too (GameRenderer.renderItemInHand :385)
		HurtRoll = FMath::RadiansToDegrees(FMath::Atan2((double)-HurtPose.M[0][1], HurtPose.M[0][0]));    // net ZP roll (GameRenderer.java:342, :354-355)
		HurtPitch = FMath::RadiansToDegrees(FMath::Atan2((double)-HurtPose.M[1][2], HurtPose.M[2][2]));   // XP part of the wobble (:352-355)
		HurtYaw = FMath::RadiansToDegrees(FMath::Atan2((double)-HurtPose.M[2][0], HurtPose.M[0][0]));     // net YP wobble (:352-355)
	}
	CamFx.FovEffectScale = (float)GMCOptions.Get(TEXT("fovEffectScale"));        // options.fovEffectScale (:240)
	const float V = CamFx.FovAt(A, CamFx.OptionsFov);
	CamFx.Fov = V;                                                               // Camera.java:304 collisionFov = max(this.fov, options.fov)
	if (McCameraType != 0 && Connection)
	{
		// Camera.java:281-293: cameraScale = living.getScale (:284), cameraDistance = CAMERA_DISTANCE attribute (id 11,
		// default 4.0, Attributes.java:35-37, DEFAULT_CAMERA_DISTANCE Camera.java:42); a LivingEntity mount brings its own pair (:290-293).
		float CameraScale = 1.0f, CameraDistance = 4.0f, MountScale = 1.0f, MountDistance = 4.0f;
		// this.entity is the camera entity: a spectated mob brings its own size, distance and mount
		const FMCEntityRecord& CamRec = CamEnt && !bCamSelf ? *CamEnt : Connection->Self;
		if (CamRec.IsLiving())
		{
			CameraScale = CamRec.Scale();                              // living.getScale (:284)
			CameraDistance = (float)CamRec.AttrOr(11, 4.0);            // getAttributeValue(Attributes.CAMERA_DISTANCE) (:285)
		}
		MountScale = CameraScale; MountDistance = CameraDistance; // (:288-289) without a living mount only the own pair counts
		if (CamRec.Vehicle != 0)
			if (const FMCEntityRecord* Mount = Connection->EntityStore.Find(CamRec.Vehicle); Mount && Mount->IsLiving())
			{ MountScale = Mount->Scale(); MountDistance = (float)Mount->AttrOr(11, 4.0); } // (:291-292)
		const float Want = FMCCameraFx::ThirdPersonWant(CameraScale, CameraDistance, MountScale, MountDistance); // max(...) (:295)
		const double PRc = FMath::DegreesToRadians((double)CamPitch), YRc = FMath::DegreesToRadians((double)CamYaw);
		const FVector ViewDir(-FMath::Sin(YRc) * FMath::Cos(PRc), -FMath::Sin(PRc), FMath::Cos(YRc) * FMath::Cos(PRc)); // camera forwards, MC space (as :1593-1596)
		auto Clip = [this](const FVector& From, const FVector& To) -> float
		{
			const FVector Seg = To - From; const float Len = (float)Seg.Size();
			FMCPhysWorld CW; // ClipContext.Block.VISUAL: grass, flowers, torches and glass do not stop the camera
			CW.GetState = [this](int32 X, int32 Y, int32 Z) { return Connection->GetBlockStateAt(X, Y, Z); };
			CW.IsChunkLoaded = [](int32, int32) { return true; };
			const FMCOutlineHit H = Len > 0.0f ? MCPhys_ClipOutline(CW, From, To, 1) : FMCOutlineHit();
			if (!H.bHit) return TNumericLimits<float>::Max(); // Camera.java:313-314 MISS -> MAX_flt
			return (float)(H.Location - From).Size(); // hitResult.getLocation distanceToSqr -> sqrt (Camera.java:315-317)
		};
		Cam = Cam - ViewDir * (double)CamFx.ThirdPersonDistance(Cam, -ViewDir, Want, Clip); // move(-maxZoom, 0, 0) (Camera.java:295, :345-348)
	}
	else if (Connection && McCameraType == 0)
	{
		// Sleeping camera (Camera.java:296-300), first person only (detached false at :275): rotation = bed orientation
		// toYRot - 180, or 0 when null (Direction.toYRot = (ordinal & 3) * 90, Direction.java:311-313), pitch 0, then
		// move(0, 0.15, 0) lifts the camera; yaw-only rotation keeps the up vector vertical so the lift stays on Y (:345-348).
		const FMCMetaValue* SleepV = (CamEnt && !bCamSelf ? *CamEnt : Connection->Self).Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID);
		if (SleepV && SleepV->IntVal != 0) // LivingEntity.isSleeping = getSleepingPos().isPresent (:3772-3774)
		{
			const int32 Bed = MCBody_BedOrientation(CamEnt && !bCamSelf ? *CamEnt : Connection->Self); // getBedOrientation (:3851-3854), Direction ordinal (data3d), 0 null
			static const int8 BedData2D[6] = { 0, 0, 2, 0, 1, 3 };              // Direction.java:32-37 data2d per ordinal: NORTH 2, SOUTH 0, WEST 1, EAST 3
			CamYaw = FMCCameraFx::SleepingYaw(Bed != 0, (float)(BedData2D[Bed] & 3) * 90.0f); // toYRot = (data2d & 3) * 90 (Direction.java:311-313), minus 180 or 0 (Camera.java:298)
			CamPitch = 0.0f;
			Cam.Y += 0.15;                                                      // move(0, 0.15, 0) (Camera.java:299)
		}
	}

	{ static double Was = 0.0; const double Is = FPlatformTime::Seconds(); MCEnter_Tick((float)(Is - Was), WasInputKeyJustPressed(EKeys::AnyKey)); Was = Is; double Ey = CamYaw, Ep = CamPitch; MCEnter_Camera(Cam, Ey, Ep, Feet); CamYaw = (float)Ey; CamPitch = (float)Ep; } // the arrival in a world
	// Camera.calculateFogType (:446-472) at the aligned camera position with the final rotation basis of setRotation
	// (:350-356): forwards (-sin y cos p, -sin p, cos y cos p), up (-sin y sin p, cos p, cos y sin p), left (cos y, 0, sin y)
	// from base vectors (0,0,-1)/(0,1,0)/(-1,0,0) (:43-45). The result feeds the fluid factor of the NEXT frame (:102 before :109).
	GMCHudViewX = (float)CamPitch; GMCHudViewY = (float)CamYaw;
	uint8 FogNew = MCFOG_NONE;                                                   // Camera.java:471, no world yet
	if (Connection)
	{
		const double PRf = FMath::DegreesToRadians((double)CamPitch), YRf = FMath::DegreesToRadians((double)CamYaw);
		const FVector FogFwd(-FMath::Sin(YRf) * FMath::Cos(PRf), -FMath::Sin(PRf), FMath::Cos(YRf) * FMath::Cos(PRf));
		const FVector FogUp(-FMath::Sin(YRf) * FMath::Sin(PRf), FMath::Cos(PRf), FMath::Cos(YRf) * FMath::Sin(PRf));
		const FVector FogLeft(FMath::Cos(YRf), 0.0, FMath::Sin(YRf));
		auto FogProbe = [this](const FVector& Pos) -> FMCFogProbe
		{
			FMCFogProbe Out;
			const int32 BX = FMath::FloorToInt32(Pos.X), BY = FMath::FloorToInt32(Pos.Y), BZ = FMath::FloorToInt32(Pos.Z);
			const FMCPhysState& S = FMCPhysicsData::Get().State(Connection->GetBlockStateAt(BX, BY, BZ));
			const FMCPhysState& Above = FMCPhysicsData::Get().State(Connection->GetBlockStateAt(BX, BY + 1, BZ));
			Out.Fluid = S.Fluid;
			// getHeightForCamera (FluidState.java:62-71): source under a sturdy roof -> 1.0 (port convention MCPhysics.cpp:379),
			// else getHeight = same fluid above ? 1.0 : Amount/9 (FlowingFluid.java:470-472, MCPhysics.cpp:320-323).
			Out.Height = (float)(S.Amount == 8 && !S.Falling && Above.Sturdy(0) ? 1.0 : (Above.Fluid == S.Fluid ? 1.0 : S.Amount / 9.0f));
			Out.bPowderSnow = S.Special == MCSP_POWDER_SNOW;                    // state.is(Blocks.POWDER_SNOW) (Camera.java:464-465)
			return Out;
		};
		FogNew = FMCCameraFx::CalculateFogType(Cam, FogFwd, FogUp, FogLeft, (float)(int32)CVarMcFov.GetValueOnGameThread(), CamFx.AspectRatio, FogProbe);
		GMCCameraFog = McCameraType != 0 ? (int32)FogNew : -1; CamFx.bFogLavaOrWater = FogNew == MCFOG_LAVA || FogNew == MCFOG_WATER;  // Camera.java:247-250 fluid factor
	}

	// GameRenderer.renderLevel :644-653 with the INTERPOLATED intensities of LevelExtractor.java:419-420 (Mth.lerp(oPortal, portal,
	// partialTicks) / getEffectBlendFactor(NAUSEA, worldPartialTicks)) and the spinning angle of LocalPlayer.getSpinningEffectAngle
	// (:974-976); FMCSpinSceneExtension multiplies the warp into the main view projection, the hand mesh undoes it (MCHand.cpp).
	MCEnsureSpinExtension();
	const float McSpinScale = (float)GMCOptions.Get(TEXT("screenEffectScale"));   // optionsState.screenEffectScale (GameRenderer.java:641)
	const float McPortal = FMath::Lerp(GMCHud.PortalO, GMCHud.Portal, A);         // LevelExtractor.java:419
	const float McNausea = FMath::Lerp(GMCHud.NauseaO, GMCHud.Nausea, A);         // LevelExtractor.java:420
	const FMCPose McSpinPose = CamFx.Nausea(McSpinScale, McPortal, McNausea, CamFx.SpinningAngle(A)); // GameRenderer.java:644-652, angle = getSpinningEffectAngle (LocalPlayer.java:974-976)
	GMCSpinWarp.bActive = FMath::Max(McPortal, McNausea) * (McSpinScale * McSpinScale) > 0.0f; // spinningEffectIntensity > 0 (GameRenderer.java:644-645)
	GMCSpinWarp.Warp = MCSpinWarpFromPose(McSpinPose);
	GMCSpinWarp.InvWarp = GMCSpinWarp.Warp.Inverse();

	const double YRd = FMath::DegreesToRadians((double)CamYaw);
	const float UEYaw = (float)FMath::RadiansToDegrees(FMath::Atan2(FMath::Cos(YRd), -FMath::Sin(YRd))); // = MC yaw + 90
	// bobView moves the world, so the camera moves the other way; +pitch tips the view down, +roll turns the picture counter-clockwise.
	// The hurt pose angles (Q281 above) join the same way (GameRenderer.java:635-640 applies both to one pose stack).
	const FRotator Rot(-CamPitch - BobPitch - HurtPitch, UEYaw + HurtYaw, Roll + HurtRoll);
	const FVector RightV = FRotationMatrix(FRotator(-CamPitch, UEYaw, 0.0f)).GetScaledAxis(EAxis::Y), UpV = FRotationMatrix(FRotator(-CamPitch, UEYaw, 0.0f)).GetScaledAxis(EAxis::Z);
	const FVector CamUE = FVector(Cam.X, Cam.Z, Cam.Y) * 100.0 - (RightV * Right + UpV * Up) * 100.0;
	const FVector FeetUE = FVector(Feet.X, Feet.Z, Feet.Y) * 100.0;
	MCPawn->BaseEyeHeight = (float)(CamUE.Z - FeetUE.Z); // the engine places the view at actor + BaseEyeHeight
	MCPawn->SetActorLocation(FVector(CamUE.X, CamUE.Y, FeetUE.Z), false, nullptr, ETeleportType::TeleportPhysics);
	MCPawn->SetActorRotation(Rot);
	SetControlRotation(Rot);
	if (GMCViewLogLeft > 0)
	{
		FVector Ride = FVector::ZeroVector; float RideYaw = 0.0f; const FMCEntityRecord* RideRec = nullptr;
		if (Connection) for (const auto& E : Connection->EntityStore.Entities) if (E.Value.Passengers.Contains(Connection->JoinGamePlayerId)) RideRec = &E.Value;
		if (RideRec) { RideYaw = RideRec->Yaw; if (const auto* RideActor = EntityActors.Find(RideRec->Eid); RideActor && *RideActor) Ride = (*RideActor)->LerpAt(*RideRec, A); }
		GMCViewLogRows.Add(FString::Printf(TEXT("VIEWLOG %.5f %.4f cam %.5f %.5f %.5f rot %.4f %.4f %.4f hurt %d %.4f ride %.5f %.5f %.5f %.3f"), FPlatformTime::Seconds(), A, CamUE.X / 100.0, CamUE.Z / 100.0, CamUE.Y / 100.0, Rot.Pitch, Rot.Yaw, Rot.Roll, GMCHud.HurtTime, HurtRoll, Ride.X, Ride.Y, Ride.Z, RideYaw));
		if (--GMCViewLogLeft == 0) { for (const FString& Row : GMCViewLogRows) UE_LOG(LogMCUnreal, Display, TEXT("%s"), *Row); GMCViewLogRows.Reset(); UE_LOG(LogMCUnreal, Display, TEXT("VIEWLOG end")); }
	}

	if (PlayerCameraManager)
	{
		// Camera.calculateFov is vertical; Unreal takes the horizontal angle of a 16:9 view and keeps the vertical one.
		// V is the single CamFx.FovAt result from the align block above (death zoom + fluid factor included).
		PlayerCameraManager->DefaultAspectRatio = 16.0f / 9.0f; // the shape the angle below belongs to; with the engine's 4:3 the picture was 86 degrees high instead of 70 (CameraStackTypes.cpp:327-335)
		PlayerCameraManager->SetFOV(FMath::RadiansToDegrees(2.0f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(FMath::Min(V + MCEnter_Fov(), 130.0f)) * 0.5f) * (16.0f / 9.0f))));
		if (McCameraType == 0 && !MCEnter_Hides()) McDrawHand(A, CamUE, Rot, V); else if (HandMesh) HandMesh->SetVisibility(false); // first person only (GameRenderer.java:373-379 cameraType.isFirstPerson)
	}
	MCGpuModels::Who(1ull << 41); /* the own body tells the smoothing where it was, as every mob does: without that DLSS and TSR dragged it along with the camera, and it was blurry in third person */
	MCOwnBody_Draw(GetWorld(), A, McShowOwnBody() && !MCEnter_Hides() && (GMCPlayer.CameraEntityId == 0 || (Connection && GMCPlayer.CameraEntityId == Connection->JoinGamePlayerId))); /* LevelExtractor.java:269: the own body is not drawn while another entity is the camera */ // Q66: third-person body, hidden inside when F5 is off / spectator / death screen MCGpuModels::Who(0);
}

void AMCUnrealPlayerController::SetMcTransform(double X, double Y, double Z, float Yaw, float Pitch)
{
	// TEXA4: MC-space state setter for the P2 spot-teleport loop (MCWorldManager). The loop moved
	// the pawn + control rotation but never touched McX/Y/Z, so TickMcGame's per-tick pawn slam
	// (:537-547) yanked the pawn straight back to the stale MC state. Mirror HandleTeleport's state
	// writes here (minus the pawn/camera work the spot loop already does).
	McX = X; McY = Y; McZ = Z; McYaw = Yaw; McPitch = Pitch; bMcStateValid = true;
	McFallSpeed = 0.0f;
	McHoldY = Y;
}

// Vanilla-style player AABB horizontal collision: m264 Entity PLAYER_WIDTH=0.6 (half 0.3),
// PLAYER_HEIGHT=1.8. Tests every full-cube block (GetBlockStateAt != 0 = solid) the AABB
// [X-0.3, X+0.3] x [Y, Y+1.8] x [Z-0.3, Z+0.3] would intersect at candidate (X, Z).
// Full-cube approximation (same as MCRaycastBlocks MCBlockInteractor.cpp:80-81): no slab/shape
// handling, no auto-jump step-up. WHY: without it the fly cam walked through the wall at
// (-470,69,265) while the server player was blocked by it -> position divergence -> silent
// ServerGamePacketListenerImpl.handlePlayerPositionChange :1220 teleport(start) flood (~6Hz).
static bool MCPlayerColumnBlocked(const UMCConnection& Conn, double X, double Z, double Y)
{
	const double HalfW = 0.3 - 1.0e-4; // tiny shrink so exact-boundary contact doesn't count as overlap
	const int32 X0 = FMath::FloorToInt32(FMath::FloorToDouble(X - HalfW));
	const int32 X1 = FMath::FloorToInt32(FMath::FloorToDouble(X + HalfW));
	const int32 Z0 = FMath::FloorToInt32(FMath::FloorToDouble(Z - HalfW));
	const int32 Z1 = FMath::FloorToInt32(FMath::FloorToDouble(Z + HalfW));
	const int32 Y0 = FMath::FloorToInt32(FMath::FloorToDouble(Y));
	const int32 Y1 = FMath::FloorToInt32(FMath::FloorToDouble(Y + 1.8 - 1.0e-4));
	for (int32 BY = Y0; BY <= Y1; ++BY)
		for (int32 BX = X0; BX <= X1; ++BX)
			for (int32 BZ = Z0; BZ <= Z1; ++BZ)
				if (Conn.GetBlockStateAt(BX, BY, BZ) != 0) return true;
	return false;
}

// DirectionalSoundInstance: position = camera position + Vec3.directionFromRotation(xAngle, yAngle) * 10, reset every tick
// (DirectionalSoundInstance.java:21-35); direction (ySin * xCos, xSin, yCos * xCos) with yCos = cos(-rotY * PI/180 - PI),
// ySin = sin(-rotY * PI/180 - PI), xCos = -cos(-rotX * PI/180), xSin = sin(-rotX * PI/180) (Vec3.java:271-277)
struct MCFlashSound : FMCSoundInstance
{
	float XA = 0.0f, YA = 0.0f; // xAngle / yAngle (EndFlashState.java:33-34)
	MCFlashSound(int64 InSeed) : FMCSoundInstance(TEXT("weather.end_flash"), EMCSoundSource::Weather, 1.0f, 1.0f, InSeed) { bTicking = true; bLinear = false; } // attenuation NONE (DirectionalSoundInstance.java:29)
	void Reposition(double CamX, double CamY, double CamZ)
	{
		const double YR = FMath::DegreesToRadians(-(double)YA) - UE_DOUBLE_PI, XR = FMath::DegreesToRadians(-(double)XA);
		const double YCos = FMath::Cos(YR), YSin = FMath::Sin(YR), XCos = -FMath::Cos(XR), XSin = FMath::Sin(XR);
		Pos = FVector(CamX + YSin * XCos * 10.0, CamY + XSin * 10.0, CamZ + YCos * XCos * 10.0);
	}
	void Tick() override { Reposition(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + (double)GMCPlayer.EyeHeight(), GMCPlayer.Pos.Z); } // the mainCamera position follows the player eye (ClientLevel.java:327)
};

// One 20Hz game tick. MC view vector (m264 Mth/Entity): x = -sin(yaw)*cos(pitch),
// y = -sin(pitch), z = cos(yaw)*cos(pitch); yaw 0 = south (+Z), CW.
void AMCUnrealPlayerController::TickMcGame()
{
	if (!Connection || !bMcStateValid) return;

	// Minecraft.tick:1902-1906: tickRateManager().tick() runs at the head of every client tick, before the
	// runsNormally gates further down read it (ClientLevel.tick :306 via level.tick :1966, animateTick :1981,
	// particleEngine :1986, GameRenderer.tick :296).
	GMC264TickRateManager.Tick();

	// Q239: previous player mode for F3+N / F4 (MultiPlayerGameMode.getPreviousPlayerMode — the mode
	// before the last JoinGame change; MCConnection.cpp:2723 sets JoinGameGameType on 0x23).
	if ((int32)Connection->JoinGameGameType != McLastSeenGameMode) { McPrevGameMode = McLastSeenGameMode >= 0 ? McLastSeenGameMode : Connection->JoinGamePrevType; McLastSeenGameMode = Connection->JoinGameGameType; }
	MCDTickDebugCrash(); // Q239: KeyboardHandler.tick :654-687 debug crash countdown — the Java tick runs per game tick, same 20Hz rate here

	// Minecraft.java:1954-1961: once, on the first tick in a world of a multiplayer server, add the social interactions
	// toast and set + save options.joinedFirstServer. The !pause gate (:1955) is moot: only the integrated server can
	// pause, and a world of the own bundled server counts as single player (Minecraft.java:2008-2010 isMultiplayerServer;
	// MCMainMenu.cpp:1619 connects 127.0.0.1:25600 for single player; GMCConnectHost/Port = that address, :492-496).
	if (GMCOptions.Get(TEXT("joinedFirstServer")) <= 0.0 && !(GMCConnectHost == TEXT("127.0.0.1") && GMCConnectPort == MCOwnWorldPort()))
	{
		GMCHud.Toasts.AddSocialInteractionsToast();                          // gui.addSocialInteractionsToast() (Gui.java:353-365)
		GMCOptions.Set(TEXT("joinedFirstServer"), 1.0);                      // options.joinedFirstServer = true (:1959)
		GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));    // options.save() (:1960)
	}

	MCTutorialTick(this, Act); // Q363: tutorial.tick() (Minecraft.java:1963, right after the social toast :1957-1961); Act carries the destroy progress for PunchTreeTutorialStepInstance.onDestroyBlock

	{
		FMCEnvironment& Env = FMCEnvironment::Get();
		// Biome at the camera, by the id order the server synced.
		const int32 EX = FMath::FloorToInt32(McX), EY = FMath::FloorToInt32(McY + (double)GMCPlayer.EyeHeight()), EZ = FMath::FloorToInt32(McZ);
		if (const FMCChunk* C = Connection->Chunks.Find(((int64)(EX >> 4) << 32) | (uint32)(EZ >> 4)))
		{
			const int32 Sec = FMath::Clamp((EY >> 4) - C->MinSectionY, 0, C->Biomes.Num() - 1);
			const TArray<TPair<FString, FNbtTag>>* Reg = Connection->Registries.Find(TEXT("minecraft:worldgen/biome"));
			if (C->Biomes.IsValidIndex(Sec) && Reg)
			{
				const int32 Id = (int32)C->Biomes[Sec].GetStateId(EX & 15, EY & 15, EZ & 15);
				if (Reg->IsValidIndex(Id)) Env.SetBiome((*Reg)[Id].Key);
				FMCEnvironment::FBiomeMix Mix; const FMCChunk* Last = C; // camera.attributeProbe.tick: 216 cells of 4 blocks around the camera, for soft borders between biomes
				FMCEnvironment::SampleBiomes(FVector(McX, McY + (double)GMCPlayer.EyeHeight(), McZ), [&](int32 X, int32 Y, int32 Z) -> const FString*
				{
					if (!Last || Last->ChunkX != (X >> 4) || Last->ChunkZ != (Z >> 4)) Last = Connection->Chunks.Find(((int64)(X >> 4) << 32) | (uint32)(Z >> 4));
					const int32 B = Last ? Last->GetBiomeId(X & 15, Y, Z & 15) : -1; return Reg->IsValidIndex(B) ? &(*Reg)[B].Key : nullptr;
				}, Mix);
				if (Mix.Num()) Env.SetBiomeMix(Mix);
			}
		}
		Env.Tick();
		if (Env.FlashStartedThisTick() && GMCGameScreens.Kind != FMCGameScreens::EKind::Win) // ClientLevel.java:317-334: the flash-start whoosh plays delayed 30 ticks unless the win screen is up
		{
			const TSharedRef<MCFlashSound> S = MakeShared<MCFlashSound>(MCSoundManager::Rand()); // level.random (ClientLevel.java:326)
			const FVector3f FA = Env.EndFlash(); S->XA = FA.Y; S->YA = FA.Z; // getXAngle / getYAngle (ClientLevel.java:328-329, EndFlashState.java:33-34)
			S->Reposition(McX, McY + (double)GMCPlayer.EyeHeight(), McZ); // setPosition at creation (DirectionalSoundInstance.java:21,24-29)
			FMCSoundEngine::Get().PlayDelayed(S, 30); // EndFlashState.SOUND_DELAY_IN_TICKS = 30 (EndFlashState.java:7)
		}
		if (GMC264TickRateManager.RunsNormally()) { if (!MCOptions_Potato() || Env.GetGameTime() % 5 == 0) MCAtlas_TickAnimations(Env.GetGameTime()); MCItemModels::TickSheet(Env.GetGameTime()); } // Minecraft.runTick:1230-1234: atlasManager.tick inside the isLevelRunningNormally gate
		MCSpecial::Tick(FVector(McX, McY, McZ), GetWorld()->GetSubsystem<UMCWorldManager>());
		Env.bSpectator = GMCPlayer.bSpectator;
		const int32 DarkPre = Env.Effects.Darkness; // value the MCEnvironment.cpp:312 ramp uses before :313 decrements it
		Env.TickPlayer(GMCPlayer.bEyeInWater, GMCPlayer.ConduitPower >= 0 ? 1 : 0); // hasEffect(CONDUIT_POWER): ConduitPower is the amplifier or -1 (MCPhysics.h:133-134)
		// Q280 gamma + darknessEffectScale -> Env.Brightness (consumed by FMCEnvironment::Lightmap,
		// MCEnvironment.cpp:232). LightmapRenderStateExtractor.java:67-70: brightness =
		// max(0, gamma - effectBlendFactor(DARKNESS) * darknessEffectScale). Env.DarknessBlend is
		// private (MCEnvironment.h:85): replica of the MCEnvironment.cpp:312 ramp (±1/22 per
		// TickPlayer, clamp 0..1) on the same pre-decrement Effects.Darkness — same cadence
		// (only caller is this line), same inputs, no drift. Default gamma 0.5 + blend 0 -> 0.5 =
		// the previous fixed Brightness default (MCEnvironment.h:64).
		static float GDarknessBlendReplica = 0.0F;
		GDarknessBlendReplica = FMath::Clamp(GDarknessBlendReplica + (DarkPre != 0 ? 1.0F : -1.0F) / 22.0F, 0.0F, 1.0F);
		Env.Brightness = FMath::Max(0.0F, (float)GMCOptions.Get(TEXT("gamma")) - GDarknessBlendReplica * (float)GMCOptions.Get(TEXT("darknessEffectScale")));
		if (UMCWorldManager* WM = GetWorld()->GetSubsystem<UMCWorldManager>()) AMCSkyActor::EyeSkyLight = WM->GetSkyLight(EX, EY, EZ);
		Env.RenderDistance = FMath::Max(MCFarDistance(), FMath::Max(2, FMath::Min(MCRenderDistanceOption(), Connection->JoinGameChunkRadius)));
	}
	const bool bPhysics = CVarMcPhysics.GetValueOnGameThread() != 0 && FMCPhysicsData::Get().IsLoaded();
	// Simulated walking (debug cvar): 0.05 blocks/tick along the ground-plane forward vector,
	// with vanilla-style AABB horizontal collision + per-axis slide (MCPlayerColumnBlocked above).
	// No auto-jump/step-up (documented approximation): a 1-block step blocks the player.
	if (!bPhysics && CVarTestMove.GetValueOnGameThread() != 0)
	{
		const double YR = FMath::DegreesToRadians((double)McYaw);
		const double StepX = -FMath::Sin(YR) * 0.05;
		const double StepZ = FMath::Cos(YR) * 0.05;
		const bool bBlockedX = MCPlayerColumnBlocked(*Connection, McX + StepX, McZ, McY);
		const bool bBlockedZ = MCPlayerColumnBlocked(*Connection, McX, McZ + StepZ, McY);
		if (!bBlockedX) McX += StepX;
		if (!bBlockedZ) McZ += StepZ;
		// B123 walk-collision debug: dump state once per second.
		static int32 WalkDbgTick = 0;
		if (++WalkDbgTick >= 20)
		{
			WalkDbgTick = 0;
			const int32 CX0 = FMath::FloorToInt32(FMath::FloorToDouble(McX + StepX - 0.2999));
			const int32 CZ0 = FMath::FloorToInt32(FMath::FloorToDouble(McZ - 0.2999));
			const int32 CY0 = FMath::FloorToInt32(FMath::FloorToDouble(McY));
			UE_LOG(LogMCUnreal, Log, TEXT("WALKDBG pos=(%.4f,%.4f,%.4f) yaw=%.2f step=(%.4f,%.4f) blockedX=%d blockedZ=%d cells(y%d..%d,x%d..%d,z%d..%d)=%d%d%d%d%d%d%d%d"),
				McX, McY, McZ, McYaw, StepX, StepZ, bBlockedX ? 1 : 0, bBlockedZ ? 1 : 0,
				CY0, CY0 + 1, CX0, CX0 + 1, CZ0, CZ0 + 1,
				Connection->GetBlockStateAt(CX0, CY0, CZ0), Connection->GetBlockStateAt(CX0 + 1, CY0, CZ0),
				Connection->GetBlockStateAt(CX0, CY0, CZ0 + 1), Connection->GetBlockStateAt(CX0 + 1, CY0, CZ0 + 1),
				Connection->GetBlockStateAt(CX0, CY0 + 1, CZ0), Connection->GetBlockStateAt(CX0 + 1, CY0 + 1, CZ0),
				Connection->GetBlockStateAt(CX0, CY0 + 1, CZ0 + 1), Connection->GetBlockStateAt(CX0 + 1, CY0 + 1, CZ0 + 1));

			// Session-9: raw storage probe for the section under the player. The Conn copy is only
			// ever written by the chunk parse (server block updates + the Run-25 WM fill write the
			// WorldManager's copy). If stXor/c120/c142 change while SECPKT/BLOCK_UPDATE/CHUNK REPLACE
			// logs stay silent, the mutation is heap corruption from unowned World/Render code.
			// c120 = corridor cell (-471,69,266) in chunk (-30,16) sec[8] (bits=5, VPL=12, Index 1449);
			// c142 = (-471,70,266) (Index 1705). Generic for whatever chunk/section the player is in.
			const int64 DKey = ((int64)(CX0 >> 4) << 32) | (uint32)(CZ0 >> 4);
			if (const FMCChunk* DC = Connection->Chunks.Find(DKey))
			{
				const int32 DSIdx = (CY0 >> 4) - DC->MinSectionY;
				if (DC->Sections.IsValidIndex(DSIdx))
				{
					const FMCSection& DS = DC->Sections[DSIdx];
					uint64 DXor = 0;
					for (uint64 L : DS.Storage) DXor ^= L;
					UE_LOG(LogMCUnreal, Log, TEXT("SECDUMP chunk=(%d,%d) sec[%d] nonEmpty=%u bits=%d palN=%d stN=%d stXor=%llu c120=%llu c142=%llu"),
						CX0 >> 4, CZ0 >> 4, DSIdx, DS.NonEmptyCount, DS.StorageBits, DS.Palette.Num(), DS.Storage.Num(), DXor,
						DS.Storage.IsValidIndex(120) ? (unsigned long long)DS.Storage[120] : 0ull,
						DS.Storage.IsValidIndex(142) ? (unsigned long long)DS.Storage[142] : 0ull);
				}
			}
		}
	}
	// Simulated look rotation (rot packets).
	const float Spin = CVarTestSpin.GetValueOnGameThread();
	if (Spin != 0.0f)
	{
		McYaw = FMath::Fmod(McYaw + Spin * 0.05f, 360.0f);
		if (McYaw < 0.0f) McYaw += 360.0f;
	}
	// P4 gate harness: absolute pitch applied on cvar change (see CVarTestPitch).
	{
		static float LastPitchApplied = 0.0f;
		const float PitchNow = CVarTestPitch.GetValueOnGameThread();
		if (PitchNow != LastPitchApplied)
		{
			McPitch = FMath::Clamp(PitchNow, -90.0f, 90.0f);
			LastPitchApplied = PitchNow;
		}
	}

	// TEXA4 T4: one-shot teleport on cvar change (mc.test.tp "X Y Z [yaw pitch]", MC coords).
	// HandleTeleport sets McX/Y/Z + bMcStateValid, moves the pawn (TeleportPhysics), applies
	// control rotation, and re-centers WM->SetPlayerChunk — same path as a server 0x4A packet.
	// Consume-on-change: the cvar is cleared after firing so the next set always fires once.
	{
		static FString LastTpSent;
		const FString TpNow = CVarTestTp.GetValueOnGameThread();
		if (!TpNow.IsEmpty() && TpNow != LastTpSent)
		{
			LastTpSent = TpNow;
			TArray<FString> Parts;
			TpNow.TrimStartAndEnd().ParseIntoArray(Parts, TEXT(" "));
			if (Parts.Num() >= 3)
			{
				const double TX = FCString::Atof(*Parts[0]);
				const double TY = FCString::Atof(*Parts[1]);
				const double TZ = FCString::Atof(*Parts[2]);
				const float TYaw = Parts.Num() >= 4 ? FCString::Atof(*Parts[3]) : McYaw;
				const float TPitch = Parts.Num() >= 5 ? FCString::Atof(*Parts[4]) : McPitch;
				HandleTeleport(TX, TY, TZ, TYaw, TPitch);
				UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T4: mc.test.tp fired -> MC(%.1f,%.1f,%.1f) yaw=%.1f pitch=%.1f"),
					TX, TY, TZ, TYaw, TPitch);
			}
			CVarTestTp.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
		}
	}

	// Client gravity + ground snap (vanilla-style client physics prediction).
	// WHY: the server respawn placed the player at y=69.1 while the ground surface (stone top at
	// y=68) is 69.0. With the old hardcoded onGround=true fly cam the client sent y=69.1 forever;
	// the server player gravity-fell below it every tick, the move packets snapped it back into the
	// stone, movedDist stayed < 0.0625 (fail=false, NO "moved wrongly" warn) but
	// isEntityCollidingWithAnythingNew=true -> ServerGamePacketListenerImpl.handlePlayerPositionChange
	// :1220 silent teleport(start) -> 0x4A flood at accept-RTT rate (~7-8.5Hz, 484 teleports/66s).
	// Gravity: vy = (vy - 0.08) * 0.98 per tick (matches server LivingEntity travel; observed server
	// Motion y=-0.0784 = -0.08*0.98). Ground = top of highest solid block under the feet
	// (GetBlockStateAt != 0, full-cube approximation, same as MCRaycastBlocks MCBlockInteractor.cpp:80-81;
	// unloaded chunks report air -> player falls through, documented). Stepping into a taller block
	// snaps McY up instantly (no step animation, full-cube approximation).
	if (bPhysics) { TickMcActions(); TickMcPhysics(); }
	else if (Connection)
	{
		const int32 BX = FMath::FloorToInt32(FMath::FloorToDouble(McX));
		const int32 BZ = FMath::FloorToInt32(FMath::FloorToDouble(McZ));
		double GroundY = -64.0; // world bottom fallback (void floor)
		for (int32 BY = FMath::FloorToInt32(FMath::FloorToDouble(McY)); BY >= -64; --BY)
		{
			if (Connection->GetBlockStateAt(BX, BY, BZ) != 0)
			{
				GroundY = static_cast<double>(BY) + 1.0;
				break;
			}
		}
		// TEXA4 void-hold: GroundY==-64 is the "no solid block found" fallback (empty/unloaded chunk
		// store at join, before the first chunk arrives). Without a clamp the player free-fell from
		// the placed height (~y=70) to the void floor (-6400uu) in ~5s and sat there until the grass
		// 0x09 fill / respawn burst populated the store (run39: Pawn Z pinned -6400.000 from 13:44:19).
		// Hover at the placed height instead; the instant a real surface is reported the normal
		// branches below take over and snap McY to it.
		if (FMath::IsNearlyEqual(GroundY, -64.0))
		{
			if (McY < McHoldY) { McY = McHoldY; }
			McFallSpeed = 0.0f;
			bMcOnGround = true;
		}
		else if (McY > GroundY + 1.0e-4)
		{
			// Airborne: apply gravity, land when reaching the ground surface.
			McFallSpeed = static_cast<float>((static_cast<double>(McFallSpeed) - 0.08) * 0.98);
			McY += McFallSpeed;
			bMcOnGround = false;
			if (McY <= GroundY)
			{
				McY = GroundY;
				McFallSpeed = 0.0f;
				bMcOnGround = true;
			}
		}
		else
		{
			// Standing on (or embedded in) the ground: snap to surface.
			McY = GroundY;
			McFallSpeed = 0.0f;
			bMcOnGround = true;
		}
	}

	// Feed the connection (TickSendPosition inside compares against last-sent state).
	Connection->SetClientTransform(McX, McY, McZ, McYaw, McPitch, bMcOnGround);

	// Keep the pawn in sync so screenshots/camera match the MC position.
	const FVector UELoc(McX * 100.0, McZ * 100.0, McY * 100.0);
	const double YRd = FMath::DegreesToRadians((double)McYaw);
	const float UEEYaw = (float)FMath::Atan2(FMath::Cos(YRd), -FMath::Sin(YRd)) * (180.0 / PI);
	// UE rotator pitch is positive-up; McPitch is MC xRot convention positive-down.
	const FRotator UERot((float)-FMath::Clamp(McPitch, -90.f, 90.f), UEEYaw, 0.f);
	if (APawn* MCPawn = bPhysics ? nullptr : GetPawn())
	{
		MCPawn->SetActorLocation(UELoc, false, nullptr, ETeleportType::TeleportPhysics);
		MCPawn->SetActorRotation(UERot);
		SetControlRotation(UERot);
	}

	// Block interaction FSM (20Hz). Eye height 1.62 standing (m264 Entity.getEyeHeight :3591,
	// player dimensions-based; approximation documented).
	const FVector Eye(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
	const double PR = FMath::DegreesToRadians((double)McPitch);
	const double YR2 = FMath::DegreesToRadians((double)McYaw);
	const FVector Dir(
		-FMath::Sin(YR2) * FMath::Cos(PR),
		-FMath::Sin(PR),
		FMath::Cos(YR2) * FMath::Cos(PR));

	UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	Interactor.SetMode(CVarInteract.GetValueOnGameThread());
	Interactor.Tick(Connection, WM, Eye, Dir,
		4.5f, // m264 Player.DEFAULT_BLOCK_INTERACTION_RANGE (Player.java :138)
		CVarTestHold.GetValueOnGameThread() != 0,
		CVarTestDestroyRate.GetValueOnGameThread(),
		CVarTestPlaceEvery.GetValueOnGameThread(),
		CVarTestSlot.GetValueOnGameThread());

	// TASK-COMBAT: viewmodel + block outline + attack/eat/death FSMs (one 20Hz step).
	MCTickCombat();

	// Wire debug: when mc.test.dumpmove changes to N>0, hex-dump the next N outbound frames.
	static int32 LastDumpMoveVal = -1;
	const int32 DumpNow = CVarTestDumpMove.GetValueOnGameThread();
	if (DumpNow != LastDumpMoveVal)
	{
		LastDumpMoveVal = DumpNow;
		if (DumpNow > 0 && Connection) Connection->StartFrameDump(DumpNow);
	}

	// Chat probe: setting mc.test.chat to a new non-empty value sends it once as
	// ServerboundChatPacket (0x09). Server log echo '<Player> <text>' proves serverbound
	// play dispatch + ID mapping. (Cvar keeps its value; use fresh text per probe.)
	static FString LastChatSent;
	FString ChatNow = CVarTestChat.GetValueOnGameThread();
	if (!ChatNow.IsEmpty() && Connection && ChatNow != LastChatSent)
	{
		LastChatSent = ChatNow;
		UE_LOG(LogMCUnreal, Log, TEXT("CHAT PROBE sending: %s"), *ChatNow);
		Connection->SendChat(ChatNow);
	}
	else if (ChatNow.IsEmpty())
	{
		LastChatSent.Empty();
	}

	// Chat-command probe (see mc.test.cmd cvar comment): ungated SB 0x07 end-to-end test.
	static FString LastCmdSent;
	FString CmdNow = CVarTestCmd.GetValueOnGameThread();
	if (!CmdNow.IsEmpty() && Connection && CmdNow != LastCmdSent)
	{
		LastCmdSent = CmdNow;
		UE_LOG(LogMCUnreal, Log, TEXT("CMD PROBE sending: %s"), *CmdNow);
		Connection->SendChatCommand(CmdNow);
	}
	else if (CmdNow.IsEmpty())
	{
		LastCmdSent.Empty();
	}

	// PlayerLoaded re-send probe (see mc.test.reloaded cvar comment): re-arm the server's
	// client-load timer mid-session to test the hasClientLoaded() movement gate.
	static int32 LastReLoadedVal = -1;
	const int32 ReLoadedNow = CVarTestReLoaded.GetValueOnGameThread();
	if (ReLoadedNow != LastReLoadedVal)
	{
		LastReLoadedVal = ReLoadedNow;
		if (ReLoadedNow > 0 && Connection)
		{
			for (int32 i = 0; i < ReLoadedNow; ++i) Connection->SendPlayerLoaded();
			UE_LOG(LogMCUnreal, Log, TEXT("RELOADED PROBE: sent %d PlayerLoaded(0x2C)"), ReLoadedNow);
		}
	}

	// Ping round-trip probe (see mc.test.ping cvar comment): SB dispatch liveness test.
	static int32 LastPingVal = -1;
	const int32 PingNow = CVarTestPing.GetValueOnGameThread();
	if (PingNow != LastPingVal)
	{
		LastPingVal = PingNow;
		if (PingNow > 0 && Connection)
		{
			const int64 PingBase = FDateTime::Now().ToUnixTimestamp();
			for (int32 i = 0; i < PingNow; ++i) Connection->SendPingRequest(PingBase + i);
			UE_LOG(LogMCUnreal, Log, TEXT("PING PROBE: sent %d PingRequest(0x26) base=%lld"), PingNow, PingBase);
		}
	}

	// Respawn probe (see mc.test.respawn cvar comment): clears waitingForRespawn on a dead-state player.
	static int32 LastRespawnVal = -1;
	const int32 RespawnNow = CVarTestRespawn.GetValueOnGameThread();
	if (RespawnNow != LastRespawnVal)
	{
		LastRespawnVal = RespawnNow;
		if (RespawnNow > 0 && Connection)
		{
			for (int32 i = 0; i < RespawnNow; ++i) Connection->SendClientCommand(0); // 0 = PERFORM_RESPAWN
			MCMCResetToggleKeys(); // LocalPlayer.java:353-356 respawn(): KeyMapping.resetToggleKeys (KeyMapping.java:73-79)
			UE_LOG(LogMCUnreal, Log, TEXT("RESPAWN PROBE: sent %d ClientCommand(0x0C) PERFORM_RESPAWN"), RespawnNow);
		}
	}

	// P4: entity interpolation + actor poses + client-only player model (20Hz).
	TickEntities();
}

// P4: advance entity interpolation one 20Hz tick, push render state to every entity actor, and
// maintain the mc.debug.playermodel client-side steve actor (5 blocks ahead of the camera).
void AMCUnrealPlayerController::TickEntities()
{
	if (!Connection) return;
	FMCEntityStore& Store = Connection->EntityStore;
	Store.bDebugLog = CVarDebugEntities.GetValueOnGameThread() != 0;
	// TickRateManager.tick itself runs at the head of TickMcGame (Minecraft.java:1902-1906); runGameElements
	// = !isFrozen || frozenTicksToRun > 0, then the step counter decrements (TickRateManager.java:56-61).
	// ClientLevel.tickEntities (:467-473) freeze gate inputs: isEntityFrozen (TickRateManager.java:63-65)
	// exempts the Player and the entities the player rides (countPlayerPassengers, Entity.java:3683-3685).
	Store.TickManager = &GMC264TickRateManager;
	Store.PlayerEid = Connection->JoinGamePlayerId;
	Store.PlayerRideChain.Reset();
	{
		FMCEntityRecord* ChainEnt = &Connection->Self; // walk the vehicle chain up from the own player
		for (int32 ChainGuard = 0; ChainEnt->Vehicle != 0 && ChainGuard < 16; ++ChainGuard)
		{
			FMCEntityRecord* ChainNext = Store.Find(ChainEnt->Vehicle);
			if (!ChainNext) break;
			Store.PlayerRideChain.Add(ChainEnt->Vehicle);
			ChainEnt = ChainNext;
		}
	}
	Store.TickInterpolation();

	// P4 debug: client camera state at 2Hz so gates can aim at entities deterministically.
	if (Store.bDebugLog)
	{
		static int32 CamLogTick = 0;
		if (++CamLogTick % 10 == 1)
			UE_LOG(LogMCUnreal, Log, TEXT("CAM pos=(%.2f, %.2f, %.2f) yaw=%.1f pitch=%.1f"),
				McX, McY, McZ, McYaw, McPitch);
	}

	// ================= P4F: mc.ent.* one-shot test cvars =================
	{
		FString S;
		S = CVarEntSpawnPig.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntSpawnPig.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			// Default pos: 5 blocks in front of the eye (same MC-view Dir as mc.debug.playermodel).
			double X = 0.0, Y = 0.0, Z = 0.0, Yaw = (double)McYaw;
			TArray<FString> Parts;
			S.ParseIntoArrayWS(Parts);
			if (Parts.Num() >= 3)
			{
				X = FCString::Atod(*Parts[0]); Y = FCString::Atod(*Parts[1]); Z = FCString::Atod(*Parts[2]);
			}
			else
			{
				const double YR = FMath::DegreesToRadians((double)McYaw);
				X = McX - FMath::Sin(YR) * 5.0; Y = McY; Z = McZ + FMath::Cos(YR) * 5.0;
			}
			if (Parts.Num() >= 4) Yaw = FCString::Atod(*Parts[3]);
			// GA2 stretch: optional mob type + ground flag. "mc.ent.spawnpig X Y Z yaw [type] [ground]"
			// type e.g. zombie/chicken (default pig); ground 0 = airborne (chicken flap, Chicken.java:121-133).
			FString TypeName = TEXT("minecraft:pig");
			if (Parts.Num() >= 5) TypeName = FString::Printf(TEXT("minecraft:%s"), *Parts[4]);
			const bool bGround = Parts.Num() >= 6 ? FCString::Atoi(*Parts[5]) != 0 : true;
			const int32 Eid = GP4FNextSynthEid++;
			FMCEntityRecord& R = *Store.GetOrAdd(Eid);
			R.Eid = Eid;
			R.TypeName = TypeName;
			R.Pos = FVector(X, Y, Z);
			R.DeltaBase = R.Pos;
			R.Yaw = (float)Yaw; R.Pitch = 0.0f; R.HeadYaw = (float)Yaw;
			R.bOnGround = bGround;
			R.LastAnimPos = R.Pos;
			Store.SnapTo(R, R.Pos, R.Yaw, R.Pitch);
			GP4FLastPigEid = Eid;
			SpawnEntityActor(R);
			UE_LOG(LogMCUnreal, Log, TEXT("ENT SPAWNPIG eid=%d pos=(%.2f, %.2f, %.2f) yaw=%.1f (synth — server sends zero ADD_ENTITY)"),
				Eid, X, Y, Z, Yaw);
		}

		S = CVarEntPigDrive.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntPigDrive.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			TArray<FString> Parts;
			S.ParseIntoArrayWS(Parts);
			if (Parts.Num() >= 1) GP4FLastPigEid = FCString::Atoi(*Parts[0]);
			GP4FPigDriveSpeed = Parts.Num() >= 2 ? (float)FCString::Atod(*Parts[1]) : 0.15f;
			UE_LOG(LogMCUnreal, Log, TEXT("ENT PIGDRIVE eid=%d speed=%.3f blocks/tick (0 = stop)"),
				GP4FLastPigEid, GP4FPigDriveSpeed);
		}

		S = CVarEntHurt.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntHurt.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			int32 Eid = GP4FLastPigEid;
			TArray<FString> Parts;
			S.ParseIntoArrayWS(Parts);
			if (Parts.Num() >= 1) Eid = FCString::Atoi(*Parts[0]);
			if (FMCEntityRecord* R = Store.Find(Eid))
			{
				// Mirror of the PLAY_CB_DAMAGE_EVENT dispatch (LivingEntity.java:2071-2082).
				R->HurtTime = 10;
				R->Anim.Speed = 1.5f;          // walkAnimation.setSpeed(1.5F) :2072
				UE_LOG(LogMCUnreal, Log, TEXT("ENT HURT(local) eid=%d hurtTime=10 speed=1.5 ambientReset=-80"), Eid);
			}
			else
			{
				UE_LOG(LogMCUnreal, Warning, TEXT("ENT HURT(local) eid=%d not in store"), Eid);
			}
		}

		S = CVarEntRemove.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntRemove.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			int32 Eid = GP4FLastPigEid;
			TArray<FString> Parts;
			S.ParseIntoArrayWS(Parts);
			if (Parts.Num() >= 1) Eid = FCString::Atoi(*Parts[0]);
			// Mirrors the PLAY_CB_REMOVE_ENTITIES dispatch (ClientboundRemoveEntitiesPacket).
			if (Store.Find(Eid))
			{
				Store.Remove(Eid);
				Connection->OnEntityRemove.ExecuteIfBound(Eid);
				UE_LOG(LogMCUnreal, Log, TEXT("ENT REMOVE(local) eid=%d (store + actor)"), Eid);
			}
			else
			{
				UE_LOG(LogMCUnreal, Warning, TEXT("ENT REMOVE(local) eid=%d not in store"), Eid);
			}
		}

		S = CVarEntSpawnItem.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntSpawnItem.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			double X = McX, Y = McY, Z = McZ;
			int32 ItemId = 1035, Count = 1; // diamond (Items.java declaration-order wire id)
			TArray<FString> Parts;
			S.ParseIntoArrayWS(Parts);
			if (Parts.Num() >= 3) { X = FCString::Atod(*Parts[0]); Y = FCString::Atod(*Parts[1]); Z = FCString::Atod(*Parts[2]); }
			if (Parts.Num() >= 4) ItemId = FCString::Atoi(*Parts[3]);
			if (Parts.Num() >= 5) Count = FCString::Atoi(*Parts[4]);
			const int32 Eid = GP4FNextSynthEid++;
			FMCEntityRecord& R = *Store.GetOrAdd(Eid);
			R.Eid = Eid;
			R.TypeName = TEXT("minecraft:item");
			R.Pos = FVector(X, Y, Z);
			R.DeltaBase = R.Pos;
			R.bOnGround = true;
			R.LastAnimPos = R.Pos;
			R.Anim.BobOffset = FMath::FRandRange(0.0f, 2.0f * PI); // ItemEntity.java:55 bobOffs = random.nextFloat()*2PI
			FMCMetaValue& MV = R.Metadata.FindOrAdd(0); // ItemEntity synched data key 0 = DATA_ITEM
			MV.SerializerId = 7;                          // EntityDataSerializers ITEM_STACK
			MV.ItemId = ItemId;
			MV.ItemCount = Count;
			Store.SnapTo(R, R.Pos, R.Yaw, R.Pitch);
			SpawnEntityActor(R);
			UE_LOG(LogMCUnreal, Log, TEXT("ENT SPAWNITEM eid=%d item=%d count=%d pos=(%.2f, %.2f, %.2f) (synth)"),
				Eid, ItemId, Count, X, Y, Z);
		}

		// --- GA6: client-side block synthesis (server sends no 0x09, no level events, and the
		// join chunk serializes all sections empty — see mc.ent.seedpad cvar text). ---
		S = CVarEntSeedPad.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntSeedPad.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			const int32 CX = -30, CZ = 17; // the only chunk this server ever delivered
			const int64 Key = ((int64)CX << 32) | (uint32)CZ; // same key formula as 0x2F dispatch (MCConnection.cpp)
			UMCWorldManager* WMSeed = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
			int32 Placed = 0;
			auto SeedOne = [&](int32 WX, int32 WY, int32 WZ, uint32 StateId)
			{
				if (WMSeed) WMSeed->SetBlockState(WX, WY, WZ, StateId); // visual remesh (MCWorldManager.cpp:232)
				++Placed;
			};
			for (int32 Z = 283; Z <= 285; ++Z)
				for (int32 X = -475; X <= -473; ++X)
					SeedOne(X, 72, Z, 1);    // stone (GMCBlockStateNames[1])
			SeedOne(-472, 72, 284, 5543);    // chest (GMCBlockStateNames[5543])
			UE_LOG(LogMCUnreal, Log, TEXT("ENT SEEDPAD %d blocks: stone pad y72 X-475..-473 Z283..285 + chest (-472,72,284) -> Conn chunk(-30,17) + WorldManager (synth)"), Placed);
		}

		// Crosshair raycast helper shared by the two sound synths — same Eye/Dir formula as the
		// 20Hz interactor call (TickMcGame :1105-1111).
		auto CrosshairHit = [this](FMCBlockHit& OutHit) -> bool
		{
			if (!Connection) return false;
			const FVector EyeS(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
			const double PRs = FMath::DegreesToRadians((double)McPitch);
			const double YRs = FMath::DegreesToRadians((double)McYaw);
			const FVector DirS(-FMath::Sin(YRs) * FMath::Cos(PRs), -FMath::Sin(PRs), FMath::Cos(YRs) * FMath::Cos(PRs));
			return MCRaycastBlocks(*Connection, EyeS, DirS, 4.5f, OutHit) && OutHit.bHit;
		};

		S = CVarEntSndBreak.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntSndBreak.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			FMCBlockHit Hit;
			if (CrosshairHit(Hit))
			{
				const uint32 State = Connection->GetBlockStateAt(Hit.PosX, Hit.PosY, Hit.PosZ);
				// Conn-copy zeroing: the interactor's completed-break local destroy writes only
				// WorldManager (MCBlockInteractor.cpp BREAK complete path), so without this the
				// next raycast would still hit the destroyed block.
				if (FMCChunk* C = Connection->Chunks.Find(
					((int64)(Hit.PosX >> 4) << 32) | (uint32)(Hit.PosZ >> 4)))
					// Run-8 fix: SetBlockStateId takes chunk-local X/Z (MCChunk.h:65-67) + world Y;
					// world X/Z (e.g. -70/630) hashed into a garbage cell. Same convention as :1690.
					C->SetBlockStateId(Hit.PosX - (Hit.PosX >> 4) * 16, Hit.PosY, Hit.PosZ - (Hit.PosZ >> 4) * 16, 0);
				MCSoundManager::OnLevelEvent(2001, (int32)State, Hit.PosX, Hit.PosY, Hit.PosZ, false, State);
				UE_LOG(LogMCUnreal, Log, TEXT("ENT BLOCKSND break pos=(%d,%d,%d) state=%u name=%s (synth 2001, LevelEventHandler.java:266-277 — server sends zero level events)"),
					Hit.PosX, Hit.PosY, Hit.PosZ, State, UTF8_TO_TCHAR(MCSoundMap_StateName(State)));
			}
			else
				UE_LOG(LogMCUnreal, Warning, TEXT("ENT BLOCKSND break: crosshair raycast miss (no solid block in reach)"));
		}

		S = CVarEntSndPlace.GetValueOnGameThread();
		if (!S.IsEmpty())
		{
			CVarEntSndPlace.AsVariable()->Set(TEXT(""), ECVF_SetByConsole);
			uint32 PlaceState = 1; // stone
			TArray<FString> Parts;
			S.ParseIntoArrayWS(Parts);
			if (Parts.Num() >= 1) PlaceState = (uint32)FCString::Atoi(*Parts[0]);
			FMCBlockHit Hit;
			if (CrosshairHit(Hit))
			{
				// hitPos + face normal (ServerPlayerGameMode.useItemOn -> BlockPos.relative(direction)).
				int DX = 0, DY = 0, DZ = 0;
				switch (Hit.Face)
				{
				case MC264::DIR_DOWN: DY = -1; break;
				case MC264::DIR_UP: DY = 1; break;
				case MC264::DIR_NORTH: DZ = -1; break;
				case MC264::DIR_SOUTH: DZ = 1; break;
				case MC264::DIR_WEST: DX = -1; break;
				case MC264::DIR_EAST: DX = 1; break;
				}
				const int32 PX = Hit.PosX + DX, PY = Hit.PosY + DY, PZ = Hit.PosZ + DZ;
				if (UMCWorldManager* WMP = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr)
					WMP->SetBlockState(PX, PY, PZ, PlaceState, true);
				MCSoundManager::BlockPlace(FIntVector(PX, PY, PZ), PlaceState);
				UE_LOG(LogMCUnreal, Log, TEXT("ENT BLOCKSND place pos=(%d,%d,%d) state=%u name=%s face=%d (predicted + BlockItem.java:94-97 place sound — server sends no 0x09)"),
					PX, PY, PZ, PlaceState, UTF8_TO_TCHAR(MCSoundMap_StateName(PlaceState)), Hit.Face);
			}
			else
				UE_LOG(LogMCUnreal, Warning, TEXT("ENT BLOCKSND place: crosshair raycast miss (no solid block in reach)"));
		}
	}

	// pigdrive: move the driven pig per 20Hz tick along its MC yaw dir.
	if (GP4FPigDriveSpeed != 0.0f)
	{
		if (FMCEntityRecord* R = Store.Find(GP4FLastPigEid))
		{
			const double YR = FMath::DegreesToRadians((double)R->Yaw);
			R->Pos = R->Pos + FVector(-FMath::Sin(YR), 0.0, FMath::Cos(YR)) * (double)GP4FPigDriveSpeed;
			R->DeltaBase = R->Pos;
		}
	}

	// ================= P4F: 20Hz anim / hurt-decay / ambient tick (all records) =================
	// Vanilla runs these in LivingEntity.tick / Mob.baseTick at 20Hz; one anim step per 0.05s of
	// engine time keeps per-step distance == vanilla per-tick distance for updateWalkAnimation.
	const float P4FDt = 0.05f; // this function runs once per game tick
	const bool bAnimLog = CVarEntAnimLog.GetValueOnGameThread() != 0;
	for (auto& Pair : Store.Entities)
	{
		FMCEntityRecord& R = Pair.Value;
		R.AnimTickAccum += P4FDt;
		bool bStepped = false;
		float StepDist = 0.0f;
		while (R.AnimTickAccum >= 0.05f)
		{
			R.AnimTickAccum -= 0.05f;
			bStepped = true;
			const FVector RP = R.GetRenderPos();
			StepDist = (float)FVector::Dist(RP, R.LastAnimPos); // MC blocks this tick
			R.LastAnimPos = RP;
			MCEntityAnimator::UpdateWalk(R.Anim, StepDist); // LivingEntity.java:2662-2665
			if (R.TypeName.Contains(TEXT("chicken")))
				MCEntityAnimator::UpdateChickenFlap(R.Anim, R.bOnGround); // Chicken.java:121-133
			R.Anim.AgeTicks++;
			if (R.HurtTime > 0) R.HurtTime--;  // hurtTime counts down per tick (:2074-2075)
			if (R.DeathTime > 0) R.DeathTime--;
		}
		// GA1 formula check: applied setupAnim rotation vs the c264 formula.
		if (bStepped && bAnimLog && R.TypeName.Contains(TEXT("pig")))
		{
			TMap<FString, FMCEntityAnimRot> AnimRots;
			MCEntityAnimator::SetupAnim(TEXT("pig"), R.Anim, AnimRots);
			const float Applied = AnimRots.FindRef(TEXT("right_hind_leg")).X;
			const float Formula = FMath::Cos(R.Anim.Position * 0.6662f) * 1.4f * R.Anim.Speed; // QuadrupedModel.java:68-71
			UE_LOG(LogMCUnreal, Log, TEXT("ENT ANIM eid=%d speed=%.4f pos=%.4f age=%d stepDist=%.4f applied=%.6f formula=%.6f diff=%.6f"),
				R.Eid, R.Anim.Speed, R.Anim.Position, R.Anim.AgeTicks, StepDist, Applied, Formula,
				FMath::Abs(Applied - Formula));
		}
	}

	// Q51a: per-entity client sim before the render loop, once over the whole store:
	// (1) movement between server packets, (2) riders, (3) particles.
	{
		const UMCConnection* ConnEnt = Connection; // non-null: TickEntities :1691 early-outs otherwise
		FMCPhysWorld EntW; // same physics world as the player physics (TickMcPhysics :1268-1270)
		EntW.GetState = [ConnEnt](int32 X, int32 Y, int32 Z) { return ConnEnt->GetBlockStateAt(X, Y, Z); };
		EntW.IsChunkLoaded = [ConnEnt](int32 CX, int32 CZ) { return ConnEnt->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };
		// PlayerEye: own eye position while alive and not a spectator, else nullptr (Q51a card).
		FVector EyeEnt(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
		const FVector* PlayerEye = (GMCPlayer.bDead || GMCPlayer.bSpectator) ? nullptr : &EyeEnt;
		// Randoms: FMath::FRand uniform + Box-Muller gaussian, caching the pair's second value.
		double GaussCached = 0.0;
		bool bGaussCached = false;
		auto NextDoubleEnt = []() { return FMath::FRand(); };
		auto NextGaussianEnt = [&]()
		{
			if (bGaussCached) { bGaussCached = false; return GaussCached; }
			const double U1 = 1.0 - FMath::FRand(), U2 = FMath::FRand(); // 1-u1: log(0) guard
			const double Rad = FMath::Sqrt(-2.0 * FMath::Loge(U1));
			GaussCached = Rad * FMath::Sin(2.0 * PI * U2);
			bGaussCached = true;
			return Rad * FMath::Cos(2.0 * PI * U2);
		};
		for (auto& Pair : Store.Entities)
		{
			FMCEntityRecord& E = Pair.Value;
			// ClientLevel.tickEntities (:467-473): a frozen entity skips its whole guardEntityTick — stand still.
			if (Store.IsEntityFrozen(E)) continue;
			FMCMCEntityTickState* Known = EntTickStates.Find(Pair.Key); FMCMCEntityTickState& St = Known ? *Known : EntTickStates.Add(Pair.Key); if (!Known) St.PosO = E.Pos; // no jump from the origin on the first tick
			FString Type = E.TypeName; // short registry name; synth records carry the "minecraft:" prefix (TickEntities :1728/:1815)
			Type.RemoveFromStart(TEXT("minecraft:"));
			if (MCEntityMotion_Handles(Type))
				MCEntityMotion_Tick(E, St.Motion, EntW, NextDoubleEnt, NextGaussianEnt, PlayerEye); // ItemEntity/PrimedTnt/FallingBlock/ExperienceOrb tick
			else if (MCProjectileMotion_Handles(Type))
				MCProjectileMotion_Tick(E, St.Motion, EntW, NextDoubleEnt, NextGaussianEnt, PlayerEye); // AbstractArrow & friends tick
		}
		// (1b) Q468: ClientLevel.getPushableEntities (:552-557) — living mobs, remote players and boats
		// shove the local player with the EntitySelector.pushableBy team gate.
		MCEntityPush_Tick(Store, GMCHud.Score, EntW, GMCPlayer, Connection->GetUsername());
		// (2) Entity.rideTick: position every rider on its vehicle (MCRiders.h:42-45).
		MCRiders_Tick(Store.Entities);
		// (3) particle ticks; PosO = previous tick position kept in the same map (St.PosO).
		for (auto& Pair : Store.Entities)
		{
			FMCEntityRecord& E = Pair.Value;
			FMCMCEntityTickState* Known = EntTickStates.Find(Pair.Key); FMCMCEntityTickState& St = Known ? *Known : EntTickStates.Add(Pair.Key); if (!Known) St.PosO = E.Pos; // no jump from the origin on the first tick
			FString Type = E.TypeName;
			Type.RemoveFromStart(TEXT("minecraft:"));
			const FVector2f Size = MCEntity_Box(E); // babies and slimes have their own box
			const FMCMetaValue* EntFlags = E.Metadata.Find(0); // synched DATA_FLAGS
			const int32 FlagBits = EntFlags ? EntFlags->IntVal : 0;
			const FMCEntityFluid EntFL = MCEntity_Fluid(E); // MCEntityStore.h:196-198
			// Entity.canSpawnSprintParticle (Entity.java:1764-1765): isSprinting (0x08) && !isInLiquid && !isCrouching (0x02) && isAlive.
			const bool bSprintFlag = (FlagBits & 0x08) != 0 && (FlagBits & 0x02) == 0 && !EntFL.bInWater && !EntFL.bInLava
				&& (!E.IsLiving() || E.Health() > 0.0f);
			MCEntityParticlesA_Tick(E, Type, E.Pos, St.PosO, Size, bSprintFlag, *Connection, St.ParticlesA);
			MCEntityParticlesB_Tick(E, Type, E.Pos, St.PosO, Size, bSprintFlag, *Connection, St.ParticlesB);
			if (GEntTrace > 0) UE_LOG(LogMCUnreal, Display, TEXT("ENTTRACE %d %d %s %.4f %.4f %.4f d %.4f %.4f %.4f yaw %.2f pitch %.2f"), GEntTrace, E.Eid, *Type, E.Pos.X, E.Pos.Y, E.Pos.Z, E.Delta.X, E.Delta.Y, E.Delta.Z, E.Yaw, E.Pitch);
			St.PosO = E.Pos; // next tick's PosO
		}
		if (GEntTrace > 0) --GEntTrace;
		// Drop state of entities that are gone from the store.
		for (auto It = EntTickStates.CreateIterator(); It; ++It)
			if (!Store.Entities.Contains(It.Key())) It.RemoveCurrent();
	}

	for (auto It = EntityActors.CreateIterator(); It; ++It)
	{
		AMCEntityActor* A = It.Value();
		if (!A) continue; // actors are UPROPERTY; null only via external destroy
		FMCEntityRecord* R = Store.Find(It.Key());
		if (!R) continue; // removed between delegate fire and tick
		// P4F: pass anim state + hurt time (walk rotations, red tint, item spin/bob age).
		A->TickVisual(*R); R->Events.Reset(); if (A->HasVisual()) continue;
		A->UpdatePose(R->GetRenderPos(), R->GetRenderYaw(), R->GetRenderPitch(), R->GetRenderHeadYaw(),
			&R->Anim, R->HurtTime);
		if (const FMCMetaValue* MV = R->TypeName.EndsWith(TEXT("item")) ? R->Metadata.Find(MCKey::ItemEntity::DATA_ITEM) : nullptr; MV && MV->ItemId > 0)
			A->SetItemStack(MV->ItemId, MV->ItemCount);
	}

	// P4 gate diagnostic: where each entity actor actually lands on screen (2Hz).
	if (Store.bDebugLog)
	{
		static int32 EntLogTick = 0;
		if (++EntLogTick % 10 == 1)
		{
			FString Line;
			for (const auto& Pair : EntityActors)
			{
				AMCEntityActor* A = Pair.Value;
				if (!A) continue;
				FVector2D Scr;
				ProjectWorldLocationToScreen(A->GetActorLocation(), Scr);
				const FBox BB = A->GetComponentsBoundingBox();
				const FVector C = BB.GetCenter();
				FVector2D ScrC;
				ProjectWorldLocationToScreen(C, ScrC);
				const double Dist = GetPawn()
					? FVector::Dist(A->GetActorLocation(), GetPawn()->GetActorLocation()) / 100.0
					: -1.0;
				Line += FString::Printf(TEXT(" eid=%d UE=(%.0f,%.0f,%.0f) scr=(%.0f,%.0f) d=%.1f meshC=(%.0f,%.0f,%.0f) scrC=(%.0f,%.0f)"),
					Pair.Key, A->GetActorLocation().X, A->GetActorLocation().Y, A->GetActorLocation().Z,
					Scr.X, Scr.Y, Dist, C.X, C.Y, C.Z, ScrC.X, ScrC.Y);
			}
			UE_LOG(LogMCUnreal, Log, TEXT("ENTSCREEN:%s"), *Line);
		}
	}

	const bool bPM = CVarDebugPlayerModel.GetValueOnGameThread() != 0;
	if (bPM && bMcStateValid)
	{
		if (!PlayerModelActor)
		{
			if (UWorld* W = GetWorld())
			{
				PlayerModelActor = W->SpawnActor<AMCEntityActor>();
				if (PlayerModelActor) PlayerModelActor->InitEntity(-1, TEXT("minecraft:player"));
			}
		}
		if (PlayerModelActor)
		{
			// 5 blocks ahead of the eye, along the MC view vector (same Dir as the interactor).
			const FVector Eye(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
			const double PR = FMath::DegreesToRadians((double)McPitch);
			const double YR = FMath::DegreesToRadians((double)McYaw);
			const FVector Dir(
				-FMath::Sin(YR) * FMath::Cos(PR),
				-FMath::Sin(PR),
				FMath::Cos(YR) * FMath::Cos(PR));
			const FVector Pos = Eye + Dir * 5.0;
			PlayerModelActor->UpdatePose(Pos, McYaw, McPitch, McYaw);
		}
	}
	else if (PlayerModelActor)
	{
		PlayerModelActor->Destroy();
		PlayerModelActor = nullptr;
	}

	MCOwnBody_Tick(*Connection); // Q66: own body visual, once per 20 Hz tick (Connection checked at :1745)
}

void AMCUnrealPlayerController::SpawnEntityActor(const FMCEntityRecord& E)
{
	if (EntityActors.Contains(E.Eid)) return;
	// P4F store-add fix: the wirebridge (MCWorldManager.cpp:904-923) and the mc.ent.* synth
	// cvars fire OnEntitySpawn with records that never entered FMCEntityStore.Entities — without
	// a store entry the 20Hz TickEntities anim loop (Store.Find) skips them entirely, so the pig
	// froze at its spawn pose. Copy the record in; keep LastAnimPos in sync for fresh records so
	// the first anim step doesn't see a bogus huge distance from the origin.
	if (Connection)
	{
		FMCEntityRecord* Existing = Connection->EntityStore.Find(E.Eid);
		const FVector PrevLastAnim = Existing ? Existing->LastAnimPos : FVector::ZeroVector;
		FMCEntityRecord& R = *Connection->EntityStore.GetOrAdd(E.Eid);
		R = E;
		if (PrevLastAnim.IsZero()) R.LastAnimPos = E.GetRenderPos();
	}
	UWorld* W = GetWorld();
	if (!W) return;
	AMCEntityActor* A = W->SpawnActor<AMCEntityActor>();
	if (!A) return;
	// InitEntity logs + returns false for types with no extracted model (actor stays meshless).
	A->InitEntity(E.Eid, E.TypeName);
	EntityActors.Add(E.Eid, A);
	// TEXA4 run39 crash fix (EXCEPTION_ACCESS_VIOLATION reading 0x3b6f35e0 in InitEntity's
	// MeshComp->SetMaterial, MCEntityActor.cpp:275): GetEntityMaterial caches its runtime
	// UMaterials in a plain static TMap<FString, TObjectPtr<UMaterialInterface>> (invisible to the
	// GC) created via NewObject(GetTransientPackage()). When every actor holding a given texname is
	// destroyed (run39 14:11:17 mass entity wipe) a GC purge collects the transient material, but the
	// static cache keeps the dangling TObjectPtr; the next spawn of that texname hands the freed
	// pointer to SetMaterial -> AV. Rooting the material on first bind (right after InitEntity binds
	// it to the component) keeps it alive for the process lifetime, so the cache never dangles.
	// ~11 entity textures -> negligible permanent root cost. MeshComp is private on AMCEntityActor;
	// FindComponentByClass is public AActor API.
	if (UProceduralMeshComponent* PMC = A->FindComponentByClass<UProceduralMeshComponent>())
	{
		if (UMaterialInterface* M = PMC->GetMaterial(0))
		{
			M->AddToRoot();
		}
	}
	// P4F: pass anim state + hurt time so synth pigs/items animate from the first tick.
	A->TickVisual(E); A->UpdatePose(E.GetRenderPos(), E.GetRenderYaw(), E.GetRenderPitch(), E.GetRenderHeadYaw(),
		&E.Anim, E.HurtTime);
	UE_LOG(LogMCUnreal, Log, TEXT("ENT ACTOR spawn eid=%d type=%s renderpos=(%.3f, %.3f, %.3f) yaw=%.1f pitch=%.1f head=%.1f"),
		E.Eid, *E.TypeName,
		E.GetRenderPos().X, E.GetRenderPos().Y, E.GetRenderPos().Z,
		E.GetRenderYaw(), E.GetRenderPitch(), E.GetRenderHeadYaw());
}

void AMCUnrealPlayerController::RemoveEntityActor(int32 Eid)
{
	if (AMCEntityActor* const* A = EntityActors.Find(Eid))
	{
		if (*A) (*A)->Destroy();
		EntityActors.Remove(Eid);
		UE_LOG(LogMCUnreal, Log, TEXT("ENT ACTOR remove eid=%d"), Eid);
	}
}

// Test orchestration harness: watch Saved/mc_cmd.txt; when its write timestamp changes,
// run every non-empty line as a console command (cvar flips, tp, give, etc.).
void AMCUnrealPlayerController::PollCommandFile()
{
	if (CmdFilePath.IsEmpty())
		CmdFilePath = FPaths::ProjectSavedDir() / CVarTestCmdFilePath.GetValueOnGameThread();
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*CmdFilePath);
	// Millisecond resolution: ToUnixTimestamp() is integer seconds, so two cmdfile writes in
	// the same second made the second write look unchanged and it was never executed (e.g.
	// mc.combat.swing issued right after mc.test.tp in the gate script).
	const double Time = (double)Stamp.GetTicks() / 10000.0;
	if (Time == 0.0 || Time == CmdFileLastWrite)
		return;
	CmdFileLastWrite = Time;
	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *CmdFilePath)) return;
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines);
	for (FString& Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) continue;
		UE_LOG(LogMCUnreal, Log, TEXT("CMDFILE exec: %s"), *Line); MCCrashNotes::Doing(*(TEXT("console ") + Line.Left(60)));
		if (Line == TEXT("Quit"))
		{
			// Run-60: engine Quit took 1-2 minutes to actually exit (raced the meshing storm),
			// and a hard-killed editor skips FCoreDelegates::OnExit entirely, orphaning the
			// bundled java. Kill the server tree now; re-issue Quit on a timer in case the
			// first one is swallowed by an uninitialized frame.
			MCMenu_KillBundledServer();
			ConsoleCommand(Line);
			static FTimerHandle QuitRetryHandle;
			TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfQ(this);
			GetWorldTimerManager().SetTimer(QuitRetryHandle, TFunction<void()>([WeakSelfQ]()
			{
				if (AMCUnrealPlayerController* PC = WeakSelfQ.Get())
				{
					UE_LOG(LogMCUnreal, Log, TEXT("CMDFILE: Quit retry (engine still up)"));
					PC->ConsoleCommand(TEXT("Quit"));
				}
			}), 5.0f, false);
			continue;
		}
		ConsoleCommand(Line);
	}
}
// ============================================================================
// TASK-COMBAT (JOB 1-4): combat FSM — attack / eat / equip / swing / death.
// All formulas cited to <java-source> (m264 = server+common,
// c264 = client). Driven from TickMcGame at 20Hz (MCTickCombat call site above).
// ============================================================================

// Hotbar 1-9: selected slot + SET_CARRIED_ITEM echo + equip animation trigger + cooldown reset
// on item change (Player.java:283-286).
void AMCUnrealPlayerController::MCCombatSelectSlot(int32 Slot)
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen) return;
	if (GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || McScreenAny()) return; // handleKeybinds only runs without a screen (Minecraft.java tick)
	Slot = FMath::Clamp(Slot, 0, 8);
	if (GMCPlayer.bSpectator) // Minecraft.java:2031-2035: the keys belong to the spectator menu
	{
		if (!GMCChatOpen && GMCScr.Kind == MC_SCR_CLOSED && !McScreenAny()) MCSpectatorGui_Slot(*Connection, Slot);
		return;
	}
	if (Slot == McLastSlot) return;
	McLastSlot = Slot;
	GMCHudState.SelectedSlot = Slot;
	GMCHudState.bSlotEverArrived = true;
	Connection->SendSetCarriedItem((int16)Slot); // PLAY_SB_SET_CARRIED_ITEM 0x36 (MCProtocol.h:127)
	// Equip animation fires in MCTickCombat: MCCombatHeldItemId() != McShownItemId -> height
	// target 0.0 (FirstPersonHandsAndItems.java:27-58).
	UE_LOG(LogMCUnreal, Log, TEXT("COMBAT SLOT: selected=%d -> SB 0x36 SET_CARRIED_ITEM; equip anim + ticker reset"), Slot);
}

// Q238: the digit loop of Minecraft.handleKeybinds :2031-2043 (runs while no screen/overlay is open, :1927-1929):
// savePressed = keySaveHotbarActivator.isDown() (:2032, default 'c' Options.java:696, MCOptions.cpp:292),
// loadPressed = keyLoadHotbarActivator.isDown() (:2033, default 'x' :697, MCOptions.cpp:293). Spectator -> the
// spectator gui (:2035-2036, handled by MCCombatSelectSlot :3245-3248); !hasInfiniteMaterials or no activator down
// -> setSelectedSlot (:2037-2038); else CreativeModeInventoryScreen.handleHotbarLoadOrSave (:2040).
void AMCUnrealPlayerController::MCWorldSlotKey(int32 Slot)
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || McDebugKeyFrame == GFrameCounter) return; // MCCombatSelectSlot gate (:3243)
	const bool bSavePressed = IsInputKeyDown(MCBoundKey(TEXT("key.saveToolbarActivator"))); // Q365b: keySaveHotbarActivator (:2032, default c)
	const bool bLoadPressed = IsInputKeyDown(MCBoundKey(TEXT("key.loadToolbarActivator")));  // Q365b: keyLoadHotbarActivator (:2033, default x)
	// hasInfiniteMaterials ~= creative gametype (MCProtocol.h:324 GT_CREATIVE; MCScreenWidget.cpp:166 pattern).
	// handleKeybinds only runs with no screen open, so the :2037 gui.screen() check is the GMCScr/GMCGameScreens gates.
	if (GMCPlayer.bSpectator || Connection->JoinGameGameType != MC264::GT_CREATIVE || GMCScr.Kind != MC_SCR_CLOSED
		|| GMCGameScreens.Kind != FMCGameScreens::EKind::None || (!bLoadPressed && !bSavePressed))
	{ MCCombatSelectSlot(Slot); return; }
	GMCScr.Creative.HotbarLoadOrSave(Slot, bLoadPressed, bSavePressed); // :2040 (CMIS:826-850, ported MCCreativeScreen.cpp:1047-1072)
}

// LocalPlayer.drop: Q drops one item, Ctrl+Q the stack. The server answers with the new slot contents.
void AMCUnrealPlayerController::MCDropKey()
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || IsLookInputIgnored()) return;
	if (GMCPlayer.bSpectator) return; // Q431 #7: Minecraft.java:2068-2072 — a spectator's keyDrop clicks are consumed and nothing drops
	// MultiPlayerGameMode.dropItem (:576-584): the client removes the prediction from the selected slot
	// before sending the packet. Inventory.removeFromSelected (Inventory.java:525-528) takes
	// all ? getCount() : 1, and ContainerHelper.removeItem (ContainerHelper.java:13-15) does split(count):
	// a stack that does not cover the count empties the slot, otherwise it shrinks.
	const bool bAll = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl); // Q431 #8: Minecraft.java:781-783 hasControlDown() = LCTRL (scancode 224) || RCTRL (228)
	FMCHudState::FSlot& Slot = GMCHudState.Inventory[36 + GMCHudState.SelectedSlot]; // hotbar starts at 36 (MCHudState.h:96)
	bool bPrediction = false;
	if (Slot.ItemId >= 0 && Slot.Count > 0)
	{
		bPrediction = true;
		Slot.Count = (bAll || Slot.Count == 1) ? 0 : Slot.Count - 1;
	}
	Connection->SendPlayerAction(bAll ? 4 /* DROP_ALL_ITEMS */ : 5 /* DROP_ITEM */, 0, 0, 0, MC264::DIR_DOWN, 0);
	// (:581-583): if (!prediction.isEmpty()) player.swing(MAIN_HAND, SwingAnimation.DEFAULT, false) —
	// client-side only, no SendPunch. SwingAnimation.DEFAULT is WHACK with 6 ticks (SwingAnimation.java:12).
	if (bPrediction) GMCHand.Swing(0, 1 /* whack */, 6);
}

void AMCUnrealPlayerController::MCSwapHandsKey()
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || IsLookInputIgnored()) return;
	if (GMCPlayer.bSpectator) return; // Q431 #7: Minecraft.java:2062-2066 — a spectator's keySwapOffhand clicks are consumed and no SWAP packet is sent
	Connection->SendPlayerAction(8 /* SWAP_ITEM_WITH_OFFHAND */, 0, 0, 0, MC264::DIR_DOWN, 0);
}

void AMCUnrealPlayerController::MCCombatMouseLeft()
{
	if (GMCBootState != EMCBootState::Playing || GMCDeathOpen || IsLookInputIgnored()) return;
	++Act.AttackClicks; // consumed by TickMcActions
}

// Q150: right-clicking a command / structure / jigsaw block opens its edit screen client-side.
// CommandBlock.useWithoutItem (CommandBlock.java:116-124): BE instanceof CommandBlockEntity &&
// player.canUseGameMasterBlocks() -> player.openCommandBlock. StructureBlock.useWithoutItem
// (StructureBlock.java:41-48) -> StructureBlockEntity.usedBy (:149-159: !canUseGameMasterBlocks -> false,
// isClientSide -> openStructureBlock). JigsawBlock (:67-75) works the same way. The MultiPlayerGameMode
// gates (performUseItemOn :329-378): SPECTATOR -> CONSUME (:332-334); suppressUsingBlock =
// isSecondaryUseActive() && haveSomethingInOurHands (:336-338) — a fresh RMB press is the secondary use,
// so an item in either hand suppresses the block use. The reach is the block-interaction reach 4.5 (Player.java:138).
void MCUseWithoutItemScreen(AMCUnrealPlayerController* Self, UMCConnection* Conn)
{
	if (!Conn || !Conn->IsInPlay()) return;
	if (Conn->JoinGameGameType == 3) return; // SPECTATOR (MultiPlayerGameMode.java:332-334)
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) return; // a screen is already open
	FMCBlockHit Hit;
	const FVector Eye(Self->McX, Self->McY + (double)GMCPlayer.EyeHeight(), Self->McZ);
	const double PR = FMath::DegreesToRadians((double)Self->McPitch);
	const double YR = FMath::DegreesToRadians((double)Self->McYaw);
	const FVector Dir(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	if (!MCRaycastBlocks(*Conn, Eye, Dir, 4.5f, Hit) || !Hit.bHit) return;
	const FIntVector Pos(Hit.PosX, Hit.PosY, Hit.PosZ);
	const FMCBlockState* BS = GMCBlockRegistry.GetState(Conn->GetBlockStateAt(Hit.PosX, Hit.PosY, Hit.PosZ));
	const FString Name = BS ? BS->Name : FString(); // registry names have the namespace stripped (MCBlockRegistry.h:71)
	bool bIsCommand = false, bIsStructure = false, bIsJigsaw = false;
	if (Name == TEXT("command_block") || Name == TEXT("repeating_command_block") || Name == TEXT("chain_command_block")) bIsCommand = true;
	else if (Name == TEXT("structure_block")) bIsStructure = true;
	else if (Name == TEXT("jigsaw")) bIsJigsaw = true;
	else return;
	if (!Conn->IsGameMaster()) return; // canUseGameMasterBlocks (CommandBlock.java:118, StructureBlockEntity.usedBy:150, JigsawBlock.java:69)
	const FNbtTag* NbtPtr = MCSpecial::Data(Pos);
	FNbtTag EmptyNbt; // FNbtTag holds TUniquePtrs: no copy ctor, so bind by reference
	const FNbtTag& Nbt = NbtPtr ? *NbtPtr : EmptyNbt; // no block entity data -> the screen loads its defaults
	if (bIsCommand)
	{
		// CommandBlockEntity.getMode (:178-181): repeating -> AUTO, chain -> SEQUENCE, otherwise REDSTONE.
		const int32 Mode = Name == TEXT("repeating_command_block") ? 1 : Name == TEXT("chain_command_block") ? 0 : 2;
		bool bConditional = false;
		if (BS) { const FString* Cond = BS->Props.Find(TEXT("conditional")); bConditional = Cond && *Cond == TEXT("true"); } // the conditional block state property
		bool bAuto = false;
		if (!Nbt.Compound.IsEmpty()) { const FNbtTag* Auto = Nbt.Find(TEXT("auto")); if (Auto && Auto->Type == ENbtType::Byte) bAuto = Auto->B != 0; } // NBT "auto" (CommandBlockEntity.java:178-181)
		GMCGameScreens.CommandBlock.Conn = Conn; // OpenBlock ends with Edited(), which sends the suggestion request via Conn (MCCommandBlockScreen.cpp:136-137)
		GMCGameScreens.CommandBlock.OpenBlock(Pos, Nbt, Mode, bConditional, bAuto);
		GMCGameScreens.Kind = FMCGameScreens::EKind::CommandBlock; // LP:637-639 openCommandBlock -> new CommandBlockEditScreen
	}
	else if (bIsStructure)
	{
		GMCGameScreens.StructureScreen = FMCStructureBlockScreen::Open(Nbt, Pos); // LP:641-643 openStructureBlock
		GMCGameScreens.bStructureOpen = true;
		GMCGameScreens.StructFocus = GMCGameScreens.StructureScreen.Mode == EMCStructureMode::Data ? FMCStructureBlockScreen::EHit::None : FMCStructureBlockScreen::EHit::NameBox; // setInitialFocus(nameEdit) (SBES:229-231), hidden for DATA
		GMCGameScreens.Kind = FMCGameScreens::EKind::Structure;
	}
	else
	{
		// JigsawBlock.getFrontFacing(state).getAxis().isVertical() (JBES:132,234): facing up/down is vertical.
		bool bVertical = false;
		if (BS) { const FString* Facing = BS->Props.Find(TEXT("facing")); bVertical = Facing && (*Facing == TEXT("up") || *Facing == TEXT("down")); }
		GMCGameScreens.JigsawScreen = FMCJigsawBlockScreen::Open(Nbt, Pos, bVertical); // LP:653-655 openJigsawBlock
		GMCGameScreens.bJigsawOpen = true;
		GMCGameScreens.JigsawFocus = FMCJigsawBlockScreen::EHit::PoolBox; // setInitialFocus(poolEdit) (JBES:165-168)
		GMCGameScreens.Kind = FMCGameScreens::EKind::Jigsaw;
	}
}

void AMCUnrealPlayerController::MCCombatMouseRightPressed()
{
	if (GMCBootState != EMCBootState::Playing || GMCDeathOpen) return;
	if (!IsLookInputIgnored())
	{
		++Act.UseClicks; // consumed by TickMcActions, which also opens the pages of command, structure and jigsaw blocks (MCUseWithoutItemScreen)
	}
}

// One 20Hz combat step, called from TickMcGame.
int32 GMCCameraFog = -1; // third person: what the camera itself is in (EMCFogType), -1: the eye decides
void AMCUnrealPlayerController::MCTickCombat()
{
	if (!Connection || !Connection->IsInPlay()) return;
	const bool bPlaying = GMCBootState == EMCBootState::Playing;

	// GC1 fix: mc.combat.slot is only read by MCCombatHeldItemId (:2039), so a cmdfile slot change
	// never fired the equip FSM (gc1 run 16:48Z: "CMDFILE exec: mc.combat.slot 1" logged, no
	// "COMBAT SLOT" line). Poll the cvar here and route through the same path as hotbar keys 1-9.
	// File-scope tracker: no header diff needed.
	const int32 SlotNow = CVarCombatSlot.GetValueOnGameThread();
	static int32 GMcLastSlotCvar = -2;
	if (SlotNow != GMcLastSlotCvar)
	{
		GMcLastSlotCvar = SlotNow;
		if (SlotNow >= 0 && SlotNow <= 8) MCCombatSelectSlot(SlotNow);
	}

	// ---- death detect / respawn close (JOB 4) ----
	if (bPlaying && GMCHudState.bHealthEverArrived && GMCHudState.Health <= 0.0f && !GMCDeathOpen)
	{
		GMCDeathOpen = true;
		GMCDeathDelayTicker = 0; // DeathScreen.java:44; buttons activate at ticker == 20 (:158-164)
		McLastRespawnPackets = GMCRespawnPackets;
		// Q300 #13: the death score line shows player.getScore() (DeathScreen.java:38) = the own player's
		// DATA_SCORE_ID metadata (m264 Player.java:232,508-509; MCEntityKeys.generated.h:80), synched at
		// MCConnection.cpp:3636-3652. Captured once here; the score stops changing while the screen is open.
		if (const FMCMetaValue* ScoreV = Connection->Self.Metadata.Find(MCKey::Player::DATA_SCORE_ID)) GMCDeathScore = ScoreV->IntVal;
		else GMCDeathScore = 0;
		UE_LOG(LogMCUnreal, Log, TEXT("COMBAT DEATH: health=%.1f -> death screen open (DeathScreen.java); Respawn -> SB 0x0C action 0 PERFORM_RESPAWN"), GMCHudState.Health);
		if (GMCShowDeathScreen) MCTryCreateDeathWidget(TWeakObjectPtr<AMCUnrealPlayerController>(this), 0);
		else if (Connection) { Connection->SendClientCommand(0); MCMCResetToggleKeys(); } // Gui.setScreen(null) while dead without death screen: player.respawn() (Gui.java:290-295); LocalPlayer.java:353-356 resetToggleKeys turns the four stickies off
	}
	if (GMCHud.bInPortal && bPlaying && !GMCPaused && !GMCDeathOpen) MCUPC_PortalClosesScreens(Connection);
	if (GMCDeathOpen && bPlaying)
	{
		// Gui.java:109-110: a dead player's screen is replaced by the death screen
		if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, Connection);
		if (GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Win) GMCGameScreens.Close();
		if (GMCHud.bBookOpen) GMCHud.CloseBook();
		if (GMCHud.bSignOpen) GMCHud.CloseSign();
		GMCHud.bAdvOpen = false;
		if (GMCRespawnPackets != McLastRespawnPackets || GMCHudState.Health > 0.0f)
		{
			const float HealthAtClose = GMCHudState.Health;
			const FVector PosAtClose(McX, McY, McZ);
			GMCDeathOpen = false;
			McLastRespawnPackets = GMCRespawnPackets;
			GMCDeathCause.Reset(); // Q193: the cause of death is cleared on respawn
			GMCDeathCauseEvs.Reset(); GMCDeathScore = 0; // Q300 #13/#14: the captured click events and score go with it
			MCHudResetState(); // HUD resets; server re-sends 0x6B/0x13 after respawn
			UE_LOG(LogMCUnreal, Log, TEXT("COMBAT RESPAWN: death screen closed (0x55 count=%d health=%.1f pos=(%.1f,%.1f,%.1f))"),
				GMCRespawnPackets, HealthAtClose, PosAtClose.X, PosAtClose.Y, PosAtClose.Z);
		}
	}

	if (bPlaying)
	{
		McTickUse();
		GMCHand.Tick(McPitch, McYaw, GMCOwnRideHud.bHandsBusy);

		// ---- block selection outline (LevelRenderer.submitBlockOutline :1155-1187) on the
		// Amanatides-Woo raycast target (BlockInteractor, reach 4.5 Player.java:138). ----
		const FVector Eye(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
		const double PR = FMath::DegreesToRadians((double)McPitch);
		const double YR2 = FMath::DegreesToRadians((double)McYaw);
		const FVector Dir(
			-FMath::Sin(YR2) * FMath::Cos(PR),
			-FMath::Sin(PR),
			 FMath::Cos(YR2) * FMath::Cos(PR));
		FMCBlockHit Hit;
		if (MCRaycastSeen(*Connection, Eye, Dir, (float)GMCPlayer.AttrBlockRange, Hit) && Hit.bHit && MCAct_WithinBorder(Hit.PosX, Hit.PosY, Hit.PosZ) && MCAct_LookedAtEntity(*Connection, Eye, Dir) < 0) // LevelExtractor.java:367-374: hitResult is a block, not an entity in front of it, inside the border
			MCDrawBlockOutline(GetWorld(), Hit.PosX, Hit.PosY, Hit.PosZ, Connection->GetBlockStateAt(Hit.PosX, Hit.PosY, Hit.PosZ));
		else
			MCClearBlockOutline(GetWorld()); // Q264: the high contrast sections must not linger when the raycast misses (Java draws no outline)

		// ---- Q150: the Q150 screens that tick ----
		// Q300 #10: WinScreen.keyReleased (:106-119) — Up release -> direction = 1, Space release ->
		// speedupActive = false, L/R CONTROL release -> leave the modifier set. MCScreenKey only sees
		// presses (:1972-1979), so the release half is edge-detected here by polling IsInputKeyDown
		// at 20 Hz while the screen is open.
		const bool bWinNow = GMCGameScreens.Kind == FMCGameScreens::EKind::Win && GMCGameScreens.bWinOpen;
		static const FKey MCWinReleaseKeys[4] = { EKeys::Up, EKeys::SpaceBar, EKeys::LeftControl, EKeys::RightControl };
		static const int32 MCWinReleaseCodes[4] = { 82, 32, 1073742048, 1073742052 }; // GLFW KEY_UP / SPACE / LCONTROL / RCONTROL (WS:93-98)
		static bool bWinKeyWasDown[4] = { false, false, false, false };
		for (int32 WkI = 0; WkI < 4; ++WkI)
		{
			const bool bWinKeyDown = bWinNow && IsInputKeyDown(MCWinReleaseKeys[WkI]);
			if (bWinNow && bWinKeyWasDown[WkI] && !bWinKeyDown) GMCGameScreens.Win.Key(MCWinReleaseCodes[WkI], false); // keyReleased (:106-119)
			bWinKeyWasDown[WkI] = bWinKeyDown;
		}
		// Q300 #11 credits music: WinScreen.getBackgroundMusic (:321-323) returns Musics.CREDITS
		// "music.credits" (m264 Musics.java:13); getSituationalMusic (Minecraft.java:2805-2810) picks it
		// ahead of the world music while the screen is open, and removed() stops it (:317). The looping
		// MusicManager in MCSoundLoops is not writable by the card, so the controller plays the song on
		// the open edge (after stopping whatever loop music runs) and stops it on the close edge.
		static FMCSoundPtr GMCWinCreditsSong;
		static bool bWinMusicWas = false;
		if (bWinNow && !bWinMusicWas)
		{
			bWinMusicWas = true;
			FMCSoundEngine::Get().StopBy(FString(), (int32)EMCSoundSource::Music); // stop the looping song first (ClientboundStopSoundPacket, any event / Music source)
			const FMCSoundRef CreditsSong = MakeShared<FMCSoundInstance>(TEXT("music.credits"), EMCSoundSource::Music, 1.0f, 1.0f, FMath::Rand());
			CreditsSong->bRelative = true; CreditsSong->bLinear = false;           // played relative like MusicManager.startPlaying (MCSoundLoops.cpp:233 precedent)
			GMCWinCreditsSong = CreditsSong;
			if (FMCSoundEngine::Get().Play(CreditsSong) == EMCPlayResult::Started) GMCHud.Toasts.ShowNowPlayingToast(); // MusicManager.java:72-76
		}
		else if (!bWinNow && bWinMusicWas)
		{
			bWinMusicWas = false;
			if (GMCWinCreditsSong.IsValid() && FMCSoundEngine::Get().IsActive(GMCWinCreditsSong)) FMCSoundEngine::Get().Stop(GMCWinCreditsSong); // removed() stopPlaying (WinScreen.java:317)
			GMCWinCreditsSong.Reset();
			GMCHud.Toasts.HideNowPlayingToast();
		}
		// WinScreen.tick (:84-88): scroll past totalScrollLength + height + height + 24 -> respawn (onFinished).
		if (bWinNow)
		{
			int32 GuiH = 240;
			if (GEngine && GEngine->GameViewport)
			{
				FVector2D WinSize; GEngine->GameViewport->GetViewportSize(WinSize);
				GuiH = MCGui_Scale(WinSize, WinSize).GuiH; // same scale source as MCMcGuiMouse
			}
			GMCGameScreens.Win.Tick(1.0, (double)GuiH); // MCTickCombat is a 20 Hz step, partialTicks = 1.0
			if (GMCGameScreens.Win.bFinished) GMCGameScreens.FinishWin(); // onFinished: PERFORM_RESPAWN + setScreen(null) (CPL:1458-1460)
		}
		// Q300 #25: AdvancementsScreen.tick (:103-110) runs the selected tab's hover/fade tick per game
		// tick; MCTickCombat is the 20 Hz step. The mouse is read in gui space (MCMcGuiMouse, the same
		// source the wheel/drag routing uses at :2142/:2182).
		if (GMCHud.bAdvOpen)
		{
			double AdvMX = 0, AdvMY = 0; int32 AdvGW = 0, AdvGH = 0;
			if (MCMcGuiMouse(AdvMX, AdvMY, AdvGW, AdvGH)) GMCHud.AdvScreen.Tick(AdvGW, AdvGH, (int32)AdvMX, (int32)AdvMY);
		}
		// Q300 #7: AbstractSignEditScreen.tick (:110-118): !isValid() -> onDone() -> setScreen(null)
		// (:190-192), and removed() sends the sign update (:155-163) — GMCHud.CloseSign does both.
		// isValid (:116-118) = the sign block entity still exists and the player is not too far away:
		// SignBlockEntity.playerIsTooFarAwayToEdit (:264-267) = isWithinBlockInteractionRange(pos, 4.0),
		// Player.java:2000-2003 = AABB(pos).distanceToSqr(eyePosition) < (blockInteractionRange + 4.0)^2.
		// The sign text lives in MCSpecial, not a SignBlockEntity (MCHud.cpp:567-568 deviation), so
		// "removed" stands in for the block at the sign position no longer being a sign. Positions are
		// Minecraft blocks here; the eye is (McX, McY + EyeHeight, McZ) like the outline raycast (:4259).
		if (GMCHud.bSignOpen)
		{
			const FMCBlockState* SignSt = GMCBlockRegistry.GetState(Connection->GetBlockStateAt(GMCHud.SignX, GMCHud.SignY, GMCHud.SignZ));
			const bool bSignGone = !SignSt || !SignSt->Name.EndsWith(TEXT("_sign")); // oak_sign / spruce_wall_sign / oak_hanging_sign all end in _sign (MCHud.cpp:585)
			const FVector SignEye(McX, McY + (double)GMCPlayer.EyeHeight(), McZ);
			const FVector SignLo(GMCHud.SignX, GMCHud.SignY, GMCHud.SignZ), SignHi(SignLo.X + 1.0, SignLo.Y + 1.0, SignLo.Z + 1.0);
			const FVector SignClosest(FMath::Clamp(SignEye.X, SignLo.X, SignHi.X), FMath::Clamp(SignEye.Y, SignLo.Y, SignHi.Y), FMath::Clamp(SignEye.Z, SignLo.Z, SignHi.Z));
			const double SignRange = GMCPlayer.AttrBlockRange + 4.0; // blockInteractionRange + buffer (Player.java:2001, SignBlockEntity.java:266)
			if (bSignGone || FVector::DistSquared(SignEye, SignClosest) >= SignRange * SignRange) GMCHud.CloseSign();
		}
		// ACE.tick (:33-37): !getCommandBlock().isValid() -> onClose (CommandBlockEntity.java:57-59: the block is still a command block).
		if (GMCGameScreens.Kind == FMCGameScreens::EKind::CommandBlock && GMCGameScreens.CommandBlock.bOpen)
		{
			const FIntVector CPos = GMCGameScreens.CommandBlock.Pos;
			const FMCBlockState* CBS = GMCBlockRegistry.GetState(Connection->GetBlockStateAt(CPos.X, CPos.Y, CPos.Z));
			const FString CName = CBS ? CBS->Name : FString();
			const bool bIsValid = CName == TEXT("command_block") || CName == TEXT("repeating_command_block") || CName == TEXT("chain_command_block");
			GMCGameScreens.CommandBlock.Tick(bIsValid);
			if (!GMCGameScreens.CommandBlock.bOpen) GMCGameScreens.Close(); // onClose -> setScreen(null) (Screen.java:214-216)
		}
		// WaitingForResponseScreen.tick (:53-64): active at 5 s, then escape closes it.
		if (GMCGameScreens.Kind == FMCGameScreens::EKind::Waiting) GMCGameScreens.Waiting.Tick();
	}
}

// TASK-COMBAT JOB 4: deferred death-screen widget creation (same pattern as MCTryCreateHudWidget;
// ZOrder 3 = above menu (2) — the death screen covers everything, DeathScreen.java full-screen).
void AMCUnrealPlayerController::MCTryCreateDeathWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->DeathWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { WeakSelf.Get()->MCTryCreateDeathWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCDeathScreenWidget* Death = CreateWidget<UMCDeathScreenWidget>(Self, UMCDeathScreenWidget::StaticClass()))
	{
		Death->SetConnection(Self->Connection);
		Death->AddToViewport(3);
		Self->DeathWidget = Death;
		UE_LOG(LogMCUnreal, Log, TEXT("COMBAT death screen widget created (%s) after %d tick retries"), *Death->GetName(), RetryCount);
	}
}

// Q239: deferred creation of the F4 game mode switcher widget (same pattern as MCTryCreateDeathWidget).
void AMCUnrealPlayerController::MCTryCreateGameModeSwitcherWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->GameModeSwitcherWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { WeakSelf.Get()->MCTryCreateGameModeSwitcherWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCMGameModeSwitcherWidget* Switcher = CreateWidget<UMCMGameModeSwitcherWidget>(Self, UMCMGameModeSwitcherWidget::StaticClass()))
	{
		Switcher->SetConnection(Self->Connection);
		Switcher->AddToViewport(4); // above the death screen (3); the widget paints only while GMCGameModeSwitcher.bOpen
		Self->GameModeSwitcherWidget = Switcher;
		UE_LOG(LogMCUnreal, Log, TEXT("Q239 game mode switcher widget created (%s) after %d tick retries"), *Switcher->GetName(), RetryCount);
	}
}