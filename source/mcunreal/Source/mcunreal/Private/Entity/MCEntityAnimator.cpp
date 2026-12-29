#include "Entity/MCEntityAnimator.h"

// P4F — MC 26.4 entity animation replica. Every constant cites c264/m264 source
// under <java-source>. See MCEntityAnimator.h for
// the formula table.

static constexpr float PI_F = 3.14159265358979323846f;

void MCEntityAnimator::UpdateWalk(FMCEntityAnimState& S, float Distance)
{
	// LivingEntity.updateWalkAnimation (LivingEntity.java:2662-2665):
	//   targetSpeed = Mth.min(distance * 4.0F, 1.0F); walkAnimation.update(target, 0.4F, 1.0F)
	// WalkAnimationState.update: speedOld = speed; speed += (target - speed) * factor;
	// position += speed * positionScale (positionScale = 1.0F for non-baby).
	const float Target = FMath::Min(Distance * 4.0f, 1.0f);
	S.SpeedOld = S.Speed;
	S.Speed += (Target - S.Speed) * 0.4f;
	S.Position += S.Speed;
}

void MCEntityAnimator::UpdateChickenFlap(FMCEntityAnimState& S, bool bOnGround)
{
	// Chicken.aiStep (Chicken.java:117-133), one 20Hz tick:
	S.FlapSpeed += (bOnGround ? -1.0f : 4.0f) * 0.3f;      // :121
	S.FlapSpeed = FMath::Clamp(S.FlapSpeed, 0.0f, 1.0f);   // :122
	if (!bOnGround && S.Flapping < 1.0f)
	{
		S.Flapping = 1.0f;                                  // :123-125
	}
	S.Flapping *= 0.9f;                                     // :127
	S.Flap += S.Flapping * 2.0f;                            // :133
}

