// MCConfirmScreens.cpp — Q179: ConfirmScreen.java, ConfirmLinkScreen.java, AlertScreen.java, GenericWaitingScreen.java,
// NoticeWithLinkScreen.java (CL/gui/screens). Layout numbers cross-checked against FMCWarningScreen (Gui/MCDialogWait.cpp:39-73).
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCGuiDraw.h"   // MCGui_Split / MCGui_Head / MCGui_Width (MCGuiDraw.h:14-17)
#include "Gui/MCTooltip.h"   // MCLang (MCTooltip.h:28)
#include "HAL/PlatformApplicationMisc.h" // FPlatformApplicationMisc::ClipboardCopy

namespace
{
	// Message rows: Font.split at MaxWidth, capped at MaxRows with "..." appended to the last row
	// (ConfirmScreen.java:68 setMaxRows(15); MultiLineLabel.java:75-90).
	void MCSplitRows(const FMCRichText& Text, int32 MaxWidth, int32 MaxRows, TArray<FMCRichText>& Out)
	{
		MCGui_Split(Text, MaxWidth, Out);
		if (Out.Num() > MaxRows)
		{
			FMCRichText Last = MCGui_Head(Out[MaxRows - 1], MCGui_Width(Out[MaxRows - 1]) - MCGui_Width(MCPlainText(TEXT("...")))); // truncated last line clipped by the width of "..." (MultiLineLabel.java:85-86)
			FMCTextRun Ell; Ell.Text = TEXT("..."); Last.Add(Ell); // ELLIPSIS appended (MultiLineLabel.java:87-90)
			Out[MaxRows - 1] = MoveTemp(Last);
			Out.RemoveAt(MaxRows, Out.Num() - MaxRows);
		}
	}

	// ConfirmScreen rows (ConfirmScreen.java:45-56): title (9), message (lines * 9), ExtraH of extra rows (warning line,
	// each 9 high plus its spacing 8), button row (paddingTop 16 + 20), spacing 8 (:17,48-53), layout centred (:60-61).
	struct MCCRPos { int32 LX = 0, ColW = 0, TitleX = 0, TitleY = 0, MidX = 0, MsgWid = 0, MsgY = 0, YesX = 0, YesY = 0; TArray<FMCRichText> Lines; };
	MCCRPos MCCRLayout(int32 GuiW, int32 GuiH, int32 RowW, const FMCRichText& Title, const FMCRichText& Message, int32 MaxW, int32 MaxRows, int32 ExtraH)
	{
		MCCRPos P;
		MCSplitRows(Message, MaxW, MaxRows, P.Lines);
		int32 Widest = 0;
		for (const FMCRichText& Ln : P.Lines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
		const int32 MsgWid = FMath::Min(MaxW, Widest);                      // getWidth = min(maxWidth, widest line) (MultiLineLabel.java:104-107)
		const int32 MsgH = P.Lines.Num() * 9;                               // getHeight = lineCount * 9 (MultiLineTextWidget.java:52-54)
		const int32 TitleW = MCGui_Width(Title);                            // title StringWidget width = font.width (StringWidget.java:14-16)
		const int32 ColW = FMath::Max(TitleW, FMath::Max(MsgWid, RowW));    // single-column grid width (GridLayout.java:87)
		const int32 LayoutH = MsgH + 9 + 8 + 8 + ExtraH + 16 + 20;          // row heights 9 + msgH + ExtraH + (16 + 20), spacings of 8 (ConfirmScreen.java:17,48-52)
		const int32 LX = (int32)(0.5f * (float)(GuiW - ColW));              // FrameLayout.centerInRectangle: (int)Mth.lerp(0.5F, 0, len - wid) (ConfirmScreen.java:60-61; FrameLayout.java:94-95,113-115)
		const int32 LY = (int32)(0.5f * (float)(GuiH - LayoutH));
		P.LX = LX; P.ColW = ColW;
		P.TitleX = LX + (int32)(0.5f * (float)(ColW - TitleW));             // alignHorizontallyCenter (ConfirmScreen.java:47; AbstractLayout.java:73-77)
		P.TitleY = LY;                                                      // first row offset 0 (GridLayout.java:62-66)
		P.MsgWid = MsgWid;
		P.MidX = LX + (int32)(0.5f * (float)(ColW - MsgWid)) + MsgWid / 2;  // setCentered: midX = getX() + getWidth() / 2 int division (MultiLineTextWidget.java:62-64)
		P.MsgY = LY + 9 + 8;                                                // second row after title height 9 + spacing 8 (GridLayout.java:64-66)
		P.YesX = LX + (int32)(0.5f * (float)(ColW - RowW));
		P.YesY = LY + 9 + 8 + MsgH + 8 + ExtraH + 16;                       // button row after the extra rows + the cell's paddingTop 16 (ConfirmScreen.java:52)
		return P;
	}

	// Q401 ConfirmScreen nav items: yes (payload 0), no (payload 1) on the button row (ConfirmScreen.java:51,72-73).
	void MCCRConfirmNav(FMCFocusNav& Nav, int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message, const FMCButton& YesButton, const FMCButton& NoButton)
	{
		const MCCRPos P = MCCRLayout(GuiW, GuiH, YesButton.W + 4 + NoButton.W, Title, Message, GuiW - 50, 15, 0); // the same layout as Draw
		Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;                             // Screen.getRectangle (Screen.java:711-713)
		Nav.Items.Reset();
		Nav.Items.Add({ P.YesX, P.YesY, YesButton.W, YesButton.H, YesButton.bActive, 0 });
		Nav.Items.Add({ P.YesX + YesButton.W + 4, P.YesY, NoButton.W, NoButton.H, NoButton.bActive, 1 });
	}

	// Q401 ConfirmLinkScreen nav items: open (0) / copy (1) / no (2), 100 wide, spacing 4 (ConfirmLinkScreen.java:62-67).
	void MCCLinkNav(FMCFocusNav& Nav, int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message, bool bTrusted, const FMCButton& YesButton, const FMCButton& CopyButton, const FMCButton& NoButton)
	{
		const MCCRPos P = MCCRLayout(GuiW, GuiH, 100 * 3 + 4 * 2, Title, Message, GuiW - 50, 15, bTrusted ? 0 : 9 + 8); // the same layout as Draw
		Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;
		Nav.Items.Reset();
		Nav.Items.Add({ P.YesX, P.YesY, 100, 20, YesButton.bActive, 0 });
		Nav.Items.Add({ P.YesX + 104, P.YesY, 100, 20, CopyButton.bActive, 1 });
		Nav.Items.Add({ P.YesX + 208, P.YesY, 100, 20, NoButton.bActive, 2 });
	}
}

void FMCConfirmScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	Nav.Items.Reset(); Nav.Focused = -1;                                    // Q401: the focus starts empty each time the screen opens (Screen.clearFocus, Screen.java:192-197)
	YesText = MCPlainText(MCLang(TEXT("gui.yes")));                         // default yesButtonComponent = GUI_YES (ConfirmScreen.java:26; CommonComponents.java:12)
	NoText = MCPlainText(MCLang(TEXT("gui.no")));                           // default noButtonComponent = GUI_NO (ConfirmScreen.java:26; CommonComponents.java:14)
	YesButton.W = 150; YesButton.H = 20;                                    // Button.Builder default width/height (Button.java:60-61)
	NoButton.W = 150; NoButton.H = 20;
	YesButton.Text = YesText; NoButton.Text = NoText;
}

