// Camera effects ported from CL/Camera.java (eye height smoothing :82-90, fov modifier tick :165-179, calculateFov :226-253, third person
// alignWithEntity/getMaxZoom :255-323), GameRenderer.java (bobHurt :337-357, bobView :359-372, nausea/portal spin renderLevel :636-656),
// AbstractClientPlayer.getFieldOfViewModifier :88-110, ClientAvatarState (bob/walk :16-27,75-95), LocalPlayer xBob/yBob applyInput :692-698
// and spin effect :964-976, ScreenEffectRenderer item activation :68-99. FMCPose = PoseStack (Entity/MCModelDraw.h:11).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCModelRuntime.h"
#include "SceneViewExtension.h"
#include "SceneView.h" // FSceneViewProjectionData complete for the inline SetupViewProjectionMatrix below

// FogType.java:4-8 ordinals; Camera.calculateFogType (:446-472) returns one of them.
enum EMCFogType : uint8 { MCFOG_LAVA = 0, MCFOG_WATER = 1, MCFOG_POWDER_SNOW = 2, MCFOG_ATMOSPHERIC = 3, MCFOG_NONE = 4 };
// One getFluidState/getBlockState probe of Camera.calculateFogType (:447, :458, :464-465).
struct FMCFogProbe
{
	uint8 Fluid = 0;       // FMCPhysState.Fluid: 0 empty, 1 water (FogType.WATER + useCameraPositionForFogDetection, Fluids.java:21-22), 2 lava (FogType.LAVA, Fluids.java:38)
	float Height = 0.0f;   // FluidState.getHeightForCamera (FluidState.java:62-71)
	bool bPowderSnow = false; // state.is(Blocks.POWDER_SNOW) (Camera.java:465)
};

// Everything one Tick of FMCCameraFx consumes, plus the raw player state FieldOfViewModifier reads.
struct FMCCameraInput
{
	bool bHasEntity = false;        // Camera.tick only smooths eye height when level and entity exist (:83)
	float EntityEyeHeight = 1.62f;  // entity.getEyeHeight() (:85)
	float XRot = 0.0f, YRot = 0.0f; // entity.getViewXRot/getViewYRot, smoothed into xBob/yBob (LocalPlayer.java:696-697)
	float TargetFovModifier = 1.0f; // getFieldOfViewModifier result, or 1.0 when not an AbstractClientPlayer (Camera.java:167-174)
	float TBob = 0.0f;              // updateBob target: onGround && !deadOrDying && !swimming ? min(0.1, horizontalDistance) : 0 (AbstractClientPlayer.java:77-86)
	float WalkDist = 0.0f;          // walkDist after this tick's addWalkDistance (ClientAvatarState.java:25-27)
	float CamTBob = 0.0f;           // same updateBob target for the SPECTATED player entity (RemotePlayer.java:58 aiStep -> updateBob)
	float CamWalkDist = 0.0f;       // spectated player's walkDist; a remote player never adds any (addWalkDistance runs only in LocalPlayer.move, LocalPlayer.java:1000)
	// getFieldOfViewModifier inputs (AbstractClientPlayer.java:88-110)
	bool bFlying = false;           // getAbilities().flying (:90)
	float WalkingSpeed = 0.1f;      // getAbilities().getWalkingSpeed() (:94)
	float MovementSpeed = 0.1f;     // getAttributeValue(Attributes.MOVEMENT_SPEED) (:96)
	bool bUsingItem = false;        // isUsingItem() (:100)
	bool bBow = false;              // getUseItem().is(Items.BOW) (:101)
	float TicksUsingItem = 0.0f;    // getTicksUsingItem() (:102)
	bool bScoping = false;          // isScoping() (:104)
	bool bFirstPerson = false;      // options.getCameraType().isFirstPerson() (Camera.java:169)
	float FovEffectScale = 1.0f;    // options.fovEffectScale().get().floatValue() (:170)
};

