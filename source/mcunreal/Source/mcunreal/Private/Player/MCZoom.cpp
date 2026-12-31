// MCZoom.cpp, see MCZoom.h.
#include "Player/MCZoom.h"

namespace { constexpr float First = 4, Least = 1.25f, Most = 40, Notch = 1.2f; bool bOn = false; float Want = First, Now = 1; }

void MCZoom_Hold(bool bHeld, float Seconds)
{
	if (bHeld && !bOn) Want = First; bOn = bHeld; const float To = bOn ? Want : 1; Now *= FMath::Pow(To / Now, 1 - FMath::Exp(-14 * FMath::Clamp(Seconds, 0.0f, 0.1f))); if (FMath::Abs(Now / To - 1) < 0.002f) Now = To; // quick, but no jump
}
float MCZoom_Now() { return Now; }
bool MCZoom_Wheel(double Up) { if (bOn) Want = FMath::Clamp(Want * FMath::Pow(Notch, (float)Up), Least, Most); return bOn; }
