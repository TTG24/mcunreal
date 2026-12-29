// Q363: port of net.minecraft.client.tutorial (26.4): Tutorial.java, TutorialSteps.java, TutorialStepInstance.java,
// MovementTutorialStepInstance.java, FindTreeTutorialStepInstance.java, PunchTreeTutorialStepInstance.java,
// OpenInventoryTutorialStep.java, CraftPlanksTutorialStep.java, CompletedTutorialStepInstance.java.
#include "Gui/MCTutorial.h"
#include "Gui/MCHud.h"              // GMCHud.Toasts: the TutorialToast add/hide/updateProgress
#include "Gui/MCHudState.h"         // GMCHudState.Inventory: the inventory tag checks and the onGetItem edge
#include "Gui/MCScreen.h"           // GMCScr.Kind: the onOpenInventory edge
#include "Gui/MCTooltip.h"          // MCLang: tutorial.* keys
#include "Gui/MCKeyBindsScreen.h"   // MCBoundKeyMessage: Tutorial.key display text (MCKeyBindsScreen.cpp:15)
#include "Player/MCOptions.h"       // GMCOptions.Strings["tutorialStep"]: the saved step; FindKey: the bound keys
#include "Player/MCActions.h"       // FMCActionState: Act destroy progress
#include "Player/MCPhysics.h"       // GMCPlayer: eye height, block reach
#include "Player/MCBlockInteractor.h" // MCRaycastBlocks: the onLookAt pick
#include "Player/MCUnrealPlayerController.h" // AMCUnrealPlayerController: McX/McY/McZ/McYaw/McPitch, Connection
#include "Net/MCConnection.h"       // UMCConnection: JoinGameGameType, IsInstabuild, GetBlockStateAt
#include "Net/MCTagStore.h"         // GMCTags: logs / planks / completes_find_tree_tutorial tag lists
#include "Net/MCProtocol.h"         // MC264::GT_SURVIVAL
#include "Gui/MCGameScreens.h"      // GMCGameScreens.Stats.Stats: the client statistics from AWARD_STATS (MCConnection.cpp:3015-3020)
#include "World/MCBlockRegistry.h"  // GMCBlockRegistry.States: block-state id -> name, for the BLOCK_MINED value ids
#include "Net/MCStats.h"            // FMCStats: the statistics store itself

FMCTutorialEngine GMCTutorialEngine; // Tutorial.tutorial singleton (Tutorial.java:17)

namespace
{
	// TutorialSteps.java:6-11, names in enum ordinal order; getByName fallback NONE (:29-37)
	const TCHAR* const MCTutStepNames[6] = { TEXT("movement"), TEXT("find_tree"), TEXT("punch_tree"), TEXT("open_inventory"), TEXT("craft_planks"), TEXT("none") };

	// Tutorial.key(name) (Tutorial.java:105-107): Component.keybind("key."+name) display text, BOLD
	FMCRichText MCTutKey(const TCHAR* Name)
	{
		const FMCKeyMapping* MCM = GMCOptions.FindKey(FString::Printf(TEXT("key.%s"), Name));
		FMCRichText R = MCBoundKeyMessage(MCM ? MCM->Key : FString(TEXT("key.keyboard.unknown")));
		for (FMCTextRun& Run : R) Run.bBold = true; // .withStyle(TextStyle.BOLD)
		return R;
	}

	// Component.translatable(key, args...) with the keybind args (:105-107 style): split the lang text on %s,
	// interleaving the bold runs in order (Component.translatable fills the placeholders sequentially)
	FMCRichText MCTutTranslatable(const TCHAR* Key, const TArray<FMCRichText>& Args)
	{
		const FString Text = MCLang(Key); // tutorial.* keys, MCLang.generated.h:8266-8279
		FMCRichText R;
		int32 At = 0, Arg = 0;
		while (true)
		{
			const FString Here = Text.Mid(At);
			int32 Cut = INDEX_NONE;
			Here.FindChar(TEXT('%'), Cut);
			if (Cut == INDEX_NONE || Arg >= Args.Num()) { if (!Here.IsEmpty()) { FMCTextRun Run; Run.Text = Here; R.Add(Run); } break; }
			if (Cut > 0) { FMCTextRun Prefix; Prefix.Text = Here.Left(Cut); R.Add(Prefix); }
			R.Append(Args[Arg++]);
			At += Cut + 2; // past the "%s"
		}
		return R;
	}

