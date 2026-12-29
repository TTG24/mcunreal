// MCRecipeSync.cpp — Q103. ClientboundUpdateRecipesPacket wire
// (ClientboundUpdateRecipesPacket.java:18-24, StreamCodec.composite):
//   itemSets map: VarInt count + count×{Identifier key + RecipePropertySet value}; key =
//   ResourceKey.streamCodec → Identifier.STREAM_CODEC = STRING_UTF8 (Identifier.java:20);
//   value = list(Item.STREAM_CODEC) = VarInt n + n VarInt item holders (RecipePropertySet.java:30-32,
//   holderRegistry wire = VarInt registry id, ByteBufCodecs.java:693-695). Discarded — no use yet.
//   SingleInputSet: VarInt count + count×{HolderSet<Item> ingredient + SlotDisplay}
//   (SelectableRecipe.java:33-39; Ingredient.CONTENTS_STREAM_CODEC = holderSet(Registries.ITEM),
//   Ingredient.java:27-28). HolderSet (ByteBufCodecs.java:717-730): VarInt 0 → tag Identifier utf;
//   else VarInt n → n item holder VarInts. SlotDisplay (SlotDisplay.java:39-40): VarInt type id in
//   SlotDisplays.java:8-18 registration order + per-type payload (cited at each case below).
#include "Net/MCRecipeSync.h"
#include "Net/MCTagStore.h"
#include "Net/MCConnection.h"
#include "Gui/MCMenuRules.h" // MCMenu_PatchValue
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // Net/MCConnection.cpp
#include "Generated/MCItemIcons.generated.h"

using namespace MCItemIcons;

// Stonecutter entries in server order (ClientboundUpdateRecipesPacket.java:21 SingleInputSet),
// shared by Read/StonecutterEntries/StonecutterFor; Gen bumps per packet so the Gui can detect
// list changes (scroll-reset rule).
static TArray<FMCStonecutterEntry> GRecipeEntries;
static int32 GRecipeGen = 0;

// Recursive SlotDisplay reader; OutItemId/OutCount capture only the top-level item_stack
// (type 5) result — nested displays just need their bytes consumed.
static void FMC_RecipeReadDisplay(FMCReader& R, int32* OutItemId, int32* OutCount)
{
	const int32 Type = R.ReadVarInt(); // registry SLOT_DISPLAY type id (SlotDisplays.java:8-18)
	switch (Type)
	{
	case 0: break;                                                     // empty = unit (SlotDisplay.java:202)
	case 1: break;                                                     // any_fuel = unit (SlotDisplay.java:118)
	case 2: FMC_RecipeReadDisplay(R, nullptr, nullptr); break;         // with_any_potion = display (SlotDisplay.java:376-378)
	case 3: FMC_RecipeReadDisplay(R, nullptr, nullptr); R.ReadVarInt(); break; // only_with_component = source + DataComponentType registry VarInt (SlotDisplay.java:294-300, DataComponentType.java:18)
	case 4: R.ReadVarInt(); break;                                     // item = Item holder (SlotDisplay.java:228-230)
	case 5:                                                             // item_stack = ItemStackTemplate (SlotDisplay.java:265-267)
	{
		int32 Id = -1, Cnt = 1;
		MC_RecipeSkipTemplate(R, Id, Cnt);
		if (OutItemId) *OutItemId = Id;
		if (OutCount) *OutCount = Cnt;
	}
	break;
	case 6:                                                             // tag = holderSet(ITEM) (SlotDisplay.java:353-355)
	{
		const int32 M = R.ReadVarInt();
		if (M == 0) R.ReadUtf();
		else for (int32 j = 1; j < M; ++j) R.ReadVarInt(); // M = the count + 1
	}
	break;
	case 7: FMC_RecipeReadDisplay(R, nullptr, nullptr); FMC_RecipeReadDisplay(R, nullptr, nullptr); break; // dyed = dye + target (SlotDisplay.java:179-181)
	case 8:                                                             // smithing_trim = base + material + TrimPattern holder (SlotDisplay.java:325-333)
	{
		FMC_RecipeReadDisplay(R, nullptr, nullptr);
		FMC_RecipeReadDisplay(R, nullptr, nullptr);
		const int32 V = R.ReadVarInt(); // holder(): 0 → direct form (ByteBufCodecs.java:693-695)
		if (V == 0) { R.ReadUtf(); FNbtTag T; FMCNbt_ReadTag(R, T, true); R.ReadBool(); } // Identifier + ComponentSerialization NBT + BOOL decal (TrimPattern.java:25-33)
	}
	break;
	case 9: FMC_RecipeReadDisplay(R, nullptr, nullptr); FMC_RecipeReadDisplay(R, nullptr, nullptr); break; // with_remainder = input + remainder (SlotDisplay.java:414-416)
	case 10:                                                            // composite = list(SlotDisplay) (SlotDisplay.java:151-153)
	{
		const int32 M = R.ReadVarInt();
		for (int32 j = 0; j < M; ++j) FMC_RecipeReadDisplay(R, nullptr, nullptr);
	}
	break;
	default: break;
	}
}

