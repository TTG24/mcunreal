// Q161: JoinMultiplayerScreen.java + ServerSelectionList.java.
#include "Gui/MCServerListScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split = Font.split
#include "Gui/MCTooltip.h" // MCLang(const TCHAR*) MCTooltip.h:27

// version.copy().withStyle(ChatFormatting.RED) for the INCOMPATIBLE status (ServerSelectionList.java:355-356); RED = 0xFF5555.
static FMCRichText MCMotdRed(const FMCRichText& In)
{
	FMCRichText Out = In;
	for (FMCTextRun& R : Out) { R.bHasColor = true; R.Color = 0xFF5555; }
	return Out;
}

// refreshStatus (ServerSelectionList.java:408-441) + the PINGING animation (:336-348): sprite name, icon tooltip, player tooltip.
static void MCEntryStatus(const FMCServerListScreen::FEntry& E, int32 Index, double NowMs,
	FString& OutIcon, FString& OutIconTip, TArray<FMCRichText>& OutPlayers, bool& bHasPlayers)
{
	OutIcon = TEXT("server_list/ping_1");           // INITIAL and PINGING both start on ping_1 (:411-414)
	OutIconTip = MCLang(TEXT("multiplayer.status.pinging"));
	bHasPlayers = false;
	switch (E.State)
	{
	case FMCServerListScreen::INCOMPATIBLE:
		OutIcon = TEXT("server_list/incompatible"); // :416-420
		OutIconTip = MCLang(TEXT("multiplayer.status.incompatible"));
		OutPlayers = E.PlayerNames;
		bHasPlayers = true;
		break;
	case FMCServerListScreen::UNREACHABLE:
		OutIcon = TEXT("server_list/unreachable"); // :421-424
		OutIconTip = MCLang(TEXT("multiplayer.status.no_connection"));
		break;
	case FMCServerListScreen::SUCCESSFUL:
		if (E.Ping < 150) OutIcon = TEXT("server_list/ping_5");   // :426-436
		else if (E.Ping < 300) OutIcon = TEXT("server_list/ping_4");
		else if (E.Ping < 600) OutIcon = TEXT("server_list/ping_3");
		else if (E.Ping < 1000) OutIcon = TEXT("server_list/ping_2");
		else OutIcon = TEXT("server_list/ping_1");
		OutIconTip = MCLang(TEXT("multiplayer.status.ping")).Replace(TEXT("%s"), *LexToString(E.Ping)); // translatable("multiplayer.status.ping", ping) (:438); "%s ms" MCLang.generated.h:6344
		OutPlayers = E.PlayerNames;
		bHasPlayers = true;
		break;
	default: break; // INITIAL / PINGING keep ping_1 and the pinging tooltip
	}
	if (E.State == FMCServerListScreen::PINGING) // extractContent overrides the icon per frame (:336-348)
	{
		int32 IconIndex = (int32)((int64)(NowMs / 100.0) + Index * 2) & 7; // (int)(Util.getMillis() / 100L + index * 2 & 7L)
		if (IconIndex > 4) IconIndex = 8 - IconIndex;                      // (:338-340)
		switch (IconIndex)
		{
		case 1: OutIcon = TEXT("server_list/pinging_2"); break;
		case 2: OutIcon = TEXT("server_list/pinging_3"); break;
		case 3: OutIcon = TEXT("server_list/pinging_4"); break;
		case 4: OutIcon = TEXT("server_list/pinging_5"); break;
		default: OutIcon = TEXT("server_list/pinging_1"); break;
		}
	}
}

