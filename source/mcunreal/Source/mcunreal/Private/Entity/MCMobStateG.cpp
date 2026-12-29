#include "Entity/MCMobStateG.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h" // MCEntity_EyeHeight / MCEntity_TypeEyeHeight — Entity.getEyeHeight (Q485b)
#include "Player/MCActions.h" // FMCGameplayData::EntitySize, the guardian attack-target bb height (:208)
#include "Gui/MCHud.h" // GMCHud.Tab: the player's synched gameMode for the spectator check (MCEntityFlames.cpp:5 precedent)
#include "Net/MCConnection.h" // UMCConnection::EntityStore for the guardian look-at target (MCBodyPose.cpp:5 precedent)
#include "Player/MCPhysics.h" // GMCPlayer: the own player's position/height for the guardian attack target (MCEntityActor.cpp:844 precedent)
#include "Sound/MCSoundLoops.h" // MCSound_Connection: the entity store for the guardian look-at target (MCBodyPose.cpp:6 precedent)
#include "World/MCEnvironment.h" // FMCEnvironment::Get().GetGameTime(): the armor stand wiggle clock (MCMobStateB.cpp:4 precedent)

bool FMCMobStateG::Handles(const FString& Type)
{
	return Type == TEXT("ravager") || Type == TEXT("vex") || Type == TEXT("guardian") || Type == TEXT("elder_guardian") || Type == TEXT("shulker") || Type == TEXT("phantom") || Type == TEXT("warden") || Type == TEXT("breeze") || Type == TEXT("creaking") || Type == TEXT("giant") || Type == TEXT("armor_stand") || Type == TEXT("player") || Type == TEXT("mannequin");
}

