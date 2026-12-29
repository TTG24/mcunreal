// MCLookLamps.h: only for the realistic look: the colour of the block light (Java's light has none), and the blocks round the camera as voxels for the trace of light (MCTerrainGpu/MCLitVoxel.h). Made by the mesh workers and by tasks of their own.
#pragma once
#include "CoreMinimal.h"
struct FMCChunk; class UMCWorldManager;

class FMCLookLamps // the lamps in and around one chunk
{
public:
	FMCLookLamps(int32 CX, int32 CZ, TFunctionRef<const FMCChunk*(int32 dX, int32 dZ)> Chunk, int32 MinY = MIN_int32, int32 MaxY = MAX_int32); // the chunk and its eight neighbours; only lamps between these heights
	uint8 At(float X, float Y, float Z) const; // blocks, from the corner of the chunk, Y of the world: MCTerrainGpu_LightColor of the light that arrives there
	bool Any() const { return Cells.Num() > 0; }
	struct FUse { explicit FUse(const FMCLookLamps* L); ~FUse(); }; // while it lives, MCLook_Hue on this thread asks these lamps
private:
	struct FLamp { int16 X, Y, Z; uint8 Level, Hue; }; TMap<uint32, TArray<FLamp>> Cells; mutable TMap<uint32, uint8> Known;
};
uint8 MCLook_Hue(const FVector3f& Pos, uint8 BlockLight); // Pos in 1/16 block from the corner of the chunk, as FMCVertex; 0 = the ordinary warm light
uint8 MCLook_HueAt(const FVector& World);                 // game thread, Unreal units: for mobs and items; only near the camera
void MCLook_Voxels(UMCWorldManager* WM, const FVector& Eye, const FString& Level, bool bOn); // once a frame: keeps the box round the camera up to date, a few chunk columns at a time

uint8 MCLook_HueOf(uint32 State); // colour of the light of a block by its name