// The footer: two centred LinearLayout rows, spacing 4, top width 100 bottom width 74 (JoinMultiplayerScreen.java:65-106). The 60px footer holds two 20px rows plus 4 spacing, so the block starts 8px down (same layout as MCMainMenu.cpp:835-849).
void FMCServerListScreen::FooterButtons(TArray<FMCButton>& Out) const
{
	const int32 TopY = GuiH - 60 + 8, BotY = GuiH - 28; // :65-68, two rows of 20 in the 60px footer
	const int32 TopX0 = (GuiW - (3 * 100 + 2 * 4)) / 2, BotX0 = (GuiW - (4 * 74 + 3 * 4)) / 2; // 308 wide rows, centred
	// onSelectedChange active rules (JoinMultiplayerScreen.java:242-254): join needs a selected non-LAN entry; edit and delete need an online entry.
	const FEntry* Sel = Servers.IsValidIndex(Selected) ? &Servers[Selected] : nullptr;
	const bool bJoinOk = Sel != nullptr && Sel->Kind != EKind::LANHeader;
	const bool bEditOk = Sel != nullptr && Sel->Kind == EKind::Online;
	Out.Reset();
	FMCButton B;
	B.Text = MCPlainText(MCLang(TEXT("selectServer.select"))); B.X = TopX0; B.Y = TopY; B.W = 100; B.H = 20; B.bActive = bJoinOk; Out.Add(B);      // :69-74
	B.Text = MCPlainText(MCLang(TEXT("selectServer.direct"))); B.X = TopX0 + 104; B.bActive = true; Out.Add(B);                                     // :75-78
	B.Text = MCPlainText(MCLang(TEXT("selectServer.add"))); B.X = TopX0 + 208; B.bActive = true; Out.Add(B);                                       // :79-82
	B.Text = MCPlainText(MCLang(TEXT("selectServer.edit"))); B.X = BotX0; B.Y = BotY; B.W = 74; B.bActive = bEditOk; Out.Add(B);                   // :83-91
	B.Text = MCPlainText(MCLang(TEXT("selectServer.delete"))); B.X = BotX0 + 78; B.bActive = bEditOk; Out.Add(B);                                  // :92-104
	B.Text = MCPlainText(MCLang(TEXT("selectServer.refresh"))); B.X = BotX0 + 156; B.bActive = true; Out.Add(B);                                   // :105
	B.Text = MCPlainText(MCLang(TEXT("gui.back"))); B.X = BotX0 + 234; B.bActive = true; Out.Add(B);                                               // :106
}

// Swap the entries in place; the selection follows the entry, then scrollToEntry (AbstractSelectionList.java:74-78).
void FMCServerListScreen::Swap(int32 A, int32 B)
{
	if (!Servers.IsValidIndex(A) || !Servers.IsValidIndex(B) || A == B) return;
	Servers.Swap(A, B);
	if (Selected == A) Selected = B;
	else if (Selected == B) Selected = A;
	ScrollToSelected();
}

// scrollToEntry (AbstractSelectionList.java:254-264): scroll up when the top is above getY + 2, down when the bottom is below getBottom - 2.
void FMCServerListScreen::ScrollToSelected()
{
	if (!Servers.IsValidIndex(Selected)) return;
	const int32 Top = RowTop(Selected);
	const int32 TopDelta = Top - ListY() - 2;
	if (TopDelta < 0) SetScrollAmount(ScrollAmount + TopDelta);
	const int32 BottomDelta = ListBottom() - RowTop(Selected) - 36 - 2; // after the first scroll
	if (BottomDelta < 0) SetScrollAmount(ScrollAmount - BottomDelta);
}

void FMCServerListScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	LastMx = Mx;
	LastMy = My;
	Tooltip.Reset();
	const int32 Bottom = ListBottom();
	// Title header: StringWidget centred in the 33px header (HeaderAndFooterLayout.java:130-131; FrameLayout.java:14 align 0.5/0.5, :113-114 (int)Mth.lerp -> x (GuiW - w)/2, y (33 - 9)/2 = 12).
	const FMCRichText TitleText = MCPlainText(MCLang(TEXT("multiplayer.title"))); // JoinMultiplayerScreen.java:44
	L.String(TitleText, (GuiW - L.WidthOf(TitleText)) / 2, 12, -1);
	// extractListBackground (AbstractSelectionList.java:229-243): menu on the main menu so MENU_LIST_BACKGROUND (Screen.java:66); blit(x = getX = 0, y = getY, u = getRight, v = getBottom + scrollAmount, w = getWidth, h = getHeight, 32, 32).
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, Bottom + (int32)ScrollAmount, GuiW, ListH(), 32, 32);
	// enableScissor (AbstractSelectionList.java:245-252): Math.clamp each corner to the screen; x = 0 is already clamped.
	L.Clip(FMath::Clamp(0.0, 0.0, (double)GuiW), FMath::Clamp((double)ListY(), 0.0, (double)GuiH), FMath::Clamp((double)GuiW, 0.0, (double)GuiW), FMath::Clamp((double)Bottom, 0.0, (double)GuiH));
	// extractListItems (AbstractSelectionList.java:349-355): rows overlapping the list.
	for (int32 I = 0; I < Servers.Num(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Top + 36 < ListY() || Top > Bottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (:351)
		const FEntry& E = Servers[I];
		const bool bHovered = My >= ListY() && My < Bottom && Mx >= RowLeft() && My >= Top && Mx < RowLeft() + 305 && My < Top + 36; // the entry rectangle (:164-172 isMouseOver)
		// extractItem (:357-368): selection outline, -1 when the list is keyboard-focused, else -8355712; a hovered entry gets -8355712 when the mouse is the last input (no input-type state here).
		if (I == Selected || bHovered)
		{
			const int32 OutlineColor = I == Selected ? (bKeyboardFocus ? -1 : -8355712) : -8355712;
			L.Fill(RowLeft(), Top, RowLeft() + 305, Top + 36, OutlineColor);           // extractSelection (:370-377)
			L.Fill(RowLeft() + 1, Top + 1, RowLeft() + 304, Top + 35, -16777216);     // inner fill 0xFF000000
		}
		const int32 CX = RowLeft() + 2, CY = Top + 2; // getContentX / getContentY (AbstractSelectionList.java:470-476)
		if (E.Kind == EKind::LANHeader)
		{
			// LANHeader.extractContent (ServerSelectionList.java:174-178): LoadingDotsWidget at (contentXMiddle - width(label)/2, contentY).
			const FMCRichText Label = MCPlainText(MCLang(TEXT("lanServer.scanning"))); // SCANNING_LABEL (:68)
			const int32 LabelW = L.WidthOf(Label);
			const int32 MidX = CX + 301 / 2;                                           // getContentXMiddle = contentX + contentWidth / 2, contentWidth 301 (AbstractSelectionList.java:494-496)
			// LoadingDotsWidget (LoadingDotsWidget.java:19,24-30): height 2 + 9 + 6 + 9 + 2 = 28; message centred at y + 2, dots centred at bottom - 9 - 2.
			L.String(Label, MidX - LabelW / 2, CY + 2, -1);
			// LoadingDotsText.get (LoadingDotsText.java:4-9): (int)(timeMs / 300 % 4) into the four frames.
			const int32 DotIndex = (int32)((int64)(NowMs / 300.0) % 4);
			static const TCHAR* const DotFrames[4] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") };
			const FMCRichText Dots = MCPlainText(DotFrames[DotIndex]);
			L.String(Dots, MidX - L.WidthOf(Dots) / 2, CY + 28 - 9 - 2, -8355712);
		}
		else if (E.Kind == EKind::Network)
		{
			// NetworkServerEntry.extractContent (ServerSelectionList.java:209-218): LAN title, motd and address at contentX + 32 + 3.
			L.String(MCPlainText(MCLang(TEXT("lanServer.title"))), CX + 35, CY + 1, -1);          // LAN_SERVER_HEADER (:197)
			L.String(E.Motd, CX + 35, CY + 12, -8355712);                                         // serverData.getMotd (:212)
			// hideServerAddress would swap in selectServer.hiddenAddress (:213-217); no option state here, the address is drawn.
			L.String(MCPlainText(E.Address), CX + 35, CY + 12 + 11, -8355712);
		}
		else
		{
			// OnlineServerEntry.extractContent (ServerSelectionList.java:324-406).
			L.String(MCPlainText(E.Name), CX + 35, CY + 1, -1); // serverData.name at contentX + 32 + 3 (:325)
			// motd split at contentWidth - 32 - 2 = 267, first two lines at contentY + 12 + 9 * i (:326-332).
			TArray<FMCRichText> MotdLines;
			MCGui_Split(E.Motd, 301 - 32 - 2, MotdLines);
			for (int32 Li = 0; Li < MotdLines.Num() && Li < 2; ++Li) L.String(MotdLines[Li], CX + 35, CY + 12 + 9 * Li, -8355712);
			// extractIcon (:334, :472-474): blit at (contentX, contentY, 0, 0, 32, 32, 32, 32); the missing favicon is textures/misc/unknown_server.png (FaviconTexture.java:13).
			const FString IconPath = E.IconKey.IsEmpty() ? FString(TEXT("textures/misc/unknown_server.png")) : E.IconKey;
			L.Texture(IconPath, CX, CY, 0, 0, 32, 32, 32, 32);
			FString StatusIcon, StatusTip;
			TArray<FMCRichText> PlayerTip;
			bool bHasPlayerTip = false;
			MCEntryStatus(E, I, NowMs, StatusIcon, StatusTip, PlayerTip, bHasPlayerTip);
			const int32 StatusIconX = CX + 301 - 10 - 5; // getContentRight() - 10 - 5 (:350-353)
			L.Sprite(StatusIcon, StatusIconX, CY, 10, 8);
			// status = INCOMPATIBLE ? red version : status (:355-361), drawn left of the icon at statusIconX - width - 5.
			const FMCRichText Status = E.State == INCOMPATIBLE ? MCMotdRed(E.Version) : E.PlayerCount;
			int32 StatusW = 0, StatusX = 0;
			if (E.State != INITIAL || !Status.IsEmpty()) // status is null only before the first ping; an empty status still shows the icon tooltip
			{
				StatusW = L.WidthOf(Status);
				StatusX = StatusIconX - StatusW - 5;
				L.String(Status, StatusX, CY + 1, -8355712);
				// setTooltipForNextFrame (:362-374): the icon rectangle first, then the status text rectangle with the player list.
				if (Mx >= StatusIconX && Mx <= StatusIconX + 10 && My >= CY && My <= CY + 8) Tooltip.Add(MCPlainText(StatusTip)); // isMouseOver(statusIconX, contentY, 10, 8) (:363-366)
				else if (bHasPlayerTip && Mx >= StatusX && Mx <= StatusX + StatusW && My >= CY && My <= CY + 8) Tooltip = PlayerTip; // mouseY < contentY - 1 + 9 (:367-374)
			}
			if (bHovered)
			{
				// Hover arrows over the icon (ServerSelectionList.java:377-405): shade, then join / move up / move down, highlighted under the mouse. handleCursor has no GUI list op.
				L.Fill(CX, CY, CX + 32, CY + 32, -1601138544); // :378 0xA0505050
				const int32 RelX = Mx - CX, RelY = My - CY;
				const bool bOverJoin = RelX >= 16 && RelX < 32 && RelY >= 0 && RelY < 32;                       // mouseOverRightHalf (SelectableEntry.java:12-14)
				L.Sprite(bOverJoin ? TEXT("server_list/join_highlighted") : TEXT("server_list/join"), CX, CY, 32, 32); // :381-386
				if (I > 0)                                                                                       // :388-395
				{
					const bool bOverUp = RelX >= 0 && RelX < 16 && RelY >= 0 && RelY < 16; // mouseOverTopLeftQuarter (SelectableEntry.java:24-26)
					L.Sprite(bOverUp ? TEXT("server_list/move_up_highlighted") : TEXT("server_list/move_up"), CX, CY, 32, 32);
				}
				if (I < OnlineCount() - 1) // :397 the saved server count: the LAN rows below do not count
				{
					const bool bOverDown = RelX >= 0 && RelX < 16 && RelY >= 16 && RelY < 32; // mouseOverBottomLeftQuarter (SelectableEntry.java:28-30)
					L.Sprite(bOverDown ? TEXT("server_list/move_down_highlighted") : TEXT("server_list/move_down"), CX, CY, 32, 32);
				}
			}
		}
	}
	L.Unclip(); // disableScissor (AbstractSelectionList.java:220)
	// extractListSeparators (AbstractSelectionList.java:225-227 -> Screen.java:512-519) at left = getX = 0, not inWorld on the menu: header at top - 2, footer at bottom, height 2.
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, Bottom, 0, 0, GuiW, 2, 32, 2);
	// extractScrollbar (AbstractScrollArea.java:115-140): only when scrollable.
	if (MaxScroll() > 0)
	{
		L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), ListY(), 6, ListH());
		L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight());
	}
	// Footer buttons last (JoinMultiplayerScreen.java:107-108 visitWidgets order: list first, then the footer rows).
	TArray<FMCButton> Btns;
	FooterButtons(Btns);
	for (const FMCButton& B : Btns) B.Draw(L, Mx, My, NowMs);
}

