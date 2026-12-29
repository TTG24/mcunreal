#include "Entity/MCProjectileMotion.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityPick.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Sound/MCSoundLoops.h"

namespace
{
enum class EWay : uint8 { Arrow, Thrown, Driven, Rocket, Glide, Spit, Bullet, Still };
struct FFlight { EWay Way; double Fall = 0; float Air = 0.99f, Wet = 0.8f; }; // speed gained downwards a tick, share of the speed that stays in air and in water
const FFlight* FlightOf(const FString& Type)
{
	static const TMap<FString, FFlight> All = { { TEXT("arrow"), { EWay::Arrow, 0.05, 0.99f, 0.6f } }, { TEXT("spectral_arrow"), { EWay::Arrow, 0.05, 0.99f, 0.6f } }, { TEXT("trident"), { EWay::Arrow, 0.05, 0.99f, 0.99f } }, { TEXT("snowball"), { EWay::Thrown, 0.03 } }, { TEXT("ice_ball"), { EWay::Thrown, 0.03 } }, { TEXT("egg"), { EWay::Thrown, 0.03 } }, { TEXT("ender_pearl"), { EWay::Thrown, 0.03 } },
		{ TEXT("potion"), { EWay::Thrown, 0.05 } }, { TEXT("splash_potion"), { EWay::Thrown, 0.05 } }, { TEXT("lingering_potion"), { EWay::Thrown, 0.05 } }, { TEXT("experience_bottle"), { EWay::Thrown, 0.07 } }, { TEXT("fireball"), { EWay::Driven, 0, 0.95f } }, { TEXT("small_fireball"), { EWay::Driven, 0, 0.95f } }, { TEXT("wither_skull"), { EWay::Driven, 0, 0.95f } }, { TEXT("dragon_fireball"), { EWay::Driven, 0, 0.95f } },
		{ TEXT("wind_charge"), { EWay::Driven, 0, 1, 1 } }, { TEXT("breeze_wind_charge"), { EWay::Driven, 0, 1, 1 } }, { TEXT("firework_rocket"), { EWay::Rocket } }, { TEXT("eye_of_ender"), { EWay::Glide } }, { TEXT("llama_spit"), { EWay::Spit, 0.06 } }, { TEXT("shulker_bullet"), { EWay::Bullet } }, { TEXT("evoker_fangs"), { EWay::Still } } };
	return All.Find(Type);
}

struct FPast { int32 Stuck = 0; bool bSpent = false, bFree = false, bHit = false; }; // ticks in the ground, a trident that has struck, away from whoever shot it, met something
TMap<int32, FPast> Past;

struct FShot // one projectile in one tick
{
	FMCEntityRecord& E; FMCEntityMotion& M; const FMCPhysWorld& World; FPast& Was; const FFlight& How; bool bWet;

