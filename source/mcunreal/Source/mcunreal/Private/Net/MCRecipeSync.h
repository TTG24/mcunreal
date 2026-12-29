// MCRecipeSync.h — Q103: ClientboundUpdateRecipesPacket (play-CB 0x89, GameProtocols.java:278
// addPacket order → 278-141 = 137). Decodes the stonecutter SingleInputSet
// (ClientboundUpdateRecipesPacket.java:15-24) and serves the loom selectable-pattern lists
// (LoomMenu.java:135-142). Item ids are raw wire VarInt holder ids — the same space as
// FMCHudState::FSlot::ItemId / GItemNames indices (MCConnection.cpp:1575-1576).
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCStonecutterEntry
{
	TArray<int32> ItemIds;   // ingredient holderSet direct form (ByteBufCodecs.java:724-730)
	FString TagName;         // ingredient holderSet tag form (ByteBufCodecs.java:719-721); item-tag contents are not stored client-side (CFG_CB_UPDATE_TAGS discarded, MCConnection.cpp:1235)
	int32 ResultItemId = -1; // result item from the item_stack SlotDisplay (stonecutter results are ItemStackSlotDisplay, SlotDisplay.java:261-268)
	int32 ResultCount = 1;   // ItemStackTemplate count (ItemStackTemplate.java:33)
};

// Q103: ItemStackTemplate wire (ItemStackTemplate.java:30-38) = item holder VarInt + VAR_INT count
// + DataComponentPatch; the patch is skipped by MCConnection.cpp's inventory component table
// (FMC_InvSkipCompPatch, MCConnection.cpp:2004-2029; GCompTypes fallback :1580-1581).
bool MC_RecipeSkipTemplate(FMCReader& R, int32& OutItemId, int32& OutCount);

class FMCRecipeSync
{
public:
	// ClientboundUpdateRecipesPacket.STREAM_CODEC (ClientboundUpdateRecipesPacket.java:18-24):
	// itemSets map (discarded) + SingleInputSet entries kept in server order.
	static void Read(FMCReader& R);
	static const TArray<FMCStonecutterEntry>& StonecutterEntries();
	// Bumped on every Read so the Gui can tell when the synced list changed (scroll reset rule).
	static int32 SyncGeneration();
	// StonecutterMenu.setupRecipeList (StonecutterMenu.java:137-145) + SingleInputSet.selectByInput
	// (SelectableRecipe.java:45-47): result ids of entries whose ingredient contains ItemId;
	// empty input → empty list. Tag ingredients never match client-side (no item-tag contents).
	static TArray<int32> StonecutterFor(int32 ItemId);
	// LoomMenu.getSelectablePatterns (LoomMenu.java:135-142): PatternItemId <= 0 (empty pattern
	// slot) → the 32 no_item_required tag pattern names (LoomMenu.java:136-137); a pattern item →
	// its single PROVIDES_BANNER_PATTERNS pattern (LoomMenu.java:140-141); anything else → empty.
	static TArray<FString> LoomPatternsFor(int32 PatternItemId, const TArray<uint8>* Patch = nullptr); // Patch = the stack's own components: PROVIDES_BANNER_PATTERNS may name other ones
	// Index of a pattern name in the 32-name no_item_required order (= mccont3 BP sprite offset),
	// -1 when the pattern has no mccont3 sprite (flower, creeper, ... — the atlas lacks them).
	static int32 LoomPatternSpriteOffset(const FString& PatternName);
};