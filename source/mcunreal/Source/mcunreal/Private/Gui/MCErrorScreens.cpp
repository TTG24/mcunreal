// MCErrorScreens.cpp — Q276: ErrorScreen.java, DatapackLoadFailureScreen.java, OutOfMemoryScreen.java,
// AccessibilityOnboardingScreen.java (CL/gui/screens). Layout numbers cited to those files; the layout system is
// HeaderAndFooterLayout / FrameLayout / GridLayout / LinearLayout as ported in MCDialogLayout.cpp:75-115.
#include "Gui/MCErrorScreens.h"
#include "Gui/MCOwnLogo.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCGuiDraw.h"    // MCGui_Split / MCGui_Width (MCGuiDraw.h:14-16)
#include "Gui/MCTooltip.h"    // MCLang (MCTooltip.h:28)
#include "Gui/MCOptionsList.h" // MCGenericLabel / MCOptionValueText (MCOptionsList.h:43-44)
#include "Player/MCOptions.h" // GMCOptions (MCOptions.h:40)

namespace
{
	// fadeWidgets (Screen.java:414-420): every widget's style colour is multiplied by the alpha; a run without its own
	// colour is white (AbstractWidget.java:342-344 grey only for inactive widgets, applied first by MCWidgetLabel).
	FMCRichText MCErsFadeText(const FMCRichText& T, double Alpha)
	{
		FMCRichText R = T;
		if (Alpha >= 1.0) return R;
		for (FMCTextRun& Run : R)
		{
			const int32 C = Run.bHasColor ? Run.Color : 0xFFFFFF;
			Run.bHasColor = true;
			Run.Color = ((int32)((C >> 16 & 0xFF) * Alpha) << 16) | ((int32)((C >> 8 & 0xFF) * Alpha) << 8) | (int32)((C & 0xFF) * Alpha);
		}
		return R;
	}

	// SpriteIconButton TEXT_AND_OFFSET_ICON (SpriteIconButton.java:51-67, builder iconOnly=false :73-75): button sprite
	// (SIB:40 -> AB:43-52), label scrolling centred on X + W/2 clamped to [X+2, X+W-spriteW-4] (SIB:52-56, ATC:84),
	// icon at (X + W - spriteW - 2, Y + H/2 - spriteH/2) (SIB:57-58,66), sprite colour ARGB.white(widget.alpha) (SWS:16-19).
	void MCErsDrawSpriteIconButton(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, double NowMs, double Alpha, const TCHAR* Icon, int32 IconW, int32 IconH)
	{
		const int32 FC = MCFadeWhite(Alpha); // ARGB.white(alpha) (AB:51)
		const bool bHover = Mx >= B.X && Mx < B.X + B.W && My >= B.Y && My < B.Y + B.H; // isHighlighted (AW:223-230)
		L.Sprite(MCButtonSprite(B.bActive, bHover), B.X, B.Y, B.W, B.H, FC); // extractDefaultSprite (SIB:40)
		MCScrollingLabel(L, MCErsFadeText(MCWidgetLabel(B.Text, B.bActive), Alpha), B.X + B.W / 2, B.X + 2, B.X + B.W - IconW - 4, B.Y, B.Y + B.H, NowMs); // SIB:52-56
		L.Sprite(Icon, B.X + B.W - IconW - 2, B.Y + B.H / 2 - IconH / 2, IconW, IconH, FC); // SIB:57-58,66
	}