	int32 Int(int32 Key) const { const FMCMetaValue* V = E.Metadata.Find(Key); return V ? V->IntVal : 0; }
	void Set(int32 Key, int32 V) const { E.Metadata.FindOrAdd(Key).IntVal = V; }
	void Go(const FVector& To) const { if (!E.IsInterpolating()) E.Pos = To; } // while the server moves it, only the server does
	double Fall() const { return Int(MCKey::Entity::DATA_NO_GRAVITY) ? 0 : How.Fall; }
	void Point(const FVector& V, float Speed, bool bNoseFirst = true) const // turns towards where it flies; the driven ones are modelled the other way round
	{
		const double Yaw = bNoseFirst ? FMath::Atan2(V.X, V.Z) : FMath::Atan2(V.Z, V.X) + UE_DOUBLE_HALF_PI, Up = FMath::Atan2(V.Y, FVector2D(V.X, V.Z).Size()), Pitch = bNoseFirst ? Up : -Up; auto Turn = [Speed](float From, double To) { const float Aim = (float)FMath::RadiansToDegrees(To); return Aim - (1 - Speed) * FMath::FindDeltaAngleDegrees(From, Aim); }; E.Yaw = Turn(E.Yaw, Yaw); E.Pitch = Turn(E.Pitch, Pitch);
	}
	bool Meet(const FVector& To, FVector& At, bool& bBlock) const // the first block or creature on the way
	{
		const FMCOutlineHit B = MCPhys_ClipOutline(World, E.Pos, To, 2); At = B.bHit ? B.Location : To; bBlock = B.bHit; if (const UMCConnection* C = MCSound_Connection(); C && Int(MCKey::AbstractArrow::PIERCE_LEVEL) * (How.Way == EWay::Arrow) == 0) { MCEntityPick::FHit H; if (MCEntityPick::Projectile(C->EntityStore, E, M.TickCount, E.Pos, At, Was.bFree, H)) { At = H.Loc; bBlock = false; return true; } } return B.bHit;
	}
	template <typename F> bool Around(F&& Each) const // every block its body touches, until Each says true
	{
		const FVector2f Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + E.TypeName); const FVector Lo = E.Pos - FVector(Size.X / 2, 0, Size.X / 2), Hi = E.Pos + FVector(Size.X / 2, Size.Y, Size.X / 2); const FIntVector A(FMath::FloorToInt32(Lo.X), FMath::FloorToInt32(Lo.Y), FMath::FloorToInt32(Lo.Z)), B(FMath::FloorToInt32(Hi.X), FMath::FloorToInt32(Hi.Y), FMath::FloorToInt32(Hi.Z));
		for (int32 X = A.X; X <= B.X; ++X) for (int32 Y = A.Y; Y <= B.Y; ++Y) for (int32 Z = A.Z; Z <= B.Z; ++Z) if (Each(FIntVector(X, Y, Z), State(X, Y, Z))) return true; return false;
	}
	const FMCPhysState& State(int32 X, int32 Y, int32 Z) const { return FMCPhysicsData::Get().State(World.GetState(X, Y, Z)); }
	bool InsideBlock() const
	{
		const FIntVector C(FMath::FloorToInt32(E.Pos.X), FMath::FloorToInt32(E.Pos.Y), FMath::FloorToInt32(E.Pos.Z)); const FMCVoxelShape& V = FMCPhysicsData::Get().Shape(State(C.X, C.Y, C.Z).Collision); if (V.IsEmpty()) return false; const FVector In = E.Pos - FVector(C); int32 At[3]; for (int32 A = 0; A < 3; ++A) At[A] = Algo::UpperBound(V.C[A], In[A]) - 1; return V.IsFull(At[0], At[1], At[2]);
	}
};

