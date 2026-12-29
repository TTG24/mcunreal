// Name tags, ported from the c264 (26.4 client) name tag pipeline. In 26.4 the old NameTagFeatureRenderer is gone;
// the draw calls live in SubmitNodeCollection.submitNameTag and the show/hide decision in EntityRenderer.shouldShowName
// + LivingEntityRenderer.shouldShowName. Score text stacks above the name via EntityRenderer.submitNameDisplay.
#pragma once

#include "CoreMinimal.h"

// True when the tag is drawn. Port of EntityRenderer.shouldShowName (EntityRenderer.java:113-115):
//   entity.shouldShowName() || entity.hasCustomName() && entity == crosshairPickEntity
// with entity.shouldShowName() = true for players (Player.java:1614-1616) and isCustomNameVisible() otherwise
// (LivingEntity.java:2372-2374, Entity.java:3484-3486), gated by LivingEntityRenderer.shouldShowName:
// invisible-to-me (LivingEntityRenderer.java:208,225) and the name tag distance gate of EntityRenderer.extractNameTags
// (:254, compared squared). MaxDistSq = Mth.square(nameTagDistance): living entities use the synced attributes
// name_tag_distance (id 27, default 64.0) / below_name_distance (id 6, default 10.0)
// (LivingEntityRenderer.java:301-305, Attributes.java:22,80), everything else the fixed 64.0 (EntityRenderer.java:247).
bool MCNameTag_Shows(bool bHasCustomName, bool bCustomNameVisible, bool bIsPlayer, bool bSneaking, bool bInvisibleToMe, bool bIsCrosshairTarget, double DistanceSq, double MaxDistSq);

struct FMCNameTagLayer
{
	float X, Y;             // text position in font pixels: X = -font.width(name)/2 (SubmitNodeCollection.java:137), Y = text baseline offset
	FColor Text;            // as drawn (FColor is R,G,B,A); solid pass color = -1 = opaque white (SubmitNodeCollection.java:144)
	FColor Background;      // as drawn; solid pass backgroundColor = 0 = fully transparent (SubmitNodeCollection.java:144)
	bool bSeeThrough;       // true = SEE_THROUGH display mode pass (SubmitNodeCollection.java:145), false = NORMAL pass
};

// One entry per draw call of SubmitNodeCollection.submitNameTag, in vanilla order (SubmitNodeCollection.java:143-148).
// Non-discrete entities (the normal case, seeThrough = !state.isDiscrete, EntityRenderer.java:130,135) draw twice:
// [0] solid pass (opaque white text, no background, emission light +2), [1] see-through pass (faded text, faded black background).
// Discrete entities draw once: the see-through-style NORMAL pass with textColor/backgroundColor (SubmitNodeCollection.java:147) —
// callers with isDiscrete should drop entry [0]. BackgroundOpacityOption = optionsRenderState.getBackgroundOpacity(0.25F)
// (SubmitNodeCollection.java:138), the "Text Background Opacity" option, 0..1, default 0.25.
// The crouch drop is NOT a text offset: vanilla lowers the NAME_TAG attachment in world space (MCNameTagCrouchDrop),
// applied by MCNameTag_Mesh in its translate before the camera rotation.
void MCNameTag_Layers(int32 TextWidth, bool bDeadmau5Offset, float BackgroundOpacityOption, TArray<FMCNameTagLayer>& Out);

// Pose constants of the vanilla name tag pose stack (SubmitNodeCollection.submitNameTag):
// order = translate(attachment) -> rotate(camera.orientation) -> scale, i.e. camera facing is a single quaternion
// rotation between translate and scale, no euler decomposition (SubmitNodeCollection.java:133-135).
constexpr float MCNameTagAttachHeight = 0.5F;                  // translate(attachment.x, attachment.y + 0.5F, attachment.z) — SubmitNodeCollection.java:133
constexpr float MCNameTagScale = 0.025F;                       // scale(0.025F, -0.025F, 0.025F): 1 font px = 0.025 blocks, font +Y is down — SubmitNodeCollection.java:135
constexpr float MCNameTagScoreStep = 9.0F * 1.15F * 0.025F;    // score text drawn first, then translate(0, 9*1.15*0.025, 0) model units for the name — EntityRenderer.java:129-136
constexpr float MCNameTagDeadmau5Y = -10.0F;                   // AvatarRenderer.java:146: offset = showExtraEars (deadmau5) ? -10 : 0 font px, passed as text y — SubmitNodeCollection.java:144-147,154-156,164
constexpr float MCNameTagCrouchDrop = 0.3F;                    // sneaking lowers the NAME_TAG attachment in world space: the AT_HEIGHT fallback is (0, height, 0)
	                                                            // (EntityAttachment.java:9,25) and an Avatar's crouching dimensions are 1.5 high instead of the standing
	                                                            // 1.8 (Avatar.java:18,21,31-33, getDefaultDimensions :66-68), scaled by the Scale attribute
	                                                            // (LivingEntity.java:3733-3734); EntityRenderer.setNameTagAttachment reads them via getAttachments (:271-274).