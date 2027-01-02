// MCUltraScene.cpp: see MCUltraScene.h.
#include "MCUltraScene.h"
#include "MCTerrainGpu.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "RenderGraphUtils.h"
#include "RHICommandList.h"
#include "RHIResourceUtils.h"
#include "ShaderCompilerCore.h"

DEFINE_LOG_CATEGORY_STATIC(LogMCUltra, Log, All);
static std::atomic<float> GUltraRange{ 0.0f }; float MCUltra_Range() { return GUltraRange; }
static TAutoConsoleVariable<int32> CVarDistance(TEXT("mc.ultra.rtdistance"), 24, TEXT("chunks round the camera that rays can hit (4..32); beyond them Java's own light says where sun and sky are"), ECVF_RenderThreadSafe);
static TAutoConsoleVariable<int32> CVarBudget(TEXT("mc.ultra.rtbudget"), 48, TEXT("thousand quads that are built into acceleration structures in one frame at most (one column always)"), ECVF_RenderThreadSafe);
static TAutoConsoleVariable<int32> CVarFit(TEXT("mc.ultra.rtfit"), 1, TEXT("1: while no column changes the card only fits the structure over all of them to what moves; 0: it makes it anew in every picture"), ECVF_RenderThreadSafe);
static TAutoConsoleVariable<int32> CVarCompact(TEXT("mc.ultra.rtcompact"), 1, TEXT("1: acceleration structures are made smaller once they are built"), ECVF_RenderThreadSafe);
TSharedPtr<const FMCUltraTables, ESPMode::ThreadSafe> GMCUltraTables;

// ---- a worker: the packed faces of a column -> places for the acceleration structure, first the solid quads, then those with holes; and the lamps in it ----
TSharedPtr<FMCUltraDecoded, ESPMode::ThreadSafe> MCUltra_Decode(const FMCUltraFetch::FItem& I, TArray<uint8> Data, int32 Role, TSharedPtr<const FMCUltraTables, ESPMode::ThreadSafe> T)
{
	TSharedPtr<FMCUltraDecoded, ESPMode::ThreadSafe> Out = MakeShared<FMCUltraDecoded, ESPMode::ThreadSafe>(); FMCUltraDecoded& O = *Out; O.Key = I.Key; O.Terrain = I.Terrain; O.Stamp = I.Stamp;
	const FMCGpuQuad* Faces = (const FMCGpuQuad*)&Data[I.VertsAt]; const FMCGpuCluster* K = (const FMCGpuCluster*)&Data[I.ClustersAt]; if (!I.NumVerts || !I.NumClusters) return Out; const uint32 First = K[0].A[2]; // the clusters count from the start of the memory block
	uint32 Lowest = First; for (int32 c = 0; c < I.NumClusters; ++c) Lowest = FMath::Min(Lowest, K[c].A[2]);
	TArray<FVector3f> Cut; TArray<uint32> CutOrder; O.Pos.Reserve(I.NumVerts * 4); O.Order.Reserve(I.NumVerts); struct FLamp { FVector3f Lo = FVector3f(1e9f), Hi = FVector3f(-1e9f); float Level = 0; uint32 Hue = 0; bool bLava = false;  uint8 Alive = 0, Hang = 0, Sky = 0; }; TMap<FIntVector4, FLamp> Lamps; const int32 TW = T ? T->W / 16 : 0;
	for (int32 c = 0; c < I.NumClusters; ++c)
	{
		const int32 Sec = (int32)(int16)(uint16)((K[c].A[0] >> 24) | (K[c].A[1] >> 24) << 8), Num = K[c].A[3] & 0xff; if (K[c].A[3] >> 16 & 1 || K[c].A[3] >> 24 & 1) continue; /* an order, not faces */ const uint32 At = K[c].A[2] - Lowest; if (At + Num > (uint32)I.NumVerts) continue;
		for (int32 q = 0; q < Num; ++q)
		{
			if (!MCFaces::Valid(Faces[At + q])) { O = FMCUltraDecoded(); O.Key = I.Key; O.Terrain = I.Terrain; O.Stamp = I.Stamp; O.bShort = true; return Out; } FMCGpuVertex V[4]; MCFaces::Unpack(Faces[At + q], V);
			FVector3f P[4]; uint32 Lo[2] = { 65535, 65535 }, Hi[2] = { 0, 0 };
			for (int32 k = 0; k < 4; ++k) { const FMCGpuVertex& S = V[k]; P[k] = FVector3f((S.PosXY & 0xffff) / 2048.0f - 1.0f, (S.PosZLight & 0xffff) / 2048.0f - 1.0f, (S.PosXY >> 16) / 2048.0f - 1.0f + Sec * 16.0f); const uint32 U[2] = { S.UV & 0xffff, S.UV >> 16 }; for (int32 a = 0; a < 2; ++a) { Lo[a] = FMath::Min(Lo[a], U[a]); Hi[a] = FMath::Max(Hi[a], U[a]); } }
			uint8 Tile = 0; const int32 X0 = (Lo[0] + 8) >> 8, X1 = FMath::Max(X0, (int32)((Hi[0] - FMath::Min(Hi[0], 8u)) >> 8)), Y0 = (Lo[1] + 8) >> 8, Y1 = FMath::Max(Y0, (int32)((Hi[1] - FMath::Min(Hi[1], 8u)) >> 8)); // the atlas in 1/16 texel
			if (TW && Role == 1) for (int32 y = Y0; y <= Y1; ++y) for (int32 x = X0; x <= X1; ++x) { const int32 J = y * TW + x; if (T->Tile.IsValidIndex(J)) Tile |= T->Tile[J]; }
			if (V[0].Color >> 24 == 0) Tile &= ~1; // fast leaves: no holes
			const bool bCut = Role == 4 || (Tile & 1); const uint32 Word = (At + q) | (uint32)(Tile >> 4) << 24; (bCut ? Cut : O.Pos).Append(P, 4); (bCut ? CutOrder : O.Order).Add(Word);
			if (Tile & 2)
			{
				uint32 Level = 0; for (int32 k = 0; k < 4; ++k) Level = FMath::Max(Level, (V[k].PosZLight >> 16) & 0xff); if (Level < 40) continue; const uint32 A = V[0].Color >> 24, Hue = A < 128 ? 0 : 255 - A; const bool bLava = (Tile & 4) != 0;
				const FVector3f Mid = (P[0] + P[1] + P[2] + P[3]) * 0.25f, N = ((P[1] - P[0]) ^ (P[2] - P[0])).GetSafeNormal() * -1.0f; const FVector3f In = Mid - N * 0.05f; const int32 Sh = bLava ? 2 : 0;
				FLamp& L = Lamps.FindOrAdd(FIntVector4(FMath::FloorToInt32(In.X) >> Sh, FMath::FloorToInt32(In.Y) >> Sh, FMath::FloorToInt32(In.Z) >> Sh, bLava ? 1 : 0)); for (const FVector3f& Q : P) { L.Lo = FVector3f::Min(L.Lo, Q); L.Hi = FVector3f::Max(L.Hi, Q); } if (bLava) L.Hi.Z = FMath::Max(L.Hi.Z, In.Z + 1.1f); /* it lights the ground beside it, which lies as high as itself */ L.Level = FMath::Max(L.Level, Level / 240.0f); L.Hue = Hue ? Hue : L.Hue; L.bLava |= bLava; if (const int32 Ja = Y0 * TW + X0; T->Alive.IsValidIndex(Ja) && T->Alive[Ja]) L.Alive = T->Alive[Ja]; for (int32 k = 0; k < 4; ++k) { const uint32 Hc = V[k].Color >> 24; if (Hc > 0 && Hc < 121) { L.Hang = FMath::Max(L.Hang, (uint8)Hc); L.Sky = (uint8)FMath::Min(15u, (V[k].PosZLight >> 24) / 16); } }
			}
		}
	}
	O.bShort = (O.Order.Num() + CutOrder.Num()) * 2 < I.NumVerts; O.NumOpaque = O.Order.Num(); O.NumCut = CutOrder.Num(); O.Pos.Append(Cut); O.Order.Append(CutOrder);
	for (const auto& L : Lamps) { const FLinearColor H = MCTerrainGpu_LightHue((uint8)L.Value.Hue); O.Lights.Add({ FVector4f((L.Value.Lo + L.Value.Hi) * 0.5f, L.Value.Level), FVector4f(H.R, H.G, H.B, L.Value.bLava ? 1.0f : 0.0f), FVector4f((L.Value.Hi - L.Value.Lo) * 0.5f, (float)(L.Value.Alive + 16 * (L.Value.Hang ? L.Value.Hang + 128 * L.Value.Sky : 0))) }); }
	return Out;
}

