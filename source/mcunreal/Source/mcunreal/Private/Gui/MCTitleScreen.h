// MCTitleScreen.h — TitleScreen.java ported onto FMCGuiList (Gui/MCGuiOps.h).
// Layout: TitleScreen.java init() :110-178 (spacing 24 :117, topPos = height/4+48 :118,
// icon row getHorizontalPosition :180-183, Options 98x20 at width/2-100 :151-153,
// Quit 98x20 at width/2+2 :154-164, copyright PlainTextButton :166-169).
// Fade-in :337-352, logo LogoRenderer.java:30-42, splash SplashRenderer.java:26-37,
// splash pick SplashManager.java:51-66, version text :361-370.
// The panorama (:354 extractPanorama) is DrawBackground's job, not this struct's.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCFocusNav.h" // Q384: FMCFocusNav — the keyboard focus navigation rule (Screen.java:144-165)

// One per button (plus the copyright PlainTextButton); None = no widget hit.
enum class EMCTitleAction : uint8
{
	None,
	Singleplayer,
	Multiplayer,
	Realms,
	Friends,
	Language,
	Accessibility,
	Options,
	Quit,
	Copyright,
};

struct FMCTitleScreen
{
	// SplashManager.java:51-66 via Month/Day (SpecialDates.java:9-12) and the splash list.
	void Open(const TArray<FString>& SplashLines, const FString& UserName, int32 Month, int32 Day, bool bFade);
	// Vanilla draw order (TitleScreen.java extractRenderState :336-374): widgets, logo, splash fields, version.
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs);
	// mouseClicked (:381-383): first widget hit in init() order; None when nothing.
	int32 Click(double Mx, double My);

	// Q384: the keyboard focus navigation (Screen.java:144-165). Items = the init() buttons plus the
	// copyright PlainTextButton, filled by Draw; the title key branch in MCMainMenu.cpp runs Tab/Arrow/
	// PressSelection on it. bKeyboardNav = the last input was the keyboard, so the focused button draws
	// highlighted like mouse-over (AbstractWidget.java:223-230 isHighlighted); Click clears it.
	FMCFocusNav Nav;
	bool bKeyboardNav = false;

	// Splash output for the caller to draw with its own rotated/pulsed pose (SplashRenderer.java:31-36):
	// pose = translate(SplashX, SplashY) rotate(SplashAngle) scale(SplashScale), text at (-width/2, -8).
	FMCRichText SplashText;
	double SplashX = 0, SplashY = 0, SplashScale = 1, SplashAngle = 0, SplashAlpha = 1;

private:
	bool bFading = true;      // TitleScreen.java:59; the no-arg ctor passes fading=false (:63-65) but the card asks for the fade-in (:337-352), so Open starts it
	double FadeInStart = 0;   // :60, set on first draw (:337-339)
	bool bEasterEgg = false;  // LogoRenderer.java:23 nextFloat() < 1.0E-4 -> minceraft.png (:11, :38)
	int32 LastW = 0, LastH = 0;        // cached from the last Draw for Click's hit rects
	int32 CopyRightX = 0, CopyRightW = 0; // :115-116, cached for Click
};