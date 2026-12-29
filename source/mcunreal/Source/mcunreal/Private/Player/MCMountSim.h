// Client-side movement sim of the living mount the own player drives: LivingEntity.travel,
// travelRidden, getRiddenInput, getRiddenSpeed, tickRidden (m264/net/minecraft/world/entity/
// LivingEntity.java) and their overrides in AbstractHorse, Camel, Pig, Strider, HappyGhast,
// AbstractNautilus, plus ItemBasedSteering and onPlayerJump / handleStartJump / executeRidersJump.
// Runs once per 20 Hz client tick. The own mount is isLocalInstanceAuthoritative on the client
// (Entity.java:3753-3755 isEffectiveAi), so the client branches of standIfPossible / travelRidden
// apply (canSimulateMovement = true, Entity.java:3745-3751).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityMotion.h"
#include "Player/MCPhysics.h"

enum EMCMountKind : uint8
{
	MCMount_Horse,      // AbstractHorse: horse/donkey/mule/skeleton_horse/zombie_horse - saddle, rearing, jump charge
	MCMount_Camel,      // AbstractHorse: + dash, sitting/standing pose, sprint bonus
	MCMount_Pig,        // Animal + ItemSteerable: saddle + carrot_on_a_stick in a hand
	MCMount_Strider,    // Animal + ItemSteerable: saddle + warped_fungus_on_a_stick in a hand, walks on lava
	MCMount_HappyGhast, // Animal: harness in the body slot, travelFlying flight
	MCMount_Nautilus    // AbstractNautilus: nautilus/zombie_nautilus - saddle, look-vector dash, own travelInWater
};

struct FMCMountSim
{
	// --- spec state ---
	FVector Pos = FVector::ZeroVector, PrevPos = FVector::ZeroVector, Delta = FVector::ZeroVector; // entity position + deltaMovement
	float YRot = 0.0f, XRot = 0.0f, PrevYRot = 0.0f; // yRot / xRot / yRotO
	bool bOnGround = false;
	float JumpScale = 0.0f; // AbstractHorse.playerJumpPendingScale (:115, default 0.0F)
	int64 GameTime = 0;     // level.getGameTime(), set by the caller before every Tick (the camel compares it with a server tick)
	bool bRiderSprint = false; // controller.isSprinting(), set by the caller (Camel.getRiddenSpeed)
	bool CanSprint() const { return Kind == MCMount_Camel; } // Entity.canSprint, overridden by Camel
	bool Jumpable() const { return (Kind == MCMount_Horse || Kind == MCMount_Camel || Kind == MCMount_Nautilus) && CanJump(); } // LocalPlayer.jumpableVehicle (:613-615): PlayerRideableJumping (AbstractHorse.java:83, AbstractNautilus.java:62) && canJump()
	int32 Cooldown() const { return GetJumpCooldown(); }
	float RidingScale() const { return JumpRidingScale; } // LocalPlayer.getJumpRidingScale, the jump bar
	int32 FiredJump = -1;   // set to 0..100 in the tick a charged jump was released (sendRidingJump), else -1

