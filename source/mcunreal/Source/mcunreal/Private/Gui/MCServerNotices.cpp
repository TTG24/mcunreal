// MCServerNotices.cpp — Q182: FMCMultiplayerWarning (SafetyScreen over WarningScreen), FMCCodeOfConductScreen,
// FMCServerReconfigScreen, FMCRestrictionsScreen. Java files as in the header; cites inline.
#include "Gui/MCServerNotices.h"
#include "Gui/MCGuiDraw.h"   // MCGui_Split / MCGui_Width (MCGuiDraw.h:14,16)
#include "Gui/MCEditBox.h"   // FMCBoxInput::Bar
#include "Gui/MCTooltip.h"   // MCLang (MCTooltip.h:28)

namespace
{
	// WarningScreen rows (WS:37-63): content column spacing 8, children title StringWidget h 9 (WS:40), the message
	// FittingMultiLineTextWidget width GuiW-100 (WS:41,56) in a cell with padding 12 (WS:41), inner padding 4
	// (AbstractTextAreaWidget.java:86,89-91), text split at width - 8 and left aligned (MultiLineTextWidget default
	// LEFT, MCWidgets.h:83); footer column spacing 8 (WS:42-43,48): checkbox h 17 (Checkbox.java:53-55,69-71) when
	// present, then the button row h 20 (Button.java:12-15). FrameLayout centres the column (WS:31,62).
	struct FWarnPos { int32 LX = 0, LY = 0, ColW = 0, TitleX = 0, TitleY = 0, MsgX = 0, MsgY = 0, MsgWX = 0, MsgWY = 0, MsgWW = 0, MsgWH = 0, ChkX = 0, ChkY = 0, BtnX = 0, BtnY = 0, ContentH = 0; TArray<FMCRichText> Lines; };
	FWarnPos MCWarnLayout(int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message, bool bHasCheck, int32 CheckW, int32 RowW)
	{
		FWarnPos P;
		MCGui_Split(Message, GuiW - 108, P.Lines); // maxWidth = widget width - totalInnerPadding 8 (FittingMultiLineTextWidget.java:14,18-21; AbstractTextAreaWidget.java:86,89-91)
		const int32 MsgW = GuiW - 100;                       // setWidth(width - 100) (WS:56): the box always has its full width
		P.ContentH = P.Lines.Num() * 9 + 8;                  // contentHeight = innerHeight + totalInnerPadding
		const int32 MsgH = FMath::Min(P.ContentH, GuiH - 100); // setHeight(height - 100), minimizeHeight only when nothing scrolls (WS:57-58)
		const int32 TitleW = MCGui_Width(Title);             // StringWidget width = font.width (StringWidget.java:14-16)
		const int32 FooterW = bHasCheck ? FMath::Max(CheckW, RowW) : RowW;
		const int32 ColW = FMath::Max(TitleW, FMath::Max(MsgW + 24, FooterW)); // single column width; message cell padding 12 each side (WS:39,41)
		const int32 FooterH = bHasCheck ? 17 + 8 + 20 : 20;  // footer column: checkbox 17 + spacing 8 + button row 20 (WS:42-48)
		const int32 LayoutH = 9 + 8 + (MsgH + 24) + 8 + FooterH; // row heights 9 + MsgH+24 + FooterH, spacings 8 (WS:38,42)
		P.LX = (int32)(0.5f * (float)(GuiW - ColW));         // FrameLayout.centerInRectangle (WS:62; FrameLayout.java:94-95,113-115)
		P.LY = (int32)(0.5f * (float)(GuiH - LayoutH));
		P.ColW = ColW;
		P.TitleX = P.LX + (int32)(0.5f * (float)(ColW - TitleW)); // alignHorizontallyCenter (WS:39; AbstractLayout.java:73-77)
		P.TitleY = P.LY;
		P.MsgWX = P.LX + (int32)(0.5f * (float)(ColW - MsgW - 24)) + 12; // cell centred + padding 12 (WS:41)
		P.MsgWY = P.LY + 9 + 8 + 12;                     // after title 9 + spacing 8 + cell padding 12 (WS:38,41)
		P.MsgWW = MsgW;
		P.MsgWH = MsgH;
		P.MsgX = P.MsgWX + 4;                            // inner padding 4 (AbstractTextAreaWidget.java:15,85-87,130-136)
		P.MsgY = P.MsgWY + 4;
		const int32 FooterX = P.LX + (int32)(0.5f * (float)(ColW - FooterW)); // footer cell centred (WS:43)
		P.BtnY = P.LY + 9 + 8 + MsgH + 24 + 8;               // after title + spacing + message cell + spacing (WS:38,42)
		if (bHasCheck)
		{
			P.ChkX = FooterX + (int32)(0.5f * (float)(FooterW - CheckW)); // checkbox centred in the footer column (WS:43,45)
			P.ChkY = P.BtnY;
			P.BtnY += 17 + 8;                                 // checkbox height 17 (Checkbox.java:53-55,69-71) + spacing 8 (WS:42)
		}
		P.BtnX = FooterX + (int32)(0.5f * (float)(FooterW - RowW)); // button row centred (WS:43)
		return P;
	}

	int32 MCWarnBarH(const FWarnPos& P) { return FMath::Clamp((int32)((float)(P.MsgWH * P.MsgWH) / (float)P.ContentH), 32, FMath::Max(P.MsgWH - 8, 32)); } // scrollerHeight
	FWarnPos MCWarnPos(int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message, const FMCRichText& CheckLabel) { return MCWarnLayout(GuiW, GuiH, Title, Message, true, 21 + MCGui_Width(CheckLabel), 308); }
	bool MCWarnWheel(const FWarnPos& P, double Mx, double My, double ScrollY, double& Scroll) // mouseScrolled, scrollRate 9, over the box or its bar
	{
		const int32 MaxScroll = P.ContentH - P.MsgWH;
		if (MaxScroll <= 0 || Mx < P.MsgWX || My < P.MsgWY || Mx >= P.MsgWX + P.MsgWW + 6 || My >= P.MsgWY + P.MsgWH) return false;
		Scroll = FMath::Clamp(Scroll - ScrollY * 9.0, 0.0, (double)MaxScroll); return true;
	}
	void MCWarnDrag(const FWarnPos& P, double My, double DY, double& Scroll) // AbstractScrollArea.mouseDragged
	{
		const int32 MaxScroll = FMath::Max(0, P.ContentH - P.MsgWH);
		if (My < P.MsgWY) Scroll = 0.0; else if (My > P.MsgWY + P.MsgWH) Scroll = MaxScroll;
		else Scroll = FMath::Clamp(Scroll + DY * (double)FMath::Max(1, MaxScroll) / (double)FMath::Max(1, P.MsgWH - MCWarnBarH(P)), 0.0, (double)MaxScroll);
	}

