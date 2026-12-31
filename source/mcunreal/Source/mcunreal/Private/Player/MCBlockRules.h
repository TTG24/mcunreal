// MCBlockRules.h: what the client has to know about blocks before it sends a click or shows its result: what bone meal does, where fire burns, where a cushion lies.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;

struct FMCRuleWorld // the world, or something that stands for it
{
	TFunction<uint32(int32, int32, int32)> State; TFunction<int32(int32, int32, int32)> Light, Biome, Top; TFunction<bool(const FIntVector&)> Clear; // Light: the brighter one of lamps and sky; Top(kind, x, z): how high the world is there; Clear: nobody stands there
	int32 MinY = -64, Height = 384, SeaLevel = 63;
	uint32 At(const FIntVector& P) const { return State(P.X, P.Y, P.Z); } bool Inside(int32 Y) const { return Y >= MinY && Y < MinY + Height; }
};

namespace MCBlockRules
{
	FMCRuleWorld World(const UMCConnection& C, const UMCWorldManager* WM);
	bool HasTag(uint32 State, const TCHAR* Tag); bool Air(uint32 State); bool Solid(uint32 State); bool Sturdy(uint32 State, int32 Face);
	bool FullWater(const FMCRuleWorld& W, const FIntVector& Pos);
	bool Bonemeal(const FMCRuleWorld& W, const FIntVector& Pos);                               // it does something there (MCGrowth.cpp)
	uint32 Fire(const FMCRuleWorld& W, const FIntVector& Pos);                                 // the fire that would burn there
	bool FireFits(const FMCRuleWorld& W, const FIntVector& Pos, bool bPortalDimension);
	bool CushionPlaces(const FMCRuleWorld& W, const FVector& Eye, const FIntVector& Clicked, int32 Face, const FVector& Hit);
}
