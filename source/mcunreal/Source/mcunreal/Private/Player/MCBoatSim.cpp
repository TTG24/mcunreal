#include "Player/MCBoatSim.h"
#include "Entity/MCEntityMotion.h"   // MCMotion_OnPos (Entity.getOnPos)
#include "Entity/MCModelRuntime.h"   // mcm::Mth / mcm::Math
#include "World/MCBlockRegistry.h"   // GMCBlockRegistry for the LilyPadBlock exclusion (AbstractBoat.java:469)
#include "Sound/MCSoundManager.h"    // paddle sounds (AbstractBoat.java:253-263)

namespace
{
	// Shapes.joinIsNotEmpty(shape.move(pos), boatShape, BooleanOp.AND) (AbstractBoat.java:470): any occupied
	// shape cell strictly intersects the box. Grid coords are 0..1 per block; bit order (X*NY+Y)*NZ+Z (MCPhysics.h:19).
	bool BoatShapeOverlaps(const FMCVoxelShape& Sh, int32 X, int32 Y, int32 Z, const FBox3d& B)
	{
		const int32 NX = Sh.C[0].Num() - 1, NY = Sh.C[1].Num() - 1, NZ = Sh.C[2].Num() - 1;
		for (int32 I = 0; I < NX * NY * NZ; ++I)
		{
			if (!((Sh.Bits[I >> 3] >> (I & 7)) & 1)) continue;
			const int32 CX = I / (NY * NZ), CY = (I / NZ) % NY, CZ = I % NZ;
			const double X0 = X + Sh.C[0][CX], X1 = X + Sh.C[0][CX + 1];
			const double Y0 = Y + Sh.C[1][CY], Y1 = Y + Sh.C[1][CY + 1];
			const double Z0 = Z + Sh.C[2][CZ], Z1 = Z + Sh.C[2][CZ + 1];
			if (X0 < B.Max.X && B.Min.X < X1 && Y0 < B.Max.Y && B.Min.Y < Y1 && Z0 < B.Max.Z && B.Min.Z < Z1) return true;
		}
		return false;
	}

