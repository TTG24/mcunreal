// How creatures and other models move. Every model is a set of named parts (their shapes come from the player's own copy, mcentities.bin) and one
// motion: a function that turns the parts for the current moment. A motion is put together from small pieces - look, trot, swing, breathe, wag - and
// the parts it needs are found once, when the model is made. Table() at the end says which model uses which motion.
// Plain C++ without Unreal, so Tools/check_poses.sh can compare every motion outside the engine.
#include "Entity/MCModelRuntime.h"
#include <functional>
#undef PI
#undef min
#undef max

namespace mcm
{
namespace
{
using State = RenderState;
using Part = ModelPart*;
using Motion = std::function<void(const State&)>;
using Clock = AnimClock State::*;

constexpr float Half = (float)(Math::PI / 2), Pi = (float)Math::PI, Turn = (float)(Math::PI * 2); // quarter, half and full circle
constexpr float Deg(double A) { return (float)(A * Math::PI / 180.0); }
float Sin(double A) { return Mth::sin(A); }
float Cos(double A) { return Mth::cos(A); }
float Mix(float T, float A, float B) { return A + T * (B - A); }
float Clamp(float V, float Lo, float Hi) { return V < Lo ? Lo : V > Hi ? Hi : V; }
float ToAngle(float T, float A, float B) { return Mth::rotLerpRad(T, A, B); } // the short way round, radians

void Turned(Part P, float X, float Y, float Z) { P->xRot = X; P->yRot = Y; P->zRot = Z; }
void TurnedDeg(Part P, const Vector3f& D) { Turned(P, Deg(1) * D.X, Deg(1) * D.Y, Deg(1) * D.Z); }
void Shift(Part P, float X, float Y, float Z) { P->x += X; P->y += Y; P->z += Z; }
void Show(bool bOn, std::initializer_list<Part> Ps) { for (Part P : Ps) P->visible = bOn; }
void Look(Part Head, const State& S) { Head->xRot = Deg(1) * S.xRot; Head->yRot = Deg(1) * S.yRot; }

// The parts of one model, found by path ("body/tail"), and its recorded animations, found by name.
struct Rig
{
	Part Drawn, Whole; // usually the same; a few models hang everything on one inner part
	Part operator()(const std::string& Path) const
	{
		Part P = Drawn; size_t At = 0;
		while (At <= Path.size()) { size_t End = Path.find('/', At); if (End == std::string::npos) End = Path.size(); P = P->getChild(Path.substr(At, End - At)); At = End + 1; }
		return P;
	}
	std::vector<Part> Row(const std::string& Path, int32 Count) const { std::vector<Part> V; for (int32 I = 0; I < Count; ++I) V.push_back((*this)(Path + std::to_string(I))); return V; }
	KeyframeAnimation Clip(const std::string& Name) const { return KeyframeAnimation(Name.c_str(), Whole); }
	Motion Timed(const std::string& Name, Clock When) const { KeyframeAnimation A = Clip(Name); return [A, When](const State& S) { A.apply(S.*When, S.ageInTicks); }; }
	Motion Steps(const std::string& Name, float Pace, float Size) const { KeyframeAnimation A = Clip(Name); return [A, Pace, Size](const State& S) { A.applyWalk(S.walkAnimationPos, S.walkAnimationSpeed, Pace, Size); }; }
	Motion AllTimed(const std::string& Set, std::vector<std::pair<const char*, Clock>> List) const
	{
		std::vector<Motion> Ms; for (auto& L : List) Ms.push_back(Timed(Set + L.first, L.second));
		return [Ms](const State& S) { for (const Motion& M : Ms) M(S); };
	}
};

// ---- walking ----

constexpr float StepRate = 0.6662f;
float Step(const State& S, float Phase = 0.0f, float Size = 1.4f) { return Cos(S.walkAnimationPos * StepRate + Phase) * Size * S.walkAnimationSpeed; }

struct FourLegs
{
	Part HindR, HindL, FrontR, FrontL;
	explicit FourLegs(const Rig& R, const std::string& On = "") : HindR(R(On + "right_hind_leg")), HindL(R(On + "left_hind_leg")), FrontR(R(On + "right_front_leg")), FrontL(R(On + "left_front_leg")) {}
	void Diagonal(float A, float B) const { HindR->xRot = FrontL->xRot = A; HindL->xRot = FrontR->xRot = B; }
	void Trot(const State& S) const { Diagonal(Step(S), Step(S, Pi)); }
	void Visible(bool bOn) const { Show(bOn, { HindR, HindL, FrontR, FrontL }); }
};
struct Beast // head, body and four legs
{
	Part Head, Body; FourLegs Legs;
	explicit Beast(const Rig& R) : Head(R("head")), Body(R("body")), Legs(R) {}
	void Base(const State& S) const { Look(Head, S); Legs.Trot(S); }
};

Motion Still(const Rig&) { return nullptr; }
Motion Grazer(const Rig& R) { Beast B(R); return [=](const State& S) { B.Base(S); }; }

Motion Creeper(const Rig& R) { Part Head = R("head"); FourLegs L(R); return [=](const State& S) { Look(Head, S); L.Diagonal(Step(S, Pi), Step(S)); }; } // starts on the other foot

Motion Goat(const Rig& R)
{
	Beast B(R); Part HornL = R("head/left_horn"), HornR = R("head/right_horn");
	return [=](const State& S) { B.Base(S); HornL->visible = S.hasLeftHorn; HornR->visible = S.hasRightHorn; if (S.rammingXHeadRot != 0) B.Head->xRot = S.rammingXHeadRot; };
}
Motion Kid(const Rig& R) { Motion G = Goat(R); Part Head = R("head"); return [=](const State& S) { G(S); if (S.rammingXHeadRot == 0) Head->xRot = Deg(22.5); }; }

Motion Sheep(const Rig& R) { Beast B(R); return [=](const State& S) { B.Base(S); B.Head->y += 9 * S.headEatPositionScale * S.ageScale; B.Head->xRot = S.headEatAngleScale; }; }

Motion PolarBear(const Rig& R) // rises on its hind legs
{
	Beast B(R);
	return [=](const State& S)
	{
		B.Base(S); const float Up = S.standScale * S.standScale, Sized = Up * S.ageScale;
		B.Body->xRot -= Up * Deg(63); B.Body->y += Sized * 2;
		Shift(B.Legs.FrontR, 0, -20 * Sized, 4 * Sized); B.Legs.FrontL->y = B.Legs.FrontR->y; B.Legs.FrontL->z = B.Legs.FrontR->z;
		for (Part P : { B.Legs.FrontR, B.Legs.FrontL }) P->xRot -= Up * Deg(81);
		Shift(B.Head, 0, -24 * Up, 13 * Up); B.Head->xRot += Up * Deg(27);
	};
}

Motion Panda(const Rig& R, bool bCub)
{
	Beast B(R);
	return [=](const State& S)
	{
		const FourLegs& L = B.Legs; const float Age = S.ageInTicks; B.Base(S);
		if (S.isUnhappy) { B.Head->yRot = B.Head->zRot = 0.35f * Sin(0.6f * Age); L.FrontL->xRot = 0.75f * Sin(0.3f * Age); L.FrontR->xRot = -L.FrontL->xRot; }
		else B.Head->zRot = 0;
		if (S.isSneezing && S.sneezeTime < 20) B.Head->xRot = S.sneezeTime < 15 ? Deg(-45) * S.sneezeTime / 14.0f : Deg(-45); // leans back, holds, snaps down at 20
		if (S.sitAmount > 0)
		{
			const float T = S.sitAmount;
			if (bCub)
			{
				B.Body->xRot = ToAngle(T, B.Body->xRot, Deg(10)); B.Body->z = Mix(T, B.Body->z, -1.5f); B.Head->z = Mix(T, B.Head->z, -11.5f); B.Head->y = Mix(T, B.Head->y, 17.5f);
				for (Part P : { L.FrontR, L.FrontL }) P->z = Mix(T, P->z, -5);
				for (Part P : { L.HindR, L.HindL }) P->z = Mix(T, P->z, 3);
			}
			else { B.Body->xRot = ToAngle(T, B.Body->xRot, Half + 0.17f); B.Head->xRot = ToAngle(T, B.Head->xRot, Half); }
			L.FrontL->zRot = 0.2707964f; L.FrontR->zRot = -L.FrontL->zRot; L.HindR->zRot = Half - 1; L.HindL->zRot = -L.HindR->zRot;
			if (S.isEating) { const float Chew = 0.2f * Sin(Age * 0.6f); B.Head->xRot = Half + Chew; L.FrontR->xRot = L.FrontL->xRot = -0.4f - Chew; }
			if (S.isScared) { B.Head->xRot = Half + 0.6f; L.FrontR->xRot = L.FrontL->xRot = -0.9f; }
		}
		else for (Part P : { L.HindR, L.HindL, L.FrontR, L.FrontL }) P->zRot = 0;
		if (S.lieOnBackAmount > 0)
		{
			const float Hind = 0.6f * Sin(Age * 0.15f), Front = 0.3f * Sin(Age * 0.25f);
			L.HindR->xRot = -Hind; L.HindL->xRot = Hind; L.FrontR->xRot = Front; L.FrontL->xRot = -Front; B.Head->xRot = ToAngle(S.lieOnBackAmount, B.Head->xRot, Half);
		}
		if (S.rollAmount > 0) { const float Kick = 0.5f * Sin(Age * 0.5f); B.Head->xRot = ToAngle(S.rollAmount, B.Head->xRot, Deg(135) - 0.3f); L.Diagonal(-Kick, Kick); }
	};
}
Motion PandaAdult(const Rig& R) { return Panda(R, false); }
Motion PandaCub(const Rig& R) { return Panda(R, true); }

Motion Turtle(const Rig& R)
{
	Beast B(R);
	return [=](const State& S)
	{
		const FourLegs& L = B.Legs; const float Speed = S.walkAnimationSpeed; B.Base(S);
		if (S.isOnLand) // rows itself forward; digs faster and wider while laying eggs
		{
			const float Row = S.walkAnimationPos * 5, Front = Cos((S.isLayingEgg ? 4 : 1) * Row) * 8 * Speed * (S.isLayingEgg ? 2 : 1), Hind = Cos(Row) * 3 * Speed;
			L.FrontR->yRot = -Front; L.FrontL->yRot = Front; L.HindR->yRot = -Hind; L.HindL->yRot = Hind;
		}
		else { const float Paddle = Cos(S.walkAnimationPos * StepRate * 0.6f) * 0.5f * Speed; L.HindR->xRot = Paddle; L.HindL->xRot = -Paddle; L.FrontR->zRot = -Paddle; L.FrontL->zRot = Paddle; }
	};
}
Motion TurtleAdult(const Rig& R) { Motion T = Turtle(R); Part Eggs = R("egg_belly"), Root = R.Drawn; return [=](const State& S) { T(S); Eggs->visible = S.hasEgg; if (S.hasEgg) Root->y -= 1; }; }

Motion Llama(const Rig& R)
{
	Part Head = R("head"), ChestR = R("right_chest"), ChestL = R("left_chest"); FourLegs L(R);
	return [=](const State& S) { Look(Head, S); L.Trot(S); Show(S.hasChest, { ChestR, ChestL }); };
}

Motion Hoglin(const Rig& R, float DipWhenRamming)
{
	Part Head = R("head"), EarR = R("head/right_ear"), EarL = R("head/left_ear"); FourLegs L(R);
	return [=](const State& S)
	{
		const float Flop = S.walkAnimationSpeed * Sin(S.walkAnimationPos), Pos = S.walkAnimationPos, Reach = 1.2f * S.walkAnimationSpeed;
		EarL->zRot = Deg(40) + Flop; EarR->zRot = -EarL->zRot;
		const float Toss = 1 - std::fabs(10.0f - 2.0f * S.attackAnimationRemainingTicks) / 10; // 0 at both ends of the attack, 1 in the middle
		Head->yRot = Deg(1) * S.yRot; Head->xRot = Mix(Toss, Deg(50), Deg(-20)); Head->y += Toss * DipWhenRamming;
		L.Diagonal(Cos(Pos + Pi) * Reach, Cos(Pos) * Reach);
	};
}
Motion HoglinAdult(const Rig& R) { return Hoglin(R, 0); }
Motion HoglinBaby(const Rig& R) { return Hoglin(R, 2.5f); }

// ---- wolf, fox, cats ----

float ShakeRoll(const State& S, float Delay) // a wolf shaking off water: the twist runs from the head to the tail
{
	const float T = Clamp((S.shakeAnim + Delay) / 1.8f, 0, 1); return Sin(T * Pi) * Sin(T * Pi * 11) * Deg(27);
}
Motion Wolf(const Rig& R, bool bPup)
{
	Beast B(R); Part Tail = R("tail"), Mane = bPup ? nullptr : R("upper_body"), Face = bPup ? B.Head : R("head/real_head"), Brush = bPup ? Tail : R("tail/real_tail");
	return [=](const State& S)
	{
		const FourLegs& L = B.Legs; const float K = S.ageScale;
		Tail->yRot = S.isAngry ? 0 : Step(S);
		if (S.isSitting)
		{
			Shift(B.Body, 0, 4 * K, -2 * K); B.Body->xRot = bPup ? Deg(-45) : Deg(45); Shift(Tail, 0, 9 * K, -2 * K);
			for (Part P : { L.HindR, L.HindL }) { Shift(P, 0, 6.7f * K, -5 * K); P->xRot = Deg(270); }
			for (Part P : { L.FrontR, L.FrontL }) { Shift(P, (P == L.FrontR ? 0.01f : -0.01f) * K, K, 0); P->xRot = Deg(333); }
			if (Mane) { Mane->y += 2; Mane->xRot = Deg(72); Mane->yRot = 0; }
		}
		else L.Trot(S);
		B.Body->zRot = ShakeRoll(S, -0.16f); Face->zRot = S.headRollAngle + ShakeRoll(S, 0); Brush->zRot = ShakeRoll(S, -0.2f); if (Mane) Mane->zRot = ShakeRoll(S, -0.08f);
		Look(B.Head, S); Tail->xRot = S.tailAngle;
	};
}
Motion WolfAdult(const Rig& R) { return Wolf(R, false); }
Motion WolfPup(const Rig& R) { return Wolf(R, true); }

Motion Fox(const Rig& R, bool bCub)
{
	Beast B(R); Part Tail = R("body/tail"); Motion CubSteps = bCub ? R.Steps("FoxBabyAnimation.FOX_BABY_WALK", 1, 2.5f) : nullptr; float Struggle = 0;
	return [=](const State& S) mutable
	{
		const FourLegs& L = B.Legs; const float K = S.ageScale; Part Head = B.Head, Body = B.Body;
		Head->zRot = S.headRollAngle; L.Visible(true); if (bCub) CubSteps(S); else L.Trot(S);
		if (S.isCrouching) // about to pounce: low, wiggling
		{
			const float Wiggle = Cos(S.ageInTicks) * 0.05f; Body->xRot += Deg(6); Head->y += S.crouchAmount * K; Body->y += bCub ? S.crouchAmount / 6 : S.crouchAmount;
			Body->yRot = L.HindR->zRot = L.HindL->zRot = Wiggle; L.FrontR->zRot = L.FrontL->zRot = Wiggle / 2;
		}
		else if (S.isSleeping) // curled up, legs hidden
		{
			L.Visible(false); Body->zRot = -Half;
			if (bCub) { Body->xRot = Deg(-10); Shift(Body, -1.5f, 1.5f, -1.5f); Tail->xRot = Deg(-125); Shift(Tail, -0.7f, 0.9f, 0.6f); Shift(Head, -2, 2.8f, -4); }
			else { Body->y += 5; Tail->xRot = Deg(-150); Shift(Head, 2, 2.99f, 0); }
		}
		else if (S.isSitting)
		{
			Head->xRot = Head->yRot = 0; L.FrontR->xRot = L.FrontL->xRot = Deg(-15);
			if (bCub)
			{
				Body->xRot = Deg(-55); Shift(Body, 0, 3 * K, -4.5f * K); Shift(Tail, 0, -0.6f, -2 * K); Tail->xRot = Deg(55); Head->y -= 0.75f;
				Shift(L.FrontR, 0.01f, 0, -1.5f); Shift(L.FrontL, -0.01f, 0, -1.5f); Shift(L.HindR, 0.01f, 0, -3.75f); Shift(L.HindL, -0.01f, 0, -3.75f);
			}
			else
			{
				Body->xRot = Deg(30); Shift(Body, 0, -7, 3); Tail->xRot = Deg(45); Tail->z -= 1; Shift(Head, 0, -6.5f, 2.75f);
				for (Part P : { L.HindR, L.HindL }) { P->xRot = Deg(-75); Shift(P, 0, 4, -0.25f); }
			}
		}
		if (S.isPouncing && !bCub) { Body->y -= S.crouchAmount / 2; Head->y -= S.crouchAmount / 2; }
		if (S.isSleeping) Turned(Head, 0, Deg(-120), Cos(S.ageInTicks * 0.027f) / 22); else if (!S.isFaceplanted && !S.isCrouching) Look(Head, S);
		if (S.isFaceplanted) { Struggle += 0.67f; L.Diagonal(Cos(Struggle * 0.4662f) * 0.1f, Cos(Struggle * 0.4662f + Pi) * 0.1f); } // stuck head first in snow, legs kicking
	};
}
Motion FoxAdult(const Rig& R) { return Fox(R, false); }
Motion FoxCub(const Rig& R) { return Fox(R, true); }

float BlendTurn(float T, float A, float B) { return Mth::rotLerp(T, A, B); }
Motion Cat(const Rig& R, bool bKitten)
{
	Beast B(R); Part Tail = R("tail1"), Tip = R("tail2");
	return [=](const State& S)
	{
		const FourLegs& L = B.Legs; const float K = S.ageScale; Part Head = B.Head, Body = B.Body;
		if (S.isCrouching) { Body->y += K; Head->y += 2 * K; Tail->y += K; Shift(Tip, 0, -4 * K, 2 * K); Tail->xRot = Tip->xRot = Half; }
		else if (S.isSprinting) { Tip->y = Tail->y; Tip->z += 2 * K; Tail->xRot = Tip->xRot = Half; }
		Look(Head, S);
		if (!S.isSitting)
		{
			if (!bKitten) Body->xRot = Half;
			if (S.isSprinting) { L.HindL->xRot = Step(S, 0, 1); L.HindR->xRot = Step(S, 0.3f, 1); L.FrontL->xRot = Step(S, Pi + 0.3f, 1); L.FrontR->xRot = Step(S, Pi, 1); } // bounds: hind pair, then front pair
			else L.Diagonal(Step(S, Pi, 1), Step(S, 0, 1));
			Tip->xRot = Deg(99) + Deg(S.isSprinting ? 18 : S.isCrouching ? 27 : 45) * Cos(S.walkAnimationPos) * S.walkAnimationSpeed;
		}
		else if (bKitten) { Body->xRot -= Deg(25); Body->y += 1.25f; Head->z += 0.75f; Tail->xRot += Deg(31.25); Shift(Tail, 0, 4, -0.9f); L.HindL->z -= 0.9f; L.HindR->z -= 0.9f; }
		else
		{
			Body->xRot = Deg(45); Shift(Body, 0, -4 * K, 5 * K); Shift(Head, 0, -3.3f * K, K); Shift(Tail, 0, 8 * K, -2 * K); Shift(Tip, 0, 2 * K, -0.8f * K); Tail->xRot = Deg(99); Tip->xRot = Deg(153);
			for (Part P : { L.FrontL, L.FrontR }) { P->xRot = Deg(-9); Shift(P, 0, 2 * K, -2 * K); }
			for (Part P : { L.HindL, L.HindR }) { P->xRot = -Half; Shift(P, 0, 3 * K, -4 * K); }
		}
		if (S.lieDownAmount > 0) // stretched out on its side
		{
			const float T = S.lieDownAmount, Tt = S.lieDownAmountTail;
			if (bKitten)
			{
				Body->x += 1; Head->xRot = BlendTurn(T, Head->xRot, Deg(10)); Head->zRot = BlendTurn(T, Head->zRot, Deg(-75)); Shift(Head, 1.5f, 0.75f, -0.5f);
				L.FrontR->xRot = Deg(-45); Shift(L.FrontR, 3.5f, -0.5f, 0); L.FrontL->xRot = -Half; Shift(L.FrontL, 1.5f, -1, -2);
				Turned(L.HindR, Deg(40), Deg(20), Deg(-20)); Shift(L.HindR, 2.5f, -0.25f, 0.5f); Shift(L.HindL, 1.5f, 0, -1);
				Tail->xRot += BlendTurn(Tt, Tail->xRot, Deg(-30)); Tail->yRot += BlendTurn(Tt, Tail->yRot, 0); Tail->zRot += BlendTurn(Tt, Tail->zRot, Deg(-10)); Shift(Tail, 1, 0.5f, -0.25f);
			}
			else
			{
				Head->zRot = BlendTurn(T, Head->zRot, 0.3f - Half); Head->yRot = BlendTurn(T, Head->yRot, Half - 0.3f);
				L.FrontL->xRot = 0.3f - Half; L.FrontR->xRot = 1.1f - Half; L.FrontR->zRot = -0.2f; L.FrontR->x += K; L.HindL->xRot = -0.4f; L.HindR->xRot = 0.5f; L.HindR->zRot = -0.5f; Shift(L.HindR, 0.8f * K, 2 * K, 0);
				Tail->xRot = BlendTurn(Tt, Tail->xRot, 0.8f); Tip->xRot = BlendTurn(Tt, Tip->xRot, -0.4f);
			}
		}
		if (S.relaxStateOneAmount > 0) Head->xRot = BlendTurn(S.relaxStateOneAmount, Head->xRot, -0.58177644f);
	};
}
Motion CatAdult(const Rig& R) { return Cat(R, false); }
Motion Kitten(const Rig& R) { return Cat(R, true); }

// ---- horses ----

struct HorseBuild // what differs between a horse and the foals
{
	float RearHind = Deg(15), RearFront = Deg(-60), FrontUp = 12, FrontOut = 4, TailRest = 0, HeadRearing = -8, HeadEating = 7; bool bLowHead = false; // bLowHead: a donkey foal, everything hangs on the body
};
Motion Horse(const Rig& R, const HorseBuild& H)
{
	const std::string On = H.bLowHead ? "body/" : ""; Part Body = R("body"), Neck = R(On + "head_parts"), Tail = R("body/tail"); FourLegs L(R, On);
	return [=](const State& S)
	{
		const float Pos = S.walkAnimationPos, Speed = S.walkAnimationSpeed, Rear = S.standAnimation, Eat = S.eatAnimation, Down = 1 - Rear, Rest = 1 - std::max(Rear, Eat), Breath = Sin(S.ageInTicks) * 0.05f;
		const float Pitch = H.bLowHead ? Deg(-30) : Deg(1) * S.xRot + (Speed > 0.2f ? Cos(Pos * 0.8f) * 0.15f * Speed : 0);
		Neck->xRot = Rear * (Deg(15) + Pitch) + Eat * ((H.bLowHead ? Half : Deg(125)) + Breath) + Rest * (Deg(30) + Pitch + S.feedingAnimation * Breath);
		Neck->yRot = Deg(1) * Clamp(S.yRot, -20, 20) * (Rear + Rest);
		if (H.bLowHead) { Neck->y = Mix(Eat, Neck->y, H.HeadEating); Neck->z = Mix(Rear, Neck->z, -3.6f); }
		else { Neck->y += Mix(Eat, Rear * H.HeadRearing, H.HeadEating); Neck->z = Mix(Rear, Neck->z, -4); }
		Body->xRot = Rear * Deg(-45) + Down * Body->xRot;
		const float Stride = Cos((S.isInWater ? 0.2f : 1) * Pos * StepRate + Pi) * Speed * Down, Paw = Cos(S.ageInTicks * 0.6f + Pi);
		Shift(L.FrontL, 0, -H.FrontUp * Rear, H.FrontOut * Rear); L.FrontR->y = L.FrontL->y; L.FrontR->z = L.FrontL->z;
		L.FrontL->xRot = (H.RearFront + Paw) * Rear + 0.8f * Stride; L.FrontR->xRot = (H.RearFront - Paw) * Rear - 0.8f * Stride;
		L.HindL->xRot = H.RearHind * Rear - 0.5f * Stride; L.HindR->xRot = H.RearHind * Rear + 0.5f * Stride;
		if (H.bLowHead) { L.HindL->y = Mix(Rear, L.HindL->y, -0.3f); L.HindR->y = Mix(Rear, L.HindL->y, -0.3f); }
		Tail->xRot = H.TailRest + Deg(30) + Speed * 0.75f; Shift(Tail, 0, Speed * S.ageScale, 2 * Speed * S.ageScale); Tail->yRot = S.animateTail ? Cos(S.ageInTicks * 0.7f) : 0;
	};
}
Motion HorseAdult(const Rig& R) { return Horse(R, {}); }
Motion Foal(const Rig& R) { HorseBuild H; H.FrontUp = 4; H.FrontOut = 0; H.TailRest = -Half; H.HeadRearing = -2; H.HeadEating = 2; return Horse(R, H); }
Motion WithChests(const Rig& R, Motion Base) { Part A = R("body/left_chest"), B = R("body/right_chest"); return [=](const State& S) { Base(S); Show(S.hasChest, { A, B }); }; }
Motion Donkey(const Rig& R) { return WithChests(R, Horse(R, {})); }
Motion DonkeyFoal(const Rig& R) { HorseBuild H; H.RearHind = Deg(60); H.RearFront = 0; H.FrontUp = 1; H.FrontOut = 0.5f; H.TailRest = Deg(-45); H.HeadEating = -1.2f; H.bLowHead = true; return WithChests(R, Horse(R, H)); }
Motion HorseSaddle(const Rig& R) { Motion M = Horse(R, {}); Part A = R("head_parts/left_saddle_line"), B = R("head_parts/right_saddle_line"); return [=](const State& S) { M(S); Show(S.isRidden, { A, B }); }; }

Motion Camel(const Rig& R, const std::string& Set)
{
	Part Head = R("body/head"); Motion Walk = R.Steps(Set + "WALK", 2, 2.5f);
	Motion Rest = R.AllTimed(Set, { { "SIT", &State::sitAnimationState }, { "SIT_POSE", &State::sitPoseAnimationState }, { "STANDUP", &State::sitUpAnimationState }, { "IDLE", &State::idleAnimationState }, { "DASH", &State::dashAnimationState } });
	return [=](const State& S)
	{
		float Pitch = Clamp(S.xRot, -25, 45); if (S.jumpCooldown > 0) Pitch = Clamp(Pitch + 45 * S.jumpCooldown / 55, -25, 70); // looks up after a dash
		Head->yRot = Deg(1) * Clamp(S.yRot, -30, 30); Head->xRot = Deg(1) * Pitch; Walk(S); Rest(S);
	};
}
Motion CamelAdult(const Rig& R) { return Camel(R, "CamelAnimation.CAMEL_"); }
Motion CamelCalf(const Rig& R) { return Camel(R, "CamelBabyAnimation.CAMEL_BABY_"); }
Motion CamelSaddle(const Rig& R) { Motion M = CamelAdult(R); Part Reins = R("body/head/reins"); return [=](const State& S) { M(S); Reins->visible = S.isRidden; }; }

// ---- people and everything built like them ----

enum Held : int32 { HeldNothing, HeldItem, HeldShield, HeldBow, HeldTrident, HeldCrossbowLoading, HeldCrossbow, HeldSpyglass, HeldHorn, HeldBrush, HeldSpear }; // order of the state's arm poses
bool UsesBothHands(int32 H) { return H == HeldBow || H == HeldCrossbowLoading || H == HeldCrossbow; }
bool LeadsOtherArm(int32 H) { return UsesBothHands(H) || H == HeldTrident; }

struct Blow { float Out, Back; explicit Blow(float T) : Out(Sin(T * Pi)), Back(Sin((1 - (1 - T) * (1 - T)) * Pi)) {} }; // one hit, T 0..1

struct Arms
{
	Part R, L;
	Part Of(int32 Side) const { return Side == 1 ? R : L; }                  // 0 left, 1 right
	static float Sign(int32 Side) { return Side == 1 ? 1.0f : -1.0f; }
	static void Breathe(Part A, float Age, float Way) { A->zRot += Way * (Cos(Age * 0.09f) * 0.05f + 0.05f); A->xRot += Way * Sin(Age * 0.067f) * 0.05f; }
	void Breathe(float Age) const { Breathe(R, Age, 1); Breathe(L, Age, -1); }
	void AimCrossbow(Part Head, int32 Side) const
	{
		Part Hold = Of(Side), Trigger = Of(1 - Side); const float W = Sign(Side);
		Hold->yRot = Head->yRot - 0.3f * W; Hold->xRot = Head->xRot - Half + 0.1f; Trigger->yRot = Head->yRot + 0.6f * W; Trigger->xRot = Head->xRot - 1.5f;
	}
	void LoadCrossbow(float Full, float Ticks, int32 Side) const
	{
		Part Hold = Of(Side), Pull = Of(1 - Side); const float W = Sign(Side), T = Clamp(Ticks, 0, Full) / Full, Low = 0.6f - Half;
		Hold->yRot = -0.8f * W; Hold->xRot = Low; Pull->yRot = Mix(T, 0.4f, 0.85f) * W; Pull->xRot = Mix(T, Low, -Half);
	}
	void ChopDown(int32 Main, float T, float Age) const // a weapon swung from above the head
	{
		const Blow B(T); Part A = Of(Main), Off = Of(1 - Main);
		A->xRot = Deg(-108) + Cos(Age * 0.09f) * 0.15f + B.Out * 2.2f - B.Back * 0.4f; Off->xRot = Cos(Age * 0.19f) * 0.5f + B.Out * 1.2f - B.Back * 0.4f;
		R->yRot = Deg(9); L->yRot = Deg(-9); R->zRot = L->zRot = 0; Breathe(Age);
	}
	void Reach(bool bAngry, const State& S) const // a zombie's stretched arms
	{
		if (S.rightArmPose == HeldSpear || S.leftArmPose == HeldSpear) return;
		const bool bRaise = !S.isBaby || S.mainHandEmpty; const float W = bRaise ? 1.0f : -1.0f; const Blow B(S.swingAnimation);
		const float X = (bRaise ? -Pi / (bAngry ? 1.5f : 2.25f) : 0) + W * B.Out * 1.2f - B.Back * 0.4f, Y = 0.1f - W * B.Out * 0.6f;
		if (S.rightArmPose != HeldTrident) Turned(R, X, -W * Y, 0);
		if (S.leftArmPose != HeldTrident) Turned(L, X, W * Y, 0);
	}
};

struct Biped
{
	Part Head, Hat, Body, LegR, LegL; Arms A;
	explicit Biped(const Rig& R) : Head(R("head")), Hat(R("head/hat")), Body(R("body")), LegR(R("right_leg")), LegL(R("left_leg")), A{ R("right_arm"), R("left_arm") } {}

