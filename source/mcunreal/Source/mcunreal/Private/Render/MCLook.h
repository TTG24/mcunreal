// MCLook.h: the realistic look of the Fabulous preset in the game (module MCTerrainGpu, MCLit.h): switches it on and off and gives it the game's values. Off, nothing here runs and every picture is Java's.
#pragma once
#include "CoreMinimal.h"
class UMaterialInterface;

bool MCLook_On();                    // game thread and mesh workers
int32 MCLook_Version();              // changes when it is switched; for those who keep materials
void MCLook_Options();               // after the options changed (MCApplyMcOptions)
void MCLook_Tick(UWorld* W, const FVector& Eye, bool bSnow, float DeltaTicks); // once a frame, after the camera moved
void MCLook_Env(FLinearColor* Lightmap, FLinearColor* Row16); // the light for all unlit materials (Render/MCEnvTexture.cpp): their surfaces get as bright as the lit ones around them, and no fog of their own
UMaterialInterface* MCLook_Terrain(int32 Kind);               // 0 solid, 1 water, 2 glass of the graphics card's terrain, 3 glass of a chunk's own mesh; null while it is off
UMaterialInterface* MCLook_For(UMaterialInterface* M, bool bMesh); // the lit material for a material of MCMakeWorldMaterial, or M itself: off, or translucent, or glowing. bMesh: for a ProceduralMesh
FVector MCLook_LightDirection();
struct FMCSkinMask { int32 W = 0, H = 0; TBitArray<> Bits; FColor Mean = FColor::White; bool Solid(int32 X, int32 Y) const { return X >= 0 && Y >= 0 && X < W && Y < H && Bits[Y * W + X]; } }; // where a texture is solid, rows as it is stored
const FMCSkinMask* MCLook_Mask(UMaterialInterface* M); // of the texture of a material of MCMakeWorldMaterial; null if it is none of the plain cut-out ones or has no holes
