// MCSocialScreen.cpp — Q143: social interactions screen. Citations in the header; extra here:
// ChatFormatting.GRAY 0xAAAAAA -> ARGB -5592406; SKIN_SHADE ARGB.color(190,0,0,0) = 0xBE000000 = -1107296256 (PE:18).
#include "Gui/MCSocialScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_MouseIn
#include "Gui/MCWidgets.h"
#include "Gui/MCTooltip.h" // MCLang
#include "Gui/MCHud.h"     // GMCHud.Tab, the tab list store
#include "Gui/MCReportScreens.h" // the report screens, drawn and driven in place of this one

// isValidPlayerName (SIPL:203-213): blank = invalid; else the first codepoint must be '_', a-z, A-Z or 0-9.
static bool MCSocialIsValidName(const FString& Name)
{
	if (Name.TrimStartAndEnd().IsEmpty()) return false; // :204-206 isBlank
	const TCHAR C = Name[0];
	return C == TEXT('_') || (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('0') && C <= TEXT('9')); // :208-212
}

// The row list (SIPL:46-153 updatePlayerList .. updateFiltersAndScroll): the online players of the page minus the local player; the ALL page also
// has the players who are gone but were seen in this connection (addSeenPlayers), wrote a signed message (updatePlayersFromChatLog) or left while the
// page is open (onRemovePlayer keeps their entry). Sorted by the comparator (SIPL:39): prioritySortOrder (a draft report first, version 2 ids last),
// valid names first, then the order comparator - PRESENCE (online first) then ALPHABETICAL (FLO:29), String.CASE_INSENSITIVE_ORDER (FE:28-30).
struct FMCSocialRow { FGuid Id; FString Name; bool bHat = true, bRemoved = false; };
static TArray<FMCSocialRow> MCSocialAllRows(const FMCSocialScreen& S) // before the search filter
{
	TArray<FMCSocialRow> Out; TSet<FGuid> Have;
	const auto Add = [&](const FGuid& Id, const FString& Name, bool bHat, bool bRemoved) { if ((S.LocalId.IsValid() && Id == S.LocalId) || Have.Contains(Id)) return; Have.Add(Id); Out.Add({ Id, Name, bHat, bRemoved }); }; // SIPL:61 !isLocalPlayer
	for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries)
	{
		if (S.Page == FMCSocialScreen::PAGE_MUTED && !S.Hidden.Contains(E.Id)) continue; // SIS:257-259 hidden players only
		if (S.Page == FMCSocialScreen::PAGE_BLOCKED && !S.Blocked.Contains(E.Id)) continue; // SIS:262-263 isBlocked filter
		Add(E.Id, E.Name, E.bShowHat, false);
	}
	if (S.Page != FMCSocialScreen::PAGE_ALL) return Out; // addOfflineEntries
	for (const TPair<FGuid, FMCTabList::FEntry>& P : GMCHud.Tab.Seen) Add(P.Key, P.Value.Name, P.Value.bShowHat, true);
	const FMCChatLog& Log = MCReport_Context().Log; for (int32 i = Log.End(); i >= Log.Start(); --i) if (const FMCLoggedMessage* M = Log.Lookup(i); M && M->bPlayer && M->Sig.Num()) Add(M->Sender, M->Name, true, true); // collectProfilesFromChatLog
	for (const TPair<FGuid, FString>& P : S.Shown) Add(P.Key, P.Value, true, true);
	return Out;
}
static TArray<FMCSocialRow> MCSocialRows(const FMCSocialScreen& S)
{
	TArray<FMCSocialRow> Out = MCSocialAllRows(S); Out.RemoveAll([&S](const FMCSocialRow& R) { return !S.MatchesFilter(R.Name); }); // FLF:29-33 filter removes non-matching entries
	const auto Order = [](const FGuid& Id) { return MCReport_Context().HasDraftFor(Id) ? 0 : ((Id.B >> 12) & 15) == 2 ? 2 : 1; }; // PlayerEntry.prioritySortOrder
	Out.StableSort([&](const FMCSocialRow& A, const FMCSocialRow& B)
	{
		if (const int32 OA = Order(A.Id), OB = Order(B.Id); OA != OB) return OA < OB;
		const bool bVA = MCSocialIsValidName(A.Name), bVB = MCSocialIsValidName(B.Name);
		if (bVA != bVB) return bVA; // valid names first (SIPL:39)
		if (S.SortBy == 0 && A.bRemoved != B.bRemoved) return B.bRemoved; // PRESENCE
		return MCJava_CompareIgnoreCase(A.Name, B.Name) < 0; // alphabetical, case-insensitive (FLO:29-30, FE:28-30)
	});
	return Out;
}

