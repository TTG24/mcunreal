#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCActions.h"
#include "Entity/MCEntityMotion.h"
#include "Entity/MCEntityParticlesA.h"
#include "Entity/MCEntityParticlesB.h"
#include "Player/MCCameraFx.h" // Q54: FMCCameraFx third-person distance maths (MCCameraFx.h:74-78)
#include "MCUnrealPlayerController.generated.h"

class UMCConnection;
class AMCEntityActor;
class UMCScreenWidget;
class UMCMainMenuWidget;
class UMCDeathScreenWidget;
class UMCMGameModeSwitcherWidget; // Q239: F4 game mode switcher (Player/MCDebugKeys.h)
struct FMCEntityRecord;

// Q54: mirror of AMCUnrealPlayerController::McCameraType so the HUD can gate the crosshair
// (Hud.java:434 options.getCameraType().isFirstPerson()) without including the controller.
extern int32 GMCameraType;

// Q142: apply the GMCOptions values this client has (fov, mouse sensitivity, invert mouse, view
// bobbing, gui scale, render distance, subtitles, menu background blurriness). Called at startup
// after options.txt loads and whenever an options screen closes; the store-only keys are listed
// with MCApplyMcOptions in MCUnrealPlayerController.cpp.
void MCApplyMcOptions();

// Q238: SmoothDouble.java:3-27 port — the smooth camera turning accumulator (MouseHandler.java:48-51).
struct FMCWorldSmoothDouble
{
	double TargetValue = 0.0, RemainingValue = 0.0, LastAmount = 0.0; // :4-6
	// SmoothDouble.getNewDeltaValue :8-20; Mth.lerp(0.5, lastAmount, delta) = lastAmount + 0.5 * (delta - lastAmount).
	double GetNewDeltaValue(double TargetDelta, double Time)
	{
		TargetValue += TargetDelta;                                                // :9
		const double Delta0 = TargetValue - RemainingValue;                        // :10
		const double NewLastAmount = LastAmount + 0.5 * (Delta0 - LastAmount);     // :11 Mth.lerp(0.5, ...)
		const double DeltaSign = FMath::Sign(Delta0);                              // :12 Math.signum(delta)
		double Delta = Delta0;
		if (DeltaSign * Delta0 > DeltaSign * LastAmount) Delta = NewLastAmount;    // :13-15
		LastAmount = NewLastAmount;                                                // :17
		RemainingValue += Delta * Time;                                            // :18
		return Delta * Time;                                                       // :19
	}
	void Reset() { TargetValue = 0.0; RemainingValue = 0.0; LastAmount = 0.0; }    // :22-26
};

// Q51a: per-entity state for the 20Hz TickEntities pass, keyed by entity id.
struct FMCMCEntityTickState
{
	FMCEntityMotion Motion;               // client movement sim between server packets (MCEntityMotion.h:12)
	FVector PosO = FVector::ZeroVector;   // previous tick position, PosO input of the particle ticks
	FMCEntityParticlesA ParticlesA;       // MCEntityParticlesA.h:8 per-entity particle state
	FMCEntityParticlesB ParticlesB;       // MCEntityParticlesB.h:11 per-entity particle state
};

