// What the client remembers from tick to tick about guardians, shulkers, wardens, breezes and other creatures with a way of their own. Each has its own small class.
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCMobStateA.h"
#include "Entity/MCMobStateB.h"
#include "Entity/MCMobStateC.h"
#include "Entity/MCMobStateD.h"
#include "Entity/MCMobStateE.h"
#include "Entity/MCMobStateF.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"

TUniquePtr<FMCMobState> MCAvatarState_Make(const FString& Type); // MCAvatarState.cpp

namespace
{
using FSeen = FMCEntityRecord; using FShown = mcm::RenderState; mcm::Vec3 Vec(const FVector& V) { return { V.X, V.Y, V.Z }; } bool Told(const FSeen& R, uint8 Event) { return R.Events.Contains(Event); } float Left(int32 Ticks, float Pt) { return Ticks > 0 ? Ticks - Pt : 0; }
struct FKind : FMCMobState // Tick and Show with only what these need
{
	int32 Ticks = 0; virtual void Step(const FSeen& R, bool bOnGround) = 0; virtual void Show(FShown& S, float Pt) const = 0;
	void Tick(const FSeen& R, const FString&, bool bOnGround, const FVector&, float) override { ++Ticks; Step(R, bOnGround); } void Extract(const FString&, float Pt, float, FShown& S) const override { Show(S, Pt); }
};

struct FRavager : FKind
{
	int32 Bites = 0, Stunned = 0, Roars = 0; // it roars once it is no longer stunned
	void Step(const FSeen& R, bool) override { Roars = FMath::Max(Roars - 1, 0); Bites = FMath::Max((Told(R, 4) ? 10 : Bites) - 1, 0); if (Told(R, 39)) Stunned = 40; if (Stunned > 0 && --Stunned == 0) Roars = 20; }
	void Show(FShown& S, float Pt) const override { S.stunnedTicksRemaining = Left(Stunned, Pt); S.attackTicksRemaining = Left(Bites, Pt); S.roarAnimation = Roars > 0 ? 1 - Left(Roars, Pt) / 20 : 0; }
};
struct FVex : FKind { bool bCharges = false; void Step(const FSeen& R, bool) override { bCharges = MCMob_Int(R, MCKey::Vex::DATA_FLAGS_ID) & 1; } void Show(FShown& S, float) const override { S.isCharging = bCharges; } };
struct FPhantom : FKind { int32 Size = 0, Lag = 0; void Step(const FSeen& R, bool) override { Size = MCMob_Int(R, MCKey::Phantom::ID_SIZE); Lag = R.Eid * 3; } void Show(FShown& S, float) const override { S.size = Size; S.flapTime = S.ageInTicks + Lag; } }; // Lag: not all of them flap together

struct FGuardian : FKind
{
	FMCSlide Tail, Spikes; FVector Pos = FVector::ZeroVector, Was = FVector::ZeroVector; float Wag = 2, Yaw = 0, FromYaw = 0, Pitch = 0, Eye = 0; int32 Prey = 0, Beam = 0;
	void Step(const FSeen& R, bool bOnGround) override
	{
		const bool bWet = MCEntity_Fluid(R).bInWater, bSwims = MCMob_Int(R, MCKey::Guardian::DATA_ID_MOVING) != 0; auto Dice = [&R] { return R.RandStream.GetFraction(); }; if (Ticks == 1) { Tail.Now = Dice(); Was = R.Pos; } else Was = Pos; Pos = R.Pos; Eye = MCEntity_EyeHeight(R);
		Wag = !bWet ? 2 : !bSwims ? FMath::Lerp(Wag, 0.125f, 0.2f) : Wag < 0.5f ? 4 : FMath::Lerp(Wag, 0.5f, 0.1f); Tail.To(Tail.Now + Wag); Spikes.To(!bWet ? Dice() : bSwims ? Spikes.Now * 0.75f : FMath::Lerp(Spikes.Now, 1.0f, 0.06f)); // the spikes are out while it rests
		const int32 Now = MCMob_Int(R, MCKey::Guardian::DATA_ID_ATTACK_TARGET); if (Now != Prey) Beam = 0; Prey = Now; if (Prey) Beam = FMath::Min(Beam + 1, 80); FromYaw = R.Yaw; Pitch = R.Pitch; Yaw = Prey ? R.HeadYaw : !bWet && bOnGround ? Dice() * 360 : R.Yaw; // on land it flops around
	}
	void Show(FShown& S, float Pt) const override
	{
		S.tailAnimation = Tail.At(Pt); S.spikesAnimation = Spikes.At(Pt); S.eyeHeight = Eye; S.eyePosition = Vec(FMath::Lerp(Was, Pos, (double)Pt) + FVector(0, Eye, 0)); S.lookDirection = Vec(Toward(mcm::Mth::rotLerp(Pt, FromYaw, Yaw), Pitch)); S.hasLookTarget = S.hasBeamOffset = false;
		const UMCConnection* C = MCSound_Connection(); if (!C) return; if (const FSeen* L = C->EntityStore.Find(Prey ? Prey : C->EntityStore.PlayerEid)) { S.hasLookTarget = true; S.lookAtPosition = Vec(L->GetRenderPos() + FVector(0, MCEntity_EyeHeight(*L), 0)); } if (!Prey) return;
		S.attackTime = Beam + Pt; S.attackScale = S.attackTime / 80; const bool bMe = Prey == C->JoinGamePlayerId; const FSeen* At = bMe ? nullptr : C->EntityStore.Find(Prey); if (!bMe && !At) return; S.hasBeamOffset = true; // the beam ends in the middle of its prey
		S.beamOffset = Vec(bMe ? FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Pt) + FVector(0, GMCPlayer.Height() / 2, 0) : At->GetRenderPos() + FVector(0, MCEntity_Box(*At).Y / 2, 0));
	}
	static FVector Toward(float Y, float P) { const double A = FMath::DegreesToRadians((double)Y), B = FMath::DegreesToRadians((double)P); return FVector(-FMath::Sin(A) * FMath::Cos(B), -FMath::Sin(B), FMath::Cos(A) * FMath::Cos(B)); }
};

