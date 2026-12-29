// MCMenuKinds.h: the container pages as a table: the picture, the slots and where the words stand. What only one of them has is in MCMenuPages.
#pragma once
#include "CoreMinimal.h"

enum EMCScrKind : uint8
{
	MC_SCR_CLOSED, MC_SCR_INVENTORY, MC_SCR_CHEST, MC_SCR_FURNACE, MC_SCR_CRAFTING, MC_SCR_BREWING, MC_SCR_SHULKER, MC_SCR_HOPPER, MC_SCR_DISPENSER, MC_SCR_CRAFTER, MC_SCR_ANVIL,
	MC_SCR_GRINDSTONE, MC_SCR_SMITHING, MC_SCR_STONECUTTER, MC_SCR_LOOM, MC_SCR_CARTOGRAPHY, MC_SCR_ENCHANT, MC_SCR_BEACON, MC_SCR_BLAST_FURNACE, MC_SCR_SMOKER, MC_SCR_MERCHANT, MC_SCR_MOUNT
};
struct FMCSlotBlock { int32 X, Y, Columns = 1, Rows = 1; const TCHAR* Icon = nullptr; }; // slots side by side; Icon: what an empty one shows
struct FMCMenuKind
{
	enum : int32 { None = -1, Middle = -2 };
	EMCScrKind Kind; int32 Type; const TCHAR* Picture; TArray<FMCSlotBlock> Slots; int32 TitleX = 8, TitleY = 6, W = 176, H = 166, InvX = 8, InvY = 84, LabelX = 8; // Type: its number on the wire; Inv: the own 36 slots; Label: the word above them
	int32 Book = None, BookX = 0, BookUp = 0; TArray<FMCSlotBlock> After;                                                                                        // Book: which recipe book; BookUp: its button, up from the middle of the screen; After: slots behind the own ones
};
const FMCMenuKind* MCMenuKind_Of(uint8 Kind);
const FMCMenuKind* MCMenuKind_OfType(int32 Type); // null: a chest
