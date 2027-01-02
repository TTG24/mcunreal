// MCZoom.cpp, see MCZoom.h.
#include "Player/MCZoom.h"
#include "Player/MCOptions.h"
#include "Misc/Paths.h"

namespace { constexpr float Least = 1.25f, Most = 40, Notch = 1.2f; bool bOn = false, bWas = false, bTurned = false; float Want = 4, Now = 1; }

static void Begin() // "zoomLast" is on no page: the level of the last time, 0 = there was none
{
	const double Last = GMCOptions.Get(TEXT("zoomLast")); Want = FMath::Clamp((float)(GMCOptions.Get(TEXT("zoomRemember")) > 0 && Last > 0 ? Last : GMCOptions.Get(TEXT("zoomLevel"))), Least, Most); bOn = true; bTurned = false;
}
static void End()
{
	bOn = false; if (bTurned && GMCOptions.Get(TEXT("zoomRemember")) > 0) { GMCOptions.Set(TEXT("zoomLast"), Want); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); } bTurned = false;
}
void MCZoom_Frame(bool bKey, bool bMayStart, bool bMayStay, float Seconds)
{
	const bool bPressed = bKey && !bWas; bWas = bKey; const bool bTurns = GMCOptions.Get(TEXT("zoomToggle")) > 0; // a key pressed on a page does not count afterwards
	const bool bShould = bTurns ? bMayStay && (bPressed && bMayStart ? !bOn : bOn) : bKey && bMayStart; if (bShould && !bOn) Begin(); else if (!bShould && bOn) End();
	const float To = bOn ? Want : 1; if (GMCOptions.Get(TEXT("zoomSmooth")) > 0) Now *= FMath::Pow(To / Now, 1 - FMath::Exp(-14 * FMath::Clamp(Seconds, 0.0f, 0.1f))); else Now = To; if (FMath::Abs(Now / To - 1) < 0.002f) Now = To; // quick, but no jump
}
float MCZoom_Now() { return Now; }
bool MCZoom_Wheel(double Up) { if (bOn && Up != 0) { Want = FMath::Clamp(Want * FMath::Pow(Notch, (float)Up), Least, Most); bTurned = true; } return bOn; }
