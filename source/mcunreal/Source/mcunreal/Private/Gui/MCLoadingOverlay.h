// The page with our name and a bar while something loads; it fades away over what comes next.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCLoadingOverlay
{
	bool bFadeIn = false, bActive = false; float CurrentProgress = 0; double LastMs = 0, FadeOutStart = -1, FadeInStart = -1; void Start(double NowMs, bool bInFadeIn) { *this = FMCLoadingOverlay(); bFadeIn = bInFadeIn; bActive = true; LastMs = FadeInStart = NowMs; } // the times are -1 until it begins
	bool Active() const { return bActive; } void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, float Progress, bool bDark);
};