	// Tag membership by wire id: GMCTags (ClientboundUpdateTagsPacket) item tags hold item ids, block tags hold
	// block state ids like UMCConnection::GetBlockStateAt (usage precedent MCItemTooltip.cpp:584)
	bool MCTutTagHas(const TCHAR* Registry, const TCHAR* Tag, int32 Id)
	{
		const TArray<int32>* Ids = GMCTags.Find(Registry, Tag);
		return Ids && Ids->Contains(Id);
	}

	// Inventory.contains / hasAnyMatching over the player's 36 slots: main 9-35 + hotbar 36-44 (MCHudState.h:50-53);
	// armor 5-8, craft grid 1-4 and offhand 45 are not in Inventory.java's 36-slot list
	bool MCTutInvHasTag(const TCHAR* Tag)
	{
		for (int32 I = 9; I <= 44; I++)
		{
			const FMCHudState::FSlot& S = GMCHudState.Inventory[I];
			if (S.Count > 0 && S.ItemId >= 0 && MCTutTagHas(TEXT("minecraft:item"), Tag, S.ItemId)) return true;
		}
		return false;
	}

	// FindTreeTutorialStepInstance.hasPunchedTreesPreviously (:84-93), also used by PunchTreeTutorialStepInstance.java:43:
	// Stats.BLOCK_MINED > 0 for any block in BlockTags.COMPLETES_FIND_TREE_TUTORIAL. Store = GMCGameScreens.Stats.Stats
	// (AWARD_STATS packet, MCConnection.cpp:3015-3020); BLOCK_MINED value id = BLOCK registry id (MCStats.cpp:5), mapped
	// from the tag's block-state id by name, first-appearance order == BLOCK registry order (MCStatsScreen.cpp:31-45)
	bool MCTutHasPunchedTreesPreviously()
	{
		const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:block"), TEXT("minecraft:completes_find_tree_tutorial"));
		if (!Ids) return false; // getTagOrEmpty (:85)
		const FMCStats& Stats = GMCGameScreens.Stats.Stats;
		TMap<FString, int32> BlockIds; // name -> BLOCK registry id (MCStatsScreen.cpp:34-45)
		for (const FMCBlockState& S : GMCBlockRegistry.States) if (!BlockIds.Contains(S.Name)) BlockIds.Add(S.Name, BlockIds.Num());
		for (int32 StateId : *Ids)
		{
			if (!GMCBlockRegistry.States.IsValidIndex(StateId)) continue;
			const int32* BlockId = BlockIds.Find(GMCBlockRegistry.States[StateId].Name);
			if (BlockId && Stats.Get(0 /* minecraft:mined, MCStats.cpp:5 */, *BlockId) > 0) return true; // Stats.BLOCK_MINED (:87)
		}
		return false;
	}

	// CraftPlanksTutorialStep.hasCraftedPlanksPreviously (:72-80): Stats.ITEM_CRAFTED > 0 for any item in ItemTags.PLANKS.
	// The item tag holds wire item ids = the crafted stat's value id (item registry, MCStatsScreen.cpp:175 precedent)
	bool MCTutHasCraftedPlanksPreviously()
	{
		const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:item"), TEXT("minecraft:planks"));
		if (!Ids) return false; // getTagOrEmpty (:73)
		const FMCStats& Stats = GMCGameScreens.Stats.Stats;
		for (int32 ItemId : *Ids) if (Stats.Get(1 /* minecraft:crafted, MCStats.cpp:5 */, ItemId) > 0) return true; // Stats.ITEM_CRAFTED (:74)
		return false;
	}
}

void FMCTutorialEngine::Start()
{
	if (Step != -1) Stop(); // Tutorial.java:69-71
	PrevInvIds.Empty(); // the onGetItem baseline is per world: Java's packets fire only for the new world's picks
	const FString Name = GMCOptions.Strings.FindRef(TEXT("tutorialStep")); // options.tutorialStep (:73), MCOptions.cpp:346 default "movement"
	int32 NewStep = MCTS_NONE; // getByName fallback NONE (TutorialSteps.java:29-37)
	for (int32 I = 0; I < 6; I++) if (Name == MCTutStepNames[I]) { NewStep = I; break; }
	CreateStep(); // step.create(this): a fresh instance (:73)
	Step = NewStep;
}

