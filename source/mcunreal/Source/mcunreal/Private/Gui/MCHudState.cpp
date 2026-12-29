#include "Gui/MCHudState.h"
#include "HAL/PlatformTime.h"

FMCHudState GMCHudState;

void MCHudResetState() { const int32 Ticks = GMCHudState.TickCount; GMCHudState = FMCHudState(); GMCHudState.TickCount = Ticks; }
bool MCHudIsBlinking() { const int64 Left = GMCHudState.HealthBlinkTime - GMCHudState.TickCount; return Left > 0 && Left / 3 % 2 == 1; }
void MCHudTick20Hz(bool bJustHurt) // the hearts that were just lost or won blink; what is lost stays visible for a second
{
	FMCHudState& S = GMCHudState; ++S.TickCount; const int32 Now = FMath::CeilToInt32(S.Health); const double Ms = FPlatformTime::Seconds() * 1000; if (Now != S.LastHealth && bJustHurt) { S.LastHealthTimeMs = Ms; S.HealthBlinkTime = S.TickCount + (Now < S.LastHealth ? 20 : 10); } S.LastHealth = Now; if (Ms - S.LastHealthTimeMs > 1000) { S.DisplayHealth = Now; S.LastHealthTimeMs = Ms; }
}
