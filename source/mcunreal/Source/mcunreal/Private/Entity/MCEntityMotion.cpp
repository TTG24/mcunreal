#include "Entity/MCEntityMotion.h"
#include "Player/MCActions.h"

void MCMotion_UpdateFluids(const FMCPhysWorld& World, const FVector& Pos, float Width, float Height, FMCMotionFluid& Water, FMCMotionFluid& Lava, float EyeHeight) { MCBody::Soak(World, MCBody::Stand(Pos, FVector2f(Width, Height)).ExpandBy(-0.001), Pos, Pos.Y + EyeHeight, false, Water, Lava); }
void MCMotion_Move(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, FVector2f Size)
{
	M.Mover.Size = Size; M.Mover.Gravity = M.Gravity; M.Mover.bStands = E.bOnGround; const FVector Way = E.Delta, Went = M.Mover.Try(World, E.Pos, Way); if (!Went.IsZero()) E.MoveOnPath(Went); M.Mover.Settle(World, E.Pos, E.Delta, Way, Went); if (Way.Y != 0) E.bOnGround = M.Mover.bStands; M.bHorizontalCollision = M.Mover.bSide; // not falling: it still stands where the server says
}

namespace
{
struct FThing { FMCEntityRecord& E; FMCEntityMotion& M; const FMCPhysWorld& W; FVector2f Size; FMCMotionFluid Water, Lava; const FVector* Eye; float Friction() const { return E.bOnGround ? MCBody::At(W, M.Mover.Foot.Below(W, E.Pos, 0.999999f)).Friction : 1; } void Go() const { MCMotion_Move(E, M, W, Size); } };
void Item(const FThing& T)
{
	FVector& V = T.E.Delta; auto Drift = [&V](double Slow) { V.X *= Slow; V.Z *= Slow; if (V.Y < 0.06) V.Y += 5e-4; }; if (T.Water.Height > 0.1) Drift(0.99); else if (T.Lava.Height > 0.1) Drift(0.95); else V.Y -= T.M.Gravity; // rises slowly to the surface
	if (T.E.bOnGround && V.X * V.X + V.Z * V.Z <= 1e-5 && (T.M.TickCount + T.E.Eid) % 4) return; T.Go(); const float Air = 0.98f, Ground = Air * T.Friction(); V *= FVector(Ground, Air, Ground); if (T.E.bOnGround && V.Y < 0) V.Y *= -0.5; // at rest it looks only now and then whether its ground is still there
}
void Drop(const FThing& T, bool bRolls) { FVector& V = T.E.Delta; V.Y -= T.M.Gravity; T.Go(); V *= 0.98; if (bRolls && T.E.bOnGround) V *= FVector(0.7, -0.5, 0.7); }
void Strider(const FThing& T) // stands on lava
{
	FVector& V = T.E.Delta; if (!T.E.IsInterpolating()) V *= 0.98; for (int32 A = 0; A < 3; ++A) if (FMath::Abs(V[A]) < 0.003) V[A] = 0; if (!T.Lava.bPresent) return; const FIntVector B = MCBody::Cell(T.E.Pos); if (T.E.Pos.Y > B.Y + 0.5 - 1e-5 && MCBody::At(T.W, B + FIntVector(0, 1, 0)).Fluid != 2) T.E.bOnGround = true; else V = V * 0.5 + FVector(0, 0.05, 0);
}
void Experience(const FThing& T) // flies to a player close by
{
	FVector& V = T.E.Delta; if (T.M.bFirstTick) { T.M.bFirstTick = false; return; } auto Off = [&T] { return (T.E.RandStream.FRand() - T.E.RandStream.FRand()) * 0.2; }; FMCVisitor Who; Who.Feet = T.E.Pos.Y;
	if (T.Water.bEyesInside) V = FVector(V.X * 0.99, FMath::Min(V.Y + 5e-4, 0.06), V.Z * 0.99); else if (MCBody::Free(T.W, MCBody::Stand(T.E.Pos, T.Size), Who)) V.Y -= T.M.Gravity; if (MCBody::At(T.W, MCBody::Cell(T.E.Pos)).Fluid == 2) V = FVector(Off(), 0.2, Off());
	if (T.Eye) if (const FVector Way = *T.Eye - FVector(0, 0.81, 0) - T.E.Pos; FVector::DistSquared(T.E.Pos, *T.Eye - FVector(0, 1.62, 0)) <= 64) V += Way.GetSafeNormal() * (0.1 * FMath::Square(1 - Way.Size() / 8)); const double Fell = V.Y; T.Go(); V *= 0.98 * T.Friction(); if (T.M.Mover.bLanded && Fell < -T.M.Gravity) V.Y = -0.4 * Fell; // hops when it lands
}
enum class EKind : uint8 { None, Item, Tnt, Block, Strider, Orb };
EKind KindOf(const FString& T) { return T == TEXT("item") ? EKind::Item : T == TEXT("tnt") ? EKind::Tnt : T == TEXT("falling_block") ? EKind::Block : T == TEXT("strider") ? EKind::Strider : T == TEXT("experience_orb") ? EKind::Orb : EKind::None; }
}

bool MCEntityMotion_Handles(const FString& Type) { return KindOf(Type) != EKind::None; }
void MCEntityMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, TFunctionRef<double()>, TFunctionRef<double()>, const FVector* PlayerEye)
{
	const EKind Kind = KindOf(E.TypeName); if (Kind == EKind::None) return; ++M.TickCount; M.Gravity = Kind == EKind::Orb ? 0.03 : 0.04; M.Mover.Down = Kind == EKind::Item || Kind == EKind::Orb ? 0.999999f : 0.500001f; FThing T{ E, M, World, FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + E.TypeName) }; T.Eye = PlayerEye; MCMotion_UpdateFluids(World, E.Pos, T.Size.X, T.Size.Y, T.Water, T.Lava);
	switch (Kind) { case EKind::Item: Item(T); break; case EKind::Tnt: Drop(T, true); break; case EKind::Block: Drop(T, false); break; case EKind::Strider: Strider(T); break; default: Experience(T); break; }
}