// ---- compute: descriptions of the instances as DirectX wants them ----
class FMCUltraInstancesCS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FMCUltraInstancesCS); SHADER_USE_PARAMETER_STRUCT(FMCUltraInstancesCS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, Inst)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint2>, InstAddresses)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FMCInstanceDesc>, RWDescs)
		SHADER_PARAMETER(uint32, NumInstances)
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6); }
};
IMPLEMENT_GLOBAL_SHADER(FMCUltraInstancesCS, "/MCTerrain/MCUltraInstances.usf", "InstancesCS", SF_Compute);

BEGIN_SHADER_PARAMETER_STRUCT(FMCUltraTopPass, )
	RDG_BUFFER_ACCESS(Scratch, ERHIAccess::UAVCompute)
	RDG_BUFFER_ACCESS(Descs, ERHIAccess::SRVCompute)
	RDG_BUFFER_ACCESS(Top, ERHIAccess::BVHWrite)
END_SHADER_PARAMETER_STRUCT()

static FBufferRHIRef MakeBuffer(FRHICommandListBase& R, const TCHAR* Name, uint32 Bytes, uint32 Stride, EBufferUsageFlags Extra, ERHIAccess State = ERHIAccess::SRVMask) { return R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(Name, Bytes, Stride).AddUsage(EBufferUsageFlags::ShaderResource | Extra).SetInitialState(State)); }
static FIntPoint KeyChunk(int64 K) { return FIntPoint((int32)(K >> 32), (int32)(uint32)(K & 0xffffffff)); }

void FMCUltraScene::Drop(FColumn& C) { Unplace(C); if (C.Geometry) { Stats.BlasBytes -= C.Geometry->GetSizeInfo().ResultSize; Stats.Quads -= C.NumOpaque + C.NumCut; } if (C.OrderAt >= 0) { OrderSpans.Free(C.OrderAt, C.OrderNum); OrderUsed -= C.OrderNum; } C.Geometry.SafeRelease(); C.OrderAt = -1; if (C.Lights.Num()) bLightsNew = true; C.Lights.Reset(); C.NumOpaque = C.NumCut = 0; }

void FMCUltraScene::Clear()
{
	for (auto& T : Tasks) T.Wait(); Tasks.Reset(); if (LampTask.IsValid()) LampTask.Wait(); LampTask = {}; Lamps.Reset(); SentLamps.Reset(); KeptCells.SafeRelease(); KeptList.SafeRelease(); KeptLights.SafeRelease(); Idle.Reset(); Between.SafeRelease(); Work.SafeRelease(); bLightsNew = true; Fetches.Reset(); Ready.Reset(); Columns.Reset(); Places.Reset(); Fresh.Reset(); Wanted.Reset(); Known.Reset(); Seats.Reset(); TopInst.Reset(); TopGeo.Reset(); WaterNow.Reset(); GlassNow.Reset(); bTopNew = true; TopNum = 0; LastAt = AskedAt = SeatsFor = FIntPoint(MAX_int32, 0); AskLeft = Missed = 0; bCrowded = false; OrderSpans.Reset(); Verts.SafeRelease(); Index.SafeRelease(); Order.SafeRelease(); OrderSRV.SafeRelease(); Scene.SafeRelease(); SceneBuffer.SafeRelease(); Addresses.SafeRelease(); AddressBytes = 0; Moving.Reset(); Near.Geometry.SafeRelease(); Near.SRV.SafeRelease(); Near.Places.SafeRelease(); Near.Faces.SafeRelease(); Near.Work.SafeRelease(); Near.bNew = false; Me = FSmall(); Stats = FMCUltraStats(); bLightsNew = true; SpiralAt = 0; NearLights.Reset(); bFull = false; Reach = 0; OrderUsed = 0;
}

// Work memory that is kept and only ever grows. Spares the driver new buffers of some MB for every batch.
static FBufferRHIRef Keep(FRHICommandListBase& R, FBufferRHIRef& B, const TCHAR* Name, uint64 Bytes, uint64 Least)
{
	if (!B || B->GetSize() < Bytes) { const uint32 Size = (uint32)Align(FMath::Max(Bytes + Bytes / 2, Least), (uint64)65536); B = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(Name, Size, (uint32)GRHIRayTracingScratchBufferAlignment).AddUsage(EBufferUsageFlags::RayTracingScratch).SetInitialState(ERHIAccess::UAVCompute)); }
	return B;
}

