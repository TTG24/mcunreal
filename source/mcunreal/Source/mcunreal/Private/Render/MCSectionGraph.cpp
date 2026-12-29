// MCSectionGraph.cpp, see MCSectionGraph.h.
#include "Render/MCSectionGraph.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

namespace
{
	const FIntVector GStep6[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	struct FVisEntry { int32 Version = -1; TArray<uint64, TInlineAllocator<24>> Vis; TArray<bool, TInlineAllocator<24>> Done; };
	TMap<int64, FVisEntry> GVis; TMap<FIntVector, FMCSectionNode> GNodes; FIntVector GCamSec(MAX_int32); uint64 GStamp = 0; bool GComplete = false; int32 GTotal = 0, GRadius = 0, GMinSec = 0, GNumSec = 0; double GLastRun = 0;

	uint64 VisOf(const FMCSection& S) // VisGraph.resolve: bit A * 6 + B = face A sees face B
	{
		static TArray<uint8> Solid; Solid.SetNumUninitialized(4096); int32 Num = 0; const FMCModelStore& M = FMCModelStore::Get();
		for (int32 y = 0; y < 16; ++y) for (int32 z = 0; z < 16; ++z) for (int32 x = 0; x < 16; ++x) { const uint32 St = S.GetStateId(x, y, z); const bool b = St && (M.State(St).Flags & FMCRenderState::SolidRender); Solid[x | z << 4 | y << 8] = b; Num += b; }
		if (Num < 256) return ~0ull; if (Num == 4096) return 0;
		uint64 V = 0; static TArray<int32> Q; const int32 D[6] = { -256, 256, -16, 16, -1, 1 };
		for (int32 i = 0; i < 4096; ++i)
		{
			const int32 X = i & 15, Z = i >> 4 & 15, Y = i >> 8; if (Solid[i] || (X > 0 && X < 15 && Z > 0 && Z < 15 && Y > 0 && Y < 15)) continue;
			uint32 Faces = 0; Q.Reset(); Q.Add(i); Solid[i] = 1;
			for (int32 h = 0; h < Q.Num(); ++h)
			{
				const int32 I = Q[h], x = I & 15, z = I >> 4 & 15, y = I >> 8; const bool Edge[6] = { y == 0, y == 15, z == 0, z == 15, x == 0, x == 15 };
				for (int32 d = 0; d < 6; ++d) if (Edge[d]) Faces |= 1u << d; else if (!Solid[I + D[d]]) { Solid[I + D[d]] = 1; Q.Add(I + D[d]); }
			}
			for (int32 a = 0; a < 6; ++a) if (Faces >> a & 1) V |= (uint64)(Faces & 63) << (a * 6);
		}
		return V;
	}
	bool InView(int32 DX, int32 DZ, int32 R) { const int64 X = FMath::Max(0, FMath::Abs(DX) - 1), Z = FMath::Max(0, FMath::Abs(DZ) - 1); return X * X + Z * Z < (int64)R * R; } // ChunkTrackingView.isInViewDistance
}

int32 FMCViewPlanes::Test(const FVector& Lo, const FVector& Hi) const
{
	bool bIn = true;
	for (const FVector& P : N)
	{
		const FVector Far(P.X > 0 ? Hi.X : Lo.X, P.Y > 0 ? Hi.Y : Lo.Y, P.Z > 0 ? Hi.Z : Lo.Z), Near(P.X > 0 ? Lo.X : Hi.X, P.Y > 0 ? Lo.Y : Hi.Y, P.Z > 0 ? Lo.Z : Hi.Z);
		if (((Far - Eye) | P) < 0) return 0; if (((Near - Eye) | P) < 0) bIn = false;
	}
	return bIn ? 2 : 1;
}

bool FMCCullFrustum::IsVisible(const FVector& Lo, const FVector& Hi) const // FrustumIntersection.intersectAab: any part inside counts
{
	const double FarSide = (FVector(Fwd.X > 0 ? Hi.X : Lo.X, Fwd.Y > 0 ? Hi.Y : Lo.Y, Fwd.Z > 0 ? Hi.Z : Lo.Z) - Eye) | Fwd, NearSide = (FVector(Fwd.X > 0 ? Lo.X : Hi.X, Fwd.Y > 0 ? Lo.Y : Hi.Y, Fwd.Z > 0 ? Lo.Z : Hi.Z) - Eye) | Fwd;
	return FarSide >= Near && NearSide <= Far && Test(Lo, Hi) != 0;
}

bool FMCCullFrustum::HasPoint(const FVector& P) const // Frustum.pointInFrustum
{
	const FVector D = P - Eye; const double F = D | Fwd; if (F < Near || F > Far) return false;
	for (const FVector& S : N) if ((D | S) < 0) return false;
	return true;
}

const FMCCullFrustum& MCView_CullFrustum(const APlayerController* PC)
{
	static FMCCullFrustum V; static uint64 Frame = MAX_uint64; if (Frame == GFrameCounter || !PC || !PC->PlayerCameraManager) return V; Frame = GFrameCounter;
	const APawn* Pawn = PC->GetPawn(); const FVector Cam = (Pawn ? Pawn->GetPawnViewLocation() : PC->PlayerCameraManager->GetCameraLocation()) / 100.0; V.Eye = FVector(Cam.X, Cam.Z, Cam.Y); // UpdateMcView has placed the pawn already; the camera manager follows at the end of the frame
	// The camera manager holds the horizontal angle of a 16:9 picture (UpdateMcView); the vertical one is Java's. fovForCulling = max(fov, options.fov) (:200).
	const double Vert = FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)) * 9.0 / 16.0, Opt = FMath::Tan(FMath::DegreesToRadians((double)(int32)(GMCOptions.Get(TEXT("fov")) * 40.0 + 70.0) * 0.5));
	int32 W = 1280, H = 720; PC->GetViewportSize(W, H); const double TV = FMath::Max(Vert, Opt), TH = TV * FMath::Max(1, W) / FMath::Max(1, H);
	const double Y = FMath::DegreesToRadians((double)GMCHudViewY), P = FMath::DegreesToRadians((double)GMCHudViewX); // cameraState.yRot, xRot: without the view bobbing, like getViewRotationMatrix
	V.Fwd = FVector(-FMath::Sin(Y) * FMath::Cos(P), -FMath::Sin(P), FMath::Cos(Y) * FMath::Cos(P)); const FVector Rt(-FMath::Cos(Y), 0, -FMath::Sin(Y)), Up(-FMath::Sin(Y) * FMath::Sin(P), FMath::Cos(P), FMath::Cos(Y) * FMath::Sin(P));
	V.N[0] = (V.Fwd * TH + Rt).GetSafeNormal(); V.N[1] = (V.Fwd * TH - Rt).GetSafeNormal(); V.N[2] = (V.Fwd * TV + Up).GetSafeNormal(); V.N[3] = (V.Fwd * TV - Up).GetSafeNormal();
	V.Far = FMath::Max(FMCEnvironment::Get().RenderDistance * 64.0, GMCOptions.Get(TEXT("cloudRange")) * 16.0); return V; // depthFar = max(render distance x 16 x 4, cloudRange x 16) (:93-94)
}

