// Entity shadows, vanilla 26.4 (c264): EntityRenderer.extractShadow (:283-317) / extractShadowPiece (:319-338)
// and the ShadowFeatureRenderer quads + shadow.png UVs (feature/ShadowFeatureRenderer.java:29-48). Block shapes come
// from FMCPhysicsData (the DumpPhysics dump); block state ids are the client registry ids (same space as GMCBlockRegistry).
#pragma once

#include "CoreMinimal.h"
#include "Player/MCPhysics.h"

// One flat shadow quad on top of a block below the entity: corners in Minecraft axes, blocks, relative to the
// entity position (EntityRenderState.ShadowPiece relativeX/Y/Z, state/EntityRenderState.java:58), plus UVs and alpha.
struct FMCShadowQuad
{
	FVector P[4];
	FVector2D UV[4];
	float Alpha = 0.0f;
};

// EntityRenderer.extractShadow (:283-317) + extractShadowPiece (:319-338), in vanilla's z/x/y loop order (:301-311).
// EntityPos = state.x/y/z in blocks (Minecraft axes). Radius = the renderer's shadowRadius (MCEntityShadow_Radius);
// Strength = getShadowStrength (default 1.0F, EntityRenderer.java:42; item and experience_orb use 0.75F,
// ItemEntityRenderer.java:28 / ExperienceOrbRenderer.java:23). DistanceSqToCamera = state.distanceToCameraSq
// (state/EntityRenderState.java:24). GetState(x,y,z) -> block state id (FMCPhysWorld::GetState),
// GetBrightness0to15 -> level.getMaxLocalRawBrightness (:324). Appends nothing when Radius <= 0 (:288) or pow <= 0 (:291).
void MCEntityShadow_Build(const FVector& EntityPos, float Radius, float Strength, double DistanceSqToCamera,
	TFunctionRef<uint32(int32, int32, int32)> GetState, TFunctionRef<int32(int32, int32, int32)> GetBrightness0to15,
	TArray<FMCShadowQuad>& Out);

// The shadowRadius every c264 renderer sets (grep "shadowRadius" in S/c264), by entity type name
// ("minecraft:zombie" or "zombie"). Scale multiplies the base: cube mobs (slime, magma_cube, sulfur_cube) pass
// state.size (AbstractCubeMobRenderer.java:15-17 radius = size * 0.25F), the giant passes 6.0 (EntityRenderers.java:96,
// GiantMobRenderer.java:16 radius = 0.5F * scale), everyone else 1.0 (vanilla radii do not scale with the entity).
// bBaby is ignored: vanilla gives babies the same radius (AgeableMobRenderer.java:15-16 passes one shadow to both models).
// Types whose renderer never sets shadowRadius return 0 (EntityRenderer.java:41 field left uninitialized) = no shadow.
float MCEntityShadow_Radius(const FString& TypeName, bool bBaby, float Scale);