// Open (SIS:82-90 added -> refreshLists on a fresh screen; init state SIS:56,115,133-135).
void FMCSocialScreen::Open()
{
	bOpen = true;
	Page = PAGE_ALL;          // page = ALL (:56); tabManager.setCurrentTab(allTab) (:115)
	FocusedId.Invalidate();   // a fresh screen has no focused widget (AbstractWidget focus starts null)
	Search.Value.Reset();     // a fresh EditBox (:133)
	Search.Cursor = Search.Highlight = Search.DisplayPos = 0;
	Search.bFocused = false;
	UpdateFilter();
	Shown.Reset();
	ScrollAmount = 0;
	bScrolling = false;
	RowCount = 0;
	Options.bOpen = false;    // a new SocialInteractionsScreen: the player options that a sent report closed (setScreen(null)) must not come back
	Options.Owner = this; // the player options screen reads the hidden/blocked sets and closes through OnClose; lastScreen = this screen (POS:62)
	// Wrap OnClose so ESC while the player options screen is open goes back to it first (POS:311-313 onClose -> setScreen(lastScreen)).
	// The only caller (MCGameScreens.cpp:89-90) assigns OnClose right before Open, so the wrapper always captures the raw close.
	TFunction<void()> PrevOnClose = OnClose;
	OnClose = [this, PrevOnClose]()
	{
		if (GMCReportUi.IsOpen()) { GMCReportUi.Escape(); return; } // a report screen is the open screen: Escape is its own
		if (Options.bOpen) { Options.Key(41, false, false); return; } // the question before a friend is removed closes first, then the page (Gui/MCPlayerOptionsScreen.cpp of agent "menus")
		if (PrevOnClose) PrevOnClose();
		else bOpen = false; // no onClose was assigned: fall back to this screen's own close flag
	};
}

void FMCSocialScreen::UpdateFilter()
{
	Filter = Search.Value.TrimStartAndEnd().ToLower(); // SIS:134 value.trim() -> FLF:20 toLowerCase(Locale.ROOT)
}

int32 FMCSocialScreen::ScrollerHeight() const
{
	// resizingScrollbar true (AbstractScrollArea.java:99-103,149): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)); (int) truncates.
	if (ListH() <= 0) return 32;
	return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)FMath::Max(1, ContentRows())), 32, FMath::Max(ListH() - 8, 32));
}

int32 FMCSocialScreen::ScrollBarY() const
{
	// scrollBarY (AbstractScrollArea.java:109-113): getY() when not scrollable, else max(getY(), (int)(scrollAmount * (height - scrollerHeight) / maxScrollAmount) + getY()).
	if (MaxScroll() == 0) return ListTop();
	return FMath::Max(ListTop(), (int32)(ScrollAmount * (double)(ListH() - ScrollerHeight()) / (double)MaxScroll()) + ListTop());
}

void FMCSocialScreen::SetScrollAmount(double NewAmount)
{
	ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); // clampScrollAmount (AbstractScrollArea.java:66-68)
}

