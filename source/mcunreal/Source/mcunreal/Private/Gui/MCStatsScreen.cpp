// MCStatsScreen.cpp — Q124 port of c264 StatsScreen.java; line cites are StatsScreen.java unless prefixed.
#include "Gui/MCStatsScreen.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split: the item tooltip's font.split (Tooltip.java:148-150)
#include "Gui/MCItemTooltip.h" // MCItemTooltip_Lines: the item-row tooltip (StatsScreen.java:489; ItemDisplayWidget.java:53-56)
#include "Gui/MCHud.h" // GMCHud.Chat.Conn: the tooltip's registry-name resolver (MCHudChat.cpp:1159-1162)
#include "Gui/MCTooltip.h" // MCLang en_us table (Gui/MCTooltip.h:27)
#include "Gui/MCTooltipBox.h" // MCTooltip_Draw: the inactive-tab none_found tooltip (StatsScreen.java:126)
#include "Net/MCConnection.h" // UMCConnection::EntityStore (MCHudChat.cpp:20)
#include "Player/MCOptions.h" // GMCOptions.Get("advancedItemTooltips") (Screen.java:262)
#include "World/MCBlockRegistry.h"
#include "Generated/MCItemIcons.generated.h"
#include "Entity/MCEntityTypeIds.generated.h"

// Mth.roundToward(x, 2) (Mth.java:679-681,687-689): ceilDiv(x, 2) * 2; x >= 0 at both call sites (MenuTabBar.java:52,59)
static int32 MCRoundToward2(int32 X) { return ((X + 1) / 2) * 2; }

// Component.translatable(key, args): each %s takes the next arg in order (TranslatableContents.java)
static FString MCLangArgs(const TCHAR* Key, const TArray<FString>& Args)
{
	FString S = MCLang(Key);
	for (const FString& A : Args)
	{
		const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
		if (I == INDEX_NONE) break;
		S = S.Left(I) + A + S.RightChop(I + 2);
	}
	return S;
}

// BLOCK registry id of a block name. No block-id->name table exists anywhere in P: GMCBlockRegistry.States is
// indexed by block-state id and states are contiguous per block, so first-appearance order of distinct names
// == BLOCK registry order (World/MCBlockRegistry.h:9-11, blockstatedump.tsv).
static const TMap<FString, int32>& MCBlockNameToId()
{
	static TMap<FString, int32> Map;
	static bool bBuilt = false;
	if (!bBuilt)
	{
		bBuilt = true;
		for (const FMCBlockState& S : GMCBlockRegistry.States)
			if (!Map.Contains(S.Name)) Map.Add(S.Name, Map.Num());
	}
	return Map;
}

// GItemNames wire id of a block name (block.asItem(), StatsScreen.java:269); INDEX_NONE = no such item
static int32 MCItemIdOfBlockName(const FString& Name)
{
	for (uint32 I = 0; I < MCItemIcons::GItemCount; ++I)
		if (FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[I])) == Name) return (int32)I;
	return INDEX_NONE;
}

// Stat type ids = GMCStats.StatTypes order (MCStats.cpp:5; Stats.java:12-20)
static const int32 MCStatMined = 0, MCStatCrafted = 1, MCStatUsed = 2, MCStatBroken = 3, MCStatPickedUp = 4, MCStatDropped = 5, MCStatKilled = 6, MCStatKilledBy = 7, MCStatCustom = 8;
// ITEM_COLUMNS (StatsScreen.java:234-236): broken, crafted, used, picked_up, dropped — header columns 1..5 (:368-372)
static const int32 MCItemColumnTypes[5] = { MCStatBroken, MCStatCrafted, MCStatUsed, MCStatPickedUp, MCStatDropped };
// Column sprites (StatsScreen.java:352-357,367-372)
static const TCHAR* MCColumnSprites[6] = { TEXT("statistics/block_mined"), TEXT("statistics/item_broken"), TEXT("statistics/item_crafted"), TEXT("statistics/item_used"), TEXT("statistics/item_picked_up"), TEXT("statistics/item_dropped") };
// Column display names (StatsScreen.java:419 setTooltip(getMessage()) StatType.java:49-51, Stats.java:108
// Column order matches MCColumnSprites: 0 BLOCK_MINED, then ITEM_COLUMNS broken/crafted/used/picked_up/dropped (Stats.java:12-17,233-236).
static const TCHAR* MCColumnNames[6] = { TEXT("stat_type.minecraft.mined"), TEXT("stat_type.minecraft.broken"), TEXT("stat_type.minecraft.crafted"), TEXT("stat_type.minecraft.used"), TEXT("stat_type.minecraft.picked_up"), TEXT("stat_type.minecraft.dropped") };

// List geometry of the current tab. StatisticsTab.doLayout (StatsScreen.java:601-603): updateSizeAndPosition(width,
// contentHeight, headerHeight); headerHeight = tab bar bottom = 24 (StatsScreen.java:135,139), footer 33
// (HeaderAndFooterLayout.java:11,22), contentHeight = height - 24 - 33 (HeaderAndFooterLayout.java:86).
struct FMCStatsLayout
{
	int32 ListY = 24, ListH = 0, RowLeft = 0, RowRight = 0, EntryH = 14, Rate = 7;
};

