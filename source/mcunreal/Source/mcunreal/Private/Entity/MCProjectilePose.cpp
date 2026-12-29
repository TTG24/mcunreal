// Port of c264 net/minecraft/client/renderer/entity projectile renderers; see MCProjectilePose.h for line cites.
#include "Entity/MCProjectilePose.h"

bool MCProjectile_Look(const FString& Type, FMCProjectileLook& Out)
{
	Out = FMCProjectileLook();
	if (Type == TEXT("arrow")) { Out.Texture = TEXT("projectiles/arrow"); Out.ModelLayer = TEXT("arrow"); return true; } // TippableArrowRenderer.java:8, ModelLayers.java:21; tipped -> projectiles/arrow_tipped at runtime (TippableArrowRenderer.java:9,16)
	if (Type == TEXT("spectral_arrow")) { Out.Texture = TEXT("projectiles/arrow_spectral"); Out.ModelLayer = TEXT("arrow"); return true; } // SpectralArrowRenderer.java:8
	if (Type == TEXT("trident")) { Out.Texture = TEXT("trident/trident"); Out.ModelLayer = TEXT("trident"); return true; } // ThrownTridentRenderer.java:18, ModelLayers.java:255; foil -> glint (ThrownTridentRenderer.java:32-35)
	if (Type == TEXT("egg")) { Out.ItemName = TEXT("egg"); Out.bFacesCamera = true; return true; } // ThrownItemRenderer.java:196 default (1.0, false); item ThrownEgg.java:98
	if (Type == TEXT("snowball")) { Out.ItemName = TEXT("snowball"); Out.bFacesCamera = true; return true; } // EntityRenderers.java:196; item Snowball.java:28
	if (Type == TEXT("ender_pearl")) { Out.ItemName = TEXT("ender_pearl"); Out.bFacesCamera = true; return true; } // EntityRenderers.java:87; item ThrownEnderpearl.java:47
	if (Type == TEXT("experience_bottle")) { Out.ItemName = TEXT("experience_bottle"); Out.bFacesCamera = true; return true; } // EntityRenderers.java:91; item ThrownExperienceBottle.java:31
	if (Type == TEXT("splash_potion")) { Out.ItemName = TEXT("splash_potion"); Out.bFacesCamera = true; return true; } // EntityRenderers.java:201; item passed to AbstractThrownPotion ctor
	if (Type == TEXT("lingering_potion")) { Out.ItemName = TEXT("lingering_potion"); Out.bFacesCamera = true; return true; } // EntityRenderers.java:130
	if (Type == TEXT("ice_ball")) { Out.ItemName = TEXT("ice_ball"); Out.bFacesCamera = true; return true; } // EntityRenderers.java:119; item IceBall.java:33
	if (Type == TEXT("eye_of_ender")) { Out.ItemName = TEXT("ender_eye"); Out.bFullBright = true; Out.bFacesCamera = true; return true; } // EntityRenderers.java:93 (1.0F, true); item EyeOfEnder.java:159
	if (Type == TEXT("fireball")) { Out.ItemName = TEXT("fire_charge"); Out.Scale = 3.0f; Out.bFullBright = true; Out.bFacesCamera = true; return true; } // EntityRenderers.java:95 (3.0F, true); item Fireball.java:69
	if (Type == TEXT("small_fireball")) { Out.ItemName = TEXT("fire_charge"); Out.Scale = 0.75f; Out.bFullBright = true; Out.bFacesCamera = true; return true; } // EntityRenderers.java:194 (0.75F, true); item Fireball.java:69 (inherited)
	if (Type == TEXT("firework_rocket")) { Out.ItemName = TEXT("firework_rocket"); Out.bFacesCamera = true; return true; } // FireworkRocketEntity.java:310; camera rotate FireworkEntityRenderer.java:25
	if (Type == TEXT("falling_block")) { Out.ShadowRadius = 0.5f; return true; } // FallingBlockRenderer.java:17; block model submit :31-35, no texture/layer
	if (Type == TEXT("leash_knot")) { Out.Texture = TEXT("lead_knot/lead_knot"); Out.ModelLayer = TEXT("leash_knot"); return true; } // LeashKnotRenderer.java:14, ModelLayers.java:150
	if (Type == TEXT("evoker_fangs")) { Out.Texture = TEXT("illager/evoker_fangs"); Out.ModelLayer = TEXT("evoker_fangs"); return true; } // EvokerFangsRenderer.java:15, ModelLayers.java:111
	if (Type == TEXT("end_crystal")) { Out.Texture = TEXT("end_crystal/end_crystal"); Out.ModelLayer = TEXT("end_crystal"); Out.Scale = 2.0f; Out.ShadowRadius = 0.5f; return true; } // EndCrystalRenderer.java:18,23,29; ModelLayers.java:109
	if (Type == TEXT("shulker_bullet")) { Out.Texture = TEXT("shulker/spark"); Out.ModelLayer = TEXT("shulker_bullet"); Out.bFullBright = true; return true; } // ShulkerBulletRenderer.java:19,28-30; ModelLayers.java:222
	if (Type == TEXT("wind_charge") || Type == TEXT("breeze_wind_charge")) { Out.Texture = TEXT("projectiles/wind_charge"); Out.ModelLayer = TEXT("wind_charge"); return true; } // WindChargeRenderer.java:15, ModelLayers.java:277; EntityRenderers.java:54,225
	if (Type == TEXT("wither_skull")) { Out.Texture = TEXT("wither/wither"); Out.ModelLayer = TEXT("wither_skull"); Out.bFullBright = true; return true; } // WitherSkullRenderer.java:21,36-38; ModelLayers.java:284; dangerous -> wither/wither_invulnerable (:20,52-54)
	if (Type == TEXT("llama_spit")) { Out.Texture = TEXT("llama/llama_spit"); Out.ModelLayer = TEXT("llama_spit"); return true; } // LlamaSpitRenderer.java:15, ModelLayers.java:155
	if (Type == TEXT("dragon_fireball")) { Out.Texture = TEXT("enderdragon/dragon_fireball"); Out.Scale = 2.0f; Out.bFullBright = true; Out.bFacesCamera = true; return true; } // DragonFireballRenderer.java:16,23-25,30-31; no model layer, custom quad
	return false;
}

