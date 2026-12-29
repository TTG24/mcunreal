// MCRecipeBook.h — Q126: recipe book panel. Port of c264/net/minecraft/client/gui/screens/recipebook/:
//   RecipeBookComponent.java (RBC), RecipeBookPage.java (RBP), RecipeButton.java (RB),
//   OverlayRecipeComponent.java (ORC), GhostSlots.java (GS), CraftingRecipeBookComponent.java (CRBC),
//   FurnaceRecipeBookComponent.java (FRBC); plus ItemTabButton.java (ITB), WidgetSprites.java (WS),
//   RecipeCollection.java (RC), TabNavigationBar via RBC.updateTabs. Data from Net/MCRecipeBook.h (Q125).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCEditBox.h"
#include "Net/MCRecipeBook.h"

struct FMCRecipeBookPanel
{
	// Click outcome (RBC.mouseClicked :441-468 + the screen's close-on-outside rule).
	enum class EClick : uint8 { None, PlaceRecipe, ToggleFilter, ToggleOpen, Consumed };

	int32 BookType = 0;                  // RecipeBookType.java:4-7: 0 CRAFTING, 1 FURNACE, 2 BLAST_FURNACE, 3 SMOKER (menu.getRecipeBookType)
	int32 GridWidth = 3, GridHeight = 3; // menu.getGridWidth/Height (CRBC:45-46), feeds canDisplay (CRBC:44-53)
	bool bFurnaceMenu = false;           // menu instanceof AbstractFurnaceMenu (RBC:126): furnace overlay sprites (ORC:119) + selector (FRBC:60)
	bool bOpen = false;                  // visibility: book.isOpen (RBC:137,228-230); setVisible also closes the overlay (RBC:233-245)

	float Time = 0;                      // RBC:95 time, += gameTimeDeltaTicks per frame while visible (RBC:409-415)
	FMCEditBox SearchBox;                // RBC:153-159: (X+25, Y+13, 81, 9+5), maxLength 50, hint SEARCH_HINT (:77)
	int32 PanelX = 0, PanelY = 0;        // last Draw position ((GuiW-147)/2 - xOffset, (GuiH-166)/2, RBC:145-147), for Click
	bool bNarrow = false;                // widthTooNarrow = screenWidth < 379 (RBC:81,134,145)

	// A tab (RBC.TabInfo record :650-661): search tab = SearchIndex >= 0 (SearchRecipeBookCategory.java:9-17),
	// category tab = CategoryId (recipe_book_category wire id, MCRecipeBook.cpp:26-31 order).
	struct FMC_RB_TabInfo { int32 Primary = -1, Secondary = -1, CategoryId = -1, SearchIndex = -1; }; // primary/secondary icon item wire ids

	// RecipeCollection state (RC:16-17 selected/craftable sets), recomputed every Tick: Java refreshes on
	// inventory change (RBC:389-392 updateStackedContents) and book change (RBC:607-613 recipesUpdated);
	// P has no timesChanged counter, so the recompute runs per tick instead.
	TSet<int32> SelectedIds, CraftableIds;
	int8 FilterOverride = -1;            // toggleFiltering (RBC:516-520) with no store setter: -1 = use the synced
	                                     // RecipeBookSettings filtering (RBC:404-406) until the server echoes
	TArray<int32> PageCollections;       // FMCRecipeBook::Collections indices of the current tab after updateCollections (RBC:295-315)
	int32 CurrentPage = 0, TotalPages = 0; // RBP:58-59, updateCollections (RBP:117-126)
	TArray<FMC_RB_TabInfo> AllTabs;      // the screen's TABS list (CRBC:27-33, FurnaceScreen:18-22, BlastFurnaceScreen:18-21, SmokerScreen:18-19)
	TArray<int32> VisibleTabs;           // indices into AllTabs shown this rebuild (search tab or hasSelectedRecipes, RBC:326)
	int32 SelectedTab = 0;               // index into VisibleTabs (RBC:340-341 Math.max(indexOf, 0))
	int32 SelectedTabKey = INT_MIN;      // selected tab remembered across rebuilds (TabManager selection, RBC:318,340-341)
	FString LastSearch;                  // RBC:103 lastSearch, compared in checkSearchStringUpdate (:578-585)
	float ButtonAnim[20] = {};           // RB.animationTime (:45,72): 15 ticks for newly-shown highlighted recipes
	float TabAnim[8] = {};               // ITB.animationTime (:23): 15-tick tab bounce (ANIMATION_TIME :14, startAnimation :54-56), started by RBC:348-355 when the category holds unseen recipes; indexed by AllTabs index (max 5 tabs: search + 4, CRBC:27-33)
	int32 LastTabAnimGen = -1;           // FMCRecipeBook::SyncGeneration at the last tab-bounce scan: Java re-scans in updateTabs on recipesUpdated (RBC:607-613) and setVisible -> initVisuals (:178, :236), not per frame

