// Full-screen overlays: Hud.java camera overlays (vignette, spyglass, equipment camera overlay, powder snow,
// portal, confusion), the sleep fade, vehicle hearts, and ScreenEffectRenderer's screen-space quads
// (block in the eye, water, fire) as FMCEyeQuad.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// One ScreenEffectRenderer screen quad (buildQuad, ScreenEffectRenderer.java:172-190): clip-space corners
// (x0,y0)-(x1,y1) at z, per-corner UVs in buildQuad vertex order (x0y0, x1y0, x1y1, x0y1), colour, and the
// pose translate/rotateY applied before the quad (fire quads only). TexW/TexH: caller sets the atlas size.
struct FMCEyeQuad
{
	FString Path;                                          // texture path below assets/minecraft (atlas for block/fire sprites)
	double X0 = 0, Y0 = 0, X1 = 0, Y1 = 0, Z = -0.5;       // buildQuad corners; z = -0.5 at all three submit sites (:111, :128, :155)
	double U00 = 0, V00 = 0, U10 = 0, V10 = 0, U11 = 0, V11 = 0, U01 = 0, V01 = 0; // uv at (x0,y0), (x1,y0), (x1,y1), (x0,y1)
	int32 Color = -1;
	double PoseX = 0, PoseY = 0, PoseRotY = 0;             // pose.translate(PoseX, PoseY, 0) then pose.rotateY(PoseRotY degrees)
	double TexW = 256, TexH = 256;
};

// Every value MCOverlays_Draw needs; player/world/equipment state is resolved by the caller.
struct FMCOverlayInput
{
	// Hud.extractRenderState (:231-255): camera overlays and vehicle hearts only while the HUD is shown (:234-241);
	// the sleep overlay draws even when hidden (:243).
	bool bHudHidden = false;

	// Hud.extractCameraOverlays (:282-318)
	bool bVignetteOption = false;                          // minecraft.options.vignette().get() (:283)
	bool bHasCamera = false;                               // camera != null in extractVignette (:1020)
	double DistToBorder = 0;                               // worldBorder.getDistanceToBorder(camera), double (:1021)
	double BorderLerpSpeed = 0;                            // worldBorder.getLerpSpeed(), double (WorldBorder.java:255) (:1023)
	double BorderWarningTime = 0;                          // worldBorder.getWarningTime(), int (WorldBorder.java:259) (:1023)
	double BorderLerpTarget = 0;                           // worldBorder.getLerpTarget(), double (WorldBorder.java:186) (:1023)
	double BorderSize = 0;                                 // worldBorder.getSize(), double (WorldBorder.java:178) (:1023)
	double BorderWarningBlocks = 0;                        // worldBorder.getWarningBlocks(), int (WorldBorder.java:272) (:1025)
	float VignetteBrightness = 0;                          // Hud.vignetteBrightness, smoothed by updateVignetteBrightness (:1010-1015, used :1031)
	bool bFirstPerson = false;                             // minecraft.options.getCameraType().isFirstPerson() (:288)
	bool bScoping = false;                                 // player.isScoping() (:289)
	float ScopeScale = 0.5F;                               // Hud.scopeScale, smoothed in Hud.update (:220-228, passed :290)
	FString CameraOverlayPath;                             // equippable.cameraOverlay() raw path p, empty if none; drawn as "textures/" + p + ".png" (:292-296); caller resolves the EquipmentSlot loop and equippable.slot() == slot check
	int32 TicksFrozen = 0;                                 // player.getTicksFrozen() (:302)
	float PercentFrozen = 0;                               // player.getPercentFrozen() (Entity.java:2921-2924, passed :303)
	float PartialTicks = 0;                                // deltaTracker.getGameTimeDeltaPartialTick(false) (:306)
	float OPortalEffectIntensity = 0;                      // player.oPortalEffectIntensity (:307)
	float PortalEffectIntensity = 0;                       // player.portalEffectIntensity (:307)
	float NauseaIntensity = 0;                             // player.getEffectBlendFactor(MobEffects.NAUSEA, partialTicks) (:308)
	float ScreenEffectScale = 1;                           // minecraft.options.screenEffectScale().get().floatValue() (:312)

