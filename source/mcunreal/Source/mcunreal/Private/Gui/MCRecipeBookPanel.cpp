// MCRecipeBook.cpp — Q126: recipe book panel. Java sources (<java-source>/c264/net/minecraft/client):
//   gui/screens/recipebook/RecipeBookComponent.java (RBC), RecipeBookPage.java (RBP), RecipeButton.java (RB),
//   OverlayRecipeComponent.java (ORC), GhostSlots.java (GS), CraftingRecipeBookComponent.java (CRBC),
//   FurnaceRecipeBookComponent.java (FRBC), PlaceRecipeHelper.java (PRH);
//   gui/widgets/ItemTabButton.java (ITB), gui/screen/RecipeCollection.java (RC);
//   search/SessionSearchTrees.java (:54-79 FullTextSearchTree); RecipeDisplayEntry.java (:33-39).
#include "Gui/MCRecipeBookPanel.h"
#include "Gui/MCHudState.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split
#include "Gui/MCItemTooltip.h" // Q192: MCItemTooltip_Lines for the hovered recipe's result item
#include "Gui/MCItemDecor.h"   // Q440: MCItemDecor_Draw for the ghost result's itemDecorations (GS:61)
#include "Sound/MCSoundManager.h" // Q465: MCSoundManager::PlayUi ui.button.click (AW:130 playDownSound)
#include "Gui/MCScreen.h"      // Q192: GMCScr (Conn) for the RegName registry lookup
#include "Net/MCConnection.h"  // Q192: UMCConnection::EntityStore
#include "Player/MCOptions.h"  // Q192: GMCOptions.Get("advancedItemTooltips") (MCOptions.cpp:190)
#include "Net/MCTagStore.h" // GMCTags: named ingredient tags
#include "Generated/MCItemIcons.generated.h"

// The nested displays whose items show: dyed = its target, smithing_trim = its base, with_remainder = its input, others = all.
static TArray<int32> FMC_RB_Shown(const FMCRecipeSlot& S)
{
	if (S.TypeId == 7 && S.Children.Num() > 1) return { S.Children[1] };
	if ((S.TypeId == 8 || S.TypeId == 9) && S.Children.Num()) return { S.Children[0] };
	return S.Children;
}

// resolveForStacks (SlotDisplay.java): every item in the slot subtree; flat mirror of MCRecipeBook.cpp:60-72
// FMC_RecipeBookFirstItem, which keeps only the first.
static void FMC_RB_SlotItems(const FMCRecipeBookEntry& E, int32 SlotIdx, TArray<int32>& Out)
{
	if (SlotIdx < 0 || SlotIdx >= E.Slots.Num()) return;
	const FMCRecipeSlot& S = E.Slots[SlotIdx];
	if (S.ItemId >= 0) Out.Add(S.ItemId);
	for (const int32 Id : S.ItemIds) Out.Add(Id);
	if (!S.TagName.IsEmpty()) if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:item"), S.TagName)) Out.Append(*Ids);
	for (const int32 Child : FMC_RB_Shown(S)) FMC_RB_SlotItems(E, Child, Out);
}

// Count per resolved stack, parallel to FMC_RB_SlotItems: item_stack (5) keeps its template count (MCRecipeBook.cpp:96,
// ItemStackTemplate.java:19), everything else resolves to a fresh count-1 stack (DisplayContentsFactory.java:14-16).
static void FMC_RB_SlotCounts(const FMCRecipeBookEntry& E, int32 SlotIdx, TArray<int32>& Out)
{
	if (SlotIdx < 0 || SlotIdx >= E.Slots.Num()) return;
	const FMCRecipeSlot& S = E.Slots[SlotIdx];
	if (S.ItemId >= 0) Out.Add(S.Count);
	for (int32 J = 0; J < S.ItemIds.Num(); ++J) Out.Add(1);
	if (!S.TagName.IsEmpty()) if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:item"), S.TagName)) for (int32 J = 0; J < Ids->Num(); ++J) Out.Add(1);
	for (const int32 Child : FMC_RB_Shown(S)) FMC_RB_SlotCounts(E, Child, Out);
}

// First item of a slot subtree (resolveForStacks order).
static int32 FMC_RB_FirstItem(const FMCRecipeBookEntry& E, int32 SlotIdx)
{
	if (SlotIdx < 0 || SlotIdx >= E.Slots.Num()) return -1;
	const FMCRecipeSlot& S = E.Slots[SlotIdx];
	if (S.ItemId >= 0) return S.ItemId;
	if (S.ItemIds.Num()) return S.ItemIds[0];
	if (!S.TagName.IsEmpty()) if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:item"), S.TagName); Ids && Ids->Num()) return (*Ids)[0];
	for (const int32 Child : FMC_RB_Shown(S))
	{
		const int32 V = FMC_RB_FirstItem(E, Child);
		if (V >= 0) return V;
	}
	return -1;
}

// SessionSearchTrees.java:54-79 updateRecipes: FullTextSearchTree over every result item's tooltip lines
// (:48-52 getTooltipLines: strip formatting, trim, drop empties; lowercased by SearchTree.plainText :22;
// :62 Default.NORMAL, no asCreative) + the item identifiers. Built once per item id and kept.
static const FString& FMC_RB_SearchText(int32 ItemId)
{
	static TMap<int32, FString> Cache;
	if (const FString* Found = Cache.Find(ItemId)) return *Found;
	FMCHudState::FSlot TS;
	TS.ItemId = ItemId;
	TS.Count = 1;
	auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
	{
		return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // :875 precedent
	};
	const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(TS, false, false, RegName); // :62 Default.NORMAL
	FString Joined;
	for (const FMCRichText& Line : RawLines)
	{
		const FString S = MCTextString(Line).TrimStartAndEnd().ToLower(); // :50 stripFormatting + trim
		if (!S.IsEmpty()) Joined += S + TEXT("\n"); // :51 filter non-empty
	}
	return Cache.Add(ItemId, MoveTemp(Joined));
}

// Tab icons are Items.* (CRBC:27-33, FurnaceScreen:18-22, BlastFurnaceScreen:18-21, SmokerScreen:18-19);
// wire ids are the GItemNames declaration order (MCItemIcons.generated.h:1742), resolved by name here.
static int32 FMC_RB_TabItem(const TCHAR* Name)
{
	const FString Want(Name);
	for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCItemIcons::GItemNames); ++i) if (FString(MCItemIcons::GItemNames[i]) == Want) return i;
	return -1;
}

// The screen's tab list per RecipeBookType (RecipeBookType.java:4-7: 0 CRAFTING, 1 FURNACE, 2 BLAST_FURNACE,
// 3 SMOKER). Search tab first (compass icon, search tab name "gui.recipebook.tab.all", RBC:651-653); category
// tabs carry the recipe_book_category wire ids (MCRecipeBook.cpp:26-31 registration order).
static void FMC_RB_BuildTabs(int32 BookType, TArray<FMCRecipeBookPanel::FMC_RB_TabInfo>& Out)
{
	FMCRecipeBookPanel::FMC_RB_TabInfo Search;
	Search.SearchIndex = BookType;
	Search.Primary = FMC_RB_TabItem(TEXT("compass")); // RBC:652 Items.COMPASS
	Out.Add(Search);
	if (BookType == 0) // CRBC:27-33 CraftingScreen tabs
	{
		FMCRecipeBookPanel::FMC_RB_TabInfo T;
		T.Primary = FMC_RB_TabItem(TEXT("iron_axe")); T.Secondary = FMC_RB_TabItem(TEXT("golden_sword")); T.CategoryId = 2; // CRAFTING_EQUIPMENT
		Out.Add(T);
		T = FMCRecipeBookPanel::FMC_RB_TabInfo(); T.Primary = FMC_RB_TabItem(TEXT("bricks")); T.CategoryId = 0; // CRAFTING_BUILDING_BLOCKS
		Out.Add(T);
		T = FMCRecipeBookPanel::FMC_RB_TabInfo(); T.Primary = FMC_RB_TabItem(TEXT("lava_bucket")); T.Secondary = FMC_RB_TabItem(TEXT("apple")); T.CategoryId = 3; // CRAFTING_MISC
		Out.Add(T);
		T = FMCRecipeBookPanel::FMC_RB_TabInfo(); T.Primary = FMC_RB_TabItem(TEXT("redstone")); T.CategoryId = 1; // CRAFTING_REDSTONE
		Out.Add(T);
	}
	else if (BookType == 1) // FurnaceScreen:18-22
	{
		FMCRecipeBookPanel::FMC_RB_TabInfo T;
		T.Primary = FMC_RB_TabItem(TEXT("porkchop")); T.CategoryId = 4; // furnace_food
		Out.Add(T);
		T = FMCRecipeBookPanel::FMC_RB_TabInfo(); T.Primary = FMC_RB_TabItem(TEXT("stone")); T.CategoryId = 5; // furnace_blocks
		Out.Add(T);
		T = FMCRecipeBookPanel::FMC_RB_TabInfo(); T.Primary = FMC_RB_TabItem(TEXT("lava_bucket")); T.Secondary = FMC_RB_TabItem(TEXT("emerald")); T.CategoryId = 6; // furnace_misc
		Out.Add(T);
	}
	else if (BookType == 2) // BlastFurnaceScreen:18-21
	{
		FMCRecipeBookPanel::FMC_RB_TabInfo T;
		T.Primary = FMC_RB_TabItem(TEXT("redstone_ore")); T.CategoryId = 7; // blast_furnace_blocks
		Out.Add(T);
		T = FMCRecipeBookPanel::FMC_RB_TabInfo(); T.Primary = FMC_RB_TabItem(TEXT("iron_shovel")); T.Secondary = FMC_RB_TabItem(TEXT("golden_leggings")); T.CategoryId = 8; // blast_furnace_misc
		Out.Add(T);
	}
	else // SmokerScreen:18-19
	{
		FMCRecipeBookPanel::FMC_RB_TabInfo T;
		T.Primary = FMC_RB_TabItem(TEXT("porkchop")); T.CategoryId = 9; // smoker_food
		Out.Add(T);
	}
}

