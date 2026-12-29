#include "Entity/MCMobStateB.h"
#include "Sound/MCSoundLoops.h" // MCParrot_IsParty
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "World/MCEnvironment.h"

bool FMCMobStateB::Handles(const FString& Type)
{
	return Type == TEXT("bee") || Type == TEXT("parrot") || Type == TEXT("turtle") || Type == TEXT("panda") || Type == TEXT("polar_bear") || Type == TEXT("goat") || Type == TEXT("frog") || Type == TEXT("tadpole") || Type == TEXT("axolotl") || Type == TEXT("armadillo");
}

void FMCMobStateB::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	++TickCount; // client Entity.tickCount, the time base of the AnimationStates
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	if (Type == TEXT("bee"))
	{
		RollO = Roll; // Bee.java:353-360 updateRollAmount, called from tick (:263) on both sides
		if ((MetaI(MCKey::Bee::DATA_FLAGS_ID) & 2) != 0) Roll = FMath::Min(1.0f, Roll + 0.2f); // :505-507 isRolling = flag 2 (synced)
		else Roll = FMath::Max(0.0f, Roll - 0.24f); // :356-358
		bBeeOnGround = bOnGround && Moved.SizeSquared() < (double)1.0E-7; // BeeRenderer.java:47 state.isOnGround
		BeeFlags = MetaI(MCKey::Bee::DATA_FLAGS_ID); // :46 hasStung flag 4, :49 hasNectar flag 8, :505-507 isRolling flag 2
		const FMCMetaValue* Anger = R.Metadata.Find(MCKey::Bee::DATA_ANGER_END_TIME); // Bee.java:398-401 getPersistentAngerEndTime (NeutralMob)
		bBeeAngry = Anger && Anger->LongVal > 0 && Anger->LongVal > FMCEnvironment::Get().GetGameTime(); // NeutralMob.isAngry, same test as the wolf (MCMobStateA.cpp:51-52)
	}
	else if (Type == TEXT("parrot"))
	{
		FlapO = Flap; FlapSpeedO = FlapSpeed; // Parrot.java:212-213 calculateFlapping
		FlapSpeed = FMath::Clamp(FlapSpeed + (!bOnGround && R.Vehicle == 0 ? 4.0f : -1.0f) * 0.3f, 0.0f, 1.0f); // :214-215
		if (!bOnGround && Flapping < 1.0f) Flapping = 1.0f; // :216-218
		Flapping *= 0.9f; // :220
		Flap += Flapping * 2.0f; // :226
		bParrotOnGround = bOnGround; // :444-446 isFlying = !onGround, for the pose
		bParrotParty = MCParrot_IsParty(R.Eid);
		ParrotFlags = MetaI(MCKey::TamableAnimal::DATA_FLAGS_ID); // ParrotModel.getPose sitting bit (TamableAnimal.java:142-144)
		ParrotVariant = MetaI(MCKey::Parrot::DATA_VARIANT_ID); // ParrotRenderer.java:32 via Parrot.java:397-398
	}
	else if (Type == TEXT("turtle"))
	{
		bTurtleInWater = MCEntity_Fluid(R).bInWater; // the water check for TurtleRenderer.java:30 isOnLand, called once per Tick for turtle only
		bTurtleOnGround = bOnGround; bLayingEgg = MetaI(MCKey::Turtle::LAYING_EGG) != 0; bTurtleEgg = MetaI(MCKey::Turtle::HAS_EGG) != 0; // Turtle.java:98-108, synced keys 18/19
	}
	else if (Type == TEXT("panda"))
	{
		const int32 F = MetaI(MCKey::Panda::DATA_ID_FLAGS); PandaFlags = F; // Panda.java:222-224 getFlag reads DATA_ID_FLAGS (key 23)
		const int32 MainGene = MetaI(MCKey::Panda::MAIN_GENE_ID), HiddenGene = MetaI(MCKey::Panda::HIDDEN_GENE_ID); // keys 21/22; byId clamps out of range to 0 (Panda.java:712 ByIdMap OutOfBoundsStrategy.ZERO)
		int32 Gene = FMath::Clamp(MainGene, 0, 6); // :745-747 byId, continuous map with ZERO fallback
		if (Gene == 4 || Gene == 5) Gene = Gene == HiddenGene ? Gene : 0; // :737-743 getVariantFromGenes: recessive BROWN/WEAK (:707-708) shows only when both genes match, else NORMAL
		PandaVariant = Gene;
		SneezeCounter = MetaI(MCKey::Panda::SNEEZE_COUNTER); // :366-374 the client tick increments it too, but the server broadcasts every change and overwrites the local value
		PandaUnhappy = MetaI(MCKey::Panda::UNHAPPY_COUNTER); PandaEat = MetaI(MCKey::Panda::EAT_COUNTER); // keys 18/20, read at Extract (:74, :77)
		SitO = Sit; LieBackO = LieBack; PandaRollO = PandaRoll; // :443-468 updateSitAmount/updateOnBackAnimation/updateRollAmount, called from tick (:386-389)
		if ((F & 8) != 0) Sit = FMath::Min(1.0f, Sit + 0.15f); else Sit = FMath::Max(0.0f, Sit - 0.19f); // :445-449 isSitting = flag 8 (:132-134)
		if ((F & 16) != 0) LieBack = FMath::Min(1.0f, LieBack + 0.15f); else LieBack = FMath::Max(0.0f, LieBack - 0.19f); // :454-458 isOnBack = flag 16 (:140-142)
		if ((F & 4) != 0) ++RollCounter; else RollCounter = 0; // :376-380 isRolling -> handleRoll (:482-485 rollCounter++, at > 32 roll(false) flips the synced flag and the next sync clears it), else reset
		bPandaHolding = !R.Equip[0].IsEmpty(); // PandaHoldsItemLayer via HoldingEntityRenderState.extractHoldingEntityRenderState (PandaRenderer.java:72): heldItem = getMainHandItem, isHoldingItem = !isEmpty
	}
	else if (Type == TEXT("polar_bear"))
	{
		StandScaleO = StandScale; // PolarBear.java:197-202 client tick
		bBearStanding = MetaI(MCKey::PolarBear::DATA_STANDING_ID) != 0; // :226-228 isStanding, synced key 18
		StandScale = FMath::Clamp(StandScale + (bBearStanding ? 1.0f : -1.0f), 0.0f, 6.0f); // :198-202
	}
	else if (Type == TEXT("goat"))
	{
		for (uint8 E : R.Events) { if (E == 58) bLoweringHead = true; else if (E == 59) bLoweringHead = false; } // Goat.java:274-282 handleEntityEvent (ramming start/stop)
		if (bLoweringHead) ++LowerHeadTick; else LowerHeadTick -= 2; // :285-292 aiStep
		LowerHeadTick = FMath::Clamp(LowerHeadTick, 0, 20); // :292 Math.clamp(0, 20)
		bGoatBaby = MetaI(MCKey::AgeableMob::DATA_BABY_ID) != 0; // :352 isBaby for the max ramming rotation
		bGoatLeftHorn = !R.Metadata.Contains(MCKey::Goat::DATA_HAS_LEFT_HORN) || MetaI(MCKey::Goat::DATA_HAS_LEFT_HORN) != 0; bGoatRightHorn = !R.Metadata.Contains(MCKey::Goat::DATA_HAS_RIGHT_HORN) || MetaI(MCKey::Goat::DATA_HAS_RIGHT_HORN) != 0; // both default true (Goat.java:300-301), not sent while unchanged. // Goat.java:304-310, synced keys 19/20
	}
	else if (Type == TEXT("frog"))
	{
		const int32 NewPose = MetaI(MCKey::Entity::DATA_POSE); // the cache stands in for onSyncedDataUpdated (Frog.java:197-221), which fires once per change
		if (NewPose != FrogPrevPose)
		{
			FrogPrevPose = NewPose;
			if (NewPose == 6) FrogJump = { TickCount, true }; else FrogJump.bOn = false; // :201-205 LONG_JUMPING (Pose.java:16) start(tickCount), else stop
			if (NewPose == 8) FrogCroak = { TickCount, true }; else FrogCroak.bOn = false; // :207-211 CROAKING (Pose.java:18)
			if (NewPose == 9) FrogTongue = { TickCount, true }; else FrogTongue.bOn = false; // :213-217 USING_TONGUE (Pose.java:19)
		}
		bFrogInWater = MCEntity_Fluid(R).bInWater; // the water check for Frog.java:191, called once per Tick for frog only
		if (bFrogInWater && WalkSpeed <= 1.0E-5f) { if (!FrogSwimIdle.bOn) FrogSwimIdle = { TickCount, true }; } // :191 animateWhen(isInWater && !walkAnimation.isMoving(), tickCount): true side = startIfStopped (AnimationState.java:19-25); WalkSpeed stands in for walkAnimation.isMoving() (WalkAnimationState.java:44-46 speed > 1e-5), same as the axolotl (:87)
		else FrogSwimIdle.bOn = false; // :191 animateWhen false side = stop
	}
	// tadpole: TadpoleRenderer.java:9-24 adds nothing beyond the base LivingEntityRenderState, so no per-type work
	else if (Type == TEXT("axolotl"))
	{
		bAxIsBaby = MetaI(MCKey::AgeableMob::DATA_BABY_ID) != 0; // :191 baseTick picks tickBabyAnimations vs tickAdultAnimations client side (:190-196)
		bAxPlayingDead = MetaI(MCKey::Axolotl::DATA_PLAYING_DEAD) != 0; // :200 isPlayingDead, synced key 19 (:320-325)
		bAxOnGround = bOnGround; // :202
		bAxInWater = MCEntity_Fluid(R).bInWater; // the water check for Axolotl.java:209-219/:240, called once per Tick for axolotl only
		bAxMoving = WalkSpeed > 1.0E-5f || R.Pitch != AxPrevPitch || R.Yaw != AxPrevYaw; // :203, :251 walkAnimation.isMoving() (WalkAnimationState.java:44-46 speed > 1e-5) || xRot/yRot != previous tick
		AxPrevPitch = R.Pitch; AxPrevYaw = R.Yaw;
		AxVariant = MetaI(MCKey::Axolotl::DATA_VARIANT); // AxolotlRenderer.java:45 getVariant, synced key 18
		auto BTick = [](int32& T, int32& TO, bool bActive) { TO = T; if (bActive) { if (T < 10) ++T; } else if (T > 0) --T; }; // BinaryAnimator.java:18-27 tick; animationLength 10 (Axolotl.java:90-93)
		auto AxSolo = [this](mcm::AnimClock& ToStart) { for (mcm::AnimClock* C : { &AxSwim, &AxWalk, &AxWalkUnder, &AxIdleUnder, &AxIdleUnderGround, &AxIdleGround, &AxPlayDead }) { if (C == &ToStart) { if (!C->bOn) *C = { TickCount, true }; } else C->bOn = false; } }; // :226-234 soloAnimation: startIfStopped(tickCount) on the chosen state, stop on all others (:101-109 ALL_ANIMATIONS)
		if (bAxIsBaby) // :199-224 tickBabyAnimations
		{
			BTick(MovingTicks, MovingTicksO, bAxMoving); // :204
			if (bAxPlayingDead) AxSolo(AxPlayDead); // :205-206
			else if (bAxMoving) // :208
			{
				if (bAxInWater && !bAxOnGround) AxSolo(AxSwim); // :209-210 isInWater && !onGround -> SWIM
				else if (!bAxInWater && bAxOnGround) AxSolo(AxWalk); // :211-212 !isInWater && onGround -> WALK
				else AxSolo(AxWalkUnder); // :213-215 else -> WALK_UNDERWATER
			}
			else if (bAxInWater && !bAxOnGround) AxSolo(AxIdleUnder); // :216-217 isInWater && !onGround -> IDLE_UNDERWATER
			else if (bAxInWater && bAxOnGround) AxSolo(AxIdleUnderGround); // :218-219 isInWater && onGround -> IDLE_UNDERWATER_ON_GROUND
			else AxSolo(AxIdleGround); // :220-222 else -> IDLE_ON_GROUND
		}
		else // :236-253 tickAdultAnimations
		{
			const int32 AxState = bAxPlayingDead ? 0 : bAxInWater ? 1 : bAxOnGround ? 2 : 3; // :237-246 isPlayingDead ? PLAYING_DEAD : isInWater ? IN_WATER : onGround ? ON_GROUND : IN_AIR (ordinals :575-579)
			BTick(DeadTicks, DeadTicksO, AxState == 0); // :248
			BTick(InWaterTicks, InWaterTicksO, AxState == 1); // :249
			BTick(OnGroundTicks, OnGroundTicksO, AxState == 2); // :250
			BTick(MovingTicks, MovingTicksO, bAxMoving); // :251-252
		}
	}
	else if (Type == TEXT("armadillo"))
	{
		const int32 NewState = MetaI(MCKey::Armadillo::ARMADILLO_STATE); // synced enum id (Armadillo.java:67-69); the cache stands in for onSyncedDataUpdated (:118-125), which resets inStateTicks on change
		if (NewState != ArmState) { ArmState = NewState; InStateTicks = 0; }
		for (uint8 E : R.Events) if (E == 64) bArmPeekReceived = true; // :221-224 handleEntityEvent sets peekReceivedClient client side
		switch (ArmState) // :186-217 setupAnimationStates, called from tick (:163-167) before inStateTicks++ (:173)
		{
		case 0: ArmRollOut.bOn = false; ArmRollUp.bOn = false; ArmPeek.bOn = false; break; // IDLE :188-192 stop all three
		case 1: ArmRollOut.bOn = false; if (!ArmRollUp.bOn) ArmRollUp = { TickCount, true }; ArmPeek.bOn = false; break; // ROLLING :193-197 rollUp startIfStopped(tickCount)
		case 2: // SCARED :198-212
			ArmRollOut.bOn = false; ArmRollUp.bOn = false;
			if (bArmPeekReceived) { ArmPeek.bOn = false; bArmPeekReceived = false; } // :201-204
			if (InStateTicks == 0) ArmPeek = { TickCount - 50, true }; // :206-208 start(tickCount) + fastForward(SCARED.animationDuration() = 50 (:400), 1.0F): AnimationState.java:37-41 startTick -= (int)(ticks * timeScale)
			else if (!ArmPeek.bOn) ArmPeek = { TickCount, true }; // :209-211 startIfStopped
			break;
		default: // UNROLLING :213-216
			if (!ArmRollOut.bOn) ArmRollOut = { TickCount, true };
			ArmRollUp.bOn = false; ArmPeek.bOn = false;
			break;
		}
		++InStateTicks; // :173 tick increments after setupAnimationStates
		bArmHideInShell = ArmState == 1 ? InStateTicks > 5 : ArmState == 2 ? true : ArmState == 3 ? InStateTicks < 26 : false; // :102-103 shouldHideInShell(inStateTicks) at render time; per-state bodies :390-410
	}
}

