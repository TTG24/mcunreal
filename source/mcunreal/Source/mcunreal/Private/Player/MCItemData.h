// MCItemData.h: what the game knows of every item, block state and kind of entity: how hard, how fast a tool, how big (Content/MCUnreal/Data/mcgameplay.bin).
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

struct FMCItemInfo
{
	enum : uint8 { BlockItem = 1, Food = 2, AlwaysEdible = 4, HasTool = 8, HoldToUse = 16 };
	uint8 Flags = 0; int32 UseTicks = 0; float DefaultSpeed = 1; TArray<float> Speed; TArray<uint8> Correct; // Speed, Correct: by block, only a tool has them; Correct: the block drops something
};
class FMCGameplayData
{
public:
	static const FMCGameplayData& Get();
	bool IsLoaded() const { return Hardness.Num() > 0; }
	bool HasUseAction(uint32 State) const { return StateFlags.IsValidIndex((int32)State) && (StateFlags[State] & Usable); }
	int32 BlockOf(uint32 State) const { return BlockId.IsValidIndex((int32)State) ? BlockId[State] : -1; } // the number of the block in the registry
	const FMCItemInfo& Item(int32 Id) const { return Items.IsValidIndex(Id) ? Items[Id] : NoItem; }
	FVector2f EntitySize(const FString& TypeName) const;                       // width and height
	float DigShare(uint32 State, const FMCHudState::FSlot& Tool) const;        // how much of the block the player breaks in a tick, 1 all of it
private:
	enum : uint8 { NeedsTool = 1, Usable = 2 };
	bool Read(); TArray<float> Hardness; TArray<uint16> BlockId; TArray<uint8> StateFlags; TArray<FMCItemInfo> Items; TMap<FString, FVector2f> Sizes; FMCItemInfo NoItem;
};
