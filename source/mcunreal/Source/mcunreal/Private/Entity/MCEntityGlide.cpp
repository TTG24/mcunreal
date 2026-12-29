// The server says where things are only now and then: between that they glide.
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "MCUnreal.h"

bool GMCMinecartImprovements = false; // the experiment: carts get the exact path along the rails
namespace
{
float Turned(float From, float To, float By) { return From + FMath::UnwindDegrees(To - From) * By; } bool IsCart(const FMCEntityRecord& E) { return E.TypeName.EndsWith(TEXT("minecart")); }
void Rest(FMCEntityRecord& E) { E.Steps.Reset(); E.RemainingTicks = E.TotalWeight = 0; } void Stand(FMCEntityRecord& E, const FVector& Pos, float Yaw, float Pitch) { E.CurStepPos = Pos; E.CurStepYaw = Yaw; E.CurStepPitch = Pitch; }
struct FManner { bool bStraight = false; int32 Every = 3, Ticks = 0; }; // bStraight: always begins anew from where it is; Every: how often the server tells; Ticks: how long one way takes, 0: it jumps
FManner MannerOf(const FMCEntityRecord& E)
{
	FString T = E.TypeName; T.RemoveFromStart(TEXT("minecraft:")); FManner M; const bool bShown = T.EndsWith(TEXT("_display")), bPlayer = T == TEXT("player"); M.bStraight = bShown || T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")) || (IsCart(E) && !GMCMinecartImprovements) || T == TEXT("experience_orb") || T == TEXT("fishing_bobber"); if (bPlayer || T == TEXT("mannequin") || T == TEXT("allay")) M.Every = 2;
	const FMCMetaValue* Own = bShown ? E.Metadata.Find(MCKey::Display::DATA_POS_ROT_INTERPOLATION_DURATION_ID) : nullptr; M.Ticks = bShown ? (Own ? Own->IntVal : 0) : M.bStraight || bPlayer ? 3 : E.IsLiving() && T != TEXT("shulker") ? M.Every : 0; return M;
}
void Glide(FMCEntityRecord& E) // one tick further along its way; every piece of it takes its share of the time
{
	float Go = E.TotalWeight / E.RemainingTicks; E.TotalWeight -= Go; E.RemainingTicks -= 1; int32 Done = 0; for (FMCEntityStep& S : E.Steps) { if (Go >= S.Weight) { Go -= S.Weight; Stand(E, S.Pos, S.Yaw, S.Pitch); ++Done; continue; } const float By = Go / S.Weight; Stand(E, FMath::Lerp(E.CurStepPos, S.Pos, By), Turned(E.CurStepYaw, S.Yaw, By), FMath::Lerp(E.CurStepPitch, S.Pitch, By)); S.Weight -= Go; break; }
	E.Steps.RemoveAt(0, Done); if (!E.Steps.Num()) Rest(E); E.Pos = E.CurStepPos; E.Yaw = E.CurStepYaw; E.Pitch = E.CurStepPitch;
}
void Calm(FMCEntityRecord& E, bool bGliding) // what pushes a creature gets weaker, and what is too little is nothing
{
	if (!bGliding) E.Delta *= 0.98; auto Drop = [](double& V) { if (FMath::Abs(V) < 0.003) V = 0; }; Drop(E.Delta.Y); if (!E.TypeName.EndsWith(TEXT("player"))) { Drop(E.Delta.X); Drop(E.Delta.Z); } else if (E.Delta.X * E.Delta.X + E.Delta.Z * E.Delta.Z < 9e-6) E.Delta.X = E.Delta.Z = 0;
}
}
void FMCEntityStore::SnapTo(FMCEntityRecord& E, const FVector& Pos, float Yaw, float Pitch) { Rest(E); Stand(E, Pos, Yaw, Pitch); E.Pos = Pos; E.Yaw = Yaw; E.Pitch = Pitch; }
void FMCEntityStore::LerpHeadTo(FMCEntityRecord& E, float Yaw) { E.LerpYHeadRot = Yaw; E.LerpHeadSteps = 3; }
void FMCEntityStore::StartInterpolating(FMCEntityRecord& E, const TArray<FMCEntityStep>& Path, const FVector& End, float Yaw, float Pitch, bool bTurns, bool bSteps, bool bAtOnce, int32 Every, int32 Ticks)
{
	const FManner M = MannerOf(E); const bool bWas = E.IsInterpolating(); if (Every <= 0) Every = M.Every; if (Ticks < 0) Ticks = M.Ticks; if (!bTurns) { Yaw = bWas ? E.TargetYaw : E.Yaw; Pitch = bWas ? E.TargetPitch : E.Pitch; } if (!Ticks) { SnapTo(E, End, Yaw, Pitch); return; } const bool bThere = End.Equals(E.TargetEnd), bLooks = Yaw == E.TargetYaw && Pitch == E.TargetPitch; if (bWas && bThere && bLooks) return; // it is on its way there
	if (M.bStraight || !bWas) Stand(E, E.GetRenderPos(), E.GetRenderYaw(), E.GetRenderPitch()); if (M.bStraight || (bSteps && bAtOnce)) Rest(E); if (M.bStraight) { bSteps = false; Every = Ticks; } auto Add = [&E](const FVector& P, float Y, float X, float Long) { FMCEntityStep& S = E.Steps.AddDefaulted_GetRef(); S.Pos = P; S.Yaw = Y; S.Pitch = X; S.Weight = Long; E.TotalWeight += Long; };
	if (!bSteps || bThere) Add(End, Yaw, Pitch, (float)Every); else { float All = 0, At = 0; for (const FMCEntityStep& S : Path) All += S.Weight; for (const FMCEntityStep& S : Path) { At += S.Weight; const float By = bLooks || All <= 0 ? 1 : At / All; Add(S.Pos, Turned(E.TargetYaw, Yaw, By), FMath::Lerp(E.TargetPitch, Pitch, By), S.Weight); } } E.TargetEnd = End; E.TargetYaw = Yaw; E.TargetPitch = Pitch; E.RemainingTicks = (float)Ticks;
}
void FMCEntityStore::TickInterpolation()
{
	for (auto& Pair : Entities)
	{
		FMCEntityRecord& E = Pair.Value; if (IsEntityFrozen(E)) continue; E.PosO = E.GetRenderPos(); E.YawO = E.GetRenderYaw(); E.PitchO = E.GetRenderPitch(); E.HeadYawO = E.HeadYaw; E.bHasOld = true; if (E.IsInterpolating()) { Glide(E); if (bDebugLog) UE_LOG(LogMCUnreal, Log, TEXT("ENT LERP eid=%d rem=%.0f pos=(%.3f, %.3f, %.3f) yaw=%.1f"), Pair.Key, E.RemainingTicks, E.Pos.X, E.Pos.Y, E.Pos.Z, E.Yaw); }
		if (E.LerpHeadSteps > 0) E.HeadYaw = Turned(E.HeadYaw, (float)E.LerpYHeadRot, 1.0f / E.LerpHeadSteps--); const FString& T = E.TypeName; if (E.IsLiving() && !T.EndsWith(TEXT("strider"))) Calm(E, E.IsInterpolating()); else if ((T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft"))) && !PlayerRideChain.Contains(E.Eid)) E.Delta = FVector::ZeroVector;
		if (!IsCart(E)) continue; if (GMCMinecartImprovements) TickMinecartLerp(E, MinecartLerps.FindOrAdd(E.Eid)); else if (!E.IsInterpolating()) { E.Pitch = FMath::Fmod(E.Pitch, 360.0f); E.Yaw = FMath::Fmod(E.Yaw, 360.0f); }
	}
}

static constexpr int32 CartTicks = 3; // the server tells the path of a cart for so many ticks at once
void FMCEntityStore::TickMinecartLerp(FMCEntityRecord& E, FMCMinecartLerp& L)
{
	if (--L.LerpDelay <= 0) { L.OldLerp.Pos = E.Pos; L.OldLerp.Movement = E.Delta; L.OldLerp.YRot = E.Yaw; L.OldLerp.XRot = E.Pitch; L.CurrentSteps = MoveTemp(L.LerpSteps); L.LerpSteps.Reset(); L.TotalWeight = 0; for (const FMCMinecartStep& S : L.CurrentSteps) L.TotalWeight += S.Weight; if (L.CurrentSteps.Num()) L.LerpDelay = L.TotalWeight > 0 ? CartTicks : 0; } if (FMCMinecartStep Now; CartStepAt(L, 1, Now)) { E.Pos = Now.Pos; E.Delta = Now.Movement; E.Pitch = Now.XRot; E.Yaw = Now.YRot; }
}
bool FMCEntityStore::CartStepAt(const FMCMinecartLerp& L, float Partial, FMCMinecartStep& Out)
{
	const FMCMinecartStep* A = &L.OldLerp; double Go = L.TotalWeight * (CartTicks - L.LerpDelay + Partial) / CartTicks; for (const FMCMinecartStep& B : L.CurrentSteps) { const bool bLast = &B == &L.CurrentSteps.Last(); if (B.Weight > 0 && Go > B.Weight && !bLast) Go -= B.Weight; else if (B.Weight > 0 || bLast) { const float By = B.Weight > 0 ? (float)FMath::Min(Go / B.Weight, 1.0) : 1; Out.Pos = FMath::Lerp(A->Pos, B.Pos, By); Out.Movement = FMath::Lerp(A->Movement, B.Movement, By); Out.XRot = Turned(A->XRot, B.XRot, By); Out.YRot = Turned(A->YRot, B.YRot, By); return true; } A = &B; } return false;
}
bool FMCEntityStore::CartAt(const FMCEntityRecord& E, float Partial, FMCMinecartStep& Out) const { const FMCMinecartLerp* L = GMCMinecartImprovements && IsCart(E) ? MinecartLerps.Find(E.Eid) : nullptr; return L && CartStepAt(*L, Partial, Out); }
FVector FMCEntityStore::CartOffset(int32 Eid, float Partial) const { const FMCEntityRecord* V = Find(Eid); FMCMinecartStep At; return V && CartAt(*V, Partial, At) ? At.Pos - (V->bHasOld ? FMath::Lerp(V->PosO, V->Pos, Partial) : V->Pos) : FVector::ZeroVector; }
