// MCChunkBorders.cpp — port of c264 ChunkBorderRenderer.java emitGizmos (:27-84). Line quads, near-plane clip
// and mesh setup follow MCEntityHitboxes.cpp (:76-90, :185-189); the Java Gizmos widths (4.0/1.0, :15-16) and
// setAlwaysOnTop (:76) have no counterpart in P's fixed-width quads.
#include "Render/MCChunkBorders.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCModelDraw.h" // FMCModelMesh, MCWorldTextureMaterial (MCEntityHitboxes.cpp:9 include chain)
#include "GameFramework/PlayerController.h"
#include "Net/MCConnection.h" // complete UMCConnection: MCDebugKeys.h:10 only forward-declares it, and the inline UMCMGameModeSwitcherWidget::SetConnection (MCDebugKeys.h:79) assigned through TWeakObjectPtr<UMCConnection> needs UObject convertibility (WeakObjectPtrTemplates.h:110)
#include "Player/MCDebugKeys.h" // GMCChunkBordersOn (MCDebugKeys.h:60)
#include "Player/MCPhysics.h" // GMCPlayer: camera entity position (ChunkBorderRenderer.java:30, :33)
#include "ProceduralMeshComponent.h"
#include "World/MCEnvironment.h" // level.getMinY/getMaxY (LevelHeightAccessor.java:11-13, MCBlockFx.cpp:478)

namespace
{
	// ARGB int -> FColor(R, G, B, A), MCEntityHitboxes.cpp:21-24. CELL_BORDER = ARGB.color(255, 0, 155, 155)
	// = 0xFF009B9B (:18), YELLOW = ARGB.color(255, 255, 255, 0) = 0xFFFFFF00 (:19), MAJOR_LINES =
	// ARGB.colorFromFloat(1.0, 0.25, 0.25, 1.0) = 0xFF3F3FFF (:20, r = g = floor(0.25 * 255) = 63), corner
	// lines colorFromFloat(0.5, 1.0, 0.0, 0.0) = 0xFF7F0000 (:39, r = floor(0.5 * 255) = 127).
	FColor MCChunkBordersARGB(int32 C) { return FColor((uint8)((C >> 16) & 0xFF), (uint8)((C >> 8) & 0xFF), (uint8)(C & 0xFF), (uint8)((C >> 24) & 0xFF)); }

	// One PMC actor + component for the gizmos, MCEntityHitboxes.cpp:54-65 pattern.
	UProceduralMeshComponent* MCChunkBordersComponent(UWorld* W, const FVector& Org)
	{
		static TWeakObjectPtr<AActor> Act; static TWeakObjectPtr<UProceduralMeshComponent> Comp;
		if (!Act.IsValid() || Act->GetWorld() != W)
		{
			AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr;
			Act = A; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
			UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->RegisterComponent(); Comp = M;
		}
		Act->SetActorLocation(Org); return Comp.Get();
	}
}

