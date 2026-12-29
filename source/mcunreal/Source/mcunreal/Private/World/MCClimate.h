// MCClimate.h: where it rains and where it snows. The server decides the same way, so its snow and ours end at the same height.
#pragma once
#include "CoreMinimal.h"

enum class EMCFalls : uint8 { Unknown, Nothing, Rain, Snow }; // Unknown: the place is not loaded
namespace MCClimate
{
	EMCFalls At(int32 X, int32 Y, int32 Z);      // what falls here when it rains anywhere
	EMCFalls OnGround(int32 X, int32 Z);
	bool RainsOn(int32 X, int32 Y, int32 Z);     // now, and nothing is above it
	FColor Land(int32 X, int32 Z);               // for ULTRA: red rain, green snow, blue open sea, alpha swamp
	int32 SeaLevel();
}
