#include "Player/MCMountSim.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCMobMemory.h"
#include "Player/MCActions.h"
#include "World/MCItemModels.h"

namespace
{
constexpr int32 SaddleSlot = 7, BodySlot = 6, CamelRests = 55, NautilusRests = 40; constexpr double Gravity = 0.08; constexpr int64 SitsDown = 40, StandsUp = 52; // ticks a camel needs for it
constexpr int32 AttrFlying = 15, AttrJump = 19, AttrSpeed = 26; // as the server numbers them
bool InHand(const FMCEntityRecord& R, const TCHAR* Item) { const int32 Id = MCItemModels::IdOf(Item); return Id > 0 && ((!R.Equip[0].IsEmpty() && R.Equip[0].ItemId == Id) || (!R.Equip[1].IsEmpty() && R.Equip[1].ItemId == Id)); }
FVector LookOf(float Yaw, float Pitch) { const double P = FMath::DegreesToRadians((double)Pitch); return MCBody::Heading(FVector(0, -FMath::Sin(P), FMath::Cos(P)), Yaw); }
}

FMCMountSim::EKind FMCMountSim::KindOf(const FString& Type)
{
	FString T = Type; T.RemoveFromStart(TEXT("minecraft:")); return T.StartsWith(TEXT("camel")) ? EKind::Camel : T == TEXT("pig") ? EKind::Pig : T == TEXT("strider") ? EKind::Strider : T == TEXT("happy_ghast") ? EKind::Ghast : T.EndsWith(TEXT("nautilus")) ? EKind::Nautilus : EKind::Horse;
}
bool FMCMountSim::Drives(const FString& Type, const FMCEntityRecord& R, const FMCEntityRecord& Rider)
{
	if (!R.Passengers.Num() || R.Passengers[0] != Rider.Eid) return false; const EKind K = KindOf(Type); if (K == EKind::Ghast) return !R.Equip[BodySlot].IsEmpty() && !MCMob_Int(R, MCKey::HappyGhast::STAYS_STILL); // with a harness, and not told to wait
	return !R.Equip[SaddleSlot].IsEmpty() && (K != EKind::Pig || InHand(Rider, TEXT("carrot_on_a_stick"))) && (K != EKind::Strider || InHand(Rider, TEXT("warped_fungus_on_a_stick")));
}
void FMCMountSim::Start(const FString& Type, const FMCEntityRecord& R)
{
	*this = FMCMountSim(); Kind = KindOf(Type); Pos = PrevPos = R.Pos; Delta = R.Delta; YRot = PrevYRot = R.Yaw; XRot = R.Pitch; bOnGround = R.bOnGround; FString T = Type; T.RemoveFromStart(TEXT("minecraft:")); Body.Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + T); Body.Step = Kind == EKind::Camel ? 1.5f : 1; Body.Spring = 1; Body.Gravity = Gravity;
	const float Usual = Kind == EKind::Camel ? 0.09f : Kind == EKind::Pig ? 0.25f : Kind == EKind::Strider ? 0.175f : Kind == EKind::Ghast ? 0.05f : Kind == EKind::Nautilus ? (T.StartsWith(TEXT("zombie")) ? 1.1f : 1) : 0.225f; Walks = (float)R.AttrOr(AttrSpeed, Usual); Jumps = (float)R.AttrOr(AttrJump, Kind == EKind::Camel ? 0.42f : 0.7f); Flies = (float)R.AttrOr(AttrFlying, 0.05f); Hear(R);
}

void FMCMountSim::Hear(const FMCEntityRecord& R)
{
	auto Int = [&R](int32 Key) { return MCMob_Int(R, Key); }; bSaddled = !R.Equip[SaddleSlot].IsEmpty(); bDead = R.Health() <= 0;
	switch (Kind)
	{
	case EKind::Camel: Posed.Hear(MCMob_Long(R, MCKey::Camel::LAST_POSE_CHANGE_TICK)); [[fallthrough]];
	case EKind::Horse: Flags.Hear(Int(MCKey::AbstractHorse::DATA_ID_FLAGS)); if (Kind == EKind::Horse) break; [[fallthrough]];
	case EKind::Nautilus: { const bool bCamel = Kind == EKind::Camel; if (Dash.Hear(Int(bCamel ? MCKey::Camel::DASH : MCKey::AbstractNautilus::DASH) != 0) && bHeardDash && !Rests) Rests = bCamel ? CamelRests : NautilusRests; bHeardDash = true; break; }
	case EKind::Pig: case EKind::Strider: if (Boost.Hear(Int(MCKey::Pig::DATA_BOOST_TIME))) Boosts = Boost.Is > 0 ? 0 : -1; bSlow = Kind == EKind::Strider && Int(MCKey::Strider::DATA_SUFFOCATING); break; // both keep it in the same place
	default: break;
	}
}
bool FMCMountSim::Unwilling() const { return Kind == EKind::Camel && (Posed.Is < 0 || GameTime - Posed.Is < StandsUp); } // sits, or is still getting up
bool FMCMountSim::Jumpable() const { return bSaddled && (Kind == EKind::Horse || Kind == EKind::Nautilus || (Kind == EKind::Camel && !Unwilling())); }