UCLASS()
class AMCUnrealPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AMCUnrealPlayerController();

	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override; // the pawn only carries the camera: it never falls
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintCallable, Category = "MCUnreal")
	void ConnectToMinecraftServer(const FString& Host, int32 Port, const FString& Username);

	UFUNCTION()
	void HandleJoinedGame(const FString& Info);

	UFUNCTION()
	void HandleTeleport(double X, double Y, double Z, float Yaw, float Pitch);

	// TEXA4: set the authoritative MC-space state directly (used by the P2 spot-teleport loop in
	// MCWorldManager, which moves the pawn but never touched McX/Y/Z — TickMcGame then slammed the
	// pawn back to the stale MC state every tick). Sets position/rotation, marks state valid,
	// cancels fall velocity, and anchors McHoldY so client gravity does not drop the player into
	// the void fallback while the chunk store is still empty at join.
	void SetMcTransform(double X, double Y, double Z, float Yaw, float Pitch);

	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	UMCConnection* Connection = nullptr;

	// P5INV: container screen widget (inventory / chest), created deferred like the HUD widget.
	UPROPERTY()
	TObjectPtr<class UMCScreenWidget> ScreenWidget = nullptr;

	// P6M: main menu widget (ZOrder 2 — paints above the HUD while in Menu boot state).
	UPROPERTY()
	TObjectPtr<UMCMainMenuWidget> MenuWidget = nullptr;

	UPROPERTY()
	TObjectPtr<class UProceduralMeshComponent> HandMesh = nullptr; // Player/MCHand
	// TASK-COMBAT JOB 4: death screen widget (ZOrder 3 — above menu/HUD), created lazily on death.
	UPROPERTY()
	TObjectPtr<UMCDeathScreenWidget> DeathWidget = nullptr;
	// Q239: F4 game mode switcher widget (ZOrder 4 — above the death screen), created lazily on first F4.
	UPROPERTY()
	TObjectPtr<UMCMGameModeSwitcherWidget> GameModeSwitcherWidget = nullptr;

private:
	FTimerHandle ScreenshotTimerHandle;

	// One 20Hz game tick of MC-space simulation: advance mc.test.move/spin, feed
	// SetClientTransform, run the block interactor.
	void TickMcGame();
	// Real player movement (Player/MCPhysics): keys -> physics -> packets, one 20 Hz step.
	void TickMcPhysics();
	// Per rendered frame: mouse look, interpolated camera, view bobbing and field of view.
	void UpdateMcView();
	// Physical key (unless a menu or chat has the input) or a name in the mc.key test cvar.
	bool McKeyDown(const FKey& Key, const TCHAR* Virtual) const;
	// Real mouse play (Player/MCActions.cpp): attack, mine, place, use.
	FMCActionState Act;
	void TickMcActions();
	void McSwing();                                 // attack with the main hand
	void McTickUse();
	void McDrawHand(float Partial, const FVector& Cam, const FRotator& Rot, float Fov);
	void McStartUse(const FVector& Eye, const FVector& Dir);
	int32 McUseItem(int32 Hand, const FVector& Eye, const FVector& Dir);
	void McStartDestroy(int32 X, int32 Y, int32 Z, int32 Dir);
	bool McContinueDestroy(int32 X, int32 Y, int32 Z, int32 Dir);
	void McStopDestroy();
	void McDestroyBlock(int32 X, int32 Y, int32 Z);
	void McSetBlockLocal(int32 X, int32 Y, int32 Z, uint32 State);
	void McDriveCracks();
	void MCWheelTurned(double ScaledY);
	void MCWheelNotches(double ScaledX, double ScaledY);
	void MCWheelEventX(double XOffset); // the same event of a wheel that is pushed to the side, 1.0 = one notch to the right
	void MCWheelEvent(double YOffset); // MouseHandler.onScroll (:162-197): one event of the wheel, 1.0 = one notch up
	void MCPressed();
	void MCContainerMouse();
public:
	void MCHotbarNext();
private:
public:
	void MCHotbarPrev();
private:
	void MCCommandKey();
	void MCHideHudKey();
	void MCDropKey();
	// Q238: drop spam throttler of LocalPlayer (LocalPlayer.java:132 TickThrottler(20, 1280)): +20 per creative
	// slot-drop packet (MultiPlayerGameMode.java:513), -1 per 20Hz tick (LocalPlayer.java:245).
	// Public: the MCCreativeSendRuns drop lambda (MCUnrealPlayerController.cpp:1305) calls them on the controller.
public:
	void MCIncrementDropSpam() { McDropSpamCount += 20; } // MultiPlayerGameMode.java:513 getDropSpamThrottler().increment() (TickThrottler.java:13-15)
	bool MCCanDropItems() const { return McDropSpamCount < 1280; } // LocalPlayer.canDropItems :1228-1230 -> isUnderThreshold (TickThrottler.java:23-25)
