// PERF JOB 2 (TASK-PERF) — see MeshJobPool.h for the full threading scheme.
#include "Thread/MeshJobPool.h"
#include "MCMem.h"
#include "Render/MCLook.h"
#include "Render/MCLookLamps.h"
#include "MCTerrainGpu.h"
#include "Render/MCAtlasLayout.h"
#include "MCUnreal.h"
#include "World/MCBlockRegistry.h"
#include "World/MCModels.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/Event.h"
#include "Containers/Ticker.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Timespan.h"
#include <atomic>

// mc.perf.pool: 0 = legacy synchronous remesh on the game thread (TickWorld drains 2/frame),
// 1 = job pool (2 worker threads build, game thread applies <=2ms/frame).
// VISFIX item 7 (TASK-VISFIX): default flipped 0 -> 1 per PERF's proven result
// (game-thread p99 10.72ms -> 0.30ms). mc.perf.pool 0 restores the legacy path.
static TAutoConsoleVariable<int32> CVarMeshPool(
	TEXT("mc.perf.pool"), 1,
	TEXT("PERF JOB 2: 1 = section mesh builds run on the 2-thread MeshJobPool (sphere-order priority), "
	     "game thread only enqueues + applies results (<=2ms/frame). 0 = legacy synchronous build."));

// mc.perf.hash: GP-2 bit-exactness dump — FNV-1a over the raw vertex buffers of every built
// chunk. Compare pool=0 vs pool=1 runs: same chunk + same state must give hash diff = 0.
static TAutoConsoleVariable<int32> CVarMeshHash(
	TEXT("mc.perf.hash"), 0,
	TEXT("PERF JOB 2: 1 = log PERF HASH (FNV-1a over vertex buffers) per built chunk for GP-2 bit-exactness."));

bool GMCMeshPoolEnabled() { return CVarMeshPool.GetValueOnAnyThread() != 0; }
bool GMCMeshHashEnabled() { return CVarMeshHash.GetValueOnAnyThread() != 0; }

namespace
{
	// Below normal priority, a third of the threads of the processor: 2 on a small one, 10 at most. The queue has no limit: a job that is dropped would leave a hole in the world,
	// and one distance of 32 chunks alone is 4,225 columns.
	TAtomic<int32> GWanted(0); // threads that may work; the others of the pool sleep, so that changing the option never loses a job
	void SetWanted(int32 Option) { GWanted = Option > 0 ? FMath::Clamp(Option, 1, GMCMeshJobPoolMaxThreads()) : GMCMeshJobPoolAutoThreads(); }

	FCriticalSection GCS;
	TArray<FMCMeshJob> GHeap;                 // max-heap on proximity (nearest chunk at root)
	TMap<int64, int32> GIndexByKey;           // Key -> heap index (dedupe)
	TArray<FMCMeshResult> GResults;           // finished, waiting for the game-thread apply budget
	int32 GPlayerCX = 0, GPlayerCZ = 0;       // sphere-order center (chunk coords)
	TAtomic<int32> GRunning(0);
	TArray<int64> GRunningKeys;               // the chunks the workers have now
	int32 GDropped = 0, GBuilds = 0;
	bool bInited = false, bOver = false; // bOver: the program ends, no worker may start any more
	FEvent* GWake = nullptr; // pooled MANUAL-reset event: one Trigger releases BOTH workers
	                             // (auto-reset woke only one; the 5ms timeout masked it)
	TArray<FRunnableThread*> GThreads;
	TAtomic<bool> bStop(false); // read by workers on their own threads, written by Shutdown

	FORCEINLINE int32 JobDistSq(const FMCMeshJob& J)
	{
		const int32 DX = J.CX - GPlayerCX, DZ = J.CZ - GPlayerCZ;
		return DX * DX + DZ * DZ;
	}

	void SwapSlots(int32 A, int32 B) // keeps the key -> slot map right, so that nothing has to be indexed again
	{
		Swap(GHeap[A], GHeap[B]); GIndexByKey.Add(GHeap[A].Key, A); GIndexByKey.Add(GHeap[B].Key, B);
	}

	// Nearest-first max-heap: root = smallest DistSq.
	void SiftUp(int32 i)
	{
		while (i > 0)
		{
			const int32 P = (i - 1) / 2;
			if (JobDistSq(GHeap[i]) >= JobDistSq(GHeap[P])) break;
			SwapSlots(i, P);
			i = P;
		}
	}