// Selector predicate: furnace menus accept only FurnaceRecipeDisplay (FRBC:59-61, RecipeDisplays.java:8-12),
// crafting menus use canDisplay (CRBC:44-53): shaped needs gridW >= width && gridH >= height (:49), shapeless
// needs gridW * gridH >= ingredients.size() (:50), anything else false (:51).
static bool FMC_RB_EntrySelected(const FMCRecipeBookEntry& E, bool bFurnaceMenu, int32 GridW, int32 GridH)
{
	if (bFurnaceMenu) return E.DisplayTypeId == 2;
	if (E.DisplayTypeId == 1) return GridW >= E.Width && GridH >= E.Height;
	if (E.DisplayTypeId == 0) return GridW * GridH >= E.IngredientSlots.Num();
	return false;
}

// Fitting recipes (RB:61-64): selected, and craftable-only while filtering (RC:56-71 getSelectedRecipes).
static bool FMC_RB_EntryFitting(const FMCRecipeBookEntry& E, bool bFiltering, bool bFurnaceMenu, int32 GridW, int32 GridH, const TSet<int32>& CraftableIds)
{
	if (!FMC_RB_EntrySelected(E, bFurnaceMenu, GridW, GridH)) return false;
	return !bFiltering || CraftableIds.Contains(E.Id);
}

// RecipeDisplayEntry.canCraft (RecipeDisplayEntry.java:37-39): empty requirements → false.
// StackedContents.tryPick (StackedContents.java:33-35,141+): each requirement gets one item of its own; a requirement
// that finds its items taken moves an earlier one to another item (augmenting path, as Java's RecipePicker does).
static bool FMC_RB_Assign(int32 Req, const TArray<TArray<int32>>& Cand, const TArray<int32>& Amount, TArray<TArray<int32>>& Users, TArray<bool>& Seen)
{
	for (const int32 I : Cand[Req])
	{
		if (Seen[I]) continue;
		Seen[I] = true;
		if (Users[I].Num() < Amount[I]) { Users[I].Add(Req); return true; }
		for (int32& Other : Users[I]) if (FMC_RB_Assign(Other, Cand, Amount, Users, Seen)) { Other = Req; return true; }
	}
	return false;
}
static bool FMC_RB_CanCraft(const FMCRecipeBookEntry& E, const TArray<int32>& Items, const TArray<int32>& Amount, TMap<FString, TArray<int32>>& TagItems)
{
	if (E.CraftingRequirements.Num() == 0) return false;
	TArray<TArray<int32>> Cand;
	for (const FMCIngredientSet& Req : E.CraftingRequirements)
	{
		TArray<int32>& C = Cand.AddDefaulted_GetRef();
		if (!Req.TagName.IsEmpty()) // named tag (Ingredient.java:27-28): the held items in it, looked up once per tag
		{
			const TArray<int32>* T = TagItems.Find(Req.TagName);
			if (!T)
			{
				TArray<int32> In;
				if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:item"), Req.TagName)) for (int32 I = 0; I < Items.Num(); ++I) if (Ids->Contains(Items[I])) In.Add(I);
				T = &TagItems.Add(Req.TagName, MoveTemp(In));
			}
			C = *T;
		}
		else for (int32 I = 0; I < Items.Num(); ++I) if (Req.ItemIds.Contains(Items[I])) C.Add(I);
		if (C.Num() == 0) return false;
	}
	TArray<TArray<int32>> Users; Users.SetNum(Items.Num());
	for (int32 R = 0; R < Cand.Num(); ++R)
	{
		TArray<bool> Seen; Seen.Init(false, Items.Num());
		if (!FMC_RB_Assign(R, Cand, Amount, Users, Seen)) return false;
	}
	return true;
}

// PlaceRecipeHelper.placeRecipe (PlaceRecipeHelper.java:19-57): walks the menu grid, centring the recipe when
// it is smaller than half the grid, and reports each ingredient's (ingIdx, gridIndex, gridXPos, gridYPos).
static void FMC_RB_PlaceGrid(int32 GridW, int32 GridH, int32 RecW, int32 RecH, int32 NumIngredients,
	TFunctionRef<void(int32 IngIdx, int32 GridIndex, int32 GX, int32 GY)> Out)
{
	int32 IngIdx = 0;
	int32 GridIndex = 0;
	for (int32 GridYPos = 0; GridYPos < GridH; GridYPos++)
	{
		const bool bShouldCenterY = (float)RecH < GridH / 2.0f; // PRH:26
		const int32 StartPosY = FMath::FloorToInt(GridH / 2.0f - RecH / 2.0f); // PRH:27 Mth.floor(float)
		if (bShouldCenterY && StartPosY > GridYPos) { GridIndex += GridW; GridYPos++; } // PRH:28-31 gridYPos++ inside the body
		for (int32 GridXPos = 0; GridXPos < GridW; GridXPos++)
		{
			if (IngIdx >= NumIngredients) return; // PRH:34-36 !iterator.hasNext() → return
			const bool bShouldCenterX = (float)RecW < GridW / 2.0f; // PRH:38
			const int32 StartPosX = FMath::FloorToInt(GridW / 2.0f - RecW / 2.0f); // PRH:39
			int32 TotalRecipeWidthInGrid = RecW; // PRH:40
			bool bAddIngredientToSlot = GridXPos < RecW; // PRH:41
			if (bShouldCenterX) // PRH:43-45
			{
				TotalRecipeWidthInGrid = StartPosX + RecW;
				bAddIngredientToSlot = StartPosX <= GridXPos && GridXPos < StartPosX + RecW;
			}
			if (bAddIngredientToSlot) // PRH:47-48 addItemToSlot(iterator.next(), ...)
			{
				Out(IngIdx, GridIndex, GridXPos, GridYPos);
				++IngIdx;
			}
			else if (TotalRecipeWidthInGrid == GridXPos) // PRH:49-52 skip the rest of the row
			{
				GridIndex += GridW - GridXPos;
				break;
			}
			++GridIndex; // PRH:54
		}
	}
}

