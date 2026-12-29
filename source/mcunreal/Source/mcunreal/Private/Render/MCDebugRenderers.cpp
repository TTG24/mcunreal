#include "Render/MCDebugRenderers.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "GameFramework/PlayerController.h"
#include "Generated/MCFont.generated.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Net/MCDebugValues.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"

// ---- FMCGizmoDraw ----
static UProceduralMeshComponent* MCGizmo_Mesh(UWorld* W, int32 Slot, const FVector& Org)
{
	static TWeakObjectPtr<AActor> Act[2]; static TWeakObjectPtr<UProceduralMeshComponent> Comp[2];
	if (!Act[Slot].IsValid() || Act[Slot]->GetWorld() != W)
	{
		AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr; Act[Slot] = A; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->RegisterComponent(); Comp[Slot] = M;
	}
	Act[Slot]->SetActorLocation(Org); return Comp[Slot].Get();
}

bool FMCGizmoDraw::Begin(UWorld* W)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC || !PC->PlayerCameraManager) return false;
	Cam = PC->PlayerCameraManager->GetCameraLocation(); Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector(); Rt = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal(); Up = FVector::CrossProduct(Fwd, Rt);
	Base = Cam - FVector(FMath::FloorToDouble(Cam.X / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Y / 1600.0) * 1600.0, 0.0); int32 Vw = 1280, Vh = 720; PC->GetViewportSize(Vw, Vh);
	Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / FMath::Max(1, Vw) * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)); return true; // the line width of MCDebugOverlays.cpp
}

void FMCGizmoDraw::Quad(FMCModelMesh& M, const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Argb) // both windings: the material shows one side only
{
	const int32 V = M.P.Num(); M.P.Append({ A + Base, B + Base, C + Base, D + Base }); M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
	for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(FColor((uint8)(Argb >> 16), (uint8)(Argb >> 8), (uint8)Argb, (uint8)(Argb >> 24))); }
}

void FMCGizmoDraw::Line(const FVector& Start, const FVector& End, uint32 Argb)
{
	FVector A = Ue(Start), B = Ue(End); double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
	if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
	const FVector S = FVector::CrossProduct(B - A, A).GetSafeNormal() * Half; Quad(Shapes, A + S * Da, A - S * Da, B - S * Db, B + S * Db, Argb);
}

void FMCGizmoDraw::Fill(const FVector& Lo, const FVector& Hi, uint32 Argb) // CuboidGizmo.java:16-24
{
	FVector V[8]; for (int32 i = 0; i < 8; ++i) V[i] = Ue(FVector(i & 1 ? Hi.X : Lo.X, i & 2 ? Hi.Y : Lo.Y, i & 4 ? Hi.Z : Lo.Z));
	static const int32 F[6][4] = { { 1, 3, 7, 5 }, { 0, 4, 6, 2 }, { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 2, 6, 7, 3 }, { 0, 1, 5, 4 } }; for (const auto& Q : F) Quad(Shapes, V[Q[0]], V[Q[1]], V[Q[2]], V[Q[3]], Argb);
}

void FMCGizmoDraw::Stroke(const FVector& Lo, const FVector& Hi, uint32 Argb)
{
	for (int32 i = 0; i < 8; ++i) for (int32 B = 1; B < 8; B <<= 1) if (!(i & B)) { const int32 j = i | B; Line(FVector(i & 1 ? Hi.X : Lo.X, i & 2 ? Hi.Y : Lo.Y, i & 4 ? Hi.Z : Lo.Z), FVector(j & 1 ? Hi.X : Lo.X, j & 2 ? Hi.Y : Lo.Y, j & 4 ? Hi.Z : Lo.Z), Argb); }
}

void FMCGizmoDraw::Arrow(const FVector& Start, const FVector& End, uint32 Argb) // ArrowGizmo.java
{
	Line(Start, End, Argb); const FVector D = (End - Start).GetSafeNormal(); if (D.IsZero()) return; const FQuat Q = FQuat::FindBetweenNormals(FVector(1, 0, 0), D); const double L = FMath::Clamp(FVector::Dist(Start, End) * 0.1, 0.1, 1.0);
	for (const FVector& T : { FVector(-L, L, 0), FVector(-L, 0, L), FVector(-L, -L, 0), FVector(-L, 0, -L) }) Line(End + Q.RotateVector(T), End, Argb);
}

void FMCGizmoDraw::Circle(const FVector& At, double Radius, uint32 Argb) // CircleGizmo.java, plane XZ, 20 pieces
{
	const auto P = [&](int32 i) { const double T = (i % 20) * UE_DOUBLE_PI / 10.0; return At + FVector(Radius * FMath::Cos(T), 0.0, Radius * FMath::Sin(T)); }; for (int32 i = 0; i < 20; ++i) Line(P(i), P(i + 1), Argb);
}