void FMCConfirmScreen::SetDelay(int32 Delay)
{
	DelayTicker = Delay;                                                    // setDelay (ConfirmScreen.java:76-80)
	YesButton.bActive = false;                                              // yesButton.active = false (:78)
	NoButton.bActive = false;                                               // noButton.active = false (:79)
}

void FMCConfirmScreen::Tick()
{
	if (--DelayTicker == 0)                                                  // tick: if (--delayTicker == 0) (ConfirmScreen.java:83-89)
	{
		YesButton.bActive = true;                                           // yesButton.active = true (:86)
		NoButton.bActive = true;                                            // noButton.active = true (:87)
	}
}

void FMCConfirmScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, bInWorld);                                  // extractBackground: not an in-game screen (Screen.java:446-456,525-527)
	const MCCRPos P = MCCRLayout(GuiW, GuiH, YesButton.W + 4 + NoButton.W, Title, Message, GuiW - 50, 15, 0); // spacing 4 (ConfirmScreen.java:51), maxRows 15 (:68)
	L.String(Title, P.TitleX, P.TitleY, -1);                                // title StringWidget (ConfirmScreen.java:48; StringWidget.java:58-76)
	int32 LineY = P.MsgY;
	for (const FMCRichText& Ln : P.Lines) { L.Centered(Ln, P.MidX, LineY, -1); LineY += 9; } // visitLines CENTER, lineHeight 9 (MultiLineTextWidget.java:57-67)
	FMCButton Yes = YesButton; Yes.Text = YesText; Yes.X = P.YesX; Yes.Y = P.YesY; // Q401: the focused button draws highlighted like mouse-over (AW:223-230; the MCDeathScreen.cpp:360-361 pattern)
	Yes.bKeyboard = bKeyboardNav; Yes.bFocused = bKeyboardNav && Nav.Focused == 0;
	FMCButton No = NoButton; No.Text = NoText; No.X = P.YesX + YesButton.W + 4; No.Y = P.YesY; // noButton, horizontal spacing 4 (:51,73)
	No.bKeyboard = bKeyboardNav; No.bFocused = bKeyboardNav && Nav.Focused == 1;
	Yes.Draw(L, Mx, My, NowMs);                                             // yesButton added first (ConfirmScreen.java:72)
	No.Draw(L, Mx, My, NowMs);
}

bool FMCConfirmScreen::Click(int32 Mx, int32 My)
{
	const MCCRPos P = MCCRLayout(GuiW, GuiH, YesButton.W + 4 + NoButton.W, Title, Message, GuiW - 50, 15, 0);
	FMCButton Yes = YesButton; Yes.X = P.YesX; Yes.Y = P.YesY;
	if (Yes.Hit(Mx, My))                                                    // mouseClicked: isActive && areCoordinatesInRectangle (AbstractWidget.java:122-125)
	{
		if (Callback) Callback(true);                                       // callback.accept(true) (ConfirmScreen.java:72)
		return true;
	}
	FMCButton No = NoButton; No.X = P.YesX + YesButton.W + 4; No.Y = P.YesY;
	if (No.Hit(Mx, My))
	{
		if (Callback) Callback(false);                                      // callback.accept(false) (:73)
		return true;
	}
	return false;
}

void FMCConfirmScreen::SetInitialFocus()
{
	MCCRConfirmNav(Nav, GuiW, GuiH, Title, Message, YesButton, NoButton);
	if (bKeyboardNav) Nav.Tab(true);                                        // setInitialFocus (Screen.java:175-183): a forward Tab from no focus marks the first active button
}