	// Checkbox drawing (Checkbox.java:100-111), same numbers as the dialog port (MCDialogDraw.cpp:99-109).
	void MCDrawCheckbox(FMCGuiList& L, int32 X, int32 Y, int32 W, bool bChecked, bool bHighlighted, const FMCRichText& Label)
	{
		const FString ChkSprite = MCWidgetSprite(bChecked, bHighlighted, TEXT("widget/checkbox_selected"), TEXT("widget/checkbox"), TEXT("widget/checkbox_selected_highlighted"), TEXT("widget/checkbox_highlighted")); // Checkbox.java:18-23; WidgetSprites.java:18-24
		L.Sprite(ChkSprite, X, Y, 17, 17, -1);                // sprite at (x, y, boxSize 17, 17), ARGB.white (Checkbox.java:69-71,103-105)
		TArray<FMCRichText> ChkLines; MCGui_Split(Label, W, ChkLines); // label maxWidth = widget width (Checkbox.java:43-47)
		const int32 ChkRows = FMath::Min(2, ChkLines.Num()); // setMaxRows(2) (Checkbox.java:36)
		const int32 ChkTextY = Y + 17 / 2 - ChkRows * 9 / 2; // textY = y + boxSize / 2 - textHeight / 2, int division (Checkbox.java:108)
		for (int32 k = 0; k < ChkRows; ++k) L.String(ChkLines[k], X + 17 + 4, ChkTextY + 9 * k, -1); // textX = x + boxSize + 4 (Checkbox.java:107)
	}

	// FMCMultiplayerWarning / FMCCodeOfConductScreen share the WarningScreen layout with a check box (WS:44-46) and a
	// two-button row 150 + 8 + 150 (SS:25-34; CCS:40-43); the check width is boxSize 17 + 4 + font.width (Checkbox.java:57-59).
	void MCWarningDrawBody(FMCGuiList& L, int32 Mx, int32 My, double NowMs, int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message, const FMCRichText& CheckLabel, bool bChecked, const FMCButton& First, const FMCButton& Second, double Scroll, int32 FocusIdx, bool bKeyboard)
	{
		const int32 CheckW = 21 + MCGui_Width(CheckLabel); // Checkbox.java:57-59
		const FWarnPos P = MCWarnLayout(GuiW, GuiH, Title, Message, true, CheckW, 308);
		L.String(Title, P.TitleX, P.TitleY, -1);           // title StringWidget (WS:40)
		// The message widget is an AbstractTextAreaWidget: extractBackground blits widget/text_field, or the
		// highlighted sprite when highlighted (AbstractTextAreaWidget.java:12-14,113-120; WidgetSprites.java:10-12,18-24; the widget is always active)
		const bool bMsgHl = bKeyboard ? FocusIdx == 1 : Mx >= P.MsgWX && My >= P.MsgWY && Mx < P.MsgWX + P.MsgWW && My < P.MsgWY + P.MsgWH; // isHighlighted: keyboard -> focused, mouse -> hovered (AbstractWidget.java:223-230)
		L.Sprite(MCWidgetSprite(true, bMsgHl, TEXT("widget/text_field"), TEXT("widget/text_field"), TEXT("widget/text_field_highlighted"), TEXT("widget/text_field_highlighted")), P.MsgWX, P.MsgWY, P.MsgWW, P.MsgWH, -1);
		const int32 MaxScroll = FMath::Max(0, P.ContentH - P.MsgWH);
		const double Sc = FMath::Clamp(Scroll, 0.0, (double)MaxScroll);
		L.Clip(P.MsgWX + 1, P.MsgWY + 1, P.MsgWX + P.MsgWW - 1, P.MsgWY + P.MsgWH - 1); // AbstractTextAreaWidget.java extractWidgetRenderState
		int32 LineY = P.MsgY - (int32)Sc;
		for (const FMCRichText& Ln : P.Lines) { L.String(Ln, P.MsgX, LineY, -1); LineY += 9; } // left aligned lines, lineHeight 9 (MultiLineTextWidget.java:57-67)
		L.Unclip();
		if (MaxScroll > 0) // the scroll bar sits right of the box (scrollBarX = getRight())
		{
			const int32 BarH = MCWarnBarH(P);
			L.Sprite(TEXT("widget/scroller_background"), P.MsgWX + P.MsgWW, P.MsgWY, 6, P.MsgWH);
			L.Sprite(TEXT("widget/scroller"), P.MsgWX + P.MsgWW, FMath::Max(P.MsgWY, (int32)Sc * (P.MsgWH - BarH) / MaxScroll + P.MsgWY), 6, BarH);
		}
		const bool bChkHl = bKeyboard ? FocusIdx == 2 : Mx >= P.ChkX && My >= P.ChkY && Mx < P.ChkX + CheckW && My < P.ChkY + 17; // isHighlighted (AbstractWidget.java:223-230)
		MCDrawCheckbox(L, P.ChkX, P.ChkY, CheckW, bChecked, bChkHl, CheckLabel);
		FMCButton FB = First; FB.X = P.BtnX; FB.Y = P.BtnY; FB.bFocused = FocusIdx == 3; FB.bKeyboard = bKeyboard; FB.Draw(L, Mx, My, NowMs); // first button added first (SS:26; CCS:41); focused child 3
		FMCButton SB = Second; SB.X = P.BtnX + 158; SB.Y = P.BtnY; SB.bFocused = FocusIdx == 4; SB.bKeyboard = bKeyboard; SB.Draw(L, Mx, My, NowMs); // second, horizontal spacing 8 (SS:25,34; CCS:40,42); focused child 4
	}

	// 0 nothing, 1 check box toggled, 2 first button, 3 second button, 4 scroll bar grabbed
	int32 MCWarningClickBody(int32 Mx, int32 My, const FWarnPos& P, int32 CheckW, bool& bChecked)
	{
		if (P.ContentH > P.MsgWH && Mx >= P.MsgWX + P.MsgWW && Mx <= P.MsgWX + P.MsgWW + 6 && My >= P.MsgWY && My < P.MsgWY + P.MsgWH) return 4; // isOverScrollbar
		if (Mx >= P.ChkX && My >= P.ChkY && Mx < P.ChkX + CheckW && My < P.ChkY + 17) { bChecked = !bChecked; return 1; } // onPress toggles selected (Checkbox.java:74-77)
		if (Mx >= P.BtnX && My >= P.BtnY && Mx < P.BtnX + 150 && My < P.BtnY + 20) return 2;
		if (Mx >= P.BtnX + 158 && My >= P.BtnY && Mx < P.BtnX + 308 && My < P.BtnY + 20) return 3;
		return 0;
	}

