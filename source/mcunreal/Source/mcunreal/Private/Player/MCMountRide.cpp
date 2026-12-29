// Client-side movement sim of the mount the own player drives: ridden half of LivingEntity (aiStep,
// travelRidden, applyInput) + AbstractHorse / Camel / Pig / Strider / HappyGhast overrides,
// ItemBasedSteering and the LocalPlayer jump charge. See MCMountSim.h.
// Sources: <java-source> (m264 = common/server, c264 = client).
#include "Player/MCMountSim.h"
#include "Entity/MCEntityMotion.h"

// --- math helpers duplicated from MCMountSim.cpp:8-25 (file-static there, redefined here) ---
static const float* MCSinTable()
{
	static TArray<float> T = []
	{
		TArray<float> V; V.SetNumUninitialized(65536);
		for (int32 i = 0; i < 65536; ++i) V[i] = (float)FMath::Sin((double)i / 10430.378350470453);
		V[0] = 0.0f; V[16384] = 1.0f; V[32768] = 0.0f; V[49152] = -1.0f;
		return V;
	}();
	return T.GetData();
}
static float MSin(double I) { const float* T = MCSinTable(); return I >= 0.0 ? T[(int64)(I * 10430.378350470453 + 0.5) & 65535] : -T[(int64)(-I * 10430.378350470453 + 0.5) & 65535]; }
static float MCos(double I) { const float* T = MCSinTable(); return T[(int64)(FMath::Abs(I) * 10430.378350470453 + 16384.0 + 0.5) & 65535]; }
static constexpr float RAD = (float)(3.14159265358979323846 / 180.0);
static FVector Norm(const FVector& V) { const double L = V.Size(); return L < (double)1.0e-5f ? FVector::ZeroVector : V / L; }

void FMCMountSim::Tick(const FMCPhysWorld& W, const FMCEntityRecord& R, float Xxa, float Zza, bool bJump, float RiderYaw, float RiderPitch)
{
	// Entity.commonTick setOldPosAndRot (Entity.java:525, :1875-1884): xo/yo/zo and yRotO track the old state.
	// PrevYRot is overwritten by tickRidden below once the rider rotation is applied.
	PrevPos = Pos;
	PrevYRot = YRot;
	// Live reads for ChargeJump / IsImmobile / TravelRidden (MCMountSim.h:50-52):
	bSaddled = IsSaddled(R);                 // Mob.isSaddled (Mob.java:864-866), saddle slot 7
	bHasPassenger = R.Passengers.Num() > 0;  // getControllingPassenger() instanceof Player (LivingEntity.java:3106);
	                                         // the per-class gear check lives in Drives (MCMountSim.cpp:77-94), Tick only sees the mount record
	bDead = R.Health() <= 0.0f;              // isDeadOrDying (LivingEntity.java:2336-2338 via Health() key 9)
	TickState(W, R);                         // mount tick(): stand counter, camel dash/pose, boost sync (AbstractHorse.java:556-613, Camel.java:179-204)
	// LivingEntity.aiStep delta thresholding (:3043-3066); the mount is not an ENTITY_PLAYER, and
	// canSimulateMovement = true on the client mount (:3033-3035 delta scale 0.98 does not apply)
	if (FMath::Abs(Delta.X) < 0.003) Delta.X = 0.0; // :3053-3055
	if (FMath::Abs(Delta.Z) < 0.003) Delta.Z = 0.0; // :3057-3059
	if (FMath::Abs(Delta.Y) < 0.003) Delta.Y = 0.0; // :3062-3064
	ApplyInput();                            // :3069
	if (IsImmobile())                        // :3070-3073
	{
		bJumping = false;                    // :3071 (jumping stays false on the client mount anyway)
		InputXxa = 0.0f;                     // :3072
		InputZza = 0.0f;                     // :3073
	}
	// else serverAiStep (:3074-3078) is server-only. Jump block (:3082-3092): the client mount's jumping
	// stays false, so the else branch runs and noJumpDelay = 0 (:3091); noJumpDelay is not simulated.
	const FVector Input(InputXxa, InputYya, InputZza); // :3101
	if (!bDead) TravelRidden(W, Xxa, Zza, bJump, RiderYaw, RiderPitch); // :3106-3107 travelRidden(controller, input): getRiddenInput reads the controller's xxa and zza
	else Travel(W, Input);                   // :3108-3109 travel(input)
	FiredJump = -1; ChargeJump(bJump);       // LocalPlayer.aiStep jump charge (LocalPlayer.java:882-908): the vehicle ticks before its passenger
}

