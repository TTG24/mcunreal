// MCEntityHitboxes.cpp — port of c264 EntityHitboxDebugRenderer.java (showHitboxes :73-114, emitGizmos :30-59).
// Line quads follow the MCBlockFx.cpp DrawOutline precedent (:305-335): MC -> UE (X, Z, Y) * 100, camera-relative,
// vertex colour carries the gizmo ARGB (material "mob/beacon/beacon_beam", MCBlockFx.cpp:334).
#include "Entity/MCEntityHitboxes.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityPick.h"
#include "Player/MCPhysics.h"
extern int32 GMCameraType; // MCUnrealPlayerController.h: 0 first person
#include "Entity/MCModelRuntime.h"
#include "Entity/MCEyeHeight.h"    // Q485b: MCEntity_EyeHeight — Entity.getEyeHeight
#include "Entity/MCRiders.h"
#include "GameFramework/PlayerController.h"
#include "Net/MCConnection.h"
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h"

bool GMCRenderHitboxes = false;

namespace
{
	// ARGB int -> FColor(R, G, B, A) ctor order. Opaque colours are negative ints (ARGB.java:313-315,
	// as8BitChannel = Mth.floor(v * 255) :341-343): white -1 (:77), yellow -256 (:86, :112), red -65536 (:94),
	// blue -16776961 (:109), dragon part colorFromFloat(1.0, 0.25, 1.0, 0.0) = 0xFF3FFF00 (:103).
	FColor MCHbARGB(int32 C) { return FColor((uint8)((C >> 16) & 0xFF), (uint8)((C >> 8) & 0xFF), (uint8)(C & 0xFF), (uint8)((C >> 24) & 0xFF)); }

	FString MCHbStrip(const FString& T) { FString N = T; if (N.StartsWith(TEXT("minecraft:"))) N = N.RightChop(10); return N; } // MCEntityDecals.cpp:86

	// getEyeHeight of any entity (Entity.java:3588-3593 getDimensions(pose).eyeHeight; Q485b MCEyeHeight.cpp table).
	float MCHbEye(const FString& FullType, const FMCEntityRecord& E)
	{
		return MCEntity_EyeHeight(E);
	}

	// Entity.getViewVector (:2012-2019), formula at MCEntityParticlesA.cpp:38-42 (MC yaw 0 = +Z, pitch + = down).
	FVector MCHbView(float Yaw, float Pitch)
	{
		const float YR = FMath::DegreesToRadians(Yaw), PR = FMath::DegreesToRadians(Pitch);
		return FVector(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	}

	int32 MCHbMetaI(const FMCEntityRecord& E, int32 Key, int32 Def) { const FMCMetaValue* M = E.Metadata.Find(Key); return M ? M->IntVal : Def; } // MCEntityParticlesA.cpp:27

	// emitGizmos :38 isInvisible: shared flags bit 5 (Entity.java:2838-2839; MCEntityRender.cpp:194).
	bool MCHbInvisible(const FMCEntityRecord& E)
	{
		const FMCMetaValue* F = E.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID);
		return F && (F->IntVal & 32) != 0;
	}

