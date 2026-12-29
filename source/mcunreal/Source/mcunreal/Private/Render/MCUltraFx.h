// MCUltraFx.h: what happens in the game and only ULTRA shows: plants that bend, stirred water, smoke, sparks, explosions, bolts, breath. Fills FMCUltraFx (MCUltra.h) once a frame; the card draws it. Places: Minecraft blocks. Game thread.
#pragma once
#include "CoreMinimal.h"

void MCUltraFx_Tick(class UWorld* W, const FVector& Eye, const struct FMCLitState& S, bool bAnew); // Eye: Unreal units
void MCUltraFx_Explosion(const FVector& At, float Radius);
void MCUltraFx_Particle(const FString& Type, const FVector& At, const FVector& Vel); // a particle of Java's has been made: fire and lava get smoke and sparks to it
void MCUltraFx_Bolt(const FVector& At, int64 Seed);
void MCUltraFx_Frozen(float Share); // how frozen the player is, 0..1
float MCUltraFx_Focus(); // blocks to what the spyglass looks at, 0: no spyglass
