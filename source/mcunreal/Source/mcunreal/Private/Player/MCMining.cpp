#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCDoer.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "Player/MCStackParts.h"
#include "Player/MCUnrealPlayerController.h"
#include "Sound/MCSoundManager.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

static constexpr int32 Pause = 5; // ticks between two blocks

static bool ToolBreaks(const FMCHudState::FSlot& S, bool bFree) // swords and the like break nothing in creative mode
{
	if (S.Count <= 0) return true; const FString& Name = MCItemModels::NameOf(S.ItemId); if (Name == TEXT("debug_stick")) return false; if (!bFree) return true;
	if (const FMCPackComps* Own = S.Ext.Pack.Get()) { if (Own->Gone.Contains(TEXT("tool"))) return true; if (Own->Has.Contains(TEXT("tool"))) return Own->bToolCreative; } return !Name.EndsWith(TEXT("_sword")) && Name != TEXT("trident") && Name != TEXT("mace");
}
static bool OnlyForOperators(const FString& Block) { return Block.EndsWith(TEXT("command_block")) || Block == TEXT("structure_block") || Block == TEXT("jigsaw") || Block == TEXT("test_block") || Block == TEXT("test_instance_block"); }

uint32 FMCDoer::At(const FIntVector& B) const { return C.GetBlockStateAt(B.X, B.Y, B.Z); }
void FMCDoer::Tell(uint8 Action, const FIntVector& B, int32 Face, int32 Number) const { C.SendPlayerAction(Action, B.X, B.Y, B.Z, (int8)Face, Number); }
void FMCDoer::Put(const FIntVector& B, uint32 State) const { const uint32 Was = At(B); if (Was == State) return; C.RetainKnownServerState(B, Was); if (UMCWorldManager* W = World()) W->SetBlockState(B.X, B.Y, B.Z, State, true); }
void FMCDoer::Break(const FIntVector& B) const
{
	const FMCClicked Old = Clicked(B); if (!Old.State || !ToolBreaks(Stack(0), bFree) || (!C.IsGameMaster() && OnlyForOperators(Old.Name))) return; static const uint32 Water = MCPlace_StateOf(TEXT("water"), {}); // what stood in water leaves water
	Put(B, Old.Name == TEXT("water") || Old.Name == TEXT("lava") ? Old.State : FMCPhysicsData::Get().State(Old.State).Fluid == 1 ? Water : 0); MCSoundManager::OnLevelEvent(2001, (int32)Old.State, B.X, B.Y, B.Z, false, Old.State);
}
void FMCDoer::StopDigging() { if (!Act.bDestroying) return; Tell(MC264::PA_ABORT_DESTROY_BLOCK, { Act.X, Act.Y, Act.Z }); Act.bDestroying = false; Act.Progress = 0; GMCHand.ResetAttackStrength(); }
void FMCDoer::Strike(const FMCBlockHit& H)
{
	const FIntVector B(H.PosX, H.PosY, H.PosZ), Was(Act.X, Act.Y, Act.Z); const uint32 State = At(B); const FStack& Held = Stack(0); if ((bAdventure && !MCStack_WorksOn(Held, State, false)) || !MCAct_WithinBorder(B.X, B.Y, B.Z)) return;
	if (bFree) { const int32 Number = C.BeginPredictedAction(); Break(B); Tell(MC264::PA_START_DESTROY_BLOCK, B, H.Face, Number); Act.DestroyDelay = Pause; return; } if (Act.bDestroying && B == Was && Held.ItemId == Act.DestroyItem) return;
	if (Act.bDestroying) Tell(MC264::PA_ABORT_DESTROY_BLOCK, Was, H.Face); const int32 Number = C.BeginPredictedAction(); if (Clicked(B).Name.EndsWith(TEXT("redstone_ore"))) MCAmbientParticles::BlockUse(B.X, B.Y, B.Z, State); const float Share = FMCGameplayData::Get().DigShare(State, Held);
	if (State && Share >= 1) Break(B); // at the first touch
	else
	{
		Act.bDestroying = true; Act.X = B.X; Act.Y = B.Y; Act.Z = B.Z; Act.Direction = H.Face; Act.DestroyItem = Held.ItemId; Act.Progress = 0;
		if (State) { if (const FMCBlockSounds& Of = MCBlockSound_Set(State); !Of.Hit.IsEmpty()) MCSoundManager::Play(Of.Hit, EMCSoundSource::Blocks, FVector(B) + 0.5, (Of.Volume + 1) / 8, Of.Pitch / 2); MCParticles::HitBlock(B, H.Face, State); }
	}
	Tell(MC264::PA_START_DESTROY_BLOCK, B, H.Face, Number); UE_LOG(LogMCNoise, Log, TEXT("MINE start (%s) state=%u share=%.5f"), *B.ToString(), State, Share);
}
bool FMCDoer::Dig(const FMCBlockHit& H)
{
	const FIntVector B(H.PosX, H.PosY, H.PosZ); if (Act.DestroyDelay > 0) { --Act.DestroyDelay; return true; } const FStack& Held = Stack(0); if ((bFree && MCAct_WithinBorder(B.X, B.Y, B.Z)) || !Act.bDestroying || B != FIntVector(Act.X, Act.Y, Act.Z) || Held.ItemId != Act.DestroyItem) { Strike(H); return true; }
	const uint32 State = At(B); if (!State) { Act.bDestroying = false; return false; } Act.Progress += FMCGameplayData::Get().DigShare(State, Held);
	if (Act.Progress >= 1) { const int32 Number = C.BeginPredictedAction(); Act.bDestroying = false; Act.Progress = 0; Act.DestroyDelay = Pause; Break(B); Tell(MC264::PA_STOP_DESTROY_BLOCK, B, H.Face, Number); UE_LOG(LogMCNoise, Log, TEXT("MINE done (%s)"), *B.ToString()); }
	else if (Act.Direction != H.Face) { Act.Direction = H.Face; Tell(MC264::PA_CHANGE_DESTROY_DIRECTION, B, H.Face); } return true;
}