	// Onboarding geometry: HeaderAndFooterLayout header 90 (AccessibilityOnboardingScreen.java:42,106-108), footer 33 (:42),
	// content margin top 30 (HeaderAndFooterLayout.java:12). Contents = vertical LinearLayout (rowSpacing 0, cells
	// alignHorizontallyCenter + padding 4, AccessibilityOnboardingScreen.java:59-60): title cell wrapper TW+16 (padding 8, :61)
	// above the grid cell wrapper 316+8 (2 columns of 158 = button 150 + cell padding 4*2, GridLayout.java:25-89, :63).
	struct FMCErsOnboardPos
	{
		int32 CLX = 0, CLY = 0;          // content LinearLayout in the contentsFrame (FrameLayout.java:14 align 0.5; HeaderAndFooterLayout.java:104-120)
		int32 TitleWX = 0, TitleWY = 0;  // title FocusableTextWidget inside its cell (AbstractLayout.java:56-81)
		int32 TW = 0, TH = 0;            // widget width = min(374, widest line), height = lines * 9 (MultiLineTextWidget.java:52-54; TEXT_WIDGET_WIDTH :35,61)
		int32 GridX = 0, GridY = 0;      // GridLayout origin after the cell padding 4 (:60,63)
		int32 ContinueX = 0, ContinueY = 0; // footer button (HeaderAndFooterLayout.java:33-34,110-120; AbstractLayout.java:78-81)
	};
	FMCErsOnboardPos MCErsOnboardCalc(int32 GuiW, int32 GuiH, int32 TitleLineCount, int32 Widest, bool bNarratorPresent)
	{
		FMCErsOnboardPos P;
		P.TW = FMath::Min(374, Widest);                                   // maxWidth 374 (AccessibilityOnboardingScreen.java:35,61)
		P.TH = TitleLineCount * 9;                                        // getHeight = lineCount * lineHeight (MultiLineTextWidget.java:54)
		const int32 GridW = 316;                                          // 2 columns of 158 (GridLayout.java:25-89)
		const int32 Rows = (3 + (bNarratorPresent ? 1 : 0) + 1) / 2;      // RowHelper(2): row = index / columns (GridLayout.java:189-233)
		const int32 CLW = FMath::Max(P.TW + 16, GridW + 8);               // LinearLayout width = max child wrapper widths (cells padding 4, :60)
		const int32 CLH = (P.TH + 16) + (Rows * 28 + 8);                  // vertical stack, rowSpacing 0 (LinearLayout.java:116)
		P.CLX = (int32)(0.5 * (FMath::Max(GuiW, CLW) - CLW));             // contentsFrame child align(0.5,0.5) padding 0 (FrameLayout.java:14; AbstractLayout.java:73-78)
		P.CLY = FMath::Min(90 + 30, GuiH - 33 - CLH);                     // min(headerHeight + margin, height - footerHeight - h) (HeaderAndFooterLayout.java:117-119)
		P.TitleWX = P.CLX + (int32)(0.5 * (CLW - P.TW));                  // (int)Mth.lerp(0.5, 8, CLW - TW - 8) = (int)(0.5 * (CLW - TW)) (AbstractLayout.java:73-78; cell padding 8, :61)
		P.TitleWY = P.CLY + 8;                                             // (int)lerp(yAlign, 8, 8) = 8 (AbstractLayout.java:80-84)
		P.GridX = P.CLX + (int32)(0.5 * (CLW - GridW));                   // (int)Mth.lerp(0.5, 4, CLW - GridW - 4) = (int)(0.5 * (CLW - GridW)) (AbstractLayout.java:73-78; cell padding 4, :60,63)
		P.GridY = P.CLY + (P.TH + 16) + 4;                                 // below the title cell and its padding (:60); round(lerp(0, 4, -4)) = 4 (AbstractLayout.java:80-84)
		P.ContinueX = (int32)(0.5 * (FMath::Max(GuiW, 150) - 150));       // footer frame child align 0.5 padding 0 (HeaderAndFooterLayout.java:34,111-114)
		P.ContinueY = GuiH - 33 + 7;                                       // footer at height - 33 (:42,114); Math.round(Mth.lerp(0.5, 0, 33 - 20)) = round(6.5) = 7 (AbstractLayout.java:80-84)
		return P;
	}
}

// --- ErrorScreen (ErrorScreen.java:15-48) ---

void FMCErrorScreen::Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InMessage)
{
	GuiW = W; GuiH = H;
	Title = InTitle; MessageText = InMessage;                             // ctor args (:20-23)
	CancelText = MCPlainText(MCLang(TEXT("gui.cancel")));                 // GUI_CANCEL (:28; CommonComponents.java)
	CancelButton.W = 200; CancelButton.H = 20;                            // bounds(width / 2 - 100, 140, 200, 20) (:28)
}

void FMCErrorScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.Gradient(0, 0, GuiW, GuiH, -12574688, -11530224);                   // extractBackground fillGradient(0, 0, width, height, -12574688, -11530224) (:41-43)
	L.Centered(Title, GuiW / 2, 90, -1);                                  // centeredText(font, title, width / 2, 90, -1) (:36)
	MCGui_Split(MessageText, GuiW - 50, Lines);                           // member Lines rebuilt here: MultiLineLabel.create(font, messageText, width - 50) (:27)
	int32 Y = 110;                                                        // message.visitLines(CENTER, width / 2, 110, 9) (:37)
	for (const FMCRichText& Ln : Lines) { L.Centered(Ln, GuiW / 2, Y, -1); Y += 9; }
	FMCButton B = CancelButton; B.Text = CancelText; B.X = GuiW / 2 - 100; B.Y = 140; // bounds (:28)
	B.Draw(L, Mx, My, NowMs);
}

bool FMCErrorScreen::Click(int32 Mx, int32 My)
{
	FMCButton B = CancelButton; B.Text = CancelText; B.X = GuiW / 2 - 100; B.Y = 140; // bounds (:28)
	if (B.Hit(Mx, My))                                                    // mouseClicked: isActive && areCoordinatesInRectangle (AW:122-125)
	{
		if (OnCancel) OnCancel();                                          // onPress -> setScreen(null) (:29)
		return true;
	}
	return false;
}

bool FMCErrorScreen::Key(int32 Vk)
{
	return false;                                                          // shouldCloseOnEsc false (:46-48): escape does nothing
}

// --- DatapackLoadFailureScreen (DatapackLoadFailureScreen.java:12-46) ---

void FMCDatapackLoadFailureScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	MessageText = MCPlainText(MCLang(TEXT("datapackFailure.title")));     // title = translatable("datapackFailure.title") (:16-20); message = getTitle() (:25)
	SafeModeText = MCPlainText(MCLang(TEXT("datapackFailure.safeMode"))); // safeMode button label (:26)
	BackText = MCPlainText(MCLang(TEXT("gui.back")));                     // GUI_BACK (:31)
	SafeModeButton.W = 150; SafeModeButton.H = 20;                        // bounds(width / 2 - 155, height / 6 + 96, 150, 20) (:26-27)
	BackButton.W = 150; BackButton.H = 20;                                // bounds(width / 2 - 155 + 160, height / 6 + 96, 150, 20) (:31-32)
}

void FMCDatapackLoadFailureScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, bInWorld);                               // extractBackground default (Screen.java:446-456); no title StringWidget is drawn (:37-41)
	MCGui_Split(MessageText, GuiW - 50, Lines);                           // member Lines rebuilt here: MultiLineLabel.create(font, getTitle(), width - 50) (:25)
	int32 Y = 70;                                                         // message.visitLines(CENTER, width / 2, 70, 9) (:38)
	for (const FMCRichText& Ln : Lines) { L.Centered(Ln, GuiW / 2, Y, -1); Y += 9; }
	FMCButton S = SafeModeButton; S.Text = SafeModeText; S.X = GuiW / 2 - 155; S.Y = GuiH / 6 + 96; // bounds (:27), Java int division height / 6
	S.Draw(L, Mx, My, NowMs);
	FMCButton B = BackButton; B.Text = BackText; B.X = GuiW / 2 - 155 + 160; B.Y = GuiH / 6 + 96;   // bounds (:32)
	B.Draw(L, Mx, My, NowMs);
}

bool FMCDatapackLoadFailureScreen::Click(int32 Mx, int32 My)
{
	const int32 BY = GuiH / 6 + 96;                                       // bounds y (:27,32)
	FMCButton S = SafeModeButton; S.Text = SafeModeText; S.X = GuiW / 2 - 155; S.Y = BY;
	if (S.Hit(Mx, My))
	{
		if (OnSafeMode) OnSafeMode();                                      // safeModeCallback.run() (:26-30)
		return true;
	}
	FMCButton B = BackButton; B.Text = BackText; B.X = GuiW / 2 - 155 + 160; B.Y = BY;
	if (B.Hit(Mx, My))
	{
		if (OnCancel) OnCancel();                                           // cancelCallback.run() (:31-33)
		return true;
	}
	return false;
}

bool FMCDatapackLoadFailureScreen::Key(int32 Vk)
{
	return false;                                                          // shouldCloseOnEsc false (:44-46)
}

