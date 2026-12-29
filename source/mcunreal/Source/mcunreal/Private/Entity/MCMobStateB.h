// Client-side per-tick state and render-state extraction for the second batch of mobs (Q50c2): the counters their entity
// classes advance at 20 Hz (Bee.updateRollAmount, Parrot.calculateFlapping, Panda sit/lie/roll, PolarBear standingScale,
// Goat ramming, Frog AnimationStates, Axolotl ValueAnimators, Armadillo shell AnimationStates) and what each renderer's
// extractRenderState adds on top of FMCLivingVisual::Extract (MCEntityRender.cpp:132). One instance per entity.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateB
{
	bool FrogJumps() const { return FrogJump.bOn; } // Frog.jumpAnimationState.isStarted()
	static bool Handles(const FString& Type); // "bee".."armadillo" without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

private:
	int32 TickCount = 0; // client entity tickCount, the time base of AnimationState.start (Rabbit.java:463-465 pattern)
	// bee: Bee.java:132-133 rollAmount/O, :353-360 updateRollAmount called from tick (:263) on both sides
	float Roll = 0, RollO = 0; bool bBeeOnGround = false; // :47 BeeRenderer.isOnGround needs onGround && deltaMovement.lengthSqr < 1e-7
	int32 BeeFlags = 0; bool bBeeAngry = false; // cached DATA_FLAGS_ID (:18) and NeutralMob.isAngry from DATA_ANGER_END_TIME (:19)
	// parrot: Parrot.java:124-128 flap counters, :211-227 calculateFlapping
	float Flap = 0, FlapO = 0, FlapSpeed = 0, FlapSpeedO = 0, Flapping = 1.0f;
	bool bParrotOnGround = false; // Parrot.java:444-446 isFlying = !onGround, for ParrotModel.getPose (:151-159)
	bool bParrotParty = false;
	int32 ParrotFlags = 0, ParrotVariant = 0; // cached TamableAnimal DATA_FLAGS_ID sitting bit and Parrot DATA_VARIANT_ID (key 20)
	// turtle: Turtle.java:67-68 synced HAS_EGG / LAYING_EGG booleans
	bool bTurtleOnGround = false, bLayingEgg = false, bTurtleEgg = false; // TurtleRenderer.java:30-32
	bool bTurtleInWater = false; // cached from MCEntity_Fluid once per Tick; TurtleRenderer.java:30 isOnLand = !isInWater && onGround
	// panda: Panda.java client counters (tick :337-390, updateSitAmount/updateOnBackAnimation/updateRollAmount :443-468)
	float Sit = 0, SitO = 0, LieBack = 0, LieBackO = 0, PandaRoll = 0, PandaRollO = 0; int32 RollCounter = 0;
	int32 PandaFlags = 0, PandaVariant = 0, SneezeCounter = 0, PandaUnhappy = 0, PandaEat = 0; bool bPandaHolding = false; // DATA_ID_FLAGS (key 23): sneeze 2, roll 4, sitting 8, onBack 16 (Panda.java:128-146, :203-205); UNHAPPY_COUNTER key 18, EAT_COUNTER key 20
	// polar bear: PolarBear.java:190-212 client tick standing animation, :234-236 getStandingAnimationScale
	float StandScale = 0, StandScaleO = 0; bool bBearStanding = false; // DATA_STANDING_ID key 18 (:226-228)
	// goat: Goat.java:88-89 isLoweringHead/lowerHeadTick, :274-294 events 58/59 + aiStep, :351-354 getRammingXHeadRot
	int32 LowerHeadTick = 0; bool bLoweringHead = false, bGoatBaby = false, bGoatLeftHorn = true, bGoatRightHorn = true; // horn flags default true (Goat.java:86-87, :300-301)
	// frog: Frog.java:197-221 onSyncedDataUpdated on DATA_POSE drives the three AnimationStates, :191 swimIdle in tick
	int32 FrogPrevPose = 0; // cached pose so each change is seen once per tick like the sync callback; LONG_JUMPING 6, CROAKING 8, USING_TONGUE 9 (Pose.java:10-27)
	mcm::AnimClock FrogJump, FrogCroak, FrogTongue, FrogSwimIdle;
	bool bFrogInWater = false; // cached from MCEntity_Fluid once per Tick; Frog.java:191 swimIdle animateWhen(isInWater && !walkAnimation.isMoving()), FrogRenderer.java:25 isSwimming
	// axolotl: Axolotl.java:90-109 four BinaryAnimators (animationLength 10, IN_OUT_SINE) and seven AnimationStates
	int32 DeadTicks = 0, DeadTicksO = 0, InWaterTicks = 0, InWaterTicksO = 0, OnGroundTicks = 0, OnGroundTicksO = 0, MovingTicks = 0, MovingTicksO = 0; // BinaryAnimator.java:6-7 ticks/ticksOld
	bool bAxIsBaby = false, bAxPlayingDead = false, bAxOnGround = false, bAxMoving = false; // Axolotl.java:191, :200 (DATA_PLAYING_DEAD key 19, :320-325), :202, :203/:251
	bool bAxInWater = false; // cached from MCEntity_Fluid once per Tick; Axolotl.java:209-219 baby states and :240-241 adult IN_WATER read isInWater
	int32 AxVariant = 0; float AxPrevPitch = 0, AxPrevYaw = 0; // AxolotlRenderer.java:45 getVariant (key 18); :203 compares xRot/yRot against the previous tick
	mcm::AnimClock AxSwim, AxWalk, AxWalkUnder, AxIdleGround, AxIdleUnderGround, AxIdleUnder, AxPlayDead; // Axolotl.java:94-100
	// armadillo: Armadillo.java:70-75 inStateTicks/peekReceivedClient, :71-73 shell AnimationStates
	int32 ArmState = 0, InStateTicks = 0; bool bArmPeekReceived = false, bArmHideInShell = false; // ARMADILLO_STATE synced key 18 (:67-69); ArmadilloState ids IDLE 0, ROLLING 1, SCARED 2, UNROLLING 3 (:387-411)
	mcm::AnimClock ArmPeek, ArmRollOut, ArmRollUp;
};