	// Tab / arrow focus navigation (Screen.keyPressed Screen.java:134-165, ContainerEventHandler.java:148-273).
	// Direction codes 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9); opposite = D^1 (:20-27),
	// isPositive = DOWN/RIGHT (:29-34), isAfter(a, b) = positive ? a > b : b < a (:36-38).
	struct MCFocusRect { int32 X = 0, Y = 0, W = 0, H = 0; bool bActive = true; }; // the widget rectangle + isActive (AW:232-235); getRectangle (AW:317-319)
	int32 MCFocusBound(const MCFocusRect& R, int32 D) { return D == 0 ? R.Y : D == 1 ? R.Y + R.H - 1 : D == 2 ? R.X : R.X + R.W - 1; } // getBoundInDirection (ScreenRectangle.java:39-42)
	// getBorder (ScreenRectangle.java:44-50): the 1px strip on the bound side, stepped in D.
	MCFocusRect MCFocusBorder(const MCFocusRect& R, int32 D)
	{
		MCFocusRect B;
		if (D < 2) { B.X = R.X; B.W = R.W; B.H = 1; B.Y = D == 1 ? R.Y + R.H : R.Y - 1; } // vertical: bound(D) then step(D)
		else { B.Y = R.Y; B.H = R.H; B.W = 1; B.X = D == 3 ? R.X + R.W : R.X - 1; }       // horizontal
		return B;
	}
	// handleTabNavigation (CEH:148-176): tabOrderGroup all 0 so the stable child order stands; the focused child
	// returns null from nextFocusPath (AW:164-170), so the backward scan starts below it.
	int32 MCFocusTab(const TArray<MCFocusRect>& Kids, int32 From, bool bFwd)
	{
		if (From < 0)
		{
			if (!bFwd) return -1;                                      // no focus, backward: listIterator(size).hasPrevious false (CEH:157-165)
			for (int32 i = 0; i < Kids.Num(); ++i) if (Kids[i].bActive) return i; // no focus, forward: start 0 (:158)
			return -1;
		}
		if (bFwd) { for (int32 i = From + 1; i < Kids.Num(); ++i) if (Kids[i].bActive) return i; } // newIndex = index + 1 (:156)
		else { for (int32 i = From - 1; i >= 0; --i) if (Kids[i].bActive) return i; }              // backward from index (:156,163-173)
		return -1;
	}
	// handleArrowNavigation (CEH:178-192) + nextFocusPathInDirection (:194-237) + vague fallback (:239-273).
	int32 MCFocusArrow(const TArray<MCFocusRect>& Kids, int32 FocusIdx, int32 Dir, int32 GuiW, int32 GuiH)
	{
		const bool bPos = Dir == 1 || Dir == 3;                        // isPositive (ScreenDirection.java:29-34)
		const int32 Opp = Dir ^ 1;                                     // getOpposite (:20-27)
		const bool bVert = Dir < 2;                                    // UP/DOWN -> vertical axis (:13-18)
		const MCFocusRect Scr{ 0, 0, GuiW, GuiH, true };               // Screen.getRectangle (Screen.java:711-713)
		// focusedRectangle: the focused widget's border in Dir, else the screen's border in the opposite (CEH:181-191)
		const MCFocusRect F = FocusIdx >= 0 && FocusIdx < Kids.Num() ? MCFocusBorder(Kids[FocusIdx], Dir) : MCFocusBorder(Scr, Opp);
		const int32 FB = MCFocusBound(F, Opp);                         // focusedFirstBound (CEH:203)
		TArray<int32> Cand;
		for (int32 i = 0; i < Kids.Num(); ++i)
		{
			if (i == FocusIdx || !Kids[i].bActive) continue;           // excluded child + nextFocusPath null when inactive (AW:164-170)
			const MCFocusRect& C = Kids[i];
			// overlapsInAxis on the other axis (CEH:209; ScreenRectangle.java:56-62): max lowers <= min uppers
			if (bVert ? FMath::Max(C.X, F.X) > FMath::Min(C.X + C.W - 1, F.X + F.W - 1)
			          : FMath::Max(C.Y, F.Y) > FMath::Min(C.Y + C.H - 1, F.Y + F.H - 1)) continue;
			const int32 CB = MCFocusBound(C, Opp);
			if (bPos ? CB > FB : FB > CB) Cand.Add(i);                 // direction.isAfter(childFirstBound, focusedFirstBound) (CEH:210-212)
			else if (CB == FB && (bPos ? MCFocusBound(C, Dir) > MCFocusBound(F, Dir) : MCFocusBound(F, Dir) > MCFocusBound(C, Dir))) Cand.Add(i); // (:213-216)
		}
		// sort (CEH:221-227): primary bound(Opp) in Dir order, secondary the other-axis bound ascending, stable by index
		Cand.Sort([&Kids, bPos, bVert, Opp](int32 A, int32 B)
		{
			const int32 PA = MCFocusBound(Kids[A], Opp), PB = MCFocusBound(Kids[B], Opp);
			if (PA != PB) return bPos ? PA < PB : PA > PB;
			const int32 SA = bVert ? Kids[A].X : Kids[A].Y, SB = bVert ? Kids[B].X : Kids[B].Y; // bound(LEFT) / bound(UP) (:224-226)
			return SA != SB ? SA < SB : A < B;
		});
		for (int32 i : Cand) return i;                                 // first active candidate wins (:229-234)
		// vague fallback (:239-273): from the focused strip's side centre, the nearest child on the far side first
		const int32 FC = bVert ? (F.X + F.W - 1 + F.X) / 2 : (F.Y + F.H - 1 + F.Y) / 2; // getCenterInAxis(otherAxis), int division (ScreenRectangle.java:64-66; CEH:248)
		const int32 FD = MCFocusBound(F, Dir);                         // focusedSideCenter axis coordinate (CEH:248)
		TArray<TPair<int64, int32>> Dist;                              // distanceSquared, child index (CEH:257-258)
		for (int32 i = 0; i < Kids.Num(); ++i)
		{
			if (i == FocusIdx || !Kids[i].bActive) continue;
			const MCFocusRect& C = Kids[i];
			const int32 CD = MCFocusBound(C, Opp);
			if (!(bPos ? CD > FD : FD > CD)) continue;                 // direction.isAfter (:253-256)
			const int32 CC = bVert ? (C.X + C.W - 1 + C.X) / 2 : (C.Y + C.H - 1 + C.Y) / 2; // childOpposingSideCenter other coordinate (:253-255)
			const int64 DA = (int64)(CD - FD), DBL = (int64)(CC - FC);
			Dist.Add(MakeTuple(DA * DA + DBL * DBL, i));               // Vector2i.distanceSquared (:257)
		}
		Dist.Sort([](const TPair<int64, int32>& A, const TPair<int64, int32>& B) { return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value; }); // (:263)
		return Dist.Num() ? Dist[0].Value : -1;                        // nearest first (:265-270)
	}
}

void FMCMultiplayerWarning::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H; Scroll = 0; bScrolling = false; bChecked = false;
	Title = MCPlainText(MCLang(TEXT("multiplayerWarning.header")));            // TITLE (SS:12)
	if (Title.Num()) Title[0].bBold = true;                                    // withStyle(ChatFormatting.BOLD) (SS:12)
	Message = MCPlainText(MCLang(TEXT("multiplayerWarning.message")));         // CONTENT (SS:13)
	CheckLabel = MCPlainText(MCLang(TEXT("multiplayerWarning.check")));        // CHECK (SS:14)
	if (CheckLabel.Num()) { CheckLabel[0].bHasColor = true; CheckLabel[0].Color = 0xE0E0E0; } // withColor(-2039584) (SS:14)
	ProceedButton.Text = MCPlainText(MCLang(TEXT("gui.proceed")));             // GUI_PROCEED (SS:26; CommonComponents.java:16)
	BackButton.Text = MCPlainText(MCLang(TEXT("gui.back")));                   // GUI_BACK (SS:34; CommonComponents.java:18)
	ProceedButton.W = 150; ProceedButton.H = 20;                               // Button.Builder defaults (Button.java:60-61)
	BackButton.W = 150; BackButton.H = 20;
}

void FMCMultiplayerWarning::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, false);                                        // server-list flow, no level: menu_background.png (Screen.java:446-456,480-500; MCServerForms.cpp:116)
	MCWarningDrawBody(L, Mx, My, NowMs, GuiW, GuiH, Title, Message, CheckLabel, bChecked, ProceedButton, BackButton, Scroll, FocusIdx, bKeyboard);
}