void FMCSocialScreen::Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs)
{
	GuiW = ScreenW;
	GuiH = ScreenH;
	if (GMCReportUi.IsOpen()) { GMCReportUi.Draw(L, ScreenW, ScreenH, Mx, My, NowMs); return; } // opened from the player options, or a draft question of the pause menu
	if (Options.bOpen) { Options.Draw(L, ScreenW, ScreenH, Mx, My, NowMs); return; } // the player options screen is its own screen in Java: it replaces the list entirely (POS:311-313)
	const int32 CX = ContentX(), TY = TabY(), TH = TabH();
	const TArray<FMCSocialRow> Rows = MCSocialRows(*this);
	RowCount = Rows.Num(); SetScrollAmount(ScrollAmount); // refreshScrollAmount
	for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) if (!Shown.Contains(E.Id)) Shown.Add(E.Id, E.Name); // who leaves from now on stays in the list
	// Source count before the search filter: the page's entries minus the local player (SIPL:46-69), which decides
	// which empty text shows — an empty source shows the page text (SIPL:141-144, PIT:101-112), a source emptied by
	// the filter shows EMPTY_SEARCH (SIPL:145-151, PIT:57-59).
	const int32 SourceCount = MCSocialAllRows(*this).Num();

	// Background sprite (SIS:183-190): friends/background at contentLayout (CX, 47, 220, tabH) minus the
	// border 8 (SIS:46 BG_BORDER_WIDTH), +16 wide and +16+1 high.
	L.Sprite(TEXT("friends/background"), CX - 8, TY - 8, 220 + 16, TH + 16 + 1);
	// Tab background (PIT:115-124): friends/background_light over the header frame, width x height - 2 (32 - 2 = 30).
	L.Sprite(TEXT("friends/background_light"), CX, TY, 220, 30);

	// Title (SIS:37, 280-294): StringWidget centred in the 21px header (HeaderAndFooterLayout.java:33 align 0.5/0.5),
	// height 9 (StringWidget.java:15); title.full with the server name when there is one (SIS:282-287), else TITLE (SIS:289).
	FString TitleStr;
	if (ServerName.IsEmpty()) TitleStr = MCLang(TEXT("gui.player_interactions.title"));
	else { const FString F = MCLang(TEXT("gui.player_interactions.title.full")); TitleStr = F.Replace(TEXT("%s"), *ServerName); } // the translation carries the %s (SIS:282-287)
	L.Centered(MCPlainText(TitleStr), GuiW / 2, (21 - 9) / 2, -1);

	// Tab bar (SIS:106-113): ALL 74 wide (TAB_BUTTON_WIDTH_2, SIS:49), muted/blocked 73 (SIS:48), height 20 (SIS:50), at NavY.
	static const int32 TabW[3] = { 74, 73, 73 };
	int32 Tx = CX;
	for (int32 T = 0; T < 3; ++T)
	{
		const bool bSel = Page == T;
		const bool bHov = Mx >= Tx && My >= NavY() && Mx < Tx + TabW[T] && My < NavY() + 20;
		// Sprite state (FOTB:16-21,34): WidgetSprites.get(selected, highlighted).
		const TCHAR* Spr = bSel ? (bHov ? TEXT("friends/tab_focused") : TEXT("friends/tab_selected"))
		                        : (bHov ? TEXT("friends/tab_highlighted") : TEXT("friends/tab"));
		L.Sprite(Spr, Tx, NavY(), TabW[T], 20);
		// Labels (SIS:39-40,107): ALL carries the count (SIS:296-299 tab_all with countAllPlayersExceptMe,
		// SIPL:159-166 = online + seen + chat log minus me).
		FMCRichText Label;
		if (T == 0)
		{
			TSet<FGuid> All; for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) All.Add(E.Id); for (const TPair<FGuid, FMCTabList::FEntry>& P : GMCHud.Tab.Seen) All.Add(P.Key);
			const FMCChatLog& Log = MCReport_Context().Log; for (int32 i = Log.End(); i >= Log.Start(); --i) if (const FMCLoggedMessage* M = Log.Lookup(i); M && M->bPlayer && M->Sig.Num()) All.Add(M->Sender);
			All.Remove(LocalId); const int32 Count = All.Num(); // SIPL:159-166 countAllPlayersExceptMe
			const FString TabAll = MCLang(TEXT("gui.player_interactions.tab_all"));
			Label = MCPlainText(TabAll.Replace(TEXT("%s"), *FString::FromInt(Count))); // SIS:296-299, the translation carries the %s
		}
		else Label = MCPlainText(MCLang(T == 1 ? TEXT("gui.player_interactions.tab_muted") : TEXT("gui.player_interactions.tab_blocked"))); // SIS:39-40
		// Render order (FOTB:34-42): sprite, underline when selected, then the label.
		if (bSel) // renderFocusUnderline (FOTB:53-58): width min(font.width, w - 4), centred, y + h - 2, 1 high; colour active ? -1 : -6250336 (FOTB:36), the tabs are active.
		{
			const int32 UW = FMath::Min(L.WidthOf(Label), TabW[T] - 4);
			const int32 UL = Tx + (TabW[T] - UW) / 2;
			L.Fill(UL, NavY() + 18, UL + UW, NavY() + 19, -1);
		}
		// renderLabel (FOTB:45-51): scrolling, centred, left x+1, top y + (selected ? 0 : 1), right x+w-1, bottom y+h.
		MCScrollingLabel(L, Label, Tx + TabW[T] / 2, Tx + 1, Tx + TabW[T] - 1, NavY() + (bSel ? 0 : 1), NavY() + 20, NowMs);
		Tx += TabW[T];
	}

	// Header widgets (SIS:126-140): centred row of sort button (20x20, SIS:130) + spacing 3 (SIS:51,136) + search box;
	// total 208 in the 220 frame -> x starts at CX + 6, paddingVertical 5 (PIT:48).
	const int32 SortX = CX + 6, SortY = TY + 5;
	L.Sprite(TEXT("widget/button"), SortX, SortY, 20, 20); // cycle button body (AbstractButton sprite)
	// SpriteIconCycleButton sprite (SIS:129, FLO:39): friends/sort_presence / friends/sort_alphabetical at 16, centred in the 20 button.
	L.Sprite(SortBy == 0 ? TEXT("friends/sort_presence") : TEXT("friends/sort_alphabetical"), SortX + 2, SortY + 2, 16, 16);
	// Search box (SIS:133-135): width getListContentWidth() - 20 - 3 = 185, height 20, hint SEARCH.
	Search.X = SortX + 20 + 3;
	Search.Y = SortY;
	Search.W = 185;
	Search.H = 20;
	Search.Hint = MCLang(TEXT("gui.player_interactions.search"));
	Search.Draw(L, NowMs);
	// Separator (PIT:49): friends/list_separator_top, width x 2 under the widgets (AFT:25,30).
	L.Sprite(TEXT("friends/list_separator_top"), CX, TY + 30, 220, 2);

	// Rows, clipped to the scrollable area (ScrollableLayout, AFT:46-49,56-60).
	L.Clip(CX, ListTop(), CX + 220, ListTop() + ListH());
	int32 FaceTipX = 0, FaceTipY = -1; // hovered profile button rect for the tooltip below the loop (-1 = none)
	for (int32 R = 0; R < Rows.Num(); ++R)
	{
		const FMCSocialRow& E = Rows[R];
		const int32 RX = CX + 6, RY = RowTop(R); // rows centred in the tab: (220 - 208) / 2 = 6 (AFT:43, SIS:146-148)
		// Face widget (AFECW:37): PlayerFaceWidget(24, 1) = 26x26, vertically centred in the 29-high row (AFECW:108).
		L.Fill(RX, RY + 1, RX + 26, RY + 27, -16777216); // black border fill (PFW:22)
		// Face 24x24 from the 64x64 skin: head u8 v8, hat u40 v8 (PFE:12-21,37-53); texture ids as MCTabList.cpp:336-338.
		L.Texture(FString::Printf(TEXT("head:%s"), *E.Id.ToString()), RX + 1, RY + 2, 8, 8, 24, 24, 64, 64, -1);
		if (E.bHat) L.Texture(FString::Printf(TEXT("hat:%s"), *E.Id.ToString()), RX + 1, RY + 2, 40, 8, 24, 24, 64, 64, -1); // PFE:50-52 hat drawn by default (PFW passes the profile)
		if (E.bRemoved) L.Fill(RX + 1, RY + 2, RX + 25, RY + 26, -1107296256); // SKIN_SHADE (PE:58-66)
		// Name (AFECW:38,102-104): x = face widget right + 5, y = row y + (29 - 20) / 2 + 1 = +5 (FE:103-105 profile info height 20); white StringWidget (alpha 1, PFW:39).
		L.String(MCPlainText(E.Name), RX + 31, RY + 5, -1);
		// Row hover (FE:113-116): the dark fill over the 24x24 profile button and its sprite, drawn only while the row is hovered.
		const bool bRowHov = Mx >= RX && My >= RY && Mx < RX + 208 && My < RY + 29;
		const bool bFaceHov = bRowHov && Mx >= RX + 1 && My >= RY + 2 && Mx < RX + 25 && My < RY + 26; // the profile button rect (FE:110-112: face widget + 1)
		if (bRowHov)
		{
			L.Fill(RX + 1, RY + 2, RX + 25, RY + 26, -1601138544); // isHighlighted fill (FE:114)
			L.Sprite(bFaceHov ? TEXT("friends/profile_highlighted") : TEXT("friends/profile"), RX + 1, RY + 2, 24, 24); // PROFILE_SPRITE (FE:23-25), highlighted when the mouse is on the button (FE:115)
			if (bFaceHov) { FaceTipX = RX + 1; FaceTipY = RY + 2; } // the tooltip goes to the TOOLTIP stratum after the unclip (MCWidgets.h:55)
		}
		// Status line (FE:118-122): x = face widget right + 5, y = name bottom + 2 = RY + 5 + 9 + 2 = RY + 16; green -16711936 (PSW:58).
		// A player who is gone is OFFLINE (PE setRemoved -> applyPresence); the muted/blocked visibility wraps it (PSW:61-66, as MCPlayerOptionsScreen.cpp:46-48).
		FString RowStatus = MCLang(E.bRemoved ? TEXT("gui.friends.presence.status.offline") : TEXT("gui.friends.presence.status.online"));
		if (Hidden.Contains(E.Id)) RowStatus = MCLang(TEXT("gui.player_options.status.muted")).Replace(TEXT("%s"), *RowStatus); // PSW:64
		else if (Blocked.Contains(E.Id)) RowStatus = MCLang(TEXT("gui.player_options.status.blocked")).Replace(TEXT("%s"), *RowStatus); // PSW:65
		L.String(MCPlainText(RowStatus), RX + 31, RY + 16, E.bRemoved ? -6250336 : -16711936);
		// Outline (FE:123-127): outline(x - 1, y, w + 1, h - 1); the focused row's profile button draws ARGB.white(alpha) = -1, else the hovered row grey -8355712 (0xFF808080).
		const int32 OutlineCol = FocusedId.IsValid() && FocusedId == E.Id ? -1 : (bRowHov ? -8355712 : 0);
		if (OutlineCol != 0)
		{
			L.Fill(RX - 1, RY, RX + 208, RY + 1, OutlineCol);
			L.Fill(RX - 1, RY + 27, RX + 208, RY + 28, OutlineCol);
			L.Fill(RX - 1, RY, RX, RY + 28, OutlineCol);
			L.Fill(RX + 207, RY, RX + 208, RY + 28, OutlineCol);
		}
	}
	// Manage-account footer (PIT:66-68, 27-30): shown under the rows when the BLOCKED page is not filtered;
	// paddingTop 6 (AFT:107), grey, the link arg substituted (PIT:23-26).
	if (Page == PAGE_BLOCKED && RowCount > 0 && Filter.IsEmpty()) // filterEmpty = FriendsListFilter.isEmpty (SIPL:150, FLF:14-16)
	{
		const FString FooterKey = MCLang(TEXT("gui.player_interactions.manage_account_footer"));
		const FString FooterStr = FooterKey.Replace(TEXT("%s"), *MCLang(TEXT("gui.player_interactions.empty_blocked.link"))); // PIT:27-30 link arg substituted into the %s
		L.Centered(MCPlainText(FooterStr), CX + 110, ListTop() + 3 + RowCount * 29 + 6 - (int32)ScrollAmount, -5592406);
	}
	L.Unclip();

	// Profile button tooltip (FE:26,43 PLAYER_OPTIONS_TOOLTIP): the TOOLTIP stratum draws over every widget, so this goes
	// after the unclip like the sort tooltip (:255).
	if (FaceTipY >= 0)
	{
		FMCButton FaceTip;
		FaceTip.X = FaceTipX; FaceTip.Y = FaceTipY; FaceTip.W = 24; FaceTip.H = 24; // the profile button rect (FE:110-112)
		FaceTip.Id = 91532; // unique for this holder (the sort button uses 91531, :258)
		FaceTip.TooltipKey = TEXT("gui.friends.player_options"); // FE:26
		MCWidgetTooltip(L, FaceTip, Mx, My, NowMs, GuiW, GuiH);
	}

	// Empty texts (PIT:20-26, 57-59, 80-112): grey, centred in the scrollable area (PIT:92-99 showCenteredContent).
	// Source empty -> the page text (SIPL:141-144); source non-empty but filtered to zero -> EMPTY_SEARCH (PIT:57-59).
	if (RowCount == 0)
	{
		FString EmptyKey;
		if (SourceCount > 0) EmptyKey = TEXT("gui.player_interactions.search.no_results");    // SIPL:145-151 -> PIT:58-59
		else if (Page == PAGE_MUTED) EmptyKey = TEXT("gui.player_interactions.empty_muted");   // SIPL:141-144 -> PIT:106-107
		else if (Page == PAGE_BLOCKED) EmptyKey = TEXT("gui.player_interactions.empty_blocked"); // PIT:109-110
		else EmptyKey = TEXT("gui.player_interactions.empty");                                  // PIT:103-104
		FString EmptyStr = MCLang(*EmptyKey); // MCLang takes const TCHAR*
		if (EmptyStr.Contains(TEXT("%s"))) EmptyStr = EmptyStr.Replace(TEXT("%s"), *MCLang(TEXT("gui.player_interactions.empty_blocked.link"))); // PIT:23-26 link arg substituted into the %s
		L.Centered(MCPlainText(EmptyStr), CX + 110, ListTop() + (ListH() - 9) / 2, -5592406); // ChatFormatting.GRAY 0xFFAAAAAA
	}

	// Scroll bar (ScrollableLayout scrollbarSpacing 0, PIT:47; width 6, AbstractScrollArea.java:149).
	if (MaxScroll() > 0)
	{
		const int32 SBX = CX + 220 - 6;
		L.Sprite(TEXT("widget/scroller_background"), SBX, ListTop(), 6, ListH()); // extractBackground (AbstractScrollArea.java:136-140)
		L.Sprite(TEXT("widget/scroller"), SBX, ScrollBarY(), 6, ScrollerHeight());
	}

	// Sort button tooltip (SIPL:127-132 .withTooltip(); ACB:178-180 Tooltip.create(valueStringifier.apply(value)) with
	// valueStringifier = SortBy::getTranslation (FLO:38 "gui.friends.sort." + name, :42-44): the CURRENT sort order.
	// TOOLTIP stratum draws over every widget (MCWidgets.h:55), so this goes last. Id 91531 is unique for the holder state (MCWidgets.cpp:89,94).
	FMCButton SortTip;
	SortTip.X = SortX; SortTip.Y = SortY; SortTip.W = 20; SortTip.H = 20; // the button rect (SIS:130 size(20, 20))
	SortTip.Id = 91531;
	SortTip.TooltipKey = SortBy == 0 ? TEXT("gui.friends.sort.presence") : TEXT("gui.friends.sort.alphabetical"); // FLO:29-30,38
	MCWidgetTooltip(L, SortTip, Mx, My, NowMs, GuiW, GuiH);
}