void FMCTutorialEngine::Stop()
{
	if (Step != -1) { Clear(); Step = -1; } // Tutorial.java:62-65
}

void FMCTutorialEngine::SetStep(int32 NewStep)
{
	GMCOptions.Strings.Add(TEXT("tutorialStep"), MCTutStepNames[NewStep]); // options.tutorialStep = step (Tutorial.java:89)
	GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));      // options.save() (:90)
	if (Step != -1) { Clear(); Step = NewStep; }                           // instance != null: clear + create (:91-94)
}

bool FMCTutorialEngine::IsSurvival() const
{
	// Tutorial.isSurvival (:101-103): gameMode != null && getPlayerMode() == GameType.SURVIVAL;
	// the mode is synced from PC->Connection->JoinGameGameType at the top of Tick, null connection -> false
	return Gamemode == MC264::GT_SURVIVAL;
}

void FMCTutorialEngine::CreateStep()
{
	// TutorialSteps.create (:21-23) news a fresh instance: every step field back to its default
	MvMoveToast = MvLookToast = false; MvTimeWaiting = MvTimeMoved = MvTimeLooked = 0; MvMoved = MvTurned = false;
	MvMoveCompleted = MvLookCompleted = -1; MvPrevYaw = 0.0F; MvPrevPitch = 0.0F; MvHavePrevView = false;
	FtTimeWaiting = PtTimeWaiting = PtResetCount = OiTimeWaiting = CpTimeWaiting = 0;
	FtToast = PtToast = OiToast = CpToast = false;
}

void FMCTutorialEngine::Clear()
{
	// TutorialStepInstance.clear default is empty (:11-13); the overrides hide their toasts:
	// MovementTutorialStepInstance.java:96-106, FindTree :56-61, PunchTree :58-63, OpenInventory :35-40, CraftPlanks :58-63
	if (MvMoveToast) { GMCHud.Toasts.HideTutorialToast(1); MvMoveToast = false; }
	if (MvLookToast) { GMCHud.Toasts.HideTutorialToast(2); MvLookToast = false; }
	if (FtToast) { GMCHud.Toasts.HideTutorialToast(3); FtToast = false; }
	if (PtToast) { GMCHud.Toasts.HideTutorialToast(4); PtToast = false; }
	if (OiToast) { GMCHud.Toasts.HideTutorialToast(5); OiToast = false; }
	if (CpToast) { GMCHud.Toasts.HideTutorialToast(6); CpToast = false; }
}

void FMCTutorialEngine::Tick(AMCUnrealPlayerController* PC, FMCActionState& Act)
{
	if (PC && PC->Connection) Gamemode = PC->Connection->JoinGameGameType; // sync the game mode for IsSurvival
	// Tutorial.tick (:76-86). The call site (TickMcGame) already guarantees a joined world, so the
	// level == null -> stop() branch (:83-85) never runs here; !pause (Minecraft.java:1955) is moot
	// like the social toast comment (MCUnrealPlayerController.cpp:3469-3471).
	if (Step == -1) Start(); // :83-85: no instance and a level -> start()
	else
	{
		// Events first, in the Minecraft.tick order: onLookAt (:1920) and handleKeybinds -> onOpenInventory
		// (:1929 -> :2049) run before tutorial.tick (:1963); onInput rides LocalPlayer.tick (Minecraft.java:1966
		// -> LocalPlayer.java:784) after it, but the flag is consumed by the NEXT tick's step tick (:39-47) either way.
		PollLookAt(PC);
		PollOpenInventory(PC);
		TickStep();
		PollInput(PC);
		PollLook(PC);
		PollGetItem();
		PollDestroyBlock(PC, Act);
	}
}

void FMCTutorialEngine::TickStep()
{
	switch (Step)
	{
	case MCTS_MOVEMENT: TickMovement(); break;
	case MCTS_FIND_TREE: TickFindTree(); break;
	case MCTS_PUNCH_TREE: TickPunchTree(); break;
	case MCTS_OPEN_INVENTORY: TickOpenInventory(); break;
	case MCTS_CRAFT_PLANKS: TickCraftPlanks(); break;
	default: break; // MCTS_NONE: CompletedTutorialStepInstance has no overrides (:3-6), all defaults no-op
	}
}

