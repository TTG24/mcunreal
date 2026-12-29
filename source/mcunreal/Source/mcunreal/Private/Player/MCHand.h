// MCHand.h: the player's own hands: what they hold, swing, use and look like through the player's eyes. Also how items are used at all, and the needles of compass and clock.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "World/MCItemModels.h"

class UProceduralMeshComponent;

struct FMCItemUse // how a kind of item is used; from Content/MCUnreal/Data/mcitemuse.bin
{
	enum : uint8 { SwapAnimation = 1, Piercing = 2, Shield = 4, AttackRange = 8, Kinetic = 16 };
	enum : uint8 { None, Eat, Drink, Block, Bow, Trident, Crossbow, Spyglass, TootHorn, Brush, Bundle, Spear };
	uint8 Use = 0, AttackSwing = 1, InteractSwing = 1, Flags = 1; int32 UseTicks = 0, AttackTicks = 6, InteractTicks = 6; float SwapScale = 1, AttackSpeed = 4, MinCharge = 0; // swings: 0 none, 1 whack, 2 stab
	int32 ContactCooldown = 0, Delay = 0, MaxTicks[3] = { -1, -1, -1 }; float ForwardMovement = 0;                                                                         // only with Kinetic
	int32 Rarity() const { return Flags >> 6; }
	static const FMCItemUse& Of(int32 ItemId); static FMCItemUse OfSlot(const FMCHudState::FSlot& Stack); // OfSlot: with what the server put on this one
};
int32 MCItemViewId(const FMCHudState::FSlot& Item, bool bUsing, int32 UsedTicks, int32 Hand = -1); // which picture of an item with several: a drawn bow, a compass that points somewhere. Hand -1: not in a hand
bool MCItemBundle_Draw(struct FMCGuiList& L, const FMCHudState::FSlot& S, double X, double Y);     // an open bundle with the chosen thing in it; false: it is closed
const FMCHudState::FSlot& MCHandItem(int32 Hand);                                                  // 0 main, 1 off
double MCFov_ModifyDeathOrFluid(double Fov, bool bDead, bool bInFluid, float Partial, double EffectScale);

struct FMCHand
{
	bool bUsing = false; int32 UseHand = 0, UseRemaining = 0, UseTotal = 0, UseItemId = -1; int32 UsedTicks() const { return UseTotal - UseRemaining; }
	void StartUse(int32 Hand); void StopUse() { bUsing = false; UseRemaining = 0; UseItemId = -1; } void CompleteUse(); void ConsumeSound() const;
	void ItemUsed(int32 Hand) { Hands[Hand != 0].High = 0; } // it goes down and comes up again

	bool Swing(int32 Hand, int32 Type, int32 Ticks); bool IsSwinging() const { return SwingHand >= 0; } float SwingAmount(float Partial) const { return FMath::Lerp(SwungWas, Swung < SwungWas ? Swung + 1 : Swung, Partial); } // false: still at the start of the last one
	int32 LastSwingType() const { return SwingType; } int32 LastSwingTicks() const { return SwingLasts; } int32 SwingSerial = 0, SwingHandLast = 0; // Serial: one more with every swing
	int32 AttackTicker = 0; void ResetAttackStrength() { AttackTicker = SwapTicker = 0; } float AttackStrength(float Ahead) const;

	struct FTotemAct { FMCHudState::FSlot Item; int32 Ticks = 0; float OffX = 0, OffY = 0; } Totem; void ActivateTotem(); // it saved the player: flies before the eyes

	struct FTarget { bool bSet = false; FString Dim; FIntVector Pos = FIntVector::ZeroValue; }; FTarget Spawn, Recovery; FString Dim; // Dim: where the player is
	float CompassTo(const FTarget& T) const; float Clock() const { return bDaytime ? Sun.At : Lost[1].At; } bool bDaytime = true;      // from 0 to 1, once round

	FMCPose HurtPose; FString Skin = TEXT("mob/player/slim/steve"); bool bSlim = true, bInvisible = false, bAutoSpin = false, bFishing = false;
	void Tick(float XRot, float YRot, bool bHandsBusy);
	void Draw(UProceduralMeshComponent* Mesh, float Partial, float XRot, float YRot, const FVector& Cam, const FRotator& Rot, float Fov, float HudFov, const FVector2D& Light, bool bBob);
private:
	struct FNeedle { float At = 0, Speed = 0; void Pull(float To, float Keeps); } North, Sun, Lost[2]; // Lost: point anywhere, of compass and clock
	struct FHeld { FMCHudState::FSlot Item; float High = 0, HighWas = 0; } Hands[2]; int32 LastMain = -2;  // High: 0 out of sight, 1 up
	struct FLag { float Is = 0, Was = 0; void Follow(float To) { Was = Is; Is += (To - Is) / 2; } } LagX, LagY; bool bFollows = false; // the hands come a little after the head
	int32 SwingHand = -1, SwingType = 1, SwingLasts = 6, SwingTicks = 0, SwapTicker = 0, Sections = 0; float Swung = 0, SwungWas = 0;
	void DrawHand(int32 Hand, const FMCPose& Eye, float Partial, float XRot, const FVector2D& Light, FMCItemMeshes& Out) const; bool Shows(int32 Hand) const;
};
extern FMCHand GMCHand;
