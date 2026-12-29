#include "Entity/MCMobStateF.h"
#include "Engine/Engine.h" // GEngine for the ender dragon egg heightmap
#include "Engine/World.h"
#include "Entity/MCBabyDims.h" // MCEntity_Box for the checkCrystals bounding box (MCEntityHitboxes.cpp:127 precedent)
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h" // MCEntity_EyeHeight for the wither head target eye heights (Q485b)
#include "Entity/MCProjectilePose.h" // MCProjectile_EndCrystalBobY = EndCrystalRenderer.getY (EnderDragonRenderer.java:204)
#include "Net/MCConnection.h" // UMCConnection for the wither head targets (MCEntityActor.cpp:680 precedent)
#include "Sound/MCSoundLoops.h" // MCSound_Connection (MCBodyPose.cpp:6 precedent)
#include "World/MCItemModels.h"
#include "World/MCWorldManager.h"

bool FMCMobStateF::Handles(const FString& Type)
{
	return Type == TEXT("ender_dragon") || Type == TEXT("wither") || Type == TEXT("blaze") || Type == TEXT("ghast") || Type == TEXT("slime")
		|| Type == TEXT("magma_cube") || Type == TEXT("sulfur_cube") || Type == TEXT("witch") || Type == TEXT("evoker") || Type == TEXT("illusioner")
		|| Type == TEXT("vindicator") || Type == TEXT("pillager");
}

