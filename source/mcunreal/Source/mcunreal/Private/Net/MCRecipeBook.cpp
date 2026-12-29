// MCRecipeBook.cpp — Q125. Recipe book store. Packet bodies:
//   ClientboundRecipeBookAddPacket.java:12-18 (entries list + replace BOOL), Entry :29-51
//   (RecipeDisplayEntry + flags byte, FLAG_NOTIFICATION 1 / FLAG_HIGHLIGHT 2).
//   ClientboundRecipeBookRemovePacket.java:12-14 (list<RecipeDisplayId>).
//   ClientboundRecipeBookSettingsPacket.java:10-12 → RecipeBookSettings.java:15-25.
//   ClientboundPlaceGhostRecipePacket.java:11-17 (CONTAINER_ID VarInt + RecipeDisplay).
//   Handlers: ClientPacketListener.java:1640-1685, :2228-2236.
#include "Net/MCRecipeBook.h"
#include "Entity/MCEntityStore.h" // FMCEquipItem + MC_ReadItemPatch (MCEntityStore.h:50-51)

// The store persists across packets (same reason as MCRecipeSync.cpp:20-21): known entries keyed by
// display id (ClientRecipeBook.java:24), highlight set (:25), collections (:26-27), settings, ghost.
static TArray<FMCRecipeBookEntry> GRecipeBookEntries;
static TMap<int32, int32> GRecipeBookIndexById; // RecipeDisplayId -> GRecipeBookEntries index
static TSet<int32> GRecipeBookHighlight;
static TArray<FMCRecipeBookCollection> GRecipeBookCollections;
static TArray<TArray<int32>> GRecipeBookSearch; // per SearchRecipeBookCategory collection indices
static FMCRecipeBookTypeSettings GRecipeBookSettings[4]; // RecipeBookType.java:4-7 order
static TArray<FMCToast> GRecipeBookToasts;
static FMCRecipeBookEntry GRecipeBookGhost;
static int32 GRecipeBookGhostContainer = INDEX_NONE;
static int32 GRecipeBookGen = 0;

// recipe_book_category built-in registration order (RecipeBookCategories.java:7-19); the synced
// registry (CFG_CB_REGISTRY_DATA, MCConnection.cpp:1192-1212) normally provides the same names.
static const TCHAR* const GCategoryNames[13] = {
	TEXT("crafting_building_blocks"), TEXT("crafting_redstone"), TEXT("crafting_equipment"), TEXT("crafting_misc"),
	TEXT("furnace_food"), TEXT("furnace_blocks"), TEXT("furnace_misc"),
	TEXT("blast_furnace_blocks"), TEXT("blast_furnace_misc"), TEXT("smoker_food"),
	TEXT("stonecutter"), TEXT("smithing"), TEXT("campfire")
};

// SearchRecipeBookCategory included categories (SearchRecipeBookCategory.java:9-17), concatenated:
// CRAFTING [0,4), FURNACE [4,7), BLAST_FURNACE [7,9), SMOKER [9,10).
static const TCHAR* const GSearchIncludes[10] = {
	TEXT("crafting_equipment"), TEXT("crafting_building_blocks"), TEXT("crafting_misc"), TEXT("crafting_redstone"),
	TEXT("furnace_food"), TEXT("furnace_blocks"), TEXT("furnace_misc"),
	TEXT("blast_furnace_blocks"), TEXT("blast_furnace_misc"),
	TEXT("smoker_food")
};
static const int32 GSearchStart[4] = { 0, 4, 7, 9 };
static const int32 GSearchEnd[4] = { 4, 7, 9, 10 };

static FString FMC_RecipeBookCategoryName(int32 Id, const FMCRecipeBook::FRegistries* Regs)
{
	if (Regs)
		if (const TArray<TPair<FString, FNbtTag>>* Reg = Regs->Find(TEXT("minecraft:recipe_book_category")))
			if (Reg->IsValidIndex(Id)) return (*Reg)[Id].Key; // wire id = synced registry index (MCAmbientParticles.cpp:110)
	return Id >= 0 && Id < 13 ? FString(GCategoryNames[Id]) : FString();
}

static int32 FMC_RecipeBookCategoryIdByName(const FString& Name)
{
	for (int32 i = 0; i < 13; ++i) if (Name == GCategoryNames[i]) return i;
	return -1;
}