// MovementTutorialStepInstance.java: constants MINIMUM_TIME_MOVED/LOOKED 40 (:10-11), MOVE_HINT_DELAY 100 (:12),
// LOOK_HINT_DELAY 20 (:13); MOVE_TITLE/DESCRIPTION use keybind args (:15-18), LOOK_TITLE/DESCRIPTION plain (:19-20)
void FMCTutorialEngine::TickMovement()
{
	MvTimeWaiting++; // :38
	if (MvMoved) { MvTimeMoved++; MvMoved = false; }   // :39-42
	if (MvTurned) { MvTimeLooked++; MvTurned = false; } // :44-47
	if (MvMoveCompleted == -1 && MvTimeMoved > 40) // :49-56, MINIMUM_TIME_MOVED (:10)
	{
		if (MvMoveToast) { GMCHud.Toasts.HideTutorialToast(1); MvMoveToast = false; } // moveToast.hide() (:50-53)
		MvMoveCompleted = MvTimeWaiting; // :55
	}
	if (MvLookCompleted == -1 && MvTimeLooked > 40) // :58-65
	{
		if (MvLookToast) { GMCHud.Toasts.HideTutorialToast(2); MvLookToast = false; }
		MvLookCompleted = MvTimeWaiting;
	}
	if (MvMoveCompleted != -1 && MvLookCompleted != -1) SetStep(IsSurvival() ? MCTS_FIND_TREE : MCTS_NONE); // :67-73
	if (MvMoveToast) GMCHud.Toasts.SetTutorialProgress(1, (float)MvTimeMoved / 40.0F);  // moveToast.updateProgress(timeMoved/40.0F) (:75-77)
	if (MvLookToast) GMCHud.Toasts.SetTutorialProgress(2, (float)MvTimeLooked / 40.0F); // lookToast.updateProgress (:79-81)
	if (MvTimeWaiting >= 100) // :83-92, MOVE_HINT_DELAY (:12)
	{
		if (MvMoveCompleted == -1 && !MvMoveToast) // :84-87
		{
			TArray<FMCRichText> Args; // MOVE_TITLE args: key("forward"), key("left"), key("back"), key("right") (:15-17)
			Args.Add(MCTutKey(TEXT("forward"))); Args.Add(MCTutKey(TEXT("left"))); Args.Add(MCTutKey(TEXT("back"))); Args.Add(MCTutKey(TEXT("right")));
			TArray<FMCRichText> Jmp; Jmp.Add(MCTutKey(TEXT("jump"))); // MOVE_DESCRIPTION arg: key("jump") (:18)
			GMCHud.Toasts.AddTutorialToast(1, 0 /* Icons.MOVEMENT_KEYS, TutorialToast.java:122 */, MCTutTranslatable(TEXT("tutorial.move.title"), Args), MCTutTranslatable(TEXT("tutorial.move.description"), Jmp), true);
			MvMoveToast = true;
		}
		else if (MvMoveCompleted != -1 && MvTimeWaiting - MvMoveCompleted >= 20 && MvLookCompleted == -1 && !MvLookToast) // :88, LOOK_HINT_DELAY (:13)
		{
			GMCHud.Toasts.AddTutorialToast(2, 1 /* Icons.MOUSE, :123 */, MCTutTranslatable(TEXT("tutorial.look.title"), TArray<FMCRichText>()), MCTutTranslatable(TEXT("tutorial.look.description"), TArray<FMCRichText>()), true);
			MvLookToast = true;
		}
	}
}

