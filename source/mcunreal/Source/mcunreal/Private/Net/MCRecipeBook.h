// MCRecipeBook.h — Q125: recipe book store. ClientboundRecipeBookAddPacket (GameProtocols.java:217,
// 217 - 141 = 76 = 0x4C), ClientboundRecipeBookRemovePacket (:218 = 0x4D),
// ClientboundRecipeBookSettingsPacket (:219 = 0x4E), ClientboundPlaceGhostRecipePacket (:206 = 0x41).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Net/MCBuffer.h"
#include "Gui/MCToasts.h"

// One SlotDisplay node, flat inside FMCRecipeBookEntry::Slots; Children = root indices of nested displays.
struct FMCRecipeSlot
{
	int32 TypeId = -1;           // slot_display registry wire id (SlotDisplays.java:8-18 order)
	int32 ItemId = -1;           // item (4) holder / item_stack (5) template item; -1 none
	int32 Count = 1;             // item_stack count (ItemStackTemplate.java:33)
	TArray<int32> ItemIds;       // tag (6) direct-form holders (ByteBufCodecs.java:739)
	FString TagName;             // tag (6) named form Identifier (ByteBufCodecs.java:736-737)
	int32 ComponentTypeId = -1;  // only_with_component (3) DataComponentType registry id
	FString TrimPatternName;     // smithing_trim (8) TrimPattern asset_id (TrimPattern.java:26)
	FMCRichText TrimDescription; // smithing_trim description Component via the Text callback (TrimPattern.java:27-28)
	bool bTrimDecal = false;     // smithing_trim decal BOOL (TrimPattern.java:30)
	TArray<int32> Children;      // nested slot roots (types 2, 3, 7, 8, 9, 10)
};

// Ingredient = HolderSet<Item> (Ingredient.java:27-28): named tag or direct item ids.
struct FMCIngredientSet
{
	FString TagName;
	TArray<int32> ItemIds;
};

struct FMCRecipeBookEntry
{
	int32 Id = -1;               // RecipeDisplayId index VAR_INT (RecipeDisplayId.java:8-10)
	int32 DisplayTypeId = -1;    // recipe_display registry wire id (RecipeDisplays.java:8-12 order)
	int32 CategoryId = -1;       // recipe_book_category registry wire id (RecipeDisplayEntry.java:26)
	FString CategoryName;        // resolved from the synced registry / built-in order (RecipeBookCategories.java:7-19)
	int32 Group = INDEX_NONE;    // OPTIONAL_VAR_INT group (RecipeDisplayEntry.java:24), INDEX_NONE = empty
	int32 Width = 0, Height = 0;             // shaped only (ShapedCraftingRecipeDisplay.java:25-28)
	int32 ResultSlot = -1;       // display.result() root slot index
	int32 StationSlot = -1;      // display.craftingStation() root slot index
	int32 ResultItemId = -1, ResultCount = 1; // top-level item_stack result capture (SlotDisplay.java:261-268)
	int32 IngredientSlot = -1, FuelSlot = -1; // furnace ingredient/fuel (FurnaceRecipeDisplay.java:24-32)
	int32 Duration = 0; float Experience = 0.f; // furnace duration VAR_INT + experience FLOAT (:33-36)
	int32 InputSlot = -1;        // stonecutter input (StonecutterRecipeDisplay.java:17-25)
	int32 TemplateSlot = -1, BaseSlot = -1, AdditionSlot = -1; // smithing (SmithingRecipeDisplay.java:20-32)
	TArray<int32> IngredientSlots;           // shaped/shapeless ingredient roots
	TArray<FMCIngredientSet> CraftingRequirements; // optional list<Ingredient> (RecipeDisplayEntry.java:28-29)
	TArray<FMCRecipeSlot> Slots;             // flat SlotDisplay tree for this display
	bool bNotification = false; // Entry flags bit 1 FLAG_NOTIFICATION (ClientboundRecipeBookAddPacket.java:30,44-46)
	bool bHighlight = false;    // Entry flags bit 2 FLAG_HIGHLIGHT (:31,48-50)
};

