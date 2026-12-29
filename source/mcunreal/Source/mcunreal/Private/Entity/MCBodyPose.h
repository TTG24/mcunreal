#pragma once

#include "Entity/MCModelDraw.h"

struct FMCEntityRecord;

// LivingEntityRenderer.submit pose stack + getRenderOffset + isUpsideDown, ported 1:1 from S/c264/net/minecraft/client/renderer/entity/LivingEntityRenderer.java
void MCBody_Pose(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R, FMCPose& P);
// getRenderOffset overrides: AvatarRenderer.java:69-72 (crouch), EndermanRenderer.java:29-37 (creepy jitter), ShulkerRenderer.java:29-31 (teleport interpolation). MC block units, added to At.
FVector MCBody_Offset(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R);
// EntityRenderer.isEntityUpsideDown (:228-235): Dinnerbone/Grumm custom name, AvatarRenderer.java:282-292 player/cape override.
bool MCBody_IsUpsideDown(const FString& Type, const FMCEntityRecord& R);
bool MCBody_BedPosition(const FMCEntityRecord& R, FVector& Out); // LivingEntity.setPosToBed (LivingEntity.java:3800-3818): where the sleeper lies; false without a bed there
int32 MCBody_BedOrientation(const FMCEntityRecord& R); // Direction ordinal of the bed slept in, 0 none