#include "Entity/MCEntityMotion.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Player/MCActions.h"

// Entity.getOnPos(offset) (Entity.java:1085-1102), support position tracked by MCMotion_Move.
FIntVector MCMotion_OnPos(const FMCPhysWorld& World, const FMCEntityMotion& M, const FVector& Pos, float Offset)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	if (M.bHasSupport)
	{
		const FMCPhysState& Below = D.State(World.GetState(M.Support.X, M.Support.Y, M.Support.Z));
		if (!(Offset > 1.0E-5F)) return M.Support; // Entity.java:1088-1090
		// Entity.java:1093-1095: a fence/wall/fence gate below (within offset 0.5) keeps the support Y.
		if ((Offset <= 0.5f && Below.Has(MCPHYS_FENCE)) || Below.Has(MCPHYS_WALL) || Below.Has(MCPHYS_FENCE_GATE)) return M.Support;
		return FIntVector(M.Support.X, FMath::FloorToInt32(Pos.Y - Offset), M.Support.Z);
	}
	return FIntVector(FMath::FloorToInt32(Pos.X), FMath::FloorToInt32(Pos.Y - Offset), FMath::FloorToInt32(Pos.Z)); // Entity.java:1097-1100
}

// CollisionGetter.findSupportingBlock (CollisionGetter.java:146-161):
// nearest block with a collision shape in the slab under the feet; ties go to the lower position.
static void MCMotion_ScanSupport(const FMCPhysWorld& World, const FBox3d& B, const FVector& Center, bool& bFound, FIntVector& Best)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const int32 Y = FMath::FloorToInt32(B.Min.Y - 1.0E-6); // testArea slab [minY - 1e-6, minY] (Entity.java:706-707)
	bFound = false; Best = FIntVector::ZeroValue; double BestDist = TNumericLimits<double>::Max();
	for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
	for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
	{
		const FMCPhysState& S = D.State(World.GetState(X, Y, Z));
		const FMCVoxelShape& Sh = D.Shape(S.Collision); // BlockState.getCollisionShape (MCPhysics.cpp:210-228)
		if (Sh.IsEmpty()) continue;
		const int32 NY = Sh.C[1].Num() - 1;
		if (NY > 0 && !Sh.IsFull(0, NY - 1, 0)) continue; // shape must reach the block top to touch the slab
		const FVector C(X + 0.5, Y + 0.5, Z + 0.5);
		const double Dist = FVector::DistSquared(C, Center); // pos.distToCenterSqr(source.position()) (CollisionGetter.java:153)
		// Tie: mainSupport.compareTo(pos) < 0 keeps the lexicographically smaller position (:154).
		if (Dist < BestDist || (Dist == BestDist && (!bFound || Best.X > X || (Best.X == X && (Best.Y > Y || (Best.Y == Y && Best.Z > Z))))))
		{ bFound = true; BestDist = Dist; Best = FIntVector(X, Y, Z); }
	}
}

// checkSupportingBlock (Entity.java:704-724); Move = collide result, shifts the re-scan slab (:711-715).
static void MCMotion_CheckSupport(const FMCPhysWorld& World, const FBox3d& B, const FVector& Center, bool bOnGround, const FVector& Move, FMCEntityMotion& M)
{
	if (!bOnGround) { M.bOnGroundNoBlocks = false; M.bHasSupport = false; return; } // Entity.java:718-723
	bool bFound = false; FIntVector Best = FIntVector::ZeroValue;
	MCMotion_ScanSupport(World, B, Center, bFound, Best);
	if (!bFound && !M.bOnGroundNoBlocks) // :709-715: nothing under the feet -> re-scan the slab shifted back by the movement
	{
		const FVector Back(-Move.X, 0.0, -Move.Z); // testArea.move(-movement.x, 0.0, -movement.z) (:712)
		const FBox3d Shifted(B.Min + Back, B.Max + Back);
		MCMotion_ScanSupport(World, Shifted, Center, bFound, Best);
	}
	M.bHasSupport = bFound; M.Support = Best; // mainSupportingBlockPos = supportingBlock, may be empty (:710, :714)
	M.bOnGroundNoBlocks = !bFound; // onGroundNoBlocks = supportingBlock.isEmpty() (:717)
}