struct FShulker : FKind
{
	FMCSlide Peek; FVector Cell = FVector::ZeroVector, From = FVector::ZeroVector; int32 Jump = 0, Color = 16, Side = 0; float Head = 0; // Jump: how much longer it is seen on its way from its old block
	void Step(const FSeen& R, bool) override
	{
		const FVector Now(FMath::FloorToDouble(R.Pos.X), FMath::FloorToDouble(R.Pos.Y), FMath::FloorToDouble(R.Pos.Z)); if (Ticks > 1 && Now != Cell && !(Jump > 0 && Now == From)) { From = Cell; Jump = 6; } Cell = Now; Jump = FMath::Max(Jump - 1, 0);
		const float Open = MCMob_Int(R, MCKey::Shulker::DATA_PEEK_ID) * 0.01f; Peek.To(Peek.Now + FMath::Clamp(Open - Peek.Now, -0.05f, 0.05f)); Head = R.HeadYaw; Color = MCMob_Int(R, MCKey::Shulker::DATA_COLOR_ID, 16); Side = MCMob_Int(R, MCKey::Shulker::DATA_ATTACH_FACE_ID);
	}
	FVector Away(float Pt) const { return Jump > 0 ? (From - Cell) * FMath::Square((Jump - Pt) / 6.0) : FVector::ZeroVector; } bool Shift(double Scale, FVector& Out) const override { Out = Away(0) * Scale; return Jump > 0; }
	void Show(FShown& S, float Pt) const override { S.peekAmount = Peek.At(Pt); S.color = Color; S.yHeadRot = Head; S.yBodyRot = 0; S.attachFace = Side; if (Jump > 0) { const FVector O = Away(Pt); S.offsetX = (float)O.X; S.offsetY = (float)O.Y; S.offsetZ = (float)O.Z; } }
};