void FMCRecipeBookPanel::Tick()
{
	// RBC:382-386 tick(): visibility follows the synced book settings (isVisibleAccordingToBookData :228-230).
	const bool bShouldBeOpen = FMCRecipeBook::BookSettings(BookType).bOpen;
	if (bOpen != bShouldBeOpen) SetOpen(bShouldBeOpen);
	if (!bOpen) { LastTabAnimGen = -1; return; } // Java re-runs updateTabs on setVisible (:178, :236); P re-scans the bounces on the next open

	// RBC:409-415 update(): time += gameTimeDeltaTicks while visible, held by control.
	if (!bCtrlHeld) Time += 1.0f;

	// RBC:389-392 + 396-402 updateStackedContents: StackedItemContents from the player inventory (armor 5-8,
	// main 9-35, hotbar 36-44, offhand 45, PlayerInventory.fillStackedContents) plus the menu crafting slots
	// (grid 1-4 + result 0, menu.fillCraftSlotsStackedContents, RBC:151). Java gates this on getTimesChanged;
	// P has no such counter, so the recompute runs every tick.
	TMap<int32, int32> Counts;
	for (int32 i = 5; i < 46; ++i)
	{
		const FMCHudState::FSlot& S = GMCHudState.Inventory[i];
		if (S.Count > 0 && S.ItemId >= 0) Counts.FindOrAdd(S.ItemId) += S.Count;
	}
	if (!bFurnaceMenu)
	{
		for (int32 i = 0; i < 5; ++i)
		{
			const FMCHudState::FSlot& S = GMCHudState.Inventory[i];
			if (S.Count > 0 && S.ItemId >= 0) Counts.FindOrAdd(S.ItemId) += S.Count;
		}
	}

	// selectMatchingRecipes (RBC:285-291) → RecipeCollection.selectRecipes (RC:23-38): selected = selector
	// (display), craftable = selected && canCraft.
	// Only when the items, the book or the menu changed: there are about 1800 recipes.
	const FIntVector Grid(GridWidth, GridHeight, bFurnaceMenu ? 1 : 0);
	if (FMCRecipeBook::SyncGeneration() != LastCraftGen || Grid != LastCraftGrid || !Counts.OrderIndependentCompareEqual(LastCraftCounts))
	{
		LastCraftGen = FMCRecipeBook::SyncGeneration(); LastCraftGrid = Grid; LastCraftCounts = Counts;
		SelectedIds.Reset();
		CraftableIds.Reset();
		TArray<int32> Items, Amount; TMap<FString, TArray<int32>> TagItems;
		for (const TPair<int32, int32>& C : Counts) { Items.Add(C.Key); Amount.Add(C.Value); }
		for (const FMCRecipeBookEntry& E : FMCRecipeBook::Entries())
		{
			if (!FMC_RB_EntrySelected(E, bFurnaceMenu, GridWidth, GridHeight)) continue;
			SelectedIds.Add(E.Id);
			if (FMC_RB_CanCraft(E, Items, Amount, TagItems)) CraftableIds.Add(E.Id);
		}
	}

	// RBC:317-356 updateTabs: the search tab is always shown; a category tab is shown when it has selected
	// recipes (RBC:326, hasSelectedRecipes :372-380). The selected tab is remembered across rebuilds and
	// falls back to the first visible tab (RBC:340-341 Math.max(indexOf(selected), 0)).
	AllTabs.Reset();
	FMC_RB_BuildTabs(BookType, AllTabs);
	VisibleTabs.Reset();
	for (int32 i = 0; i < AllTabs.Num(); ++i)
	{
		const FMC_RB_TabInfo& T = AllTabs[i];
		if (T.SearchIndex >= 0) { VisibleTabs.Add(i); continue; }
		bool bAnySelected = false;
		for (const int32 ColIdx : FMCRecipeBook::CollectionsForCategory(T.CategoryId))
		{
			const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[ColIdx];
			for (const int32 EntryId : C.EntryIds) if (SelectedIds.Contains(EntryId)) { bAnySelected = true; break; }
			if (bAnySelected) break;
		}
		if (bAnySelected) VisibleTabs.Add(i);
	}

	// RBC:348-355: every visible category tab whose category holds a recipe the player has not seen bounces.
	// Java runs the scan inside updateTabs (on recipesUpdated RBC:607-613 when the server syncs recipes, and
	// on setVisible :178/:236); P has no event, so it re-scans when the sync generation changes
	// (MCRecipeBook.cpp:266-296) or when the book reopens (LastTabAnimGen reset above). hasNewRecipes
	// (:358-370): the category's selected recipes — plus craftable when filtering (:359 CRAFTABLE status) —
	// with willHighlight (:363). Java does not clear the highlight here; RecipeButton.update (RB:66-73)
	// clears it when the recipe is shown (the button loop below).
	if (FMCRecipeBook::SyncGeneration() != LastTabAnimGen)
	{
		LastTabAnimGen = FMCRecipeBook::SyncGeneration();
		const int32 TabFiltering = FilteringNow();
		for (const int32 i : VisibleTabs)
		{
			const FMC_RB_TabInfo& TabBounce = AllTabs[i];
			if (TabBounce.SearchIndex >= 0) continue; // :351 the search tab never bounces
			bool bNew = false;
			for (const int32 ColIdx : FMCRecipeBook::CollectionsForCategory(TabBounce.CategoryId))
			{
				const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[ColIdx];
				for (const int32 EntryId : C.EntryIds)
				{
					if (!SelectedIds.Contains(EntryId)) continue;                         // getSelectedRecipes (RC:23-38)
					if (TabFiltering != 0 && !CraftableIds.Contains(EntryId)) continue;   // :359 CRAFTABLE when filtering
					if (FMCRecipeBook::IsHighlighted(EntryId)) { bNew = true; break; }     // :363 willHighlight
				}
				if (bNew) break;
			}
			if (bNew) TabAnim[i] = 15.0f; // tabButton.startAnimation() (:353) -> ITB:54-56
		}
	}
	for (int32 i = 0; i < AllTabs.Num(); ++i) if (TabAnim[i] > 0.0f) TabAnim[i] -= 1.0f; // ITB:87 animationTime -= partialTicks; P decays 1 per tick (cf. ButtonAnim below)

	const int32 PrevTabKey = SelectedTabKey;
	int32 SelectedIndex = 0;
	for (int32 i = 0; i < VisibleTabs.Num(); ++i)
	{
		if (TabKey(AllTabs[VisibleTabs[i]]) == SelectedTabKey) { SelectedIndex = i; break; }
	}
	SelectedTab = SelectedIndex;
	const bool bTabChanged = SelectedTabKey == INT_MIN || PrevTabKey != SelectedTabKey;

	// RBC:295-315 updateCollections: the current tab's collections, minus those without a selected recipe
	// (:299), minus search misses (:300-307, connection != null gate), minus non-craftable when filtering
	// (:309-311). Search tree (SessionSearchTrees.java:54-79 FullTextSearchTree over the result tooltip lines
	// and item identifiers): FMC_RB_SearchText below, matched per IdSearchTree.search (IdSearchTree.java:23-26).
	// pirateSpeechForThePeople (RBC:587-601, "excitedze" → en_pt) is not portable: P has no LanguageManager.
	const FMC_RB_TabInfo& Tab = AllTabs[VisibleTabs[SelectedTab]];
	const int32 ResetPage = bTabChanged; // tab change → updateCollections(true, filtering) (RBC:117)
	const TArray<int32>& Cols = Tab.SearchIndex >= 0
		? FMCRecipeBook::CollectionsForSearch(Tab.SearchIndex)
		: FMCRecipeBook::CollectionsForCategory(Tab.CategoryId);
	const FString SearchTarget = SearchBox.Value.ToLower();
	const int32 Filtering = FilteringNow();
	PageCollections.Reset();
	for (const int32 ColIdx : Cols)
	{
		const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[ColIdx];
		bool bAnySelected = false, bAnyCraftable = false;
		bool bSearchHit = SearchTarget.IsEmpty();
		for (const int32 EntryId : C.EntryIds)
		{
			if (SelectedIds.Contains(EntryId)) bAnySelected = true;
			if (CraftableIds.Contains(EntryId)) bAnyCraftable = true;
			if (!bSearchHit)
			{
				const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
				const int32 ResultItem = E ? FMC_RB_FirstItem(*E, E->ResultSlot) : -1;
				if (ResultItem >= 0 && ResultItem < (int32)UE_ARRAY_COUNT(MCItemIcons::GItemNames))
				{
					// IdSearchTree.search (IdSearchTree.java:23-26): no ':' -> plain text over the lowercased
					// tooltip lines (SessionSearchTrees.java:64-72); with ':' -> namespace contains the trimmed
					// head AND path contains the trimmed tail, FullText also merges the line search over the
					// path tail (FullTextSearchTree.java:24-29). All result items are the minecraft namespace.
					const FString Path(MCItemIcons::GItemNames[ResultItem]);
					const int32 Colon = SearchTarget.Find(TEXT(":"));
					if (Colon == INDEX_NONE)
					{
						if (FMC_RB_SearchText(ResultItem).Contains(SearchTarget)) bSearchHit = true;
					}
					else
					{
						const FString NsMatcher = SearchTarget.Left(Colon).TrimStartAndEnd();      // :25 trim
						const FString PathMatcher = SearchTarget.Mid(Colon + 1).TrimStartAndEnd(); // :25 trim
						if (FString(TEXT("minecraft")).Contains(NsMatcher) && Path.Contains(PathMatcher)
							&& FMC_RB_SearchText(ResultItem).Contains(PathMatcher)) bSearchHit = true;
					}
				}
			}
		}
		if (bAnySelected && (!Filtering || bAnyCraftable) && bSearchHit) PageCollections.Add(ColIdx);
	}
	// RBP:117-126 updateCollections: totalPages = (int)Math.ceil(size / 20.0); the page resets when it would
	// overflow or on resetPage.
	TotalPages = (PageCollections.Num() + 19) / 20;
	if (TotalPages <= CurrentPage || ResetPage) CurrentPage = 0;
	if (SelectedTabKey == INT_MIN && VisibleTabs.Num()) SelectedTabKey = TabKey(AllTabs[VisibleTabs[SelectedTab]]);
	// RBC:578-585 checkSearchStringUpdate: lastSearch tracks the lowercased value.
	LastSearch = SearchTarget;

	// RB:66-73 update() + RBC:615-617 recipeShown: newly-shown fitting recipes that willHighlight animate the
	// button (animationTime = 15) and clear the store highlight; RB:140 decays it per frame, here 1 per tick.
	const int32 StartOffset = 20 * CurrentPage; // RBP:129
	for (int32 i = 0; i < 20; ++i)
	{
		if (StartOffset + i < PageCollections.Num())
		{
			const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[PageCollections[StartOffset + i]];
			bool bNewlyShown = false;
			for (const int32 EntryId : C.EntryIds)
			{
				const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
				if (!E || !FMC_RB_EntryFitting(*E, Filtering != 0, bFurnaceMenu, GridWidth, GridHeight, CraftableIds)) continue;
				if (FMCRecipeBook::IsHighlighted(EntryId)) { FMCRecipeBook::RemoveHighlight(EntryId); bNewlyShown = true; }
			}
			if (bNewlyShown) ButtonAnim[i] = 15.0f; // RB:70-73
		}
		if (ButtonAnim[i] > 0.0f) ButtonAnim[i] -= 1.0f; // RB:140 animationTime -= partialTicks
	}

	// Ghosts: Java refills from ClientboundPlaceGhostRecipePacket (RBC:619-623); here the stored layout is
	// rebuilt when the book sync generation changes.
	const int32 Gen = FMCRecipeBook::SyncGeneration();
	if (Gen != LastGhostGen) { LastGhostGen = Gen; if (bGhostSet) RebuildGhosts(); }
	// Tab bounce: RBC:348-355 startAnimation scan above (:317-347), gated on the sync generation because P has
	// no recipesUpdated event (RBC:607-613).
}

