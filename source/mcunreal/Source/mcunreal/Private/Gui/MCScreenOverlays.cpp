// Screen overlays ported from CL/gui/Hud.java and CL/renderer/ScreenEffectRenderer.java; line cites are to those files.
#include "Gui/MCScreenOverlays.h"
#include "MCUltra.h"
#include "Render/MCLook.h"
#include "Player/MCOptions.h"
#include "Gui/MCHudState.h" // GMCHudState.TickCount: the tick the portal texture's animation frame advances on
#include <cmath>

// ARGB.as8BitChannel (ARGB.java:341-343): Mth.floor(value * 255.0F); Mth.floor = (int)Math.floor (Mth.java:68-70).
static int32 MCArgbChannel(float V) { return (int32)std::floor(V * 255.0f); }
// ARGB.white(float) (ARGB.java:292-294): as8BitChannel(alpha) << 24 | 16777215.
static int32 MCArgbWhite(float Alpha) { return MCArgbChannel(Alpha) << 24 | 16777215; }
// ARGB.colorFromFloat (ARGB.java:313-315) via ARGB.color(int,int,int,int) (ARGB.java:70-72).
static int32 MCArgbColorFromFloat(float A, float R, float G, float B)
{
	return (MCArgbChannel(A) & 0xFF) << 24 | (MCArgbChannel(R) & 0xFF) << 16 | (MCArgbChannel(G) & 0xFF) << 8 | (MCArgbChannel(B) & 0xFF);
}
// Mth.lerp(alpha1, p0, p1) (Mth.java:540-542).
static float MCLerp(float Alpha, float P0, float P1) { return P0 + Alpha * (P1 - P0); }
// Math.clamp(v, lo, hi) (Hud.java:1013, :1031, :1034).
static float MCClamp(float V, float Lo, float Hi) { return V < Lo ? Lo : (V > Hi ? Hi : V); }

int32 MCGetVehicleMaxHearts(bool bVehicleShowHealth, float MaxVehicleHealth)
{
	if (!bVehicleShowHealth) return 0; // vehicle != null && vehicle.showVehicleHealth() (Hud.java:728)
	int32 Hearts = (int32)(MaxVehicleHealth + 0.5F) / 2; // (int)(maxVehicleHealth + 0.5F) / 2, Java int division truncates (:730)
	if (Hearts > 30) Hearts = 30; // (:731-733)
	return Hearts;
}

int32 MCGetVisibleVehicleHeartRows(int32 Hearts) { return (int32)std::ceil(Hearts / 10.0); } // (int)Math.ceil(hearts / 10.0) (Hud.java:741-743)

// Hud.extractTextureOverlay (:988-991): ARGB.white(alpha) colour, texture stretched over the whole GUI.
static void MCOverlays_TextureOverlay(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& Path, float Alpha)
{
	L.Texture(Path, 0, 0, 0, 0, GuiW, GuiH, GuiW, GuiH, MCArgbWhite(Alpha)); // :989-990 blit(TEXTURED, texture, 0, 0, 0, 0, guiWidth, guiHeight, guiWidth, guiHeight, colour)
}

// Hud.extractSpyglassOverlay (:993-1008).
static void MCOverlays_Spyglass(FMCGuiList& L, int32 GuiW, int32 GuiH, float Scale)
{
	float SrcWidth = GuiW < GuiH ? (float)GuiW : (float)GuiH; // Math.min(guiWidth(), guiHeight()) (:994)
	float SrcHeight = SrcWidth; // (:995)
	float Ratio = ((float)GuiW / SrcWidth < (float)GuiH / SrcHeight ? (float)GuiW / SrcWidth : (float)GuiH / SrcHeight) * Scale; // Math.min(...) * scale, float division (:996)
	int32 Width = (int32)std::floor(SrcWidth * Ratio); // Mth.floor (:997)
	int32 Height = (int32)std::floor(SrcHeight * Ratio); // Mth.floor (:998)
	int32 Left = (GuiW - Width) / 2; // Java int division truncates (:999)
	int32 Top = (GuiH - Height) / 2; // (:1000)
	int32 Right = Left + Width, Bottom = Top + Height; // (:1001-1002)
	L.Texture(TEXT("textures/misc/spyglass_scope.png"), Left, Top, 0, 0, Width, Height, Width, Height); // :1003 blit without colour defaults to -1 (GuiGraphicsExtractor.java:384); SPYGLASS_SCOPE_LOCATION (:117)
	L.Fill(0, Bottom, GuiW, GuiH, -16777216); // :1004 fill(DEFAULT, 0, bottom, guiWidth, guiHeight, -16777216)
	L.Fill(0, 0, GuiW, Top, -16777216); // :1005
	L.Fill(0, Top, Left, Bottom, -16777216); // :1006
	L.Fill(Right, Top, GuiW, Bottom, -16777216); // :1007
}