bool FMCConfirmScreen::Key(int32 Vk, bool bShift)
{
	MCCRConfirmNav(Nav, GuiW, GuiH, Title, Message, YesButton, NoButton);   // Q401: rebuild the items, the geometry depends on the message (ConfirmScreen.java:45-56)
	bKeyboardNav = true;                                                    // the last input was the keyboard: the focused button draws highlighted (AW:223-230)
	if (Vk == 41)                                                           // escape (InputWithModifiers.java:26-28)
	{
		if (DelayTicker <= 0)                                               // hasPressedEscape (ConfirmScreen.java:106-108); shouldCloseOnEsc false (:92-94)
		{
			if (Callback) Callback(false);                                  // callback.accept(false) (:99)
			return true;
		}
		return false;
	}
	if (Vk == 9 || Vk == 43) { Nav.Tab(Vk == 9 && !bShift); return false; } // Tab navigation (Screen.java:144-145,152-161); Java returns false after a focus change (:164)
	if (Vk >= 1073741903 && Vk <= 1073741906)                               // the arrows (Screen.java:146-149): ...903 RIGHT, ...904 LEFT, ...905 DOWN, ...906 UP
	{
		Nav.Arrow(3 - (Vk - 1073741903));                                   // direction codes 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9)
		return false;                                                       // (:164)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                    // isSelection: enter / space / keypad enter (InputWithModifiers.java:18-20)
	{
		const int32 Idx = Nav.PressSelection();                             // the focused button is pressed when active (AbstractButton.java:61-71); inactive buttons are skipped (AW:164-170)
		if (Idx == 0) { if (Callback) Callback(true); return true; }        // yesButton onPress (ConfirmScreen.java:72)
		if (Idx == 1) { if (Callback) Callback(false); return true; }       // noButton onPress (:73)
	}
	return false;
}

void FMCConfirmLinkScreen::Open(int32 W, int32 H, const FString& InUrl, bool bInTrusted)
{
	GuiW = W; GuiH = H; Url = InUrl; bTrusted = bInTrusted;                 // url (:18), trusted (:21)
	Nav.Items.Reset(); Nav.Focused = -1;                                    // Q401: the focus starts empty each time the screen opens (Screen.clearFocus, Screen.java:192-197)
	Message = MCPlainText(MCLang(bInTrusted ? TEXT("chat.link.confirmTrusted") : TEXT("chat.link.confirm")) + TEXT(" ") + InUrl); // confirmMessage + SPACE + literal url (:22,39-45; CommonComponents.java:32-36)
	YesText = MCPlainText(MCLang(bInTrusted ? TEXT("chat.link.open") : TEXT("gui.yes"))); // yesButtonComponent (ConfirmLinkScreen.java:33; CommonComponents.java:21,12)
	CopyText = MCPlainText(MCLang(TEXT("chat.copy")));                      // GUI_COPY_TO_CLIPBOARD (:63; CommonComponents.java:22)
	NoText = MCPlainText(MCLang(bInTrusted ? TEXT("gui.cancel") : TEXT("gui.no"))); // noButtonComponent (:22,26; CommonComponents.java:11,14)
	YesButton.Text = YesText; CopyButton.Text = CopyText; NoButton.Text = NoText;
	YesButton.W = 100; CopyButton.W = 100; NoButton.W = 100;                // width(100) (:62-67)
	YesButton.H = 20; CopyButton.H = 20; NoButton.H = 20;                   // DEFAULT_HEIGHT (Button.java:15,61)
}

void FMCConfirmLinkScreen::CopyToClipboard() const
{
	FPlatformApplicationMisc::ClipboardCopy(*Url);                          // ConfirmLinkScreen.java:70-72
}

void FMCConfirmLinkScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                                           // extractBackground: not an in-game screen (Screen.java:446-456,525-527)
	const int32 RowW = 100 * 3 + 4 * 2;                                     // three 100-wide buttons, horizontal spacing 4 (ConfirmLinkScreen.java:62-67; ConfirmScreen.java:51)
	const int32 ExtraH = bTrusted ? 0 : 9 + 8;                              // showWarning = !trusted (:35): warning StringWidget height 9 (StringWidget.java:15) + spacing 8 (:54-58)
	const MCCRPos P = MCCRLayout(GuiW, GuiH, RowW, Title, Message, GuiW - 50, 15, ExtraH);
	L.String(Title, P.TitleX, P.TitleY, -1);                                // title StringWidget (ConfirmScreen.java:48)
	int32 LineY = P.MsgY;
	for (const FMCRichText& Ln : P.Lines) { L.Centered(Ln, P.MidX, LineY, -1); LineY += 9; } // message (:68)
	if (!bTrusted)                                                          // addAdditionalText: the warning line (ConfirmLinkScreen.java:54-58)
	{
		FMCRichText Warn = MCPlainText(MCLang(TEXT("chat.link.warning")));  // WARNING_TEXT (ConfirmLinkScreen.java:16)
		if (Warn.Num()) { Warn[0].bHasColor = true; Warn[0].Color = -13108 & 0xFFFFFF; } // withColor(-13108) (:16)
		L.String(Warn, P.LX + (int32)(0.5f * (float)(P.ColW - MCGui_Width(Warn))), P.MsgY + FMath::Max(0, P.Lines.Num() * 9) + 8, -1); // StringWidget centred in the column after the message row + spacing 8
	}
	FMCButton BtnYes = YesButton; BtnYes.X = P.YesX; BtnYes.Y = P.YesY; BtnYes.bKeyboard = bKeyboardNav; BtnYes.bFocused = bKeyboardNav && Nav.Focused == 0; BtnYes.Draw(L, Mx, My, NowMs);           // yes button (ConfirmLinkScreen.java:62); Q401 focus highlight (AW:223-230)
	FMCButton BtnCopy = CopyButton; BtnCopy.X = P.YesX + 104; BtnCopy.Y = P.YesY; BtnCopy.bKeyboard = bKeyboardNav; BtnCopy.bFocused = bKeyboardNav && Nav.Focused == 1; BtnCopy.Draw(L, Mx, My, NowMs); // copy button, spacing 4 (ConfirmScreen.java:51; ConfirmLinkScreen.java:63-66)
	FMCButton BtnNo = NoButton; BtnNo.X = P.YesX + 208; BtnNo.Y = P.YesY; BtnNo.bKeyboard = bKeyboardNav; BtnNo.bFocused = bKeyboardNav && Nav.Focused == 2; BtnNo.Draw(L, Mx, My, NowMs);          // no button (:67)
}