// Which columns are missing or have changed since they were built: they are copied back from the card, a few MB a frame. First what the terrain has touched (Wanted), the near ones before the others; all of them once round after every step into another chunk.
void FMCUltraScene::Ask(FRDGBuilder& G, const FVector& Eye)
{
	const int32 R = FMath::Clamp(CVarDistance.GetValueOnRenderThread(), 4, 32); if (Reach <= 0 || SpiralRange != R) Reach = R; Range = Reach * 16.0f; GUltraRange = Range; if (SpiralRange != R) { SpiralRange = R; SpiralAt = 0; Spiral.Reset(); for (int32 y = -R; y <= R; ++y) for (int32 x = -R; x <= R; ++x) if (x * x + y * y <= R * R) Spiral.Add({ x, y }); Spiral.Sort([](const FIntPoint& A, const FIntPoint& B) { const int32 a = A.X * A.X + A.Y * A.Y, b = B.X * B.X + B.Y * B.Y; return a != b ? a < b : A.X != B.X ? A.X < B.X : A.Y < B.Y; }); }
	if (Fetches.Num() >= 6 || Ready.Num() + Tasks.Num() > 256) return; const FIntPoint C(FMath::FloorToInt32(Eye.X / 16.0), FMath::FloorToInt32(Eye.Y / 16.0)); if (C != AskedAt || Reach != LastReach) { AskedAt = C; Again(); } if (AskLeft <= 0 && !Wanted.Num()) return; TUniquePtr<FMCUltraFetch> F = MakeUnique<FMCUltraFetch>(); struct FCopy { FRHIBuffer* From; uint32 Src, Dst, Bytes; }; TArray<FCopy> Copies; constexpr uint32 Most = 2 * 1024 * 1024;
	const auto Look = [&](FIntPoint Off)
	{
		if (Off.X * Off.X + Off.Y * Off.Y > Reach * Reach) return; const FIntPoint P = C + Off; const int64 Key = ((int64)P.X << 32) | (uint32)P.Y;
		for (int32 t = 0; t < Terrains.Num(); ++t) if (const auto T = Terrains[t].Pin()) if (const FMCGpuSlot* S = T->Slots.Find(Key))
		{
			FColumn& Col = Columns.FindOrAdd({ t, Key }); if (Col.Stamp == S->Stamp || Col.Asked == S->Stamp) continue; FRHIBuffer *V, *K; FRHIShaderResourceView* View; if (!T->Pool(S->Pool, V, K, View)) continue;
			const uint32 Vb = S->NumVerts * sizeof(FMCGpuQuad), Kb = S->NumClusters * 32; Col.Asked = S->Stamp; F->Items.Add({ Key, t, S->Stamp, F->Bytes, F->Bytes + Vb, S->NumVerts, S->NumClusters }); Copies.Add({ V, (uint32)S->Verts * (uint32)sizeof(FMCGpuQuad), F->Bytes, Vb }); Copies.Add({ K, (uint32)S->Clusters * 32, F->Bytes + Vb, Kb }); F->Bytes += Vb + Kb;
		}
	};
	for (const bool bNear : { true, false }) for (int32 i = 0; i < Wanted.Num() && F->Bytes < Most;) { const FIntPoint Off = KeyChunk(Wanted[i].Key) - C; if ((Off.X * Off.X + Off.Y * Off.Y <= 26) != bNear) { ++i; continue; } Look(Off); Wanted.RemoveAtSwap(i, EAllowShrinking::No); }
	if (AskLeft > 0) { const int32 Close = FMath::Min(81, Spiral.Num()); for (int32 i = 0; i < Close && F->Bytes < Most; ++i) Look(Spiral[i]); } for (int32 n = 0; n < 400 && AskLeft > 0 && F->Bytes < Most; ++n) { SpiralAt = SpiralAt + 1 < Spiral.Num() ? SpiralAt + 1 : 0; Look(Spiral[SpiralAt]); --AskLeft; }
	if (!F->Items.Num()) return;
	F->Back = Idle.Num() ? Idle.Pop(EAllowShrinking::No) : MakeUnique<FRHIGPUBufferReadback>(TEXT("MCUltra.Fetch")); FRHIGPUBufferReadback* Back = F->Back.Get(); if (!Between || Between->GetSize() < F->Bytes) Between = MakeBuffer(G.RHICmdList, TEXT("MCUltra.FetchCopy"), FMath::Max(Align(F->Bytes + F->Bytes / 4, 65536u), Most * 2), 16, EBufferUsageFlags::Static | EBufferUsageFlags::SourceCopy, ERHIAccess::CopySrc); const uint32 Bytes = Between->GetSize(); /* always the same size, so nothing is made anew */ Fetches.Add(MoveTemp(F)); TArray<TRefCountPtr<FRHIBuffer>> Hold; for (const FCopy& K : Copies) Hold.AddUnique(K.From);
	AddPass(G, RDG_EVENT_NAME("MCUltraFetch"), [Copies = MoveTemp(Copies), Hold = MoveTemp(Hold), Mid = Between, Back, Bytes](FRHICommandListImmediate& L)
	{
		L.Transition(FRHITransitionInfo(Mid, ERHIAccess::CopySrc, ERHIAccess::CopyDest)); TArray<FRHITransitionInfo> A, B; for (const auto& H : Hold) { A.Emplace(H.GetReference(), ERHIAccess::SRVMask, ERHIAccess::CopySrc); B.Emplace(H.GetReference(), ERHIAccess::CopySrc, ERHIAccess::SRVMask); }
		L.Transition(A); for (const FCopy& C : Copies) L.CopyBufferRegion(Mid, C.Dst, C.From, C.Src, C.Bytes); L.Transition(B); L.Transition(FRHITransitionInfo(Mid, ERHIAccess::CopyDest, ERHIAccess::CopySrc)); Back->EnqueueCopy(L, Mid, Bytes);
	});
}

void FMCUltraScene::Take()
{
	if (Fetches.Num() && Fetches[0]->Back->IsReady()) // one a frame
	{
		TUniquePtr<FMCUltraFetch> F = MoveTemp(Fetches[0]); Fetches.RemoveAt(0); const uint8* D = (const uint8*)F->Back->Lock(F->Bytes); if (!D) { F->Back->Unlock(); for (const FMCUltraFetch::FItem& I : F->Items) if (FColumn* K = Columns.Find({ I.Terrain, I.Key })) K->Asked = 0; Again(); return; }
		for (FMCUltraFetch::FItem I : F->Items)
		{
			const auto T = Terrains.IsValidIndex(I.Terrain) ? Terrains[I.Terrain].Pin() : nullptr; if (!T) continue; TArray<uint8> Own(D + I.VertsAt, I.NumVerts * sizeof(FMCGpuQuad) + I.NumClusters * 32); I.ClustersAt -= I.VertsAt; I.VertsAt = 0;
			Tasks.Add(UE::Tasks::Launch(TEXT("MCUltraDecode"), [I, Own = MoveTemp(Own), Role = T->Role, Tables = GMCUltraTables]() mutable { return MCUltra_Decode(I, MoveTemp(Own), Role, Tables); }, UE::Tasks::ETaskPriority::BackgroundNormal));
		}
		F->Back->Unlock(); Idle.Add(MoveTemp(F->Back));
	}
	for (int32 i = 0; i < Tasks.Num();) if (Tasks[i].IsCompleted()) { Ready.Add(Tasks[i].GetResult()); Tasks.RemoveAtSwap(i, EAllowShrinking::No); } else ++i;
}

