// MCTitleScreen.cpp — TitleScreen.java on FMCGuiList. Cites: TS = TitleScreen.java,
// LR = LogoRenderer.java, SR = SplashRenderer.java, SM = SplashManager.java,
// AB = AbstractButton.java, AW = AbstractWidget.java, SWS = ScaledWidgetSprites.java,
// PTB = PlainTextButton.java, FB = FriendsButton.java, CB = CommonButtons.java, SD = SpecialDates.java.
#include "Gui/MCTitleScreen.h"
#include "Gui/MCOwnLogo.h"
#include "Render/MCPrepareShaders.h"
#include "Net/MCProtocol.h"
#include "Net/MCFriendsService.h" // GMCSocial
#include "Gui/MCGuiOps.h"
#include "Gui/MCReportScreens.h" // DraftIconButton
#include "Gui/MCStartNotices.h"  // getMultiplayerDisabledReason
#include "Gui/MCTooltip.h" // MCLang(const TCHAR*) MCTooltip.h:27
#include "Gui/MCWidgets.h"
#include "Player/MCOptions.h" // GMCOptions — hideSplashTexts gate on the splash (TS:357)

namespace
{
	// ARGB.white(float) = Mth.floor(alpha * 255) << 24 | 16777215 (ARGB.java:292-294, :341-343).
	int32 MCTitleWhite(float Alpha) { return FMath::FloorToInt(Alpha * 255.0F) << 24 | 16777215; }

	// One button rect of init() (:110-178); the copyright rect depends on the font width and is
	// handled separately in Draw/Click (:115-116, :166-169).
	struct FMCtsRect { int32 X, Y, W, H; EMCTitleAction Action; };

	// Button layout, exact: topPos = height/4 + 48 (TS:118); singleplayer 200x20 at width/2-100
	// (TS:186-190), multiplayer +24 (TS:203-206), realms +24 (TS:207-212); topPos += 24 for the
	// icon row (TS:127); icon row y = topPos (TS:137,143,147), x from getHorizontalPosition
	// (TS:180-183): total = 3*20 + 2*4 = 68, x = width/2 - 34 + (i-1)*24; topPos += 24 (TS:152)
	// puts Options/Quit at topPos+96, Options at width/2-100 and Quit at width/2+2, both 98x20
	// (TS:148-164). Demo menu (TS:234-302) is not passed to Open — normal menu only.
	void MCTitleLayout(int32 W, int32 H, TArray<FMCtsRect>& Out)
	{
		const int32 TopPos = H / 4 + 48; // TS:118
		Out.Reset();
		Out.Add({ W / 2 - 100, TopPos, 200, 20, EMCTitleAction::Singleplayer });    // TS:188
		Out.Add({ W / 2 - 100, TopPos + 24, 200, 20, EMCTitleAction::Multiplayer }); // TS:206
		Out.Add({ W / 2 - 100, TopPos + 48, 200, 20, EMCTitleAction::Realms });      // TS:209
		const int32 IconY = TopPos + 72; // TS:127 (+24) then TS:152 (+24)
		Out.Add({ W / 2 - 34, IconY, 20, 20, EMCTitleAction::Friends });       // TS:128-137, :180-183 i=1
		Out.Add({ W / 2 - 10, IconY, 20, 20, EMCTitleAction::Language });      // TS:138-143 i=2
		Out.Add({ W / 2 + 14, IconY, 20, 20, EMCTitleAction::Accessibility }); // TS:144-147 i=3
		Out.Add({ W / 2 - 100, IconY + 24, 98, 20, EMCTitleAction::Options }); // TS:148-153
		Out.Add({ W / 2 + 2, IconY + 24, 98, 20, EMCTitleAction::Quit });       // TS:154-164
	}