	void SiftDown(int32 i)
	{
		const int32 N = GHeap.Num();
		for (;;)
		{
			int32 Best = i;
			const int32 L = i * 2 + 1, R = L + 1;
			if (L < N && JobDistSq(GHeap[L]) < JobDistSq(GHeap[Best])) Best = L;
			if (R < N && JobDistSq(GHeap[R]) < JobDistSq(GHeap[Best])) Best = R;
			if (Best == i) break;
			SwapSlots(i, Best);
			i = Best;
		}
	}

	// O(n) rebuild — used on player-chunk change (re-sort per task card) and small replaces.
	void Heapify()
	{
		const int32 N = GHeap.Num();
		for (int32 i = N / 2 - 1; i >= 0; --i) SiftDown(i);
	}

	void RemoveAt(int32 i)
	{
		const int32 N = GHeap.Num() - 1; GIndexByKey.Remove(GHeap[i].Key);
		if (i != N) { GHeap[i] = MoveTemp(GHeap[N]); GIndexByKey.Add(GHeap[i].Key, i); }
		GHeap.Pop();
		if (i < GHeap.Num()) { SiftDown(i); SiftUp(i); } // the job that moved in may belong higher or lower
	}

	class FMeshJobWorker : public FRunnable
	{
	public:
		const int32 Index; explicit FMeshJobWorker(int32 I) : Index(I) {}
		virtual uint32 Run() override
		{ MC_MEM("MeshJobs");
			while (!bStop)
			{
				// Poll-wake: enqueue signals GWake (manual-reset: releases both workers); the 5ms
				// timeout also covers stop + stragglers + any Trigger lost to the Reset below.
				if (Index >= GWanted) { FPlatformProcess::Sleep(0.05f); continue; }
				FMCMeshJob Job; bool bEmpty;
				{
					FScopeLock Lock(&GCS); bEmpty = GHeap.Num() == 0; if (bEmpty && GWake) GWake->Reset(); // under the lock: a trigger that comes later is not lost
				}
				if (bEmpty) { if (GWake) GWake->Wait(5.0f); else FPlatformProcess::Sleep(0.005f); } // only when there is nothing to do
				{
					FScopeLock Lock(&GCS);
					if (GHeap.Num() == 0) continue;
					Job = MoveTemp(GHeap[0]);
					RemoveAt(0);
					GRunningKeys.Add(Job.Key);
				}
				GRunning++;
				FMCJobWorldAccess WA(Job.CX, Job.CZ, Job.Neighbors.GetData(), Job.bFar);
				const double T0 = FPlatformTime::Seconds();
				FMCChunkMeshData Mesh = FMC_BuildChunkMesh(*Job.Neighbors[4], GMCBlockRegistry, WA, Job.bFar);
				TUniquePtr<FMCLookLamps> Lamps; if (MCLook_On() && !Job.bFar) Lamps = MakeUnique<FMCLookLamps>(Job.CX, Job.CZ, [&Job](int32 dX, int32 dZ) { return Job.Neighbors[(dZ + 1) * 3 + dX + 1].Get(); }); const FMCLookLamps::FUse Use(Lamps.Get()); // the realistic look: block light with colour
				if (Job.bFar) MCMesh_ForFar(Mesh, Job.Neighbors, Job.CX, Job.CZ);
				MCMesh_Clear(Mesh, Job.CX, Job.CZ);
				MCMesh_ForGpu(Mesh, Job.CX, Job.CZ);
				const double BuildMs = (FPlatformTime::Seconds() - T0) * 1000.0;
				if (GMCMeshHashEnabled())
				{
					UE_LOG(LogMCUnreal, Log,
						TEXT("PERF HASH (%d,%d) ver=%d solid n=%d t=%d h=%016llx liquid n=%d t=%d h=%016llx semi n=%d t=%d h=%016llx buildMs=%.1f thread=worker"),
						Job.CX, Job.CZ, Job.Version,
						Mesh.SolidVerts.Num(), Mesh.SolidTris.Num(), FMC_HashSolidMesh(Mesh),
						Mesh.LiquidVerts.Num(), Mesh.LiquidTris.Num(), FMC_HashLiquidMesh(Mesh),
						Mesh.SemiVerts.Num(), Mesh.SemiTris.Num(), FMC_HashSemiMesh(Mesh), BuildMs);
				}
				{
					FScopeLock Lock(&GCS);
					GRunning--; GRunningKeys.RemoveSingle(Job.Key);
					GBuilds++;
					FMCMeshResult Res;
					Res.Key = Job.Key;
					Res.Version = Job.Version;
					Res.Mesh = MoveTemp(Mesh);
					Res.BuildMs = BuildMs;
					Res.bFromWorker = true;
					GResults.Add(MoveTemp(Res));
				}
				// Job (9 shared_ptr snapshots) dies here: mesh intermediates freed after the
				// result is queued; nothing per-job is kept alive beyond queue/in-flight/results.
			}
			return 0;
		}
	};
}