// Builds what has been decoded, nearest first, within the budget. The places go through one buffer that is written anew every frame: a finished structure does not need them.
void FMCUltraScene::Build(FRDGBuilder& G, const FVector& Eye)
{
	FRHICommandListImmediate& R = G.RHICmdList; const int32 Budget = FMath::Clamp(CVarBudget.GetValueOnRenderThread(), 1, 512) * 1024; constexpr int32 RoomQuads = 256 * 1024, OrderMost = 14 * 1024 * 1024;
	if (!Index)
	{
		TArray<uint32> I; I.SetNumUninitialized(SegmentQuads * 6); for (int32 q = 0; q < SegmentQuads; ++q) { const uint32 b = q * 4; const uint32 Six[6] = { b, b + 1, b + 2, b, b + 2, b + 3 }; FMemory::Memcpy(&I[q * 6], Six, 24); }
		Index = UE::RHIResourceUtils::CreateIndexBufferFromArray(R, TEXT("MCUltra.Index"), EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource, MakeConstArrayView(I)); Verts = MakeBuffer(R, TEXT("MCUltra.Places"), RoomQuads * 48, 12, EBufferUsageFlags::Static);
		Order = MakeBuffer(R, TEXT("MCUltra.Order"), OrderMost * 4, 4, EBufferUsageFlags::Static); OrderSRV = R.CreateShaderResourceView(Order, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Order)); Stats.OtherBytes = (int64)I.Num() * 4 + RoomQuads * 48 + OrderMost * 4;
	}
	if (!Ready.Num()) return; const FVector2f E(Eye.X / 16.0, Eye.Y / 16.0); const auto Away = [&E](int64 K) { const FIntPoint P = KeyChunk(K); return FMath::Square(P.X + 0.5f - E.X) + FMath::Square(P.Y + 0.5f - E.Y); }; Ready.Sort([&](const auto& A, const auto& B) { return Away(A->Key) < Away(B->Key); });
	struct FJob { TSharedPtr<FMCUltraDecoded, ESPMode::ThreadSafe> D; int32 At; int32 OrderAt; }; TArray<FJob> Jobs; TArray<FRayTracingGeometryBuildParams> Params; int32 Quads = 0, Done = 0; uint64 Scratch = 0;
	const double Start = FPlatformTime::Seconds(); for (; Done < Ready.Num() && Jobs.Num() < 48 && (!Jobs.Num() || FPlatformTime::Seconds() - Start < 0.0008); ++Done)
	{
		const auto& D = Ready[Done]; const int32 N = FMath::Min(D->NumOpaque, SegmentQuads) + FMath::Min(D->NumCut, SegmentQuads); if (Quads && Quads + N > Budget) break; if (Quads + N > RoomQuads) break; FColumn* C = Columns.Find({ D->Terrain, D->Key }); if (!C || C->Asked != D->Stamp) continue; // changed again meanwhile, or out of reach
		if (D->bShort && C->Tries < 6) { ++C->Tries; C->Asked = 0; Wanted.Add({ D->Terrain, D->Key }); continue; } /* came back before it was on the card: once more, and what is there stays until then */ Drop(*C); C->Tries = 0; C->Stamp = D->Stamp; if (D->Lights.Num()) { C->Lights = MoveTemp(D->Lights); bLightsNew = true; } if (!N) continue; const int32 Num = D->Order.Num(), At = OrderSpans.Allocate(Num); if (At + Num > OrderMost) // full: the rays reach less far from now on, and the farthest columns make room. Until 2026-12-27 whoever came last stayed out for good, also right beside the player: chunks without water
		{
			OrderSpans.Free(At, Num); C->Stamp = C->Asked = 0; const FIntPoint Here(FMath::FloorToInt32(Eye.X / 16.0), FMath::FloorToInt32(Eye.Y / 16.0)); if (Reach > 8) --Reach; UE_LOG(LogMCUltra, Log, TEXT("ULTRA: no room for more faces, the rays reach %d chunks now"), Reach);
			for (auto& K : Columns) { const FIntPoint P = KeyChunk(K.Key.Key) - Here; if (P.X * P.X + P.Y * P.Y > Reach * Reach) { Drop(K.Value); K.Value.Stamp = K.Value.Asked = 0; } } bFull = true; Again(); continue;
		}
		OrderUsed += Num;
		C->OrderAt = At; Fresh.Add({ D->Terrain, D->Key }); C->OrderNum = Num; C->NumOpaque = D->NumOpaque; C->NumCut = D->NumCut;
		FRayTracingGeometryInitializer I; I.DebugName = FDebugName(FName(TEXT("MCUltra.Column"))); I.IndexBuffer = Index; I.IndexBufferStride = 4; I.GeometryType = RTGT_Triangles; I.bFastBuild = false; I.bAllowUpdate = false; I.bAllowCompaction = CVarCompact.GetValueOnRenderThread() != 0;
		const auto Seg = [&](int32 First, int32 Count, bool bOpaque) { if (!Count) return; FRayTracingGeometrySegment& S = I.Segments.AddDefaulted_GetRef(); Count = FMath::Min(Count, SegmentQuads); S.VertexBuffer = Verts; S.VertexBufferElementType = VET_Float3; S.VertexBufferStride = 12; S.VertexBufferOffset = (Quads + First) * 48; S.MaxVertices = Count * 4; S.NumPrimitives = Count * 2; S.bForceOpaque = bOpaque; S.bAllowDuplicateAnyHitShaderInvocation = true; I.TotalPrimitiveCount += Count * 2; };
		Seg(0, D->NumOpaque, true); Seg(D->NumOpaque, D->NumCut, false); C->Geometry = R.CreateRayTracingGeometry(I); const FRayTracingAccelerationStructureSize Size = C->Geometry->GetSizeInfo(); Stats.BlasBytes += Size.ResultSize; Stats.Quads += D->NumOpaque + D->NumCut; Scratch = Align(Scratch + Size.BuildScratchSize, (uint64)GRHIRayTracingScratchBufferAlignment);
		FRayTracingGeometryBuildParams& B = Params.AddDefaulted_GetRef(); B.Geometry = C->Geometry; Jobs.Add({ D, Quads, At }); Quads += D->Order.Num(); if (Scratch > 12 * 1024 * 1024) { ++Done; break; }
	}
	Ready.RemoveAt(0, Done, EAllowShrinking::No); if (!Jobs.Num()) return;
	FBufferRHIRef Staging; Staging = MakeBuffer(R, TEXT("MCUltra.Upload"), Quads * 52, 4, EBufferUsageFlags::Volatile, ERHIAccess::CopySrc); uint8* To; To = (uint8*)R.LockBuffer(Staging, 0, Quads * 52, RLM_WriteOnly); for (const FJob& J : Jobs) { FMemory::Memcpy(To + J.At * 48, J.D->Pos.GetData(), J.D->Pos.Num() * 12); FMemory::Memcpy(To + Quads * 48 + J.At * 4, J.D->Order.GetData(), J.D->Order.Num() * 4); } R.UnlockBuffer(Staging);
	struct FPut { uint32 Src, Dst, Bytes; }; TArray<FPut> Puts; for (const FJob& J : Jobs) Puts.Add({ (uint32)(Quads * 48 + J.At * 4), (uint32)J.OrderAt * 4, (uint32)J.D->Order.Num() * 4 });
	AddPass(G, RDG_EVENT_NAME("MCUltraBuild %d columns %d quads", Jobs.Num(), Quads), [Params = MoveTemp(Params), Puts = MoveTemp(Puts), Staging, Quads, Scratch, Room = Keep(R, Work, TEXT("MCUltra.Scratch"), Scratch, 16 * 1024 * 1024), V = Verts, O = Order](FRHICommandListImmediate& L)
	{
		L.Transition({ FRHITransitionInfo(V, ERHIAccess::SRVMask, ERHIAccess::CopyDest), FRHITransitionInfo(O, ERHIAccess::SRVMask, ERHIAccess::CopyDest) }); L.CopyBufferRegion(V, 0, Staging, 0, Quads * 48); for (const FPut& P : Puts) L.CopyBufferRegion(O, P.Dst, Staging, P.Src, P.Bytes);
		L.Transition({ FRHITransitionInfo(V, ERHIAccess::CopyDest, ERHIAccess::SRVMask), FRHITransitionInfo(O, ERHIAccess::CopyDest, ERHIAccess::SRVMask) });
		L.Transition(FRHITransitionInfo(Room, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute)); FRHIBufferRange Range; Range.Buffer = Room; Range.Offset = 0; Range.Size = Scratch; L.BuildAccelerationStructures(Params, Range);
		TArray<FRHITransitionInfo> Done2; for (const auto& P : Params) Done2.Emplace(P.Geometry.GetReference(), ERHIAccess::BVHWrite, ERHIAccess::BVHRead); L.Transition(Done2);
	});
}