	// CollisionGetter.noCollision blocks-only part (CollisionGetter.java:47-57) for floatBoat (AbstractBoat.java:555):
	// no block collision shape intersects the box.
	bool BoatHasBlockCollision(const FMCPhysWorld& W, const FBox3d& B)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
		for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y <= FMath::CeilToInt32(B.Max.Y) - 1; ++Y)
		for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
		{
			const FMCVoxelShape& Sh = D.Shape(D.State(W.GetState(X, Y, Z)).Collision);
			if (!Sh.IsEmpty() && BoatShapeOverlaps(Sh, X, Y, Z, B)) return true;
		}
		return false;
	}

	// CollisionGetter.findSupportingBlock (CollisionGetter.java:146-161), duplicated from MCEntityMotion.cpp:22-41:
	// nearest block with a collision shape in the slab under the feet; ties go to the lower position.
	void BoatScanSupport(const FMCPhysWorld& W, const FBox3d& B, const FVector& Center, bool& bFound, FIntVector& Best)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const int32 Y = FMath::FloorToInt32(B.Min.Y - 1.0E-6); // testArea slab [minY - 1e-6, minY] (Entity.java:706-707)
		bFound = false; Best = FIntVector::ZeroValue; double BestDist = TNumericLimits<double>::Max();
		for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
		for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
		{
			const FMCPhysState& S = D.State(W.GetState(X, Y, Z));
			const FMCVoxelShape& Sh = D.Shape(S.Collision);
			if (Sh.IsEmpty()) continue;
			const int32 NY = Sh.C[1].Num() - 1;
			if (NY > 0 && !Sh.IsFull(0, NY - 1, 0)) continue; // shape must reach the block top to touch the slab
			const FVector C(X + 0.5, Y + 0.5, Z + 0.5);
			const double Dist = FVector::DistSquared(C, Center); // pos.distToCenterSqr (CollisionGetter.java:153)
			if (Dist < BestDist || (Dist == BestDist && (!bFound || Best.X > X || (Best.X == X && (Best.Y > Y || (Best.Y == Y && Best.Z > Z))))))
			{ bFound = true; BestDist = Dist; Best = FIntVector(X, Y, Z); } // tie: compareTo < 0 keeps the smaller position (:154)
		}
	}

	// checkSupportingBlock (Entity.java:704-724), duplicated from MCEntityMotion.cpp:44-57.
	void BoatCheckSupport(const FMCPhysWorld& W, const FBox3d& B, const FVector& Center, bool bOnGround, const FVector& Move,
		bool& bHasSupport, bool& bOnGroundNoBlocks, FIntVector& Support)
	{
		if (!bOnGround) { bOnGroundNoBlocks = false; bHasSupport = false; return; } // Entity.java:718-723
		bool bFound = false; FIntVector Best = FIntVector::ZeroValue;
		BoatScanSupport(W, B, Center, bFound, Best);
		if (!bFound && !bOnGroundNoBlocks) // :709-715: nothing under the feet -> re-scan the slab shifted back by the movement
		{
			const FVector Back(-Move.X, 0.0, -Move.Z); // testArea.move(-movement.x, 0.0, -movement.z) (:712)
			const FBox3d Shifted(B.Min + Back, B.Max + Back);
			BoatScanSupport(W, Shifted, Center, bFound, Best);
		}
		bHasSupport = bFound; Support = Best; // mainSupportingBlockPos, may be empty (:710, :714)
		bOnGroundNoBlocks = !bFound; // onGroundNoBlocks = supportingBlock.isEmpty() (:717)
	}

	// FlowingFluid.getHeight (FlowingFluid.java:470-477), same convention as MCEntityMotion.cpp:76-78:
	// same fluid above -> 1.0, else amount/9. Water only (Fluid 1).
	float BoatWaterHeight(const FMCPhysWorld& W, int32 X, int32 Y, int32 Z)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const FMCPhysState& S = D.State(W.GetState(X, Y, Z));
		if (S.Fluid != 1) return 0.0F; // :429/:500/:529 fluidState.is(FluidTags.WATER)
		return D.State(W.GetState(X, Y + 1, Z)).Fluid == 1 ? 1.0F : (float)S.Amount / 9.0F; // hasSameAbove : getOwnHeight
	}
}

// getBoundingBox: the boat box stands on Pos, 1.375 wide x 0.5625 high (EntityTypes.java:152-154 boats,
// :191-195 bamboo chest raft, :199-201 bamboo raft, :209-211 rafts; AbstractChestBoat/Raft change nothing).
FBox3d FMCBoatSim::Box() const
{
	return FBox3d(FVector(Pos.X - 0.6875, Pos.Y, Pos.Z - 0.6875), FVector(Pos.X + 0.6875, Pos.Y + 0.5625, Pos.Z + 0.6875));
}

// Entity.getY(progress) (Entity.java:3921-3923) = position.y + bbHeight * progress; used as getY(1.0) at :553.
double FMCBoatSim::GetY(float Progress) const
{
	return Pos.Y + 0.5625 * (double)Progress;
}

// setInitialPos (AbstractBoat.java:90-95): setPos + xo/yo/zo. Type is unused: AbstractChestBoat.java and
// Raft.java override no physics. Everything else gets a fresh state like a newly spawned boat.
void FMCBoatSim::Start(const FString& Type, const FVector& NewPos, float NewYRot)
{
	Pos = PrevPos = NewPos; // :91 setPos(x, y, z)
	YRot = PrevYRot = NewYRot;
	Delta = FVector::ZeroVector;
	DeltaRotation = 0.0F;
	bPaddleLeft = bPaddleRight = false; // defineSynchedData :105-106
	Status = OldStatus = EMCBoatStatus::None; // :73-74 start null
	WaterLevel = 0.0;
	LandFriction = 0.0F;
	OutOfControlTicks = 0.0F;
	LastYd = 0.0;
	TickCount = 0;
	PaddlePositions[0] = PaddlePositions[1] = 0.0F;
	BubbleTime = 0; // defineSynchedData :107
	BubbleMultiplier = BubbleAngle = BubbleAngleO = 0.0F;
	HurtTime = 0;
	Damage = 0.0F;
	bOnGround = bHorizontalCollision = bVerticalCollision = bVerticalCollisionBelow = false;
	bHasSupport = bOnGroundNoBlocks = false;
	Support = FIntVector::ZeroValue;
}