private:
	void MCSwapHandsKey();
	bool bMcSentSprint = false;
	uint8 McSentInput = 0;
	// Debug harness: poll Saved/mc_cmd.txt and run each line as a console command
	// (enables runtime cvar changes for orchestrated single-run testing).
	void PollCommandFile();

	// MC-space authoritative player state (feet position, MC yaw 0=south CW, MC pitch +down)
public: // CONT3 unblock: MCWeather.cpp (Render) reads the authoritative MC camera state directly
	double McX = 0.0, McY = 0.0, McZ = 0.0;
	float McYaw = 0.0f, McPitch = 0.0f;
	// Q54 F5: options.getCameraType() (Options.java:1984): 0 FIRST_PERSON, 1 THIRD_PERSON_BACK,
	// 2 THIRD_PERSON_FRONT (CameraType.java:4-6); cycled by MCTogglePerspective (Minecraft.java:2013-2018).
	int32 McCameraType = 0;
	bool McShowOwnBody() const { return McCameraType != 0; } // detached camera draws the body (LevelExtractor.java:268 camera.isDetached)
	AMCEntityActor* FindEntityActor(int32 Eid) const { if (AMCEntityActor* const* A = EntityActors.Find(Eid)) return *A; return nullptr; } // Q185: the mount screen looks up its mount's FMCLivingVisual
