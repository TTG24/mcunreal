// MCDialogWait.cpp — Q174: FMCMCWaitingScreen (WaitingForResponseScreen.java:11-84) and FMCWarningScreen
// (DialogScreen.WarningScreen, DialogScreen.java:232-263, over ConfirmScreen.java:15-109). A tick is 1/20 second (WaitingForResponseScreen.java:56).
#include "Gui/MCDialogScreen.h"
#include "Gui/MCGuiDraw.h"   // MCGui_Split / MCGui_Head / MCGui_Width = Font.split / substrByWidth / width (MCGuiDraw.h:14-17)
#include "Gui/MCTooltip.h"   // MCLang en_us table (MCTooltip.h:27)

namespace
{
	// Component.translatable(key, args): each %s takes the next arg in order (TranslatableContents.java; same port as MCDialogLayout.cpp:13-23).
	FString MCWLangArgs(const TCHAR* Key, const TArray<FString>& Args)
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

	// WaitingForResponseScreen positions: title StringWidget in the 33-high header frame, close button in the contents frame
	// (HeaderAndFooterLayout.java:104-120, header 33 and footer 0 from WaitingForResponseScreen.java:31), children aligned (0.5, 0.5) (HeaderAndFooterLayout.java:33).
	struct MCWWPos { int32 TitleX = 0, TitleY = 0, BtnX = 0, BtnY = 0; };
	MCWWPos MCWWaitingPos(int32 GuiW, int32 GuiH, int32 TitleW, int32 BtnW, int32 BtnH)
	{
		const int32 HeaderW = FMath::Max(GuiW, TitleW);            // headerFrame setMinWidth(screen.width), resultWidth = max (HeaderAndFooterLayout.java:107; FrameLayout.java:54-60)
		const int32 HeaderH = FMath::Max(33, 9);                   // setMinHeight(33) (HeaderAndFooterLayout.java:108), StringWidget height 9 (StringWidget.java:15)
		MCWWPos P;
		P.TitleX = (int32)(0.5f * (float)(HeaderW - TitleW));      // (int)Mth.lerp(0.5F, 0, avail - childW) (AbstractLayout.java:73-77)
		P.TitleY = FMath::RoundToInt(0.5f * (float)(HeaderH - 9)); // Math.round(lerp(0.5F, ...)) (AbstractLayout.java:80-84)
		const int32 ContW = FMath::Max(GuiW, BtnW);                // contentsFrame setMinWidth(screen.width) (HeaderAndFooterLayout.java:115)
		const int32 ContH = FMath::Max(0, BtnH);                   // resultHeight = max(minHeight 0, child height) (FrameLayout.java:54-60)
		P.BtnX = (int32)(0.5f * (float)(ContW - BtnW));
		P.BtnY = FMath::Min(33 + 30, GuiH - ContH) + FMath::RoundToInt(0.5f * (float)(ContH - BtnH)); // setPosition(0, min(header + contentMarginTop 30, height - footer - h)) (HeaderAndFooterLayout.java:117-119)
		return P;
	}