	// One PMC actor + component for the gizmos, MCBlockFx.cpp:289-298 pattern (its Component() is file-local).
	UProceduralMeshComponent* MCHbComponent(UWorld* W, const FVector& Org)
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

void MCEntityHitboxes_Draw(UWorld* W, float Partial)
{
	static bool bWas = false; static FVector GOOrg = FVector::ZeroVector;
	UProceduralMeshComponent* Mesh0 = W ? MCHbComponent(W, GOOrg) : nullptr; // toggle-off clears the last section (MCBlockFx.cpp:307 pattern)
	if (!GMCRenderHitboxes) { if (bWas && Mesh0) Mesh0->ClearMeshSection(0); bWas = false; return; }
	UMCConnection* Conn = MCSound_Connection(); if (!W || !Conn) return;
	const APlayerController* PC = W->GetFirstPlayerController(); if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(); const FVector Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
	const FVector Org(FMath::FloorToDouble(Cam.X / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Y / 1600.0) * 1600.0, 0); // MCBlockFx.cpp:429
	int32 Vw = 1280, Vh = 720; PC->GetViewportSize(Vw, Vh);
	const double Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / Vw * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)); // MCBlockFx.cpp:310
	FMCModelMesh M;
	auto Ue = [&](const FVector& P) { return (FVector(P.X, P.Z, P.Y) * 100.0 - Cam) * (255.0 / 256.0); }; // MCBlockFx.cpp:313
	auto Line = [&](FVector A, FVector B, int32 Col)
	{
		A = Ue(A); B = Ue(B); double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
		if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
		const FVector Sd = FVector::CrossProduct(B - A, A).GetSafeNormal(); const int32 V = M.P.Num(); const FVector Bs = Cam - Org;
		M.P.Append({ A + Sd * (Half * Da) + Bs, A - Sd * (Half * Da) + Bs, B - Sd * (Half * Db) + Bs, B + Sd * (Half * Db) + Bs });
		M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
		const FColor C = MCHbARGB(Col);
		for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(C); }
	};
	auto Cuboid = [&](FVector Lo, FVector Hi, int32 Col) // Gizmos.cuboid stroke (:78): the 12 box edges
	{
		const FVector P[8] = { { Lo.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Lo.X, Hi.Y, Lo.Z }, { Lo.X, Lo.Y, Hi.Z }, { Hi.X, Lo.Y, Hi.Z }, { Hi.X, Hi.Y, Hi.Z }, { Lo.X, Hi.Y, Hi.Z } };
		static const int32 Edges[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
		for (const auto& E : Edges) Line(P[E[0]], P[E[1]], Col);
	};
	auto Point = [&](FVector P, int32 Col, float Size) // Gizmos.point(currentPosition, mainColor, 2.0F) (:79) as a camera-facing square
	{
		FVector A = Ue(P); const double Da = A | Fwd; if (Da < 5.0) return;
		const FVector Bs = Cam - Org, Cn = A + Bs;
		const FVector R0 = FVector::CrossProduct(Fwd, FVector::UpVector).GetSafeNormal(), U0 = FVector::CrossProduct(R0, Fwd);
		const double Rad = Half * Size * Da; const int32 V = M.P.Num();
		M.P.Append({ Cn + R0 * Rad + U0 * Rad, Cn - R0 * Rad + U0 * Rad, Cn - R0 * Rad - U0 * Rad, Cn + R0 * Rad - U0 * Rad });
		M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		const FColor C = MCHbARGB(Col);
		for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(C); }
	};
	auto Arrow = [&](FVector A, FVector B, int32 Col) // Gizmos.arrow (:109): shaft + two 0.4-block head barbs at +-30 deg
	{
		Line(A, B, Col);
		const FVector D = (B - A).GetSafeNormal();
		FVector U = FVector::CrossProduct(D, FVector(0.0, 1.0, 0.0)).GetSafeNormal(); if (U.IsNearlyZero()) U = FVector::CrossProduct(D, FVector(0.0, 0.0, 1.0)).GetSafeNormal();
		const FVector H1 = (D * 0.8660254f + U * 0.5f) * 0.4f, H2 = (D * 0.8660254f - U * 0.5f) * 0.4f;
		Line(B, B - H1, Col); Line(B, B - H2, Col);
	};

	for (const auto& KV : Conn->EntityStore.Entities)
	{
		const FMCEntityRecord& E = KV.Value;
		if (MCHbInvisible(E)) continue; // :38
		// :40-41: what is out of the picture is cut away below; the own player is not a store record and comes after this loop.
		const float Pt = Conn->EntityStore.IsEntityFrozen(E) ? 1.0f : Partial; const FVector At = E.GetRenderPos(), RP = E.bHasOld ? FMath::Lerp(E.PosO, At, (double)Pt) : At, Off = RP - At; // :74-76 currentPosition - latestPosition
		FVector Lo, Hi;
		if (!MCEntity_WorldBox(E, Lo, Hi)) // hanging entities keep their world box (MCBabyDims.h:39-41)
		{
			const FVector2f B = MCEntity_Box(E); // EntityDimensions.makeBoundingBox (:19-23): x/z centred on the position, y from it
			Lo = FVector(RP.X - B.X * 0.5f, RP.Y, RP.Z - B.X * 0.5f); Hi = FVector(RP.X + B.X * 0.5f, RP.Y + B.Y, RP.Z + B.X * 0.5f);
		}
		else { Lo += Off; Hi += Off; } // :78/:91 getBoundingBox().move(offset)
		Cuboid(Lo, Hi, -1); // :77-78 main box white (isServerEntity false at :42)
		Point(RP, -1, 2.0f); // :79
		if (E.Vehicle != 0) // :80-88 yellow passenger plate on the vehicle
		{
			if (const FMCEntityRecord* V = Conn->EntityStore.Find(E.Vehicle))
			{
				int32 Idx = INDEX_NONE; for (int32 i = 0; i < V->Passengers.Num(); ++i) if (V->Passengers[i] == E.Eid) { Idx = i; break; }
				if (Idx >= 0)
				{
					const float PlateW = FMath::Min(MCEntity_Box(*V).X, MCEntity_Box(E).X) * 0.5f; // :82 min(bbWidths) / 2
					const FVector P = MCRiders_Position(*V, MCHbStrip(V->TypeName), E, MCHbStrip(E.TypeName), Idx) + Off; // :84 getPassengerRidingPosition + offset (MCRiders.cpp:465-472)
					Cuboid(FVector(P.X - PlateW, P.Y, P.Z - PlateW), FVector(P.X + PlateW, P.Y + 0.0625f, P.Z + PlateW), -256); // :83, :86 height 0.0625 yellow
				}
			}
		}
		const float Eye = MCHbEye(E.TypeName, E); // :107 getEyeHeight of every entity
		if (E.IsLiving()) // :90-96 red eye-height line (IsLiving = health metadata, MCEntityStore.h:120)
		{
			Cuboid(FVector(Lo.X, Lo.Y + Eye - 0.01f, Lo.Z), FVector(Hi.X, Lo.Y + Eye + 0.01f, Hi.Z), -65536); // :92-94 padding 0.01
		}
		if (MCHbStrip(E.TypeName) == TEXT("ender_dragon")) // :98-105: the eight client-side parts, magenta
		{
			FVector2f Sizes[MCEntityPick::DragonParts]; if (const FVector* Part = MCEntityPick::DragonAt(E.Eid, Sizes)) for (int32 i = 0; i < MCEntityPick::DragonParts; ++i)
			{
				FVector PLo, PHi; MCEntityPick::PartBox(Part[i] + Off, Sizes[i], PLo, PHi); Cuboid(PLo, PHi, (int32)0xFF3FFF00u); // ARGB.colorFromFloat(1.0F, 0.25F, 1.0F, 0.0F) (:103); the parts move with the dragon
			}
		}
		const FVector EyeP = RP + FVector(0.0, Eye, 0.0); // :107
		const FVector View = MCHbView((E.bHasOld ? mcm::Mth::rotLerp(Pt, E.IsLiving() ? E.HeadYawO : E.YawO, E.IsLiving() ? E.HeadYaw : E.GetRenderYaw()) : E.IsLiving() ? E.HeadYaw : E.GetRenderYaw()), E.bHasOld ? FMath::Lerp(E.PitchO, E.GetRenderPitch(), Pt) : E.GetRenderPitch()); // :108 getViewVector(partialTicks)
		Arrow(EyeP, EyeP + View * 2.0, -16776961); // :109 blue arrow, view vector scaled 2.0
		// :110-113 isServerEntity delta arrow: emitGizmos passes false (:42), DEBUG_SHOW_LOCAL_SERVER_ENTITY_HIT_BOXES off.
	}

	if (GMCameraType != 0 && !GMCPlayer.bSpectator) // the camera entity outside the first person view
	{
		const FBox3d B = GMCPlayer.Bounds(); const FVector RP = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial), Off = RP - GMCPlayer.Pos, Lo = B.Min + Off, Hi = B.Max + Off; const float Eye = GMCPlayer.EyeHeight();
		Cuboid(Lo, Hi, -1); Point(RP, -1, 2.0f); Cuboid(FVector(Lo.X, Lo.Y + Eye - 0.01f, Lo.Z), FVector(Hi.X, Lo.Y + Eye + 0.01f, Hi.Z), -65536);
		const FVector EyeP = RP + FVector(0.0, Eye, 0.0); Arrow(EyeP, EyeP + MCHbView(GMCPlayer.YRot, GMCPlayer.XRot) * 2.0, -16776961);
	}

	UProceduralMeshComponent* Mesh = MCHbComponent(W, Org); if (!Mesh) return;
	if (!M.P.Num()) { Mesh->ClearMeshSection(0); bWas = false; GOOrg = Org; return; }
	Mesh->SetTranslucentSortPriority(1); Mesh->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false);
	Mesh->SetMaterial(0, MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true)); // MCBlockFx.cpp:334
	bWas = true; GOOrg = Org;
}