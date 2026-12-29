// FMCMountSim travel/move bodies (MCMountSim.h:98-138): LivingEntity.travel and the travelRidden chain,
// Entity.move/collide, EntityFluidInteraction.getDrag, plus the Camel/HappyGhast/AbstractHorse/Strider
// overrides. Sources: <java-source> (m264 = common).
#include "Player/MCMountSim.h"
#include "World/MCBlockFx.h"
#include "Sound/MCSoundLoops.h"
#include "Net/MCConnection.h"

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
static int32 IFloor(double V) { return (int32)FMath::FloorToDouble(V); }
static FVector Norm(const FVector& V) { const double L = V.Size(); return L < (double)1.0e-5f ? FVector::ZeroVector : V / L; }
static float ModFriction(float F, float M) { return FMath::Clamp(1.0f - (1.0f - F) * M, 0.0f, 1.0f); }
// Mth.equal (Mth.java:148-154): |b - a| < 1.0E-5F - the mount Move collision checks use this, not 1e-7.
static bool NearEq(double A, double B) { return FMath::Abs(B - A) < (double)1.0e-5f; }
// Vec3.expandTowards (MCPhysics.cpp:114-119).
static FBox3d MountExpand(const FBox3d& B, const FVector& D)
{
	FBox3d R = B;
	for (int32 A = 0; A < 3; ++A) { if (D[A] < 0.0) R.Min[A] += D[A]; else R.Max[A] += D[A]; }
	return R;
}

// World view for the members without an FMCPhysWorld parameter (MCEntityActor.cpp:308-316 pattern).
static const FMCPhysWorld& MountWorldView()
{
	static FMCPhysWorld W;
	if (!W.GetState)
	{
		W.GetState = [](int32 X, int32 Y, int32 Z) -> uint32 { const UMCConnection* C = MCSound_Connection(); return C ? C->GetBlockStateAt(X, Y, Z) : 0; };
		W.IsChunkLoaded = [](int32 CX, int32 CZ) { const UMCConnection* C = MCSound_Connection(); return C && C->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };
	}
	return W;
}

// Entity.getBoundingBox: the box stands on Pos (MCEntityMotion.cpp:95-96).
static FBox3d MountBox(const FVector& Pos, FVector2f Size)
{
	const FVector Half((double)Size.X * 0.5, 0.0, (double)Size.X * 0.5);
	return FBox3d(Pos - Half, Pos + FVector(Half.X, (double)Size.Y, Half.Z));
}

// Shapes.joinIsNotEmpty(shape, box, AND) overlap (MCPhysics.cpp:172-186).
static bool MountOverlaps(const FMCVoxelShape& S, const FVector& Off, const FBox3d& B)
{
	if (S.IsEmpty()) return false;
	for (int32 X = 0; X + 1 < S.C[0].Num(); ++X)
	{
		if (!(S.C[0][X + 1] + Off.X - B.Min.X > 1.0e-7 && B.Max.X - S.C[0][X] - Off.X > 1.0e-7)) continue;
		for (int32 Y = 0; Y + 1 < S.C[1].Num(); ++Y)
		{
			if (!(S.C[1][Y + 1] + Off.Y - B.Min.Y > 1.0e-7 && B.Max.Y - S.C[1][Y] - Off.Y > 1.0e-7)) continue;
			for (int32 Z = 0; Z + 1 < S.C[2].Num(); ++Z)
				if (S.C[2][Z + 1] + Off.Z - B.Min.Z > 1.0e-7 && B.Max.Z - S.C[2][Z] - Off.Z > 1.0e-7 && S.IsFull(X, Y, Z)) return true;
		}
	}
	return false;
}

// BlockState.getCollisionShape with the mount's collision context (MCPhysics.cpp:211-228): feet Y as the
// context position, never shifting, no leather boots, fallDistance untracked (0).
static const FMCVoxelShape* MountCollisionShape(uint32 Id, const FIntVector& P, double FeetY, FVector& OutOff)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const FMCPhysState& S = D.State(Id);
	OutOff = FVector(P.X, P.Y, P.Z);
	switch (S.Special)
	{
	case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM: // ScaffoldingBlock.java:138-146
		if (FeetY > P.Y + 1.0 - (double)1.0e-5f) return &D.ScaffoldStable; // the mount never shifts
		return S.Special == MCSP_SCAFFOLDING_BOTTOM && FeetY > P.Y - (double)1.0e-5f ? &D.ScaffoldUnstableBottom : &D.Empty;
	case MCSP_POWDER_SNOW: // PowderSnowBlock.java:116-132: fallDistance 0 never exceeds 2.5 and
		return &D.Empty; // canEntityWalkOnPowderSnow is false (EntityTypeTagsProvider.java:64-65, no boots)
	default: break;
	}
	if (S.Has(MCPHYS_COLLISION_OFFSET)) OutOff += FMCPhysicsData::ShapeOffset(S, P.X, P.Z);
	return &D.Shape(S.Collision);
}