bool FMCSocialScreen::Click(double Mx, double My, int32 Button)
{
	if (GMCReportUi.Watch()) return GMCReportUi.Click(Mx, My, Button);
	if (Options.bOpen) return Options.Click(Mx, My, Button); // the player options screen takes the clicks; it is its own screen in Java (POS:311-313)
	const int32 CX = ContentX(), TY = TabY(), TH = TabH();
	// Tab buttons (SIS:106-113): click selects the tab, selectTab sets the page and shows it (SIS:196-207).
	static const int32 TabW[3] = { 74, 73, 73 };
	int32 Tx = CX;
	for (int32 T = 0; T < 3; ++T)
	{
		if (Mx >= Tx && My >= NavY() && Mx < Tx + TabW[T] && My < NavY() + 20)
		{
			if (Page != T) MCUi_Mark(); // TabManager.java:46-62
			Page = T;
			Shown.Reset(); SetScrollAmount(0); // showPage builds the list anew; each tab owns its scrollable layout (AFT:46-49), a new tab starts at the top
			return true;
		}
		Tx += TabW[T];
	}
	// Sort cycle button (SIS:127-132): withValues(SortBy.values()) cycles PRESENCE -> ALPHABETICAL.
	const int32 SortX = CX + 6, SortY = TY + 5;
	if (Mx >= SortX && My >= SortY && Mx < SortX + 20 && My < SortY + 20)
	{
		MCUi_Mark(); SortBy = (SortBy + 1) % 2;
		return true;
	}
	// Search box (EditBox.java:406-413 onClick): focus + cursor move; a click elsewhere drops the focus.
	if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H)
	{
		Search.bFocused = true;
		Search.bCanChangeValue = true; // :407 setCanChangeValue(true)
		Search.Click(Mx, false);
		return true;
	}
	Search.bFocused = false;
	// Scroll bar grab (AbstractScrollArea.java:70-77): only while scrollable.
	bScrolling = MaxScroll() > 0 && Mx >= CX + 214 && Mx <= CX + 220 && My >= ListTop() && My < ListTop() + ListH();
	// Rows (FE:77-86 mouseClicked): super takes the click on the children — only the 24x24 profile button (FE:110-112)
	// opens the player options (FE:40-42 onClick, PE:36-41); a left click elsewhere on the row just focuses the row's
	// profile button (:80-82), which draws the white outline (FE:123-124).
	const TArray<FMCSocialRow> Rows = MCSocialRows(*this);
	if (Button == 0)
	{
		if (My >= ListTop() && My < ListTop() + ListH()) for (int32 R = 0; R < Rows.Num(); ++R) // a row that is scrolled out of the list takes no clicks
		{
			const FMCSocialRow& E = Rows[R];
			const int32 RX = CX + 6, RY = RowTop(R);
			if (Mx < RX || My < RY || Mx >= RX + 208 || My >= RY + 29) continue; // row rectangle (AFECW:33)
			if (Mx >= RX + 1 && My >= RY + 2 && Mx < RX + 25 && My < RY + 26)
			{
				FocusedId = E.Id; // the clicked button holds the focus (FE:80-82)
				MCUi_Mark(); Options.Open(E.Id, E.Name); // the profile button opens the player options screen (FE:40-42, PE:36-41); lastScreen = this screen (POS:62)
				if (OnOptions) OnOptions(E.Id);
				return true;
			}
			FocusedId = E.Id; // left mouse on the rest of the row: setFocused(profileButton) (FE:80-82)
			return true;
		}
	}
	// Left click outside the content rect expanded by 8 in all directions closes to the background screen (SIS:219-223).
	if (Button == 0)
	{
		const int32 X0 = CX - 8, Y0 = TY - 8, X1 = CX + 220 + 8, Y1 = TY + TH + 8;
		if (Mx < X0 || My < Y0 || Mx >= X1 || My >= Y1)
		{
			if (OnClose) OnClose();
			return true;
		}
	}
	return false;
}