void FMCRecipeBookPanel::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	if (!bOpen) return;
	// RBC:81,134,145 widthTooNarrow = screenWidth < 379; xOffset = narrow ? 0 : 86 (RBC:145).
	bNarrow = GuiW < 379;
	const int32 XOffset = bNarrow ? 0 : 86; // RBC:145
	const int32 Px = (GuiW - 147) / 2 - XOffset; // RBC:147 (int division truncates)
	const int32 Py = (GuiH - 166) / 2; // RBC:146
	PanelX = Px; PanelY = Py;

	// RBC:417-428 draw(): background blit (texture, x, y, 1, 1, 147, 166, 256, 256) then the children.
	L.Texture(TEXT("textures/gui/recipe_book.png"), Px, Py, 1, 1, 147, 166, 256, 256);

	// Tab bar (RBC:317-336): 35x27 buttons at (getX()-30, getY()+3), stacked; selected shifts x by -2
	// (RBC:329,462-464). Icons 16 wide, spacing 11, secondary icon shifted -1 (ITB:59-89).
	const int32 TabX = Px - 30;
	for (int32 T = 0; T < VisibleTabs.Num(); ++T)
	{
		const int32 TabIdx = VisibleTabs[T];
		const FMC_RB_TabInfo& TInfo = AllTabs[TabIdx];
		const int32 TY = Py + 3 + T * 27;
		const bool bSelected = T == SelectedTab;
		const int32 XOff = bSelected ? -2 : 0; // RBC:462-464 xOffsetWhenSelected
		const bool bTabHover = Mx >= TabX + XOff && Mx < TabX + XOff + 35 && My >= TY && My < TY + 27;
		// ITB:60-68: while animating, squeeze = 1 + 0.1*sin(animationTime/15*PI), scale(1.0F, squeeze) about
		// the tab centre (getX + width/2, getY + height/2) — Y only, the X axis is untouched.
		const bool bTabAnimating = TabAnim[TabIdx] > 0.0f;
		if (bTabAnimating)
		{
			const float TabSqueeze = 1.0f + 0.1f * (float)FMath::Sin((double)(TabAnim[TabIdx] / 15.0f) * UE_DOUBLE_PI);
			L.Pivot(TabX + 17.5, TY + 13.5, 1.0, TabSqueeze); // ITB:61-67 centerX = getX() + width/2 (the raw layout x, no xOffset), centerY = getY() + height/2
		}
		L.Sprite(bSelected ? TEXT("recipe_book/tab_selected") : TEXT("recipe_book/tab"), TabX + XOff, TY, 35, 27); // ITB:73
		const int32 IconsWidth = TInfo.Secondary >= 0 ? 16 + 11 : 16; // ITB:75,79 spacing (RBC:80)
		const int32 IconX = TabX + XOff + (35 - IconsWidth) / 2 + (TInfo.Secondary >= 0 ? -1 : 0); // ITB:78-80 iconXOffset
		const int32 IconY = TY + (27 - 16) / 2; // ITB:81
		if (TInfo.Primary >= 0) L.Item(TInfo.Primary, IconX, IconY); // ITB:82
		if (TInfo.Secondary >= 0) L.Item(TInfo.Secondary, IconX + 11, IconY); // ITB:84-85
		if (bTabAnimating) L.Restore(); // ITB:85-86 popMatrix; the decay runs in Tick (cf. ButtonAnim)
		if (bTabHover && !bSelected) MCGui_RequestCursor(EMCCursor::PointingHand); // ITB:81-83: handleCursor only when not selected; Button active -> hand (AB:34, AW:77-81).
	}

	// Search box (RBC:152-159): (X+25, Y+13, 81, 9+5), maxLength 50, colour -1 (FMCEditBox has no text-colour
	// member), hint SEARCH_HINT (RBC:77, gui.recipebook.search_hint).
	SearchBox.X = Px + 25; SearchBox.Y = Py + 13; SearchBox.W = 81; SearchBox.H = 14;
	SearchBox.MaxLength = 50; // RBC:158 maxLength(50)
	SearchBox.Hint = MCLang(TEXT("gui.recipebook.search_hint"));
	SearchBox.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // RBC:156 setTextColor(-1) not modelled
	SearchBox.Draw(L, NowMs);
	if (Mx >= SearchBox.X && Mx < SearchBox.X + SearchBox.W && My >= SearchBox.Y && My < SearchBox.Y + SearchBox.H) MCGui_RequestCursor(SearchBox.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed); // EditBox.java:486-487: hovered -> IBEAM when editable; search box stays editable (RBC:153-159).

	// Magnifier (RBC:161-163): rect (X+8, searchBox.Y, searchBox.X-X-8 = 17, searchBox.H); the sprite itself
	// is drawn as part of the search-box frame in P's EditBox model, so only the click rect matters here.

	// Filter button (RBC:164-172): (X+110, Y+12, 26, 16); furnace menus use the furnace_filter family
	// (CRBC:20-25, FRBC:15-20). Hovered → _highlighted variant (RBC:168-170).
	{
		const int32 FX = Px + 110, FY = Py + 12;
		const bool bHover = Mx >= FX && Mx < FX + 26 && My >= FY && My < FY + 16;
		const bool bFiltering = FilteringNow() != 0;
		const TCHAR* Base = bFurnaceMenu ? (bFiltering ? TEXT("recipe_book/furnace_filter_enabled") : TEXT("recipe_book/furnace_filter_disabled"))
			: (bFiltering ? TEXT("recipe_book/filter_enabled") : TEXT("recipe_book/filter_disabled")); // CRBC:20-25, FRBC:15-20
		const TCHAR* Name = Base;
		TCHAR SpriteBuf[64];
		if (bHover) { FCString::Snprintf(SpriteBuf, UE_ARRAY_COUNT(SpriteBuf), TEXT("%s_highlighted"), Base); Name = SpriteBuf; } // WidgetSprites.get(filtering, highlighted)
		L.Sprite(Name, FX, FY, 26, 16);
		if (bHover) MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AB:34, AW:77-81): CycleButton via AbstractCycleButton -> Button, active -> hand when hovered (RBC:164-172).
	}

	// RecipeBookPage (RBP): at (parent.getX()+11, parent.getY()+31) (:83), 125x126 (:71), page text drawn
	// before the children (:162-173).
	const int32 PageX = Px + 11, PageY = Py + 31;
	const int32 CurrentIndex = FMath::FloorToInt(Time / 30.0f); // SlotSelectTime (RBC:124 Mth.floor(time/30.0F))
	if (TotalPages > 1) // RBP:162-168
	{
		// translatable("gui.recipebook.page", currentPage+1, totalPages) with "%s/%s" (MCLang.generated.h:4494):
		// sequential %s substitution (RBP:165-166).
		FString PageText = MCLang(TEXT("gui.recipebook.page")); // "%s/%s"
		for (const int32 Arg : { CurrentPage + 1, TotalPages })
			if (const int32 At = PageText.Find(TEXT("%s")); At != INDEX_NONE) PageText = PageText.Left(At) + FString::FromInt(Arg) + PageText.Mid(At + 2);
		const FMCRichText PageRich = MCPlainText(PageText);
		L.String(PageRich, PageX + (125 - L.WidthOf(PageRich)) / 2, PageY + 110, -1); // RBP:167 (getX()+(getWidth()-pWidth)/2, getY()+110, -1)
	}

	// 20 recipe buttons, 5 columns × 4 rows, no spacing (RBP:45-51,84-86), at (pageX+(i%5)*25, pageY+(i/5)*25).
	HoverSlot = -1; HoverItem = -1; bHoverMore = false; bKbTip = false;
	const int32 StartOffset = 20 * CurrentPage; // RBP:129
	const int32 PageBtns = FMath::Min(20, PageCollections.Num() - StartOffset); // buttons drawn this page (RBP:130-132)
	if (KbFocusSlot >= PageBtns) KbFocusSlot = -1; // focus drops when the page's buttons are rebuilt (RBC.initVisuals :148 children.clear)
	for (int32 i = 0; i < 20; ++i)
	{
		if (StartOffset + i >= PageCollections.Num()) continue; // RBP:130-132 invisible beyond the last entry
		const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[PageCollections[StartOffset + i]];
		const int32 BX = PageX + (i % 5) * 25, BY = PageY + (i / 5) * 25;

		// Fitting recipes (RB:61-64) and the collection-level craftable flag (RC:44-46 hasCraftable).
		TArray<const FMCRecipeBookEntry*> Fitting;
		bool bHasCraftable = false;
		for (const int32 EntryId : C.EntryIds)
		{
			const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
			if (!E) continue;
			if (CraftableIds.Contains(EntryId)) bHasCraftable = true;
			if (FMC_RB_EntryFitting(*E, FilteringNow() != 0, bFurnaceMenu, GridWidth, GridHeight, CraftableIds)) Fitting.Add(E);
		}
		const bool bMultiple = Fitting.Num() > 1; // RB:176-178 hasMultipleRecipes (size > 1)
		// allRecipesHaveSameResultDisplay (RB:65,76-92): every display item flattened across all fitting
		// entries is the same stack (empty list → true); isSameItemSameComponents ≈ same item id in P.
		TArray<int32> AllDisplayItems;
		for (const FMCRecipeBookEntry* E : Fitting) FMC_RB_SlotItems(*E, E->ResultSlot, AllDisplayItems); // RB:64,77 resultItems = resolveForStacks
		bool bSameResult = true;
		for (int32 k = 1; k < AllDisplayItems.Num(); ++k)
		{
			if (AllDisplayItems[k] != AllDisplayItems[0]) { bSameResult = false; break; } // RB:84-89
		}

		// Sprite (RB:99-111): craftable × multiple.
		const TCHAR* SpriteName = bHasCraftable
			? (bMultiple ? TEXT("recipe_book/slot_many_craftable") : TEXT("recipe_book/slot_craftable"))
			: (bMultiple ? TEXT("recipe_book/slot_many_uncraftable") : TEXT("recipe_book/slot_uncraftable")); // RB:29-32
		const bool bAnimating = ButtonAnim[i] > 0.0f;
		if (bAnimating)
		{
			// RB:113-119: squeeze = 1 + 0.1*sin(animationTime/15*PI), pivot (x+8, y+12).
			const float Squeeze = 1.0f + 0.1f * (float)FMath::Sin((double)(ButtonAnim[i] / 15.0f) * UE_DOUBLE_PI);
			L.Pivot(BX + 8, BY + 12, Squeeze, Squeeze);
		}
		L.Sprite(SpriteName, BX, BY, 25, 25); // RB:123 blitSprite (SIZE 25, RB:36)
		const bool bHovered = Mx >= BX && Mx < BX + 25 && My >= BY && My < BY + 25; // isHovered (AW:219-221)
		if (bHovered) MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AB:34, AW:77-81): RecipeButton extends AbstractButton, always active -> hand when hovered (RB:28).
		const bool bHighlighted = bHovered || KbFocusSlot == i; // isHighlighted (AW:223-230): hovered on mouse input, focused on keyboard input
		if (bHighlighted) L.Sprite(TEXT("recipe_book/slot_highlight_back"), BX, BY, 25, 25); // RB:33,124-126
		// Display stack (RB:128-135,189-199): entryIndex = currentIndex % entryCount, then selectItem
		// (RB:242-249) cycles the entry's resolved display items by offsetIndex = currentIndex / entryCount;
		// an empty list draws nothing.
		int32 Offset = 4; // RB:129
		if (Fitting.Num())
		{
			const FMCRecipeBookEntry& Display = *Fitting[CurrentIndex % Fitting.Num()]; // RB:194-198
			TArray<int32> DisplayItems;
			FMC_RB_SlotItems(Display, Display.ResultSlot, DisplayItems); // RB:64 resultItems
			const int32 OffsetIndex = CurrentIndex / Fitting.Num(); // RB:196
			const int32 ItemId = DisplayItems.Num() ? DisplayItems[OffsetIndex % DisplayItems.Num()] : -1; // RB:242-249 selectItem
			if (bMultiple && bSameResult) { if (ItemId >= 0) L.Item(ItemId, BX + Offset + 1, BY + Offset + 1); Offset--; } // RB:130-133
			if (ItemId >= 0) L.Item(ItemId, BX + Offset, BY + Offset); // RB:135 fakeItem
			if (bHighlighted) { HoverItem = ItemId; bHoverMore = bMultiple; if (KbFocusSlot == i && !bHovered) bKbTip = true; } // RB:152 keyboard-focused variant
		}
		if (bHighlighted) L.Sprite(TEXT("recipe_book/slot_highlight_front"), BX, BY, 25, 25); // RB:34,136-138
		if (bAnimating) L.Restore(); // RB:140-142 popMatrix
		if (bHighlighted) HoverSlot = i;
	}

	// Page arrows (RBP:37-42,103-114,146-151): 12x17 at (pageX+27, pageY+106) back and (pageX+82, pageY+106)
	// forward; visible per updateArrowButtons; hovered → highlighted variant.
	const int32 ArrowY = PageY + 106; // RBP:103,109
	if (TotalPages > 1 && CurrentPage > 0) // backVisible (RBP:149)
	{
		const bool bHover = Mx >= PageX + 27 && Mx < PageX + 39 && My >= ArrowY && My < ArrowY + 17;
		L.Sprite(bHover ? TEXT("recipe_book/page_backward_highlighted") : TEXT("recipe_book/page_backward"), PageX + 27, ArrowY, 12, 17);
		if (bHover) MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AB:34, AW:77-81): TurnPageButton extends ImageButton -> Button, active -> hand when hovered (RBP:103-108).
	}
	if (TotalPages > 1 && CurrentPage < TotalPages - 1) // forwardVisible (RBP:148)
	{
		const bool bHover = Mx >= PageX + 82 && Mx < PageX + 94 && My >= ArrowY && My < ArrowY + 17;
		L.Sprite(bHover ? TEXT("recipe_book/page_forward_highlighted") : TEXT("recipe_book/page_forward"), PageX + 82, ArrowY, 12, 17);
		if (bHover) MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AB:34, AW:77-81): TurnPageButton extends ImageButton -> Button, active -> hand when hovered (RBP:109-114).
	}

	// Overlay (RBC:419-423 nextStratum, ORC:176-182): sprite then the 24x24 buttons (:290).
	if (bOverlay)
	{
		L.Sprite(bFurnaceMenu ? TEXT("recipe_book/furnace_overlay") : TEXT("recipe_book/crafting_overlay"), OverlayX, OverlayY, OverlayW, OverlayH); // ORC:179-180,119
		for (int32 i = 0; i < OverlayRecipes.Num(); ++i)
		{
			const int32 BX = OverlayX + 4 + 25 * (i % OverlayCols), BY = OverlayY + 4 + 1 + 25 * (i / OverlayCols); // ORC:116-117, size 24 (:290)
			const bool bCanCraft = i < OverlayCraftables; // ORC:114 canCraft = i < craftables
			const bool bHover = Mx >= BX && Mx < BX + 24 && My >= BY && My < BY + 24; // ORC:315-318
			if (bHover) MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AB:34, AW:77-81): OverlayRecipeButton extends AbstractButton (:272), active -> hand when hovered.
			const TCHAR* Base = bFurnaceMenu
				? (bCanCraft ? TEXT("recipe_book/furnace_overlay") : TEXT("recipe_book/furnace_overlay_disabled"))
				: (bCanCraft ? TEXT("recipe_book/crafting_overlay") : TEXT("recipe_book/crafting_overlay_disabled")); // ORC:47-58
			const TCHAR* SpriteName = Base;
			TCHAR SpriteBuf[64];
			if (bHover) { FCString::Snprintf(SpriteBuf, UE_ARRAY_COUNT(SpriteBuf), TEXT("%s_highlighted"), Base); SpriteName = SpriteBuf; } // WidgetSprites.get(isCraftable, isHighlighted) ORC:315-318
			L.Sprite(SpriteName, BX, BY, 24, 24); // ORC:319-320
			// Ingredient at gridPos (ORC:321-327): translate(x+2+pos.x, y+2+pos.y) scale(0.375) translate(-8,-8)
			// item(selectIngredient(currentIndex)). Pos.selectIngredient = ingredients[currentIndex % size] (ORC:331-341).
			if (OverlayPos.IsValidIndex(i))
			{
				const TArray<FMC_RB_OPos>& Poses = OverlayPos[i];
				for (const FMC_RB_OPos& P : Poses)
				{
					if (!P.Items.Num()) continue;
					const int32 ItemId = P.Items[CurrentIndex % P.Items.Num()];
					L.OX = BX + 2 + P.X - 8 * 0.375f;
					L.OY = BY + 2 + P.Y - 8 * 0.375f;
					L.Scale = 0.375f; L.ScaleY = 0.375f;
					L.Item(ItemId, 0, 0);
					L.Restore();
				}
			}
		}
	}
}

