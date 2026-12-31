// The server says where things are only now and then: between that they glide.
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "MCUnreal.h"

bool GMCMinecartImprovements = false; // the experiment: carts get the exact path along the rails
namespace
{
using FRec = FMCEntityRecord; float Turned(float From, float To, float By) { return From + FMath::UnwindDegrees(To - From) * By; }
FMCEntityStep Between(const FMCEntityStep& A, const FMCEntityStep& B, float By) { FMCEntityStep S; S.Pos = FMath::Lerp(A.Pos, B.Pos, By); S.Move = FMath::Lerp(A.Move, B.Move, By); S.Yaw = Turned(A.Yaw, B.Yaw, By); S.Pitch = Turned(A.Pitch, B.Pitch, By); return S; }
FMCEntityStep Stand(const FVector& Pos, float Yaw, float Pitch, float Weight = 0) { FMCEntityStep S; S.Pos = Pos; S.Yaw = Yaw; S.Pitch = Pitch; S.Weight = Weight; return S; }
struct FManner { bool bStraight = false; int32 Every = 3, Ticks = 0; }; // bStraight: always begins anew from where it is; Every: how often the server tells; Ticks: how long one way takes, 0: it jumps
FManner MannerOf(const FRec& E)
{
	FString T = E.TypeName; T.RemoveFromStart(TEXT("minecraft:")); FManner M; const bool bShown = T.EndsWith(TEXT("_display")), bPlayer = T == TEXT("player"); M.bStraight = bShown || E.Is(FRec::Boat) || (E.Is(FRec::Cart) && !GMCMinecartImprovements) || T == TEXT("experience_orb") || T == TEXT("fishing_bobber"); if (bPlayer || T == TEXT("mannequin") || T == TEXT("allay")) M.Every = 2;
	const FMCMetaValue* Own = bShown ? E.Metadata.Find(MCKey::Display::DATA_POS_ROT_INTERPOLATION_DURATION_ID) : nullptr; M.Ticks = bShown ? (Own ? Own->IntVal : 0) : M.bStraight || bPlayer ? 3 : E.IsLiving() && T != TEXT("shulker") ? M.Every : 0; return M;
}
void Glide(FRec& E) // one tick further along its way; every piece of it takes its share of the time
{
	FMCWay& G = E.Glide; float Go = G.Weight / G.Ticks; G.Weight -= Go; --G.Ticks; int32 Done = 0; for (; Done < G.Way.Num() && Go >= G.Way[Done].Weight; ++Done) { G.At = G.Way[Done]; Go -= G.At.Weight; }
	if (Done < G.Way.Num()) { FMCEntityStep& S = G.Way[Done]; const float By = Go / S.Weight, Tilt = FMath::Lerp(G.At.Pitch, S.Pitch, By); G.At = Between(G.At, S, By); G.At.Pitch = Tilt; S.Weight -= Go; } G.Way.RemoveAt(0, Done, EAllowShrinking::No); if (!G.Way.Num()) G.Stop(); E.Pos = G.At.Pos; E.Yaw = G.At.Yaw; E.Pitch = G.At.Pitch;
}
void Calm(FRec& E) // what pushes a creature gets weaker, and what is too little is nothing
{
	constexpr double Little = 0.003; FVector& V = E.Delta; if (!E.Glide.Goes()) V *= 0.98; const bool bPlayer = E.Is(FRec::Player), bStands = bPlayer && FVector2D(V.X, V.Z).SizeSquared() < Little * Little; for (int32 A = 0; A < 3; ++A) if (A == 1 || !bPlayer ? FMath::Abs(V[A]) < Little : bStands) V[A] = 0;
}
constexpr int32 CartTicks = 3; // the server tells the path of a cart for so many ticks at once
bool Along(const FMCCartWay& C, float Partial, FMCEntityStep& Out) // where on its way a cart is; false: it has none
{
	if (!C.Now.Num()) return false; double Go = C.Weight * (CartTicks - C.Left + Partial) / CartTicks; int32 I = 0; for (; I < C.Now.Num() - 1 && Go > C.Now[I].Weight; ++I) Go -= FMath::Max(C.Now[I].Weight, 0.0f); const FMCEntityStep& To = C.Now[I]; Out = Between(I ? C.Now[I - 1] : C.From, To, To.Weight > 0 ? (float)FMath::Min(Go / To.Weight, 1.0) : 1); return true;
}
void Roll(FRec& E, FMCCartWay& C)
{
	if (--C.Left <= 0) { C.From = Stand(E.Pos, E.Yaw, E.Pitch); C.From.Move = E.Delta; Swap(C.Now, C.Next); C.Next.Reset(); C.Weight = 0; for (const FMCEntityStep& S : C.Now) C.Weight += S.Weight; if (C.Now.Num()) C.Left = C.Weight > 0 ? CartTicks : 0; } if (FMCEntityStep S; Along(C, 1, S)) { E.Pos = S.Pos; E.Delta = S.Move; E.Yaw = S.Yaw; E.Pitch = S.Pitch; }
}
}

