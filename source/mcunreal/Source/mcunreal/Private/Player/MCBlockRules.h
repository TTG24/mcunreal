// Rules of the block classes that the client asks before it sends or predicts a click: bone meal, fire, portal frames, replaceable blocks.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;

struct FMCRuleWorld // LevelReader: what the client knows of the world
{
	TFunction<uint32(int32, int32, int32)> State; // block state id
	TFunction<int32(int32, int32, int32)> Light;  // getRawBrightness(pos, 0): the brighter one of block and sky light
	TFunction<int32(int32, int32, int32)> Biome;
	TFunction<int32(int32, int32, int32)> Top;
	TFunction<bool(const FIntVector&)> Clear;
	int32 MinY = -64, Height = 384, SeaLevel = 63;
	uint32 At(const FIntVector& P) const { return State(P.X, P.Y, P.Z); }
	bool Inside(int32 Y) const { return Y >= MinY && Y < MinY + Height; } // isInsideBuildHeight
};
namespace MCBlockRules
{
	FMCRuleWorld World(const UMCConnection& C, const UMCWorldManager* WM);
	bool HasTag(uint32 State, const TCHAR* Tag);
	bool Air(uint32 State);
	bool Solid(uint32 State);
	bool Sturdy(uint32 State, int32 Face); // isFaceSturdy
	bool Survives(const FMCRuleWorld& W, uint32 State, const FIntVector& Pos);
	bool CushionPlaces(const FMCRuleWorld& W, const FVector& Eye, const FIntVector& Clicked, int32 Face, const FVector& Hit);
	bool Bonemeal(const FMCRuleWorld& W, const FIntVector& Pos);
	bool FullWater(const FMCRuleWorld& W, const FIntVector& Pos);
	uint32 Fire(const FMCRuleWorld& W, const FIntVector& Pos);
	bool FireFits(const FMCRuleWorld& W, const FIntVector& Pos, bool bPortalDimension);
}
