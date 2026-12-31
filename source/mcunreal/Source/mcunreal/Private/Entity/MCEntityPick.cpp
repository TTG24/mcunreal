#include "Entity/MCEntityPick.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCPhysics.h"

namespace
{
using FRecord = FMCEntityRecord; using FStore = FMCEntityStore; constexpr double Largest = 32; // nothing reaches further from its place
struct FThing { const FRecord& E; const FString& Type; int32 Eid; FVector At; FBox3d Box; }; // something that can be met
const FVector2f PartSize[MCEntityPick::DragonParts] = { { 1, 1 }, { 3, 3 }, { 5, 3 }, { 2, 2 }, { 2, 2 }, { 2, 2 }, { 4, 2 }, { 4, 2 } };
struct FDragon { FVector2D Was[64]; int32 Now = -1; bool bThere = false; FVector Parts[MCEntityPick::DragonParts]; const FVector2D& Past(int32 Ticks) const { return Was[(Now - Ticks) & 63]; } }; TMap<int32, FDragon> Dragons; // Was: height and direction, tick by tick

FString Short(const FRecord& E) { FString T = E.TypeName; T.RemoveFromStart(TEXT("minecraft:")); return T; }
FBox3d BoxOf(const FRecord& E, const FString& Type) { FBox3d B; if (!MCEntity_WorldBox(E, B.Min, B.Max)) MCEntityPick::PartBox(E.GetRenderPos(), MCEntity_Box(E, Type), B.Min, B.Max); B.IsValid = 1; return B; }
int32 Lowest(const FStore& Store, const FRecord& E) { const FRecord* R = &E; for (int32 Up = 0; Up < 16; ++Up) { const FRecord* On = R->Vehicle ? Store.Find(R->Vehicle) : nullptr; if (!On) break; R = On; } return R->Eid; } // what is under everything it rides on
bool WithPlayer(const FStore& Store, const FRecord& E) { return Store.PlayerRideChain.Num() && Store.PlayerRideChain.Contains(Lowest(Store, E)); }
struct FWay // a straight way; how much of it is done when it enters a box, 2 if never. It has to begin outside
{
	FVector From, By; double Into(const FBox3d& B) const { double In = 0, Out = 1; bool bEnters = false; for (int32 A = 0; A < 3; ++A) { if (FMath::Abs(By[A]) < 1e-7) { if (From[A] <= B.Min[A] || From[A] >= B.Max[A]) return 2; continue; } double T0 = (B.Min[A] - From[A]) / By[A], T1 = (B.Max[A] - From[A]) / By[A]; if (T0 > T1) Swap(T0, T1); if (T0 > In) { In = T0; bEnters = true; } Out = FMath::Min(Out, T1); if (In > Out) return 2; } return bEnters && In < 1 ? In : 2; } FVector At(double T) const { return From + By * T; }
};
template<typename F> void Each(const FStore& Store, const FBox3d& Where, F Do) // everything that can be hit and touches Where
{
	const FBox3d Near = Where.ExpandBy(Largest); for (const auto& Pair : Store.Entities)
	{
		const FRecord& E = Pair.Value; const FVector P = E.GetRenderPos(); if (!Near.IsInside(P)) continue; const FString Type = Short(E); if (Type == TEXT("ender_dragon")) { if (const FVector* Part = MCEntityPick::DragonAt(E.Eid)) for (int32 I = 0; I < MCEntityPick::DragonParts; ++I) { FBox3d B; MCEntityPick::PartBox(Part[I], PartSize[I], B.Min, B.Max); B.IsValid = 1; if (B.Intersect(Where)) Do(FThing{ E, Type, E.Eid + 1 + I, Part[I], B }); } continue; }
		if (MCEntity_IsPickable(E, Type)) if (const FBox3d B = BoxOf(E, Type); B.Intersect(Where)) Do(FThing{ E, Type, E.Eid, P, B });
	}
}
FBox3d Along(const FVector& A, const FVector& B, const FVector& More) { return FBox3d(A.ComponentMin(B) - More, A.ComponentMax(B) + More); }
}