// getStatus (AbstractBoat.java:393-409).
EMCBoatStatus FMCBoatSim::GetStatus(const FMCPhysWorld& W)
{
	const int8 Water = IsUnderwater(W); // :394 isUnderwater(), @Nullable
	if (Water >= 0)
	{
		WaterLevel = Box().Max.Y; // :396 waterLevel = getBoundingBox().maxY
		return (EMCBoatStatus)Water;
	}
	if (CheckInWater(W)) return EMCBoatStatus::InWater; // :398-399 checkInWater()
	const float Friction = GetGroundFriction(W); // :401 getGroundFriction()
	if (Friction > 0.0F) // :402; the 0/0 NaN of :480 is not > 0, so an airborne boat falls through to IN_AIR
	{
		LandFriction = Friction; // :403
		return EMCBoatStatus::OnLand;
	}
	return EMCBoatStatus::InAir; // :406
}

// isUnderwater (AbstractBoat.java:512-541); returns -1 for the Java null.
int8 FMCBoatSim::IsUnderwater(const FMCPhysWorld& W) const
{
	const FBox3d B = Box();
	const double MaxY = B.Max.Y + 0.001; // :513-514
	const int32 Y0 = FMath::FloorToInt32(B.Max.Y), Y1 = FMath::CeilToInt32(MaxY); // :517-518
	bool bUnderWater = false; // :521
	for (int32 X = FMath::FloorToInt32(B.Min.X); X < FMath::CeilToInt32(B.Max.X); ++X) // :515-516, :524
	for (int32 Y = Y0; Y < Y1; ++Y) // :525
	for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z < FMath::CeilToInt32(B.Max.Z); ++Z) // :519-520, :526
	{
		const float H = BoatWaterHeight(W, X, Y, Z);
		if (H <= 0.0F) continue; // :529 fluidState.is(FluidTags.WATER)
		if (MaxY < (double)Y + (double)H) // :529 maxY < pos.getY() + getHeight
		{
			// :530-531 !isSource -> UNDER_FLOWING_WATER. isSource (FlowingFluid.java:271-273) is the SOURCE
			// property, approximated as a non-falling amount-8 fluid like MCPhysics.cpp:377-379.
			const FMCPhysState& S = FMCPhysicsData::Get().State(W.GetState(X, Y, Z));
			if (!(S.Amount == 8 && !S.Falling)) return (int8)EMCBoatStatus::UnderFlowingWater;
			bUnderWater = true; // :534
		}
	}
	return bUnderWater ? (int8)EMCBoatStatus::UnderWater : (int8)-1; // :540
}

// checkInWater (AbstractBoat.java:483-510); sets WaterLevel (:492).
bool FMCBoatSim::CheckInWater(const FMCPhysWorld& W)
{
	const FBox3d B = Box();
	bool bInWater = false; // :491
	WaterLevel = -TNumericLimits<double>::Max(); // :492 -Double.MAX_VALUE
	for (int32 X = FMath::FloorToInt32(B.Min.X); X < FMath::CeilToInt32(B.Max.X); ++X) // :485-486, :495
	for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y < FMath::CeilToInt32(B.Min.Y + 0.001); ++Y) // :487-488, :496
	for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z < FMath::CeilToInt32(B.Max.Z); ++Z) // :489-490, :497
	{
		const float H = BoatWaterHeight(W, X, Y, Z);
		if (H <= 0.0F) continue; // :500 fluidState.is(FluidTags.WATER)
		const float Height = (float)Y + H; // :501 y + fluidState.getHeight
		WaterLevel = FMath::Max((double)Height, WaterLevel); // :502 Math.max(height, waterLevel)
		bInWater = bInWater || (B.Min.Y < (double)Height); // :503 inWater |= bb.minY < height
	}
	return bInWater; // :509
}