// mouseClicked: the scroll bar grab first (AbstractContainerWidget.java:73-76 -> AbstractScrollArea.java:70-77, the button is always left), then the entry under the point (AbstractSelectionList.java:164-172,297-299), then the footer buttons.
FMCServerListScreen::EAction FMCServerListScreen::Click(int32 Mx, int32 My, bool bDouble)
{
	LastMx = Mx;
	LastMy = My;
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListBottom(); // isOverScrollbar (AbstractScrollArea.java:75-77)
	bKeyboardFocus = My >= ListY() && My < ListBottom(); // a click focuses the list (white outline), a footer button takes the focus away
	if (bScrolling) return EAction::None; // the grab is handled by Drag
	int32 HitRow = INDEX_NONE; // getEntryAtPosition: the first entry whose rectangle contains the point
	for (int32 I = 0; My >= ListY() && My < ListBottom() && I < Servers.Num(); ++I) // only inside the list, rows behind the footer are not clickable
	{
		const int32 Top = RowTop(I);
		if (Mx >= RowLeft() && My >= Top && Mx < RowLeft() + 305 && My < Top + 36) { HitRow = I; break; }
	}
	if (HitRow != INDEX_NONE)
	{
		Selected = HitRow; // the click routes focus and the selection follows (AbstractSelectionList.java:301-314)
		const FEntry& E = Servers[HitRow];
		const int32 CX = RowLeft() + 2, CY = RowTop(HitRow) + 2;
		const int32 RelX = Mx - CX, RelY = My - CY;
		if (E.Kind == EKind::Online) // OnlineServerEntry.mouseClicked (ServerSelectionList.java:525-553)
		{
			if (RelX >= 16 && RelX < 32 && RelY >= 0 && RelY < 32) return EAction::Join;          // mouseOverRightHalf -> join (:529-532)
			if (HitRow > 0 && RelX >= 0 && RelX < 16 && RelY >= 0 && RelY < 16)                  // mouseOverTopLeftQuarter (:535-538)
			{
				Swap(HitRow, HitRow - 1);
				return EAction::SwapUp;
			}
			if (HitRow < OnlineCount() - 1 && RelX >= 0 && RelX < 16 && RelY >= 16 && RelY < 32) // mouseOverBottomLeftQuarter (:540-543)
			{
				Swap(HitRow, HitRow + 1);
				return EAction::SwapDown;
			}
			if (bDouble) return EAction::Join;                                                    // doubleClick joins (:545-547)
			return EAction::None;                                                                 // plain click only selects (:549)
		}
		if (E.Kind == EKind::Network) return bDouble ? EAction::Join : EAction::None;             // NetworkServerEntry.mouseClicked (:220-231): left selects, double joins
		return EAction::None;                                                                     // LANHeader: ObjectSelectionList.Entry.mouseClicked (:65-67) selects only
	}
	// Footer buttons (JoinMultiplayerScreen.java:69-106), in widget order.
	TArray<FMCButton> Btns;
	FooterButtons(Btns);
	for (int32 I = 0; I < Btns.Num(); ++I)
	{
		if (!Btns[I].Hit(Mx, My)) continue; // isActive() && areCoordinatesInRectangle (AbstractWidget.java:122-125)
		switch (I)
		{
		case 0: return EAction::Join;          // selectServer.select -> entry.join (:69-74)
		case 1: return EAction::DirectConnect; // selectServer.direct -> DirectJoinServerScreen (:75-78)
		case 2: return EAction::Add;           // selectServer.add -> ManageServerScreen (:79-82)
		case 3: return EAction::Edit;          // selectServer.edit (:83-91)
		case 4: return EAction::Delete;        // selectServer.delete -> ConfirmScreen (:92-104)
		case 5: return EAction::Refresh;       // selectServer.refresh -> refreshServerList (:105,162-164)
		case 6: return EAction::Back;          // gui.back -> onClose (:106,122-125)
		default: break;
		}
	}
	return EAction::None;
}

