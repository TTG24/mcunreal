// MCDebugOverlays.cpp — port of c264 renderer/debug WaterDebugRenderer.java, HeightMapRenderer.java,
// SolidFaceRenderer.java, CollisionBoxRenderer.java, LightDebugRenderer.java, LightSectionDebugRenderer.java
// and SupportBlockRenderer.java. PMC actor/section setup, Ue/Line/Cuboid and the camera/Org/Half math
// follow MCChunkBorders.cpp (:24-34, :43-65, :113-117); the billboard text follows MCSpecialBlocks.cpp
// DrawText (:159-176) and GizmoFeatureRenderer.buildTexts (:37-68); the collision shape specials mirror
// FMCPlayerPhysics::CollisionShape (MCPhysics.cpp:217-234) via the MCActions.cpp :823-855 port (K.bShift
// is private, the public bCrouching stands in).
#include "Render/MCDebugOverlays.h"
#include "Gui/MCEnvAttributeScreen.h"
#include "Gui/MCHud.h"
#include "Net/MCServerPacks.h"
#include "Render/MCSectionGraph.h"
#include "World/MCWorldManager.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h" // MCEntity_Box (MCBabyDims.h:33), MCEntity_WorldBox (:41)
#include "Entity/MCEntityKeys.generated.h" // MCKey::Entity::DATA_SHARED_FLAGS_ID (MCEntityHitboxes.cpp:50)
#include "Entity/MCEntityMotion.h" // FMCEntityMotion (MCEntityMotion.h:13-24), MCMotion_OnPos (:49)
#include "Entity/MCModelDraw.h" // FMCModelMesh (MCModelDraw.h:8), MCWorldTextureMaterial (:33)
#include "GameFramework/PlayerController.h"
#include "Generated/MCFont.generated.h" // MCGFont glyphs (MCSpecialBlocks.cpp:163)
#include "Gui/MCDebugOptionsScreen.h" // GMCDebugEntries.IsEnabledByStatus (MCDebugOptionsScreen.h:49)
#include "Net/MCChunk.h" // FMCChunk::GetMotionHeight/GetBlockStateId (MCChunk.h:190-196, :243-250); pulls in Generated/MCWea.generated.h (MCChunk.h:11)
#include "Net/MCConnection.h" // UMCConnection::GetBlockStateAt (:202), Chunks (:290), JoinGameSeaLevel (:257)
#include "Player/MCPhysics.h" // GMCPlayer, FMCPhysicsData, FMCVoxelShape, FMCPhysWorld (MCChunkBorders.cpp:11)
#include "Player/MCSolids.h" // MCSolids_Fill (MCSolids.h:5)
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h" // MCSound_Connection (MCSoundLoops.h:29)
#include "World/MCEnvironment.h" // FMCEnvironment::Get().MinY (MCChunkBorders.cpp:13)

namespace
{
	// ARGB int -> FColor(R, G, B, A), MCChunkBorders.cpp:21. Water fill 0x2600FF00 = colorFromFloat
	// (0.15F, 0, 1, 0) (WaterDebugRenderer.java:37); water text -16777216 = 0xFF000000 black (:48);
	// heightmap 0xFF004C4C = colorFromFloat(1.0F, 0, 0.3, 0.3) (HeightMapRenderer.java:52, :67); solid
	// faces -2130771968 = 0x80FF0000 (SolidFaceRenderer.java:38); collision stroke -1 = 0xFFFFFFFF white
	// (CollisionBoxRenderer.java:37).
	FColor MCOverlayARGB(int32 C) { return FColor((uint8)((C >> 16) & 0xFF), (uint8)((C >> 8) & 0xFF), (uint8)(C & 0xFF), (uint8)((C >> 24) & 0xFF)); }

	// HeightMapRenderer.getColor(type) (:61-70) as colorFromFloat(1.0F, ...) ARGB ints (:52): channels are
	// Mth.floor(v*255) (ARGB.java:341-343) — 0.7 -> 178 (0xB2), 0.3 -> 76 (0x4C), 0.5 -> 127 (0x7F).
	// Indexed by Heightmap.Type id == ordinal (Heightmap.java:149-159).
	int32 GMCHeightmapColor(int32 Type)
	{
		switch (Type)
		{
			case 0: return (int32)0xFFFFFF00u; // WORLD_SURFACE_WG (1, 1, 0) (:63)
			case 1: return (int32)0xFF00B200u; // WORLD_SURFACE (0, 0.7, 0) (:65)
			case 2: return (int32)0xFFFF00FFu; // OCEAN_FLOOR_WG (1, 0, 1) (:64)
			case 3: return (int32)0xFF00007Fu; // OCEAN_FLOOR (0, 0, 0.5) (:66)
			case 4: return (int32)0xFF004C4Cu; // MOTION_BLOCKING (0, 0.3, 0.3) (:67)
			default: return (int32)0xFF007F7Fu; // MOTION_BLOCKING_NO_LEAVES (0, 0.5, 0.5) (:68)
		}
	}

	// One PMC actor + component for the seven overlays, MCChunkBorders.cpp:24-34 pattern. Mesh sections:
	// 0 water fill, 1 water text, 2 heightmap, 3 solid faces, 4 collision stroke, 5 light numbers,
	// 6 sky light sections, 7 supporting-block strokes.
	UProceduralMeshComponent* MCOverlayComponent(UWorld* W, const FVector& Org)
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

	// One box of a VoxelShape: VoxelShape.forAllBoxes/toAabbs (VoxelShape.java:117-134) grid index pairs
	// turned into world corner pairs.
	struct MCOverlayBox { FVector Lo, Hi; };

	// BitSetDiscreteVoxelShape.forAllBoxes with mergeNeighbors = true (BitSetDiscreteVoxelShape.java:
	// 160-200) on a mutable clone of the bits (:161), consumed through VoxelShape.forAllBoxes (:117-128)
	// with the C[axis] coords; P's FMCVoxelShape is exactly that bit layout (MCPhysics.h:9-23).
	void MCOverlayBoxify(const FMCVoxelShape& S, TArray<MCOverlayBox>& Out)
	{
		const int32 NX = S.C[0].Num() - 1, NY = S.C[1].Num() - 1, NZ = S.C[2].Num() - 1;
		if (NX < 1 || NY < 1 || NZ < 1) return; // IsEmpty (MCPhysics.h:19)
		const int32 Total = NX * NY * NZ;
		TArray<uint8> B = S.Bits; // Java clones the storage (:161) and clears bits as it merges
		auto Idx = [&](int32 X, int32 Y, int32 Z) { return (X * NY + Y) * NZ + Z; }; // getIndex (:71-73)
		auto Full = [&](int32 X, int32 Y, int32 Z) // isFullWide (DiscreteVoxelShape.java:66-72): out-of-range axes are false
		{
			if (X < 0 || Y < 0 || Z < 0 || X >= NX || Y >= NY || Z >= NZ) return false;
			const int32 I = Idx(X, Y, Z); if (I >> 3 >= B.Num()) return false;
			return ((B[I >> 3] >> (I & 7)) & 1) != 0;
		};
		auto ClearZ = [&](int32 StartZ, int32 EndZ, int32 X, int32 Y) { for (int32 I = Idx(X, Y, StartZ); I < Idx(X, Y, EndZ); ++I) if (I >> 3 < B.Num()) B[I >> 3] &= (uint8)~(1 << (I & 7)); }; // clearZStrip (:216-218): BitSet.clear(getIndex(startZ), getIndex(endZ)) clears [from, to)
		auto StripFull = [&](int32 StartZ, int32 EndZ, int32 X, int32 Y) -> bool // isZStripFull (:202-204): nextClearBit(getIndex(x, y, startZ)) >= getIndex(x, y, endZ)
		{
			if (X >= NX || Y >= NY) return false;
			int32 I = Idx(X, Y, StartZ);
			while (I < Total && ((B[I >> 3] >> (I & 7)) & 1)) ++I; // BitSet.nextClearBit: bitsSize when no clear bit left
			return I >= Idx(X, Y, EndZ);
		};
		auto RectFull = [&](int32 StartX, int32 EndX, int32 StartZ, int32 EndZ, int32 Y) -> bool // isXZRectangleFull (:206-214)
		{
			for (int32 X = StartX; X < EndX; ++X) if (!StripFull(StartZ, EndZ, X, Y)) return false;
			return true;
		};
		for (int32 Y = 0; Y < NY; ++Y) for (int32 X = 0; X < NX; ++X) // :165-166
		{
			int32 LastStartZ = -1;
			for (int32 Z = 0; Z <= NZ; ++Z) // :167: z runs up to and including zSize
			{
				if (Full(X, Y, Z)) { if (LastStartZ == -1) LastStartZ = Z; } // mergeNeighbors (:169-172)
				else if (LastStartZ != -1)
				{
					int32 EndX = X, EndY = Y;
					ClearZ(LastStartZ, Z, X, Y); // :179
					while (StripFull(LastStartZ, Z, EndX + 1, Y)) { ClearZ(LastStartZ, Z, EndX + 1, Y); ++EndX; } // :181-184
					while (RectFull(X, EndX + 1, LastStartZ, Z, EndY + 1)) { for (int32 CX = X; CX <= EndX; ++CX) ClearZ(LastStartZ, Z, CX, EndY + 1); ++EndY; } // :186-192
					Out.Add({ FVector(S.C[0][X], S.C[1][Y], S.C[2][LastStartZ]), FVector(S.C[0][EndX + 1], S.C[1][EndY + 1], S.C[2][Z]) }); // consume (:194) through forAllBoxes (:123-125)
					LastStartZ = -1; // :195
				}
			}
		}
	}

