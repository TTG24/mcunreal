// What the player list remembers of somebody's hearts, so that a change blinks.
#pragma once
#include "CoreMinimal.h"

struct FMCTabHealth
{
	int32 LastValue = 0, DisplayedValue = 0, LastUpdateTick = 0, BlinkUntilTick = 0;
	void Init(int32 Value) { DisplayedValue = LastValue = Value; }
	void Update(int32 Value, int32 Tick) { constexpr int32 Second = 20; if (Value != LastValue) { BlinkUntilTick = Tick + (Value < LastValue ? Second : Second / 2); LastValue = Value; LastUpdateTick = Tick; } if (Tick - LastUpdateTick > Second) DisplayedValue = Value; } // a loss blinks twice as long
	bool IsBlinking(int32 Tick) const { const int32 Left = BlinkUntilTick - Tick; return Left > 0 && Left % 6 >= 3; }
};