void MCChunkBorders_Draw(UWorld* W)
{
	static bool bWas = false; static FVector GOOrg = FVector::ZeroVector;
	UProceduralMeshComponent* Mesh0 = W ? MCChunkBordersComponent(W, GOOrg) : nullptr; // toggle-off clears the last section (MCEntityHitboxes.cpp:71-72)
	if (!GMCChunkBordersOn) { if (bWas && Mesh0) Mesh0->ClearMeshSection(0); bWas = false; return; }
	if (!W) return;
	const APlayerController* PC = W->GetFirstPlayerController(); if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(); const FVector Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
	const FVector Org(FMath::FloorToDouble(Cam.X / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Y / 1600.0) * 1600.0, 0); // MCEntityHitboxes.cpp:76
	int32 Vw = 1280, Vh = 720; PC->GetViewportSize(Vw, Vh);
	const double Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / Vw * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)); // MCEntityHitboxes.cpp:78
	FMCModelMesh M;
	auto Ue = [&](const FVector& P) { return (FVector(P.X, P.Z, P.Y) * 100.0 - Cam) * (255.0 / 256.0); }; // MCEntityHitboxes.cpp:80
	auto Line = [&](FVector A, FVector B, int32 Col) // MCEntityHitboxes.cpp:81-90
	{
		A = Ue(A); B = Ue(B); double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
		if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
		const FVector Sd = FVector::CrossProduct(B - A, A).GetSafeNormal(); const int32 V = M.P.Num(); const FVector Bs = Cam - Org;
		M.P.Append({ A + Sd * (Half * Da) + Bs, A - Sd * (Half * Da) + Bs, B - Sd * (Half * Db) + Bs, B + Sd * (Half * Db) + Bs });
		M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
		const FColor C = MCChunkBordersARGB(Col);
		for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(C); }
	};
	auto Cuboid = [&](FVector Lo, FVector Hi, int32 Col) // Gizmos.cuboid stroke: the 12 box edges (MCEntityHitboxes.cpp:91-96)
	{
		const FVector P[8] = { { Lo.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Lo.X, Hi.Y, Lo.Z }, { Lo.X, Lo.Y, Hi.Z }, { Hi.X, Lo.Y, Hi.Z }, { Hi.X, Hi.Y, Hi.Z }, { Lo.X, Hi.Y, Hi.Z } };
		static const int32 Edges[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
		for (const auto& E : Edges) Line(P[E[0]], P[E[1]], Col);
	};

	const FMCEnvironment& Env = FMCEnvironment::Get();
	const float YMin = (float)Env.MinY(), YMax = YMin + Env.Height(); // :31-32 getMinY / getMaxY + 1 = min + height - 1 + 1 (LevelHeightAccessor.java:11-13, MCBlockFx.cpp:478)
	// :33-35 SectionPos.of(cameraEntity.blockPosition()): minBlockX/Z of the camera's section (>> 4 << 4 floors negatives)
	const int32 XS = (FMath::FloorToInt32(GMCPlayer.Pos.X) >> 4) << 4, ZS = (FMath::FloorToInt32(GMCPlayer.Pos.Z) >> 4) << 4;
	const int32 Major = (int32)0xFF3F3FFFu, Cell = (int32)0xFF009B9Bu, Yellow = (int32)0xFFFFFF00u; // :18-20
	// :37-41 vertical red lines at every chunk corner around the camera chunk (neighbours included)
	for (int32 X = -16; X <= 32; X += 16) for (int32 Z = -16; Z <= 32; Z += 16)
		Line(FVector(XS + X, YMin, ZS + Z), FVector(XS + X, YMax, ZS + Z), (int32)0xFF7F0000u); // colorFromFloat(0.5, 1.0, 0.0, 0.0) (:39)
	// :43-47 vertical cell lines every 2 blocks on the two x faces of the camera chunk, every 4th CELL_BORDER
	for (int32 X = 2; X < 16; X += 2)
	{
		const int32 Col = X % 4 == 0 ? Cell : Yellow; // :44
		Line(FVector(XS + X, YMin, ZS), FVector(XS + X, YMax, ZS), Col);
		Line(FVector(XS + X, YMin, ZS + 16), FVector(XS + X, YMax, ZS + 16), Col);
	}
	// :49-53 same every 2 blocks on the two z faces
	for (int32 Z = 2; Z < 16; Z += 2)
	{
		const int32 Col = Z % 4 == 0 ? Cell : Yellow; // :50
		Line(FVector(XS, YMin, ZS + Z), FVector(XS, YMax, ZS + Z), Col);
		Line(FVector(XS + 16, YMin, ZS + Z), FVector(XS + 16, YMax, ZS + Z), Col);
	}
	// :55-62 horizontal square every 2 y from minY to maxY + 1, every 8th CELL_BORDER else YELLOW
	for (int32 Y = Env.MinY(); Y <= YMax; Y += 2)
	{
		const float YLine = (float)Y; const int32 Col = Y % 8 == 0 ? Cell : Yellow; // :56-57
		Line(FVector(XS, YLine, ZS), FVector(XS, YLine, ZS + 16), Col);
		Line(FVector(XS, YLine, ZS + 16), FVector(XS + 16, YLine, ZS + 16), Col);
		Line(FVector(XS + 16, YLine, ZS + 16), FVector(XS + 16, YLine, ZS), Col);
		Line(FVector(XS + 16, YLine, ZS), FVector(XS, YLine, ZS), Col);
	}
	// :64-68 vertical MAJOR_LINES at the four corners of the camera chunk itself
	for (int32 X = 0; X <= 16; X += 16) for (int32 Z = 0; Z <= 16; Z += 16)
		Line(FVector(XS + X, YMin, ZS + Z), FVector(XS + X, YMax, ZS + Z), Major);
	// :70-76 Gizmos.cuboid of the camera section AABB (minBlockY .. maxBlockY + 1), stroke MAJOR_LINES 1.0
	const int32 SecY = (FMath::FloorToInt32(GMCPlayer.Pos.Y) >> 4) << 4; // SectionPos.minBlockY (:33, :72)
	Cuboid(FVector(XS, SecY, ZS), FVector(XS + 16, SecY + 16, ZS + 16), Major); // :72 maxBlock + 1 = min + 16
	// :78-83 horizontal MAJOR_LINES square every 16 y from minY to maxY + 1
	for (int32 Y = Env.MinY(); Y <= YMax; Y += 16)
	{
		Line(FVector(XS, Y, ZS), FVector(XS, Y, ZS + 16), Major);
		Line(FVector(XS, Y, ZS + 16), FVector(XS + 16, Y, ZS + 16), Major);
		Line(FVector(XS + 16, Y, ZS + 16), FVector(XS + 16, Y, ZS), Major);
		Line(FVector(XS + 16, Y, ZS), FVector(XS, Y, ZS), Major);
	}

	UProceduralMeshComponent* Mesh = MCChunkBordersComponent(W, Org); if (!Mesh) return;
	if (!M.P.Num()) { Mesh->ClearMeshSection(0); bWas = false; GOOrg = Org; return; }
	Mesh->SetTranslucentSortPriority(1); Mesh->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false);
	Mesh->SetMaterial(0, MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true)); // MCEntityHitboxes.cpp:188
	bWas = true; GOOrg = Org;
}