namespace
{
	// Strip the "#N" cube-row suffix -> logical part name ("right_hind_leg#0" ->
	// "right_hind_leg"). Generated rows carry the suffix for multi-cube parts.
	FString LogicalPart(const FString& RowName)
	{
		const int32 HashIdx = RowName.Find(TEXT("#"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		if (HashIdx > 0)
		{
			return RowName.Left(HashIdx);
		}
		return RowName;
	}

	// QuadrupedModel.setupAnim (QuadrupedModel.java:68-71):
	//   rightHindLeg.xRot = cos(pos*0.6662)*1.4*speed
	//   leftHindLeg.xRot  = cos(pos*0.6662+PI)*1.4*speed
	//   rightFrontLeg.xRot= cos(pos*0.6662+PI)*1.4*speed
	//   leftFrontLeg.xRot = cos(pos*0.6662)*1.4*speed
	void QuadLegs(const FMCEntityAnimState& S, TMap<FString, FMCEntityAnimRot>& Out)
	{
		const float Pos = S.Position;   // positionScale = 1.0F (LivingEntity.java:2664)
		const float Speed = S.Speed;
		const float C0 = FMath::Cos(Pos * 0.6662f) * 1.4f * Speed;
		const float CP = FMath::Cos(Pos * 0.6662f + PI_F) * 1.4f * Speed;
		Out.Add(TEXT("right_hind_leg"), FMCEntityAnimRot{ C0, 0, 0 });
		Out.Add(TEXT("left_hind_leg"), FMCEntityAnimRot{ CP, 0, 0 });
		Out.Add(TEXT("right_front_leg"), FMCEntityAnimRot{ CP, 0, 0 });
		Out.Add(TEXT("left_front_leg"), FMCEntityAnimRot{ C0, 0, 0 });
	}

	// AnimationUtils.bobModelPart (AnimationUtils.java:57-60):
	//   zRot += scale * (cos(age*0.09)*0.05 + 0.05); xRot += scale * sin(age*0.067)*0.05
	// bobArms (AnimationUtils.java:62-65): right scale 1.0, left scale -1.0.
	// Called from HumanoidModel.setupAnim :274 (rightArm) / :277 (leftArm).
	void BobArms(FMCEntityAnimRot& Right, FMCEntityAnimRot& Left, int32 AgeTicks)
	{
		const float Age = (float)AgeTicks;
		const float Bz = FMath::Cos(Age * 0.09f) * 0.05f + 0.05f;
		const float Bx = FMath::Sin(Age * 0.067f) * 0.05f;
		Right.Z += Bz; Right.X += Bx;
		Left.Z -= Bz; Left.X -= Bx;
	}
}

void MCEntityAnimator::SetupAnim(const FString& ModelName, const FMCEntityAnimState& S,
	TMap<FString, FMCEntityAnimRot>& Out)
{
	Out.Reset();
	const FString M = ModelName.ToLower();
	const float Pos = S.Position;
	const float Speed = S.Speed;

	if (M == TEXT("chicken"))
	{
		// ChickenModel.setupAnim (ChickenModel.java:23-32): legs = quadruped formula
		// (:28-29), wings zRot = +/- flapAngle, flapAngle = (sin(flap)+1)*flapSpeed (:25).
		QuadLegs(S, Out); // pig-family hind/front legs (chicken model has none)
		const float C0 = FMath::Cos(Pos * 0.6662f) * 1.4f * Speed;
		const float CP = FMath::Cos(Pos * 0.6662f + PI_F) * 1.4f * Speed;
		Out.Add(TEXT("right_leg"), FMCEntityAnimRot{ C0, 0, 0 });
		Out.Add(TEXT("left_leg"), FMCEntityAnimRot{ CP, 0, 0 });
		const float FlapAngle = (FMath::Sin(S.Flap) + 1.0f) * S.FlapSpeed;
		Out.Add(TEXT("right_wing"), FMCEntityAnimRot{ 0, 0, FlapAngle });
		Out.Add(TEXT("left_wing"), FMCEntityAnimRot{ 0, 0, -FlapAngle });
		return;
	}

	if (M == TEXT("wolf"))
	{
		// WolfModel.setupAnim (WolfModel.java:28-51): tail.yRot = cos(pos*0.6662)*1.4*speed
		// (:32-36; isAngry not synced -> always swings), legs quadruped (:41-44),
		// tail.xRot = tailAngle = PI/5 (WolfRenderState.java:13) == baked InitRotXDeg 36
		// -> additive x = 0.
		QuadLegs(S, Out);
		Out.Add(TEXT("real_tail"), FMCEntityAnimRot{ 0, FMath::Cos(Pos * 0.6662f) * 1.4f * Speed, 0 });
		Out.Add(TEXT("tail"), FMCEntityAnimRot{ 0, FMath::Cos(Pos * 0.6662f) * 1.4f * Speed, 0 });
		return;
	}

	// P4 MOBS: humanoid-family roster — husk/drowned/zombie_villager (ZombieModel geometry,
	// AnimationUtils.animateZombieArms arm-drop), stray (SkeletonModel), witch (VillagerModel
	// subclass, VillagerModel.java:34 mesh), enderman (HumanoidModel subclass), villager_*
	// profession variants (identical VillagerModel geometry).
	if (M == TEXT("zombie") || M == TEXT("skeleton") || M == TEXT("player")
		|| M == TEXT("villager") || M.StartsWith(TEXT("villager_"))
		|| M == TEXT("husk") || M == TEXT("drowned") || M == TEXT("stray")
		|| M == TEXT("zombie_villager") || M == TEXT("witch") || M == TEXT("enderman"))
	{
		// HumanoidModel.setupAnim (HumanoidModel.java:209-278):
		//   rightArm.xRot = cos(pos*0.6662+PI)*2.0*speed*0.5 / speedValue (:220)
		//   leftArm.xRot  = cos(pos*0.6662)*2.0*speed*0.5 / speedValue (:221)
		//   rightLeg.xRot = cos(pos*0.6662)*1.4*speed (:222); leftLeg = +PI (:223)
		//   rightLeg.yRot=0.005 (:224), leftLeg.yRot=-0.005 (:225)
		//   rightLeg.zRot=0.005 (:226), leftLeg.zRot=-0.005 (:227)
		// speedValue = 1.0F (HumanoidRenderState.java:9) -> division is a no-op.
		FMCEntityAnimRot RA{ FMath::Cos(Pos * 0.6662f + PI_F) * 2.0f * Speed * 0.5f, 0, 0 };
		FMCEntityAnimRot LA{ FMath::Cos(Pos * 0.6662f) * 2.0f * Speed * 0.5f, 0, 0 };
		FMCEntityAnimRot RL{ FMath::Cos(Pos * 0.6662f) * 1.4f * Speed, 0.005f, 0.005f };
		FMCEntityAnimRot LL{ FMath::Cos(Pos * 0.6662f + PI_F) * 1.4f * Speed, -0.005f, -0.005f };

		// P4 MOBS: arm-drop applies to every ZombieModel-geometry model — zombie, husk
		// (HuskRenderer reuses ZombieModel), drowned (DrownedModel extends ZombieModel),
		// zombie_villager (ZombieVillagerModel extends ZombieModel). Stray is SkeletonModel
		// geometry (no arm-drop).
		if (M == TEXT("zombie") || M == TEXT("husk") || M == TEXT("drowned") || M == TEXT("zombie_villager"))
		{
			// setupAttackAnimation (:259) -> AnimationUtils.animateZombieArms
			// (AnimationUtils.java:67-89): raiseArms = !isBaby || mainHand empty -> true;
			// aggressive false (not synced); swingAnimation = 0 -> attackYRotModifier = 0,
			// attackXRotModifier = sin(0) = 0. armDrop = -PI/2.25; yRot = 0.1.
			// ASSIGN (not +=) then bobModelPart ADDS (:274/:277).
			const float ArmDrop = -PI_F / 2.25f;
			const float YRot = 0.1f;
			RA = FMCEntityAnimRot{ ArmDrop, -YRot, 0.0f };
			LA = FMCEntityAnimRot{ ArmDrop, YRot, 0.0f };
		}

		BobArms(RA, LA, S.AgeTicks);

		Out.Add(TEXT("right_arm"), RA);
		Out.Add(TEXT("left_arm"), LA);
		Out.Add(TEXT("right_leg"), RL);
		Out.Add(TEXT("left_leg"), LL);
		return;
	}

	// Quadruped family: pig (PigModel.java has NO setupAnim override — pure
	// QuadrupedModel), cow, sheep (SheepModel.java:30-34 eat anim not synced),
	// creeper, spider (approximation: SpiderModel.java 8-leg math skipped, legs
	// named leg0..leg7 get no swing — documented tradeoff).
	QuadLegs(S, Out);
}