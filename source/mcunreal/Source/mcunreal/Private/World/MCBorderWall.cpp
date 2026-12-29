#include "World/MCBorderWall.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCHud.h"
#include "ProceduralMeshComponent.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"

void MCBorderWall_Update(UWorld* World, float Partial)
{
	static TWeakObjectPtr<UProceduralMeshComponent> Kept; static int32 Sections = 0; const APlayerController* P = World ? World->GetFirstPlayerController() : nullptr; if (!P || !P->PlayerCameraManager) return; UProceduralMeshComponent* Mesh = Kept.Get();
	if (!Mesh || Mesh->GetWorld() != World) { AActor* A = World->SpawnActor<AActor>(); if (!A) return; Mesh = NewObject<UProceduralMeshComponent>(A); A->SetRootComponent(Mesh); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); Mesh->SetCastShadow(false); Mesh->RegisterComponent(); Kept = Mesh; Sections = 0; }
	const FVector Eye = P->PlayerCameraManager->GetCameraLocation(); Mesh->SetWorldLocation(Eye); const double Far = FMCEnvironment::Get().RenderDistance * 16.0; TArray<FMCWorldBorder::FQuad> Walls; float Alpha = 0; int32 Color = 0; GMCHud.Border.Build(FVector(Eye.X, Eye.Z, Eye.Y) / 100, Partial, Far, FMath::Max(Far * 4, 2048.0), FPlatformTime::Seconds() * 1000, Walls, Alpha, Color);
	FMCItemMeshes All; if (Walls.Num()) // cut into pieces of 64 blocks: in one piece the numbers of its picture would grow too large to be exact
	{
		FMCModelMesh& M = All.FindOrAdd(TEXT("misc/forcefield|g")); const FColor Ink((uint8)(Color >> 16), (uint8)(Color >> 8), (uint8)Color, (uint8)(Alpha * 255 + 0.5f)); for (const FMCWorldBorder::FQuad& W : Walls)
		{
			const FVector Along = W.P[1] - W.P[0], Up = W.P[3] - W.P[0]; const FVector2D UAlong = W.UV[1] - W.UV[0], UUp = W.UV[3] - W.UV[0]; const int32 Nx = FMath::Max(1, FMath::CeilToInt32(Along.Size() / 64)), Ny = FMath::Max(1, FMath::CeilToInt32(Up.Size() / 64));
			for (int32 X = 0; X < Nx; ++X) for (int32 Y = 0; Y < Ny; ++Y)
			{
				auto UvAt = [&](int32 I, int32 J) { return W.UV[0] + UAlong * I / Nx + UUp * J / Ny; }; const FVector2D First = UvAt(X, Y), Whole(FMath::FloorToDouble(First.X), FMath::FloorToDouble(First.Y)); const int32 B = M.P.Num(); static const int32 Corner[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
				for (const auto& C : Corner) { const FVector At = W.P[0] + Along * (X + C[0]) / Nx + Up * (Y + C[1]) / Ny; M.P.Add(FVector(At.X, At.Z, At.Y) * 100 - Eye); M.N.Add(FVector::UpVector); M.UV.Add(UvAt(X + C[0], Y + C[1]) - Whole); M.L.Add(FVector2D(1000, 1000)); M.C.Add(Ink); } M.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
			}
		}
	}
	Sections = MCItemModels::Upload(Mesh, All, Sections);
}