void FMCSocialScreen::Wheel(double ScrollY)
{
	if (GMCReportUi.Watch()) { GMCReportUi.Wheel(ScrollY); return; }
	if (Options.bOpen) return; // the player options screen has no scrollable content (POS: no ScrollableLayout); the wheel is handled
	// mouseScrolled (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate; the rate is 10
	// (ScrollableLayout.java:34 defaultSettings(10)), the scrollable() gate is maxScrollAmount > 0 (AbstractScrollArea.java:87-89).
	if (MaxScroll() > 0 && MCGui_MouseIn(ContentX(), ListTop(), ContentX() + 220, ListTop() + ListH())) SetScrollAmount(ScrollAmount - ScrollY * 10.0); // over the container
}

void FMCSocialScreen::Drag(int32 Mx, int32 My, double dY)
{
	// mouseDragged while the bar is grabbed (AbstractScrollArea.java:38-55).
	if (GMCReportUi.Watch()) { GMCReportUi.Drag(Mx, My, dY); return; }
	if (Options.bOpen) return; // the player options screen has no scroll bar (POS: no ScrollableLayout)
	if (!bScrolling) return;
	if (My < ListTop()) SetScrollAmount(0.0);                            // event.y() < getY() (:40-41)
	else if (My >= ListTop() + ListH()) SetScrollAmount((double)MaxScroll()); // event.y() > getBottom() (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll());          // Math.max(1, maxScrollAmount) (:45)
		const double YDragScale = Max / (double)FMath::Max(1, ListH() - ScrollerHeight()); // max / Math.max(1, height - barHeight) (:46-47)
		SetScrollAmount(ScrollAmount + dY * YDragScale);                // (:48)
	}
}

