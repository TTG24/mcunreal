// The body of the own player: what the keys want, how it walks, swims, climbs, flies and glides, and what the blocks it touches do to it.
#include "Player/MCPhysics.h"
#include "MCUnreal.h"
#include "Player/MCBody.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h"

FMCPlayerPhysics GMCPlayer;

namespace
{
struct FSize { float High, Eye; };
FSize SizeOf(EMCPose P, float Scale) { const FSize S = P == EMCPose::Crouching ? FSize{ 1.5f, 1.27f } : P == EMCPose::Standing ? FSize{ 1.8f, 1.62f } : FSize{ 0.6f, 0.4f }; return P == EMCPose::Sleeping ? FSize{ 0.2f, 0.2f } : FSize{ S.High * Scale, S.Eye * Scale }; }
double Flat(const FVector& V) { return FMath::Sqrt(V.X * V.X + V.Z * V.Z); }
float Softened(float Share, double By) { return (float)FMath::Clamp(1 - (1 - Share) * By, 0.0, 1.0); } // friction and drag, as attributes change them
constexpr int32 TapTicks = 7, HopAgain = 10; constexpr double Hair = 1e-7, Tiny = 1e-5;
struct FBorrow { const FMCPhysWorld*& Slot; const FMCPhysWorld* Was; FBorrow(const FMCPhysWorld*& S, const FMCPhysWorld& W) : Slot(S), Was(S) { Slot = &W; } ~FBorrow() { Slot = Was; } }; // the world, for as long as something needs it
}