bool FMCMultiplayerWarning::Click(int32 Mx, int32 My)
{
	const int32 Hit = MCWarningClickBody(Mx, My, MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel), 21 + MCGui_Width(CheckLabel), bChecked);
	bScrolling = Hit == 4;
	bKeyboard = false;                                                          // the last input type becomes mouse (AW:223-230)
	if (Hit != 0) FocusIdx = Hit == 1 ? 2 : Hit == 2 ? 3 : Hit == 3 ? 4 : 1;    // the clicked widget takes the focus (CEH:47-52); the scroll bar belongs to the message widget (ATW:42-45)
	if (Hit == 2) { if (Accept) Accept(bChecked); if (Proceed) Proceed(); } // stopShowing.selected(), then the server list (SS:26-33)
	if (Hit == 3 && Back) Back();                                           // onClose (SS:34)
	return Hit != 0;
}

bool FMCMultiplayerWarning::Wheel(double Mx, double My, double ScrollY) { return MCWarnWheel(MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel), Mx, My, ScrollY, Scroll); }
void FMCMultiplayerWarning::Drag(double My, double DY) { if (bScrolling) MCWarnDrag(MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel), My, DY, Scroll); }

bool FMCMultiplayerWarning::Key(int32 Vk, bool bShift)
{
	bKeyboard = true;                                                          // the last input type becomes keyboard (AW:223-230)
	const FWarnPos P = MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel);
	const int32 CheckW = 21 + MCGui_Width(CheckLabel);                         // Checkbox.java:57-59
	// child order = the visitWidgets order (WS:37-49): title, message, checkbox, proceed, back
	const TArray<MCFocusRect> Kids = {
		{ P.TitleX, P.TitleY, MCGui_Width(Title), 9, false },                   // StringWidget active=false (SW:24), never focused (AW:164-170)
		{ P.MsgWX, P.MsgWY, P.MsgWW, P.MsgWH, true },                           // the message widget (WS:41)
		{ P.ChkX, P.ChkY, CheckW, 17, true },                                   // the checkbox (WS:45)
		{ P.BtnX, P.BtnY, 150, 20, true },                                      // proceed (SS:26)
		{ P.BtnX + 158, P.BtnY, 150, 20, true }                                 // back (SS:34)
	};
	if (Vk == 41)                                                               // escape (InputWithModifiers.java:26-28)
	{
		if (Back) Back();                                                       // onClose -> setScreen(previous) (SS:39-41); shouldCloseOnEsc default true (Screen.java:210-212)
		return true;
	}
	if (FocusIdx == 1 && (Vk == 82 || Vk == 1073741906 || Vk == 81 || Vk == 1073741905))
	{                                                                            // the focused message widget gets the key (CEH:84-86)
		const double Old = Scroll;                                               // FittingMultiLineTextWidget scrollRate 9 (FMTW.java:13 defaultSettings(9); ATW:48-60)
		Scroll = FMath::Clamp(Scroll + ((Vk == 82 || Vk == 1073741906) ? -9.0 : 9.0), 0.0, (double)FMath::Max(0, P.ContentH - P.MsgWH)); // setScrollAmount clamps (ASB:66-68,83-85)
		return Scroll != Old;                                                    // true only when the scrollAmount changed (ATW:54-56)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                        // isSelection: enter / space / kp enter (InputWithModifiers.java:18-20)
	{
		if (FocusIdx == 2) { bChecked = !bChecked; return true; }                // the checkbox onPress (Checkbox.java:74-77; AB:61-71)
		if (FocusIdx == 3) { if (Accept) Accept(bChecked); if (Proceed) Proceed(); return true; } // proceed (SS:26-33)
		if (FocusIdx == 4) { if (Back) Back(); return true; }                    // back (SS:34)
	}
	if (Vk == 9)                                                                 // tab, forward = !shift (Screen.java:145); shift never reaches here, MCMainMenu.cpp:753
	{
		int32 N = MCFocusTab(Kids, FocusIdx, !bShift);
		if (N < 0) N = MCFocusTab(Kids, -1, !bShift);                            // no path: clearFocus + retry, the wrap around (Screen.java:154-157)
		FocusIdx = N;
		return false;
	}
	int32 Dir = -1;                                                              // the arrows (Screen.java:146-149), GLFW and legacy codes
	if (Vk == 1073741903 || Vk == 79) Dir = 3; else if (Vk == 1073741904 || Vk == 80) Dir = 2;
	else if (Vk == 1073741905 || Vk == 81) Dir = 1; else if (Vk == 1073741906 || Vk == 82) Dir = 0;
	if (Dir >= 0) { const int32 N = MCFocusArrow(Kids, FocusIdx, Dir, GuiW, GuiH); if (N >= 0) FocusIdx = N; return false; } // no path: the focus stays (CEH:178-192; ComponentPath.java:12-14)
	return false;
}

void FMCCodeOfConductScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H; Scroll = 0; bScrolling = false; bChecked = false;
	Title = MCPlainText(MCLang(TEXT("multiplayer.codeOfConduct.title")));       // TITLE (CCS:17)
	if (Title.Num()) Title[0].bBold = true;                                     // withStyle(ChatFormatting.BOLD) (CCS:17)
	CheckLabel = MCPlainText(MCLang(TEXT("multiplayer.codeOfConduct.check")));  // CHECK (CCS:18)
	AcknowledgeButton.Text = MCPlainText(MCLang(TEXT("gui.acknowledge")));      // GUI_ACKNOWLEDGE (CCS:41; CommonComponents.java:20)
	DisconnectButton.Text = MCPlainText(MCLang(TEXT("menu.disconnect")));       // GUI_DISCONNECT (CCS:42; CommonComponents.java:24)
	AcknowledgeButton.W = 150; AcknowledgeButton.H = 20;                        // Button.Builder defaults (Button.java:60-61)
	DisconnectButton.W = 150; DisconnectButton.H = 20;
}

void FMCCodeOfConductScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, false);                                        // server-list flow, no level: menu_background.png (Screen.java:446-456,480-500; MCServerForms.cpp:116)
	MCWarningDrawBody(L, Mx, My, NowMs, GuiW, GuiH, Title, Message, CheckLabel, bChecked, AcknowledgeButton, DisconnectButton, Scroll, FocusIdx, bKeyboard);
}

bool FMCCodeOfConductScreen::Click(int32 Mx, int32 My)
{
	const int32 Hit = MCWarningClickBody(Mx, My, MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel), 21 + MCGui_Width(CheckLabel), bChecked);
	bScrolling = Hit == 4;
	bKeyboard = false;                                                          // the last input type becomes mouse (AW:223-230)
	if (Hit != 0) FocusIdx = Hit == 1 ? 2 : Hit == 2 ? 3 : Hit == 3 ? 4 : 1;    // the clicked widget takes the focus (CEH:47-52); the scroll bar belongs to the message widget (ATW:42-45)
	if ((Hit == 2 || Hit == 3) && Accept) Accept(Hit == 2); // onResult(true / false) (CCS:41-42); the caller reads bChecked (CCS:49)
	return Hit != 0;
}

bool FMCCodeOfConductScreen::Wheel(double Mx, double My, double ScrollY) { return MCWarnWheel(MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel), Mx, My, ScrollY, Scroll); }
void FMCCodeOfConductScreen::Drag(double My, double DY) { if (bScrolling) MCWarnDrag(MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel), My, DY, Scroll); }