bool MCEntityPick::Look(const FMCEntityStore& Store, const FVector& From, const FVector& Dir, double Far, FHit& Out)
{
	const FWay Way{ From, Dir * Far }; double Best = 1; bool bAny = false; Each(Store, Along(From, Way.At(1), FVector(2, 3, 2)), [&](const FThing& T) // Best 0: the eye is inside of the last one, and whatever comes next is taken instead
	{
		const FBox3d B = T.Box.ExpandBy(MCEntity_PickRadius(T.Type)); double In = Way.Into(B); if (B.IsInsideOrOn(From)) { if (T.Type == TEXT("sulfur_cube") && !T.E.Equip[6].IsEmpty()) return; In = Best = 0; }
		else if (In > 1 || (Best > 0 && In >= Best)) return; else if (!WithPlayer(Store, T.E)) Best = In; else if (Best > 0) return; // not what the player rides, nor who else rides it
		Out = { T.Eid, T.E.Eid, Way.At(In), T.At, FMath::Square(In * Far) }; bAny = true;
	});
	return bAny;
}
bool MCEntityPick::Projectile(const FMCEntityStore& Store, const FMCEntityRecord& Source, int32 Age, const FVector& From, const FVector& To, bool& bLeftOwner, FHit& Out)
{
	const FString Type = Short(Source); const FBox3d Start = BoxOf(Source, Type), Path = (Start + Start.ShiftBy(To - From)).ExpandBy(1), Me = GMCPlayer.Bounds(); const FRecord* Owner = Source.ObjectData > 0 ? Store.Find(Source.ObjectData) : nullptr; const bool bMine = Source.ObjectData > 0 && Source.ObjectData == Store.PlayerEid; const int32 Under = Owner ? Lowest(Store, *Owner) : -1;
	const auto WithOwner = [&](const FRecord& E) { return Owner ? Lowest(Store, E) == Under : bMine && WithPlayer(Store, E); }; if (!bLeftOwner) { bLeftOwner = !(bMine && Me.Intersect(Path)); if (bLeftOwner && (Owner || bMine)) for (const auto& Pair : Store.Entities) if (Path.ExpandBy(Largest).IsInside(Pair.Value.GetRenderPos()) && WithOwner(Pair.Value) && BoxOf(Pair.Value, Short(Pair.Value)).Intersect(Path)) { bLeftOwner = false; break; } }
	const FWay Way{ From, To - From }; const double Wider = FMath::Clamp((Age - 2) / 20.0, 0.0, 0.3); const bool bWind = Type.EndsWith(TEXT("wind_charge")); double Best = 2; const auto Try = [&](int32 Eid, int32 Record, const FVector& At, const FBox3d& Box) { if (const double In = Way.Into(Box.ExpandBy(Wider)); In < Best) { Best = In; Out = { Eid, Record, Way.At(In), At, (Way.By * In).SizeSquared() }; } }; // it has to be aimed better at first
	Each(Store, Path, [&](const FThing& T)
	{
		if (T.E.Eid == Source.Eid || T.Type == TEXT("interaction") || (T.E.IsLiving() && T.E.Health() <= 0) || (bWind && (T.Type == TEXT("end_crystal") || T.Type.EndsWith(TEXT("wind_charge")))) || (!bLeftOwner && WithOwner(T.E))) return; Try(T.Eid, T.E.Eid, T.At, T.Box);
	});
	const bool bSpares = !bLeftOwner && (bMine || (Owner && Store.PlayerRideChain.Contains(Under))); if (!GMCPlayer.bDead && !GMCPlayer.bSpectator && !bSpares && Me.Intersect(Path)) Try(Store.PlayerEid, Store.PlayerEid, GMCPlayer.Pos, Me); return Best < 2;
}

// ---- dragons ----

void MCEntityPick::PartBox(const FVector& At, const FVector2f& Size, FVector& Lo, FVector& Hi) { const double Half = Size.X / 2; Lo = At - FVector(Half, 0, Half); Hi = At + FVector(Half, Size.Y, Half); }
const FVector* MCEntityPick::DragonAt(int32 Eid, FVector2f* Sizes) { if (Sizes) for (int32 I = 0; I < DragonParts; ++I) Sizes[I] = PartSize[I]; const FDragon* D = Dragons.Find(Eid); return D && D->bThere ? D->Parts : nullptr; }
void MCEntityPick::DragonForget(int32 Eid) { Dragons.Remove(Eid); }
void MCEntityPick::DragonTick(const FMCEntityRecord& E, bool bSits)
{
	FDragon& D = Dragons.FindOrAdd(E.Eid); if (E.IsLiving() && E.Health() <= 0) return; const FVector P = E.GetRenderPos(); if (const FMCMetaValue* Flags = E.Metadata.Find(MCKey::Mob::DATA_MOB_FLAGS_ID); Flags && Flags->IntVal & 1) { if (!D.bThere) for (FVector& At : D.Parts) At = P; return; } // it does not move by itself
	const FVector2D Is(P.Y, FMath::UnwindDegrees(E.GetRenderYaw())); if (D.Now < 0) for (FVector2D& W : D.Was) W = Is; D.Now = (D.Now + 1) & 63; D.Was[D.Now] = Is;
	const FVector2D Mid = D.Past(5); const double Slope = FMath::DegreesToRadians((Mid.X - D.Past(10).X) * 10), Level = FMath::Cos(Slope), Climb = FMath::Sin(Slope), Neck = bSits ? -1 : Mid.X - Is.X; const auto Ahead = [](double Yaw) { const double A = FMath::DegreesToRadians(Yaw); return FVector(FMath::Sin(A), 0, -FMath::Cos(A)); }; // the head is on the side the model looks to
	const FVector Way = Ahead(Is.Y), Side(-Way.Z, 0, Way.X); const auto Put = [&](int32 Part, const FVector& Off) { D.Parts[Part] = P + Off; }; Put(2, Way / 2); for (const int32 I : { 0, 1 }) { const double Far = 6.5 - I; Put(I, Way * (Far * Level) + FVector(0, Neck + Far * Climb, 0)); Put(6 + I, Side * (I ? -4.5 : 4.5) + FVector(0, 2, 0)); }
	for (int32 I = 0; I < 3; ++I) { const FVector2D Then = D.Past(12 + I * 2); const double Far = 2 + I * 2; Put(3 + I, (Way * 1.5 + Ahead(Is.Y + FMath::UnwindDegrees(Then.Y - Mid.Y)) * Far) * -Level + FVector(0, Then.X - Mid.X + 1.5 - (Far + 1.5) * Climb, 0)); } D.bThere = true; // the tail goes where the body was
}