void FMCMountSim::Tick(const FMCPhysWorld& W, const FMCEntityRecord& R, float Left, float Ahead, bool bJump, float RiderYaw, float RiderPitch)
{
	PrevPos = Pos; if (Rears > 0 && --Rears == 0) Flags.Is &= ~32; if (Rests > 0) --Rests; Hear(R); MCBody::Soak(W, MCBody::Stand(Pos, Body.Size).ExpandBy(-0.001), Pos, Pos.Y, false, Water, Lava); if (Posed.Is < 0 && Water.Height > 0) Posed.Is = FMath::Max<int64>(0, GameTime - StandsUp - 1); // water gets a camel up at once
	for (int32 A = 0; A < 3; ++A) if (FMath::Abs(Delta[A]) < 0.003) Delta[A] = 0; if (bDead) Travel(W, FVector::ZeroVector); else { const FVector Want = Wish(Left, Ahead, bJump, RiderPitch); Turn(Ahead, RiderYaw, RiderPitch); Jump(W, Want, RiderYaw, RiderPitch); Speed = Pace(); Travel(W, Want); } Load(bJump);
}
FVector FMCMountSim::Wish(float Left, float Ahead, bool bJump, float Pitch) const // where the rider wants to go: left, up, ahead
{
	switch (Kind)
	{
	case EKind::Horse: case EKind::Camel: return Unwilling() || (bOnGround && Leap == 0 && Rearing() && !bSlides) ? FVector::ZeroVector : FVector(Left / 2, 0, Ahead > 0 ? Ahead : Ahead / 4);
	case EKind::Pig: case EKind::Strider: return FVector(0, 0, 1); // always after the stick
	default: { const double P = FMath::DegreesToRadians((double)Pitch), Way = Ahead > 0 ? 1 : Ahead < 0 ? -0.5 : 0; const FVector V(Left, -FMath::Sin(P) * Way + (Kind == EKind::Ghast && bJump ? 0.5 : 0), FMath::Cos(P) * Way); return Kind == EKind::Ghast ? V * (3.9 * Flies) : V; } // where the rider looks
	}
}
float FMCMountSim::Pace() const
{
	const float Urged = Boosts >= 0 ? 1 + 1.15f * FMath::Sin((float)Boosts / FMath::Max(Boost.Is, 1) * UE_PI) : 1; switch (Kind) { case EKind::Camel: return Walks + (bRiderSprint && !Rests ? 0.1f : 0); case EKind::Pig: return Walks * 0.225f * Urged; case EKind::Strider: return Walks * (bSlow ? 0.35f : 0.55f) * Urged; case EKind::Nautilus: return Walks * (Water.Height > 0 ? 0.0325f : 0.02f); case EKind::Ghast: return Speed; default: return Walks; }
}
void FMCMountSim::Turn(float Ahead, float Yaw, float Pitch)
{
	if (!Unwilling()) { const float Follows = Kind == EKind::Ghast ? 0.08f : Kind == EKind::Nautilus ? 0.5f : 1; YRot = Follows == 1 ? Yaw : YRot + Follows * FMath::FindDeltaAngleDegrees(YRot, Yaw); XRot = Pitch / 2; } PrevYRot = YRot; if (Boosts >= 0 && Boosts++ > Boost.Is) Boosts = -1;
	if (Kind == EKind::Camel && Ahead > 0 && Posed.Is < 0 && GameTime + Posed.Is >= SitsDown) Posed.Is = GameTime; // gets up when it is to go
}
void FMCMountSim::Jump(const FMCPhysWorld& W, const FVector& Want, float Yaw, float Pitch)
{
	if (Kind == EKind::Nautilus) { if (Leap > 0) { Delta += LookOf(Yaw, Pitch) * ((Water.Height > 0 ? 1.2 : 0.5) * Leap * Walks * MCBody::SpeedFactor(W, Pos, Body.Foot, Body.Down)); Rests = NautilusRests; } Leap = 0; return; }
	if (!bOnGround || (Kind != EKind::Horse && Kind != EKind::Camel)) return; const double Up = Jumps * MCBody::JumpFactor(W, Pos, Body.Foot); if (Leap > 0 && Kind == EKind::Camel) { Delta += MCBody::Heading(FVector(0, 1.4285 * Leap * Up, 22.2222 * Leap * Walks * MCBody::SpeedFactor(W, Pos, Body.Foot, Body.Down)), YRot); Rests = CamelRests; } // flat and far
	else if (Leap > 0) { Delta.Y = Up * Leap; if (Want.Z > 0) Delta += MCBody::Heading(FVector(0, 0, 0.4 * Leap), YRot); } Leap = 0;
}
void FMCMountSim::Load(bool bJump) // the longer the key is held the higher, best after half a second
{
	FiredJump = -1; const bool bWas = bHeld; bHeld = bJump; if (!Jumpable() || Rests) { Loaded = 0; return; } if (Loads < 0 && ++Loads == 0) Loaded = 0;
	if (bWas && !bJump) { FiredJump = FMath::FloorToInt32(Loaded * 100); Loads = -10; if (Kind == EKind::Camel && !bOnGround) return; Leap = FiredJump >= 90 ? 1 : 0.4f + 0.4f * FiredJump / 90; if (Kind == EKind::Horse) { bSlides = true; Rears = 20; Flags.Is = (Flags.Is | 32) & ~16; } }
	else if (bJump && !bWas) { Loads = 0; Loaded = 0; } else if (bWas) { ++Loads; Loaded = Loads < 10 ? Loads * 0.1f : 0.8f + 0.2f / (Loads - 9); }
}

