// The whole FishingHookRenderer.java submit (:34-64): the camera-facing bobber quad and the 16 fishing-line segments,
// both written into Out relative to Ctx.At (the hook's interpolated position). HandPos = the owner's getPlayerHandPos.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCVisualCtx.h"

// Bobber quad (:37-46, vertex() :100-109, texture entity/fishing/fishing_hook.png :22, present at
// mcunreal/Content/MCUnreal/Textures/mob/fishing/fishing_hook.png) into Out["mob/fishing/fishing_hook"], then the line
// (:48-61): HookToHand = HandPos - (Ctx.At + (0, 0.25, 0)) (:146-148), 16 segments via MCFishing_Line (MCLeashLines.cpp:146),
// each a camera-facing black quad (setColor(-16777216) :131) of width appropriateLineWidth px (:51, Window.java:761-762,
// max(2.5F, windowWidth / 1920 * 2.5F)) through RenderTypes.lines (:52, RenderTypes.java:532-537); the quads are built by
// MCDecal_FishingLine (MCEntityDecals.cpp:53) at the viewport's line count (720 fallback, the card's 1 px per 720 lines).
void MCFishing_Emit(const FMCVisualCtx& Ctx, const FVector& HandPos, FMCItemMeshes& Out);

// getPlayerHandPos (:70-94) from the owner's synched record. EyePos = GetRenderPos + eye height (Entity.java:2038-2043;
// the height is not synched: player/mannequin 1.62, else 0.85 * bbHeight per Entity.java:3588, MCEntityDecals.cpp:103
// precedent). Yaw = BodyYaw = Owner.GetRenderYaw(): yBodyRotO/yBodyRot (:84) are client-side and not synched, so the
// lerp is a no-op. bCrouching = DATA_POSE == 5 (MCEntityRender.cpp:192). bRightArm = getHoldingArm == RIGHT (:66-68, :71):
// main hand (Equip[0]) a fishing rod -> mainArm, else the opposite; mainArm = Avatar::DATA_PLAYER_MAIN_HAND (0 LEFT,
// 1 RIGHT), default RIGHT (Avatar.java:14,48) when absent. Swing = 0: getSwingAnimation (:144) is client-side swing time
// (LivingEntity.SwingState :4090-4130), not synched and not kept on the record, so swing2 = Mth.sin(Mth.sqrt(0) * PI) = 0 (:145).
// PlayerScale = Owner.Scale() (:87). bOwnFirstPerson = isFirstPerson() && owner == local player (:72); Fov =
// options.fov().intValue() (:73), MC vertical degrees. The first-person branch takes the camera basis from GEngine's
// PlayerCameraManager (MCEntityActor.cpp:482-483 precedent), ZNear 0.05 (Camera.java:43) and the viewport aspect;
// the maths itself is the generic MCFishing_HandPos (MCLeashLines.h:60).
FVector MCFishing_HandPos(const FMCEntityRecord& Owner, bool bOwnFirstPerson, float Partial, float Fov);