// Hud.extractVignette (:1017-1045).
static void MCOverlays_Vignette(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In)
{
	float BorderWarningStrength = 0.0F; // (:1019)
	if (In.bHasCamera) // camera != null (:1020)
	{
		float DistToBorder = (float)In.DistToBorder; // (float)worldBorder.getDistanceToBorder(camera) (:1021)
		double MovingBlocksThreshold = std::min(In.BorderLerpSpeed * (double)In.BorderWarningTime, std::abs(In.BorderLerpTarget - In.BorderSize)); // Math.min(getLerpSpeed() * getWarningTime(), abs(getLerpTarget() - getSize())), double (:1022-1024)
		double WarningDistance = std::max((double)In.BorderWarningBlocks, MovingBlocksThreshold); // Math.max(getWarningBlocks(), movingBlocksThreshold) (:1025)
		if (DistToBorder < WarningDistance) BorderWarningStrength = 1.0F - (float)(DistToBorder / WarningDistance); // (:1026-1028)
	}

	float Brightness = MCClamp(In.VignetteBrightness, 0.0F, 1.0F); // Math.clamp(vignetteBrightness, 0, 1) (:1031)
	int32 Color;
	if (BorderWarningStrength > 0.0F)
	{
		BorderWarningStrength = MCClamp(BorderWarningStrength, 0.0F, 1.0F); // Math.clamp (:1034)
		float Red = Brightness * (1.0F - BorderWarningStrength); // (:1035)
		float GreenBlue = Brightness + (1.0F - Brightness) * BorderWarningStrength; // (:1036)
		Color = MCArgbColorFromFloat(1.0F, Red, GreenBlue, GreenBlue); // ARGB.colorFromFloat(1.0F, red, greenBlue, greenBlue) (:1037)
	}
	else
	{
		Color = MCArgbColorFromFloat(1.0F, Brightness, Brightness, Brightness); // (:1039)
	}

	L.Texture(TEXT("textures/misc/vignette.png"), 0, 0, 0, 0, GuiW, GuiH, GuiW, GuiH, Color); // :1042-1044 blit(VIGNETTE, VIGNETTE_LOCATION, 0, 0, 0, 0, guiWidth, guiHeight, guiWidth, guiHeight, colour); VIGNETTE_LOCATION (:115)
}

// Hud.extractPortalOverlay (:1047-1057).
static void MCOverlays_Portal(FMCGuiList& L, int32 GuiW, int32 GuiH, float Alpha)
{
	if (Alpha < 1.0F) // (:1048)
	{
		Alpha *= Alpha; // (:1049)
		Alpha *= Alpha; // (:1050)
		Alpha = Alpha * 0.8F + 0.2F; // (:1051)
	}

	int32 Color = MCArgbWhite(Alpha); // ARGB.white(alpha) (:1054)
	// Sprite: nether portal block's particle sprite (:1055 getParticleMaterial(Blocks.NETHER_PORTAL...)) — the animated
	// textures/block/nether_portal.png, 16x512 = 32 frames of 16x16 (SpriteContents.java:116-118), stacked top to bottom
	// (getFrameY = index / frameRowSize, frameRowSize = 16/16 = 1, :271-277). Its mcmeta is "animation": {} so the frame
	// time defaults to 1 tick (AnimationMetadataSection.java:18) and the frame advances once per tick (SpriteContents.java:349-362).
	const int32 Frame = GMCHudState.TickCount % 32;
	L.Texture(TEXT("textures/block/nether_portal.png"), 0, 0, 0, Frame * 16.0, GuiW, GuiH, 16, 512, Color); // :1056 blitSprite(TEXTURED, slot, 0, 0, guiWidth, guiHeight, color): the current 16x16 frame stretched over the screen; Texture is void, so the just-added op is taken from the list
	FMCGuiOp& PortalOp = L.Ops.Last();
	PortalOp.UW = 16; PortalOp.VH = 16; // the source span is one frame: 16 px wide, 16 px tall (MCGuiDraw.cpp:436 turns U,V,UW,VH,TexW,TexH into UVs)
}