// resolveForFirstStack (SlotDisplay.java:54-56): first resolvable item in the slot subtree;
// -1 when nothing resolves client-side (empty / named tag / composite without direct items).
static int32 FMC_RecipeBookFirstItem(const FMCRecipeBookEntry& E, int32 SlotIdx)
{
	if (SlotIdx < 0 || SlotIdx >= E.Slots.Num()) return -1;
	const FMCRecipeSlot& S = E.Slots[SlotIdx];
	if (S.ItemId >= 0) return S.ItemId;
	if (S.ItemIds.Num()) return S.ItemIds[0];
	for (const int32 Child : S.Children)
	{
		const int32 V = FMC_RecipeBookFirstItem(E, Child);
		if (V >= 0) return V;
	}
	return -1;
}

// Recursive SlotDisplay reader (SlotDisplay.java:39-40 registry dispatch); returns the node index
// appended to Slots. Type ids per SlotDisplays.java:8-18 registration order.
static int32 FMC_RecipeBookReadSlot(FMCReader& R, TArray<FMCRecipeSlot>& Slots,
	const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	const int32 Type = R.ReadVarInt();
	FMCRecipeSlot S; S.TypeId = Type;
	switch (Type)
	{
	case 0: break; // empty = unit codec (SlotDisplay.java:202)
	case 1: break; // any_fuel = unit codec (SlotDisplay.java:118)
	case 2: S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text)); break; // with_any_potion contents (SlotDisplay.java:376-378)
	case 3: // only_with_component: source display + DataComponentType registry VarInt (SlotDisplay.java:294-300)
	{
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		S.ComponentTypeId = R.ReadVarInt();
		break;
	}
	case 4: S.ItemId = R.ReadVarInt(); break; // item = Item holder VarInt (SlotDisplay.java:228-230)
	case 5: // item_stack = ItemStackTemplate (SlotDisplay.java:265-267)
	{
		S.ItemId = R.ReadVarInt(); // Item.STREAM_CODEC holder id (ItemStackTemplate.java:31-32)
		S.Count = R.ReadVarInt();  // count VAR_INT (ItemStackTemplate.java:33)
		FMCEquipItem It; MC_ReadItemPatch(R, Regs, &It); // DataComponentPatch (ItemStackTemplate.java:35, MCConnection.cpp:2084-2088)
		break;
	}
	case 6: // tag = holderSet(ITEM) (SlotDisplay.java:353-355)
	{
		const int32 W = R.ReadVarInt(); // wire 0 → named tag, else W-1 direct holders (ByteBufCodecs.java:718,736-739)
		if (W == 0) S.TagName = R.ReadUtf();
		else for (int32 j = 0; j < W - 1; ++j) S.ItemIds.Add(R.ReadVarInt());
		break;
	}
	case 7: // dyed = dye + target (SlotDisplay.java:179-181)
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		break;
	case 8: // smithing_trim = base + material + TrimPattern holder (SlotDisplay.java:325-333)
	{
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		const int32 V = R.ReadVarInt(); // holder(): 0 → direct form (ByteBufCodecs.java:693-695)
		if (V == 0)
		{
			S.TrimPatternName = R.ReadUtf(); // Identifier asset_id (TrimPattern.java:26)
			FNbtTag T; FMCNbt_ReadTag(R, T, true); S.TrimDescription = Text(T); // description Component (:27-28)
			S.bTrimDecal = R.ReadBool(); // decal BOOL (:30)
		}
		break;
	}
	case 9: // with_remainder = input + remainder (SlotDisplay.java:414-416)
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		break;
	case 10: // composite = list(SlotDisplay) (SlotDisplay.java:151-153)
	{
		const int32 N = R.ReadVarInt();
		for (int32 j = 0; j < N && R.Remaining() > 0; ++j) S.Children.Add(FMC_RecipeBookReadSlot(R, Slots, Regs, Text));
		break;
	}
	default: break;
	}
	Slots.Add(MoveTemp(S));
	return Slots.Num() - 1;
}