void FMCGizmoDraw::Text(const FString& S, const FVector& At, uint32 Argb, float Scale, bool bOnTop, float Left) // GizmoFeatureRenderer.buildTexts (:37-68): scale / 16 blocks for a font pixel
{
	const FVector P = Ue(At); const double Depth = P | Fwd; if (S.IsEmpty() || Depth < 5.0) return;
	const double Small = bOnTop ? FMath::Min(1.0, 20.0 / Depth) : 1.0, K = Scale / 16.0 * 100.0 * Small; const FVector O = P * Small + Base; // always on top: a small copy close to the eye looks the same and lies before everything
	const FColor C((uint8)(Argb >> 16), (uint8)(Argb >> 8), (uint8)Argb, (uint8)(Argb >> 24)); float X = Left < 0.0f ? -(float)MCGFont::GFontWidth(*S) / 2.0f : -Left / Scale;
	for (const TCHAR Ch : S)
	{
		const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch); if (!G) { X += 6; continue; }
		if (G->Kind == MCGFont::FONT_GLYPH_BITMAP)
		{
			const double X0 = X * K, X1 = (X + (float)G->W) * K, Y0 = (float)G->Top * K, Y1 = ((float)G->Top + (float)G->H) * K; const int32 B = Texts.P.Num();
			Texts.P.Append({ O + Rt * X0 - Up * Y0, O + Rt * X0 - Up * Y1, O + Rt * X1 - Up * Y1, O + Rt * X1 - Up * Y0 }); Texts.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
			Texts.UV.Append({ FVector2D(G->U0, 1 - G->V0), FVector2D(G->U0, 1 - G->V1), FVector2D(G->U1, 1 - G->V1), FVector2D(G->U1, 1 - G->V0) }); for (int32 k = 0; k < 4; ++k) { Texts.N.Add(FVector::UpVector); Texts.L.Add(FVector2D(240, 240)); Texts.C.Add(C); }
		}
		X += G->Advance;
	}
}

void FMCGizmoDraw::End(UWorld* W, int32 Slot)
{
	UProceduralMeshComponent* Mesh = MCGizmo_Mesh(W, Slot, Cam - Base); if (!Mesh) return; Mesh->SetTranslucentSortPriority(1);
	for (int32 i = 0; i < 2; ++i)
	{
		const FMCModelMesh& M = i ? Texts : Shapes; if (!M.P.Num()) { Mesh->ClearMeshSection(i); continue; }
		Mesh->CreateMeshSection(i, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(i, i ? MCWorldTextureMaterial(TEXT("mcfont"), false) : MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true));
	}
}

// ---- the renderers ----
namespace
{
	const TCHAR* const GDbgEvents[] = { TEXT("block_activate"), TEXT("block_attach"), TEXT("block_change"), TEXT("block_close"), TEXT("block_deactivate"), TEXT("block_destroy"), TEXT("block_detach"), TEXT("block_open"), TEXT("block_place"), TEXT("bounce"), TEXT("container_close"), TEXT("container_open"), TEXT("drink"), TEXT("eat"), TEXT("elytra_glide"), TEXT("entity_damage"), TEXT("entity_die"), TEXT("entity_dismount"), TEXT("entity_interact"), TEXT("entity_mount"), TEXT("entity_place"), TEXT("entity_action"), TEXT("equip"), TEXT("explode"), TEXT("flap"), TEXT("fluid_pickup"), TEXT("fluid_place"), TEXT("hit_ground"), TEXT("instrument_play"), TEXT("item_interact_finish"), TEXT("item_interact_start"), TEXT("jukebox_play"), TEXT("jukebox_stop_play"), TEXT("lightning_strike"), TEXT("note_block_play"), TEXT("prime_fuse"), TEXT("projectile_land"), TEXT("projectile_shoot"), TEXT("sculk_sensor_tendrils_clicking"), TEXT("shear"), TEXT("shriek"), TEXT("splash"), TEXT("step"), TEXT("swim"), TEXT("teleport"), TEXT("unequip"), TEXT("resonate_1"), TEXT("resonate_2"), TEXT("resonate_3"), TEXT("resonate_4"), TEXT("resonate_5"), TEXT("resonate_6"), TEXT("resonate_7"), TEXT("resonate_8"), TEXT("resonate_9"), TEXT("resonate_10"), TEXT("resonate_11"), TEXT("resonate_12"), TEXT("resonate_13"), TEXT("resonate_14"), TEXT("resonate_15") }; // GameEvent.java, registration order
	const TCHAR* const GDbgPois[] = { TEXT("armorer"), TEXT("butcher"), TEXT("cartographer"), TEXT("cleric"), TEXT("farmer"), TEXT("fisherman"), TEXT("fletcher"), TEXT("leatherworker"), TEXT("librarian"), TEXT("mason"), TEXT("shepherd"), TEXT("toolsmith"), TEXT("weaponsmith"), TEXT("home"), TEXT("meeting"), TEXT("beehive"), TEXT("bee_nest"), TEXT("nether_portal"), TEXT("lodestone"), TEXT("lightning_rod"), TEXT("test_instance") }; // PoiTypes.java
	const TCHAR* const GDbgPaths[] = { TEXT("BLOCKED"), TEXT("OPEN"), TEXT("WALKABLE"), TEXT("WALKABLE_DOOR"), TEXT("DROP_DOWN"), TEXT("POWDER_SNOW"), TEXT("ON_TOP_OF_POWDER_SNOW"), TEXT("FENCE"), TEXT("LAVA"), TEXT("WATER"), TEXT("WATER_BORDER"), TEXT("RAIL"), TEXT("UNPASSABLE_RAIL"), TEXT("FIRE_IN_NEIGHBOR"), TEXT("FIRE"), TEXT("DAMAGING_IN_NEIGHBOR"), TEXT("DAMAGING"), TEXT("DOOR_OPEN"), TEXT("DOOR_WOOD_CLOSED"), TEXT("DOOR_IRON_CLOSED"), TEXT("BREACH"), TEXT("LEAVES"), TEXT("STICKY"), TEXT("AVOID_IN_AIR"), TEXT("DAMAGE_CAUTIOUS"), TEXT("ON_TOP_OF_DROP_DOWN"), TEXT("BIG_MOBS_CLOSE_TO_DANGER") }; // PathType.java, by id
	const TCHAR* const GDbgNameA[] = { TEXT("Slim"), TEXT("Far"), TEXT("River"), TEXT("Silly"), TEXT("Fat"), TEXT("Thin"), TEXT("Fish"), TEXT("Bat"), TEXT("Dark"), TEXT("Oak"), TEXT("Sly"), TEXT("Bush"), TEXT("Zen"), TEXT("Bark"), TEXT("Cry"), TEXT("Slack"), TEXT("Soup"), TEXT("Grim"), TEXT("Hook"), TEXT("Dirt"), TEXT("Mud"), TEXT("Sad"), TEXT("Hard"), TEXT("Crook"), TEXT("Sneak"), TEXT("Stink"), TEXT("Weird"), TEXT("Fire"), TEXT("Soot"), TEXT("Soft"), TEXT("Rough"), TEXT("Cling"), TEXT("Scar") };
	const TCHAR* const GDbgNameB[] = { TEXT("Fox"), TEXT("Tail"), TEXT("Jaw"), TEXT("Whisper"), TEXT("Twig"), TEXT("Root"), TEXT("Finder"), TEXT("Nose"), TEXT("Brow"), TEXT("Blade"), TEXT("Fry"), TEXT("Seek"), TEXT("Wart"), TEXT("Tooth"), TEXT("Foot"), TEXT("Leaf"), TEXT("Stone"), TEXT("Fall"), TEXT("Face"), TEXT("Tongue"), TEXT("Voice"), TEXT("Lip"), TEXT("Mouth"), TEXT("Snail"), TEXT("Toe"), TEXT("Ear"), TEXT("Hair"), TEXT("Beard"), TEXT("Shirt"), TEXT("Fist") };

