// The moving shells: lightning around charged creepers, armour of the wither, wind of the breeze.
#include "Entity/MCSwirlLayers.h"
#include "Entity/MCVisualCtx.h"

void MCGear_Swirl(const FMCGearCtx& C, FMCItemMeshes& Out)
{
	struct FShell { const TCHAR* Type; const char *Kind, *Layer; const TCHAR* Texture; bool bSparks; }; static const FShell Shells[] = { { TEXT("creeper"), "CreeperModel", "creeper#armor", TEXT("mob/creeper/creeper_armor|g"), true }, { TEXT("wither"), "WitherBossModel", "wither#armor", TEXT("mob/wither/wither_armor|g"), true }, { TEXT("breeze"), "BreezeModel", "breeze#wind", TEXT("mob/breeze/breeze_wind|a"), false } };
	const FShell* Is = nullptr; for (const FShell& S : Shells) if (C.Type == S.Type) Is = &S; if (!Is || (Is->bSparks && !C.S.isPowered)) return; mcm::Model* M = C.Model(Is->Kind, Is->Layer); if (!M) return; M->Animate(C.S); const float T = C.S.ageInTicks, Along = Is->Type[0] == 'w' ? FMath::Cos(T * 0.02f) * 3 : T * (Is->bSparks ? 0.01f : 0.02f), Up = Is->bSparks ? T * 0.01f : 0;
	FMCModelMesh& To = Out.FindOrAdd(Is->Texture); const int32 P0 = To.P.Num(), T0 = To.T.Num(); MCVis_Part(*M->root, C.Pose, Is->Texture, false, Is->bSparks ? FVector2D(400, 400) : C.Light, Out, FColor::White, 255, 0.0015); FMCModelMesh& N = Out[Is->Texture]; const FColor Ink = Is->bSparks ? FColor(128, 128, 128) : FColor::White;
	for (int32 I = P0; I < N.P.Num(); ++I) { N.UV[I] += FVector2D(FMath::Fmod(Along, 1.0f), -FMath::Fmod(Up, 1.0f)); N.C[I] = Ink; } if (!Is->bSparks) for (int32 I = T0, E = N.T.Num(); I < E; I += 3) { const int32 A = N.T[I], B = N.T[I + 1], D = N.T[I + 2]; N.T.Append({ A, D, B }); } // wind is seen from both sides
}