// A structure for faces that do not come from the terrain, built the quick way.
void FMCUltraScene::Small(FRDGBuilder& G, FSmall& M)
{
	if (!M.bNew || !Index) return; M.bNew = false; M.Geometry.SafeRelease(); const int32 Q = FMath::Min(M.Pos.Num() / 4, 65536), Solid = FMath::Min(M.NumSolid, Q); M.Num = Q; if (!Q) return; FRHICommandListImmediate& R = G.RHICmdList;
	const auto Up = [&R](FBufferRHIRef& B, const TCHAR* Name, const void* D, uint32 Bytes, uint32 Stride) { const bool bNew = !B || B->GetSize() < Bytes; if (bNew) B = MakeBuffer(R, Name, (FMath::Max(Bytes + Bytes / 2, 262144u) / 192 + 1) * 192, Stride, EBufferUsageFlags::Static); void* To = R.LockBuffer(B, 0, Bytes, RLM_WriteOnly); FMemory::Memcpy(To, D, Bytes); R.UnlockBuffer(B); return bNew; };
	Up(M.Places, TEXT("MCUltra.SmallPlaces"), M.Pos.GetData(), Q * 48, 12); if (Up(M.Faces, TEXT("MCUltra.SmallVerts"), M.Verts.GetData(), Q * 64, 16) || !M.SRV) M.SRV = R.CreateShaderResourceView(M.Faces, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(M.Faces)); const FBufferRHIRef P = M.Places; M.Pos.Reset(); M.Verts.Reset();
	FRayTracingGeometryInitializer I; I.DebugName = FDebugName(FName(TEXT("MCUltra.Small"))); I.IndexBuffer = Index; I.IndexBufferStride = 4; I.GeometryType = RTGT_Triangles; I.bFastBuild = true; I.bAllowCompaction = false; I.TotalPrimitiveCount = Q * 2;
	const auto Seg = [&](int32 First, int32 Count, bool bOpaque) { if (Count <= 0) return; FRayTracingGeometrySegment& S = I.Segments.AddDefaulted_GetRef(); S.VertexBuffer = P; S.VertexBufferElementType = VET_Float3; S.VertexBufferStride = 12; S.VertexBufferOffset = First * 48; S.MaxVertices = Count * 4; S.NumPrimitives = Count * 2; S.bForceOpaque = bOpaque; }; Seg(0, Solid, true); Seg(Solid, Q - Solid, false);
	M.NumSolid = Solid; M.Geometry = R.CreateRayTracingGeometry(I); const uint64 Scratch = Align(M.Geometry->GetSizeInfo().BuildScratchSize, (uint64)GRHIRayTracingScratchBufferAlignment);
	AddPass(G, RDG_EVENT_NAME("MCUltraSmall %d quads", Q), [Geo = M.Geometry, Scratch, Room = Keep(R, M.Work, TEXT("MCUltra.SmallScratch"), Scratch, 1024 * 1024)](FRHICommandListImmediate& L)
	{
		L.Transition(FRHITransitionInfo(Room, ERHIAccess::UAVCompute, ERHIAccess::UAVCompute)); FRHIBufferRange Range; Range.Buffer = Room; Range.Offset = 0; Range.Size = Scratch; FRayTracingGeometryBuildParams B; B.Geometry = Geo; L.BuildAccelerationStructures(MakeConstArrayView(&B, 1), Range); L.Transition(FRHITransitionInfo(Geo.GetReference(), ERHIAccess::BVHWrite, ERHIAccess::BVHRead));
	});
}

// ---- the columns that the structure over all of them holds ----
void FMCUltraScene::Unplace(FColumn& C) { if (C.At < 0) return; const int32 I = C.At; C.At = INDEX_NONE; Places.RemoveAtSwap(I, EAllowShrinking::No); if (Places.IsValidIndex(I)) if (FColumn* O = Columns.Find(Places[I].Key)) O->At = I; bTopNew = true; }

void FMCUltraScene::Place(const FKey& K, FColumn& C) // a changed column keeps its old shape for the few frames until the new one is built: colours in a mirror can be wrong that long, but no light leaks in
{
	const auto T = C.Geometry && Terrains.IsValidIndex(K.Terrain) ? Terrains[K.Terrain].Pin() : nullptr; const FMCGpuSlot* S = T ? T->Shape(K.Key, C.Stamp) : nullptr; FRHIBuffer *V, *Cl; FRHIShaderResourceView* View; if (!S || S->Pool < 0 || !T->Pool(S->Pool, V, Cl, View)) { Unplace(C); return; }
	const int32* Seat = Seats.Find(View); if (!Seat && Seats.Num() < MaxPools - SmallPools) { const int32 N = Seats.Num(); SeatSRV[N] = View; Seat = &Seats.Add(View, N); bTopNew = true; } if (!Seat) { bCrowded = true; ++Missed; Unplace(C); return; } // every component counts its memory blocks from 0: here all have their own seat
	const FPlace N{ K, KeyChunk(K.Key), C.Geometry, (uint32)*Seat, (uint32)S->Verts, C.NumOpaque ? (uint32)C.OrderAt : (uint32)(C.OrderAt + C.NumOpaque), (uint32)(C.OrderAt + C.NumOpaque), T->Role };
	if (C.At < 0) { C.At = Places.Add(N); bTopNew = true; return; } FPlace& O = Places[C.At]; if (O.Geo != N.Geo || O.Seat != N.Seat || O.Verts != N.Verts || O.Base != N.Base || O.CutBase != N.CutBase) { O = N; bTopNew = true; }
}