	// ConfirmScreen layout: vertical LinearLayout spacing 8 (ConfirmScreen.java:17) with horizontally centred cells (:47),
	// whole layout centred in the screen (ConfirmScreen.java:60-61); rows: title (9), message (lines * 9), button row (paddingTop 16 + 20) (ConfirmScreen.java:48-53).
	struct MCWWarnPos { int32 TitleX = 0, TitleY = 0, MsgX = 0, MsgY = 0, MsgWid = 0, MsgH = 0, YesX = 0, YesY = 0, NoX = 0, NoY = 0; TArray<FMCRichText> Lines; };
	MCWWarnPos MCWarningPos(int32 GuiW, int32 GuiH, int32 MaxW)
	{
		MCWWarnPos P;
		TArray<FMCRichText> All; MCGui_Split(MCPlainText(MCLang(TEXT("menu.custom_screen_info.contents"))), MaxW, All); // message (DialogScreen.java:249); font.splitIgnoringLanguage (MultiLineLabel.java:75)
		const int32 MaxLines = 15;                                 // setMaxRows(15) (ConfirmScreen.java:68)
		if (All.Num() > MaxLines)                                  // actualMaxLines = min(split count, maxLines) (MultiLineLabel.java:79-80)
		{
			FMCRichText Last = MCGui_Head(All[MaxLines - 1], MCGui_Width(All[MaxLines - 1]) - MCGui_Width(MCPlainText(TEXT("...")))); // truncated last line clipped by the width of "..." (MultiLineLabel.java:85-86)
			FMCTextRun Ell; Ell.Text = TEXT("..."); Last.Add(Ell); // ELLIPSIS appended (MultiLineLabel.java:87-90; CommonComponents.java:31)
			All[MaxLines - 1] = MoveTemp(Last);
			All.RemoveAt(MaxLines, All.Num() - MaxLines);
		}
		P.Lines = MoveTemp(All);
		int32 Widest = 0;
		for (const FMCRichText& Ln : P.Lines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
		P.MsgWid = FMath::Min(MaxW, Widest);                       // getWidth = min(maxWidth, widest line) (MultiLineLabel.java:104-107)
		P.MsgH = P.Lines.Num() * 9;                                // getHeight = lineCount * 9 (MultiLineTextWidget.java:52-54)
		const int32 TitleW = MCGui_Width(MCPlainText(MCLang(TEXT("menu.custom_screen_info.title")))); // title StringWidget width = font.width (StringWidget.java:14-16; DialogScreen.java:248)
		const int32 RowW = 150 + 4 + 150;                          // two default-width 150 buttons, horizontal spacing 4 (ConfirmScreen.java:51,72-73; Button.java:60)
		const int32 ColW = FMath::Max(TitleW, FMath::Max(P.MsgWid, RowW)); // single-column grid width (GridLayout.java:87)
		const int32 LayoutH = P.MsgH + 9 + 8 + 8 + 16 + 20;        // row heights 9 + msgH + (16 + 20), two spacings of 8 (ConfirmScreen.java:17,48-52; AbstractLayout.java:65-67)
		const int32 LX = (int32)(0.5f * (float)(GuiW - ColW));     // FrameLayout.centerInRectangle: (int)Mth.lerp(0.5F, 0, len - wid) (ConfirmScreen.java:60-61; FrameLayout.java:94-95,113-115)
		const int32 LY = (int32)(0.5f * (float)(GuiH - LayoutH));
		P.TitleX = LX + (int32)(0.5f * (float)(ColW - TitleW));    // alignHorizontallyCenter (ConfirmScreen.java:47; AbstractLayout.java:73-77)
		P.TitleY = LY;                                             // first row offset 0 (GridLayout.java:62-66)
		P.MsgX = LX + (int32)(0.5f * (float)(ColW - P.MsgWid));
		P.MsgY = LY + 9 + 8;                                       // second row after title height 9 + spacing 8 (GridLayout.java:64-66)
		P.YesX = LX + (int32)(0.5f * (float)(ColW - RowW));
		P.YesY = LY + 9 + 8 + P.MsgH + 8 + 16;                     // third row offset + the cell's paddingTop 16 (ConfirmScreen.java:52; AbstractLayout.java:80-84)
		P.NoX = P.YesX + 150 + 4; P.NoY = P.YesY;                  // horizontal spacing 4 (ConfirmScreen.java:51; GridLayout.java:56-60)
		return P;
	}
}

void FMCMCWaitingScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H; Ticks = 0; bActive = false;                // ticks starts at 0 (WaitingForResponseScreen.java:26), closeButton.active = false (:41)
	ButtonLabel = MCPlainText(MCLang(TEXT("gui.back")));           // closeButton built with CommonComponents.GUI_BACK (:32; CommonComponents.java:18)
	CloseButton.Text = ButtonLabel; CloseButton.W = 200; CloseButton.H = 20; // width(200) (:32), DEFAULT_HEIGHT 20 (Button.java:15,61)
	CloseButton.bVisible = false; CloseButton.bActive = false;                                  // setVisible(false) (:40)
}

