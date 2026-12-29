// Minecraft is right-handed (x east, y up, z south), Unreal left-handed (x forward, y right, z up). Swapping y and z converts one into the other
// WITHOUT mirroring: Unreal = (x, z, y) * 100. Negating an axis on top of that draws the whole world mirrored (it did until 2026-12-21).
// Camera: Unreal yaw = Minecraft yaw + 90, pitch = -pitch. A quad that is counter-clockwise in Minecraft axes uses triangles 0 1 2, 0 2 3.
#pragma once
#include "CoreMinimal.h"
FORCEINLINE FVector MCToUE(double X, double Y, double Z) { return FVector(X, Z, Y) * 100.0; }
FORCEINLINE FVector MCToUE(const FVector& P) { return FVector(P.X, P.Z, P.Y) * 100.0; }
FORCEINLINE FVector MCFromUE(const FVector& P) { return FVector(P.X, P.Z, P.Y) / 100.0; }