static TAutoConsoleVariable<int32> CVarGpuTerrain(TEXT("mc.render.gputerrain"), 1, TEXT("1: the solid blocks lie in the memory of the graphics card and are drawn by one component (module MCTerrainGpu); set at the start"));
bool MCGpuTerrain() { static const bool b = CVarGpuTerrain.GetValueOnAnyThread() != 0; return b; }
// Four vertices a quad, taken from the triangles: lava and water have back faces that use the same vertices in the other order.
static TArray<int32> QuadsOf(const TArray<int32>& T)
{
	TArray<int32> Q; Q.Reserve(T.Num() / 6 * 4); for (int32 i = 0; i + 5 < T.Num(); i += 6) { if (T[i + 4] == T[i + 2]) Q.Append({ T[i], T[i + 1], T[i + 2], T[i + 5] }); else Q.Append({ T[i], T[i + 4], T[i + 5], T[i + 2] }); } return Q;
}
// Water, glass, ice, slime, honey, portals of any chunk, near or far: one column of the graphics card, which draws all of them from far to near face by face. Until 2026-12-27 near chunks had a mesh of their own that was sorted
// again whenever the eye moved, eight chunks a picture; while flying most never had their turn, and the water stood in front of the ice. Far ones had one list for water and one for glass, in no order.
void MCMesh_Clear(FMCChunkMeshData& M, int32 CX, int32 CZ)
{
	if (!MCGpuTerrain() || M.GpuClear || (!M.LiquidVerts.Num() && !M.SemiVerts.Num())) return; const FMCAtlasLayout& A = MCAtlas(); const TArray<int32> W = QuadsOf(M.LiquidTris), G = QuadsOf(M.SemiTris);
	M.GpuClear = MCTerrainGpu_PackClear(CX, CZ, W.Num() + G.Num(), W.Num(), [&](int32 i) { const FMCVertex& V = i < W.Num() ? M.LiquidVerts[W[i]] : M.SemiVerts[G[i - W.Num()]]; return FMCGpuSourceVertex{ V.Pos, V.UV, V.Color, V.BlockLight, V.SkyLight, MCLook_Hue(V.Pos, V.BlockLight) }; }, A.W, A.H);
	M.LiquidVerts.Empty(); M.LiquidTris.Empty(); M.SemiVerts.Empty(); M.SemiTris.Empty();
}
void MCMesh_ForGpu(FMCChunkMeshData& M, int32 CX, int32 CZ) // any thread
{
	if (!MCGpuTerrain() || M.Gpu) return; const FMCAtlasLayout& A = MCAtlas();
	const TArray<int32> Q = QuadsOf(M.SolidTris);
	M.Gpu = MCTerrainGpu_Pack(CX, CZ, Q.Num(), [&M, &Q](int32 i) { const FMCVertex& V = M.SolidVerts[Q[i]]; return FMCGpuSourceVertex{ V.Pos, V.UV, V.Color, V.BlockLight, V.SkyLight, MCLook_Hue(V.Pos, V.BlockLight) }; }, A.W, A.H); M.SolidVerts.Empty(); M.SolidTris.Empty();
}

