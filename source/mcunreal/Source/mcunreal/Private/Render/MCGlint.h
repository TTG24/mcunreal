// The shine on enchanted things.
#pragma once
#include "CoreMinimal.h" // int64 (UE global typedef, CoreTypes.h)

struct FMCGlintState
{
	float O0 = 0.0F, O1 = 0.0F;
};

namespace MCGlintScale
{
	inline constexpr float Item = 8.0F;
	inline constexpr float Entity = 0.5F;
	inline constexpr float Armor = 0.16F;
}

void MCGlint_Offsets(int64 NowMs, FMCGlintState& Out);