void FMCRecipeSync::Read(FMCReader& R)
{
	TArray<FMCStonecutterEntry>& Entries = GRecipeEntries;
	Entries.Reset();
	// itemSets map (ClientboundUpdateRecipesPacket.java:19): VarInt count + entries, discarded.
	const int32 SetCount = R.ReadVarInt();
	for (int32 i = 0; i < SetCount; ++i)
	{
		R.ReadUtf(); // ResourceKey Identifier (Identifier.java:20)
		const int32 ItemCount = R.ReadVarInt(); // RecipePropertySet.java:30-32
		for (int32 j = 0; j < ItemCount; ++j) R.ReadVarInt(); // item holder VarInt (ByteBufCodecs.java:693-695)
	}
	// SingleInputSet (SelectableRecipe.java:33-39): VarInt count + SingleInputEntry list.
	const int32 Count = R.ReadVarInt();
	for (int32 i = 0; i < Count; ++i)
	{
		FMCStonecutterEntry E;
		const int32 N = R.ReadVarInt(); // HolderSet<Item>: 0 → tag, else n - 1 ids (ByteBufCodecs.java:717-730)
		if (N == 0) E.TagName = R.ReadUtf();
		else for (int32 j = 1; j < N; ++j) E.ItemIds.Add(R.ReadVarInt());
		FMC_RecipeReadDisplay(R, &E.ResultItemId, &E.ResultCount);
		Entries.Add(MoveTemp(E));
	}
	if (R.Remaining() > 0) UE_LOG(LogMCUnreal, Warning, TEXT("RECIPES: %d bytes were not read"), R.Remaining());
	++GRecipeGen;
}

const TArray<FMCStonecutterEntry>& FMCRecipeSync::StonecutterEntries()
{
	return GRecipeEntries;
}

int32 FMCRecipeSync::SyncGeneration()
{
	return GRecipeGen;
}

TArray<int32> FMCRecipeSync::StonecutterFor(int32 ItemId)
{
	TArray<int32> Out;
	if (ItemId <= 0) return Out; // empty input → SingleInputSet.empty() (StonecutterMenu.java:140-143)
	// selectByInput filter (SelectableRecipe.java:45-47): entries whose ingredient test passes.
	// Direct lists by id, tags by the synced item tags; server order preserved.
	for (const FMCStonecutterEntry& E : GRecipeEntries)
		if (E.TagName.IsEmpty() ? E.ItemIds.Contains(ItemId) : GMCTags.Has(TEXT("minecraft:item"), E.TagName, ItemId)) Out.Add(E.ResultItemId);
	return Out;
}

// The 32 no_item_required banner patterns in tag order — data/minecraft/tags/banner_pattern/
// no_item_required.json (BannerPatternTags.java:8 tag key). Static table read from the jar data
// order already extracted in-project (MCScreenWidget.cpp:646-655 LoomPatternNames,
// mcunreal/tools/cont3_build.py:60-67); only while the server has not sent the tag.
static const TCHAR* const GNoItemRequiredPatterns[32] = {
	TEXT("square_bottom_left"), TEXT("square_bottom_right"), TEXT("square_top_left"), TEXT("square_top_right"),
	TEXT("stripe_bottom"), TEXT("stripe_top"), TEXT("stripe_left"), TEXT("stripe_right"),
	TEXT("stripe_center"), TEXT("stripe_middle"), TEXT("stripe_downright"), TEXT("stripe_downleft"),
	TEXT("small_stripes"), TEXT("cross"), TEXT("straight_cross"), TEXT("triangle_bottom"),
	TEXT("triangle_top"), TEXT("triangles_bottom"), TEXT("triangles_top"), TEXT("diagonal_left"),
	TEXT("diagonal_up_right"), TEXT("diagonal_up_left"), TEXT("diagonal_right"), TEXT("circle"),
	TEXT("rhombus"), TEXT("half_vertical"), TEXT("half_horizontal"), TEXT("half_vertical_right"),
	TEXT("half_horizontal_bottom"), TEXT("border"), TEXT("gradient"), TEXT("gradient_up")
};