// A far chunk: what no light of the sky reaches and what does not lie open under it (the ground below deep water) are caves, and nobody sees them from there.
std::atomic<int64> GFarQuads[3]; // walls, floors, plants: what far chunks are made of (log line FARCHUNKS)
void MCMesh_ForFar(FMCChunkMeshData& M, const TArray<TSharedPtr<const FMCChunk>>& Around, int32 CX, int32 CZ)
{
	const FMCChunk& C = *Around[4];
	M.bFar = true; bool bSky = false; for (const FMCSectionLight& L : C.SkyLight) bSky |= L.bHasData;
	if (bSky)
	{
		const FMCModelStore& Store = FMCModelStore::Get(); int32 Floor[18][18]; // with one row of the neighbours: a wall on the edge may go down to a deeper floor there
		for (int32 z = -1; z <= 16; ++z) for (int32 x = -1; x <= 16; ++x)
		{
			const FMCChunk* At = Around[(z < 0 ? 0 : z > 15 ? 2 : 1) * 3 + (x < 0 ? 0 : x > 15 ? 2 : 1)].Get(); const int32 X = x & 15, Z = z & 15; int32 Y = MIN_int32; if (!At) { Floor[z + 1][x + 1] = MAX_int32; continue; }
			Y = At->GetHeightmap(1, X, Z) - 1; while (Y > At->MinSectionY * 16 && !(Store.State(At->GetBlockStateId(X, Y, Z)).Flags & FMCRenderState::SolidRender)) --Y; Floor[z + 1][x + 1] = Y;
		}
		int32 Low[16][16]; for (int32 z = 0; z < 16; ++z) for (int32 x = 0; x < 16; ++x) { int32 L = MAX_int32; for (int32 k = 0; k < 9; ++k) L = FMath::Min(L, Floor[z + k / 3][x + k % 3]); Low[z][x] = L; }
		const auto Trim = [&Low](TArray<FMCVertex>& V, TArray<int32>& T)
		{
			TArray<FMCVertex> Keep; Keep.Reserve(V.Num());
			for (int32 i = 0; i + 3 < V.Num(); i += 4)
			{
				float Top = -1e9f; uint8 Sky = 0; FVector3f Mid(0.0f); for (int32 k = 0; k < 4; ++k) { Top = FMath::Max(Top, V[i + k].Pos.Y); Sky = FMath::Max(Sky, V[i + k].SkyLight); Mid += V[i + k].Pos / 64.0f; }
				if (Sky > 0 || Top / 16.0f >= Low[FMath::Clamp(FMath::FloorToInt32(Mid.Z), 0, 15)][FMath::Clamp(FMath::FloorToInt32(Mid.X), 0, 15)]) Keep.Append(&V[i], 4);
			}
			V = MoveTemp(Keep); T.Reset(); for (int32 i = 0; i < V.Num(); i += 4) T.Append({ i, i + 1, i + 2, i, i + 2, i + 3 });
		};
		Trim(M.SolidVerts, M.SolidTris); Trim(M.LiquidVerts, M.LiquidTris); Trim(M.SemiVerts, M.SemiTris);
	}
	for (int32 i = 0; i + 3 < M.SolidVerts.Num(); i += 4) { const FVector3f N = ((M.SolidVerts[i + 1].Pos - M.SolidVerts[i].Pos) ^ (M.SolidVerts[i + 2].Pos - M.SolidVerts[i].Pos)).GetSafeNormal().GetAbs(); GFarQuads[N.GetMax() < 0.99f ? 2 : N.Y > 0.99f ? 1 : 0] += 1; }
	M.Specials.Empty();
}

// Both come from the processor of the computer the game runs on.
int32 GMCMeshJobPoolMaxThreads() { return FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads() - 2); } // two stay free for the game and the drawing
int32 GMCMeshJobPoolAutoThreads() { return FMath::Min(GMCMeshJobPoolMaxThreads(), FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads() / 3, 2, 10)); } // 4 threads: 2, 8: 2, 12: 4, 16: 5, 24: 8, 32: 10
FString GMCMeshJobPoolProcessor() { return FString::Printf(TEXT("%s, %d threads"), *FPlatformMisc::GetCPUBrand().TrimStartAndEnd(), FPlatformMisc::NumberOfCoresIncludingHyperthreads()); }

static void AddThreads() // GCS is held; the threads run below normal priority
{
	while (GThreads.Num() < GWanted) { const int32 I = GThreads.Num(); GThreads.Push(FRunnableThread::Create(new FMeshJobWorker(I), *FString::Printf(TEXT("MCMeshJob%d"), I), 0, TPri_BelowNormal)); }
}

void GMCMeshJobPoolSetThreads(int32 Option) // options.txt workerThreads: 0 = automatic; takes effect at once
{
	FScopeLock Lock(&GCS); const int32 Before = GWanted; SetWanted(Option); if (GWanted == Before) return;
	if (bInited) AddThreads(); if (GWake) GWake->Trigger();
	UE_LOG(LogMCUnreal, Log, TEXT("MESHJOB threads: %d (option %d, at most %d)"), GWanted.Load(), Option, GMCMeshJobPoolMaxThreads());
}