// tryPlaceRecipe (RBC:475-486): placed when craftable or different from the last one; a book that covers the
// container (narrow screen) closes after placing.
FMCRecipeBookPanel::EClick FMCRecipeBookPanel::TryPlace(int32 RecipeId)
{
	if (!CraftableIds.Contains(RecipeId) && RecipeId == LastPlacedRecipe) return EClick::Consumed;
	ClickedRecipe = LastPlacedRecipe = RecipeId;
	Ghosts.Reset(); // ghostSlots.clear() (RBC:480)
	if (bNarrow) SetOpen(false); // RBC:482-484
	return EClick::PlaceRecipe;
}

FMCRecipeBookPanel::EClick FMCRecipeBookPanel::Click(int32 Mx, int32 My, bool bRight)
{
	if (!bOpen) return EClick::None;

	// Overlay first (RBC:441-447): any click closes it; a left click on a button places that recipe.
	if (bOverlay)
	{
		for (int32 i = 0; i < OverlayRecipes.Num(); ++i)
		{
			const int32 BX = OverlayX + 4 + 25 * (i % OverlayCols), BY = OverlayY + 4 + 1 + 25 * (i / OverlayCols); // ORC:116-117, size 24 (:290)
			if (Mx >= BX && Mx < BX + 24 && My >= BY && My < BY + 24)
			{
				if (!bRight) { MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); return TryPlace(OverlayRecipes[i]); } // ORC:299-302 onPress -> tryPlaceRecipe; AW:127-131 accepted left click plays playDownSound before onClick (ORC buttons extend AbstractButton -> AW)
				bOverlay = false; return EClick::Consumed; // right click: mouseClicked only handles left (ORC:171-173)
			}
		}
		bOverlay = false; // closeOverlay (RBC:444-446)
		return EClick::Consumed;
	}

	// Magnifier (RBC:451-455): left click focuses the search box. containsPoint is [left,right)×[top,bottom)
	// (ScreenRectangle.java:100-102); rect (PanelX+8, SearchBox.Y, 17, SearchBox.H) (RBC:161-163).
	if (!bRight && Mx >= PanelX + 8 && Mx < PanelX + 8 + 17 && My >= SearchBox.Y && My < SearchBox.Y + SearchBox.H)
	{
		SearchBox.bFocused = true;
		return EClick::Consumed;
	}

	// Tabs (RBC:321-336): 35x27 at (PanelX-30, PanelY+3), stacked; selecting fires updateCollections(true)
	// (TabManager onSelected, RBC:117) which resets the page (RBP:121-123).
	for (int32 T = 0; !bRight && T < VisibleTabs.Num(); ++T)
	{
		const int32 TY = PanelY + 3 + T * 27;
		if (Mx >= PanelX - 30 && Mx < PanelX - 30 + 35 && My >= TY && My < TY + 27)
		{
			const int32 NewKey = TabKey(AllTabs[VisibleTabs[T]]);
			if (NewKey != SelectedTabKey) CurrentPage = 0; // RBC:117, RBP:121-123 resetPage
			SelectedTabKey = NewKey;
			SelectedTab = T;
			MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // tab is a widget (ITB): AW:127-131 accepted left click plays before onClick
			return EClick::Consumed;
		}
	}

	// Search box (RBC:448-450 super.mouseClicked → EditBox.mouseClicked focuses and handles the click).
	// No click sound: EditBox overrides playDownSound to empty (EditBox.java:421-422).
	if (!bRight && Mx >= SearchBox.X && Mx < SearchBox.X + SearchBox.W && My >= SearchBox.Y && My < SearchBox.Y + SearchBox.H)
	{
		SearchBox.bFocused = true;
		SearchBox.Click((double)Mx, false);
		return EClick::Consumed;
	}

	// Filter button (RBC:164-172,516-520): onPress toggles filtering (sendUpdateSettings is orchestrator
	// concern) and calls updateCollections(false, value) — the per-tick recompute covers that.
	{
		const int32 FX = PanelX + 110, FY = PanelY + 12;
		if (!bRight && Mx >= FX && Mx < FX + 26 && My >= FY && My < FY + 16)
		{
			FilterOverride = FilteringNow() != 0 ? 0 : 1;
			MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // filter button (CycleButton, RBC:164-172): AW:127-131 accepted left click plays before onClick
			return EClick::ToggleFilter;
		}
	}

	// Recipe buttons (RBC:456-468 super.mouseClicked; RB:154-166): the page buttons first.
	const int32 PageX = PanelX + 11, PageY = PanelY + 31;
	const int32 CurrentIndex = FMath::FloorToInt(Time / 30.0f); // SlotSelectTime (RBC:124)
	const int32 StartOffset = 20 * CurrentPage; // RBP:129
	for (int32 i = 0; i < 20; ++i)
	{
		if (StartOffset + i >= PageCollections.Num()) continue;
		const int32 BX = PageX + (i % 5) * 25, BY = PageY + (i / 5) * 25;
		if (Mx >= BX && Mx < BX + 25 && My >= BY && My < BY + 25)
		{
			const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[PageCollections[StartOffset + i]];
			TArray<const FMCRecipeBookEntry*> Fitting;
			for (const int32 EntryId : C.EntryIds)
			{
				const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
				if (E && FMC_RB_EntryFitting(*E, FilteringNow() != 0, bFurnaceMenu, GridWidth, GridHeight, CraftableIds)) Fitting.Add(E);
			}
			MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // AW:127-131: accepted click plays playDownSound before onClick (RB:158-159 super for left, openOverlay :172 for right)
			if (!Fitting.Num()) return EClick::Consumed; // RB:55-57 onPress does nothing without a recipe (sound already played)
			if (bRight && Fitting.Num() > 1) { OpenOverlay(i); return EClick::Consumed; } // RB:158-160,180-182 isOnlyOption -> openOverlay :167-174
			// getCurrentRecipe (RB:184-187): index = currentIndex % size → the RecipeDisplayId.
			return TryPlace(Fitting[CurrentIndex % Fitting.Num()]->Id);
		}
	}

	// Page arrows (RBP:103-114,146-151): left click onPress currentPage-- / ++.
	const int32 ArrowY = PageY + 106;
	if (!bRight && TotalPages > 1 && CurrentPage > 0 && Mx >= PageX + 27 && Mx < PageX + 39 && My >= ArrowY && My < ArrowY + 17)
	{
		CurrentPage--; // RBP:104-107
		MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // arrow is an ImageButton widget (RBP:103-107): AW:127-131 accepted left click plays before onClick
		return EClick::Consumed;
	}
	if (!bRight && TotalPages > 1 && CurrentPage < TotalPages - 1 && Mx >= PageX + 82 && Mx < PageX + 94 && My >= ArrowY && My < ArrowY + 17)
	{
		CurrentPage++; // RBP:110-113
		MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // arrow is an ImageButton widget (RBP:109-113): AW:127-131 accepted left click plays before onClick
		return EClick::Consumed;
	}

	return EClick::None;
}

