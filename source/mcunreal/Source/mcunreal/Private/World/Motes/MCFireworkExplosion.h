// How a firework bursts: shape, colours, trail and sparkle.
#pragma once

#include "CoreMinimal.h"

struct FMCFireworkExplosion { int32 Shape = 0; TArray<int32> Colors, FadeColors; bool bTrail = false, bTwinkle = false; }; // Shape id: small_ball, large_ball, star, creeper, burst
