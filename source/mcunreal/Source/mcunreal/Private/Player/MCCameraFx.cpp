// Implementation of Player/MCCameraFx.h; every line cites its Java source (CL = c264/net/minecraft/client).
#include "Player/MCCameraFx.h"

FMCSpinWarp GMCSpinWarp;

FMatrix MCSpinWarpFromPose(const FMCPose& P)
{
	// W[i][j] = M[j][i] * c_i * c_j, c = (1, 1, -1): Java view space z backward -> UE view space z forward.
	const double CZ[3] = { 1.0, 1.0, -1.0 };
	const double W[3][3] =
	{
		{ P.M[0][0] * CZ[0] * CZ[0], P.M[1][0] * CZ[0] * CZ[1], P.M[2][0] * CZ[0] * CZ[2] },
		{ P.M[0][1] * CZ[1] * CZ[0], P.M[1][1] * CZ[1] * CZ[1], P.M[2][1] * CZ[1] * CZ[2] },
		{ P.M[0][2] * CZ[2] * CZ[0], P.M[1][2] * CZ[2] * CZ[1], P.M[2][2] * CZ[2] * CZ[2] }
	};
	return FMatrix(FPlane(W[0][0], W[0][1], W[0][2], 0.0), FPlane(W[1][0], W[1][1], W[1][2], 0.0),
		FPlane(W[2][0], W[2][1], W[2][2], 0.0), FPlane(0.0, 0.0, 0.0, 1.0));
}

void MCEnsureSpinExtension()
{
	static TSharedRef<FMCSpinSceneExtension, ESPMode::ThreadSafe> Ext = FSceneViewExtensions::NewExtension<FMCSpinSceneExtension>(); // created once, NewExtension registers it (SceneViewExtension.h:334-340)
}

void FMCCameraFx::Tick(const FMCCameraInput& In)
{
	if (In.bHasEntity)
	{
		EyeHeightOld = EyeHeightSm;                                             // Camera.java:84
		EyeHeightSm = EyeHeightSm + (In.EntityEyeHeight - EyeHeightSm) * 0.5f;  // Camera.java:85
	}
	OldFovModifier = FovModifier;                                                // Camera.java:176
	FovModifier = FMath::Clamp(FovModifier + (In.TargetFovModifier - FovModifier) * 0.5f, 0.1f, 1.5f); // Camera.java:177-178
	XBobO = XBob; YBobO = YBob;                                                 // LocalPlayer.java:694-695
	XBob = XBob + (In.XRot - XBob) * 0.5f;                                      // LocalPlayer.java:696
	YBob = YBob + (In.YRot - YBob) * 0.5f;                                      // LocalPlayer.java:697
	BobO = Bob;                                                                  // ClientAvatarState.java:76
	Bob = Bob + (In.TBob - Bob) * 0.4f;                                          // ClientAvatarState.java:77
	WalkDistO = WalkDist;                                                        // ClientAvatarState.java:21 (tick keeps the old value)
	WalkDist = In.WalkDist;                                                      // ClientAvatarState.java:25-27 addWalkDistance
	CamBobO = CamBob;                                                            // the spectated player's own avatar state (RemotePlayer.aiStep :58 updateBob)
	CamBob = CamBob + (In.CamTBob - CamBob) * 0.4f;                              // ClientAvatarState.java:76-77
	CamWalkDistO = CamWalkDist;                                                  // ClientAvatarState.java:20-21
	CamWalkDist = In.CamWalkDist;                                                // ClientAvatarState.java:25-27
}

