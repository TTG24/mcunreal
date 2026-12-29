// Vanilla 26.4 local-player physics: a port of LocalPlayer.aiStep / Player.travel / LivingEntity.travel* /
// Entity.move,collide / EntityFluidInteraction on the exact block shapes dumped by Tools/java/DumpPhysics.java.
// Runs once per 20 Hz client tick. No UE world access: blocks come through FMCPhysWorld.
#pragma once

#include "CoreMinimal.h"

// VoxelShape as the game holds it: grid coordinates per axis plus one full-bit per cell.
struct FMCVoxelShape
{
	TArray<double> C[3];
	TArray<uint8> Bits;

	bool IsEmpty() const { return C[0].Num() < 2; }
	bool IsFull(int32 X, int32 Y, int32 Z) const
	{
		const int32 NX = C[0].Num() - 1, NY = C[1].Num() - 1, NZ = C[2].Num() - 1;
		if (X < 0 || Y < 0 || Z < 0 || X >= NX || Y >= NY || Z >= NZ) return false;
		const int32 I = (X * NY + Y) * NZ + Z;
		return (Bits[I >> 3] >> (I & 7)) & 1;
	}
	static FMCVoxelShape Box(double X0, double Y0, double Z0, double X1, double Y1, double Z1);
};

enum EMCPhysFlags : uint32
{
	MCPHYS_CLIMBABLE = 1, MCPHYS_FENCE = 2, MCPHYS_WALL = 4, MCPHYS_FENCE_GATE = 8, MCPHYS_BLOCKS_FLUID_FLOW = 16,
	MCPHYS_GLIDE_THROUGH = 32, MCPHYS_SUPPRESS_BOUNCE = 64, MCPHYS_SUFFOCATING = 128, MCPHYS_AIR = 256,
	MCPHYS_LARGE_COLLISION = 512, MCPHYS_ICE_BLOCK = 1024, MCPHYS_COLLISION_OFFSET = 2048, MCPHYS_OUTLINE_OFFSET = 4096,
	MCPHYS_STURDY_SHIFT = 16 // bit 16 + Direction ordinal (down, up, north, south, west, east)
};

enum EMCPhysSpecial : uint8
{
	MCSP_NONE, MCSP_COBWEB, MCSP_BERRY_BUSH, MCSP_POWDER_SNOW, MCSP_HONEY, MCSP_BUBBLE_UP, MCSP_BUBBLE_DOWN, MCSP_SLIME,
	MCSP_LADDER, MCSP_SCAFFOLDING, MCSP_SCAFFOLDING_BOTTOM, MCSP_WATER_BLOCK, MCSP_MOVING_PISTON, MCSP_OPEN_TRAPDOOR
};

struct FMCPhysState
{
	uint16 Collision = 0, Outline = 0;
	float Friction = 0.6f, SpeedFactor = 1.0f, JumpFactor = 1.0f, Bounce = 0.0f;
	uint32 Flags = 0;
	uint8 Fluid = 0;   // 0 none, 1 water, 2 lava
	uint8 Amount = 0;  // 1..8
	uint8 Falling = 0, Special = 0, Facing = 0, OffsetType = 0; // offset: 0 none, 1 XZ, 2 XYZ
	float MaxOffset = 0.25f;
	bool Has(uint32 F) const { return (Flags & F) != 0; }
	bool Sturdy(int32 Dir) const { return (Flags >> (MCPHYS_STURDY_SHIFT + Dir)) & 1; }
};

// Content/MCUnreal/Data/mcphysics.bin, loaded once on first use (game thread).
class FMCPhysicsData
{
public:
	static const FMCPhysicsData& Get();
	bool IsLoaded() const { return States.Num() > 0; }
	const FMCPhysState& State(uint32 Id) const { return States.IsValidIndex((int32)Id) ? States[Id] : Air; }
	const FMCVoxelShape& Shape(int32 I) const { return Shapes[I]; }
	const FMCVoxelShape& Outline(uint32 Id) const { return Shapes.IsValidIndex(State(Id).Outline) ? Shapes[State(Id).Outline] : Empty; }
	// BlockBehaviour.OffsetFunction for position-dependent shapes (bamboo, dripstone, flowers).
	static FVector ShapeOffset(const FMCPhysState& S, int32 X, int32 Z);

	FMCVoxelShape Empty, Cube, PowderSnowFalling, ScaffoldStable, ScaffoldUnstableBottom;

private:
	void Load();
	TArray<FMCVoxelShape> Shapes;
	TArray<FMCPhysState> States;
	FMCPhysState Air;
};