bool FMCRecipeBookPanel::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	// RBC:544-547 keyPressed → super.keyPressed dispatches to the focused widget. Recipe buttons open the
	// overlay on Ctrl + isSelection (RB:163-165); the focused button is the keyboard-focused one (KbFocusSlot,
	// arrow navigation below) else the one under the mouse at the last Draw. Otherwise the search box takes
	// the key when focused (EditBox.java:285-357).
	// isSelection = input() is 40 (KEY_RETURN), 44 (KEY_SPACE) or 88 (KEY_NUMPADENTER)
	// (InputWithModifiers.java:18-20; blaze3d InputConstants.java:100,119,129). P's key polling passes
	// VK_RETURN 13 for Enter (MCScreenWidget.cpp:741), so 13 counts as selection here too.
	const int32 KbSlot = KbFocusSlot >= 0 ? KbFocusSlot : HoverSlot; // RB.keyPressed :163-165 dispatches to the focused widget
	if (bCtrl && (Vk == 40 || Vk == 44 || Vk == 88 || Vk == 13) && !bOverlay && KbSlot >= 0)
	{
		// tryOpenOverlay (RBC:498-514): only when there is more than one option (RB:180-182 isOnlyOption).
		const int32 StartOffset = 20 * CurrentPage;
		if (StartOffset + KbSlot < PageCollections.Num())
		{
			const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[PageCollections[StartOffset + KbSlot]];
			int32 NumFitting = 0;
			for (const int32 EntryId : C.EntryIds)
			{
				const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
				if (E && FMC_RB_EntryFitting(*E, FilteringNow() != 0, bFurnaceMenu, GridWidth, GridHeight, CraftableIds)) ++NumFitting;
			}
			if (NumFitting > 1) { MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); OpenOverlay(KbSlot); return true; } // RB:167-174 openOverlay plays the down sound (:172)
		}
	}
	// Arrow keys move keyboard focus over the page's recipe buttons. Vanilla's focus navigation routes focus
	// through every widget (AW.isFocused AW:215-217); P's route is the 20 page buttons (5 columns, RBP:45-51):
	// right/left ±1, down/up ±5, first press focuses button 0. The search box keeps the arrows while focused.
	if (!bOverlay && !SearchBox.bFocused && (Vk == 1073741903 || Vk == 1073741904 || Vk == 1073741905 || Vk == 1073741906))
	{
		const int32 PageBtns = FMath::Min(20, PageCollections.Num() - 20 * CurrentPage);
		if (PageBtns > 0)
		{
			int32 Next = KbFocusSlot;
			if (KbFocusSlot < 0) Next = 0;
			else if (Vk == 1073741903) Next = KbFocusSlot + 1; // right
			else if (Vk == 1073741904) Next = KbFocusSlot - 1; // left
			else if (Vk == 1073741905) Next = KbFocusSlot + 5; // down
			else Next = KbFocusSlot - 5; // up
			KbFocusSlot = FMath::Clamp(Next, 0, PageBtns - 1);
			return true;
		}
	}
	// Enter on the focused recipe button: AbstractButton.keyPressed :61-71 isSelection -> playDownSound +
	// onPress; RB.onPress :55-57 placeRecipe(collection, getCurrentRecipe, hasShiftDown) -> RBC.tryPlaceRecipe
	// :475-486 -> SB 0x27 (same body as MCScreenWidget.cpp:725-729, GameProtocols.java:108 id 39).
	if (Vk == 13 && KbFocusSlot >= 0 && !SearchBox.bFocused && !bOverlay)
	{
		const int32 EnterOffset = 20 * CurrentPage;
		if (EnterOffset + KbFocusSlot < PageCollections.Num())
		{
			const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[PageCollections[EnterOffset + KbFocusSlot]];
			TArray<const FMCRecipeBookEntry*> Fitting;
			for (const int32 EntryId : C.EntryIds)
			{
				const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
				if (E && FMC_RB_EntryFitting(*E, FilteringNow() != 0, bFurnaceMenu, GridWidth, GridHeight, CraftableIds)) Fitting.Add(E);
			}
			if (Fitting.Num())
			{
				MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // AbstractButton.keyPressed :65 playDownSound
				const int32 CurrentIndex = FMath::FloorToInt(Time / 30.0f); // SlotSelectTime (RBC:124)
				const FMCRecipeBookPanel::EClick Res = TryPlace(Fitting[CurrentIndex % Fitting.Num()]->Id); // RB:55-57,184-187 getCurrentRecipe
				if (Res == FMCRecipeBookPanel::EClick::PlaceRecipe && GMCScr.Conn)
				{
					FMCWriter W;
					W.WriteVarInt(GMCScr.ContainerId);
					W.WriteVarInt(ClickedRecipe);
					W.WriteBool(bShift); // useMaxItems = hasShiftDown (RB:56)
					GMCScr.Conn->SendPlayPacket(0x27, W.Data);
					if (!bOpen && GMCScr.Conn) // narrow place closes the book (RBC:482-484 -> setVisible :239,244 sendUpdateSettings)
					{
						MCScreen_SetBookSetting(BookType, false, FilteringNow() != 0);
						FMCWriter SW; // SB RecipeBookChangeSettings (MCScreen.cpp:104-111): VarInt type + bool open + bool filtering
						SW.WriteVarInt(BookType);
						SW.WriteBool(false);
						SW.WriteBool(FilteringNow() != 0);
						GMCScr.Conn->SendPlayPacket(0x2F, SW.Data);
					}
				}
			}
			return true;
		}
	}
	if (!bOpen || !SearchBox.bFocused) return false;
	SearchBox.Key(Vk, bShift, bCtrl, Clipboard);
	return true;
}