void FMCMountSim::ChargeJump(bool bJump)
{
	// LocalPlayer.aiStep jump-charge block (LocalPlayer.java:882-908). jumpableVehicle() (:613-615): the
	// controlled vehicle implements PlayerRideableJumping and canJump(); AbstractHorse subclasses
	// (AbstractHorse.java:83) and AbstractNautilus (:62) do, so Pig/Strider/HappyGhast give null -> the else branch.
	const bool bJumpable = (Kind == MCMount_Horse || Kind == MCMount_Camel || Kind == MCMount_Nautilus) && CanJump();
	if (bJumpable && GetJumpCooldown() == 0) // :883
	{
		if (JumpRidingTicks < 0)             // :884-889: charge ran out while released
		{
			++JumpRidingTicks;               // :885
			if (JumpRidingTicks == 0) JumpRidingScale = 0.0f; // :886-888
		}
		if (bWasJumping && !bJump)           // :891-894: released -> fire the jump
		{
			JumpRidingTicks = -10;           // :892
			FiredJump = FMath::FloorToInt(JumpRidingScale * 100.0f); OnPlayerJump(FiredJump); // Mth.floor(getJumpRidingScale() * 100.0F) :893
			// sendRidingJump() :894 sends START_RIDING_JUMP; the sim applies the result through OnPlayerJump
		}
		else if (!bWasJumping && bJump)      // :895-897: pressed
		{
			JumpRidingTicks = 0;             // :896
			JumpRidingScale = 0.0f;          // :897
		}
		else if (bWasJumping)                // :898-905: held
		{
			++JumpRidingTicks;               // :899
			JumpRidingScale = JumpRidingTicks < 10 ? JumpRidingTicks * 0.1f            // :900-901
				: 0.8f + 2.0f / (float)(JumpRidingTicks - 9) * 0.1f;                  // :902-004
		}
	}
	else JumpRidingScale = 0.0f;             // :906-907: not jumpable or cooling down
	bWasJumping = bJump;                     // wasJumping captured at :774 before input.tick() :783 = previous tick's bJump
}