	constexpr uint32 DbgWhite = 0xFFFFFFFFu, DbgOrange = 0xFFFFA500u, DbgGray = 0xFFCCCCCCu, DbgPink = 0xFFFE7F9Cu, DbgCyan = 0xFF00FFFFu, DbgGreen = 0xFF00FF00u, DbgYellow = 0xFFFFFF00u, DbgRed = 0xFFFF0000u, DbgBlue = 0xFF0000FFu; // -1, -23296, -3355444, -98404, -16711681, -16711936, -256, -65536, -16776961
	uint32 DbgColor(float A, float R, float G, float B) { const auto C = [](float V) { return (uint32)FMath::FloorToInt32(V * 255.0f) & 255u; }; return C(A) << 24 | C(R) << 16 | C(G) << 8 | C(B); } // ARGB.colorFromFloat
	FVector DbgVec(const FIntVector& P) { return FVector(P.X, P.Y, P.Z); }
	FString DbgShort(const FIntVector& P) { return FString::Printf(TEXT("%d, %d, %d"), P.X, P.Y, P.Z); }
	FString DbgLong(const FIntVector& P) { return FString::Printf(TEXT("BlockPos{x=%d, y=%d, z=%d}"), P.X, P.Y, P.Z); }
	FString DbgList(const TArray<FString>& L) { return TEXT("[") + FString::Join(L, TEXT(", ")) + TEXT("]"); }
	FIntVector DbgBlock(const FVector& P) { return FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); }
	bool DbgNear(const FIntVector& A, const FIntVector& B, double D) { return FVector::DistSquared(DbgVec(A), DbgVec(B)) < D * D; } // Vec3i.closerThan

	FString DbgNameOf(const FMCEntityRecord& E, bool bUuidOnly = false) // DebugEntityNameGenerator.getEntityName
	{
		if (!bUuidOnly) if (const FMCMetaValue* N = E.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); N && N->Rich) return MCTextString(*N->Rich);
		const int32 Hash = (int32)(E.Uuid.A ^ E.Uuid.B ^ E.Uuid.C ^ E.Uuid.D); uint64 Seed = ((uint64)(int64)(Hash >> 2) ^ 0x5DEECE66Dull) & 0xFFFFFFFFFFFFull; // UUID.hashCode; SingleThreadedRandomSource
		const auto Pick = [&Seed](int32 Bound) { int32 S, M; do { Seed = (Seed * 0x5DEECE66Dull + 0xBull) & 0xFFFFFFFFFFFFull; S = (int32)(Seed >> 17); M = S % Bound; } while ((int64)S - M + (Bound - 1) > MAX_int32); return M; };
		const int32 A = Pick(UE_ARRAY_COUNT(GDbgNameA)); const int32 B = Pick(UE_ARRAY_COUNT(GDbgNameB)); return FString(GDbgNameA[A]) + GDbgNameB[B];
	}
	void DbgOverBlock(FMCGizmoDraw& G, const FString& S, const FIntVector& P, int32 Row, uint32 C) { G.Text(S, DbgVec(P) + FVector(0.5, 1.3 + Row * 0.2, 0.5), C, 0.32f, true); } // Gizmos.billboardTextOverBlock
	void DbgOverMob(FMCGizmoDraw& G, const FMCEntityRecord& E, int32 Row, const FString& S, uint32 C, float Scale = 0.32f) { const FVector P = E.GetRenderPos(); G.Text(S, FVector(FMath::FloorToDouble(P.X) + 0.5, P.Y + 2.4 + Row * 0.25, FMath::FloorToDouble(P.Z) + 0.5), C, Scale, true, 0.5f); } // billboardTextOverMob
	void DbgCube(FMCGizmoDraw& G, const FIntVector& P, double Pad, uint32 C) { G.Fill(DbgVec(P) - FVector(Pad), DbgVec(P) + FVector(1.0 + Pad), C); }
	void DbgSized(FMCGizmoDraw& G, const FVector& Mid, const FVector& Size, uint32 C) { G.Fill(Mid - Size * 0.5, Mid + Size * 0.5, C); } // AABB.ofSize

	struct FDbgView
	{
		FMCGizmoDraw& G; const FMCEntityStore& Store; FVector Cam; float Pt; int64 Time;
		template<typename F> void Entities(EMCDebugSub S, F Fn) const { if (const FMCDebugValueMaps* M = GMCDebugValues.Get(S)) for (const TPair<int32, FMCDebugValue>& V : M->Entities) if (const FMCEntityRecord* E = Store.Find(V.Key)) Fn(*E, V.Value); }
		template<typename F> void Blocks(EMCDebugSub S, F Fn) const { if (const FMCDebugValueMaps* M = GMCDebugValues.Get(S)) for (const TPair<FIntVector, FMCDebugValue>& V : M->Blocks) Fn(V.Key, V.Value); }
		template<typename F> void Chunks(EMCDebugSub S, F Fn) const { if (const FMCDebugValueMaps* M = GMCDebugValues.Get(S)) for (const TPair<FIntPoint, FMCDebugValue>& V : M->Chunks) Fn(V.Value); }
		bool HasBlock(EMCDebugSub S, const FIntVector& P) const { const FMCDebugValueMaps* M = GMCDebugValues.Get(S); return M && M->Blocks.Contains(P); }
	};
	void DbgLookedAt(const FDbgView& V, int32& Eid) // updateLastLookedAtUuid: DebugRenderer.getTargetedEntity within 8 blocks; the last one stays
	{
		if (GMCPlayer.bSpectator) return; const double Y = FMath::DegreesToRadians((double)GMCPlayer.YRot), X = FMath::DegreesToRadians((double)GMCPlayer.XRot); MCEntityPick::FHit H;
		if (MCEntityPick::Look(V.Store, GMCPlayer.Pos + FVector(0.0, GMCPlayer.EyeHeight(), 0.0), FVector(-FMath::Sin(Y) * FMath::Cos(X), -FMath::Sin(X), FMath::Cos(Y) * FMath::Cos(X)), 8.0, H) && H.DistSqr <= 64.0) Eid = H.Eid;
	}

	void DbgPaths(const FDbgView& V) // PathfindingRenderer.java
	{
		const auto Far = [&V](const FIntVector& P) { return (float)(FMath::Abs(P.X - V.Cam.X) + FMath::Abs(P.Y - V.Cam.Y) + FMath::Abs(P.Z - V.Cam.Z)) > 80.0f; };
		V.Entities(EMCDebugSub::EntityPaths, [&](const FMCEntityRecord&, const FMCDebugValue& D)
		{
			const TArray<FMCDebugNode>& N = D.Nodes; const float R = D.MaxNodeDistance;
			for (int32 i = 1; i < N.Num(); ++i) if (!Far(N[i].Pos)) // renderPathLine
			{
				const float Hue = (float)i / N.Num() * 0.33f * 6.0f; const int32 H = (int32)Hue % 6; const float F = Hue - H, Val = 0.9f, P = Val * (1.0f - 0.9f), Q = Val * (1.0f - F * 0.9f), T = Val * (1.0f - (1.0f - F) * 0.9f); // Mth.hsvToRgb; the hue stays below 0.33
				const auto Byte = [](float C) { return (uint32)FMath::Clamp((int32)(C * 255.0f), 0, 255); }; const uint32 C = 0xFF000000u | Byte(H == 0 ? Val : H == 1 ? Q : P) << 16 | Byte(H == 0 ? T : Val) << 8 | Byte(P);
				V.G.Arrow(DbgVec(N[i - 1].Pos) + FVector(0.5), DbgVec(N[i].Pos) + FVector(0.5), C);
			}
			if (!Far(D.PathTarget))
			{
				V.G.Fill(DbgVec(D.PathTarget) + FVector(0.25), DbgVec(D.PathTarget) + FVector(0.75), DbgColor(0.5f, 0.0f, 1.0f, 0.0f));
				for (int32 i = 0; i < N.Num(); ++i) if (!Far(N[i].Pos)) V.G.Fill(DbgVec(N[i].Pos) + FVector(0.5 - R, 0.01 * i, 0.5 - R), DbgVec(N[i].Pos) + FVector(0.5 + R, 0.25 + 0.01 * i, 0.5 + R), i == D.NextNode ? DbgRed : i < D.NextNode ? 0xFF808080u : DbgBlue);
			}
			for (const FMCDebugNode& C : D.ClosedSet) if (!Far(C.Pos)) V.G.Fill(DbgVec(C.Pos) + FVector(0.5 - R / 2.0, 0.01, 0.5 - R / 2.0), DbgVec(C.Pos) + FVector(0.5 + R / 2.0, 0.1, 0.5 + R / 2.0), DbgColor(0.5f, 1.0f, 0.8f, 0.8f));
			for (const FMCDebugNode& C : D.OpenSet) if (!Far(C.Pos)) V.G.Fill(DbgVec(C.Pos) + FVector(0.5 - R / 2.0, 0.01, 0.5 - R / 2.0), DbgVec(C.Pos) + FVector(0.5 + R / 2.0, 0.1, 0.5 + R / 2.0), DbgColor(0.5f, 0.8f, 1.0f, 1.0f));
			for (int32 i = 0; i < N.Num(); ++i) if (!Far(N[i].Pos))
			{
				V.G.Text(GDbgPaths[N[i].PathType >= 0 && N[i].PathType < (int32)UE_ARRAY_COUNT(GDbgPaths) ? N[i].PathType : 0], DbgVec(N[i].Pos) + FVector(0.5, 0.75, 0.5), DbgWhite, 0.32f, true);
				const bool bNext = i == D.NextNode; V.G.Text(bNext ? FString::FromInt(D.StuckCountdown) : FString::Printf(TEXT("%.2f"), N[i].CostMalus), DbgVec(N[i].Pos) + FVector(0.5, 0.25, 0.5), bNext ? DbgYellow : DbgWhite, 0.32f, true);
			}
		});
	}
	void DbgNeighbors(const FDbgView& V) // NeighborsUpdateRenderer.java
	{
		const FMCDebugValueMaps* M = GMCDebugValues.Get(EMCDebugSub::NeighborUpdates); if (!M) return; const int32 Life = MCDebug_ExpireAfterTicks(EMCDebugSub::NeighborUpdates); TMap<FIntVector, FIntPoint> Last; // X = count, Y = age
		for (const FMCDebugValue& E : M->Events) { const int32 Age = Life - (int32)(E.ExpiresAt - V.Time); FIntPoint& L = Last.FindOrAdd(E.Pos, FIntPoint(0, MAX_int32)); if (Age == L.Y) ++L.X; else if (Age < L.Y) L = FIntPoint(1, Age); }
		for (const TPair<FIntVector, FIntPoint>& L : Last) { const FVector Pad(0.002 - 1.0 / (Life * 2) * L.Value.Y); V.G.Stroke(DbgVec(L.Key) - Pad, DbgVec(L.Key) + FVector(1.0) + Pad, DbgWhite); V.G.Text(FString::FromInt(L.Value.X), DbgVec(L.Key) + FVector(0.5), DbgWhite, 0.32f, false); }
	}
	void DbgWires(const FDbgView& V) // RedstoneWireOrientationsRenderer.java
	{
		static const FVector Dir[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
		V.Blocks(EMCDebugSub::RedstoneWireOrientations, [&](const FIntVector& P, const FMCDebugValue& D) { const FVector C = DbgVec(P) + FVector(0.5, -0.1, 0.5); V.G.Arrow(C, C + Dir[D.Front] * 0.5, DbgBlue); V.G.Arrow(C, C + Dir[D.Up] * 0.4, DbgRed); V.G.Arrow(C, C + Dir[D.Side] * 0.3, DbgYellow); });
	}
	void DbgStructures(const FDbgView& V) // StructureRenderer.java
	{
		const auto Box = [&V](const FMCDebugBox& B, uint32 C) { V.G.Stroke(DbgVec(B.Min), DbgVec(B.Max) + FVector(1.0), C); };
		V.Chunks(EMCDebugSub::Structures, [&](const FMCDebugValue& D) { for (const FMCDebugStructure& S : D.Structures) { Box(S.Box, DbgWhite); for (const FMCDebugBox& P : S.Pieces) Box(P, P.bStart ? DbgGreen : DbgBlue); } });
	}
	void DbgVillages(const FDbgView& V) { V.Blocks(EMCDebugSub::VillageSections, [&](const FIntVector& P, const FMCDebugValue&) { DbgCube(V.G, FIntVector((P.X >> 4) * 16 + 8, (P.Y >> 4) * 16 + 8, (P.Z >> 4) * 16 + 8), 0.0, DbgColor(0.15f, 0.2f, 1.0f, 0.2f)); }); } // VillageSectionsDebugRenderer.java
	void DbgBrains(const FDbgView& V) // BrainDebugRenderer.java
	{
		static int32 Selected = -1;
		V.Entities(EMCDebugSub::Brains, [&](const FMCEntityRecord& E, const FMCDebugValue& D)
		{
			if (FVector::DistSquared(GMCPlayer.Pos, E.GetRenderPos()) >= 900.0) return; const bool bSel = E.Eid == Selected; int32 Row = 0; const auto Say = [&](const FString& S, uint32 C, float Scale = 0.32f) { DbgOverMob(V.G, E, Row++, S, C, Scale); };
			Say(D.Name, DbgWhite, 0.48f);
			if (bSel)
			{
				Say(FString::Printf(TEXT("%s %d xp"), *D.Profession, D.Xp), DbgWhite); Say(FString::Printf(TEXT("health: %.1f / %.1f"), D.Health, D.MaxHealth), D.Health < D.MaxHealth ? DbgOrange : DbgWhite); if (!D.Inventory.IsEmpty()) Say(D.Inventory, DbgPink);
				for (const FString& S : D.Behaviors) Say(S, DbgCyan); for (const FString& S : D.Activities) Say(S, DbgGreen);
			}
			if (D.bWantsGolem) Say(TEXT("Wants Golem"), DbgOrange); if (!bSel) return;
			if (D.AngerLevel != -1) Say(FString::Printf(TEXT("Anger Level: %d"), D.AngerLevel), DbgPink); for (const FString& S : D.Gossips) Say(S, D.Name.IsEmpty() || S.StartsWith(D.Name, ESearchCase::CaseSensitive) ? DbgWhite : DbgOrange);
			for (int32 i = D.Memories.Num() - 1; i >= 0; --i) Say(D.Memories[i], DbgGray);
		});
		DbgLookedAt(V, Selected);
	}
	void DbgPoiInfo(const FDbgView& V) // PoiDebugRenderer.java
	{
		static const bool bBrain = MCDebug_Flag(TEXT("BRAIN")); const FIntVector Cam = DbgBlock(V.Cam); const uint32 Blue = DbgColor(0.3f, 0.2f, 0.2f, 1.0f);
		V.Blocks(EMCDebugSub::Pois, [&](const FIntVector& P, const FMCDebugValue& D)
		{
			if (!DbgNear(Cam, P, 30.0)) return; DbgCube(V.G, P, (double)0.05f, Blue); int32 Row = 0;
			if (bBrain)
			{
				TArray<FString> Own, May; V.Entities(EMCDebugSub::Brains, [&](const FMCEntityRecord& E, const FMCDebugValue& B) { if (B.PoiList.Contains(D.Pos)) Own.Add(DbgNameOf(E, true)); if (B.PotentialPois.Contains(D.Pos)) May.Add(DbgNameOf(E, true)); });
				DbgOverBlock(V.G, Own.Num() < 4 ? TEXT("Owners: ") + DbgList(Own) : FString::Printf(TEXT("%d ticket holders"), Own.Num()), D.Pos, Row++, DbgYellow); DbgOverBlock(V.G, May.Num() < 4 ? TEXT("Candidates: ") + DbgList(May) : FString::Printf(TEXT("%d potential owners"), May.Num()), D.Pos, Row++, DbgOrange);
			}
			DbgOverBlock(V.G, FString::Printf(TEXT("Free tickets: %d"), D.FreeTickets), D.Pos, Row++, DbgYellow); if (D.PoiType >= 0 && D.PoiType < (int32)UE_ARRAY_COUNT(GDbgPois)) DbgOverBlock(V.G, FString(TEXT("minecraft:")) + GDbgPois[D.PoiType], D.Pos, Row, DbgWhite);
		});
		TMap<FIntVector, TArray<FString>> Ghosts; V.Entities(EMCDebugSub::Brains, [&](const FMCEntityRecord&, const FMCDebugValue& B) { for (const FIntVector& P : B.PoiList) Ghosts.FindOrAdd(P).Add(B.Name); for (const FIntVector& P : B.PotentialPois) Ghosts.FindOrAdd(P).Add(B.Name); });
		for (const TPair<FIntVector, TArray<FString>>& H : Ghosts) if (!V.HasBlock(EMCDebugSub::Pois, H.Key) && DbgNear(Cam, H.Key, 30.0)) { DbgCube(V.G, H.Key, (double)0.05f, Blue); DbgOverBlock(V.G, DbgList(H.Value), H.Key, 0, DbgYellow); DbgOverBlock(V.G, TEXT("Ghost POI"), H.Key, 1, DbgRed); }
	}
	void DbgBees(const FDbgView& V) // BeeDebugRenderer.java
	{
		const FIntVector Cam = DbgBlock(V.Cam); const FMCDebugValueMaps* Goals = GMCDebugValues.Get(EMCDebugSub::GoalSelectors); const uint32 Blue = DbgColor(0.3f, 0.2f, 0.2f, 1.0f);
		const auto Where = [](const FMCEntityRecord& E, const FIntVector& P) { const double D = FVector::DistSquared(DbgVec(P) + FVector(0.5), E.GetRenderPos()); return FString::Printf(TEXT("%s (dist %.1f)"), *DbgShort(P), FMath::FloorToDouble(D * 10.0 + 0.5) / 10.0); };
		TMap<FIntVector, TArray<FString>> Flowers, Black, Out, Ghosts;
		V.Entities(EMCDebugSub::Bees, [&](const FMCEntityRecord& E, const FMCDebugValue& D)
		{
			const FString Name = DbgNameOf(E); if (D.bFlower) Flowers.FindOrAdd(D.Flower).AddUnique(Name); for (const FIntVector& P : D.BlacklistedHives) Black.FindOrAdd(P).Add(Name); if (D.bHive) { Out.FindOrAdd(D.Hive).Add(Name); if (!V.HasBlock(EMCDebugSub::BeeHives, D.Hive)) Ghosts.FindOrAdd(D.Hive).Add(Name); }
			if (FVector::DistSquared(GMCPlayer.Pos, E.GetRenderPos()) >= 900.0) return; int32 Row = 0; TArray<FString> Hives; for (const FIntVector& P : D.BlacklistedHives) Hives.Add(DbgLong(P)); const auto Opt = [](bool b, const FIntVector& P) { return b ? TEXT("Optional[") + DbgLong(P) + TEXT("]") : FString(TEXT("Optional.empty")); };
			DbgOverMob(V.G, E, Row++, FString::Printf(TEXT("DebugBeeInfo[hivePos=%s, flowerPos=%s, travelTicks=%d, blacklistedHives=%s]"), *Opt(D.bHive, D.Hive), *Opt(D.bFlower, D.Flower), D.TravelTicks, *DbgList(Hives)), DbgWhite, 0.48f); // the record's toString
			DbgOverMob(V.G, E, Row++, D.bHive ? TEXT("Hive: ") + Where(E, D.Hive) : FString(TEXT("No hive")), D.bHive ? DbgYellow : DbgPink); DbgOverMob(V.G, E, Row++, D.bFlower ? TEXT("Flower: ") + Where(E, D.Flower) : FString(TEXT("No flower")), D.bFlower ? DbgYellow : DbgPink);
			if (const FMCDebugValue* Goal = Goals ? Goals->Entities.Find(E.Eid) : nullptr) for (const FMCDebugGoal& L : Goal->Goals) if (L.bRunning) DbgOverMob(V.G, E, Row++, L.Name, DbgGreen);
			if (D.TravelTicks > 0) DbgOverMob(V.G, E, Row++, FString::Printf(TEXT("Travelling: %d ticks"), D.TravelTicks), D.TravelTicks < 2400 ? DbgGray : DbgOrange);
		});
		for (const TPair<FIntVector, TArray<FString>>& F : Flowers) { DbgOverBlock(V.G, DbgList(F.Value), F.Key, 1, DbgYellow); DbgOverBlock(V.G, TEXT("Flower"), F.Key, 2, DbgWhite); DbgCube(V.G, F.Key, (double)0.05f, DbgColor(0.3f, 0.8f, 0.8f, 0.0f)); }
		const auto Bees = [](const TArray<FString>* L) { if (!L || !L->Num()) return FString(TEXT("-")); if (L->Num() > 3) return FString::Printf(TEXT("%d bees"), L->Num()); TArray<FString> U; for (const FString& S : *L) U.AddUnique(S); return DbgList(U); };
		V.Blocks(EMCDebugSub::BeeHives, [&](const FIntVector& P, const FMCDebugValue& D)
		{
			if (!DbgNear(Cam, P, 30.0)) return; DbgCube(V.G, P, (double)0.05f, Blue); int32 Row = 0; if (const TArray<FString>* L = Black.Find(P)) DbgOverBlock(V.G, TEXT("Blacklisted by ") + Bees(L), P, Row++, DbgRed);
			DbgOverBlock(V.G, TEXT("Out: ") + Bees(Out.Find(P)), P, Row++, DbgGray); DbgOverBlock(V.G, D.Occupants == 0 ? FString(TEXT("In: -")) : D.Occupants == 1 ? FString(TEXT("In: 1 bee")) : FString::Printf(TEXT("In: %d bees"), D.Occupants), P, Row++, DbgYellow);
			DbgOverBlock(V.G, FString::Printf(TEXT("Honey: %d"), D.HoneyLevel), P, Row++, DbgOrange);
			const FString Block = D.BlockId >= 0 && D.BlockId < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GBlocks) ? MCLang(*(FString(TEXT("block.minecraft.")) + UTF8_TO_TCHAR(MCMenuRulesGen::GBlocks[D.BlockId]))) : FString(); DbgOverBlock(V.G, Block + (D.bSedated ? TEXT(" (sedated)") : TEXT("")), P, Row, DbgWhite);
		});
		for (const TPair<FIntVector, TArray<FString>>& H : Ghosts) if (DbgNear(Cam, H.Key, 30.0)) { DbgCube(V.G, H.Key, (double)0.05f, Blue); DbgOverBlock(V.G, DbgList(H.Value), H.Key, 0, DbgYellow); DbgOverBlock(V.G, TEXT("Ghost Hive"), H.Key, 1, DbgRed); }
	}
	void DbgRaids(const FDbgView& V) // RaidDebugRenderer.java
	{
		const FIntVector Cam = DbgBlock(V.Cam); V.Chunks(EMCDebugSub::Raids, [&](const FMCDebugValue& D) { for (const FIntVector& P : D.Raids) if (DbgNear(Cam, P, 160.0)) { DbgCube(V.G, P, 0.0, DbgColor(0.15f, 1.0f, 0.0f, 0.0f)); V.G.Text(TEXT("Raid center"), DbgVec(P) + FVector(0.5, 1.3, 0.5), DbgRed, 0.64f, true, 0.0f); } });
	}
	void DbgGoals(const FDbgView& V) // GoalSelectorDebugRenderer.java; the camera counts as standing at height 0
	{
		const FIntVector Cam(FMath::FloorToInt32(V.Cam.X), 0, FMath::FloorToInt32(V.Cam.Z));
		V.Entities(EMCDebugSub::GoalSelectors, [&](const FMCEntityRecord& E, const FMCDebugValue& D) { const FVector P = E.GetRenderPos(); const FIntVector B = DbgBlock(P); if (DbgNear(Cam, B, 160.0)) for (int32 i = 0; i < D.Goals.Num(); ++i) V.G.Text(D.Goals[i].Name, FVector(B.X + 0.5, P.Y + 2.0 + i * 0.25, B.Z + 0.5), D.Goals[i].bRunning ? DbgGreen : DbgGray, 0.32f, false); });
	}
	void DbgListeners(const FDbgView& V) // GameEventListenerRenderer.java
	{
		TArray<TPair<FVector, int32>> All; V.Blocks(EMCDebugSub::GameEventListeners, [&](const FIntVector& P, const FMCDebugValue& D) { All.Emplace(DbgVec(P) + FVector(0.5), D.ListenerRadius); }); V.Entities(EMCDebugSub::GameEventListeners, [&](const FMCEntityRecord& E, const FMCDebugValue& D) { All.Emplace(E.GetRenderPos(), D.ListenerRadius); });
		const uint32 Yellow = DbgColor(0.35f, 1.0f, 1.0f, 0.0f); for (const TPair<FVector, int32>& L : All) DbgSized(V.G, L.Key, FVector(L.Value * 2.0), Yellow); for (const TPair<FVector, int32>& L : All) DbgSized(V.G, L.Key + FVector(0, 0.5, 0), FVector(0.5, 1.0, 0.5), Yellow);
		for (const TPair<FVector, int32>& L : All) { V.G.Text(TEXT("Listener Origin"), L.Key + FVector(0, 1.8, 0), DbgWhite, 0.4f, false); V.G.Text(DbgLong(DbgBlock(L.Key)), L.Key + FVector(0, 1.5, 0), (uint32)-6959665, 0.4f, false); }
		if (const FMCDebugValueMaps* M = GMCDebugValues.Get(EMCDebugSub::GameEvents)) for (const FMCDebugValue& E : M->Events)
		{
			DbgSized(V.G, E.EventPos + FVector(0, 0.5, 0), FVector(0.4, 0.9, 0.4), DbgColor(0.2f, 1.0f, 1.0f, 1.0f)); if (E.EventType >= 0 && E.EventType < (int32)UE_ARRAY_COUNT(GDbgEvents)) V.G.Text(FString(TEXT("minecraft:")) + GDbgEvents[E.EventType], E.EventPos + FVector(0, 0.85, 0), (uint32)-7564911, 0.12f, false);
		}
	}
	void DbgBreezes(const FDbgView& V) // BreezeDebugRenderer.java
	{
		V.Entities(EMCDebugSub::Breezes, [&](const FMCEntityRecord& E, const FMCDebugValue& D)
		{
			if (D.bAttackTarget)
			{
				const bool bOwn = D.AttackTarget == V.Store.PlayerEid; const FMCEntityRecord* T = bOwn ? nullptr : V.Store.Find(D.AttackTarget);
				if (bOwn || T)
				{
					const FVector P = bOwn ? FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)V.Pt) : T->bHasOld ? FMath::Lerp(T->PosO, T->GetRenderPos(), (double)V.Pt) : T->GetRenderPos(), C = P + FVector(0, (double)0.01f, 0);
					V.G.Arrow(E.GetRenderPos(), P, 0xFF64FFFFu); V.G.Circle(C, 4.0, DbgGreen); V.G.Circle(C, 8.0, 0xFFFFA500u); V.G.Circle(C, 24.0, DbgRed);
				}
			}
			if (D.bJumpTarget) { V.G.Arrow(E.GetRenderPos(), DbgVec(D.JumpTarget) + FVector(0.5), 0xFFFF64FFu); DbgCube(V.G, D.JumpTarget, 0.0, DbgRed); }
		});
	}
	void DbgInside(const FDbgView& V) { V.Blocks(EMCDebugSub::EntityBlockIntersections, [&](const FIntVector& P, const FMCDebugValue& D) { DbgCube(V.G, P, (double)0.02f, D.Color); }); } // EntityBlockIntersectionDebugRenderer.java
}