// EntityFluidInteraction.update (EntityFluidInteraction.java:28-98). Trackers reset each call (:29).
void MCMotion_FluidsInBox(const FMCPhysWorld& World, const FBox3d& B, double FeetY, const FVector& Eye, FMCMotionFluid& Water, FMCMotionFluid& Lava)
{
	Water = FMCMotionFluid(); Lava = FMCMotionFluid(); const FMCPhysicsData& D = FMCPhysicsData::Get();
	const int32 EyeX = FMath::FloorToInt32(Eye.X), EyeZ = FMath::FloorToInt32(Eye.Z); // entity.getBlockX/Z (:46-48)
	for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
	for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y <= FMath::CeilToInt32(B.Max.Y) - 1; ++Y)
	for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
	{
		const FMCPhysState& S = D.State(World.GetState(X, Y, Z));
		if (!S.Fluid) continue;
		FMCMotionFluid& T = S.Fluid == 1 ? Water : Lava; // FluidTags.WATER / FluidTags.LAVA
		// FlowingFluid.getHeight as ported in MCPhysics.cpp:320-323: same fluid above -> full, else amount/9.
		const bool bSameAbove = D.State(World.GetState(X, Y + 1, Z)).Fluid == S.Fluid;
		const double H = bSameAbove ? 1.0 : (double)S.Amount / 9.0;
		const double Top = Y + H; // fluidBottom = Y, fluidTop = bottom + height (EntityFluidInteraction.java:61-62)
		if (Top < B.Min.Y) continue; // :63
		T.SurfaceY = Top; // tracker.pos (:72)
		if (X == EyeX && Z == EyeZ && Eye.Y >= Y) // :74
		{
			// getHeightForCamera: a source under a roof counts as full (MCPhysics.cpp:377-379 convention).
			const double TopCam = Y + (S.Amount == 8 && !S.Falling && S.Sturdy(0) ? 1.0 : H);
			if (Eye.Y <= TopCam) T.bEyesInside = true; // :75-78
		}
		T.Height = FMath::Max(Top - FeetY, T.Height); // :81 tracker.height = max(fluidTop - entityY, height)
	}
	Water.bPresent = Water.Height > 0.0; Lava.bPresent = Lava.Height > 0.0; // isInFluid (:189-197)
}

void MCMotion_UpdateFluids(const FMCPhysWorld& World, const FVector& Pos, float Width, float Height, FMCMotionFluid& Water, FMCMotionFluid& Lava, float EyeHeight)
{
	const FVector Half((double)Width * 0.5, 0.0, (double)Width * 0.5), M(0.001); // entity.getFluidInteractionBox
	MCMotion_FluidsInBox(World, FBox3d(Pos - Half + M, Pos + FVector(Half.X, (double)Height, Half.Z) - M), Pos.Y, Pos + FVector(0.0, EyeHeight, 0.0), Water, Lava);
}