// The memory blocks get their seats by how near their chunks are. At 128 chunks there were more of them than seats, and whichever came last stayed out: the ground of a chunk was missing for the rays while its water was there (dark patches in the sea with straight edges)
void FMCUltraScene::NewSeats()
{
	TMap<FRHIShaderResourceView*, int32> Closest; const FIntPoint Here(Origin.X >> 4, Origin.Y >> 4); SeatsFor = Here; Seats.Reset(); for (FRHIShaderResourceView*& V : SeatSRV) V = nullptr;
	for (const auto& K : Columns) if (K.Value.Geometry) { const auto T = Terrains[K.Key.Terrain].Pin(); const FMCGpuSlot* S = T ? T->Shape(K.Key.Key, K.Value.Stamp) : nullptr; FRHIBuffer *V, *Cl; FRHIShaderResourceView* View; if (!S || S->Pool < 0 || !T->Pool(S->Pool, V, Cl, View)) continue; const FIntPoint P = KeyChunk(K.Key.Key) - Here; const int32 D = P.X * P.X + P.Y * P.Y; int32& Best = Closest.FindOrAdd(View, MAX_int32); Best = FMath::Min(Best, D); }
	bCrowded = Closest.Num() > MaxPools - SmallPools; Closest.ValueSort([](int32 A, int32 B) { return A < B; }); for (const auto& N : Closest) { const int32 Seat = Seats.Num(); if (Seat >= MaxPools - SmallPools) break; Seats.Add(N.Key, Seat); SeatSRV[Seat] = N.Key; }
}

void FMCUltraScene::Follow()
{
	TArray<const void*> Now; bool bAll = bCrowded && SeatsFor != FIntPoint(Origin.X >> 4, Origin.Y >> 4); for (const auto& W : Terrains) { const auto T = W.Pin(); Now.Add(T.Get()); bAll |= T && T->bAllTouched; } if (Now != Known) { Known = MoveTemp(Now); bAll = true; }
	if (bAll) // a memory block has come or gone, or a whole terrain
	{
		Fresh.Reset(); Missed = 0; bTopNew = true; for (const auto& W : Terrains) if (const auto T = W.Pin()) { T->bAllTouched = false; T->Touched.Reset(); }
		for (auto It = Columns.CreateIterator(); It; ++It) { const auto T = Terrains.IsValidIndex(It.Key().Terrain) ? Terrains[It.Key().Terrain].Pin() : nullptr; if (!T || !T->Slots.Contains(It.Key().Key)) { Drop(It.Value()); It.RemoveCurrent(); } }
		NewSeats(); for (auto& K : Columns) Place(K.Key, K.Value); Again(); return;
	}
	for (int32 t = 0; t < Terrains.Num(); ++t) if (const auto T = Terrains[t].Pin(); T && T->Touched.Num())
	{
		for (const int64 Key : T->Touched) { const FKey K{ t, Key }; const FMCGpuSlot* S = T->Slots.Find(Key); FColumn* C = Columns.Find(K); if (S && (!C || C->Stamp != S->Stamp)) { const FIntPoint P = KeyChunk(Key) - AskedAt; if (P.X * P.X + P.Y * P.Y <= Reach * Reach) { Wanted.Add(K); if (Wanted.Num() > 4096) { Wanted.Reset(); Again(); } } } if (!C) continue; if (S) Place(K, *C); else { Drop(*C); Columns.Remove(K); } } T->Touched.Reset();
	}
	for (const FKey& K : Fresh) if (FColumn* C = Columns.Find(K)) Place(K, *C); Fresh.Reset();
}

