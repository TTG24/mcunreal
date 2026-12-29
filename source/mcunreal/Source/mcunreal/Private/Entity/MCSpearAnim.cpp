// SpearAnimations.java port. FMCPose = PoseStack: every call multiplies on the right; Deg(XP/YP/ZP, d) = Axis.XP/YP/ZP.rotationDegrees(d);
// Axis.XN/YN.rotationDegrees(d) = rotation around -X/-Y = Deg(XP/YP, -d); rotateAround(q, p) = translate to pivot, rotate, translate back (card + PoseStack.java:53-55).
#include "Entity/MCSpearAnim.h"

const FMCSpear* MCSpear_Of(const FString& ItemName)
{
	// Items.java:2438-2459 registers the seven spears with Item.Properties.spear; Item.java:514-524 parameter order: material, attackDuration, damageMultiplier,
	// delay, dismountTime, dismountThreshold, knockbackTime, knockbackThreshold, damageTime, damageThreshold. forwardMovement is always 0.38F (Item.java:538).
	static const TMap<FString, FMCSpear> Table = {
		{ TEXT("wooden_spear"),    FMCSpear{ (int)(0.75f * 20.0f), (int)(5.0f * 20.0f), (int)(10.0f * 20.0f),  (int)(15.0f * 20.0f),  0.38f } }, // Items.java:2440
		{ TEXT("stone_spear"),     FMCSpear{ (int)(0.7f * 20.0f),  (int)(4.5f * 20.0f), (int)(9.0f * 20.0f),   (int)(13.75f * 20.0f), 0.38f } }, // Items.java:2443
		{ TEXT("copper_spear"),    FMCSpear{ (int)(0.65f * 20.0f), (int)(4.0f * 20.0f), (int)(8.25f * 20.0f),  (int)(12.5f * 20.0f),  0.38f } }, // Items.java:2446
		{ TEXT("iron_spear"),      FMCSpear{ (int)(0.6f * 20.0f),  (int)(2.5f * 20.0f), (int)(6.75f * 20.0f),  (int)(11.25f * 20.0f), 0.38f } }, // Items.java:2449
		{ TEXT("golden_spear"),    FMCSpear{ (int)(0.7f * 20.0f),  (int)(3.5f * 20.0f), (int)(8.5f * 20.0f),   (int)(13.75f * 20.0f), 0.38f } }, // Items.java:2452
		{ TEXT("diamond_spear"),   FMCSpear{ (int)(0.5f * 20.0f),  (int)(3.0f * 20.0f), (int)(6.5f * 20.0f),   (int)(10.0f * 20.0f),  0.38f } }, // Items.java:2455
		{ TEXT("netherite_spear"), FMCSpear{ (int)(0.4f * 20.0f),  (int)(2.5f * 20.0f), (int)(5.5f * 20.0f),   (int)(8.75f * 20.0f),  0.38f } }, // Items.java:2458
	};
	return Table.Find(ItemName);
}

FMCSpearUseParams FMCSpearUseParams::FromKineticWeapon(const FMCSpear& Weapon, float Time)
{
	FMCSpearUseParams P;
	const int32 FinishRaisingTick = Weapon.DelayTicks;                                // SpearAnimations.java:163
	const int32 FinishSwayingTick = Weapon.DismountTicks + FinishRaisingTick;         // :164 dismountConditions().map(maxDurationTicks).orElse(0)
	const int32 StartSwayingTick = FinishSwayingTick - 20;                            // :165
	const int32 FinishLoweringTick = Weapon.KnockbackTicks + FinishRaisingTick;       // :166 knockbackConditions().map(maxDurationTicks).orElse(0)
	const int32 StartLoweringTick = FinishLoweringTick - 40;                          // :167
	const int32 FinishRaisingBackTick = Weapon.DamageTicks + FinishRaisingTick;       // :168 damageConditions().map(maxDurationTicks).orElse(0)
	P.RaiseProgress = MCSpearAnim::Progress(Time, 0.0f, (float)FinishRaisingTick);    // :169 int widens to float, as in Java
	P.RaiseProgressStart = MCSpearAnim::Progress(P.RaiseProgress, 0.0f, 0.5f);        // :170
	P.RaiseProgressMiddle = MCSpearAnim::Progress(P.RaiseProgress, 0.5f, 0.8f);       // :171
	P.RaiseProgressEnd = MCSpearAnim::Progress(P.RaiseProgress, 0.8f, 1.0f);          // :172
	P.SwayProgress = MCSpearAnim::Progress(Time, (float)StartSwayingTick, (float)FinishSwayingTick); // :173
	P.LowerProgress = mcm::Ease::outCubic(mcm::Ease::inOutElastic(MCSpearAnim::Progress(Time - 20.0f, (float)StartLoweringTick, (float)FinishLoweringTick))); // :174
	P.RaiseBackProgress = MCSpearAnim::Progress(Time, (float)(FinishRaisingBackTick - 5), (float)FinishRaisingBackTick); // :175
	P.SwayIntensity = 2.0f * mcm::Ease::outCirc(P.SwayProgress) - 2.0f * mcm::Ease::inCirc(P.RaiseBackProgress); // :176
	P.SwayScaleSlow = mcm::Mth::sin(Time * 19.0f * (float)(UE_DOUBLE_PI / 180.0)) * P.SwayIntensity;  // :177
	P.SwayScaleFast = mcm::Mth::sin(Time * 30.0f * (float)(UE_DOUBLE_PI / 180.0)) * P.SwayIntensity; // :178
	return P;
}