	// Widget alpha (fadeWidgets TS:351 / Screen.java:414-420 setAlpha) tints the button sprite
	// ARGB.white(alpha) (AB:43-52); sprite = widget/button, _highlighted when hovered
	// (AB:18-22, WidgetSprites.get(active, highlighted); all title buttons are active, TS:206,213).
	void MCTitleDrawButton(FMCGuiList& L, const FMCtsRect& R, const FString& Label, int32 Mx, int32 My, int32 FadeColor, bool bFocus)
	{
		// isHighlighted (AW:223-230): keyboard input -> the focused widget, mouse input -> hovered.
		const bool bHover = bFocus || (Mx >= R.X && Mx < R.X + R.W && My >= R.Y && My < R.Y + R.H);
		L.Sprite(bHover ? TEXT("widget/button_highlighted") : TEXT("widget/button"), R.X, R.Y, R.W, R.H, FadeColor); // AB:44-52
		// Label: extractDefaultLabel -> acceptScrollingWithDefaultCenter (AB:39-41, AW:101-107,
		// ATC:58-60): centerX = x + w/2, text top = y + 6 for height 20 (same math as MCBookScreen.cpp:20-33).
		FMCRichText T = MCPlainText(Label);
		const int32 Tw = L.WidthOf(T);
		const int32 TextX = FMath::Clamp(R.X + R.W / 2, R.X + 2 + Tw / 2, R.X + R.W - 2 - Tw / 2); // ATC:84 clamp
		// Label style white with the widget opacity (AW:342-344 inactive grey not needed: all active).
		L.String(T, TextX - Tw / 2, R.Y + 6, FadeColor); // FadeColor = white style * widget fade
	}

	// SpriteIconButton ICON_ONLY (TS:138-147 pass iconOnly=true, CB:7-25): default button sprite
	// then the icon centered (SWS:21-24: x + width/2 - iconW/2, y + height/2 - iconH/2), sprite
	// colour ARGB.white(widget.alpha) (SWS:16-19).
	void MCTitleDrawIconButton(FMCGuiList& L, const FMCtsRect& R, const TCHAR* IconSprite, int32 IconW, int32 IconH, int32 Mx, int32 My, int32 FadeColor, bool bFocus)
	{
		const bool bHover = bFocus || (Mx >= R.X && Mx < R.X + R.W && My >= R.Y && My < R.Y + R.H); // isHighlighted (AW:223-230)
		L.Sprite(bHover ? TEXT("widget/button_highlighted") : TEXT("widget/button"), R.X, R.Y, R.W, R.H, FadeColor); // SIB:38-42 extractDefaultSprite
		L.Sprite(IconSprite, R.X + R.W / 2 - IconW / 2, R.Y + R.H / 2 - IconH / 2, IconW, IconH, FadeColor); // SWS:21-24
	}

	const TCHAR* MCTitleLangKey(EMCTitleAction A)
	{
		switch (A)
		{
		case EMCTitleAction::Singleplayer: return TEXT("menu.singleplayer"); // TS:187
		case EMCTitleAction::Multiplayer: return TEXT("menu.multiplayer");   // TS:203
		case EMCTitleAction::Realms: return TEXT("menu.online");             // TS:208
		case EMCTitleAction::Options: return TEXT("menu.options");           // TS:149
		case EMCTitleAction::Quit: return TEXT("menu.quit");                 // TS:160
		default: return TEXT("gui.friends.open");                            // FB:12 (icon-only, label never drawn)
		}
	}
}

