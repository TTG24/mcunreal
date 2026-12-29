// FireworkExplosion (m264 world/item/component/FireworkExplosion.java): one star of a rocket.
#pragma once

#include "CoreMinimal.h"

struct FMCFireworkExplosion { int32 Shape = 0; TArray<int32> Colors, FadeColors; bool bTrail = false, bTwinkle = false; }; // Shape id: small_ball, large_ball, star, creeper, burst