static void RotateAround(FMCPose& PoseStack, int32 Axis, double Degrees, double Px, double Py, double Pz) // PoseStack.rotateAround(rotation, pivot)
{
	PoseStack.Translate(Px, Py, Pz);
	PoseStack.Deg(Axis, Degrees);
	PoseStack.Translate(-Px, -Py, -Pz);
}

float MCSpearAnim::Progress(float Time, float Start, float End)
{
	return mcm::Math::clamp(mcm::Mth::inverseLerp(Time, Start, End), 0.0f, 1.0f); // SpearAnimations.java:18-20
}

float MCSpearAnim::HitFeedbackAmount(float TicksSinceFeedbackStart)
{
	return 0.4f * (mcm::Ease::outQuart(Progress(TicksSinceFeedbackStart, 1.0f, 3.0f)) - mcm::Ease::inOutSine(Progress(TicksSinceFeedbackStart, 3.0f, 10.0f))); // SpearAnimations.java:97-99
}

void MCSpearAnim::FirstPersonUse(float TicksSinceKineticHitFeedback, FMCPose& PoseStack, float TimeHeld, int32 Arm, const FMCSpear* Item)
{
	if (Item) { // SpearAnimations.java:104-105 kineticWeapon != null
		const FMCSpearUseParams P = FMCSpearUseParams::FromKineticWeapon(*Item, TimeHeld); // :106
		const int32 Invert = Arm == 1 ? 1 : -1; // :107 holdingArm == HumanoidArm.RIGHT
		PoseStack.Translate( // :108-112
			Invert * (P.RaiseProgress * 0.15f + P.RaiseProgressEnd * -0.05f + P.SwayProgress * -0.1f + P.SwayScaleSlow * 0.005f),
			P.RaiseProgress * -0.075f + P.RaiseProgressMiddle * 0.075f + P.SwayScaleFast * 0.01f,
			P.RaiseProgressStart * 0.05 + P.RaiseProgressEnd * -0.05 + P.SwayScaleSlow * 0.005 // :111 Java double literals here
		);
		RotateAround(PoseStack, XP, -65.0f * mcm::Ease::inOutBack(P.RaiseProgress) - 35.0f * P.LowerProgress + 100.0f * P.RaiseBackProgress + -0.5f * P.SwayScaleFast, 0.0, 0.1, 0.0); // :113-121 Axis.XP.rotationDegrees
		RotateAround(PoseStack, YP, -(Invert * (-90.0f * Progress(P.RaiseProgress, 0.5f, 0.55f) + 90.0f * P.SwayProgress + 2.0f * P.SwayScaleSlow)), Invert * 0.15f, 0.0, 0.0); // :122-127 Axis.YN.rotationDegrees
		PoseStack.Translate(0.0f, -HitFeedbackAmount(TicksSinceKineticHitFeedback), 0.0f); // :128
	}
}

void MCSpearAnim::FirstPersonAttack(float Attack, FMCPose& PoseStack, int32 Invert)
{
	FirstPersonAttack(Attack, PoseStack, Invert, 0.0, true); // SpearAnimations.java:132-134
}

void MCSpearAnim::FirstPersonAttack(float Attack, FMCPose& PoseStack, int32 Invert, double Translation, bool bRotate)
{
	const float StartingAmount = mcm::Ease::inOutSine(Progress(Attack, 0.0f, 0.05f)); // SpearAnimations.java:137
	const float MiddleAmount = mcm::Ease::outBack(Progress(Attack, 0.05f, 0.2f)); // :138
	const float EndingAmount = mcm::Ease::inOutExpo(Progress(Attack, 0.4f, 1.0f)); // :139
	PoseStack.Translate( // :140-142
		Invert * 0.1f * (StartingAmount - MiddleAmount),
		-0.075f * (StartingAmount - EndingAmount) + Translation,
		0.65f * (StartingAmount - MiddleAmount)
	);
	if (bRotate) PoseStack.Deg(XP, -70.0f * (StartingAmount - EndingAmount)); // :143-145 rotateDegrees(Axis.XP, ...)
	PoseStack.Translate(0.0, -Translation, -0.25 * (EndingAmount - MiddleAmount)); // :147 Java double literals 0.0/-translation/-0.25
}