bool FMCConfirmLinkScreen::Click(int32 Mx, int32 My)
{
	const int32 RowW = 100 * 3 + 4 * 2;
	const int32 ExtraH = bTrusted ? 0 : 9 + 8;
	const MCCRPos P = MCCRLayout(GuiW, GuiH, RowW, Title, Message, GuiW - 50, 15, ExtraH);
	FMCButton BtnYes = YesButton; BtnYes.X = P.YesX; BtnYes.Y = P.YesY;
	if (BtnYes.Hit(Mx, My))                                                 // mouseClicked (AbstractWidget.java:122-125)
	{
		if (OnOpen) OnOpen();                                               // yes -> callback.accept(true) (ConfirmLinkScreen.java:62)
		return true;
	}
	FMCButton BtnCopy = CopyButton; BtnCopy.X = P.YesX + 104; BtnCopy.Y = P.YesY;
	if (BtnCopy.Hit(Mx, My))
	{
		CopyToClipboard();                                                  // copyToClipboard() first (ConfirmLinkScreen.java:63-66)
		if (OnCopy) OnCopy();                                               // then callback.accept(false) (:65)
		return true;
	}
	FMCButton BtnNo = NoButton; BtnNo.X = P.YesX + 208; BtnNo.Y = P.YesY;
	if (BtnNo.Hit(Mx, My))
	{
		if (OnNo) OnNo();                                                   // no -> callback.accept(false) (:67)
		return true;
	}
	return false;
}

void FMCConfirmLinkScreen::SetInitialFocus()
{
	MCCLinkNav(Nav, GuiW, GuiH, Title, Message, bTrusted, YesButton, CopyButton, NoButton);
	if (bKeyboardNav) Nav.Tab(true);                                        // setInitialFocus (Screen.java:175-183): a forward Tab from no focus marks the first active button
}

bool FMCConfirmLinkScreen::Key(int32 Vk, bool bShift)
{
	MCCLinkNav(Nav, GuiW, GuiH, Title, Message, bTrusted, YesButton, CopyButton, NoButton); // Q401: rebuild the items (ConfirmLinkScreen.java:62-67)
	bKeyboardNav = true;                                                    // the last input was the keyboard (AW:223-230)
	if (Vk == 41)                                                           // escape (InputWithModifiers.java:26-28)
	{
		if (OnNo) OnNo();                                                   // hasPressedEscape holds (delayTicker never set, ConfirmScreen.java:97-108) -> callback.accept(false)
		return true;
	}
	if (Vk == 9 || Vk == 43) { Nav.Tab(Vk == 9 && !bShift); return false; } // Tab navigation (Screen.java:144-145,152-161); Java returns false after a focus change (:164)
	if (Vk >= 1073741903 && Vk <= 1073741906)                               // the arrows (Screen.java:146-149)
	{
		Nav.Arrow(3 - (Vk - 1073741903));                                   // 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9)
		return false;                                                       // (:164)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                    // isSelection (InputWithModifiers.java:18-20; AbstractButton.java:61-71)
	{
		const int32 Idx = Nav.PressSelection();                             // inactive buttons are skipped (AW:164-170)
		if (Idx == 0) { if (OnOpen) OnOpen(); return true; }                // yes -> callback.accept(true) (ConfirmLinkScreen.java:62)
		if (Idx == 1) { CopyToClipboard(); if (OnCopy) OnCopy(); return true; } // copyToClipboard() then callback.accept(false) (:63-66)
		if (Idx == 2) { if (OnNo) OnNo(); return true; }                    // no -> callback.accept(false) (:67)
	}
	return false;
}

namespace
{
	// AlertScreen init: message split at width - 50 with no row cap (AlertScreen.java:39), button y =
	// clamp(90 + lineCount * 9 + 12, height / 6 + 96, height - 24) (:40-41, int division), button 150 wide at (width - 150) / 2 (:42-43).
	struct MCAAlertPos { int32 BtnX = 0, BtnY = 0; TArray<FMCRichText> Lines; };
	MCAAlertPos MCAAlertLayout(int32 GuiW, int32 GuiH, const FMCRichText& Message)
	{
		MCAAlertPos P;
		MCGui_Split(Message, GuiW - 50, P.Lines);                           // MultiLineLabel.create(this.font, this.messageText, this.width - 50) (AlertScreen.java:39)
		const int32 TextHeight = P.Lines.Num() * 9;                         // :40
		P.BtnY = FMath::Clamp(90 + TextHeight + 12, GuiH / 6 + 96, GuiH - 24); // Math.clamp (:41)
		P.BtnX = (GuiW - 150) / 2;                                           // bounds x (:43)
		return P;
	}

	// Q401 AlertScreen nav item: the single ok button, payload 0 (AlertScreen.java:43).
	void MCAAlertNav(FMCFocusNav& Nav, int32 GuiW, int32 GuiH, const FMCRichText& Message, const FMCButton& OkButton)
	{
		const MCAAlertPos P = MCAAlertLayout(GuiW, GuiH, Message);           // the same layout as Draw
		Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;
		Nav.Items.Reset();
		Nav.Items.Add({ P.BtnX, P.BtnY, 150, 20, OkButton.bActive, 0 });
	}
}

void FMCAlertScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	Nav.Items.Reset(); Nav.Focused = -1;                                    // Q401: the focus starts empty each time the screen opens (Screen.clearFocus, Screen.java:192-197)
	OkText = MCPlainText(MCLang(TEXT("gui.back")));                         // default okButton = GUI_BACK (AlertScreen.java:20; CommonComponents.java:18)
	OkButton.W = 150; OkButton.H = 20;                                      // buttonWidth 150, height 20 (AlertScreen.java:42-43)
	OkButton.Text = OkText;
}

void FMCAlertScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                                           // extractBackground: not an in-game screen (Screen.java:446-456,525-527)
	const MCAAlertPos P = MCAAlertLayout(GuiW, GuiH, Message);
	L.Centered(Title, GuiW / 2, 70, -1);                                    // centeredText(font, title, width / 2, 70, -1) (AlertScreen.java:50)
	int32 LineY = 90;                                                       // LABEL_Y = 90 (:12,51)
	for (const FMCRichText& Ln : P.Lines) { L.Centered(Ln, GuiW / 2, LineY, -1); LineY += 9; } // visitLines CENTER, width / 2, 90, lineHeight 9 (:51)
	FMCButton BtnOk = OkButton; BtnOk.X = P.BtnX; BtnOk.Y = P.BtnY; BtnOk.bKeyboard = bKeyboardNav; BtnOk.bFocused = bKeyboardNav && Nav.Focused == 0; // Q401 focus highlight (AW:223-230); the ok button (:43)
	BtnOk.Draw(L, Mx, My, NowMs);
}

bool FMCAlertScreen::Click(int32 Mx, int32 My)
{
	const MCAAlertPos P = MCAAlertLayout(GuiW, GuiH, Message);
	FMCButton BtnOk = OkButton; BtnOk.X = P.BtnX; BtnOk.Y = P.BtnY;
	if (BtnOk.Hit(Mx, My))                                                  // mouseClicked (AbstractWidget.java:122-125)
	{
		if (Callback) Callback();                                           // AlertScreen.java:43
		return true;
	}
	return false;
}

void FMCAlertScreen::SetInitialFocus()
{
	MCAAlertNav(Nav, GuiW, GuiH, Message, OkButton);
	if (bKeyboardNav) Nav.Tab(true);                                        // setInitialFocus (Screen.java:175-183): a forward Tab from no focus marks the first active button
}

bool FMCAlertScreen::Key(int32 Vk, bool bShift)
{
	MCAAlertNav(Nav, GuiW, GuiH, Message, OkButton);                        // Q401: rebuild the item (AlertScreen.java:43)
	bKeyboardNav = true;                                                    // the last input was the keyboard (AW:223-230)
	if (Vk == 41)                                                           // escape (InputWithModifiers.java:26-28)
	{
		if (!bShouldCloseOnEsc) return false;                               // shouldCloseOnEsc field (AlertScreen.java:17,55-57)
		if (OnClose) OnClose();                                             // Screen.onClose on escape; empty = the caller just closes
		return true;
	}
	if (Vk == 9 || Vk == 43) { Nav.Tab(Vk == 9 && !bShift); return false; } // Tab navigation (Screen.java:144-145,152-161); Java returns false after a focus change (:164)
	if (Vk >= 1073741903 && Vk <= 1073741906)                               // the arrows (Screen.java:146-149)
	{
		Nav.Arrow(3 - (Vk - 1073741903));                                   // 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9)
		return false;                                                       // (:164)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                    // isSelection (InputWithModifiers.java:18-20; AbstractButton.java:61-71)
	{
		if (Nav.PressSelection() == 0) { if (Callback) Callback(); return true; } // AlertScreen.java:43
	}
	return false;
}

namespace
{
	// Q401 GenericWaitingScreen nav item: the button when shown, payload 0, at the init position
	// (GenericWaitingScreen.java:63-73); the disabled ticks leave it inactive so Tab skips it (AW:164-170).
	void MCGWNav(FMCFocusNav& Nav, int32 GuiW, int32 GuiH, const FMCRichText& MessageText, bool bShowButton, bool bButtonActive)
	{
		Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;
		Nav.Items.Reset();
		if (bShowButton)                                                     // showButton (:70)
		{
			TArray<FMCRichText> Lines; MCGui_Split(MessageText, 360, Lines); // the same message as init (:16,59)
			const int32 LineCount = Lines.Num() + 1;                        // lineCount = getLineCount() + 1 (:67)
			const int32 ButtonY = FMath::Min(120 + FMath::Max(LineCount, 5) * 9, GuiH - 40); // (:68-69)
			Nav.Items.Add({ (GuiW - 150) / 2, ButtonY, 150, 20, bButtonActive, 0 });
		}
	}
}

FMCGenericWaitingScreen FMCGenericWaitingScreen::CreateWaitingWithoutButton(const FMCRichText& InTitle, const FMCRichText& InMessage)
{
	FMCGenericWaitingScreen S;                                              // createWaitingWithoutButton (GenericWaitingScreen.java:27-29)
	S.Title = InTitle; S.bShowLoadingDots = true; S.MessageText = InMessage; // showLoadingDots true, messageText (:28)
	S.ButtonLabel = MCPlainText(FString());                                 // Component.empty() (:28)
	S.bShowButton = false; S.bCloseOnEscape = false;                        // showButton false, closeOnEscape false (:28)
	S.Button.Text = S.ButtonLabel; S.Button.W = 150; S.Button.H = 20;       // buttonWidth 150, buttonHeight 20 (:65-66)
	return S;
}

FMCGenericWaitingScreen FMCGenericWaitingScreen::CreateWaiting(const FMCRichText& InTitle, const FMCRichText& InButtonLabel, const TFunction<void()>& InCallback)
{
	FMCGenericWaitingScreen S;                                              // createWaiting (GenericWaitingScreen.java:31-33)
	S.Title = InTitle; S.bShowLoadingDots = true; S.MessageText = MCPlainText(FString()); // showLoadingDots true, message empty (:32)
	S.ButtonLabel = InButtonLabel; S.ButtonCallback = InCallback;           // buttonLabel, buttonCallback (:32)
	S.bShowButton = true; S.bCloseOnEscape = false;                        // showButton true, closeOnEscape false (:32)
	S.Button.Text = S.ButtonLabel; S.Button.W = 150; S.Button.H = 20;       // buttonWidth 150, buttonHeight 20 (:65-66)
	return S;
}

FMCGenericWaitingScreen FMCGenericWaitingScreen::CreateCompleted(const FMCRichText& InTitle, const FMCRichText& InMessage, const FMCRichText& InButtonLabel, const TFunction<void()>& InCallback)
{
	FMCGenericWaitingScreen S;                                              // createCompleted (GenericWaitingScreen.java:35-39)
	S.Title = InTitle; S.bShowLoadingDots = false; S.MessageText = InMessage; // showLoadingDots false, messageText (:38)
	S.ButtonLabel = InButtonLabel; S.ButtonCallback = InCallback;           // buttonLabel, buttonCallback (:38)
	S.DisableButtonTicks = 20;                                             // disableButtonTicks 20 (:38)
	S.bShowButton = true; S.bCloseOnEscape = true;                         // showButton true, closeOnEscape true (:38)
	S.Button.Text = S.ButtonLabel; S.Button.W = 150; S.Button.H = 20;       // buttonWidth 150, buttonHeight 20 (:65-66)
	return S;
}

void FMCGenericWaitingScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;                                                     // size only; the callbacks are set by the factories or the caller
	Nav.Items.Reset(); Nav.Focused = -1;                                    // Q401: the focus starts empty each time the screen opens (Screen.clearFocus, Screen.java:192-197)
}