// The structure over all columns. The card makes it anew only when a column has come, gone or changed, and now and then besides; in between it only fits it to what moves (mobs, the own body), which is a fraction of the work.
void FMCUltraScene::Top(FRDGBuilder& G)
{
	const bool bNew = bTopNew || TopOrigin != Origin; if (bNew)
	{
		bTopNew = false; TopOrigin = Origin; TopInst.Reset(); TopGeo.Reset(); WaterNow.Reset(); GlassNow.Reset(); bTopGlass = false; for (const FPlace& K : Places)
		{
			TopInst.Add(FUintVector4(K.Seat | (uint32)K.Role << 8, K.Verts, K.Base, K.CutBase)); TopInst.Add(FUintVector4((uint32)(K.P.X * 16 - Origin.X), (uint32)(K.P.Y * 16 - Origin.Y), (uint32)-Origin.Z, 0)); TopGeo.Add(K.Geo); if (K.Role == 2) WaterNow.Add(K.P); else if (K.Role == 4) { GlassNow.Add(K.P); bTopGlass = true; }
		}
	}
	TArray<FUintVector4>& Inst = TopInst; TArray<FRHIRayTracingGeometry*>& Geo = TopGeo; Inst.SetNum(Places.Num() * 2, EAllowShrinking::No); Geo.SetNum(Places.Num(), EAllowShrinking::No); /* what moves is put behind them in every picture */ FMemory::Memcpy(PoolSRV, SeatSRV, sizeof(PoolSRV)); Stats.Dropped = Missed; bGlass = bTopGlass; bNearGlass = false; uint32 MovingNow = 0;
	int32 SmallSeat = MaxPools - SmallPools; // seats of their own
	const auto Put = [&](const FSmall& M, bool bMob, bool bMe = false) // solid quads count as 8, glass as 4; rays always ask for 1 and 4 together
	{
		if (!M.Geometry || SmallSeat >= MaxPools) return; const int32 Seat = SmallSeat++; MovingNow = MovingNow * 4 + (bMe ? 1 : bMob ? 2 : 3); PoolSRV[Seat] = M.SRV; Inst.Add(FUintVector4((uint32)Seat | (bMe ? 32u : bMob ? 8u : 5u) << 8 | 8u << 16 | 4u << 20 | 0x80000000u, 0, M.NumSolid ? 1 : 0, (uint32)M.NumSolid)); Inst.Add(FUintVector4((uint32)(M.Base.X - Origin.X), (uint32)(M.Base.Y - Origin.Y), (uint32)(M.Base.Z - Origin.Z), 0)); Geo.Add(M.Geometry);
	}; for (const auto& M : Moving) Put(M.Value, true); Put(Me, true, true); { const int32 Before = Geo.Num(); Put(Near, false); if (Geo.Num() > Before && Near.Num > Near.NumSolid) { bGlass = bNearGlass = true; NearGlass = FIntPoint(FMath::FloorToInt32(Near.Base.X / 16.0f), FMath::FloorToInt32(Near.Base.Y / 16.0f)); } }
	FRHIShaderResourceView* Any = nullptr; for (FRHIShaderResourceView* V : PoolSRV) if (V) Any = V; for (FRHIShaderResourceView*& V : PoolSRV) if (!V) V = Any; Stats.Instances = Geo.Num(); if (!Geo.Num() || !Any) { Tlas = nullptr; return; }
	const int32 Num = Geo.Num(), Room = Align(Num, 1024); if (!Scene || Scene->GetInitializer().MaxNumInstances < (uint32)Num) { FRayTracingSceneInitializer I; I.DebugName = FName(TEXT("MCUltra.Top")); I.MaxNumInstances = Room; I.BuildFlags = ERayTracingAccelerationStructureFlags::FastTrace | ERayTracingAccelerationStructureFlags::AllowUpdate; TopNum = 0; Scene = RHICreateRayTracingScene(MoveTemp(I)); SceneBuffer.SafeRelease(); }
	const FRayTracingAccelerationStructureSize Size = Scene->GetSizeInfo(); if (!SceneBuffer) { FRDGBufferDesc D = FRDGBufferDesc::CreateBufferDesc(1, (uint32)Size.ResultSize); D.Usage = EBufferUsageFlags::AccelerationStructure; SceneBuffer = AllocatePooledBuffer(D, TEXT("MCUltra.TopBuffer")); Stats.TlasBytes = Size.ResultSize; }
	const bool bFit = CVarFit.GetValueOnRenderThread() && !bNew && TopNum == Num && TopMoving == MovingNow && ++Fits < 90; if (!bFit) Fits = 0; TopNum = Num; TopMoving = MovingNow;
	const FRDGBufferRef TopB = G.RegisterExternalBuffer(SceneBuffer); Tlas = G.CreateSRV(FRDGBufferSRVDesc(TopB, Scene, 0)); FRDGBufferDesc Sd; Sd.Usage = EBufferUsageFlags::RayTracingScratch | EBufferUsageFlags::StructuredBuffer; Sd.BytesPerElement = GRHIRayTracingScratchBufferAlignment; Sd.NumElements = (uint32)FMath::DivideAndRoundUp<uint64>(bFit ? FMath::Max<uint64>(Size.UpdateScratchSize, 1) : Size.BuildScratchSize, GRHIRayTracingScratchBufferAlignment);
	const FRDGBufferRef Descs = G.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(64, Num), TEXT("MCUltra.Descs")), InstB = CreateStructuredBuffer(G, TEXT("MCUltra.Instances"), sizeof(FUintVector4), Inst.Num(), Inst.GetData(), Inst.Num() * sizeof(FUintVector4), ERDGInitialDataFlags::NoCopy); Instances = G.CreateSRV(InstB);
	if (AddressBytes < (uint32)Room * 8) { AddressBytes = Room * 8; Addresses = MakeBuffer(G.RHICmdList, TEXT("MCUltra.Addresses"), AddressBytes, 8, EBufferUsageFlags::Volatile | EBufferUsageFlags::MultiGPUAllocate); }
	auto* P = G.AllocParameters<FMCUltraInstancesCS::FParameters>(); P->Inst = Instances; P->RWDescs = G.CreateUAV(Descs); P->NumInstances = Num; TShaderMapRef<FMCUltraInstancesCS> S(GetGlobalShaderMap(GMaxRHIFeatureLevel));
	G.AddPass(RDG_EVENT_NAME("MCUltraInstances %d", Num), P, ERDGPassFlags::Compute | ERDGPassFlags::NeverCull, [P, S, Geo = MakeConstArrayView(Geo), A = Addresses, Num](FRHICommandList& L)
	{
		L.WriteResourceGPUAddresses(MakeConstArrayView((FRHIResource* const*)Geo.GetData(), Geo.Num()), A); P->InstAddresses = L.CreateShaderResourceView(A, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(A)); FComputeShaderUtils::Dispatch(L, S, *P, FIntVector(FMath::DivideAndRoundUp(Num, 64), 1, 1));
	});
	auto* T = G.AllocParameters<FMCUltraTopPass>(); T->Scratch = G.CreateBuffer(Sd, TEXT("MCUltra.TopScratch")); T->Descs = Descs; T->Top = TopB;
	G.AddPass(RDG_EVENT_NAME("MCUltraTop %s", bFit ? TEXT("fit") : TEXT("new")), T, ERDGPassFlags::Compute | ERDGPassFlags::NeverCull, [T, Sc = Scene, Geo = MakeConstArrayView(Geo), Num, bFit](FRHICommandList& L)
	{
		FRayTracingSceneBuildParams B; B.BuildMode = bFit ? EAccelerationStructureBuildMode::Update : EAccelerationStructureBuildMode::Build; B.Scene = Sc; B.ScratchBuffer = T->Scratch->GetRHI(); B.InstanceBuffer = T->Descs->GetRHI(); B.NumInstances = Num; B.ReferencedGeometries = L.AllocArray(MakeConstArrayView(Geo)); L.BindAccelerationStructureMemory(Sc, T->Top->GetRHI(), 0); L.BuildAccelerationStructure(B);
	});
}

// Lamps near the camera, and for every cell of 8 blocks which of them can reach it (the strongest 24).
// Made on a worker: with the lava of the Nether these are thousands, and up to 12 ms of work every 8 blocks. Until the new ones are ready the old ones stay, moved along with the origin.
static TSharedPtr<FMCUltraLamps, ESPMode::ThreadSafe> SortLamps(TArray<TPair<FVector3f, TArray<FMCUltraLight>>> From, FIntVector C, FIntVector Origin)
{
	const FIntVector Dim = FMCUltraScene::LightDim; auto R = MakeShared<FMCUltraLamps, ESPMode::ThreadSafe>(); R->Corner = C; R->For = Origin; constexpr int32 Most = FMCUltraScene::LampsACell; const int32 Cells = Dim.X * Dim.Y * Dim.Z; TArray<TArray<TPair<float, int32>, TInlineAllocator<4>>> In; In.SetNum(Cells); const FVector3f Lo = FVector3f(C * 8 - Origin);
	for (const auto& K : From) for (const FMCUltraLight& L : K.Value)
	{
		const FVector3f M = K.Key + FVector3f(L.Place), H(L.Half); const float Reach = L.Place.W * 15.0f; FIntVector A, B; bool bAny = true; for (int32 a = 0; a < 3; ++a) { A[a] = FMath::Max(0, FMath::FloorToInt32((M[a] - H[a] - Reach - Lo[a]) / 8.0f)); B[a] = FMath::Min(Dim[a] - 1, FMath::FloorToInt32((M[a] + H[a] + Reach - Lo[a]) / 8.0f)); bAny &= A[a] <= B[a]; } if (!bAny) continue;
		const int32 I = R->Data.Num(); FMCUltraLight N = L; N.Place = FVector4f(M, L.Place.W); R->Data.Add(N);
		for (int32 z = A.Z; z <= B.Z; ++z) for (int32 y = A.Y; y <= B.Y; ++y) for (int32 x = A.X; x <= B.X; ++x)
		{
			const FVector3f Mid = Lo + FVector3f(x, y, z) * 8.0f + 4.0f, Off = (Mid - M).GetAbs() - H - 4.0f; const float D = FVector3f::Max(Off, FVector3f::ZeroVector).Size(), Power = Reach - D; if (Power <= 0) continue; auto& V = In[(z * Dim.Y + y) * Dim.X + x];
			if (V.Num() < Most) V.Emplace(Power, I); else { int32 Worst = 0; for (int32 k = 1; k < Most; ++k) if (V[k].Key < V[Worst].Key) Worst = k; if (V[Worst].Key < Power) V[Worst] = TPair<float, int32>(Power, I); }
		}
	}
	R->Cells.SetNumUninitialized(Cells); for (int32 i = 0; i < Cells; ++i) { In[i].Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key > B.Key; }); /* the strongest first */ R->Cells[i] = (uint32)R->List.Num() << 8 | (uint32)In[i].Num(); for (const auto& L : In[i]) R->List.Add((uint32)L.Value); }
	return R;
}

