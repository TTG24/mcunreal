// Q363: net.minecraft.client.tutorial (26.4): Tutorial.java orchestrator singleton, TutorialSteps.java enum,
// TutorialStepInstance.java interface and the six step classes. Driven by one call per tick from
// AMCUnrealPlayerController::TickMcGame (Java call site: Minecraft.tick, Minecraft.java:1963).
#pragma once

#include "CoreMinimal.h"

class AMCUnrealPlayerController;
struct FMCActionState;

// TutorialSteps.java:6-11, enum ordinal order; NONE is also the getByName fallback (:29-37)
enum { MCTS_MOVEMENT = 0, MCTS_FIND_TREE = 1, MCTS_PUNCH_TREE = 2, MCTS_OPEN_INVENTORY = 3, MCTS_CRAFT_PLANKS = 4, MCTS_NONE = 5 };

// Tutorial.java singleton (Minecraft.tutorial, :17): instance = null until start (:68-74).
struct FMCTutorialEngine
{
	int32 Step = -1; // instance field (:19): -1 = null, else a TutorialSteps ordinal
	int32 Gamemode = 0; // MC264 game mode synced from PC->Connection->JoinGameGameType in Tick, for IsSurvival (:101-103)

	// MovementTutorialStepInstance.java:22-30
	bool MvMoveToast = false, MvLookToast = false;   // moveToast / lookToast != null (:22-23)
	int32 MvTimeWaiting = 0, MvTimeMoved = 0, MvTimeLooked = 0; // :25-27
	bool MvMoved = false, MvTurned = false;          // :28-29, set by onInput/onMouse
	int32 MvMoveCompleted = -1, MvLookCompleted = -1; // -1 = INCOMPLETE (:14)

	// FindTreeTutorialStepInstance.java:26-27, PunchTreeTutorialStepInstance.java:20-22,
	// OpenInventoryTutorialStep.java:14-15, CraftPlanksTutorialStep.java:21-22
	int32 FtTimeWaiting = 0, PtTimeWaiting = 0, PtResetCount = 0, OiTimeWaiting = 0, CpTimeWaiting = 0;
	bool FtToast = false, PtToast = false, OiToast = false, CpToast = false;

	// Polling edge state. Java receives these as event callbacks (LocalPlayer.java:784 onInput,
	// MouseHandler.java:363 onMouse, Minecraft.java:1920 onLookAt, :2045-2056 onOpenInventory,
	// ClientPacketListener.java:1327/1356/1364 onGetItem, MultiPlayerGameMode.java:165-259 onDestroyBlock);
	// the engine polls the same state once per tick instead.
	float MvPrevYaw = 0.0F, MvPrevPitch = 0.0F; // last tick's McYaw/McPitch for the onMouse delta (degrees)
	bool MvHavePrevView = false;
	int32 PrevScrKind = -1;      // last tick's GMCScr.Kind for the onOpenInventory edge
	bool PrevDestroying = false; // last tick's Act.bDestroying for the onDestroyBlock edges
	int32 PrevDX = 0, PrevDY = 0, PrevDZ = 0;   // last tick's break target
	uint32 PrevDestroyState = 0;                // block state while the break ran (Java passes the state to each call)
	TArray<int32> PrevInvIds;                   // last tick's GMCHudState.Inventory slot item ids for the onGetItem edge (46 slots)

	void Tick(AMCUnrealPlayerController* PC, FMCActionState& Act); // Tutorial.tick (Tutorial.java:76-86) + the per-tick event polling, in Minecraft.tick order
	void Start();  // Tutorial.start (:68-74): stop if instance != null, then instance = options.tutorialStep.create(this)
	void Stop();   // Tutorial.stop (:61-66)
	void SetStep(int32 NewStep); // Tutorial.setStep (:88-95): options.tutorialStep = step
	bool IsSurvival() const;     // Tutorial.isSurvival (:101-103): gameMode != null && getPlayerMode() == SURVIVAL
	void CreateStep();           // TutorialSteps.create (:21-23): fresh instance, all step fields back to defaults
	void Clear();                // TutorialStepInstance.clear (:11-13) + the overrides hiding their toasts (Movement :96-106 etc.)
	void TickStep();             // the current step's tick() (Tutorial.java:80-82)
	void TickMovement();         // MovementTutorialStepInstance.tick (:37-93)
	void TickFindTree();         // FindTreeTutorialStepInstance.tick (:34-53)
	void TickPunchTree();        // PunchTreeTutorialStepInstance.tick (:29-55)
	void TickOpenInventory();    // OpenInventoryTutorialStep.tick (:27-41)
	void TickCraftPlanks();      // CraftPlanksTutorialStep.tick (:29-55)
	void PollInput(AMCUnrealPlayerController* PC);             // LocalPlayer.java:784 onInput -> MovementTutorialStepInstance.java:109-113
	void PollLook(AMCUnrealPlayerController* PC);              // MouseHandler.java:363 onMouse -> MovementTutorialStepInstance.java:116-120
	void PollLookAt(AMCUnrealPlayerController* PC);            // Minecraft.java:1919-1920 pick+onLookAt -> FindTreeTutorialStepInstance.java:64-71
	void PollOpenInventory(AMCUnrealPlayerController* PC);     // Minecraft.java:2045-2056 keyInventory -> onOpenInventory -> OpenInventoryTutorialStep.java:43-45
	void PollGetItem();                                        // ClientPacketListener.java:1327/1356/1364 onGetItem -> FindTree :74-78, PunchTree :84-88, CraftPlanks :66-70
	void PollDestroyBlock(AMCUnrealPlayerController* PC, FMCActionState& Act); // MultiPlayerGameMode.java:165-259 onDestroyBlock -> PunchTreeTutorialStepInstance.java:66-81
};

extern FMCTutorialEngine GMCTutorialEngine;

// The one call per tick, from AMCUnrealPlayerController::TickMcGame (Java order: social toast :1957-1961 then tutorial.tick :1963)
void MCTutorialTick(AMCUnrealPlayerController* PC, FMCActionState& Act);