// ScrollWheelHandler.java: parts of a notch add up; a turn the other way, or along the other axis only, forgets what was left.
#pragma once
#include "CoreMinimal.h"

struct FMCScrollWheel
{
	double X = 0.0, Y = 0.0;
	FIntPoint Add(double ScaledX, double ScaledY) // onMouseScroll (:9-28)
	{
		if (X != 0.0 && FMath::Sign(ScaledX) != FMath::Sign(X)) X = 0.0; if (Y != 0.0 && FMath::Sign(ScaledY) != FMath::Sign(Y)) Y = 0.0;
		X += ScaledX; Y += ScaledY; const FIntPoint N((int32)X, (int32)Y); X -= N.X; Y -= N.Y; return N;
	}
	static int32 Turn(const FIntPoint& N) { return N.Y == 0 ? -N.X : N.Y; } // MouseHandler.java:182, BundleMouseActions.java:36
};

TArray<double> MCWheel_TakeX();          // the horizontal wheel since the last call, one number an event, 1.0 = one notch to the right as SDL gives it (Gui/MCIme.cpp: WM_MOUSEHWHEEL of our own window)
extern double GMCContainerWheelX;        // for the bundle under the mouse on an open container screen (Gui/MCScreenWidget.cpp takes it)
