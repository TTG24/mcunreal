// One small float texture that carries everything the shaders need from FMCEnvironment, refreshed every frame:
// what lies where stands in Shaders/MCTerrain/MCColour.ush. No mesh or material changes with the time.
#pragma once

#include "CoreMinimal.h"

class UTexture2D;
class UMaterial;
class UMaterialExpression;

UTexture2D* MCEnvTexture();
// Look = view direction, Eye = camera position, both in Minecraft axes. Call once per frame on the game thread.
void MCEnvTexture_Update(const FVector3f& Look, const FVector& Eye, bool bEyeInWater, bool bEyeInLava, bool bEyeInPowderSnow, int32 EyeSkyLight, float DeltaTicks);

struct FMCCloudFog { float Bottom = 0.0f, X = 0.0f, Z = 0.0f, Reach = 0.0f; int32 Kind = 0; TArray<uint32> Bits; }; // the clouds as Improved Fog needs them (MCCloudsBehind): blocks above the eye, the eye in the pattern, 0 off 1 fast 2 fancy, 256 x 256 cells. Filled by Render/MCSkyRenderer.cpp
extern FMCCloudFog GMCCloudFog;