void FMCMobStateG::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	(void)WalkSpeed; // no type in this batch reads the walk speed; bOnGround is the guardian flop (:258); creaking reads Moved for the frozen body-yaw mirror below
	++TickCount; // client Entity.tickCount, the time base of the AnimationStates (Entity.java:530)
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	if (Type == TEXT("ravager"))
	{
		for (uint8 E : R.Events) { if (E == 4) RavAttackTick = 10; else if (E == 39) RavStunnedTick = 40; } // Ravager.java:255-264 handleEntityEvent (4 :256-258, 39 :259-260); 69 (:261-264) is server particles/knockback only
		if (RavRoarTick > 0) --RavRoarTick; // :165-170 aiStep; the roar() at == 10 broadcasts event 69 server-side only
		if (RavAttackTick > 0) --RavAttackTick; // :172-174
		if (RavStunnedTick > 0 && --RavStunnedTick == 0) RavRoarTick = 20; // :176-183 stun end -> roarTick = 20 (the sound is server-side)
	}
	else if (Type == TEXT("vex")) VexFlags = MetaI(MCKey::Vex::DATA_FLAGS_ID); // Vex.java:50-51 synced key 16; limitedLife (:74-83) is server-side, the charging bit is read at Extract (:169-171)
	else if (Type == TEXT("guardian") || Type == TEXT("elder_guardian")) // Guardian.java:179-267 aiStep client block
	{
		if (!bGuiInit) { bGuiInit = true; GuiTail = GuiTailO = R.RandStream.GetFraction(); } // :66-67 constructor Tail = TailO = random.nextFloat()
		const FMCEntityFluid GuiFluid = MCEntity_Fluid(R); // the isInWater check for Guardian.java:184/:204/:256, called once per Tick for guardian/elder_guardian
		const bool bGuiMoving = MetaI(MCKey::Guardian::DATA_ID_MOVING) != 0; // :101-103 isMoving, synced key 16 (:95-97)
		const int32 NewTarget = MetaI(MCKey::Guardian::DATA_ID_ATTACK_TARGET); // :50 key 17; :117-119 hasActiveAttackTarget = key != 0
		if (NewTarget != GuiTarget) GuiAttackTime = 0; // :140-146 onSyncedDataUpdated key 17 change -> clientSideAttackTime = 0 (the cached target drops too, :145)
		GuiTarget = NewTarget;
		GuiTailO = GuiTail; // :183
		if (!GuiFluid.bInWater) GuiTailSpeed = 2.0f; // :184-185; the flop sound (:187-189) and clientSideTouchedGround (:191) are sound-only state, not render state
		else if (bGuiMoving) GuiTailSpeed = GuiTailSpeed < 0.5f ? 4.0f : GuiTailSpeed + (0.5f - GuiTailSpeed) * 0.1f; // :192-197 isMoving: < 0.5F -> 4.0F, else ease toward 0.5F at 0.1
		else GuiTailSpeed += (0.125f - GuiTailSpeed) * 0.2f; // :198-199 else: ease toward 0.125F at 0.2
		GuiTail += GuiTailSpeed; // :202
		GuiSpikesO = GuiSpikes; // :203
		if (!GuiFluid.bInWater) GuiSpikes = R.RandStream.GetFraction(); // :204-205 Spikes = random.nextFloat()
		else if (bGuiMoving) GuiSpikes += (0.0f - GuiSpikes) * 0.25f; // :206-207 isMoving: ease toward 0 at 0.25
		else GuiSpikes += (1.0f - GuiSpikes) * 0.06f; // :208-209 else: ease toward 1 at 0.06; the bubble particles (:212-227 and :246-251) are particle-side (MCEntityParticlesB.cpp TickGuardian)
		if (NewTarget != 0 && GuiAttackTime < 80) ++GuiAttackTime; // :229-232 hasActiveAttackTarget -> clientSideAttackTime++, capped at ATTACK_TIME 80 (:48)
		GuiSyncYaw = R.Yaw; GuiPitch = R.Pitch; GuiYaw = R.Yaw; // commonTick :525 setOldRot copies the synced yaw into yRotO; the guardian never changes pitch in aiStep
		if (!GuiFluid.bInWater && bOnGround) // :256-263: isInWater -> setAirSupply(300) (:257, air is not render state); else onGround -> hop
		{
			(void)R.RandStream.GetFraction(); (void)R.RandStream.GetFraction(); // :259 the hop consumes nextFloat twice (x then z, left to right); the hop velocity is motion, already in R.Delta; the discards keep the client random stream aligned for the spikes roll (:205) and the constructor tail (:66)
			GuiYaw = R.RandStream.GetFraction() * 360.0f; // :260 setYRot(random.nextFloat() * 360); setOnGround(false)/needsSync (:261-262) are server-side state
		}
		if (NewTarget != 0) GuiYaw = R.HeadYaw; // :265-267 hasActiveAttackTarget -> yRot = yHeadRot
		GuiEyePrev = GuiEyeCur; GuiEyeCur = R.Pos; // getEyePosition lerps xo/yo/zo -> x/y/z per axis (Entity.java:2038-2043); the eye height is added at Extract
	}
	else if (Type == TEXT("shulker")) // Shulker.java:172-198 tick, :231-240 updatePeekAmount, :330-353 setPos
	{
		const FVector CurBlk(FMath::FloorToDouble(R.Pos.X), FMath::FloorToDouble(R.Pos.Y), FMath::FloorToDouble(R.Pos.Z)); // blockPosition() (:332)
		if (!bShInit) { bShInit = true; ShPrevBlk = CurBlk; } // the teleport check (:339) needs the previous block; Java guards with tickCount != 0, ours is already ++'d
		else if (CurBlk != ShPrevBlk && (!bShHasOldAttach || CurBlk != ShOldAttach)) { ShOldAttach = ShPrevBlk; bShHasOldAttach = true; ShTeleportInterp = 6; } // :341-349 block changed -> clientOldAttachPosition = old block, interp = 6 (the peek reset :342-343 arrives via the next sync)
		ShPrevBlk = CurBlk; ShCurBlk = CurBlk;
		ShPeekO = ShPeek; // :232 updatePeekAmount, called from tick (:179) on both sides
		const float RawPeek = (float)MetaI(MCKey::Shulker::DATA_PEEK_ID) * 0.01f; // :233 synced key 17 * 0.01F
		if (ShPeek != RawPeek) ShPeek = ShPeek < RawPeek ? FMath::Min(ShPeek + 0.05f, RawPeek) : FMath::Max(ShPeek - 0.05f, RawPeek); // :238 Mth.approach(peek, target, 0.05F)
		if (ShTeleportInterp > 0) --ShTeleportInterp; else bShHasOldAttach = false; // :183-189 client tick: interp-- else clientOldAttachPosition = null
		ShHead = R.HeadYaw; // ShulkerRenderer.java:65 yHeadRot, no lerp
		const FMCMetaValue* ColorV = R.Metadata.Find(MCKey::Shulker::DATA_COLOR_ID); ShColor = ColorV ? ColorV->IntVal : 16; // :144 DATA_COLOR_ID defaults (byte)16 = no colour; the shulker_<colour> texture is BaseTexture (MCEntityRender.cpp:290)
		ShAttachFace = MetaI(MCKey::Shulker::DATA_ATTACH_FACE_ID); // :142 synced key 16, default Direction.DOWN = 0
	}
	else if (Type == TEXT("phantom")) PhaFlapOffset = R.Eid * 3; // Phantom.java:105-107 getUniqueFlapTickOffset = getId() * 3, added to ageInTicks at PhantomRenderer.java:30
	else if (Type == TEXT("warden")) // Warden.java:247-282 tick, :303-315 events, :346-364 pose sync
	{
		for (uint8 E : R.Events) // :303-315 handleEntityEvent
		{
			if (E == 4) { WarRoar.bOn = false; WarAttack = { TickCount, true }; } // :305-307 roarAnimationState.stop() + attackAnimationState.start(tickCount)
			else if (E == 61) WarTendril = 10; // :308-309 tendrilAnimation = 10
			else if (E == 62) WarSonic = { TickCount, true }; // :310-311 sonicBoomAnimationState.start(tickCount)
		}
		const int32 Delay = 40 - (int32)FMath::FloorToFloat(FMath::Clamp((float)MetaI(MCKey::Warden::CLIENT_ANGER_LEVEL) / 80.0f, 0.0f, 1.0f) * 30.0f); // :317-320 getHeartBeatDelay = 40 - Mth.floor(clamp(clientAnger / ANGRY.getMinimumAnger() = 80, 0, 1) * 30)
		if (TickCount % Delay == 0) WarHeart = 10; // :257-262 heartbeat, set before the HeartO copy below (the sound is client-local)
		WarTendrilO = WarTendril; if (WarTendril > 0) --WarTendril; // :264-267
		WarHeartO = WarHeart; if (WarHeart > 0) --WarHeart; // :269-272
		const int32 NewPose = MetaI(MCKey::Entity::DATA_POSE); // the cache stands in for onSyncedDataUpdated (:345-364), which fires once per change
		if (NewPose != WarPrevPose)
		{
			WarPrevPose = NewPose;
			if (NewPose == 13) WarEmerge = { TickCount, true }; // EMERGING (Pose.java:23) :349-351, plain start, no stops
			if (NewPose == 14) WarDigging = { TickCount, true }; // DIGGING (Pose.java:24) :352-354
			if (NewPose == 11) WarRoar = { TickCount, true }; // ROARING (Pose.java:21) :355-357
			if (NewPose == 12) WarSniff = { TickCount, true }; // SNIFFING (Pose.java:22) :358-360
		}
	}
	else if (Type == TEXT("breeze")) // Breeze.java:94-112 pose sync, :114-119 resetAnimations, :121-150 tick
	{
		const int32 NewPose = MetaI(MCKey::Entity::DATA_POSE); // the cache stands in for onSyncedDataUpdated (:94-112)
		if (NewPose != BrePrevPose)
		{
			BrePrevPose = NewPose;
			BreShoot.bOn = false; BreIdle.bOn = false; BreInhale.bOn = false; BreLongJump.bOn = false; // :114-119 resetAnimations (slide is NOT stopped)
			if (NewPose == 16 && !BreShoot.bOn) BreShoot = { TickCount, true }; // SHOOTING (Pose.java:26) :100-102 startIfStopped
			if (NewPose == 17 && !BreInhale.bOn) BreInhale = { TickCount, true }; // INHALING (Pose.java:27) :103-105
			if (NewPose == 15 && !BreSlide.bOn) BreSlide = { TickCount, true }; // SLIDING (Pose.java:25) :106-108
		}
		if (NewPose == 6 && !BreLongJump.bOn) BreLongJump = { TickCount, true }; // :133-135 tick: LONG_JUMPING (Pose.java:16) startIfStopped
		if (!BreIdle.bOn) BreIdle = { TickCount, true }; // :138 idle.startIfStopped(tickCount) every tick
		if (NewPose != 15 && BreSlide.bOn) { BreSlideBack = { TickCount, true }; BreSlide.bOn = false; } // :140-141 pose != SLIDING && slide.isStarted() -> slideBack.start + slide.stop
	}
	else if (Type == TEXT("creaking")) // Creaking.java:214-241 aiStep, :243-261 tick, :281-285 setupAnimationStates, :328-339 events, :408-414 checkEyeBlink
	{
		for (uint8 E : R.Events) { if (E == 66) CreInvulnTicks = 8; else if (E == 4) CreAttackTicks = 15; } // :330-335 handleEntityEvent (INVULNERABILITY_ANIMATION_DURATION 8 :74, ATTACK_ANIMATION_DURATION 15 :64)
		if (CreInvulnTicks > 0) --CreInvulnTicks; // :216-218 aiStep
		if (CreAttackTicks > 0) --CreAttackTicks; // :220-222 aiStep
		bCreTearingDown = MetaI(MCKey::Creaking::IS_TEARING_DOWN) != 0; // :400-402 isTearingDown, synced key 18; the renderer reads it at Extract (CreakingRenderer.java:42-48)
		bCreActive = MetaI(MCKey::Creaking::IS_ACTIVE) != 0; // :508-510 isActive, synced key 17
		if (CreAttackTicks > 0) { if (!CreAttackClock.bOn) CreAttackClock = { TickCount, true }; } else CreAttackClock.bOn = false; // :282 animateWhen(attackAnimationRemainingTicks > 0, tickCount) = startIfStopped/stop (AnimationState.java:19-25)
		if (CreInvulnTicks > 0) { if (!CreInvulnClock.bOn) CreInvulnClock = { TickCount, true }; } else CreInvulnClock.bOn = false; // :283 animateWhen(invulnerabilityAnimationRemainingTicks > 0)
		if (bCreTearingDown) { if (!CreDeathClock.bOn) CreDeathClock = { TickCount, true }; } else CreDeathClock.bOn = false; // :284 deathAnimationState.animateWhen(isTearingDown(), tickCount)
		const FMCMetaValue* CanMove = R.Metadata.Find(MCKey::Creaking::CAN_MOVE); bCreCanMove = !CanMove || CanMove->IntVal != 0; // :122 CAN_MOVE defaults true; the record only carries synced keys
		if (R.DeathTime > CreNextFlicker) { CreNextFlicker = R.DeathTime + R.RandStream.RandRange(bCreGlowing ? 2 : R.DeathTime / 4, bCreGlowing ? 8 : R.DeathTime / 2); bCreGlowing = !bCreGlowing; } // :408-414 checkEyeBlink, called from tick (:259)
		// CreakingBodyRotationControl.clientTick (Creaking.java:517-528) gates the WHOLE BodyRotationControl off while
		// CAN_MOVE is false, but the common port in FMCLivingVisual::Tick (MCEntityRender.cpp:147-152) runs for every
		// mob, so a frozen creaking would keep swivelling its body toward the head. Mirror it here (guardian-only fields
		// repurposed: GuiSyncYaw = Body, GuiYaw = LastStableHead, GuiAttackTime = HeadStable, GuiTarget = frozen flag)
		// and pin S.bodyRot in Extract. CreakingJumpControl's frozen setJumping(false) (:530-543) has no creaking-jump
		// consumer in this project.
		if (!bGuiInit) { bGuiInit = true; GuiSyncYaw = R.GetRenderYaw(); GuiYaw = R.GetRenderHeadYaw(); GuiAttackTime = 0; } // creation copies Body = BodyO = YRot and LastStableHead = Head (MCEntityRender.cpp:138)
		GuiTarget = bCreCanMove ? 0 : 1;
		if (bCreCanMove)
		{
			const float CreYRot = R.GetRenderYaw(), CreHead = R.GetRenderHeadYaw(); // the same inputs the common port reads (MCEntityRender.cpp:134)
			const double Flat = Moved.X * Moved.X + Moved.Z * Moved.Z; // D = render-pos delta, passed in as Moved (MCEntityRender.cpp:145)
			const auto CreRotate = [](float Base, float Target, float Max) { return Target - FMath::Clamp(mcm::Mth::wrapDegrees(Target - Base), -Max, Max); }; // Mth.rotateIfNecessary (MCEntityRender.cpp:54)
			if (Flat > 2.5000003E-7f) { GuiSyncYaw = CreYRot; GuiYaw = CreRotate(CreHead, GuiSyncYaw, 75.0f); GuiAttackTime = 0; } // :149 moving: Body = YRot, Head = rotateHeadIfNecessary(Head, Body, 75), LastStableHead = Head, HeadStable = 0
			else if (FMath::Abs(CreHead - GuiYaw) > 15.0f) { GuiAttackTime = 0; GuiYaw = CreHead; GuiSyncYaw = CreRotate(GuiSyncYaw, CreHead, 75.0f); } // :150 head moved > 15: Body = rotateBodyIfNecessary(Body, Head, 75)
			else if (++GuiAttackTime > 10) GuiSyncYaw = CreRotate(GuiSyncYaw, CreHead, 75.0f * (1.0f - FMath::Clamp((GuiAttackTime - 10) / 10.0f, 0.0f, 1.0f))); // :151 head stable > 10: the max angle fades to 0, Body converges to Head
		}
	}
	// giant: GiantMobRenderer.java:31-34 adds nothing beyond the common extract; the humanoid state is set by FMCLivingVisual::Extract (MCEntityRender.cpp:173, :243)
	else if (Type == TEXT("armor_stand")) // ArmorStand.java:75 MARKER, :348-356 event 32, :91 lastHit
	{
		bArmMarker = (MetaI(MCKey::ArmorStand::DATA_CLIENT_FLAGS) & 16) != 0; // ArmorStand.java:75 MARKER flag 16, :526-528 isMarker; synced key 15
		for (uint8 E : R.Events) { if (E == 32) R.ArmLastHit = FMCEnvironment::Get().GetGameTime(); } // :348-356 handleEntityEvent id 32 client-side: lastHit = level().getGameTime() (the hit sound is MCEntityEvents.cpp:169-175)
		PlaYaw = (float)(FMCEnvironment::Get().GetGameTime() - R.ArmLastHit); // the wiggle base (ArmorStandRenderer.java:65 gameTime - lastHit) into the repurposed PlaYaw: one instance per entity (MCMobStateG.h:5) and an armor stand never reaches the player branch, so the field is free; Extract adds the partial
	}
	else // player / mannequin: Avatar.java:38-39 keys 15/16, LivingEntity.java:2851-2855 fallFlyTicks
	{
		PlaId = R.Eid; // AvatarRenderer.java:175 state.id = entity.getId()
		PlaCustomisation = MetaI(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION); // key 16, the show* masks are read at Extract (:164-170)
		PlaArrow = MetaI(MCKey::LivingEntity::DATA_ARROW_COUNT_ID); PlaStinger = MetaI(MCKey::LivingEntity::DATA_STINGER_COUNT_ID); // AvatarRenderer.java:161-162, synced keys 12/13 (LivingEntity.java:195-196)
		PlaFallFlyTicks = (MetaI(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 128) != 0 ? PlaFallFlyTicks + 1 : 0; // LivingEntity.java:2851-2855, isFallFlying = shared flag 7 (:3636-3638)
		CloakPos = R.GetRenderPos(); CloakPosO = CloakPos - Moved; CloakWalkO = CloakWalk; CloakO = Cloak; // ClientAvatarState.tick runs before the player moves
		for (int32 i = 0; i < 3; ++i) { const double Dc = CloakPosO[i] - Cloak[i]; if (Dc > 10.0 || Dc < -10.0) CloakO[i] = Cloak[i] = CloakPosO[i]; else Cloak[i] += Dc * 0.25; } // moveCloak
		bOwnAvatar = GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == R.Uuid; if (bOwnAvatar) CloakWalk += (float)FMath::Sqrt(Moved.X * Moved.X + Moved.Z * Moved.Z) * 0.6f; // LocalPlayer.move :1000; other players never add to it
		CloakBobO = CloakBob; if (Type == TEXT("player")) { const float To = bOnGround && MetaI(MCKey::Entity::DATA_POSE) != 3 && MetaI(MCKey::Entity::DATA_POSE) != 7 ? (float)FMath::Min(0.1, FMath::Sqrt(R.Delta.X * R.Delta.X + R.Delta.Z * R.Delta.Z)) : 0.0f; CloakBob += (To - CloakBob) * 0.4f; if (R.Vehicle) { CloakBobO = CloakBob; CloakBob = 0.0f; } } // updateBob; AbstractClientPlayer.rideTick: resetBob
		PlaMvO = PlaMv; PlaMv = R.Delta; // extractFlightData lerps deltaMovementOnPreviousTick -> getDeltaMovement (AvatarRenderer.java:194)
		PlaYaw = R.Yaw; PlaPitch = R.Pitch; // getViewVector(pt) (:193); the player never changes yRot/xRot in aiStep, so yRotO == yRot (commonTick :525)
		PlaUuid = R.Uuid; // for the tab list isSpectator lookup at Extract (AvatarRenderer.java:163)
		ElyRotXO = ElyRotX; ElyRotYO = ElyRotY; ElyRotZO = ElyRotZ; // ElytraAnimationState.java:22-24 rotXOld/rotYOld/rotZOld = rotX/rotY/rotZ; tick() runs every LivingEntity tick (LivingEntity.java:2862), the humanoids here (player/mannequin/giant) are the ones HumanoidMobRenderer.java:81-83 reads
		float ElyTargetX = (float)(UE_PI / 12.0), ElyTargetY = 0.0f, ElyTargetZ = (float)(-UE_PI / 12.0); // ElytraAnimationState.java:44-46 else targets PI/12, 0, -PI/12
		if ((MetaI(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 128) != 0) // :28 isFallFlying, shared flag 7 (LivingEntity.java:3636-3638), the same source as PlaFallFlyTicks above
		{
			float ElyRatio = 1.0f; // :29 ratio = 1.0F
			if (R.Delta.Y < 0.0 && R.Delta.Size() >= 1.0E-5) ElyRatio = 1.0f - (float)FMath::Pow(-(double)R.Delta.Y / R.Delta.Size(), 1.5); // :31-33 falling: ratio = 1 - (-normalizedVec.y)^1.5, normalizedVec = getDeltaMovement().normalize() (:30, :32)
			ElyTargetX = (float)(UE_PI / 12.0) + ((float)(UE_PI / 9.0) - (float)(UE_PI / 12.0)) * ElyRatio; // :36 Mth.lerp(ratio, PI/12, PI/9)
			ElyTargetZ = (float)(-UE_PI / 12.0) + ((float)(-UE_PI / 2.0) - (float)(-UE_PI / 12.0)) * ElyRatio; // :37 Mth.lerp(ratio, -PI/12, -PI/2); targetYRot stays 0 (:38)
		}
		else if (MetaI(MCKey::Entity::DATA_POSE) == 5) { ElyTargetX = (float)(UE_PI * 2.0 / 9.0); ElyTargetZ = (float)(-UE_PI / 4.0); ElyTargetY = 0.08726646f; } // :39-42 isCrouching = hasPose(Pose.CROUCHING) (Entity.java:2797-2799), synced pose 5: targets 2PI/9, -PI/4, 0.08726646F
		ElyRotX += (ElyTargetX - ElyRotX) * 0.3f; ElyRotY += (ElyTargetY - ElyRotY) * 0.3f; ElyRotZ += (ElyTargetZ - ElyRotZ) * 0.3f; // :49-51 rot += (target - rot) * 0.3F, 20 Hz
	}
}

void FMCMobStateG::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)AgeInTicks; // the phantom offset is added onto the common extractor's S.flapTime (MCEntityRender.cpp:155); every renderer here copies the AnimationStates verbatim
	auto L = [Partial](float O, float N) { return O + (N - O) * Partial; }; // Mth.lerp (MCMobStateB.cpp:140 precedent)
	if (Type == TEXT("ravager")) // RavagerRenderer.java:24-33
	{
		S.stunnedTicksRemaining = RavStunnedTick > 0 ? (float)RavStunnedTick - Partial : 0.0f; // :26
		S.attackTicksRemaining = RavAttackTick > 0 ? (float)RavAttackTick - Partial : 0.0f; // :27
		S.roarAnimation = RavRoarTick > 0 ? (20.0f - (float)RavRoarTick + Partial) / 20.0f : 0.0f; // :28-32
	}
	else if (Type == TEXT("vex")) S.isCharging = (VexFlags & 1) != 0; // VexRenderer.java:36; bit 1 of the synced DATA_FLAGS_ID (Vex.java:51, read at :169-171)
	else if (Type == TEXT("guardian") || Type == TEXT("elder_guardian")) // GuardianRenderer.java:157-179
	{
		S.spikesAnimation = L(GuiSpikesO, GuiSpikes); S.tailAnimation = L(GuiTailO, GuiTail); // :159-160; the getters lerp the animators (Guardian.java:277-283)
		const float Eye = MCEntity_TypeEyeHeight(Type); // getEyeHeight (Entity.java:3588): the guardian builder eyeHeight 0.425 (EntityTypes.java:523), Q485b MCEyeHeight.cpp
		S.eyePosition = { L(GuiEyePrev.X, GuiEyeCur.X), L(GuiEyePrev.Y, GuiEyeCur.Y) + Eye, L(GuiEyePrev.Z, GuiEyeCur.Z) }; // getEyePosition lerps xo/yo/zo -> x/y/z per axis (Entity.java:2038-2043)
		S.eyeHeight = Eye; // EntityRenderer.java:171 GuardianRenderer.java:69
		const float YawNow = mcm::Mth::rotLerp(Partial, GuiSyncYaw, GuiYaw), PitchNow = GuiPitch; // getViewVector(pt) (Entity.java:1988-1990): yRot lerps yRotO -> yRot (:2008-2010), xRot has no change to lerp (:2004-2006)
		const double YawRad = (double)YawNow * (UE_PI / 180.0), PitchRad = (double)PitchNow * (UE_PI / 180.0); // realYRot/realXRot (Entity.java:2013-2014)
		S.lookDirection = { -mcm::Mth::sin(YawRad) * mcm::Mth::cos(PitchRad), -mcm::Mth::sin(PitchRad), mcm::Mth::cos(YawRad) * mcm::Mth::cos(PitchRad) }; // calculateViewVector (Entity.java:2016-2020)
		const UMCConnection* GuiConn = MCSound_Connection(); // getEntityToLookAt (:181-184): the active attack target, else the camera entity (the local player, FMCEntityStore.PlayerEid MCEntityStore.h:166)
		const FMCEntityRecord* GuiLook = GuiConn ? GuiConn->EntityStore.Find(GuiTarget != 0 ? GuiTarget : GuiConn->EntityStore.PlayerEid) : nullptr;
		S.hasLookTarget = GuiLook != nullptr; // :162-169/:166-168: null target -> lookDirection/lookAtPosition null; the camera fallback is never null client-side (:181-184)
		if (GuiLook)
		{
			const FVector GuiRP = GuiLook->GetRenderPos(); // getEyePosition (:165) lerps xOld->x per axis; the render position is the project's interpolated stand-in (MCEntityStore.h:140)
			const float GuiEye = MCEntity_EyeHeight(*GuiLook); // getEyeHeight (Entity.java:3588) of the look-at target, Q485b MCEyeHeight.cpp
			S.lookAtPosition = { GuiRP.X, GuiRP.Y + GuiEye, GuiRP.Z }; // :165 lookAtEntity.getEyePosition(partialTicks), the eye tracked by GuardianModel.java:106-116 (MCEntityPoses.generated.cpp:3868-3883)
		}
		if (GuiTarget != 0)
		{
			S.attackScale = ((float)GuiAttackTime + Partial) / 80.0f; S.attackTime = (float)GuiAttackTime + Partial; // :173-174; getters (Guardian.java:285-291), duration ATTACK_TIME 80 (:48, :109-111)
			// :175 attackTargetPosition = getPosition(targetEntity, targetEntity.getBbHeight() * 0.5, partialTicks): lerp xOld->x per axis, y + half the bounding-box height (:56-61).
			// RenderState has no attackTargetPosition field, so it rides in beamOffset (MCModelRuntime.h:171, documented dragon-only; the dragon reads it only in its own branch, MCMobLayers.cpp:480).
			const UMCConnection* GuiAC = MCSound_Connection();
			const bool bGuiSelf = GuiAC && GuiTarget == GuiAC->JoinGamePlayerId; // the own player is not in EntityStore: GMCPlayer (MCMobStateF.cpp:91 / MCEntityActor.cpp:844 precedent)
			const FMCEntityRecord* GuiTR = !bGuiSelf && GuiAC ? GuiAC->EntityStore.Find(GuiTarget) : nullptr;
			if (bGuiSelf || GuiTR)
			{
				const FVector GuiTP = bGuiSelf ? FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial) : GuiTR->GetRenderPos(); // :57-59 lerp xOld->x, yOld->y, zOld->z; GetRenderPos is the interpolated stand-in (MCEntityStore.h:140, the GuiRP line above), GMCPlayer lerps PrevPos->Pos (MCEntityActor.cpp:844 precedent)
				const float GuiTH = bGuiSelf ? GMCPlayer.Height() : FMCGameplayData::Get().EntitySize(GuiTR->TypeName.StartsWith(TEXT("minecraft:")) ? GuiTR->TypeName : TEXT("minecraft:") + GuiTR->TypeName).Y; // :175 getBbHeight(); the height table follows the GuiH prefix guard above
				S.beamOffset = { GuiTP.X, GuiTP.Y + GuiTH * 0.5, GuiTP.Z }; // :58 the y gets the yOffset = bbHeight * 0.5 (:175)
				S.hasBeamOffset = true; // :172 targetEntity != null
			}
			else S.hasBeamOffset = false; // :177 the target entity is gone -> attackTargetPosition null
		}
		else S.hasBeamOffset = false; // :176-178 no active attack target -> attackTargetPosition null
	}
	else if (Type == TEXT("shulker")) // ShulkerRenderer.java:60-68
	{
		S.peekAmount = L(ShPeekO, ShPeek); // :64 getClientPeekAmount lerps currentPeekAmount/O (Shulker.java:517-519)
		S.color = ShColor; // :63 the raw synced byte, 16 = no colour (:144)
		S.yHeadRot = ShHead; // :65 yHeadRot, no lerp
		S.yBodyRot = 0.0f; // :66 clientTick is a no-op (Shulker.java:649-657) and recreateFromPacket sets yBodyRot = 0 (:524-525)
		S.attachFace = ShAttachFace; // :67 the synced Direction ordinal (:142, default DOWN = 0)
		if (bShHasOldAttach && ShTeleportInterp > 0) // :543 both guards: clientOldAttachPosition != null && clientSideTeleportInterpolation > 0
		{
			const double Scale = FMath::Square((double)(ShTeleportInterp - Partial) / 6.0); // :544-545 ((interp - partial) / 6.0)^2; getScale() is not synced and stays 1.0 (:546)
			S.offsetX = (float)(-(ShCurBlk.X - ShOldAttach.X) * Scale); S.offsetY = (float)(-(ShCurBlk.Y - ShOldAttach.Y) * Scale); S.offsetZ = (float)(-(ShCurBlk.Z - ShOldAttach.Z) * Scale); // :548-551 renderOffset = -(currentPos - clientOldAttachPosition) * scale
		}
	}
	else if (Type == TEXT("warden")) // WardenRenderer.java:70-80
	{
		S.tendrilAnimation = L(WarTendrilO, WarTendril) / 10.0f; // :72 getTendrilAnimation (Warden.java:322-324)
		S.heartAnimation = L(WarHeartO, WarHeart) / 10.0f; // :73 getHeartAnimation (Warden.java:326-328)
		S.roarAnimationState = WarRoar; S.sniffAnimationState = WarSniff; S.emergeAnimationState = WarEmerge; S.diggingAnimationState = WarDigging; S.attackAnimationState = WarAttack; S.sonicBoomAnimationState = WarSonic; // :74-79 copyFrom
	}
	else if (Type == TEXT("breeze")) // BreezeRenderer.java:28-36
	{
		S.idle = BreIdle; S.shoot = BreShoot; S.slide = BreSlide; S.slideBack = BreSlideBack; S.inhale = BreInhale; S.longJump = BreLongJump; // :30-35 copyFrom
	}
	else if (Type == TEXT("creaking")) // CreakingRenderer.java:37-51
	{
		S.attackAnimationState = CreAttackClock; S.invulnerabilityAnimationState = CreInvulnClock; S.deathAnimationState = CreDeathClock; // :39-41 copyFrom
		if (bCreTearingDown) { S.deathTime = 0.0f; S.hasRedOverlay = false; S.eyesGlowing = bCreGlowing; } // :42-45 isTearingDown: deathTime 0, no red overlay, eyes = hasGlowingEyes (Creaking.java:404-406)
		else S.eyesGlowing = bCreActive; // :46-48 else the eyes follow isActive (Creaking.java:508-510)
		S.canMove = bCreCanMove; // :50 canMove(), synced key 16 (Creaking.java:122 default true)
		if (GuiTarget != 0) // CreakingBodyRotationControl.clientTick gate (Creaking.java:517-528): frozen, so pin the body at the mirrored value from Tick instead of the common Body that keeps easing toward the head (MCEntityRender.cpp:147-152); while frozen yBodyRotO == yBodyRot in Java (commonTick :525), so no lerp
		{
			const float CreHeadRot = mcm::Mth::wrapDegrees(S.yRot + S.bodyRot); // recover the lerped HeadRot the common extractor computed (S.yRot = wrap(HeadRot - bodyRot), MCEntityRender.cpp:196)
			S.bodyRot = GuiSyncYaw; S.yRot = mcm::Mth::wrapDegrees(CreHeadRot - S.bodyRot);
		}
	}
	else if (Type == TEXT("phantom")) S.flapTime += (float)PhaFlapOffset; // PhantomRenderer.java:30 flapTime = getUniqueFlapTickOffset() + ageInTicks; the common extractor already set flapTime = Age + Pt and size from ID_SIZE (MCEntityRender.cpp:155)
	else if (Type == TEXT("armor_stand")) { S.isMarker = bArmMarker; S.wiggle = PlaYaw + Partial; } // ArmorStandRenderer.java:55 isMarker; :65 state.wiggle = (float)(getGameTime() - lastHit) + partialTicks, the base ticked into PlaYaw (MCMobStateG.cpp armor_stand Tick); yRot/isSmall/showArms/showBasePlate/poses are already set by the common extractor (MCEntityRender.cpp:149-154, the wiggle pin :211 is overridden here)
	else // player / mannequin: AvatarRenderer.java:155-204
	{
		S.id = PlaId; // :175 state.id = entity.getId()
		S.arrowCount = PlaArrow; S.stingerCount = PlaStinger; // :161-162 getArrowCount/getStingerCount, synced keys 12/13 (LivingEntity.java:195-196)
		S.fallFlyingTimeInTicks = (float)PlaFallFlyTicks + Partial; // :192 getFallFlyingTicks() + partialTicks (LivingEntity.java:3645-3647)
		S.showHat = (PlaCustomisation & 64) == 64; S.showJacket = (PlaCustomisation & 2) == 2; // :164-170 isModelPartShown (Avatar.java:61-63); the masks are 1 << bit (PlayerModelPart.java:8-14, :22-27)
		S.showLeftPants = (PlaCustomisation & 16) == 16; S.showRightPants = (PlaCustomisation & 32) == 32;
		S.showLeftSleeve = (PlaCustomisation & 4) == 4; S.showRightSleeve = (PlaCustomisation & 8) == 8; S.showCape = (PlaCustomisation & 1) == 1;
		const FMCTabList::FEntry* SpecTab = Type == TEXT("player") ? GMCHud.Tab.Known(PlaUuid) : nullptr; // AvatarRenderer.java:163 Player.java:1652-1654, Entity.java:346-348
		S.showExtraEars = SpecTab && SpecTab->Name == TEXT("deadmau5"); // AbstractClientPlayer.java:26
		{ // extractCapeState (:206-224)
			const double Dx = L(CloakO.X, Cloak.X) - L(CloakPosO.X, CloakPos.X), Dy = L(CloakO.Y, Cloak.Y) - L(CloakPosO.Y, CloakPos.Y), Dz = L(CloakO.Z, Cloak.Z) - L(CloakPosO.Z, CloakPos.Z), Yb = S.bodyRot * (UE_PI / 180.0), Fx = FMath::Sin(Yb), Fz = -FMath::Cos(Yb); const float Fly = FMath::Clamp(S.fallFlyingTimeInTicks * S.fallFlyingTimeInTicks / 100.0f, 0.0f, 1.0f);
			S.capeFlap = FMath::Clamp((float)Dy * 10.0f, -6.0f, 32.0f); S.capeLean = FMath::Clamp((float)(Dx * Fx + Dz * Fz) * 100.0f * (1.0f - (PlaFallFlyTicks > 0 ? Fly : 0.0f)), 0.0f, 150.0f); S.capeLean2 = FMath::Clamp((float)(Dx * Fz - Dz * Fx) * 100.0f, -20.0f, 20.0f);
			S.capeFlap += FMath::Sin((float)L(CloakWalkO, CloakWalk) * 6.0f) * 32.0f * (float)L(CloakBobO, CloakBob);
		}
		S.isSpectator = SpecTab && SpecTab->GameMode == 3; // hides every layer (AvatarRenderer.java:65-67) and the body parts (PlayerModel.java:106-111), leaving the head
		S.elytraRotX = L(ElyRotXO, ElyRotX); S.elytraRotY = L(ElyRotYO, ElyRotY); S.elytraRotZ = L(ElyRotZO, ElyRotZ); // HumanoidMobRenderer.java:81-83 getRotX/Y/Z(partialTicks); ElytraAnimationState.java:54-64 Mth.lerp(partial, rotOld, rot)
		const FVector Mv(L(PlaMvO.X, PlaMv.X), L(PlaMvO.Y, PlaMv.Y), L(PlaMvO.Z, PlaMv.Z)); // :194 deltaMovementOnPreviousTick.lerp(getDeltaMovement(), partial)
		const double YawRad = (double)PlaYaw * (UE_PI / 180.0), PitchRad = (double)PlaPitch * (UE_PI / 180.0); // getViewVector(pt) (:193): yRotO == yRot and xRotO == xRot for the player, so both lerps are identities
		const mcm::Vec3 Look = { -mcm::Mth::sin(YawRad) * mcm::Mth::cos(PitchRad), -mcm::Mth::sin(PitchRad), mcm::Mth::cos(YawRad) * mcm::Mth::cos(PitchRad) }; // calculateViewVector (Entity.java:2016-2020)
		const double LookH = Mv.X * Mv.X + Mv.Z * Mv.Z, LookH2 = Look.x * Look.x + Look.z * Look.z; // movement.horizontalDistanceSqr / lookAngle.horizontalDistanceSqr (:195)
		if (LookH > 1.0E-5 && LookH2 > 1.0E-5) // :195 both above the epsilon
		{
			S.shouldApplyFlyingYRot = true; // :196
			const double Dot = (Mv.X * Look.x + Mv.Z * Look.z) / FMath::Sqrt(LookH * LookH2); // :197 the normalized horizontal vectors' dot product
			const double Sign = Mv.X * Look.z - Mv.Z * Look.x; // :198 the horizontal cross product's y component
			S.flyingYRot = (float)(mcm::Math::signum(Sign) * FMath::Acos(FMath::Min(1.0, FMath::Abs(Dot)))); // :199 signum(sign) * acos(min(1.0, |dot|))
		}
		else { S.shouldApplyFlyingYRot = false; S.flyingYRot = 0.0f; } // :200-203
	}
	// Renderer fields not in RenderState or unresolvable from the record: the guardian attackTargetPosition (GuardianRenderer.java:175) has no RenderState field and rides in beamOffset (set above,
	// read by the submit :63-73 beam in MCMobLayers.cpp); shulker getScale is not synced and stays 1.0 (Shulker.java:546), renderOffset is
	// mapped to offsetX/Y/Z; ravager event 69 is server-side particles/knockback only (Ravager.java:261-264); the vex charging texture (VexRenderer.java:25-27) is BaseTexture; giant adds nothing beyond the common extract (GiantMobRenderer.java:31-34); the breeze soundTick whirl sound is
	// client-local (Breeze.java:144-147); the warden clientDiggingParticles is particles only (Warden.java:274-280); the player skin (AvatarRenderer.java:160 client profile), parrotOnLeft/RightShoulder
	// (:173-174 player-info packet; the mannequin is always null, ClientMannequin.java:84-86), showExtraEars (:176 deadmau5 only,
	// AbstractClientPlayer.java:26; the mannequin false, ClientMannequin.java:89-91), capeFlap/capeLean/capeLean2 (:206-224 the client ClientAvatarState interpolated cloak) and the heldOnHead
	// spyglass (:177-183 item resolver) are not derivable here.
}