void GMCMeshJobPoolInit()
{
	FScopeLock Lock(&GCS);
	if (bInited || bOver) return;
	bInited = true; static bool bAsked = false; if (!bAsked) { bAsked = true; FCoreDelegates::OnEnginePreExit.AddLambda([] { GMCMeshJobPoolShutdown(); bOver = true; }); } // while the engine still stands
	bStop = false; // a Shutdown->Init cycle (cvar toggled off/on) must leave workers running
	GWake = FPlatformProcess::GetSynchEventFromPool(/*bManualReset=*/true);
	if (GWanted == 0) SetWanted(0);
	AddThreads();
	UE_LOG(LogMCUnreal, Log, TEXT("MESHJOB pool init: %d worker threads on %s"), GWanted.Load(), *GMCMeshJobPoolProcessor());
}

void GMCMeshJobPoolShutdown()
{
	TArray<FRunnableThread*> Threads;
	{
		FScopeLock Lock(&GCS);
		if (!bInited) return;
		bInited = false;
		bStop = true;
		Threads = MoveTemp(GThreads);
		if (GWake) GWake->Trigger(); // manual-reset: wakes both workers out of Wait()
	}
	// Join OUTSIDE GCS: a worker finishing its build needs GCS to push the result — waiting
	// for it while holding the lock deadlocked the whole pool (TASK-PERF-RESUME bug a).
	for (FRunnableThread* T : Threads)
	{
		if (T) { T->WaitForCompletion(); delete T; }
	}
	{
		FScopeLock Lock(&GCS);
		if (GWake) { FPlatformProcess::ReturnSynchEventToPool(GWake); GWake = nullptr; }
		// Drop everything still held: queued jobs, results (mesh buffers), snapshots.
		GHeap.Empty();
		GIndexByKey.Empty();
		GResults.Empty();
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MESHJOB pool shutdown: builds=%d dropped=%d"), GBuilds, GDropped);
}

void GMCMeshJobPoolEnqueue(int64 Key, int32 CX, int32 CZ, int32 Version,
	const TSharedPtr<const FMCChunk>* Neighbors9, bool bFar)
{ MC_MEM("ChunkCopies");
	if (!GMCMeshPoolEnabled()) return;
	GMCMeshJobPoolInit(); if (bOver) return;
	FScopeLock Lock(&GCS);
	FMCMeshJob Job; Job.bFar = bFar;
	Job.Key = Key;
	Job.CX = CX;
	Job.CZ = CZ;
	Job.Version = Version;
	Job.Neighbors.SetNum(9);
	for (int32 i = 0; i < 9; ++i) Job.Neighbors[i] = Neighbors9[i];

	if (const int32* Exist = GIndexByKey.Find(Key))
	{
		// Re-enqueue (dedupe): replace in place, re-sift (version/neighbors may have changed).
		GHeap[*Exist] = MoveTemp(Job);
		const int32 Slot = *Exist; SiftUp(Slot); SiftDown(Slot); // the same chunk, the same distance: it stays where it is
		return;
	}
	GHeap.Push(MoveTemp(Job)); GIndexByKey.Add(Key, GHeap.Num() - 1);
	SiftUp(GHeap.Num() - 1);
	if (GWake) GWake->Trigger();
}

void GMCMeshJobPoolPruneChunk(int64 Key)
{
	FScopeLock Lock(&GCS);
	if (const int32* Idx = GIndexByKey.Find(Key))
	{
		RemoveAt(*Idx);
	}
}

void GMCMeshJobPoolSetPlayerCenter(int32 CX, int32 CZ)
{
	FScopeLock Lock(&GCS);
	if (CX == GPlayerCX && CZ == GPlayerCZ) return;
	GPlayerCX = CX;
	GPlayerCZ = CZ;
	Heapify(); // re-sort: sphere order follows the player across chunk borders
}

void GMCMeshJobPoolStats(int32& OutDepth, int32& OutRunning, int32& OutResults,
	int32& OutDropped, int32& OutBuilds)
{
	FScopeLock Lock(&GCS);
	OutDepth = GHeap.Num();
	OutRunning = GRunning;
	OutResults = GResults.Num();
	OutDropped = GDropped;
	OutBuilds = GBuilds;
}

void GMCMeshJobPoolScheduled(TSet<int64>& Out, int32& OutFreeWorkers)
{
	FScopeLock Lock(&GCS); OutFreeWorkers = FMath::Max(0, GWanted.Load() - GRunningKeys.Num());
	for (const FMCMeshJob& J : GHeap) Out.Add(J.Key); Out.Append(GRunningKeys); for (const FMCMeshResult& R : GResults) Out.Add(R.Key);
}

void GMCMeshJobPoolDrainResults(double BudgetMs,
	TFunctionRef<void(int64 Key, int32 Version, FMCChunkMeshData&& Mesh)> Apply)
{
	TArray<FMCMeshResult> Local;
	{
		FScopeLock Lock(&GCS);
		if (GResults.Num() == 0) return;
		Local = MoveTemp(GResults);
		if (Local.Num() > 8) Local.StableSort([](const FMCMeshResult& A, const FMCMeshResult& B) { const auto D = [](int64 K) { const int64 X = (int32)(K >> 32) - GPlayerCX, Z = (int32)(K & 0xFFFFFFFF) - GPlayerCZ; return X * X + Z * Z; }; return D(A.Key) < D(B.Key); }); // the nearest are shown first; two of the same chunk keep their order
	}
	const double T0 = FPlatformTime::Seconds();
	int32 i = 0;
	for (; i < Local.Num(); ++i)
	{
		Apply(Local[i].Key, Local[i].Version, MoveTemp(Local[i].Mesh));
		// <=2ms/frame apply budget: at least one result per frame, overflow stays queued.
		if ((FPlatformTime::Seconds() - T0) * 1000.0 >= BudgetMs) { ++i; break; }
	}
	if (i < Local.Num())
	{
		FScopeLock Lock(&GCS);
		// Leftovers go BACK IN FRONT of results that arrived during the drain (reverse-order
		// insert at 0), preserving FIFO — plain Add() parked them BEHIND newer results, so an
		// older-version result could reach the apply callback after a newer one (bug c). The
		// manager's version check still gates each apply; this keeps completion order intact.
		Local.RemoveAt(0, i); Local.Append(MoveTemp(GResults)); GResults = MoveTemp(Local);
	}
}

// FNV-1a 64 over the raw buffers, field by field (no struct padding in the hash).
static void FMC_HashMix(uint64& H, const void* P, int32 N)
{
	const uint8* B = static_cast<const uint8*>(P);
	for (int32 i = 0; i < N; ++i) { H ^= B[i]; H *= 1099511628211ULL; }
}

static void FMC_HashVerts(uint64& H, const TArray<FMCVertex>& V)
{
	const int32 Count = V.Num();
	FMC_HashMix(H, &Count, sizeof(Count));
	for (const FMCVertex& X : V)
	{
		FMC_HashMix(H, &X.Pos, sizeof(X.Pos));   // 3 floats
		FMC_HashMix(H, &X.UV, sizeof(X.UV));     // 2 floats
		FMC_HashMix(H, &X.Color, sizeof(X.Color));
		FMC_HashMix(H, &X.Tile, sizeof(X.Tile));
	}
}

uint64 FMC_HashSolidMesh(const FMCChunkMeshData& M)
{
	uint64 H = 1469598103934665603ULL;
	FMC_HashVerts(H, M.SolidVerts);
	FMC_HashMix(H, M.SolidTris.GetData(), M.SolidTris.Num() * (int32)sizeof(int32));
	return H;
}

uint64 FMC_HashLiquidMesh(const FMCChunkMeshData& M)
{
	uint64 H = 1469598103934665603ULL;
	FMC_HashVerts(H, M.LiquidVerts);
	FMC_HashMix(H, M.LiquidTris.GetData(), M.LiquidTris.Num() * (int32)sizeof(int32));
	return H;
}

uint64 FMC_HashSemiMesh(const FMCChunkMeshData& M)
{
	uint64 H = 1469598103934665603ULL;
	FMC_HashVerts(H, M.SemiVerts);
	FMC_HashMix(H, M.SemiTris.GetData(), M.SemiTris.Num() * (int32)sizeof(int32));
	return H;
}

// Process-exit shutdown: join workers before the module unloads (raw FRunnableThreads must not
// outlive their stack/statics). Static dtor runs on clean -game exit.
namespace
{
	struct FMeshJobPoolExit
	{
		~FMeshJobPoolExit() { GMCMeshJobPoolShutdown(); }
	};
	static FMeshJobPoolExit GMeshJobPoolExit;
}