// getWaterLevelAbove (AbstractBoat.java:411-445).
float FMCBoatSim::GetWaterLevelAbove(const FMCPhysWorld& W) const
{
	const FBox3d B = Box();
	const int32 MinX = FMath::FloorToInt32(B.Min.X), MaxX = FMath::CeilToInt32(B.Max.X); // :413-414
	const int32 MinY = FMath::FloorToInt32(B.Max.Y), MaxY = FMath::CeilToInt32(B.Max.Y - LastYd); // :415-416, floor of maxY
	const int32 MinZ = FMath::FloorToInt32(B.Min.Z), MaxZ = FMath::CeilToInt32(B.Max.Z); // :417-418
	for (int32 Y = MinY; Y < MaxY; ++Y) // :422
	{
		float BlockHeight = 0.0F; // :423
		bool bLabel39 = false;
		for (int32 X = MinX; X < MaxX && !bLabel39; ++X) // :425
		{
			for (int32 Z = MinZ; Z < MaxZ; ++Z) // :426
			{
				const FMCPhysState& S = FMCPhysicsData::Get().State(W.GetState(X, Y, Z));
				if (S.Fluid == 1) BlockHeight = FMath::Max(BlockHeight, BoatWaterHeight(W, X, Y, Z)); // :428-430 getHeight
				if (BlockHeight >= 1.0F) { bLabel39 = true; break; } // :433-435 continue label39
			}
		}
		if (!bLabel39 && BlockHeight < 1.0F) return (float)Y + BlockHeight; // :439-441 pos.getY() + blockHeight
	}
	return (float)MaxY + 1.0F; // :444 maxY + 1
}

// getGroundFriction (AbstractBoat.java:447-481): average friction of the non-lily-pad blocks whose collision
// shape intersects the slab under the boat. float friction / count (:480); 0/0 is NaN, which fails :402.
float FMCBoatSim::GetGroundFriction(const FMCPhysWorld& W) const
{
	const FBox3d B = Box();
	const FBox3d Slab(FVector(B.Min.X, B.Min.Y - 0.001, B.Min.Z), FVector(B.Max.X, B.Min.Y, B.Max.Z)); // :448-449, boatShape = Shapes.create(box)
	const int32 X0 = FMath::FloorToInt32(Slab.Min.X) - 1, X1 = FMath::CeilToInt32(Slab.Max.X) + 1; // :450-451
	const int32 Y0 = FMath::FloorToInt32(Slab.Min.Y) - 1, Y1 = FMath::CeilToInt32(Slab.Max.Y) + 1; // :452-453
	const int32 Z0 = FMath::FloorToInt32(Slab.Min.Z) - 1, Z1 = FMath::CeilToInt32(Slab.Max.Z) + 1; // :454-455
	float Friction = 0.0F; // :457
	int32 Count = 0; // :458
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	for (int32 X = X0; X < X1; ++X) // :461
	for (int32 Z = Z0; Z < Z1; ++Z) // :462
	{
		const int32 Edges = (X != X0 && X != X1 - 1 ? 0 : 1) + (Z != Z0 && Z != Z1 - 1 ? 0 : 1); // :463
		if (Edges == 2) continue; // :464
		for (int32 Y = Y0; Y < Y1; ++Y) // :465
		{
			if (Edges > 0 && (Y == Y0 || Y == Y1 - 1)) continue; // :466 edges <= 0 || y != y0 && y != y1 - 1
			const uint32 StateId = W.GetState(X, Y, Z);
			const FMCVoxelShape& Sh = D.Shape(D.State(StateId).Collision); // :470 blockState.getCollisionShape
			if (Sh.IsEmpty()) continue; // an empty shape never joins non-empty
			const FMCBlockState* BS = GMCBlockRegistry.GetState(StateId); // :469 !(blockState.getBlock() instanceof LilyPadBlock)
			if (BS && BS->Name == TEXT("lily_pad")) continue;
			if (!BoatShapeOverlaps(Sh, X, Y, Z, Slab)) continue; // :470 Shapes.joinIsNotEmpty(shape.move(pos), boatShape, AND)
			Friction += D.State(StateId).Friction; // :471 blockState.getBlock().getFriction()
			++Count; // :472
		}
	}
	return Friction / (float)Count; // :480 friction / count, float division
}