void FMCGenericWaitingScreen::Tick()
{
	if (DisableButtonTicks > 0) DisableButtonTicks--;                       // tick (GenericWaitingScreen.java:76-80)
	if (bShowButton)                                                        // if (this.button != null) (:81)
	{
		bButtonActive = DisableButtonTicks == 0;                            // :82
		Button.bActive = bButtonActive;
	}
}

void FMCGenericWaitingScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                                           // extractBackground: not an in-game screen (Screen.java:446-456,525-527)
	L.Centered(Title, GuiW / 2, 80, -1);                                    // centeredText title at y 80 (GenericWaitingScreen.java:14,90)
	int32 MessageY = 120;                                                   // MESSAGE_Y = 120 (:15,91)
	if (bShowLoadingDots)                                                   // showLoadingDots (:92)
	{
		static const TCHAR* Frames[4] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; // FRAMES (LoadingDotsText.java:4)
		const int64 Frame = (int64)(NowMs / 300.0) % 4;                     // (int)(timeMs / 300L % FRAMES.length) (LoadingDotsText.java:8), long division then % 4
		L.Centered(MCPlainText(Frames[Frame]), GuiW / 2, MessageY, -6250336); // centeredText(loadingDots, width / 2, messageY, -6250336) (GenericWaitingScreen.java:94)
		MessageY += 9 + 3;                                                  // messageY += 9 + 3 (:95)
	}
	TArray<FMCRichText> Lines; MCGui_Split(MessageText, 360, Lines);        // MultiLineLabel.create(font, messageText, 360) (:16,59)
	int32 LineY = MessageY;
	for (const FMCRichText& Ln : Lines) { L.Centered(Ln, GuiW / 2, LineY, -1); LineY += 9; } // visitLines CENTER, width / 2, messageY, lineHeight 9 (:98)
	if (bShowButton)                                                        // showButton (:70)
	{
		const int32 LineCount = Lines.Num() + 1;                            // :67
		const int32 ButtonY = FMath::Min(120 + FMath::Max(LineCount, 5) * 9, GuiH - 40); // messageButtonSpacing = max(lineCount, 5) * 9; buttonY = min(120 + spacing, height - 40) (:68-69)
		FMCButton Btn = Button; Btn.X = (GuiW - 150) / 2; Btn.Y = ButtonY; Btn.bKeyboard = bKeyboardNav; Btn.bFocused = bKeyboardNav && Nav.Focused == 0; // Q401 focus highlight (AW:223-230); bounds((width - 150) / 2, buttonY, 150, 20) (:65-66,71)
		Btn.Draw(L, Mx, My, NowMs);
	}
}

bool FMCGenericWaitingScreen::Click(int32 Mx, int32 My)
{
	if (!bShowButton) return false;                                         // no button widget (GenericWaitingScreen.java:70-72)
	TArray<FMCRichText> Lines; MCGui_Split(MessageText, 360, Lines);        // the same message as init (:59,67)
	const int32 LineCount = Lines.Num() + 1;
	const int32 ButtonY = FMath::Min(120 + FMath::Max(LineCount, 5) * 9, GuiH - 40); // (:68-69)
	FMCButton Btn = Button; Btn.X = (GuiW - 150) / 2; Btn.Y = ButtonY;
	if (Btn.Hit(Mx, My))                                                    // mouseClicked: isActive && areCoordinatesInRectangle (AbstractWidget.java:122-125)
	{
		if (ButtonCallback) ButtonCallback();                               // :71, :107-109
		return true;
	}
	return false;
}

void FMCGenericWaitingScreen::SetInitialFocus()
{
	MCGWNav(Nav, GuiW, GuiH, MessageText, bShowButton, bButtonActive);
	if (bKeyboardNav) Nav.Tab(true);                                        // setInitialFocus (Screen.java:175-183): a forward Tab from no focus marks the first active button
}