void FMCTutorialEngine::TickFindTree()
{
	FtTimeWaiting++; // FindTreeTutorialStepInstance.java:35
	if (!IsSurvival()) { SetStep(MCTS_NONE); return; } // :36-39
	if (FtTimeWaiting == 1) // :40-50
	{
		// hasCollectedTreeItems: inventory.hasAnyMatching(COMPLETES_FIND_TREE_TUTORIAL item tag) (:80-82)
		if (MCTutInvHasTag(TEXT("minecraft:completes_find_tree_tutorial"))) { SetStep(MCTS_CRAFT_PLANKS); return; }
		// hasPunchedTreesPreviously: BLOCK_MINED stat per COMPLETES_FIND_TREE_TUTORIAL block (:84-93), from the AWARD_STATS store
		if (MCTutHasPunchedTreesPreviously()) { SetStep(MCTS_CRAFT_PLANKS); return; }
	}
	if (FtTimeWaiting >= 6000 && !FtToast) // :51-52, HINT_DELAY = 6000 (:22)
	{
		GMCHud.Toasts.AddTutorialToast(3, 2 /* Icons.TREE, TutorialToast.java:124 */, MCTutTranslatable(TEXT("tutorial.find_tree.title"), TArray<FMCRichText>()), MCTutTranslatable(TEXT("tutorial.find_tree.description"), TArray<FMCRichText>()), false);
		FtToast = true;
	}
}

void FMCTutorialEngine::TickPunchTree()
{
	PtTimeWaiting++; // PunchTreeTutorialStepInstance.java:30
	if (!IsSurvival()) { SetStep(MCTS_NONE); return; } // :31-34
	if (PtTimeWaiting == 1) // :35-43
	{
		if (MCTutInvHasTag(TEXT("minecraft:logs"))) { SetStep(MCTS_CRAFT_PLANKS); return; } // inventory.contains(LOGS item tag) (:36-39)
		if (MCTutHasPunchedTreesPreviously()) { SetStep(MCTS_CRAFT_PLANKS); return; } // hasPunchedTreesPreviously (:43-46), shared with FindTree
	}
	// :44-53: (timeWaiting >= 600 || resetCount > 3) && toast == null -> add; HINT_DELAY = 600 (:17)
	if ((PtTimeWaiting >= 600 || PtResetCount > 3) && !PtToast)
	{
		TArray<FMCRichText> Atk; Atk.Add(MCTutKey(TEXT("attack"))); // DESCRIPTION = translatable("tutorial.punch_tree.description", key("attack")) (:18-19)
		GMCHud.Toasts.AddTutorialToast(4, 2 /* Icons.TREE, :124 */, MCTutTranslatable(TEXT("tutorial.punch_tree.title"), TArray<FMCRichText>()), MCTutTranslatable(TEXT("tutorial.punch_tree.description"), Atk), true); // progressable true (:51)
		PtToast = true;
	}
}

void FMCTutorialEngine::TickOpenInventory()
{
	OiTimeWaiting++; // OpenInventoryTutorialStep.java:28
	if (!IsSurvival()) { SetStep(MCTS_NONE); return; } // :29-32
	if (OiTimeWaiting >= 600 && !OiToast) // :33-39, HINT_DELAY = 600 (:13)
	{
		TArray<FMCRichText> Inv; Inv.Add(MCTutKey(TEXT("inventory"))); // DESCRIPTION = translatable("tutorial.open_inventory.description", key("inventory")) (:14-15)
		GMCHud.Toasts.AddTutorialToast(5, 3 /* Icons.RECIPE_BOOK, TutorialToast.java:125 */, MCTutTranslatable(TEXT("tutorial.open_inventory.title"), TArray<FMCRichText>()), MCTutTranslatable(TEXT("tutorial.open_inventory.description"), Inv), false);
		OiToast = true;
	}
}

void FMCTutorialEngine::TickCraftPlanks()
{
	CpTimeWaiting++; // CraftPlanksTutorialStep.java:30
	if (!IsSurvival()) { SetStep(MCTS_NONE); return; } // :31-34
	if (CpTimeWaiting == 1) // :35-43
	{
		if (MCTutInvHasTag(TEXT("minecraft:planks"))) { SetStep(MCTS_NONE); return; } // inventory.contains(PLANKS item tag) (:36-39)
		if (MCTutHasCraftedPlanksPreviously()) { SetStep(MCTS_NONE); return; } // hasCraftedPlanksPreviously(player, ItemTags.PLANKS) (:43-46)
	}
	if (CpTimeWaiting >= 1200 && !CpToast) // :44-53, HINT_DELAY = 1200 (:18); title/description plain (:15-16)
	{
		GMCHud.Toasts.AddTutorialToast(6, 4 /* Icons.WOODEN_PLANKS, TutorialToast.java:126 */, MCTutTranslatable(TEXT("tutorial.craft_planks.title"), TArray<FMCRichText>()), MCTutTranslatable(TEXT("tutorial.craft_planks.description"), TArray<FMCRichText>()), false);
		CpToast = true;
	}
}

