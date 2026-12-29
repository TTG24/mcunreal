// MCDialogDraw.cpp — Q186: FMCDialogScreen::Draw, painting the server dialog screen (DialogScreen.java:35-263): menu background,
// title row StringWidget + warning ImageButton (:111-140), the body inside the ScrollableLayout container with scissor
// (ScrollableLayout.java:184-195), the scroll bar (AbstractScrollArea.java:99-140), the footer buttons and the tooltips last.
#include "Gui/MCDialogScreen.h"
#include "Gui/MCHudChatShared.h" // MCHC_HoverTip
#include "Gui/MCGuiDraw.h"   // MCGui_Split = Font.split (MCGuiDraw.h:16)
#include "Gui/MCItemDecor.h" // MCItemDecor_Draw (MCItemDecor.h:87)
#include "Gui/MCTooltip.h"   // MCLang en_us table (MCTooltip.h:27)

namespace
{
	// Component.translatable(key, args): each %s takes the next arg in order (CommonComponents.optionNameValue -> "options.generic_value" "%s: %s", CommonComponents.java:62-64; same port as MCDialogLayout.cpp:13-23).
	FString MCDPaintLangArgs(const TCHAR* Key, const TArray<FString>& Args)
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

	// WidgetTooltipHolder.refreshTooltipForNextRenderPass (holder.java:33-68) for a rich-text ActionButton tooltip (DialogControlSet.java:40-42);
	// same body as MCWidgets.cpp:84-123 but the lines come from the component instead of a lang key, delay 0 (Tooltip.create never sets a delay).
	void MCDRichTooltip(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H, bool bKeyboard, bool bFocused, double Mx, double My, const FMCRichText& Tip, int32 GuiW, int32 GuiH)
	{
		if (Tip.Num() == 0) return;
		const bool bIsHovered = bKeyboard ? bFocused : (Mx >= X && My >= Y && Mx < X + W && My < Y + H); // isHovered (AW:60-63,321-323); keyboard input focuses, mouse hovers
		if (!(bIsHovered || (bFocused && bKeyboard))) return;                                             // shouldDisplay = isHovered || isFocused && lastInputType.isKeyboard() (holder:45)
		TArray<FMCRichText> Lines; MCGui_Split(Tip, 170, Lines);                                          // splitLines: font.split(message, 170) (Tooltip.java:118,142-144, MAX_WIDTH 170 :22)
		if (!Lines.Num()) return;                                                                          // GGE:1227 !lines.isEmpty() gate
		int32 TextWidth = 0;
		for (const FMCRichText& Ln : Lines) TextWidth = FMath::Max(TextWidth, L.WidthOf(Ln));             // GGE:1248-1252 max line width
		const int32 TooltipW = TextWidth;                                                                 // GGE:1257
		const int32 TooltipH = -2 + Lines.Num() * 10;                                                     // GGE:1246 tempHeight -2 + each line's height 10 (:1253-1255)
		const FMCWidgetRect Rect{ X, Y, W, H };                                                           // AW:74 getRectangle()
		int32 PosX = 0, PosY = 0;
		if (!bIsHovered && bFocused && bKeyboard) MCTooltip_PositionBelowOrAbove(Rect, GuiW, GuiH, TooltipW, TooltipH, PosX, PosY); // holder:73-74 keyboard focus without hover
		else MCTooltip_PositionMenu(Rect, GuiW, GuiH, (int32)Mx, (int32)My, TooltipW, TooltipH, PosX, PosY); // holder:76 besideCursor false (Tooltip.java:36) -> MenuTooltipPositioner
		const int32 BoxX = PosX - 3 - 9, BoxY = PosY - 3 - 9;                                             // TooltipRenderUtil.java:22-23 PADDING 3 (:14), MARGIN 9 (:18)
		L.Sprite(TEXT("tooltip/background"), BoxX, BoxY, TooltipW + 24, TooltipH + 24);                   // :24-26 background blit, padded size
		L.Sprite(TEXT("tooltip/frame"), BoxX, BoxY, TooltipW + 24, TooltipH + 24);                        // :27 frame blit
		int32 LocalY = PosY;
		for (const FMCRichText& Ln : Lines) { L.String(Ln, PosX, LocalY, -1, true); LocalY += 10; }       // GGE:1266-1270 text pass, line height 10 (ClientTextTooltip.java:20-22)
	}
}

void FMCDialogScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                           // Screen.extractBackground of a screen that is not in-game (Screen.java:446-456; MCDialogWait.cpp:102 precedent)
	L.String(Title, TitleX, TitleY, -1);                    // title StringWidget (DialogScreen.java:114): height 9, y = getY() + (9 - 9) / 2 = Y, left at getX(), width = font.width so no overflow (StringWidget.java:14-16,58-76)
	// Warning ImageButton (DialogScreen.java:128-140): sprite only at (WarnX, WarnY, 20, 20) (ImageButton.java:27-29), always active (no setDelay), 3-arg WidgetSprites -> disabledFocused = disabled (WidgetSprites.java:14-16), so dialog/warning_button_disabled never shows.
	// isHighlighted (AbstractWidget.java:223-230): mouse -> isHovered rect test, keyboard -> isFocused; the focused button index FocusedBtn == -2 is the warning button.
	const bool bWarnHl = bKeyboard ? (FocusedBtn == -2) : (Mx >= WarnX && My >= WarnY && Mx < WarnX + 20 && My < WarnY + 20);
	L.Sprite(bWarnHl ? TEXT("dialog/warning_button_highlighted") : TEXT("dialog/warning_button"), WarnX, WarnY, 20, 20, -1); // WARNING_BUTTON_SPRITES (DialogScreen.java:38-42)
	const int32 ScOff = (int32)ScrollAmount;                // verticalOffset -(int)scrollAmount (ScrollableLayout.java:263-266); children are placed unscrolled (MCDialogLayout.cpp:292-294)
	const int32 ContBottom = ContY + ContH;
	L.Clip(ContX, ContY, ContX + ContW, ContBottom);        // enableScissor(getX, getY, getX + width, getY + height) (ScrollableLayout.java:185)
	for (int32 i = 0; i < Children.Num(); ++i)
	{
		const FMCDlgChild& C = Children[i];
		const int32 CY = C.Y - ScOff;                       // the scrolled position of the child
		if (CY + C.H < ContY || CY > ContBottom) continue;  // child.getBottom() >= getY() && child.getY() <= getBottom cull (ScrollableLayout.java:188)
		switch (C.Kind)
		{
		case FMCDlgChild::EK_Item:
		{
			// ItemDisplayWidget.extractWidgetRenderState (ItemDisplayWidget.java:40-45): graphics.item at (getX + offsetX, getY + offsetY), offsets 0 (DialogBodyHandlers.java:67-69,81-83); the widget is vertically middle in the row via ItemYOff (MCDialogLayout.cpp:135).
			if (C.ItemId >= 0) L.Item(C.ItemId, C.X, CY + C.ItemYOff); // MCDItemId returns -1 for an unknown name (MCDialogLayout.cpp:26-31)
			if (C.ItemId >= 0 && C.bItemDecorations) MCItemDecor_Draw(L, C.X, CY + C.ItemYOff, C.ItemCount, 0, 0, 0.0F); // itemDecorations when showDecorations (ItemDisplayWidget.java:42-44); fresh template stack: no damage, no cooldown (ItemBody.java:12-22)
			if (C.bHasDesc)
			{
				// Description FocusableTextWidget (DialogBodyHandlers.java:72-77): alwaysShowBorder(false) + BackgroundFill.NEVER -> no grey border, no black fill; white outline only when focused (FocusableTextWidget.java:69,78-83).
				const int32 DY = C.DescY - ScOff;           // DescX/DescY are absolute once placed (MCDialogLayout.cpp:305)
				TArray<FMCRichText> DLines; MCGui_Split(C.DescContents, C.DescW - 8, DLines); // maxWidth - padding * 2 (FocusableTextWidget.java:101-103)
				const int32 DescH = DLines.Num() * 9 + 8;   // height = split lines * 9 + padding 4 * 2 (FocusableTextWidget.java:16,126-129)
				if (Focused == i)                           // outline(x, y, w, h) when focused (FocusableTextWidget.java:81-83), white since alwaysShowBorder false (:69); four 1px fills, MCLoadingScreens.cpp:114-117 precedent
				{
					L.Fill(C.DescX, DY, C.DescX + C.DescW, DY + 1, -1);
					L.Fill(C.DescX, DY + DescH - 1, C.DescX + C.DescW, DY + DescH, -1);
					L.Fill(C.DescX, DY, C.DescX + 1, DY + DescH, -1);
					L.Fill(C.DescX + C.DescW - 1, DY, C.DescX + C.DescW, DY + DescH, -1);
				}
				const int32 DMidX = C.DescX + C.DescW / 2;  // setCentered: midX = getX() + getWidth() / 2 int division (FocusableTextWidget.java:41; MultiLineTextWidget.java:62-64)
				int32 DLineY = DY + 4;                      // text y = getY() + padding 4 (FocusableTextWidget.java:16,93-96)
				for (const FMCRichText& Ln : DLines) { L.Centered(Ln, DMidX, DLineY, -1); DLineY += 9; } // visitLines CENTER, lineHeight 9 (MultiLineTextWidget.java:57-67)
			}
			break;
		}
		case FMCDlgChild::EK_Text:
		{
			if (C.bLabelOfNext) L.String(C.Contents, C.X, CY, -1); // labeledElement StringWidget (CommonLayouts.java:18-23): plain label, height 9 at Y, width = font.width so no overflow (StringWidget.java:58-76)
			else
			{
				// Body plain_message FocusableTextWidget (DialogBodyHandlers.java:88-98): maxWidth = message width, alwaysShowBorder(false) + BackgroundFill.NEVER, centred (FocusableTextWidget.java:41).
				TArray<FMCRichText> Lines; MCGui_Split(C.Contents, C.W - 8, Lines); // maxWidth - padding * 2 (FocusableTextWidget.java:101-103)
				if (Focused == i)                           // outline when focused (FocusableTextWidget.java:81-83), white since alwaysShowBorder false (:69)
				{
					L.Fill(C.X, CY, C.X + C.W, CY + 1, -1);
					L.Fill(C.X, CY + C.H - 1, C.X + C.W, CY + C.H, -1);
					L.Fill(C.X, CY, C.X + 1, CY + C.H, -1);
					L.Fill(C.X + C.W - 1, CY, C.X + C.W, CY + C.H, -1);
				}
				const int32 MidX = C.X + C.W / 2;           // midX = getX() + getWidth() / 2 int division (MultiLineTextWidget.java:62-64)
				int32 LineY = CY + 4;                       // text y = getY() + padding 4 (FocusableTextWidget.java:16,93-96)
				for (const FMCRichText& Ln : Lines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; } // visitLines CENTER, lineHeight 9 (MultiLineTextWidget.java:57-67)
			}
			break;
		}
		case FMCDlgChild::EK_EditBox:
		{
			FMCEditBox E = C.Edit; E.Y = CY; E.bFocused = (Focused == i); // EditBox at the child position (InputControlHandlers.java:188-190); the focused body child gets the focus
			E.Draw(L, NowMs); C.Edit.bWasFocused = E.bWasFocused; // the copy's focus change, seen once
			//                              // EditBox.extractWidgetRenderState (MCEditBox.h:25)
			break;
		}
		case FMCDlgChild::EK_MultiBox:
		{
			FMCMultiLineBox M = C.Multi; M.Y = CY; M.bFocused = (Focused == i); // MultiLineEditBox (InputControlHandlers.java:174-186)
			M.Draw(L, NowMs);                               // MultiLineEditBox.extractContents (MCMultiLineBox.h:30)
			break;
		}
		case FMCDlgChild::EK_Checkbox:
		{
			// Checkbox.extractContents (Checkbox.java:100-111): sprite SPRITES.get(selected, isHighlighted) at (x, y, boxSize 17, 17) (Checkbox.java:18-23,69-71), colour ARGB.white = -1.
			const bool bChl = bKeyboard ? (Focused == i) : (Mx >= C.X && My >= CY && Mx < C.X + C.W && My < CY + C.H); // isHighlighted (AbstractWidget.java:223-230)
			const FString ChkSprite = MCWidgetSprite(C.bChecked, bChl, TEXT("widget/checkbox_selected"), TEXT("widget/checkbox"), TEXT("widget/checkbox_selected_highlighted"), TEXT("widget/checkbox_highlighted")); // Checkbox.java:18-23; WidgetSprites.java:18-24
			L.Sprite(ChkSprite, C.X, CY, 17, 17, -1);
			TArray<FMCRichText> ChkLines; MCGui_Split(C.CheckLabel, C.W, ChkLines); // the label text widget wraps at the checkbox width (Checkbox.java:45; MultiLineTextWidget.java:52-54)
			const int32 ChkRows = FMath::Min(2, ChkLines.Num()); // setMaxRows(2) (Checkbox.java:36; MultiLineLabel.java:79-80)
			const int32 ChkTextY = CY + 17 / 2 - ChkRows * 9 / 2; // textY = getY() + boxSize / 2 - textWidget.getHeight() / 2, int division (Checkbox.java:108)
			for (int32 k = 0; k < ChkRows; ++k) L.String(ChkLines[k], C.X + 17 + 4, ChkTextY + 9 * k, -1); // textX = getX() + boxSize + 4, left aligned (Checkbox.java:107; MultiLineTextWidget.java:66,70-72)
			break;
		}
		case FMCDlgChild::EK_Slider:
		{
			FMCSlider S = C.Slider; S.Y = CY; S.bFocused = (Focused == i); S.bKeyboard = bKeyboard; // SliderImpl(0, 0, input.width(), 20, ...) (InputControlHandlers.java:114-120)
			S.Draw(L, Mx, My, NowMs);                       // AbstractSliderButton (MCWidgets.h:73)
			break;
		}
		case FMCDlgChild::EK_Cycle:
		{
			// CycleButton (InputControlHandlers.java:158-167): create(0, 0, input.width(), 20, input.label()), valueStringifier = Entry::displayOrDefault (SingleOptionInput.java:51-53).
			FMCMCDialogInput::FEntry CycVal;
			if (C.CycleEntries.IsValidIndex(C.CycleIndex)) CycVal = C.CycleEntries[C.CycleIndex];
			const FString CycValue = CycVal.bHasDisplay ? MCTextString(CycVal.Display) : CycVal.Id; // displayOrDefault: display orElse literal(id) (SingleOptionInput.java:51-53)
			FMCButton CycBtn; CycBtn.X = C.X; CycBtn.Y = CY; CycBtn.W = C.W; CycBtn.H = 20; CycBtn.bKeyboard = bKeyboard; CycBtn.bFocused = (Focused == i);
			CycBtn.Text = C.bCycleValueOnly
				? MCPlainText(CycValue)                                                                                                  // DisplayState VALUE when !labelVisible: valueStringifier only (CycleButton.java:61-63; InputControlHandlers.java:163)
				: MCPlainText(MCDPaintLangArgs(TEXT("options.generic_value"), { MCTextString(C.CycleLabel), CycValue }));                // NAME_AND_VALUE: optionNameValue(name, value) (AbstractCycleButton.java:122-124; CommonComponents.java:62-64)
			CycBtn.Draw(L, Mx, My, NowMs);
			break;
		}
		case FMCDlgChild::EK_Buttons:
		{
			// packControlsIntoColumns grid (DialogScreen.java:206-230): the buttons are already shifted by their child (MCDialogLayout.cpp:306), only Y follows the scroll.
			for (int32 j = 0; j < C.Buttons.Num(); ++j)
			{
				FMCButton GBtn = C.Buttons[j]; GBtn.Y = C.Buttons[j].Y - ScOff; GBtn.bKeyboard = bKeyboard;
				GBtn.bFocused = (FocusedBtn == j);                                                             // the grid is the only EK_Buttons child, so j is the FocusedBtn grid index; highlighted when keyboard-focused (AW:223-230)
				GBtn.Draw(L, Mx, My, NowMs);
			}
			break;
		}
		}
	}
	L.Unclip();                                             // disableScissor (ScrollableLayout.java:193)
	// extractScrollbar (AbstractScrollArea.java:115-140) runs after disableScissor (ScrollableLayout.java:194). defaultSettings(10) (ScrollableLayout.java:34): scroller widget/scroller, disabled sprite null, background widget/scroller_background, width 6, minHeight 32, resizing true (AbstractScrollArea.java:148-150).
	const int32 MaxScroll = FMath::Max(0, BodyH - ContH);   // maxScrollAmount = contentHeight - height (AbstractScrollArea.java:83-85); nothing is drawn when the body fits because disabledScrollerSprite is null (:119,149)
	if (MaxScroll > 0)
	{
		const int32 BarH = FMath::Clamp((int32)((float)(ContH * ContH) / (float)BodyH), 32, FMath::Max(ContH - 8, 32)); // scrollerHeight (:99-103), (int) truncates
		const int32 BarX = ContX + ContW - 6;               // scrollBarX = getRight() - scrollbarWidth (:105-107; SCROLLBAR_WIDTH 6 :12)
		const int32 BarY = FMath::Max(ContY, (int32)ScrollAmount * (ContH - BarH) / MaxScroll + ContY); // scrollBarY (:109-113): (int)scrollAmount truncates, int division
		L.Sprite(TEXT("widget/scroller_background"), BarX, ContY, 6, ContH); // extractBackground (:136-139)
		L.Sprite(TEXT("widget/scroller"), BarX, BarY, 6, BarH);              // (:127-129)
	}
	// Footer buttons (SimpleDialogScreen.java:19-25 / ButtonListDialogScreen.java:30-35), placed unscrolled (MCDialogLayout.cpp:96-99).
	const FMCDlgChild* GridCh = nullptr;
	int32 GridCnt = 0;
	for (const FMCDlgChild& Ch : Children) if (Ch.Kind == FMCDlgChild::EK_Buttons) { GridCh = &Ch; GridCnt = Ch.Buttons.Num(); } // the grid button count precedes the footer in the FocusedBtn index space
	for (int32 i = 0; i < FooterButtons.Num(); ++i)
	{
		FMCButton FBtn = FooterButtons[i]; FBtn.bKeyboard = bKeyboard; FBtn.bFocused = (FocusedBtn == GridCnt + i); // keyboard focus highlights (AW:223-230)
		FBtn.Draw(L, Mx, My, NowMs);
	}
	// Tooltips last, the tooltip stratum draws over every widget (MCWidgets.h:48-52).
	// Warning button: Tooltip.create(translatable "menu.custom_screen_info.tooltip") (DialogScreen.java:138); it shows on hover or keyboard focus (holder:45).
	FMCButton WarnTip; WarnTip.X = WarnX; WarnTip.Y = WarnY; WarnTip.W = 20; WarnTip.H = 20; WarnTip.Id = 9186; // unique holder key (MCWidgets.cpp:86)
	WarnTip.TooltipKey = TEXT("menu.custom_screen_info.tooltip");
	WarnTip.bKeyboard = bKeyboard;
	WarnTip.bFocused = (FocusedBtn == -2);
	MCWidgetTooltip(L, WarnTip, Mx, My, NowMs, GuiW, GuiH);
	// ActionButton tooltips (DialogControlSet.java:40-42): grid buttons, then footer buttons.
	if (GridCh)
		for (int32 j = 0; j < GridCh->Buttons.Num() && j < GridCh->ButtonTooltips.Num(); ++j)
			if (GridCh->ButtonTooltips[j].Num())
				MCDRichTooltip(L, GridCh->Buttons[j].X, GridCh->Buttons[j].Y - ScOff, GridCh->Buttons[j].W, GridCh->Buttons[j].H, bKeyboard, FocusedBtn == j, Mx, My, GridCh->ButtonTooltips[j], GuiW, GuiH);
	for (int32 i = 0; i < FooterButtons.Num() && i < FooterTooltips.Num(); ++i)
		if (FooterTooltips[i].Num())
			MCDRichTooltip(L, FooterButtons[i].X, FooterButtons[i].Y, FooterButtons[i].W, FooterButtons[i].H, bKeyboard, FocusedBtn == GridCnt + i, Mx, My, FooterTooltips[i], GuiW, GuiH);
	// Item body tooltip (ItemDisplayWidget.java:53-56): showTooltip && (hovered || keyboard-focused). A fresh template stack (ItemBody.java:12-22)
	// carries no components, so getTooltipFromItem (Screen.java:260-264) is the single item-name line, same as the recipe-book ghost tooltip (MCScreenWidget.cpp:1574-1576).
	if (Mx >= ContX && Mx < ContX + ContW && My >= ContY && My < ContBottom) for (const FMCDlgChild& C : Children) // HoveredTextEffects.TOOLTIP_AND_CURSOR of the body texts (AbstractStringWidget.java:25-40)
	{
		FMCChatRunEv Ev; if (!C.TextUnder(ScOff, Mx, My, Ev)) continue; TArray<FMCRichText> Tip; int32 TipTitle = 0; FMCBundleView Bundle; bool bBundle = false;
		if (Ev.Hover != 0 && MCHC_HoverTip(Ev, GuiW, Tip, TipTitle, Bundle, bBundle)) { if (bBundle) MCTooltip_DrawBundle(L, GuiW, GuiH, Mx, My, Tip, Bundle, FString(), TipTitle); else MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Tip, FString(), TipTitle); }
		break;
	}
	for (int32 i = 0; i < Children.Num(); ++i) if (Children[i].bPii) // the warning of checkForSignsOfPII (InputControlHandlers.java:78-79)
	{
		FMCRichText Tip = MCPlainText(MCLang(TEXT("menu.custom_screen_info.input.tooltip"))); for (FMCTextRun& R : Tip) { R.bHasColor = true; R.Color = 0xFF5555; }
		const FMCDlgChild& C = Children[i]; const bool bSeen = bKeyboard || (My >= ContY && My < ContBottom); if (bSeen) MCDRichTooltip(L, C.X, C.Y - ScOff, C.W, C.H, bKeyboard, Focused == i, Mx, My, Tip, GuiW, GuiH);
	}
	for (int32 i = 0; i < Children.Num(); ++i)
	{
		const FMCDlgChild& C = Children[i];
		if (C.Kind != FMCDlgChild::EK_Item || !C.bItemTooltip || C.ItemId < 0) continue;
		const int32 CY = C.Y - ScOff;
		const bool bShown = bKeyboard ? (Focused == i) : (Mx >= C.X && My >= CY && Mx < C.X + C.W && My < CY + C.H); // isHovered || isFocused && keyboard (ItemDisplayWidget.java:54)
		if (!bShown) continue;
		TArray<FMCRichText> ItemLines; MCGui_Split(MCPlainText(MCLang_ItemName(C.ItemId)), 170, ItemLines);          // Tooltip.splitTooltip font.split(message, 170) (Tooltip.java:142-144)
		MCTooltip_Draw(L, GuiW, GuiH, Mx, My, ItemLines, FString(), ItemLines.Num());                               // createForItem: title = first line, extraSpaceAfterTitle true (Tooltip.java:76-81); besideCursor -> DefaultTooltipPositioner (MCTooltipBox.h:32-35)
	}
}