static FMCStatsLayout MCStatsLayoutOf(const FMCStatsScreen& S, int32 GuiW, int32 GuiH)
{
	FMCStatsLayout G;
	G.ListH = GuiH - 57;
	G.RowLeft = GuiW / 2 - 140; // getRowLeft (AbstractSelectionList.java:379-381); LIST_WIDTH 280 (StatsScreen.java:63,183,293,539)
	G.RowRight = G.RowLeft + 280;
	switch (S.Tab)
	{
	case 1: G.EntryH = 22; break; // StatsScreen.java:242
	case 2: G.EntryH = 36; break; // StatsScreen.java:528 (9 * 4)
	default: G.EntryH = 14; break; // StatsScreen.java:172
	}
	G.Rate = G.EntryH / 2; // scrollRate = defaultEntryHeight / 2 (AbstractSelectionList.java:40)
	return G;
}

// Entry count of the current tab; the items tab adds the header entry only when there are rows (StatsScreen.java:274-280)
static int32 MCRowCount(const FMCStatsScreen& S)
{
	switch (S.Tab)
	{
	case 1: return S.ItemRows.Num() > 0 ? S.ItemRows.Num() + 1 : 0;
	case 2: return S.MobRows.Num();
	default: return S.GeneralRows.Num();
	}
}

// sortByColumn (StatsScreen.java:310-322) + sortItems (:324-332) + ItemRowComparator (:500-523)
static void MCSortByColumn(FMCStatsScreen& S, int32 Col)
{
	if (Col != S.SortColumn) { S.SortColumn = Col; S.SortOrder = -1; }
	else if (S.SortOrder == -1) S.SortOrder = 1;
	else { S.SortColumn = -1; S.SortOrder = 0; }
	const int32 Column = S.SortColumn, Order = S.SortOrder;
	if (Order == 0) return; // sortOrder 0 -> comparator returns 0 everywhere (StatsScreen.java:519-521); Java's List.sort is stable, so the order is unchanged (TArray::Sort is not)
	const TMap<FString, int32>& BlockIds = MCBlockNameToId();
	auto KeyOf = [&S, &BlockIds, Column](int32 Item) -> int32
	{
		if (Column == -1) return 0; // StatsScreen.java:506-508
		if (Column == 0) // BLOCK_COLUMNS contains sortColumn (StatsScreen.java:509-512)
		{
			const int32* B = BlockIds.Find(FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[Item])));
			return B ? S.Stats.Get(MCStatMined, *B) : -1; // item instanceof BlockItem ? getValue(type, block) : -1
		}
		return S.Stats.Get(MCItemColumnTypes[Column - 1], Item); // StatsScreen.java:513-516
	};
	TArray<int32> Rows = S.ItemOrder;
	Rows.Sort([&](int32 A, int32 B)
	{
		const int32 KA = KeyOf(A), KB = KeyOf(B);
		// StatsScreen.java:519-521: key1 == key2 ? sortOrder * compare(Item.getId) : sortOrder * compare(key); ids are distinct, so no ties
		const int32 Cmp = KA != KB ? (KA < KB ? -1 : 1) : (A < B ? -1 : 1);
		return Order * Cmp < 0;
	});
	S.ItemOrder = MoveTemp(Rows);
}

void FMCStatsScreen::Open()
{
	// StatsScreen.init (StatsScreen.java:77-96): isLoading stays true (:68), MenuTabBar with 3 LoadingTabs (:79-83),
	// done button width 200 (:85), active states (true, false, false) (:86-88), selectTab(0, false) (:93).
	// The REQUEST_STATS packet (:95) has no writer in the card API.
	bClosed = false;
	bLoading = true;
	Tab = 0;
	ScrollY = 0;
	bScrolling = false;
	SortColumn = -1;
	SortOrder = 0;
	GeneralRows.Reset();
	ItemRows.Reset();
	MobRows.Reset();
	ItemOrder.Reset();
	GeneralSel = -1;
	MobSel = -1;
	bListFocused = false; // the tab bar holds the focus after the rebuild (StatsScreen.java:109 setFocused(tabNavigationBar))
}