struct FMountCollider { const FMCVoxelShape* S; FVector Off; FIntVector Block; };

// FMCPlayerPhysics::Collect (MCPhysics.cpp:231-256) with the mount context shapes.
static void MountCollect(const FMCPhysWorld& W, double FeetY, const FBox3d& B, TArray<FMountCollider>& Out)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const bool bPistons = MCBlockFx::AnyPistons();
	const FIntVector L(IFloor(B.Min.X - 1.0e-7) - 1, IFloor(B.Min.Y - 1.0e-7) - 1, IFloor(B.Min.Z - 1.0e-7) - 1);
	const FIntVector H(IFloor(B.Max.X + 1.0e-7) + 1, IFloor(B.Max.Y + 1.0e-7) + 1, IFloor(B.Max.Z + 1.0e-7) + 1);
	for (int32 Z = L.Z; Z <= H.Z; ++Z) for (int32 Y = L.Y; Y <= H.Y; ++Y) for (int32 X = L.X; X <= H.X; ++X)
	{
		const int32 Faces = (X == L.X || X == H.X) + (Y == L.Y || Y == H.Y) + (Z == L.Z || Z == H.Z);
		if (Faces >= 3 || (Faces == 2 && !bPistons)) continue; // MCPhysics.cpp:239-241
		const uint32 Id = W.GetState(X, Y, Z);
		if (Id == 0) continue; // :242
		const FMCPhysState& S = D.State(Id);
		if (S.Special == MCSP_MOVING_PISTON)
		{
			MCBlockFx::PistonShapes(FIntVector(X, Y, Z), [&](const FMCVoxelShape& Sh, const FVector& Off)
			{
				if (MountOverlaps(Sh, Off, B)) { FMountCollider C; C.Block = FIntVector(X, Y, Z); C.S = &Sh; C.Off = Off; Out.Add(C); }
			});
			continue; // :244-248
		}
		if (Faces == 2) continue; // :249
		if (Faces == 1 && !S.Has(MCPHYS_LARGE_COLLISION)) continue; // :250
		FMountCollider C; C.Block = FIntVector(X, Y, Z);
		C.S = MountCollisionShape(Id, C.Block, FeetY, C.Off);
		if (MountOverlaps(*C.S, C.Off, B)) Out.Add(C);
	}
}

// CollisionGetter.findSupportingBlock (MCEntityMotion.cpp:22-41): nearest block with a collision shape
// in the slab under the feet; ties go to the lexicographically smaller position.
static void MountScanSupport(const FMCPhysWorld& W, const FBox3d& B, const FVector& Center, bool& bFound, FIntVector& Best)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const int32 Y = FMath::FloorToInt32(B.Min.Y - 1.0E-6); // testArea slab [minY - 1e-6, minY] (Entity.java:706-707)
	bFound = false; Best = FIntVector::ZeroValue; double BestDist = TNumericLimits<double>::Max();
	for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
	for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
	{
		const FMCPhysState& S = D.State(W.GetState(X, Y, Z));
		const FMCVoxelShape& Sh = D.Shape(S.Collision); // BlockState.getCollisionShape (MCPhysics.cpp:210-228)
		if (Sh.IsEmpty()) continue;
		const int32 NY = Sh.C[1].Num() - 1;
		if (NY > 0 && !Sh.IsFull(0, NY - 1, 0)) continue; // shape must reach the block top to touch the slab
		const FVector C(X + 0.5, Y + 0.5, Z + 0.5);
		const double Dist = FVector::DistSquared(C, Center); // pos.distToCenterSqr (CollisionGetter.java:153)
		// Tie: mainSupport.compareTo(pos) < 0 keeps the lexicographically smaller position (:154).
		if (Dist < BestDist || (Dist == BestDist && (!bFound || Best.X > X || (Best.X == X && (Best.Y > Y || (Best.Y == Y && Best.Z > Z))))))
		{ bFound = true; BestDist = Dist; Best = FIntVector(X, Y, Z); }
	}
}

// checkSupportingBlock (Entity.java:704-724); Move = collide result, shifts the re-scan slab (:711-715).
static void MountCheckSupport(const FMCPhysWorld& W, const FBox3d& B, const FVector& Center, bool bOnGround, const FVector& Move, FMCEntityMotion& M)
{
	if (!bOnGround) { M.bOnGroundNoBlocks = false; M.bHasSupport = false; return; } // Entity.java:718-723
	bool bFound = false; FIntVector Best = FIntVector::ZeroValue;
	MountScanSupport(W, B, Center, bFound, Best);
	if (!bFound && !M.bOnGroundNoBlocks) // :709-715: nothing under the feet -> re-scan the slab shifted back by the movement
	{
		const FVector Back(-Move.X, 0.0, -Move.Z); // testArea.move(-movement.x, 0.0, -movement.z) (:712)
		const FBox3d Shifted(B.Min + Back, B.Max + Back);
		MountScanSupport(W, Shifted, Center, bFound, Best);
	}
	M.bHasSupport = bFound; M.Support = Best; // mainSupportingBlockPos = supportingBlock, may be empty (:710, :714)
	M.bOnGroundNoBlocks = !bFound; // onGroundNoBlocks = supportingBlock.isEmpty() (:717)
}