struct FWarden : FKind
{
	enum { Roars, Sniffs, Emerges, Digs }; static constexpr int32 FirstPose = 11; mcm::AnimClock Poses[4], Hits, Booms; FMCSlide Tendrils, Heart; int32 Pose = -1;
	void Step(const FSeen& R, bool) override
	{
		auto Fade = [](FMCSlide& S, bool bAgain) { if (bAgain) S.Now = 10; S.To(FMath::Max(S.Now - 1, 0.0f)); }; const float Anger = FMath::Clamp(MCMob_Int(R, MCKey::Warden::CLIENT_ANGER_LEVEL) / 80.0f, 0.0f, 1.0f); Fade(Tendrils, Told(R, 61)); Fade(Heart, Ticks % (40 - (int32)(Anger * 30)) == 0); // the heart beats faster the angrier it is
		if (Told(R, 4)) { Poses[Roars].bOn = false; Hits = { Ticks, true }; } if (Told(R, 62)) Booms = { Ticks, true }; const int32 Now = MCMob_Int(R, MCKey::Entity::DATA_POSE); if (Now != Pose && Now >= FirstPose && Now < FirstPose + 4) Poses[Now - FirstPose] = { Ticks, true }; Pose = Now;
	}
	void Show(FShown& S, float Pt) const override { S.tendrilAnimation = Tendrils.At(Pt) / 10; S.heartAnimation = Heart.At(Pt) / 10; S.roarAnimationState = Poses[Roars]; S.sniffAnimationState = Poses[Sniffs]; S.emergeAnimationState = Poses[Emerges]; S.diggingAnimationState = Poses[Digs]; S.attackAnimationState = Hits; S.sonicBoomAnimationState = Booms; }
};

struct FBreeze : FKind
{
	enum { Leaps = 6, Slides = 15, Shoots = 16, Inhales = 17 }; mcm::AnimClock Idle, Shot, Slide, Back, Breath, Leap; int32 Pose = -1;
	void Step(const FSeen& R, bool) override
	{
		const int32 Now = MCMob_Int(R, MCKey::Entity::DATA_POSE); if (Now != Pose) Idle.bOn = Leap.bOn = false; Pose = Now; MCMob_Run(Idle, true, Ticks); MCMob_Run(Shot, Now == Shoots, Ticks); MCMob_Run(Breath, Now == Inhales, Ticks); if (Now == Leaps) MCMob_Run(Leap, true, Ticks); if (Slide.bOn && Now != Slides) Back = { Ticks, true }; MCMob_Run(Slide, Now == Slides, Ticks);
	}
	void Show(FShown& S, float) const override { S.idle = Idle; S.shoot = Shot; S.slide = Slide; S.slideBack = Back; S.inhale = Breath; S.longJump = Leap; }
};

struct FCreaking : FKind
{
	mcm::AnimClock Hits, Shrugs, Falls; int32 Hit = 0, Shrug = 0, Flick = 0; bool bMoves = true, bFalls = false, bAwake = false, bLit = false; // Flick: when the eyes go on or off next while it falls apart
	void Step(const FSeen& R, bool) override
	{
		Hit = FMath::Max((Told(R, 4) ? 15 : Hit) - 1, 0); Shrug = FMath::Max((Told(R, 66) ? 8 : Shrug) - 1, 0); bFalls = MCMob_Int(R, MCKey::Creaking::IS_TEARING_DOWN) != 0; bAwake = MCMob_Int(R, MCKey::Creaking::IS_ACTIVE) != 0; bMoves = !Holds(R); MCMob_Run(Hits, Hit > 0, Ticks); MCMob_Run(Shrugs, Shrug > 0, Ticks); MCMob_Run(Falls, bFalls, Ticks);
		if (R.DeathTime > Flick) { Flick = R.DeathTime + (bLit ? R.RandStream.RandRange(2, 8) : R.RandStream.RandRange(R.DeathTime / 4, R.DeathTime / 2)); bLit = !bLit; }
	}
	bool Holds(const FSeen& R) const override { return !MCMob_Int(R, MCKey::Creaking::CAN_MOVE, 1); }
	void Show(FShown& S, float) const override { S.attackAnimationState = Hits; S.invulnerabilityAnimationState = Shrugs; S.deathAnimationState = Falls; S.canMove = bMoves; S.eyesGlowing = bFalls ? bLit : bAwake; if (bFalls) { S.deathTime = 0; S.hasRedOverlay = false; } }
};