	void Hold(const State& S, int32 Side) const
	{
		Part M = A.Of(Side), O = A.Of(1 - Side); const float W = Arms::Sign(Side);
		auto Relaxed = [M](float Lift) { M->xRot = M->xRot * 0.5f - Lift; M->yRot = 0; }; // half the walking swing, lifted a little
		switch (S.getArmPose(Side))
		{
		case HeldNothing: M->yRot = 0; break;
		case HeldItem: Relaxed(Deg(18)); break;
		case HeldBrush: Relaxed(Deg(36)); break;
		case HeldTrident: Relaxed(Pi); break;
		case HeldShield: M->xRot = M->xRot * 0.5f - Deg(54) + Clamp(Head->xRot, Deg(-80), Deg(25)); M->yRot = Deg(-30) * W + Clamp(Head->yRot, Deg(-30), Deg(30)); break;
		case HeldBow: M->yRot = Head->yRot - 0.1f * W; O->yRot = Head->yRot + 0.5f * W; M->xRot = O->xRot = Head->xRot - Half; break;
		case HeldCrossbowLoading: A.LoadCrossbow(S.maxCrossbowChargeDuration, S.ticksUsingItem, Side); break;
		case HeldCrossbow: A.AimCrossbow(Head, Side); break;
		case HeldSpyglass: M->xRot = Clamp(Head->xRot - Deg(110) - (S.isCrouching ? Deg(15) : 0), -2.4f, 3.3f); M->yRot = Head->yRot - Deg(15) * W; break;
		case HeldHorn: M->xRot = Clamp(Head->xRot, -1.2f, 1.2f) - Deg(85); M->yRot = Head->yRot - Deg(30) * W; break;
		case HeldSpear:
		{
			const float* Sway = S.spearSway[Side]; const bool bFlat = S.isFallFlying || S.swimAmount > 0;
			M->yRot = Clamp(Head->yRot - 0.1f * W, Deg(-60), Deg(60)) + Sway[0]; M->zRot += Sway[1]; M->xRot = Clamp(Head->xRot - Half + 0.8f - (bFlat ? Deg(55) : 0), Deg(-120), Deg(30)) + Sway[2]; break;
		}
		}
	}
	void Hit(const State& S) const // the arm that swings, and the body turning with it
	{
		const float T = S.swingAnimation; if (T <= 0 || S.swingHand < 0) return;
		const int32 Side = asArm(S.swingHand, S.mainArm); const float Twist = Sin(std::sqrt(T) * Turn) * 0.2f * Arms::Sign(Side), Out = 5 * S.ageScale; Part M = A.Of(Side);
		Body->yRot = Twist; A.R->z = Sin(Twist) * Out; A.R->x = -Cos(Twist) * Out; A.L->z = -A.R->z; A.L->x = -A.R->x;
		if (S.swingType != SwingAnimationType::STAB) { A.R->yRot += Twist; A.L->yRot += Twist; A.L->xRot += Twist; }
		if (S.swingType == SwingAnimationType::WHACK)
		{
			const float Rise = 1 - T, Fast = 1 - Rise * Rise * Rise * Rise, Arc = Sin(T * Pi);
			M->xRot -= Sin(Fast * Pi) * 1.2f - Arc * (Head->xRot - 0.7f) * 0.75f; M->yRot += Twist * 2; M->zRot -= Arc * 0.4f;
		}
		else if (S.swingType == SwingAnimationType::STAB) // draw back, thrust, return (parts of the swing: 0-5 %, 5-20 %, 40-100 %)
		{
			auto Span = [T](float From, float To) { return Clamp((T - From) / (To - From), 0, 1); }; const float Thrust = Span(0.05f, 0.2f);
			M->xRot += Deg(1) * (90 * Ease::inOutSine(Span(0, 0.05f)) - 120 * Thrust * Thrust + 30 * Ease::inOutExpo(Span(0.4f, 1)));
		}
	}
	void Swim(const State& S) const
	{
		const float T = S.swimAmount, At = std::fmod(S.walkAnimationPos, 26.0f); if (!S.isFallFlying) Head->xRot = ToAngle(T, Head->xRot, Deg(-45));
		if (!S.isUsingItem) // a stroke of 26: arms sweep out (14), pull through (8), come back together (4)
		{
			const float Pull = (At - 14) / 8, Join = (At - 22) / 4, Lift = Half * (At < 14 ? 0 : At < 22 ? Pull : 1 - Join), Open = 1.8707964f * (At < 14 ? At * (65 - At) / 714 : At < 22 ? 1 - Pull : 0);
			const int32 Busy = S.swingHand >= 0 ? asArm(S.swingHand, S.mainArm) : -1; const float TR = S.rightArmPose == HeldSpear || Busy == 1 ? 0 : T, TL = S.leftArmPose == HeldSpear || Busy == 0 ? 0 : T;
			Turned(A.L, ToAngle(TL, A.L->xRot, Lift), ToAngle(TL, A.L->yRot, Pi), ToAngle(TL, A.L->zRot, Pi + Open)); Turned(A.R, Mix(TR, A.R->xRot, Lift), Mix(TR, A.R->yRot, Pi), Mix(TR, A.R->zRot, Pi - Open));
		}
		LegL->xRot = Mix(T, LegL->xRot, 0.3f * Cos(S.walkAnimationPos / 3 + Pi)); LegR->xRot = Mix(T, LegR->xRot, 0.3f * Cos(S.walkAnimationPos / 3));
	}
	// Everything a person does. OnHit and OnSwim take the place of the usual ones.
	void Act(const State& S, const Motion& OnHit = nullptr, const Motion& OnSwim = nullptr) const
	{
		Look(Head, S); if (S.isFallFlying) Head->xRot = Deg(-45);
		const float Near = Step(S, 0, 1) / S.speedValue, Far = Step(S, Pi, 1) / S.speedValue;
		A.R->xRot = Far; A.L->xRot = Near; Turned(LegR, Near * 1.4f, 0.005f, 0.005f); Turned(LegL, Far * 1.4f, -0.005f, -0.005f);
		if (S.isPassenger) { A.R->xRot -= Deg(36); A.L->xRot -= Deg(36); Turned(LegR, Deg(-81), Deg(18), Deg(4.5)); Turned(LegL, Deg(-81), Deg(-18), Deg(-4.5)); }
		// The arm that matters more goes first; it may place the other one too.
		const int32 Off = 1 - S.mainArm, First = S.isUsingItem ? asArm(S.useItemHand, S.mainArm) : UsesBothHands(S.getArmPose(Off)) ? S.mainArm : Off;
		Hold(S, First); if (!LeadsOtherArm(S.getArmPose(First))) Hold(S, 1 - First);
		if (OnHit) OnHit(S); else Hit(S);
		if (S.isCrouching) { Body->xRot = 0.5f; for (Part P : { A.R, A.L }) { P->xRot += 0.4f; P->y += 3.2f; } LegR->z += 4; LegL->z += 4; Head->y += 4.2f; Body->y += 3.2f; }
		if (S.rightArmPose != HeldSpyglass) Arms::Breathe(A.R, S.ageInTicks, 1);
		if (S.leftArmPose != HeldSpyglass) Arms::Breathe(A.L, S.ageInTicks, -1);
		if (S.swimAmount > 0) { if (OnSwim) OnSwim(S); else Swim(S); }
	}
};

Motion Person(const Rig& R) { Biped B(R); return [=](const State& S) { B.Act(S); }; }
Motion Player(const Rig& R)
{
	Biped B(R); Part Jacket = R("body/jacket"), SleeveR = R("right_arm/right_sleeve"), SleeveL = R("left_arm/left_sleeve"), PantsR = R("right_leg/right_pants"), PantsL = R("left_leg/left_pants");
	return [=](const State& S)
	{
		Show(!S.isSpectator, { B.Body, B.A.R, B.A.L, B.LegR, B.LegL }); B.Hat->visible = S.showHat; Jacket->visible = S.showJacket;
		SleeveR->visible = S.showRightSleeve; SleeveL->visible = S.showLeftSleeve; PantsR->visible = S.showRightPants; PantsL->visible = S.showLeftPants; B.Act(S);
	};
}
Motion Cape(const Rig& R)
{
	Motion P = Player(R); Part C = R("body/cape");
	return [=](const State& S)
	{
		P(S); const float Side = S.capeLean2 / 2;
		C->rotateBy(Quat::Axis(-Pi, 0, 1, 0) * Quat::Axis(Deg(1) * (6 + S.capeLean / 2 + S.capeFlap), 1, 0, 0) * Quat::Axis(Deg(1) * Side, 0, 0, 1) * Quat::Axis(Deg(1) * (180 - Side), 0, 1, 0));
	};
}
Motion Zombie(const Rig& R) { Biped B(R); Motion Hit = [=](const State& S) { B.Hit(S); B.A.Reach(S.isAggressive, S); }; return [=](const State& S) { B.Act(S, Hit); }; }
Motion Drowned(const Rig& R)
{
	Biped B(R); Motion Hit = [=](const State& S) { B.Hit(S); B.A.Reach(S.isAggressive, S); };
	Motion Swim = [=](const State& S)
	{
		const float T = S.swimAmount, Kick = T * Sin(0.1f * S.ageInTicks); Part Ra = B.A.R, La = B.A.L;
		Ra->xRot = ToAngle(T, Ra->xRot, Deg(-144)) + 0.35f * Kick; La->xRot = ToAngle(T, La->xRot, Deg(-144)) - 0.35f * Kick; Ra->zRot = ToAngle(T, Ra->zRot, -0.15f); La->zRot = ToAngle(T, La->zRot, 0.15f);
		B.LegL->xRot -= 0.55f * Kick; B.LegR->xRot += 0.55f * Kick; B.Head->xRot = 0;
	};
	return [=](const State& S) { B.Act(S, Hit, Swim); };
}
Motion Skeleton(const Rig& R)
{
	Biped B(R);
	return [=](const State& S)
	{
		B.Act(S); if (!S.isAggressive || S.isHoldingBow) return;
		const Blow H(S.swingAnimation); const float Y = 0.1f - H.Out * 0.6f, X = -Half - H.Out * 1.2f + H.Back * 0.4f; Turned(B.A.R, X, -Y, 0); Turned(B.A.L, X, Y, 0); B.A.Breathe(S.ageInTicks);
	};
}
Motion Bogged(const Rig& R) { Motion M = Skeleton(R); Part Caps = R("head/mushrooms"); return [=](const State& S) { M(S); Caps->visible = !S.isSheared; }; }

Motion Enderman(const Rig& R)
{
	Biped B(R);
	return [=](const State& S)
	{
		B.Act(S); B.Head->visible = true; for (Part P : { B.A.R, B.A.L, B.LegR, B.LegL }) P->xRot = Clamp(P->xRot * 0.5f, -0.4f, 0.4f); // long limbs, small swings
		if (!S.carriedBlockEmpty) { B.A.R->xRot = B.A.L->xRot = -0.5f; B.A.R->zRot = 0.05f; B.A.L->zRot = -0.05f; }
		if (S.isCreepy) { B.Head->y -= 5; B.Hat->y += 5; } // the jaw opens
	};
}

struct PigEars
{
	Part R, L; float Rest; PigEars(const Rig& G, float RestDeg) : R(G("head/right_ear")), L(G("head/left_ear")), Rest(Deg(RestDeg)) {}
	void Flap(const State& S) const { const float T = S.ageInTicks * 0.1f + S.walkAnimationPos * 0.5f, W = 0.08f + S.walkAnimationSpeed * 0.4f; L->zRot = -Rest - Cos(T * 1.2f) * W; R->zRot = Rest + Cos(T) * W; }
};
Motion Piglin(const Rig& R, float EarDeg)
{
	enum { Melee, Aiming, Loading, Admiring, Dancing };
	Biped B(R); PigEars Ears(R, EarDeg);
	Motion Hit = [=](const State& S) { if (S.swingAnimation > 0 && S.armPose == Melee) B.A.ChopDown(S.mainArm, S.swingAnimation, S.ageInTicks); else B.Hit(S); };
	return [=](const State& S)
	{
		B.Act(S, Hit); Ears.Flap(S);
		switch (S.armPose)
		{
		case Melee: if (S.swingAnimation == 0) B.A.Of(S.mainArm)->xRot = -1.8f; break; // weapon held high
		case Aiming: B.A.AimCrossbow(B.Head, S.mainArm); break;
		case Loading: B.A.LoadCrossbow(S.maxCrossbowChageDuration, S.ticksUsingItem, S.mainArm); break;
		case Admiring: { B.Head->xRot = 0.5f; B.Head->yRot = 0; Part Off = B.A.Of(1 - S.mainArm); Off->yRot = -0.5f * Arms::Sign(1 - S.mainArm); Off->xRot = -0.9f; break; }
		case Dancing:
		{
			const float T = S.ageInTicks / 60, Hop = Sin(T * 40);
			Ears.R->zRot = Deg(30) + Deg(10) * Sin(T * 30); Ears.L->zRot = Deg(-30) - Deg(10) * Cos(T * 30); Shift(B.Head, Sin(T * 10), Hop + 0.4f, 0);
			B.A.R->zRot = Deg(70) + Deg(10) * Cos(T * 40); B.A.L->zRot = -B.A.R->zRot; B.A.R->y += Hop * 0.5f - 0.5f; B.A.L->y += Hop * 0.5f + 0.5f; B.Body->y += Hop * 0.35f; break;
		}
		}
	};
}
Motion PiglinAdult(const Rig& R) { return Piglin(R, 30); }
Motion PiglinBaby(const Rig& R) { return Piglin(R, 5); }
Motion ZombiePiglin(const Rig& R, float EarDeg) { Motion Z = Zombie(R); PigEars Ears(R, EarDeg); return [=](const State& S) { Z(S); Ears.Flap(S); }; }
Motion ZombiePiglinAdult(const Rig& R) { return ZombiePiglin(R, 30); }
Motion ZombiePiglinBaby(const Rig& R) { return ZombiePiglin(R, 5); }

Motion StandArmour(const Rig& R) // an armour stand's limbs as placed by commands or map makers
{
	Biped B(R);
	return [=](const State& S) { B.Act(S); TurnedDeg(B.Head, S.stand_headPose); TurnedDeg(B.Body, S.stand_bodyPose); TurnedDeg(B.A.L, S.stand_leftArmPose); TurnedDeg(B.A.R, S.stand_rightArmPose); TurnedDeg(B.LegL, S.stand_leftLegPose); TurnedDeg(B.LegR, S.stand_rightLegPose); };
}
Motion Stand(const Rig& R)
{
	Motion M = StandArmour(R); Part Plate = R("base_plate"), ArmR = R("right_arm"), ArmL = R("left_arm"), Sticks[] = { R("right_body_stick"), R("left_body_stick"), R("shoulder_stick") }; R("head/hat")->visible = false;
	return [=](const State& S) { M(S); Plate->yRot = -Deg(1) * S.yRot; Plate->visible = S.showBasePlate; Show(S.showArms, { ArmR, ArmL }); for (Part P : Sticks) TurnedDeg(P, S.stand_bodyPose); };
}

Motion Illager(const Rig& R)
{
	enum { Crossed, Attacking, Casting, Bow, Aiming, Loading, Cheering };
	Part Head = R("head"), Folded = R("arms"), LegR = R("right_leg"), LegL = R("left_leg"); Arms A{ R("right_arm"), R("left_arm") }; R("head/hat")->visible = false;
	return [=](const State& S)
	{
		Look(Head, S);
		if (S.isRiding) { Turned(A.R, Deg(-36), 0, 0); Turned(A.L, Deg(-36), 0, 0); Turned(LegR, Deg(-81), Deg(18), Deg(4.5)); Turned(LegL, Deg(-81), Deg(-18), Deg(-4.5)); }
		else { const float Near = Step(S, 0, 1), Far = Step(S, Pi, 1); Turned(A.R, Far, 0, 0); Turned(A.L, Near, 0, 0); Turned(LegR, Near * 0.7f, 0, 0); Turned(LegL, Far * 0.7f, 0, 0); }
		const float Wave = Cos(S.ageInTicks * StepRate); auto Spread = [&] { A.R->z = A.L->z = 0; A.R->x = -5; A.L->x = 5; };
		switch (S.armPose)
		{
		case Attacking: if (S.mainHandEmpty) { A.Reach(true, S); A.Breathe(S.ageInTicks); } else A.ChopDown(S.mainArm, S.swingAnimation, S.ageInTicks); break;
		case Casting: Spread(); Turned(A.R, Wave * 0.25f, 0, Deg(135)); Turned(A.L, Wave * 0.25f, 0, Deg(-135)); break;
		case Bow: A.R->yRot = Head->yRot - 0.1f; A.R->xRot = Head->xRot - Half; Turned(A.L, Head->xRot - Deg(54), Head->yRot - 0.4f, Half); break;
		case Aiming: A.AimCrossbow(Head, 1); break;
		case Loading: A.LoadCrossbow(S.maxCrossbowChargeDuration, S.ticksUsingItem, 1); break;
		case Cheering: Spread(); Turned(A.R, Wave * 0.05f, 0, Deg(153)); Turned(A.L, Wave * 0.05f, 0, Deg(-135)); break;
		}
		Folded->visible = S.armPose == Crossed; Show(S.armPose != Crossed, { A.R, A.L });
	};
}
Motion Villager(const Rig& R)
{
	Part Head = R("head"), LegR = R("right_leg"), LegL = R("left_leg");
	return [=](const State& S) { Look(Head, S); Head->zRot = 0; if (S.isUnhappy) { Head->zRot = 0.3f * Sin(0.45f * S.ageInTicks); Head->xRot = 0.4f; } LegR->xRot = Step(S, 0, 0.7f); LegL->xRot = Step(S, Pi, 0.7f); LegR->yRot = LegL->yRot = 0; };
}
Motion Witch(const Rig& R)
{
	Part Head = R("head"), Nose = R("head/nose"), LegR = R("right_leg"), LegL = R("left_leg");
	return [=](const State& S)
	{
		Look(Head, S); LegR->xRot = Step(S, 0, 0.7f); LegL->xRot = Step(S, Pi, 0.7f); const float T = S.ageInTicks * 0.01f * (S.entityId % 10); // every witch twitches at its own pace
		Nose->xRot = Sin(T) * Deg(4.5); Nose->zRot = Cos(T) * Deg(2.5); if (S.isHoldingItem) { Nose->setPos(0, 1, -1.5f); Nose->xRot = -0.9f; }
	};
}
Motion IronGolem(const Rig& R)
{
	Part Head = R("head"), ArmR = R("right_arm"), ArmL = R("left_arm"), LegR = R("right_leg"), LegL = R("left_leg");
	return [=](const State& S)
	{
		const float Stomp = 1.5f * Mth::triangleWave(S.walkAnimationPos, 13), Speed = S.walkAnimationSpeed;
		if (S.attackTicksRemaining > 0) ArmR->xRot = ArmL->xRot = -2 + 1.5f * Mth::triangleWave(S.attackTicksRemaining, 10);
		else if (S.offerFlowerTick > 0) { ArmR->xRot = -0.8f + 0.025f * Mth::triangleWave((float)S.offerFlowerTick, 70); ArmL->xRot = 0; }
		else { ArmR->xRot = (Stomp - 0.2f) * Speed; ArmL->xRot = (-Stomp - 0.2f) * Speed; }
		Look(Head, S); LegR->xRot = -Stomp * Speed; LegL->xRot = Stomp * Speed; LegR->yRot = LegL->yRot = 0;
	};
}
Motion SnowGolem(const Rig& R) // the arms ride on the middle ball
{
	Part Head = R("head"), Middle = R("upper_body"), ArmR = R("right_arm"), ArmL = R("left_arm");
	return [=](const State& S)
	{
		Look(Head, S); const float Y = Head->yRot * 0.25f, X = Cos(Y) * 5, Z = Sin(Y) * 5; Middle->yRot = ArmL->yRot = Y; ArmR->yRot = Y + Pi; ArmL->x = X; ArmL->z = -Z; ArmR->x = -X; ArmR->z = Z;
	};
}
Motion Ravager(const Rig& R)
{
	Part Neck = R("neck"), Head = R("neck/head"), Mouth = R("neck/head/mouth"); FourLegs L(R);
	return [=](const State& S)
	{
		if (const float T = S.attackTicksRemaining; T > 0) // lunges with an open mouth
		{
			const float Out = (1 + Mth::triangleWave(T, 10)) / 2, Far = Out * Out * Out * 12; Neck->z = Far - 6.5f; Neck->y = -7 - Far * Sin(Neck->xRot);
			Mouth->xRot = T > 5 ? Sin((T - 4) / 4) * Deg(72) : Deg(9) * Sin(Pi * T / 10);
		}
		else
		{
			const bool bDazed = S.stunnedTicksRemaining > 0; Neck->setPos(bDazed ? Sin(S.stunnedTicksRemaining / 4) * 3 : 0, Sin(Neck->xRot) - 7, 5.5f); Neck->xRot = bDazed ? Deg(12.6) : 0;
			Mouth->xRot = bDazed ? Deg(9) : S.roarAnimation > 0 ? Half * Sin(S.roarAnimation * Deg(45)) : Deg(1.8);
		}
		Look(Head, S); L.Diagonal(Step(S, 0, 0.4f), Step(S, Pi, 0.4f));
	};
}

// ---- birds, bats and other fliers ----

Motion Chicken(const Rig& R)
{
	Part LegR = R("right_leg"), LegL = R("left_leg"), WingR = R("right_wing"), WingL = R("left_wing");
	return [=](const State& S) { LegR->xRot = Step(S); LegL->xRot = Step(S, Pi); WingR->zRot = (Sin(S.flap) + 1) * S.flapSpeed; WingL->zRot = -WingR->zRot; };
}
Motion Hen(const Rig& R) { Motion M = Chicken(R); Part Head = R("head"); return [=](const State& S) { M(S); Look(Head, S); }; }

Motion Parrot(const Rig& R)
{
	enum { Flying, Standing, Sitting, Party };
	Part Head = R("head"), Body = R("body"), Tail = R("tail"), WingR = R("right_wing"), WingL = R("left_wing"), LegR = R("right_leg"), LegL = R("left_leg");
	return [=](const State& S)
	{
		auto Move = [&](float X, float Y) { for (Part P : { Head, Body, Tail, WingR, WingL }) Shift(P, X, Y, 0); }; const float Spread = 0.0873f + (S.pose == Sitting ? 0 : S.flapAngle), Age = S.ageInTicks;
		Look(Head, S); WingR->zRot = Spread; WingL->zRot = -Spread;
		if (S.pose == Party) { Move(Cos(Age), Sin(Age)); Turned(Head, 0, 0, Sin(Age) * 0.4f); LegL->zRot = Deg(-20); LegR->zRot = Deg(20); return; }
		const float Drop = S.pose == Sitting ? 1.9f : S.flapAngle * 0.3f; Move(0, Drop); LegL->y += Drop; LegR->y += Drop;
		if (S.pose == Sitting) { Tail->xRot += Deg(30); LegL->xRot += Half; LegR->xRot += Half; return; }
		Tail->xRot += Step(S, 0, 0.3f);
		if (S.pose == Flying) { LegL->xRot += Deg(40); LegR->xRot += Deg(40); } else if (S.pose == Standing) { LegL->xRot += Step(S); LegR->xRot += Step(S, Pi); }
	};
}
Motion Bat(const Rig& R) { Part Head = R("head"); Motion M = R.AllTimed("BatAnimation.BAT_", { { "FLYING", &State::flyAnimationState }, { "RESTING", &State::restAnimationState } }); return [=](const State& S) { if (S.isResting) Head->yRot = Deg(1) * S.yRot; M(S); }; }

Motion Bee(const Rig& R, bool bAntennae)
{
	Part Bone = R("bone"), Sting = R("bone/body/stinger"), WingR = R("bone/right_wing"), WingL = R("bone/left_wing"), Front = R("bone/front_legs"), Mid = R("bone/middle_legs"), Back = R("bone/back_legs");
	std::vector<Part> Feelers; if (bAntennae) Feelers = { R("bone/body/left_antenna"), R("bone/body/right_antenna") };
	return [=](const State& S)
	{
		Sting->visible = S.hasStinger;
		if (!S.isOnGround)
		{
			WingR->yRot = 0; WingR->zRot = Cos(S.ageInTicks * 120.32113f * Deg(1)) * Deg(27); WingL->xRot = WingR->xRot; WingL->yRot = 0; WingL->zRot = -WingR->zRot; Front->xRot = Mid->xRot = Back->xRot = Deg(45);
			if (!S.isAngry) // calm: rises and sinks, legs trailing
			{
				const float Bob = Cos(S.ageInTicks * 0.18f); Bone->xRot = 0.1f + Bob * Deg(4.5); Bone->y -= Bob * 0.9f; Front->xRot = Deg(22.5) - Bob * Deg(18); Back->xRot = Deg(45) - Bob * Deg(9);
				for (Part P : Feelers) P->xRot = Bob * Deg(5.4);
			}
		}
		if (S.rollAmount > 0) Bone->xRot = ToAngle(S.rollAmount, Bone->xRot, Pi - 0.05f);
	};
}
Motion BeeAdult(const Rig& R) { return Bee(R, true); }
Motion BeeBaby(const Rig& R) { return Bee(R, false); }

Motion Phantom(const Rig& R)
{
	Part WingR = R("body/right_wing_base"), WingL = R("body/left_wing_base"), EndR = R("body/right_wing_base/right_wing_tip"), EndL = R("body/left_wing_base/left_wing_tip"), Tail = R("body/tail_base"), Tip = R("body/tail_base/tail_tip");
	return [=](const State& S) { const float T = S.flapTime * 7.448451f * Deg(1); WingL->zRot = EndL->zRot = Cos(T) * Deg(16); WingR->zRot = EndR->zRot = -WingL->zRot; Tail->xRot = Tip->xRot = -(1 + Cos(T * 2)) * Deg(5); };
}
Motion Allay(const Rig& R)
{
	Part Root = R.Drawn, Head = R("head"), Body = R("body"), ArmR = R("body/right_arm"), ArmL = R("body/left_arm"), WingR = R("body/right_wing"), WingL = R("body/left_wing");
	return [=](const State& S)
	{
		const float Speed = S.walkAnimationSpeed, Fly = std::min(Speed / 0.3f, 1.0f), Hover = 1 - Fly, Carry = S.holdingAnimationProgress, Bob = S.ageInTicks * Deg(9);
		if (S.isDancing) { const float Beat = Cos(S.ageInTicks * Deg(8) + Speed) * (1 - S.spinningProgress); if (S.isSpinning) Root->yRot = 2 * Turn * S.spinningProgress; Root->zRot = Beat * Deg(16); Head->yRot = Beat * Deg(30); Head->zRot = Beat * Deg(14); }
		else Look(Head, S);
		const float Flap = Cos(S.ageInTicks * Deg(20) + S.walkAnimationPos) * Deg(27) + Speed; Turned(WingR, Deg(25) * Hover, Flap - Deg(45), WingR->zRot); Turned(WingL, Deg(25) * Hover, Deg(45) - Flap, WingL->zRot);
		Body->xRot = Fly * Deg(45); Root->y += Cos(Bob) * 0.25f * Hover;
		const float Lift = Carry * Mix(Fly, Deg(-60), Deg(-65)), Open = Deg(25) - Cos(Bob + Deg(270)) * Deg(13.5) * Hover * (1 - Carry); Turned(ArmR, Lift, Deg(16) * Carry, Open); Turned(ArmL, Lift, Deg(-16) * Carry, -Open);
	};
}
Motion Vex(const Rig& R)
{
	Part Head = R("head"), Body = R("body"), WingR = R("body/right_wing"), WingL = R("body/left_wing"); Arms A{ R("body/right_arm"), R("body/left_arm") };
	return [=](const State& S)
	{
		Look(Head, S); const float Bob = Cos(S.ageInTicks * Deg(5.5)) * 0.1f; A.R->zRot = Deg(36) + Bob; A.L->zRot = -A.R->zRot; Body->xRot = S.isCharging ? 0 : Deg(9);
		if (S.isCharging) // points the sword; without anything in hand both fists
		{
			const bool bBare = S.rightHandEmpty && S.leftHandEmpty; for (int32 Side : { 0, 1 }) if (bBare || !(Side ? S.rightHandEmpty : S.leftHandEmpty)) Turned(A.Of(Side), bBare ? Deg(-70) : Deg(210), Deg(15) * Arms::Sign(Side), -(Deg(27) + Bob) * Arms::Sign(Side));
		}
		Turned(WingL, Deg(27), Deg(63) + Cos(S.ageInTicks * 45.836624f * Deg(1)) * Deg(16.2), Deg(-27)); Turned(WingR, Deg(27), -WingL->yRot, Deg(27));
	};
}

// ---- water ----

Motion Wag(Part Tail, float Size, float Rate) { return [=](const State& S) { Tail->yRot = -(S.isInWater ? 1.0f : 1.5f) * Size * Sin(Rate * S.ageInTicks); }; } // stronger when it lies on land
Motion Cod(const Rig& R) { return Wag(R("tail_fin"), 0.45f, 0.6f); }
Motion TropicalFish(const Rig& R) { return Wag(R("tail"), 0.45f, 0.6f); }
Motion Tadpole(const Rig& R) { return Wag(R("tail"), 0.25f, 0.3f); }
Motion Salmon(const Rig& R) { Part Back = R("body_back"); return [=](const State& S) { Back->yRot = (S.isInWater ? -1.0f : -1.3f) * 0.25f * Sin((S.isInWater ? 1.0f : 1.7f) * 0.6f * S.ageInTicks); }; }
Motion Fins(Part FinR, Part FinL) { return [=](const State& S) { FinR->zRot = 0.4f * Sin(S.ageInTicks * 0.2f) - 0.2f; FinL->zRot = -FinR->zRot; }; }
Motion PufferSmall(const Rig& R) { return Fins(R("right_fin"), R("left_fin")); }
Motion Puffer(const Rig& R) { return Fins(R("right_blue_fin"), R("left_blue_fin")); }
Motion Dolphin(const Rig& R)
{
	Part Body = R("body"), Tail = R("body/tail"), Fin = R("body/tail/tail_fin");
	return [=](const State& S) { Look(Body, S); if (S.isMoving) { const float Beat = Cos(S.ageInTicks * 0.3f); Body->xRot -= 0.05f + 0.05f * Beat; Tail->xRot = -0.1f * Beat; Fin->xRot = -0.2f * Beat; } };
}
Motion Squid(const Rig& R) { auto Arms8 = R.Row("tentacle", 8); return [=](const State& S) { for (Part P : Arms8) P->xRot = S.tentacleAngle; }; }

Motion Guardian(const Rig& R)
{
	struct Spike { float X, Y, Z; }; static const Spike Way[] = { { 0, -8, 8 }, { 0, -8, -8 }, { 8, -8, 0 }, { -8, -8, 0 }, { -8, 0, -8 }, { 8, 0, -8 }, { 8, 0, 8 }, { -8, 0, 8 }, { 0, 8, 8 }, { 0, 8, -8 }, { 8, 8, 0 }, { -8, 8, 0 } }; // middles of the cube's edges
	Part Head = R("head"), Eye = R("head/eye"), Tail[] = { R("head/tail0"), R("head/tail0/tail1"), R("head/tail0/tail1/tail2") }; auto Spikes = R.Row("head/spike", 12);
	return [=](const State& S)
	{
		Look(Head, S); const float In = (1 - S.spikesAnimation) * 0.55f;
		for (int32 I = 0; I < 12; ++I) { const float Out = 1 + Cos(S.ageInTicks * 1.5f + I) * 0.01f - In; Spikes[I]->setPos(Way[I].X * Out, 16 + Way[I].Y * Out, Way[I].Z * Out); }
		if (S.hasLookTarget) // the pupil slides towards what it watches
		{
			Eye->y = S.lookAtPosition.y > S.eyePosition.y ? 0.0f : 1.0f;
			const double Dx = S.eyePosition.x - S.lookAtPosition.x, Dz = S.eyePosition.z - S.lookAtPosition.z, Far = std::sqrt(Dx * Dx + Dz * Dz), Across = Far < 1e-5 ? 0 : (S.lookDirection.x * Dz - S.lookDirection.z * Dx) / Far; // how far it is to the side
			Eye->x = (float)std::copysign(std::sqrt(std::fabs(Across)) * 2, Across);
		}
		Eye->visible = true; for (int32 I = 0; I < 3; ++I) Tail[I]->yRot = Sin(S.tailAnimation) * Deg(9) * (I + 1);
	};
}
Motion Nautilus(const Rig& R)
{
	Part Body = R("root/body"); KeyframeAnimation Swim = R.Clip("NautilusAnimation.SWIMMING");
	return [=](const State& S) { Body->yRot = Deg(1) * Clamp(S.yRot, -10, 10); Body->xRot = Deg(1) * Clamp(S.xRot, -10, 10); Swim.applyWalk(S.walkAnimationPos + S.ageInTicks / 5, S.walkAnimationSpeed + 0.2f, 2, 3); };
}
Motion NautilusCorals(const Rig& R) { Motion M = Nautilus(R); Part Corals = R("root/shell/corals"); return [=](const State& S) { M(S); Corals->visible = S.bodyArmorEmpty; }; }

Motion Axolotl(const Rig& R)
{
	Part Body = R("body"), Head = R("body/head"), Tail = R("body/tail"), GillT = R("body/head/top_gills"), GillL = R("body/head/left_gills"), GillR = R("body/head/right_gills"); FourLegs L(R, "body/");
	return [=](const State& S)
	{
		// Five ways to be, blended by weight; only the left legs are placed, the right ones mirror them unless it crawls.
		const float Age = S.ageInTicks, Moving = S.movingFactor, Calm = 1 - Moving; Part Hind = L.HindL, Front = L.FrontL; Body->yRot += Deg(1) * S.yRot;
		auto Leg = [](Part P, float W, float X, float Y, float Z) { P->xRot += W * X; P->yRot += W * Y; P->zRot += W * Z; }; auto Gills = [&](float W, float Top, float Side) { GillT->xRot += W * Top; GillL->yRot += W * Side; GillR->yRot -= W * Side; };
		if (const float W = std::min(Moving, S.inWaterFactor); W > 0) // swims
		{
			const float Sn = Sin(Age * 0.33f), Cs = Cos(Age * 0.33f), Sway = 0.13f * Sn;
			Body->xRot += W * (Deg(1) * S.xRot + Sway); Body->y -= W * 0.45f * Cs; Head->xRot -= W * 1.8f * Sway; Tail->yRot += W * 0.3f * Cos(Age * 0.297f); Gills(W, -0.5f * Sn - 0.8f, 0.3f * Sn + 0.9f);
			Leg(Hind, W, Deg(108), -0.4f * Sn, Half); Leg(Front, W, Deg(108), -0.2f * Cs - 0.1f, Half);
		}
		if (const float W = std::min(Calm, S.inWaterFactor); W > 0) // hovers
		{
			const float Sn = Sin(Age * 0.075f), Cs = Cos(Age * 0.075f), Tilt = 0.075f * Cs - 0.15f;
			Body->xRot += W * Tilt; Body->y -= W * 0.15f * Sn; Head->xRot -= W * Tilt; Tail->yRot += W * 0.5f * Cs; Gills(W, 0.2f * Cs, -0.3f * Cs - 0.19f);
			Leg(Hind, W, Deg(135) - 0.11f * Cs, Deg(27), Deg(99)); Leg(Front, W, Deg(45) - 0.2f * Cs, Deg(117), 0);
		}
		if (const float W = std::min(Moving, S.onGroundFactor); W > 0) // crawls, legs one after the other
		{
			const float Cs = Cos(Age * 0.11f), Slow = Cs * (Cs - 2) / 5, Fast = 0.7f * Cs, G = 0.6f - 0.08f * (Cs * Cs + 2 * Sin(Age * 0.11f));
			Head->yRot += W * 0.09f * Cs; Tail->yRot += W * 0.09f * Cs; Gills(W, G, -G); Leg(Hind, W, Deg(54), 1.5f - Slow, -0.1f); Leg(Front, W, Deg(63), Half - Fast, 0); Leg(L.HindR, W, Deg(54), -1 - Slow, 0); Leg(L.FrontR, W, Deg(63), -Half - Fast, 0);
		}
		if (const float W = std::min(Calm, S.onGroundFactor); W > 0) // lies still
		{
			const float Sn = Sin(Age * 0.09f), Cs = Cos(Age * 0.09f), Breath = Sn * (Sn - 2), G = 0.6f + 0.05f * (Cs * Cs - 3 * Sn);
			Head->xRot -= W * 0.09f * Breath; Head->zRot -= W * 0.2f; Tail->yRot += W * 0.1f * (Breath - 1); Gills(W, G, -G); Leg(Hind, W, 1.1f, 1, 0); Leg(Front, W, 0.8f, 2.3f, -0.5f);
		}
		if (const float W = S.playingDeadFactor; W > 0) { Body->xRot -= W * 0.15f; Body->zRot += W * 0.35f; Leg(Hind, W, Deg(81), Deg(63), Deg(45)); Leg(Front, W, Deg(45), Deg(117), 0); }
		if (const float W = 1 - std::min(S.onGroundFactor, Moving); W > 0) { Leg(L.HindR, W, Hind->xRot, -Hind->yRot, -Hind->zRot); Leg(L.FrontR, W, Front->xRot, -Front->yRot, -Front->zRot); }
	};
}
Motion AxolotlBaby(const Rig& R)
{
	const std::string N = "BabyAxolotlAnimation."; Motion Walk = R.Steps(N + "AXOLOTL_WALK_FLOOR", 15, 30);
	Motion Rest = R.AllTimed(N, { { "BABY_AXOLOTL_SWIM", &State::swimAnimation }, { "WALK_FLOOR_UNDERWATER", &State::walkAnimationState }, { "BABY_AXOLOTL_IDLE_FLOOR", &State::idleOnGroundAnimationState }, { "IDLE_UNDERWATER", &State::idleUnderWaterAnimationState }, { "IDLE_FLOOR_UNDERWATER", &State::idleUnderWaterOnGroundAnimationState }, { "BABY_AXOLOTL_PLAY_DEAD", &State::playDeadAnimationState } });
	return [=](const State& S) { if (S.walkAnimationState.isStarted()) Walk(S); Rest(S); };
}

// ---- small crawlers, cubes, ghasts and the rest ----

Motion Spider(const Rig& R)
{
	struct Pair { Part R, L; float Phase; }; const Pair Legs[] = { { R("right_hind_leg"), R("left_hind_leg"), 0 }, { R("right_middle_hind_leg"), R("left_middle_hind_leg"), Pi }, { R("right_middle_front_leg"), R("left_middle_front_leg"), Half }, { R("right_front_leg"), R("left_front_leg"), Deg(270) } }; Part Head = R("head");
	return [=](const State& S)
	{
		Look(Head, S); const float T = S.walkAnimationPos * StepRate, Size = 0.4f * S.walkAnimationSpeed;
		for (const Pair& P : Legs) { const float Fore = Cos(T * 2 + P.Phase) * Size, Lift = std::fabs(Sin(T + P.Phase)) * Size; P.R->yRot -= Fore; P.L->yRot += Fore; P.R->zRot += Lift; P.L->zRot -= Lift; }
	};
}
void Wriggle(const std::vector<Part>& Links, float Age, float TurnBy, float Side) { for (int32 I = 0; I < Len(Links); ++I) { const float T = Age * 0.9f + I * Deg(27); const int32 Off = std::abs(I - 2); Links[I]->yRot = Cos(T) * TurnBy * (1 + Off); Links[I]->x = Sin(T) * Side * Off; } }
Motion Endermite(const Rig& R) { auto Links = R.Row("segment", 4); return [=](const State& S) { Wriggle(Links, S.ageInTicks, Deg(1.8), Pi * 0.1f); }; }
Motion Silverfish(const Rig& R)
{
	auto Links = R.Row("segment", 7), Scales = R.Row("layer", 3);
	return [=](const State& S) { Wriggle(Links, S.ageInTicks, Deg(9), Pi * 0.2f); Scales[0]->yRot = Links[2]->yRot; for (int32 I : { 1, 2 }) { Part On = Links[I == 1 ? 4 : 1]; Scales[I]->yRot = On->yRot; Scales[I]->x = On->x; } };
}
Motion MagmaCube(const Rig& R) { auto Slices = R.Row("cube", 8); return [=](const State& S) { for (int32 I = 0; I < 8; ++I) Slices[I]->y = (I - 4) * std::max(0.0f, S.squish) * 1.7f; }; }
void Dangle(const std::vector<Part>& Ps, float Age) { for (int32 I = 0; I < Len(Ps); ++I) Ps[I]->xRot = 0.4f + 0.2f * Sin(Age * 0.3f + I); }
Motion Ghast(const Rig& R) { auto Ts = R.Row("tentacle", 9); return [=](const State& S) { Dangle(Ts, S.ageInTicks); }; }
Motion HappyGhast(const Rig& R) { Part Body = R("body"); auto Ts = R.Row("body/tentacle", 9); return [=](const State& S) { if (!S.bodyItemEmpty) Body->xScale = Body->yScale = Body->zScale = 0.9375f; Dangle(Ts, S.ageInTicks); }; }
Motion HappyGhastHarness(const Rig& R) { Part Goggles = R("goggles"); return [=](const State& S) { Goggles->xRot = S.isRidden ? 0 : -0.7854f; Goggles->y = S.isRidden ? 14.0f : 9.0f; }; }

Motion Blaze(const Rig& R) // three rings of four rods
{
	struct Ring { float Height, Radius, Start, Spin, Apart, Rate; }; static const Ring Rings[] = { { -2, 9, 0, -18, 2, 0.25f }, { 2, 7, 45, 5.4f, 2, 0.25f }, { 11, 5, 27, -9, 1.5f, 0.5f } }; // angles in degrees
	Part Head = R("head"); auto Rods = R.Row("part", 12);
	return [=](const State& S)
	{
		Look(Head, S); for (int32 I = 0; I < 12; ++I) { const Ring& G = Rings[I / 4]; const float A = Deg(1) * (G.Start + G.Spin * S.ageInTicks + 90 * (I % 4)); Rods[I]->setPos(Cos(A) * G.Radius, G.Height + Cos((I * G.Apart + S.ageInTicks) * G.Rate), Sin(A) * G.Radius); }
	};
}
Motion Shulker(const Rig& R)
{
	Part Lid = R("lid"), Head = R("head");
	return [=](const State& S)
	{
		const float T = (0.5f + S.peekAmount) * Pi, Up = Sin(T), Q = (Up - 1) * (Up - 1); Lid->setPos(0, 16 + Up * 8 + (T > Pi ? Sin(S.ageInTicks * 0.1f) * 0.7f : 0), 0); Lid->yRot = S.peekAmount > 0.3f ? Q * Q * Deg(22.5) : 0;
		Head->xRot = Deg(1) * S.xRot; Head->yRot = Deg(1) * (S.yHeadRot - 180 - S.yBodyRot);
	};
}
Motion Wither(const Rig& R)
{
	Part Ribs = R("ribcage"), Tail = R("tail"), Middle = R("center_head"), Sides[] = { R("right_head"), R("left_head") };
	return [=](const State& S)
	{
		for (int32 I = 0; I < 2; ++I) { Sides[I]->yRot = Deg(1) * (S.yHeadRots[I] - S.bodyRot); Sides[I]->xRot = Deg(1) * S.xHeadRots[I]; }
		const float Breath = Cos(S.ageInTicks * 0.1f); Ribs->xRot = Deg(11.7) + Deg(9) * Breath; Tail->setPos(-2, 6.9f + Cos(Ribs->xRot) * 10, Sin(Ribs->xRot) * 10 - 0.5f); Tail->xRot = Deg(47.7) + Deg(18) * Breath; Look(Middle, S);
	};
}
Motion Strider(const Rig& R, bool bBaby)
{
	struct Row { Part P; float Flow, Size, Rate, Rest; }; std::vector<Row> Hair; float ModelPart::*Axis = bBaby ? &ModelPart::xRot : &ModelPart::zRot;
	Part Body = R("body"), LegR = R("right_leg"), LegL = R("left_leg");
	if (bBaby) Hair = { { R("body/bristle2"), 0.6f, 0.1f, 0.4f, 0 }, { R("body/bristle1"), 1.2f, 0.1f, 0.2f, 0 }, { R("body/bristle0"), 1.3f, 0.05f, -0.4f, 0 } };
	else for (bool bLeft : { false, true })
	{
		const std::string N = bLeft ? "body/left_" : "body/right_"; const float W = bLeft ? 1.0f : -1.0f;
		Hair.push_back({ R(N + "top_bristle"), 0.6f, 0.1f, 0.4f, Deg(50) * W }); Hair.push_back({ R(N + "middle_bristle"), 1.2f, 0.1f, 0.2f, Deg(65) * W }); Hair.push_back({ R(N + "bottom_bristle"), 1.3f, 0.05f, -0.4f, Deg(70) * W });
	}
	return [=](const State& S)
	{
		const float T = S.walkAnimationPos * 1.5f, Speed = std::min(S.walkAnimationSpeed, 0.25f), Sn = Sin(T / 2) * Speed, SnFar = Sin(T / 2 + Pi) * Speed, Flow = Cos(T + Pi) * Speed;
		Turned(Body, S.isRidden ? 0 : Deg(1) * S.xRot, S.isRidden ? 0 : Deg(1) * S.yRot, 0.4f * Sin(T) * Speed); LegL->xRot = 2 * Sn; LegR->xRot = 2 * SnFar; LegL->zRot = Deg(10) * Cos(T / 2) * Speed; LegR->zRot = Deg(10) * Cos(T / 2 + Pi) * Speed;
		Body->y = (bBaby ? 17.25f : 2) - (bBaby ? 2 : 4) * Cos(T) * Speed; LegL->y = (bBaby ? 20 : 8) + 4 * SnFar; LegR->y = (bBaby ? 20 : 8) + 4 * Sn;
		for (const Row& H : Hair) { float& A = H.P->*Axis; if (!bBaby) A = H.Rest; A += H.Flow * Flow + H.Size * Sin(S.ageInTicks * H.Rate); }
	};
}
Motion StriderAdult(const Rig& R) { return Strider(R, false); }
Motion StriderBaby(const Rig& R) { return Strider(R, true); }

Motion Dragon(const Rig& R)
{
	struct Leg { Part Up, Low, Foot; }; std::vector<Leg> Fore, Hind;
	for (const char* Side : { "left", "right" })
	{
		const std::string F = std::string("body/") + Side + "_front_leg", H = std::string("body/") + Side + "_hind_leg", Fl = F + "/" + Side + "_front_leg_tip", Hl = H + "/" + Side + "_hind_leg_tip";
		Fore.push_back({ R(F), R(Fl), R(Fl + "/" + Side + "_front_foot") }); Hind.push_back({ R(H), R(Hl), R(Hl + "/" + Side + "_hind_foot") });
	}
	Part Root = R.Drawn, Head = R("head"), Jaw = R("head/jaw"), Body = R("body"), WingL = R("body/left_wing"), WingR = R("body/right_wing"), EndL = R("body/left_wing/left_wing_tip"), EndR = R("body/right_wing/right_wing_tip"); auto Neck = R.Row("neck", 5), Tail = R.Row("tail", 12);
	return [=](const State& S)
	{
		const float Flap = S.flapTime * Turn, Wave = Sin(Flap - 1) + 1, Bounce = Wave * (Wave + 2) * 0.05f, K = Deg(1.5); auto Past = [&](int32 Ago) { return S.getHistoricalPos(Ago); }; auto Between = [](float A, float B) { return Mth::wrapDegrees(A - B); };
		Jaw->xRot = (Sin(Flap) + 1) * 0.2f; Root->y = (Bounce - 2) * 16; Root->z = -48; Root->xRot = Deg(2) * Bounce;
		// Neck and tail are chains: every link follows where the dragon was a few ticks ago and starts where the link before ends.
		const float Bend = Between(Past(5).YRot, Past(10).YRot), Course = Mth::wrapDegrees(Past(5).YRot + Bend / 2);
		Vector3f Pen; auto Link = [&](Part P, float X, float Y, float Z) { P->setPos(Pen.X, Pen.Y, Pen.Z); Turned(P, X, Y, Z); const float Flat = Cos(X) * 10; Pen.X -= Sin(Y) * Flat; Pen.Y += Sin(X) * 10; Pen.Z -= Cos(Y) * Flat; };
		State::Sample From = Past(6); Pen = { Neck[0]->x, Neck[0]->y, Neck[0]->z };
		for (int32 I = 0; I < 5; ++I) { const State::Sample At = Past(5 - I); Link(Neck[I], Cos(I * 0.45f + Flap) * 0.15f + S.getHeadPartYOffset(I, From, At) * K * 5, Between(At.YRot, From.YRot) * K, -Between(At.YRot, Course) * K); }
		const State::Sample Now = Past(0); Head->setPos(Pen.X, Pen.Y, Pen.Z); Turned(Head, Mth::wrapDegrees(S.getHeadPartYOffset(6, From, Now)) * K * 5, Between(Now.YRot, From.YRot) * Deg(1), -Between(Now.YRot, Course) * Deg(1));
		From = Past(11); Pen = { Tail[0]->x, Tail[0]->y, Tail[0]->z }; float Curl = 0;
		for (int32 I = 0; I < 12; ++I) { const State::Sample At = Past(12 + I); Curl += Sin(I * 0.45f + Flap) * 0.05f; Link(Tail[I], Curl + (float)(At.Y - From.Y) * K * 5, Between(At.YRot, From.YRot) * K + Pi, Between(At.YRot, Course) * K); }
		Body->zRot = -Bend * K; Turned(WingL, 0.125f - Cos(Flap) * 0.2f, -0.25f, -(Sin(Flap) + 0.125f) * 0.8f); Turned(WingR, WingL->xRot, 0.25f, -WingL->zRot); EndL->zRot = (Sin(Flap + 2) + 0.5f) * 0.75f; EndR->zRot = -EndL->zRot;
		const float B = Bounce * 0.1f; for (const Leg& L : Hind) { L.Up->xRot = 1 + B; L.Low->xRot = 0.5f + B; L.Foot->xRot = 0.75f + B; } for (const Leg& L : Fore) { L.Up->xRot = 1.3f + B; L.Low->xRot = -0.5f - B; L.Foot->xRot = 0.75f + B; }
	};
}

// ---- mostly recorded animations ----

Motion Armadillo(const Rig& R, const std::string& Set)
{
	Part Body = R("body"), Head = R("body/head"), Tail = R("body/tail"), Ball = R("cube"), HindR = R("right_hind_leg"), HindL = R("left_hind_leg"); Motion Walk = R.Steps(Set + "WALK", 16.5f, 2.5f);
	Motion Rolls = R.AllTimed(Set, { { "ROLL_OUT", &State::rollOutAnimationState }, { "ROLL_UP", &State::rollUpAnimationState }, { "PEEK", &State::peekAnimationState } });
	return [=](const State& S)
	{
		const bool bBall = S.isHidingInShell; Body->skipDraw = Ball->visible = bBall; Show(!bBall, { HindR, HindL, Tail });
		if (!bBall) { Head->xRot = Deg(1) * Clamp(S.xRot, -22.5f, 25); Head->yRot = Deg(1) * Clamp(S.yRot, -32.5f, 32.5f); Walk(S); }
		Rolls(S);
	};
}
Motion ArmadilloAdult(const Rig& R) { return Armadillo(R, "ArmadilloAnimation.ARMADILLO_"); }
Motion ArmadilloBaby(const Rig& R) { return Armadillo(R, "BabyArmadilloAnimation.ARMADILLO_BABY_"); }

Motion Rabbit(const Rig& R, const std::string& Set)
{
	Part Head = R("body/head"); Motion M = R.AllTimed(Set, { { "HOP", &State::hopAnimationState }, { "IDLE_HEAD_TILT", &State::idleHeadTiltAnimationState } });
	return [=](const State& S) { if (!S.idleHeadTiltAnimationState.isStarted()) Look(Head, S); M(S); };
}
Motion RabbitAdult(const Rig& R) { return Rabbit(R, "RabbitAnimation."); }
Motion RabbitBaby(const Rig& R) { return Rabbit(R, "BabyRabbitAnimation."); }

Motion Breeze(const Rig& R) { return R.AllTimed("BreezeAnimation.", { { "IDLE", &State::idle }, { "SHOOT", &State::shoot }, { "SLIDE", &State::slide }, { "SLIDE_BACK", &State::slideBack }, { "INHALE", &State::inhale }, { "JUMP", &State::longJump } }); }
Motion Frog(const Rig& R)
{
	const std::string N = "FrogAnimation.FROG_"; Part Throat = R("body/croaking_body"); Motion Swim = R.Steps(N + "SWIM", 1, 2.5f), Walk = R.Steps(N + "WALK", 1.5f, 2.5f), Idle = R.Timed(N + "IDLE_WATER", &State::swimIdleAnimationState);
	Motion M = R.AllTimed(N, { { "JUMP", &State::jumpAnimationState }, { "CROAK", &State::croakAnimationState }, { "TONGUE", &State::tongueAnimationState } });
	return [=](const State& S) { M(S); (S.isSwimming ? Swim : Walk)(S); Idle(S); Throat->visible = S.croakAnimationState.isStarted(); };
}
Motion Sniffer(const Rig& R)
{
	const std::string N = "SnifferAnimation.SNIFFER_"; Part Head = R("bone/body/head"); Motion Search = R.Steps(N + "SNIFF_SEARCH", 9, 100), Walk = R.Steps(N + "WALK", 9, 100);
	Motion M = R.AllTimed(N, { { "DIG", &State::diggingAnimationState }, { "LONGSNIFF", &State::sniffingAnimationState }, { "STAND_UP", &State::risingAnimationState }, { "HAPPY", &State::feelingHappyAnimationState }, { "SNIFFSNIFF", &State::scentingAnimationState } });
	return [=](const State& S) { Look(Head, S); (S.isSearching ? Search : Walk)(S); M(S); };
}
Motion Snifflet(const Rig& R) { Motion M = Sniffer(R); KeyframeAnimation Small = R.Clip("SnifferAnimation.BABY_TRANSFORM"); return [=](const State& S) { M(S); Small.applyStatic(); }; }

Motion CopperGolem(const Rig& R)
{
	const std::string N = "CopperGolemAnimation.COPPER_GOLEM_"; Part Head = R("body/head"), ArmR = R("body/right_arm"), ArmL = R("body/left_arm"); Motion Free = R.Steps(N + "WALK", 2, 2.5f), Loaded = R.Steps(N + "WALK_ITEM", 2, 2.5f);
	Motion M = R.AllTimed(N, { { "IDLE", &State::idleAnimationState }, { "CHEST_INTERACTION_NOITEM_GET", &State::interactionGetItem }, { "CHEST_INTERACTION_NOITEM_NOGET", &State::interactionGetNoItem }, { "CHEST_INTERACTION_ITEM_DROP", &State::interactionDropItem }, { "CHEST_INTERACTION_ITEM_NODROP", &State::interactionDropNoItem } });
	return [=](const State& S)
	{
		Look(Head, S);
		if (S.rightHandEmpty && S.leftHandEmpty) Free(S);
		else { Loaded(S); for (int32 I : { 0, 1 }) { Part P = I ? ArmR : ArmL; const float W = Arms::Sign(1 - I); P->xRot = std::min(P->xRot, Deg(-50)); P->yRot = W * std::max(W * P->yRot, Deg(6.5)); P->zRot = W * std::max(W * P->zRot, Deg(3.7)); } } // the arms never drop what they carry
		M(S);
	};
}
Motion Creaking(const Rig& R)
{
	const std::string N = "CreakingAnimation.CREAKING_"; Rig Inner{ R("root"), R("root") }; Part Head = Inner("upper_body/head"); Motion Walk = Inner.Steps(N + "WALK", 1, 1);
	Motion M = Inner.AllTimed(N, { { "ATTACK", &State::attackAnimationState }, { "INVULNERABLE", &State::invulnerabilityAnimationState }, { "DEATH", &State::deathAnimationState } });
	return [=](const State& S) { Look(Head, S); if (S.canMove) Walk(S); M(S); };
}
Motion Warden(const Rig& R)
{
	Part Body = R("bone/body"), Head = R("bone/body/head"), LegR = R("bone/right_leg"), LegL = R("bone/left_leg"), ArmR = R("bone/body/right_arm"), ArmL = R("bone/body/left_arm"), EarR = R("bone/body/head/right_tendril"), EarL = R("bone/body/head/left_tendril");
	Motion M = R.AllTimed("WardenAnimation.WARDEN_", { { "ATTACK", &State::attackAnimationState }, { "SONIC_BOOM", &State::sonicBoomAnimationState }, { "DIG", &State::diggingAnimationState }, { "EMERGE", &State::emergeAnimationState }, { "ROAR", &State::roarAnimationState }, { "SNIFF", &State::sniffAnimationState } });
	return [=](const State& S)
	{
		const float Big = std::min(0.5f, 3 * S.walkAnimationSpeed), Small = std::min(0.35f, Big), T = S.walkAnimationPos * 0.8662f, Sn = Sin(T), Cs = Cos(T), BreathS = Sin(S.ageInTicks * 0.1f), BreathC = Cos(S.ageInTicks * 0.1f); Look(Head, S);
		Head->zRot += 0.3f * Sn * Big + 0.06f * BreathC; Head->xRot += 1.2f * Cos(T + Half) * Small + 0.06f * BreathS; Body->zRot = 0.1f * Sn * Big + 0.025f * BreathS; Body->xRot = Cs * Small + 0.025f * BreathC;
		LegL->xRot = Cs * Big; LegR->xRot = Cos(T + Pi) * Big; Turned(ArmL, -0.8f * Cs * Big, 0, 0); Turned(ArmR, -0.8f * Sn * Big, 0, 0); ArmL->setPos(13, -13, 1); ArmR->setPos(-13, -13, 1);
		EarL->xRot = S.tendrilAnimation * Cos(S.ageInTicks * 2.25f) * Deg(18); EarR->xRot = -EarL->xRot; M(S);
	};
}

// ---- things that are not alive ----

Motion Boat(const Rig& R)
{
	Part Left = R("left_paddle"), Right = R("right_paddle");
	return [=](const State& S)
	{
		auto Row = [](Part P, float T) { P->xRot = Mix((Sin(-T) + 1) / 2, Deg(-60), Deg(-15)); P->yRot = Mix((Sin(1 - T) + 1) / 2, Deg(-45), Deg(45)); }; Row(Left, S.rowingTimeLeft); Row(Right, S.rowingTimeRight); Right->yRot = Pi - Right->yRot;
	};
}
Motion Arrow(const Rig& R) { Part Root = R.Drawn; return [=](const State& S) { if (S.shake > 0) Root->zRot -= Sin(S.shake * 3) * S.shake * Deg(1); }; }
Motion Skull(const Rig& R) { Part Head = R("head"); return [=](const State& S) { Look(Head, S); }; }
Motion DragonSkull(const Rig& R) { Part Head = R("head"), Jaw = R("head/jaw"); return [=](const State& S) { Look(Head, S); Jaw->xRot = (Sin(S.animationPos * Deg(36)) + 1) * 0.2f; }; }
Motion PiglinSkull(const Rig& R) { Part Head = R("head"), EarL = R("head/left_ear"), EarR = R("head/right_ear"); return [=](const State& S) { Look(Head, S); const float T = S.animationPos * Deg(36); EarL->zRot = -(Cos(T * 1.2f) + 2.5f) * 0.2f; EarR->zRot = (Cos(T) + 2.5f) * 0.2f; }; }
Motion ShulkerBullet(const Rig& R) { Part Main = R("main"); return [=](const State& S) { Look(Main, S); }; }
Motion Elytra(const Rig& R) { Part L = R("left_wing"), Rr = R("right_wing"); return [=](const State& S) { L->y = Rr->y = S.isCrouching ? 3.0f : 0.0f; Turned(L, S.elytraRotX, S.elytraRotY, S.elytraRotZ); Turned(Rr, S.elytraRotX, -S.elytraRotY, -S.elytraRotZ); }; }
Motion WindCharge(const Rig& R) { Part Wind = R("bone/wind"), Core = R("bone/wind_charge"); return [=](const State& S) { Wind->yRot = S.ageInTicks * Deg(16); Core->yRot = -Wind->yRot; }; }
Motion Riptide(const Rig& R) { auto Boxes = R.Row("box", 2); return [=](const State& S) { for (int32 I : { 0, 1 }) Boxes[I]->yRot = Deg(1) * Mth::wrapDegrees(S.ageInTicks * -(50 + I * 5)); }; }
Motion Fangs(const Rig& R)
{
	Part Root = R.Drawn, Base = R("base"), Up = R("base/upper_jaw"), Low = R("base/lower_jaw");
	return [=](const State& S)
	{
		const float T = S.biteProgress, Shut = std::min(T * 2, 1.0f), Open = (1 - Shut * Shut * Shut) * Deg(63), Size = T > 0.9f ? (1 - T) * 10 : 1; Up->zRot = Pi - Open; Low->zRot = Pi + Open; Base->y -= (T + Sin(T * 2.7f)) * 7.2f; Root->y = 24 - 20 * Size; Root->xScale = Root->yScale = Root->zScale = Size;
	};
}
Motion EndCrystal(const Rig& R)
{
	Part Base = R("base"), Outer = R("outer_glass"), Inner = R("outer_glass/inner_glass"), Core = R("outer_glass/inner_glass/cube"); const float D = std::sqrt(0.5f); const Quat Tilt = Quat::Axis(Deg(60), D, 0, D);
	return [=](const State& S)
	{
		const float Up = Sin(S.ageInTicks * 0.2f) / 2 + 0.5f; const Quat Spin = Quat::Axis(S.ageInTicks * Deg(3), 0, 1, 0);
		Base->visible = S.showsBottom; Outer->y += (Up * (Up + 1) * 0.4f - 1.4f) * 8; Outer->rotateBy(Spin * Tilt); Inner->rotateBy(Tilt * Spin); Core->rotateBy(Tilt * Spin);
	};
}

struct Entry { Motion (*Build)(const Rig&); bool bInner = false; }; // bInner: the model is what hangs on its part "root"
const std::unordered_map<std::string, Entry>& Table()
{
	static const std::unordered_map<std::string, Entry> T = {
		// four legs
		{ "QuadrupedModel", { Grazer } }, { "CowModel", { Grazer } }, { "BabyCowModel", { Grazer } }, { "ColdCowModel", { Grazer } }, { "WarmCowModel", { Grazer } }, { "PigModel", { Grazer } }, { "BabyPigModel", { Grazer } }, { "ColdPigModel", { Grazer } },
		{ "SheepModel", { Sheep } }, { "BabySheepModel", { Sheep } }, { "SheepFurModel", { Sheep } }, { "GoatModel", { Goat } }, { "BabyGoatModel", { Kid } }, { "PolarBearModel", { PolarBear } }, { "BabyPolarBearModel", { PolarBear } },
		{ "PandaModel", { PandaAdult } }, { "BabyPandaModel", { PandaCub } }, { "TurtleModel", { Turtle } }, { "AdultTurtleModel", { TurtleAdult } }, { "BabyTurtleModel", { Turtle } }, { "LlamaModel", { Llama } }, { "BabyLlamaModel", { Llama } },
		{ "HoglinModel", { HoglinAdult } }, { "BabyHoglinModel", { HoglinBaby } }, { "CreeperModel", { Creeper } }, { "RavagerModel", { Ravager } },
		{ "AdultWolfModel", { WolfAdult } }, { "BabyWolfModel", { WolfPup } }, { "AdultFoxModel", { FoxAdult } }, { "BabyFoxModel", { FoxCub } }, { "AdultFelineModel", { CatAdult } }, { "AdultCatModel", { CatAdult } }, { "AdultOcelotModel", { CatAdult } },
		{ "BabyFelineModel", { Kitten } }, { "BabyCatModel", { Kitten } }, { "BabyOcelotModel", { Kitten } }, { "HorseModel", { HorseAdult } }, { "BabyHorseModel", { Foal } }, { "DonkeyModel", { Donkey } }, { "BabyDonkeyModel", { DonkeyFoal } }, { "EquineSaddleModel", { HorseSaddle } },
		{ "AdultCamelModel", { CamelAdult } }, { "BabyCamelModel", { CamelCalf } }, { "CamelSaddleModel", { CamelSaddle } }, { "AdultArmadilloModel", { ArmadilloAdult } }, { "BabyArmadilloModel", { ArmadilloBaby } }, { "AdultRabbitModel", { RabbitAdult } }, { "BabyRabbitModel", { RabbitBaby } },
		{ "AdultStriderModel", { StriderAdult } }, { "BabyStriderModel", { StriderBaby } }, { "SnifferModel", { Sniffer } }, { "SniffletModel", { Snifflet } }, { "FrogModel", { Frog, true } }, { "AdultAxolotlModel", { Axolotl } }, { "BabyAxolotlModel", { AxolotlBaby } },
		// two legs
		{ "HumanoidModel", { Person } }, { "PlayerModel", { Player } }, { "PlayerCapeModel", { Cape } }, { "PlayerEarsModel", { Player } }, { "ZombieModel", { Zombie } }, { "BabyZombieModel", { Zombie } }, { "GiantZombieModel", { Zombie } }, { "FrostbiteModel", { Zombie } }, { "BabyFrostbiteModel", { Zombie } },
		{ "ZombieVillagerModel", { Zombie } }, { "BabyZombieVillagerModel", { Zombie } }, { "DrownedModel", { Drowned } }, { "BabyDrownedModel", { Drowned } }, { "SkeletonModel", { Skeleton } }, { "BoggedModel", { Bogged } }, { "EndermanModel", { Enderman } },
		{ "AdultPiglinModel", { PiglinAdult } }, { "BabyPiglinModel", { PiglinBaby } }, { "AdultZombifiedPiglinModel", { ZombiePiglinAdult } }, { "BabyZombifiedPiglinModel", { ZombiePiglinBaby } }, { "ArmorStandArmorModel", { StandArmour } }, { "ArmorStandModel", { Stand } },
		{ "IllagerModel", { Illager } }, { "VillagerModel", { Villager } }, { "BabyVillagerModel", { Villager } }, { "WitchModel", { Witch } }, { "IronGolemModel", { IronGolem } }, { "SnowGolemModel", { SnowGolem } }, { "CopperGolemModel", { CopperGolem } }, { "CreakingModel", { Creaking } }, { "WardenModel", { Warden } },
		// wings
		{ "ChickenModel", { Chicken } }, { "AdultChickenModel", { Hen } }, { "ColdChickenModel", { Hen } }, { "BabyChickenModel", { Chicken } }, { "ParrotModel", { Parrot } }, { "BatModel", { Bat } }, { "BeeModel", { BeeBaby } }, { "AdultBeeModel", { BeeAdult } }, { "BabyBeeModel", { BeeBaby } }, { "PhantomModel", { Phantom } },
		{ "AllayModel", { Allay, true } }, { "VexModel", { Vex, true } }, { "EnderDragonModel", { Dragon } }, { "WitherBossModel", { Wither } }, { "BlazeModel", { Blaze } }, { "BreezeModel", { Breeze } }, { "GhastModel", { Ghast } }, { "HappyGhastModel", { HappyGhast } }, { "HappyGhastHarnessModel", { HappyGhastHarness } },
		// water
		{ "CodModel", { Cod } }, { "SalmonModel", { Salmon } }, { "TadpoleModel", { Tadpole } }, { "TropicalFishSmallModel", { TropicalFish } }, { "TropicalFishLargeModel", { TropicalFish } }, { "PufferfishSmallModel", { PufferSmall } }, { "PufferfishMidModel", { Puffer } }, { "PufferfishBigModel", { Puffer } },
		{ "DolphinModel", { Dolphin } }, { "BabyDolphinModel", { Dolphin } }, { "SquidModel", { Squid } }, { "BabySquidModel", { Squid } }, { "GuardianModel", { Guardian } }, { "GuardianParticleModel", { Still } },
		{ "NautilusModel", { Nautilus } }, { "NautilusArmorModel", { Nautilus } }, { "NautilusSaddleModel", { Nautilus } }, { "ZombieNautilusCoralModel", { NautilusCorals } },
		// crawlers and cubes
		{ "SpiderModel", { Spider } }, { "EndermiteModel", { Endermite } }, { "SilverfishModel", { Silverfish } }, { "MagmaCubeModel", { MagmaCube } }, { "SlimeModel", { Still } }, { "SulfurCubeModel", { Still } }, { "SmallSulfurCubeModel", { Still } }, { "ShulkerModel", { Shulker } },
		// things
		{ "BoatModel", { Boat } }, { "RaftModel", { Boat } }, { "MinecartModel", { Still } }, { "ArrowModel", { Arrow } }, { "TridentModel", { Still } }, { "ShieldModel", { Still } }, { "SpinAttackEffectModel", { Riptide } }, { "ShulkerBulletModel", { ShulkerBullet } }, { "WindChargeModel", { WindCharge } }, { "LlamaSpitModel", { Still } },
		{ "EvokerFangsModel", { Fangs } }, { "EndCrystalModel", { EndCrystal } }, { "LeashKnotModel", { Still } }, { "ElytraModel", { Elytra } }, { "SkullModel", { Skull } }, { "DragonHeadModel", { DragonSkull } }, { "PiglinHeadModel", { PiglinSkull } }, { "BeeStingerModel", { Still } },
		{ "BannerModel", { Still } }, { "BannerFlagModel", { Still } }, { "BellModel", { Still } }, { "BookModel", { Still } }, { "ChestModel", { Still } }, { "CushionModel", { Still } }, { "CopperGolemStatueModel", { Still } },
	};
	return T;
}

struct MovingModel : Model
{
	Motion Move; MovingModel(Part Drawn, Motion M) : Model(Drawn), Move(std::move(M)) {}
	virtual void Animate(const State& S) override { resetPose(); if (Move) Move(S); }
};
}

std::unique_ptr<Model> MakeModel(const std::string& Kind, const std::string& Layer)
{
	auto K = Table().find(Kind); auto L = Layers().find(Layer); if (K == Table().end() || L == Layers().end()) return nullptr;
	std::unique_ptr<ModelPart> Whole(new ModelPart(L->second)); const Part Drawn = K->second.bInner ? Whole->getChild("root") : Whole.get();
	std::unique_ptr<Model> M(new MovingModel(Drawn, K->second.Build({ Drawn, Whole.get() }))); M->Owned = std::move(Whole); return M;
}
}