void FMCMountSim::TickState(const FMCPhysWorld& W, const FMCEntityRecord& R)
{
	++Motion.TickCount;                      // Entity.commonTick tickCount++ (Entity.java:530)
	MCMotion_UpdateFluids(W, Pos, Size.X, Size.Y, Water, Lava); // Entity.baseTick updateFluidInteraction (Entity.java:554)
	if (Kind == MCMount_Horse || Kind == MCMount_Camel)
	{
		// AbstractHorse.tick :564-566 (mouthCounter :559-562, tailCounter :568-570 and the anim counters
		// :572-612 are visual; the grass-eating aiStep block :521-538 is server-only)
		if (StandCounter > 0 && --StandCounter <= 0) ClearStanding();
		const int32 Flags = MetaInt(R, 18); if (Flags != LastFlags) { LastFlags = Flags; bEating = (Flags & 16) != 0; bStanding = (Flags & 32) != 0; } // a new synced value replaces the local one
	}
	if (Kind == MCMount_Camel)
	{
		// Camel.tick :179-204
		const bool bInLiquid = Water.Height > 0.0 || Lava.Height > 0.0; // Entity.isInLiquid (Entity.java:1650-1652, EntityFluidInteraction.isInFluid :210-218)
		if (bDashing && DashCooldown < 50 && (bOnGround || bInLiquid)) bDashing = false; // :182-184 (isPassenger() is false: the ridden mount is not itself a passenger)
		if (DashCooldown > 0) --DashCooldown; // :186-191 (the dash-ready sound is audio)
		// DASH packet: Camel.onSyncedDataUpdated :621-628, skipped on the first packet (firstTick, Entity.java:577)
		const bool bSyncedDash = MetaBool(R, 19); // DASH key 19 (MCEntityKeys.generated.h:27)
		const int64 SyncedPose = MetaLong(R, 20); if (SyncedPose != LastSyncedPose) LastSyncedPose = LastPoseChangeTick = SyncedPose;
		if (bSyncedDash != bLastDash)
		{
			bLastDash = bDashing = bSyncedDash;
			if (bCamelDashSynced) DashCooldown = (DashCooldown == 0 ? 55 : DashCooldown); // :624
		}
		bCamelDashSynced = true;
		if (IsCamelSitting() && Water.Height > 0.0) // :201-203 isInWater
		{
			// standUpInstantly :597-601 (pose/gameEvent visual) -> resetLastPoseChangeTickToFullStand :608-610
			LastPoseChangeTick = FMath::Max<int64>((int64)0, GameTime - 52 - 1);
		}
	}
	if (Kind == MCMount_Nautilus)
	{
		// AbstractNautilus.tick :301-310 (applyEffects :297-299 is server-only; bubbles :312-314 are particles)
		if (bDashing && DashCooldown < 35) bDashing = false; // :301-303 (DASH_MINIMUM_DURATION_TICKS = 5, :76)
		if (DashCooldown > 0) --DashCooldown; // :305-306 (the dash-ready sound at :307-309 is audio)
		// DASH packet: AbstractNautilus.onSyncedDataUpdated :365-371, skipped on the first packet (firstTick, Entity.java:577)
		const bool bSyncedDash = MetaBool(R, 20); // DASH key 20 (MCEntityKeys.generated.h:12)
		if (bSyncedDash != bLastDash)
		{
			bLastDash = bDashing = bSyncedDash;
			if (bNautilusDashSynced) DashCooldown = (DashCooldown == 0 ? 40 : DashCooldown); // :367 (DASH_COOLDOWN_TICKS = 40, :75)
		}
		bNautilusDashSynced = true;
	}
	if (Kind == MCMount_Pig || Kind == MCMount_Strider)
	{
		// DATA_BOOST_TIME packet: Pig.java:102-109, Strider.java:119-126 -> steering.onSynced (ItemBasedSteering.java:27-34)
		const int32 SyncedTotal = MetaInt(R, 18); // DATA_BOOST_TIME key 18 (Pig.java:115, Strider.java:131)
		if (SyncedTotal != LastBoostTotal)
		{
			LastBoostTotal = SyncedTotal;
			BoostTimeTotal = SyncedTotal;         // the synced value is already stored when onSynced runs (ItemBasedSteering.java:58-60)
			SteeringOnSynced(BoostTimeTotal);
		}
	}
	if (Kind == MCMount_Strider) bSuffocating = MetaBool(R, 19);      // DATA_SUFFOCATING key 19 (Strider.java:132, isSuffocating :188-190)
	if (Kind == MCMount_HappyGhast) bStaysStill = MetaBool(R, 19);    // STAYS_STILL key 19 (HappyGhast.java:75)
}

void FMCMountSim::ApplyInput()
{
	// LivingEntity.applyInput (:3149-3152); yya is untouched
	InputXxa *= 0.98f; // :3150
	InputZza *= 0.98f; // :3151
}

bool FMCMountSim::IsImmobile() const
{
	// LivingEntity.isImmobile (:2336-2338): isDeadOrDying
	if (Kind == MCMount_Horse || Kind == MCMount_Camel)
	{
		// AbstractHorse override (:487-490): super.isImmobile() && isVehicle() && isSaddled() || isEating() || isStanding()
		return (bDead && bHasPassenger && bSaddled) || bEating || bStanding;
	}
	return bDead;
}