// mouseScrolled: no cycle button lives in a row, so the list scrolls (AbstractScrollArea.java:28-35); scrollRate = defaultEntryHeight / 2 = 36 / 2 = 18 (AbstractSelectionList.java:40).
void FMCServerListScreen::Wheel(double ScrollY)
{
	if (!MCGui_MouseIn(0, ListY(), GuiW, ListBottom())) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 18.0);
}

// mouseDragged on the scroll bar (AbstractScrollArea.java:38-55): clamp at the ends, else move by dY * maxScroll / max(1, height - scrollerHeight).
void FMCServerListScreen::Drag(int32 Mx, int32 My, double dY)
{
	if (!bScrolling) return;
	if (My < ListY()) SetScrollAmount(0.0);                      // event.y() < getY() (:40-41)
	else if (My > ListBottom()) SetScrollAmount((double)MaxScroll()); // event.y() > getBottom() (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll());   // Math.max(1, maxScrollAmount) (:45)
		const double YDragScale = Max / (double)FMath::Max(1, ListH() - ScrollerHeight()); // (:46-47)
		SetScrollAmount(ScrollAmount + dY * YDragScale);         // (:48)
	}
}

// onRelease (AbstractScrollArea.java:58-60).
void FMCServerListScreen::Release() { bScrolling = false; }

