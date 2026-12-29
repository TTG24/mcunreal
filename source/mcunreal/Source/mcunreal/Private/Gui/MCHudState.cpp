// MCHudState.cpp — P5H HUD state: 20 Hz tick replica of Hud.java tickPlayerHealth (:1151-1171).
#include "Gui/MCHudState.h"
#include "HAL/PlatformTime.h"

FMCHudState GMCHudState;

void MCHudResetState()
{
	FMCHudState Fresh;
	Fresh.TickCount = GMCHudState.TickCount; // Hud.tickCount (Hud.java:151) belongs to the HUD, not to the player: it never goes back. Set to 0 by a respawn, every chat line from before it was "in the future" and stayed on the screen
	GMCHudState = Fresh;
}

bool MCHudIsBlinking()
{
	// Hud.java:749: healthBlinkTime > tickCount && (healthBlinkTime - tickCount) / 3 % 2 == 1
	const int64 Remaining = GMCHudState.HealthBlinkTime - GMCHudState.TickCount;
	return GMCHudState.HealthBlinkTime > GMCHudState.TickCount
		&& (Remaining / 3) % 2 == 1;
}

void MCHudTick20Hz(bool bDamageCooldown)
{
	FMCHudState& S = GMCHudState;
	// Hud.java:1126 — tick() increments tickCount before tickPlayerHealth runs.
	++S.TickCount;

	// Hud.java:1151-1170 tickPlayerHealth.
	const int32 CurrentHealth = FMath::CeilToInt(S.Health); // Mth.ceil(player.getHealth()) :1154
	const double TimeMillis = FPlatformTime::Seconds() * 1000.0;

	// Only while LocalPlayer.damageCooldownTime runs.
	if (CurrentHealth < S.LastHealth && bDamageCooldown)
	{
		S.LastHealthTimeMs = TimeMillis;
		S.HealthBlinkTime = S.TickCount + 20; // damage → 20-tick blink window (:1158)
	}
	else if (CurrentHealth > S.LastHealth && bDamageCooldown)
	{
		S.LastHealthTimeMs = TimeMillis;
		S.HealthBlinkTime = S.TickCount + 10; // heal → 10-tick blink window (:1161)
	}

	if (TimeMillis - S.LastHealthTimeMs > 1000.0)
	{
		S.DisplayHealth = CurrentHealth; // displayHealth snaps to real health after 1 s (:1164-1167)
		S.LastHealthTimeMs = TimeMillis;
	}

	S.LastHealth = CurrentHealth; // :1169
}
