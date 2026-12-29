// Rules of the block classes that the client asks before it sends or predicts a click: bone meal, fire, portal frames, replaceable blocks.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;

struct FMCRuleWorld // LevelReader: what the client knows of the world
{
	TFunction<uint32(int32, int32, int32)> State; // block state id
	TFunction<int32(int32, int32, int32)> Light;  // getRawBrightness(pos, 0): the brighter one of block and sky light
	TFunction<int32(int32, int32, int32)> Biome;  // LevelReader.getBiome: number in minecraft:worldgen/biome, -1 = not known
	TFunction<int32(int32, int32, int32)> Top;    // Level.getHeight(type, x, z); the type is the id of Heightmap.Types
	TFunction<bool(const FIntVector&)> Clear;     // EntityGetter.isUnobstructed(null, the whole block)
	int32 MinY = -64, Height = 384, SeaLevel = 63;
	uint32 At(const FIntVector& P) const { return State(P.X, P.Y, P.Z); }
	bool Inside(int32 Y) const { return Y >= MinY && Y < MinY + Height; } // isInsideBuildHeight
};
namespace MCBlockRules
{
	FMCRuleWorld World(const UMCConnection& C, const UMCWorldManager* WM);
	bool HasTag(uint32 State, const TCHAR* Tag);  // BlockState.is(tag); Tag without "minecraft:", from the tags the server sent
	bool Air(uint32 State);
	bool Solid(uint32 State); // BlockState.isSolid (calculateSolid, BlockBehaviour.java:490-512)
	bool Sturdy(uint32 State, int32 Face); // isFaceSturdy
	bool Survives(const FMCRuleWorld& W, uint32 State, const FIntVector& Pos); // BlockState.canSurvive of the blocks that can hold water; the others say yes
	bool CushionPlaces(const FMCRuleWorld& W, const FVector& Eye, const FIntVector& Clicked, int32 Face, const FVector& Hit); // CushionItem.useOn up to Cushion.canBePlacedAt
	bool Bonemeal(const FMCRuleWorld& W, const FIntVector& Pos); // BoneMealItem.growCrop on the client: a BonemealableBlock whose isValidBonemealTarget says yes
	bool FullWater(const FMCRuleWorld& W, const FIntVector& Pos); // BoneMealItem.growWaterPlant on the client (:83-85)
	uint32 Fire(const FMCRuleWorld& W, const FIntVector& Pos);    // BaseFireBlock.getState (:40-44)
	bool FireFits(const FMCRuleWorld& W, const FIntVector& Pos, bool bPortalDimension); // BaseFireBlock.canBePlacedAt (:170-173)
}
