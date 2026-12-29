// MCCameraFx.h: what the camera does beside following the eyes: field of view, sway, tilt after a blow, the spinning of nausea and portals, fog under water.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "SceneView.h"
#include "SceneViewExtension.h"

inline FVector MCView_Way(float Yaw, float Pitch) { const double Y = FMath::DegreesToRadians((double)Yaw), P = FMath::DegreesToRadians((double)Pitch); return FVector(-FMath::Sin(Y) * FMath::Cos(P), -FMath::Sin(P), FMath::Cos(Y) * FMath::Cos(P)); } // where somebody looks
enum EMCFogType : uint8 { MCFOG_LAVA, MCFOG_WATER, MCFOG_POWDER_SNOW, MCFOG_ATMOSPHERIC, MCFOG_NONE };
struct FMCFogProbe { uint8 Fluid = 0; float Height = 0; bool bPowderSnow = false; };                                       // what is in a block: 0 nothing, 1 water, 2 lava, and how high it stands
struct FMCCameraInput                                                                                                    // about the player, or whoever the camera looks out of, once a tick
{
	bool bHasEntity = false, bFlying = false, bUsingItem = false, bBow = false, bScoping = false, bFirstPerson = false; float EntityEyeHeight = 1.62f, XRot = 0, YRot = 0, TargetFovModifier = 1, TBob = 0, WalkDist = 0, CamTBob = 0, CamWalkDist = 0;
	float WalkingSpeed = 0.1f, MovementSpeed = 0.1f, TicksUsingItem = 0, FovEffectScale = 1;                              // WalkingSpeed: the usual one
};
struct FMCCameraFx
{
	float EyeHeightSm = 0, EyeHeightOld = 0, FovModifier = 1, OldFovModifier = 1, XBob = 0, YBob = 0, XBobO = 0, YBobO = 0, Bob = 0, BobO = 0, WalkDist = 0, WalkDistO = 0, CamBob = 0, CamBobO = 0, CamWalkDist = 0, CamWalkDistO = 0, SpinningTime = 0, SpinningSpeed = 0; // each with its value of the tick before
	bool bIsLiving = true, bIsPlayer = true, bDeadOrDying = false, bPanoramic = false, bFogLavaOrWater = false; float DeathTime = 0, Fov = 70, OptionsFov = 70, FovEffectScale = 1, AspectRatio = 16 / 9.0f;
	void Tick(const FMCCameraInput& In); void TickSpinning(float Portal, float Nausea); float SpinningAngle(float T) const { return SpinningTime + T * SpinningSpeed; } float EyeHeight(float T) const { return FMath::Lerp(EyeHeightOld, EyeHeightSm, T); }
	static float FieldOfViewModifier(const FMCCameraInput& In); float FovAt(float T, float Asked) const;                 // wider when fast, narrower with a drawn bow
	FMCPose HurtTilt(float T, float HurtTime, float HurtDuration, float HurtDir, float Strength, float DeathTicks) const; void CamViewBob(float T, float& Right, float& Up, float& Roll, float& Pitch) const; FMCPose Nausea(float Wanted, float Portal, float Sick, float Angle) const; FMCPose ScreenEffectPose(float T, float Left, float OffX, float OffY) const; // the last one: a totem that saved its owner
	static uint8 CalculateFogType(const FVector& Eye, const FVector& Ahead, const FVector& Up, const FVector& Left, float FovDeg, float Aspect, TFunctionRef<FMCFogProbe(const FVector&)> Probe);
	float ThirdPersonDistance(const FVector& Eye, const FVector& Back, float Want, TFunctionRef<float(const FVector& From, const FVector& To)> ClipDistance) const; // nearer when a block is in the way
};

struct FMCSpinWarp { bool bActive = false; FMatrix Warp = FMatrix::Identity, InvWarp = FMatrix::Identity; }; extern FMCSpinWarp GMCSpinWarp; // bends the whole picture
FMatrix MCSpinWarpFromPose(const FMCPose& P); void MCEnsureSpinExtension();
class FMCSpinSceneExtension : public FSceneViewExtensionBase { public: FMCSpinSceneExtension(const FAutoRegister& R) : FSceneViewExtensionBase(R) {} virtual void SetupViewProjectionMatrix(FSceneViewProjectionData& D) override { if (GMCSpinWarp.bActive) D.ProjectionMatrix = GMCSpinWarp.Warp * D.ProjectionMatrix; } };