struct FMCCameraFx
{
	// Per-tick smoothing state.
	float EyeHeightSm = 0.0f, EyeHeightOld = 0.0f;   // Camera.java:60-61,84-85
	float FovModifier = 1.0f, OldFovModifier = 1.0f; // Camera.java:72-73,176-177
	float XBob = 0.0f, YBob = 0.0f, XBobO = 0.0f, YBobO = 0.0f; // LocalPlayer.java:154-157,694-697
	float Bob = 0.0f, BobO = 0.0f;                   // ClientAvatarState.java:16-17,76-77
	float WalkDist = 0.0f, WalkDistO = 0.0f;         // ClientAvatarState.java:8,21,26
	float CamBob = 0.0f, CamBobO = 0.0f;             // avatar bob of the SPECTATED player entity (ClientAvatarState.java:16-17 on the remote player)
	float CamWalkDist = 0.0f, CamWalkDistO = 0.0f;   // its walkDist (ClientAvatarState.java:8,20-21)
	float SpinningTime = 0.0f, SpinningSpeed = 0.0f; // LocalPlayer.java:162-163,964-971
	// State the caller sets each frame from the extract (Camera.extractRenderState :138-160, GameRenderer renderLevel :641-644).
	bool bIsLiving = true, bIsPlayer = true, bDeadOrDying = false;
	bool bPanoramic = false;      // Camera.java:227
	bool bFogLavaOrWater = false; // camera fog type LAVA or WATER (Camera.java:247-249)
	float DeathTime = 0.0f;       // living.deathTime (Camera.java:145,242)
	float Fov = 70.0f;            // current camera fov, used by getMaxZoom collision fov (Camera.java:304)
	float OptionsFov = 70.0f;     // options.fov setting (Camera.java:304)
	float FovEffectScale = 1.0f;  // options.fovEffectScale (Camera.java:170,240)
	float AspectRatio = 1.7778f;  // window width/height for the near plane (Camera.java:437)

	// One game tick: eye height (:84-85), fov modifier clamp 0.1..1.5 (:176-178), xBob/yBob (LocalPlayer.java:694-697),
	// avatar bob (ClientAvatarState.java:76-77) and walk distance bookkeeping (:21,26).
	void Tick(const FMCCameraInput& In);
	// One tick of the portal/nausea spin (LocalPlayer.tickSpinningEffect :964-971) and its interpolated angle (:974-976).
	void TickSpinning(float PortalIntensity, float NauseaIntensity);
	float SpinningAngle(float Partial) const { return SpinningTime + Partial * SpinningSpeed; } // LocalPlayer.java:975