// Hud.extractConfusionOverlay (:1059-1084).
static void MCOverlays_Confusion(FMCGuiList& L, int32 GuiW, int32 GuiH, float Strength)
{
	// pose().pushMatrix (:1062); translate(w/2, h/2), scale(size, size), translate(-w/2, -h/2) (:1064-1066) compose to
	// p' = size * p + (w/2, h/2) * (1 - size); composed onto the list pose as FMCGuiList OX/OY/Scale.
	float Size = MCLerp(Strength, 2.0F, 1.0F); // Mth.lerp(strength, 2.0F, 1.0F) (:1063)
	double OldOX = L.OX, OldOY = L.OY, OldScale = L.Scale;
	L.Scale = OldScale * Size;
	L.OX = OldOX + OldScale * ((double)GuiW / 2.0) * (1.0 - Size);
	L.OY = OldOY + OldScale * ((double)GuiH / 2.0) * (1.0 - Size);

	float Red = 0.2F * Strength, Green = 0.4F * Strength, Blue = 0.2F * Strength; // (:1067-1069)
	L.Texture(TEXT("textures/misc/nausea.png"), 0, 0, 0, 0, GuiW, GuiH, GuiW, GuiH, MCArgbColorFromFloat(1.0F, Red, Green, Blue)); // :1070-1082 blit(NAUSEA, NAUSEA_LOCATION, 0, 0, 0, 0, sw, sh, sw, sh, colour); NAUSEA_LOCATION (:116)

	L.OX = OldOX; L.OY = OldOY; L.Scale = OldScale; // pose().popMatrix (:1083)
}

// Hud.extractSleepOverlay (:320-333).
void MCOverlays_Sleep(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In)
{
	if (!(In.SleepTimer > 0)) return; // player.getSleepTimer() > 0 (:321)
	float SleepTimer = In.SleepTimer; // (:324)
	float Amount = SleepTimer / 100.0F; // float division (:325)
	if (Amount > 1.0F) Amount = 1.0F - (SleepTimer - 100.0F) / 10.0F; // (:326-328)
	int32 Color = (int32)(220.0F * Amount) << 24 | 1052704; // (int)(220.0F * amount) << 24 | 1052704, (int) truncates (:330)
	L.Fill(0, 0, GuiW, GuiH, Color); // graphics.fill(0, 0, guiWidth(), guiHeight(), color) (:331); nextStratum (:323) has no FMCGuiList equivalent, op order keeps it
}

// Hud.extractVehicleHealth (:955-986), vehicle hearts on the right above the air line.
void MCOverlays_VehicleHealth(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In)
{
	if (!In.bHasVehicle) return; // getPlayerVehicleWithHealth() != null (:956-957)
	int32 Hearts = MCGetVehicleMaxHearts(In.bVehicleShowHealth, In.VehicleMaxHealth); // getVehicleMaxHearts(vehicleWithHearts) (:958)
	if (Hearts == 0) return; // (:959)
	int32 CurrentHealth = (int32)std::ceil(In.VehicleHealth); // (int)Math.ceil(vehicleWithHearts.getHealth()) (:960)
	int32 YLine1 = GuiH - 39; // (:962)
	int32 XRight = GuiW / 2 + 91; // Java int division truncates (:963)
	int32 Yo = YLine1; // (:964)

	for (int32 BaseHealth = 0; Hearts > 0; BaseHealth += 20) // (:966)
	{
		int32 RowHearts = Hearts < 10 ? Hearts : 10; // Math.min(hearts, 10) (:967)
		Hearts -= RowHearts; // (:968)

		for (int32 I = 0; I < RowHearts; ++I) // (:970)
		{
			int32 Xo = XRight - I * 8 - 9; // (:971)
			L.Sprite(TEXT("hud/heart/vehicle_container"), Xo, Yo, 9, 9); // :972 HEART_VEHICLE_CONTAINER_SPRITE (:112)
			if (I * 2 + 1 + BaseHealth < CurrentHealth) L.Sprite(TEXT("hud/heart/vehicle_full"), Xo, Yo, 9, 9); // :973-975 HEART_VEHICLE_FULL_SPRITE (:113)
			if (I * 2 + 1 + BaseHealth == CurrentHealth) L.Sprite(TEXT("hud/heart/vehicle_half"), Xo, Yo, 9, 9); // :977-979 HEART_VEHICLE_HALF_SPRITE (:114)
		}

		Yo -= 10; // (:982)
	}
}