// ---------------------------------------------------------------- move

void FMCMountSim::Move(const FMCPhysWorld& W, const FVector& D)
{
	// Entity.move (:730-807). stuckSpeedMultiplier is zero (:752-757); maybeBackOffFromEdge is identity
	// (Entity.java:1120-1122; the Player override needs sneak, which the mount never has).
	const FBox3d B = MountBox(Pos, Size);
	// Entity.collide (:1164-1171): movementStep = movement.lengthSqr() == 0.0 ? movement : collideBoundingBox.
	FVector R = D;
	if (D.SizeSquared() != 0.0) R = FMCPlayerPhysics::CollideBox(W, B, D);
	const bool bXCollision = D.X != R.X, bYCollision = D.Y != R.Y, bZCollision = D.Z != R.Z; // :1168-1170 exact doubles
	const bool bGroundedAfter = bYCollision && D.Y < 0.0; // :1171 onGroundAfterCollision
	// LivingEntity.maxUpStep (:4011-4013): STEP_HEIGHT attribute, raised to at least 1.0 because the
	// controlling passenger is always the player here. Horse attr 1.0 (AbstractHorse.java:360-368),
	// camel attr 1.5 (Camel.java:115-121, overrides the horse value), pig/strider/happy ghast 0.6
	// (Attributes.java:98-100) -> max(0.6, 1.0).
	float StepAttr = 0.6f;
	if (Kind == MCMount_Horse) StepAttr = 1.0f;
	else if (Kind == MCMount_Camel) StepAttr = 1.5f;
	const float MaxStep = FMath::Max(StepAttr, 1.0f); // :4012
	if (MaxStep > 0.0f && (bGroundedAfter || bOnGround) && (bXCollision || bZCollision)) // Entity.java:1172
	{
		const FBox3d G = bGroundedAfter ? B.ShiftBy(FVector(0.0, R.Y, 0.0)) : B; // :1173 groundedAABB
		FBox3d Area = MountExpand(G, FVector(D.X, (double)MaxStep, D.Z)); // :1174-1176 expandTowards(movement.x, maxUpStep, movement.z)
		if (!bGroundedAfter) Area = MountExpand(Area, FVector(0.0, -(double)1.0e-5f, 0.0)); // :1177-1179
		// :1181 collectCollidersIgnoringWorldBorder over stepUpAABB -> candidate heights (:1195-1216).
		TArray<FMountCollider> C; MountCollect(W, Pos.Y, Area, C);
		const float Skip = (float)R.Y; // :1180 stepHeightToSkip = (float)movementStep.y
		TArray<float> Heights;
		for (const FMountCollider& Col : C) for (const double Y : Col.S->C[1]) // :1200-1201 collider.getCoords(Axis.Y)
		{
			const float Rel = (float)(Y + Col.Off.Y - G.Min.Y); // :1202 relativeCoord = coord - boundingBox.minY
			if (!(Rel < 0.0f) && Rel != Skip) // :1203
			{
				if (Rel > MaxStep) break; // :1204-1206 relativeCoord > maxStepHeight -> break this collider
				Heights.AddUnique(Rel); // :1207
			}
		}
		Heights.Sort(); // :1209 sorted ascending
		for (const float H : Heights)
		{
			// :1211-1213 collideWithShapes((movement.x, candidate, movement.z), groundedAABB, colliders):
			// CollideBox re-collects against Expand(G, move), a subset of the scanned Area box - identical clip.
			const FVector Step = FMCPlayerPhysics::CollideBox(W, G, FVector(D.X, (double)H, D.Z));
			if (Step.X * Step.X + Step.Z * Step.Z > R.X * R.X + R.Z * R.Z) // :1214 horizontalDistanceSqr comparison
			{
				R = FVector(Step.X, Step.Y - (B.Min.Y - G.Min.Y), Step.Z); // :1215 subtract(0, boundingBox.minY - groundedAABB.minY, 0)
				break;
			}
		}
	}
	const FVector Moved = R; // movement (:762)
	const double MoveLen = Moved.SizeSquared();
	if (MoveLen > 1.0E-7 || D.SizeSquared() - MoveLen < 1.0E-7) Pos += Moved; // :763-770 setPos
	const bool bX = !NearEq(D.X, Moved.X), bZ = !NearEq(D.Z, Moved.Z); // :774-775 !Mth.equal (Mth.java:148-154)
	Motion.bHorizontalCollision = bX || bZ; // :776
	const bool bMovedVertically = FMath::Abs(D.Y) > 0.0; // :777
	// :778: movedVertically || isLocalInstanceAuthoritative() - the mount sim is authoritative on the client.
	Motion.bVerticalCollision = D.Y != Moved.Y; // :779 exact double comparison
	Motion.bVerticalCollisionBelow = Motion.bVerticalCollision && D.Y < 0.0; // :780
	bOnGround = Motion.bVerticalCollisionBelow; // setOnGroundWithMovement (:694-698)
	const FBox3d BAfter = MountBox(Pos, Size); // checkSupportingBlock runs on the moved box (:768, :781)
	MountCheckSupport(W, BAfter, Pos, bOnGround, Moved, Motion); // (:704-724), distToCenterSqr uses the feet position
	// :783-788 minorHorizontalCollision: LocalPlayer-only consumer, not tracked in the mount struct.
	// restituteMovementAfterCollisions (:790-794): canSimulateMovement is true (Entity.java:3745-3751).
	if ((bMovedVertically && Motion.bVerticalCollision) || Motion.bHorizontalCollision)
	{
		const FIntVector EffectPos = MCMotion_OnPos(W, Motion, Pos, 0.2f); // getOnPosLegacy (Entity.java:1073-1075, :790)
		const FMCPhysState& EffectState = FMCPhysicsData::Get().State(W.GetState(EffectPos.X, EffectPos.Y, EffectPos.Z)); // :791
		// :816: isSuppressingBounce (isShiftKeyDown, Entity.java:2785-2787) is false; getEntityBounciness
		// = BOUNCINESS attribute, default 0.0 (LivingEntity.java:2204-2206, Attributes.java:31).
		double Restitution = 0.0;
		FVector After = Delta; // :817-818 currentMovement
		if (bX) After.X = -Delta.X * Restitution; // :819-821
		if (bZ) After.Z = -Delta.Z * Restitution; // :822-825
		// :827 the bounced flag only drives bounceOn/gameEvent (:850-854), no movement effect.
		if (Motion.bVerticalCollision) // :828
		{
			if (Motion.bVerticalCollisionBelow) // :829-833
				// getBlockBounciness (:859-866): LivingEntity skips the x0.8 that non-living entities take (:861-863).
				Restitution = !(-Delta.Y <= GetEffectiveGravity()) && !EffectState.Has(MCPHYS_SUPPRESS_BOUNCE)
					? FMath::Max(Restitution, (double)EffectState.Bounce) : 0.0;
			double GravityCompensation = 0.0, EffectiveDrag = 1.0; // :835-845
			if (Restitution > 0.0)
			{
				const double Portion = Moved.Y / Delta.Y; // portionWithMovement (:838)
				GravityCompensation = Portion * GetEffectiveGravity(); // :839
				EffectiveDrag = 1.0 + ((double)ModFriction(0.98f, 1.0f) - 1.0) * Portion; // Mth.lerp(portion, 1.0, getAirDrag) (:840); LivingEntity.getAirDrag (:2488-2491) = ModFriction(0.98, 1.0)
			}
			After.Y = (GravityCompensation - Delta.Y) * EffectiveDrag * Restitution; // :847
		}
		Delta = After; // :856 setDeltaMovement
	}
	// Block speed factors (:803-804): Delta = Delta.multiply(blockSpeedFactor, 1.0, blockSpeedFactor).
	const float Factor = GetBlockSpeedFactor();
	Delta = FVector(Delta.X * (double)Factor, Delta.Y, Delta.Z * (double)Factor);
}

