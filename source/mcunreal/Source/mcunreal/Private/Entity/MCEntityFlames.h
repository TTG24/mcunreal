// Entity flames on burning entities: FlameFeatureRenderer.java ported 1:1; the Java cites are inline in MCEntityFlames.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

// Entity.isOnFire client rule (Entity.java:2752-2755): synched shared flags bit 0 set and the type is not fire immune.
bool MCFlame_IsBurning(const FMCVisualCtx& Ctx);
// Entity.displayFireAnimation (Entity.java:3366-3368): burning, not a spectator (Player.java:1652-1654) and not a falling block (FallingBlockEntity.java:316-318).
bool MCFlame_Display(const FMCVisualCtx& Ctx);
// FlameFeatureRenderer.prepare (:29-66): the stacked camera-facing fire quads, entity-relative blocks.
// Width/Height = state.boundingBoxWidth/Height (EntityRenderer.java:169-170); CameraYaw = the MC camera yaw in degrees.
void MCFlame_Emit(const FMCVisualCtx& Ctx, float Width, float Height, float CameraYaw, FMCItemMeshes& Out);