// --- OutOfMemoryScreen (OutOfMemoryScreen.java:9-39) ---

void FMCOutOfMemoryScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	Title = MCPlainText(MCLang(TEXT("outOfMemory.title")));               // TITLE (:11-12); addTitleHeader(TITLE) (:22)
	MessageText = MCPlainText(MCLang(TEXT("outOfMemory.message")));       // MESSAGE (:12-13); FocusableTextWidget.builder(MESSAGE, font) (:23)
	ToTitleText = MCPlainText(MCLang(TEXT("gui.toTitle")));               // GUI_TO_TITLE (:25)
	QuitText = MCPlainText(MCLang(TEXT("menu.quit")));                    // menu.quit (:26)
	ToTitleButton.W = 150; ToTitleButton.H = 20;                          // Button default size (Button.java:60-61)
	QuitButton.W = 150; QuitButton.H = 20;
}

void FMCOutOfMemoryScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH);                                         // extractBackground default (Screen.java:446-456)
	// Header: title StringWidget, header height 33 (OutOfMemoryScreen.java:14; HeaderAndFooterLayout.java:11,33-34);
	// StringWidget height 9, FrameLayout child align(0.5,0.5) (FrameLayout.java:14; AbstractLayout.java:63-81).
	const int32 TitleW = MCGui_Width(Title);
	const int32 TitleX = (int32)(0.5 * (FMath::Max(GuiW, TitleW) - TitleW));
	L.String(Title, TitleX, (33 - 9) / 2, -1);                            // (int)lerp(0.5, 0, 33 - 9) = 12 (AbstractLayout.java:78-81)
	// Contents: FocusableTextWidget maxWidth 300 (MESSAGE_WIDTH :12-13,23); widget width = min(300, widest line),
	// height = lines * 9 (MultiLineTextWidget.java:52-54); contentsFrame child align 0.5 (HeaderAndFooterLayout.java:104-120).
	MCGui_Split(MessageText, 300, Lines);                                 // member Lines rebuilt here
	int32 Widest = 0;
	for (const FMCRichText& Ln : Lines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
	const int32 CW = FMath::Min(300, Widest);
	const int32 CH = Lines.Num() * 9;
	const int32 CX = (int32)(0.5 * (FMath::Max(GuiW, CW) - CW));
	const int32 CY = FMath::Min(33 + 30, GuiH - 33 - CH);                 // min(headerHeight + margin 30, height - footerHeight - h) (HeaderAndFooterLayout.java:12,110-116)
	// Lines centred inside the widget: midX = getX() + getWidth() / 2 int division, y starts at getTextY() = y + padding 4
	// (MultiLineTextWidget.java:57-68; FocusableTextWidget.java:16,94-96).
	const int32 MidX = CX + CW / 2;
	int32 Y = CY + 4;
	for (const FMCRichText& Ln : Lines) { L.Centered(Ln, MidX, Y, -1); Y += 9; }
	// Footer: LinearLayout.horizontal().spacing(8) (:24), two 150x20 buttons; footer frame at height - 33
	// (HeaderAndFooterLayout.java:34), child align 0.5 (FrameLayout.java:14).
	const int32 RowW = 150 + 8 + 150;                                     // spacing 8 (:24)
	const int32 RowX = (int32)(0.5 * (FMath::Max(GuiW, RowW) - RowW));
	const int32 RowY = GuiH - 33 + 7;                                      // footerFrame child align(0.5,0.5): Math.round(lerp(0.5, 0, 33 - 20)) = 7 (AbstractLayout.java:80-84; HeaderAndFooterLayout.java:34,114)
	FMCButton T = ToTitleButton; T.Text = ToTitleText; T.X = RowX; T.Y = RowY;
	T.Draw(L, Mx, My, NowMs);                                              // GUI_TO_TITLE -> new TitleScreen (:25)
	FMCButton Q = QuitButton; Q.Text = QuitText; Q.X = RowX + 158; Q.Y = RowY;
	Q.Draw(L, Mx, My, NowMs);                                              // menu.quit -> minecraft.stop() (:26), column spacing 8
}

