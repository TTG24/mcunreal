// The first page.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"

enum class EMCTitleAction : uint8 { None, Singleplayer, Multiplayer, Realms, Friends, Language, Accessibility, Options, Quit, Copyright };
struct FMCTitleScreen
{
	FMCFocusNav Nav; bool bKeyboardNav = false; FMCRichText SplashText; double SplashX = 0, SplashY = 0, SplashScale = 1, SplashAngle = 0, SplashAlpha = 1; // the yellow words, slanted beside the name; whoever draws the page puts them there
	void Open(const TArray<FString>& SplashLines, const FString& UserName, int32 Month, int32 Day, bool bFade); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); int32 Click(double Mx, double My); // an EMCTitleAction
private:
	bool bFading = false; double Since = 0;
};
