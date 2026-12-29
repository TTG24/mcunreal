// PERF JOB 2 (TASK-PERF) — section-mesh job pool: moves FMC_BuildChunkMesh (block walking +
// VC/AO/anim bake = pure data, no RHI) off the game thread onto worker threads (a third of the processor's, 2 to 10).
//
// Threading scheme (documented per task card):
//  - Copy-on-write versioned snapshots: UMCWorldManager keeps a parallel
//    TMap<int64, TSharedPtr<const FMCChunk>> ChunkSnapshots + TMap<int64, int32> ChunkVersions.
//    Every mutation (AddChunk / SetBlockState / ApplyLightUpdate) re-copies the chunk into an
//    immutable snapshot and bumps its version stamp. Workers read ONLY the immutable snapshot
//    the job carries (target + 8 neighbors), never the live Chunks map — no locks on chunk data.
//  - Per-section atomic state lives in the version stamp: a job enqueued at version V builds
//    snapshot V; when the result comes back, if ChunkVersions[Key] != V the result is STALE and
//    dropped (a newer remesh is already queued). UNQUEUED->BUILDING happens implicitly at pop.
//  - Priority: sphere order — nearest chunk to the player first. Priority = squared chunk
//    distance to the player chunk; the heap is re-sorted (O(n) heapify) whenever the
//    player crosses a chunk border (UMCWorldManager::SetPlayerChunk).
//  - The queue has no limit (it was 512 jobs until 2026-12-26: from a distance of 12 chunks on, dropped jobs left holes)
//  - Chunk unload (ForgetChunk): queued jobs for the key are pruned immediately; in-flight
//    jobs finish (<=1 chunk of wasted work) and their results are dropped by the version check.
//  - Game thread keeps ONLY enqueue/reprioritize + applying finished results to RHI, budgeted
//    <=2 ms/frame (GMCMeshJobPoolDrainResults); overflow stays queued.
//  - Memory: jobs hold shared_ptr snapshots (freed when the job finishes), results hold the
//    FMCChunkMeshData (freed when applied/dropped). No per-job allocations are kept alive
//    beyond queue + in-flight + completed-but-unapplied.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCChunk.h"
#include "World/MCChunkMesher.h"

// One queued build: immutable 3x3 chunk neighborhood centered on the target.
struct FMCMeshJob
{
	int64 Key = 0;
	int32 CX = 0, CZ = 0;
	int32 Version = 0; // ChunkVersions stamp at enqueue; stale results dropped on apply
	bool bFar = false; // a chunk beyond the normal distance: no caves, everything packed for the graphics card
	// 9 snapshots, index = (dZ+1)*3 + (dX+1); [4] = target chunk (never null).
	// Null = neighbor not streamed (FMCJobWorldAccess replicates the manager's unknown-chunk rules).
	TArray<TSharedPtr<const FMCChunk>> Neighbors;
};

// A finished build waiting for the game-thread apply budget.
struct FMCMeshResult
{
	int64 Key = 0;
	int32 Version = 0;
	FMCChunkMeshData Mesh;
	double BuildMs = 0.0;
	bool bFromWorker = true;
};

// Worker-thread world access: exact replica of UMCWorldManager::GetStateId/GetSkyLight/
// GetBlockLight (MCWorldManager.cpp :102-130) over the job's immutable 3x3 snapshots,
// including the unknown-chunk rules: sky = 15 (vanilla no-data-column semantics,
// SkyLightSectionStorage.java:38-51) and state/blocklight = 0.
class FMCJobWorldAccess : public FMCWorldAccess
{
public:
	// bEdge: a missing neighbour looks like the edge of the chunk itself, so that no wall is made there (far chunks whose neighbours have no blocks any more)
	FMCJobWorldAccess(int32 InBaseCX, int32 InBaseCZ, const TSharedPtr<const FMCChunk>* InChunks9, bool bInEdge = false)
		: BaseCX(InBaseCX), BaseCZ(InBaseCZ), Chunks9(InChunks9), bEdge(bInEdge) {}

	virtual uint32 GetStateId(int32 X, int32 Y, int32 Z) const override
	{
		const int32 CX = X >> 4;
		const int32 CZ = Z >> 4;
		const int32 DI = CZ - BaseCZ + 1, DJ = CX - BaseCX + 1;
		if (DI < 0 || DI > 2 || DJ < 0 || DJ > 2) return 0; // manager: Chunks.Find miss -> 0
		const FMCChunk* C = Chunks9[DI * 3 + DJ].Get();
		if (!C) return bEdge ? Chunks9[4]->GetBlockStateId(FMath::Clamp(X - BaseCX * 16, 0, 15), Y, FMath::Clamp(Z - BaseCZ * 16, 0, 15)) : 0;
		return C->GetBlockStateId(X - CX * 16, Y, Z - CZ * 16);
	}

	virtual uint8 GetSkyLight(int32 X, int32 Y, int32 Z) const override
	{
		const int32 CX = X >> 4;
		const int32 CZ = Z >> 4;
		const int32 DI = CZ - BaseCZ + 1, DJ = CX - BaseCX + 1;
		if (DI < 0 || DI > 2 || DJ < 0 || DJ > 2) return 15; // manager: no-data column -> 15
		const FMCChunk* C = Chunks9[DI * 3 + DJ].Get();
		if (!C) return bEdge ? Chunks9[4]->GetSkyLight(FMath::Clamp(X - BaseCX * 16, 0, 15), Y, FMath::Clamp(Z - BaseCZ * 16, 0, 15)) : 15;
		return C->GetSkyLight(X - CX * 16, Y, Z - CZ * 16);
	}