bool FMCRecipeBookPanel::Char(TCHAR C)
{
	// RBC:556-562 charTyped → focused widget; the search box is the only text receiver (EditBox.java:369-383).
	if (!bOpen || !SearchBox.bFocused || GMCPlayer.bSpectator) return false; // :560
	SearchBox.Char(C);
	return true;
}

void FMCRecipeBookPanel::SetOpen(bool bVisible)
{
	// RBC:233-245 setVisible: initVisuals on show (position/search box/page/collections rebuilt in Tick and
	// Draw), book.setOpen + sendUpdateSettings are orchestrator/server concerns (RBC:239,244,627-634);
	// hide closes the overlay (RBC:240-242, closeOverlay :247-261).
	bOpen = bVisible;
	if (!bVisible) bOverlay = false;
	if (bVisible) KbFocusSlot = -1; // setVisible(true) rebuilds the widgets (RBC:235-237 initVisuals -> :148 children.clear), so keyboard focus is cleared
}

void FMCRecipeBookPanel::OpenOverlay(int32 Slot)
{
	// ORC.init (OverlayRecipeComponent.java:76-148) from recipe button Slot on the current page.
	const int32 PageX = PanelX + 11, PageY = PanelY + 31; // RBP:83
	const int32 StartOffset = 20 * CurrentPage; // RBP:129
	if (StartOffset + Slot >= PageCollections.Num()) return;
	const FMCRecipeBookCollection& C = FMCRecipeBook::Collections()[PageCollections[StartOffset + Slot]];

	// Fitting recipes (ORC:80-83): craftable first; the uncraftable rest only when NOT filtering
	// (unCraftable = isFiltering ? emptyList : getSelectedRecipes(NOT_CRAFTABLE), isFiltering = RBC:504).
	TArray<int32> Craftable, Rest;
	for (const int32 EntryId : C.EntryIds)
	{
		const FMCRecipeBookEntry* E = FMCRecipeBook::Find(EntryId);
		if (!E || !SelectedIds.Contains(EntryId)) continue; // RC:56-71 getSelectedRecipes
		if (CraftableIds.Contains(EntryId)) Craftable.Add(EntryId);
		else Rest.Add(EntryId);
	}
	OverlayRecipes = Craftable;
	if (FilteringNow() == 0) OverlayRecipes.Append(Rest); // ORC:81-83
	OverlayCraftables = Craftable.Num(); // ORC:84
	const int32 Total = OverlayRecipes.Num();
	if (!Total) { bOverlay = false; return; }

	// ORC:86-88: maxRow = total <= 16 ? 4 : 5 (MAX_ROW :52-53), rows = (int)ceil((float)total/maxRow).
	const int32 MaxRow = Total <= 16 ? 4 : 5;
	const int32 Rows = (int32)FMath::CeilToFloat((float)Total / (float)MaxRow); // ORC:88
	OverlayCols = MaxRow; // ORC:87

	// x/y start at the OPENER button position (ORC:89-90); the page centre only feeds the clamps (RBC:505-506,
	// page is 125x126 at (parent+11, parent+31), RBP:71,83). Java keeps x/y as ints throughout.
	const int32 OpenBX = PageX + (Slot % 5) * 25, OpenBY = PageY + (Slot / 5) * 25; // recipe button position (RBP:137-140)
	const int32 CenterX = PageX + 125 / 2, CenterY = PageY + 126 / 2; // RBC:505-506
	const float ButtonWidth = 25.0f; // ORC:79 opener.getWidth() = 25 (RB:39)
	int32 X = OpenBX, Y = OpenBY; // ORC:89-90
	const float RightPos = (float)X + (float)(FMath::Min(Total, MaxRow) * 25); // ORC:91
	const float MaxLeftPos = (float)CenterX + 50.0f; // ORC:92
	if (RightPos > MaxLeftPos) X = (int32)((float)X - ButtonWidth * (float)(int32)((RightPos - MaxLeftPos) / ButtonWidth)); // ORC:93-95 (int) truncates
	const float BottomPos = (float)Y + (float)(Rows * 25); // ORC:97
	const float MaxBottomPos = (float)CenterY + 50.0f; // ORC:98
	if (BottomPos > MaxBottomPos) Y = (int32)((float)Y - ButtonWidth * FMath::CeilToFloat((BottomPos - MaxBottomPos) / ButtonWidth)); // ORC:99-101 Mth.ceil
	const float TopPos = (float)Y; // ORC:103
	const float MaxTopPos = (float)CenterY - 100.0f; // ORC:104
	if (TopPos < MaxTopPos) Y = (int32)((float)Y - ButtonWidth * FMath::CeilToFloat((TopPos - MaxTopPos) / ButtonWidth)); // ORC:105-107 (negative diff → y grows)
	OverlayX = X; OverlayY = Y; // setRectangle(..., x, y) (ORC:110)
	OverlayW = FMath::Min(Total, MaxRow) * 25 + 8; // ORC:110 min(total,maxRow)*25 + BORDER_PADDING*2 (8)
	OverlayH = Rows * 25 + 8; // ORC:110

	// Ingredient grid positions per button (ORC:228-266). createGridPos = (3+gx*7, 3+gy*7) (ORC:268-270).
	OverlayPos.SetNum(Total);
	for (int32 i = 0; i < Total; ++i)
	{
		const FMCRecipeBookEntry* E = FMCRecipeBook::Find(OverlayRecipes[i]);
		if (!E) continue;
		if (E->DisplayTypeId == 2) // ORC:228-237 smelting: one grid cell createGridPos(1,1) when the ingredient resolves
		{
			TArray<int32> Ing;
			FMC_RB_SlotItems(*E, E->IngredientSlot, Ing);
			if (Ing.Num()) OverlayPos[i].Add({ 3 + 1 * 7, 3 + 1 * 7, Ing }); // createGridPos(1,1) = (10,10) (ORC:232,268-270)
		}
		else if (E->DisplayTypeId == 1) // ORC:239-256 shaped: PlaceRecipeHelper over the fixed 3x3 overlay grid (ORC:45-46,243)
		{
			FMC_RB_PlaceGrid(3, 3, E->Width, E->Height, E->IngredientSlots.Num(),
				[&](int32 IngIdx, int32 GridIndex, int32 GX, int32 GY)
				{
					TArray<int32> Ing;
					FMC_RB_SlotItems(*E, E->IngredientSlots[IngIdx], Ing);
					if (Ing.Num()) OverlayPos[i].Add({ 3 + GX * 7, 3 + GY * 7, Ing }); // createGridPos(GX,GY) (ORC:246,268-270)
				});
		}
		else if (E->DisplayTypeId == 0) // ORC:257-265 shapeless: 3x3 grid of cells (i%3, i/3)
		{
			for (int32 k = 0; k < E->IngredientSlots.Num(); ++k)
			{
				TArray<int32> Ing;
				FMC_RB_SlotItems(*E, E->IngredientSlots[k], Ing);
				if (!Ing.Num()) continue;
				const int32 GX = k % 3, GY = k / 3; // ORC:261-263
				bool bFound = false;
				for (FMC_RB_OPos& P : OverlayPos[i]) if (P.X == 3 + GX * 7 && P.Y == 3 + GY * 7) { P.Items.Append(Ing); bFound = true; break; }
				if (!bFound) OverlayPos[i].Add({ 3 + GX * 7, 3 + GY * 7, Ing });
			}
		}
	}
	bOverlay = true; // ORC:111,148 visible = true
}