	// Overlay (ORC), opened by right-click / Ctrl+Enter on a recipe button with >1 option (RB:158-165, RBC:498-514).
	bool bOverlay = false;
	int32 OverlayX = 0, OverlayY = 0, OverlayW = 0, OverlayH = 0; // setRectangle (ORC:89-110)
	int32 OverlayCols = 4;               // columns = maxRow (ORC:62,86-88)
	TArray<int32> OverlayRecipes;        // entry ids, craftable first then not-craftable (ORC:80-85,113-115)
	int32 OverlayCraftables = 0;         // craftable count (ORC:84)
	struct FMC_RB_OPos { int32 X = 0, Y = 0; TArray<int32> Items; }; // ORC.Pos record (:331-341), createGridPos (:268-270)
	TArray<TArray<FMC_RB_OPos>> OverlayPos; // ingredient grid positions per overlay button (ORC:228-266)

	// Ghosts (GS): filled from ClientboundPlaceGhostRecipePacket data via FillGhosts, drawn into the container screen.
	struct FGhostSlot { int32 X = 0, Y = 0; TArray<int32> Items; bool bResult = false; }; // GS.GhostSlot record (:77-82)
	TArray<FGhostSlot> Ghosts;
	int32 GhostResultX = 0, GhostResultY = 0;                  // menu.getResultSlot position (CRBC:57, FRBC:43)
	TArray<FIntPoint> GhostInputSlots;                         // menu grid slot positions; furnace: [0] ingredient, [1] fuel (FRBC:45-48)
	int32 LastGhostGen = -1;                                   // FMCRecipeBook::SyncGeneration at the last fill
	bool bGhostSet = false;                                    // FillGhosts called at least once (Java clears on slot click, RBC:275-283)

	int32 ClickedRecipe = -1;         // PlaceRecipe payload: RecipeDisplayId (RB.getCurrentRecipe :184-187 / ORC onPress :300-302)
	int32 LastPlacedRecipe = -1;      // RBC:96,475-486 lastPlacedRecipe
	int32 HoverSlot = -1;             // recipe button under the mouse at the last Draw, for Ctrl+Enter (RB:163-165)

	int32 HoverItem = -1; bool bHoverMore = false; // the item of the hovered recipe button, more than one recipe
	int32 KbFocusSlot = -1;           // recipe button focused by keyboard (arrow navigation; AW.isFocused AW:215-217)
	bool bKbTip = false;              // focused but not hovered -> moreRecipes.keyboard tooltip variant (RB:150-155)
	int32 LastCraftGen = -1; FIntVector LastCraftGrid = FIntVector(-1); TMap<int32, int32> LastCraftCounts; // state of the last craftable check
	void DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My) const; // after everything else
	void Tick();
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	EClick Click(int32 Mx, int32 My, bool bRight);
	EClick TryPlace(int32 RecipeId); // tryPlaceRecipe (RBC:475-486)
	bool bCtrlHeld = false; // hasControlDown, set by the owner before Tick: it holds the cycling pictures (RBC:409-414)
	bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); // keyPressed (RBC:544-547) → focused search box (EditBox.java:285-357)
	bool Char(TCHAR C);                                              // charTyped (RBC:556-562) → EditBox.java:369-383
	void SetOpen(bool bVisible); // setVisible (RBC:233-245): initVisuals on show, closeOverlay on hide
	void FillGhosts(int32 ResultX, int32 ResultY, const TArray<FIntPoint>& InputSlotXY); // fillGhostRecipe (RBC:619-623, CRBC:56-87, FRBC:42-51)
	void DrawGhosts(FMCGuiList& L, int32 X0, int32 Y0, bool bResultSlotBig) const; // extractGhostRecipe (RBC:436-438, isResultSlotBig) → GS.extractRenderState (:45-64)

	// isFiltering (RBC:404-406) with the local toggleFiltering override (RBC:516-520).
	int32 FilteringNow() const { return FilterOverride >= 0 ? FilterOverride : (FMCRecipeBook::BookSettings(BookType).bFiltering ? 1 : 0); }
	// Stable key for a tab across rebuilds: search tabs negative, category tabs by CategoryId.
	static int32 TabKey(const FMC_RB_TabInfo& T) { return T.SearchIndex >= 0 ? -(T.SearchIndex + 1) : T.CategoryId; }
	void OpenOverlay(int32 Slot);    // ORC.init (:76-148) from recipe button Slot on the current page
	void RebuildGhosts();            // re-run the stored fillGhostRecipe layout against the current ghost entry
};