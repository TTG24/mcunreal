// Blocks as something to bump into, and the body of the own player. Positions are blocks, speeds are blocks a tick; 20 ticks a second, game thread.
#pragma once
#include "CoreMinimal.h"

struct FMCVoxelShape // boxes on a small grid: C are the cuts along each axis, Bits says which cells are full
{
	TArray<double> C[3]; TArray<uint8> Bits;
	bool IsEmpty() const { return C[0].Num() < 2; }
	bool IsFull(int32 X, int32 Y, int32 Z) const
	{
		const int32 Nx = C[0].Num() - 1, Ny = C[1].Num() - 1, Nz = C[2].Num() - 1; if (X < 0 || Y < 0 || Z < 0 || X >= Nx || Y >= Ny || Z >= Nz) return false; const int32 I = (X * Ny + Y) * Nz + Z; return Bits[I >> 3] >> (I & 7) & 1;
	}
	static FMCVoxelShape Box(double X0, double Y0, double Z0, double X1, double Y1, double Z1);
};

enum EMCPhysFlags : uint32
{
	MCPHYS_CLIMBABLE = 1, MCPHYS_FENCE = 2, MCPHYS_WALL = 4, MCPHYS_FENCE_GATE = 8, MCPHYS_BLOCKS_FLUID_FLOW = 16, MCPHYS_GLIDE_THROUGH = 32, MCPHYS_SUPPRESS_BOUNCE = 64, MCPHYS_SUFFOCATING = 128, MCPHYS_AIR = 256,
	MCPHYS_LARGE_COLLISION = 512, MCPHYS_ICE_BLOCK = 1024, MCPHYS_COLLISION_OFFSET = 2048, MCPHYS_OUTLINE_OFFSET = 4096, MCPHYS_STURDY_SHIFT = 16 // from bit 16: which sides are whole: down, up, north, south, west, east
};
enum EMCPhysSpecial : uint8 { MCSP_NONE, MCSP_COBWEB, MCSP_BERRY_BUSH, MCSP_POWDER_SNOW, MCSP_HONEY, MCSP_BUBBLE_UP, MCSP_BUBBLE_DOWN, MCSP_SLIME, MCSP_LADDER, MCSP_SCAFFOLDING, MCSP_SCAFFOLDING_BOTTOM, MCSP_WATER_BLOCK, MCSP_MOVING_PISTON, MCSP_OPEN_TRAPDOOR };

struct FMCPhysState
{
	uint16 Collision = 0, Outline = 0; float Friction = 0.6f, SpeedFactor = 1, JumpFactor = 1, Bounce = 0; uint32 Flags = 0;
	uint8 Fluid = 0, Amount = 0, Falling = 0;                                  // 1 water, 2 lava; 1 to 8
	uint8 Special = 0, Facing = 0, OffsetType = 0; float MaxOffset = 0.25f; // OffsetType: 1 stands a little beside its place, 2 also deeper
	bool Has(uint32 F) const { return (Flags & F) != 0; }
	bool Sturdy(int32 Side) const { return Flags >> (MCPHYS_STURDY_SHIFT + Side) & 1; }
};

class FMCPhysicsData // from Content/MCUnreal/Data/mcphysics.bin, read when it is first needed
{
public:
	static const FMCPhysicsData& Get();
	bool IsLoaded() const { return States.Num() > 0; }
	const FMCPhysState& State(uint32 Id) const { return States.IsValidIndex((int32)Id) ? States[Id] : Air; }
	const FMCVoxelShape& Shape(int32 I) const { return Shapes[I]; }
	const FMCVoxelShape& Outline(uint32 Id) const { return Shapes.IsValidIndex(State(Id).Outline) ? Shapes[State(Id).Outline] : Empty; }
	static FVector ShapeOffset(const FMCPhysState& S, int32 X, int32 Z); // how far flowers, bamboo and the like stand beside the middle of their place
	FMCVoxelShape Empty, Cube, PowderSnowFalling, ScaffoldStable, ScaffoldUnstableBottom;
private:
	void Load(); TArray<FMCVoxelShape> Shapes; TArray<FMCPhysState> States; FMCPhysState Air;
};

