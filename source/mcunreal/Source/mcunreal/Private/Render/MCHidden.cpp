// MCHidden.cpp: see MCHidden.h.
#include "Render/MCHidden.h"
#include "MCUnreal.h"
#include "HAL/IConsoleManager.h"
#include "Net/MCConnection.h"
#include "Net/MCPackAtlas.h" // MCPacks_Version
#include "Render/MCLook.h"
#include "Tasks/Task.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

static TAutoConsoleVariable<int32> CVarHidden(TEXT("mc.render.hidden"), 1, TEXT("1: things wholly behind solid blocks are not drawn (Performance Mode, Fast, Fancy)"));

namespace
{
	constexpr int32 GR = 6, GN = GR * 2 + 1; // sections of 16 blocks around the eye: 96 blocks each way
	struct FBits { uint64 B[64]; }; using FBitsRef = TSharedPtr<const FBits, ESPMode::ThreadSafe>;
	struct FGrid { FIntVector Low = FIntVector::ZeroValue; FBitsRef S[GN * GN * GN]; }; // sections; empty = nothing solid in it, or not known: then nothing hides
	struct FItem { uint64 Key; FVector3f Lo, Hi; FVector3f Hit; bool bHit, bSeen; }; // Hit: 0..1 in the box, the point that was seen last
	struct FHave { FVector3f Hit = FVector3f::ZeroVector, Lo = FVector3f::ZeroVector; bool bHit = false, bHidden = false; uint8 Misses = 0; uint64 Asked = 0; double SeenAt = 0; };
	struct FJob { FVector Eye; TArray<FItem> Items; TSharedPtr<const FGrid, ESPMode::ThreadSafe> Grid; uint32 Round = 0; };
	struct FColumn { int32 Version = -1; int32 MinSec = 0; TArray<FBitsRef> S; };

	TMap<uint64, FHave> GHave; TArray<FItem> GAsked; UE::Tasks::TTask<TArray<FItem>> GTask; bool bGRuns = false; TMap<int64, FColumn> GColumns; TSharedPtr<FGrid, ESPMode::ThreadSafe> GGrid; bool bGNewGrid = true;
	FIntVector GMid(MAX_int32); FVector GEye = FVector::ZeroVector, GJobEye(1e30); double GMove = 0, GLastJob = 0; int32 GHiddenNow = 0, GHiddenLast = 0, GFresh = 0; uint32 GRound = 0; bool bGOn = false;