FMCViewPlanes MCDebug_ViewPlanes(const APlayerController* PC, const FVector& EyeMC) { FMCViewPlanes V = MCView_CullFrustum(PC); V.Eye = EyeMC; return V; }

bool MCSectionGraph::CanSee(const FMCSectionNode& N, int32 A, int32 B) { return N.Vis >> (A * 6 + B) & 1; }

const TMap<FIntVector, FMCSectionNode>& MCSectionGraph::Update(const UMCConnection& C, const UMCWorldManager& W, const FMCViewPlanes& View)
{
	const double Now = FPlatformTime::Seconds(); const FIntVector Cam(FMath::FloorToInt32(View.Eye.X) >> 4, FMath::FloorToInt32(View.Eye.Y) >> 4, FMath::FloorToInt32(View.Eye.Z) >> 4);
	uint64 Stamp = (uint64)C.Chunks.Num() << 40; for (const auto& V : W.GetChunkVersions()) Stamp += (uint32)V.Value;
	if (Cam == GCamSec && Stamp == GStamp && GComplete) return GNodes;
	if (Cam == GCamSec && Now - GLastRun < 0.1) return GNodes; // chunks still coming in: ten times a second is enough
	if (Stamp != GStamp) for (auto It = GVis.CreateIterator(); It; ++It) if (!C.Chunks.Contains(It.Key())) It.RemoveCurrent();
	GLastRun = Now; GCamSec = Cam; GStamp = Stamp; GComplete = true; const FMCEnvironment& Env = FMCEnvironment::Get();
	GRadius = FMath::Min(Env.RenderDistance, 32); GMinSec = Env.MinY() >> 4; GNumSec = Env.Height() >> 4; GTotal = (2 * GRadius + 1) * (2 * GRadius + 1) * GNumSec; GNodes.Reset(); TArray<FMCSectionNode> Q;
	const double Budget = Now + 0.003; // solid walls of new sections: at most 3 ms a time, the others count as open until then
	const auto Fill = [&](FMCSectionNode& N) -> bool
	{
		const int64 Key = UMCWorldManager::ChunkKey(N.Pos.X, N.Pos.Z); const FMCChunk* Ch = C.Chunks.Find(Key); if (!Ch) return false; const int32 I = N.Pos.Y - Ch->MinSectionY; if (!Ch->Sections.IsValidIndex(I)) return true;
		N.bFilled = Ch->Sections[I].NonEmptyCount != 0; if (!N.bFilled) return true; const int32* Ver = W.GetChunkVersions().Find(Key); FVisEntry& E = GVis.FindOrAdd(Key);
		if (E.Version != (Ver ? *Ver : 0) || E.Vis.Num() != Ch->Sections.Num()) { E.Version = Ver ? *Ver : 0; E.Vis.Init(~0ull, Ch->Sections.Num()); E.Done.Init(false, Ch->Sections.Num()); }
		if (!E.Done[I]) { if (FPlatformTime::Seconds() > Budget) GComplete = false; else { E.Vis[I] = VisOf(Ch->Sections[I]); E.Done[I] = true; } }
		N.Vis = E.Vis[I]; return true;
	};
	const auto Put = [&](const FMCSectionNode& N) { Q.Add(N); GNodes.Add(N.Pos, N); };
	if (Cam.Y >= GMinSec && Cam.Y < GMinSec + GNumSec) { FMCSectionNode N; N.Pos = Cam; Put(N); }
	else // initializeQueueForFullUpdate from above or below the world
	{
		const bool bBelow = Cam.Y < GMinSec; TArray<FMCSectionNode> Add; const int32 Y = bBelow ? GMinSec : GMinSec + GNumSec - 1;
		for (int32 x = -GRadius; x <= GRadius; ++x) for (int32 z = -GRadius; z <= GRadius; ++z) if (InView(x, z, GRadius)) { FMCSectionNode N; N.Pos = FIntVector(Cam.X + x, Y, Cam.Z + z); N.Source = bBelow ? 2 : 1; N.Dirs = N.Source | (x > 0 ? 32 : x < 0 ? 16 : 0) | (z > 0 ? 8 : z < 0 ? 4 : 0); Add.Add(N); }
		Add.Sort([&Cam](const FMCSectionNode& A, const FMCSectionNode& B) { const auto D = [&Cam](const FIntVector& P) { return (int64)(P.X - Cam.X) * (P.X - Cam.X) + (int64)(P.Z - Cam.Z) * (P.Z - Cam.Z); }; return D(A.Pos) < D(B.Pos); }); for (const auto& N : Add) Put(N);
	}
	const FVector Mid = FVector(Cam) * 16.0 + FVector(8.0); constexpr int32 Far = 60 / 16; const double Diag = FMath::CeilToDouble(FMath::Sqrt(3.0) * 16.0);
	for (int32 h = 0; h < Q.Num(); ++h) // runUpdates
	{
		FMCSectionNode* Cur = GNodes.Find(Q[h].Pos); if (!Fill(*Cur)) { GNodes.Remove(Q[h].Pos); continue; } const FMCSectionNode N = *Cur;
		const bool bFar = FMath::Abs(N.Pos.X - Cam.X) > Far || FMath::Abs(N.Pos.Y - Cam.Y) > Far || FMath::Abs(N.Pos.Z - Cam.Z) > Far;
		for (int32 d = 0; d < 6; ++d)
		{
			const FIntVector P = N.Pos + GStep6[d]; if (!InView(P.X - Cam.X, P.Z - Cam.Z, GRadius) || FMath::Abs(P.Y - Cam.Y) > GRadius || P.Y < GMinSec || P.Y >= GMinSec + GNumSec || (N.Dirs >> (d ^ 1) & 1)) continue;
			if (N.Source) { bool bSee = false; for (int32 i = 0; i < 6 && !bSee; ++i) bSee = (N.Source >> i & 1) && CanSee(N, i ^ 1, d); if (!bSee) continue; }
			if (bFar)
			{
				const FVector O = FVector(N.Pos) * 16.0; const int32 Ax = d >> 1; // 0 Y, 1 Z, 2 X
				const bool MX = Ax == 2 ? Mid.X > O.X : Mid.X < O.X, MY = Ax == 0 ? Mid.Y > O.Y : Mid.Y < O.Y, MZ = Ax == 1 ? Mid.Z > O.Z : Mid.Z < O.Z;
				FVector K = O + FVector(MX ? 16 : 0, MY ? 16 : 0, MZ ? 16 : 0); const FVector S = (View.Eye - K).GetSafeNormal() * Diag; bool bSee = true;
				while (FVector::DistSquared(K, View.Eye) > 3600.0) { K += S; if (K.Y > (GMinSec + GNumSec) * 16 || K.Y < GMinSec * 16) break; if (!GNodes.Contains(FIntVector(FMath::FloorToInt32(K.X) >> 4, FMath::FloorToInt32(K.Y) >> 4, FMath::FloorToInt32(K.Z) >> 4))) { bSee = false; break; } }
				if (!bSee) continue;
			}
			if (FMCSectionNode* E = GNodes.Find(P)) { E->Source |= 1 << d; continue; }
			FMCSectionNode New; New.Pos = P; New.Source = 1 << d; New.Dirs = N.Dirs | 1 << d; New.Step = N.Step + 1; Put(New);
		}
	}
	return GNodes;
}