	virtual uint8 GetBlockLight(int32 X, int32 Y, int32 Z) const override
	{
		const int32 CX = X >> 4;
		const int32 CZ = Z >> 4;
		const int32 DI = CZ - BaseCZ + 1, DJ = CX - BaseCX + 1;
		if (DI < 0 || DI > 2 || DJ < 0 || DJ > 2) return 0; // manager :124
		const FMCChunk* C = Chunks9[DI * 3 + DJ].Get();
		if (!C) return bEdge ? Chunks9[4]->GetBlockLight(FMath::Clamp(X - BaseCX * 16, 0, 15), Y, FMath::Clamp(Z - BaseCZ * 16, 0, 15)) : 0;
		return C->GetBlockLight(X - CX * 16, Y, Z - CZ * 16);
	}

	virtual int32 GetBiomeId(int32 X, int32 Y, int32 Z) const override
	{
		const int32 DI = (Z >> 4) - BaseCZ + 1, DJ = (X >> 4) - BaseCX + 1;
		const FMCChunk* C = DI < 0 || DI > 2 || DJ < 0 || DJ > 2 ? nullptr : Chunks9[DI * 3 + DJ].Get();
		return C ? C->GetBiomeId(X & 15, Y, Z & 15) : -1;
	}

private:
	int32 BaseCX, BaseCZ;
	const TSharedPtr<const FMCChunk>* Chunks9; bool bEdge;
};

// mc.perf.pool cvar accessors (cvar defined in MeshJobPool.cpp).
bool GMCMeshPoolEnabled();
// mc.perf.hash cvar: dump FNV-1a vertex-buffer hashes per built chunk (GP-2 bit-exactness).
bool GMCMeshHashEnabled();

void GMCMeshJobPoolInit();
void GMCMeshJobPoolShutdown();
bool MCGpuTerrain(); // mc.render.gputerrain
void MCMesh_ForGpu(FMCChunkMeshData& M, int32 CX, int32 CZ); // packs the solid faces and drops them
void MCMesh_Clear(FMCChunkMeshData& M, int32 CX, int32 CZ); // the same for water and glass: one column with the orders to draw it in (MCTerrainGpu_PackClear)
void MCMesh_ForFar(FMCChunkMeshData& M, const TArray<TSharedPtr<const FMCChunk>>& Around, int32 CX, int32 CZ); // Around: 3 x 3 as in the job
void GMCMeshJobPoolSetThreads(int32 Option); // the option workerThreads: 0 = automatic
int32 GMCMeshJobPoolMaxThreads();
int32 GMCMeshJobPoolAutoThreads();
FString GMCMeshJobPoolProcessor(); // name and threads of this computer's processor

// Game thread only. Neighbors9 = 3x3 snapshots (index (dZ+1)*3+(dX+1)), [4] = target, non-null.
void GMCMeshJobPoolEnqueue(int64 Key, int32 CX, int32 CZ, int32 Version,
	const TSharedPtr<const FMCChunk>* Neighbors9, bool bFar = false);

// ForgetChunk: drop queued (not yet built) jobs for the key. In-flight jobs finish and their
// results are dropped by the caller's version check.
void GMCMeshJobPoolPruneChunk(int64 Key);

// Player crossed a chunk border: re-sort the heap (sphere order, nearest first).
void GMCMeshJobPoolSetPlayerCenter(int32 CX, int32 CZ);

// Stats for the 5s census log (GP-3 queue-depth sampling).
void GMCMeshJobPoolStats(int32& OutDepth, int32& OutRunning, int32& OutResults,
	int32& OutDropped, int32& OutBuilds);
void GMCMeshJobPoolScheduled(TSet<int64>& Out, int32& OutFreeWorkers); // chunks waiting, being built or not applied yet (hasCompileTaskScheduled); workers without a job (SectionBufferBuilderPool.getFreeBufferCount: Java has one buffer pack for each builder)

// Game thread, per frame: apply up to BudgetMs ms worth of finished results (at least one).
// Apply(Key, Version, Mesh) — Mesh is moved out and freed by the caller after apply.
void GMCMeshJobPoolDrainResults(double BudgetMs,
	TFunctionRef<void(int64 Key, int32 Version, FMCChunkMeshData&& Mesh)> Apply);

// GP-2: FNV-1a (64) over the raw vertex-buffer bytes (Pos floats, UV floats, Color bytes,
// Tile) + index buffers of a built mesh. Same chunk state -> same hash, thread-independent.
// Solid covers opaque + cutout (leaves/cross-grass bake into SolidVerts); Liquid the water;
// Semi the VIS2 JOB D ChunkSectionLayer.TRANSLUCENT second pass (glass/ice/slime/honey/...).
uint64 FMC_HashSolidMesh(const FMCChunkMeshData& M);
uint64 FMC_HashLiquidMesh(const FMCChunkMeshData& M);
uint64 FMC_HashSemiMesh(const FMCChunkMeshData& M);