	bool Fills(const FMCModelStore& M, uint32 Id) // a whole cube with six solid faces. The model is looked at as well: a pack may give a block of the game another shape or holes
	{
		static int32 Of = -1; static TArray<uint8> Known; if (Of != MCPacks_Version()) { Of = MCPacks_Version(); Known.Reset(); } if (!Known.IsValidIndex((int32)Id)) Known.SetNumZeroed((int32)Id + 1024); uint8& K = Known[Id]; if (K) return K == 2; K = 1;
		if (!(M.State(Id).Flags & FMCRenderState::SolidRender)) return false; const FMCStateModel* Mo = M.Model(Id); if (!Mo || Mo->bMultipart) return false;
		for (int32 V = 0; V < 6; ++V) // a block with several models: some places, all of them have to be whole
		{
			TArray<const FMCModelPart*, TInlineAllocator<8>> Parts; M.Collect(*Mo, M.State(Id), V * 3, V * 5, V * 7, Parts); uint32 Faces = 0;
			for (const FMCModelPart* P : Parts) for (const FMCBakedQuad& Q : P->Quads)
			{
				if (Q.Layer != 0 || Q.Dir > 5) continue; float Lo[3] = { 9, 9, 9 }, Hi[3] = { -9, -9, -9 }; for (int32 k = 0; k < 12; ++k) { Lo[k % 3] = FMath::Min(Lo[k % 3], Q.Pos[k]); Hi[k % 3] = FMath::Max(Hi[k % 3], Q.Pos[k]); }
				const int32 Ax = Q.Dir < 2 ? 1 : Q.Dir < 4 ? 2 : 0; bool bFull = true; for (int32 a = 0; a < 3; ++a) if (a != Ax) bFull &= Lo[a] < 0.01f && Hi[a] > 0.99f; if (bFull) Faces |= 1u << Q.Dir;
			}
			if (Faces != 63) return false;
		}
		K = 2; return true;
	}
	FBitsRef BitsOf(const FMCSection& S, const FMCModelStore& M)
	{
		if (!S.NonEmptyCount) return nullptr; if (S.bSingle) { if (!Fills(M, S.SingleStateId)) return nullptr; TSharedRef<FBits, ESPMode::ThreadSafe> R = MakeShared<FBits, ESPMode::ThreadSafe>(); FMemory::Memset(R->B, 0xff, sizeof(R->B)); return R; }
		TArray<uint8, TInlineAllocator<256>> Pal; bool bAny = S.bGlobal; if (!S.bGlobal) { Pal.SetNum(S.Palette.Num()); for (int32 i = 0; i < Pal.Num(); ++i) bAny |= (Pal[i] = Fills(M, S.Palette[i])) != 0; } if (!bAny || S.StorageBits == 0) return nullptr;
		TSharedRef<FBits, ESPMode::ThreadSafe> R = MakeShared<FBits, ESPMode::ThreadSafe>(); FMemory::Memzero(R->B); const int32 Per = 64 / S.StorageBits; const uint64 Mask = (1ull << S.StorageBits) - 1; int32 i = 0;
		for (int32 w = 0; w < S.Storage.Num() && i < 4096; ++w) { uint64 V = S.Storage[w]; for (int32 k = 0; k < Per && i < 4096; ++k, ++i, V >>= S.StorageBits) { const uint32 Raw = (uint32)(V & Mask); if (S.bGlobal ? Fills(M, Raw) : Pal.IsValidIndex((int32)Raw) && Pal[Raw]) R->B[i >> 6] |= 1ull << (i & 63); } }
		return R;
	}
	bool Solid(const FGrid& G, int32 X, int32 Y, int32 Z)
	{
		const int32 A = (X >> 4) - G.Low.X, B = (Y >> 4) - G.Low.Y, C = (Z >> 4) - G.Low.Z; if ((uint32)A >= (uint32)GN || (uint32)B >= (uint32)GN || (uint32)C >= (uint32)GN) return false;
		const FBits* S = G.S[(B * GN + C) * GN + A].Get(); if (!S) return false; const int32 I = (Y & 15) << 8 | (Z & 15) << 4 | (X & 15); return S->B[I >> 6] >> (I & 63) & 1;
	}
	bool Free(const FGrid& G, const FVector& From, const FVector& To) // no solid block on the way, the one the point lies in included
	{
		const FVector D = To - From; FIntVector P(FMath::FloorToInt32(From.X), FMath::FloorToInt32(From.Y), FMath::FloorToInt32(From.Z)); const FIntVector E(FMath::FloorToInt32(To.X), FMath::FloorToInt32(To.Y), FMath::FloorToInt32(To.Z)); int32 St[3]; double T[3], Dt[3];
		for (int32 a = 0; a < 3; ++a) { St[a] = D[a] > 0 ? 1 : -1; Dt[a] = FMath::Abs(D[a]) > 1e-9 ? 1.0 / FMath::Abs(D[a]) : 1e30; T[a] = Dt[a] >= 1e30 ? 1e30 : (D[a] > 0 ? P[a] + 1 - From[a] : From[a] - P[a]) * Dt[a]; }
		for (int32 n = 0; n < 400; ++n) { if (P == E) return true; const int32 a = T[0] < T[1] ? (T[0] < T[2] ? 0 : 2) : (T[1] < T[2] ? 1 : 2); if (T[a] > 1.0) return true; P[a] += St[a]; T[a] += Dt[a]; if (Solid(G, P.X, P.Y, P.Z)) return false; }
		return true;
	}
	TArray<FItem> Run(FJob J)
	{
		const FGrid& G = *J.Grid; const auto Part = [](uint32 N, uint32 Base) { float F = 1, R = 0; while (N) { F /= Base; R += F * (N % Base); N /= Base; } return R; };
		for (FItem& I : J.Items)
		{
			const FVector Lo(I.Lo), Size(I.Hi - I.Lo); if (I.bHit && Free(G, J.Eye, Lo + Size * FVector(I.Hit))) { I.bSeen = true; continue; } // the same point as last time, most often still in sight
			int32 N[3]; for (int32 a = 0; a < 3; ++a) N[a] = FMath::Clamp(FMath::CeilToInt32(Size[a] / 0.5), 2, 6); I.bSeen = false; I.bHit = false;
			for (int32 y = 0; y < N[1] && !I.bSeen; ++y) for (int32 z = 0; z < N[2] && !I.bSeen; ++z) for (int32 x = 0; x < N[0]; ++x) // one point in every cell of the box, another one each round
			{
				const uint32 R = J.Round * 7 + (uint32)(x + 3 * y + 5 * z); const FVector3f At((x + Part(R % 1024 + 1, 2)) / N[0], (y + Part(R % 729 + 1, 3)) / N[1], (z + Part(R % 625 + 1, 5)) / N[2]); if (Free(G, J.Eye, Lo + Size * FVector(At))) { I.bSeen = I.bHit = true; I.Hit = At; break; }
			}
		}
		return MoveTemp(J.Items);
	}
}