void FMCMCWaitingScreen::Tick()
{
	if (!bActive)                                                  // only while the button is inactive (WaitingForResponseScreen.java:55)
	{
		const int32 SV = Ticks++ / 20;                             // secondsVisible = ticks++ / 20, int division truncates (:56)
		CloseButton.bVisible = SV >= 1;                            // setVisible(secondsVisible >= 1) (:57); BUTTON_VISIBLE_AFTER 1 (:21)
		if (SV == 0) ButtonLabel = MCPlainText(FString());         // BUTTON_LABELS[0] = Component.empty() (:14)
		else if (SV <= 4) ButtonLabel = MCPlainText(MCWLangArgs(TEXT("gui.waitingForResponse.button.inactive"), { FString::FromInt(5 - SV) })); // BUTTON_LABELS[1..4] = translatable with 4,3,2,1 (:15-18)
		else ButtonLabel = MCPlainText(MCLang(TEXT("gui.back")));  // BUTTON_LABELS[5] = GUI_BACK (:19)
		CloseButton.Text = ButtonLabel;                             // setMessage(BUTTON_LABELS[secondsVisible]) (:58)
		if (SV == 5) bActive = CloseButton.bActive = true;                                // active = true at BUTTON_ACTIVE_AFTER 5 (:22,59-62); triggerImmediateNarration has no state here
	}
}

void FMCMCWaitingScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	const FMCRichText Title = MCPlainText(MCLang(TEXT("gui.waitingForResponse.title"))); // TITLE (WaitingForResponseScreen.java:12)
	const MCWWPos P = MCWWaitingPos(GuiW, GuiH, MCGui_Width(Title), CloseButton.W, CloseButton.H);
	L.MenuBackground(GuiW, GuiH);                                  // extractBackground: isInGameUi false (Screen.java:446-456,525-527), level != null so no panorama (:450-452)
	L.String(Title, P.TitleX, P.TitleY, -1);                       // addTitleHeader StringWidget draws its message at the widget position, default colour (HeaderAndFooterLayout.java:130-132; StringWidget.java:58-76)
	FMCButton B = CloseButton; B.X = P.BtnX; B.Y = P.BtnY;         // addToContents(closeButton) (WaitingForResponseScreen.java:39), placed by repositionElements (:47-50)
	B.Draw(L, Mx, My, NowMs);                                      // Button.Plain over AbstractButton (Button.java:120-138; AbstractButton.java:31-53)
}

bool FMCMCWaitingScreen::Click(int32 Mx, int32 My)
{
	const MCWWPos P = MCWWaitingPos(GuiW, GuiH, 0, CloseButton.W, CloseButton.H); // title width only moves the title, not the button
	FMCButton B = CloseButton; B.X = P.BtnX; B.Y = P.BtnY;
	if (B.Hit(Mx, My))                                             // mouseClicked: isActive && areCoordinatesInRectangle (AbstractWidget.java:122-125)
	{
		if (LeaveToPrevious) LeaveToPrevious();                    // onClose -> gui.setScreen(previousScreen) (WaitingForResponseScreen.java:77-79)
		return true;
	}
	return false;
}

bool FMCMCWaitingScreen::Key(int32 Vk)
{
	if (Vk == 41)                                                  // escape (InputWithModifiers.java:26-28)
	{
		if (!bActive) return false;                                // shouldCloseOnEsc = closeButton.active (WaitingForResponseScreen.java:72-74)
		if (LeaveToPrevious) LeaveToPrevious();                    // onClose -> setScreen(previousScreen) (:77-79)
		return true;
	}
	// Enter and Space reach only a focused button; opened with the mouse no button has the focus (Screen.java:175-183)
	return false;
}