bool FMCCodeOfConductScreen::Key(int32 Vk, bool bShift)
{
	bKeyboard = true;                                                          // the last input type becomes keyboard (AW:223-230)
	const FWarnPos P = MCWarnPos(GuiW, GuiH, Title, Message, CheckLabel);
	const int32 CheckW = 21 + MCGui_Width(CheckLabel);                         // Checkbox.java:57-59
	// the same child order as the warning screen (WS:37-49): title, message, checkbox, acknowledge, disconnect (CCS:17-18,41-42)
	const TArray<MCFocusRect> Kids = {
		{ P.TitleX, P.TitleY, MCGui_Width(Title), 9, false },                   // StringWidget active=false (SW:24)
		{ P.MsgWX, P.MsgWY, P.MsgWW, P.MsgWH, true },                           // the message widget (WS:41)
		{ P.ChkX, P.ChkY, CheckW, 17, true },                                   // the checkbox (WS:45)
		{ P.BtnX, P.BtnY, 150, 20, true },                                      // acknowledge (CCS:41)
		{ P.BtnX + 158, P.BtnY, 150, 20, true }                                 // disconnect (CCS:42)
	};
	// escape does nothing: shouldCloseOnEsc false (CCS:60-62)
	if (FocusIdx == 1 && (Vk == 82 || Vk == 1073741906 || Vk == 81 || Vk == 1073741905))
	{                                                                            // the focused message widget gets the key (CEH:84-86)
		const double Old = Scroll;                                               // FittingMultiLineTextWidget scrollRate 9 (FMTW.java:13; ATW:48-60)
		Scroll = FMath::Clamp(Scroll + ((Vk == 82 || Vk == 1073741906) ? -9.0 : 9.0), 0.0, (double)FMath::Max(0, P.ContentH - P.MsgWH));
		return Scroll != Old;                                                    // true only when the scrollAmount changed (ATW:54-56)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                        // isSelection (InputWithModifiers.java:18-20)
	{
		if (FocusIdx == 2) { bChecked = !bChecked; return true; }                // the checkbox onPress (Checkbox.java:74-77; AB:61-71)
		if (FocusIdx == 3) { if (Accept) Accept(true); return true; }            // acknowledge -> onResult(true) (CCS:41,46-47)
		if (FocusIdx == 4) { if (Accept) Accept(false); return true; }           // disconnect -> onResult(false) (CCS:42)
	}
	if (Vk == 9)                                                                 // tab (Screen.java:145)
	{
		int32 N = MCFocusTab(Kids, FocusIdx, !bShift);
		if (N < 0) N = MCFocusTab(Kids, -1, !bShift);                            // clearFocus + retry, the wrap around (Screen.java:154-157)
		FocusIdx = N;
		return false;
	}
	int32 Dir = -1;                                                              // the arrows (Screen.java:146-149)
	if (Vk == 1073741903 || Vk == 79) Dir = 3; else if (Vk == 1073741904 || Vk == 80) Dir = 2;
	else if (Vk == 1073741905 || Vk == 81) Dir = 1; else if (Vk == 1073741906 || Vk == 82) Dir = 0;
	if (Dir >= 0) { const int32 N = MCFocusArrow(Kids, FocusIdx, Dir, GuiW, GuiH); if (N >= 0) FocusIdx = N; return false; }
	return false;
}

namespace
{
	// ServerReconfigScreen rows (SRS:31-40): vertical LinearLayout spacing 0 (SRS:18; LinearLayout.java:11-13;
	// GridLayout.java:13-14), every cell padding 10 (SRS:32): title cell 9 + 20 = 29 high, button cell 20 + 20 = 40;
	// column width = widest child + 20; the FrameLayout centres the whole column (SRS:43-45).
	struct FReconfigPos { int32 TitleX = 0, TitleY = 0, BtnX = 0, BtnY = 0; };
	FReconfigPos MCReconfigLayout(int32 GuiW, int32 GuiH, int32 TitleW)
	{
		FReconfigPos P;
		const int32 ColW = FMath::Max(TitleW + 20, 150 + 20);                   // cell padding 10 each side (SRS:32)
		const int32 LayoutH = 29 + 40;                                          // title cell + button cell, spacing 0 (SRS:18,32)
		const int32 LX = (int32)(0.5f * (float)(GuiW - ColW));                  // FrameLayout.centerInRectangle (SRS:44; FrameLayout.java:94-95,113-115)
		const int32 LY = (int32)(0.5f * (float)(GuiH - LayoutH));
		P.TitleX = LX + (int32)(0.5f * (float)(ColW - TitleW));                 // alignHorizontallyCenter; the symmetric padding cancels (SRS:32; AbstractLayout.java:73-77)
		P.TitleY = LY + 10;                                                     // first cell, padding 10 (SRS:32)
		P.BtnX = LX + (int32)(0.5f * (float)(ColW - 150));
		P.BtnY = LY + 29 + 10;                                                  // after the title cell 29, then its padding 10 (SRS:32)
		return P;
	}
}

void FMCServerReconfigScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	DisconnectButton.Text = MCPlainText(MCLang(TEXT("menu.disconnect")));       // GUI_DISCONNECT (SRS:35; CommonComponents.java:24)
	DisconnectButton.W = 150; DisconnectButton.H = 20;                         // Button.Builder defaults (Button.java:60-61)
	DisconnectButton.bActive = false;                                          // disconnectButton.active = false (SRS:36)
	DelayTicker = 0;                                                           // delayTicker field default 0 (SRS:17)
}

void FMCServerReconfigScreen::Tick()
{
	DelayTicker++;                                                             // this.delayTicker++ (SRS:50)
	if (DelayTicker == 600) DisconnectButton.bActive = true;                   // == DISCONNECT_TIME 600 (SRS:14,51-53)
}

void FMCServerReconfigScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, false);                                        // server-list flow, no level: menu_background.png (Screen.java:446-456,480-500; MCServerForms.cpp:116)
	const int32 TitleW = MCGui_Width(Title);                                   // StringWidget width = font.width (StringWidget.java:14-16)
	const FReconfigPos P = MCReconfigLayout(GuiW, GuiH, TitleW);
	L.String(Title, P.TitleX, P.TitleY, -1);                                   // StringWidget (SRS:33)
	FMCButton DB = DisconnectButton; DB.X = P.BtnX; DB.Y = P.BtnY; DB.bFocused = FocusIdx == 1; DB.bKeyboard = bKeyboard; DB.Draw(L, Mx, My, NowMs); // the button (SRS:34-36), focused child 1
}

bool FMCServerReconfigScreen::Click(int32 Mx, int32 My)
{
	const int32 TitleW = MCGui_Width(Title);
	const FReconfigPos P = MCReconfigLayout(GuiW, GuiH, TitleW);
	bKeyboard = false;                                                          // the last input type becomes mouse (AW:223-230)
	if (DisconnectButton.Hit(Mx, My))                                          // mouseClicked: isActive && rectangle (AbstractWidget.java:122-125); inactive until the delay (SRS:36)
	{
		FocusIdx = 1;                                                           // the clicked widget takes the focus (CEH:47-52)
		if (Disconnect) Disconnect();                                          // connection.disconnect(ConnectScreen.ABORT_CONNECTION) (SRS:35)
		return true;
	}
	return false;
}

