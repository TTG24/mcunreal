// Projectile and small entity poses/looks: port of c264 client/renderer/entity/*Renderer.java submit().
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

struct FMCProjectileLook
{
	FString Texture, ModelLayer, ItemName;                     // Texture relative to textures/entity ("" if none), layer per ModelLayers.java, item drawn via ItemModelResolver GROUND context
	float Scale = 1;                                            // ThrownItemRenderer ctor scale (EntityRenderers.java:93-95,194) or renderer submit scale
	bool bFullBright = false, bFacesCamera = false;             // fullBright ctor arg or getBlockLightLevel==15; bFacesCamera: submit rotates by camera.orientation
	float ShadowRadius = 0;                                     // EntityRenderer.shadowRadius set in ctor
};

// Type = registry name (MCEntityTypeIds.generated.h), false for unknown.
bool MCProjectile_Look(const FString& Type, FMCProjectileLook& Out);

// Pose functions mirror PoseStack: pushPose is the caller's, rotations in degrees multiplied on the right.
void MCProjectile_ArrowPose(FMCPose& P, float YRot, float XRot);                       // ArrowRenderer.java:24-25
float MCProjectile_ArrowShake(float ShakeTime, float PartialTicks);                     // ArrowRenderer.java:39: shakeTime - partialTicks
float MCProjectile_ArrowShakeRotDeg(float Shake);                                       // ArrowModel.java:39-41: -sin(Shake*3)*Shake in degrees, added to root zRot when Shake > 0
void MCProjectile_TridentPose(FMCPose& P, float YRot, float XRot);                      // ThrownTridentRenderer.java:30-31
void MCProjectile_ThrownItemPose(FMCPose& P, float Scale, const FQuat& CameraQuatMC);   // ThrownItemRenderer.java:37-38: scale then rotate(camera.orientation), FQuat in Minecraft axes
void MCProjectile_FireworkPose(FMCPose& P, bool bShotAtAngle, const FQuat& CameraQuatMC); // FireworkEntityRenderer.java:25-29
void MCProjectile_FallingBlockPose(FMCPose& P);                                          // FallingBlockRenderer.java:34
void MCProjectile_LeashKnotPose(FMCPose& P);                                             // LeashKnotRenderer.java:25
void MCProjectile_EvokerFangsPose(FMCPose& P, float YRot, float BiteProgress);           // EvokerFangsRenderer.java:27-31, no-op when BiteProgress == 0
void MCProjectile_EndCrystalPose(FMCPose& P);                                             // EndCrystalRenderer.java:29-30
float MCProjectile_EndCrystalBobY(float AgeInTicks);                                      // EndCrystalRenderer.java:46-50 (getY), also drives EndCrystalModel.setupAnim
void MCProjectile_ShulkerBulletPose(FMCPose& P, float AgeInTicks);                       // ShulkerBulletRenderer.java:36-41
float MCProjectile_WindChargeUOffset(float AgeInTicks);                                  // WindChargeRenderer.java:37-39: t*0.03, used as uv offset % 1.0 (:29)
void MCProjectile_WitherSkullPose(FMCPose& P);                                            // WitherSkullRenderer.java:44
void MCProjectile_LlamaSpitPose(FMCPose& P, float YRot, float XRot);                      // LlamaSpitRenderer.java:25-27
void MCProjectile_DragonFireballPose(FMCPose& P, const FQuat& CameraQuatMC);              // DragonFireballRenderer.java:30-31
void MCProjectile_DragonFireballQuad(const FMCPose& P, FVector OutPos[4], FVector2D OutUV[4]); // DragonFireballRenderer.java:41-56, normal (0,1,0)