void MCSectionGraph::Counts(const FMCViewPlanes& View, int32& Rendered, int32& Total)
{
	Total = GTotal; Rendered = 0; for (const auto& N : GNodes) if (N.Value.bFilled) { const FVector Lo = FVector(N.Key) * 16.0; Rendered += View.Test(Lo, Lo + FVector(16.0)) != 0; }
}

void MCSectionGraph::Columns(const FMCViewPlanes& View, TSet<FIntPoint>& Out)
{
	for (const auto& N : GNodes) if (N.Value.bFilled) { const FVector Lo = FVector(N.Key) * 16.0; if (View.Test(Lo, Lo + FVector(16.0)) != 0) Out.Add(FIntPoint(N.Key.X, N.Key.Z)); }
}

void MCSectionGraph::Octree(const FMCViewPlanes& View, TArray<FMCOctNode>& Out)
{
	const int32 Size = (int32)FMath::RoundUpToPowerOfTwo((uint32)(2 * GRadius + 1)); const FIntVector Lo(GCamSec.X - GRadius, Size >= GNumSec ? GMinSec : GCamSec.Y - GRadius, GCamSec.Z - GRadius); const FVector Cam = FVector(GCamSec) * 16.0 + FVector(8.0);
	TArray<FIntVector> All; for (const auto& N : GNodes) if (N.Value.bFilled) All.Add(N.Key);
	const TFunction<void(const FIntVector&, int32, int32, bool, bool, const TArray<FIntVector>&)> Visit = [&](const FIntVector& L, int32 S, int32 Depth, bool bFull, bool bClose, const TArray<FIntVector>& In)
	{
		if (!In.Num()) return; FMCOctNode N; N.Lo = FVector(L) * 16.0; N.Hi = N.Lo + FVector(S * 16.0); N.Depth = Depth; N.Size = S; if (!bFull) { const int32 T = View.Test(N.Lo, N.Hi); if (!T) return; bFull = T == 2; }
		bClose = bClose && Cam.X > N.Lo.X - 32 && Cam.X < N.Hi.X - 1 + 32 && Cam.Y > N.Lo.Y - 32 && Cam.Y < N.Hi.Y - 1 + 32 && Cam.Z > N.Lo.Z - 32 && Cam.Z < N.Hi.Z - 1 + 32; N.bFull = bFull; N.bClose = bClose; Out.Add(N); if (S == 1) return;
		const int32 H = S / 2; const FIntVector M = L + FIntVector(H); TArray<FIntVector> Part[8]; for (const FIntVector& P : In) Part[(P.X >= M.X ? 4 : 0) | (P.Y >= M.Y ? 2 : 0) | (P.Z >= M.Z ? 1 : 0)].Add(P);
		const int32 Near = (Cam.X >= M.X * 16 ? 4 : 0) | (Cam.Y >= M.Y * 16 ? 2 : 0) | (Cam.Z >= M.Z * 16 ? 1 : 0); // AxisSorting: the halves on the camera's side first, the longest axis last
		const FVector D = (Cam - FVector(M) * 16.0).GetAbs(); int32 SX, SY; if (D.X > D.Y && D.X > D.Z) { SX = 4; SY = D.Y > D.Z ? 2 : 1; } else if (D.Y > D.X && D.Y > D.Z) { SY = 4; SX = D.X > D.Z ? 2 : 1; } else { SX = D.X > D.Y ? 2 : 1; SY = 3 - SX; } const int32 SZ = 7 - SX - SY;
		for (int32 i = 0; i < 8; ++i) { const int32 F = ((i & SX) ? 4 : 0) | ((i & SY) ? 2 : 0) | ((i & SZ) ? 1 : 0), K = Near ^ F; Visit(L + FIntVector(K & 4 ? H : 0, K & 2 ? H : 0, K & 1 ? H : 0), H, Depth + 1, bFull, bClose, Part[K]); }
	};
	Visit(Lo, Size, 0, false, true, All);
}