struct FMCPhysWorld
{
	TFunction<uint32(int32, int32, int32)> GetState; TFunction<bool(int32, int32)> IsChunkLoaded; int32 MinY = -64; bool bFastLava = false; // bFastLava: runs as fast as in the nether
	TArray<FMCVoxelShape> Solids, Border; double BorderDistance = 1e30; // boats and shulkers close by, and the outside of the world border
};

struct FMCOutlineHit { bool bHit = false, bInside = false; int32 X = 0, Y = 0, Z = 0, Face = 1; FVector Location = FVector::ZeroVector; };
FMCOutlineHit MCPhys_ClipOutline(const FMCPhysWorld& W, const FVector& From, const FVector& To, int32 Mode = 0); // the first block on a line; Mode 0: by its outline, 1: by what blocks the view, 2: by what one bumps into

struct FMCVisitor { double Feet = 0, Fell = 0; bool bSneaks = false, bSoftBoots = false, bThings = true, bBorder = true, bOnlySolid = false; }; // for blocks that are solid only for some; bThings: boats and shulkers count too; bOnlySolid: only blocks one cannot breathe in
struct FMCFoothold // the block that carries a body
{
	bool bHas = false, bFloats = false; FIntVector Block = FIntVector::ZeroValue; // bFloats: it stands on something that is no block
	void Find(const FMCPhysWorld& W, const FBox3d& Box, const FVector& Pos, bool bStands, const FVector& Moved, const FMCVisitor& Who);
	FIntVector Below(const FMCPhysWorld& W, const FVector& Pos, float Down) const; // the block so far below the feet
};

struct FMCKeys
{
	bool bForward = false, bBack = false, bLeft = false, bRight = false, bJump = false, bShift = false, bSprint = false;
	uint8 Packed() const { uint8 B = 0; int32 I = 0; for (const bool b : { bForward, bBack, bLeft, bRight, bJump, bShift, bSprint }) B |= b << I++; return B; } // as the server reads it
	FVector2f Way() const { const FVector2f V((float)bLeft - (float)bRight, (float)bForward - (float)bBack); return V.GetSafeNormal(); } // left, ahead
};

enum class EMCPose : uint8 { Standing, Crouching, Swimming, FallFlying, Sleeping, SpinAttack };

class FMCPlayerPhysics
{
public:
	FVector Pos = FVector::ZeroVector, PrevPos = FVector::ZeroVector, Delta = FVector::ZeroVector; float YRot = 0, XRot = 0; // Pos: its feet
	bool bValid = false, bOnGround = false, bHorizontalCollision = false, bSprinting = false, bSwimming = false, bCrouching = false, bFallFlying = false, bEyeInWater = false, bEyeInLava = false, bInWater = false; EMCPose Pose = EMCPose::Standing; double FallDistance = 0;
	float CamEye = 1.62f, PrevCamEye = 1.62f, WalkDist = 0, PrevWalkDist = 0, Bob = 0, PrevBob = 0, FovMod = 1, PrevFovMod = 1; // for the camera
	bool bLookFromServer = false; int32 CameraEntityId = 0; // the server turned the head; whose eyes we look through, 0: our own

	// set by the server and the rest of the game
	bool bMayFly = false, bFlying = false, bSpectator = false, bDead = false, bUsingItem = false, bLeatherBoots = false, bPassenger = false, bSleeping = false;
	bool bUseCanSprint = false; float UseSpeedMultiplier = 0.2f; // while the used item is used
	int32 ChestItemId = -1, ChestItemDamage = 0, ChestItemMaxDamage = 0, FoodLevel = 20; float AbilityFlySpeed = 0.05f;
	double AttrMovementSpeed = 0.1, AttrAttackSpeed = 4, AttrSneakingSpeed = 0.3, AttrStepHeight = 0.6, AttrGravity = 0.08, AttrJumpStrength = 0.42, AttrWaterEfficiency = 0, AttrMovementEfficiency = 0, AttrFrictionModifier = 1, AttrAirDragModifier = 1; // AttrMovementSpeed: without what sprinting adds
	double AttrSafeFall = 3, AttrFallDamageMult = 1, AttrMiningEfficiency = 0, AttrBlockBreakSpeed = 1, AttrSubmergedMining = 0.2, AttrBlockRange = 4.5, AttrEntityRange = 3, AttrScale = 1;
	int32 Haste = -1, MiningFatigue = -1, ConduitPower = -1, JumpBoost = -1, SlowFalling = -1, Levitation = -1, DolphinsGrace = -1, Blindness = -1, Weaving = -1; // how strong an effect is, -1: none

