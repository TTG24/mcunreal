#include "Gui/MCTutorial.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCStats.h"
#include "Net/MCTagStore.h"
#include "Player/MCActions.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "World/MCBlockRegistry.h"

namespace
{
enum EStep { Walk, FindTree, PunchTree, OpenBag, MakePlanks, Over, Unread }; const TCHAR* const StepNames[] = { TEXT("movement"), TEXT("find_tree"), TEXT("punch_tree"), TEXT("open_inventory"), TEXT("craft_planks"), TEXT("none") }; const TCHAR* const Trees = TEXT("minecraft:completes_find_tree_tutorial"); const TCHAR* const Logs = TEXT("minecraft:logs"); const TCHAR* const Planks = TEXT("minecraft:planks");
struct FHint { const TCHAR* Name; int32 Picture; bool bBar; TArray<const TCHAR*> Keys, TitleKeys; }; const FHint& HintOf(int32 I) // Keys: put into the text, TitleKeys: into the title; bBar: it shows how far one is
{
	static const FHint All[] = { { TEXT("move"), 0, true, { TEXT("jump") }, { TEXT("forward"), TEXT("left"), TEXT("back"), TEXT("right") } }, { TEXT("find_tree"), 2, false }, { TEXT("punch_tree"), 2, true, { TEXT("attack") } }, { TEXT("open_inventory"), 3, false, { TEXT("inventory") } }, { TEXT("craft_planks"), 4, false }, { TEXT("look"), 1, true } }; return All[I];
}
constexpr int32 LookHint = Over; struct { int32 Step = Unread, Age = 0, Moved = 0, Looked = 0, MovedAt = -1, Tries = 0; uint32 Shown = 0; float Yaw = 0, Pitch = 0; bool bLooks = false, bHits = false; FIntVector Block; uint32 State = 0; } Now; // Age: of this step, in ticks; Shown: a bit for every hint on the screen; bHits: a block was being broken

bool In(const TCHAR* Registry, const TCHAR* Tag, int32 Id) { const TArray<int32>* All = GMCTags.Find(Registry, Tag); return All && All->Contains(Id); }
bool Carries(const TCHAR* Tag) { for (int32 I = 9; I < 45; ++I) if (const FMCHudState::FSlot& S = GMCHudState.Inventory[I]; S.Count > 0 && In(TEXT("minecraft:item"), Tag, S.ItemId)) return true; return false; }
bool HasBrokenTrees() { enum { Mined = 0 }; TSet<FString> Names; const FMCStats& Stats = GMCGameScreens.Stats.Stats; for (int32 I = 0; I < GMCBlockRegistry.States.Num(); ++I) { Names.Add(GMCBlockRegistry.States[I].Name); if (Stats.Get(Mined, Names.Num() - 1) > 0 && In(TEXT("minecraft:block"), Trees, I)) return true; } return false; } // the kinds of blocks are counted in the order of the registry
bool HasMadePlanks() { enum { Crafted = 1 }; if (const TArray<int32>* All = GMCTags.Find(TEXT("minecraft:item"), Planks)) for (const int32 I : *All) if (GMCGameScreens.Stats.Stats.Get(Crafted, I) > 0) return true; return false; }
void Hide(int32 I) { if (Now.Shown & 1 << I) GMCHud.Toasts.HideTutorialToast(I + 1); Now.Shown &= ~(1 << I); }
void Show(int32 I)
{
	if (Now.Shown & 1 << I) return; Now.Shown |= 1 << I; const FHint& H = HintOf(I); auto Say = [&](const TCHAR* Part, const TArray<const TCHAR*>& Keys) { TArray<FMCRichText> With; for (const TCHAR* K : Keys) { const FMCKeyMapping* M = GMCOptions.FindKey(FString(TEXT("key.")) + K); FMCRichText T = MCPlainText(MCKey_Say(M ? M->Key : FString(TEXT("key.keyboard.unknown")))); for (FMCTextRun& R : T) R.bBold = true; With.Add(MoveTemp(T)); } return MCNarrate_Rich(*(FString(TEXT("tutorial.")) + H.Name + Part), With); }; GMCHud.Toasts.AddTutorialToast(I + 1, H.Picture, Say(TEXT(".title"), H.TitleKeys), Say(TEXT(".description"), H.Keys), H.bBar);
}
void Go(int32 To) { for (int32 I = 0; I <= LookHint; ++I) Hide(I); Now = {}; Now.Step = To; GMCOptions.Strings.Add(TEXT("tutorialStep"), StepNames[To]); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); }