void FMCMountSim::TravelRidden(const FMCPhysWorld& W, float Xxa, float Zza, bool bRiderJump, float RiderYaw, float RiderPitch)
{
	// LivingEntity.travelRidden (:2631-2640); canSimulateMovement = true on the client mount (Entity.java:3745-3751)
	const FVector RiddenInput = GetRiddenInput(Xxa, Zza, bRiderJump, RiderPitch); // :2632
	TickRidden(Zza, RiderYaw, RiderPitch, RiddenInput); // :2633
	SetSpeed(GetRiddenSpeed()); // :2634-2635 (Mob.setSpeed also sets zza, Mob.java:456-460)
	// AbstractNautilus.travelInWater override (:218-223): in water the nautilus swims with its own movement
	// instead of LivingEntity.travelInWater (:2506+). travelInFluid (:2493-2504) is not overridden, so
	// floatInLiquidWhileRidden (:2503) still runs after it (nautilus lacks CAN_FLOAT_WHILE_RIDDEN -> no-op, :478).
	if (Kind == MCMount_Nautilus && Water.Height > 0.0) // isInWater = water tracker height > 0 (Entity.java:1637-1639, EntityFluidInteraction.java:189-194)
	{
		MoveRelative(Speed, RiddenInput); // :219-220 speed = getSpeed() (SetSpeed above); moveRelative(speed, input)
		Move(W, Delta);                   // :221 move(MoverType.SELF, getDeltaMovement())
		Delta *= 0.9;                     // :222 setDeltaMovement(getDeltaMovement().scale(0.9))
		FloatInLiquidWhileRidden();       // :2503
		return;
	}
	Travel(W, RiddenInput);     // :2636
}

FVector FMCMountSim::GetRiddenInput(float Xxa, float Zza, bool bRiderJump, float RiderPitch)
{
	switch (Kind)
	{
		case MCMount_Horse:
		case MCMount_Camel:
		{
			// AbstractHorse.getRiddenInput (:729-742); Camel override (:277-280): refuseToMove -> Vec3.ZERO
			if (Kind == MCMount_Camel && RefuseToMove()) return FVector::ZeroVector;
			if (bOnGround && JumpScale == 0.0f && bStanding && !bAllowStandSliding) return FVector::ZeroVector; // standing block :731-733
			const float Sideways = Xxa * 0.5f; // :735 controller.xxa * 0.5F
			float Forward = Zza;               // :736 controller.zza
			if (Forward <= 0.0f) Forward *= 0.25f; // :737-739
			return FVector(Sideways, 0.0, Forward); // :741
		}
		case MCMount_Pig:
		case MCMount_Strider:
			return FVector(0.0, 0.0, 1.0); // Pig.java:223-226, Strider.java:277 Strider.java:277-280
		case MCMount_HappyGhast:
		{
			// HappyGhast.getRiddenInput (:343-365)
			float Strafe = Xxa;                // :345 controller.xxa
			float Forward = 0.0f, Up = 0.0f;   // :346-347
			if (Zza != 0.0f)                   // :348 controller.zza
			{
				float ForwardLook = MCos((double)(RiderPitch * RAD)); // :349 Mth.cos(controller.getXRot() * PI/180)
				float UpLook = -MSin((double)(RiderPitch * RAD));     // :350 -Mth.sin(...)
				if (Zza < 0.0f) { ForwardLook *= -0.5f; UpLook *= -0.5f; } // :351-354
				Up = UpLook;                   // :356
				Forward = ForwardLook;         // :357
			}
			if (bRiderJump) Up += 0.5f;        // :360-362 controller.isJumping() (the player's jumping field is never set on the client; bRiderJump is the wired jump key)
			return FVector(Strafe, Up, Forward) * (3.9f * FlyingSpeedAttr); // :364 .scale(3.9F * FLYING_SPEED)
		}
		case MCMount_Nautilus:
		{
			// AbstractNautilus.getRiddenInput (:175-192); no speed scale (unlike HappyGhast's *3.9*FLYING_SPEED)
			float Strafe = Xxa;                // :176 controller.xxa
			float Forward = 0.0f, Up = 0.0f;   // :177-178
			if (Zza != 0.0f)                   // :179 controller.zza
			{
				float ForwardLook = MCos((double)(RiderPitch * RAD)); // :180 Mth.cos(controller.getXRot() * PI/180)
				float UpLook = -MSin((double)(RiderPitch * RAD));     // :181 -Mth.sin(...)
				if (Zza < 0.0f) { ForwardLook *= -0.5f; UpLook *= -0.5f; } // :182-185
				Up = UpLook;                   // :187
				Forward = ForwardLook;         // :188
			}
			return FVector(Strafe, Up, Forward); // :191
		}
	}
	return FVector::ZeroVector;
}