// Loom pattern items (ItemTags.LOOM_PATTERNS, VanillaItemTagsProvider.java:660-672): each item's
// PROVIDES_BANNER_PATTERNS component holds the pattern_item/<x> tag (BannerPatternTags.java:9-18)
// whose content is the single <x> BannerPattern (LoomMenu.getSelectablePatterns, LoomMenu.java:140-141).
struct FMCPatternItemEntry { const char* ItemName; const TCHAR* PatternName; };
static const FMCPatternItemEntry GPatternItems[10] = {
	{ "flower_banner_pattern", TEXT("flower") },
	{ "creeper_banner_pattern", TEXT("creeper") },
	{ "skull_banner_pattern", TEXT("skull") },
	{ "mojang_banner_pattern", TEXT("mojang") },
	{ "globe_banner_pattern", TEXT("globe") },
	{ "piglin_banner_pattern", TEXT("piglin") },
	{ "flow_banner_pattern", TEXT("flow") },
	{ "guster_banner_pattern", TEXT("guster") },
	{ "field_masoned_banner_pattern", TEXT("field_masoned") },
	{ "bordure_indented_banner_pattern", TEXT("bordure_indented") },
};

static bool MCLoom_OfTag(const FString& Tag, TArray<FString>& Out) // the patterns of a tag that the server sent, in its order
{
	const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:banner_pattern"), Tag); if (!Ids) return false;
	for (const int32 Id : *Ids) { FString N = MCEntity_RegistryName(TEXT("minecraft:banner_pattern"), Id); N.RemoveFromStart(TEXT("minecraft:")); if (!N.IsEmpty()) Out.Add(N); } return true;
}
TArray<FString> FMCRecipeSync::LoomPatternsFor(int32 PatternItemId, const TArray<uint8>* Patch)
{
	TArray<FString> Out; TArray<uint8> Own; bool bGone = false;
	if (PatternItemId > 0 && Patch && Patch->Num() && MCMenu_PatchValue(*Patch, MCC_PROVIDES_BANNER_PATTERNS, Own, bGone)) // HolderSet (ByteBufCodecs.java:717-730)
	{
		if (bGone) return Out; FMCReader R(Own.GetData(), Own.Num()); const int32 N = R.ReadVarInt(); if (N == 0) { MCLoom_OfTag(R.ReadUtf(), Out); return Out; }
		for (int32 i = 1; i < N && !R.Eof(); ++i) { FString P = MCEntity_RegistryName(TEXT("minecraft:banner_pattern"), R.ReadVarInt()); P.RemoveFromStart(TEXT("minecraft:")); Out.Add(P); } return Out;
	}
	if (PatternItemId <= 0 && MCLoom_OfTag(TEXT("minecraft:no_item_required"), Out)) return Out;
	if (PatternItemId <= 0) // empty pattern slot → NO_ITEM_REQUIRED tag list (LoomMenu.java:136-137)
		for (int32 i = 0; i < 32; ++i) Out.Add(FString(GNoItemRequiredPatterns[i]));
	else
	{
		// wire item id → pattern name; GItemNames scan cached once (same convention as
		// MCScr_ItemIdByName, MCScreen.cpp:1028-1033).
		static TMap<int32, FString> Map;
		if (Map.IsEmpty())
			for (int32 i = 0; i < 10; ++i)
				for (int32 j = 0; j < (int32)GItemCount; ++j)
					if (FString(UTF8_TO_TCHAR(GItemNames[j])) == FString(UTF8_TO_TCHAR(GPatternItems[i].ItemName)))
					{ Map.Add(j, FString(GPatternItems[i].PatternName)); break; }
		if (const FString* P = Map.Find(PatternItemId)) if (!MCLoom_OfTag(TEXT("minecraft:pattern_item/") + *P, Out)) Out.Add(*P);
		// non-pattern item in the slot: no PROVIDES_BANNER_PATTERNS component → empty (LoomMenu.java:140-141)
	}
	return Out;
}

int32 FMCRecipeSync::LoomPatternSpriteOffset(const FString& PatternName)
{
	for (int32 i = 0; i < 32; ++i)
		if (PatternName == GNoItemRequiredPatterns[i]) return i;
	return -1; // flower/creeper/... have no mccont3 atlas sprite (cont3_build.py crops lack them)
}