void FMCEntityStore::SnapTo(FRec& E, const FVector& Pos, float Yaw, float Pitch) { E.Glide.Stop(); E.Glide.At = Stand(Pos, Yaw, Pitch); E.Pos = Pos; E.Yaw = Yaw; E.Pitch = Pitch; }
void FMCEntityStore::StartInterpolating(FRec& E, const TArray<FMCEntityStep>& Path, const FVector& End, float Yaw, float Pitch, bool bTurns, bool bSteps, bool bAtOnce)
{
	FMCWay& G = E.Glide; const FManner M = MannerOf(E); const bool bWas = G.Goes(); if (!bTurns) { Yaw = bWas ? G.Goal.Yaw : E.Yaw; Pitch = bWas ? G.Goal.Pitch : E.Pitch; } if (!M.Ticks) return SnapTo(E, End, Yaw, Pitch); const FMCEntityStep Old = G.Goal; const bool bThere = End.Equals(Old.Pos), bLooks = Yaw == Old.Yaw && Pitch == Old.Pitch; if (bWas && bThere && bLooks) return; // it is on its way there
	if (M.bStraight || !bWas) G.At = Stand(E.GetRenderPos(), E.GetRenderYaw(), E.GetRenderPitch()); if (M.bStraight || (bSteps && bAtOnce)) G.Stop(); G.Goal = Stand(End, Yaw, Pitch, (float)(M.bStraight ? M.Ticks : M.Every)); G.Ticks = (float)M.Ticks; if (!bSteps || M.bStraight || bThere) { G.Way.Add(G.Goal); G.Weight += G.Goal.Weight; return; }
	float All = 0, At = 0; for (const FMCEntityStep& S : Path) All += S.Weight; for (const FMCEntityStep& S : Path) { At += S.Weight; const float By = bLooks || All <= 0 ? 1 : At / All; G.Way.Add(Stand(S.Pos, Turned(Old.Yaw, Yaw, By), FMath::Lerp(Old.Pitch, Pitch, By), S.Weight)); } G.Weight += All;
}
void FMCEntityStore::TickInterpolation()
{
	for (auto& Pair : Entities)
	{
		FRec& E = Pair.Value; if (IsEntityFrozen(E)) continue; E.PosO = E.GetRenderPos(); E.YawO = E.GetRenderYaw(); E.PitchO = E.GetRenderPitch(); E.HeadYawO = E.HeadYaw; E.bHasOld = true; if (E.Glide.Goes()) { Glide(E); if (bDebugLog) UE_LOG(LogMCUnreal, Log, TEXT("ENT LERP eid=%d rem=%.0f pos=(%.3f, %.3f, %.3f) yaw=%.1f"), Pair.Key, E.Glide.Ticks, E.Pos.X, E.Pos.Y, E.Pos.Z, E.Yaw); }
		if (E.HeadTicks > 0) E.HeadYaw = Turned(E.HeadYaw, E.HeadGoal, 1.0f / E.HeadTicks--); if (E.IsLiving()) { if (!E.Is(FRec::Strider)) Calm(E); } else if (E.Is(FRec::Boat)) { if (!PlayerRideChain.Contains(E.Eid)) E.Delta = FVector::ZeroVector; } else if (E.Is(FRec::Cart)) { if (GMCMinecartImprovements) Roll(E, Carts.FindOrAdd(E.Eid)); else if (!E.Glide.Goes()) { E.Yaw = FMath::Fmod(E.Yaw, 360.0f); E.Pitch = FMath::Fmod(E.Pitch, 360.0f); } }
	}
}
bool FMCEntityStore::CartAt(const FRec& E, float Partial, FMCEntityStep& Out) const { const FMCCartWay* C = GMCMinecartImprovements && E.Is(FRec::Cart) ? Carts.Find(E.Eid) : nullptr; return C && Along(*C, Partial, Out); }
FVector FMCEntityStore::CartOffset(int32 Eid, float Partial) const { const FRec* V = Find(Eid); FMCEntityStep S; return V && CartAt(*V, Partial, S) ? S.Pos - (V->bHasOld ? FMath::Lerp(V->PosO, V->Pos, Partial) : V->Pos) : FVector::ZeroVector; }
