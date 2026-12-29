// MCLoadingOverlay.cpp — Q234: LoadingOverlay.java port. All line cites are
// c264/net/minecraft/client/gui/screens/LoadingOverlay.java unless stated.
#include "Gui/MCLoadingOverlay.h"
#include "Gui/MCOwnLogo.h"

// LOGO_BACKGROUND_COLOR = ARGB.color(255, 239, 50, 61) (:24) = 0xFFEF323D; ARGB.color is
// (alpha & 0xFF) << 24 | ... (m264/net/minecraft/util/ARGB.java:70-72), so the int is negative.
static const int32 MCLO_BG = (int32)0xFF10162C; // ours; Java: the red of Mojang Studios, 0xFFEF323D
// LOGO_BACKGROUND_COLOR_DARK = ARGB.color(255, 0, 0, 0) (:25) = 0xFF000000.
static const int32 MCLO_BG_DARK = (int32)0xFF000000;

// replaceAlpha(color, alpha) = color & 16777215 | alpha << 24 (:56-58).
static int32 MCLoadingReplaceAlpha(const int32 Color, const int32 Alpha)
{
	return (Color & 16777215) | (Alpha << 24);
}

// ARGB.white(logoAlpha) (:122): as8BitChannel(alpha) = Mth.floor(alpha * 255.0F)
// (ARGB.java:292-294, :341-343), then << 24 | 16777215.
static int32 MCLoadingWhite(const float Alpha)
{
	return (FMath::FloorToInt(FMath::FloorToFloat(Alpha * 255.0f)) << 24) | 16777215;
}

// extractProgressBar (:181-190); Progress = currentProgress (:182), Fade = the fade argument.
static void MCLoadingProgressBar(FMCGuiList& L, const int32 X0, const int32 Y0, const int32 X1, const int32 Y1, const float Fade, const float Progress)
{
	const int32 Width = FMath::CeilToInt((float)(X1 - X0 - 2) * Progress); // Mth.ceil((x1 - x0 - 2) * currentProgress) (:182)
	const int32 Alpha = (int32)FMath::FloorToFloat(Fade * 255.0f + 0.5f);  // Math.round(fade * 255.0F) (:183)
	const int32 White = MCLoadingReplaceAlpha(16777215, Alpha);            // ARGB.color(alpha, 255, 255, 255) (:184)
	L.Fill(X0 + 2, Y0 + 2, X0 + Width, Y1 - 2, White); // :185
	L.Fill(X0 + 1, Y0, X1 - 1, Y0 + 1, White);         // :186
	L.Fill(X0 + 1, Y1, X1 - 1, Y1 - 1, White);         // :187
	L.Fill(X0, Y0, X0 + 1, Y1, White);                 // :188
	L.Fill(X1, Y0, X1 - 1, Y1, White);                 // :189
}

void FMCLoadingOverlay::Start(const double NowMs, const bool bInFadeIn)
{
	bFadeIn = bInFadeIn;                       // ctor (:45-50)
	bActive = true;                            // P: the overlay is up from Start until update :68-70 drops it
	CurrentProgress = 0.0f;                    // :41
	LastMs = NowMs;                            // P: delta base for update :66
	FadeOutStart = -1.0;                       // :42
	FadeInStart = bFadeIn ? NowMs : -1.0;      // update :62-64 sets fadeInStart on the first update when fadeIn
}