float FMCMountSim::GetRiddenSpeed() const
{
	switch (Kind)
	{
		case MCMount_Horse:
			return MoveSpeed; // AbstractHorse.getRiddenSpeed (:744-747): MOVEMENT_SPEED
		case MCMount_Camel:
		{
			// Camel.getRiddenSpeed (:266-270): +0.1 while sprinting with the jump cooldown ready.
			// controller.isSprinting() is not passed to the sim, so the gate reduces to getJumpCooldown() == 0.
			return MoveSpeed + (bRiderSprint && DashCooldown == 0 ? 0.1f : 0.0f); // :268-269
		}
		case MCMount_Pig:
			return (float)((double)MoveSpeed * 0.225 * (double)BoostFactor()); // Pig.getRiddenSpeed (:228-231): double arithmetic then (float)
		case MCMount_Strider:
			return MoveSpeed * (bSuffocating ? 0.35f : 0.55f) * BoostFactor(); // Strider.getRiddenSpeed (:282-285): all-float arithmetic
		case MCMount_HappyGhast:
			return Speed; // no override: LivingEntity.getRiddenSpeed default getSpeed() (:2649-2651)
		case MCMount_Nautilus:
			return (Water.Height > 0.0 ? 0.0325f : 0.02f) * MoveSpeed; // AbstractNautilus.getRiddenSpeed (:226-230): modifiers :72-73; isInWater = water tracker height > 0 (Entity.java:1637-1639, EntityFluidInteraction.java:189-194)
	}
	return MoveSpeed;
}