void MCSpearAnim::ThirdPersonHandSway(int32 HoldingArm, const FMCSpear* Item, const mcm::RenderState& State, float Out[3])
{
	const int32 Invert = HoldingArm == 1 ? 1 : -1; Out[0] = Out[1] = Out[2] = 0.0f; // SpearAnimations.java:25 holdingArm == HumanoidArm.RIGHT
	if (!Item || State.ticksUsingItem <= 0.0f || (State.isUsingItem && mcm::asArm(State.useItemHand, State.mainArm) != HoldingArm)) return; // :34-36
	const FMCSpearUseParams P = FMCSpearUseParams::FromKineticWeapon(*Item, State.ticksUsingItem); // :37
	Out[0] = -Invert * P.SwayScaleFast * (float)(UE_DOUBLE_PI / 180.0) * P.SwayIntensity * 1.0f; // :38 yRot
	Out[1] = -Invert * P.SwayScaleSlow * (float)(UE_DOUBLE_PI / 180.0) * P.SwayIntensity * 0.5f; // :39 zRot
	Out[2] = (float)(UE_DOUBLE_PI / 180.0)
		* (-40.0f * P.RaiseProgressStart + 30.0f * P.RaiseProgressMiddle + -20.0f * P.RaiseProgressEnd
			+ 20.0f * P.LowerProgress + 10.0f * P.RaiseBackProgress + 0.6f * P.SwayScaleSlow * P.SwayIntensity); // :40-49 xRot
}

void MCSpearAnim::ThirdPersonUseItem(const mcm::RenderState& State, FMCPose& PoseStack, float TimeHeld, int32 Arm, const FMCSpear* ActualItem)
{
	if (ActualItem && TimeHeld != 0.0f) { // SpearAnimations.java:57-58 kineticWeapon != null && timeHeld != 0.0F
		const float Attack = mcm::Ease::inQuad(Progress(State.swingAnimation, 0.05f, 0.2f)); // :59
		const float Retract = mcm::Ease::inOutExpo(Progress(State.swingAnimation, 0.4f, 1.0f)); // :60
		const FMCSpearUseParams P = FMCSpearUseParams::FromKineticWeapon(*ActualItem, TimeHeld); // :61
		const int32 Invert = Arm == 1 ? 1 : -1; // :62 arm == HumanoidArm.RIGHT
		const float RaiseProgressModified = 1.0f - mcm::Ease::outBack(1.0f - P.RaiseProgress); // :63
		const float ItemInHandDepth = 0.125f; (void)ItemInHandDepth; // :64 Java local, unused there, ported as-is
		const float HitFeedback = HitFeedbackAmount(State.ticksSinceKineticHitFeedback); // :65
		PoseStack.Translate(0.0, -HitFeedback * 0.4f, -ActualItem->ForwardMovement * (RaiseProgressModified - P.RaiseBackProgress) + HitFeedback); // :66
		RotateAround(PoseStack, XP, -(70.0f * (P.RaiseProgress - P.RaiseBackProgress) - 40.0f * (Attack - Retract)), 0.0, -0.03125, 0.125); // :67-69 Axis.XN.rotationDegrees
		RotateAround(PoseStack, YP, Invert * 90.0f * (P.RaiseProgress - P.SwayProgress + 3.0f * Retract + Attack), 0.0, 0.0, 0.125); // :70 Axis.YP.rotationDegrees
	}
}

void MCSpearAnim::ThirdPersonAttackHand(mcm::ModelPart* RightArm, mcm::ModelPart* LeftArm, mcm::ModelPart* Body, int32 Arm, float Animation)
{
	RightArm->yRot = RightArm->yRot - Body->yRot; // SpearAnimations.java:75
	LeftArm->yRot = LeftArm->yRot - Body->yRot; // :76
	LeftArm->xRot = LeftArm->xRot - Body->yRot; // :77
	const float Prepare = mcm::Ease::inOutSine(Progress(Animation, 0.0f, 0.05f)); // :78
	const float Attack = mcm::Ease::inQuad(Progress(Animation, 0.05f, 0.2f)); // :79
	const float Retract = mcm::Ease::inOutExpo(Progress(Animation, 0.4f, 1.0f)); // :80
	mcm::ModelPart* const AttackArm = Arm == 0 ? LeftArm : RightArm; // :81, HumanoidModel.java:470-472
	AttackArm->xRot += (90.0f * Prepare - 120.0f * Attack + 30.0f * Retract) * (float)(UE_DOUBLE_PI / 180.0); // :81
}

void MCSpearAnim::ThirdPersonAttackItem(const mcm::RenderState& State, FMCPose& PoseStack, const FMCSpear* MainHandItem)
{
	const float Animation = State.swingAnimation; // SpearAnimations.java:85
	if (!(Animation <= 0.0f)) { // :86
		const float JetForward = MainHandItem ? MainHandItem->ForwardMovement : 0.0f; // :87-88 state.getMainHandItemStack().get(KINETIC_WEAPON), null -> 0.0F
		const float ItemInHandDepth = 0.125f; (void)ItemInHandDepth; // :89 Java local, unused there, ported as-is
		const float Attack = mcm::Ease::inQuad(Progress(Animation, 0.05f, 0.2f)); // :90
		const float Retract = mcm::Ease::inOutExpo(Progress(Animation, 0.4f, 1.0f)); // :91
		RotateAround(PoseStack, XP, -(70.0f * (Attack - Retract)), 0.0, -0.125, 0.125); // :92 Axis.XN.rotationDegrees
		PoseStack.Translate(0.0f, JetForward * (Attack - Retract), 0.0f); // :93
	}
}