void MCProjectile_ArrowPose(FMCPose& P, float YRot, float XRot)
{
	P.Deg(YP, YRot - 90.0); // ArrowRenderer.java:24 rotateDegrees(Axis.YP, yRot - 90)
	P.Deg(ZP, XRot);        // ArrowRenderer.java:25
}

float MCProjectile_ArrowShake(float ShakeTime, float PartialTicks)
{
	return ShakeTime - PartialTicks; // ArrowRenderer.java:39
}

float MCProjectile_ArrowShakeRotDeg(float Shake)
{
	if (Shake <= 0.0f) return 0.0f;                                     // ArrowModel.java:39
	return -FMath::Sin(Shake * 3.0f) * Shake;                           // ArrowModel.java:40, degrees added to root zRot (:41)
}

void MCProjectile_TridentPose(FMCPose& P, float YRot, float XRot)
{
	P.Deg(YP, YRot - 90.0); // ThrownTridentRenderer.java:30
	P.Deg(ZP, XRot + 90.0); // ThrownTridentRenderer.java:31
}

// M = M * R(q), same right-multiply as FMCPose::Rot; q in Minecraft axes, standard right-handed matrix
// as vanilla PoseStack.rotate(Quaternion). Note FMCPose::Rot(YP) is sign-flipped vs this (pre-existing convention).
static void MCRotQuat(FMCPose& P, const FQuat& Q)
{
	const double X = Q.X, Y = Q.Y, Z = Q.Z, W = Q.W;
	const double R[3][3] = {
		{ 1 - 2 * (Y * Y + Z * Z), 2 * (X * Y - Z * W), 2 * (X * Z + Y * W) },
		{ 2 * (X * Y + Z * W), 1 - 2 * (X * X + Z * Z), 2 * (Y * Z - X * W) },
		{ 2 * (X * Z - Y * W), 2 * (Y * Z + X * W), 1 - 2 * (X * X + Y * Y) } };
	for (auto& Row : P.M) { const double x = Row[0], y = Row[1], z = Row[2];
		Row[0] = x * R[0][0] + y * R[1][0] + z * R[2][0];
		Row[1] = x * R[0][1] + y * R[1][1] + z * R[2][1];
		Row[2] = x * R[0][2] + y * R[1][2] + z * R[2][2]; }
}

void MCProjectile_ThrownItemPose(FMCPose& P, float Scale, const FQuat& CameraQuatMC)
{
	P.Scale(Scale, Scale, Scale); // ThrownItemRenderer.java:37
	MCRotQuat(P, CameraQuatMC);   // ThrownItemRenderer.java:38 rotate(camera.orientation)
}

