#include "Entity/MCProjectileMotion.h"
#include "Entity/MCEntityPick.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundLoops.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Player/MCActions.h"

namespace
{
	// Per-entity state Java keeps between ticks that FMCEntityMotion (read-only MCEntityMotion.h) lacks.
	TMap<int32, FMCProjectileState> GProjStates;

	// Synched data int: BYTE/INT/BOOLEAN serializers all store into IntVal (MCEntityStore.cpp:417-452).
	int32 MCProj_MetaI(const FMCEntityRecord& E, int32 Key)
	{
		const FMCMetaValue* V = E.Metadata.Find(Key);
		return V ? V->IntVal : 0;
	}

	void MCProj_SetMeta(FMCEntityRecord& E, int32 Key, int32 Val) { E.Metadata.FindOrAdd(Key).IntVal = Val; }

	// Projectile.lerpRotation (Projectile.java:415-425): wrap rotO toward rot, then Mth.lerp(speed, rotO, rot).
	// commonTick refreshes xRotO/yRotO to the current rotation every tick (Entity.java:525), so rotO = Cur.
	float MCProj_LerpRot(float Cur, float Target, float Speed)
	{
		while (Target - Cur < -180.0f) Cur -= 360.0f;
		while (Target - Cur >= 180.0f) Cur += 360.0f;
		return Cur + (Target - Cur) * Speed;
	}

	// (float)(Mth.atan2(y, x) * 180.0F / (float)Math.PI); Mth.atan2 returns double (Mth.java:381).
	float MCProj_Atan2Deg(double Y, double X) { return (float)(FMath::Atan2(Y, X) * 180.0f / (float)PI); }

	// Vec3.horizontalDistance = sqrt(x*x + z*z) (Vec3.java:192-194), double.
	double MCProj_HorizontalDist(const FVector& V) { return FMath::Sqrt(V.X * V.X + V.Z * V.Z); }

	// Math.signum (AbstractArrow.onHitBlock :516).
	double MCProj_Signum(double V) { return V == 0.0 ? 0.0 : (V < 0.0 ? -1.0 : 1.0); }

	// Vec3.normalize (Vec3.java:87-90): dist = sqrt(x*x+y*y+z*z); dist < 1.0E-5F -> ZERO, else scale(1/dist) component-wise.
	FVector MCProj_Normalize(const FVector& V)
	{
		const double Len = V.Size();
		return Len < 1.0e-5f ? FVector::ZeroVector : V / Len;
	}

	// Level.clipIncludingBorder(ClipContext(from, to, COLLIDER, Fluid.NONE)) block part; world border skipped,
	// entity hits left to the server. False = MISS. OutLoc = hit location, OutBlock = hit block pos.
	bool MCProj_ClipBlocks(const FMCPhysWorld& World, const FVector& From, const FVector& To, FVector& OutLoc, FIntVector& OutBlock)
	{
		const FVector Raw = To - From;
		const double Len = Raw.Size();
		if (Len == 0.0) return false; // traverseBlocks :116-118 from.equals(to) -> miss
		const FVector U = Raw / Len;
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		// Cell enumeration: traverseBlocks (BlockGetter.java:113-172) DDA-walks floor(nudged from) .. floor(nudged to),
		// each end extended by 1e-7 of the per-axis delta (:120-125); cells off the segment fail the slab test below.
		const FVector NMin = From.ComponentMin(To) - Raw.GetAbs() * 1.0e-7;
		const FVector NMax = From.ComponentMax(To) + Raw.GetAbs() * 1.0e-7;
		bool bHit = false;
		double BestT = Len;
		FIntVector BestBlock = FIntVector::ZeroValue;
		for (int32 X = FMath::FloorToInt32(NMin.X); X <= FMath::FloorToInt32(NMax.X); ++X)
		for (int32 Y = FMath::FloorToInt32(NMin.Y); Y <= FMath::FloorToInt32(NMax.Y); ++Y)
		for (int32 Z = FMath::FloorToInt32(NMin.Z); Z <= FMath::FloorToInt32(NMax.Z); ++Z)
		{
			const FMCVoxelShape& Sh = D.Shape(D.State(World.GetState(X, Y, Z)).Collision); // BlockState.getCollisionShape
			if (Sh.IsEmpty()) continue;
			for (int32 i = 0; i < Sh.C[0].Num() - 1; ++i)
			for (int32 j = 0; j < Sh.C[1].Num() - 1; ++j)
			for (int32 k = 0; k < Sh.C[2].Num() - 1; ++k)
			{
				if (!Sh.IsFull(i, j, k)) continue; // shape cell (VoxelShape.toAabbs -> cube per full bit)
				// Cell moved to the block position (AABB.move(blockPos)).
				const FVector CMin(X + Sh.C[0][i], Y + Sh.C[1][j], Z + Sh.C[2][k]);
				const FVector CMax(X + Sh.C[0][i + 1], Y + Sh.C[1][j + 1], Z + Sh.C[2][k + 1]);
				// Slab test of the ray From + U*t against the cell box, t in [0, Len]; smallest t wins.
				double TMin = 0.0, TMax = Len;
				bool bSkip = false;
				const double O[3] = { From.X, From.Y, From.Z };
				const double Lo[3] = { CMin.X, CMin.Y, CMin.Z };
				const double Hi[3] = { CMax.X, CMax.Y, CMax.Z };
				const double Dir[3] = { U.X, U.Y, U.Z };
				for (int32 a = 0; a < 3; ++a)
				{
					if (Dir[a] == 0.0)
					{
						if (O[a] < Lo[a] || O[a] > Hi[a]) { bSkip = true; break; }
						continue;
					}
					double T1 = (Lo[a] - O[a]) / Dir[a], T2 = (Hi[a] - O[a]) / Dir[a];
					if (T1 > T2) { const double Tmp = T1; T1 = T2; T2 = Tmp; }
					TMin = FMath::Max(TMin, T1);
					TMax = FMath::Min(TMax, T2);
					if (TMax < TMin) { bSkip = true; break; }
				}
				if (bSkip) continue;
				if (TMin < BestT) { BestT = TMin; bHit = true; BestBlock = FIntVector(X, Y, Z); }
			}
		}
		if (!bHit) return false;
		OutLoc = From + U * BestT;
		OutBlock = BestBlock;
		return true;
	}

