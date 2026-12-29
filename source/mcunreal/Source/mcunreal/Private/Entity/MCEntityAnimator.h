#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// P4F — MC 26.4 entity animation state + setupAnim replica.
//
// Walk state replicates WalkAnimationState (m264 WalkAnimationState.java):
//   speedOld/speed/position; update(targetSpeed, factor, positionScale):
//     speedOld = speed; speed += (target - speed) * factor; position += speed.
// Driver: LivingEntity.updateWalkAnimation (LivingEntity.java:2662-2665):
//   targetSpeed = Mth.min(distance * 4.0F, 1.0F); walkAnimation.update(target, 0.4F, isBaby?3:1)
//   where distance = Mth.length(x-xo, useY? y-yo : 0, z-zo) (calculateEntityAnimation
//   LivingEntity.java:2653-2660). We run one update per 20Hz anim step (controller
//   accumulator) so per-step distance == vanilla per-tick distance.
//
// Chicken flap: Chicken.java aiStep (:117-133):
//   flapSpeed += (onGround ? -1 : 4) * 0.3, clamp 0..1 (:121-122)
//   if (!onGround && flapping < 1) flapping = 1 (:123-125)
//   flapping *= 0.9 (:127); flap += flapping * 2.0 (:133)
//   fields flap/flapSpeed :68-69, flapping = 1.0F :72.
//
// setupAnim formulas (all c264/m264, radians, ADDITIVE to baked init rotations):
//  Quadruped legs (QuadrupedModel.java:68-71):
//    right_hind_leg.xRot = cos(pos*0.6662)*1.4*speed
//    left_hind_leg.xRot  = cos(pos*0.6662+PI)*1.4*speed
//    right_front_leg.xRot= cos(pos*0.6662+PI)*1.4*speed
//    left_front_leg.xRot = cos(pos*0.6662)*1.4*speed
//  Humanoid (HumanoidModel.java:220-227, speedValue=1.0F HumanoidRenderState.java:9):
//    right_arm.xRot = cos(pos*0.6662+PI)*2.0*speed*0.5
//    left_arm.xRot  = cos(pos*0.6662)*2.0*speed*0.5
//    right_leg.xRot = cos(pos*0.6662)*1.4*speed ; left_leg.xRot = cos(pos*0.6662+PI)*1.4*speed
//    right_leg.yRot=0.005F, left_leg.yRot=-0.005F; right_leg.zRot=0.005F, left_leg.zRot=-0.005F
//  Arm idle bob (HumanoidModel.java:274/:277 -> AnimationUtils.bobArms :62-65 ->
//    bobModelPart :57-60): zRot += scale*(cos(age*0.09)*0.05+0.05); xRot += scale*sin(age*0.067)*0.05
//    right scale +1.0, left scale -1.0.
//  Zombie raised arms (HumanoidModel.setupAnim :259 -> AnimationUtils.animateZombieArms
//    :67-89; raiseArms = !isBaby || mainHand empty -> true; aggressive not synced -> false;
//    swingAnimation=0 -> attackYRotModifier=0, attackXRotModifier=sin(0)=0):
//    armDrop = -PI/2.25; rightArm.xRot = armDrop (ASSIGN), rightArm.yRot = -0.1, zRot = 0;
//    leftArm.xRot = armDrop, leftArm.yRot = +0.1, zRot = 0; then bobModelPart ADDS on top.
//  Chicken wings (ChickenModel.java:25-31): flapAngle = (sin(flap)+1)*flapSpeed;
//    right_wing.zRot = flapAngle; left_wing.zRot = -flapAngle; legs = quadruped formula.
//  Wolf tail (WolfModel.java:32-36): tail.yRot = cos(pos*0.6662)*1.4*speed (angry flag not
//    synced -> always swings); tail.xRot = tailAngle = PI/5 (WolfRenderState.java:13) which
//    EQUALS the baked wolf tail-row InitRotXDeg=36.0F, so additive x = 0 (add == replace).
//  Pig: PigModel.java has NO setupAnim override (32-line file) — pure QuadrupedModel;
//    head offset(0,12,-6) at :29 is baked geometry. Sheep: QuadrupedModel legs only
//    (SheepModel.java:30-34 eat anim not synced). Creeper: quadruped legs.
//  Spider/villager: not gated; spider legs get the quadruped formula by name match
//    (approximation — SpiderModel.java has its own 8-leg math, skipped), villager
//    humanoid legs+arms.
// ---------------------------------------------------------------------------

// One logical part's additive rotation, radians.
struct FMCEntityAnimRot
{
	float X = 0.0f;
	float Y = 0.0f;
	float Z = 0.0f;
};

// Per-entity animation state. Walk fields = WalkAnimationState replica;
// chicken fields = Chicken.java:68-72; AgeTicks = entity.age (ageInTicks).
struct FMCEntityAnimState
{
	float Speed = 0.0f;      // WalkAnimationState.speed
	float SpeedOld = 0.0f;   // WalkAnimationState.speedOld
	float Position = 0.0f;   // WalkAnimationState.position (positionScale fixed 1.0F)
	float Flap = 0.0f;       // Chicken.flap (Chicken.java:68)
	float FlapSpeed = 0.0f;  // Chicken.flapSpeed (Chicken.java:69)
	float Flapping = 1.0f;   // Chicken.flapping (Chicken.java:72)
	int32 AgeTicks = 0;      // entity ageInTicks (item spin/bob, arm bob)
	float BobOffset = 0.0f;  // ItemEntity.java:55 bobOffs = random.nextFloat()*2PI
};

namespace MCEntityAnimator
{
	// WalkAnimationState.update(targetSpeed, factor, positionScale=1.0F).
	// Distance = Mth.length(dx, 0, dz) in MC blocks for this 20Hz step
	// (LivingEntity.calculateEntityAnimation :2653-2660, useY=false for ground mobs).
	void UpdateWalk(FMCEntityAnimState& S, float Distance);

	// Chicken.aiStep flap integration (Chicken.java:121-133), one 20Hz step.
	void UpdateChickenFlap(FMCEntityAnimState& S, bool bOnGround);

	// SetupAnim replica: fills Out[partName] (logical name, "#N" cube suffix stripped)
	// with additive rotations for ModelName. ModelName: pig/cow/sheep/chicken/wolf/
	// creeper/spider (quadruped family), zombie/skeleton/player/villager (humanoid family).
	void SetupAnim(const FString& ModelName, const FMCEntityAnimState& S,
		TMap<FString, FMCEntityAnimRot>& Out);
}