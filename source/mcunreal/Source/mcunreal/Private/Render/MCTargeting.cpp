// The line drawing around the block you look at: LevelRenderer.submitHitOutline -> VoxelShape.forAllEdges, rendertype_lines.
// Q264 entry 5: the high contrast block outline option (LevelRenderer.submitBlockOutline :1155-1187) —
// when options.highContrastBlockOutline is on (LevelExtractor.java:377), an opaque black backing
// (-16777216 = 0xFF000000, width 7.0 px, :1163) is drawn first and the main line turns bright
// (-11010079 = 0xFF57FFE1, :1166) at appropriateLineWidth (:1182) with depth-biased lines (:1168-1174).
#include "Render/MCTargeting.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCModelDraw.h"
#include "GameFramework/PlayerController.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "World/MCBlockFx.h"

namespace
{
	FIntVector GHitTarget; uint32 GHitState = 0;
	TWeakObjectPtr<UProceduralMeshComponent> GHitMeshes[2]; // [0] backing, [1] bright main line

	// MCBlockFx.cpp:292-301 Component pattern: one hidden actor carrying the two outline sections.
	UProceduralMeshComponent* MCHcComponent(UWorld* W, int32 Which, const FVector& Origin)
	{
		static TWeakObjectPtr<AActor> Act;
		if (!Act.IsValid() || Act->GetWorld() != W || !GHitMeshes[Which].IsValid())
		{
			AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr; Act = A;
			USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
			for (int32 i = 0; i < 2; ++i)
			{
				UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A);
				M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->RegisterComponent();
				GHitMeshes[i] = M;
			}
		}
		Act->SetActorLocation(Origin); return GHitMeshes[Which].Get();
	}

	// One full outline pass: the MCBlockFx.cpp:308-338 DrawOutline geometry (DiscreteVoxelShape edges,
	// view-space quad strips) with a colour, a pixel width and a camera pull (DepthPull ~ 255/256 keeps
	// the lines in front of the block; the backing uses a slightly smaller pull as the depth bias of
	// LevelRenderer.java:1168-1174 linesDepthBias).
	void MCHcOutlinePass(UWorld* W, const APlayerController* PC, uint32 Color, double WidthPx, int32 Which, double DepthPull)
	{
		const FVector Org(GHitTarget.X, GHitTarget.Y, GHitTarget.Z);
		UProceduralMeshComponent* Mesh = MCHcComponent(W, Which, Org); if (!Mesh) return;
		int32 Vw = 1280, Vh = 720; PC->GetViewportSize(Vw, Vh);
		const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
		const double Half = WidthPx / Vw * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)); // MCBlockFx.cpp:313 half-width maths
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCVoxelShape& S = D.Outline(GHitState); const FMCPhysState& St = D.State(GHitState);
		FVector Off(GHitTarget.X, GHitTarget.Y, GHitTarget.Z); if (St.Has(MCPHYS_OUTLINE_OFFSET)) Off += FMCPhysicsData::ShapeOffset(St, GHitTarget.X, GHitTarget.Z); // MCBlockFx.cpp:311
		FMCModelMesh M;
		auto Line = [&](FVector A, FVector B)
		{
			auto Ue = [&](const FVector& P) { const FVector Q = P + Off; return (FVector(Q.X, Q.Z, Q.Y) * 100.0 - Cam) * DepthPull; }; A = Ue(A); B = Ue(B);
			double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
			if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
			const FVector Sd = FVector::CrossProduct(B - A, A).GetSafeNormal(); const int32 V = M.P.Num(); const FVector Bs = Cam - Org;
			M.P.Append({ A + Sd * (Half * Da) + Bs, A - Sd * (Half * Da) + Bs, B - Sd * (Half * Db) + Bs, B + Sd * (Half * Db) + Bs });
			M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
			for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(FColor(Color)); } // FColor(uint32) is 0xAABBGGRR
		};
		for (int32 Ax = 0; Ax < 3; ++Ax) // DiscreteVoxelShape.forAllAxisEdges, neighbours merged (MCBlockFx.cpp:322-335)
		{
			const int32 U = (Ax + 1) % 3, V = (Ax + 2) % 3;
			auto Full = [&](int32 u, int32 v, int32 c) { int32 P[3]; P[U] = u; P[V] = v; P[Ax] = c; return S.IsFull(P[0], P[1], P[2]); };
			for (int32 u = 0; u < S.C[U].Num(); ++u) for (int32 v = 0; v < S.C[V].Num(); ++v)
			{
				int32 From = -1;
				for (int32 c = 0; c < S.C[Ax].Num(); ++c)
				{
					int32 N = 0, Odd = 0; for (int32 du = 0; du < 2; ++du) for (int32 dv = 0; dv < 2; ++dv) if (Full(u + du - 1, v + dv - 1, c)) { ++N; Odd ^= du ^ dv; }
					if (N == 1 || N == 3 || (N == 2 && !Odd)) { if (From < 0) From = c; }
					else if (From >= 0) { FVector A, B; A[U] = B[U] = S.C[U][u]; A[V] = B[V] = S.C[V][v]; A[Ax] = S.C[Ax][From]; B[Ax] = S.C[Ax][c]; Line(A, B); From = -1; }
				}
			}
		}
		if (!M.P.Num()) { Mesh->ClearMeshSection(0); return; }
		Mesh->SetTranslucentSortPriority(Which == 0 ? 2 : 3); // the bright main line (:1166) draws over the black backing (:1163)
		Mesh->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(0, MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true)); // MCBlockFx.cpp:337: colour and opacity come from the vertices
	}
}

void MCDrawBlockOutline(UWorld* World, int32 BX, int32 BY, int32 BZ, uint32 State)
{
	MCBlockFx::SetOutline(FIntVector(BX, BY, BZ), State); // base pass ARGB.black(102) (:1166) at appropriateLineWidth (:1182), drawn with the camera of the next frame
	GHitTarget = FIntVector(BX, BY, BZ); GHitState = State;
	if (GMCOptions.Get(TEXT("highContrastBlockOutline")) <= 0.0) MCClearBlockOutline(World); // switched off while it was shown
	if (GMCOptions.Get(TEXT("highContrastBlockOutline")) <= 0.0 || !World) return; // LevelExtractor.java:377 highContrast from the option
	APlayerController* PC = World->GetFirstPlayerController(); if (!PC || !PC->PlayerCameraManager) return;
	// :1162-1163 the high contrast state draws the opaque black backing first: -16777216 = 0xFF000000, width 7.0 px.
	// The MCBlockFx base pass (black(102), same appropriate width) stays underneath and is fully covered by the
	// opaque bright line of :1166, so Java's colour swap needs no second call site.
	MCHcOutlinePass(World, PC, (uint32)-16777216, 7.0, 0, 254.0 / 256.0);
	// :1166 outlineColor = highContrast ? -11010079 (0xFF57FFE1) : ARGB.black(102); :1182 width = appropriateLineWidth
	// = Math.max(2.5F, width/1920.0F*2.5F) (Window.java:761-763, same as MCBlockFx.cpp:313).
	int32 HcVw = 1280, HcVh = 720; PC->GetViewportSize(HcVw, HcVh);
	MCHcOutlinePass(World, PC, (uint32)-11010079, FMath::Max(2.5, HcVw / 1920.0 * 2.5), 1, 255.0 / 256.0);
}

void MCClearBlockOutline(UWorld* World)
{
	if (!World) return;
	for (int32 i = 0; i < 2; ++i) if (GHitMeshes[i].IsValid() && GHitMeshes[i]->GetWorld() == World) GHitMeshes[i]->ClearMeshSection(0);
}