// Hud.extractCameraOverlays (:282-318).
void MCOverlays_CameraOverlays(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In)
{
	if (In.bVignetteOption) MCOverlays_Vignette(L, GuiW, GuiH, In); // options.vignette().get() (:283-285)

	if (In.bFirstPerson) // options.getCameraType().isFirstPerson() (:288)
	{
		if (In.bScoping) MCOverlays_Spyglass(L, GuiW, GuiH, In.ScopeScale); // player.isScoping() (:289-290)
		else if (!In.CameraOverlayPath.IsEmpty())
		{
			// EquipmentSlot.values() loop (:292-298): caller picks the first slot whose equippable matches and has a
			// cameraOverlay; path is "textures/" + p + ".png", alpha 1.0F (:296).
			MCOverlays_TextureOverlay(L, GuiW, GuiH, FString::Printf(TEXT("textures/%s.png"), *In.CameraOverlayPath), 1.0F);
		}
	}

	if (In.TicksFrozen > 0 && !(MCUltra_On() && MCLook_On() && GMCOptions.Get(TEXT("ultraLens")) > 0.0)) /* ULTRA has frost of its own on the lens */ MCOverlays_TextureOverlay(L, GuiW, GuiH, TEXT("textures/misc/powder_snow_outline.png"), In.PercentFrozen); // :302-303; POWDER_SNOW_OUTLINE_LOCATION (:118)

	float PortalIntensity = MCLerp(In.PartialTicks, In.OPortalEffectIntensity, In.PortalEffectIntensity); // Mth.lerp(partialTicks, oPortalEffectIntensity, portalEffectIntensity) (:306-307)
	float NauseaIntensity = In.NauseaIntensity; // player.getEffectBlendFactor(MobEffects.NAUSEA, partialTicks) (:308)
	if (PortalIntensity > 0.0F) MCOverlays_Portal(L, GuiW, GuiH, PortalIntensity); // (:309-310)
	else if (NauseaIntensity > 0.0F) // (:311)
	{
		float ScreenEffectScale = In.ScreenEffectScale; // options.screenEffectScale() (:312)
		if (ScreenEffectScale < 1.0F) MCOverlays_Confusion(L, GuiW, GuiH, NauseaIntensity * (1.0F - ScreenEffectScale)); // overlayStrength (:313-315)
	}
}

void MCOverlays_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In)
{
	// Hud.extractRenderState order (:231-255): camera overlays (:235), then hotbar and decorations which start with
	// extractVehicleHealth (:238 -> :534), then the sleep overlay (:243), drawn even while the HUD is hidden.
	if (!In.bHudHidden)
	{
		MCOverlays_CameraOverlays(L, GuiW, GuiH, In);
		MCOverlays_VehicleHealth(L, GuiW, GuiH, In);
	}
	MCOverlays_Sleep(L, GuiW, GuiH, In);
}