void Moves(AMCUnrealPlayerController* PC, bool bSurvival)
{
	constexpr int32 Enough = 40; for (const TCHAR* K : { TEXT("key.forward"), TEXT("key.back"), TEXT("key.left"), TEXT("key.right"), TEXT("key.jump") }) if (PC->IsInputKeyDown(MCBoundKey(K))) { ++Now.Moved; break; } if (Now.bLooks && (FMath::Abs(PC->McYaw - Now.Yaw) > 0.01f || FMath::Abs(PC->McPitch - Now.Pitch) > 0.01f)) ++Now.Looked; Now.Yaw = PC->McYaw; Now.Pitch = PC->McPitch; Now.bLooks = true;
	const bool bMoved = Now.Moved > Enough, bLooked = Now.Looked > Enough; if (bMoved) { Hide(Walk); if (Now.MovedAt < 0) Now.MovedAt = Now.Age; } if (bLooked) Hide(LookHint); if (bMoved && bLooked) { Go(bSurvival ? FindTree : Over); return; } if (Now.Age < 100) return; if (!bMoved) Show(Walk); else if (Now.Age - Now.MovedAt >= 20) Show(LookHint); GMCHud.Toasts.SetTutorialProgress(Walk + 1, Now.Moved / (float)Enough); GMCHud.Toasts.SetTutorialProgress(LookHint + 1, Now.Looked / (float)Enough);
}
bool Punches(UMCConnection& C, const FMCActionState& Act) // true: a log is down
{
	const FIntVector At(Act.X, Act.Y, Act.Z); const uint32 There = C.GetBlockStateAt(Now.Block.X, Now.Block.Y, Now.Block.Z); auto IsLog = [](uint32 S) { return In(TEXT("minecraft:block"), Logs, (int32)S); }; const bool bStopped = Now.bHits && (!Act.bDestroying || At != Now.Block); if (bStopped && !There && IsLog(Now.State)) return true; const bool bStarts = Act.bDestroying && (!Now.bHits || bStopped); if (bStopped && IsLog(There)) ++Now.Tries;
	if (bStarts) { Now.Block = At; Now.State = C.GetBlockStateAt(At.X, At.Y, At.Z); if (IsLog(Now.State)) { if (C.IsInstabuild()) return true; ++Now.Tries; } } Now.bHits = Act.bDestroying; GMCHud.Toasts.SetTutorialProgress(PunchTree + 1, Now.bHits && IsLog(Now.State) ? FMath::Clamp(Act.Progress, 0.0f, 1.0f) : 0.0f); return false;
}
bool SeesTree(AMCUnrealPlayerController* PC, UMCConnection& C) { const double Yaw = FMath::DegreesToRadians(PC->McYaw), Pitch = FMath::DegreesToRadians(PC->McPitch); FMCBlockHit H; return MCRaycastBlocks(C, FVector(PC->McX, PC->McY + GMCPlayer.EyeHeight(), PC->McZ), FVector(-FMath::Sin(Yaw) * FMath::Cos(Pitch), -FMath::Sin(Pitch), FMath::Cos(Yaw) * FMath::Cos(Pitch)), GMCPlayer.AttrBlockRange, H) && In(TEXT("minecraft:block"), Trees, (int32)C.GetBlockStateAt(H.PosX, H.PosY, H.PosZ)); }
}
void MCTutorialTick(AMCUnrealPlayerController* PC, FMCActionState& Act)
{
	if (!PC || !PC->Connection) return; UMCConnection& C = *PC->Connection; if (Now.Step == Unread) { const FString Name = GMCOptions.Strings.FindRef(TEXT("tutorialStep")); Now.Step = Over; for (int32 I = 0; I < Over; ++I) if (Name == StepNames[I]) Now.Step = I; return; } if (Now.Step == Over) return; ++Now.Age; const bool bSurvival = C.JoinGameGameType == MC264::GT_SURVIVAL, bFirst = Now.Age == 1; if (Now.Step == Walk) { Moves(PC, bSurvival); return; } if (!bSurvival) { Go(Over); return; }
	switch (Now.Step)
	{
	case FindTree: if (Carries(Trees) || (bFirst && HasBrokenTrees())) Go(MakePlanks); else if (SeesTree(PC, C)) Go(PunchTree); else if (Now.Age >= 6000) Show(FindTree); break;
	case PunchTree: if (Carries(Logs) || (bFirst && HasBrokenTrees())) Go(MakePlanks); else if (Punches(C, Act)) Go(OpenBag); else if (Now.Age >= 600 || Now.Tries > 3) Show(PunchTree); break;
	case OpenBag: if (GMCScr.Kind == MC_SCR_INVENTORY) Go(MakePlanks); else if (Now.Age >= 600) Show(OpenBag); break;
	case MakePlanks: if (Carries(Planks) || (bFirst && HasMadePlanks())) Go(Over); else if (Now.Age >= 1200) Show(MakePlanks); break; default: break;
	}
}