bool FMCServerReconfigScreen::Key(int32 Vk, bool bShift)
{
	bKeyboard = true;                                                          // the last input type becomes keyboard (AW:223-230)
	const FReconfigPos P = MCReconfigLayout(GuiW, GuiH, MCGui_Width(Title));
	// the child order (SRS:33-36): the title StringWidget, then the disconnect button
	const TArray<MCFocusRect> Kids = {
		{ P.TitleX, P.TitleY, MCGui_Width(Title), 9, false },                   // StringWidget active=false (SW:24)
		{ P.BtnX, P.BtnY, 150, 20, DisconnectButton.bActive }                   // the button, inactive until the delay passes (SRS:34-36,51-53)
	};
	// escape does nothing: shouldCloseOnEsc false (SRS:26-28)
	if (Vk == 40 || Vk == 44 || Vk == 88)                                       // isSelection (InputWithModifiers.java:18-20)
	{
		if (FocusIdx == 1 && DisconnectButton.bActive) { if (Disconnect) Disconnect(); return true; } // the focused button onPress (AB:61-71; SRS:35)
	}
	if (Vk == 9)                                                                 // tab (Screen.java:145)
	{
		int32 N = MCFocusTab(Kids, FocusIdx, !bShift);
		if (N < 0) N = MCFocusTab(Kids, -1, !bShift);                            // clearFocus + retry, the wrap around (Screen.java:154-157)
		FocusIdx = N;
		return false;
	}
	int32 Dir = -1;                                                              // the arrows (Screen.java:146-149)
	if (Vk == 1073741903 || Vk == 79) Dir = 3; else if (Vk == 1073741904 || Vk == 80) Dir = 2;
	else if (Vk == 1073741905 || Vk == 81) Dir = 1; else if (Vk == 1073741906 || Vk == 82) Dir = 0;
	if (Dir >= 0) { const int32 N = MCFocusArrow(Kids, FocusIdx, Dir, GuiW, GuiH); if (N >= 0) FocusIdx = N; return false; }
	return false;
}

namespace
{
	// RestrictionsScreen body (RS:43-81): rows stacked with spacing 0 (LinearLayout.java:11-13), each a
	// FocusableTextWidget width 250 (RS:45,52; FocusableTextWidget.java:117-124) with its text split at 250 - 8
	// (RS:52; FTW:99-101,126-129) and centred (RS:56; FTW:41), then its action button width 200 height 20 (RS:58-61);
	// a 10x10 spacer when any restrictions exist (RS:64-66); then the permission status widget (RS:73-81).
	struct MCRSRowPos { int32 TextY = 0, H = 0, BtnY = 0; TArray<FMCRichText> Lines; };
	struct MCRSPos
	{
		int32 TitleX = 0, TitleY = 0;
		int32 ContX = 0, ContY = 0, ContW = 0, ContH = 0, BodyX = 0, BodyW = 250, BodyH = 0;
		int32 PermY = 0, PermH = 0, SetX = 0, DoneX = 0, RowY = 0;
		TArray<MCRSRowPos> Rows;
		TArray<FMCRichText> PermLines;
	};
	MCRSPos MCRSLayout(int32 GuiW, int32 GuiH, const FMCRichText& Title, const TArray<FMCRestrictionsScreen::FRow>& Rows, const FMCRichText& Perm, bool bHasAny)
	{
		MCRSPos P;
		const int32 TitleW = MCGui_Width(Title);
		P.TitleX = (int32)(0.5f * (float)(GuiW - TitleW));                      // header frame align 0.5 (RS:42; HeaderAndFooterLayout.java:33)
		P.TitleY = FMath::RoundToInt(0.5f * (float)(33 - 9));                   // header height 33 (HeaderAndFooterLayout.java:11), StringWidget height 9 (StringWidget.java:15), row middle (MCDialogLayout.cpp:105)
		int32 BodyH = 0;
		for (const FMCRestrictionsScreen::FRow& R : Rows)
		{
			MCRSRowPos RP;
			RP.TextY = BodyH;
			MCGui_Split(R.Display, 242, RP.Lines);                              // maxWidth 250 - padding 4 * 2 (RS:52; FocusableTextWidget.java:99-101)
			RP.H = RP.Lines.Num() * 9 + 8;                                      // height = lines * 9 + padding * 2 (FocusableTextWidget.java:126-129)
			BodyH += RP.H;
			if (R.bHasAction) { RP.BtnY = BodyH; RP.H += 20; BodyH += 20; }     // action button below the text, spacing 0 (RS:58-61; Button.java:12-15)
			P.Rows.Add(MoveTemp(RP));
		}
		if (bHasAny) BodyH += 10;                                               // SpacerElement(10, 10), nothing drawn (RS:64-66)
		MCGui_Split(Perm, 242, P.PermLines);                                    // the permission status widget, same maxWidth (RS:75)
		P.PermH = P.PermLines.Num() * 9 + 8;
		P.PermY = BodyH;
		BodyH += P.PermH;
		const int32 ContentH = GuiH - 33 - 33;                                  // getContentHeight = height - header - footer (RS:31; HeaderAndFooterLayout.java:85-87)
		P.ContW = P.BodyW + 20;                                                 // ReserveStrategy.BOTH: 2 * (scrollbarSpacing 4 + SCROLLBAR_WIDTH 6) (RS:82; ScrollableLayout.java:22,34,95-99)
		P.ContH = FMath::Min(BodyH, ContentH);                                  // setMaxHeight clamps to min(content, maxHeight) (RS:119; ScrollableLayout.java:68-72)
		P.ContX = (int32)(0.5f * (float)(FMath::Max(GuiW, P.ContW) - P.ContW)); // contents frame min width = screen width, child centred (HeaderAndFooterLayout.java:115-116; MCDialogLayout.cpp:288)
		P.ContY = FMath::Min(33 + 30, GuiH - 33 - P.ContH);                     // contentMarginTop 30 (HeaderAndFooterLayout.java:12,117-119)
		P.BodyX = P.ContX + 10;                                                 // content x = container x + scrollbar reserve (ScrollableLayout.java:22; MCDialogLayout.cpp:292-295)
		P.BodyH = BodyH;
		const int32 RowW = 150 + 8 + 150;                                       // XBOX_SETTINGS + GUI_DONE, horizontal spacing 8 (RS:84-88; Button.java:60)
		P.SetX = (int32)(0.5f * (float)(FMath::Max(GuiW, RowW) - RowW));        // footer frame align 0.5 (HeaderAndFooterLayout.java:34; MCDialogLayout.cpp:95)
		P.DoneX = P.SetX + 158;
		P.RowY = GuiH - 33 + FMath::RoundToInt(0.5f * (float)(33 - 20));        // footerFrame setY (HeaderAndFooterLayout.java:114), row middle (MCDialogLayout.cpp:96)
		return P;
	}
}

void FMCRestrictionsScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	Title = MCPlainText(MCLang(TEXT("restrictions_screen.title")));             // TITLE (RS:27)
	SettingsButton.Text = MCPlainText(MCLang(TEXT("options.online.xboxSettings"))); // XBOX_SETTINGS (RS:86; CommonComponents.java:28)
	DoneButton.Text = MCPlainText(MCLang(TEXT("gui.done")));                    // GUI_DONE (RS:88; CommonComponents.java:10)
	SettingsButton.W = 150; SettingsButton.H = 20;                              // Button.Builder defaults (Button.java:60-61)
	DoneButton.W = 150; DoneButton.H = 20;
}

void FMCRestrictionsScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, false);                                        // server-list flow, no level: menu_background.png (Screen.java:446-456,480-500; MCServerForms.cpp:116)
	const MCRSPos P = MCRSLayout(GuiW, GuiH, Title, Rows, PermissionStatus, bHasAnyRestrictions);
	L.String(Title, P.TitleX, P.TitleY, -1);                                   // header StringWidget (RS:42)
	const int32 Off = (int32)ScrollAmount;                                     // verticalOffset -(int)scrollAmount (ScrollableLayout.java:263-266)
	int32 Idx = 1;                                                             // the visit order: title is child 0, then the rows, the permission widget, the footer (HAL:90-93; ScrollableLayout.java:175)
	L.Clip(P.ContX, P.ContY, P.ContX + P.ContW, P.ContY + P.ContH);            // enableScissor at the container (ScrollableLayout.java:185)
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		const MCRSRowPos& RP = P.Rows[i];
		const int32 TY = P.ContY + RP.TextY - Off;
		const int32 FtwH = RP.Lines.Num() * 9 + 8;                            // the FocusableTextWidget height (FocusableTextWidget.java:126-129)
		const int32 FtwIdx = Idx;
		++Idx;                                                                  // the visit order stands whether drawn or culled
		if (Rows[i].bHasAction) ++Idx;                                          // the action button is the next child (RS:58-61)
		if (TY + RP.H >= P.ContY && TY <= P.ContY + P.ContH)                   // child cull (ScrollableLayout.java:187-188)
		{
			// FocusableTextWidget: alwaysShowBorder(false) + BackgroundFill.ON_FOCUS (RS:53-54); focused: black fill then white outline (FocusableTextWidget.java:74-83)
			if (bKeyboard && FocusIdx == FtwIdx)
			{
				L.Fill(P.BodyX + 1, TY, P.BodyX + 250, TY + FtwH, -16777216);  // fill(getX() + 1, getY(), getRight(), getBottom(), ARGB.black) (:74-77)
				L.Fill(P.BodyX, TY, P.BodyX + 250, TY + 1, -1);                // outline(x, y, w, h) white (:81-83; MCDialogDraw.cpp:80-83 precedent)
				L.Fill(P.BodyX, TY + FtwH - 1, P.BodyX + 250, TY + FtwH, -1);
				L.Fill(P.BodyX, TY, P.BodyX + 1, TY + FtwH, -1);
				L.Fill(P.BodyX + 249, TY, P.BodyX + 250, TY + FtwH, -1);
			}
			const int32 MidX = P.BodyX + 250 / 2;                              // setCentered: midX = getX() + getWidth() / 2 int division (RS:56; FocusableTextWidget.java:41)
			int32 LineY = TY + 4;                                              // text y = getY() + padding 4 (FocusableTextWidget.java:16,93-96)
			for (const FMCRichText& Ln : RP.Lines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; } // visitLines CENTER, lineHeight 9 (MultiLineTextWidget.java:57-67)
			if (Rows[i].bHasAction)
			{
				FMCButton AB; AB.Text = Rows[i].ActionTitle; AB.W = 200; AB.H = 20; // width(200) (RS:60; Button.java:12-15)
				AB.X = P.BodyX + (int32)(0.5f * (float)(250 - 200));           // alignHorizontallyCenter in the 250-wide column (RS:44; AbstractLayout.java:73-77)
				AB.Y = P.ContY + RP.BtnY - Off;
				AB.bFocused = FocusIdx == FtwIdx + 1; AB.bKeyboard = bKeyboard; // the focused child (AW:223-230)
				AB.Draw(L, Mx, My, NowMs);
			}
		}
	}
	// The 10x10 spacer between the restrictions and the permission status draws nothing (RS:64-66).
	{
		if (bKeyboard && FocusIdx == Idx)                                      // the permission widget is a FocusableTextWidget too (RS:73-81)
		{
			const int32 PY = P.ContY + P.PermY - Off;
			L.Fill(P.BodyX + 1, PY, P.BodyX + 250, PY + P.PermH, -16777216);   // black fill (FocusableTextWidget.java:74-77)
			L.Fill(P.BodyX, PY, P.BodyX + 250, PY + 1, -1);                    // white outline (:81-83)
			L.Fill(P.BodyX, PY + P.PermH - 1, P.BodyX + 250, PY + P.PermH, -1);
			L.Fill(P.BodyX, PY, P.BodyX + 1, PY + P.PermH, -1);
			L.Fill(P.BodyX + 249, PY, P.BodyX + 250, PY + P.PermH, -1);
		}
		const int32 MidX = P.BodyX + 250 / 2;
		int32 LineY = P.ContY + P.PermY - Off + 4;
		for (const FMCRichText& Ln : P.PermLines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; } // permission status widget (RS:73-81)
		++Idx;
	}
	L.Unclip();                                                                // disableScissor (ScrollableLayout.java:193)
	const int32 MaxScroll = FMath::Max(0, P.BodyH - P.ContH);                  // maxScrollAmount (AbstractScrollArea.java:83-85); nothing drawn when the body fits (disabledScrollerSprite null, AbstractScrollArea.java:119,149)
	if (MaxScroll > 0)
	{
		const int32 BarH = FMath::Clamp((int32)((float)(P.ContH * P.ContH) / (float)P.BodyH), 32, FMath::Max(P.ContH - 8, 32)); // scrollerHeight (AbstractScrollArea.java:99-103), (int) truncates
		const int32 BarX = P.ContX + P.ContW - 6;                              // scrollBarX = getRight() - scrollbarWidth (AbstractScrollArea.java:105-107,12)
		FMCBoxInput::Bar(this, const_cast<FMCRestrictionsScreen*>(this)->ScrollAmount, BarX, P.ContY, P.ContH, MaxScroll, BarH); // the held bar (:38-55)
		const int32 BarY = FMath::Max(P.ContY, (int32)ScrollAmount * (P.ContH - BarH) / MaxScroll + P.ContY); // scrollBarY (AbstractScrollArea.java:109-113)
		L.Sprite(TEXT("widget/scroller_background"), BarX, P.ContY, 6, P.ContH); // extractBackground (AbstractScrollArea.java:136-139)
		L.Sprite(TEXT("widget/scroller"), BarX, BarY, 6, BarH);                 // (:127-129)
	}
	FMCButton SB = SettingsButton; SB.X = P.SetX; SB.Y = P.RowY; SB.bFocused = FocusIdx == Idx; SB.bKeyboard = bKeyboard; SB.Draw(L, Mx, My, NowMs); // XBOX_SETTINGS (RS:86), focused child Idx
	FMCButton DB = DoneButton; DB.X = P.DoneX; DB.Y = P.RowY; DB.bFocused = FocusIdx == Idx + 1; DB.bKeyboard = bKeyboard; DB.Draw(L, Mx, My, NowMs); // GUI_DONE (RS:88)
}