	// AbstractClientPlayer.getFieldOfViewModifier :88-110, pure.
	static float FieldOfViewModifier(const FMCCameraInput& In);
	// GameRenderer.bobHurt :337-357. HurtTime/DeathTime are the raw entity values; the partial ticks are applied here
	// (hurtTime - partial, deathTime + partial per Camera.java:144-145).
	FMCPose HurtTilt(float Partial, float HurtTime, float HurtDuration, float HurtDir, float DamageTiltStrength, float DeathTicks) const;
	// GameRenderer.bobView :359-370 on the SPECTATED player's avatar state (Camera.java:153-157): same formulas as FMCPlayerPhysics::ViewBob
	// (MCPhysics.cpp:468-473) but over CamWalkDist/CamBob. Only called while the camera entity is an AbstractClientPlayer.
	void CamViewBob(float A, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const;
	// GameRenderer.renderLevel spin/skew of the projection matrix :645-656, as a pose.
	FMCPose Nausea(float ScreenEffectScale, float PortalIntensity, float NauseaIntensity, float SpinningAngleDeg) const;
	// ScreenEffectRenderer.renderItemActivationAnimation :71-98; OffX/OffY = itemActivation.offX/offY.
	// Overlay quads (block :40-46 colour -15132391, water :116-134, fire :136-148) are textures/materials, no pose maths.
	FMCPose ScreenEffectPose(float Partial, float Ticks, float OffX, float OffY) const;
	// Camera.calculateFov + modifyFovBasedOnDeathOrFluid :226-253.
	float FovAt(float Partial, float InOptionsFov) const;
	// Camera.calculateFogType :446-472. Forwards/Up/Left = the camera basis of setRotation (:350-356, base vectors (0,0,-1)/(0,1,0)/(-1,0,0) at :43-45),
	// FovDeg = options.fov().get().intValue() (:453), Aspect = projection width/height (:437). Probe answers at BlockPos.containing(pos) (:457).
	static uint8 CalculateFogType(const FVector& Position, const FVector& Forwards, const FVector& Up, const FVector& Left,
		float FovDeg, float Aspect, TFunctionRef<FMCFogProbe(const FVector&)> Probe);
	// alignWithEntity base distance :281-295: max(cameraScale * cameraDistance, mountScale * mountDistance).
	static float ThirdPersonWant(float CameraScale, float CameraDistance, float MountScale, float MountDistance)
	{ return FMath::Max(CameraScale * CameraDistance, MountScale * MountDistance); }
	// Camera.alignWithEntity sleeping branch :296-300 (first person only, detached false at :275): yaw = bedOrientation.toYRot() - 180, or 0 when null; then move(0, 0.15, 0).
	static float SleepingYaw(bool bHasBedOrientation, float BedOrientationYRot) { return bHasBedOrientation ? BedOrientationYRot - 180.0f : 0.0f; }
	// Camera.alignWithEntity minecart branch :260-265: pos = cart lerp pos + offset below; rotation = entity view rots (:264). Only when NewMinecartBehavior.cartHasPosRotLerp (:256-259).
	static FVector MinecartCameraOffset(const FVector& RidingPos, const FVector& CartPos, const FVector& AttachmentPoint, float EyeLerped)
	{ return RidingPos - CartPos - AttachmentPoint + FVector(0.0, (double)EyeLerped, 0.0); } // + Vec3(0, lerp(eyeHeightOld, eyeHeight), 0) (Camera.java:263)
	// Camera.getMaxZoom :303-323. Eye = camera position, Back = world backwards direction (-forwards), Want = distance from
	// ThirdPersonWant. ClipDistance returns the hit distance from->to, or a huge value (MAX_flt) on miss (:314).
	float ThirdPersonDistance(const FVector& Eye, const FVector& Back, float Want, TFunctionRef<float(const FVector& From, const FVector& To)> ClipDistance) const;
	// Eye height interpolation used by alignWithEntity :263,270.
	float EyeHeight(float Partial) const { return mcm::Mth::lerp(Partial, EyeHeightOld, EyeHeightSm); } // Camera.java:270
};

// GameRenderer.renderLevel :644-653 portal/nausea warp: W = R(a).diag(1/skew,1,1).R(-a) applied to view-space vectors before the
// projection matrix; intensity = max(portal, nausea) * screenEffectScale^2 (:644), skew = 5/(i*i+5) - i*0.04, squared (:646-647).
struct FMCSpinWarp
{
	bool bActive = false;                 // intensity > 0 (GameRenderer.java:644-645); identity warp otherwise
	FMatrix Warp = FMatrix::Identity;     // UE view-space row-vector form of the pose (MCSpinWarpFromPose)
	FMatrix InvWarp = FMatrix::Identity;  // hand mesh keeps its own unwarped hud projection (GameRenderer.java:670-674)
};
extern FMCSpinWarp GMCSpinWarp;
// FMCPose (column vector, Java view space x right y up z backward) -> UE view-space row-vector FMatrix (x right y up z forward):
// W[i][j] = M[j][i] * c_i * c_j with c = (1, 1, -1); the z axis flips, rotation sense follows.
FMatrix MCSpinWarpFromPose(const FMCPose& P);
// Creates the scene view extension once (UpdateMcView calls this every frame; the static guard is cheap).
void MCEnsureSpinExtension();
// Multiplies the main view's projection by the warp while it is active (GameRenderer.java:644-653 renderLevel).
class FMCSpinSceneExtension : public FSceneViewExtensionBase
{
public:
	FMCSpinSceneExtension(const FAutoRegister& AutoRegister) : FSceneViewExtensionBase(AutoRegister) {}
	virtual void SetupViewProjectionMatrix(FSceneViewProjectionData& InOutProjectionData) override
	{
		if (GMCSpinWarp.bActive)
			InOutProjectionData.ProjectionMatrix = GMCSpinWarp.Warp * InOutProjectionData.ProjectionMatrix; // warp acts in view space BEFORE projection (GameRenderer.java:650-652)
	}
};