// RecipeBookSettings.TypeSettings (RecipeBookSettings.java:114-128): open BOOL + filtering BOOL.
struct FMCRecipeBookTypeSettings
{
	bool bOpen = false, bFiltering = false;
};

// RecipeCollection: one grid page of display ids under a category (ClientRecipeBook.java:55-77).
struct FMCRecipeBookCollection
{
	int32 CategoryId = -1;
	TArray<int32> EntryIds;
};

class FMCRecipeBook
{
public:
	using FRegistries = TMap<FString, TArray<TPair<FString, FNbtTag>>>; // UMCConnection::Registries shape

	// ClientboundRecipeBookAddPacket body (:12-18): VarInt count + entries {RecipeDisplayEntry + flags BYTE}
	// + replace BOOL. handleRecipeBookAdd (ClientPacketListener.java:1640-1659): replace clears first,
	// then per entry add + highlight + notification toast, then rebuildCollections (:1658,1679-1680).
	// Text turns the wire Component NBT tag (TrimPattern description) into FMCRichText.
	static void ReadAdd(FMCReader& R, const FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	// ClientboundRecipeBookRemovePacket.java:12-14: VarInt count + RecipeDisplayId VAR_INTs.
	// ClientRecipeBook.remove (:33-36) drops known + highlight; the listener rebuilds (:1669).
	static void ReadRemove(FMCReader& R);
	// ClientboundRecipeBookSettingsPacket.java:10-12 → RecipeBookSettings.STREAM_CODEC
	// (RecipeBookSettings.java:15-25): crafting, furnace, blastFurnace, smoker TypeSettings.
	static void ReadSettings(FMCReader& R);
	// ClientboundPlaceGhostRecipePacket.java:11-17: CONTAINER_ID VarInt (FriendlyByteBuf.java:544-546)
	// + RecipeDisplay. handlePlaceRecipe (ClientPacketListener.java:2228-2236): kept for the
	// containerId match → fillGhostRecipe.
	static void ReadGhost(FMCReader& R, const FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	static int32 GhostContainerId();
	static const FMCRecipeBookEntry* GhostFor(int32 ContainerId); // null when the id does not match

	static const TArray<FMCRecipeBookEntry>& Entries();
	static const FMCRecipeBookEntry* Find(int32 Id); // ClientRecipeBook.known lookup (:24,29-31)
	// ClientRecipeBook.rebuildCollections (:55-101): per category, grouped by the entry group.
	static void RebuildCollections();
	static const TArray<FMCRecipeBookCollection>& Collections(); // allCollections (:103-105)
	// Collections of one recipe_book_category (getCollection :107-109), by CategoryId.
	static TArray<int32> CollectionsForCategory(int32 CategoryId);
	// SearchRecipeBookCategory tabs (SearchRecipeBookCategory.java:9-17): 0 CRAFTING, 1 FURNACE,
	// 2 BLAST_FURNACE, 3 SMOKER; collection indices of the included categories (ClientRecipeBook.java:65-73).
	static TArray<int32> CollectionsForSearch(int32 SearchIndex);
	// ClientRecipeBook highlight set (:43-53).
	static bool IsHighlighted(int32 Id);
	static void RemoveHighlight(int32 Id);
	// RecipeBookSettings per RecipeBookType (RecipeBookType.java:4-7): 0 CRAFTING, 1 FURNACE,
	// 2 BLAST_FURNACE, 3 SMOKER (getSettings RecipeBookSettings.java:62-69).
	static const FMCRecipeBookTypeSettings& BookSettings(int32 BookType);
	// Toast rule (ClientPacketListener.java:1653-1655 → RecipeToast.addOrUpdate RecipeToast.java:72-83):
	// one buffered FMCToast Kind Recipe whose RecipeItems are (crafting station, unlocked result) pairs;
	// the caller feeds each pair to FMCToasts::AddOrUpdateRecipeToast (MCHudWidget.cpp NativeTick).
	static void TakeToasts(TArray<FMCToast>& Out);
	// Bumped on every mutation so the Gui can tell when the book changed (same rule as FMCRecipeSync).
	static int32 SyncGeneration();
};