// floatBoat (AbstractBoat.java:548-589).
void FMCBoatSim::FloatBoat(const FMCPhysWorld& W)
{
	double VsSpeed = -0.04;      // :549 -getGravity(); getDefaultGravity is 0.04 (:544-546, Entity.java:1559-1561)
	double Buoyancy = 0.0;       // :550
	float InvFriction = 0.05F;   // :551
	if (OldStatus == EMCBoatStatus::InAir && Status != EMCBoatStatus::InAir && Status != EMCBoatStatus::OnLand) // :552
	{
		WaterLevel = GetY(1.0f); // :553, Entity.java:3921-3923
		const double TargetY = (double)GetWaterLevelAbove(W) - 0.5625 + 0.101; // :554 getWaterLevelAbove() - getBbHeight() + 0.101
		const FBox3d B = Box();
		const FVector Up(0.0, TargetY - Pos.Y, 0.0); // :555 getBoundingBox().move(0.0, targetY - getY(), 0.0)
		// :555 level.noCollision(this, ...): blocks only in the sim (CollisionGetter.java:47-57).
		if (!BoatHasBlockCollision(W, FBox3d(B.Min + Up, B.Max + Up)))
		{
			Pos = FVector(Pos.X, TargetY, Pos.Z); // :556 setPos
			Delta = FVector(Delta.X, 0.0, Delta.Z); // :557 multiply(1.0, 0.0, 1.0)
			LastYd = 0.0; // :558
		}
		Status = EMCBoatStatus::InWater; // :561, set even when the move was blocked
	}
	else
	{
		if (Status == EMCBoatStatus::InWater) // :563-565
		{
			Buoyancy = (WaterLevel - Pos.Y) / 0.5625; // (waterLevel - getY()) / getBbHeight()
			InvFriction = 0.9F;
		}
		else if (Status == EMCBoatStatus::UnderFlowingWater) // :566-568
		{
			VsSpeed = -7.0E-4;
			InvFriction = 0.9F;
		}
		else if (Status == EMCBoatStatus::UnderWater) // :569-571
		{
			Buoyancy = (double)0.01f; // 0.01F widened to double
			InvFriction = 0.45F;
		}
		else if (Status == EMCBoatStatus::InAir) // :572-573
		{
			InvFriction = 0.9F;
		}
		else if (Status == EMCBoatStatus::OnLand) // :574-578
		{
			InvFriction = LandFriction;
			LandFriction /= 2.0F; // :576-577: the controlling passenger is always the own Player in the sim
		}
		Delta = FVector(Delta.X * (double)InvFriction, Delta.Y + VsSpeed, Delta.Z * (double)InvFriction); // :581-582
		DeltaRotation *= InvFriction; // :583
		if (Buoyancy > 0.0) // :584-587
		{
			Delta = FVector(Delta.X, (Delta.Y + Buoyancy * (0.04 / 0.65)) * 0.75, Delta.Z); // getDefaultGravity() / 0.65, * 0.75
		}
	}
}

// controlBoat (AbstractBoat.java:596-625). isVehicle() (:597) is true while the own player rides; the inputs
// are the setInput fields (:779-784) passed straight from Tick.
void FMCBoatSim::ControlBoat(bool bLeft, bool bRight, bool bUp, bool bDown)
{
	float Acceleration = 0.0F; // :598
	if (bLeft) DeltaRotation--; // :599-601 deltaRotation--
	if (bRight) DeltaRotation++; // :603-605 deltaRotation++
	if (bRight != bLeft && !bUp && !bDown) Acceleration += 0.005F; // :607-609 inputRight != inputLeft && !inputUp && !inputDown
	YRot = YRot + DeltaRotation; // :611 setYRot(getYRot() + deltaRotation); setYRot stores the raw value (Entity.java:4038-4043)
	if (bUp) Acceleration += 0.04F; // :612-614
	if (bDown) Acceleration -= 0.005F; // :616-618
	const float RadPerDeg = (float)(UE_DOUBLE_PI / 180.0); // :621 (float)(Math.PI / 180.0)
	// :620-622 addDeltaMovement(Mth.sin(-getYRot() * rad) * acceleration, 0.0, Mth.cos(getYRot() * rad) * acceleration);
	// Mth.sin/cos return float, the product stays float and widens into the Vec3.
	Delta = Delta + FVector((double)(mcm::Mth::sin((double)(-YRot * RadPerDeg)) * Acceleration), 0.0,
		(double)(mcm::Mth::cos((double)(YRot * RadPerDeg)) * Acceleration));
	// :623 setPaddleState(inputRight && !inputLeft || inputUp, inputLeft && !inputRight || inputUp); && binds tighter than ||.
	bPaddleLeft = (bRight && !bLeft) || bUp;
	bPaddleRight = (bLeft && !bRight) || bUp;
}