// ScreenEffectRenderer.submit's screen quads (:30-68), in vanilla order: block, water, fire.
void MCOverlays_EyeQuads(const FMCOverlayInput& In, TArray<FMCEyeQuad>& Out)
{
	if (In.bAvatarIsSleeping || !In.bHasPlayer || !In.bHasAvatar) return; // !isSleeping && hasPlayer && avatarRenderState != null (:39)

	if (In.bHasBlockOverlay) // playerRenderState.blockOverlay != null (:40)
	{
		// submitBlockSprite (:98-113): buildQuad(pose, -1, -1, 1, 1, -0.5, u1, v1, u0, v0, color) (:111), colour -15132391 (:49).
		FMCEyeQuad Q;
		Q.Path = In.BlockOverlayPath; // blockOverlay.atlasLocation() (:42)
		Q.X0 = -1.0; Q.Y0 = -1.0; Q.X1 = 1.0; Q.Y1 = 1.0; Q.Z = -0.5; // (:111)
		Q.U00 = In.BlockU1; Q.V00 = In.BlockV1; // vertex (x0, y0) takes uv(u1, v1) (buildQuad :186 with the swapped args of :111)
		Q.U10 = In.BlockU0; Q.V10 = In.BlockV1; // vertex (x1, y0) takes uv(u0, v1) (:187)
		Q.U11 = In.BlockU0; Q.V11 = In.BlockV0; // vertex (x1, y1) takes uv(u0, v0) (:188)
		Q.U01 = In.BlockU1; Q.V01 = In.BlockV0; // vertex (x0, y1) takes uv(u1, v0) (:189)
		Q.Color = -15132391; // (:49)
		Out.Add(Q);
	}

	if (In.bRenderFirstPerson && !In.bIsSpectator) // cameraRenderState.isFirstPerson && !avatarRenderState.isSpectator (:53)
	{
		if (In.bHasWaterOverlay) // playerRenderState.waterOverlay != null (:54-56)
		{
			// submitWater (:115-137): uvSize = 4.0F (:120); buildQuad(pose, -1, -1, 1, 1, -0.5, uOff + 4, vOff + 4, uOff, vOff, colour) (:121-134).
			FMCEyeQuad Q;
			Q.Path = TEXT("textures/misc/underwater.png"); // UNDERWATER_LOCATION (:21)
			Q.X0 = -1.0; Q.Y0 = -1.0; Q.X1 = 1.0; Q.Y1 = 1.0; Q.Z = -0.5; // (:122-128)
			Q.U00 = In.WaterUOffset + 4.0F; Q.V00 = In.WaterVOffset + 4.0F; // vertex (x0, y0) uv(uOffset + 4, vOffset + 4) (:129-130, :186)
			Q.U10 = In.WaterUOffset; Q.V10 = In.WaterVOffset + 4.0F; // vertex (x1, y0) uv(uOffset, vOffset + 4) (:131-132, :187)
			Q.U11 = In.WaterUOffset; Q.V11 = In.WaterVOffset; // vertex (x1, y1) uv(uOffset, vOffset) (:131-132, :188)
			Q.U01 = In.WaterUOffset + 4.0F; Q.V01 = In.WaterVOffset; // vertex (x0, y1) uv(uOffset + 4, vOffset) (:129-130, :189)
			Q.Color = In.WaterColor; // waterOverlay.color() (:133)
			Out.Add(Q);
		}

		if (In.bOnFire) // playerRenderState.isOnFire (:58-61)
		{
			// submitFire (:139-151): two FIRE_1 sprite quads (:59-60, ModelBakery.java:50); buildFireQuad size 1.0F,
			// buildSpriteQuad(-0.5, -0.5, 0.5, 0.5, z -0.5, colour -436207617) (:153-156). buildSpriteQuad passes
			// u0 = sprite.getU1(), v0 = getV1(), u1 = getU0(), v1 = getV0() (:169) into buildQuad (:186-189).
			// Quad 1: pose.translate(0.24, -0.3, 0), pose.rotateY(-Math.PI / 18 rad = -10 degrees) (:143-144).
			// Quad 2: pose.translate(-0.24, -0.3, 0), pose.rotateY(+Math.PI / 18 rad = +10 degrees) (:147-148).
			FMCEyeQuad Q;
			Q.Path = In.FireAtlasPath; // fire sprite atlas (TextureAtlas.java:40)
			Q.X0 = -0.5; Q.Y0 = -0.5; Q.X1 = 0.5; Q.Y1 = 0.5; Q.Z = -0.5; // (:155, :169)
			Q.U00 = In.FireU1; Q.V00 = In.FireV1; // vertex (x0, y0) uv(u1, v1) (:169, :186)
			Q.U10 = In.FireU0; Q.V10 = In.FireV1; // vertex (x1, y0) uv(u0, v1) (:169, :187)
			Q.U11 = In.FireU0; Q.V11 = In.FireV0; // vertex (x1, y1) uv(u0, v0) (:169, :188)
			Q.U01 = In.FireU1; Q.V01 = In.FireV0; // vertex (x0, y1) uv(u1, v0) (:169, :189)
			Q.Color = -436207617; // (:155)
			Q.PoseX = 0.24; Q.PoseY = -0.3; Q.PoseRotY = -10.0; // (:143-144)
			Out.Add(Q);
			Q.PoseX = -0.24; Q.PoseRotY = 10.0; // (:147-148)
			Out.Add(Q);
		}
	}
}