void FMCRecipeBookPanel::FillGhosts(int32 ResultX, int32 ResultY, const TArray<FIntPoint>& InputSlotXY)
{
	// RBC:619-623 fillGhostRecipe: the packet's display replaces the ghost slots (ghostSlots.clear first).
	GhostResultX = ResultX;
	GhostResultY = ResultY;
	GhostInputSlots = InputSlotXY;
	bGhostSet = true;
	LastGhostGen = FMCRecipeBook::SyncGeneration();
	RebuildGhosts();
}

void FMCRecipeBookPanel::RebuildGhosts()
{
	Ghosts.Reset();
	const FMCRecipeBookEntry* G = FMCRecipeBook::GhostFor(FMCRecipeBook::GhostContainerId());
	if (!G) return; // GhostFor returns null when the id does not match (MCRecipeBook.h:89)
	// setResult (CRBC:57, FRBC:43): the result slot shows the recipe result.
	TArray<int32> ResultItems;
	FMC_RB_SlotItems(*G, G->ResultSlot, ResultItems);
	if (ResultItems.Num()) Ghosts.Add(FGhostSlot{ GhostResultX, GhostResultY, ResultItems, true }); // GS:30-35,41-43
	if (bFurnaceMenu)
	{
		// FRBC:42-51: result always; ingredient in menu slot 0; fuel ghost in menu slot 1 only when the fuel
		// slot's stack is empty (FRBC:46-49 fuelSlot.getItem().isEmpty(), checked when the ghost is filled).
		if (G->DisplayTypeId == 2) // FRBC:59-61 selector DisplayTypeId == 2
		{
			TArray<int32> Ing;
			FMC_RB_SlotItems(*G, G->IngredientSlot, Ing);
			if (Ing.Num() && GhostInputSlots.IsValidIndex(0)) Ghosts.Add(FGhostSlot{ GhostInputSlots[0].X, GhostInputSlots[0].Y, Ing, false });
			bool bFuelEmpty = true; // no open menu to read -> nothing fills the slot (FRBC:47 isEmpty)
			if (const FMCHudState::FSlot* FuelSlot = MCScreen_GetSlot(1)) bFuelEmpty = FuelSlot->Count <= 0; // furnace menu slot 1 = fuel (MCScreen.cpp:218-238)
			if (bFuelEmpty)
			{
				TArray<int32> Fuel;
				FMC_RB_SlotItems(*G, G->FuelSlot, Fuel);
				if (Fuel.Num() && GhostInputSlots.IsValidIndex(1)) Ghosts.Add(FGhostSlot{ GhostInputSlots[1].X, GhostInputSlots[1].Y, Fuel, false });
			}
		}
	}
	else if (G->DisplayTypeId == 1) // CRBC:58-73 shaped: PlaceRecipeHelper grid placement → inputSlots[gridIndex]
	{
		FMC_RB_PlaceGrid(GridWidth, GridHeight, G->Width, G->Height, G->IngredientSlots.Num(),
			[&](int32 IngIdx, int32 GridIndex, int32 GX, int32 GY)
			{
				TArray<int32> Ing;
				FMC_RB_SlotItems(*G, G->IngredientSlots[IngIdx], Ing);
				if (Ing.Num() && GhostInputSlots.IsValidIndex(GridIndex)) Ghosts.Add(FGhostSlot{ GhostInputSlots[GridIndex].X, GhostInputSlots[GridIndex].Y, Ing, false });
			});
	}
	else if (G->DisplayTypeId == 0) // CRBC:74-84 shapeless: inputSlots[i] for i < min(ingredients, slots)
	{
		const int32 SlotCount = FMath::Min(G->IngredientSlots.Num(), GhostInputSlots.Num()); // CRBC:77
		for (int32 i = 0; i < SlotCount; ++i)
		{
			TArray<int32> Ing;
			FMC_RB_SlotItems(*G, G->IngredientSlots[i], Ing);
			if (Ing.Num()) Ghosts.Add(FGhostSlot{ GhostInputSlots[i].X, GhostInputSlots[i].Y, Ing, false });
		}
	}
}

void FMCRecipeBookPanel::DrawGhosts(FMCGuiList& L, int32 X0, int32 Y0, bool bResultSlotBig) const
{
	// GS:45-64 extractRenderState: per ghost slot a fill behind, the rotating item, a fill over it, then the
	// result ghost's itemDecorations (GGE:916-928 bar + cooldown + count).
	const int32 CurrentIndex = FMath::FloorToInt(Time / 30.0f); // SlotSelectTime (RBC:124)
	for (const FGhostSlot& G : Ghosts)
	{
		const int32 X = G.X + X0, Y = G.Y + Y0; // GS:49-50
		if (G.bResult && bResultSlotBig) L.Fill(X - 4, Y - 4, X + 20, Y + 20, 822018048); // GS:51-52 (0x30FF0000)
		else L.Fill(X, Y, X + 16, Y + 16, 822018048); // GS:54
		const int32 ItemId = G.Items.Num() ? G.Items[CurrentIndex % G.Items.Num()] : -1; // GS:57-58 getItem[currentIndex % size], fakeItem
		if (G.Items.Num()) L.Item(ItemId, X, Y);
		L.Fill(X, Y, X + 16, Y + 16, 822083583); // GS:59 (0x30FFFFFF)
		if (G.bResult && ItemId >= 0) // GS:60-62 itemDecorations over the result; the resolved stack is fresh (no damage, no cooldown), count from the template
		{
			int32 Count = 1;
			if (const FMCRecipeBookEntry* E = FMCRecipeBook::GhostFor(FMCRecipeBook::GhostContainerId()))
			{
				TArray<int32> Counts;
				FMC_RB_SlotCounts(*E, E->ResultSlot, Counts);
				if (Counts.IsValidIndex(CurrentIndex % G.Items.Num())) Count = Counts[CurrentIndex % G.Items.Num()];
			}
			MCItemDecor_Draw(L, X, Y, Count, 0, ItemId < (int32)MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[ItemId] : 0, 0.0f);
		}
	}
}
// The tooltip of the widget under the mouse, drawn above everything: recipe button (RB:150-155,201-214), filter button (RBC:164-168),
// page arrows (RBP:107,113). None while the overlay is open.
void FMCRecipeBookPanel::DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My) const
{
	if (!bOpen || bOverlay) return;
	auto In = [&](int32 X, int32 Y, int32 W, int32 H) { return Mx >= PanelX + X && My >= PanelY + Y && Mx < PanelX + X + W && My < PanelY + Y + H; };
	TArray<FMCRichText> Lines; int32 Title = 0;
	auto Add = [&](const FString& T) { TArray<FMCRichText> Out; MCGui_Split(MCPlainText(T), 170, Out); if (!Title) Title = Out.Num(); Lines.Append(Out); };
	if (HoverSlot >= 0 && HoverItem >= 0)
	{
		// Q192: the result item's full tooltip lines (RB:150-155 button tooltip = the item's getTooltipLines, CM ItemStack.java:865 on)
		FMCHudState::FSlot TS; TS.ItemId = HoverItem; TS.Count = 1;
		const bool bAdvanced = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // Options.java advancedItemTooltips (MCOptions.cpp:190)
		auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
		{
			return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143
		};
		const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(TS, bAdvanced, false, RegName);
		for (const FMCRichText& RawLine : RawLines)
		{
			TArray<FMCRichText> Out;
			MCGui_SplitLine(RawLine, 170, Out); // Tooltip.splitTooltip (:148-150), every line
			if (!Title) Title = Out.Num();  // linesBeforeExtraSpace = the wrapped title line count (Tooltip.java:81)
			Lines.Append(Out);
		}
		if (bHoverMore) Add(MCLang(bKbTip ? TEXT("gui.recipebook.moreRecipes.keyboard") : TEXT("gui.recipebook.moreRecipes"))); // RB:150-155: hovered -> mouse text, keyboard-focused -> keyboard text
	}
	else if (In(110, 12, 26, 16))
	{
		static const TCHAR* const Only[4] = { TEXT("gui.recipebook.toggleRecipes.craftable"), TEXT("gui.recipebook.toggleRecipes.smeltable"), TEXT("gui.recipebook.toggleRecipes.blastable"), TEXT("gui.recipebook.toggleRecipes.smokable") };
		Add(MCLang(FilteringNow() ? Only[FMath::Clamp(BookType, 0, 3)] : TEXT("gui.recipebook.toggleRecipes.all")));
	}
	else if (TotalPages > 1 && CurrentPage > 0 && In(11 + 27, 31 + 106, 12, 17)) Add(MCLang(TEXT("gui.recipebook.previous_page")));
	else if (TotalPages > 1 && CurrentPage < TotalPages - 1 && In(11 + 82, 31 + 106, 12, 17)) Add(MCLang(TEXT("gui.recipebook.next_page")));
	if (Lines.Num()) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Lines, FString(), Title);
}