// Entity.move (Entity.java:730-807) for MoverType.SELF on the boat: noPhysics false, stuckSpeedMultiplier
// stays zero (only cobweb sets it, :752-759), maybeBackOffFromEdge is the identity (:761, :1120-1122).
void FMCBoatSim::Move(const FMCPhysWorld& W)
{
	const FBox3d B = Box(); // the box stands on Pos
	const FVector D = Delta;
	const FVector M = FMCPlayerPhysics::CollideBox(W, B, D); // :762
	if (M.SizeSquared() > 1.0E-7 || D.SizeSquared() - M.SizeSquared() < 1.0E-7) // :763-770
	{
		Pos = Pos + M; // :765-768 setPos(position().add(movement))
	}
	const bool bXCollision = FMath::Abs(D.X - M.X) >= 1.0E-7; // :774 !Mth.equal(delta.x, movement.x)
	const bool bZCollision = FMath::Abs(D.Z - M.Z) >= 1.0E-7; // :775
	bHorizontalCollision = bXCollision || bZCollision; // :776
	const bool bMovedVertically = FMath::Abs(D.Y) > 0.0; // :777
	// :778 movedVertically || isLocalInstanceAuthoritative(): the sim boat is the authoritative instance, so the
	// vertical branch runs every tick. minorHorizontalCollision (:784-788) is false (Entity.java:1032-1034).
	bVerticalCollision = D.Y != M.Y; // :779
	bVerticalCollisionBelow = bVerticalCollision && D.Y < 0.0; // :780
	bOnGround = bVerticalCollisionBelow; // setOnGroundWithMovement (:694-698, :781)
	BoatCheckSupport(W, Box(), Pos, bOnGround, M, bHasSupport, bOnGroundNoBlocks, Support); // checkSupportingBlock (:704-724) after setPos (:781)
	FMCEntityMotion SM; // only the support fields matter for getOnPos
	SM.bHasSupport = bHasSupport; SM.Support = Support;
	const FIntVector EffectPos = MCMotion_OnPos(W, SM, Pos, 0.2f); // :790 getOnPosLegacy (Entity.java:1073-1075)
	const FMCPhysicsData& Dta = FMCPhysicsData::Get();
	const FMCPhysState& EffectState = Dta.State(W.GetState(EffectPos.X, EffectPos.Y, EffectPos.Z)); // :791
	if ((bMovedVertically && bVerticalCollision) || bHorizontalCollision) // :792, canSimulateMovement is true
	{
		// restituteMovementAfterCollisions (:815-857). isSuppressingBounce is isShiftKeyDown, false for the boat
		// (:2785-2787); getEntityBounciness is 0.0 for non-living (:868-869).
		double Restitution = 0.0; // :816
		FVector After = Delta; // :817-818 currentMovement
		if (bXCollision) After.X = -Delta.X * Restitution; // :819-821
		if (bZCollision) After.Z = -Delta.Z * Restitution; // :822-825
		if (bVerticalCollision) // :828
		{
			if (bVerticalCollisionBelow) // :829-833: block bounciness x0.8 for non-living (getBlockBounciness :859-866),
				Restitution = !(-Delta.Y <= 0.04) && !EffectState.Has(MCPHYS_SUPPRESS_BOUNCE) // only when falling faster than gravity
					? FMath::Max(Restitution, (double)(EffectState.Bounce * 0.8f)) : 0.0; // getEffectiveGravity 0.04 (:544-546, :873)
			double GravityCompensation = 0.0, EffectiveDrag = 1.0; // :835-845
			if (Restitution > 0.0)
			{
				const double Portion = M.Y / Delta.Y; // :838 movement.y / currentMovement.y
				GravityCompensation = Portion * 0.04; // :839 portionWithMovement * getEffectiveGravity
				EffectiveDrag = 1.0 + ((double)1.0 - 1.0) * Portion; // :840 Mth.lerp(portion, 1.0, getAirDrag); the boat's air drag is 1.0F (:591-594)
			}
			After.Y = (GravityCompensation - Delta.Y) * EffectiveDrag * Restitution; // :847
		}
		Delta = After; // :856 setDeltaMovement
	}
	// Block speed factors (Entity.java:803-804, getBlockSpeedFactor :1110-1118).
	const FIntVector BlockPos(FMath::FloorToInt32(Pos.X), FMath::FloorToInt32(Pos.Y), FMath::FloorToInt32(Pos.Z));
	const FMCPhysState& Here = Dta.State(W.GetState(BlockPos.X, BlockPos.Y, BlockPos.Z));
	const FIntVector BelowPos = MCMotion_OnPos(W, SM, Pos, 0.500001f); // :803 getBlockPosBelowThatAffectsMyMovement (Entity.java:1077-1079)
	const FMCPhysState& BelowState = Dta.State(W.GetState(BelowPos.X, BelowPos.Y, BelowPos.Z));
	// :1112-1117: water/bubble column (Fluid 1) keeps its own factor, otherwise 1.0 falls back to the block below.
	float Factor = Here.SpeedFactor;
	if (Here.Fluid != 1 && Here.SpeedFactor == 1.0f) Factor = BelowState.SpeedFactor;
	Delta = FVector(Delta.X * (double)Factor, Delta.Y, Delta.Z * (double)Factor); // :804 multiply(blockSpeedFactor, 1.0, blockSpeedFactor)
}