void FMCMountSim::TickRidden(float Zza, float RiderYaw, float RiderPitch, const FVector& RiddenInput)
{
	switch (Kind)
	{
		case MCMount_Horse:
		case MCMount_Camel:
		{
			// AbstractHorse.tickRidden (:693-717); super is empty (LivingEntity.java:2642-2643).
			// getRiddenRotation: AbstractHorse (:719-721) :272-275
			const bool bRefuse = Kind == MCMount_Camel && RefuseToMove();
			const float RotY = bRefuse ? YRot : RiderYaw;          // rotation.y (Camel
			const float RotX = bRefuse ? XRot : RiderPitch * 0.5f; // rotation.x (Camel
			YRot = RotY; XRot = RotX; // setRot(rotation.y, rotation.x) :697
			PrevYRot = YRot;          // yRotO = yBodyRot = yHeadRot = getYRot() :698
			// gallopSoundCounter (:700-702) is audio; isLocalInstanceAuthoritative() is true on the client mount
			if (bOnGround) // :704
			{
				if (JumpScale > 0.0f && !bJumping) ExecuteRidersJump(JumpScale, RiddenInput); // :705-707
				JumpScale = 0.0f; // :709 playerJumpPendingScale = 0.0F
			}
			if (Kind == MCMount_Camel && Zza > 0.0f && IsCamelSitting() && !IsInPoseTransition()) // Camel.java:257-259 controller.zza > 0.0F
			{
				// standUp :580-587 (sound/pose/gameEvent visual): resetLastPoseChangeTick(getGameTime()) :585
				LastPoseChangeTick = GameTime;
			}
			break;
		}
		case MCMount_Pig:
			// Pig.tickRidden (:215-221); super is empty
			YRot = RiderYaw; XRot = RiderPitch * 0.5f; // setRot(controller.getYRot(), controller.getXRot() * 0.5F) :218
			PrevYRot = YRot; // :219
			TickBoost();     // steering.tickBoost() :220
			break;
		case MCMount_Strider:
			// Strider.tickRidden (:269-275); super is empty (LivingEntity.java:2642-2643)
			YRot = RiderYaw; XRot = RiderPitch * 0.5f; // setRot :271
			PrevYRot = YRot; // :272
			TickBoost();     // steering.tickBoost() :273
			break;
		case MCMount_HappyGhast:
		{
			// HappyGhast.tickRidden (:371-381); super is empty; getRiddenRotation (:367-369)
			const float RotX = RiderPitch * 0.5f; // rotation.x :368
			float YNew = YRot;
			float Diff = FMath::Fmod(RiderYaw - YNew, 360.0f); // Mth.wrapDegrees(rotation.y - yRot) :376 (Mth.java:206-217)
			if (Diff >= 180.0f) Diff -= 360.0f;    // Mth.java:207-209
			if (Diff < -180.0f) Diff += 360.0f;    // Mth.java:210-212
			YNew += Diff * 0.08f;                  // :378 (the turnSpeed local at :377 is unused in Java)
			YRot = YNew; XRot = RotX;              // setRot(yRot, rotation.x) :379
			PrevYRot = YNew;                       // yRotO = yBodyRot = yHeadRot = yRot :380
			break;
		}
		case MCMount_Nautilus:
		{
			// AbstractNautilus.tickRidden (:199-215); super is empty (LivingEntity.java:2642-2643).
			// getRiddenRotation (:194-196)
			const float RotX = RiderPitch * 0.5f; // rotation.x :201
			float YNew = YRot;
			float Diff = FMath::Fmod(RiderYaw - YNew, 360.0f); // Mth.wrapDegrees(rotation.y - yRot) :203 (Mth.java:206-217)
			if (Diff >= 180.0f) Diff -= 360.0f;    // Mth.java:207-209
			if (Diff < -180.0f) Diff += 360.0f;    // Mth.java:210-212
			YNew += Diff * 0.5f;                   // :205 (the turnSpeed local at :204 is unused in Java)
			YRot = YNew; XRot = RotX;              // setRot(yRot, rotation.x) :206
			PrevYRot = YNew;                       // yRotO = yBodyRot = yHeadRot = yRot :207
			// isLocalInstanceAuthoritative() is true on the client mount; no onGround gate unlike the horse (:704),
			// and bJumping stays false on the client mount
			if (JumpScale > 0.0f && !bJumping) // :209-211
			{
				// executeRidersJump(playerJumpPendingScale, controller) :210. Input = the controller's own look angle
				// (Entity.getLookAngle :2659-2661 calculateViewVector(xRot, yRot)), not the mount's halved xRot.
				const float RX = RiderPitch * RAD, RY = -RiderYaw * RAD; // :2013-2014
				const float YCos = MCos((double)RY), YSin = MSin((double)RY); // :2015-2016
				const float XCos = MCos((double)RX), XSin = MSin((double)RX); // :2017-2018
				ExecuteRidersJump(JumpScale, FVector(YSin * XCos, (float)-XSin, YCos * XCos)); // :2019
			}
			JumpScale = 0.0f; // :213 playerJumpPendingScale = 0.0F
			break;
		}
	}
}

void FMCMountSim::OnPlayerJump(int32 JumpAmount)
{
	// AbstractNautilus override (:323-327): no super call, no clamp, no stand logic
	if (Kind == MCMount_Nautilus)
	{
		if (bSaddled && DashCooldown <= 0) JumpScale = GetPlayerJumpPendingScale(JumpAmount); // :324-325
		return;
	}
	// Camel override (:287-292): saddle + cooldown ready + on ground, then super; otherwise nothing
	if (Kind == MCMount_Camel && !(bSaddled && DashCooldown <= 0 && bOnGround)) return;
	if (!bSaddled) return; // AbstractHorse.onPlayerJump (:855-867): the whole body is inside if (isSaddled())
	if (JumpAmount < 0) JumpAmount = 0; // :858-859
	else { bAllowStandSliding = true; StandIfPossible(); } // :860-863
	JumpScale = GetPlayerJumpPendingScale(JumpAmount); // :865 playerJumpPendingScale
}