void FMCStatsScreen::StatsUpdated()
{
	// StatsScreen.onStatsUpdated (StatsScreen.java:98-117): rebuild the bar with the three StatisticsTabs,
	// tab active = list non-empty (setTabActiveStateAndTooltip :119-129), selectTab(0), isLoading = false (:113-115).
	if (!bLoading) return;
	// GeneralStatisticsList ctor (StatsScreen.java:171-179): Stats.CUSTOM sorted by I18n.get(getTranslationKey(stat));
	// the key is "stat." + Identifier.toString().replace(':', '.') (:166-168) and the ids are "minecraft:<id>"
	// (Stats.java:100-105), so the key is "stat.minecraft.<id>" (e.g. stat.minecraft.leave_game, MCLang.generated.h:7435).
	TArray<TPair<FString, int32>> Keys;
	for (int32 I = 0; I < GMCStats.Custom.Num(); ++I)
		Keys.Add(TPair<FString, int32>(MCLang(*FString::Printf(TEXT("stat.minecraft.%s"), *GMCStats.Custom[I].Id)), I));
	Keys.Sort([](const TPair<FString, int32>& A, const TPair<FString, int32>& B) { return A.Key < B.Key; }); // Comparator.comparing (StatsScreen.java:174)
	GeneralRows.Reset();
	for (const TPair<FString, int32>& K : Keys) GeneralRows.Add(K.Value);
	// ItemStatisticsList ctor (StatsScreen.java:241-281): every item with any ITEM_COLUMN value > 0 (:245-257;
	// type.contains(item) is always true for the item columns because their registry is ITEM, StatType.java:18-22,28-30),
	// then every block with mined > 0 via block.asItem() (:259-271), minus air (:273). Java iterates an
	// IdentityHashSet (hash order); here insertion order: item registry order, then block-derived.
	ItemRows.Reset();
	TSet<int32> Added;
	for (uint32 Item = 0; Item < MCItemIcons::GItemCount; ++Item)
	{
		if (FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[Item])) == TEXT("air")) continue;
		for (int32 Col = 0; Col < 5; ++Col)
			if (Stats.Get(MCItemColumnTypes[Col], (int32)Item) > 0) { ItemRows.Add((int32)Item); Added.Add((int32)Item); break; }
	}
	const TMap<FString, int32>& BlockIds = MCBlockNameToId();
	TSet<FString> Seen;
	for (const FMCBlockState& S : GMCBlockRegistry.States) // state-id order == BLOCK registry order
	{
		if (Seen.Contains(S.Name)) continue;
		Seen.Add(S.Name);
		if (Stats.Get(MCStatMined, BlockIds[S.Name]) <= 0) continue; // BLOCK_MINED value > 0 (StatsScreen.java:262-266)
		const int32 Item = MCItemIdOfBlockName(S.Name);
		if (Item == INDEX_NONE || Added.Contains(Item)) continue; // block.asItem(), identity-set dedup (StatsScreen.java:243,269)
		ItemRows.Add(Item);
		Added.Add(Item);
	}
	// MobsStatisticsList ctor (StatsScreen.java:527-534): entity types with killed or killed_by > 0, registry order
	MobRows.Reset();
	for (uint32 E = 0; E < MCEntityTypes::GEntityTypeIdCount; ++E)
		if (Stats.Get(MCStatKilled, (int32)E) > 0 || Stats.Get(MCStatKilledBy, (int32)E) > 0) MobRows.Add((int32)E);
	ItemOrder = ItemRows; // display order until a header click sorts it (StatsScreen.java:277-279,324-332)
	SortColumn = -1;
	SortOrder = 0;
	bLoading = false;
	GeneralSel = -1;
	MobSel = -1; // the lists are rebuilt, so their selected entry is null again (AbstractSelectionList.java:80-83 clearEntries)
	bListFocused = false; // setFocused(tabNavigationBar) (StatsScreen.java:109): the tab bar takes the focus, not the list
}

void FMCStatsScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	LastGuiW = GuiW;
	LastGuiH = GuiH;
	// extractMenuBackground (StatsScreen.java:156-159): tab_header_background stretched over the 24-high header
	// (CreateWorldScreen.java:109,396), then menu_background at (0, headerHeight) with the full screen height (:158;
	// Screen.java:484-486,498-499 blit 32x32)
	L.Blur(GuiW, GuiH); // Screen.extractBackground (:454)
	L.Texture(TEXT("textures/gui/tab_header_background.png"), 0, 0, 0, 0, GuiW, 24, 16, 16);
	L.Texture(TEXT("textures/gui/menu_background.png"), 0, 24, 0, 0, GuiW, GuiH, 32, 32);
	// MenuTabBar.arrangeElements (MenuTabBar.java:49-61): tabsWidth = min(400, width) - 28, tabWidth =
	// roundToward(tabsWidth / 3, 2), layout X = roundToward((width - tabsWidth) / 2, 2), Y = 0; HEIGHT 24 (:18)
	const int32 TabsWidth = FMath::Min(400, GuiW) - 28;
	const int32 TabWidth = MCRoundToward2(TabsWidth / 3);
	const int32 LayoutX = MCRoundToward2((GuiW - TabsWidth) / 2);
	// MenuTabBar.extractWidgetRenderState (MenuTabBar.java:39-46): header_separator blits around the tab row first
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, 22, 0, 0, LayoutX, 2, 32, 2); // y = layoutY + layoutH - 2
	L.Texture(TEXT("textures/gui/header_separator.png"), LayoutX + 3 * TabWidth, 22, 0, 0, GuiW, 2, 32, 2);
	// Tab active states: loading (true, false, false) (StatsScreen.java:86-88); after the rebuild tab 0 keeps the
	// widget default true (TabButton.java:14-18) and tabs 1/2 are set from list-non-empty (StatsScreen.java:111-112,119-129).
	// The gui.stats.none_found tooltip for inactive tabs is drawn below the tab loop (:126 setTabActiveStateAndTooltip).
	const bool bTabActive[3] = { true, !bLoading && ItemRows.Num() > 0, !bLoading && MobRows.Num() > 0 };
	const TCHAR* TabKeys[3] = { TEXT("stat.generalButton"), TEXT("stat.itemsButton"), TEXT("stat.mobsButton") }; // StatsScreen.java:59-61
	for (int32 I = 0; I < 3; ++I)
	{
		const int32 X = LayoutX + I * TabWidth;
		const bool bSelected = Tab == I; // TabButton.isSelected (TabButton.java:34-36)
		const bool bHighlighted = Mx >= X && My >= 0 && Mx < X + TabWidth && My < 24; // isHighlighted = hovered
		// MenuTabButton.extractWidgetRenderState (MenuTabBar.java:96-107): SPRITES.get(selected, highlighted) (:79-84)
		L.Sprite(MCWidgetSprite(bSelected, bHighlighted, TEXT("widget/tab_selected"), TEXT("widget/tab"), TEXT("widget/tab_selected_highlighted"), TEXT("widget/tab_highlighted")), X, 0, TabWidth, 24);
		const FMCRichText Label = MCWidgetLabel(MCPlainText(MCLang(TabKeys[I])), bTabActive[I]); // grayed when inactive (MenuTabBar.java:99; AbstractWidget.WithInactiveMessage)
		if (bSelected)
		{
			// menu_background blit (x+2, y+2, right-2, bottom): w = TabWidth - 4, h = getBottom() - (y+2) = 22, stretched 32x32 (MenuTabBar.java:100-102,109-111; Screen.java:498-499)
			L.Texture(TEXT("textures/gui/menu_background.png"), X + 2, 2, 0, 0, TabWidth - 4, 22, 32, 32);
			// extractFocusUnderline (MenuTabBar.java:121-126): width = min(font.width(message), w - 4), centred, y + h - 2
			const int32 UlW = FMath::Min(L.WidthOf(Label), TabWidth - 4);
			const int32 Left = X + (TabWidth - UlW) / 2;
			L.Fill(Left, 22, Left + UlW, 23, bTabActive[I] ? -1 : -6250336); // underlineColor = active ? -1 : -6250336 (MenuTabBar.java:99)
		}
		// extractLabel (MenuTabBar.java:113-119): left x+1, top y+(selected?0:3), right x+w-1, bottom y+h, default-centre scrolling
		MCScrollingLabel(L, Label, (X + 1 + X + TabWidth - 1) / 2, X + 1, X + TabWidth - 1, bSelected ? 0 : 3, 24, NowMs);
	// Inactive tabs carry the gui.stats.none_found tooltip (StatsScreen.java:126 setTabTooltip), drawn at the mouse
	// while the tab is highlighted (AbstractWidget tooltip path, MenuTabButton.extractWidgetRenderState :106).
	if (!bTabActive[I] && bHighlighted) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, TArray<FMCRichText>{ MCPlainText(MCLang(TEXT("gui.stats.none_found"))) }, FString(), 0);
	}
	if (bLoading)
	{
		// The tab bar widget is added first (StatsScreen.java:84), the LoadingTab children after via selectTab (:93),
		// so the dots draw over the tab strip. LoadingTab (LoadingTab.java:17-22,35-38): one LoadingDotsWidget,
		// paddingBottom 30, centred 0.5/0.5 in the tab area; repositionElements sets its height to the tab area
		// height (StatsScreen.java:137). Layout height = widget height + 30, so layout Y = 24 + (int)(0.5 * -30) = 9
		// (FrameLayout.java:109-115).
		const FMCRichText Pending = MCPlainText(MCLang(TEXT("multiplayer.downloadingStats"))); // PENDING_TEXT (StatsScreen.java:57)
		const int32 W = L.WidthOf(Pending); // font.width(message) = widget width (LoadingDotsWidget.java:19)
		const int32 X = (int32)(0.5 * (GuiW - W)); // alignInDimension (FrameLayout.java:113-115)
		const int32 Y = 9, H = GuiH - 57; // tab area (StatsScreen.java:136-137)
		L.String(Pending, X + W / 2 - W / 2, Y + 2, -1); // centerX - font.width / 2, y + 2 (LoadingDotsWidget.java:25-27)
		// LoadingDotsText.get (LoadingDotsText.java:4-9): FRAMES[(int)(timeMs / 300 % 4)]
		static const TCHAR* MCFrameText[4] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") };
		const FMCRichText Dots = MCPlainText(FString(MCFrameText[(int32)((int64)NowMs / 300 % 4)]));
		L.String(Dots, X + W / 2 - L.WidthOf(Dots) / 2, Y + H - 9 - 2, -8355712); // getBottom() - 9 - 2 (LoadingDotsWidget.java:28-29)
	}
	if (!bLoading)
	{
		const FMCStatsLayout G = MCStatsLayoutOf(*this, GuiW, GuiH);
		const int32 RowCount = MCRowCount(*this);
		const int32 ContentH = RowCount * G.EntryH + 4; // contentHeight (AbstractSelectionList.java:194-202)
		const int32 MaxScroll = FMath::Max(0, ContentH - G.ListH); // maxScrollAmount (AbstractScrollArea.java:83-85)
		if (ScrollY < 0) ScrollY = 0;
		if (ScrollY > MaxScroll) ScrollY = MaxScroll; // refreshScrollAmount on resize (AbstractSelectionList.java:190)
		// extractWidgetRenderState (AbstractSelectionList.java:216-223): list background and separators are the empty
		// overrides here (StatsScreen.java:187-192,284-285,345-346,543-547), so scissor + items + scrollbar remain.
		TArray<FMCRichText> LateTip; int32 LateTitle = 0; // tooltips are drawn after the whole list, unclipped (GuiGraphicsExtractor deferred tooltip)
		const bool bMouseInList = My >= G.ListY && My < G.ListY + G.ListH; // containsPointInScissor (AbstractWidget.java)
		L.Clip(0, G.ListY, GuiW, G.ListY + G.ListH); // enableScissor clamped to the screen (AbstractSelectionList.java:245-252)
		int32 Y = G.ListY + 2 - (int32)ScrollY; // getFirstEntryY - (int)scrollAmount (AbstractSelectionList.java:100-105,140)
		int32 Index = 0; // children().indexOf: the header entry is index 0 on the items tab (StatsScreen.java:275,448)
		auto DrawSelection = [&](int32 RowY, int32 RowIndex) // extractItem (AbstractSelectionList.java:357-368): the selected entry
		{                                                     // draws the outline in isFocused() ? -1 : -8355712 (:360-361), a hovered
			if (Tab == 1) return;                             // non-selected entry in -8355712 (:362-363, mouse input).
			const int32 Sel = Tab == 0 ? GeneralSel : MobSel; // entriesCanBeSelected: true for ObjectSelectionList (:160-162, general/mobs),
			const bool bSel = RowIndex == Sel;                // false for ContainerObjectSelectionList (ContainerObjectSelectionList.java:84-87, the items list StatsScreen.java:226)
			const bool bHover = Mx >= G.RowLeft && My >= RowY && Mx < G.RowRight && My < RowY + G.EntryH && My >= G.ListY && My < G.ListY + G.ListH; // hovered = getEntryAtPosition while the list is hovered (:204-213)
			if (!bSel && !bHover) return;
			const int32 Outline = bSel ? (bListFocused ? -1 : -8355712) : -8355712; // extractSelection fills the entry rect with the outline colour (:370-377)
			L.Fill(G.RowLeft, RowY, G.RowRight, RowY + G.EntryH, Outline);
			L.Fill(G.RowLeft + 1, RowY + 1, G.RowRight - 1, RowY + G.EntryH - 1, -16777216);
		};
		if (Tab == 1 && ItemRows.Num() > 0)
		{
			// HeaderEntry.extractContent (StatsScreen.java:377-395): six StatSortButtons at (contentX + getColumnX(col) - 18, contentY + 1)
			if (Y + G.EntryH >= G.ListY && Y <= G.ListY + G.ListH) // extractListItems visibility (AbstractSelectionList.java:349-355)
			{
				const int32 CX = G.RowLeft + 2, CY = Y + 2; // getContentX/getContentY (AbstractSelectionList.java:470-476)
				for (int32 Col = 0; Col < 6; ++Col)
				{
					const int32 BX = CX + 75 + 40 * Col - 18, BY = CY + 1; // getColumnX = 75 + 40 * col (StatsScreen.java:287-289)
					const bool bHl = bMouseInList && Mx >= BX && My >= BY && Mx < BX + 18 && My < BY + 18;
					// StatSortButton (StatsScreen.java:407-427): WidgetSprites(statistics/header, container/slot) (:414;
					// WidgetSprites.java:10-12), base sprite then the column sprite, both 18x18 (:423-426)
					L.Sprite(MCWidgetSprite(true, bHl, TEXT("statistics/header"), TEXT("statistics/header"), TEXT("container/slot"), TEXT("container/slot")), BX, BY, 18, 18);
					L.Sprite(MCColumnSprites[Col], BX, BY, 18, 18);
					// Header tooltip (StatsScreen.java:419 setTooltip(Tooltip.create(getMessage()))
					if (bHl) { LateTip = { MCPlainText(MCLang(MCColumnNames[Col])) }; LateTitle = 0; }
				}
				if (SortColumn >= 0) // sort indicator (StatsScreen.java:390-394): offset = getColumnX(columnIndex) - 36
					L.Sprite(SortOrder == 1 ? TEXT("statistics/sort_up") : TEXT("statistics/sort_down"), CX + 75 + 40 * SortColumn - 36, CY + 1, 18, 18);
			}
			Y += G.EntryH;
			++Index;
			for (const int32 ItemId : ItemOrder)
			{
				if (Y + G.EntryH >= G.ListY && Y <= G.ListY + G.ListH)
				{
					DrawSelection(Y, Index);
					// ItemRow.extractContent (StatsScreen.java:444-470) + ItemRowWidget (:487-497): slot sprite at
					// (contentX, contentY) (:494), item at +1,+1 (ItemDisplayWidget.java:41; offsets 1,1 at StatsScreen.java:489)
					const int32 CX = G.RowLeft + 2, CY = Y + 2;
					L.Sprite(TEXT("container/slot"), CX, CY, 18, 18); // SLOT_SPRITE (StatsScreen.java:53)
					L.Item(ItemId, CX + 1, CY + 1);
					// ItemRowWidget tooltip (StatsScreen.java:489 tooltip = true; ItemDisplayWidget.java:53-56): while the widget
					// rect (position = getContentX/Y, StatsScreen.java:445; 18x18) is hovered, the full item tooltip shows
					// (Screen.getTooltipFromItem Screen.java:260-264 -> MCItemTooltip_Lines), split like Tooltip.createForItem
					// (MCStonecutterScreen.cpp:58-76).
					if (bMouseInList && Mx >= CX && My >= CY && Mx < CX + 18 && My < CY + 18)
					{
						FMCHudState::FSlot TipStack; TipStack.Count = 1; TipStack.ItemId = ItemId; // item.getDefaultInstance() (StatsScreen.java:436)
						const bool bTipAdv = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // Options.advancedItemTooltips (Screen.java:262)
						auto MCItemRegName = [](const TCHAR* Registry, int32 Id) -> FString
						{
							return GMCHud.Chat.Conn ? GMCHud.Chat.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143 (MCHudChat.cpp:1159-1162)
						};
						const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(TipStack, bTipAdv, false, MCItemRegName); // getTooltipFromItem lines
						TArray<FMCRichText> TipLines;
						int32 TipTitleLines = 0;
						for (const FMCRichText& RawLine : RawLines)
						{
							TArray<FMCRichText> TipOut;
							MCGui_SplitLine(RawLine, 170, TipOut); // Tooltip.splitTooltip (Tooltip.java:148-150)
							if (!TipTitleLines) TipTitleLines = TipOut.Num(); // linesBeforeExtraSpace = wrapped title lines (Tooltip.java:81,92-99)
							TipLines.Append(TipOut);
						}
						LateTip = MoveTemp(TipLines); LateTitle = TipTitleLines;
					}
					const int32 Shaded = Index % 2 == 0 ? -1 : -4539718; // StatsScreen.java:458,467,474
					const int32 TY = CY + (G.EntryH - 4) / 2 - 4; // getContentYMiddle() - 9 / 2 (StatsScreen.java:458; AbstractSelectionList.java:478-484)
					// Block column 0: mined only for block items, else NO_VALUE_DISPLAY (StatsScreen.java:450-459,472-475)
					FString Msg;
					const int32* B = MCBlockNameToId().Find(FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[ItemId])));
					Msg = B ? FMCStats::Format(TEXT("__builtin__"), Stats.Get(MCStatMined, *B)) : MCLang(TEXT("stats.none")); // "-" (StatsScreen.java:58,7480); built-in stats use StatFormatter.DEFAULT (StatType.java:45-47), which Format falls back to for ids outside the custom table (MCStats.cpp:136)
					FMCRichText MsgRich = MCPlainText(Msg);
					L.String(MsgRich, CX + 75 - L.WidthOf(MsgRich), TY, Shaded); // getColumnX(0) (StatsScreen.java:458)
					for (int32 Col = 0; Col < 5; ++Col)
					{
						Msg = FMCStats::Format(TEXT("__builtin__"), Stats.Get(MCItemColumnTypes[Col], ItemId)); // stat.format(getValue(stat)) (StatsScreen.java:461-469,473)
						MsgRich = MCPlainText(Msg);
						L.String(MsgRich, CX + 75 + 40 * (Col + 1) - L.WidthOf(MsgRich), TY, Shaded); // getColumnX(col + 1) (StatsScreen.java:465)
					}
				}
				Y += G.EntryH;
				++Index;
			}
		}
		else if (Tab == 0)
		{
			for (const int32 CustomIdx : GeneralRows)
			{
				if (Y + G.EntryH >= G.ListY && Y <= G.ListY + G.ListH)
				{
					DrawSelection(Y, Index);
					// GeneralStatisticsList.Entry.extractContent (StatsScreen.java:207-215)
					const FMCRichText Name = MCPlainText(MCLang(*FString::Printf(TEXT("stat.minecraft.%s"), *GMCStats.Custom[CustomIdx].Id))); // statDisplay (:196-201)
					const FMCRichText Val = MCPlainText(FMCStats::Format(GMCStats.Custom[CustomIdx].Id, Stats.Get(MCStatCustom, CustomIdx))); // getValueText (:203-205)
					const int32 Color = Index % 2 == 0 ? -1 : -4539718; // StatsScreen.java:211
					const int32 TY = Y + 2 + (G.EntryH - 4) / 2 - 4; // getContentYMiddle() - 9 / 2 (StatsScreen.java:209)
					L.String(Name, G.RowLeft + 4, TY, Color); // getContentX() + 2 (StatsScreen.java:212)
					L.String(Val, G.RowRight - 6 - L.WidthOf(Val), TY, Color); // getContentRight() - font.width(msg) - 4 (StatsScreen.java:214; getContentRight = RowLeft + 278)
				}
				Y += G.EntryH;
				++Index;
			}
		}
		else if (Tab == 2)
		{
			for (const int32 EType : MobRows)
			{
				if (Y + G.EntryH >= G.ListY && Y <= G.ListY + G.ListH)
				{
					DrawSelection(Y, Index);
					// MobRow (StatsScreen.java:550-589): texts built in the ctor (:557-576), drawn at :578-583
					const FString MobName = MCLang(*FString::Printf(TEXT("entity.minecraft.%s"), *FString(MCEntityTypes::GEntityTypeIds[EType]))); // type.getDescription() (:558)
					const int32 Kills = Stats.Get(MCStatKilled, EType), KilledBy = Stats.Get(MCStatKilledBy, EType); // (:559,568)
					const FMCRichText KillsText = MCPlainText(Kills == 0
						? MCLangArgs(TEXT("stat_type.minecraft.killed.none"), { MobName }) // (:561)
						: MCLangArgs(TEXT("stat_type.minecraft.killed"), { LexToString(Kills), MobName })); // (:564)
					const FMCRichText KilledByText = MCPlainText(KilledBy == 0
						? MCLangArgs(TEXT("stat_type.minecraft.killed_by.none"), { MobName }) // (:570)
						: MCLangArgs(TEXT("stat_type.minecraft.killed_by"), { MobName, LexToString(KilledBy) })); // (:573)
					L.String(MCPlainText(MobName), G.RowLeft + 4, Y + 3, -1); // getContentX() + 2, getContentY() + 1 (:580)
					L.String(KillsText, G.RowLeft + 14, Y + 13, Kills != 0 ? -4539718 : -8355712); // + 2 + 10, + 2 + 9 (:581)
					L.String(KilledByText, G.RowLeft + 14, Y + 22, KilledBy != 0 ? -4539718 : -8355712); // + 2 + 9 * 2 (:582)
				}
				Y += G.EntryH;
				++Index;
			}
		}
		L.Unclip();
		ON_SCOPE_EXIT { if (LateTip.Num()) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, LateTip, FString(), LateTitle); }; // above everything drawn in this block
		// extractScrollbar (AbstractScrollArea.java:115-134): background then scroller when scrollable; the disabled
		// scroller sprite is null in defaultSettings (:149), so nothing is drawn when the list fits.
		if (MaxScroll > 0)
		{
			// scrollerHeight (AbstractScrollArea.java:99-103, resizingScrollbar true :149)
			const int32 BarH = FMath::Clamp((int32)((float)(G.ListH * G.ListH) / (float)ContentH), 32, FMath::Max(G.ListH - 8, 32));
			const int32 BarX = G.RowRight + 6 + 2; // scrollBarX (AbstractSelectionList.java:292-294; SCROLLBAR_WIDTH 6, AbstractScrollArea.java:12)
			// scrollBarY (AbstractScrollArea.java:109-113): (int)scrollAmount * (height - scrollerHeight) / maxScrollAmount + Y, int division
			const int32 BarY = FMath::Max(G.ListY, (int32)ScrollY * (G.ListH - BarH) / MaxScroll + G.ListY);
			L.Sprite(TEXT("widget/scroller_background"), BarX, G.ListY, 6, G.ListH); // AbstractScrollArea.java:136-139
			L.Sprite(TEXT("widget/scroller"), BarX, BarY, 6, BarH); // AbstractScrollArea.java:129
		}
	}
	// Done button (StatsScreen.java:85): Button.builder(GUI_DONE, onClose).width(200), centred in the 33-high footer
	// (HeaderAndFooterLayout.java:34,111-114; FrameLayout.java:113-115; DEFAULT_HEIGHT 20, MCWidgets.h:35)
	FMCButton Done;
	Done.X = (int32)(0.5 * (GuiW - 200));
	Done.Y = GuiH - 33 + (int32)(0.5 * (33 - 20));
	Done.W = 200;
	Done.H = 20;
	Done.Text = MCPlainText(MCLang(TEXT("gui.done"))); // CommonComponents.GUI_DONE (MCLang.generated.h:4345)
	Done.Draw(L, Mx, My, NowMs);
	// footer separator last (StatsScreen.java:152)
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, GuiH - 33, 0, 0, GuiW, 2, 32, 2);
}

