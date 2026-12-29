// Mining, attacking and item use as the vanilla client does it: Minecraft.startAttack / continueAttack / startUseItem and
// MultiPlayerGameMode, on the hardness, tool, food and entity size tables from Tools/java/DumpGameplay.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

struct FMCItemInfo
{
	enum : uint8 { BlockItem = 1, Food = 2, AlwaysEdible = 4, HasTool = 8, HoldToUse = 16 };
	uint8 Flags = 0;
	int32 UseTicks = 0;
	float DefaultSpeed = 1.0f;
	TArray<float> Speed;    // per block id, only with HasTool
	TArray<uint8> Correct;
};

// Content/MCUnreal/Data/mcgameplay.bin.
class FMCGameplayData
{
public:
	static const FMCGameplayData& Get();
	bool IsLoaded() const { return Hardness.Num() > 0; }
	bool HasUseAction(uint32 State) const { return StateFlags.IsValidIndex((int32)State) && (StateFlags[State] & 2) != 0; }
	const FMCItemInfo& Item(int32 Id) const { return Items.IsValidIndex(Id) ? Items[Id] : NoItem; }
	FVector2f EntitySize(const FString& TypeName) const; // width, height
	// BlockBehaviour.getDestroyProgress for the local player holding ItemId.
	float DestroyProgress(uint32 State, int32 ItemId, const struct FMCPackComps* Own = nullptr) const; // Own: components of this very stack, its TOOL counts instead of the item's
private:
	void Load();
	TArray<float> Hardness; TArray<uint16> BlockId; TArray<uint8> StateFlags;
	TArray<FMCItemInfo> Items; TArray<FVector3f> EntityDims;
	FMCItemInfo NoItem;
};

// Q217b: Minecraft.pickBlockOrEntity (c264 Minecraft.java:2541-2554), the keyPickItem middle mouse
// (Options.java:671 mouse button 2) with no screen open: pick packet for the crosshair target.
void MCPickBlockOrEntity(class AMCUnrealPlayerController* PC);

// WorldBorder.isWithinBounds(pos) (WorldBorder.java:196-200).
bool MCAct_WithinBorder(int32 X, int32 Y, int32 Z);
// LocalPlayer.pick: the entity that is nearer than the block under the crosshair, -1 none.
int32 MCAct_LookedAtEntity(const class UMCConnection& C, const FVector& Eye, const FVector& Dir);
void MCAct_AfterUse(const FMCHudState::FSlot& Before); // what using up or eating an item does besides: its cooldown; Before = the stack as it was
// Entity.isColliding (Entity.java:336-339) of the own player: the collision shape of State at P meets the box B.
bool MCAct_CollidesWithState(uint32 State, const FIntVector& P, const FBox3d& B);

// Click and mining state of the one local player; ticked by AMCUnrealPlayerController::TickMcActions.
struct FMCActionState
{
	int32 AttackClicks = 0, UseClicks = 0; // presses since the last tick
	bool bAttackHeld = false, bUseHeld = false;
	int32 MissTime = 0, RightClickDelay = 0;
	bool bDestroying = false;
	int32 X = 0, Y = 0, Z = 0, Direction = 0, DestroyDelay = 0, DestroyItem = -1;
	int32 CarriedIndex = -1; // MultiPlayerGameMode.java:308 carriedIndex, -1 = never sent
	float Progress = 0.0f;
};
