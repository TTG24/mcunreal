// net.minecraft.client.model.effects.SpearAnimations: spear (KineticWeapon item) animations, first person use/attack and third person hand/use/attack.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCModelRuntime.h"

// KineticWeapon.java:30-40, the fields the animations read; built by Item.Properties.spear (Item.java:514-540).
struct FMCSpear
{
	int32 DelayTicks = 0;           // delayTicks = (int)(delay * 20.0F), Item.java:533
	int32 DismountTicks = 0;        // dismountConditions Condition.maxDurationTicks = (int)(dismountTime * 20.0F), Item.java:535
	int32 KnockbackTicks = 0;       // knockbackConditions Condition.maxDurationTicks = (int)(knockbackTime * 20.0F), Item.java:536
	int32 DamageTicks = 0;          // damageConditions Condition.maxDurationTicks = (int)(damageTime * 20.0F), Item.java:537
	float ForwardMovement = 0.38f;  // forwardMovement, Item.java:538
};

// The seven spears of Items.java:2438-2459; nullptr when the item has no KINETIC_WEAPON component (Java's kineticWeapon != null checks).
const FMCSpear* MCSpear_Of(const FString& ItemName);

// SpearAnimations.UseParams record, SpearAnimations.java:150-161.
struct FMCSpearUseParams
{
	float RaiseProgress, RaiseProgressStart, RaiseProgressMiddle, RaiseProgressEnd;
	float SwayProgress, LowerProgress, RaiseBackProgress;
	float SwayIntensity, SwayScaleSlow, SwayScaleFast;
	static FMCSpearUseParams FromKineticWeapon(const FMCSpear& Weapon, float Time); // SpearAnimations.java:162-191
};

// Arm ints follow mcm convention: 0 = left, 1 = right (MCModelRuntime.h:175). PoseStack params are FMCPose (right-multiplying).
namespace MCSpearAnim
{
	float Progress(float Time, float Start, float End); // SpearAnimations.java:18-20
	float HitFeedbackAmount(float TicksSinceFeedbackStart); // SpearAnimations.java:97-99
	void FirstPersonUse(float TicksSinceKineticHitFeedback, FMCPose& PoseStack, float TimeHeld, int32 Arm, const FMCSpear* Item); // SpearAnimations.java:101-130
	void FirstPersonAttack(float Attack, FMCPose& PoseStack, int32 Invert); // SpearAnimations.java:132-134
	void FirstPersonAttack(float Attack, FMCPose& PoseStack, int32 Invert, double Translation, bool bRotate); // SpearAnimations.java:136-148
	void ThirdPersonHandSway(int32 HoldingArm, const FMCSpear* Item, const mcm::RenderState& State, float Out[3]); // the KineticWeapon part of thirdPersonHandUse, SpearAnimations.java:34-49: y, z, x; the rest is in MCEntityPoses.manual.inl
	void ThirdPersonUseItem(const mcm::RenderState& State, FMCPose& PoseStack, float TimeHeld, int32 Arm, const FMCSpear* ActualItem); // SpearAnimations.java:54-72
	void ThirdPersonAttackHand(mcm::ModelPart* RightArm, mcm::ModelPart* LeftArm, mcm::ModelPart* Body, int32 Arm, float Animation); // SpearAnimations.java:74-82; HumanoidModel.getArm HumanoidModel.java:470-472
	void ThirdPersonAttackItem(const mcm::RenderState& State, FMCPose& PoseStack, const FMCSpear* MainHandItem); // SpearAnimations.java:84-95
}