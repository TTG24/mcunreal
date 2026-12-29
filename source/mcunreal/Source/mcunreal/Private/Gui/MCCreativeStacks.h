// MCCreativeStacks.h — Q159: the stacks of the creative tabs (CreativeModeTabs display items) and the
// search-tab result list (CreativeModeInventoryScreen.refreshSearchResults). Owner sets
// FMCCreativeScreen::Items (MCCreativeScreen.h:60) to MCCreative_Items before the first Draw.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

// Stacks of one tab (FMCCreativeScreen::ETab), built once from Generated/MCCreativeTabs.generated.inl.
// Each stack: count 1, ItemId from MCItemIcons::GItemNames, Ext.Patch = the DataComponentPatch bytes
// of the entry's single component (DataComponentPatch.java:64-93), Ext.bFoil for enchanted books.
const TArray<FMCHudState::FSlot>& MCCreative_Items(int32 Tab);

// CreativeModeInventoryScreen.refreshSearchResults (CMIS:524-549) over the full item list (the inl
// "search" tab): empty term -> all items; "#" prefix -> item-tag search (updateVisibleTags CMIS:551-563);
// else name search over the tooltip lines (SessionSearchTrees.java:102-119 FullTextSearchTree, asCreative).
TArray<FMCHudState::FSlot> MCCreative_Search(const FString& Text);

// updateVisibleTags (CMIS:551-563): the visible tag keys ("namespace:path") of a "#" search term;
// empty list when the term is empty or has no "#". Read by the search-tab tooltip tag lines (CMIS:130-135).
TArray<FString> MCCreative_VisibleTags(const FString& Text);