void FMCMobStateF::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	(void)WalkSpeed; // no type of the twelve reads a walk-speed counter outside FMCLivingVisual::Tick
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	if (Type == TEXT("ender_dragon"))
	{
		const FMCMetaValue* Hp = R.Metadata.Find(MCKey::LivingEntity::DATA_HEALTH_ID);
		bDying = Hp && Hp->Floats.Num() && Hp->Floats[0] <= 0.0f; // LivingEntity.isDeadOrDying: getHealth() <= 0.0F (LivingEntity.java:1167-1169)
		bHurt = R.HurtTime > 0; // EnderDragonRenderer.java:199 hasRedOverlay = entity.hurtTime > 0
		if (bDying) ++DragonDeathTime; // LivingEntity.tick calls tickDeath while isDeadOrDying (LivingEntity.java:476-478); EnderDragon.tickDeath ++dragonDeathTime (EnderDragon.java:503)
		Phase = R.Metadata.Contains(MCKey::EnderDragon::DATA_PHASE) ? MetaI(MCKey::EnderDragon::DATA_PHASE) : 10; // synced phase id, defineId default HOVERING id 10 (EnderDragon.java:143)
		OFlapTime = FlapTime; // EnderDragon.aiStep :167, always
		if (!bDragonPosInit) { bDragonPosInit = true; DragonPosO = DragonPos = R.Pos; }
		else { DragonPosO = DragonPos; DragonPos = R.Pos; } // caches for the getPosition(partialTicks) lerp (EnderDragonRenderer.java:205); oPosition copies every baseTick (Entity.java:577)
		const UMCConnection* Conn = MCSound_Connection();
		const FMCEntityRecord* Cr = NearestCrystalEid > 0 && Conn ? Conn->EntityStore.Find(NearestCrystalEid) : nullptr; // level().getEntity(nearestCrystal.getId()) equivalent
		if (Cr) { CrystalPosO = CrystalPos; CrystalPos = Cr->Pos; ++CrystalTime; } // EndCrystal ticks independently (EndCrystal.java:55 time++); the beam lerp reads oPosition/position + time (EnderDragonRenderer.java:203-204)
		if (!bDying) // :168-172 while dying: explosion particles only, no flap advance; checkCrystals (:174) is skipped too, nearestCrystal freezes
		{
			if (NearestCrystalEid > 0 && !Cr) NearestCrystalEid = 0; // :340-342 isRemoved -> nearestCrystal = null; :343-344 the tickCount % 10 == 0 heal setHealth(+1) is server-authoritative (client health is synced, MCEntityStore.h:108) and no renderer reads it
			if (Conn && R.RandStream.RandRange(0, 9) == 0) // :348 random.nextInt(10) == 0: rescan
			{
				const FVector2f Box = MCEntity_Box(R); // :349 getBoundingBox().inflate(32.0); the position-centred x/z box follows EntityDimensions.makeBoundingBox (MCEntityHitboxes.cpp:127)
				const FMCEntityRecord* Best = nullptr; double BestD = TNumericLimits<double>::Max(); // :350-351 nearest = null, distance = Double.MAX_VALUE
				for (const TPair<int32, FMCEntityRecord>& Kv : Conn->EntityStore.Entities) // getEntitiesOfClass(EndCrystal.class, box) (:349)
				{
					if (Kv.Value.TypeName != TEXT("end_crystal")) continue;
					const FVector& CP = Kv.Value.Pos;
					if (FMath::Abs(CP.X - R.Pos.X) > Box.X * 0.5 + 32.0 || CP.Y < R.Pos.Y - 32.0 || CP.Y > R.Pos.Y + Box.Y + 32.0 || FMath::Abs(CP.Z - R.Pos.Z) > Box.X * 0.5 + 32.0) continue; // the crystal centre inside the inflated dragon box
					const double D = (CP - R.Pos).SizeSquared(); // :354 crystal.distanceToSqr(this), position to position
					if (D < BestD) { BestD = D; Best = &Kv.Value; } // :355-358 nearest wins
				}
				const int32 NewEid = Best ? Best->Eid : 0;
				if (NewEid != NearestCrystalEid) // :361 nearestCrystal = nearest, which may be null
				{
					NearestCrystalEid = NewEid;
					if (NewEid > 0) { CrystalTime = 0; CrystalPosO = CrystalPos = Best->Pos; } // a newly tracked crystal: its unsynced time (EndCrystal.java:29,34) restarts at 0 per project convention (MCObjectVisual.h:17)
				}
			}
			const float Hor = (float)FMath::Sqrt((double)(Moved.X * Moved.X + Moved.Z * Moved.Z)); // movement.horizontalDistance() (:176)
			float FlapSpeed = 0.2f / (Hor * 10.0f + 1.0f); // :176
			FlapSpeed *= (float)FMath::Pow(2.0, Moved.Y); // flapSpeed *= (float)Math.pow(2.0, movement.y) (:177)
			if (Phase == 5 || Phase == 6 || Phase == 7 || Phase == 10) FlapTime += 0.1f; // :178-179 phase.isSitting(): the three sitting phases (AbstractDragonSittingPhase.java:13) plus HOVERING (DragonHoverPhase.java:23-25)
			else FlapTime += FlapSpeed; // :183; the inWall half-speed branch (:180-181) is server AI state, false on the client
			if ((MetaI(MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) != 0) FlapTime = 0.5f; // :187-188 isNoAi, MOB flag 1 (Mob.java:1334-1336)
			else // :190 flightHistory.record(getY(), getYRot())
			{
				if (FlightHead < 0) for (mcm::RenderState::Sample& Sm : FlightHistory) Sm = { R.Pos.Y, R.Yaw }; // DragonFlightHistory.java:23-25: first record fills every sample
				if (++FlightHead == 64) FlightHead = 0; // :27-29
				FlightHistory[FlightHead] = { R.Pos.Y, R.Yaw }; // :31 record(y, yRot)
			}
		}
		UWorld* W = GWorld.GetReference();
		const UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr;
		const int32 EggY = WM ? WM->GetMotionHeight(0, 0) : -1; // heightmap at the podium block: client fightOrigin stays BlockPos.ZERO (EnderDragon.java:83; setFightOrigin is server-side, EnderDragonFight.java:466), podium = END_PODIUM_LOCATION.offset(ZERO) = ZERO (EnderDragonFight.java:78, :149-151); -1 when the chunk is absent (MCWorldManager.h:30)
		const FVector D = R.Pos - FVector(0.5, (double)EggY + 0.5, 0.5); // egg.distToCenterSqr(entity.position()) (EnderDragonRenderer.java:212), block center (0.5, EggY + 0.5, 0.5); Java reads MOTION_BLOCKING_NO_LEAVES (:211), the project heightmap is MOTION_BLOCKING (MCWorldManager.h:29)
		DistToEgg = D.SizeSquared();
	}
	else if (Type == TEXT("wither"))
	{
		const FMCMetaValue* Hp = R.Metadata.Find(MCKey::LivingEntity::DATA_HEALTH_ID);
		bPowered = Hp && Hp->Floats.Num() && Hp->Floats[0] <= 150.0f; // isPowered: getHealth() <= getMaxHealth() / 2.0F (WitherBoss.java:535-537), MAX_HEALTH 300 (:504); health is always synced (MCEntityStore.h:108)
		InvulnTicks = MetaI(MCKey::WitherBoss::DATA_ID_INV); // synced key 19, default 0 (WitherBoss.java:65, :114); the per-tick decrement runs server-side only (customServerAiStep :260-274)
		for (int32 i = 0; i < 2; ++i) { YRotOHeads[i] = YRotHeads[i]; XRotOHeads[i] = XRotHeads[i]; } // aiStep :181-184: the O head rots copy the current ones every tick
		const float Scale = R.Scale(); // getScale, synced SCALE attribute clamped 0.0625..16 (MCEntityStore.h:90)
		const UMCConnection* Conn = MCSound_Connection();
		for (int32 i = 0; i < 2; ++i) // aiStep :186-208: the two side heads track their own synced targets
		{
			const int32 TargetId = MetaI(MCKey::WitherBoss::DATA_TARGET_B + i); // getAlternativeTarget(i + 1): synced keys 17/18 (WitherBoss.java:62-63, default 0 :112-113)
			// level().getEntity(entityId) (:190) resolves through the client store; the local player lives in Conn->Self (MCHud.cpp:244 precedent)
			const FMCEntityRecord* Tgt = TargetId > 0 && Conn ? (TargetId == Conn->JoinGamePlayerId ? &Conn->Self : Conn->EntityStore.Find(TargetId)) : nullptr;
			const float HeadAngle = FMath::DegreesToRadians(R.Yaw + 180.0f * i); // getHeadX :378 (yBodyRot + 180 * (index - 1)) degrees, index = i + 1; R.Yaw stands in for yBodyRot, which BodyRotationControl drives to it
			const double HeadHX = R.Pos.X + FMath::Cos(HeadAngle) * 1.3 * Scale; // getHeadX :380 getX() + cos * 1.3 * getScale()
			const double HeadHY = R.Pos.Y + 2.2 * Scale; // getHeadY :384-385, index >= 1 -> height 2.2
			const double HeadHZ = R.Pos.Z + FMath::Sin(HeadAngle) * 1.3 * Scale; // getHeadZ :395 getZ() + sin * 1.3 * getScale()
			if (Tgt)
			{
				const float Eye = MCEntity_EyeHeight(*Tgt); // entity.getEyeY() = getY() + getEyeHeight (Entity.java:3591-3593 = getDimensions(pose).eyeHeight, Entity.java:3588), Q485b MCEyeHeight.cpp
				const double XD = Tgt->Pos.X - HeadHX, YD = Tgt->Pos.Y + Eye - HeadHY, ZD = Tgt->Pos.Z - HeadHZ; // :197-199 xd/yd/zd against the head position, yd from the target eye
				const double SD = FMath::Sqrt(XD * XD + ZD * ZD); // :200 Math.sqrt(xd * xd + zd * zd)
				const float YRotD = (float)(FMath::Atan2(ZD, XD) * 180.0 / UE_DOUBLE_PI) - 90.0f; // :201 Mth.atan2(zd, xd) * 180 / PI - 90
				const float XRotD = (float)(-(FMath::Atan2(YD, SD) * 180.0 / UE_DOUBLE_PI)); // :202 -(Mth.atan2(yd, sd) * 180 / PI)
				XRotHeads[i] += FMath::Clamp(mcm::Mth::wrapDegrees(XRotD - XRotHeads[i]), -40.0f, 40.0f); // :203 rotlerp(xRotHeads[i], xRotD, 40.0F); rotlerp = a + clamp(wrapDegrees(b - a), ±max) (:398-409)
				YRotHeads[i] += FMath::Clamp(mcm::Mth::wrapDegrees(YRotD - YRotHeads[i]), -10.0f, 10.0f); // :204 rotlerp(yRotHeads[i], yRotD, 10.0F)
			}
			else YRotHeads[i] += FMath::Clamp(mcm::Mth::wrapDegrees(R.Yaw - YRotHeads[i]), -10.0f, 10.0f); // :206 no-target branch rotlerp(yRotHeads[i], yBodyRot, 10.0F); xRotHeads is untouched there
		}
	}
	else if (Type == TEXT("sulfur_cube"))
	{
		const int32 Synced = R.Metadata.Contains(MCKey::SulfurCube::MAX_FUSE) ? MetaI(MCKey::SulfurCube::MAX_FUSE) : -1; // synced key 19, defineId default -1 (SulfurCube.java:108, :128)
		if (Synced != LastFuseSeen) { LastFuseSeen = Synced; Fuse = Synced; } // onSyncedDataUpdated MAX_FUSE -> setFuse (SulfurCube.java:161-164)
		if (Fuse > 0) --Fuse; // tickFuse decrements client-side every tick (SulfurCube.java:302-305, tick :296-300)
		Size = R.Metadata.Contains(MCKey::AbstractCubeMob::ID_SIZE) ? MetaI(MCKey::AbstractCubeMob::ID_SIZE) : 1; // synced key 18, defineId default 1 (AbstractCubeMob.java:43, :75)
		SquishO = Squish; Squish += (TargetSquish - Squish) * 0.5f; // AbstractCubeMob.tick :121-122, same order as the common slime/magma counter (MCEntityRender.cpp:125-127)
		if (bOnGround && !bWasOnGround) TargetSquish = -0.5f; else if (!bOnGround && bWasOnGround) TargetSquish = 1.0f; // :124, :140-142 ground transition (the particle/sound block :125-139 is client cosmetic)
		bWasOnGround = bOnGround; // :145
		TargetSquish *= 0.6f; // decreaseSquish (:146, :149-151); SulfurCube does not override it, only MagmaCube does (MagmaCube.java:90-92)
	}
	else if (Type == TEXT("witch"))
	{
		EntityId = R.Eid; // WitchRenderer.java:32
		bHoldingItem = !R.Equip[0].IsEmpty(); // :34 isHoldingItem = !mainHandItem.isEmpty()
		bHoldingPotion = R.Equip[0].ItemId > 0 && MCItemModels::NameOf(R.Equip[0].ItemId) == TEXT("potion"); // :35 mainHandItem.is(Items.POTION)
	}
	else if (Type == TEXT("pillager") || Type == TEXT("vindicator") || Type == TEXT("evoker") || Type == TEXT("illusioner"))
		bRiding = R.Vehicle != 0; // IllagerRenderer.java:20 isRiding = entity.isPassenger()
	bFrozen = MetaI(MCKey::Entity::DATA_TICKS_FROZEN) >= 140; // Entity.isFullyFrozen: synced DATA_TICKS_FROZEN (default 0, Entity.java:328) >= getTicksRequiredToFreeze 140 (Entity.java:2926-2932)
}

