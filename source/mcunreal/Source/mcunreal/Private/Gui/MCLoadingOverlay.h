// MCLoadingOverlay.h — Q234: the red Mojang Studios overlay at the start of the game
// (c264/net/minecraft/client/gui/screens/LoadingOverlay.java). Shown once over the first
// title page (MCMainMenu.cpp NativeTick), faded out 1000 ms after it became ready (tick :161-174).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCLoadingOverlay
{
	void Start(double NowMs, bool bFadeIn);          // ctor + first update (:45-50, :62-64): fadeInStart set here
	bool Active() const { return bActive; }           // update :68-70 drops the overlay once fadeOutAnim >= 2
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, float Progress, bool bDark); // extractRenderState :82-157 + tick :160-175 + update :61-71

	bool bFadeIn = false;                             // fadeIn (:40)
	bool bActive = false;                            // P: the overlay is up until fadeOutAnim >= 2 (update :68-70)
	float CurrentProgress = 0.0f;                    // currentProgress (:41)
	double LastMs = 0.0;                             // P: previous Draw time for the realtimeDeltaTicks (:66)
	double FadeOutStart = -1.0;                      // fadeOutStart = -1L (:42)
	double FadeInStart = -1.0;                       // fadeInStart = -1L (:43)
};