bool FMCOutOfMemoryScreen::Click(int32 Mx, int32 My)
{
	const int32 RowX = (int32)(0.5 * (FMath::Max(GuiW, 308) - 308));      // footer row width 150 + 8 + 150 (:24-26)
	const int32 RowY = GuiH - 33 + 7;                                      // footerFrame child align(0.5,0.5): Math.round(lerp(0.5, 0, 33 - 20)) = 7 (AbstractLayout.java:80-84; HeaderAndFooterLayout.java:34,114)
	FMCButton T = ToTitleButton; T.Text = ToTitleText; T.X = RowX; T.Y = RowY;
	if (T.Hit(Mx, My))
	{
		if (OnToTitle) OnToTitle();                                        // :25
		return true;
	}
	FMCButton Q = QuitButton; Q.Text = QuitText; Q.X = RowX + 158; Q.Y = RowY;
	if (Q.Hit(Mx, My))
	{
		if (OnQuit) OnQuit();                                               // minecraft.stop() (:26)
		return true;
	}
	return false;
}

bool FMCOutOfMemoryScreen::Key(int32 Vk)
{
	return false;                                                          // shouldCloseOnEsc false (:37-39)
}

// --- AccessibilityOnboardingScreen (AccessibilityOnboardingScreen.java:26-188) ---

void FMCAccessibilityOnboardingScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	TitleText = MCPlainText(MCLang(TEXT("accessibility.onboarding.screen.title"))); // TITLE (:30)
	MCGui_Split(TitleText, 374, TitleLines);                              // maxWidth TEXT_WIDGET_WIDTH (:35,61)
	const FMCOption* Narr = GMCOptions.Find(TEXT("narrator"));            // options.narrator() (Player/MCOptions.cpp:103)
	bNarratorPresent = Narr != nullptr;                                   // narrator().createButton(options) instanceof CycleButton (:65)
	bNarratorAvailable = Narr != nullptr && GMCNarrator.IsActive();           // narrator.isActive() (:53,67)
	if (Narr) NarratorText = MCPlainText(MCGenericLabel(MCLang(*Narr->Caption), MCOptionValueText(*Narr))); // caption: value (AbstractCycleButton.java:122-124; OptionInstance.java:213-222)
	SoundText = MCPlainText(MCLang(TEXT("options.sounds")));              // SpriteIconButton label (:72)
	AccessibilityText = MCPlainText(MCLang(TEXT("accessibility.onboarding.accessibility.button"))); // CommonButtons.accessibility(150, ..., false) (CB:17-19; :77)
	LanguageText = MCPlainText(MCLang(TEXT("options.language")));         // CommonButtons.language(150, ..., false) (CB:7-8; :78-82)
	ContinueText = MCPlainText(MCLang(TEXT("gui.continue")));             // GUI_CONTINUE (:83)
	NarratorButton.W = 150; NarratorButton.H = 20; NarratorButton.bActive = bNarratorAvailable; // active = narratorAvailable (:67)
	SoundButton.W = 150; SoundButton.H = 20;                              // .width(150) (:71-76)
	AccessibilityButton.W = 150; AccessibilityButton.H = 20;               // (:77)
	LanguageButton.W = 150; LanguageButton.H = 20;                        // (:78-82)
	ContinueButton.W = 150; ContinueButton.H = 20;                        // Button.builder default size (Button.java:60-61; :83)
	bNarrated = false; NarratorTimer = 0.0f;                              // hasNarrated / timer (:39-40)
	bCloseRequested = false; bFinished = false;
	FadeAlpha = 1.0; FadeInStart = 0.0; bFadingIn = true; FadeOutStart = 0.0; // fade state (:44-46,139-141)
	bEasterEgg = FMath::FRand() < 1.0E-4F;                                // LogoRenderer.showEasterEgg, rolled once per instance (LR:23)
}

