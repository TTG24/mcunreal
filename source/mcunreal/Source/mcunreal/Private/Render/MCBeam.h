// MCBeam.h: beams of light: beacons, gateways of the end, tests.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

constexpr double MCBeam_Endless = 2048; // blocks
struct FMCBeamLook { double Core = 0.2, Glow = 0.25, Stretch = 1; }; // half the width of the core and of the glow, in blocks; Stretch: of the picture along it
double MCBeam_Width(const FIntVector& At); // wider when it is far away, so that it can still be seen
// At: the corner of its block, in blocks from the start of the meshes. Far: where the large part of the picture's place goes for a mesh of its own, whose numbers are not exact enough for all of it
void MCBeam_Emit(FMCModelMesh& Core, FMCModelMesh& Glow, const FVector& At, double From, double Height, uint32 Color, const FMCBeamLook& Look, float Partial, TArray<FVector2D>* CoreFar = nullptr, TArray<FVector2D>* GlowFar = nullptr);