private:
	bool bMcStateValid = false;
	// Client gravity sim (vanilla-style): McFallSpeed = (McFallSpeed - 0.08) * 0.98 per tick while airborne
	// (matches server LivingEntity travel: observed Motion y=-0.0784 = -0.08*0.98 after one tick).
	// bMcOnGround feeds the move-packet flags byte (LocalPlayer.sendPosition :311).
	float McFallSpeed = 0.0f;
	bool bMcOnGround = true;
	// TEXA4 void-hold anchor: Y the player was placed at (teleport / spot loop). While the chunk
	// store is empty the gravity scan below finds no solid block and falls back to GroundY=-64
	// (world bottom), so at join the player free-fell from y=70 to the void (-6400uu) before the
	// first chunk arrived. McHoldY clamps McY so the player hovers at the placed height until a
	// real ground surface is reported (GroundY != -64). Set in HandleTeleport / SetMcTransform.
	double McHoldY = 0.0;
	double McTickAccum = 0.0, MenuSoundAccum = 0.0;
	FMCBlockInteractor Interactor;
	FString CmdFilePath;
	double CmdFileLastWrite = -1.0;

	// P4 entities: one AMCEntityActor per server entity id (spawned on ADD_ENTITY, destroyed on
	// REMOVE_ENTITIES). Poses driven from FMCEntityStore each 20Hz tick (TickEntities).
	UPROPERTY()
	TMap<int32, AMCEntityActor*> EntityActors;
	// mc.debug.playermodel: client-side-only steve model actor 5 blocks ahead of the camera (E4).
	UPROPERTY()
	AMCEntityActor* PlayerModelActor = nullptr;
	// Q51a: per-entity 20Hz tick state (motion sim, particle PosO + counters); entries pruned in TickEntities when the entity is gone.
	TMap<int32, FMCMCEntityTickState> EntTickStates;

	int32 McLastSlot = -1;       // last seen selected hotbar slot (change -> equip anim + ticker reset)
	// Q238: smooth camera state (MouseHandler.java:46-53, turnPlayer :340-367).
	bool bMcSmoothCamera = false;                       // options.smoothCamera (Options.java:807), toggled by keySmoothCamera (Minecraft.java:2021-2023)
	FMCWorldSmoothDouble McSmoothTurnX, McSmoothTurnY; // smoothTurnX / smoothTurnY (MouseHandler.java:48-51)
	bool bMcScoping = false;                           // player.isScoping (Player.java:1922-1924), fed by TickMcPhysics next to CI.bScoping
	int32 McDropSpamCount = 0;                         // LocalPlayer.dropSpamThrottler count (TickThrottler.java:6, LocalPlayer.java:132 TickThrottler(20, 1280))
	// GMCRespawnPackets value when the death screen opened; a change (0x55 RXCB) closes it.
	int32 McLastRespawnPackets = 0;
	void MCTickCombat();          // 20Hz combat FSM: death detect, attack ticker, eat, equip, viewmodel
	void MCCombatSelectSlot(int32 Slot); // hotbar 1-9: selectedSlot + SET_CARRIED_ITEM + equip anim
	// Q238: digit key handler — Minecraft.handleKeybinds :2031-2043 hotbar loop (creative load/save
	// activators, spectator, plain setSelectedSlot); defined next to MCCombatSelectSlot.
	void MCWorldSlotKey(int32 Slot);
	// BindKey thunks (TMethodPtr needs void() member funcs — no lambda overload on BindKey).
	// Q77: number keys do nothing while a book/sign/advancements screen is open (screen keyPressed consumes them).
	uint64 McDebugKeyFrame = ~0ull; // frame in which an F3 combination took its key
	void MCCombatSlotOne() { if (!McScreenAny()) MCWorldSlotKey(0); }
	void MCCombatSlotTwo() { if (!McScreenAny()) MCWorldSlotKey(1); }
	void MCCombatSlotThree() { if (!McScreenAny()) MCWorldSlotKey(2); }
	void MCCombatSlotFour() { if (!McScreenAny()) MCWorldSlotKey(3); }
	void MCCombatSlotFive() { if (!McScreenAny()) MCWorldSlotKey(4); }
	void MCCombatSlotSix() { if (!McScreenAny()) MCWorldSlotKey(5); }
	void MCCombatSlotSeven() { if (!McScreenAny()) MCWorldSlotKey(6); }
	void MCCombatSlotEight() { if (!McScreenAny()) MCWorldSlotKey(7); }
	void MCCombatSlotNine() { if (!McScreenAny()) MCWorldSlotKey(8); }
	void MCCombatMouseLeft();
	void MCCombatMouseRightPressed();
	void MCTryCreateDeathWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount);
	// Q239: F4 switcher widget creation, same deferred pattern as MCTryCreateDeathWidget.
	void MCTryCreateGameModeSwitcherWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount);

	// Q238: world activator key (IE_Pressed only, SetupInputComponent): quick actions dialog (Minecraft.java:2058-2060)
	// and smooth camera toggle (:2021-2023), matched at runtime against the options key bindings.
	void MCWorldActivatorKey(FKey Key);
	// Q365b: option name -> InputConstants key name the SetupInputComponent MCBoundKey bindings were built
	// from; MCRebuildKeyBindings re-runs SetupInputComponent on a later tick when one changes.
	TMap<FString, FString> McBoundBindings;
	void MCRebuildKeyBindings();

	// P5INV: painted on top of the HUD (viewport ZOrder 1); GMCScr (Gui/MCScreen.h) is its state.

	void SpawnEntityActor(const FMCEntityRecord& E);
	void RemoveEntityActor(int32 Eid);
	void TickEntities();

	// P5INV: container screen input handlers (bound in SetupInputComponent).
	void MCInvToggleInventory();
	void MCInvCloseKey();
	void MCInvClickPrimary(); void MCMouseWatch(bool bFree);
	void MCInvClickSecondary();
	void MCInvClickSwap();
	void MCPickItemKey();        // Q365d: key.pickItem (Options.java:671) — pickBlockOrEntity, no screen open (Minecraft.java:2097-2099)
	void MCSpectatorHotbarKey(); // Q365d: key.spectatorHotbar (Options.java:699) — spectator hotbar action (Minecraft.java:2101-2105)
	void MCInvShiftPressed();
	void MCInvShiftReleased();
	// Route a click to MCScreen_Click with the slot hit-tested under the live gui cursor.
	void MCInvRouteClick(int32 ButtonNum, int32 Input);
	// Q134: creative mouse state — raw button of the last press (0 left / 1 right / 2 middle) for the
	// mouseReleased routing (ACS:450-487 needs the released button), and the double-click tracker
	// (MouseHandler.java:98-105: same button within 250 ms).
	int32 McInvPressedButton = 0;
	double McInvLastClickMs = 0.0;
	int32 McInvLastClickButton = -1;

	// --- Q77: advancements / book / sign screens (AdvancementsScreen has no open flag; the PC owns it) ---
	bool McScreenAny() const;           // any of the three open: T/E/Q/F/numbers/attack/use do nothing
	void MCAdvToggleKey();              // L: open/close the advancements screen (Options.keyAdvancements, Options.java:681 default 15)
	void MCScreenKey(FKey Key); void MCBindAnyKey(FKey Key); TArray<FKey> WorldKeysMore;         // key -> open book (GLFW Vk, FMCChat::Key mapping MCHudChat.cpp:213-215) or sign (Windows VK, MCSignScreen.cpp:236-264)
	void MCInvMouseReleased();          // mouse release: drag end + isScrolling = false (AdvancementsScreen.java:181-184)
	void TickMcScrQuickCraftDrag();     // Q253: per-frame survival quick-craft drag add while a container mouse button is held (ACS.mouseDragged :438-447)
	bool MCMcGuiMouse(double& X, double& Y, int32& GuiW, int32& GuiH) const; // window px -> gui px, same math as MCHudWidget.cpp:67-69

	// P6M: T toggles chat input (Slate focus moves to the menu leaf), F3 toggles the debug overlay.
	void MCChatToggleKey();
	void MCF3ToggleKey();
	// Q239 (KeyboardHandler.java :459-596): F3 press/release bookend + overlay toggle on release, the
	// F3+C debug crash countdown key edges, and the F3 combo dispatcher (handleDebugKeys :176-371).
	void MCF3PressKey();
	void MCF3ReleaseKey();
	void MCDebugCrashKeyEdge();
	void MCDebugComboKey(FKey Key);
	// Q239: previous game mode for F3+N / F4 (MultiPlayerGameMode.getPreviousPlayerMode, fed from
	// JoinGameGameType changes in TickMcGame; -1 = null).
	int32 McLastSeenGameMode = -1, McPrevGameMode = -1;
	void MCHitboxesKey();             // F3+B: entity hit boxes (KeyboardHandler.java:204-208)
	// Q54 F5: cycle the camera type (Minecraft.java:2013-2018) + the post-effect re-check it triggers.