// tick :247-248 applyEffectsFromBlocks -> Entity.java:917-928 and :963-999. The two calls differ only in
// accumulateFallDistace (:927 true, :248 false), so the fall check runs once per tick.
void FMCBoatSim::ApplyEffectsFromBlocks(const FMCPhysWorld& W)
{
	// :974 BubbleColumnBlock.entityInside -> onAboveBubbleColumn only starts the countdown on the server (:157-163).
	// :976-983 updateFallDistanceAndCheckFallDamage -> AbstractBoat.checkFallDamage (:739-747): lastYd = deltaMovement.y.
	// The resetFallDistance at :742-745 needs no fall distance: non-living entities take no fall damage.
	LastYd = Delta.Y; // :741
}

// handleBubbleColumnEffect (AbstractBoat.java:340-349); canSimulateMovement is true.
void FMCBoatSim::BubbleEvent(bool bDragDown)
{
	if (bDragDown) Delta = Delta + FVector(0.0, -0.7, 0.0); // :342-343 addDeltaMovement(0.0, -0.7, 0.0)
	else Delta = FVector(Delta.X, 0.6, Delta.Z); // :344-347 setDeltaMovement(movement.x, 0.6, movement.z)
}

// tickBubbleColumn (AbstractBoat.java:292-328). The sim boat is the locally authoritative instance, so the
// server branch (:304-327) decides the kick and the client branch (:293-303) drives the visual angle, as on
// an integrated server where both run every tick.
void FMCBoatSim::TickBubbleColumn(const FMCPhysWorld& W)
{
	if (BubbleTime > 0) BubbleMultiplier += 0.05F; // :294-296 clientBubbleTime > 0
	else BubbleMultiplier -= 0.1F; // :297-299
	BubbleMultiplier = FMath::Clamp(BubbleMultiplier, 0.0F, 1.0F); // :301 Math.clamp
	BubbleAngleO = BubbleAngle; // :302
	BubbleAngle = 10.0F * (float)mcm::Math::sin(0.5 * TickCount) * BubbleMultiplier; // :303 (float)Math.sin(0.5 * tickCount)
	// :304-327 is the server's branch: it counts down, syncs BubbleTime and sends event 71 (down) or 72 (up); see BubbleEvent.
}