void MCDebugRenderers_Draw(UWorld* W, float Partial)
{
	using FDraw = void (*)(const FDbgView&);
	static const TArray<FDraw> Active = [] // DebugRenderer.refreshRendererList (:28-138), in its order
	{
		TArray<FDraw> A; if (!FParse::Param(FCommandLine::Get(), TEXT("MC_DEBUG_ENABLED"))) return A;
		const TPair<const TCHAR*, FDraw> All[] = { { TEXT("PATHFINDING"), DbgPaths }, { TEXT("NEIGHBORSUPDATE"), DbgNeighbors }, { TEXT("EXPERIMENTAL_REDSTONEWIRE_UPDATE_ORDER"), DbgWires }, { TEXT("STRUCTURES"), DbgStructures }, { TEXT("VILLAGE_SECTIONS"), DbgVillages }, { TEXT("BRAIN"), DbgBrains }, { TEXT("POI"), DbgPoiInfo },
			{ TEXT("BEES"), DbgBees }, { TEXT("RAIDS"), DbgRaids }, { TEXT("GOAL_SELECTOR"), DbgGoals }, { TEXT("GAME_EVENT_LISTENERS"), DbgListeners }, { TEXT("BREEZE_MOB"), DbgBreezes }, { TEXT("ENTITY_BLOCK_INTERSECTION"), DbgInside } };
		for (const auto& R : All) if (MCDebug_Flag(R.Key)) A.Add(R.Value); return A;
	}();
	if (!Active.Num() || !W) return; const UMCConnection* Conn = MCSound_Connection(); FMCGizmoDraw G; if (!Conn || !G.Begin(W)) return;
	const FDbgView V{ G, Conn->EntityStore, FVector(G.Cam.X, G.Cam.Z, G.Cam.Y) / 100.0, Partial, FMCEnvironment::Get().GetGameTime() }; for (const FDraw D : Active) D(V); G.End(W, 0);
}