public:
	void MCTogglePerspective(); // also called by mc.test.f5
	void McTestClick(double X, double Y, int32 Button) { TestMouse = FVector2D(X, Y); McInvPressedButton = Button; MCInvRouteClick(Button, 0); MCInvMouseReleased(); TestMouse = FVector2D(-1, -1); } // mc.test.click, GUI pixels; the real mouse stays where it is
	FVector2D TestMouse = FVector2D(-1, -1);
	void McTestKey(const FKey& Key);
	void McTestSlotKey(int32 N); // Q77: mc.test.key — one key press through the same BindKey dispatch path
private:
	void MCCheckEntityPostEffect(const TCHAR* CamTypeName); // GameRenderer.java:225-240 (null camera entity -> clear :216-219)
	void MCToggleSpectatorPostEffect();                     // GameRenderer.java:221-223, the F4 key (Minecraft.java:2027-2029)
	void MCUpdateSpectatorPostEffect();                     // GameRenderer.update :429-431 -> post process volume
	bool bMcSpectatedPostEffectActive = false;              // GameRenderer.spectatedEntityEffectActive (:218, :244)
	FString McSpectatedPostEffect;                          // GameRenderer.spectatedEntityPostEffect (:128, null default)
	int32 McLastCameraEntChecked = -1;                      // polls GMCPlayer.CameraEntityId; Minecraft.setCameraEntity :2845-2848 re-checks on change
	FMCCameraFx CamFx;                                   // Q54: ThirdPersonWant/ThirdPersonDistance (MCCameraFx.h:74-78)
};