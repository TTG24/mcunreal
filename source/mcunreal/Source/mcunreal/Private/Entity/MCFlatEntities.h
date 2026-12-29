// Flat-quad entities: experience orb + painting (port of c264 ExperienceOrbRenderer.java / PaintingRenderer.java, m264 PaintingVariants.java).
#pragma once

#include "CoreMinimal.h"

// One quad in Minecraft axes, block units, relative to the entity; UV 0..1 inside its own texture.
struct FMCFlatQuad {
	FVector P[4];        // corners in vanilla vertex order.
	FVector2D UV[4];     // matching uvs.
	FVector N;           // face normal, Minecraft axes.
	int32 LightX = 0;    // block whose light is sampled (PaintingRenderer.java:96); 0,0,0 for the orb (packed entity light, no block sample).
	int32 LightY = 0;
	int32 LightZ = 0;
	FString Texture;
	int32 Color = -1;    // ARGB; opaque -1 as in PaintingRenderer.java:194.
};

// Painting variant table row (m264 PaintingVariants.java:64-116 bootstrap: name, width, height).
struct FMCFlatPaintingVariant {
	const char* Name;
	int32 Width;
	int32 Height;
};

// Variant lookup by registry name ("kebab", ...); nullptr when unknown.
const FMCFlatPaintingVariant* MCPainting_FindVariant(const FString& Name);

// Experience orb quad (ExperienceOrbRenderer.java:30-59). LightBoost: block-light boost +7, caller clamps to 0..15 (ExperienceOrbRenderer.java:26-28).
void MCOrb_Build(int32 Value, float AgeInTicks, const FQuat& Camera, TArray<FMCFlatQuad>& Out, int32& LightBoost);

// Entity position = AABB centre from Painting.calculateBoundingBox (Painting.java:149-162) set by HangingEntity.recalculateBoundingBox (HangingEntity.java:74-81).
// Direction2D: 0 SOUTH, 1 WEST, 2 NORTH, 3 EAST (Direction.java:34-37 data2d). AttachedPos = the block the painting hangs on (HangingEntity.pos).
FVector MCPainting_Center(const FString& Variant, int32 Direction2D, const FIntVector& AttachedPos);

// Painting quads: front, back and edges, one light sample block per segment (PaintingRenderer.java:59-179), rotated by 180 - Direction2D * 90 about Y (PaintingRenderer.java:37).
void MCPainting_Build(const FString& Variant, int32 Direction2D, const FIntVector& AttachedPos, TArray<FMCFlatQuad>& Out);