void FMCTutorialEngine::PollInput(AMCUnrealPlayerController* PC)
{
	// LocalPlayer.java:784 onInput(input) per tick; MovementTutorialStepInstance.java:109-113:
	// forward/backward/left/right/jump -> moved = true. Q365b: the same bound KeyMappings TickMcPhysics polls.
	if (Step != MCTS_MOVEMENT) return;
	if (PC->IsInputKeyDown(MCBoundKey(TEXT("key.forward"))) || PC->IsInputKeyDown(MCBoundKey(TEXT("key.back"))) || PC->IsInputKeyDown(MCBoundKey(TEXT("key.left"))) || PC->IsInputKeyDown(MCBoundKey(TEXT("key.right"))) || PC->IsInputKeyDown(MCBoundKey(TEXT("key.jump")))) MvMoved = true;
}

void FMCTutorialEngine::PollLook(AMCUnrealPlayerController* PC)
{
	// MouseHandler.java:363 onMouse(xd, yd); MovementTutorialStepInstance.java:116-120: |xd| > 0.01 || |yd| > 0.01 -> turned.
	// Polled as the per-tick net view delta in degrees; the first tick of an instance has no previous to diff.
	if (Step != MCTS_MOVEMENT) return;
	if (MvHavePrevView)
	{
		const float DYaw = PC->McYaw - MvPrevYaw, DPitch = PC->McPitch - MvPrevPitch;
		if (FMath::Abs(DYaw) > 0.01F || FMath::Abs(DPitch) > 0.01F) MvTurned = true;
	}
	MvPrevYaw = PC->McYaw; MvPrevPitch = PC->McPitch; MvHavePrevView = true;
}

void FMCTutorialEngine::PollLookAt(AMCUnrealPlayerController* PC)
{
	// Minecraft.java:1919-1920: pick(1.0F) then tutorial.onLookAt(level, hitResult) every tick;
	// FindTreeTutorialStepInstance.java:64-71: a BLOCK hit whose state is in COMPLETES_FIND_TREE_TUTORIAL -> PUNCH_TREE.
	if (Step != MCTS_FIND_TREE) return;
	UMCConnection* Conn = PC->Connection;
	const double YR = FMath::DegreesToRadians((double)PC->McYaw), PR = FMath::DegreesToRadians((double)PC->McPitch);
	FMCBlockHit Hit;
	if (MCRaycastBlocks(*Conn, FVector(PC->McX, PC->McY + (double)GMCPlayer.EyeHeight(), PC->McZ), FVector(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR)), (float)GMCPlayer.AttrBlockRange, Hit))
	{
		if (MCTutTagHas(TEXT("minecraft:block"), TEXT("minecraft:completes_find_tree_tutorial"), (int32)Conn->GetBlockStateAt(Hit.PosX, Hit.PosY, Hit.PosZ))) SetStep(MCTS_PUNCH_TREE);
	}
}

void FMCTutorialEngine::PollOpenInventory(AMCUnrealPlayerController* PC)
{
	// Minecraft.java:2045-2056 handleKeybinds: keyInventory.consumeClick() -> tutorial.onOpenInventory() before the
	// InventoryScreen opens; polled as the GMCScr.Kind edge into MC_SCR_INVENTORY (MCScreen.h:52).
	const int32 Kind = (int32)GMCScr.Kind;
	if (Kind == (int32)MC_SCR_INVENTORY && PrevScrKind != Kind && Step == MCTS_OPEN_INVENTORY) SetStep(MCTS_CRAFT_PLANKS); // OpenInventoryTutorialStep.java:43-45
	PrevScrKind = Kind;
}