void MCProjectile_FireworkPose(FMCPose& P, bool bShotAtAngle, const FQuat& CameraQuatMC)
{
	MCRotQuat(P, CameraQuatMC); // FireworkEntityRenderer.java:25
	if (bShotAtAngle) {         // FireworkEntityRenderer.java:26-30
		P.Deg(ZP, 180.0);
		P.Deg(YP, 180.0);
		P.Deg(XP, 90.0);
	}
}

void MCProjectile_FallingBlockPose(FMCPose& P)
{
	P.Translate(-0.5, 0.0, -0.5); // FallingBlockRenderer.java:34
}

void MCProjectile_LeashKnotPose(FMCPose& P)
{
	P.Scale(-1.0, -1.0, 1.0); // LeashKnotRenderer.java:25
}

void MCProjectile_EvokerFangsPose(FMCPose& P, float YRot, float BiteProgress)
{
	if (BiteProgress == 0.0f) return;             // EvokerFangsRenderer.java:27
	P.Deg(YP, 90.0 - YRot);                       // EvokerFangsRenderer.java:29
	P.Scale(-1.0, -1.0, 1.0);                     // EvokerFangsRenderer.java:30
	P.Translate(0.0, -1.501, 0.0);                // EvokerFangsRenderer.java:31
}

void MCProjectile_EndCrystalPose(FMCPose& P)
{
	P.Scale(2.0, 2.0, 2.0);   // EndCrystalRenderer.java:29
	P.Translate(0.0, -0.5, 0.0); // EndCrystalRenderer.java:30
}

float MCProjectile_EndCrystalBobY(float AgeInTicks)
{
	float hh = FMath::Sin(AgeInTicks * 0.2f) / 2.0f + 0.5f; // EndCrystalRenderer.java:47
	hh = (hh * hh + hh) * 0.4f;                             // EndCrystalRenderer.java:48
	return hh - 1.4f;                                       // EndCrystalRenderer.java:49
}

void MCProjectile_ShulkerBulletPose(FMCPose& P, float AgeInTicks)
{
	const float Tc = AgeInTicks;                    // ShulkerBulletRenderer.java:36
	P.Translate(0.0f, 0.15f, 0.0f);                 // ShulkerBulletRenderer.java:37
	P.Deg(YP, FMath::Sin(Tc * 0.1f) * 180.0f);      // ShulkerBulletRenderer.java:38
	P.Deg(XP, FMath::Cos(Tc * 0.1f) * 180.0f);      // ShulkerBulletRenderer.java:39
	P.Deg(ZP, FMath::Sin(Tc * 0.15f) * 360.0f);     // ShulkerBulletRenderer.java:40
	P.Scale(-0.5f, -0.5f, 0.5f);                    // ShulkerBulletRenderer.java:41; glow pass then scales 1.5 (:43-45)
}

float MCProjectile_WindChargeUOffset(float AgeInTicks)
{
	return AgeInTicks * 0.03f; // WindChargeRenderer.java:38, used as uv x offset % 1.0 (:29)
}

void MCProjectile_WitherSkullPose(FMCPose& P)
{
	P.Scale(-1.0, -1.0, 1.0); // WitherSkullRenderer.java:44
}

void MCProjectile_LlamaSpitPose(FMCPose& P, float YRot, float XRot)
{
	P.Translate(0.0f, 0.15f, 0.0f); // LlamaSpitRenderer.java:25
	P.Deg(YP, YRot - 90.0);         // LlamaSpitRenderer.java:26
	P.Deg(ZP, XRot);                // LlamaSpitRenderer.java:27
}

void MCProjectile_DragonFireballPose(FMCPose& P, const FQuat& CameraQuatMC)
{
	P.Scale(2.0, 2.0, 2.0); // DragonFireballRenderer.java:30
	MCRotQuat(P, CameraQuatMC); // DragonFireballRenderer.java:31 rotate(camera.orientation)
}

void MCProjectile_DragonFireballQuad(const FMCPose& P, FVector OutPos[4], FVector2D OutUV[4])
{
	// DragonFireballRenderer.java:42-45: (x, y, u, v) = (0,0,0,1), (1,0,1,1), (1,1,1,0), (0,1,0,0)
	// position addVertex(pose, x - 0.5, y - 0.25, 0) (:51), normal (0, 1, 0) (:56)
	const float XY[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
	const float UV[4][2] = { { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 0.0f } };
	for (int32 i = 0; i < 4; ++i) {
		OutPos[i] = P.Point(XY[i][0] - 0.5f, XY[i][1] - 0.25f, 0.0f);
		OutUV[i] = FVector2D(UV[i][0], UV[i][1]);
	}
}