void Stick(const FShot& S) { S.E.Delta = FVector::ZeroVector; S.Set(MCKey::AbstractArrow::IN_GROUND, 1); }
void Arrow(const FShot& S, const FVector* Home)
{
	constexpr int32 Ghost = 2; const int32 Flags = S.Int(MCKey::AbstractArrow::ID_FLAGS); bool bGhost = (Flags & Ghost) != 0; if (S.E.TypeName == TEXT("trident")) // a loyal trident that has struck comes back through everything
	{
		S.Was.bSpent |= S.Was.Stuck > 4; const int32 Loyal = S.Int(MCKey::ThrownTrident::ID_LOYALTY); if (Loyal > 0 && Home && (bGhost || S.Was.bSpent)) { bGhost = true; S.Set(MCKey::AbstractArrow::ID_FLAGS, Flags | Ghost); const FVector Way = *Home - S.E.Pos; S.Go(S.E.Pos + FVector(0, Way.Y * 0.015 * Loyal, 0)); S.E.Delta = S.E.Delta * 0.95 + Way.GetSafeNormal() * (0.05 * Loyal); }
	}
	if (!bGhost) { if (S.InsideBlock()) Stick(S); if (S.Int(MCKey::AbstractArrow::IN_GROUND)) { ++S.Was.Stuck; return; } } S.Was.Stuck = 0;
	const FVector V = S.E.Delta; S.Point(bGhost ? FVector(-V.X, V.Y, -V.Z) : V, 0.2f); FVector At = S.E.Pos + V; bool bBlock = false; if (!bGhost && S.Meet(At, At, bBlock) && !bBlock) S.Was.bHit = true;
	if (bBlock) { S.Go(At - FVector(FMath::Sign(V.X), FMath::Sign(V.Y), FMath::Sign(V.Z)) * 0.05); Stick(S); S.Set(MCKey::AbstractArrow::ID_FLAGS, S.Int(MCKey::AbstractArrow::ID_FLAGS) & ~1); S.Set(MCKey::AbstractArrow::PIERCE_LEVEL, 0); return; }
	S.Go(At); S.E.Delta = V * (S.bWet ? S.How.Wet : S.How.Air) - FVector(0, bGhost ? 0 : S.Fall(), 0);
}
void Thrown(const FShot& S)
{
	if (S.M.bFirstTick) S.Around([&](const FIntVector& B, const FMCPhysState& P) { if (P.Special == MCSP_BUBBLE_DOWN) S.E.Delta.Y -= 0.03; else if (P.Special == MCSP_BUBBLE_UP) { const FMCPhysState& Over = S.State(B.X, B.Y + 1, B.Z); S.E.Delta.Y += Over.Fluid || !FMCPhysicsData::Get().Shape(Over.Collision).IsEmpty() ? 0.06 : 0.1; } return false; }); // thrown inside a column of bubbles
	S.E.Delta = (S.E.Delta - FVector(0, S.Fall(), 0)) * (S.bWet ? S.How.Wet : S.How.Air); FVector At; bool bBlock; S.Was.bHit = S.Meet(S.E.Pos + S.E.Delta, At, bBlock); S.Go(At); S.Point(S.E.Delta, 0.2f);
}
void Driven(const FShot& S) // fireballs and wind push themselves on
{
	const bool bWind = S.How.Air == 1, bHeavy = S.E.TypeName == TEXT("wither_skull") && S.Int(MCKey::WitherSkull::DATA_DANGEROUS); const double Push = bWind && S.E.AccelerationPower == 0.1 ? 0 : S.E.AccelerationPower; // 0.1 is what they start with; wind does not speed up unless the server says so
	S.E.Delta = (S.E.Delta + S.E.Delta.GetSafeNormal() * Push) * (S.bWet ? S.How.Wet : bHeavy ? 0.73f : S.How.Air); FVector At; bool bBlock; S.Meet(S.E.Pos + S.E.Delta, At, bBlock); if (!S.E.Delta.IsZero()) S.Point(S.E.Delta, 0.2f, false); S.Go(At);
}
void Rocket(const FShot& S)
{
	if (!S.Int(MCKey::FireworkRocketEntity::DATA_SHOT_AT_ANGLE)) { const double Faster = S.M.bHorizontalCollision ? 1 : 1.15; S.E.Delta = S.E.Delta * FVector(Faster, 1, Faster) + FVector(0, 0.04, 0); } // straight up, faster and faster
	const FVector V = S.E.Delta; MCMotion_Move(S.E, S.M, S.World, FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + S.E.TypeName)); S.E.Delta = V; S.Point(V, 0.2f);
}
void Spit(const FShot& S)
{
	const FVector V = S.E.Delta; S.Point(V, 0.2f); if (S.bWet || !S.Around([](const FIntVector&, const FMCPhysState& P) { return P.Has(MCPHYS_AIR); })) return; S.Go(S.E.Pos + V); S.E.Delta = V * S.How.Air - FVector(0, S.Fall(), 0); // only through air
}
}

bool MCProjectileMotion_Handles(const FString& Type) { return FlightOf(Type) != nullptr; }
void MCProjectileMotion_Forget(int32 Eid) { Past.Remove(Eid); }
bool MCProjectileMotion_Hit(int32 Eid) { const FPast* P = Past.Find(Eid); return P && P->bHit; }
void MCProjectileMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, TFunctionRef<double()>, TFunctionRef<double()>, const FVector* PlayerEye)
{
	const FFlight* How = FlightOf(E.TypeName); if (!How) return; ++M.TickCount; FPast& Was = Past.FindOrAdd(E.Eid); Was.bHit = false; const FVector2f Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + E.TypeName); FMCMotionFluid Water, Lava; MCMotion_UpdateFluids(World, E.Pos, Size.X, Size.Y, Water, Lava);
	const FShot S{ E, M, World, Was, *How, Water.bPresent && Water.Height > 0 && (!M.bFirstTick || How->Way == EWay::Spit) }; M.Gravity = S.Fall();
	switch (How->Way) { case EWay::Arrow: Arrow(S, PlayerEye); break; case EWay::Thrown: Thrown(S); break; case EWay::Driven: Driven(S); break; case EWay::Rocket: Rocket(S); break; case EWay::Spit: Spit(S); break; case EWay::Glide: S.Go(E.Pos + E.Delta); break; case EWay::Bullet: S.Go(E.Pos + E.Delta); if (!E.Delta.IsZero()) S.Point(E.Delta, 0.5f, false); break; default: break; }
	M.bFirstTick = false;
}