void FMCMountSim::MoveRelative(float InSpeed, const FVector& In)
{
	// Entity.moveRelative (:1788-1791) + getInputVector (:1793-1803), float sin/cos via the MC tables.
	const double L = In.SizeSquared();
	if (L < 1.0e-7) return; // :1794-1796 lengthSqr < 1.0E-7 -> Vec3.ZERO, delta untouched
	const FVector M = (L > 1.0 ? Norm(In) : In) * (double)InSpeed; // :1799 normalize when length > 1, scale by speed
	const float Sn = MSin(YRot * RAD), Cs = MCos(YRot * RAD); // :1800-1801 Mth.sin/cos(yRot * PI/180), float product
	Delta += FVector(M.X * Cs - M.Z * Sn, M.Y, M.Z * Cs + M.X * Sn); // :1802 addDeltaMovement(vec3)
}

// ---------------------------------------------------------------- on climbable

bool FMCMountSim::OnClimbable() const
{
	// AbstractHorse.onClimbable (:927-930) is false for horse and camel; HappyGhast.onClimbable
	// (:167-169) is false. Pig/strider use LivingEntity.onClimbable (:1744-1762).
	if (Kind == MCMount_Horse || Kind == MCMount_Camel || Kind == MCMount_HappyGhast) return false;
	const FMCPhysWorld& W = MountWorldView(); // no world parameter: connection view (MCEntityActor.cpp:308-316)
	const FIntVector P(IFloor(Pos.X), IFloor(Pos.Y), IFloor(Pos.Z)); // blockPosition (:1748)
	const FMCPhysState& S = FMCPhysicsData::Get().State(W.GetState(P.X, P.Y, P.Z)); // getInBlockState (:1749)
	// :1750-1751: isSpectator false; isFallFlying never true (mounts have no elytra component), so the
	// CAN_GLIDE_THROUGH branch (:1751) never applies. lastClimbablePos is not tracked in the sim.
	if (S.Has(MCPHYS_CLIMBABLE)) return true; // BlockTags.CLIMBABLE (:1752-1754)
	if (S.Special != MCSP_OPEN_TRAPDOOR) return false; // TrapDoorBlock + open (:1755-1757, :1764-1771)
	const FMCPhysState& Below = FMCPhysicsData::Get().State(W.GetState(P.X, P.Y - 1, P.Z)); // belowState (:1769)
	return Below.Special == MCSP_LADDER && Below.Facing == S.Facing; // :1770 ladder with the same facing
}