struct FArmorStand : FKind
{
	int32 Flags = 0; int64 Since = 0; mcm::Vector3f Limbs[6]; bool bSet[6] = {}; // Since: its last hit, it wobbles after one
	void Step(const FSeen& R, bool) override
	{
		static const int32 Keys[] = { MCKey::ArmorStand::DATA_HEAD_POSE, MCKey::ArmorStand::DATA_BODY_POSE, MCKey::ArmorStand::DATA_LEFT_ARM_POSE, MCKey::ArmorStand::DATA_RIGHT_ARM_POSE, MCKey::ArmorStand::DATA_LEFT_LEG_POSE, MCKey::ArmorStand::DATA_RIGHT_LEG_POSE }; Flags = MCMob_Int(R, MCKey::ArmorStand::DATA_CLIENT_FLAGS);
		for (int32 I = 0; I < 6; ++I) if (const FMCMetaValue* V = R.Metadata.Find(Keys[I]); V && V->Floats.Num() == 3) { bSet[I] = true; Limbs[I] = { V->Floats[0], V->Floats[1], V->Floats[2] }; } const int64 Now = FMCEnvironment::Get().GetGameTime(); if (Told(R, 32)) R.ArmLastHit = Now; Since = Now - R.ArmLastHit;
	}
	void Show(FShown& S, float Pt) const override
	{
		S.yRot = S.bodyRot; S.isSmall = Flags & 1; S.showArms = (Flags & 4) != 0; S.showBasePlate = !(Flags & 8); S.isMarker = (Flags & 16) != 0; S.wiggle = (float)Since + Pt; mcm::Vector3f* const To[] = { &S.stand_headPose, &S.stand_bodyPose, &S.stand_leftArmPose, &S.stand_rightArmPose, &S.stand_leftLegPose, &S.stand_rightLegPose }; for (int32 I = 0; I < 6; ++I) if (bSet[I]) *To[I] = Limbs[I];
	}
};
template <class T> TUniquePtr<FMCMobState> New(const FString&) { return MakeUnique<T>(); } template <class T> TUniquePtr<FMCMobState> Group(const FString& Type) { return T::Handles(Type) ? MakeUnique<T>() : TUniquePtr<FMCMobState>(); }
}

TUniquePtr<FMCMobState> MCMobState_Make(const FString& Type)
{
	using FMake = TUniquePtr<FMCMobState> (*)(const FString&); static const TMap<FString, FMake> Own = { { TEXT("ravager"), New<FRavager> }, { TEXT("vex"), New<FVex> }, { TEXT("phantom"), New<FPhantom> }, { TEXT("guardian"), New<FGuardian> }, { TEXT("elder_guardian"), New<FGuardian> }, { TEXT("shulker"), New<FShulker> }, { TEXT("warden"), New<FWarden> }, { TEXT("breeze"), New<FBreeze> },
		{ TEXT("creaking"), New<FCreaking> }, { TEXT("armor_stand"), New<FArmorStand> }, { TEXT("player"), MCAvatarState_Make }, { TEXT("mannequin"), MCAvatarState_Make } }; if (const FMake* M = Own.Find(Type)) return (*M)(Type);
	static const FMake Groups[] = { Group<FMCMobStateA>, Group<FMCMobStateB>, Group<FMCMobStateC>, Group<FMCMobStateD>, Group<FMCMobStateE>, Group<FMCMobStateF> }; for (const FMake M : Groups) if (TUniquePtr<FMCMobState> S = M(Type)) return S; return nullptr;
}
