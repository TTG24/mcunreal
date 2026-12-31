#include "Entity/MCEntityGaps.h"

static FMCModelMesh& Plain(const TCHAR* Skin, const mcm::ModelPart& Root, const FMCPose& P, const FVector2D& Light, FMCItemMeshes& Out, int32& From) // the shape without the shade that its sides usually have
{
	FMCModelMesh& M = Out.FindOrAdd(Skin); From = M.P.Num(); MCModel_Emit(Root, P, FColor::White, 255, 0, M); for (int32 I = From; I < M.C.Num(); ++I) M.C[I] = FColor::White; for (int32 I = M.L.Num(); I < M.P.Num(); ++I) M.L.Add(Light); return M;
}
void MCGaps_WindCharge(const mcm::ModelPart& Root, const FMCPose& P, float Age, const FVector2D& Light, FMCItemMeshes& Out) { int32 I; FMCModelMesh& M = Plain(TEXT("mob/projectiles/wind_charge|t"), Root, P, Light, Out, I); const double Along = FMath::Frac(Age * 0.03); for (; I < M.UV.Num(); ++I) M.UV[I].X += Along; } // its picture runs round it
void MCGaps_TridentGlint(const mcm::ModelPart& Root, const FMCPose& P, const FVector2D& Light, FMCItemMeshes& Out) { int32 I; Plain(TEXT("mob/trident/trident|g"), Root, P, Light, Out, I); }