void FMCMountSim::HandleStartJump()
{
	if (Kind == MCMount_Camel)
	{
		// Camel.handleStartJump (:322-327) overrides AbstractHorse without a super call; sound/gameEvent visual
		bDashing = true; // setDashing(true) :326
		return;
	}
	if (Kind == MCMount_Nautilus) { bDashing = true; return; } // AbstractNautilus.handleStartJump (:352-357): sound/gameEvent visual, setDashing(true) :356
	// AbstractHorse.handleStartJump (:874-879)
	bAllowStandSliding = true; // :876
	StandIfPossible();         // :877 (playJumpSound :878 is audio)
}

void FMCMountSim::ExecuteRidersJump(float Scale, const FVector& Input)
{
	if (Kind == MCMount_Nautilus)
	{
		// AbstractNautilus.executeRidersJump (:343-350); Input = the controller's look angle (computed in TickRidden)
		const float DashMomentum = (Water.Height > 0.0 ? 1.2f : 0.5f) * Scale * MoveSpeed * GetBlockSpeedFactor(); // :345 (DASH_MOMENTUM_IN_WATER :77 / DASH_MOMENTUM_ON_LAND :78)
		Delta += Input * (double)DashMomentum; // :344-346 addDeltaMovement(look.scale(...))
		DashCooldown = 40;                      // :347 (DASH_COOLDOWN_TICKS = 40, :75)
		bDashing = true;                        // :348 setDashing(true) (:349 needsSync is server-side)
		return;
	}
	if (Kind == MCMount_Camel)
	{
		// Camel.executeRidersJump (:299-312)
		const double JumpMomentum = GetJumpPower(1.0f); // :301 getJumpPower() = getJumpPower(1.0F) (LivingEntity.java:2376-2378)
		// getLookAngle = calculateViewVector(xRot, yRot) (Entity.java:2659-2661, :2012-2020)
		const float RealXRot = XRot * RAD;  // :2013
		const float RealYRot = -YRot * RAD; // :2014
		const float YCos = MCos((double)RealYRot), YSin = MSin((double)RealYRot); // :2015-2016
		const float XCos = MCos((double)RealXRot), XSin = MSin((double)RealXRot); // :2017-2018
		FVector Look(YSin * XCos, (float)-XSin, YCos * XCos); // :2019
		Look.Y = 0.0;                       // :304 .multiply(1.0, 0.0, 1.0) (Vec3.java:168-170)
		Look = Norm(Look);                  // :305 .normalize() (Vec3.java:87-90)
		const float HorScale = 22.2222f * Scale * MoveSpeed * GetBlockSpeedFactor(); // :306 .scale(...)
		Delta += Look * HorScale + FVector(0.0, (double)(1.4285f * Scale) * JumpMomentum, 0.0); // :302-308 .add(...) addDeltaMovement
		DashCooldown = 55;                  // :309
		bDashing = true;                    // setDashing(true) :310 (needsSync :311 is server-side)
		return;
	}
	// AbstractHorse.executeRidersJump (:749-759)
	const double Impulse = GetJumpPower(Scale); // :750 getJumpPower(amount) (LivingEntity.java:2380-2382)
	Delta.Y = Impulse;                     // :751-752 setDeltaMovement(movement.x, impulse, movement.z); needsSync :753 is server-side
	if (Input.Z > 0.0)                     // :754
	{
		const float Sin = MSin((double)(YRot * RAD)); // :755 Mth.sin(getYRot() * PI/180)
		const float Cos = MCos((double)(YRot * RAD)); // :756
		Delta.X += -0.4f * Sin * Scale;    // :757 addDeltaMovement(-0.4F * sin * amount, 0.0, 0.4F * cos * amount)
		Delta.Z += 0.4f * Cos * Scale;     // :757
	}
}