	// BubbleColumnBlock.entityInside isPrecise=true (BubbleColumnBlock.java:46-58) with
	// Projectile.onAboveBubbleColumn/onInsideBubbleColumn (Projectile.java:195-206).
	void MCProj_BubbleColumn(const FMCPhysWorld& World, int32 X, int32 Y, int32 Z, FVector& Delta)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const bool bDragDown = D.State(World.GetState(X, Y, Z)).Special == MCSP_BUBBLE_DOWN; // state.getValue(DRAG_DOWN) (:53/:55)
		const FMCPhysState& Above = D.State(World.GetState(X, Y + 1, Z)); // pos.above() (:50)
		const bool bNothingAbove = D.Shape(Above.Collision).IsEmpty() && Above.Fluid == 0; // :51 collision empty && fluid empty
		if (bNothingAbove) Delta.Y += bDragDown ? -0.03 : 0.1; // onAboveBubbleColumn (Projectile.java:195-199), double literals
		else Delta.Y += bDragDown ? -0.03 : 0.06; // onInsideBubbleColumn (:202-206)
	}
}

void MCProjectileMotion_Forget(int32 Eid) { GProjStates.Remove(Eid); }
bool MCProjectileMotion_Hit(int32 Eid) { const FMCProjectileState* S = GProjStates.Find(Eid); return S && S->bHit; }

bool MCProjectileMotion_Handles(const FString& Type)
{
	// Projectile subclasses with client-side movement; EvokerFangs' client tick has no movement (EvokerFangs.java:71-87).
	return Type == TEXT("arrow") || Type == TEXT("spectral_arrow") || Type == TEXT("trident")
		|| Type == TEXT("snowball") || Type == TEXT("ice_ball") || Type == TEXT("egg") || Type == TEXT("ender_pearl")
		|| Type == TEXT("potion") || Type == TEXT("splash_potion") || Type == TEXT("lingering_potion")
		|| Type == TEXT("experience_bottle") || Type == TEXT("fireball") || Type == TEXT("small_fireball")
		|| Type == TEXT("wither_skull") || Type == TEXT("dragon_fireball") || Type == TEXT("wind_charge")
		|| Type == TEXT("breeze_wind_charge") || Type == TEXT("firework_rocket") || Type == TEXT("eye_of_ender")
		|| Type == TEXT("llama_spit") || Type == TEXT("shulker_bullet") || Type == TEXT("evoker_fangs");
}