void FMCWarningScreen::Open(int32 W, int32 H, bool bLocalServer)
{
	GuiW = W; GuiH = H;
	DisconnectButton.Text = MCPlainText(MCLang(bLocalServer ? TEXT("menu.returnToMenu") : TEXT("menu.disconnect"))); // yes button = CommonComponents.disconnectButtonLabel(isLocalServer) (DialogScreen.java:250; CommonComponents.java:54-56)
	DisconnectButton.W = 150; DisconnectButton.H = 20;             // Button.Builder default width/height (Button.java:60-61)
	BackButton.Text = MCPlainText(MCLang(TEXT("gui.back")));       // noButton = GUI_BACK (DialogScreen.java:251; CommonComponents.java:18)
	BackButton.W = 150; BackButton.H = 20;
	MsgW = W - 50;                                                 // setMaxWidth(this.width - 50) (ConfirmScreen.java:68)
}

void FMCWarningScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                                  // extractBackground: isInGameUi false (Screen.java:446-456,525-527), level != null so no panorama (:450-452)
	const MCWWarnPos P = MCWarningPos(GuiW, GuiH, GuiW - 50);      // setMaxWidth(width - 50) (ConfirmScreen.java:68)
	const FMCRichText Title = MCPlainText(MCLang(TEXT("menu.custom_screen_info.title"))); // title (DialogScreen.java:248)
	L.String(Title, P.TitleX, P.TitleY, -1);                       // StringWidget (ConfirmScreen.java:48; StringWidget.java:58-76)
	const int32 MidX = P.MsgX + P.MsgWid / 2;                      // setCentered: midX = getX() + getWidth() / 2 int division (MultiLineTextWidget.java:62-64)
	int32 LineY = P.MsgY;
	for (const FMCRichText& Ln : P.Lines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; } // visitLines CENTER, lineHeight 9 (MultiLineTextWidget.java:57-67)
	FMCButton Yes = DisconnectButton; Yes.X = P.YesX; Yes.Y = P.YesY; Yes.Draw(L, Mx, My, NowMs); // yesButton, added first (ConfirmScreen.java:72)
	FMCButton No = BackButton; No.X = P.NoX; No.Y = P.NoY; No.Draw(L, Mx, My, NowMs);        // noButton (ConfirmScreen.java:73)
}

bool FMCWarningScreen::Click(int32 Mx, int32 My)
{
	const MCWWarnPos P = MCWarningPos(GuiW, GuiH, GuiW - 50);
	FMCButton Yes = DisconnectButton; Yes.X = P.YesX; Yes.Y = P.YesY;
	if (Yes.Hit(Mx, My))                                           // mouseClicked: isActive && areCoordinatesInRectangle (AbstractWidget.java:122-125); both buttons active (setDelay not called)
	{
		if (Disconnect) Disconnect();                              // callback.accept(true) (ConfirmScreen.java:72) -> connectionAccess.disconnect(DISCONNECT) (DialogScreen.java:241-243)
		return true;
	}
	FMCButton No = BackButton; No.X = P.NoX; No.Y = P.NoY;
	if (No.Hit(Mx, My))
	{
		if (GoBack) GoBack();                                      // callback.accept(false) (ConfirmScreen.java:73) -> gui.setScreen(returnScreen) (DialogScreen.java:244-246)
		return true;
	}
	return false;
}

bool FMCWarningScreen::Key(int32 Vk)
{
	if (Vk == 41)                                                  // escape (InputWithModifiers.java:26-28)
	{
		if (GoBack) GoBack();                                      // hasPressedEscape (delayTicker 0, setDelay never called) -> callback.accept(false) = setScreen(returnScreen) (ConfirmScreen.java:97-108; DialogScreen.java:244-246)
		return true;
	}
	// Enter and Space reach only a focused button; opened with the mouse no button has the focus (Screen.java:175-183)
	return false;
}