	// Shapes.joinIsNotEmpty(shape, Shapes.create(box), AND) approximation used by BlockCollisions.java
	// :100: both shapes are unions of grid cells, so they intersect iff some cell of one strictly
	// overlaps the box (cell scan as MCActions.cpp:844-853).
	bool MCOverlayOverlapsBox(const FMCVoxelShape& S, const FVector& Off, const FBox3d& B)
	{
		if (S.IsEmpty() || S.C[1].Num() < 2 || S.C[2].Num() < 2) return false;
		const int32 NX = S.C[0].Num() - 1, NY = S.C[1].Num() - 1, NZ = S.C[2].Num() - 1;
		for (int32 I = 0; I < NX * NY * NZ; ++I)
		{
			if (I >> 3 >= S.Bits.Num() || !((S.Bits[I >> 3] >> (I & 7)) & 1)) continue;
			const int32 CX = I / (NY * NZ), CY = (I / NZ) % NY, CZ = I % NZ;
			const double X0 = Off.X + S.C[0][CX], X1 = Off.X + S.C[0][CX + 1];
			const double Y0 = Off.Y + S.C[1][CY], Y1 = Off.Y + S.C[1][CY + 1];
			const double Z0 = Off.Z + S.C[2][CZ], Z1 = Off.Z + S.C[2][CZ + 1];
			if (X0 < B.Max.X && B.Min.X < X1 && Y0 < B.Max.Y && B.Min.Y < Y1 && Z0 < B.Max.Z && B.Min.Z < Z1) return true;
		}
		return false;
	}

	// LevelLightEngine.getDebugSectionType (LevelLightEngine.java:114-124) -> SectionState.type
	// (LayerLightSectionStorage.java:314-320) for the SKY layer: 0 = LIGHT_AND_DATA, 1 = LIGHT_ONLY,
	// 2 = EMPTY (SectionType.display "0"/"1"/"2", LayerLightSectionStorage.java:323-337). A chunk that
	// was never sent has no sections in storage (sectionStates.get -> 0 -> EMPTY,
	// LayerLightSectionStorage.java:283-285); an out-of-range padded light index likewise. P's
	// FMCSectionLight mirrors the packet states (MCChunk.h:152-157), light index L = sectionY -
	// MinSectionY + 1 (MCChunk.h:261-267).
	int32 MCLight_SectionType(UMCConnection* Conn, int32 SX, int32 SY, int32 SZ)
	{
		const FMCChunk* Ch = Conn->Chunks.Find((((int64)SX) << 32) | (uint32)SZ); // SX/SZ are section = chunk coordinates already
		if (!Ch) return 2;
		const int32 L = SY - Ch->MinSectionY + 1;
		if (!Ch->SkyLight.IsValidIndex(L)) return 2;
		const FMCSectionLight& SL = Ch->SkyLight[L];
		if (SL.bHasData) return 0;
		return SL.bPresent ? 1 : 2;
	}

	// CollisionGetter.findSupportingBlock (CollisionGetter.java:146-161) duplicate: MCMotion_ScanSupport
	// (MCEntityMotion.cpp:22-41) is file-static there, block states come from the connection.
	void MCSup_ScanSupport(UMCConnection* Conn, const FBox3d& B, const FVector& Center, bool& bFound, FIntVector& Best)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const int32 Y = FMath::FloorToInt32(B.Min.Y - 1.0E-6); // testArea slab [minY - 1e-6, minY] (Entity.java:706-707)
		bFound = false; Best = FIntVector::ZeroValue; double BestDist = TNumericLimits<double>::Max();
		for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::CeilToInt32(B.Max.X) - 1; ++X)
		for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::CeilToInt32(B.Max.Z) - 1; ++Z)
		{
			const FMCPhysState& S = D.State(Conn->GetBlockStateAt(X, Y, Z));
			const FMCVoxelShape& Sh = D.Shape(S.Collision);
			if (Sh.IsEmpty()) continue;
			const int32 NY = Sh.C[1].Num() - 1;
			if (NY > 0 && !Sh.IsFull(0, NY - 1, 0)) continue; // shape must reach the block top (MCEntityMotion.cpp:33-34)
			const FVector C(X + 0.5, Y + 0.5, Z + 0.5);
			const double Dist = FVector::DistSquared(C, Center); // pos.distToCenterSqr(source.position()) (CollisionGetter.java:153)
			if (Dist < BestDist || (Dist == BestDist && (!bFound || Best.X > X || (Best.X == X && (Best.Y > Y || (Best.Y == Y && Best.Z > Z)))))) // :154 tie: lexicographically smaller
			{ bFound = true; BestDist = Dist; Best = FIntVector(X, Y, Z); }
		}
	}

	// java.lang.Double.toString of entity.getId() + 0.132453657 (SupportBlockRenderer.java:66; the literal
	// has no f suffix, int + double promotes to double): shortest decimal that round-trips, decimal
	// notation for 1e-3 <= |v| < 1e7 with at least one digit after the point, else d.dddEn scientific
	// (exponent without sign padding, e.g. "1.0E8").
	FString MCSup_DoubleStr(double V)
	{
		if (V == 0.0) return TEXT("0.0");
		const double AV = V < 0.0 ? -V : V;
		FString S;
		if (AV >= 1.0E-3 && AV < 1.0E7)
		{
			for (int32 F = 0; F <= 16; ++F) // fewest fractional digits that round-trip
			{
				S = FString::Printf(TEXT("%.*f"), F, AV);
				if (FCString::Atod(*S) == AV) break;
			}
			const int32 Dot = S.Find(TEXT("."), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			if (Dot != INDEX_NONE) { while (S.Len() > Dot + 2 && S[S.Len() - 1] == TEXT('0')) S.LeftChopInline(1); } // keep >= 1 fractional digit ("100.0")
			else S += TEXT(".0");
		}
		else
		{
			for (int32 P = 1; P <= 17; ++P) // fewest significant digits that round-trip
			{
				S = FString::Printf(TEXT("%.*e"), P - 1, AV);
				if (FCString::Atod(*S) == AV) break;
			}
			const int32 EPos = S.Find(TEXT("e"), ESearchCase::IgnoreCase);
			const FString Mant = S.Left(EPos), ExpS = S.Mid(EPos + 1);
			const int32 Dot = Mant.Find(TEXT("."), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			if (Dot != INDEX_NONE) { FString M = Mant; while (M.Len() > Dot + 2 && M[M.Len() - 1] == TEXT('0')) M.LeftChopInline(1); S = FString::Printf(TEXT("%sE%d"), *M, FCString::Atoi(*ExpS)); } // "+08" -> 8
			else S = FString::Printf(TEXT("%s.0E%d"), *Mant, FCString::Atoi(*ExpS));
		}
		return V < 0.0 ? TEXT("-") + S : S;
	}

	// String.hashCode (SupportBlockRenderer.java:66): h = 31 * h + char with int32 wrap.
	int32 MCSup_StrHash(const FString& S)
	{
		uint32 H = 0; for (const TCHAR Ch : S) H = 31u * H + (uint32)Ch; return (int32)H;
	}

	// getBias (SupportBlockRenderer.java:65-67): 0.02 * (String.valueOf(getId() + 0.132453657).hashCode() % 1000) / 1000.0;
	// Java % keeps the dividend's sign like C++ (a negative hash gives a negative bias).
	double MCSup_GetBias(int32 Eid)
	{
		return 0.02 * (double)(MCSup_StrHash(MCSup_DoubleStr((double)Eid + 0.132453657)) % 1000) / 1000.0;
	}

	// isInvisible (SupportBlockRenderer.java:47) = Entity.isInvisible (Entity.java:2838-2840): shared flag
	// 5 (bit 32); MCHbInvisible pattern (MCEntityHitboxes.cpp:48-52). Records without the synced key keep
	// the default false.
	bool MCSup_Invisible(const FMCEntityRecord& E)
	{
		const FMCMetaValue* F = E.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID);
		return F && (F->IntVal & 32) != 0;
	}

	// checkSupportingBlock state Java keeps per Entity between ticks (Entity.java:704-724 fields
	// mainSupportingBlockPos / onGroundNoBlocks); FMCEntityRecord has no counterpart, so the overlay
	// keeps its own per entity id.
	struct FMCOverlaySup
	{
		bool bHasSupport = false, bOnGroundNoBlocks = false;
		FIntVector Support = FIntVector::ZeroValue;
	};

	// checkSupportingBlock (Entity.java:704-724) over the MCSup_ScanSupport duplicate. Move is null for
	// remote entities (setOnGround(packet.onGround()) passes no movement, Entity.java:685-688, so :711-715
	// is skipped and a stale support can survive one refresh), deltaMovement for the client-controlled
	// player (:1582-1589).
	void MCSup_CheckSupport(UMCConnection* Conn, FMCOverlaySup& ST, const FBox3d& Box, const FVector& Center, bool bOnGround, const FVector* Move)
	{
		if (!bOnGround) { ST.bOnGroundNoBlocks = false; ST.bHasSupport = false; return; } // :718-722
		bool bFound = false; FIntVector Best = FIntVector::ZeroValue;
		MCSup_ScanSupport(Conn, Box, Center, bFound, Best); // :706-708 testArea + findSupportingBlock
		bool bScanEmpty = !bFound;
		if (bFound) { ST.bHasSupport = true; ST.Support = Best; } // :709-710 present -> main = scan
		else if (ST.bOnGroundNoBlocks) ST.bHasSupport = false; // :709-710 onGroundNoBlocks -> main = the empty scan
		else if (Move) // :711-715 movement != null: re-scan the slab shifted back by the movement
		{
			const FVector Back(-Move->X, 0.0, -Move->Z);
			const FBox3d Shifted(Box.Min + Back, Box.Max + Back); // testArea.move(-movement.x, 0.0, -movement.z) (:712)
			MCSup_ScanSupport(Conn, Shifted, Center, bFound, Best);
			ST.bHasSupport = bFound; if (bFound) ST.Support = Best; bScanEmpty = !bFound; // :713-714 main = rescan
		}
		ST.bOnGroundNoBlocks = bScanEmpty; // :717 onGroundNoBlocks = supportingBlock.isEmpty()
	}
}