	// what one tick leaves for others to do
	bool bAbilitiesChanged = false, bSendStartFallFlying = false;
	bool bLegsSound = false, bTrod = false; /* ULTRA in snow, sand and leaves: a step is heard when the foot leaves its print (Render/MCTracks.cpp), not after every so many blocks */ struct FStepSound { FIntVector At; bool bSwim; float SwimSpeed; }; TArray<FStepSound> StepSounds; double LandedFall = 0; FIntVector LandedOn = FIntVector::ZeroValue; float SplashSpeed = -1; // LandedFall: 0: did not land; SplashSpeed: -1: did not fall into water

	void Tick(const FMCKeys& Keys, const FMCPhysWorld& World);
	void RideTick();                                               // instead of Tick while it sits on something
	void Place(const FVector& NewPos, const FVector& NewDelta);
	void PistonMove(FVector D, const FMCPhysWorld& World);         // pushed by a block that a piston moves
	void ShulkerPush(FVector D, const FMCPhysWorld& World);
	void RiptideLaunch(float XD, float YD, float ZD, const FMCPhysWorld& World);
	bool IsPushable(const FMCPhysWorld& World);
	void PushedBy(double PX, double PZ, const FMCPhysWorld& World); // by somebody who stands there
	FBox3d Bounds() const { return Box(); }
	static FVector CollideBox(const FMCPhysWorld& World, const FBox3d& B, const FVector& Move); // how far any box gets
	static FVector2f Square(FVector2f V);                          // diagonal steps are as fast as they feel
	float EyeHeight() const; float Height() const; FVector CameraPos(float Partial) const;
	void ViewBob(float Partial, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const; // blocks and degrees

private:
	const FMCPhysWorld* W = nullptr; FMCKeys K; FVector2f Wants = FVector2f::ZeroVector, Steps = FVector2f::ZeroVector; // Wants: what the keys say (left, ahead), Steps: what is left of it when sneaking or using something
	FMCFoothold Foot; double WaterHigh = 0, LavaHigh = 0; bool bJumps = false, bUpDown = false, bLanded = false, bGrazes = false, bWasUnder = false, bInSnow = false, bWasInSnow = false, bTicked = false; // bGrazes: slides along a wall, which does not end a sprint
	FVector Stuck = FVector::ZeroVector, Pistons = FVector::ZeroVector; // Stuck: how much cobwebs and the like let through; Pistons: pushed so far in this tick
	int32 SprintTap = 0, FlyTap = 0, JumpRest = 0, HopTicks = 0; float Pace = 0.1f, Walked = 0, NextStep = 1; struct FWay { FVector From, To, Way; }; TArray<FWay> Ways; // Ways: the moves of this tick

	FMCVisitor Visitor() const { FMCVisitor V; V.Feet = Pos.Y; V.Fell = FallDistance; V.bSneaks = K.bShift; V.bSoftBoots = bLeatherBoots; return V; }
	const FMCPhysState& Here(double Up = 0) const; FBox3d Box() const { return BoxAs(Pose); } FBox3d BoxAs(EMCPose P) const; bool Fits(EMCPose P) const; FIntVector Under(float Down) const { return Foot.Below(*W, Pos, Down); } bool Climbs() const; bool Wades() const { return WaterHigh > 0 || LavaHigh > 0; }
	void Soak(); void ChoosePose(); void Intend(const FMCKeys& Keys); void SqueezeOut(); bool MaySprint(bool bShallow) const; bool MayGlide() const; void Live(); void Leap(); void Travel(); void Walk(); void Swim(); void Glide();
	void Move(FVector Way, bool bPiston = false); FVector HoldBack(FVector Way) const; void Sound(const FVector& Went); void HopAhead(const FVector& Went); void Touch(); double Pull() const; float InAir() const; double TopSpeed() const { return AttrMovementSpeed * (bSprinting ? 1.3 : 1.0); }
};
extern FMCPlayerPhysics GMCPlayer;
