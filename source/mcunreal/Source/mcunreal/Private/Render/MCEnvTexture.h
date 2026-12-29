// One 16x20 float texture that carries everything the shaders need from FMCEnvironment, refreshed every frame:
// rows 0-15 = lightmap (x = block light, y = sky light), row 16-17 = fog, sky and cloud values. No mesh or material changes with the time.
#pragma once

#include "CoreMinimal.h"

class UTexture2D;
class UMaterial;
class UMaterialExpression;

UTexture2D* MCEnvTexture();
// Look = view direction, Eye = camera position, both in Minecraft axes. Call once per frame on the game thread.
void MCEnvTexture_Update(const FVector3f& Look, const FVector& Eye, bool bEyeInWater, bool bEyeInLava, bool bEyeInPowderSnow, int32 EyeSkyLight, float DeltaTicks);

// HLSL shared by all materials; the custom node needs an input named EnvTex (MCEnvTexture()).
//   MCFOG(rgb, D)  = include/fog.glsl apply_fog with D = position relative to the camera in blocks, Minecraft axes
#define MCENV_HLSL_FOG TEXT( \
	"float4 F0 = EnvTex.Load(int3(0,16,0)), F1 = EnvTex.Load(int3(1,16,0));\n" \
	"float Sph = length(D), Cyl = max(length(D.xz), abs(D.y));\n" \
	"float FogV = max(saturate((Sph - F1.x) / max(F1.y - F1.x, 1e-4)), saturate((Cyl - F1.z) / max(F1.w - F1.z, 1e-4)));\n" \
	"C.rgb = lerp(C.rgb, F0.rgb, FogV);\n")

struct FMCCloudFog { float Bottom = 0.0f, X = 0.0f, Z = 0.0f, Reach = 0.0f; int32 Kind = 0; TArray<uint32> Bits; }; // the clouds as Improved Fog needs them (terrain.fsh CLOUDS_IN_FOG): blocks above the eye, the eye in the pattern, 0 off 1 fast 2 fancy, 256 x 256 cells. Filled by Render/MCSkyRenderer.cpp
extern FMCCloudFog GMCCloudFog;