bool FMCSocialScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	// keyPressed (SIS:230-237), in the Java order: the other-players key closes the screen while the input is not
	// captured (:231-233, isInputCaptured = a widget holds the focus); then the tab bar (:235, TabNavigationBar.java:228-238:
	// Ctrl+digits jump to that tab :229-234, Tab cycles the focus :248-251); then super.keyPressed (:235) -> the search box.
	if (GMCReportUi.Watch()) return GMCReportUi.Key(Vk, bShift, bCtrl);
	if (Options.bOpen) return Options.Key(Vk, bShift, bCtrl); // the player options screen is its own screen: its keys are handled, none of them act (Screen.java:134-165, no focused widget)
	if (!Search.bFocused && (Vk == 80 || Vk == 19)) // keyOtherPlayers defaults to P: Windows VK_P 80, vanilla keycode 19 (Options.java:676, InputConstants.java:53 KEY_P)
	{
		if (OnClose) OnClose(); // onClose -> setScreen(backgroundScreen) (SIS:232, 240-242)
		return true;
	}
	if (bCtrl && Vk >= 48 && Vk <= 57) // digits: InputConstants.java:265-278 maps the number keys to 1..9 and 0
	{
		const int32 Num = Vk - 48;                       // '0'..'9' -> 0..9, the numeric key value
		const int32 Idx = ((Num - 1) % 10 + 10) % 10;    // Math.floorMod(numericKeyValue - 1, 10) (TabNavigationBar.java:247)
		Page = FMath::Clamp(Idx, 0, 2);                  // Math.clamp(tabIndex, 0, tabs.size() - 1) (:232), 3 tabs (SIS:109-113)
		SetScrollAmount(0);                              // selectTab -> showPage (SIS:196-207); each tab owns its scroll (AFT:46-49)
		return true;
	}
	if (Vk == 9) // event.isCycleFocus(): KEYCODE_TAB = 9 (InputConstants.java:191)
	{
		const int32 Next = bShift ? Page - 1 : Page + 1; // hasShiftDown ? currentTab - 1 : currentTab + 1 (TabNavigationBar.java:249)
		Page = ((Next % 3) + 3) % 3;                     // Math.floorMod(nextTabIndex, tabs.size()) (:250); every tab is active (:251)
		SetScrollAmount(0);
		return true;
	}
	if (Search.bFocused) // super.keyPressed (:235) -> the focused EditBox (EditBox.java:285-357)
	{
		FString Clip;
		Search.Key(Vk, bShift, bCtrl, Clip);
		UpdateFilter(); // the responder fires on every value change (SIS:134)
		return true;
	}
	return false;
}

void FMCSocialScreen::Char(TCHAR C)
{
	// charTyped goes to the focused widget (EditBox.java:369-383 via super); the responder updates the filter (SIS:134).
	if (GMCReportUi.Watch()) { GMCReportUi.Char(C); return; }
	if (Options.bOpen) return; // the player options screen has no focused widget (Screen.java charTyped)
	if (!Search.bFocused) return;
	Search.Char(C);
	UpdateFilter();
}