void FMCMobStateF::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)AgeInTicks; // no field of the twelve derives from ageInTicks beyond what the common extraction already set
	S.isFullyFrozen = bFrozen; // LivingEntityRenderer.java:275: state.isFullyFrozen = entity.isFullyFrozen(), every living entity
	if (Type == TEXT("ender_dragon")) // EnderDragonRenderer.java:195-215
	{
		S.flapTime = OFlapTime + (FlapTime - OFlapTime) * Partial; // :197 Mth.lerp(partialTicks, oFlapTime, flapTime)
		S.deathTime = DragonDeathTime > 0 ? DragonDeathTime + Partial : 0.0f; // :198, overrides the common capped LivingEntity deathTime (MCEntityRender.cpp:139)
		S.hasRedOverlay = bHurt; // :199 hurtTime > 0, overriding the common "|| DeathTime > 0" (MCEntityRender.cpp:139)
		S.isLandingOrTakingOff = Phase == 3 || Phase == 4; // :209 phase == LANDING || phase == TAKEOFF (EnderDragonPhase.java:12-13 declaration-order ids)
		S.isSitting = Phase == 5 || Phase == 6 || Phase == 7 || Phase == 10; // :210 phase.isSitting(): sitting phases (AbstractDragonSittingPhase.java:13) and HOVERING (DragonHoverPhase.java:23-25)
		S.distanceToEgg = DistToEgg; // :211-212, cached at Tick
		if (NearestCrystalEid > 0) // :200-206 nearestCrystal != null -> beamOffset = crystal.getPosition(pt).add(0, getY(time + pt), 0).subtract(entity.getPosition(pt))
		{
			const FVector CP = FMath::Lerp(CrystalPosO, CrystalPos, Partial); // :203 nearestCrystal.getPosition(partialTicks)
			const FVector DP = FMath::Lerp(DragonPosO, DragonPos, Partial); // :205 entity.getPosition(partialTicks)
			S.beamOffset = { CP.X - DP.X, CP.Y - DP.Y + MCProjectile_EndCrystalBobY((float)CrystalTime + Partial), CP.Z - DP.Z }; // :203-204, EndCrystalRenderer.getY at MCProjectilePose.h:29
			S.hasBeamOffset = true;
		}
		else S.hasBeamOffset = false; // :206 else beamOffset stays null -> submit skips the beams (EnderDragonRenderer.java:76)
		S.partialTicks = bDying ? 0.0f : Partial; // :213 isDeadOrDying() ? 0.0F : partialTicks
		for (int32 j = 0; j < 64; ++j) S.flightHistory[j] = FlightHistory[(FlightHead - j) & 63]; // :214 flightHistory.copyFrom; the RenderState array is indexed by ticks ago (MCModelRuntime.h:169-170), matching Java get(delay) = samples[(head - delay) & 63] (DragonFlightHistory.java:34-36); before the first record every sample is (0.0, 0.0F) (DragonFlightHistory.java:12-14)
	}
	else if (Type == TEXT("wither")) // WitherBossRenderer.java:44-51
	{
		S.invulnerableTicks = InvulnTicks > 0 ? InvulnTicks - Partial : 0.0f; // :46-47
		S.xHeadRots[0] = XRotHeads[0]; S.xHeadRots[1] = XRotHeads[1]; S.yHeadRots[0] = YRotHeads[0]; S.yHeadRots[1] = YRotHeads[1]; // :48-49 System.arraycopy of getHeadXRots / getHeadYRots (WitherBoss.java:511-517)
		S.isPowered = bPowered; // :50
	}
	else if (Type == TEXT("sulfur_cube")) // SulfurCubeRenderer.java:76-90 on AbstractCubeMobRenderer.java:37-41
	{
		S.squish = SquishO + (Squish - SquishO) * Partial; // AbstractCubeMobRenderer.java:39 Mth.lerp(partialTicks, oSquish, squish); the common extraction only does slime/magma_cube (MCEntityRender.cpp:146)
		S.size = Size; // AbstractCubeMobRenderer.java:40 state.size = entity.getSize()
		S.fuseRemainingTicks = Fuse >= 0 ? Fuse - Partial + 1.0f : 0.0f; // SulfurCubeRenderer.java:78; isPrimed = getFuse() >= 0 (SulfurCube.java:152-154)
	}
	else if (Type == TEXT("witch")) // WitchRenderer.java:29-36
	{
		S.entityId = EntityId; // :32, read by the project WitchModel (MCEntityPoses.generated.cpp:5262)
		S.isHoldingItem = bHoldingItem; // :34
		S.isHoldingPotion = bHoldingPotion; // :35
	}
	else if (Type == TEXT("pillager") || Type == TEXT("vindicator") || Type == TEXT("evoker") || Type == TEXT("illusioner"))
		S.isRiding = bRiding; // IllagerRenderer.java:20; the rest of the illager state is common (MCEntityRender.cpp:245-259: armPose, isCastingSpell, ticksUsingItem, maxCrossbowChargeDuration; :164 isPassenger; :169 mainArm; :141 isAggressive)
	// Renderer fields with no mcm::RenderState counterpart: sulfur_cube wornHeadType / wornHeadProfile
	// (SulfurCubeRenderer.java:82-83) and containedBlock (a BlockDisplayContext, :87); witch heldItem (the ItemStackRenderState of
	// HoldingEntityRenderState.extractHoldingEntityRenderState, WitchRenderer.java:31, HoldingEntityRenderState.java:9). The illusioner's
	// illusionOffsets (IllusionerRenderer.java:51-52) are read from the record in MCEntityRender.cpp. The ender dragon beamOffset now has its field (MCModelRuntime.h:171)
	// and is extracted above (:200-206).
	// The rest add nothing beyond the common extraction: blaze (BlazeRenderer has no extractRenderState; the charged DATA_FLAGS_ID bit 1
	// is set server-side only, Blaze.java:217-228), ghast (isCharging is common, MCEntityRender.cpp:156), slime and magma_cube (size and
	// squish are common, :146, the squish tick counter common, :125-127), vindicator and pillager (no extractRenderState override; the
	// inherited IllagerRenderer fields are listed above).
}