FVector FMCMountSim::HandleOnClimbable(const FVector& D)
{
	// LivingEntity.handleOnClimbable (:2694-2709).
	if (!OnClimbable()) return D;
	// :2696 resetFallDistance(): the sim tracks no fall distance for the mount.
	const double M = (double)0.15f; // :2697 max = 0.15F widened to double
	FVector R = D;
	R.X = FMath::Clamp(D.X, -M, M); // :2698 Math.clamp(delta.x, -0.15F, 0.15F)
	R.Z = FMath::Clamp(D.Z, -M, M); // :2699 Math.clamp(delta.z, -0.15F, 0.15F)
	R.Y = FMath::Max(D.Y, -M); // :2700 Math.max(delta.y, -0.15F)
	// :2701-2703 yd = 0.0 needs isSuppressingSlidingDownLadder (sneak) and instanceof Player; the mount
	// is not a Player and never sneaks, so this branch is dead.
	return R; // :2706
}

FVector FMCMountSim::HandleRelativeFrictionAndCalculateMovement(float BlockFriction, const FVector& In)
{
	// LivingEntity.handleRelativeFrictionAndCalculateMovement (:2667-2677). No FMCPhysWorld parameter:
	// move() reads the world through the connection view (MCEntityActor.cpp:308-316 pattern).
	MoveRelative(GetFrictionInfluencedSpeed(BlockFriction), In); // :2668
	Delta = HandleOnClimbable(Delta); // :2669 setDeltaMovement(handleOnClimbable(deltaMovement))
	Move(MountWorldView(), Delta); // :2670 move(MoverType.SELF, deltaMovement)
	FVector Movement = Delta; // :2671
	// :2672-2674: wasInPowderSnow is never set on the client mount and canEntityWalkOnPowderSnow is
	// false (mounts are not in POWDER_SNOW_WALKABLE_MOBS, EntityTypeTagsProvider.java:64-65, no boots),
	// so only the onClimbable branch applies; bJumping is false on the client mount (:252).
	if ((Motion.bHorizontalCollision || bJumping) && OnClimbable()) Movement = FVector(Movement.X, 0.2, Movement.Z);
	return Movement; // :2676
}

float FMCMountSim::GetFrictionInfluencedSpeed(float BlockFriction) const
{
	// LivingEntity.getFrictionInfluencedSpeed (:2711-2717), float arithmetic.
	if (bOnGround) return BlockFriction > 0.6f ? Speed * (0.21600002f / (BlockFriction * BlockFriction * BlockFriction)) : Speed;
	return GetFlyingSpeed(); // :2715
}

float FMCMountSim::GetFlyingSpeed() const
{
	// LivingEntity.getFlyingSpeed (:2719-2721): the controlling passenger is always the player in this
	// sim (MCMountSim.h:34-37), so speed * 0.1F; the 0.02F no-passenger branch never runs.
	return Speed * 0.1f;
}

// ---------------------------------------------------------------- travel

void FMCMountSim::Travel(const FMCPhysWorld& W, const FVector& In)
{
	FVector Input = In;
	// Camel.travel override (Camel.java:244-252): a sitting camel or one mid pose-transition, standing
	// on the ground, keeps only its vertical movement and zeroes the horizontal input.
	if (Kind == MCMount_Camel && RefuseToMove() && bOnGround) // :246; refuseToMove (:262-264)
	{
		Delta = FVector(Delta.X * 0.0, Delta.Y * 1.0, Delta.Z * 0.0); // :247 Delta.multiply(0.0, 1.0, 0.0)
		Input = FVector(Input.X * 0.0, Input.Y * 1.0, Input.Z * 0.0); // :248 input.multiply(0.0, 1.0, 0.0)
	}
	// HappyGhast.travel override (HappyGhast.java:171-175): always travelFlying at FLYING_SPEED * 5/3.
	if (Kind == MCMount_HappyGhast)
	{
		const float Spd = FlyingSpeedAttr * 5.0f / 3.0f; // :173 speed = getFlyingSpeed() * 5.0F / 3.0F
		TravelFlying(W, Input, Spd, Spd); // :174 travelFlying(input, speed, speed)
		return;
	}
	// LivingEntity.travel (:2430-2438).
	const FIntVector Feet(IFloor(Pos.X), IFloor(Pos.Y), IFloor(Pos.Z)); // level().getFluidState(blockPosition()) (:2431, :2445)
	const uint8 FeetFluid = FMCPhysicsData::Get().State(W.GetState(Feet.X, Feet.Y, Feet.Z)).Fluid;
	// shouldTravelInFluid (:2444-2446): isInLiquid (Entity.java:1650-1652, any tracker present) &&
	// isAffectedByFluids (LivingEntity.java:555-557, true, no mount override) && !canStandOnFluid(feet).
	// Strider.canStandOnFluid (Strider.java:192-195): stands on lava only; LivingEntity (:2415-2417) false.
	if ((Water.bPresent || Lava.bPresent) && !(Kind == MCMount_Strider && FeetFluid == 2)) TravelInFluid(W, Input); // :2431-2432
	else TravelInAir(W, Input); // :2433-2436: isFallFlying is false on the mounts (no elytra component)
}