void FMCLoadingOverlay::Draw(FMCGuiList& L, const int32 GuiW, const int32 GuiH, const double NowMs, const float Progress, const bool bDark)
{
	if (!bActive) return;
	// update :66-67: progressDelta = 1 - 0.85^realtimeDeltaTicks (50 ms per tick), currentProgress =
	// clamp(Mth.lerp(progressDelta, currentProgress, reload.getActualProgress()), 0, 1). Here the caller
	// passes the actual progress (1 once the menu textures are loaded).
	const float Delta = (float)(1.0 - FMath::Pow(0.85, FMath::Max(NowMs - LastMs, 0.0) / 50.0));
	LastMs = NowMs;
	CurrentProgress = FMath::Clamp(CurrentProgress + Delta * (Progress - CurrentProgress), 0.0f, 1.0f); // Mth.lerp = p0 + a * (p1 - p0) (Mth.java:540-542)
	// tick :161-169: reload done (Progress >= 1) and isReadyToFadeOut (:177-179: !fadeIn || fadeInStart > -1 &&
	// now - fadeInStart >= 1000) starts the fade out. The screen init at :170-173 has no P equivalent (the title is already open).
	if (FadeOutStart < 0.0 && Progress >= 1.0f && (!bFadeIn || (FadeInStart > -1.0 && NowMs - FadeInStart >= 1000.0)))
		FadeOutStart = NowMs; // :169
	const float FadeOutAnim = FadeOutStart > -1.0 ? (float)(NowMs - FadeOutStart) / 1000.0f : -1.0f; // fadeOutAnim :73-75, FADE_OUT_TIME 1000 (:35)
	const float FadeInAnim = FadeInStart > -1.0 ? (float)(NowMs - FadeInStart) / 500.0f : -1.0f;   // fadeInAnim :77-79, FADE_IN_TIME 500 (:36)
	if (FadeOutAnim >= 2.0f) { bActive = false; return; } // update :68-70: gui.setOverlay(null)
	const int32 Brand = bDark ? MCLO_BG_DARK : MCLO_BG;   // BRAND_BACKGROUND supplier (:26-28): options.darkMojangStudiosBackground
	float LogoAlpha;
	if (FadeOutAnim >= 1.0f)
	{
		// :88-99: the page behind (the title screen) is drawn by the caller; only the brand fill fades here.
		const int32 Alpha = FMath::CeilToInt((1.0f - FMath::Clamp(FadeOutAnim - 1.0f, 0.0f, 1.0f)) * 255.0f); // Mth.ceil (:96)
		L.Fill(0, 0, GuiW, GuiH, MCLoadingReplaceAlpha(Brand, Alpha)); // :98
		LogoAlpha = 1.0f - FMath::Clamp(FadeOutAnim - 1.0f, 0.0f, 1.0f); // :99
	}
	else if (bFadeIn)
	{
		// :100-110: the screen behind is drawn when it exists and fadeInAnim < 1 (the title page is always the
		// background here), the brand fill fades in with the alpha floor 0.15 (:107).
		const int32 Alpha = FMath::CeilToInt(FMath::Clamp(FadeInAnim, 0.15f, 1.0f) * 255.0f); // :107
		L.Fill(0, 0, GuiW, GuiH, MCLoadingReplaceAlpha(Brand, Alpha)); // :109
		LogoAlpha = FMath::Clamp(FadeInAnim, 0.0f, 1.0f); // :110
	}
	else
	{
		L.Fill(0, 0, GuiW, GuiH, Brand); // :112: clearColorOverride = BRAND_BACKGROUND (opaque brand colour)
		LogoAlpha = 1.0f;                // :113
	}
	const int32 ContentX = (int32)(GuiW * 0.5);              // :116, (int) truncates
	const int32 LogoY = (int32)(GuiH * 0.5);                 // :117
	const double LogoHeight = FMath::Min(GuiW * 0.75, (double)GuiH) * 0.25; // :118
	const int32 LogoHeightHalf = (int32)(LogoHeight * 0.5); // :119
	const double ContentWidth = LogoHeight * 4.0;           // :120
	const int32 LogoWidthHalf = (int32)(ContentWidth * 0.5); // :121
	const int32 Color = MCLoadingWhite(LogoAlpha);          // ARGB.white(logoAlpha) (:122)
	// Java shows the picture of Mojang Studios here. Ours says who we are (MCOwnLogo.h)
	{ const double Sc = FMath::Max(2.0, LogoHeight / 12.0); MCOwnLogo_Draw(L, ContentX, LogoY - 4.0 * Sc, Sc, Color); }
	const int32 BarY = (int32)(GuiH * 0.8325); // :153
	if (FadeOutAnim < 1.0f) // :154-156: the bar fades with the same clamp as the logo
		MCLoadingProgressBar(L, GuiW / 2 - LogoWidthHalf, BarY - 5, GuiW / 2 + LogoWidthHalf, BarY + 5, 1.0f - FMath::Clamp(FadeOutAnim, 0.0f, 1.0f), CurrentProgress); // :155
}