void FMCUltraScene::MakeLights(FRDGBuilder& G, const FVector& Eye)
{
	if (LampTask.IsValid() && LampTask.IsCompleted()) { Lamps = LampTask.GetResult(); LampTask = {}; Stats.Lights = Lamps->Data.Num(); }
	const FIntVector C(FMath::FloorToInt32(Eye.X / 8.0) - LightDim.X / 2, FMath::FloorToInt32(Eye.Y / 8.0) - LightDim.Y / 2, FMath::FloorToInt32(Eye.Z / 8.0) - LightDim.Z / 2);
	if (!LampTask.IsValid() && (bLightsNew || C != LampAsked))
	{
		bLightsNew = false; LampAsked = C; const FVector3f Lo = FVector3f(C * 8 - Origin), Hi = Lo + FVector3f(LightDim * 8); TArray<TPair<FVector3f, TArray<FMCUltraLight>>> From;
		for (const auto& K : Columns) if (K.Value.Lights.Num()) { const FIntPoint P = KeyChunk(K.Key.Key); const FVector3f Corner(P.X * 16 - Origin.X, P.Y * 16 - Origin.Y, -Origin.Z); if (Corner.X > Hi.X + 16 || Corner.Y > Hi.Y + 16 || Corner.X + 16 < Lo.X - 16 || Corner.Y + 16 < Lo.Y - 16) continue; From.Emplace(Corner, K.Value.Lights); }
		if (NearLights.Num()) From.Emplace(FVector3f(NearBase - Origin), NearLights);
		LampTask = UE::Tasks::Launch(TEXT("MCUltraLamps"), [From = MoveTemp(From), C, O = Origin]() mutable { return SortLamps(MoveTemp(From), C, O); }, UE::Tasks::ETaskPriority::BackgroundHigh);
	}
	// sent to the card only when something has changed: with the lava of the Nether that is 1 MB
	LightCorner = Lamps ? Lamps->Corner : C; if (!KeptLights || SentLamps != Lamps || SentFor != Origin)
	{
		const auto Up = [&G](const TCHAR* Name, const auto& A) { return G.ConvertToExternalBuffer(CreateStructuredBuffer(G, Name, A.GetTypeSize(), A.Num(), A.GetData(), A.Num() * A.GetTypeSize())); };
		TArray<uint32> NoCells; if (!Lamps) NoCells.SetNumZeroed(LightDim.X * LightDim.Y * LightDim.Z); const TArray<uint32> One = { 0u }; KeptCells = Up(TEXT("MCUltra.LightCells"), Lamps ? Lamps->Cells : NoCells); KeptList = Up(TEXT("MCUltra.LightList"), Lamps && Lamps->List.Num() ? Lamps->List : One);
		TArray<FVector4f> Flat; if (Lamps) { const FVector4f Move(FVector3f(Lamps->For - Origin), 0.0f); Flat.Reserve(Lamps->Data.Num() * 3 + 3); for (const FMCUltraLight& L : Lamps->Data) { Flat.Add(L.Place + Move); Flat.Add(L.Hue); Flat.Add(L.Half); } } if (!Flat.Num()) Flat.Init(FVector4f(0, 0, 0, 0), 3); KeptLights = Up(TEXT("MCUltra.Lights"), Flat); SentLamps = Lamps; SentFor = Origin;
	}
	LightCells = G.CreateSRV(G.RegisterExternalBuffer(KeptCells)); LightList = G.CreateSRV(G.RegisterExternalBuffer(KeptList)); Lights = G.CreateSRV(G.RegisterExternalBuffer(KeptLights));
}

void FMCUltraScene::WaterColumns(TArray<uint8>& Map) const
{
	for (const FIntPoint& P : WaterNow) Map[(P.Y & 127) * 128 + (P.X & 127)] |= 1; for (const FIntPoint& P : GlassNow) Map[(P.Y & 127) * 128 + (P.X & 127)] |= 2; if (bNearGlass) for (int32 y = -3; y <= 3; ++y) for (int32 x = -3; x <= 3; ++x) Map[((NearGlass.Y + y) & 127) * 128 + ((NearGlass.X + x) & 127)] |= 2; // 1 water, 2 ice and glass: exactly what the rays can hit in this picture. A chunk that is just being sent anew has a shape but no place: neither the rays nor the other water drew it, and for a moment it was dry
}

void FMCUltraScene::Update(FRDGBuilder& G, const FVector& Eye, float)
{
	const double T0 = FPlatformTime::Seconds(); Origin = FIntVector(FMath::FloorToInt32(Eye.X / 64.0) * 64, FMath::FloorToInt32(Eye.Y / 64.0) * 64, 0); 
	Take(); const double T1 = FPlatformTime::Seconds(); Stats.TakeMs = (float)((T1 - T0) * 1000); Ask(G, Eye); const double T2 = FPlatformTime::Seconds(); Build(G, Eye); Stats.BuildMs = (float)((FPlatformTime::Seconds() - T2) * 1000);
	const FIntPoint C(FMath::FloorToInt32(Eye.X / 16.0), FMath::FloorToInt32(Eye.Y / 16.0)); if (bFull && Reach < SpiralRange && OrderUsed < 11 * 1024 * 1024 && ++Calm > 240) { Calm = 0; ++Reach; } /* room again: slowly farther */ if (C != LastAt || Reach != LastReach) // what is too far goes when one has come into another chunk
	{
		LastAt = C; LastReach = Reach; const int32 Keep = Reach + 2; for (auto It = Columns.CreateIterator(); It; ++It) { const FIntPoint P = KeyChunk(It.Key().Key) - C; if (P.X * P.X + P.Y * P.Y > Keep * Keep) { Drop(It.Value()); It.RemoveCurrent(); } }
	}
	Follow(); Stats.Columns = Places.Num(); Stats.Waiting = Ready.Num() + Tasks.Num(); for (const auto& F : Fetches) Stats.Waiting += F->Items.Num(); for (auto& M : Moving) Small(G, M.Value); Small(G, Me); Small(G, Near); Top(G); MakeLights(G, Eye); Stats.FrameMs = (float)((FPlatformTime::Seconds() - T0) * 1000);
}