void FMCAccessibilityOnboardingScreen::Tick(double NowMs)
{
	// handleInitialNarrationDelay (:178-187): 40-tick delay then narrator.say; the project has no narrator
	// (MCCreativeScreen.cpp:1069), so only the timer runs and hasNarrated is set once it elapses.
	if (!bNarrated && bNarratorAvailable)
	{
		if (NarratorTimer < 40.0f) NarratorTimer += 1.0f;                 // :180-181
		else bNarrated = true;                                             // :183-184 isWindowActive + say skipped: no narrator in the project
	}
	if (bCloseRequested && FadeOutStart == 0.0) { FadeOutStart = NowMs; bCloseRequested = false; } // onClose override (:83,111-115)
	// update (:137-170)
	if (FadeInStart == 0.0 && bFadingIn) FadeInStart = NowMs;              // :139-141
	if (FadeInStart > 0.0)
	{
		const double Fade = (NowMs - FadeInStart) / 2000.0;               // :144
		double WidgetAlpha = 1.0;                                          // :145
		if (Fade >= 1.0) { bFadingIn = false; FadeInStart = 0.0; }        // :146-148
		else WidgetAlpha = FMath::Clamp((FMath::Clamp(Fade, 0.0, 1.0) - 0.5) / 0.5, 0.0, 1.0); // clamp + Mth.clampedMap(fade, 0.5, 1, 0, 1) (:150-151)
		FadeAlpha = WidgetAlpha;                                           // fadeWidgets(widgetAlpha) (:154)
	}
	if (FadeOutStart > 0.0)
	{
		const double Fade = 1.0 - (NowMs - FadeOutStart) / 1000.0;        // :158, FADE_OUT_TIME 1000 (:34)
		double WidgetAlpha = 0.0;                                          // :159
		if (Fade <= 0.0)
		{
			FadeOutStart = 0.0;                                            // :161
			if (!bFinished)                                                 // guard: the caller flips GMCMenuOnboardingOpen right after
			{
				bFinished = true;
				if (OnFinished) OnFinished();                              // close(true, ...): options.onboardingAccessibilityFinished() (Options.java:1498-1501); Narrator.clear() has no P analog (:121-127)
				if (OnClose) OnClose();                                     // the ctor runnable (:127,162)
			}
		}
		else WidgetAlpha = FMath::Clamp((FMath::Clamp(Fade, 0.0, 1.0) - 0.5) / 0.5, 0.0, 1.0); // :164-165
		FadeAlpha = WidgetAlpha;                                           // fadeWidgets(widgetAlpha) (:168)
	}
}

void FMCAccessibilityOnboardingScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, false);                                  // extractBackground default; opened at startup, minecraft.level == null (Screen.java:446-456)
	const int32 FC = MCFadeWhite(FadeAlpha);                               // fadeWidgets (:154,168) -> ARGB.white(alpha) (AB:51)
	int32 Widest = 0;
	for (const FMCRichText& Ln : TitleLines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
	const FMCErsOnboardPos P = MCErsOnboardCalc(GuiW, GuiH, TitleLines.Num(), Widest, bNarratorPresent);
	// Title lines: visitLines(CENTER, getX() + getWidth() / 2, getTextY(), 9) (MultiLineTextWidget.java:57-68;
	// FocusableTextWidget.java:16,94-96 padding 4), faded by fadeWidgets (:154,168).
	int32 Y = P.TitleWY + 4;
	const int32 MidX = P.TitleWX + P.TW / 2;
	for (const FMCRichText& Ln : TitleLines) { L.Centered(MCErsFadeText(Ln, FadeAlpha), MidX, Y, FC); Y += 9; }
	// Grid buttons in RowHelper(2) order: narrator (when present), sound, accessibility, language (:64-82).
	const FMCButton* Btns[4]; const TCHAR* Icons[4] = { nullptr, TEXT("icon/music_notes"), TEXT("icon/accessibility"), TEXT("icon/language") }; // SIB sprites (:74, CB:10,21); const because Draw is const
	int32 IconW[4] = { 0, 16, 15, 15 }, IconH[4] = { 0, 16, 15, 15 };
	int32 N = 0;
	if (bNarratorPresent) { Btns[N] = &NarratorButton; N++; }              // CycleButton = plain Button (:65-69)
	Btns[N] = &SoundButton; N++;                                            // (:71-76)
	Btns[N] = &AccessibilityButton; N++;                                     // (:77)
	Btns[N] = &LanguageButton; N++;                                          // (:78-82)
	for (int32 i = 0; i < N; i++)
	{
		FMCButton B = *Btns[i]; B.W = 150; B.H = 20;
		B.X = P.GridX + (i % 2) * 158 + 4;                                   // columnXOffsets 0/158 + cell padding 4 (GridLayout.java:25-89; :63)
		B.Y = P.GridY + (i / 2) * 28 + 4;                                    // rowYOffsets 0/28 + cell padding
		if (Icons[i]) MCErsDrawSpriteIconButton(L, B, Mx, My, NowMs, FadeAlpha, Icons[i], IconW[i], IconH[i]);
		else { B.Alpha = FadeAlpha; B.Draw(L, Mx, My, NowMs); }               // plain button faded by widget alpha (:154,168)
	}
	// Continue (footer, :83), faded like the rest.
	FMCButton C = ContinueButton; C.Text = ContinueText; C.X = P.ContinueX; C.Y = P.ContinueY; C.Alpha = FadeAlpha;
	C.Draw(L, Mx, My, NowMs);
	// Logo over everything at alpha 1.0 (extractRenderState :173-176; LogoRenderer.java:36 keepLogoThroughFade, :31 offset 30).
	MCOwnLogo_Draw(L, GuiW / 2, 30, 4.0, -1); // our own name instead
}