// Entity.move (Entity.java:730-807) for MoverType.SELF on a client non-player entity.
void MCMotion_Move(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, FVector2f Size)
{
	const FVector Half((double)Size.X * 0.5, 0.0, (double)Size.X * 0.5);
	const FBox3d B(E.Pos - Half, E.Pos + FVector(Half.X, (double)Size.Y, Half.Z)); // box stands on Pos
	const FVector Delta = E.Delta;
	const FVector Move = FMCPlayerPhysics::CollideBox(World, B, Delta); // Entity.collide (:762), no step-up
	// stuckSpeedMultiplier and maybeBackOffFromEdge are identity for these entities (:752-761, :1120-1122).
	if (Move.SizeSquared() > 1.0E-7 || Delta.SizeSquared() - Move.SizeSquared() < 1.0E-7) // :763-770
	{
		E.MoveOnPath(Move);
	}
	const bool bXCollision = FMath::Abs(Delta.X - Move.X) >= 1.0E-7; // !Mth.equal(delta.x, movement.x) (:774)
	const bool bZCollision = FMath::Abs(Delta.Z - Move.Z) >= 1.0E-7; // :775
	M.bHorizontalCollision = bXCollision || bZCollision; // :776
	const bool bMovedVertically = FMath::Abs(Delta.Y) > 0.0; // :777
	if (bMovedVertically) // :778; isLocalInstanceAuthoritative() is false on the client for these entities (:3722-3728)
	{
		M.bVerticalCollision = Delta.Y != Move.Y; // :779
		M.bVerticalCollisionBelow = M.bVerticalCollision && Delta.Y < 0.0; // :780
		E.bOnGround = M.bVerticalCollisionBelow; // setOnGroundWithMovement (:694-698)
		const FBox3d BAfter(E.Pos - Half, E.Pos + FVector(Half.X, (double)Size.Y, Half.Z)); // checkSupportingBlock runs after setPos (:768, :781)
		MCMotion_CheckSupport(World, BAfter, E.Pos, E.bOnGround, Move, M); // (:704-724), distToCenterSqr uses the feet position
	}
	// restituteMovementAfterCollisions (:792-794): canSimulateMovement is true (MoveSimulationType.SERVER_AND_CLIENT).
	if ((bMovedVertically && M.bVerticalCollision) || M.bHorizontalCollision)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const FIntVector EffectPos = MCMotion_OnPos(World, M, E.Pos, 0.2f); // getOnPosLegacy (Entity.java:1073-1075, :790)
		const FMCPhysState& EffectState = D.State(World.GetState(EffectPos.X, EffectPos.Y, EffectPos.Z)); // :791
		double Restitution = 0.0; // getEntityBounciness (:868-870), 0.0 for non-living entities
		FVector After = E.Delta; // currentMovement (:816-818)
		if (bXCollision) After.X = -E.Delta.X * Restitution; // :819-821
		if (bZCollision) After.Z = -E.Delta.Z * Restitution; // :822-825
		// :827 bounced flag only drives bounceOn/gameEvent (:850-854), no movement effect.
		if (M.bVerticalCollision)
		{
			if (M.bVerticalCollisionBelow)
			{
				// :829-833: block bounciness x0.8 for non-living (getBlockBounciness :859-866), only when falling faster than gravity.
				Restitution = !(-E.Delta.Y <= M.Gravity) && !EffectState.Has(MCPHYS_SUPPRESS_BOUNCE)
					? FMath::Max(Restitution, (double)(EffectState.Bounce * 0.8f)) : 0.0; // getBlockBounciness: float *= 0.8F for non-living (:859-866)
			}
			double GravityCompensation = 0.0, EffectiveDrag = 1.0; // :835-845
			if (Restitution > 0.0)
			{
				const double Portion = Move.Y / E.Delta.Y; // portionWithMovement (:838)
				GravityCompensation = Portion * M.Gravity; // :839
				EffectiveDrag = 1.0 + ((double)0.98f - 1.0) * Portion; // Mth.lerp(portion, 1.0, getAirDrag) (:840), Entity.getAirDrag 0.98F (:1570-1572)
			}
			After.Y = (GravityCompensation - E.Delta.Y) * EffectiveDrag * Restitution; // :847
		}
		E.Delta = After; // setDeltaMovement (:856)
	}
	// Block speed factors (Entity.java:803-804, getBlockSpeedFactor :1110-1118).
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const FIntVector BlockPos(FMath::FloorToInt32(E.Pos.X), FMath::FloorToInt32(E.Pos.Y), FMath::FloorToInt32(E.Pos.Z));
	const FMCPhysState& Here = D.State(World.GetState(BlockPos.X, BlockPos.Y, BlockPos.Z));
	const FIntVector BelowPos = MCMotion_OnPos(World, M, E.Pos, M.BelowOffset); // getBlockPosBelowThatAffectsMyMovement (:1077-1079)
	const FMCPhysState& BelowState = D.State(World.GetState(BelowPos.X, BelowPos.Y, BelowPos.Z));
	// :1112-1117: water/bubble column (Fluid 1) keeps its own factor, otherwise 1.0 falls back to the block below.
	float Factor = Here.SpeedFactor;
	if (Here.Fluid != 1 && Here.SpeedFactor == 1.0f) Factor = BelowState.SpeedFactor;
	E.Delta = FVector(E.Delta.X * (double)Factor, E.Delta.Y, E.Delta.Z * (double)Factor); // multiply(blockSpeedFactor, 1.0, blockSpeedFactor) (:804)
}