struct FMCPhysWorld
{
	TFunction<uint32(int32, int32, int32)> GetState;
	TFunction<bool(int32, int32)> IsChunkLoaded; // chunk coordinates
	int32 MinY = -64;
	bool bFastLava = false; // EnvironmentAttributes.FAST_LAVA (nether)
	TArray<struct FMCVoxelShape> Solids, Border; double BorderDistance = 1.0e30; // MCSolids_Fill: solid entities near the player, the outside of the world border
};

// BlockGetter.clip(ClipContext OUTLINE, fluid NONE).
struct FMCOutlineHit
{
	bool bHit = false, bInside = false;
	int32 X = 0, Y = 0, Z = 0;
	int32 Face = 1; // Direction ordinal
	FVector Location = FVector::ZeroVector;
};
FMCOutlineHit MCPhys_ClipOutline(const FMCPhysWorld& W, const FVector& From, const FVector& To, int32 Mode = 0); // 0 the outline, 1 = ClipContext.Block.VISUAL (the third person camera), 2 the collision shape

struct FMCKeys
{
	bool bForward = false, bBack = false, bLeft = false, bRight = false, bJump = false, bShift = false, bSprint = false;
	uint8 Packed() const // Input.STREAM_CODEC
	{
		return uint8((bForward ? 1 : 0) | (bBack ? 2 : 0) | (bLeft ? 4 : 0) | (bRight ? 8 : 0) | (bJump ? 16 : 0) | (bShift ? 32 : 0) | (bSprint ? 64 : 0));
	}
};

enum class EMCPose : uint8 { Standing, Crouching, Swimming, FallFlying, Sleeping, SpinAttack }; // Pose.java ordinals 0-5; Sleeping (SLEEPING) and SpinAttack (SPIN_ATTACK) added for getDesiredPose (Player.java:371-383)

class FMCPlayerPhysics
{
public:
	// --- state shared with the network layer and the camera ---
	FVector Pos = FVector::ZeroVector, PrevPos = FVector::ZeroVector; // feet; FVector is double
	FVector Delta = FVector::ZeroVector;                               // deltaMovement, blocks per tick
	float YRot = 0.0f, XRot = 0.0f;
	bool bValid = false;
	bool bOnGround = false, bHorizontalCollision = false;
	bool bSprinting = false, bSwimming = false, bCrouching = false, bFallFlying = false;
	EMCPose Pose = EMCPose::Standing;
	float CamEye = 1.62f, PrevCamEye = 1.62f; // Camera.tick: eyeHeight += (target - eyeHeight) * 0.5
	float WalkDist = 0.0f, PrevWalkDist = 0.0f, Bob = 0.0f, PrevBob = 0.0f; // view bobbing
	float FovMod = 1.0f, PrevFovMod = 1.0f; // Camera.tickFov
	bool bLookFromServer = false; // YRot/XRot were set by a packet; the controller adopts them
	int32 CameraEntityId = 0;     // SET_CAMERA (0x60) camera entity id, 0 = the player (ClientPacketListener.java:1746-1752)
	double FallDistance = 0.0;
	bool bEyeInWater = false, bEyeInLava = false, bInWater = false;

	// --- inputs owned by the server / other systems ---
	bool bMayFly = false, bFlying = false, bSpectator = false, bDead = false, bUsingItem = false, bLeatherBoots = false;
	bool bPassenger = false; // isPassenger, one gate of LivingEntity.canGlide (:3185); controller pushes bRiding || Self.Vehicle != 0
	bool bSleeping = false; // isSleeping, synced metadata key 14 (GMCHud.bSleeping, MCHud.cpp:603); Player.java:873-875 isImmobile, LocalPlayer.java:778-782 crouch gate
	bool bUseCanSprint = false; // isSlowDueToUsingItem half 1: the used item's USE_EFFECTS.canSprint (UseEffects.java:10 DEFAULT false; Item.java:570 spear family true); controller sets each tick
	float UseSpeedMultiplier = 0.2f; // USE_EFFECTS.speedMultiplier (UseEffects.java:10 default 0.2F; spears 1.0F Item.java:570), read at LocalPlayer.java:575-577 / LivingEntity.aiStep :3075
	int32 ChestItemId = -1, ChestItemDamage = 0, ChestItemMaxDamage = 0; // chest armor slot stack for canGlideUsing (LivingEntity.java:4038-4045)
	int32 FoodLevel = 20;
	float AbilityFlySpeed = 0.05f;
	double AttrMovementSpeed = 0.1;     // server value without the client's own sprint modifier
	double AttrAttackSpeed = 4.0;       // Attributes.ATTACK_SPEED synced value, default 4.0 (Attributes.java:9,19-20): Player.java:1799 delay = 1.0/value*20
	double AttrSneakingSpeed = 0.3, AttrStepHeight = 0.6, AttrGravity = 0.08, AttrJumpStrength = 0.42;
	double AttrWaterEfficiency = 0.0, AttrMovementEfficiency = 0.0, AttrFrictionModifier = 1.0, AttrAirDragModifier = 1.0;
	double AttrSafeFall = 3.0, AttrFallDamageMult = 1.0;
	double AttrMiningEfficiency = 0.0, AttrBlockBreakSpeed = 1.0, AttrSubmergedMining = 0.2, AttrBlockRange = 4.5, AttrEntityRange = 3.0; // used by MCActions
	double AttrScale = 1.0; // Attributes.SCALE (id 30, default 1.0, range 0.0625..16 Attributes.java:89-91): LivingEntity.getScale (:546-549) scales the pose dimensions
	int32 Haste = -1, MiningFatigue = -1, ConduitPower = -1;
	int32 JumpBoost = -1, SlowFalling = -1, Levitation = -1, DolphinsGrace = -1, Blindness = -1, Weaving = -1; // amplifier or -1

