#include "World/MCSpinningMob.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityRender.h"
#include "Net/MCBuffer.h"

void MCSpinningMob_Tick(FMCSpinningMobSpin& S, bool bTrial, bool bNear, bool bHas, int64 Now, int64 Next, double Speed) // the closer the next one, the faster
{
	if (!bTrial) { Speed = 1000; if (!bNear) S.OSpin = S.Spin; if (bNear && bHas && S.SpawnDelay > 0) --S.SpawnDelay; } if (!bHas || (!bTrial && !bNear)) return; const double Wait = bTrial ? FMath::Max<int64>(Next - Now, 0) : S.SpawnDelay; S.OSpin = FMath::Fmod(S.Spin, 360.0); S.Spin = S.OSpin + Speed / (Wait + 200);
}
bool MCSpinningMob_Emit(const FNbtTag& Spawner, bool bTrial, double Spin, double OSpin, float Partial, const FVector2D& Light, FMCItemMeshes& Out)
{
	const FNbtTag *Data = Spawner.Find(bTrial ? TEXT("spawn_data") : TEXT("SpawnData")), *Of = Data ? Data->Find(TEXT("entity")) : nullptr, *Id = Of ? Of->Find(TEXT("id")) : nullptr; if (!Id || Id->Str.IsEmpty()) return false; static TMap<FString, TUniquePtr<FMCLivingVisual>> Kept; TUniquePtr<FMCLivingVisual>* Had = Kept.Find(Id->Str); FMCLivingVisual* V = (Had ? *Had : Kept.Add(Id->Str, FMCLivingVisual::Create(Id->Str))).Get(); if (!V) return false;
	FMCEntityRecord R; R.Eid = -1; R.TypeName = Id->Str; V->Tick(R); const double Size = 0.53125 / FMath::Max(1.0f, MCEntity_Box(R).GetMax()); FMCPose P; P.Translate(0.5, 0.4, 0.5); P.Deg(YP, 10 * FMath::Lerp(OSpin, Spin, (double)Partial)); P.Translate(0, -0.2, 0); P.Deg(XP, -30); P.Scale(Size, Size, Size); return V->EmitTo(P, Partial, Light, Out);
}