void FMCTitleScreen::Open(const TArray<FString>& SplashLines, const FString& UserName, int32 Month, int32 Day, bool bFade)
{
	bFading = bFade;   // TS:63-65: only the first title screen after the start fades in
	FadeInStart = 0;   // TS:60, set on the first draw (:337-339)
	bEasterEgg = FMath::FRand() < 1.0E-4F; // LR:23 nextFloat() < 1.0E-4 -> minceraft.png (LR:11, :38)

	// SplashManager.getSplash (SM:51-66): special dates first, then the list.
	auto MakeSplash = [](const FString& Text)
	{
		FMCRichText R;
		FMCTextRun T;
		T.Text = Text;
		T.Color = 0xFFFF00; // DEFAULT_STYLE Style.EMPTY.withColor(-256) (SM:22) = ARGB yellow
		T.bHasColor = true;
		R.Add(T);
		return R;
	};
	SplashText.Empty();
	if (Month == 12 && Day == 24) SplashText = MakeSplash(TEXT("Merry X-mas!"));                    // SM:23, :53-54; SD:11 CHRISTMAS = Dec 24
	else if (Month == 1 && Day == 1) SplashText = MakeSplash(TEXT("Happy new year!"));              // SM:24, :55-56; SD:12 NEW_YEAR = Jan 1
	else if (Month == 10 && Day == 31) SplashText = MakeSplash(TEXT("OOoooOOOoooo! Spooky!"));      // SM:25, :57-58; SD:9 HALLOWEEN = Oct 31
	else if (SplashLines.Num() > 0)
	{
		const int32 Roll = FMath::RandRange(0, SplashLines.Num() - 1); // RANDOM.nextInt(size) (SM:62)
		if (!UserName.IsEmpty() && Roll == 42) SplashText = MakeSplash(UserName.ToUpper() + TEXT(" IS YOU")); // SM:62-63 toUpperCase(Locale.ROOT)
		else SplashText = MakeSplash(SplashLines[FMath::RandRange(0, SplashLines.Num() - 1)]);      // SM:64, second nextInt draw
	}
	// Empty list and no special date -> null splash (SM:59-60), SplashText stays empty.
}

void FMCTitleScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	LastW = W;
	LastH = H;

	// Fade-in (TS:337-352): fade = elapsed/2000, ends after 2000ms; widgetFade =
	// Mth.clampedMap(fade, 0.5, 1.0, 0.0, 1.0) while fading.
	if (FadeInStart == 0 && bFading) FadeInStart = NowMs; // TS:337-339
	double WidgetFade = 1.0;                              // TS:341
	if (bFading)
	{
		const double FadeProgress = (NowMs - FadeInStart) / 2000.0; // TS:343
		if (FadeProgress > 1.0) bFading = false;                     // TS:344-345, widgetFade stays 1.0
		else WidgetFade = FMath::Clamp((FMath::Clamp(FadeProgress, 0.0, 1.0) - 0.5) / 0.5, 0.0, 1.0); // TS:347-348
	}
	const int32 FadeColor = MCTitleWhite((float)WidgetFade); // ARGB.white(widgetFade) (TS:370, AB:51)

	// extractPanorama (TS:354) is DrawBackground's job (card). Widgets draw in init() order
	// (super.extractRenderState TS:355; Screen.java:414-420 fades every widget to widgetFade).
	TArray<FMCtsRect> Rects;
	MCTitleLayout(W, H, Rects);
	// Q384: the keyboard focus items — the children in init() order (TS:110-178), all active (TS:206,213);
	// the copyright child is appended below once its rect is known (TS:166-169).
	Nav.ScreenW = W;
	Nav.ScreenH = H;
	Nav.Items.Reset();
	const bool bMultiplayer = MCStartNotices_MultiplayerDisabledKey().IsEmpty(), bDraft = MCReportUi_DraftMatters(false); // active = multiplayerAllowed (TS:200,206,213); DraftIconButton (TS:154-164)
	for (const FMCtsRect& R : Rects) Nav.Items.Add({ R.X, R.Y, R.W, R.H, bMultiplayer || (R.Action != EMCTitleAction::Multiplayer && R.Action != EMCTitleAction::Realms), (int32)R.Action });
	for (int32 Idx = 0; Idx < Rects.Num(); ++Idx)
	{
		const FMCtsRect& R = Rects[Idx];
		const bool bFocus = bKeyboardNav && Nav.Focused == Idx; // isHighlighted: keyboard input -> the focused widget (AW:223-230)
		if (R.Action == EMCTitleAction::Friends) MCTitleDrawIconButton(L, R, TEXT("friends/friends"), 16, 16, Mx, My, FadeColor, bFocus);       // FB:22 SPRITE friends/friends 16x16, ICON_ONLY FB:26; notification icon FB:44-47 needs the social manager (count 0 here)
		if (const int32 Asked = R.Action == EMCTitleAction::Friends && GMCSocial.IsFriendListEnabled() ? GMCSocial.Data().Incoming.Num() : 0; Asked > 0) // FriendsButton.java:39-61
		{
			static const TCHAR* Notes[6] = { TEXT("notification/1"), TEXT("notification/2"), TEXT("notification/3"), TEXT("notification/4"), TEXT("notification/5"), TEXT("notification/more") };
			L.Sprite(Notes[FMath::Min(Asked, 6) - 1], R.X + R.W - 5, R.Y - 3, 8, 8, FadeColor);
		}
		if (R.Action == EMCTitleAction::Friends) {}
		else if (R.Action == EMCTitleAction::Language) MCTitleDrawIconButton(L, R, TEXT("icon/language"), 15, 15, Mx, My, FadeColor, bFocus); // CB:7-14 icon/language 15x15
		else if (R.Action == EMCTitleAction::Accessibility) MCTitleDrawIconButton(L, R, TEXT("icon/accessibility"), 15, 15, Mx, My, FadeColor, bFocus); // CB:17-25 icon/accessibility 15x15
		else if (!Nav.Items[Idx].bActive || (R.Action == EMCTitleAction::Quit && bDraft))
		{
			FMCButton B; B.X = R.X; B.Y = R.Y; B.W = R.W; B.H = R.H; B.Text = MCPlainText(MCLang(MCTitleLangKey(R.Action))); B.bActive = Nav.Items[Idx].bActive; B.bFocused = bFocus; B.bKeyboard = bKeyboardNav;
			if (B.bActive) MCReportUi_DrawIconButton(L, B, Mx, My, NowMs); else B.Draw(L, Mx, My, NowMs);
		}
		else MCTitleDrawButton(L, R, MCLang(MCTitleLangKey(R.Action)), Mx, My, FadeColor, bFocus);
	}

	// Logo (TS:356 -> LR:30-41): keepLogoThroughFade is false (TS:74), so alpha = widgetFade.
	// blit(TEXTURED, minecraft.png, width/2-128, 30, 0, 0, 256, 44, 256, 64, colour) (LR:35, :38, DEFAULT_HEIGHT_OFFSET LR:21).
	// Here it is our own name instead (MCOwnLogo.h).
	MCOwnLogo_Draw(L, W / 2, 30, 4.0, FadeColor);

	// Splash (TS:357-359): drawn when splash != null && !options.hideSplashTexts().get().
	// Pose fields for the caller (SR:26-36): translate(width/2 + 123, 69) rotate(-PI/9) scale(textScale),
	// text drawn at (-textWidth/2, -8) (SR:32-36). Pulse phase SR:29: 1.8 - |sin((millis % 1000)/1000 * 2PI)| * 0.1.
	if (!SplashText.IsEmpty() && GMCOptions.Get(TEXT("hideSplashTexts")) == 0.0) // TS:357 options.hideSplashTexts().get(), default false (Options.java:99-101)
	{
		const int32 TextWidth = L.WidthOf(SplashText); // font.width(splash) (SR:27)
		const double TextPhase = 1.8 - FMath::Abs(FMath::Sin((float)(FMath::Fmod(NowMs, 1000.0) / 1000.0 * UE_DOUBLE_PI * 2.0))) * 0.1; // SR:29, Util.getMillis() % 1000L
		SplashX = W / 2.0 + 123.0;   // SR:17 WIDTH_OFFSET 123, :32
		SplashY = 69.0;              // SR:18 HEIGH_OFFSET 69, :32
		SplashScale = TextPhase * 100.0 / (TextWidth + 32); // SR:30
		SplashAlpha = WidgetFade; // withOpacity(alpha) (SR:35)
		SplashAngle = -UE_DOUBLE_PI / 9.0; // SR:19 TEXT_ANGLE, :33
	}

	// Copyright PlainTextButton — last widget (TS:166-169): rect (copyrightX, height-10,
	// copyrightWidth, 10); text at (getX(), getY()) in white with Mth.ceil(alpha * 255) << 24,
	// underlined message while highlighted (PTB:28, :36-40).
	const FMCRichText CopyrightText = MCPlainText(TEXT("Textures, sounds, texts: Mojang AB")); // COPYRIGHT_TEXT TS:54 says that the program is Mojang's, which this one is not
	const int32 CopyRightWidth = L.WidthOf(CopyrightText); // copyrightWidth = font.width(COPYRIGHT_TEXT) (TS:115)
	const int32 CopyrightX = W - CopyRightWidth - 2;       // TS:116
	CopyRightX = CopyrightX;
	CopyRightW = CopyRightWidth;
	Nav.Items.Add({ CopyrightX, H - 10, CopyRightWidth, 10, true, (int32)EMCTitleAction::Copyright }); // the PlainTextButton is the last child (TS:166-169)
	const bool bCopyHover = (bKeyboardNav && Nav.Focused == Nav.Items.Num() - 1) // keyboard focus highlights it like mouse-over (AW:223-230)
		|| (Mx >= CopyrightX && Mx < CopyrightX + CopyRightWidth && My >= H - 10 && My < H); // PTB rect, isHighlighted = hovered
	FMCRichText CopyRun = CopyrightText;
	if (bCopyHover && CopyRun.Num()) CopyRun[0].bUnderlined = true; // PTB:28 underlinedMessage while highlighted
	const int32 CopyColor = FMath::CeilToInt((float)WidgetFade * 255.0F) << 24 | 16777215; // 16777215 | Mth.ceil(alpha * 255) << 24 (PTB:38)
	L.String(CopyRun, CopyrightX, H - 10, CopyColor); // graphics.text(font, message, getX(), getY(), colour) (PTB:37-39)

	// Version text (TS:361-370): "Minecraft " + version name at (2, height-10) in ARGB.white(widgetFade).
	// Same literal as MCMainMenu.cpp:1082; demo/modded suffixes (TS:362-368) do not apply (no demo flag, vanilla client).
	L.String(MCPlainText(TEXT("MCUnreal for ") MC_VERSION_NAME), 2, H - 10, FadeColor); // TS:370
	// Our own, not in Java: this is a fan project (asked for by the user on 2026-12-26; the wording of Mojang's usage guidelines). At the top, where no window size puts a button or the logo.
	L.Centered(MCPlainText(TEXT("Not an official Minecraft product.")), W / 2, 4, FadeColor);
	L.Centered(MCPlainText(TEXT("Not approved by or associated with Mojang or Microsoft.")), W / 2, 14, FadeColor);
	if (const FString Prep = MCPrepareShaders_Text(); !Prep.IsEmpty()) L.String(MCPlainText(Prep), 2, H - 20, FadeColor); // our own as well
}

