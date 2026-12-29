// MCNameTag.cpp — name tag show/hide decision and per-draw-call text layers.
// Sources (c264 client 26.4): EntityRenderer.shouldShowName (EntityRenderer.java:113-115),
// EntityRenderer.extractNameTags distance gate (EntityRenderer.java:246-268), LivingEntityRenderer.shouldShowName
// (LivingEntityRenderer.java:198-226), SubmitNodeCollection.submitNameTag draw calls (SubmitNodeCollection.java:121-152),
// AvatarRenderer deadmau5 offset (AvatarRenderer.java:142-149), ARGB helpers (ARGB.java:284-290,341-343).
#include "Entity/MCNameTag.h"

bool MCNameTag_Shows(bool bHasCustomName, bool bCustomNameVisible, bool bIsPlayer, bool bSneaking, bool bInvisibleToMe, bool bIsCrosshairTarget, double DistanceSq, double MaxDistSq)
{
	// LivingEntityRenderer.shouldShowName:208,225 — isVisibleToPlayer = !entity.isInvisibleTo(player) is required
	// by the final return; invisible entities never show a tag. The base EntityRenderer.shouldShowName:113-115
	// (non-living entities, armor stands) has no invisibility clause — the caller passes bInvisibleToMe = false there.
	if (bInvisibleToMe)
	{
		return false;
	}

	// EntityRenderer.extractNameTags:254 — the name tag is only extracted within Mth.square(nameTagDistance);
	// beyond that state.nameTag = null. nameTagDistance = the synced name_tag_distance attribute (id 27, default 64.0)
	// for living entities (LivingEntityRenderer.java:302), the fixed 64.0 otherwise (EntityRenderer.java:247);
	// the caller passes the squared value as MaxDistSq.
	if (DistanceSq >= MaxDistSq)
	{
		return false;
	}

	// EntityRenderer.shouldShowName:113-115: entity.shouldShowName() || entity.hasCustomName() && entity == crosshairPickEntity.
	// entity.shouldShowName(): Player returns true always (Player.java:1614-1616); LivingEntity/Entity return
	// isCustomNameVisible() (LivingEntity.java:2372-2374, Entity.java:3484-3486).
	const bool bShouldShowName = bIsPlayer ? true : bCustomNameVisible;
	return bShouldShowName || (bHasCustomName && bIsCrosshairTarget);

	// Not ported (no parameters in the card's signature, caller-side concerns):
	// - discrete entity cull distanceToCameraSq >= 1024.0 (LivingEntityRenderer.java:199-204) — needs isDiscrete;
	//   the caller (MCEntityActor.cpp DrawNameTag) applies it for living entities.
	// - team name tag visibility rules ALWAYS/NEVER/HIDE_FOR_OTHER_TEAMS/HIDE_FOR_OWN_TEAM (LivingEntityRenderer.java:209-223);
	//   the caller applies them.
	// - !hud.isHidden(), entity != cameraEntity, !entity.isVehicle() (LivingEntityRenderer.java:225); the caller applies
	//   hud/vehicle, cameraEntity is not synched.
	// bSneaking: vanilla Java has no crouch clause in shouldShowName — sneaking only lowers the NAME_TAG attachment
	// in world space (EntityAttachment.java:9,25 AT_HEIGHT with the Avatar crouching dimensions, Avatar.java:31-33),
	// applied by MCNameTag_Mesh in its translate.
}

void MCNameTag_Layers(int32 TextWidth, bool bDeadmau5Offset, float BackgroundOpacityOption, TArray<FMCNameTagLayer>& Out)
{
	// SubmitNodeCollection.java:137
	const float X = -static_cast<float>(TextWidth) / 2.0F;

	// Y: the submitNameDisplay offset is passed as the text y of every draw call
	// (EntityRenderer.java:125-136 offset param -> SubmitNodeCollection.java:144-147 -> nameTag(..., y, ...) :154-156
	// -> TextFeatureRenderer.Content.Text(x, y, ...) :164). Deadmau5 (showExtraEars) uses -10 (AvatarRenderer.java:146).
	// The crouch drop is not a text offset: vanilla lowers the attachment itself (MCNameTagCrouchDrop), applied by
	// MCNameTag_Mesh in world space before the camera rotation.
	const float Y = bDeadmau5Offset ? MCNameTagDeadmau5Y : 0.0F;

	// backgroundAlpha = optionsRenderState.getBackgroundOpacity(0.25F) (SubmitNodeCollection.java:138), passed in as
	// BackgroundOpacityOption. backgroundColor = ARGB.color(backgroundAlpha, -16777216) (SubmitNodeCollection.java:139):
	// ARGB.color(float alpha, int rgb) = as8BitChannel(alpha) << 24 | rgb & 0xFFFFFF (ARGB.java:288-290),
	// as8BitChannel(v) = floor(v * 255) (ARGB.java:341-343); -16777216 & 0xFFFFFF = 0 -> black background.
	const int32 BackgroundA = FMath::FloorToInt(BackgroundOpacityOption * 255.0F);

	// textAlpha = Math.max((backgroundAlpha + 0.75F) * 0.5F, 0.5F) (SubmitNodeCollection.java:140);
	// textColor = ARGB.color(textAlpha, -1) (SubmitNodeCollection.java:141): -1 & 0xFFFFFF = 0xFFFFFF -> white text.
	const float TextAlphaF = FMath::Max((BackgroundOpacityOption + 0.75F) * 0.5F, 0.5F);
	const int32 TextA = FMath::FloorToInt(TextAlphaF * 255.0F);

	const FColor Background(0, 0, 0, static_cast<uint8>(BackgroundA));
	// Solid pass colors: color = -1 (opaque white, ARGB int -1 = 0xFFFFFFFF), backgroundColor = 0 (SubmitNodeCollection.java:144).
	const FColor SolidText(255, 255, 255, 255);
	const FColor SolidBackground(0, 0, 0, 0);

	// Vanilla draw order for a non-discrete entity (seeThrough = !state.isDiscrete, EntityRenderer.java:130,135),
	// SubmitNodeCollection.java:143-145: [0] solid pass — opaque white text, no background, emission light +2,
	// Font.DisplayMode.NORMAL; [1] see-through pass — faded text + faded black background, Font.DisplayMode.SEE_THROUGH.
	// (The solid pass goes to the solid queue when alpha(text) == 255 && alpha(background) == 0, SubmitNodeCollection.java:168-181.)
	Out.Add({ X, Y, SolidText, SolidBackground, false });
	Out.Add({ X, Y, FColor(255, 255, 255, static_cast<uint8>(TextA)), Background, true });
}