float FMCMountSim::GetPlayerJumpPendingScale(int32 JumpAmount)
{
	// PlayerRideableJumping.getPlayerJumpPendingScale (:16-18)
	return JumpAmount >= 90 ? 1.0f : 0.4f + 0.4f * (float)JumpAmount / 90.0;
}

int32 FMCMountSim::GetJumpCooldown() const
{
	// PlayerRideableJumping default 0 (:12-14); Camel override returns dashCooldown (Camel.java:341-344);
	// AbstractNautilus override (:360-362) returns dashCooldown too
	return (Kind == MCMount_Camel || Kind == MCMount_Nautilus) ? DashCooldown : 0;
}

bool FMCMountSim::CanJump() const
{
	if (Kind == MCMount_Horse) return bSaddled;                   // AbstractHorse.canJump (:869-872): isSaddled()
	if (Kind == MCMount_Camel) return !RefuseToMove() && bSaddled; // Camel override (:282-285): !refuseToMove && super.canJump()
	if (Kind == MCMount_Nautilus) return bSaddled;                // AbstractNautilus.canJump (:318-320): isSaddled()
	return false; // Pig/Strider/HappyGhast are not PlayerRideableJumping -> jumpableVehicle() null (LocalPlayer.java:613-615)
}

bool FMCMountSim::RefuseToMove() const
{
	return IsCamelSitting() || IsInPoseTransition(); // Camel.refuseToMove (:262-264)
}

bool FMCMountSim::IsCamelSitting() const
{
	return LastPoseChangeTick < 0; // Camel.isCamelSitting (:554-556): LAST_POSE_CHANGE_TICK < 0L
}

bool FMCMountSim::IsInPoseTransition() const
{
	const int64 PoseTime = GetPoseTime(); // Camel.isInPoseTransition (:562-565)
	return PoseTime < (IsCamelSitting() ? 40 : 52); // :564
}

int64 FMCMountSim::GetPoseTime() const
{
	// Camel.getPoseTime (:612-614): getGameTime() - Math.abs(LAST_POSE_CHANGE_TICK)
	return GameTime - FMath::Abs(LastPoseChangeTick);
}

void FMCMountSim::SetStanding(int32 Ticks)
{
	// AbstractHorse.setStanding (:654-658)
	bEating = false;       // setEating(false) :655 (setEating sets flag bit 16, :650-652)
	bStanding = true;      // setFlag(32, true) :656
	StandCounter = Ticks;  // :657
}

void FMCMountSim::ClearStanding()
{
	// AbstractHorse.clearStanding (:660-663)
	bStanding = false;     // setFlag(32, false) :661
	StandCounter = 0;      // :662
}

void FMCMountSim::StandIfPossible()
{
	// AbstractHorse.standIfPossible (:669-673): canPerformRearing() && (isEffectiveAi() || !isClientSide()).
	// canPerformRearing: AbstractHorse true (:322-324), Camel false (:453-455); the client mount is
	// isEffectiveAi = true (Entity.java:3753-3755).
	if (Kind == MCMount_Camel) return; // Camel cannot rear
	SetStanding(20);                   // :671
}

void FMCMountSim::SteeringOnSynced(int32 NewTotal)
{
	// ItemBasedSteering.onSynced (:27-34): reads the synced boostTimeTotal
	if (NewTotal > 0) { bBoosting = true; BoostTime = 0; } // :28-30
	else bBoosting = false;                                 // :31-33
}

void FMCMountSim::TickBoost()
{
	// ItemBasedSteering.tickBoost (:47-52): post-increment comparison against the synced total
	if (bBoosting && BoostTime++ > BoostTimeTotal) // :48
	{
		bBoosting = false;      // :49
		BoostTimeTotal = 0;     // setBoostTimeTotal(0) :50
	}
}

float FMCMountSim::BoostFactor() const
{
	// ItemBasedSteering.boostFactor (:54-56): (float)boostTime / boostTimeTotal() * PI, Mth.sin
	return bBoosting ? 1.0f + 1.15f * MSin((double)((float)BoostTime / (float)BoostTimeTotal * (float)UE_DOUBLE_PI)) : 1.0f;
}