// One 20 Hz client tick of the projectile as it runs when level.isClientSide() (ClientLevel.java:485-486:
// commonTick then tick). Particles, sounds and despawn lifecycles are ignored.
void MCProjectileMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World,
	TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, const FVector* PlayerEye)
{
	M.TickCount++; // commonTick (Entity.java:530)
	const FVector2f Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + E.TypeName); // MCActions.h:25, width/height
	(void)NextDouble; (void)NextGaussian; // no entity.random motion in these client ticks
	FMCProjectileState& S = GProjStates.FindOrAdd(E.Eid); // inGroundTime (AbstractArrow.java:73), dealtDamage (ThrownTrident.java:44)

	// isInWater = EntityFluidInteraction tracker height > 0 (Entity.java:1637-1639, EntityFluidInteraction.java:189-197).
	// The tracker updates in baseTick at the tick-start position (Entity.java:554), so refreshing at E.Pos equals the
	// value the previous super.tick() left; on the first tick the tracker is empty -> false.
	FMCMotionFluid Water, Lava;
	MCMotion_UpdateFluids(World, E.Pos, Size.X, Size.Y, Water, Lava);
	const bool bInWater = !M.bFirstTick && Water.bPresent && Water.Height > 0.0;
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	S.bHit = false; const UMCConnection* Conn = MCSound_Connection();
	// ProjectileUtil.getHitResult (:72-88): an entity on the way to the block hit (or the goal) takes its place. True = an entity was met, OutLoc = where.
	const auto MeetsEntity = [&](const FVector& From, const FVector& To, FVector& OutLoc) { MCEntityPick::FHit H; if (!Conn || !MCEntityPick::Projectile(Conn->EntityStore, E, M.TickCount, From, To, S.bLeftOwner, H)) return false; OutLoc = H.Loc; return true; };

	if (E.TypeName == TEXT("arrow") || E.TypeName == TEXT("spectral_arrow") || E.TypeName == TEXT("trident"))
	{
		// AbstractArrow.tick (AbstractArrow.java:172-270) with ThrownTrident.tick prefix (ThrownTrident.java:62-96).
		const bool bTrident = E.TypeName == TEXT("trident");
		M.Gravity = 0.05; // getDefaultGravity (AbstractArrow.java:323-326)
		if (bTrident && S.InGroundTime > 4) S.bDealtDamage = true; // ThrownTrident.java:63-65
		const int32 Loyalty = bTrident ? MCProj_MetaI(E, MCKey::ThrownTrident::ID_LOYALTY) : 0; // :68
		// :69 loyalty > 0 && (dealtDamage || isNoPhysics()) && owner != null. The record carries no owner; PlayerEye
		// (nearest player eye within 8 blocks) stands in for it. :70 isAcceptibleReturnOwner is true on the client
		// (owner is a Player, never a spectator ServerPlayer, :98-101). :77-80 excludes Player owners anyway.
		if (bTrident && Loyalty > 0 && (S.bDealtDamage || (MCProj_MetaI(E, MCKey::AbstractArrow::ID_FLAGS) & 2) != 0) && PlayerEye)
		{
			MCProj_SetMeta(E, MCKey::AbstractArrow::ID_FLAGS, MCProj_MetaI(E, MCKey::AbstractArrow::ID_FLAGS) | 2); // :82 setNoPhysics(true), FLAG_NOPHYSICS
			const FVector Vec = *PlayerEye - E.Pos; // :83 owner eye - position
			if (!E.IsInterpolating()) E.Pos.Y += Vec.Y * 0.015 * Loyalty; // :84 setPosRaw(x, y + vec.y * 0.015 * loyalty, z), double
			E.Delta = E.Delta * 0.95 + MCProj_Normalize(Vec) * (0.05 * Loyalty); // :85-86 accel = 0.05 * loyalty; scale(0.95).add(normalize.scale(accel))
		}
		const bool bPhysics = (MCProj_MetaI(E, MCKey::AbstractArrow::ID_FLAGS) & 2) == 0; // :173 physicsEnabled = !isNoPhysics (:710-712)
		const FVector Movement = E.Delta; // :174
		// :175-190 stuck-in-shape check at blockPosition: collision shape cell contains the position.
		const FIntVector BlockPos(FMath::FloorToInt32(E.Pos.X), FMath::FloorToInt32(E.Pos.Y), FMath::FloorToInt32(E.Pos.Z));
		const FMCPhysState& Here = D.State(World.GetState(BlockPos.X, BlockPos.Y, BlockPos.Z));
		if (!Here.Has(MCPHYS_AIR) && bPhysics) // :177 !blockState.isAir() && physicsEnabled
		{
			const FMCVoxelShape& Sh = D.Shape(Here.Collision); // :178 getCollisionShape
			if (!Sh.IsEmpty()) // :179
			{
				bool bStuck = false;
				for (int32 i = 0; i < Sh.C[0].Num() - 1 && !bStuck; ++i)
				for (int32 j = 0; j < Sh.C[1].Num() - 1 && !bStuck; ++j)
				for (int32 k = 0; k < Sh.C[2].Num() - 1 && !bStuck; ++k)
				{
					if (!Sh.IsFull(i, j, k)) continue;
					// AABB.move(blockPos).contains(position) (:182-183), half-open [min, max) (AABB.java:263-265).
					if (E.Pos.X >= (double)(BlockPos.X + Sh.C[0][i]) && E.Pos.X < (double)(BlockPos.X + Sh.C[0][i + 1])
						&& E.Pos.Y >= (double)(BlockPos.Y + Sh.C[1][j]) && E.Pos.Y < (double)(BlockPos.Y + Sh.C[1][j + 1])
						&& E.Pos.Z >= (double)(BlockPos.Z + Sh.C[2][k]) && E.Pos.Z < (double)(BlockPos.Z + Sh.C[2][k + 1]))
					{
						E.Delta = FVector::ZeroVector; // :184 setDeltaMovement(Vec3.ZERO)
						MCProj_SetMeta(E, MCKey::AbstractArrow::IN_GROUND, 1); // :185 setInGround(true)
						bStuck = true; // :186 break
					}
				}
			}
		}
		// :192-198 shakeTime/clearFire: visual only.
		const bool bInGround = MCProj_MetaI(E, MCKey::AbstractArrow::IN_GROUND) != 0; // isInGround (:339-341)
		if (bInGround && bPhysics) // :200 isInGround() && physicsEnabled
		{
			// :201-207/:214-216 server-only; applyEffectsFromBlocks (:211) skipped per MCEntityMotion.cpp precedent.
			S.InGroundTime++; // :209, the only client effect
			return;
		}
		S.InGroundTime = 0; // :218
		const FVector OrigPos = E.Pos; // :219 originalPosition
		if (bInWater) E.Delta = E.Delta * (double)(bTrident ? 0.99f : 0.6f); // :220-223 applyInertia(float).scale (:318-321): trident 0.99F (ThrownTrident.java:217-219), arrow 0.6F (AbstractArrow.java:701-703)
		// :225-238 crit arrow particles ignored.
		const float YRotTarget = bPhysics ? MCProj_Atan2Deg(Movement.X, Movement.Z)    // :244 atan2(mv.x, mv.z)
			: MCProj_Atan2Deg(-Movement.X, -Movement.Z); // :242 atan2(-mv.x, -mv.z) when !physicsEnabled
		const float XRotTarget = MCProj_Atan2Deg(Movement.Y, MCProj_HorizontalDist(Movement)); // :247 atan2(mv.y, horizontalDistance)
		E.Pitch = MCProj_LerpRot(E.Pitch, XRotTarget, 0.2f); // :248 setXRot(lerpRotation(getXRot(), xRot))
		E.Yaw = MCProj_LerpRot(E.Yaw, YRotTarget, 0.2f); // :249 setYRot(lerpRotation(getYRot(), yRot))
		// :250 checkLeftOwner: server-side.
		bool bHit = false;
		FVector HitLoc = FVector::ZeroVector;
		FIntVector HitBlock = FIntVector::ZeroValue;
		if (bPhysics) // :251-254 clipIncludingBorder(COLLIDER) + stepMoveAndHit
		{
			bHit = MCProj_ClipBlocks(World, OrigPos, OrigPos + Movement, HitLoc, HitBlock);
			// stepMoveAndHit (:277-305): the arrow stops at the first entity (:280-284). onHitEntity changes nothing for a mob on the client: hurtClient is
			// false and deflect works on the server only (Projectile.java:350-361); a remote player takes the arrow away (discard), which the server sends too.
			// :285 applyEffectsFromBlocks skipped per MCEntityMotion.cpp precedent.
			FVector EntityLoc; if (MCProj_MetaI(E, MCKey::AbstractArrow::PIERCE_LEVEL) == 0 && MeetsEntity(OrigPos, bHit ? HitLoc : OrigPos + Movement, EntityLoc)) { bHit = false; S.bHit = true; if (!E.IsInterpolating()) E.Pos = EntityLoc; }
			else if (!E.IsInterpolating()) E.Pos = bHit ? HitLoc : OrigPos + Movement; // :284 setPos
			if (bHit && !D.State(World.GetState(HitBlock.X, HitBlock.Y, HitBlock.Z)).Has(MCPHYS_AIR)) // :290-294 hitTargetOrDeflectSelf; Projectile.java:316-318 isAir -> NONE
			{
				// onHit (:379-383) -> AbstractArrow.onHitBlock (:507-527), client side.
				// :515 getDeltaMovement(): the post-water-inertia delta (:220-223 ran before the clip; air inertia :260 comes later).
				const FVector Offset(MCProj_Signum(E.Delta.X), MCProj_Signum(E.Delta.Y), MCProj_Signum(E.Delta.Z)); // :516 signum triple
				if (!E.IsInterpolating()) E.Pos = E.Pos - Offset * (double)0.05f; // :517-518 offset.scale(0.05F), setPos(pos - scaled)
				E.Delta = FVector::ZeroVector; // :519
				MCProj_SetMeta(E, MCKey::AbstractArrow::IN_GROUND, 1); // :521 setInGround(true)
				MCProj_SetMeta(E, MCKey::AbstractArrow::ID_FLAGS, MCProj_MetaI(E, MCKey::AbstractArrow::ID_FLAGS) & ~1); // :523 setCritArrow(false), FLAG_CRIT
				MCProj_SetMeta(E, MCKey::AbstractArrow::PIERCE_LEVEL, 0); // :524 setPierceLevel((byte)0)
			}
		}
		else if (!E.IsInterpolating()) E.Pos = OrigPos + Movement; // :255-258 !physicsEnabled: setPos(originalPosition.add(movement)); :257 applyEffectsFromBlocks skipped per MCEntityMotion.cpp precedent
		if (!bInWater) E.Delta = E.Delta * (double)0.99f; // :260-262 applyInertia(getAirDrag), getAirDrag 0.99F (:272-275), scale(float)
		// :264-266 applyGravity when physicsEnabled && !isInGround (re-read after the hit may have set it, :521).
		if (bPhysics && MCProj_MetaI(E, MCKey::AbstractArrow::IN_GROUND) == 0)
		{
			const double Grav = MCProj_MetaI(E, MCKey::Entity::DATA_NO_GRAVITY) != 0 ? 0.0 : M.Gravity; // Entity.getGravity (:1559-1561)
			if (Grav != 0.0) E.Delta.Y -= Grav; // applyGravity (Entity.java:1563-1568)
		}
		M.bFirstTick = false; // :268 super.tick() -> baseTick (Entity.java:577)
		return;
	}

	if (E.TypeName == TEXT("snowball") || E.TypeName == TEXT("ice_ball") || E.TypeName == TEXT("egg") || E.TypeName == TEXT("ender_pearl")
		|| E.TypeName == TEXT("potion") || E.TypeName == TEXT("splash_potion") || E.TypeName == TEXT("lingering_potion")
		|| E.TypeName == TEXT("experience_bottle"))
	{
		// ThrowableProjectile.tick (ThrowableProjectile.java:43-62).
		double Grav = 0.03; // getDefaultGravity (:92-95)
		if (E.TypeName == TEXT("potion") || E.TypeName == TEXT("splash_potion") || E.TypeName == TEXT("lingering_potion")) Grav = 0.05; // AbstractThrownPotion.java:45-47
		else if (E.TypeName == TEXT("experience_bottle")) Grav = 0.07; // ThrownExperienceBottle.java:35-37
		M.Gravity = Grav;
		if (M.bFirstTick) // :44 handleFirstTickBubbleColumn (:83-90): first tick only, bubble columns in the bounding box
		{
			const FVector Half((double)Size.X * 0.5, 0.0, (double)Size.X * 0.5);
			const FBox3d B(E.Pos - Half, E.Pos + FVector(Half.X, (double)Size.Y, Half.Z)); // getBoundingBox
			// findBlocksIn = BlockPos.containing(min) .. (max) inclusive (LevelReader.java:167-172, BlockScanUtils.java:105-107).
			for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::FloorToInt32(B.Max.X); ++X)
			for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y <= FMath::FloorToInt32(B.Max.Y); ++Y)
			for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::FloorToInt32(B.Max.Z); ++Z)
			{
				const FMCPhysState& Blk = D.State(World.GetState(X, Y, Z));
				if (Blk.Special == MCSP_BUBBLE_UP || Blk.Special == MCSP_BUBBLE_DOWN) MCProj_BubbleColumn(World, X, Y, Z, E.Delta); // :87-88 filter BUBBLE_COLUMN, entityInside precise
			}
		}
		const double GravNow = MCProj_MetaI(E, MCKey::Entity::DATA_NO_GRAVITY) != 0 ? 0.0 : M.Gravity; // Entity.getGravity (:1559-1561)
		if (GravNow != 0.0) E.Delta.Y -= GravNow; // :45 applyGravity (Entity.java:1563-1568)
		E.Delta = E.Delta * (double)(bInWater ? 0.8f : 0.99f); // :46 applyInertia (:64-76): water 0.8F (:70), else getAirDrag 0.99F (:72/:79-81), scale(float)
		FVector HitLoc = FVector::ZeroVector;
		FIntVector HitBlock = FIntVector::ZeroValue;
		bool bHit = MCProj_ClipBlocks(World, E.Pos, E.Pos + E.Delta, HitLoc, HitBlock); // :47 getHitResultOnMoveVector (ProjectileUtil.java:31-36, :63-84)
		S.bHit = bHit && !D.State(World.GetState(HitBlock.X, HitBlock.Y, HitBlock.Z)).Has(MCPHYS_AIR); FVector EntityLoc; if (MeetsEntity(E.Pos, bHit ? HitLoc : E.Pos + E.Delta, EntityLoc)) { bHit = S.bHit = true; HitLoc = EntityLoc; }
		if (!E.IsInterpolating()) E.Pos = bHit ? HitLoc : E.Pos + E.Delta; // :49-55 newPosition = hit location or pos + delta; setPos
		// :56 updateRotation (Projectile.java:408-413); xRotO/yRotO = current rotation (Entity.java:525).
		E.Pitch = MCProj_LerpRot(E.Pitch, MCProj_Atan2Deg(E.Delta.Y, MCProj_HorizontalDist(E.Delta)), 0.2f); // :411 atan2(mv.y, sd)
		E.Yaw = MCProj_LerpRot(E.Yaw, MCProj_Atan2Deg(E.Delta.X, E.Delta.Z), 0.2f); // :412 atan2(mv.x, mv.z)
		// :57 applyEffectsFromBlocks skipped; :59-61 hitTargetOrDeflectSelf: client onHitBlock overrides are server/particles only.
		M.bFirstTick = false; // :58 super.tick() -> baseTick (Entity.java:577)
		return;
	}

	if (E.TypeName == TEXT("fireball") || E.TypeName == TEXT("small_fireball") || E.TypeName == TEXT("wither_skull")
		|| E.TypeName == TEXT("dragon_fireball") || E.TypeName == TEXT("wind_charge") || E.TypeName == TEXT("breeze_wind_charge"))
	{
		// AbstractHurtingProjectile.tick (AbstractHurtingProjectile.java:72-107). WindCharge.tick (WindCharge.java:44-49)
		// adds only a deflect counter; BreezeWindCharge likewise.
		M.Gravity = 0.08; // Entity default getDefaultGravity; unused on the client (this tick never calls applyGravity)
		double AccelPower = E.AccelerationPower; // accelerationPower (:24), 0.1 until ClientboundProjectilePowerPacket
		float Inertia = 0.95f; // getInertia (:162-164)
		float LiquidInertia = 0.8f; // getLiquidInertia (:166-168)
		if (E.TypeName == TEXT("wind_charge") || E.TypeName == TEXT("breeze_wind_charge"))
		{
			if (AccelPower == 0.1) AccelPower = 0.0; // AbstractWindCharge.java:37/:45/:52
			Inertia = 1.0f; // getInertia (AbstractWindCharge.java:133-135)
			LiquidInertia = Inertia; // getLiquidInertia (:138-140)
		}
		else if (E.TypeName == TEXT("wither_skull") && MCProj_MetaI(E, MCKey::WitherSkull::DATA_DANGEROUS) != 0) Inertia = 0.73f; // WitherSkull.java:42-43, isDangerous (:117-119)
		// :74 applyInertia (:122-134): (delta + normalize(delta) * accelerationPower) * inertia; water -> liquid inertia.
		E.Delta = (E.Delta + MCProj_Normalize(E.Delta) * AccelPower) * (double)(bInWater ? LiquidInertia : Inertia);
		FVector HitLoc = FVector::ZeroVector;
		FIntVector HitBlock = FIntVector::ZeroValue;
		bool bHit = MCProj_ClipBlocks(World, E.Pos, E.Pos + E.Delta, HitLoc, HitBlock); // :86 getHitResultOnMoveVector, getClipType COLLIDER (:67-69)
		{ FVector EntityLoc; if (MeetsEntity(E.Pos, bHit ? HitLoc : E.Pos + E.Delta, EntityLoc)) { bHit = true; HitLoc = EntityLoc; } }
		const FVector NewPos = bHit ? HitLoc : E.Pos + E.Delta; // :87-92 newPosition
		// :94 rotateTowardsMovement(this, 0.2F) (ProjectileUtil.java:245-271) BEFORE setPos, with the post-inertia delta.
		if (E.Delta.SizeSquared() != 0.0) // :247 lengthSqr != 0.0
		{
			const float TargetYaw = MCProj_Atan2Deg(E.Delta.Z, E.Delta.X) + 90.0f; // :249 atan2(mv.z, mv.x) * 180/PI + 90.0F
			const float TargetPitch = MCProj_Atan2Deg(MCProj_HorizontalDist(E.Delta), E.Delta.Y) - 90.0f; // :250 atan2(sd, mv.y) * 180/PI - 90.0F
			E.Yaw = MCProj_LerpRot(E.Yaw, TargetYaw, 0.2f); // :252-266 wrap yRotO/xRotO toward the new rots, :268-269 Mth.lerp(0.2F, ...)
			E.Pitch = MCProj_LerpRot(E.Pitch, TargetPitch, 0.2f);
		}
		if (!E.IsInterpolating()) E.Pos = NewPos; // :95 setPos
		// :96 applyEffectsFromBlocks skipped per MCEntityMotion.cpp precedent; :98-100 shouldBurn/ignite: no movement.
		// :97 super.tick() -> baseTick; :102-104 hitTargetOrDeflectSelf: client onHitBlock overrides are server/particles only
		// (WitherSkull.java:94-99, AbstractWindCharge.java:103-120, DragonFireball/AbstractFireball likewise).
		M.bFirstTick = false;
		return;
	}

	if (E.TypeName == TEXT("firework_rocket"))
	{
		// FireworkRocketEntity.tick (FireworkRocketEntity.java:113-188); the card ignores the attached-to-entity branch (:116-147).
		M.Gravity = MCProj_MetaI(E, MCKey::Entity::DATA_NO_GRAVITY) != 0 ? 0.0 : 0.08; // Entity default (Entity.java:1550-1557); used by MCMotion_Move bounce only
		M.bFirstTick = false; // :114 super.tick() runs first -> baseTick (Entity.java:577)
		const bool bShotAtAngle = MCProj_MetaI(E, MCKey::FireworkRocketEntity::DATA_SHOT_AT_ANGLE) != 0; // :149 isShotAtAngle
		if (!bShotAtAngle)
		{
			const double HAccel = M.bHorizontalCollision ? 1.0 : 1.15; // :150 horizontalCollision ? 1.0 : 1.15 (previous tick's flag)
			E.Delta = FVector(E.Delta.X * HAccel, E.Delta.Y, E.Delta.Z * HAccel) + FVector(0.0, 0.04, 0.0); // :151 multiply(hA, 1.0, hA).add(0, 0.04, 0)
		}
		const FVector Movement = E.Delta; // :154
		FVector HitLoc = FVector::ZeroVector;
		FIntVector HitBlock = FIntVector::ZeroValue;
		const bool bHit = MCProj_ClipBlocks(World, E.Pos, E.Pos + Movement, HitLoc, HitBlock); // :155 getHitResultOnMoveVector; an entity hit only explodes on the server (FireworkRocketEntity.onHitEntity)
		MCMotion_Move(E, M, World, Size); // :156 move(MoverType.SELF, movement): collision, flags, bounce, block speed factors (:157 applyEffectsFromBlocks skipped per MCEntityMotion.cpp precedent)
		E.Delta = Movement; // :158 setDeltaMovement(movement): restore the pre-move delta
		// :161-164 !noPhysics && hit != MISS -> hitTargetOrDeflectSelf. noPhysics is never set for client firework
		// rockets (FireworkRocketEntity.java grep: only :161 reads it) -> always false; Projectile.java:316-318 air -> NONE.
		if (bHit && !D.State(World.GetState(HitBlock.X, HitBlock.Y, HitBlock.Z)).Has(MCPHYS_AIR))
		{
			// FireworkRocketEntity.onHitBlock (:206-214): entityInside at the hit block pos, precise, NOOP applier (:208)
			// -> only BubbleColumnBlock acts directly; :209-211 explosion is server-side.
			const FMCPhysState& HitBlk = D.State(World.GetState(HitBlock.X, HitBlock.Y, HitBlock.Z));
			if (HitBlk.Special == MCSP_BUBBLE_UP || HitBlk.Special == MCSP_BUBBLE_DOWN) MCProj_BubbleColumn(World, HitBlock.X, HitBlock.Y, HitBlock.Z, E.Delta);
		}
		// :166 updateRotation (Projectile.java:408-413) with the restored delta; xRotO/yRotO = current rotation.
		E.Pitch = MCProj_LerpRot(E.Pitch, MCProj_Atan2Deg(E.Delta.Y, MCProj_HorizontalDist(E.Delta)), 0.2f);
		E.Yaw = MCProj_LerpRot(E.Yaw, MCProj_Atan2Deg(E.Delta.X, E.Delta.Z), 0.2f);
		// :167-187 life/particles/explode: no movement effect.
		return;
	}

	if (E.TypeName == TEXT("eye_of_ender"))
	{
		// EyeOfEnder.tick (EyeOfEnder.java:88-113): straight-line motion, no gravity/collision/rotation on the client.
		M.Gravity = 0.08; // Entity default; unused (no applyGravity in this tick)
		M.bFirstTick = false; // :89 super.tick() -> baseTick (Entity.java:577)
		// :91-93 delta update is server-only; :95-98 client trail spawned by TickEyeOfEnder in MCEntityParticlesA.cpp; :101-112 life/discard server-only.
		if (!E.IsInterpolating()) E.Pos = E.Pos + E.Delta; // :90 newPosition = position + delta, :100 setPos
		return;
	}

	if (E.TypeName == TEXT("llama_spit"))
	{
		// LlamaSpit.tick (LlamaSpit.java:43-62).
		M.Gravity = 0.06; // getDefaultGravity (:37-40)
		M.bFirstTick = false; // :44 super.tick() -> baseTick (Entity.java:577)
		const FVector Movement = E.Delta; // :45
		FVector HitLoc = FVector::ZeroVector;
		FIntVector HitBlock = FIntVector::ZeroValue;
		MCProj_ClipBlocks(World, E.Pos, E.Pos + Movement, HitLoc, HitBlock); // :46 getHitResultOnMoveVector; result unused on the client
		// :47 hitTargetOrDeflectSelf: onHitBlock (:82-87) discards server-only, no client movement.
		const FVector Target(E.Pos.X + Movement.X, E.Pos.Y + Movement.Y, E.Pos.Z + Movement.Z); // :48-50 x/y/z = pos + FULL movement (hit location ignored)
		// :51 updateRotation (Projectile.java:408-413) with the pre-inertia delta.
		E.Pitch = MCProj_LerpRot(E.Pitch, MCProj_Atan2Deg(Movement.Y, MCProj_HorizontalDist(Movement)), 0.2f);
		E.Yaw = MCProj_LerpRot(E.Yaw, MCProj_Atan2Deg(Movement.X, Movement.Z), 0.2f);
		// :52 touchesNoAir: every block in the bounding box is non-air.
		const FVector Half((double)Size.X * 0.5, 0.0, (double)Size.X * 0.5);
		const FBox3d B(E.Pos - Half, E.Pos + FVector(Half.X, (double)Size.Y, Half.Z));
		bool bTouchesNoAir = true; // findBlocksIn floor(min) .. floor(max) inclusive (LevelReader.java:167-172)
		for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::FloorToInt32(B.Max.X) && bTouchesNoAir; ++X)
		for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y <= FMath::FloorToInt32(B.Max.Y) && bTouchesNoAir; ++Y)
		for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::FloorToInt32(B.Max.Z) && bTouchesNoAir; ++Z)
			if (D.State(World.GetState(X, Y, Z)).Has(MCPHYS_AIR)) bTouchesNoAir = false; // filterState(isAir).noneMatched()
		// :53-56 discard: no movement (lifecycle). isInWater here reads the tracker refreshed by super.tick() (:44) at
		// this tick's START position, so on the first tick it is fresh, not empty like the other branches' preamble value.
		if (bTouchesNoAir || (Water.bPresent && Water.Height > 0.0)) return;
		E.Delta = E.Delta * (double)0.99f; // :58 setDeltaMovement(movement.scale(getAirDrag)), getAirDrag 0.99F (:64-67), scale(float)
		const double Grav = MCProj_MetaI(E, MCKey::Entity::DATA_NO_GRAVITY) != 0 ? 0.0 : M.Gravity; // Entity.getGravity (:1559-1561)
		if (Grav != 0.0) E.Delta.Y -= Grav; // :59 applyGravity (Entity.java:1563-1568)
		if (!E.IsInterpolating()) E.Pos = Target; // :60 setPos(x, y, z) from the pre-inertia movement
		return;
	}

	if (E.TypeName == TEXT("shulker_bullet"))
	{
		// ShulkerBullet.tick client part (ShulkerBullet.java:189-224).
		M.Gravity = 0.04; // getDefaultGravity (:183-186); unused on the client (:199 is server-only)
		M.bFirstTick = false; // :190 super.tick() -> baseTick (Entity.java:577)
		// :191-209 finalTarget/hitResult/target steering are server-only; :213-216 effects/portal skipped.
		const FVector Movement = E.Delta; // :211
		if (!E.IsInterpolating()) E.Pos = E.Pos + Movement; // :212 setPos(position + delta), no collision
		// :222 rotateTowardsMovement(this, 0.5F) (ProjectileUtil.java:245-271).
		if (Movement.SizeSquared() != 0.0) // :247
		{
			const float TargetYaw = MCProj_Atan2Deg(Movement.Z, Movement.X) + 90.0f; // :249
			const float TargetPitch = MCProj_Atan2Deg(MCProj_HorizontalDist(Movement), Movement.Y) - 90.0f; // :250
			E.Yaw = MCProj_LerpRot(E.Yaw, TargetYaw, 0.5f); // :252-269 wrap + Mth.lerp(0.5F, current, target)
			E.Pitch = MCProj_LerpRot(E.Pitch, TargetPitch, 0.5f);
		}
		// :223-224 particles ignored.
		return;
	}

	// EvokerFangs: client tick (EvokerFangs.java:71-87) only decrements life and spawns particles, no movement.
}