void MCDebugOverlays_Draw(UWorld* W)
{
	// The seven F3+F6 entries (MCDebugOptionsScreen.cpp:63-68, :71); section per overlay: water 0 (fill) +
	// 1 (text), heightmap 2, solid faces 3, collision stroke 4, light numbers 5, sky light sections 6,
	// supporting blocks 7. The light renderer is ONE instance gated by the two light entries
	// (DebugRenderer.java:71-81).
	const bool bBlockLight = GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_block_light_levels")); // MCDebugOptionsScreen.cpp:67
	const bool bSkyLightEntry = GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_sky_light_levels")); // MCDebugOptionsScreen.cpp:68
	const bool bOn[7] = { GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_water_levels")), GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_heightmap")), GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_solid_faces")), GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_collision_boxes")), bBlockLight || bSkyLightEntry, GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_sky_light_sections")), GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_entity_supporting_blocks")) };
	static bool bWas[7] = { false, false, false, false, false, false, false }; static FVector GOOrg = FVector::ZeroVector;
	static const int32 SecA[7] = { 0, 2, 3, 4, 5, 6, 7 }, SecB[7] = { 1, 2, 3, 4, 5, 6, 7 };
	UProceduralMeshComponent* Mesh0 = W ? MCOverlayComponent(W, GOOrg) : nullptr; // toggle-off clears the sections (MCChunkBorders.cpp:40-41)
	if (Mesh0) for (int32 i = 0; i < 7; ++i) if (!bOn[i] && bWas[i]) { for (int32 s = SecA[i]; s <= SecB[i]; ++s) Mesh0->ClearMeshSection(s); bWas[i] = false; }
	const bool bMore[5] = { GMCDebugEntries.IsEnabledByStatus(TEXT("chunk_section_paths")), GMCDebugEntries.IsEnabledByStatus(TEXT("chunk_section_visibility")), GMCDebugEntries.IsEnabledByStatus(TEXT("chunk_section_octree")), GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_chunks_on_server")), GMCDebugEntries.IsEnabledByStatus(TEXT("visualize_environment_attribute")) && !GMCEnvAttrSelected.IsEmpty() && !GMCHud.bReducedDebug };
	const bool bAnyMore = bMore[0] || bMore[1] || bMore[2] || bMore[3] || bMore[4]; static bool bMoreWas = false; if (Mesh0 && bMoreWas && !bAnyMore) { Mesh0->ClearMeshSection(8); Mesh0->ClearMeshSection(9); bMoreWas = false; }
	if (!bAnyMore && !bOn[0] && !bOn[1] && !bOn[2] && !bOn[3] && !bOn[4] && !bOn[5] && !bOn[6]) return;
	if (!W) return;
	UMCConnection* Conn = MCSound_Connection(); if (!Conn) return; // MCEntityHitboxes.cpp:73
	const APlayerController* PC = W->GetFirstPlayerController(); if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(); const FVector Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector(); // MCChunkBorders.cpp:44
	const FVector Org(FMath::FloorToDouble(Cam.X / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Y / 1600.0) * 1600.0, 0); // MCChunkBorders.cpp:45
	int32 Vw = 1280, Vh = 720; PC->GetViewportSize(Vw, Vh);
	const double Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / Vw * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)); // MCChunkBorders.cpp:47
	const FVector CamMC = GMCPlayer.CameraPos(0.0f); // Java camX/camY/camZ (HeightMapRenderer.java:34, SolidFaceRenderer.java:29); view bobbing not included
	const double Now = FPlatformTime::Seconds();
	auto Ue = [&](const FVector& P) { return (FVector(P.X, P.Z, P.Y) * 100.0 - Cam) * (255.0 / 256.0); }; // MCChunkBorders.cpp:49
	auto Line = [&](FMCModelMesh& M, FVector A, FVector B, int32 Col) // MCChunkBorders.cpp:50-59
	{
		A = Ue(A); B = Ue(B); double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
		if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
		const FVector Sd = FVector::CrossProduct(B - A, A).GetSafeNormal(); const int32 V = M.P.Num(); const FVector Bs = Cam - Org;
		M.P.Append({ A + Sd * (Half * Da) + Bs, A - Sd * (Half * Da) + Bs, B - Sd * (Half * Db) + Bs, B + Sd * (Half * Db) + Bs });
		M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
		const FColor C = MCOverlayARGB(Col);
		for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(C); }
	};
	auto Quad4 = [&](FMCModelMesh& M, FVector A, FVector B, FVector C, FVector D, int32 Col) // one Gizmos fill quad; both windings so the one-sided beacon material shows from either side
	{
		const int32 V = M.P.Num();
		const FVector Bs = Cam - Org; M.P.Append({ Ue(A) + Bs, Ue(B) + Bs, Ue(C) + Bs, Ue(D) + Bs }); // blocks -> this mesh, like Line
		M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
		const FColor FC = MCOverlayARGB(Col);
		for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(FC); }
	};
	auto Cuboid = [&](FMCModelMesh& M, FVector Lo, FVector Hi, int32 Col) // Gizmos.cuboid stroke: the 12 box edges (MCChunkBorders.cpp:60-65)
	{
		const FVector P[8] = { { Lo.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Lo.X, Hi.Y, Lo.Z }, { Lo.X, Lo.Y, Hi.Z }, { Hi.X, Lo.Y, Hi.Z }, { Hi.X, Hi.Y, Hi.Z }, { Lo.X, Hi.Y, Hi.Z } };
		static const int32 Edges[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
		for (const auto& E : Edges) Line(M, P[E[0]], P[E[1]], Col);
	};
	auto FillCuboid = [&](FMCModelMesh& M, FVector Lo, FVector Hi, int32 Col) // CuboidGizmo.java:16-24: the six fill quads in Java order
	{
		const double x0 = Lo.X, y0 = Lo.Y, z0 = Lo.Z, x1 = Hi.X, y1 = Hi.Y, z1 = Hi.Z;
		Quad4(M, { x1, y0, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x1, y0, z1 }, Col); // +X (:18)
		Quad4(M, { x0, y0, z0 }, { x0, y0, z1 }, { x0, y1, z1 }, { x0, y1, z0 }, Col); // -X (:19)
		Quad4(M, { x0, y0, z0 }, { x0, y1, z0 }, { x1, y1, z0 }, { x1, y0, z0 }, Col); // -Z (:20)
		Quad4(M, { x0, y0, z1 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z1 }, Col); // +Z (:21)
		Quad4(M, { x0, y1, z0 }, { x0, y1, z1 }, { x1, y1, z1 }, { x1, y1, z0 }, Col); // +Y (:22)
		Quad4(M, { x0, y0, z0 }, { x1, y0, z0 }, { x1, y0, z1 }, { x0, y0, z1 }, Col); // -Y (:23)
	};
	// Gizmos.billboardText (WaterDebugRenderer.java:47): GizmoFeatureRenderer.buildTexts (:37-68) —
	// translate(pos - cameraPos), rotate to face the camera, scale style scale() / 16 world units per font
	// px (:48; TextGizmo.DEFAULT_SCALE 0.32, TextGizmo.java:21; LightDebugRenderer.java:48 withScale(4.8F)),
	// centered fontX = -width/2.0F float (:51), render light 15 -> L (240, 240) (:62). World space, so the
	// scale is constant: K = (Scale / 16) * 100 * 255/256 UE gizmo units per px. Glyph quads/UVs/advances
	// as MCSpecialBlocks.cpp:163-175.
	auto Billboard = [&](FMCModelMesh& M, const FString& S, const FVector& P, int32 Col, float Scale = 0.32f)
	{
		FVector A = Ue(P); const double Da = A | Fwd; if (Da < 5.0) return; // near clip like Point (MCEntityHitboxes.cpp:99)
		const FVector Cn = A + (Cam - Org);
		const FVector Rt = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal(), U0 = FVector::CrossProduct(Fwd, Rt); // camera right / up
		const double K = ((double)Scale / 16.0) * 100.0 * (255.0 / 256.0);
		float X = -(float)MCGFont::GFontWidth(*S) / 2.0f; // centered (:51)
		for (const TCHAR Ch : S)
		{
			const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch); if (!G) { X += 6; continue; } // MCSpecialBlocks.cpp:163
			if (G->Kind != MCGFont::FONT_GLYPH_BITMAP) { X += G->Advance; continue; } // space: advance only (:164, :175)
			const float X0 = X, Y0 = (float)G->Top, X1 = X + (float)G->W, Y1 = Y0 + (float)G->H; // glyph cell px, y down (MCSpecialBlocks.cpp:168)
			const int32 V = M.P.Num();
			// Java font y-down * the negative scale -> world y along -U0 (GizmoFeatureRenderer.java:48)
			M.P.Append({ Cn + Rt * (X0 * K) - U0 * (Y0 * K), Cn + Rt * (X0 * K) - U0 * (Y1 * K), Cn + Rt * (X1 * K) - U0 * (Y1 * K), Cn + Rt * (X1 * K) - U0 * (Y0 * K) });
			M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 }); // MCSpecialBlocks.cpp:170
			M.UV.Append({ FVector2D(G->U0, 1 - G->V0), FVector2D(G->U0, 1 - G->V1), FVector2D(G->U1, 1 - G->V1), FVector2D(G->U1, 1 - G->V0) });
			const FColor FC = MCOverlayARGB(Col);
			for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.L.Add(FVector2D(240, 240)); M.C.Add(FC); } // light 15 (:62)
			X += G->Advance; // MCSpecialBlocks.cpp:175
		}
	};
	auto Section = [&](int32 Sec, const FMCModelMesh& M) // write one overlay's mesh; empty -> cleared (MCChunkBorders.cpp:113-117)
	{
		if (!Mesh0) return;
		if (!M.P.Num()) { Mesh0->ClearMeshSection(Sec); return; }
		Mesh0->SetTranslucentSortPriority(1); // MCChunkBorders.cpp:115
		Mesh0->CreateMeshSection(Sec, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false);
		Mesh0->SetMaterial(Sec, Sec == 1 || Sec == 5 || Sec == 9 ? MCWorldTextureMaterial(TEXT("mcfont"), false) : MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true)); // text (water 1, light numbers 5) on the opaque cutout font atlas, the rest like MCChunkBorders.cpp:116
	};

	if (bAnyMore) // ChunkCullingDebugRenderer, OctreeDebugRenderer, ChunkDebugRenderer, EnvironmentAttributeDebugRenderer: section 8 lines and fills, 9 text
	{
		FMCModelMesh G, T; const UMCConnection* Cn = MCSound_Connection(); const UMCWorldManager* WM = W->GetSubsystem<UMCWorldManager>(); const FVector EyeMC = FVector(Cam.X, Cam.Z, Cam.Y) / 100.0;
		if (Cn && WM && (bMore[0] || bMore[1] || bMore[2]))
		{
			const FMCViewPlanes View = MCDebug_ViewPlanes(PC, EyeMC); const TMap<FIntVector, FMCSectionNode>& Nodes = MCSectionGraph::Update(*Cn, *WM, View);
			static const FVector Dir[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
			if (bMore[0] || bMore[1]) for (const auto& KV : Nodes)
			{
				const FMCSectionNode& N = KV.Value; const FVector O = FVector(KV.Key) * 16.0, Mid = O + FVector(8.0); if (!N.bFilled || !View.Test(O, O + FVector(16.0))) continue;
				if (bMore[0])
				{
					const FColor C = N.Step ? FLinearColor::MakeFromHSV8((uint8)((int32)(N.Step / 50.0f * 255.0f) & 255), 230, 230).ToFColor(false) : FColor::Black; const int32 Col = (int32)(0xFF000000u | (uint32)C.R << 16 | (uint32)C.G << 8 | C.B);
					for (int32 i = 0; i < 6; ++i) if (N.Source >> i & 1) Line(G, Mid, Mid - Dir[i] * 16.0, Col);
				}
				if (bMore[1])
				{
					int32 Shut = 0; for (int32 a = 0; a < 6; ++a) for (int32 b = 0; b < 6; ++b) if (!MCSectionGraph::CanSee(N, a, b)) { ++Shut; Line(G, Mid + Dir[a] * 8.0, Mid + Dir[b] * 8.0, (int32)0xFFFF0000u); }
					if (Shut) FillCuboid(G, O + FVector(0.5), O + FVector(15.5), (int32)0x33E5E500u); // colorFromFloat(0.2, 0.9, 0.9, 0)
				}
			}
			if (bMore[2])
			{
				TArray<FMCOctNode> Oct; MCSectionGraph::Octree(View, Oct); int32 Count = 0;
				for (const FMCOctNode& N : Oct)
				{
					if (N.Size == 1) Billboard(T, FString::FromInt(++Count), (N.Lo + N.Hi) * 0.5, N.bClose ? -16711936 : -1, 4.8f);
					const auto Part = [&N](float M) { return (uint32)FMath::FloorToInt32((FMath::Frac(M * (float)(N.Size + 5)) * 0.9f + 0.1f) * 255.0f); }; Cuboid(G, N.Lo + FVector(0.1 * N.Depth), N.Hi - FVector(0.1 * N.Depth), (int32)((N.bFull ? 102u : 255u) << 24 | Part(0.3f) << 16 | Part(0.8f) << 8 | Part(0.5f)));
				}
			}
		}
		if (Cn && bMore[3] && GMCServerPacks.ServerKey == MCOwnWorldKey()) // the own server is a separate program: only the client's half of each text is known
		{
			const int32 CX = FMath::FloorToInt32(EyeMC.X) >> 4, CZ = FMath::FloorToInt32(EyeMC.Z) >> 4;
			for (int32 x = CX - 12; x <= CX + 12; ++x) for (int32 z = CZ - 12; z <= CZ + 12; ++z) Billboard(T, Cn->Chunks.Contains(UMCWorldManager::ChunkKey(x, z)) ? TEXT("Client: ") : TEXT("Client: 0n/a"), FVector(x * 16 + 8, EyeMC.Y * 0.85, z * 16 + 8), -1, 2.4f);
		}
		if (Cn && bMore[4])
		{
			struct FCell { FIntVector P; int32 Col; }; static TArray<FCell> Cells; static FIntVector At(MAX_int32); static int64 When = MIN_int64; static FString Which; const FMCEnvironment& Env = FMCEnvironment::Get();
			const FIntVector Now3(FMath::FloorToInt32(EyeMC.X), FMath::FloorToInt32(EyeMC.Y) - 1, FMath::FloorToInt32(EyeMC.Z)); const TArray<TPair<FString, FNbtTag>>* Reg = Cn->Registries.Find(TEXT("minecraft:worldgen/biome"));
			if (Reg && (At != Now3 || When != Env.GetGameTime() || Which != GMCEnvAttrSelected))
			{
				At = Now3; When = Env.GetGameTime(); Which = GMCEnvAttrSelected; Cells.Reset(); const FString Name = Which.StartsWith(TEXT("minecraft:visual/")) ? Which.Mid(17) : Which; const FMCChunk* Last = nullptr;
				const auto BiomeAt = [&](int32 X, int32 Y, int32 Z) -> const FString* { if (!Last || Last->ChunkX != X >> 4 || Last->ChunkZ != Z >> 4) Last = Cn->Chunks.Find(UMCWorldManager::ChunkKey(X >> 4, Z >> 4)); const int32 B = Last ? Last->GetBiomeId(X & 15, Y, Z & 15) : -1; return Reg->IsValidIndex(B) ? &(*Reg)[B].Key : nullptr; };
				for (int32 z = -16; z <= 16; ++z) for (int32 x = -16; x <= 16; ++x)
				{
					const FIntVector P = Now3 + FIntVector(x, 0, z); FMCEnvironment::FBiomeMix Mix; FMCEnvironment::SampleBiomes(FVector(P) + FVector(0.5), BiomeAt, Mix); const FVector4f V = Env.ValueAt(Name, &Mix);
					const int32 Kind = MCEnvAttrShape(Which); const auto B = [](float F) { return (uint32)FMath::Clamp(FMath::FloorToInt32(F * 255.0f), 0, 255); };
					const uint32 C = Kind == 3 ? 0xFF000000u | B(V.X) << 16 | B(V.Y) << 8 | B(V.Z) : Kind == 4 ? B(V.W) << 24 | B(V.X) << 16 | B(V.Y) << 8 | B(V.Z) : Kind == 0 ? (V.X != 0 ? 0xFF00FF00u : 0xFFFF0000u) : 0xFF808080u; // colorFromValue
					Cells.Add({ P, (int32)((C & 0xFFFFFF) | (uint32)FMath::FloorToInt32((C >> 24) * 0.25f) << 24) });
				}
			}
			for (const FCell& C : Cells) FillCuboid(G, FVector(C.P) + FVector(0.05), FVector(C.P) + FVector(0.95, 0.1125, 0.95), C.Col);
		}
		Section(8, G); Section(9, T); bMoreWas = true;
	}
	// WaterDebugRenderer.java:28-51: pos = player.blockPosition() (:28); the 21^3 cube around it
	// (:31-32); every water cell (FluidTags.WATER, :33) gets a filled cuboid (x+0.01, y+0.01, z+0.01)-
	// (x+0.99, y + fluid height, z+0.99) in 0x2600FF00 (:35-38), and the amount as centered black
	// billboard text at the surface (:42-48). Fluid height = FluidState.getHeight (MCPhysics.cpp:332-335).
	// Recomputed at most every 0.05 s = one MC tick (card).
	static double T0 = -1e30; static bool bBuilt0 = false; static FMCModelMesh MW, MT;
	if (bOn[0] && (!bBuilt0 || Now - T0 >= 0.05))
	{
		T0 = Now; bBuilt0 = true; MW = FMCModelMesh(); MT = FMCModelMesh();
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const int32 PX = FMath::FloorToInt32(GMCPlayer.Pos.X), PY = FMath::FloorToInt32(GMCPlayer.Pos.Y), PZ = FMath::FloorToInt32(GMCPlayer.Pos.Z); // :28 blockPosition
		for (int32 X = PX - 10; X <= PX + 10; ++X) for (int32 Y = PY - 10; Y <= PY + 10; ++Y) for (int32 Z = PZ - 10; Z <= PZ + 10; ++Z) // :31 betweenClosed +-10
		{
			const FMCPhysState& S = D.State(Conn->GetBlockStateAt(X, Y, Z));
			if (S.Fluid != 1) continue; // :33 FluidTags.WATER; Fluid 1 = water (MCPhysics.h:44)
			const double H = D.State(Conn->GetBlockStateAt(X, Y + 1, Z)).Fluid == S.Fluid ? 1.0 : (double)(S.Amount / 9.0f); // :34 getHeight, MCPhysics.cpp:332-335 verbatim
			FillCuboid(MW, FVector(X + 0.01, Y + 0.01, Z + 0.01), FVector(X + 0.99, Y + H, Z + 0.99), (int32)0x2600FF00u); // :35-38 AABB(x+0.01, y+0.01, z+0.01, x+0.99, height, z+0.99), fill(colorFromFloat(0.15F, 0, 1, 0))
			Billboard(MT, FString::FromInt((int32)S.Amount), FVector(X + 0.5, Y + H, Z + 0.5), -16777216); // :43-48 String.valueOf(getAmount) at Vec3.atLowerCornerWithOffset(blockPos, 0.5, height, 0.5), forColorAndCentered(-16777216)
		}
	}
	if (bOn[0]) { Section(0, MW); Section(1, MT); }
	bWas[0] = bOn[0];

	// HeightMapRenderer.java:34-58: playerPos = BlockPos.containing(camX, 0, camZ) (:34); the 5x5 chunks
	// around it (CHUNK_DIST 2, :22, :36-38); one layer per heightmap the chunk holds (:40
	// chunk.getHeightmaps(): the packet's WORLD_SURFACE 1, MOTION_BLOCKING 4, MOTION_BLOCKING_NO_LEAVES 5,
	// MCChunk.h HeightmapsByType); every column gets a filled 0.5x0.5 box (xx+0.25, h, zz+0.25)-
	// (xx+0.75, h+0.09375, zz+0.75), BOX_HEIGHT 0.09375 (:23, :50-53); height = level.getHeight(type)
	// + type.ordinal() * BOX_HEIGHT (:49); colour per type (:43, GMCHeightmapColor).
	static double T1 = -1e30; static bool bBuilt1 = false; static FMCModelMesh MH;
	if (bOn[1] && (!bBuilt1 || Now - T1 >= 0.05))
	{
		T1 = Now; bBuilt1 = true; MH = FMCModelMesh();
		const int32 PCX = FMath::FloorToInt32(CamMC.X) >> 4, PCZ = FMath::FloorToInt32(CamMC.Z) >> 4; // :34 camera (x, 0, z), no y
		for (int32 CX = -2; CX <= 2; ++CX) for (int32 CZ = -2; CZ <= 2; ++CZ) // :36-37 chunkX/chunkZ -CHUNK_DIST..+CHUNK_DIST
		{
			const FMCChunk* Ch = Conn->Chunks.Find((((int64)PCX + CX) << 32) | (uint32)(PCZ + CZ)); // :38 level.getChunk(playerPos.offset(chunkX * 16, 0, chunkZ * 16)); key as MCConnection.h:289-290; a missing chunk is skipped (Java blocks until it loads)
			if (!Ch) continue;
			for (int32 T = 0; T < 6; ++T) // :40-41 one layer per heightmap in the chunk, EnumMap ordinal order
			{
				if (!Ch->HasHeightmap(T)) continue; // map absent: getHeightmaps() holds only the packet's types (plus any F3-primed ones)
				const int32 Col = GMCHeightmapColor(T); // :43 getColor(type)
				for (int32 RX = 0; RX < 16; ++RX) for (int32 RZ = 0; RZ < 16; ++RZ) // :45-46 relativeX/relativeZ
				{
					const int32 XX = (PCX + CX) * 16 + RX, ZZ = (PCZ + CZ) * 16 + RZ; // :47-48 chunkPos * 16 + relative
					int32 H;
					if (XX >= -30000000 && ZZ >= -30000000 && XX < 30000000 && ZZ < 30000000) // Level.java:325 world border
						H = Ch->GetHeightmap(T, RX, RZ); // absolute firstAvailable; Level.getHeight = chunk.getHeight(x & 15, z & 15) + 1 (Level.java:327, ChunkAccess.java:195-197); an absent map primes from the sections (ChunkAccess.java:181-193)
					else H = (Conn->JoinGameSeaLevel != 0 ? Conn->JoinGameSeaLevel : 63) + 1; // :331-332 level.getSeaLevel() + 1; fallback as MCWeather.cpp:798
					const float Height = (float)H + T * 0.09375f; // :49 height + type.ordinal() * BOX_HEIGHT (:23); type id == ordinal for the sent types (Heightmap.java:150,153,154)
					FillCuboid(MH, FVector(XX + 0.25, Height, ZZ + 0.25), FVector(XX + 0.75, Height + 0.09375, ZZ + 0.75), Col); // :50-53 fill(AABB(xx + 0.25, height, zz + 0.25, xx + 0.75, height + 0.09375, zz + 0.75), colorFromFloat(1.0F, color))
				}
			}
		}
	}
	if (bOn[1]) Section(2, MH);
	bWas[1] = bOn[1];

	// SolidFaceRenderer.java:29-47: playerPos = BlockPos.containing(camX, camY, camZ) (:29); the 13^3 cube
	// around it (:31); every non-air block's collision shape boxes (:34-36), moved to the block and
	// inflated 0.002 (:37); each sturdy face gets the filled rect quad in -2130771968 = 0x80FF0000
	// (:38, :41-46, :52-64). isFaceSturdy = the dumped faceSturdy cache (BlockBehaviour.java:909-915) =
	// S.Sturdy(dir) (MCPHYS_STURDY_SHIFT, MCPhysics.h:30). Shapes with the player's context like
	// MCPhysics.cpp:217-234 via MCActions.cpp:829-842.
	auto RectQuad = [&](FMCModelMesh& M, FVector A, FVector B, int32 Dir, int32 Col) // Gizmos.rect fill: RectGizmo.fromCuboidFace corner table (RectGizmo.java:7-52), A = min, B = max; emit addQuad(a, b, c, d, color) (:56-58)
	{
		FVector P[4];
		switch (Dir)
		{
		case 0: P[0] = { A.X, A.Y, A.Z }; P[1] = { B.X, A.Y, A.Z }; P[2] = { B.X, A.Y, B.Z }; P[3] = { A.X, A.Y, B.Z }; break; // DOWN (:9-15)
		case 1: P[0] = { A.X, B.Y, A.Z }; P[1] = { A.X, B.Y, B.Z }; P[2] = { B.X, B.Y, B.Z }; P[3] = { B.X, B.Y, A.Z }; break; // UP (:16-22)
		case 2: P[0] = { A.X, A.Y, A.Z }; P[1] = { A.X, B.Y, A.Z }; P[2] = { B.X, B.Y, A.Z }; P[3] = { B.X, A.Y, A.Z }; break; // NORTH (:23-29)
		case 3: P[0] = { A.X, A.Y, B.Z }; P[1] = { B.X, A.Y, B.Z }; P[2] = { B.X, B.Y, B.Z }; P[3] = { A.X, B.Y, B.Z }; break; // SOUTH (:30-36)
		case 4: P[0] = { A.X, A.Y, A.Z }; P[1] = { A.X, A.Y, B.Z }; P[2] = { A.X, B.Y, B.Z }; P[3] = { A.X, B.Y, A.Z }; break; // WEST (:37-43)
		default: P[0] = { B.X, A.Y, A.Z }; P[1] = { B.X, B.Y, A.Z }; P[2] = { B.X, B.Y, B.Z }; P[3] = { B.X, A.Y, B.Z }; break; // EAST (:44-50)
		}
		Quad4(M, P[0], P[1], P[2], P[3], Col);
	};
	static double T2 = -1e30; static bool bBuilt2 = false; static FMCModelMesh MSF;
	static const int32 FaceOrder[6] = { 4, 3, 5, 2, 0, 1 }; // :41-46 addFaceIfSturdy order WEST, SOUTH, EAST, NORTH, DOWN, UP
	if (bOn[2] && (!bBuilt2 || Now - T2 >= 0.05))
	{
		T2 = Now; bBuilt2 = true; MSF = FMCModelMesh();
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		const int32 PX = FMath::FloorToInt32(CamMC.X), PY = FMath::FloorToInt32(CamMC.Y), PZ = FMath::FloorToInt32(CamMC.Z); // :29 BlockPos.containing(camX, camY, camZ)
		for (int32 X = PX - 6; X <= PX + 6; ++X) for (int32 Y = PY - 6; Y <= PY + 6; ++Y) for (int32 Z = PZ - 6; Z <= PZ + 6; ++Z) // :31 betweenClosed +-6
		{
			const uint32 Id = Conn->GetBlockStateAt(X, Y, Z); if (Id == 0) continue; // :33 state 0 = air (MCConnection.h:201); Java skips Blocks.AIR
			const FMCPhysState& S = D.State(Id);
			FVector Off(X, Y, Z); const FMCVoxelShape* Sh = &D.Shape(S.Collision); // :34 blockState.getShape(level, blockPos)
			switch (S.Special) // MCPhysics.cpp:222-233 via MCActions.cpp:831-841
			{
			case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM:
				if (GMCPlayer.Pos.Y > Y + 1.0 - (double)1.0e-5f && !GMCPlayer.bCrouching) Sh = &D.ScaffoldStable;
				else Sh = S.Special == MCSP_SCAFFOLDING_BOTTOM && GMCPlayer.Pos.Y > Y - (double)1.0e-5f ? &D.ScaffoldUnstableBottom : &D.Empty;
				break;
			case MCSP_POWDER_SNOW:
				if (GMCPlayer.FallDistance > 2.5) Sh = &D.PowderSnowFalling;
				else Sh = GMCPlayer.bLeatherBoots && GMCPlayer.Pos.Y > Y + 1.0 - (double)1.0e-5f && !GMCPlayer.bCrouching ? &D.Cube : &D.Empty;
				break;
			default:
				if (S.Has(MCPHYS_COLLISION_OFFSET)) Off += FMCPhysicsData::ShapeOffset(S, X, Z); // MCPhysics.cpp:232-233
				break;
			}
			TArray<MCOverlayBox> Bxs; MCOverlayBoxify(*Sh, Bxs); // :36 shape.toAabbs() (VoxelShape.java:130-134)
			for (const MCOverlayBox& Bx : Bxs)
			{
				const FVector Lo = Bx.Lo + Off - FVector(0.002, 0.002, 0.002), Hi = Bx.Hi + Off + FVector(0.002, 0.002, 0.002); // :37 move(blockPos).inflate(0.002)
				for (int32 i = 0; i < 6; ++i) if (S.Sturdy(FaceOrder[i])) RectQuad(MSF, Lo, Hi, FaceOrder[i], -2130771968); // :41-46, :52-64 isFaceSturdy -> Gizmos.rect(min, max, direction, fill(color))
			}
		}
	}
	if (bOn[2]) Section(3, MSF);
	bWas[2] = bOn[2];

	// CollisionBoxRenderer.java:29-41: shapes = level.getCollisions(cameraEntity, boundingBox.inflate
	// (6.0)) (:31-33), recomputed at most every 0.1 s (:30, 1.0E8 ns; :18 lastUpdateTime starts at
	// NEGATIVE_INFINITY); every shape's boxes drawn as white (-1) stroke cuboids (:36-40). getCollisions
	// = entity + block collisions (CollisionGetter.java:92-96); the block side is BlockCollisions.java:
	// 55-110 with onlySuffocatingBlocks false (CollisionGetter.java:104-105); the entity side is
	// MCSolids_Fill (MCSolids.h:5), the P counterpart, shapes already world-positioned (MCPhysics.cpp:241).
	static double T3 = -1e30; static bool bBuilt3 = false; static TArray<MCOverlayBox> MBoxes; static FMCModelMesh MCol;
	if (bOn[3] && (!bBuilt3 || Now - T3 >= 0.1))
	{
		T3 = Now; bBuilt3 = true; MBoxes.Empty(); MCol = FMCModelMesh();
		const FBox3d Q(GMCPlayer.Bounds().Min - FVector(6, 6, 6), GMCPlayer.Bounds().Max + FVector(6, 6, 6)); // :33 getBoundingBox().inflate(6.0); Bounds() = Box() (MCPhysics.h:154)
		const int32 X0 = FMath::FloorToInt32(Q.Min.X - 1.0e-7) - 1, X1 = FMath::FloorToInt32(Q.Max.X + 1.0e-7) + 1; // BlockCollisions.java:55-60, Mth.floor
		const int32 Y0 = FMath::FloorToInt32(Q.Min.Y - 1.0e-7) - 1, Y1 = FMath::FloorToInt32(Q.Max.Y + 1.0e-7) + 1;
		const int32 Z0 = FMath::FloorToInt32(Q.Min.Z - 1.0e-7) - 1, Z1 = FMath::FloorToInt32(Q.Max.Z + 1.0e-7) + 1;
		const FMCPhysicsData& D = FMCPhysicsData::Get();
		for (int32 Z = Z0; Z <= Z1; ++Z) for (int32 Y = Y0; Y <= Y1; ++Y) for (int32 X = X0; X <= X1; ++X) // :61
		{
			const int32 Type = (X == X0 || X == X1 ? 1 : 0) + (Y == Y0 || Y == Y1 ? 1 : 0) + (Z == Z0 || Z == Z1 ? 1 : 0); // Cursor3D.getNextType (Cursor3D.java:55-70): how many axes sit on a boundary
			if (Type == 3) continue; // :85 cursorFaceType == TYPE_CORNER skipped
			const uint32 Id = Conn->GetBlockStateAt(X, Y, Z); if (Id == 0) continue; // air: getCollisionShape = Shapes.empty(), nothing yielded
			const FMCPhysState& S = D.State(Id);
			if (Type == 1 && !S.Has(MCPHYS_LARGE_COLLISION)) continue; // :91 hasLargeCollisionShape (BlockBehaviour.java:574-576)
			if (Type == 2 && S.Special != MCSP_MOVING_PISTON) continue; // :92 Blocks.MOVING_PISTON only on edges
			FVector Off(X, Y, Z); const FMCVoxelShape* Sh = &D.Shape(S.Collision); // :93 context.getCollisionShape(state, getter, pos), CollisionContext.of(player) (CollisionGetter.java:105)
			switch (S.Special) // MCPhysics.cpp:222-233 via MCActions.cpp:831-841
			{
			case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM:
				if (GMCPlayer.Pos.Y > Y + 1.0 - (double)1.0e-5f && !GMCPlayer.bCrouching) Sh = &D.ScaffoldStable;
				else Sh = S.Special == MCSP_SCAFFOLDING_BOTTOM && GMCPlayer.Pos.Y > Y - (double)1.0e-5f ? &D.ScaffoldUnstableBottom : &D.Empty;
				break;
			case MCSP_POWDER_SNOW:
				if (GMCPlayer.FallDistance > 2.5) Sh = &D.PowderSnowFalling;
				else Sh = GMCPlayer.bLeatherBoots && GMCPlayer.Pos.Y > Y + 1.0 - (double)1.0e-5f && !GMCPlayer.bCrouching ? &D.Cube : &D.Empty;
				break;
			default:
				if (S.Has(MCPHYS_COLLISION_OFFSET)) Off += FMCPhysicsData::ShapeOffset(S, X, Z); // MCPhysics.cpp:232-233
				break;
			}
			const bool bFullCube = !Sh->IsEmpty() && Sh->C[0].Num() == 2 && Sh->C[1].Num() == 2 && Sh->C[2].Num() == 2 && Sh->IsFull(0, 0, 0); // :94 blockShape == Shapes.block() (reference identity in Java; structural check here)
			if (bFullCube)
			{
				if (X < Q.Max.X && Q.Min.X < X + 1 && Y < Q.Max.Y && Q.Min.Y < Y + 1 && Z < Q.Max.Z && Q.Min.Z < Z + 1) // :95 box.intersects(x, y, z, x + 1, y + 1, z + 1), strict
					MBoxes.Add({ FVector(X, Y, Z), FVector(X + 1, Y + 1, Z + 1) }); // :96 shape.move(pos)
			}
			else if (!Sh->IsEmpty() && MCOverlayOverlapsBox(*Sh, Off, Q)) // :99-102 joinIsNotEmpty(shape, Shapes.create(box), AND)
			{
				TArray<MCOverlayBox> Bxs; MCOverlayBoxify(*Sh, Bxs);
				for (MCOverlayBox& Bx : Bxs) { Bx.Lo += Off; Bx.Hi += Off; } // :99 shape.move(pos)
				MBoxes.Append(Bxs);
			}
		}
		FMCPhysWorld LW;
		MCSolids_Fill(LW, *Conn);
		for (const FMCVoxelShape& Es : LW.Solids) if (MCOverlayOverlapsBox(Es, FVector::ZeroVector, Q)) // :31 getEntityCollisions: only the shapes near the query box are drawn
		{
			TArray<MCOverlayBox> Bxs; MCOverlayBoxify(Es, Bxs);
			MBoxes.Append(Bxs);
		}
		for (const MCOverlayBox& Bx : MBoxes) Cuboid(MCol, Bx.Lo, Bx.Hi, -1); // :36-40 GizmoStyle.stroke(-1) white per shape's toAabbs boxes
	}
	if (bOn[3]) Section(4, MCol);
	bWas[3] = bOn[3];

	// LightDebugRenderer.java:29-64 (DebugRenderer.java:71-81, ONE renderer gated by the two entries):
	// playerPos = BlockPos.containing(camX, camY, camZ) (:34); the 21^3 cube around it (MAX_RENDER_DIST
	// 10, :21, :37); the first block of each section gets the sky light engine's debug string at
	// (sectionX * 16 + 8, sectionY * 16 + 8, sectionZ * 16 + 8) in red -65536 at scale 4.8 (:40-49);
	// sky levels != 15 (sky entry on) as srgbLerp(sky / 15, -16776961, -16711681) text at the block's
	// lower corner + (0.5, 0.25, 0.5) (:52-55); block levels != 0 (block entry on) as srgbLerp(blk / 15,
	// -5636096, -256) at the block center (:57-62). Java emits every frame; recomputed at most every
	// 0.05 s = one MC tick (card).
	static double T5 = -1e30; static bool bBuilt5 = false; static FMCModelMesh MLT;
	static TSet<FIntVector> MLTSeen;
	if (bOn[4] && (!bBuilt5 || Now - T5 >= 0.05))
	{
		T5 = Now; bBuilt5 = true; MLT = FMCModelMesh(); MLTSeen.Reset(); // :35 fresh LongOpenHashSet per emit
		const int32 PX = FMath::FloorToInt32(CamMC.X), PY = FMath::FloorToInt32(CamMC.Y), PZ = FMath::FloorToInt32(CamMC.Z); // :34 BlockPos.containing(camX, camY, camZ)
		auto SrgbLerp = [](float Alpha, int32 P0, int32 P1) -> int32 // ARGB.srgbLerp (ARGB.java:251-257): per channel Mth.lerpInt (Mth.java:531-533) = p0 + floor(alpha * (p1 - p0)) in float arithmetic, packed by ARGB.color (:70-72)
		{
			auto Ch = [Alpha, P0, P1](int32 Shift)
			{
				const int32 V0 = (P0 >> Shift) & 0xFF, V1 = (P1 >> Shift) & 0xFF;
				return V0 + FMath::FloorToInt32(Alpha * (float)(V1 - V0));
			};
			return (Ch(24) << 24) | (Ch(16) << 16) | (Ch(8) << 8) | Ch(0);
		};
		for (int32 X = PX - 10; X <= PX + 10; ++X) for (int32 Y = PY - 10; Y <= PY + 10; ++Y) for (int32 Z = PZ - 10; Z <= PZ + 10; ++Z) // :37 BlockPos.betweenClosed(playerPos.offset(-10, -10, -10), playerPos.offset(10, 10, 10))
		{
			const int32 SX = X >> 4, SY = Y >> 4, SZ = Z >> 4; // :39 SectionPos.blockToSection (SectionPos.java:81-83)
			const FIntVector SecKey(SX, SY, SZ);
			if (!MLTSeen.Contains(SecKey)) // :40 set.add(sectionNode): first visit per section
			{
				MLTSeen.Add(SecKey);
				const int32 Type = MCLight_SectionType(Conn, SX, SY, SZ); // :42 engine.getDebugData(LightLayer.SKY, SectionPos.of(sectionNode)) (LightEngine.java:211-213) -> SectionType.display (LayerLightSectionStorage.java:323-337)
				Billboard(MLT, FString::Printf(TEXT("%d"), Type), FVector((double)((SX << 4) + 8), (double)((SY << 4) + 8), (double)((SZ << 4) + 8)), -65536, 4.8f); // :41-49 sectionToBlockCoord(section, 8) (SectionPos.java:132-134), Style.forColorAndCentered(-65536).withScale(4.8F)
			}
			const FMCChunk* Ch = Conn->Chunks.Find((((int64)(X >> 4)) << 32) | (uint32)(Z >> 4)); // :38
			const int32 Sky = Ch ? Ch->GetSkyLight(X & 15, Y, Z & 15) : 15; // FMCChunk::GetSkyLight (MCChunk.h:277-304)
			if (Sky != 15 && bSkyLightEntry) // :52-55
			{
				const int32 Col = SrgbLerp((float)Sky / 15.0f, -16776961, -16711681); // :53 ARGB.srgbLerp(skyBrightness / 15.0F, -16776961, -16711681)
				Billboard(MLT, FString::FromInt(Sky), FVector(X + 0.5, Y + 0.25, Z + 0.5), Col); // :54 String.valueOf(skyBrightness) at Vec3.atLowerCornerWithOffset(blockPos, 0.5, 0.25, 0.5), forColorAndCentered(color)
			}
			if (bBlockLight) // :57-62
			{
				const int32 Blk = Ch ? Ch->GetBlockLight(X & 15, Y, Z & 15) : 0; // :58
				if (Blk != 0)
				{
					const int32 Col = SrgbLerp((float)Blk / 15.0f, -5636096, -256); // :60 ARGB.srgbLerp(blockBrightness / 15.0F, -5636096, -256)
					Billboard(MLT, FString::FromInt(Blk), FVector(X + 0.5, Y + 0.5, Z + 0.5), Col); // :61 String.valueOf at Vec3.atCenterOf(blockPos), forColorAndCentered(color)
				}
			}
		}
	}
	if (bOn[4]) Section(5, MLT);
	bWas[4] = bOn[4];

	// LightSectionDebugRenderer.java:36-52 (DebugRenderer.java:123-125, LightLayer.SKY): rebuilt when
	// data == null or elapsed > REFRESH_INTERVAL 500 ms (:22, :41-46, strictly greater) around
	// SectionPos.of(player.blockPosition()) (:44) with RADIUS 10 (:23): two 21^3 bitsets, LIGHT_AND_DATA
	// sections fill both, LIGHT_ONLY only the light one (:99-120). Edges first (forAllEdges with
	// mergeNeighbors, DiscreteVoxelShape.java:158-162) as opaque Gizmos.line (:63-73, :81-92), then faces
	// as filled Gizmos.rect (:54-61, :75-79); render order edges light-and-data, edges light-only, faces
	// light-and-data, faces light-only (:48-51). LIGHT_AND_BLOCKS_COLOR = colorFromFloat(0.25F, 1.0F,
	// 1.0F, 0.0F) = 0x3FFFFFF0 (:24), LIGHT_ONLY_COLOR = colorFromFloat(0.125F, 0.25F, 0.125F, 0.0F) =
	// 0x1F3F1F00 (:25).
	static double T6 = -1e30; static bool bBuilt6 = false; static FMCModelMesh MLS;
	if (bOn[5] && (!bBuilt6 || Now - T6 > 0.5))
	{
		T6 = Now; bBuilt6 = true; MLS = FMCModelMesh();
		const int32 CX = FMath::FloorToInt32(GMCPlayer.Pos.X) >> 4, CY = FMath::FloorToInt32(GMCPlayer.Pos.Y) >> 4, CZ = FMath::FloorToInt32(GMCPlayer.Pos.Z) >> 4; // :44 SectionPos.of(player.blockPosition())
		const int32 MinX = CX - 10, MinY = CY - 10, MinZ = CZ - 10; // :119 minPos = center - radius
		TArray<uint8> BitsAB, BitsLO; BitsAB.SetNumZeroed(1158); BitsLO.SetNumZeroed(1158); // BitSetDiscreteVoxelShape(21, 21, 21) (:100-102): 9261 bits
		auto Fill = [](TArray<uint8>& B, int32 X, int32 Y, int32 Z) { const int32 I = (X * 21 + Y) * 21 + Z; B[I >> 3] |= (uint8)(1 << (I & 7)); }; // fill (BitSetDiscreteVoxelShape.java:92-95), getIndex (x * ySize + y) * zSize + z (:71-73)
		for (int32 Z = 0; Z < 21; ++Z) for (int32 Y = 0; Y < 21; ++Y) for (int32 X = 0; X < 21; ++X) // :104-106
		{
			const int32 Type = MCLight_SectionType(Conn, MinX + X, MinY + Y, MinZ + Z); // :107-108 engine.getDebugSectionType(SKY, center + (x - radius, y - radius, z - radius))
			if (Type == 0) { Fill(BitsAB, X, Y, Z); Fill(BitsLO, X, Y, Z); } // :109-111 LIGHT_AND_DATA
			else if (Type == 1) Fill(BitsLO, X, Y, Z); // :112-114 LIGHT_ONLY
		}
		// DiscreteVoxelShape.forAllAxisEdges (:164-216) over the three AxisCycle transforms
		// (AxisCycle.java:4-66); inverse swaps FORWARD/BACKWARD (:42-44, :63-65). All sizes are 21 (:166-168).
		auto Edges = [&](const TArray<uint8>& Bits, TFunctionRef<void(int32, int32, int32, int32, int32, int32)> Consume)
		{
			for (int32 TMode = 0; TMode < 3; ++TMode) // :159-161 NONE, FORWARD, BACKWARD
			{
				const int32 Inv = TMode == 0 ? 0 : (TMode == 1 ? 2 : 1); // inverse: NONE->NONE, FORWARD->BACKWARD, BACKWARD->FORWARD
				auto Cyc = [&](int32 X, int32 Y, int32 Z, int32 Axis) -> int32 // inverse.cycle(int, int, int, Axis): NONE axis.choose(x,y,z) (AxisCycle.java:6-8), BACKWARD axis.choose(y,z,x) (:48-50), FORWARD axis.choose(z,x,y) (:27-29); Axis X=0, Y=1, Z=2
				{
					if (Inv == 0) return Axis == 0 ? X : (Axis == 1 ? Y : Z);
					if (Inv == 1) return Axis == 0 ? Y : (Axis == 1 ? Z : X);
					return Axis == 0 ? Z : (Axis == 1 ? X : Y);
				};
				auto FullWide = [&](int32 X, int32 Y, int32 Z) -> bool // isFullWide(transform, x, y, z) (DiscreteVoxelShape.java:62-64) over the bounds-checked isFullWide (:66-72)
				{
					const int32 SX = Cyc(X, Y, Z, 0), SY = Cyc(X, Y, Z, 1), SZ = Cyc(X, Y, Z, 2);
					if (SX < 0 || SY < 0 || SZ < 0 || SX >= 21 || SY >= 21 || SZ >= 21) return false;
					const int32 I = (SX * 21 + SY) * 21 + SZ;
					return ((Bits[I >> 3] >> (I & 7)) & 1) != 0;
				};
				for (int32 A = 0; A <= 21; ++A) for (int32 B = 0; B <= 21; ++B) // :170-171 a <= aSize, b <= bSize
				{
					int32 LastStart = -1; // :172
					for (int32 C = 0; C <= 21; ++C) // :174 c <= cSize
					{
						int32 FullSectors = 0, OddSectors = 0; // :175-176
						for (int32 DA = 0; DA <= 1; ++DA) for (int32 DB = 0; DB <= 1; ++DB) // :178-179
							if (FullWide(A + DA - 1, B + DB - 1, C)) { ++FullSectors; OddSectors ^= DA ^ DB; } // :180-183
						if (FullSectors == 1 || FullSectors == 3 || (FullSectors == 2 && (OddSectors & 1) == 0)) // :187
						{
							if (LastStart == -1) LastStart = C; // :188-191 mergeNeighbors
						}
						else if (LastStart != -1) // :202-212
						{
							Consume(Cyc(A, B, LastStart, 0), Cyc(A, B, LastStart, 1), Cyc(A, B, LastStart, 2), Cyc(A, B, C, 0), Cyc(A, B, C, 1), Cyc(A, B, C, 2));
							LastStart = -1; // :211
						}
					}
				}
			}
		};
		// DiscreteVoxelShape.forAllAxisFaces (:228-257): cAxis = inverse.cycle(Direction.Axis.Z) (:230)
		// -> NONE Z, FORWARD (inverse BACKWARD) floorMod(2 - 1, 3) = Y, BACKWARD (inverse FORWARD)
		// floorMod(2 + 1, 3) = X (AxisCycle.java:16-18, :37-39, :58-60); negative/positive =
		// Direction.fromAxisAndDirection(cAxis, ...) (:234-235, Direction.java:303-309): X -> WEST/EAST,
		// Y -> DOWN/UP, Z -> NORTH/SOUTH; ordinals DOWN 0, UP 1, NORTH 2, SOUTH 3, WEST 4, EAST 5.
		auto Faces = [&](const TArray<uint8>& Bits, TFunctionRef<void(int32, int32, int32, int32)> Consume) // (direction, x, y, z)
		{
			for (int32 TMode = 0; TMode < 3; ++TMode) // :223-225 NONE, FORWARD, BACKWARD
			{
				const int32 Inv = TMode == 0 ? 0 : (TMode == 1 ? 2 : 1);
				auto Cyc = [&](int32 X, int32 Y, int32 Z, int32 Axis) -> int32
				{
					if (Inv == 0) return Axis == 0 ? X : (Axis == 1 ? Y : Z);
					if (Inv == 1) return Axis == 0 ? Y : (Axis == 1 ? Z : X);
					return Axis == 0 ? Z : (Axis == 1 ? X : Y);
				};
				const int32 CAxis = TMode == 0 ? 2 : (TMode == 1 ? 1 : 0);
				const int32 NegDir = CAxis == 0 ? 4 : (CAxis == 1 ? 0 : 2), PosDir = CAxis == 0 ? 5 : (CAxis == 1 ? 1 : 3); // :234-235
				auto Full = [&](int32 X, int32 Y, int32 Z) -> bool // isFull(transform, x, y, z) (:74-76), no bounds check
				{
					const int32 I = (Cyc(X, Y, Z, 0) * 21 + Cyc(X, Y, Z, 1)) * 21 + Cyc(X, Y, Z, 2);
					return ((Bits[I >> 3] >> (I & 7)) & 1) != 0;
				};
				for (int32 A = 0; A < 21; ++A) for (int32 B = 0; B < 21; ++B) // :237-238 a < aSize, b < bSize
				{
					bool bLastFull = false; // :239
					for (int32 C = 0; C <= 21; ++C) // :241
					{
						const bool bFull = C != 21 && Full(A, B, C); // :242 full = c != cSize && isFull(...)
						if (!bLastFull && bFull) Consume(NegDir, Cyc(A, B, C, 0), Cyc(A, B, C, 1), Cyc(A, B, C, 2)); // :243-245 run start -> negative face
						if (bLastFull && !bFull) Consume(PosDir, Cyc(A, B, C - 1, 0), Cyc(A, B, C - 1, 1), Cyc(A, B, C - 1, 2)); // :247-251 run end -> positive face
						bLastFull = bFull; // :253
					}
				}
			}
		};
		// :48-51 render order; renderEdges (:63-73) adds minPos, renderEdge (:81-92) section * 16 +
		// ARGB.opaque (:90, ARGB.java:276-278); renderFaces (:54-61) adds minPos, renderFace (:75-79)
		// cornerA = section * 16 (SectionPos.sectionToBlockCoord, SectionPos.java:128-130), cornerB = +16.
		Edges(BitsAB, [&](int32 X0, int32 Y0, int32 Z0, int32 X1, int32 Y1, int32 Z1)
		{
			const FVector A((double)((MinX + X0) * 16), (double)((MinY + Y0) * 16), (double)((MinZ + Z0) * 16)); // :65-67, :84-86
			const FVector B((double)((MinX + X1) * 16), (double)((MinY + Y1) * 16), (double)((MinZ + Z1) * 16));
			Line(MLS, A, B, (int32)0xFFFFFFF0u); // :90-91 ARGB.opaque(0x3FFFFFF0) = 0xFFFFFFF0, Gizmos.line
		});
		Edges(BitsLO, [&](int32 X0, int32 Y0, int32 Z0, int32 X1, int32 Y1, int32 Z1)
		{
			const FVector A((double)((MinX + X0) * 16), (double)((MinY + Y0) * 16), (double)((MinZ + Z0) * 16));
			const FVector B((double)((MinX + X1) * 16), (double)((MinY + Y1) * 16), (double)((MinZ + Z1) * 16));
			Line(MLS, A, B, (int32)0xFF3F1F00u); // :90 ARGB.opaque(0x1F3F1F00) = 0xFF3F1F00
		});
		Faces(BitsAB, [&](int32 Dir, int32 X, int32 Y, int32 Z)
		{
			const FVector A((double)((MinX + X) * 16), (double)((MinY + Y) * 16), (double)((MinZ + Z) * 16)); // :56-58, :76
			RectQuad(MLS, A, A + FVector(16.0, 16.0, 16.0), Dir, (int32)0x3FFFFFF0u); // :77-78 Gizmos.rect(cornerA, cornerA + 16, direction, fill(color))
		});
		Faces(BitsLO, [&](int32 Dir, int32 X, int32 Y, int32 Z)
		{
			const FVector A((double)((MinX + X) * 16), (double)((MinY + Y) * 16), (double)((MinZ + Z) * 16));
			RectQuad(MLS, A, A + FVector(16.0, 16.0, 16.0), Dir, (int32)0x1F3F1F00u);
		});
	}
	if (bOn[5]) Section(6, MLS);
	bWas[5] = bOn[5];

	// SupportBlockRenderer.java:30-51 (DebugRenderer.java:55-57): surroundEntities = getEntities(cameraEntity,
	// cameraEntity.getBoundingBox().inflate(16.0)) refreshed when time - lastUpdateTime > 1.0E8 ns (:34-39;
	// lastUpdateTime starts at NEGATIVE_INFINITY :23 -> the first frame builds). The player's main support is
	// drawn red -65536 with bias 0.0 (:41-44), every surrounding entity that is not the player and not
	// invisible (:46-50) green -16711936 with getBias (:65-67). drawHighlights (:53-63): the getOnPos() box
	// at 0.02 + bias in the entity color, and when getOnPosLegacy() differs, that box at 0.04 + bias in cyan
	// -16711681. Java updates the checkSupportingBlock state every tick for the player (Entity.java:1582-1589)
	// or on setOnGround packets for remote entities (:685-688); P recomputes it at the 0.1 s rebuild cadence.
	static double T7 = -1e30; static bool bBuilt7 = false; static FMCModelMesh MSB;
	static TMap<int32, FMCOverlaySup> SupStates; static FMCOverlaySup PSup;
	if (bOn[6] && (!bBuilt7 || Now - T7 >= 0.1))
	{
		T7 = Now; bBuilt7 = true; MSB = FMCModelMesh();
		const FBox3d Q(GMCPlayer.Bounds().Min - FVector(16.0, 16.0, 16.0), GMCPlayer.Bounds().Max + FVector(16.0, 16.0, 16.0)); // :38 cameraEntity.getBoundingBox().inflate(16.0); Bounds() = Box() (MCPhysics.h:154)
		FMCPhysWorld LW; // MCMotion_OnPos reads World.GetState (MCEntityMotion.cpp:11)
		LW.GetState = [Conn](int32 X, int32 Y, int32 Z) -> uint32 { return Conn->GetBlockStateAt(X, Y, Z); }; // MCActions.cpp:1589 precedent
		auto HighlightPos = [&](FIntVector Pos, double Offset, int32 Col) // highlightPosition (:69-83)
		{
			const FVector From(Pos.X - 2.0 * Offset, Pos.Y - 2.0 * Offset, Pos.Z - 2.0 * Offset); // :70-72
			const FVector To(From.X + 1.0 + 4.0 * Offset, From.Y + 1.0 + 4.0 * Offset, From.Z + 1.0 + 4.0 * Offset); // :73-75
			Cuboid(MSB, From, To, (Col & 0xFFFFFF) | (102 << 24)); // :76 Gizmos.cuboid(AABB, stroke(ARGB.color(0.4F, color))): as8BitChannel(0.4F) = floor(0.4 * 255) = 102 (ARGB.java:288-290, :341-343)
			const FMCPhysicsData& D = FMCPhysicsData::Get();
			const uint32 Id = Conn->GetBlockStateAt(Pos.X, Pos.Y, Pos.Z); // :77 level.getBlockState(pos)
			const FMCPhysState& S = D.State(Id);
			const FMCVoxelShape* Sh = &D.Shape(S.Collision); FVector Off(Pos.X, Pos.Y, Pos.Z); // :77 getCollisionShape(level, pos, CollisionContext.empty())
			switch (S.Special) // CollisionContext.empty(): the two context-dependent specials collapse to Shapes.empty()
			{
			case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM:
				Sh = &D.Empty; break; // ScaffoldingBlock.getCollisionShape (ScaffoldingBlock.java:138-146): empty context is neither placement nor above -> Shapes.empty()
			case MCSP_POWDER_SNOW:
				Sh = &D.Empty; break; // PowderSnowBlock.getCollisionShape (PowderSnowBlock.java:116-132): empty context is not an EntityCollisionContext -> Shapes.empty()
			default:
				if (S.Has(MCPHYS_COLLISION_OFFSET)) Off += FMCPhysicsData::ShapeOffset(S, Pos.X, Pos.Z); // offset shapes, MCPhysics.cpp:232-233 precedent
				break;
			}
			TArray<MCOverlayBox> Bxs; MCOverlayBoxify(*Sh, Bxs); // :80 shape.toAabbs() (VoxelShape.java:130-134)
			for (MCOverlayBox& Bx : Bxs) { Bx.Lo += Off; Bx.Hi += Off; } // :77 .move(pos)
			for (const MCOverlayBox& Bx : Bxs) Cuboid(MSB, Bx.Lo, Bx.Hi, Col); // :78, :81 GizmoStyle.stroke(color)
		};
		auto DrawHL = [&](FMCOverlaySup& ST, double Bias, int32 Col, const FVector& Pos) // drawHighlights (:53-63)
		{
			if (!ST.bHasSupport) return; // :54 mainSupportingBlockPos.ifPresent
			FMCEntityMotion M; M.bHasSupport = true; M.Support = ST.Support; M.bOnGroundNoBlocks = ST.bOnGroundNoBlocks;
			const FIntVector Support = MCMotion_OnPos(LW, M, Pos, 1.0E-5f); // :56 entity.getOnPos() = getOnPos(1.0E-5F) (Entity.java:1081-1083)
			HighlightPos(Support, 0.02 + Bias, Col); // :57 highlightPosition(supportingBlock, 0.02 + bias, color)
			const FIntVector Effect = MCMotion_OnPos(LW, M, Pos, 0.2f); // :58 entity.getOnPosLegacy() = getOnPos(0.2F) (:1073-1075)
			if (Effect.X != Support.X || Effect.Y != Support.Y || Effect.Z != Support.Z) // :59 !effect.equals(supportingBlock)
				HighlightPos(Effect, 0.04 + Bias, -16711681); // :60 highlightPosition(effect, 0.04 + bias, -16711681)
		};
		// Player first (:41-44): GMCPlayer.CheckSupport/Support are private (MCPhysics.h:175, :225), so the
		// state machine is duplicated over the public Pos/Delta/bOnGround (MCPhysics.h:107-111) with
		// movement = Delta (Entity.java:1582-1589 client-controlled entity).
		MCSup_CheckSupport(Conn, PSup, GMCPlayer.Bounds(), GMCPlayer.Pos, GMCPlayer.bOnGround, &GMCPlayer.Delta);
		if (PSup.bHasSupport) DrawHL(PSup, 0.0, -65536, GMCPlayer.Pos);
		for (const auto& KV : Conn->EntityStore.Entities) // :46-50 surroundEntities; the local player is not a store record (MCEntityHitboxes.cpp:121-122)
		{
			const FMCEntityRecord& E = KV.Value;
			if (MCSup_Invisible(E)) continue; // :47 !entity.isInvisible()
			FVector Lo, Hi;
			if (!MCEntity_WorldBox(E, Lo, Hi)) // hanging entities keep their world box (MCBabyDims.h:39-41), based on the latest Pos
			{
				const FVector2f B = MCEntity_Box(E); // EntityDimensions.makeBoundingBox: x/z centred on the position, y from it (MCEntityHitboxes.cpp:127-128)
				Lo = FVector(E.Pos.X - B.X * 0.5, E.Pos.Y, E.Pos.Z - B.X * 0.5); Hi = FVector(E.Pos.X + B.X * 0.5, E.Pos.Y + B.Y, E.Pos.Z + B.X * 0.5);
			}
			if (!(Lo.X < Q.Max.X && Q.Min.X < Hi.X && Lo.Y < Q.Max.Y && Q.Min.Y < Hi.Y && Lo.Z < Q.Max.Z && Q.Min.Z < Hi.Z)) continue; // :38 AABB.intersects, strict
			FMCOverlaySup& ST = SupStates.FindOrAdd(E.Eid);
			MCSup_CheckSupport(Conn, ST, FBox3d(Lo, Hi), E.Pos, E.bOnGround, nullptr); // setOnGround(packet.onGround()) -> checkSupportingBlock(onGround, null) (Entity.java:685-688, :711 movement null)
			DrawHL(ST, MCSup_GetBias(E.Eid), -16711936, E.Pos); // :48 getBias (:65-67), green -16711936
		}
	}
	if (bOn[6]) Section(7, MSB);
	bWas[6] = bOn[6];
	GOOrg = Org; // MCChunkBorders.cpp:117
}