void FMCMobStateB::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)AgeInTicks; // the renderers copy the AnimationStates verbatim; the models apply them with their own age
	auto L = [Partial](float O, float N) { return O + (N - O) * Partial; }; // Mth.lerp
	if (Type == TEXT("bee")) // BeeRenderer.java:43-50
	{
		S.rollAmount = L(RollO, Roll); // :45 Bee.java:349-351 getRollAmount
		S.hasStinger = (BeeFlags & 4) == 0; // :46 hasStinger = !hasStung, Bee.java:497-499 flag 4
		S.isOnGround = bBeeOnGround; // :47
		S.isAngry = bBeeAngry; // :48 NeutralMob.isAngry via DATA_ANGER_END_TIME
		S.hasNectar = (BeeFlags & 8) != 0; // :49 Bee.java:485-487 flag 8
	}
	else if (Type == TEXT("parrot")) // ParrotRenderer.java:30-37
	{
		S.variant = ParrotVariant; // :32 Parrot.java:397-398 getVariant, synced DATA_VARIANT_ID key 20
		const float FlapNow = L(FlapO, Flap), SpeedNow = L(FlapSpeedO, FlapSpeed); // :33-34
		S.flapAngle = (mcm::Mth::sin((double)FlapNow) + 1.0f) * SpeedNow; // :35 Mth.sin takes the angle as double (MCModelRuntime.h:40)
		S.pose = bParrotParty ? 3 : (ParrotFlags & 1) != 0 ? 2 : !bParrotOnGround ? 0 : 1; // ParrotModel.getPose (:151-159): sitting (TamableAnimal.java:142-144) -> SITTING, else isFlying (Parrot.java:444-446); PARTY 3 first (MCParrot_IsParty); Pose ordinals FLYING 0, STANDING 1, SITTING 2 (ParrotModel.java:161-167)
	}
	else if (Type == TEXT("turtle")) // TurtleRenderer.java:28-33
	{
		S.isOnLand = !bTurtleInWater && bTurtleOnGround; // :30 !entity.isInWater() &&
		S.isLayingEgg = bLayingEgg; // :31
		S.hasEgg = !S.isBaby && bTurtleEgg; // :32 !isBaby && hasEgg, synced key 18 (Turtle.java:98-100)
	}
	else if (Type == TEXT("panda")) // PandaRenderer.java:70-84
	{
		S.variant = PandaVariant; // :73 getVariant via Gene.getVariantFromGenes (Panda.java:288-289, :737-743)
		S.isUnhappy = PandaUnhappy > 0; // :74 getUnhappyCounter (synced key 18) > 0
		S.isSneezing = (PandaFlags & 2) != 0; // :75 isSneezing = flag 2 (Panda.java:128-130)
		S.sneezeTime = SneezeCounter; // :76 getSneezeCounter (synced key 19, Panda.java:171-173), no partial (PandaRenderer.java:76)
		S.isEating = PandaEat > 0; // :77 isEating = EAT_COUNTER (key 20) > 0 (Panda.java:148-150)
		S.isScared = PandaVariant == 2 && FMCEnvironment::Get().ThunderLevel() > 0.9f; // :78 isScared = isWorried && level.isThundering (Panda.java:392-394); isWorried = variant WORRIED (:296-297, Gene ordinal 2 at :705); isThundering = getThunderLevel(1.0F) > 0.9 (Level.java:938-940), the same 0.9 test as MCAmbientParticles.cpp:253; the canHaveWeather dimension gate is not mirrored here, as in that precedent
		S.isSitting = (PandaFlags & 8) != 0; // :79 isSitting = flag 8 (Panda.java:132-134)
		S.sitAmount = L(SitO, Sit); // :80 getSitAmount (Panda.java:470-472)
		S.lieOnBackAmount = L(LieBackO, LieBack); // :81 getLieOnBackAmount (Panda.java:474-476)
		S.rollAmount = S.isBaby ? 0.0f : L(PandaRollO, PandaRoll); // :82 isBaby -> 0, else getRollAmount (Panda.java:478-480)
		S.rollTime = RollCounter > 0 ? (float)RollCounter + Partial : 0.0f; // :83 rollCounter > 0 ? rollCounter + partialTicks : 0
		S.isHoldingItem = bPandaHolding; // :72 HoldingEntityRenderState.extractHoldingEntityRenderState: isHoldingItem = !getMainHandItem().isEmpty()
	}
	else if (Type == TEXT("polar_bear")) S.standScale = L(StandScaleO, StandScale) / 6.0f; // PolarBearRenderer.java:27; PolarBear.java:234-236 getStandingAnimationScale = lerp / 6
	else if (Type == TEXT("goat")) // GoatRenderer.java:26-31
	{
		S.hasLeftHorn = bGoatLeftHorn; S.hasRightHorn = bGoatRightHorn; // :28-29 hasLeftHorn/hasRightHorn, synced keys 19/20 (Goat.java:304-310)
		const float MaxRot = bGoatBaby ? 52.5f : 30.0f; // :352 isBaby ? 52.5F : 30.0F
		S.rammingXHeadRot = (float)LowerHeadTick / 20.0f * MaxRot * (float)(UE_PI / 180.0); // :351-353 getRammingXHeadRot = lowerHeadTick / 20.0F * max * PI/180
	}
	else if (Type == TEXT("frog")) // FrogRenderer.java:23-31
	{
		S.isSwimming = bFrogInWater; // :25
		S.jumpAnimationState = FrogJump; S.croakAnimationState = FrogCroak; S.tongueAnimationState = FrogTongue; S.swimIdleAnimationState = FrogSwimIdle; // :26-29 copyFrom
	}
	else if (Type == TEXT("axolotl")) // AxolotlRenderer.java:43-57
	{
		S.variant = AxVariant; // :45 getVariant, synced key 18
		S.playingDeadFactor = mcm::Ease::inOutSine(L(DeadTicksO, DeadTicks) / 10.0f); // :46 BinaryAnimator.getFactor (BinaryAnimator.java:29-32): IN_OUT_SINE(lerp(partialTicks, ticksOld, ticks) / animationLength)
		S.inWaterFactor = mcm::Ease::inOutSine(L(InWaterTicksO, InWaterTicks) / 10.0f); // :47
		S.onGroundFactor = mcm::Ease::inOutSine(L(OnGroundTicksO, OnGroundTicks) / 10.0f); // :48
		S.movingFactor = mcm::Ease::inOutSine(L(MovingTicksO, MovingTicks) / 10.0f); // :49
		S.swimAnimation = AxSwim; S.walkAnimationState = AxWalk; S.walkUnderWaterAnimationState = AxWalkUnder; // :50-52 copyFrom
		S.idleOnGroundAnimationState = AxIdleGround; S.idleUnderWaterOnGroundAnimationState = AxIdleUnderGround; S.idleUnderWaterAnimationState = AxIdleUnder; S.playDeadAnimationState = AxPlayDead; // :53-56
	}
	else if (Type == TEXT("armadillo")) // ArmadilloRenderer.java:27-33
	{
		S.isHidingInShell = bArmHideInShell; // :29 entity.shouldHideInShell() (Armadillo.java:102-103)
		S.peekAnimationState = ArmPeek; S.rollOutAnimationState = ArmRollOut; S.rollUpAnimationState = ArmRollUp; // :30-32 copyFrom
	}
	// Renderer fields with no mcm::RenderState counterpart: frog texture (FrogRenderer.java:30 state.texture, the frog_variant asset
	// path, handled by FMCLivingVisual::BaseTexture MCEntityRender.cpp:276); axolotl texture (AxolotlRenderer.java:34-37, the
	// axolotl_<variant>[_baby] asset, BaseTexture MCEntityRender.cpp:282); panda texture (PandaRenderer.java:61-64, the gene asset
	// map, default Look) and panda heldItem stack (PandaRenderer.java:72 HoldingEntityRenderState, Rec.Equip[0], read by the gear
	// layer, only isHoldingItem is on the state); armadillo texture (ArmadilloRenderer.java:12-13, :19-21, the constant
	// armadillo/armadillo[_baby] asset = the default Look); tadpole sets nothing (TadpoleRenderer.java:9-24).
}