	void Start(const FString& Type, const FMCEntityRecord& R);
	void Tick(const FMCPhysWorld& W, const FMCEntityRecord& R, float Xxa, float Zza, bool bJump, float RiderYaw, float RiderPitch);
	// getControllingPassenger() == the player: gear check (Mob.java:864-870, Pig.java:95-100,
	// Strider.java:219-224, HappyGhast.java:338-341) and the first passenger is the rider. The Mob
	// fallback (Mob.java:236-239) only returns Mob passengers and Player is not a Mob.
	static bool Drives(const FString& Type, const FMCEntityRecord& R, const FMCEntityRecord& Rider);

private:
	EMCMountKind Kind = MCMount_Horse;
	FString TypeName;                        // type name without the "minecraft:" prefix
	FVector2f Size = FVector2f::ZeroVector;  // FMCGameplayData::EntitySize (MCEntityMotion_Tick pattern)
	FMCEntityMotion Motion;                  // collision flags / support / tickCount (MCEntityMotion.h)
	float Speed = 0.0f;                      // LivingEntity.speed field (:263, default 0.0F)
	float InputXxa = 0.0f, InputYya = 0.0f, InputZza = 0.0f; // the mount's own input fields: decayed by
	                                           // applyInput (LivingEntity.java:3149-3152), set to the ridden
	                                           // speed by Mob.setSpeed (Mob.java:457-460), zeroed when immobile (:3072-3073)
	bool bJumping = false;                   // LivingEntity.jumping (:252): false on the client mount, the
	                                           // aiStep jump block (:3082-3092) always takes the else branch
	bool bSaddled = false, bHasPassenger = false, bDead = false; // seeded from R every Tick: isSaddled
	                                           // (Mob.java:864-866), isVehicle (AbstractHorse :488), isDeadOrDying
	                                           // (LivingEntity :2336-2338 via Health() <= 0)
	bool bEating = false, bStanding = false, bAllowStandSliding = false; // AbstractHorse flag bits 16/32
	                                           // (setEating :650-652, setStanding :654-658)
	int32 StandCounter = 0;                  // AbstractHorse.standCounter (:111)
	float MoveSpeed = 0.225f, JumpStrength = 0.7f, FlyingSpeedAttr = 0.05f; // createAttributes defaults,
	                                           // reassigned per kind in Start (project stores attributes only
	                                           // for the local player, MCConnection.cpp UPDATE_ATTRIBUTES)
	int32 DashCooldown = 0;                  // Camel.dashCooldown (:86, default 0) / AbstractNautilus.dashCooldown (:79, default 0)
	bool bDashing = false;                   // DASH entity data: Camel key 19 (default false :125), AbstractNautilus key 20 (default false :332)
	bool bCamelDashSynced = false;           // Camel.onSyncedDataUpdated skips the first DASH packet (:621-628)
	bool bNautilusDashSynced = false;        // AbstractNautilus.onSyncedDataUpdated skips the first DASH packet (:365-371)
	int64 LastPoseChangeTick = 0;            // Camel LAST_POSE_CHANGE_TICK (key 20, default 0L :127)
	int32 LastFlags = 0; bool bLastDash = false; int64 LastSyncedPose = 0; // the last synced values: only a change overrides the local ones
	bool bBoosting = false;                  // ItemBasedSteering.boosting (:19)
	int32 BoostTime = 0;                     // ItemBasedSteering.boostTime (:20)
	int32 BoostTimeTotal = 0;                // boostTimeTotal = synced DATA_BOOST_TIME (key 18, ItemBasedSteering.java:58-60)
	int32 LastBoostTotal = -1;               // previous synced total; a change triggers onSynced (:27-34)
	bool bSuffocating = false;               // Strider DATA_SUFFOCATING (key 19, Strider.java:188-190)
	bool bStaysStill = false;                // HappyGhast STAYS_STILL (key 19); client isOnStillTimeout =
	                                           // staysStill() (:537-539, serverStillTimeout is server-only)
	bool bWasJumping = false;                // LocalPlayer aiStep wasJumping (LocalPlayer.java:774, captured
	                                           // before input.tick() :783) = previous tick's bJump
	int32 JumpRidingTicks = 0;               // LocalPlayer.jumpRidingTicks (:158)
	float JumpRidingScale = 0.0f;            // LocalPlayer.jumpRidingScale (:159)
	FMCMotionFluid Water, Lava;              // EntityFluidInteraction trackers (MCEntityMotion.h)

	// --- helpers ---
	static EMCMountKind KindOf(const FString& Type);
	static bool IsSaddled(const FMCEntityRecord& R);          // Mob.isSaddled (Mob.java:864-866): saddle slot 7
	static bool IsWearingBodyArmor(const FMCEntityRecord& R); // Mob.isWearingBodyArmor (Mob.java:868-870): body slot 6
	static bool IsHolding(const FMCEntityRecord& R, int32 ItemId); // LivingEntity.isHolding (:2254-2260): main OR off hand
	static int32 MetaInt(const FMCEntityRecord& R, int32 Key);
	static int64 MetaLong(const FMCEntityRecord& R, int32 Key);
	static bool MetaBool(const FMCEntityRecord& R, int32 Key);

	void ChargeJump(bool bJump);              // LocalPlayer jump-charge block (LocalPlayer.java:882-908)
	void TickState(const FMCPhysWorld& W, const FMCEntityRecord& R); // mount tick(): horse stand counter, camel
	                                           // dash/pose, boost sync, strider suffocating, metadata changes
	void ApplyInput();                        // LivingEntity.applyInput (:3149-3152)
	bool IsImmobile() const;                  // LivingEntity (:2336-2338), AbstractHorse override (:487-490)
	void TravelRidden(const FMCPhysWorld& W, float Xxa, float Zza, bool bRiderJump, float RiderYaw, float RiderPitch); // LivingEntity.travelRidden (:2631-2640)
	FVector GetRiddenInput(float Xxa, float Zza, bool bRiderJump, float RiderPitch); // per-class getRiddenInput;
	                                           // bRiderJump = the controller's isJumping (HappyGhast :343-365)
	float GetRiddenSpeed() const;             // per-class getRiddenSpeed
	void TickRidden(float Zza, float RiderYaw, float RiderPitch, const FVector& RiddenInput); // per-class tickRidden;
	                                           // Zza = the controller's zza (Camel standUp, Camel.java:257)