namespace
{
	// ItemEntity.setFluidMovement (ItemEntity.java:199-202): 0.06F compares as float widened to double.
	void MCMotion_FluidMovement(FVector& D, double Mult)
	{
		D.X *= Mult;
		D.Y += D.Y < (double)0.06f ? (double)5.0E-4f : 0.0; // ItemEntity.java:201, float constants widened to double
		D.Z *= Mult;
	}

	// ExperienceOrb tick :110: colliding = !level.noCollision(getBoundingBox()) — any block collision shape in the box.
	bool MCMotion_Colliding(const FMCPhysWorld& World, const FBox3d& B)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
		for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y <= FMath::CeilToInt32(B.Max.Y) - 1; ++Y)
		for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
		{
			if (!D.Shape(D.State(World.GetState(X, Y, Z)).Collision).IsEmpty()) return true;
		}
		return false;
	}
}

bool MCEntityMotion_Handles(const FString& Type)
{
	return Type == TEXT("item") || Type == TEXT("tnt") || Type == TEXT("falling_block") || Type == TEXT("experience_orb") || Type == TEXT("strider");
}

// One 20 Hz client tick of the entity as it runs when level.isClientSide().
void MCEntityMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World,
	TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, const FVector* PlayerEye)
{
	M.TickCount++; // commonTick (Entity.java:530)
	const FVector2f Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + E.TypeName); // MCActions.h:25, width/height
	(void)NextDouble; (void)NextGaussian; // no random motion in these client ticks uses entity.random

	if (E.TypeName == TEXT("item"))
	{
		// ItemEntity.tick (ItemEntity.java:112-184), client side.
		M.BelowOffset = 0.999999f; // getBlockPosBelowThatAffectsMyMovement = getOnPos(0.999999F) (:187-189)
		M.Gravity = 0.04; // getDefaultGravity (:107-109)
		FMCMotionFluid Water, Lava;
		MCMotion_UpdateFluids(World, E.Pos, Size.X, Size.Y, Water, Lava); // super.tick -> baseTick updateFluidInteraction (Entity.java:554)
		if (Water.bPresent && Water.Height > (double)0.1f) MCMotion_FluidMovement(E.Delta, (double)0.99f); // isInWater && getFluidHeight > 0.1F (:125-126), setUnderwaterMovement(0.99F) (:191-193)
		else if (Lava.bPresent && Lava.Height > (double)0.1f) MCMotion_FluidMovement(E.Delta, (double)0.95f); // isInLava (:127-128), setUnderLavaMovement(0.95F) (:195-197)
		else E.Delta.Y -= M.Gravity; // applyGravity (:130, Entity.java:1563-1568)
		// noPhysics = false on the client (:133-134), so move() always collides.
		const double HDSqr = E.Delta.X * E.Delta.X + E.Delta.Z * E.Delta.Z; // horizontalDistanceSqr (:142)
		if (E.bOnGround && !(HDSqr > (double)1.0E-5f) && (M.TickCount + E.Eid) % 4 != 0) // :142, 1.0E-5F widened
		{
			// :142-143 applyEffectsFromBlocksForLastMovements: no movement change; onGround and flags stay from the last move.
		}
		else
		{
			MCMotion_Move(E, M, World, Size); // move(MoverType.SELF, delta) (:145)
			float AirDrag = 0.98f; // getAirDrag (Entity.java:1570-1572)
			float GroundFriction = AirDrag; // :147-148
			if (E.bOnGround)
			{
				const FIntVector P = MCMotion_OnPos(World, M, E.Pos, 0.999999f); // :149-151
				GroundFriction *= FMCPhysicsData::Get().State(World.GetState(P.X, P.Y, P.Z)).Friction;
			}
			E.Delta = FVector(E.Delta.X * GroundFriction, E.Delta.Y * AirDrag, E.Delta.Z * GroundFriction); // multiply(groundFriction, airDrag, groundFriction) (:153)
			if (E.bOnGround && E.Delta.Y < 0.0) E.Delta.Y *= -0.5; // multiply(1.0, -0.5, 1.0) when moving down (:154-159)
		}
		// age++ / merge / lifetime (:162-182): server-side or visual only, no movement effect.
		return;
	}

	if (E.TypeName == TEXT("tnt"))
	{
		// PrimedTnt.tick (PrimedTnt.java:99-124); no super.tick(), so no fluid update affects motion.
		M.BelowOffset = 0.500001f; // Entity default getBlockPosBelowThatAffectsMyMovement (Entity.java:1077-1079)
		M.Gravity = 0.04; // getDefaultGravity (PrimedTnt.java:94-96)
		E.Delta.Y -= M.Gravity; // applyGravity (:101)
		MCMotion_Move(E, M, World, Size); // move(MoverType.SELF, delta) (:102)
		// applyEffectsFromBlocks (:103): client accumulates no fall distance (Entity.java:976).
		E.Delta = FVector(E.Delta.X * (double)0.98f, E.Delta.Y * (double)0.98f, E.Delta.Z * (double)0.98f); // scale(getAirDrag) (:104, Entity.java:1570-1572)
		if (E.bOnGround) E.Delta = FVector(E.Delta.X * 0.7, E.Delta.Y * -0.5, E.Delta.Z * 0.7); // multiply(0.7, -0.5, 0.7), double literals (:105-107)
		// fuse countdown (:109-121): server-synced counter, no client movement effect; smoke particle is another card.
		return;
	}

	if (E.TypeName == TEXT("falling_block"))
	{
		// FallingBlockEntity.tick (FallingBlockEntity.java:146-238), client side.
		M.BelowOffset = 0.500001f; // Entity default (Entity.java:1077-1079)
		M.Gravity = 0.04; // getDefaultGravity (:141-143)
		E.Delta.Y -= M.Gravity; // applyGravity (:152)
		MCMotion_Move(E, M, World, Size); // move(MoverType.SELF, delta) (:153)
		// applyEffectsFromBlocks (:154) and handlePortal (:155): no client movement effect.
		// Landing, block replacement and the 0.7/-0.5/0.7 bounce (:156-234) are server-only (level() instanceof ServerLevel).
		E.Delta = FVector(E.Delta.X * (double)0.98f, E.Delta.Y * (double)0.98f, E.Delta.Z * (double)0.98f); // scale(getAirDrag) (:236, Entity.java:1570-1572)
		// time++ (:151): despawn timers only.
		return;
	}

	if (E.TypeName == TEXT("strider"))
	{
		// Strider.tick (Strider.java:312-331), client side. The tempt/panic sounds (:313-317) and the
		// suffocating recompute (:319-327; the project keeps the server-synced flag, MCMobStateC.cpp:83)
		// have no movement effect here. super.tick(): Entity.baseTick updates the fluid trackers first
		// (Entity.java:554), then LivingEntity.aiStep (LivingEntity.java:3028-3120; Mob.aiStep :472-496
		// adds only burnUndead visuals and server-only loot pickup):
		// - getMoveSimulationType() is AUTHORITATIVE_SIDE (Entity.java:3741-3743) and a client strider is
		//   not the local instance (:3722-3729: the controlling-passenger chain bottoms out at the rider),
		//   so canSimulateMovement() is false (:3745-3751).
		// - :3033-3035: !isInterpolating (a walking client mob has no active interpolation) -> delta *= 0.98.
		// - applyInput (:3069) and the server-only serverAiStep (:3074-3078) leave xxa/zzza at 0, and travel
		//   never runs for a free strider (:3108-3110 needs canSimulateMovement). A remote-ridden strider
		//   with a controlling passenger would only zero the delta through travelRidden (:2631-2639,
		//   canSimulateMovement false); the own player's mount is simulated by MCOwnRide/FMCMountSim
		//   (MCOwnRide.cpp:116-126), which overwrites the delta anyway.
		FMCMotionFluid Water, Lava;
		MCMotion_UpdateFluids(World, E.Pos, Size.X, Size.Y, Water, Lava); // the eye-in-fluid flag is unused here
		if (!E.IsInterpolating()) E.Delta = E.Delta * (double)0.98f; // :3034 scale(0.98), the float widens to double
		// :3043-3066: non-player delta thresholding, |axis| < 0.003 -> 0 (double compares widen the literal).
		if (FMath::Abs(E.Delta.X) < 0.003) E.Delta.X = 0.0;
		if (FMath::Abs(E.Delta.Z) < 0.003) E.Delta.Z = 0.0;
		if (FMath::Abs(E.Delta.Y) < 0.003) E.Delta.Y = 0.0;
		// floatStrider (Strider.java:342-352), after super.tick(): a strider in lava stands on top of the
		// lava column or bobs in it.
		if (Lava.bPresent) // isInLava (Entity.java:1674-1676): the lava tracker is present
		{
			const FIntVector BlockPos(FMath::FloorToInt32(E.Pos.X), FMath::FloorToInt32(E.Pos.Y), FMath::FloorToInt32(E.Pos.Z));
			// EntityCollisionContext.isAbove (EntityCollisionContext.java:76-78): entityBottom (= getY(), :43)
			// > pos.Y + shape.max(Y) - 1e-5; getLiquidCollisionShape = Block.column(16, 0, 8) (Strider.java:355-357)
			// -> max Y = 8/16 = 0.5.
			const bool bAbove = E.Pos.Y > (double)BlockPos.Y + 0.5 - 1.0E-5;
			// :346: the fluid state above the block position is not lava.
			const bool bNoLavaAbove = FMCPhysicsData::Get().State(World.GetState(BlockPos.X, BlockPos.Y + 1, BlockPos.Z)).Fluid != 2;
			if (bAbove && bNoLavaAbove)
			{
				E.bOnGround = true; // :347 setOnGround(true)
				const FVector Half((double)Size.X * 0.5, 0.0, (double)Size.X * 0.5);
				const FBox3d B(E.Pos - Half, E.Pos + FVector(Half.X, (double)Size.Y, Half.Z));
				// setOnGround -> checkSupportingBlock(true, null) (Entity.java:685-688, :704-724); the null
				// movement skips the shifted re-scan, a zero shift scans the same slab.
				MCMotion_CheckSupport(World, B, E.Pos, true, FVector::ZeroVector, M);
			}
			else E.Delta = E.Delta * 0.5 + FVector(0.0, 0.05, 0.0); // :349 scale(0.5).add(0.0, 0.05, 0.0)
		}
		return;
	}

	// ExperienceOrb.tick (ExperienceOrb.java:105-157).
	M.BelowOffset = 0.999999f; // getBlockPosBelowThatAffectsMyMovement = getOnPos(0.999999F) (:190-192)
	M.Gravity = 0.03; // getDefaultGravity (:100-102)
	if (M.bFirstTick) { M.bFirstTick = false; return; } // firstTick && isClientSide skips the whole body (:106-108)
	FMCMotionFluid Water, Lava;
	MCMotion_UpdateFluids(World, E.Pos, Size.X, Size.Y, Water, Lava); // super.tick -> baseTick updateFluidInteraction (Entity.java:554)
	const FVector Half((double)Size.X * 0.5, 0.0, (double)Size.X * 0.5);
	const bool bColliding = MCMotion_Colliding(World, FBox3d(E.Pos - Half, E.Pos + FVector(Half.X, (double)Size.Y, Half.Z))); // :110
	if (Water.bEyesInside) // isEyeInFluid(FluidTags.WATER) (:111-112)
	{
		// setUnderwaterMovement (:244-247)
		E.Delta.X *= (double)0.99f;
		E.Delta.Y = FMath::Min(E.Delta.Y + (double)5.0E-4f, (double)0.06f); // Math.min(movement.y + 5.0E-4F, 0.06F) (:246)
		E.Delta.Z *= (double)0.99f;
	}
	else if (!bColliding) E.Delta.Y -= M.Gravity; // applyGravity (:113-115)
	// Lava: getFluidState(blockPosition).is(FluidTags.LAVA) (:117-125), jitter from synchronizedRandom (seed 0).
	const FIntVector BlockPos(FMath::FloorToInt32(E.Pos.X), FMath::FloorToInt32(E.Pos.Y), FMath::FloorToInt32(E.Pos.Z));
	if (FMCPhysicsData::Get().State(World.GetState(BlockPos.X, BlockPos.Y, BlockPos.Z)).Fluid == 2)
	{
		E.Delta.X = (double)((M.OrbRandom.GetFraction() - M.OrbRandom.GetFraction()) * 0.2f); // (:119-123), float arithmetic
		E.Delta.Y = (double)0.2f; // 0.2F float literal widened to double
		E.Delta.Z = (double)((M.OrbRandom.GetFraction() - M.OrbRandom.GetFraction()) * 0.2f);
	}
	// followNearbyPlayer (:131, :165-187). PlayerEye = nearest player eye position within 8 blocks, nullptr = none.
	if (PlayerEye)
	{
		const FVector Feet = *PlayerEye - FVector(0.0, 1.62, 0.0); // player feet from the eye position
		if (FVector::DistSquared(E.Pos, Feet) <= 64.0) // distanceToSqr > 64.0 re-scans (:166); a passed-in player is the nearest
		{
			// delta (:178-182): playerY + getEyeHeight()/2 = EyeY - 1.62 + 0.81.
			const FVector D(PlayerEye->X - E.Pos.X, PlayerEye->Y - 0.81 - E.Pos.Y, PlayerEye->Z - E.Pos.Z);
			const double Power = 1.0 - FMath::Sqrt(D.SizeSquared()) / 8.0; // lengthSqr, power (:183-184)
			E.Delta = E.Delta + D.GetSafeNormal() * (Power * Power * 0.1); // addDeltaMovement(delta.normalize().scale(...)) (:185)
		}
	}
	// scanForMerges (:127-129) and moveTowardsClosestSpace (:132-138) are server-only.
	const double FallSpeed = E.Delta.Y; // :140
	MCMotion_Move(E, M, World, Size); // move(MoverType.SELF, delta) (:141)
	// applyEffectsFromBlocks (:142): client accumulates no fall distance (Entity.java:976).
	float Friction = 0.98f; // getAirDrag override (ExperienceOrb.java:161-163)
	if (E.bOnGround)
	{
		const FIntVector P = MCMotion_OnPos(World, M, E.Pos, 0.999999f); // :144-146
		Friction *= FMCPhysicsData::Get().State(World.GetState(P.X, P.Y, P.Z)).Friction;
	}
	E.Delta = FVector(E.Delta.X * (double)Friction, E.Delta.Y * (double)Friction, E.Delta.Z * (double)Friction); // scale(friction) (:148)
	if (M.bVerticalCollisionBelow && FallSpeed < -M.Gravity) // :149-151
	{
		E.Delta.Y = -FallSpeed * 0.4;
	}
	// age++ / discard (:153-156): despawn is server-driven, no movement effect.
}