void FMCMountSim::Travel(const FMCPhysWorld& W, FVector Want)
{
	if (bOnGround && Unwilling()) { Delta.X = Delta.Z = 0; Want = FVector::ZeroVector; } auto Push = [&](float Strength) { Delta += MCBody::Shove(Want, Strength, YRot); };
	if (Kind == EKind::Ghast) { Push(Flies * 5 / 3); Go(W); Delta *= Lava.Height > 0 ? 0.5 : Water.Height > 0 ? 0.8 : 0.91; return; } if (Kind == EKind::Nautilus && Water.Height > 0) { Push(Speed); Go(W); Delta *= 0.9; return; }
	if ((Water.bPresent || Lava.bPresent) && !(Kind == EKind::Strider && MCBody::At(W, MCBody::Cell(Pos)).Fluid == 2)) { Swim(W, Want); return; }
	const FIntVector Under = Body.Foot.Below(W, Pos, Body.Down); const float Rub = bOnGround ? MCBody::At(W, Under).Friction : 1; Push(bOnGround ? MCBody::Grip(Speed, Rub) : Speed * 0.1f); if (Climbs(W)) { constexpr double Slow = 0.15; Delta = FVector(FMath::Clamp(Delta.X, -Slow, Slow), FMath::Max(Delta.Y, -Slow), FMath::Clamp(Delta.Z, -Slow, Slow)); }
	Go(W); if (Body.bSide && Climbs(W)) Delta.Y = 0.2; const double Fall = W.IsChunkLoaded(Under.X >> 4, Under.Z >> 4) ? Delta.Y - Gravity : Pos.Y > W.MinY ? -0.1 : 0; const float Air = 0.91f * Rub; Delta = FVector(Delta.X * Air, Fall * 0.98f, Delta.Z * Air); // where nothing is loaded it only sinks
}
void FMCMountSim::Swim(const FMCPhysWorld& W, const FVector& Want)
{
	const bool bFalls = Delta.Y <= 0; const double Was = Pos.Y; Delta += MCBody::Shove(Want, 0.02f, YRot); Go(W); if (Water.bPresent) { if (Body.bSide && Climbs(W)) Delta.Y = 0.2; Delta = FVector(Delta.X * 0.8f, MCBody::Sink(Delta.Y * 0.8f, Gravity, bFalls), Delta.Z * 0.8f); }
	else { Delta = Lava.Height > 0.4 ? Delta * 0.5 : FVector(Delta.X * 0.5, MCBody::Sink(Delta.Y * 0.8f, Gravity, bFalls), Delta.Z * 0.5); Delta.Y -= Gravity / 4; }
	FMCVisitor Who; Who.Feet = Pos.Y; if (Body.bSide && MCBody::ClimbsOut(W, MCBody::Stand(Pos, Body.Size), Delta, Pos.Y - Was, Who)) Delta.Y = 0.3f; if ((Kind == EKind::Horse || Kind == EKind::Camel) && Water.Height > 0.4) Delta.Y += 0.04f; // keeps its head up
}