// tick (AbstractBoat.java:208-290) for the client that drives the boat. bForward/bBack are the inputUp/
// inputDown of setInput (:779-784).
void FMCBoatSim::Tick(const FMCPhysWorld& W, bool bLeft, bool bRight, bool bForward, bool bBack)
{
	OldStatus = Status; // :209
	Status = GetStatus(W); // :210 getStatus()
	OutOfControlTicks = (Status != EMCBoatStatus::UnderWater && Status != EMCBoatStatus::UnderFlowingWater)
		? 0.0F : OutOfControlTicks + 1.0F; // :211-215, a float in Java
	// :217-219 ejectPassengers at outOfControlTicks >= 60 is server-only; the sim has no passenger store.
	if (HurtTime > 0) --HurtTime; // :221-223
	if (Damage > 0.0F) Damage -= 1.0F; // :225-227
	PrevPos = Pos; PrevYRot = YRot; ++TickCount; // :229 super.tick() -> Entity.commonTick setOldPosAndRot + tickCount++ (Entity.java:520-531)
	// :230 isLocalInstanceAuthoritative() is true for the boat the own player drives.
	// :231-233 setPaddleState(false, false) when the first passenger is not a Player: it always is in the sim.
	FloatBoat(W); // :235
	ControlBoat(bLeft, bRight, bForward, bBack); // :236-237 controlBoat() client side; :238 the paddle packet only mirrors bPaddleLeft/Right
	Move(W); // :241 move(MoverType.SELF, getDeltaMovement())
	ApplyEffectsFromBlocks(W); // :247-248
	TickBubbleColumn(W); // :249
	for (int32 i = 0; i <= 1; ++i) // :251-269
	{
		// getPaddleState(side) (:749-751): the flag && controlling passenger != null; the sim always rides.
		const bool bPaddling = i == 0 ? bPaddleLeft : bPaddleRight;
		if (bPaddling)
		{
			const float P = PaddlePositions[i];
			const float TwoPi = (float)(UE_DOUBLE_PI * 2.0), QuarterPi = (float)(UE_DOUBLE_PI / 4.0), EighthPi = (float)(UE_DOUBLE_PI / 8.0);
			// :253-263 sound window, isSilent false: P % 2pi <= pi/4 && (P + pi/8) % 2pi >= pi/4. Java float % float.
			if (FMath::Fmod(P, TwoPi) <= QuarterPi && FMath::Fmod(P + EighthPi, TwoPi) >= QuarterPi)
			{
				// :256 getPaddleSound (:351-357): water statuses -> boat.paddle.water, ON_LAND -> boat.paddle.land, IN_AIR -> none.
				const TCHAR* Event = Status == EMCBoatStatus::InWater || Status == EMCBoatStatus::UnderWater
					|| Status == EMCBoatStatus::UnderFlowingWater ? TEXT("boat.paddle.water")
					: Status == EMCBoatStatus::OnLand ? TEXT("boat.paddle.land") : nullptr;
				if (Event)
				{
					// :258 getViewVector(1.0F) with the boat pitch 0: (-sin(yaw), 0, cos(yaw)); :259-261 dx/dz per side.
					const float Rad = (float)(UE_DOUBLE_PI / 180.0); // :258 getViewVector uses (float)(Math.PI / 180.0)
					const double VX = -(double)mcm::Mth::sin((double)(YRot * Rad)), VZ = (double)mcm::Mth::cos((double)(YRot * Rad));
					const double DX = i == 1 ? -VZ : VZ, DZ = i == 1 ? VX : -VX; // :259-260
					// :261 playSound at (x + dx, y, z + dz), volume 1.0, pitch 0.8 + 0.4 * random; getSoundSource is
					// NEUTRAL (Entity.java:3781-3783). The entity random stands in for level.random (MCSoundManager::Rand).
					MCSoundManager::Play(Event, EMCSoundSource::Neutral, FVector(Pos.X + DX, Pos.Y, Pos.Z + DZ), 1.0F,
						0.8F + 0.4F * MCSoundManager::Rand());
				}
			}
			PaddlePositions[i] = PaddlePositions[i] + EighthPi; // :265 paddlePositions[i] += pi/8
		}
		else PaddlePositions[i] = 0.0F; // :266-268
	}
	// :271-289 entity push (getEntities + startRiding/push): the sim has no entity store; addNewPassengers
	// (:273) is server-only anyway.
}