bool FMCGenericWaitingScreen::Key(int32 Vk, bool bShift)
{
	MCGWNav(Nav, GuiW, GuiH, MessageText, bShowButton, bButtonActive);      // Q401: rebuild the item (GenericWaitingScreen.java:63-73)
	bKeyboardNav = true;                                                    // the last input was the keyboard (AW:223-230)
	if (Vk == 41)                                                           // escape (InputWithModifiers.java:26-28)
	{
		if (bCloseOnEscape && bShowButton && bButtonActive)                 // shouldCloseOnEsc = closeOnEscape && button != null && button.active (GenericWaitingScreen.java:102-104)
		{
			if (ButtonCallback) ButtonCallback();                           // onClose -> buttonCallback.run() (:107-109)
			return true;
		}
		return false;
	}
	if (Vk == 9 || Vk == 43) { Nav.Tab(Vk == 9 && !bShift); return false; } // Tab navigation (Screen.java:144-145,152-161); Java returns false after a focus change (:164)
	if (Vk >= 1073741903 && Vk <= 1073741906)                               // the arrows (Screen.java:146-149)
	{
		Nav.Arrow(3 - (Vk - 1073741903));                                   // 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9)
		return false;                                                       // (:164)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                    // isSelection (InputWithModifiers.java:18-20; AbstractButton.java:61-71)
	{
		if (Nav.PressSelection() == 0) { if (ButtonCallback) ButtonCallback(); return true; } // the button -> onClose (:71) -> buttonCallback.run() (:107-109)
	}
	return false;
}

namespace
{
	// NoticeWithLinkScreen init (NoticeWithLinkScreen.java:44-64): GridLayout rowSpacing 10 (:27), cells centred (:47),
	// rows title (9), message (lines * 9, maxWidth width - 50, no row cap, :50), button grid 3 * 120 + 2 * 5 columnSpacing (:51-60),
	// layout centred in the screen (:67-70).
	struct MCNNPos { int32 TitleX = 0, TitleY = 0, MidX = 0, MsgY = 0, BtnX = 0, BtnY = 0; TArray<FMCRichText> Lines; };
	MCNNPos MCNNNotice(int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message)
	{
		MCNNPos P;
		MCGui_Split(Message, GuiW - 50, P.Lines);                           // setMaxWidth(this.width - 50), no setMaxRows (NoticeWithLinkScreen.java:50)
		int32 Widest = 0;
		for (const FMCRichText& Ln : P.Lines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
		const int32 MsgWid = FMath::Min(GuiW - 50, Widest);                 // getWidth = min(maxWidth, widest) (MultiLineLabel.java:104-107)
		const int32 MsgH = P.Lines.Num() * 9;                               // getHeight = lineCount * 9 (MultiLineTextWidget.java:52-54)
		const int32 TitleW = MCGui_Width(Title);
		const int32 RowW = 120 * 3 + 5 * 2;                                 // three 120-wide buttons, columnSpacing 5 (NoticeWithLinkScreen.java:51-52,54-60)
		const int32 ColW = FMath::Max(TitleW, FMath::Max(MsgWid, RowW));    // grid width (GridLayout.java:87)
		const int32 LayoutH = 9 + 10 + MsgH + 10 + 20;                      // row heights 9 + msgH + 20, two row spacings of 10 (NoticeWithLinkScreen.java:27,49-61)
		const int32 LX = (int32)(0.5f * (float)(GuiW - ColW));              // FrameLayout.centerInRectangle (:67-70; FrameLayout.java:94-95,113-115)
		const int32 LY = (int32)(0.5f * (float)(GuiH - LayoutH));
		P.TitleX = LX + (int32)(0.5f * (float)(ColW - TitleW));             // alignHorizontallyCenter (:47; AbstractLayout.java:73-77)
		P.TitleY = LY;
		P.MidX = LX + (int32)(0.5f * (float)(ColW - MsgWid)) + MsgWid / 2;  // setCentered midX (MultiLineTextWidget.java:62-64)
		P.MsgY = LY + 9 + 10;                                                // row after title height 9 + rowSpacing 10
		P.BtnY = LY + 9 + 10 + MsgH + 10;                                    // row after the message
		P.BtnX = LX + (int32)(0.5f * (float)(ColW - RowW));                  // button grid centred in the column
		return P;
	}

	// Q401 NoticeWithLinkScreen nav items: open (0) / copy (1) / back (2), 120 wide, columnSpacing 5 (NoticeWithLinkScreen.java:51-60).
	void MCNNNav(FMCFocusNav& Nav, int32 GuiW, int32 GuiH, const FMCRichText& Title, const FMCRichText& Message, const FMCButton& OpenButton, const FMCButton& CopyButton, const FMCButton& BackButton)
	{
		const MCNNPos P = MCNNNotice(GuiW, GuiH, Title, Message);            // the same layout as Draw
		Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;
		Nav.Items.Reset();
		Nav.Items.Add({ P.BtnX, P.BtnY, 120, 20, OpenButton.bActive, 0 });
		Nav.Items.Add({ P.BtnX + 125, P.BtnY, 120, 20, CopyButton.bActive, 1 });
		Nav.Items.Add({ P.BtnX + 250, P.BtnY, 120, 20, BackButton.bActive, 2 });
	}
}

void FMCNoticeWithLinkScreen::Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InMessage, const FString& InUri)
{
	GuiW = W; GuiH = H; Title = InTitle; Message = InMessage; Uri = InUri;   // ctor args (NoticeWithLinkScreen.java:24,29-34)
	Nav.Items.Reset(); Nav.Focused = -1;                                    // Q401: the focus starts empty each time the screen opens (Screen.clearFocus, Screen.java:192-197)
	OpenText = MCPlainText(MCLang(TEXT("chat.link.open")));                  // GUI_OPEN_IN_BROWSER (:54; CommonComponents.java:21)
	CopyText = MCPlainText(MCLang(TEXT("gui.copy_link_to_clipboard")));      // GUI_COPY_LINK_TO_CLIPBOARD (:56; CommonComponents.java:23)
	BackText = MCPlainText(MCLang(TEXT("gui.back")));                        // GUI_BACK (:60; CommonComponents.java:18)
	OpenButton.Text = OpenText; CopyButton.Text = CopyText; BackButton.Text = BackText;
	OpenButton.W = 120; CopyButton.W = 120; BackButton.W = 120;              // size(120, 20) (:51,54-60)
	OpenButton.H = 20; CopyButton.H = 20; BackButton.H = 20;
}

void FMCNoticeWithLinkScreen::CopyUri() const
{
	FPlatformApplicationMisc::ClipboardCopy(*Uri);                           // NoticeWithLinkScreen.java:56
}

void FMCNoticeWithLinkScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                                           // extractBackground: not an in-game screen (Screen.java:446-456,525-527)
	const MCNNPos P = MCNNNotice(GuiW, GuiH, Title, Message);
	L.String(Title, P.TitleX, P.TitleY, -1);                                // title StringWidget (NoticeWithLinkScreen.java:49)
	int32 LineY = P.MsgY;
	for (const FMCRichText& Ln : P.Lines) { L.Centered(Ln, P.MidX, LineY, -1); LineY += 9; } // message widget (:50)
	FMCButton BtnOpen = OpenButton; BtnOpen.X = P.BtnX; BtnOpen.Y = P.BtnY; BtnOpen.bKeyboard = bKeyboardNav; BtnOpen.bFocused = bKeyboardNav && Nav.Focused == 0; BtnOpen.Draw(L, Mx, My, NowMs);       // open button (:54); Q401 focus highlight (AW:223-230)
	FMCButton BtnCopy = CopyButton; BtnCopy.X = P.BtnX + 125; BtnCopy.Y = P.BtnY; BtnCopy.bKeyboard = bKeyboardNav; BtnCopy.bFocused = bKeyboardNav && Nav.Focused == 1; BtnCopy.Draw(L, Mx, My, NowMs); // copy button, columnSpacing 5 (:52,55-58)
	FMCButton BtnBack = BackButton; BtnBack.X = P.BtnX + 250; BtnBack.Y = P.BtnY; BtnBack.bKeyboard = bKeyboardNav; BtnBack.bFocused = bKeyboardNav && Nav.Focused == 2; BtnBack.Draw(L, Mx, My, NowMs); // back button (:59-60)
}

