// A few threads that build the meshes of the world.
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
		if (DI < 0 || DI > 2 || DJ < 0 || DJ > 2) return 0;
		const FMCChunk* C = Chunks9[DI * 3 + DJ].Get();
		if (!C) return bEdge ? Chunks9[4]->GetBlockLight(FMath::Clamp(X - BaseCX * 16, 0, 15), Y, FMath::Clamp(Z - BaseCZ * 16, 0, 15)) : 0;
		return C->GetBlockLight(X - CX * 16, Y, Z - CZ * 16);
	}

	virtual const FMCChunk* ColumnAt(int32 CX, int32 CZ) const override { const int32 X = CX - BaseCX + 1, Z = CZ - BaseCZ + 1; return X < 0 || X > 2 || Z < 0 || Z > 2 ? nullptr : Chunks9[Z * 3 + X].Get(); }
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

// mc.perf.pool cvar accessors
bool GMCMeshPoolEnabled();
// mc.perf.hash cvar: dump FNV-1a vertex-buffer hashes per built chunk (GP-2 bit-exactness).
bool GMCMeshHashEnabled();

void GMCMeshJobPoolInit();
void GMCMeshJobPoolShutdown();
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
void GMCMeshJobPoolScheduled(TSet<int64>& Out, int32& OutFreeWorkers);

// Game thread, per frame: apply up to BudgetMs ms worth of finished results (at least one).
// Apply(Key, Version, Mesh) — Mesh is moved out and freed by the caller after apply.
void GMCMeshJobPoolDrainResults(double BudgetMs,
	TFunctionRef<void(int64 Key, int32 Version, FMCChunkMeshData&& Mesh)> Apply);

uint64 FMC_HashSolidMesh(const FMCChunkMeshData& M);
uint64 FMC_HashLiquidMesh(const FMCChunkMeshData& M);
uint64 FMC_HashSemiMesh(const FMCChunkMeshData& M);