int32 FMCTitleScreen::Click(double Mx, double My)
{
	bKeyboardNav = false; // the last input type becomes mouse (AW:223-230), same as FMCMultiplayerWarning::Click (MCServerNotices.cpp:216)
	// mouseClicked (TS:381-383): super = widgets in init() order, first hit wins.
	TArray<FMCtsRect> Rects;
	MCTitleLayout(LastW, LastH, Rects);
	for (int32 Idx = 0; Idx < Rects.Num(); ++Idx)
	{
		const FMCtsRect& R = Rects[Idx];
		if (Mx >= R.X && Mx < R.X + R.W && My >= R.Y && My < R.Y + R.H)
		{
			if (Nav.Items.IsValidIndex(Idx)) Nav.Focused = Idx; // the clicked widget takes the focus (CEH:47-52)
			return (int32)R.Action;
		}
	}
	// Copyright PlainTextButton (TS:166-169), rect cached from the last Draw (:115-116).
	if (CopyRightW > 0 && Mx >= CopyRightX && Mx < CopyRightX + CopyRightW && My >= LastH - 10 && My < LastH)
	{
		if (Nav.Items.Num() > 0) Nav.Focused = Nav.Items.Num() - 1; // the copyright child is last (CEH:47-52)
		return (int32)EMCTitleAction::Copyright;
	}
	return (int32)EMCTitleAction::None;
}