// RecipeDisplay.STREAM_CODEC (RecipeDisplay.java:14-15): recipe_display registry VarInt dispatch +
// per-type payload. Type ids per RecipeDisplays.java:8-12 registration order.
static void FMC_RecipeBookReadDisplay(FMCReader& R, FMCRecipeBookEntry& E,
	const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	E.DisplayTypeId = R.ReadVarInt();
	switch (E.DisplayTypeId)
	{
	case 0: // crafting_shapeless: ingredients list, result, station (ShapelessCraftingRecipeDisplay.java:20-28)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N && R.Remaining() > 0; ++i) E.IngredientSlots.Add(FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text));
		E.ResultSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.StationSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		break;
	}
	case 1: // crafting_shaped: VAR_INT width, height, ingredients list, result, station (ShapedCraftingRecipeDisplay.java:24-36)
	{
		E.Width = R.ReadVarInt();
		E.Height = R.ReadVarInt();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N && R.Remaining() > 0; ++i) E.IngredientSlots.Add(FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text));
		E.ResultSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.StationSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		break;
	}
	case 2: // furnace: ingredient, fuel, result, station + VAR_INT duration + FLOAT experience (FurnaceRecipeDisplay.java:24-38)
		E.IngredientSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.FuelSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.ResultSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.StationSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.Duration = R.ReadVarInt();
		E.Experience = R.ReadFloat();
		break;
	case 3: // stonecutter: input, result, station (StonecutterRecipeDisplay.java:17-25)
		E.InputSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.ResultSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.StationSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		break;
	case 4: // smithing: template, base, addition, result, station (SmithingRecipeDisplay.java:20-32)
		E.TemplateSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.BaseSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.AdditionSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.ResultSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		E.StationSlot = FMC_RecipeBookReadSlot(R, E.Slots, Regs, Text);
		break;
	default: break;
	}
	// Result item/count from the top-level item_stack result (SlotDisplay.java:261-268), the same
	// capture as MCRecipeSync.cpp:35-41.
	if (E.ResultSlot >= 0 && E.ResultSlot < E.Slots.Num())
	{
		const FMCRecipeSlot& RS = E.Slots[E.ResultSlot];
		if (RS.TypeId == 5) { E.ResultItemId = RS.ItemId; E.ResultCount = RS.Count; }
	}
}

// ClientRecipeBook.add (:29-31): known map keyed by display id, replace on duplicate.
static void FMC_RecipeBookStoreEntry(FMCRecipeBookEntry E)
{
	if (const int32* Existing = GRecipeBookIndexById.Find(E.Id)) GRecipeBookEntries[*Existing] = MoveTemp(E);
	else { const int32 Id = E.Id; const int32 At = GRecipeBookEntries.Add(MoveTemp(E)); GRecipeBookIndexById.Add(Id, At); }
}

// ClientRecipeBook.remove (:33-36): drop from known + highlight. RemoveAt shifts indices, so the
// id → index map is rebuilt.
static void FMC_RecipeBookRemoveEntry(int32 Id)
{
	if (GRecipeBookIndexById.Contains(Id))
	{
		GRecipeBookIndexById.Remove(Id);
		GRecipeBookEntries.RemoveAll([Id](const FMCRecipeBookEntry& E) { return E.Id == Id; });
		GRecipeBookIndexById.Reset();
		for (int32 i = 0; i < GRecipeBookEntries.Num(); ++i) GRecipeBookIndexById.Add(GRecipeBookEntries[i].Id, i);
	}
	GRecipeBookHighlight.Remove(Id);
}