void FMCMountSim::TravelInFluid(const FMCPhysWorld& W, const FVector& In)
{
	// LivingEntity.travelInFluid (:2493-2504).
	const bool bFalling = Delta.Y <= 0.0; // :2494 isFalling = deltaMovement.y <= 0.0
	const double OldY = Pos.Y; // :2495
	const double BaseGravity = GetEffectiveGravity(); // :2496
	if (Water.bPresent) TravelInWater(W, In, BaseGravity, bFalling, OldY); // :2497-2498 isInWater()
	else TravelInLava(W, In, BaseGravity, bFalling, OldY); // :2499-2501 travelInLava
	FloatInLiquidWhileRidden(); // :2503
}

void FMCMountSim::TravelInWater(const FMCPhysWorld& W, const FVector& In, double BaseGravity, bool bFalling, double OldY)
{
	// LivingEntity.travelInWater (:2506-2533).
	// :2507 isSprinting is false on the client mount; getWaterSlowDown (:2411-2413) = Fluids.WATER.getDrag()
	// = 0.8F (Fluids.java:20).
	float SlowDown = 0.8f, Spd = 0.02f; // :2508 speed = 0.02F
	// WATER_MOVEMENT_EFFICIENCY attribute default 0.0 (Attributes.java:108-110), no mount override:
	// :2509 waterWalker = 0.0F, halved off the ground (:2510-2512), the :2514-2517 walker branch never
	// runs, and :2519-2521 DOLPHINS_GRACE never applies (no effects synced to the client mount).
	float Walker = 0.0f;
	if (!bOnGround) Walker *= 0.5f;
	if (Walker > 0.0f) { SlowDown += (0.54600006f - SlowDown) * Walker; Spd += (Speed - Spd) * Walker; }
	MoveRelative(Spd, In); // :2523
	Move(W, Delta); // :2524 move(MoverType.SELF, deltaMovement)
	FVector Movement = Delta; // :2525
	if (Motion.bHorizontalCollision && OnClimbable()) Movement = FVector(Movement.X, 0.2, Movement.Z); // :2526-2528
	// :2530 movement.multiply(slowDown, Fluids.WATER.getDrag(), slowDown), then :2531 getFluidFallingAdjustedMovement.
	Delta = FluidFallingAdjusted(BaseGravity, bFalling, FVector(Movement.X * (double)SlowDown, Movement.Y * (double)0.8f, Movement.Z * (double)SlowDown));
	JumpOutOfFluid(W, OldY); // :2532
}

void FMCMountSim::TravelInLava(const FMCPhysWorld& W, const FVector& In, double BaseGravity, bool bFalling, double OldY)
{
	// LivingEntity.travelInLava (:2535-2551).
	MoveRelative(0.02f, In); // :2536
	Move(W, Delta); // :2537
	// :2538 isFluidDeepEnoughToSwim(FluidTags.LAVA) (:2568-2569): lava height > getFluidJumpThreshold().
	// Threshold 0.4: every mount eye height >= 0.4 (Entity.java:3823-3825). LAVA drag 0.5F (Fluids.java:37).
	if (Lava.Height > 0.4) Delta *= 0.5; // :2539 scale(Fluids.LAVA.getDrag())
	else
	{
		Delta = FVector(Delta.X * 0.5, Delta.Y * (double)0.8f, Delta.Z * 0.5); // :2541 multiply(0.5, 0.8F, 0.5)
		Delta = FluidFallingAdjusted(BaseGravity, bFalling, Delta); // :2542-2543
	}
	if (BaseGravity != 0.0) Delta.Y += -BaseGravity / 4.0; // :2546-2548 addDeltaMovement(0, -baseGravity/4, 0)
	JumpOutOfFluid(W, OldY); // :2550
}