bool FMCStatsScreen::Click(double Mx, double My)
{
	const int32 GuiW = LastGuiW, GuiH = LastGuiH; // the card API passes no size; Draw remembers it
	// Tab bar buttons: selectTab (StatsScreen.java:93,113; MenuTabBar.java:49-61 geometry)
	const int32 TabsWidth = FMath::Min(400, GuiW) - 28;
	const int32 TabWidth = MCRoundToward2(TabsWidth / 3);
	const int32 LayoutX = MCRoundToward2((GuiW - TabsWidth) / 2);
	for (int32 I = 0; I < 3; ++I)
	{
		const int32 X = LayoutX + I * TabWidth;
		if (Mx >= X && My >= 0 && Mx < X + TabWidth && My < 24) { bListFocused = false; if (I == 0 || (!bLoading && (I == 1 ? ItemRows.Num() : MobRows.Num()) > 0)) { if (Tab != I) MCUi_Mark(); Tab = I; } return true; } // setCurrentTab clicks on a change (TabManager.java:46-62); // the tab button takes the focus back from the list (ContainerEventHandler.java:47-48); an inactive tab button takes no click (:119-129)
	}
	if (!bLoading)
	{
		const FMCStatsLayout G = MCStatsLayoutOf(*this, GuiW, GuiH);
		// Header sort buttons (StatsScreen.java:377-389,410-420): header at the first row slot, onClick sortByColumn(getColumn(col))
		if (Tab == 1 && ItemRows.Num() > 0)
		{
			const int32 CX = G.RowLeft + 2, CY = G.ListY + 2 - (int32)ScrollY + 2;
			for (int32 Col = 0; Col < 6; ++Col)
			{
				const int32 BX = CX + 75 + 40 * Col - 18, BY = CY + 1;
				if (Mx >= BX && My >= BY && Mx < BX + 18 && My < BY + 18) { MCUi_Mark(); MCSortByColumn(*this, Col); return true; }
			}
		}
		// Row click selects the entry: Entry.mouseClicked returns isLeftMouse and consumes it (ObjectSelectionList.java:65-67),
		// the container then focuses the entry (ContainerEventHandler.java:46-51; shouldTakeFocusAfterInteraction true,
		// GuiEventListener.java:62-64) and AbstractSelectionList.setFocused selects it (:308-313 -> setSelected :49-58).
		if (Tab != 1) // entriesCanBeSelected (AbstractSelectionList.java:160-162): false for the items list (ContainerObjectSelectionList.java:84-87)
		{
			const int32 RowTop0 = G.ListY + 2 - (int32)ScrollY; // getFirstEntryY - (int)scrollAmount (AbstractSelectionList.java:100-105,140)
			const int32 RowN = Tab == 0 ? GeneralRows.Num() : MobRows.Num();
			for (int32 R = 0; R < RowN; ++R)
			{
				const int32 RY = RowTop0 + R * G.EntryH; // entry rect: x getRowLeft, width 280 (AbstractSelectionList.java:143-146,379-381)
				if (Mx >= G.RowLeft && My >= RY && Mx < G.RowRight && My < RY + G.EntryH)
				{
					if (Tab == 0) GeneralSel = R; else MobSel = R;
					bListFocused = true;
					return true;
				}
			}
		}
		// Scrollbar press starts the drag (AbstractScrollArea.java:70-77 updateScrolling/isOverScrollbar)
		const int32 MaxScroll = FMath::Max(0, MCRowCount(*this) * G.EntryH + 4 - G.ListH);
		if (MaxScroll > 0)
		{
			const int32 BarX = G.RowRight + 6 + 2;
			if (Mx >= BarX && Mx <= BarX + 6 && My >= G.ListY && My < G.ListY + G.ListH)
			{
				bScrolling = true;
				DragPrevY = My;
				return true;
			}
		}
	}
	// Done button (StatsScreen.java:85 -> onClose :162-164); same rectangle as FMCButton::Hit (MCWidgets.h:41)
	const int32 BX = (int32)(0.5 * (GuiW - 200)), BY = GuiH - 33 + (int32)(0.5 * (33 - 20));
	if (Mx >= BX && My >= BY && Mx < BX + 200 && My < BY + 20) { MCUi_Mark(); bClosed = true; return true; }
	return false;
}