void FMCRecipeBook::ReadAdd(FMCReader& R, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	// Entries are buffered because `replace` arrives after the list (ClientboundRecipeBookAddPacket.java:12-18)
	// and handleRecipeBookAdd clears before adding (ClientPacketListener.java:1643-1645).
	TArray<FMCRecipeBookEntry> Parsed;
	const int32 N = R.ReadVarInt(); // list<Entry> (ClientboundRecipeBookAddPacket.java:13)
	for (int32 i = 0; i < N && R.Remaining() > 0; ++i)
	{
		FMCRecipeBookEntry E;
		E.Id = R.ReadVarInt(); // RecipeDisplayId index (RecipeDisplayEntry.java:20-21, RecipeDisplayId.java:8-10)
		FMC_RecipeBookReadDisplay(R, E, Regs, Text); // RecipeDisplay (:22-23)
		if (const int32 G = R.ReadVarInt(); G != 0) E.Group = G - 1; // OPTIONAL_VAR_INT = one VarInt: 0 empty, else value + 1 (ByteBufCodecs.java:122-124)
		E.CategoryId = R.ReadVarInt(); // registry(RECIPE_BOOK_CATEGORY) (:26-27)
		E.CategoryName = FMC_RecipeBookCategoryName(E.CategoryId, Regs);
		if (R.ReadBool()) // optional list<Ingredient> craftingRequirements (:28-29)
		{
			const int32 M = R.ReadVarInt();
			for (int32 j = 0; j < M && R.Remaining() > 0; ++j)
			{
				FMCIngredientSet Ing;
				const int32 W = R.ReadVarInt(); // Ingredient = holderSet(ITEM) (Ingredient.java:27-28)
				if (W == 0) Ing.TagName = R.ReadUtf(); // named tag (ByteBufCodecs.java:736-737)
				else for (int32 k = 0; k < W - 1; ++k) Ing.ItemIds.Add(R.ReadVarInt()); // direct holders (:739)
				E.CraftingRequirements.Add(MoveTemp(Ing));
			}
		}
		const uint8 Flags = R.ReadUByte(); // Entry flags byte (ClientboundRecipeBookAddPacket.java:35)
		E.bNotification = (Flags & 1) != 0; // FLAG_NOTIFICATION (:30,44-46)
		E.bHighlight = (Flags & 2) != 0;    // FLAG_HIGHLIGHT (:31,48-50)
		Parsed.Add(MoveTemp(E));
	}
	const bool bReplace = R.ReadBool(); // replace BOOL (:15)
	UE_LOG(LogTemp, Log, TEXT("RECIPE BOOK 0x4C: %d of %d recipes, replace %d, %d bytes left"), Parsed.Num(), N, bReplace ? 1 : 0, (int32)R.Remaining());
	if (bReplace) { GRecipeBookEntries.Reset(); GRecipeBookIndexById.Reset(); GRecipeBookHighlight.Reset(); } // ClientRecipeBook.clear (:38-41)
	for (const FMCRecipeBookEntry& E : Parsed)
	{
		FMC_RecipeBookStoreEntry(E); // ClientPacketListener.java:1647-1648
		if (E.bHighlight) GRecipeBookHighlight.Add(E.Id); // :1649-1651 addHighlight
		if (E.bNotification) // :1653-1655 → RecipeToast.addOrUpdate (RecipeToast.java:72-83)
		{
			// One buffered singleton toast accumulates the entries (RecipeToast.java:20 recipeItems); the
			// drain feeds each pair to FMCToasts::AddOrUpdateRecipeToast, which keeps Java's live singleton.
			if (GRecipeBookToasts.IsEmpty()) { FMCToast T; T.Kind = FMCToast::EKind::Recipe; GRecipeBookToasts.Add(MoveTemp(T)); } // getToast null → new RecipeToast (:73-77)
			FMCToast& T = GRecipeBookToasts[0];
			T.RecipeItems.Add(TPair<int32, int32>(FMC_RecipeBookFirstItem(E, E.StationSlot), FMC_RecipeBookFirstItem(E, E.ResultSlot))); // addItem(craftingStation, result) resolveForFirstStack (:80-82)
		}
	}
	FMCRecipeBook::RebuildCollections(); // refreshRecipeBook (ClientPacketListener.java:1658,1679-1680)
	++GRecipeBookGen;
}

void FMCRecipeBook::ReadRemove(FMCReader& R)
{
	const int32 N = R.ReadVarInt(); // ClientboundRecipeBookRemovePacket.java:13 list<RecipeDisplayId>
	for (int32 i = 0; i < N && R.Remaining() > 0; ++i) FMC_RecipeBookRemoveEntry(R.ReadVarInt()); // RecipeDisplayId VAR_INT (RecipeDisplayId.java:8-10)
	FMCRecipeBook::RebuildCollections(); // ClientPacketListener.java:1665-1669
	++GRecipeBookGen;
}

void FMCRecipeBook::ReadSettings(FMCReader& R)
{
	// RecipeBookSettings.STREAM_CODEC (RecipeBookSettings.java:15-25): crafting, furnace, blastFurnace,
	// smoker; each TypeSettings = open BOOL + filtering BOOL (:122-128). replaceFrom semantics
	// (:107-112): all four replaced.
	for (int32 i = 0; i < 4; ++i)
	{
		GRecipeBookSettings[i].bOpen = R.ReadBool();
		GRecipeBookSettings[i].bFiltering = R.ReadBool();
	}
	FMCRecipeBook::RebuildCollections(); // handleRecipeBookSettings refreshes (ClientPacketListener.java:1675-1676)
	++GRecipeBookGen;
}

void FMCRecipeBook::ReadGhost(FMCReader& R, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	GRecipeBookGhost = FMCRecipeBookEntry();
	GRecipeBookGhostContainer = R.ReadVarInt(); // CONTAINER_ID = VarInt (ClientboundPlaceGhostRecipePacket.java:12, FriendlyByteBuf.java:544-546)
	FMC_RecipeBookReadDisplay(R, GRecipeBookGhost, Regs, Text); // RecipeDisplay (:13-14)
	++GRecipeBookGen;
}

int32 FMCRecipeBook::GhostContainerId() { return GRecipeBookGhostContainer; }

