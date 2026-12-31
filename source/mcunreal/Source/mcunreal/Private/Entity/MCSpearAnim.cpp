#include "Entity/MCSpearAnim.h"

namespace
{
struct E : mcm::Ease // ways from 0 to 1: "in" begins slowly, "out" ends slowly
{
	static float inQuad(float X) { return X * X; } static float outCubic(float X) { return 1 - FMath::Cube(1 - X); } static float outQuart(float X) { return 1 - FMath::Square(FMath::Square(1 - X)); } static float inCirc(float X) { return 1 - FMath::Sqrt(1 - X * X); } static float outCirc(float X) { return 1 - inCirc(1 - X); }
	static float Reach(float X, float Over) { return X * X * ((Over + 1) * X - Over); } static float outBack(float X) { return 1 - Reach(1 - X, 1.70158f); } static float inOutBack(float X) { return X < 0.5f ? Reach(2 * X, 2.5949094f) / 2 : 1 - Reach(2 - 2 * X, 2.5949094f) / 2; } // goes a little too far the other way first
	static float spring(float X) { if (X <= 0 || X >= 1) return X > 0; const float Swing = FMath::Exp2(-10 * FMath::Abs(2 * X - 1)) / 2 * FMath::Sin((20 * X - 11.125f) * 4 * UE_PI / 9); return X < 0.5f ? -Swing : 1 + Swing; }
};
float Part(float T, float From, float To) { return FMath::Clamp((T - From) / (To - From), 0.0f, 1.0f); } // how much of a stretch of time is over

struct FHold // a spear held out, after so many ticks
{
	float Up, UpA, UpB, UpC, Tired, Sinks, Back, Slow, Fast, Shaky; // going up, and the three pieces of that; arms getting tired; the tip sinks; taken back; two tremblings and how strong they are
	FHold(const FMCSpear& S, float T)
	{
		const float Unseats = S.Raise + S.Throws, Pushes = S.Raise + S.Pushes, Ends = S.Raise + S.Hurts; Up = Part(T, 0, S.Raise); UpA = Part(Up, 0, 0.5f); UpB = Part(Up, 0.5f, 0.8f); UpC = Part(Up, 0.8f, 1);
		Tired = Part(T, Unseats - 20, Unseats); Sinks = E::outCubic(E::spring(Part(T, Pushes - 20, Pushes + 20))); Back = Part(T, Ends - 5, Ends); Shaky = 2 * (E::outCirc(Tired) - E::inCirc(Back)); Slow = Shaky * FMath::Sin(FMath::DegreesToRadians(T * 19)); Fast = Shaky * FMath::Sin(FMath::DegreesToRadians(T * 30));
	}
};
float Jolt(float SinceHit) { return 0.4f * (E::outQuart(Part(SinceHit, 1, 3)) - E::inOutSine(Part(SinceHit, 3, 10))); } // it hit somebody
float Lunge(float Swing) { return E::inQuad(Part(Swing, 0.05f, 0.2f)); }
float Recover(float Swing) { return E::inOutExpo(Part(Swing, 0.4f, 1)); }
}

const FMCSpear* MCSpear_Of(const FString& ItemName)
{
	static const TMap<FString, FMCSpear> All = { { TEXT("wooden_spear"), { 15, 100, 200, 300 } }, { TEXT("stone_spear"), { 14, 90, 180, 275 } }, { TEXT("copper_spear"), { 13, 80, 165, 250 } }, { TEXT("iron_spear"), { 12, 50, 135, 225 } }, { TEXT("golden_spear"), { 14, 70, 170, 275 } }, { TEXT("diamond_spear"), { 10, 60, 130, 200 } }, { TEXT("netherite_spear"), { 8, 50, 110, 175 } } };
	return All.Find(ItemName);
}
void MCSpearAnim::FirstPersonUse(float SinceHit, FMCPose& Pose, float Held, int32 Arm, const FMCSpear* Spear)
{
	if (!Spear) return; const FHold H(*Spear, Held); const float Side = Arm ? 1 : -1; Pose.Translate(Side * (0.15f * H.Up - 0.05f * H.UpC - 0.1f * H.Tired + 0.005f * H.Slow), 0.075f * (H.UpB - H.Up) + 0.01f * H.Fast, 0.05f * (H.UpA - H.UpC) + 0.005f * H.Slow);
	Pose.About(XP, 100 * H.Back - 65 * E::inOutBack(H.Up) - 35 * H.Sinks - 0.5f * H.Fast, 0, 0.1, 0); Pose.About(YP, Side * (90 * Part(H.Up, 0.5f, 0.55f) - 90 * H.Tired - 2 * H.Slow), Side * 0.15, 0, 0); Pose.Translate(0, -Jolt(SinceHit), 0);
}
void MCSpearAnim::FirstPersonAttack(float Swing, FMCPose& Pose, int32 Side, double Lower, bool bTurns)
{
	const float Draw = E::inOutSine(Part(Swing, 0, 0.05f)), Thrust = E::outBack(Part(Swing, 0.05f, 0.2f)), End = Recover(Swing); Pose.Translate(0.1 * Side * (Draw - Thrust), Lower - 0.075 * (Draw - End), 0.65 * (Draw - Thrust)); if (bTurns) Pose.Deg(XP, -70 * (Draw - End)); Pose.Translate(0, -Lower, 0.25 * (Thrust - End));
}
void MCSpearAnim::ThirdPersonHandSway(int32 Arm, const FMCSpear* Spear, const mcm::RenderState& S, float Out[3])
{
	Out[0] = Out[1] = Out[2] = 0; if (!Spear || S.ticksUsingItem <= 0 || (S.isUsingItem && mcm::SideOfHand(S.useItemHand, S.mainArm) != Arm)) return; const FHold H(*Spear, S.ticksUsingItem); const float Side = Arm ? 1 : -1;
	Out[0] = FMath::DegreesToRadians(-Side * H.Fast * H.Shaky); Out[1] = FMath::DegreesToRadians(-0.5f * Side * H.Slow * H.Shaky); Out[2] = FMath::DegreesToRadians(30 * H.UpB - 40 * H.UpA - 20 * H.UpC + 20 * H.Sinks + 10 * H.Back + 0.6f * H.Slow * H.Shaky);
}
void MCSpearAnim::ThirdPersonUseItem(const mcm::RenderState& S, FMCPose& Pose, float Held, int32 Arm, const FMCSpear* Spear)
{
	if (!Spear || Held == 0) return; const FHold H(*Spear, Held); const float A = Lunge(S.swingAnimation), R = Recover(S.swingAnimation), Hit = Jolt(S.ticksSinceKineticHitFeedback); Pose.Translate(0, -0.4 * Hit, Hit - Spear->Reach * (1 - E::outBack(1 - H.Up) - H.Back));
	Pose.About(XP, 40 * (A - R) - 70 * (H.Up - H.Back), 0, -0.03125, 0.125); Pose.About(YP, (Arm ? 90 : -90) * (H.Up - H.Tired + 3 * R + A), 0, 0, 0.125);
}
void MCSpearAnim::ThirdPersonAttackItem(const mcm::RenderState& S, FMCPose& Pose, const FMCSpear* Spear) { if (S.swingAnimation <= 0) return; const float Out = Lunge(S.swingAnimation) - Recover(S.swingAnimation); Pose.About(XP, -70 * Out, 0, -0.125, 0.125); Pose.Translate(0, Spear ? Spear->Reach * Out : 0, 0); }
