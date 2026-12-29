#include "World/MCBorderWall.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCHud.h"                // GMCHud.Border (MCHud.h:64, extern :125)
#include "ProceduralMeshComponent.h"
#include "World/MCEnvironment.h"      // FMCEnvironment::Get().RenderDistance / DimensionType
#include "World/MCItemModels.h"       // FMCItemMeshes, MCItemModels::Upload
#include "World/MCWorldBorder.h"      // FMCWorldBorder::Build

namespace
{
	// One PMC actor + component that sits at the camera, MCChunkBorders.cpp:24-34 pattern.
	UProceduralMeshComponent* MCBorderWallComponent(UWorld* W, const FVector& CamUe)
	{
		static TWeakObjectPtr<AActor> Act; static TWeakObjectPtr<UProceduralMeshComponent> Comp;
		if (!Act.IsValid() || Act->GetWorld() != W)
		{
			AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr;
			Act = A; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
			UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->RegisterComponent(); Comp = M;
		}
		Act->SetActorLocation(CamUe); // the component sits at the camera, the vertices are relative to it so floats stay exact
		return Comp.Get();
	}
}

void MCBorderWall_Update(UWorld* W, float Partial)
{
	static int32 Sections = 0; static FString LastDim;
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const bool bCam = W && PC && PC->PlayerCameraManager;
	const FVector CamUe = bCam ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	UProceduralMeshComponent* Mesh = bCam ? MCBorderWallComponent(W, CamUe) : nullptr;
	if (!Mesh) { Sections = 0; return; } // leaving the world: the old component goes with the old world
	const FVector Cam(FVector(CamUe.X, CamUe.Z, CamUe.Y) / 100.0); // camera in Minecraft axes, blocks (MCParticles.cpp:469, Unreal = (x, z, y) * 100)
	const FMCEnvironment& Env = FMCEnvironment::Get();
	const double RenderDistanceBlocks = Env.RenderDistance * 16.0;            // LevelRenderer.java:662 renderDistance = optionsRenderState.renderDistance * 16 (chunks -> blocks)
	const double DepthFar = FMath::Max(Env.RenderDistance * 64.0, 2048.0);    // Camera.java:93-94 depthFar = max(renderDistance*4, cloudRange*16); same value as MCHud.cpp:1301
	const double NowMs = FPlatformTime::Seconds() * 1000.0;                   // Util.getMillis() (WorldBorderRenderer.java:176, MCDeathScreen.cpp:295)
	TArray<FMCWorldBorder::FQuad> Quads; float Alpha = 0.0F; int32 Col = 0;
	const double BMinX = GMCHud.Border.MinX(Partial), BMaxX = GMCHud.Border.MaxX(Partial), BMinZ = GMCHud.Border.MinZ(Partial), BMaxZ = GMCHud.Border.MaxZ(Partial); // extract :119-122 state extent
	GMCHud.Border.Build(Cam, Partial, RenderDistanceBlocks, DepthFar, NowMs, Quads, Alpha, Col);
	FMCItemMeshes Ms;
	const FString Dim = Env.DimensionType();
	if (Dim != LastDim || Alpha <= 0.0F) // dimension change after respawn hides the stale wall (LevelRenderer.java:350-355 repositionCamera -> invalidate :220-222); alpha 0 skips the draw (prepare :143)
	{
		LastDim = Dim;
		Sections = MCItemModels::Upload(Mesh, Ms, Sections); // empty Ms clears the sections
		return;
	}
	LastDim = Dim;
	FMCModelMesh& M = Ms.FindOrAdd(TEXT("misc/forcefield|g")); // "|g" = additive both-sides light material (MCItemModels.h:12, RenderPipelines.java:1056-1083 world_border)
	const FColor C((uint8)((Col >> 16) & 0xFF), (uint8)((Col >> 8) & 0xFF), (uint8)(Col & 0xFF), (uint8)(Alpha * 255.0 + 0.5)); // :173-175 tint rgb, :180 alpha; additive blend scales src by it
	// draw :207-211 + WorldBorderRenderState.java:19-22: skip a side when its distance from the camera is >= renderDistance.
	const double SideDist[4] = { BMaxZ - Cam.Z, Cam.X - BMinX, Cam.Z - BMinZ, BMaxX - Cam.X }; // quad order south, west, north, east (Build :220-244)
	for (int32 Qi = 0; Qi < Quads.Num(); ++Qi)
	{
		if (SideDist[Qi] >= RenderDistanceBlocks) continue;
		const FMCWorldBorder::FQuad& Q = Quads[Qi];
		const bool bXWall = !FMath::IsNearlyEqual(Q.P[0].X, Q.P[1].X); // south/north walls run along X, west/east along Z (:85-100)
		const double A0 = bXWall ? Q.P[0].X : Q.P[0].Z, A1 = bXWall ? Q.P[1].X : Q.P[1].Z; // strip ends along the wall (:76-83)
		if (FMath::IsNearlyZero(A1 - A0)) continue; // a collapsed strip has no area
		const double Fix = bXWall ? Q.P[0].Z : Q.P[0].X;               // the wall's fixed coordinate (south/north: z, west/east: x)
		const double U0 = Q.UV[0].X, U1 = Q.UV[1].X;                   // u at the P[0] / P[1] end, uv scroll already baked in (:176, :182)
		const double YBot = FMath::Min(Q.P[0].Y, Q.P[2].Y), YTop = FMath::Max(Q.P[0].Y, Q.P[2].Y); // local y = +-halfHeightY (:85-100)
		const double VBot = Q.UV[0].Y, VTop = Q.UV[2].Y;               // v at the bottom (v1) / top (v0) (:147-148)
		const int32 NChunk = FMath::Max(1, FMath::CeilToInt((float)(FMath::Abs(A1 - A0) / 64.0))); // pieces of at most 64 blocks keep the mesh uv values small (half floats)
		const int32 NBand = FMath::Max(1, FMath::CeilToInt((float)((YTop - YBot) / 64.0)));
		for (int32 c = 0; c < NChunk; ++c)
		{
			const double Ca0 = A0 + (A1 - A0) * (double)c / (double)NChunk, Ca1 = A0 + (A1 - A0) * (double)(c + 1) / (double)NChunk;
			const double Ua = U0 + (Ca0 - A0) / (A1 - A0) * (U1 - U0), Ue = U0 + (Ca1 - A0) / (A1 - A0) * (U1 - U0); // u linear along the wall, u0z/u0x phase kept (:78-83)
			const double Uw = Ua - FMath::FloorToDouble(Ua); // subtract whole numbers so the uv stays small; the material/sampler wraps outside 0..1 (MCChunkActor.cpp:286)
			const double Ue2 = Uw + (Ue - Ua);
			for (int32 b = 0; b < NBand; ++b)
			{
				const double Yb = YBot + (YTop - YBot) * (double)b / (double)NBand, Yt = YBot + (YTop - YBot) * (double)(b + 1) / (double)NBand;
				const double VbRaw = VBot + (Yb - YBot) / (YTop - YBot) * (VTop - VBot), VtRaw = VBot + (Yt - YBot) / (YTop - YBot) * (VTop - VBot); // v linear in y (:147-148)
				const double Vw = VbRaw - FMath::FloorToDouble(VbRaw);
				const double Vt = Vw + (VtRaw - VbRaw);
				const int32 I = M.P.Num();
				auto Put = [&](double Ax, double Ay, double Az, double U, double V)
				{
					M.P.Add(FVector(Ax, Az, Ay) * 100.0 - CamUe); // Minecraft axes -> Unreal, relative to the camera-attached component
					M.N.Add(FVector::UpVector);                  // unlit material, normals unused (MCChunkBorders.cpp:58)
					M.UV.Add(FVector2D(U, V));
					M.L.Add(FVector2D(1000, 1000));              // full bright: LightUV.x > 300 returns 1 (MCChunkActor.cpp:279, MCChunkBorders.cpp:58)
					M.C.Add(C);
				};
				Put(bXWall ? Ca0 : Fix, Yb, bXWall ? Fix : Ca0, Uw, Vw);
				Put(bXWall ? Ca1 : Fix, Yb, bXWall ? Fix : Ca1, Ue2, Vw);
				Put(bXWall ? Ca1 : Fix, Yt, bXWall ? Fix : Ca1, Ue2, Vt);
				Put(bXWall ? Ca0 : Fix, Yt, bXWall ? Fix : Ca0, Uw, Vt);
				M.T.Append({ I, I + 1, I + 2, I, I + 2, I + 3 });
			}
		}
	}
	Sections = MCItemModels::Upload(Mesh, Ms, Sections); // one section per texture from First, clears the rest (MCItemModels.cpp:423-439)
}