FVector FMCPlayerPhysics::CollideBox(const FMCPhysWorld& World, const FBox3d& B, const FVector& Way) { FMCVisitor Who; Who.Feet = B.Min.Y; return MCBody::Walk(World, Way, B, Who, 0, false); }
FVector2f FMCPlayerPhysics::Square(FVector2f V) { const float L = V.Size(), Long = FMath::Max(FMath::Abs(V.X), FMath::Abs(V.Y)); return L > 0 ? V / L * FMath::Min(L * L / Long, 1.0f) : V; }
float FMCPlayerPhysics::EyeHeight() const { return SizeOf(Pose, (float)AttrScale).Eye; }
float FMCPlayerPhysics::Height() const { return SizeOf(Pose, (float)AttrScale).High; }
FBox3d FMCPlayerPhysics::BoxAs(EMCPose P) const { return MCBody::Stand(Pos, FVector2f(P == EMCPose::Sleeping ? 0.2f : 0.6f * (float)AttrScale, SizeOf(P, (float)AttrScale).High)); }
bool FMCPlayerPhysics::Fits(EMCPose P) const { return MCBody::Free(*W, BoxAs(P).ExpandBy(-Hair), Visitor()); }
const FMCPhysState& FMCPlayerPhysics::Here(double Up) const { return MCBody::At(*W, MCBody::Cell(Pos + FVector(0, Up, 0))); }
FVector FMCPlayerPhysics::CameraPos(float T) const { return FMath::Lerp(PrevPos, Pos, (double)T) + FVector(0, FMath::Lerp(PrevCamEye, CamEye, T), 0); }
void FMCPlayerPhysics::ViewBob(float T, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const { const float D = -UE_PI * (WalkDist + (WalkDist - PrevWalkDist) * T), B = FMath::Lerp(PrevBob, Bob, T); OutRight = FMath::Sin(D) * B / 2; OutUp = -FMath::Abs(FMath::Cos(D) * B); OutRoll = 3 * FMath::Sin(D) * B; OutPitch = 5 * FMath::Abs(FMath::Cos(D - 0.2f) * B); } // twice per step up and down, once from side to side
void FMCPlayerPhysics::Place(const FVector& NewPos, const FVector& NewDelta) { Pos = PrevPos = NewPos; Delta = NewDelta; bValid = true; Foot = FMCFoothold(); FallDistance = 0; Ways.Reset(); Stuck = FVector::ZeroVector; }
void FMCPlayerPhysics::RideTick() { PrevWalkDist = WalkDist; PrevBob = Bob; Bob = 0; PrevCamEye = CamEye; CamEye += (EyeHeight() - CamEye) / 2; }

void FMCPlayerPhysics::Tick(const FMCKeys& Keys, const FMCPhysWorld& World)
{
	if (!bValid || !FMCPhysicsData::Get().IsLoaded()) return; PrevPos = Pos; PrevCamEye = CamEye; PrevWalkDist = WalkDist; PrevBob = Bob; PrevFovMod = FovMod; bAbilitiesChanged = false; Pistons = FVector::ZeroVector; StepSounds.Reset(); LandedFall = 0; SplashSpeed = -1; const FIntVector At = MCBody::Cell(Pos); if (!World.IsChunkLoaded(At.X >> 4, At.Z >> 4)) { K = Keys; return; } // waits for its ground
	const FBorrow Lent(W, World); if (bSpectator) bOnGround = false; bWasUnder = bEyeInWater; bWasInSnow = bInSnow; bInSnow = false; const bool bWasIn = bInWater; Soak(); if (bInWater && !bWasIn && bTicked && !bSpectator) SplashSpeed = FMath::Sqrt((Delta * Delta) | FVector(0.2, 1, 0.2)); bTicked = true; // not when it joins in water
	bSwimming = !bFlying && !bPassenger && bSprinting && (bSwimming ? bInWater : bEyeInWater && Here().Fluid == 1); if (FlyTap > 0) --FlyTap; Intend(Keys); ChoosePose();
	CamEye += (EyeHeight() - CamEye) / 2; Bob += 0.4f * ((bOnGround && !bDead && !bSwimming ? FMath::Min(0.1f, (float)Flat(Delta)) : 0) - Bob); FovMod = FMath::Clamp((FovMod + (bFlying ? 1.1f : 1) * ((float)TopSpeed() / 0.1f + 1) / 2) / 2, 0.1f, 1.5f); // the view widens with speed
}

void FMCPlayerPhysics::Soak()
{
	const FBox3d B = Box().ExpandBy(-0.001); bEyeInWater = bEyeInLava = bInWater = false; WaterHigh = LavaHigh = 0; for (int32 X = FMath::FloorToInt32(B.Min.X - 1) >> 4; X <= FMath::FloorToInt32(B.Max.X + 1) >> 4; ++X) for (int32 Z = FMath::FloorToInt32(B.Min.Z - 1) >> 4; Z <= FMath::FloorToInt32(B.Max.Z + 1) >> 4; ++Z) if (!W->IsChunkLoaded(X, Z)) return;
	FMCMotionFluid Water, Lava; MCBody::Soak(*W, B, Pos, Pos.Y + EyeHeight(), !bFlying, Water, Lava); WaterHigh = Water.Height; LavaHigh = Lava.Height; bInWater = WaterHigh > 0; bEyeInWater = Water.bEyesInside; bEyeInLava = Lava.bEyesInside; if (bFlying) return;
	auto Drift = [](const FMCMotionFluid& F, double Strength) { return F.Pulls && F.Pull.SizeSquared() >= Tiny ? F.Pull * (Strength / F.Pulls) : FVector::ZeroVector; }; FVector By = Drift(Water, 0.014) + Drift(Lava, W->bFastLava ? 0.007 : 0.007 / 3); constexpr double Least = 0.0045; if (const double L = By.Size(); Flat(Delta + By) < 0.003 && L > Tiny && L < Least) By *= Least / L; Delta += By; // even a slow current moves whoever stands still
}

bool FMCPlayerPhysics::MaySprint(bool bShallow) const { return Blindness < 0 && (FoodLevel > 6 || bMayFly) && (bShallow || !bInWater || bWasUnder); }
void FMCPlayerPhysics::SqueezeOut() // out of blocks that have come to stand in it
{
	const FBox3d B = Box(); FMCVisitor Who = Visitor(); Who.bOnlySolid = true; auto Closed = [&](int32 X, int32 Z) { return !MCBody::Free(*W, FBox3d(FVector(X, B.Min.Y, Z), FVector(X + 1, B.Max.Y, Z + 1)).ExpandBy(-Hair), Who); }; constexpr double Arm = 0.6 * 0.35;
	for (const FVector2D& C : { FVector2D(-Arm, Arm), FVector2D(-Arm, -Arm), FVector2D(Arm, -Arm), FVector2D(Arm, Arm) })
	{
		const double X = Pos.X + C.X, Z = Pos.Z + C.Y; const int32 Bx = FMath::FloorToInt32(X), Bz = FMath::FloorToInt32(Z); if (!Closed(Bx, Bz)) continue; double Near = 2; FIntPoint Way(0, 0); // to the nearest open side
		for (const TPair<FIntPoint, double>& S : { TPair<FIntPoint, double>(FIntPoint(-1, 0), X - Bx), { FIntPoint(1, 0), Bx + 1 - X }, { FIntPoint(0, -1), Z - Bz }, { FIntPoint(0, 1), Bz + 1 - Z } }) if (S.Value < Near && !Closed(Bx + S.Key.X, Bz + S.Key.Y)) { Near = S.Value; Way = S.Key; } if (Way.X) Delta.X = 0.1 * Way.X; if (Way.Y) Delta.Z = 0.1 * Way.Y;
	}
}
void FMCPlayerPhysics::Intend(const FMCKeys& Keys) // what the keys mean: sneaking, sprinting, flying up and down, spreading the wings
{
	const bool bJumped = K.bJump, bSneaked = K.bShift, bWent = Wants.Y > 0; bCrouching = !bFlying && !bSwimming && !bPassenger && Fits(EMCPose::Crouching) && (bSneaked || (!bSleeping && !Fits(EMCPose::Standing))); K = Keys; Wants = K.Way(); const bool bHops = HopTicks > 0; if (bHops) { --HopTicks; K.bJump = true; } if (!bSpectator && !bPassenger) SqueezeOut();
	const bool bAhead = Wants.Y > 0, bBusy = bUsingItem && !bUseCanSprint, bCreeps = bCrouching || (Pose == EMCPose::Swimming && !bInWater); if (SprintTap > 0) --SprintTap; if (bSneaked || K.bBack || (bBusy && !bPassenger)) SprintTap = 0;
	if (!bSprinting && bAhead && !bBusy && MaySprint(bFlying) && (bEyeInWater || (!bFallFlying && !bCreeps))) { if (!bWent) { if (SprintTap > 0) bSprinting = true; else SprintTap = (int32)GMCOptions.Get(TEXT("sprintWindow")); } bSprinting |= K.bSprint; } // by its key, or by going ahead twice
	if (bSprinting && (bSwimming ? !bInWater || !MaySprint(true) || (!bAhead && !bOnGround && !K.bShift) : !bAhead || !MaySprint(bFlying) || (bHorizontalCollision && !bGrazes))) bSprinting = false;
	bool bSwitched = false; auto Fly = [&](bool bOn) { bFlying = bOn; bAbilitiesChanged = bSwitched = true; }; if (bSpectator) { if (bMayFly && !bFlying) Fly(true); } else if (bMayFly && K.bJump && !bJumped && !bHops) { if (!FlyTap) FlyTap = TapTicks; else if (!bSwimming) { Fly(!bFlying); if (bFlying && bOnGround) Leap(); FlyTap = 0; } }
	if (K.bJump && !bJumped && !bSwitched && !bFallFlying && !Climbs() && MayGlide() && !Wades()) bFallFlying = bSendStartFallFlying = true; if (bInWater && K.bShift && !bFlying) Delta.Y -= 0.04f; if (bFlying) { Delta.Y += ((int32)K.bJump - (int32)K.bShift) * 3 * AbilityFlySpeed; if (!bPassenger) FallDistance = 0; }
	Live(); Pace = (float)TopSpeed(); if (bOnGround && bFlying && !bSpectator) { bFlying = false; bAbilitiesChanged = true; }
}
bool FMCPlayerPhysics::MayGlide() const { return !bFlying && !bOnGround && !bPassenger && Levitation < 0 && ChestItemId == MCItemModels::IdOf(TEXT("elytra")) && (ChestItemMaxDamage <= 0 || ChestItemDamage < ChestItemMaxDamage - 1); }

void FMCPlayerPhysics::Live()
{
	if (JumpRest > 0) --JumpRest; if (Flat(Delta) < 0.003) Delta.X = Delta.Z = 0; if (FMath::Abs(Delta.Y) < 0.003) Delta.Y = 0; const bool bStill = bDead || bSleeping, bCreeps = bCrouching || (Pose == EMCPose::Swimming && !bInWater); bJumps = K.bJump && !bStill;
	Steps = bStill ? FVector2f::ZeroVector : Square(Wants * (0.98f * (bUsingItem && !bPassenger ? UseSpeedMultiplier : 1) * (bCreeps ? (float)AttrSneakingSpeed : 1))); const double Deep = bOnGround && EyeHeight() >= 0.4 ? 0.4 : 0; // so deep it swims up instead of jumping
	if (!bJumps || bFlying) JumpRest = 0; else if (WaterHigh > Deep || LavaHigh > Deep) Delta.Y += 0.04f; else if (bOnGround && !JumpRest) { Leap(); JumpRest = HopAgain; }
	if (SlowFalling >= 0 || Levitation >= 0) FallDistance = 0; else if (bFallFlying && Delta.Y > -0.5) FallDistance = FMath::Min(FallDistance, 1.0); Ways.Reset(); Travel(); Touch();
}
void FMCPlayerPhysics::Leap() { const float Up = (float)AttrJumpStrength * MCBody::JumpFactor(*W, Pos, Foot) + (JumpBoost >= 0 ? 0.1f * (JumpBoost + 1) : 0); if (Up <= Tiny) return; Delta.Y = FMath::Max(Delta.Y, (double)Up); if (bSprinting) Delta += MCBody::Heading(FVector(0, 0, 0.2), YRot); }
double FMCPlayerPhysics::Pull() const { return SlowFalling >= 0 && Delta.Y <= 0 ? FMath::Min(AttrGravity, 0.01) : AttrGravity; }
float FMCPlayerPhysics::InAir() const { return bFlying ? AbilityFlySpeed * (bSprinting ? 2 : 1) : bSprinting ? 0.026f : 0.02f; }
bool FMCPlayerPhysics::Climbs() const { return !bFlying && !bSpectator && !(bFallFlying && Here().Has(MCPHYS_GLIDE_THROUGH)) && MCBody::Climbable(*W, Pos); }

void FMCPlayerPhysics::Travel()
{
	if (bSwimming) if (const double Look = -FMath::Sin(FMath::DegreesToRadians((double)XRot)); Look <= 0 || bJumps || Here(0.9).Fluid) Delta.Y += (Look - Delta.Y) * (Look < -0.2 ? 0.085 : 0.06); // where it looks, but not out of the water
	const double Up = Delta.Y; if (Wades() && !bFlying) Swim(); else if (bFallFlying) Glide(); else Walk(); if (bFlying) Delta.Y = Up * 0.6;
}
void FMCPlayerPhysics::Walk() // on the ground, on ladders and through the air
{
	const FIntVector Ground = Under(0.500001f); const float Rub = bOnGround ? Softened(MCBody::At(*W, Ground).Friction, AttrFrictionModifier) : 1; Delta += MCBody::Shove(FVector(Steps.X, 0, Steps.Y), bOnGround ? MCBody::Grip(Pace, Rub) : InAir(), YRot);
	if (Climbs()) { constexpr double Slow = 0.15f; const uint8 On = Here().Special; FallDistance = 0; Delta = FVector(FMath::Clamp(Delta.X, -Slow, Slow), FMath::Max(Delta.Y, -Slow), FMath::Clamp(Delta.Z, -Slow, Slow)); if (K.bShift && On != MCSP_SCAFFOLDING && On != MCSP_SCAFFOLDING_BOTTOM) Delta.Y = FMath::Max(Delta.Y, 0.0); } // sneaking holds on
	Move(Delta); if ((bHorizontalCollision || bJumps) && (Climbs() || (bWasInSnow && bLeatherBoots))) Delta.Y = 0.2; const float Air = Softened(0.91f, AttrAirDragModifier) * Rub;
	Delta.Y = Levitation >= 0 ? Delta.Y + (0.05 * (Levitation + 1) - Delta.Y) * 0.2 : W->IsChunkLoaded(Ground.X >> 4, Ground.Z >> 4) ? Delta.Y - Pull() : Pos.Y > W->MinY ? -0.1 : 0; Delta *= FVector(Air, Softened(0.98f, AttrAirDragModifier), Air);
}
void FMCPlayerPhysics::Swim()
{
	const bool bFalls = Delta.Y <= 0; const double Was = Pos.Y, G = Pull(), Sinks = bSprinting ? 0 : G; const FVector Want(Steps.X, 0, Steps.Y);
	if (bInWater)
	{
		float Keeps = bSprinting ? 0.9f : 0.8f, Push = 0.02f; const float Strides = (float)AttrWaterEfficiency * (bOnGround ? 1 : 0.5f); if (Strides > 0) { Keeps = FMath::Lerp(Keeps, 0.546f, Strides); Push = FMath::Lerp(Push, Pace, Strides); } if (DolphinsGrace >= 0) Keeps = 0.96f;
		Delta += MCBody::Shove(Want, Push, YRot); Move(Delta); if (bHorizontalCollision && Climbs()) Delta.Y = 0.2; Delta = FVector(Delta.X * Keeps, MCBody::Sink(Delta.Y * 0.8f, Sinks, bFalls), Delta.Z * Keeps);
	}
	else { Delta += MCBody::Shove(Want, 0.02f, YRot); Move(Delta); Delta = LavaHigh > (EyeHeight() < 0.4 ? 0 : 0.4) ? Delta / 2 : FVector(Delta.X / 2, MCBody::Sink(Delta.Y * 0.8f, Sinks, bFalls), Delta.Z / 2); Delta.Y -= G / 4; }
	if ((bJumps || bSwimming) && bHorizontalCollision && MCBody::ClimbsOut(*W, Box(), Delta, Pos.Y - Was, Visitor())) Delta.Y = 0.3f;
}
void FMCPlayerPhysics::Glide() // wings turn falling into going ahead, and going ahead into rising
{
	if (Climbs()) { Walk(); bFallFlying = false; return; } const double Tilt = FMath::DegreesToRadians((double)XRot), Level = FMath::Cos(Tilt), Lift = Level * Level, Fast = Flat(Delta); const FVector Ahead = MCBody::Heading(FVector(0, 0, 1), YRot); Delta.Y += Pull() * (0.75 * Lift - 1);
	if (Level > 0) { if (Delta.Y < 0) { const double Gains = -0.1 * Lift * Delta.Y; Delta += Ahead * Gains; Delta.Y += Gains; } if (Tilt < 0) { const double Costs = -0.04 * FMath::Sin(Tilt) * Fast; Delta -= Ahead * Costs; Delta.Y += 3.2 * Costs; } Delta += (Ahead * Fast - FVector(Delta.X, 0, Delta.Z)) * 0.1; } Delta *= FVector(0.99f, 0.98f, 0.99f); Move(Delta); // and turns to where it looks
}

FVector FMCPlayerPhysics::HoldBack(FVector Way) const // sneaking stops at an edge
{
	const double Step = AttrStepHeight; if (bFlying || !K.bShift || Way.Y > 0) return Way; const FBox3d B = Box(); const FMCVisitor Who = Visitor(); constexpr double Bit = 0.05;
	auto Drops = [&](double X, double Z, double Deep) { return MCBody::Free(*W, FBox3d(FVector(B.Min.X + Hair + X, B.Min.Y - Deep - Hair, B.Min.Z + Hair + Z), FVector(B.Max.X - Hair + X, B.Min.Y, B.Max.Z - Hair + Z)), Who); }; if (!bOnGround && (FallDistance >= Step || Drops(0, 0, Step - FallDistance))) return Way;
	auto Less = [](double V) { return FMath::Abs(V) <= Bit ? 0 : V - FMath::Sign(V) * Bit; }; while (Way.X != 0 && Drops(Way.X, 0, Step)) Way.X = Less(Way.X); while (Way.Z != 0 && Drops(0, Way.Z, Step)) Way.Z = Less(Way.Z); while (Way.X != 0 && Way.Z != 0 && Drops(Way.X, Way.Z, Step)) { Way.X = Less(Way.X); Way.Z = Less(Way.Z); } return Way;
}
void FMCPlayerPhysics::Move(FVector Way, bool bPiston)
{
	if (bSpectator) { Pos += Way; bHorizontalCollision = bUpDown = bLanded = bGrazes = false; return; } if (!Stuck.IsNearlyZero(1e-4)) { if (!bPiston) Way *= Stuck; Stuck = Delta = FVector::ZeroVector; } if (!bPiston) Way = HoldBack(Way);
	const FVector Went = MCBody::Walk(*W, Way, Box(), Visitor(), (float)AttrStepHeight, bOnGround), Was = Pos; if (Went.SizeSquared() > Hair || Way.SizeSquared() - Went.SizeSquared() < Hair) { Ways.Add({ Pos, Pos + Went, Way }); Pos += Went; }
	const bool bX = FMath::Abs(Way.X - Went.X) >= Tiny, bZ = FMath::Abs(Way.Z - Went.Z) >= Tiny; bHorizontalCollision = bX || bZ; bUpDown = Way.Y != Went.Y; bOnGround = bLanded = bUpDown && Way.Y < 0; Foot.Find(*W, Box(), Pos, bOnGround, Went, Visitor());
	const FVector Want = MCBody::Heading(FVector(Steps.X, 0, Steps.Y), YRot), Along(Went.X, 0, Went.Z); constexpr double Grazing = 8; bGrazes = bHorizontalCollision && Want.SizeSquared() >= Tiny && Along.SizeSquared() >= Tiny && (Want.GetSafeNormal() | Along.GetSafeNormal()) > FMath::Cos(FMath::DegreesToRadians(Grazing));
	if (bX) Delta.X = 0; if (bZ) Delta.Z = 0; if (bUpDown) { const FMCPhysState& On = MCBody::At(*W, Under(0.2f)); Delta.Y = bLanded && !K.bShift && !On.Has(MCPHYS_SUPPRESS_BOUNCE) ? MCBody::Rebound(Delta.Y, Went.Y, Pull(), Softened(0.98f, AttrAirDragModifier), On.Bounce) : 0; }
	Sound(Went); if (!bFlying && !bFallFlying) { const float F = FMath::Lerp(MCBody::SpeedFactor(*W, Pos, Foot, 0.500001f), 1.0f, (float)AttrMovementEfficiency); Delta.X *= F; Delta.Z *= F; } HopAhead(Pos - Was); WalkDist += (float)Flat(Pos - Was) * 0.6f;
}
void FMCPlayerPhysics::Sound(const FVector& Went) // a step for about every block it has gone
{
	const bool bStep = bLegsSound ? bTrod : false; bTrod = false; if (bFlying || (bOnGround && K.bShift)) return; auto Holds = [](const FMCPhysState& S) { return S.Has(MCPHYS_CLIMBABLE) || S.Special == MCSP_POWDER_SNOW; }; const FIntVector On = Under(1e-5f), Near = Under(0.2f); const FMCPhysState& S = MCBody::At(*W, On); Walked += 0.6f * (float)(Holds(S) ? Went.Size() : Flat(Went)); if ((bLegsSound ? !bStep : Walked <= NextStep) || S.Has(MCPHYS_AIR)) return;
	auto Treads = [&](const FMCPhysState& T) { return !T.Has(MCPHYS_AIR) && !bSwimming && (bOnGround || Holds(T) || (bCrouching && Went.Y == 0)); }; const bool bNear = Treads(MCBody::At(*W, Near)), bWalks = bNear || (On != Near && Treads(S)); if (!bWalks && !bInWater) return; NextStep = FMath::FloorToFloat(Walked) + 1; if (bNear || !bWalks) UE_LOG(LogMCUnreal, Verbose, TEXT("STEP sound %.3f at %.2f %.2f"), FPlatformTime::Seconds(), Pos.X, Pos.Z); if (bNear || !bWalks) StepSounds.Add({ Near, !bWalks, (float)FMath::Sqrt((Delta * Delta) | FVector(0.2, 1, 0.2)) });
}
void FMCPlayerPhysics::HopAhead(const FVector& Went) // jumps up a block by itself, for those who have it switched on
{
	if (HopTicks > 0 || !bOnGround || K.bShift || bPassenger || Wants.IsZero() || GMCOptions.Get(TEXT("autoJump")) == 0 || MCBody::JumpFactor(*W, Pos, Foot) < 1) return; FVector Way(Went.X, 0, Went.Z); if (Way.SizeSquared() <= 0.001) Way = MCBody::Heading(FVector(Wants.X, 0, Wants.Y) * Pace, YRot); if (Way.SizeSquared() <= 0.001) return;
	const FVector Dir = Way.GetSafeNormal(); if ((Dir | MCBody::Heading(FVector(0, 0, FMath::Cos(FMath::DegreesToRadians((double)XRot))), YRot)) < -0.15) return; // not backwards
	const FMCVisitor Who = Visitor(); FVector At; auto Top = [&](const FIntVector& B) { const FMCVoxelShape& S = MCBody::ShapeAt(*W, B, Who, At); return S.IsEmpty() ? -MAX_dbl : At.Y + S.C[1].Last(); }; const FIntVector Head = MCBody::Cell(FVector(Pos.X, Box().Max.Y, Pos.Z)); auto Roofed = [&](int32 Up) { return Top(Head + FIntVector(0, Up, 0)) > -MAX_dbl; }; if (Roofed(0) || Roofed(1)) return;
	const double High = 1.2 + 0.75 * (JumpBoost + 1), Wide = 0.6 * AttrScale; const FVector From = Pos + FVector(0, 0.51, 0), To = From + FVector(Went.X, 0, Went.Z) + Dir * FMath::Max((double)Pace * 7, Way.Size()), Side = FVector(-Dir.Z, 0, Dir.X) * (Wide / 2); FBox3d Room(ForceInit); Room += From; Room += To; Room = Room.ExpandBy(FVector(Wide, 0, Wide)); Room.Min.Y = Pos.Y; Room.Max.Y = Pos.Y + Height();
	TArray<FMCObstacle> All; MCBody::Obstacles(*W, Room, Who, All); for (const FMCObstacle& O : All) for (int32 X = 0; X + 1 < O.Shape->C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < O.Shape->C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < O.Shape->C[2].Num(); ++Z) if (O.Shape->IsFull(X, Y, Z)) // both shoulders look ahead
	{
		const FBox3d B(FVector(O.Shape->C[0][X], O.Shape->C[1][Y], O.Shape->C[2][Z]) + O.At, FVector(O.Shape->C[0][X + 1], O.Shape->C[1][Y + 1], O.Shape->C[2][Z + 1]) + O.At); auto Meets = [&](const FVector& S) { const FVector L = (From + S).ComponentMin(To + S), H = (From + S).ComponentMax(To + S); return B.Min.X < H.X && B.Max.X > L.X && B.Min.Y < H.Y && B.Max.Y > L.Y && B.Min.Z < H.Z && B.Max.Z > L.Z; }; if (!Meets(Side) && !Meets(-Side)) continue;
		double Rim = B.Max.Y; const FIntVector Of = MCBody::Cell(B.GetCenter()); for (int32 Up = 1; Up < High; ++Up) { if (const double T = Top(Of + FIntVector(0, Up, 0)); T > -MAX_dbl) Rim = T; if (Rim - Pos.Y > High || (Up > 1 && Roofed(Up))) return; } if (Rim - Pos.Y > 0.5 && Rim - Pos.Y <= High) HopTicks = 1; return;
	}
}

void FMCPlayerPhysics::ChoosePose()
{
	if (!Fits(EMCPose::Swimming)) return; const EMCPose Want = bSleeping ? EMCPose::Sleeping : bSwimming ? EMCPose::Swimming : bFallFlying ? EMCPose::FallFlying : GMCHand.bAutoSpin ? EMCPose::SpinAttack : K.bShift && !bFlying ? EMCPose::Crouching : EMCPose::Standing, Was = Pose; Pose = bSpectator || bPassenger || Fits(Want) ? Want : Fits(EMCPose::Crouching) ? EMCPose::Crouching : EMCPose::Swimming;
	if (Pose == Was) return; UE_LOG(LogMCUnreal, Verbose, TEXT("POSE %d -> %d want %d shift %d at %.9f %.9f %.9f"), (int32)Was, (int32)Pose, (int32)Want, K.bShift ? 1 : 0, Pos.X, Pos.Y, Pos.Z); if (Pose != EMCPose::Swimming || Want == Pose) return;
	TArray<FMCObstacle> In; MCBody::Obstacles(*W, BoxAs(EMCPose::Crouching).ExpandBy(-Hair), Visitor(), In); FString List; for (int32 I = 0; I < FMath::Min(3, In.Num()); ++I) { const FIntVector& B = In[I].Block; List += FString::Printf(TEXT(" %d %d %d state %u top %.4f"), B.X, B.Y, B.Z, W->GetState(B.X, B.Y, B.Z), In[I].At.Y + In[I].Shape->C[1][0]); }
	UE_LOG(LogMCUnreal, Log, TEXT("POSE: only lying fits at %.6f %.6f %.6f, shift %d, scale %.3f, in the way:%s"), Pos.X, Pos.Y, Pos.Z, K.bShift ? 1 : 0, AttrScale, *List);
}

void FMCPlayerPhysics::Touch() // everything it has come through in this tick, each block once
{
	if (bSpectator) return; if (bOnGround && !K.bShift && FMath::Abs(Delta.Y) < 0.1 && MCBody::At(*W, Under(0.2f)).Special == MCSP_SLIME) { const double Slow = 0.4 + FMath::Abs(Delta.Y) * 0.2; Delta.X *= Slow; Delta.Z *= Slow; }
	bool bWater = false; double Sank = 0; TSet<FIntVector> Seen; for (const FWay& T : Ways)
	{
		Sank += T.To.Y - T.From.Y; FVector P = T.From; const int32 Long = FMath::Abs(T.Way.X) < FMath::Abs(T.Way.Z) ? 2 : 0; const FBox3d Body = Box().ShiftBy(-Pos).ExpandBy(-Tiny); for (const int32 A : { 1, Long, 2 - Long })
		{
			FVector N = P; N[A] = T.To[A]; if (N == P && !(A == 2 - Long && T.From == T.To)) continue; const FBox3d Through = MCBody::Sweep(Body.ShiftBy(P), N - P), End = Body.ShiftBy(N); const bool bFar = FVector::DistSquared(P, N) > 1; P = N;
			for (int32 X = FMath::FloorToInt32(Through.Min.X); X <= Through.Max.X; ++X) for (int32 Y = FMath::FloorToInt32(Through.Min.Y); Y <= Through.Max.Y; ++Y) for (int32 Z = FMath::FloorToInt32(Through.Min.Z); Z <= Through.Max.Z; ++Z)
			{
				const FIntVector B(X, Y, Z); const FMCPhysState& S = MCBody::At(*W, B); if ((!S.Fluid && !S.Special) || (S.Special == MCSP_POWDER_SNOW && FallDistance > 2.5 && Through.Min.Y >= Y + 0.9)) continue; bool bBefore; Seen.Add(B, &bBefore); if (bBefore) continue; bWater |= S.Fluid == 1 && Through.Min.Y < Y + MCBody::WaterTop(*W, B, S);
				auto Hold = [this](double Side, double Up) { FallDistance = 0; Stuck = FVector(Side, Up, Side); }; switch (S.Special)
				{
				case MCSP_COBWEB: if (Weaving >= 0) Hold(0.5, 0.25); else Hold(0.25, 0.05f); break;
				case MCSP_BERRY_BUSH: Hold(0.8f, 0.75); break;
				case MCSP_POWDER_SNOW: bInSnow = true; if (Here().Special == MCSP_POWDER_SNOW) Hold(0.9f, 1.5); break;
				case MCSP_HONEY: // slides down its sides
				{
					const double Fell = Delta.Y / 0.98f + 0.08, Off = FMath::Max(FMath::Abs(X + 0.5 - Pos.X), FMath::Abs(Z + 0.5 - Pos.Z)); if (bOnGround || Pos.Y > Y + 0.9375 - Hair || Fell >= -0.08 || Off + Hair <= 0.7375) break; if (Fell < -0.13) { Delta.X *= -0.05 / Fell; Delta.Z *= -0.05 / Fell; } Delta.Y = (-0.05 - 0.08) * 0.98f; FallDistance = 0; if (FMath::RandHelper(5) == 0) MCSoundManager::PlayPlayer(TEXT("block.honey_block.slide")); break;
				}
				case MCSP_BUBBLE_UP: case MCSP_BUBBLE_DOWN: // faster at the surface
				{
					if (bFlying || !(bFar || End.Intersect(FBox3d(FVector(B), FVector(B) + 1)))) break; const FMCPhysState& Over = MCBody::At(*W, B + FIntVector(0, 1, 0)); const bool bOpen = !Over.Fluid && FMCPhysicsData::Get().Shape(Over.Collision).IsEmpty(); if (S.Special == MCSP_BUBBLE_DOWN) Delta.Y = FMath::Max(bOpen ? -0.9 : -0.3, Delta.Y - 0.03); else Delta.Y = bOpen ? FMath::Min(1.8, Delta.Y + 0.1) : FMath::Min(0.7, Delta.Y + 0.06); if (!bOpen) FallDistance = 0; break;
				}
				default: break;
				}
			}
		}
	}
	FallDistance -= FMath::Min(Sank, 0.0); if (bInWater || bWater) FallDistance = 0; else if (LavaHigh > 0) FallDistance /= 2; if (bOnGround) { if (FallDistance > 0) { LandedFall = FallDistance; LandedOn = Under(0.2f); } FallDistance = 0; }
}

void FMCPlayerPhysics::PistonMove(FVector D, const FMCPhysWorld& World)
{
	if (!bValid || D.SizeSquared() <= Hair) return; constexpr double Most = 0.51; for (int32 A = 0; A < 3; ++A) if (D[A] != 0) { const double To = FMath::Clamp(Pistons[A] + D[A], -Most, Most); D[A] = To - Pistons[A]; Pistons[A] = To; if (FMath::Abs(D[A]) <= Tiny) return; break; } const FBorrow Lent(W, World); const int32 Was = Ways.Num(); Move(D, true); if (Ways.Num() > Was) Ways.SetNum(Was); // several pistons do not add up
}
void FMCPlayerPhysics::ShulkerPush(FVector D, const FMCPhysWorld& World) { if (!bValid || D.SizeSquared() <= Hair) return; const FBorrow Lent(W, World); Move(D); }
void FMCPlayerPhysics::RiptideLaunch(float XD, float YD, float ZD, const FMCPhysWorld& World) { if (!bValid) return; Delta += FVector(XD, YD, ZD); if (bOnGround) { const FBorrow Lent(W, World); Move(FVector(0, 1.2, 0)); } } // off the ground first
bool FMCPlayerPhysics::IsPushable(const FMCPhysWorld& World) { const FBorrow Lent(W, World); return !bDead && !bSpectator && !Climbs(); }
void FMCPlayerPhysics::PushedBy(double PX, double PZ, const FMCPhysWorld& World) { const FVector2D Off(Pos.X - PX, Pos.Z - PZ); const double Far = Off.GetAbsMax(); if (Far < 0.01 || !IsPushable(World)) return; const FVector2D By = Off / FMath::Sqrt(Far) * (0.05 * FMath::Min(1.0, 1 / FMath::Sqrt(Far))); Delta.X += By.X; Delta.Z += By.Y; }