bool FMCNoticeWithLinkScreen::Click(int32 Mx, int32 My)
{
	const MCNNPos P = MCNNNotice(GuiW, GuiH, Title, Message);
	FMCButton BtnOpen = OpenButton; BtnOpen.X = P.BtnX; BtnOpen.Y = P.BtnY;
	if (BtnOpen.Hit(Mx, My))                                                 // mouseClicked (AbstractWidget.java:122-125)
	{
		if (OnOpen) OnOpen();                                                 // NoticeWithLinkScreen.java:54
		return true;
	}
	FMCButton BtnCopy = CopyButton; BtnCopy.X = P.BtnX + 125; BtnCopy.Y = P.BtnY;
	if (BtnCopy.Hit(Mx, My))
	{
		CopyUri();                                                            // :56
		return true;
	}
	FMCButton BtnBack = BackButton; BtnBack.X = P.BtnX + 250; BtnBack.Y = P.BtnY;
	if (BtnBack.Hit(Mx, My))
	{
		if (OnBack) OnBack();                                                 // :60, :78-80
		return true;
	}
	return false;
}

void FMCNoticeWithLinkScreen::SetInitialFocus()
{
	MCNNNav(Nav, GuiW, GuiH, Title, Message, OpenButton, CopyButton, BackButton);
	if (bKeyboardNav) Nav.Tab(true);                                        // setInitialFocus (Screen.java:175-183): a forward Tab from no focus marks the first active button
}

bool FMCNoticeWithLinkScreen::Key(int32 Vk, bool bShift)
{
	MCNNNav(Nav, GuiW, GuiH, Title, Message, OpenButton, CopyButton, BackButton); // Q401: rebuild the items (NoticeWithLinkScreen.java:51-60)
	bKeyboardNav = true;                                                    // the last input was the keyboard (AW:223-230)
	if (Vk == 41)                                                           // escape (InputWithModifiers.java:26-28)
	{
		if (OnBack) OnBack();                                                 // shouldCloseOnEsc default true -> onClose -> onClose.run() (NoticeWithLinkScreen.java:78-80)
		return true;
	}
	if (Vk == 9 || Vk == 43) { Nav.Tab(Vk == 9 && !bShift); return false; } // Tab navigation (Screen.java:144-145,152-161); Java returns false after a focus change (:164)
	if (Vk >= 1073741903 && Vk <= 1073741906)                               // the arrows (Screen.java:146-149)
	{
		Nav.Arrow(3 - (Vk - 1073741903));                                   // 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9)
		return false;                                                       // (:164)
	}
	if (Vk == 40 || Vk == 44 || Vk == 88)                                    // isSelection (InputWithModifiers.java:18-20; AbstractButton.java:61-71)
	{
		const int32 Idx = Nav.PressSelection();                             // inactive buttons are skipped (AW:164-170)
		if (Idx == 0) { if (OnOpen) OnOpen(); return true; }                // open button (NoticeWithLinkScreen.java:54)
		if (Idx == 1) { CopyUri(); return true; }                           // copy button (:56)
		if (Idx == 2) { if (OnBack) OnBack(); return true; }                // back button (:60)
	}
	return false;
}