void MCHidden::Frame(const UMCConnection& C, const UMCWorldManager& W, const FVector& Eye)
{
	GHiddenLast = GHiddenNow; GHiddenNow = 0; const double Now = FPlatformTime::Seconds(); const FMCModelStore& M = FMCModelStore::Get(); bGOn = CVarHidden.GetValueOnGameThread() != 0 && !MCLook_On() && M.IsLoaded();
	if (bGRuns && GTask.IsCompleted())
	{
		bGRuns = false; for (const FItem& I : GTask.GetResult()) if (FHave* H = GHave.Find(I.Key)) { H->bHit = I.bHit; H->Hit = I.Hit; if (I.bSeen) { H->Misses = 0; H->bHidden = false; H->SeenAt = Now; } else { H->Misses = (uint8)FMath::Min(H->Misses + 1, 200); if (H->Misses >= 4 && Now - H->SeenAt > 0.25) H->bHidden = true; } }
	}
	GMove = FVector::Dist(Eye, GEye); GEye = Eye; if (!bGOn) { if (GHave.Num() && !bGRuns) { GHave.Reset(); GColumns.Reset(); GGrid.Reset(); GMid = FIntVector(MAX_int32); } GAsked.Reset(); return; }
	static int32 Of = -1; if (Of != MCPacks_Version()) { Of = MCPacks_Version(); GColumns.Reset(); GMid = FIntVector(MAX_int32); }
	const FIntVector Mid(FMath::FloorToInt32(Eye.X) >> 4, FMath::FloorToInt32(Eye.Y) >> 4, FMath::FloorToInt32(Eye.Z) >> 4); const TMap<int64, int32>& Ver = W.GetChunkVersions(); bool bNew = !GGrid || Mid != GMid; const double Until = Now + 0.0004;
	// The solid blocks of the columns around, the near ones first; one that has changed counts as open until it is read again
	static TArray<FIntPoint> Order; if (!Order.Num()) { for (int32 z = -GR; z <= GR; ++z) for (int32 x = -GR; x <= GR; ++x) Order.Add(FIntPoint(x, z)); Order.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.SizeSquared() < B.SizeSquared(); }); }
	for (const FIntPoint& O : Order)
	{
		const int64 Key = UMCWorldManager::ChunkKey(Mid.X + O.X, Mid.Z + O.Y); const FMCChunk* Ch = C.Chunks.Find(Key); if (!Ch) { bNew |= GColumns.Remove(Key) > 0; continue; } const int32* V = Ver.Find(Key); const int32 Is = V ? *V : 0; FColumn* K = GColumns.Find(Key); if (K && K->Version == Is) continue;
		bNew = true; if (FPlatformTime::Seconds() > Until) { if (K) { K->Version = -1; K->S.Reset(); } continue; } if (!K) K = &GColumns.Add(Key); K->Version = Is; K->MinSec = Ch->MinSectionY; K->S.Reset(Ch->Sections.Num()); for (const FMCSection& S : Ch->Sections) K->S.Add(BitsOf(S, M));
	}
	if (bNew)
	{
		if (Mid != GMid) for (auto It = GColumns.CreateIterator(); It; ++It) if (!C.Chunks.Contains(It.Key())) It.RemoveCurrent(); GMid = Mid; TSharedRef<FGrid, ESPMode::ThreadSafe> G = MakeShared<FGrid, ESPMode::ThreadSafe>(); G->Low = Mid - FIntVector(GR);
		for (const FIntPoint& O : Order) if (const FColumn* K = GColumns.Find(UMCWorldManager::ChunkKey(Mid.X + O.X, Mid.Z + O.Y))) for (int32 y = 0; y < GN; ++y) if (const int32 I = G->Low.Y + y - K->MinSec; K->S.IsValidIndex(I)) G->S[(y * GN + O.Y + GR) * GN + O.X + GR] = K->S[I]; GGrid = G; bGNewGrid = true;
	}
	if (GMove > 4.0) for (auto& H : GHave) { H.Value.bHidden = false; H.Value.Misses = 0; } // another place: all is seen until the rays say otherwise
	const bool bInside = Solid(*GGrid, FMath::FloorToInt32(Eye.X), FMath::FloorToInt32(Eye.Y), FMath::FloorToInt32(Eye.Z)); if (bInside) { for (auto& H : GHave) { H.Value.bHidden = false; H.Value.Misses = 0; } GAsked.Reset(); return; } // the head in a wall: sees through all of it
	if (!bGRuns && GAsked.Num() && (bGNewGrid || GFresh || FVector::DistSquared(Eye, GJobEye) > 0.0004 || Now - GLastJob > 0.1) && Now - GLastJob > 0.004)
	{
		FJob J; J.Eye = Eye; J.Items = MoveTemp(GAsked); J.Grid = GGrid; J.Round = ++GRound; for (FItem& I : J.Items) if (const FHave* H = GHave.Find(I.Key)) { I.bHit = H->bHit; I.Hit = H->Hit; } bGNewGrid = false; GFresh = 0; GJobEye = Eye; GLastJob = Now; bGRuns = true;
		GTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [J = MoveTemp(J)]() mutable { return Run(MoveTemp(J)); }, UE::Tasks::ETaskPriority::BackgroundHigh);
	}
	static double Tidy = 0; if (Now > Tidy) { Tidy = Now + 5.0; for (auto It = GHave.CreateIterator(); It; ++It) if (GFrameCounter - It.Value().Asked > 600) It.RemoveCurrent(); }
	GAsked.Reset();
}

bool MCHidden::Is(uint64 Key, const FVector& Lo, const FVector& Hi)
{
	if (!bGOn) return false; FHave& H = GHave.FindOrAdd(Key); if (!H.Asked) { H.SeenAt = 0; ++GFresh; } if (const FVector3f L(Lo); !L.Equals(H.Lo, 0.01f)) { H.Lo = L; ++GFresh; } /* it moves: ask again at once */ if (H.Asked != GFrameCounter) { H.Asked = GFrameCounter; const double Edge = 0.3 + FMath::Min(GMove * 3.0, 1.5); GAsked.Add({ Key, FVector3f(Lo - FVector(Edge)), FVector3f(Hi + FVector(Edge)), FVector3f::ZeroVector, false, false }); } // wider than it is, more so when the eye moves: it is there again before it comes round the corner
	if (H.bHidden) ++GHiddenNow; return H.bHidden;
}

int32 MCHidden::Count() { return GHiddenLast; }
