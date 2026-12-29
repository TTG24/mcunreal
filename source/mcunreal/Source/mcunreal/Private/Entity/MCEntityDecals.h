// Shadow, leash and fishing line as FMCModelMesh for MCWorldTextureMaterial. The maths lives in MCEntityShadow.h and MCLeashLines.h.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"               // TFunctionRef (there is no FunctionRef.h in UE 5.9, MCHumanoidGear.h:7 precedent)
#include "Entity/MCLeashLines.h"
#include "Entity/MCVisualCtx.h"

// MCDecal_Shadow: runs MCEntityShadow_Build over Ctx.At (DistanceSqToCamera = |Ctx.At - Ctx.CameraPos|^2,
// EntityRenderState.java:24; Brightness = level.getMaxLocalRawBrightness, EntityRenderer.java:324), one quad per FMCShadowQuad.
// Vertex colour white with alpha = (uint8)(Q.Alpha * 255) (ShadowFeatureRenderer.java:42 ARGB.white(piece.alpha())),
// light (240, 240) = the packed 15728880 of :54 (block 15, sky 15, x 16). Positions (X, Z, Y) * 100 entity-relative
// like MCVis_Quad, UV per quad (v flipped), normal up, triangles {0,1,2, 0,2,3} (:43-46 corner order).
// Draw with MCWorldTextureMaterial("misc/shadow", false, true): vertex alpha is opacity.
void MCDecal_Shadow(const FMCVisualCtx& Ctx, float Radius, float Strength, TFunctionRef<int32(int32, int32, int32)> Brightness, FMCModelMesh& Out);

// MCDecal_Leash: each LeashState -> MCLeash_Build's 100-vertex triangle strip as triangles {i, i+1, i+2}
// (two-sided material, so winding does not matter), positions (P - EntityAt) in (X, Z, Y) * 100, colour from the strip,
// light = (BlockLight * 16, SkyLight * 16) (LeashFeatureRenderer.java:62 packs the 0-15 ints via LightCoordsUtil.pack),
// UV zero, normal up.
void MCDecal_Leash(const FVector& EntityAt, const FMCLeashState* States, int32 Count, FMCModelMesh& Out);

// MCDecal_FishingLine: HookToHand = HandPos - (HookAt + (0, 0.25, 0)) (FishingHookRenderer.java:147-148), MCFishing_Line
// gives the 32 hook-relative points; each of the 16 GL line segments (:55-59) becomes a camera-facing black quad
// (setColor(-16777216) :131). Line width px = Window.getAppropriateLineWidth = max(2.5F, WindowWidth / 1920 * 2.5F)
// (Window.java:761-762; window width read from GEngine's viewport, fallback 1920). World width at distance d:
// px * 2 * d * tan(FovYRad / 2) / ScreenHeight. Side = normalize(cross(segment dir, camera dir)); positions
// (X, Z, Y) * 100 hook-relative; per-vertex light = Light, normal = segment direction (:124-130).
void MCDecal_FishingLine(const FVector& HookAt, const FVector& HandPos, const FVector& CameraPos, float ScreenHeight, float FovYRad, const FVector2D& Light, FMCModelMesh& Out);

// MCDecal_LeashStates: the leash block of ER/EntityRenderer.java:187-235. Ctx = the leashed entity (Ctx.Type/At/YRot;
// YRot is already interpolated so EntityYawOld = EntityYaw = Ctx.YRot, partial 0), HolderType/HolderAt/HolderYaw =
// the getLeashHolder entity. LightAt samples (block, sky), each 0-15, at the floored eye positions (:191-196;
// the isOnFire -> 15 case of EntityRenderer.java:59 is the caller's job). Per-class overrides of getLeashOffset,
// supportQuadLeash, getQuadLeashOffsets, supportQuadLeashAsHolder, getQuadLeashHolderOffsets and getRopeHoldPosition
// are ported by registry type name in the cpp. Sizes: FMCGameplayData::EntitySize (the EntityTypes table, MCActions.cpp:63),
// babies scaled by MCBabyDims_AgeScale; eye = 0.85 * height with the MCEntityActor.cpp:283-284 / MCParticleHooks.cpp:124
// precedents (player 1.62, boats/rafts 0.5625). Returns 4 (quad connection) or 1 (single) and fills Out[0..Count-1];
// 0 when HolderType is empty (no leash holder, EntityRenderer.java:187/:236). Call only when the entity is leashed.
// RopeHoldOverride / HolderEyeOverride replace the computed rope hold position (:229) and holder eye position (:192) for the
// own player, whose LocalPlayer.getRopeHoldPosition (c264 LocalPlayer.java:1204-1214) and scaled dimensions the caller knows.
int32 MCDecal_LeashStates(const FMCVisualCtx& Ctx, const FString& HolderType, const FVector& HolderAt, float HolderYaw, TFunctionRef<FVector2D(const FVector&)> LightAt, FMCLeashState Out[4], const FVector* RopeHoldOverride = nullptr, const FVector* HolderEyeOverride = nullptr);