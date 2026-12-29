// MCStatsScreen.h — Q124: statistics screen. Port of c264/net/minecraft/client/gui/screens/achievement/StatsScreen.java
// (MenuTabBar.java, LoadingTab.java, LoadingDotsWidget.java, LoadingDotsText.java, HeaderAndFooterLayout.java,
// AbstractSelectionList.java, AbstractScrollArea.java). Citations in MCStatsScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCStats.h"

struct FMCStatsScreen
{
	FMCStats Stats;             // StatsCounter (StatsScreen.java:67); wire values arrive through FMCStats::Read (MCStats.cpp:90-101)
	bool bLoading = true;       // isLoading (StatsScreen.java:68)
	int32 Tab = 0;              // TabManager current tab; selectTab(0, false) (StatsScreen.java:93,113)
	double ScrollY = 0;         // scrollAmount (AbstractScrollArea.java:17), per-tab clamp in Scroll/Draw
	bool bScrolling = false;    // scrolling (AbstractScrollArea.java:18): set by a press over the scrollbar (AbstractScrollArea.java:70-73); no release hook in the card API, so it is never reset
	double DragPrevY = 0;       // last Drag My, the dy source of AbstractScrollArea.mouseDragged (AbstractScrollArea.java:48)
	int32 SortColumn = -1;      // sortColumn (StatsScreen.java:238): -1 null, 0 = block_mined, 1..5 the item columns (StatsScreen.java:296-298)
	int32 SortOrder = 0;        // sortOrder (StatsScreen.java:239): SORT_NONE 0, SORT_DOWN -1, SORT_UP 1 (StatsScreen.java:230-232)
	TArray<int32> GeneralRows;  // GMCStats.Custom indices sorted by I18n.get(translation key) (StatsScreen.java:173-178)
	TArray<int32> ItemRows;     // wire item ids of the ItemRow entries, insertion order (StatsScreen.java:243-280)
	TArray<int32> MobRows;      // entity type net ids with killed or killed_by > 0 (StatsScreen.java:530-534)
	TArray<int32> ItemOrder;    // ItemRows in display order; sortItems rewrites it (StatsScreen.java:324-332)
	int32 GeneralSel = -1, MobSel = -1; // selected row index of the general / mobs list (AbstractSelectionList.java:45-58), -1 = null; the items list cannot select (ContainerObjectSelectionList.java:84-87)
	bool bListFocused = false;  // the selection list widget holds the focus: a row click focuses it (ContainerEventHandler.java:46-51), the tab bar takes it back on rebuild (StatsScreen.java:109) and on a tab click
	int32 LastGuiW = 0, LastGuiH = 0; // size remembered from Draw, for Click/Scroll/Drag which take no size in the card API

	void Open();                // init (StatsScreen.java:77-96)
	void StatsUpdated();        // onStatsUpdated (StatsScreen.java:98-117): build the three row lists, bLoading = false
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // extractRenderState (StatsScreen.java:150-153) + widgets
	bool Click(double Mx, double My); // tab buttons, header sort buttons, scrollbar press, done button
	void Scroll(double Amount); // AbstractScrollArea.mouseScrolled (AbstractScrollArea.java:28-35)
	void Drag(double My);       // AbstractScrollArea.mouseDragged while scrolling (AbstractScrollArea.java:38-55)
	bool bClosed = false;       // onClose (StatsScreen.java:162-164)
};