	void Travel(const FMCPhysWorld& W, const FVector& In); // LivingEntity.travel (:2430-2438)
	void TravelInFluid(const FMCPhysWorld& W, const FVector& In); // (:2493-2504)
	void TravelInWater(const FMCPhysWorld& W, const FVector& In, double BaseGravity, bool bFalling, double OldY); // (:2506-2533)
	void TravelInLava(const FMCPhysWorld& W, const FVector& In, double BaseGravity, bool bFalling, double OldY); // (:2535-2551)
	void TravelInAir(const FMCPhysWorld& W, const FVector& In); // (:2459-2486)
	void TravelFlying(const FMCPhysWorld& W, const FVector& In, float FluidSpeed, float AirSpeed); // (:2452-2457)

	void Move(const FMCPhysWorld& W, const FVector& D); // Entity.move (:730-807), own port: the mount is
	                                           // isLocalInstanceAuthoritative (:778) and a LivingEntity
	                                           // (getBlockBounciness :859-866 skips the x0.8, :861-863)
	void MoveRelative(float InSpeed, const FVector& In); // Entity.moveRelative (:1788-1803)
	bool OnClimbable() const;                 // Entity.onClimbable via the physics flags
	FVector HandleOnClimbable(const FVector& D); // LivingEntity.handleOnClimbable (:2694-2709)
	FVector HandleRelativeFrictionAndCalculateMovement(float BlockFriction, const FVector& In); // (:2667-2677)
	float GetFrictionInfluencedSpeed(float BlockFriction) const; // (:2711-2717)
	float GetFlyingSpeed() const;             // (:2719-2721)
	FVector FluidFallingAdjusted(double BaseGravity, bool bFalling, const FVector& M); // (:2679-2692)
	void JumpOutOfFluid(const FMCPhysWorld& W, double OldY); // (:2553-2560)
	void FloatInLiquidWhileRidden();          // (:2562-2566)
	double GetEffectiveGravity() const;       // (:2425-2428)
	float GetBlockSpeedFactor() const;        // Entity.getBlockSpeedFactor (:1110-1118)
	float GetBlockJumpFactor() const;         // Entity.getBlockJumpFactor (:1104-1108)
	float GetJumpPower(float Mult) const;     // LivingEntity.getJumpPower (:2376-2382)
	void SetSpeed(float S);                   // LivingEntity.setSpeed (:2727-2729) + Mob.setSpeed (Mob.java:457-460)
	void OnPlayerJump(int32 JumpAmount);      // AbstractHorse.onPlayerJump (:855-867); Camel override (:287-292)
	void HandleStartJump();                   // AbstractHorse.handleStartJump (:874-879); Camel (:322-327)
	void ExecuteRidersJump(float Scale, const FVector& Input); // AbstractHorse (:749-759); Camel (:299-312); AbstractNautilus (:343-350), Input = controller look angle
	static float GetPlayerJumpPendingScale(int32 JumpAmount); // PlayerRideableJumping (:16-18)
	int32 GetJumpCooldown() const;            // PlayerRideableJumping default 0 (:12-14); Camel = dashCooldown (:341-344), AbstractNautilus (:360-362)
	bool CanJump() const;                     // AbstractHorse.canJump (:869-872); Camel (:282-285); AbstractNautilus (:318-320)
	bool RefuseToMove() const;                // Camel (:262-264)
	bool IsCamelSitting() const;              // Camel (:554-556)
	bool IsInPoseTransition() const;          // Camel (:562-565)
	int64 GetPoseTime() const;                // Camel (:612-614)
	void SetStanding(int32 Ticks);            // AbstractHorse.setStanding (:654-658)
	void ClearStanding();                     // AbstractHorse.clearStanding (:660-663)
	void StandIfPossible();                   // AbstractHorse.standIfPossible (:669-673)
	void SteeringOnSynced(int32 NewTotal);    // ItemBasedSteering.onSynced (:27-34)
	void TickBoost();                         // ItemBasedSteering.tickBoost (:47-52)
	float BoostFactor() const;                // ItemBasedSteering.boostFactor (:54-56)
	bool GetDrag(double& OutDrag) const;      // EntityFluidInteraction.getDrag (:260-273): false = OptionalDouble.empty
};