	// --- outputs for one tick, consumed by the caller ---
	bool bAbilitiesChanged = false; // ServerboundPlayerAbilities due
	bool bSendStartFallFlying = false; // ServerboundPlayerCommandPacket START_FALL_FLYING due (LocalPlayer.java:851-853)
	// What the sound code plays for this tick (Entity.applyMovementEmissionAndPlaySound, checkFallDamage, doWaterSplashEffect).
	struct FStepSound { FIntVector At; bool bSwim; float SwimSpeed; }; // swim: volume before the per-event factor is applied
	TArray<FStepSound> StepSounds;
	double LandedFall = 0.0; FIntVector LandedOn = FIntVector::ZeroValue; // fall distance when the player hit the ground, 0 = did not
	float SplashSpeed = -1.0f;      // sqrt(dx2 * 0.2 + dy2 + dz2 * 0.2) on entering water, -1 = did not

	void Tick(const FMCKeys& Keys, const FMCPhysWorld& World);
	void RideTick(); // in place of Tick while the player sits on something: what the camera interpolates
	// Teleport / respawn placement. Keeps look and velocity unless given.
	void PistonMove(FVector D, const FMCPhysWorld& World); // Entity.move(PISTON): a piston block pushes the player
	void RiptideLaunch(float XD, float YD, float ZD, const FMCPhysWorld& World); // TridentItem.java:91-106 riptide branch: push + hop when onGround
	void ShulkerPush(FVector D, const FMCPhysWorld& World); // Shulker.java:256-257: entity.move(MoverType.SHULKER, delta) on the pushed entity
	bool IsPushable(const FMCPhysWorld& World); // LivingEntity.isPushable (:3346-3350), client branch: isAlive && !isSpectator && !onClimbable
	void PushedBy(double PX, double PZ, const FMCPhysWorld& World); // Entity.push(Entity) (:1918-1947): the pusher standing at (PX, PZ) shoves this player
	FBox3d Bounds() const { return Box(); }
	static FVector CollideBox(const FMCPhysWorld& World, const FBox3d& B, const FVector& Move); // Entity.collideBoundingBox for a particle: blocks only, no step-up
	void Place(const FVector& NewPos, const FVector& NewDelta);
	float EyeHeight() const;
	float Height() const;
	FVector CameraPos(float Partial) const;
	// GameRenderer.bobView as camera-space offsets (blocks) and angles (degrees).
	void ViewBob(float Partial, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const;

private:
	struct FCollider { const FMCVoxelShape* S; FVector Off; FIntVector Block; };
	struct FTracker { bool bPresent = false; double Height = 0.0; bool bEyes = false; bool bTouched = false; double CurHeight = 0.0; FVector Current = FVector::ZeroVector; int32 Count = 0; };

	const FMCPhysWorld* W = nullptr;
	FMCKeys K;
	FVector2f MoveVec = FVector2f::ZeroVector; // x = left impulse, y = forward impulse
	float Xxa = 0.0f, Zza = 0.0f;
	bool bJumping = false;
	bool bVerticalCollision = false, bVerticalCollisionBelow = false, bMinorHorizontalCollision = false;
	bool bWasUnderwater = false, bInPowderSnow = false, bWasInPowderSnow = false, bOnGroundNoBlocks = false;
	bool bWasFallFlying = false; // LocalPlayer.java:171 wasFallFlying, refreshed every aiStep (:855)
	bool bHasSupport = false; FIntVector Support = FIntVector::ZeroValue;
	FVector StuckMul = FVector::ZeroVector;
	int32 SprintTriggerTime = 0, JumpTriggerTime = 0, NoJumpDelay = 0, AutoJumpTime = 0; // LocalPlayer.java:170 autoJumpTime
	float Speed = 0.1f;
	FTracker Water, Lava;
	float MoveDist = 0.0f, NextStep = 1.0f; bool bTicked = false;
	void EmitSteps(const FVector& Moved);
	FVector PistonDeltas = FVector::ZeroVector; // this tick, at most 0.51 per axis
	struct FStep { FVector From, To, Orig; };
	TArray<FStep> Steps;

	const FMCPhysState& StateAt(int32 X, int32 Y, int32 Z) const;
	const FMCPhysState& StateAt(const FIntVector& P) const { return StateAt(P.X, P.Y, P.Z); }
	FIntVector BlockPosition() const;
	FBox3d Box() const { return BoxFor(Pose, Pos); }
	FBox3d BoxFor(EMCPose P, const FVector& At) const;
	bool Fits(EMCPose P) const;
	const FMCVoxelShape* CollisionShape(uint32 Id, const FIntVector& P, FVector& OutOff) const;
	void Collect(const FBox3d& B, bool bOnlySuffocating, TArray<FCollider>& Out, bool bBlocksOnly = false, bool bNoBorder = false) const;
	bool NoCollision(const FBox3d& B) const;
	static double ClipAxis(int32 Axis, const FBox3d& Moving, const TArray<FCollider>& C, double Dist);
	static FVector ClipShapes(const FVector& Move, const FBox3d& B, const TArray<FCollider>& C);
	FVector Collide(const FVector& Move) const;

	void UpdateFluids();
	FVector FluidFlow(int32 X, int32 Y, int32 Z, const FMCPhysState& S) const;
	double FluidHeight(int32 X, int32 Y, int32 Z, const FMCPhysState& S) const;
	void UpdateSwimming();
	void UpdatePose();
	void AiStepLocal(const FMCKeys& NewKeys);
	void AiStepLiving();
	bool TryToStartFallFlying(); // Player.java:1448-1455
	bool CanGlide() const; // Player.java:1413-1415 over LivingEntity.java:3184-3196
	static bool CanGlideUsing(int32 ItemId, int32 Damage, int32 MaxDamage); // LivingEntity.java:4038-4045
	void PushOutOf(double X, double Z);
	bool SuffocatesAt(int32 X, int32 Y, int32 Z) const;
	void Travel(FVector In);
	void TravelLiving(const FVector& In);
	void TravelInAir(const FVector& In);
	void TravelInWater(const FVector& In, double Gravity, bool bFalling, double OldY);
	void TravelInLava(const FVector& In, double Gravity, bool bFalling, double OldY);
	void TravelFallFlying(const FVector& In);
	void Move(FVector D, bool bPiston = false);
	void UpdateAutoJump(float XA, float ZA); // LocalPlayer.updateAutoJump (:1011-1107), called from Move like LocalPlayer.move (:999)
	bool CanAutoJump() const; // LocalPlayer.canAutoJump (:1126-1134)
	float BlockJumpFactor() const; // Entity.getBlockJumpFactor (Entity.java:1104-1108)
	void MoveRelative(float InSpeed, const FVector& In);
	FVector BackOffFromEdge(const FVector& D) const;
	bool CanFallAtLeast(double DX, double DZ, double MinHeight) const;
	void Bounce(const FMCPhysState& Effect, bool bX, bool bZ, const FVector& Moved);
	void CheckSupport(const FVector* Moved);
	FIntVector OnPos(float Offset) const;
	bool OnClimbable() const;
	void EffectsFromBlocks();
	void JumpFromGround();
	void JumpOutOfFluid(double OldY);
	FVector FluidFallingAdjusted(double Gravity, bool bFalling, const FVector& M) const;
	double Gravity() const;
	float FlyingSpeed() const;
	double MaxSpeedAttr() const;
	bool SprintPossible(bool bAllowShallow) const;
	bool InLiquid() const { return Water.Height > 0.0 || Lava.Height > 0.0; }
};

// The one local player. The connection feeds teleports, knockback, abilities and attributes into it.
extern FMCPlayerPhysics GMCPlayer;