// Q471: the MCOverlays_EyeQuads quads projected with the hud projection vanilla uses (GameRenderer.java:670-673:
// Projection.java
// aspect, near, far, false)), emitted as FMCGuiList Quad ops. Block/water use the identity PoseStack; the fire quads
// translate then rotateY (ScreenEffectRenderer.java:143-148), and JOML composes M = T * R, so the rotation is applied
// about the origin FIRST, then the translation.
void MCOverlays_DrawEyeQuads(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCOverlayInput& In, float HudFov)
{
	if (GuiW <= 0 || GuiH <= 0) return;
	TArray<FMCEyeQuad> Quads;
	MCOverlays_EyeQuads(In, Quads); // the submit gate (:39) and every per-quad value are set there
	if (!Quads.Num()) return;
	// camera.calculateHudFov (Camera.java:235-237) bases on 70; JOML setPerspective's yScale = 1 / tan(fovRad / 2).
	const double YScale = 1.0 / std::tan((double)HudFov * UE_DOUBLE_PI / 360.0); // hudFov * pi / 180 / 2
	const double XScale = YScale * ((double)GuiH / (double)GuiW); // xScale = yScale / aspect with aspect = winW / winH
	for (const FMCEyeQuad& Q : Quads)
	{
		const double Rad = Q.PoseRotY * UE_DOUBLE_PI / 180.0; // PoseRotY is stored in degrees
		const double CosR = std::cos(Rad), SinR = std::sin(Rad);
		const double CXs[4] = { Q.X0, Q.X1, Q.X1, Q.X0 }; // buildQuad vertex order (x0,y0), (x1,y0), (x1,y1), (x0,y1) (:186-189)
		const double CYs[4] = { Q.Y0, Q.Y0, Q.Y1, Q.Y1 };
		double SX[4], SY[4];
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			// rotateY about the origin: x' = x cos + z sin; z' = -x sin + z cos (JOML Matrix4f.rotateY)
			const double RX = CXs[Corner] * CosR + Q.Z * SinR;
			const double RZ = -CXs[Corner] * SinR + Q.Z * CosR;
			const double WX = RX + Q.PoseX; // pose.translate(PoseX, PoseY, 0) after the rotation (:143-148)
			const double WY = CYs[Corner] + Q.PoseY;
			const double W = -RZ;           // clip w = -z_view, the camera looks down -z; block/water z = -0.5 -> w = 0.5
			SX[Corner] = (XScale * WX / W + 1.0) * 0.5 * GuiW; // (ndcX + 1) * 0.5 * guiWidth
			SY[Corner] = (1.0 - YScale * WY / W) * 0.5 * GuiH; // (1 - ndcY) * 0.5 * guiHeight
		}
		L.Quad(Q.Path, SX[0], SY[0], Q.U00, Q.V00, SX[1], SY[1], Q.U10, Q.V10, SX[2], SY[2], Q.U11, Q.V11, SX[3], SY[3], Q.U01, Q.V01, Q.Color);
		if (Q.Path.StartsWith(TEXT("strip:"))) L.Ops.Last().U = In.FireFrame;
	}
}