const FMCRecipeBookEntry* FMCRecipeBook::GhostFor(int32 ContainerId)
{
	return GRecipeBookGhostContainer == ContainerId ? &GRecipeBookGhost : nullptr; // ClientPacketListener.java:2231 containerId match
}

const TArray<FMCRecipeBookEntry>& FMCRecipeBook::Entries() { return GRecipeBookEntries; }

const FMCRecipeBookEntry* FMCRecipeBook::Find(int32 Id)
{
	const int32* Idx = GRecipeBookIndexById.Find(Id); // ClientRecipeBook.known lookup (:24,29-31)
	return Idx && GRecipeBookEntries.IsValidIndex(*Idx) ? &GRecipeBookEntries[*Idx] : nullptr;
}

void FMCRecipeBook::RebuildCollections()
{
	// ClientRecipeBook.rebuildCollections (:55-77) + categorizeAndGroupRecipes (:79-101). Java iterates
	// the known HashMap (order arbitrary); we keep packet order. No group → own collection; entries
	// sharing (category, group) merge into the collection first seen for that pair (:86-97).
	GRecipeBookCollections.Reset();
	TMap<int32, TArray<int32>> ByCategory; // CategoryId → collection indices
	TMap<TPair<int32, int32>, int32> GroupCollection;
	for (const FMCRecipeBookEntry& E : GRecipeBookEntries)
	{
		if (E.Group == INDEX_NONE)
		{
			FMCRecipeBookCollection C; C.CategoryId = E.CategoryId; C.EntryIds.Add(E.Id);
			ByCategory.FindOrAdd(E.CategoryId).Add(GRecipeBookCollections.Add(MoveTemp(C)));
		}
		else
		{
			const TPair<int32, int32> Key(E.CategoryId, E.Group);
			const int32* Existing = GroupCollection.Find(Key);
			if (Existing) GRecipeBookCollections[*Existing].EntryIds.Add(E.Id);
			else
			{
				FMCRecipeBookCollection C; C.CategoryId = E.CategoryId; C.EntryIds.Add(E.Id);
				const int32 NewIdx = GRecipeBookCollections.Add(MoveTemp(C));
				GroupCollection.Add(Key, NewIdx);
				ByCategory.FindOrAdd(E.CategoryId).Add(NewIdx);
			}
		}
	}
	// Search tabs (ClientRecipeBook.java:65-73): each SearchRecipeBookCategory collects the collections
	// of its included categories (SearchRecipeBookCategory.java:9-17).
	GRecipeBookSearch.Reset();
	for (int32 S = 0; S < 4; ++S)
	{
		TArray<int32>& Out = GRecipeBookSearch.AddDefaulted_GetRef();
		for (int32 i = GSearchStart[S]; i < GSearchEnd[S]; ++i)
			if (const TArray<int32>* Idxs = ByCategory.Find(FMC_RecipeBookCategoryIdByName(GSearchIncludes[i])))
				Out.Append(*Idxs);
	}
}

const TArray<FMCRecipeBookCollection>& FMCRecipeBook::Collections() { return GRecipeBookCollections; } // allCollections (ClientRecipeBook.java:103-105)

TArray<int32> FMCRecipeBook::CollectionsForCategory(int32 CategoryId)
{
	TArray<int32> Out;
	for (int32 i = 0; i < GRecipeBookCollections.Num(); ++i) // getCollection (:107-109) keyed by category; we key by the wire id
		if (GRecipeBookCollections[i].CategoryId == CategoryId) Out.Add(i);
	return Out;
}

TArray<int32> FMCRecipeBook::CollectionsForSearch(int32 SearchIndex)
{
	return GRecipeBookSearch.IsValidIndex(SearchIndex) ? GRecipeBookSearch[SearchIndex] : TArray<int32>();
}

bool FMCRecipeBook::IsHighlighted(int32 Id) { return GRecipeBookHighlight.Contains(Id); } // ClientRecipeBook.java:43-45

void FMCRecipeBook::RemoveHighlight(int32 Id) { GRecipeBookHighlight.Remove(Id); } // ClientRecipeBook.java:47-49

const FMCRecipeBookTypeSettings& FMCRecipeBook::BookSettings(int32 BookType)
{
	return GRecipeBookSettings[BookType >= 0 && BookType < 4 ? BookType : 0]; // RecipeBookType.java:4-7
}

void FMCRecipeBook::TakeToasts(TArray<FMCToast>& Out) { Out = MoveTemp(GRecipeBookToasts); }

int32 FMCRecipeBook::SyncGeneration() { return GRecipeBookGen; }