bool FMCAccessibilityOnboardingScreen::Click(int32 Mx, int32 My)
{
	int32 Widest = 0;
	for (const FMCRichText& Ln : TitleLines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
	const FMCErsOnboardPos P = MCErsOnboardCalc(GuiW, GuiH, TitleLines.Num(), Widest, bNarratorPresent);
	FMCButton B;
	if (bNarratorPresent)
	{
		B = NarratorButton; B.X = P.GridX + 4; B.Y = P.GridY + 4;           // row 0 col 0 (:65-69, GridLayout.java:189-233)
		if (B.Hit(Mx, My)) { if (OnNarrator) OnNarrator(); return true; }   // CycleButton onPress: instance.set(value) + options.save() (OptionInstance.java:213-222)
	}
	B = SoundButton; B.X = P.GridX + (bNarratorPresent ? 1 : 0) * 158 + 4; B.Y = P.GridY + ((bNarratorPresent ? 1 : 0) / 2) * 28 + 4;
	if (B.Hit(Mx, My)) { if (OnSound) OnSound(); return true; }             // closeAndSetScreen(new SoundOptionsScreen) (:71-76)
	const int32 Idx = bNarratorPresent ? 2 : 1;
	B = AccessibilityButton; B.X = P.GridX + (Idx % 2) * 158 + 4; B.Y = P.GridY + (Idx / 2) * 28 + 4;
	if (B.Hit(Mx, My)) { if (OnAccessibility) OnAccessibility(); return true; } // (:77)
	B = LanguageButton; B.X = P.GridX + ((Idx + 1) % 2) * 158 + 4; B.Y = P.GridY + ((Idx + 1) / 2) * 28 + 4;
	if (B.Hit(Mx, My)) { if (OnLanguage) OnLanguage(); return true; }       // (:78-82)
	B = ContinueButton; B.X = P.ContinueX; B.Y = P.ContinueY;
	if (B.Hit(Mx, My)) { bCloseRequested = true; return true; }             // onPress -> onClose() (:83,111-115)
	return false;
}

bool FMCAccessibilityOnboardingScreen::Key(int32 Vk)
{
	if (Vk == 41)                                                           // escape -> Screen.onClose (Screen.java:214-216) -> the onClose override (:111-115)
	{
		bCloseRequested = true;                                              // sets fadeOutStart on the next tick (:112-114)
		return true;
	}
	return false;
}

// --- Globals (Q276 open points, see MCErrorScreens.h) ---
FMCAlertScreen GMCMenuSafeModeFailed;
bool GMCMenuSafeModeFailedOpen = false;
FMCErrorScreen GMCMenuError;
bool GMCMenuErrorOpen = false;
FMCDatapackLoadFailureScreen GMCMenuDatapackFailure;
bool GMCMenuDatapackFailureOpen = false;
FMCOutOfMemoryScreen GMCMenuOutOfMemory;
bool GMCMenuOutOfMemoryOpen = false;
FMCAccessibilityOnboardingScreen GMCMenuOnboarding;
bool GMCMenuOnboardingOpen = false;