void FMCCameraFx::CamViewBob(float A, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const
{
	// GameRenderer.bobView :359-370 over the spectated player's avatar state; backwardsInterpolatedWalkDistance = -(walkDist + (walkDist - walkDistO) * partial) (ClientAvatarState.java:89-92).
	const float D = -(CamWalkDist + (CamWalkDist - CamWalkDistO) * A);          // getBackwardsInterpolatedWalkDistance (ClientAvatarState.java:89-92), radians follow as D * PI
	const float B = mcm::Mth::lerp(A, CamBobO, CamBob);                         // getInterpolatedBob (ClientAvatarState.java:85-87)
	OutRight = mcm::Mth::sin(D * (float)UE_PI) * B * 0.5f;                       // GameRenderer.java:364 Mth.sin(walk * PI) * bob * 0.5
	OutUp = -mcm::Math::abs(mcm::Mth::cos(D * (float)UE_PI) * B);                // GameRenderer.java:365 -abs(cos(walk * PI) * bob)
	OutRoll = mcm::Mth::sin(D * (float)UE_PI) * B * 3.0f;                        // GameRenderer.java:368 rotate ZP sin(walk * PI) * bob * 3
	OutPitch = mcm::Math::abs(mcm::Mth::cos(D * (float)UE_PI - 0.2f) * B) * 5.0f; // GameRenderer.java:369 rotate XP abs(cos(walk * PI - 0.2) * bob) * 5
}

void FMCCameraFx::TickSpinning(float PortalIntensity, float NauseaIntensity)
{
	if (!(PortalIntensity > 0.0f) && !(NauseaIntensity > 0.0f))
		SpinningSpeed = 0.0f;                                                    // LocalPlayer.java:967
	else
	{
		SpinningSpeed = (PortalIntensity * 20.0f + NauseaIntensity * 7.0f) / (PortalIntensity + NauseaIntensity); // LocalPlayer.java:969
		SpinningTime = SpinningTime + SpinningSpeed;                             // LocalPlayer.java:970
	}
}

float FMCCameraFx::FieldOfViewModifier(const FMCCameraInput& In)
{
	float Modifier = 1.0f;                                                       // AbstractClientPlayer.java:89
	if (In.bFlying)
		Modifier *= 1.1f;                                                        // AbstractClientPlayer.java:90-92
	if (In.WalkingSpeed != 0.0f)
	{
		const float SpeedFactor = In.MovementSpeed / In.WalkingSpeed;            // AbstractClientPlayer.java:96
		Modifier *= (SpeedFactor + 1.0f) / 2.0f;                                 // AbstractClientPlayer.java:97
	}
	if (In.bUsingItem)
	{
		if (In.bBow)
		{
			const float Scale = FMath::Min(In.TicksUsingItem / 20.0f, 1.0f);     // AbstractClientPlayer.java:102
			Modifier *= 1.0f - mcm::Mth::square(Scale) * 0.15f;                  // AbstractClientPlayer.java:103
		}
		else if (In.bFirstPerson && In.bScoping)
			return 0.1f;                                                         // AbstractClientPlayer.java:104-106
	}
	return mcm::Mth::lerp(In.FovEffectScale, 1.0f, Modifier);                    // AbstractClientPlayer.java:109
}

FMCPose FMCCameraFx::HurtTilt(float Partial, float HurtTime, float HurtDuration, float HurtDir, float DamageTiltStrength, float DeathTicks) const
{
	FMCPose P;
	if (!bIsLiving)
		return P;                                                                // GameRenderer.java:338
	float Hurt = HurtTime - Partial;                                             // hurtTime = living.hurtTime - partialTicks (Camera.java:144)
	if (bDeadOrDying)
	{
		const float Duration = mcm::Math::min(DeathTicks + Partial, 20.0f);      // GameRenderer.java:341, deathTime + partial (Camera.java:145)
		P.Deg(ZP, 40.0f - 8000.0f / (Duration + 200.0f));                        // GameRenderer.java:342
	}
	if (Hurt < 0.0f)
		return P;                                                                // GameRenderer.java:346-348
	Hurt /= HurtDuration;                                                        // GameRenderer.java:350
	Hurt = mcm::Mth::sin(Hurt * Hurt * Hurt * Hurt * (float)UE_PI);      // GameRenderer.java:351
	P.Deg(YP, -HurtDir);                                                         // GameRenderer.java:352-353
	const float TiltAmount = -Hurt * 14.0f * DamageTiltStrength;                 // GameRenderer.java:354
	P.Deg(ZP, TiltAmount);                                                       // GameRenderer.java:355
	P.Deg(YP, HurtDir);                                                          // GameRenderer.java:356
	return P;
}

FMCPose FMCCameraFx::Nausea(float ScreenEffectScale, float PortalIntensity, float NauseaIntensity, float SpinningAngleDeg) const
{
	FMCPose P;
	const float Intensity = mcm::Math::max(PortalIntensity, NauseaIntensity) * (ScreenEffectScale * ScreenEffectScale); // GameRenderer.java:645
	if (Intensity > 0.0f)
	{
		float Skew = 5.0f / (Intensity * Intensity + 5.0f) - Intensity * 0.04f;  // GameRenderer.java:647
		Skew *= Skew;                                                            // GameRenderer.java:648
		const FVector Axis(0.0f, 0.7071067811865476f, 0.7071067811865476f);      // Mth.SQRT_OF_TWO / 2 (GameRenderer.java:649-650)
		const float Angle = SpinningAngleDeg * (float)(UE_PI / 180.0);   // GameRenderer.java:651
		P.RotAxis(Axis, Angle);                                                  // GameRenderer.java:652
		P.Scale(1.0f / Skew, 1.0f, 1.0f);                                        // GameRenderer.java:653
		P.RotAxis(Axis, -Angle);                                                 // GameRenderer.java:654
	}
	return P;
}

FMCPose FMCCameraFx::ScreenEffectPose(float Partial, float Ticks, float OffX, float OffY) const
{
	FMCPose P;
	const float Tick = 40.0f - Ticks;                                            // ScreenEffectRenderer.java:73
	const float Scale = (Tick + Partial) / 40.0f;                                // ScreenEffectRenderer.java:74
	const float Ts = Scale * Scale;                                              // ScreenEffectRenderer.java:75
	const float Tc = Scale * Ts;                                                 // ScreenEffectRenderer.java:76
	const float SmoothScale = 10.25f * Tc * Ts - 24.95f * Ts * Ts + 25.5f * Tc - 13.8f * Ts + 4.0f * Scale; // ScreenEffectRenderer.java:77
	const float PiScale = SmoothScale * (float)UE_PI;                    // ScreenEffectRenderer.java:78
	const float OffXE = OffX * 0.3f * AspectRatio;                               // ScreenEffectRenderer.java:80-81, aspect = width/height
	const float OffYE = OffY * 0.3f;                                             // ScreenEffectRenderer.java:81
	P.Translate(OffXE * mcm::Math::abs(mcm::Mth::sin(PiScale * 2.0f)), OffYE * mcm::Math::abs(mcm::Mth::sin(PiScale * 2.0f)), -10.0f + 9.0f * mcm::Mth::sin(PiScale)); // ScreenEffectRenderer.java:82
	P.Scale(0.8f, 0.8f, 0.8f);                                                    // ScreenEffectRenderer.java:84
	P.Deg(YP, 900.0f * mcm::Math::abs(mcm::Mth::sin(PiScale)));                   // ScreenEffectRenderer.java:86
	P.Deg(XP, 6.0f * mcm::Mth::cos(Scale * 8.0f));                                // ScreenEffectRenderer.java:87
	P.Deg(ZP, 6.0f * mcm::Mth::cos(Scale * 8.0f));                                // ScreenEffectRenderer.java:88
	return P;
}

float FMCCameraFx::FovAt(float Partial, float InOptionsFov) const
{
	if (bPanoramic)
		return 90.0f;                                                            // Camera.java:227-229
	float F = FMath::Min(135.0f, InOptionsFov * mcm::Mth::lerp(Partial, OldFovModifier, FovModifier));  // Camera.java:231; MAX_FOV 135 since 26.4.1
	if (bDeadOrDying)
	{
		const float Duration = mcm::Math::min(DeathTime + Partial, 20.0f);       // Camera.java:242
		const float DeathZoom = (1.0f - 500.0f / (Duration + 500.0f)) * 2.0f + 1.0f; // Camera.java:243
		F /= mcm::Mth::lerp(FovEffectScale, 1.0f, DeathZoom);                    // Camera.java:244
	}
	if (bFogLavaOrWater)
		F *= mcm::Mth::lerp(FovEffectScale, 1.0f, 0.85714287f);                  // Camera.java:247-250 LAVA or WATER
	return F;
}

uint8 FMCCameraFx::CalculateFogType(const FVector& Position, const FVector& Forwards, const FVector& Up, const FVector& Left,
	float FovDeg, float Aspect, TFunctionRef<FMCFogProbe(const FVector&)> Probe)
{
	const FMCFogProbe Cam = Probe(Position);                                     // Camera.java:447
	// Water is the only fluid with useCameraPositionForFogDetection (Fluids.java:22); its fogType is WATER (Fluids.java:21).
	if (Cam.Fluid == 1 && Position.Y < (double)FMath::FloorToDouble(Position.Y) + (double)Cam.Height)
		return MCFOG_WATER;                                                      // Camera.java:448-451
	const float ZNear = 0.05f;                                                   // setupPerspective(0.05F, ...) (Camera.java:105, PROJECTION_Z_NEAR)
	const float PlaneHeight = FMath::Tan(FovDeg * (float)(UE_PI / 180.0) / 2.0f) * ZNear; // getNearPlane :438
	const float PlaneWidth = PlaneHeight * Aspect;                               // Camera.java:439
	const FVector F = Forwards * ZNear, U = Up * PlaneHeight, L = Left * PlaneWidth; // Camera.java:440-442
	const FVector Points[5] = { F, F + U + L, F + U - L, F - U + L, F - U - L }; // Camera.java:455, NearPlane corners :521-535
	for (const FVector& Point : Points)
	{
		const FVector OffsetPos = Position + Point;                              // Camera.java:456
		const FMCFogProbe P = Probe(OffsetPos);                                  // Camera.java:457-458 getFluidState(BlockPos.containing(offsetPos))
		if (P.Fluid != 0 && P.Fluid != 1)                                        // !isEmpty && !useCameraPositionForFogDetection: lava only (Fluids.java:38 lacks the flag)
		{
			if (OffsetPos.Y <= (double)FMath::FloorToDouble(OffsetPos.Y) + (double)P.Height)
				return MCFOG_LAVA;                                               // Camera.java:460-461, FogType.LAVA (Fluids.java:38)
		}
		else if (P.bPowderSnow)
			return MCFOG_POWDER_SNOW;                                            // Camera.java:463-467
	}
	return MCFOG_NONE;                                                           // Camera.java:471
}

float FMCCameraFx::ThirdPersonDistance(const FVector& Eye, const FVector& Back, float Want, TFunctionRef<float(const FVector& From, const FVector& To)> ClipDistance) const
{
	const float CollisionFov = FMath::Max(Fov, OptionsFov);                      // Camera.java:304
	const float PlaneHeight = FMath::Tan(CollisionFov * (float)(UE_PI / 180.0) / 2.0) * 0.05f; // getNearPlane :438, PROJECTION_Z_NEAR :41
	const float PlaneWidth = PlaneHeight * AspectRatio;                          // Camera.java:439
	// Jitter = max(0.1, |topLeft|) (:305); topLeft = forward*zNear + up*planeHeight + left*planeWidth (:521-523), axes orthogonal.
	const float JitterScale = FMath::Max(0.1f, FMath::Sqrt(0.05f * 0.05f + PlaneHeight * PlaneHeight + PlaneWidth * PlaneWidth));
	float CameraDist = Want;
	for (int32 i = 0; i < 8; i++)
	{
		const float OffsetX = (i & 1) * 2 - 1, OffsetY = (i >> 1 & 1) * 2 - 1, OffsetZ = (i >> 2 & 1) * 2 - 1; // Camera.java:308-310
		const FVector From = Eye + FVector(OffsetX, OffsetY, OffsetZ) * JitterScale; // Camera.java:311, world axes
		const float Hit = ClipDistance(From, From + Back * CameraDist);          // Camera.java:312 to = from + forwards * -cameraDist
		if (Hit < CameraDist)
			CameraDist = Hit;                                                    // Camera.java:314-318 distSq < cameraDist^2, miss returns MAX_flt
	}
	return CameraDist;                                                           // Camera.java:322
}