// keyPressed: Screen.keyPressed first (Escape closes, arrows navigate the focus), then the F5 refresh (JoinMultiplayerScreen.java:227-236), then the entry keys. Vk = 41 Escape, 40 Enter / 44 Space / 88 selection, 82 Up / 81 Down, 1073741906 / 1073741905 arrow Up / Down, 1073741886 F5 (InputConstants.java:190).
FMCServerListScreen::EAction FMCServerListScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 41) return EAction::Close;                 // isEscape -> onClose (InputWithModifiers.java:26-28; Screen.java:135-138)
	if (Vk == 1073741886) return EAction::Refresh;       // shortcutKey F5 -> refreshServerList (JoinMultiplayerScreen.java:230-233)
	const bool bSel = Vk == 40 || Vk == 44 || Vk == 88;  // isSelection (InputWithModifiers.java:18-20)
	const bool bUp = Vk == 82 || Vk == 1073741906;       // isUp (:38-40) / arrow UP (Screen.java:149)
	const bool bDown = Vk == 81 || Vk == 1073741905;     // isDown (:42-44) / arrow DOWN (Screen.java:148)
	if (bSel) // entry keyPressed: OnlineServerEntry (ServerSelectionList.java:492-496), NetworkServerEntry (:234-240); LANHeader.join is empty (:190-192)
	{
		if (Servers.IsValidIndex(Selected) && Servers[Selected].Kind != EKind::LANHeader) return EAction::Join;
		return EAction::None;
	}
	if (bShift && (bUp || bDown) && Servers.IsValidIndex(Selected) && Servers[Selected].Kind == EKind::Online) // OnlineServerEntry.keyPressed shift swap (:498-509); no swap possible = plain navigation
	{
		if (bDown && Selected < OnlineCount() - 1) { Swap(Selected, Selected + 1); return EAction::SwapDown; }
		if (bUp && Selected > 0) { Swap(Selected, Selected - 1); return EAction::SwapUp; }
	}
	if (bUp || bDown) // arrow focus navigation (ObjectSelectionList.java:22-46, AbstractSelectionList.java:316-347): no next entry clears the selection
	{
		bKeyboardFocus = true;
		if (!Servers.Num()) return EAction::None;
		if (!Servers.IsValidIndex(Selected)) Selected = bDown ? 0 : Servers.Num() - 1; // first focus takes the first / last entry (:36-42)
		else Selected = bDown ? Selected + 1 : Selected - 1;
		if (Selected >= Servers.Num() || Selected < 0) { Selected = -1; bKeyboardFocus = false; } // (:31-35)
		ScrollToSelected(); // setSelected scrolls when clipped (AbstractSelectionList.java:49-58)
		return bDown ? EAction::SelectDown : EAction::SelectUp;
	}
	return EAction::None;
}