void FMCTutorialEngine::PollGetItem()
{
	// ClientPacketListener.java:1327/1356/1364 onGetItem fires per received item stack; polled as a per-slot item-id
	// edge over the 46 container-0 slots (MCHudState.h:50-53). A stack growth on an occupied slot keeps the id and
	// is missed, matching nothing Java does; new picks always change the id.
	if (PrevInvIds.Num() != 46) { for (int32 I = 0; I < 46; I++) PrevInvIds.Add(GMCHudState.Inventory[I].ItemId); return; } // first tick: baseline only
	for (int32 I = 0; I < 46; I++)
	{
		const int32 Cur = GMCHudState.Inventory[I].ItemId;
		if (Cur == PrevInvIds[I]) continue;
		PrevInvIds[I] = Cur;
		if (Cur < 0) continue; // slot emptied
		// FindTreeTutorialStepInstance.java:74-78 / PunchTreeTutorialStepInstance.java:84-88 / CraftPlanksTutorialStep.java:66-70
		if (Step == MCTS_FIND_TREE && MCTutTagHas(TEXT("minecraft:item"), TEXT("minecraft:completes_find_tree_tutorial"), Cur)) SetStep(MCTS_CRAFT_PLANKS);
		else if (Step == MCTS_PUNCH_TREE && MCTutTagHas(TEXT("minecraft:item"), TEXT("minecraft:logs"), Cur)) SetStep(MCTS_CRAFT_PLANKS);
		else if (Step == MCTS_CRAFT_PLANKS && MCTutTagHas(TEXT("minecraft:item"), TEXT("minecraft:planks"), Cur)) SetStep(MCTS_NONE);
	}
}

// PunchTreeTutorialStepInstance.onDestroyBlock (:66-81)
// isLog && percent > 0 -> toast.updateProgress(percent), percent >= 1.0 -> setStep(OPEN_INVENTORY);
// else toast != null -> updateProgress(0.0F); else isLog -> resetCount++
void FMCTutorialEngine::PollDestroyBlock(AMCUnrealPlayerController* PC, FMCActionState& Act)
{
	const bool bNow = Act.bDestroying;
	const int32 X = Act.X, Y = Act.Y, Z = Act.Z;
	UMCConnection* Conn = PC->Connection;
	auto Event = [&](int32 Ex, int32 Ey, int32 Ez, uint32 State, float Percent)
	{
		const bool bIsLog = MCTutTagHas(TEXT("minecraft:block"), TEXT("minecraft:logs"), (int32)State);
		if (bIsLog && Percent > 0.0F)
		{
			if (PtToast) GMCHud.Toasts.SetTutorialProgress(4, Percent); // :69-71
			if (Percent >= 1.0F) SetStep(MCTS_OPEN_INVENTORY);          // :73-75
		}
		else if (PtToast) GMCHud.Toasts.SetTutorialProgress(4, 0.0F);   // :76-77
		else if (bIsLog) PtResetCount++;                                // :78-80
	};
	// Java fires these from MultiPlayerGameMode per frame; the engine polls once per tick. The instabuild
	// continue path (:241, 1.0F) never runs here because instabuild does not set Act.bDestroying
	// (MCActions.cpp:678-684) and creative exits the tutorial to NONE on the next step tick anyway.
	if (bNow && !PrevDestroying) Event(X, Y, Z, Conn->GetBlockStateAt(X, Y, Z), Conn->IsInstabuild() ? 1.0F : 0.0F); // :165 instabuild start 1.0F / :185 normal start 0.0F
	else if (bNow) Event(X, Y, Z, Conn->GetBlockStateAt(X, Y, Z), FMath::Clamp(Act.Progress, 0.0F, 1.0F));          // :259 continue: clamp(destroyProgress, 0, 1)
	else if (PrevDestroying)
	{
		const uint32 State = Conn->GetBlockStateAt(PrevDX, PrevDY, PrevDZ);
		if (State == 0) Event(PrevDX, PrevDY, PrevDZ, PrevDestroyState, 1.0F); // :259 completing tick: clamp >= 1 -> 1.0F, block now air
		else Event(PrevDX, PrevDY, PrevDZ, State, -1.0F);                      // :218 stopDestroyBlock: -1.0F
	}
	PrevDestroying = bNow; PrevDX = X; PrevDY = Y; PrevDZ = Z;
	if (bNow) PrevDestroyState = Conn->GetBlockStateAt(X, Y, Z); // the state while the break runs, for the completing edge
}

void MCTutorialTick(AMCUnrealPlayerController* PC, FMCActionState& Act)
{
	GMCTutorialEngine.Tick(PC, Act);
}