void FMCMountSim::TravelInAir(const FMCPhysWorld& W, const FVector& In)
{
	// LivingEntity.travelInAir (:2459-2486).
	const FIntVector Below = MCMotion_OnPos(W, Motion, Pos, Motion.BelowOffset); // :2460 getBlockPosBelowThatAffectsMyMovement = getOnPos(0.500001F) (Entity.java:1077-1079)
	// :2461-2463: on-ground friction = block friction below * FRICTION_MODIFIER (default 1.0,
	// Attributes.java:52-54); computeModifiedFriction = ModFriction (MCPhysics.cpp:121). Off the ground: 1.0F.
	const float BlockFriction = bOnGround ? ModFriction(FMCPhysicsData::Get().State(W.GetState(Below.X, Below.Y, Below.Z)).Friction, 1.0f) : 1.0f;
	FVector Movement = HandleRelativeFrictionAndCalculateMovement(BlockFriction, In); // :2464
	double MovementY = Movement.Y; // :2465
	// :2466-2468 LEVITATION: no effects are synced to the client mount.
	// :2469-2470: the sim is client-side but the chunk under the mount is always loaded (hasChunkAt(posBelow)).
	if (W.IsChunkLoaded(Below.X >> 4, Below.Z >> 4)) MovementY -= GetEffectiveGravity();
	else MovementY = Pos.Y > W.MinY ? -0.1 : 0.0; // :2471-2474 below the world minimum
	// :2477 shouldDiscardFriction = the discardFriction field, default false (LivingEntity.java:664-666).
	const float AirDrag = ModFriction(0.91f, 1.0f); // :2480-2481 AIR_DRAG_MODIFIER default 1.0 (Attributes.java:10-12)
	const float Friction = BlockFriction * AirDrag; // :2482
	// :2483 omnidirectionalAirMover is false (Entity.java:876-878) -> vertical friction base 0.98F.
	Delta = FVector(Movement.X * (double)Friction, MovementY * (double)ModFriction(0.98f, 1.0f), Movement.Z * (double)Friction); // :2484
}

void FMCMountSim::TravelFlying(const FMCPhysWorld& W, const FVector& In, float FluidSpeed, float AirSpeed)
{
	// LivingEntity.travelFlying (:2452-2457).
	double Drag = 0.0;
	const bool bHasDrag = GetDrag(Drag); // :2453 fluidInteraction.getDrag()
	MoveRelative(bHasDrag ? FluidSpeed : AirSpeed, In); // :2454 moveRelative(drag present ? fluidSpeed : airSpeed, input)
	Move(W, Delta); // :2455 move(MoverType.SELF, deltaMovement)
	Delta *= bHasDrag ? Drag : (double)0.91f; // :2456 scale(fluidDrag.orElse(0.91F))
}

FVector FMCMountSim::FluidFallingAdjusted(double BaseGravity, bool bFalling, const FVector& M)
{
	// LivingEntity.getFluidFallingAdjustedMovement (:2679-2692). isSprinting is false on the client
	// mount (:2680), so baseGravity == 0.0 is the only early out.
	if (BaseGravity == 0.0) return M;
	// :2682-2686: double literals 0.005 / 0.003 / 16.0; baseGravity / 16.0 = gravity per tick squared.
	const double Y = bFalling && FMath::Abs(M.Y - 0.005) >= 0.003 && FMath::Abs(M.Y - BaseGravity / 16.0) < 0.003
		? -0.003 : M.Y - BaseGravity / 16.0;
	return FVector(M.X, Y, M.Z); // :2688
}

void FMCMountSim::JumpOutOfFluid(const FMCPhysWorld& W, double OldY)
{
	// LivingEntity.jumpOutOfFluid (:2553-2560). :2554: isJumping is false on the client mount (:252),
	// isSwimming is false (Entity.java:2809-2811 shared flag, never set here), hasControllingPassenger
	// = bHasPassenger (the sim's mount always carries the player).
	if (!bHasPassenger || !Motion.bHorizontalCollision) return;
	// :2556 isFree(x, y + 0.6 - getY() + oldY, z) (Entity.java:677-683): the moved box is free of block
	// collision and of any liquid.
	const FBox3d B = MountBox(Pos, Size).ShiftBy(FVector(Delta.X, Delta.Y + (double)0.6f - Pos.Y + OldY, Delta.Z));
	TArray<FMountCollider> C; MountCollect(W, Pos.Y, B, C);
	if (C.Num() > 0) return; // noCollision (:679)
	for (int32 X = IFloor(B.Min.X); X < FMath::CeilToInt32(B.Max.X); ++X)
	for (int32 Y = IFloor(B.Min.Y); Y < FMath::CeilToInt32(B.Max.Y); ++Y)
	for (int32 Z = IFloor(B.Min.Z); Z < FMath::CeilToInt32(B.Max.Z); ++Z)
		if (FMCPhysicsData::Get().State(W.GetState(X, Y, Z)).Fluid) return; // containsAnyLiquid (:682)
	Delta.Y = (double)0.3f; // :2557 setDeltaMovement(x, 0.3F, z)
}