void FMCStatsScreen::Scroll(double Amount)
{
	// AbstractScrollArea.mouseScrolled (AbstractScrollArea.java:28-35): setScrollAmount(scrollAmount - scrollY * scrollRate),
	// clamped to [0, maxScrollAmount] (AbstractScrollArea.java:66-68)
	const FMCStatsLayout G = MCStatsLayoutOf(*this, LastGuiW, LastGuiH);
	if (!MCGui_MouseIn(0, G.ListY, LastGuiW, G.ListY + G.ListH)) return; // the wheel turns the list only while the mouse is over it
	const int32 MaxScroll = FMath::Max(0, MCRowCount(*this) * G.EntryH + 4 - G.ListH); // contentHeight + 4 (AbstractSelectionList.java:194-202)
	ScrollY = FMath::Clamp(ScrollY - Amount * G.Rate, 0.0, (double)MaxScroll);
}

void FMCStatsScreen::Drag(double My)
{
	// AbstractScrollArea.mouseDragged while scrolling (AbstractScrollArea.java:38-55); dy = My - last event y
	if (!bScrolling) return;
	const double DY = My - DragPrevY;
	DragPrevY = My;
	const FMCStatsLayout G = MCStatsLayoutOf(*this, LastGuiW, LastGuiH);
	const int32 MaxScroll = FMath::Max(0, MCRowCount(*this) * G.EntryH + 4 - G.ListH);
	if (My < G.ListY) ScrollY = 0; // event.y() < getY() (:40-41)
	else if (My > G.ListY + G.ListH) ScrollY = MaxScroll; // event.y() > getBottom() (:42-43)
	else
	{
		// (:44-48): yDragScale = max(1, maxScrollAmount) / max(1, height - scrollerHeight), int division
		const int32 BarH = FMath::Clamp((int32)((float)(G.ListH * G.ListH) / (float)(MCRowCount(*this) * G.EntryH + 4)), 32, FMath::Max(G.ListH - 8, 32));
		const double YDragScale = FMath::Max(1, MaxScroll) / (double)FMath::Max(1, G.ListH - BarH);
		ScrollY = FMath::Clamp(ScrollY + DY * YDragScale, 0.0, (double)MaxScroll); // setScrollAmount clamp (AbstractScrollArea.java:66-68)
	}
}