bool FMCRestrictionsScreen::Click(int32 Mx, int32 My)
{
	const MCRSPos P = MCRSLayout(GuiW, GuiH, Title, Rows, PermissionStatus, bHasAnyRestrictions);
	const int32 Off = (int32)ScrollAmount;
	const int32 ABX = P.BodyX + (int32)(0.5f * (float)(250 - 200));            // action button x, centred in the column (RS:44,60)
	bKeyboard = false;                                                         // the last input type becomes mouse (AW:223-230)
	int32 Idx = 1;                                                             // the visit order: title is child 0 (HAL:90-93; ScrollableLayout.java:175)
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		const MCRSRowPos& RP = P.Rows[i];
		const int32 TY = P.ContY + RP.TextY - Off;
		const int32 FtwH = RP.Lines.Num() * 9 + 8;
		if (Mx >= P.BodyX && My >= TY && Mx < P.BodyX + 250 && My < TY + FtwH) // a click on the row widget focuses it (AW:122-137; CEH:47-52)
		{
			FocusIdx = Idx;
			return true;
		}
		++Idx;
		if (Rows[i].bHasAction)
		{
			const int32 ABY = P.ContY + RP.BtnY - Off;
			if (My >= P.ContY && My < P.ContY + P.ContH && Mx >= ABX && My >= ABY && Mx < ABX + 200 && My < ABY + 20) // action button rectangle (AW:122-125)
			{
				FocusIdx = Idx;
				if (RunRowAction) RunRowAction(i);                              // action.runnable().accept(minecraft, previousScreen) (RS:60)
				return true;
			}
			++Idx;
		}
	}
	const int32 PY = P.ContY + P.PermY - Off;
	if (Mx >= P.BodyX && My >= PY && Mx < P.BodyX + 250 && My < PY + P.PermH) // the permission widget click (RS:73-81)
	{
		FocusIdx = Idx;
		return true;
	}
	++Idx;
	if (Mx >= P.SetX && My >= P.RowY && Mx < P.SetX + 150 && My < P.RowY + 20) // XBOX_SETTINGS (RS:86)
	{
		FocusIdx = Idx;
		if (OpenSettings) OpenSettings();                                       // PrivacyConfirmLinkScreen.confirmLinkNow(this, PRIVACY_AND_ONLINE_SETTINGS) (RS:86)
		return true;
	}
	++Idx;
	if (Mx >= P.DoneX && My >= P.RowY && Mx < P.DoneX + 150 && My < P.RowY + 20) // GUI_DONE (RS:88)
	{
		FocusIdx = Idx;
		if (Back) Back();                                                       // onClose -> setScreen(previousScreen) (RS:88,112-114)
		return true;
	}
	return false;
}

bool FMCRestrictionsScreen::Wheel(double Mx, double My, double ScrollY)
{
		const MCRSPos P = MCRSLayout(GuiW, GuiH, Title, Rows, PermissionStatus, bHasAnyRestrictions);
	if (Mx < P.ContX || My < P.ContY || Mx >= P.ContX + P.ContW || My >= P.ContY + P.ContH) return false; // the widget under the mouse gets the wheel
	if (P.BodyH <= P.ContH) return false;                                      // scrollable() = maxScrollAmount > 0 (AbstractScrollArea.java:87-89)
	ScrollAmount = FMath::Clamp(ScrollAmount - ScrollY * 10.0, 0.0, (double)(P.BodyH - P.ContH)); // scrollAmount - scrollY * scrollRate 10, clamped (AbstractScrollArea.java:28-35,66-68; ScrollableLayout.java:34)
	return true;
}

bool FMCRestrictionsScreen::Key(int32 Vk, bool bShift)
{
	bKeyboard = true;                                                            // Screen.keyPressed: navigation only happens for key input (Screen.java:134-165)
	const MCRSPos P = MCRSLayout(GuiW, GuiH, Title, Rows, PermissionStatus, bHasAnyRestrictions);
	const int32 Off = (int32)ScrollAmount;
	TArray<MCFocusRect> Kids;
	MCFocusRect Tr; Tr.X = P.TitleX; Tr.Y = P.TitleY; Tr.W = MCGui_Width(Title); Tr.H = 9; Tr.bActive = false; // the title is child 0 and never focusable (SW:24)
	Kids.Add(Tr);
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		MCFocusRect R;
		R.X = P.BodyX; R.Y = P.ContY + P.Rows[i].TextY - Off; R.W = 250; R.H = P.Rows[i].Lines.Num() * 9 + 8;
		Kids.Add(R);                                                              // the row widget (RS:44)
		if (Rows[i].bHasAction)
		{
			MCFocusRect A;
			A.X = P.BodyX + (int32)(0.5f * (float)(250 - 200));
			A.Y = P.ContY + P.Rows[i].BtnY - Off;
			A.W = 200; A.H = 20;
			Kids.Add(A);                                                          // the action button (RS:47,60)
		}
	}
	MCFocusRect Pr; Pr.X = P.BodyX; Pr.Y = P.ContY + P.PermY - Off; Pr.W = 250; Pr.H = P.PermH;
	Kids.Add(Pr);                                                                // the permission widget (RS:73-81)
	const int32 SetIdx = Kids.Num();
	MCFocusRect Sb; Sb.X = P.SetX; Sb.Y = P.RowY; Sb.W = 150; Sb.H = 20;
	Kids.Add(Sb);                                                                // XBOX_SETTINGS button (RS:86)
	MCFocusRect Db; Db.X = P.DoneX; Db.Y = P.RowY; Db.W = 150; Db.H = 20;
	Kids.Add(Db);                                                                // GUI_DONE button (RS:88)
	if (Vk == 41)                                                                // escape (InputWithModifiers.java:26-28)
	{
		if (Back) Back();                                                        // onClose -> setScreen(previousScreen) (RS:112-114)
		return true;
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                       // Enter / Space / KP enter (AbstractButton.java:66-70)
	{
		if (FocusIdx == SetIdx)
		{
			if (OpenSettings) OpenSettings();                                    // the settings button presses (RS:86)
			return true;
		}
		if (FocusIdx == SetIdx + 1)
		{
			if (Back) Back();                                                    // the done button presses (RS:88)
			return true;
		}
		// the row and permission widgets are FocusableTextWidgets: Enter does not press them and they are not clickable here (FTW:150-160)
		return false;
	}
	int32 Dir = -1;
	if (Vk == 1073741903 || Vk == 79) Dir = 3;                                  // arrow right (GLFW + legacy)
	else if (Vk == 1073741904 || Vk == 80) Dir = 2;                             // arrow left
	else if (Vk == 1073741905 || Vk == 81) Dir = 1;                             // arrow down
	else if (Vk == 1073741906 || Vk == 82) Dir = 0;                             // arrow up
	if (Vk == 9)                                                                // tab (Screen.java:146-155)
	{
		int32 N = MCFocusTab(Kids, FocusIdx, !bShift);
		if (N < 0) N = MCFocusTab(Kids, -1, !bShift);                           // no path: clear the focus and retry (Screen.java:152-154)
		FocusIdx = N;                                                            // a failed retry clears it, like setFocused(null)
		return false;
	}
	if (Dir >= 0)                                                               // arrow navigation (Screen.java:156-163)
	{
		const int32 N = MCFocusArrow(Kids, FocusIdx, Dir, GuiW, GuiH);
		if (N >= 0) FocusIdx = N;                                                // the focus stays when there is no path (CEH:178-192)
	}
	return false;
}