void FMCMountSim::FloatInLiquidWhileRidden()
{
	// LivingEntity.floatInLiquidWhileRidden (:2562-2566). isVehicle = a passenger is present
	// (Entity.java:2761-2763) = bHasPassenger. CAN_FLOAT_WHILE_RIDDEN covers horse/donkey/mule/
	// zombie_horse/camel/camel_husk (EntityTypeTagsProvider.java:284-285); ENTITY_FLOATABLE is water
	// only (FluidTagsProvider.java:27); the jump threshold is 0.4 (Entity.java:3823-3825, every mount
	// eye height >= 0.4).
	if (bHasPassenger && (Kind == MCMount_Horse || Kind == MCMount_Camel) && Water.Height > 0.4)
		Delta.Y += (double)0.04f; // :2564 addDeltaMovement(0.0, 0.04F, 0.0)
}

double FMCMountSim::GetEffectiveGravity() const
{
	// LivingEntity.getEffectiveGravity (:2425-2428): hasEffect(SLOW_FALLING) is false on the client
	// mount (no effects are synced), so this is getGravity() = the GRAVITY attribute, default 0.08
	// (Attributes.java:55-57); no mount type overrides GRAVITY.
	return 0.08;
}

float FMCMountSim::GetBlockSpeedFactor() const
{
	// Entity.getBlockSpeedFactor (:1110-1118). LivingEntity's override (:509-512) lerps toward 1.0 with
	// MOVEMENT_EFFICIENCY (default 0.0) = identity, so this stands. Water/bubble columns keep their own
	// factor: the project marks water with Fluid == 1 (MCEntityMotion.cpp:152-154 convention).
	const FMCPhysWorld& W = MountWorldView(); // no world parameter: connection view (MCEntityActor.cpp:308-316)
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const FIntVector Here(IFloor(Pos.X), IFloor(Pos.Y), IFloor(Pos.Z)); // blockPosition (:1111)
	const FMCPhysState& SHere = D.State(W.GetState(Here.X, Here.Y, Here.Z));
	if (SHere.Fluid == 1) return SHere.SpeedFactor; // :1113 water or bubble column
	if (SHere.SpeedFactor != 1.0f) return SHere.SpeedFactor; // :1114
	const FIntVector Below = MCMotion_OnPos(W, Motion, Pos, Motion.BelowOffset); // getBlockPosBelowThatAffectsMyMovement (:1106, :1077-1079)
	return D.State(W.GetState(Below.X, Below.Y, Below.Z)).SpeedFactor; // :1116
}

float FMCMountSim::GetBlockJumpFactor() const
{
	// Entity.getBlockJumpFactor (:1104-1108). No world parameter: connection view (MCEntityActor.cpp:308-316).
	const FMCPhysWorld& W = MountWorldView();
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const FIntVector Here(IFloor(Pos.X), IFloor(Pos.Y), IFloor(Pos.Z)); // blockPosition (:1105)
	const float JumpHere = D.State(W.GetState(Here.X, Here.Y, Here.Z)).JumpFactor;
	const FIntVector Below = MCMotion_OnPos(W, Motion, Pos, Motion.BelowOffset); // getBlockPosBelowThatAffectsMyMovement (:1077-1079, :1106)
	return JumpHere == 1.0f ? D.State(W.GetState(Below.X, Below.Y, Below.Z)).JumpFactor : JumpHere; // :1107
}

float FMCMountSim::GetJumpPower(float Mult) const
{
	// LivingEntity.getJumpPower (:2380-2382): JUMP_STRENGTH attribute * multiplier * block jump factor
	// + jump boost power. JumpStrength holds the (synced) attribute (Start, MCMountSim.cpp); no
	// JUMP_BOOST effect on the client mount -> getJumpBoostPower() = 0.0F (:2384-2385).
	return JumpStrength * Mult * GetBlockJumpFactor() + 0.0f;
}

void FMCMountSim::SetSpeed(float S)
{
	// LivingEntity.setSpeed (:2727-2729) + Mob.setSpeed override (Mob.java:456-460): super.setSpeed then
	// setZza(speed) (Mob.java:444-446) - the mount's own zza input mirrors the speed.
	Speed = S; // :2728
	InputZza = S; // Mob.java:459
}

bool FMCMountSim::GetDrag(double& OutDrag) const
{
	// EntityFluidInteraction.getDrag (:260-273): the smallest drag over trackers with height > 0.0;
	// empty Optional = false. Water drag 0.8F (Fluids.java:20), lava drag 0.5F (Fluids.java:37).
	double Drag = TNumericLimits<double>::Max(); // Double.POSITIVE_INFINITY
	bool bFound = false;
	if (Water.bPresent && Water.Height > 0.0) { bFound = true; Drag = FMath::Min(Drag, (double)0.8f); } // :263-268 tracker.height > 0.0
	if (Lava.bPresent && Lava.Height > 0.0) { bFound = true; Drag = FMath::Min(Drag, (double)0.5f); }
	if (!bFound) return false; // :272 OptionalDouble.empty()
	OutDrag = Drag; // :273 OptionalDouble.of(maxDrag)
	return true;
}