	// Hud.extractSleepOverlay (:320-333)
	float SleepTimer = 0;                                  // player.getSleepTimer() (:321, :324)

	// Hud.extractVehicleHealth (:955-986), vehicle from getPlayerVehicleWithHealth (:705-725)
	bool bHasVehicle = false;                              // vehicleWithHearts != null (:957)
	bool bVehicleShowHealth = false;                       // vehicle.showVehicleHealth() (:728)
	float VehicleMaxHealth = 0;                            // vehicle.getMaxHealth() (:729)
	float VehicleHealth = 0;                               // vehicle.getHealth() (:960)

	// ScreenEffectRenderer.submit (:30-68)
	bool bAvatarIsSleeping = false;                        // cameraRenderState.entityRenderState.isSleeping (:39)
	bool bHasPlayer = false;                               // playerRenderState.hasPlayer (:39)
	bool bHasAvatar = false;                               // avatarRenderState != null (:39)
	bool bIsSpectator = false;                             // avatarRenderState.isSpectator (:53)
	bool bRenderFirstPerson = false;                       // cameraRenderState.isFirstPerson (:53)
	bool bHasBlockOverlay = false;                         // playerRenderState.blockOverlay != null (:40)
	FString BlockOverlayPath;                              // playerRenderState.blockOverlay.atlasLocation() (:42)
	float BlockU0 = 0, BlockV0 = 0, BlockU1 = 0, BlockV1 = 0; // blockOverlay.u0()/v0()/u1()/v1() (:43-46)
	bool bHasWaterOverlay = false;                         // playerRenderState.waterOverlay != null (:54)
	float WaterUOffset = 0, WaterVOffset = 0;              // waterOverlay.uOffset()/vOffset() (:129-132)
	int32 WaterColor = -1;                                 // waterOverlay.color() (:133)
	int32 FireFrame = 0; // the frame of the flames
	bool bOnFire = false;                                  // playerRenderState.isOnFire (:58)
	float FireU0 = 0, FireV0 = 0, FireU1 = 0, FireV1 = 0;  // FIRE_1 sprite getU0()/getV0()/getU1()/getV1() (ScreenEffectRenderer.java:169, ModelBakery.java:50)
	FString FireAtlasPath = TEXT("strip:block/fire_1"); // the FIRE_1 sprite (ScreenEffectRenderer.java:59-60, ModelBakery.FIRE_1); drawn as its own atlas picture, the way MCEntityFlames.cpp:51 keys "block/fire_1"
};

int32 MCGetVehicleMaxHearts(bool bVehicleShowHealth, float MaxVehicleHealth); // Hud.getVehicleMaxHearts (:727-739)
int32 MCGetVisibleVehicleHeartRows(int32 Hearts); // Hud.getVisibleVehicleHeartRows (:741-743)
void MCOverlays_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In); // vanilla order, see Hud.extractRenderState (:231-255)
// The parts of MCOverlays_Draw, for a caller that draws the rest of the HUD between them.
void MCOverlays_CameraOverlays(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In);
void MCOverlays_VehicleHealth(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In);
void MCOverlays_Sleep(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In);
void MCOverlays_EyeQuads(const FMCOverlayInput& In, TArray<FMCEyeQuad>& Out); // ScreenEffectRenderer.submit's block/water/fire quads (:30-68)
// Q471: project MCOverlays_EyeQuads' quads with the hud projection (GameRenderer.java:670-673 hudProjection.setupPerspective(0.05F, far, hudFov, winW, winH)) and emit them as FMCGuiList Quad ops. HudFov = camera.calculateHudFov (Camera.java:235-237).
void MCOverlays_DrawEyeQuads(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In, float HudFov);