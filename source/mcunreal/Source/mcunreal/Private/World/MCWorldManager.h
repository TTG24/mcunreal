#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Net/MCChunk.h"
#include "World/MCChunkMesher.h"
#include "World/MCLightEngine.h"
#include "Render/MCChunkActor.h" // Q240: AMCChunkActor::FMCRemoteCrack in AppliedRemoteCracks
#include "Thread/MeshJobPool.h" // PERF JOB 2: mesh job pool (mc.perf.pool)
#include "MCWorldManager.generated.h"

class AMCChunkActor;

// Owns the received chunk store + chunk actors. The player controller binds the connection's
// chunk delegates here; TickWorld meshes dirty chunks (bounded per frame) and culls far actors.
bool MCTrackedChunk(int32 DX, int32 DZ, int32 Radius); // the server sends this chunk as one of the normal distance
bool MCFarSender(); int32 MCFarDistance(); // the distance beyond Java's 32 in own worlds, 0 = none
int64 MCGraphicsMemoryLimit(); FString MCGraphicsMemoryLine(); // bytes the game may take of the graphics card (option vramLimit); the F3 line about it

UCLASS()
class UMCWorldManager : public UWorldSubsystem, public FMCWorldAccess
{
	GENERATED_BODY()

public:
	// FMCWorldAccess (cross-chunk queries for the mesher)
	virtual uint32 GetStateId(int32 X, int32 Y, int32 Z) const override;
	virtual uint8 GetSkyLight(int32 X, int32 Y, int32 Z) const override;
	virtual uint8 GetBlockLight(int32 X, int32 Y, int32 Z) const override;
	virtual int32 GetBiomeId(int32 X, int32 Y, int32 Z) const override;

	float LandReady(int32 R) const; // share of the columns up to R chunks round the player that are drawn (Render/MCEnter.cpp waits for them)
	void AddChunk(FMCChunk&& Chunk); void ShareChunks(); virtual void Deinitialize() override;
	void AddFarChunk(FMCChunk&& Chunk); void FarReset(); // beyond the normal distance, own worlds only (World/MCFarChunks.cpp)
	void ForgetChunk(int32 ChunkX, int32 ChunkZ);
	void SetBlockState(int32 WX, int32 WY, int32 WZ, uint32 StateId, bool bPlayerChanged = false);
	// TASK-WEA job A: MOTION_BLOCKING heightmap at world X/Z (Heightmap.getFirstAvailable).
	// Returns -1 when the chunk is absent or its packet carried no MOTION_BLOCKING map.
	int32 GetMotionHeight(int32 WX, int32 WZ) const;
	// WORLD GW5: apply a ClientboundLightUpdatePacket (0x32) light-section payload
	// (padded index space, size = sections+2) to the stored chunk and remesh it + neighbors.
	void ApplyLightUpdate(int32 ChunkX, int32 ChunkZ, const TArray<FMCSectionLight>& Sky, const TArray<FMCSectionLight>& Block);

	// Out-of-lined (PERF JOB 2): when the player crosses a chunk border the pool heap is
	// re-sorted nearest-first (GMCMeshJobPoolSetPlayerCenter).
	void SetPlayerChunk(int32 ChunkX, int32 ChunkZ);
	void RemeshAll() { for (const auto& C : Chunks) if (MeshedOnce.Contains(C.Key)) DirtyChunks.Add(C.Key); FarAgain(); } // block models, the atlas or an option baked into the meshes changed
	void FarAgain(); // the far chunks have no blocks here any more: the server sends them once more, the old meshes stay until then
	int32 GetMeshedChunkCount() const { return MeshedChunks; }
	void DebugDump() const;

	void TickWorld(float DeltaSeconds);

	static int64 ChunkKey(int32 CX, int32 CZ) { return ((int64)CX << 32) | (uint32)CZ; }

	// Q240: ClientboundBlockDestructionPacket -> ClientLevel.destroyBlockProgress (c264 :847-868).
	// Called from UMCConnection::DispatchPacket (game thread); static bridge because the
	// connection object has no world pointer. One entry per player id, progress 0..9 = stage.
	static void RecordBlockDestruction(int32 PlayerId, int32 BX, int32 BY, int32 BZ, int32 Progress);
	// P6M build unbreak: MCBlockInteractor.cpp:139 (destroy-overlay hit-test) dereferences the
	// chunk-actor map directly; it went private at some point and left the module uncompilable.
	// Minimal accessor, no behavior change.
	TMap<int64, TObjectPtr<AMCChunkActor>>& GetChunkActors() { return ChunkActors; } // only chunks that need an object: chests, signs, cracks, blocks the processor's meshes draw. The card draws the rest from the columns alone (3,700 objects and 180 MB at 32 chunks until 2026-12-28)
	AMCChunkActor* NeedChunkActor(int64 Key); // makes it when the chunk is there
	float ChunkVisibility(int64 Key) const; // 0 no such chunk, else how far it has faded in (SectionRenderDispatcher.getVisibility)
	TArray<int64> ChunkKeys() const { TArray<int64> K; Chunks.GetKeys(K); return K; }
	void SetColumns(int64 Key, TSharedPtr<struct FMCGpuColumn> Ground, TSharedPtr<struct FMCGpuColumn> Clear, double Fade = -1.0); // the one way of a column onto the card and off it (World/MCFarChunks.cpp)
	bool HasFarGlass() const; // glass or ice in chunks that are not close
	const TMap<int64, int32>& GetChunkVersions() const { return ChunkVersions; }
	bool IsDirty(int64 Key) const { return DirtyChunks.Contains(Key); } // a block has changed that no mesh has been asked for yet
	void ReportMemory() const; // mc.world.memory (MCFarChunks.cpp)
	const FMCChunk* LookChunk(int32 CX, int32 CZ) const { return Chunks.Find(((int64)CX << 32) | (uint32)CZ); } // for the voxels of the realistic look
	void LookChanged() { for (const auto& C : Chunks) DirtyChunks.Add(C.Key); } // the light gets its colour: new meshes for the chunks we have, the old ones stay until then; the far ones stay as they are
	uint32 SectionStatusColor(int64 Key, const TSet<int64>& Scheduled) const; // DebugEntryChunkSectionStatus.getColorForSection; Scheduled from GMCMeshJobPoolScheduled

private:
	// Q240 remote cracking state: destroyingBlocks (ClientLevel.java:188), one entry per player
	// id. Static (file-scope in the cpp) because the packet handler reaches the subsystem only
	// through the static RecordBlockDestruction bridge.
	struct FMCRemoteCrackEntry { int32 BX = 0, BY = 0, BZ = 0, Progress = -1; int64 UpdatedTick = 0; };
	static TMap<int32, FMCRemoteCrackEntry> GRemoteCracks;
	// Last per-chunk crack lists pushed to the chunk actors (skip-if-unchanged + stale clear).
	TMap<int64, TArray<AMCChunkActor::FMCRemoteCrack>> AppliedRemoteCracks;
	void TickRemoteCracks(const FVector& Cam);

	TMap<int64, FMCChunk> Chunks;
	TMap<int64, TObjectPtr<AMCChunkActor>> ChunkActors;
	TMap<int64, double> FadeAt; // when a chunk got its first mesh; a mesh made anew does not fade again (SectionRenderDispatcher.java:325-336)
	double FadeStart(int64 Key) const; // -1: faded in long ago
	TArray<int64> RemeshQueue;
	TSet<int64> PendingRemesh;
	// Q409 prioritizeChunkUpdates: keys whose pending remesh came from a player block update
	// (LevelExtractor.java:524 updateFlags & 8). Legacy drain meshes them same-frame; pool mode
	// consumes the flag at enqueue (EnqueueRemesh). Cleared in ForgetChunk.
	TSet<int64> PlayerChangedRemesh;
	int32 MeshedChunks = 0;
	int32 PlayerChunkX = 0, PlayerChunkZ = 0;

	// PERF JOB 2 (mc.perf.pool): version stamp per stored chunk, bumped on every mutation
	// (AddChunk/SetBlockState/ApplyLightUpdate/ForgetChunk). A mesh job enqueued at version V
	// builds the snapshot taken at enqueue time; results stamped with a version older than the
	// chunk's current stamp are stale and dropped at apply.
	TMap<int64, int32> ChunkVersions;

	void EnqueueRemesh(int64 Key);
	FMCLightEngine Light;
	TSet<int64> DirtyChunks; // changed since the last frame
	void FlushDirtyChunks();
	void RemeshChunk(int64 Key);
	// Q409: LevelRenderer.compileSections :1047-1056 — true when this dirty chunk must mesh
	// synchronously this frame under the current prioritizeChunkUpdates option.
	bool ShouldSyncRemesh(int64 Key, bool bPlayerChanged) const;
	// Q495: SectionUpdateTracker.hasAllNeighbors (c264 SectionUpdateTracker.java:42-56) — all 8
	// neighbours (4 side + 4 diagonal) stored with their light column enabled; the first mesh of
	// a chunk (LevelExtractor.java:175) waits for it so corner smooth light is never made from
	// missing neighbour data.
	bool HasAllNeighbors(int32 CX, int32 CZ) const;
	AMCChunkActor* GetOrCreateActor(int64 Key, const FMCChunk& Chunk);
	// PERF JOB 2 pool routing: snapshot the 3x3 neighborhood into shared const copies, bump the
	// version, hand the job to the pool (pool mode only; caller already deduped via EnqueueRemesh).
	void EnqueueMeshJob(int64 Key);
	TWeakObjectPtr<class UMCTerrainGpuComponent> GpuTerrain, GpuOriginOf; FIntVector GpuOrigin = FIntVector::ZeroValue; int32 GpuRadius = 1 << 20; bool bGpuTold = false; double GpuNext = 0.0, GpuShrunk = 0.0; int32 WantedRadius() const; void MeshMissing(); int32 DrawnR = 0; double HealAt = 0.0; void TickGraphicsMemory(); // GpuRadius: how far the graphics memory limit lets us draw, in chunks
	bool PastGpuRadius(int64 Key) const { return FMath::Max(FMath::Abs((int32)(Key >> 32) - PlayerChunkX), FMath::Abs((int32)(Key & 0xFFFFFFFF) - PlayerChunkZ)) > (int64)GpuRadius + 1; }
	void TickGpuTerrain(int32 Distance); // all solid blocks on the graphics card (mc.render.gputerrain)
	// World/MCFarChunks.cpp. FarData: blocks that a mesh still needs; FarAsked: a mesh is made or done; FarDone: it lies on the card
	TWeakObjectPtr<class UMCTerrainGpuComponent> GpuWater, GpuGlass; TMap<int64, TSharedPtr<const FMCChunk>> FarData; TSet<int64> FarAsked, FarDone; TArray<int64> FarLeft; bool bFarHold = true; int32 FarEpoch = 0, FarSaid = -1, FarPrunedR = -1, FarPrunedX = 0, FarPrunedZ = 0;
	int32 NearRadius() const; int32 FarRadius() const; bool FarInside(int64 Key, int32 R) const; bool FarKeep(int64 Key); void FarAround(int64 Key); void FarTry(int64 Key); void FarApply(int64 Key, int32 Epoch, FMCChunkMeshData&& Mesh); void TickFar();
	TSet<int64> Ghosts; int32 HoldR = 0, HoldWas = 0; double HoldUntil = 0.0; void DropColumn(int64 Key); void TickGhosts(); // columns that stay on the card for two minutes after the distance was made smaller (a graphics preset sets it), World/MCFarChunks.cpp
	int32 ChunkAway(int64 Key) const { return FMath::Max(FMath::Abs((int32)(Key >> 32) - PlayerChunkX), FMath::Abs((int32)(Key & 0xFFFFFFFF) - PlayerChunkZ)); } // GpuGlass holds the water and glass of all columns and draws both; with the realistic look only the glass, and GpuWater draws the water out of the same columns
	TMap<int64, TSharedPtr<const FMCChunk>> FlushCopies; double LastCopy = 0.0; TMap<int64, double> LastMeshAt; void Touched(int64 Key) { FlushCopies.Remove(Key); } // copies for the workers, shared by all jobs until the chunk changes; when each chunk was last given to them
	TSet<int64> Shown; int32 Healed = 0; // chunks whose normal mesh lies on the card now: the only word on whether a chunk is missing (an actor comes with the blocks already, MeshedOnce stays after a mesh was taken away)
	TSet<int64> FadingKeys, SemiKeys; int32 CullR = -1, CullX = 0, CullZ = 0; // chunks that fade in, chunks with water or glass of their own; the walk over all chunks happens only after a step into another chunk
	//
	// Shared apply tail for legacy RemeshChunk and pool results: actor + SetChunkMesh + MeshedOnce.
	void FinishMeshApply(int64 Key, FMCChunkMeshData&& MeshData);
	// GP-3: per-tick game-thread ms samples (TickWorld body), p50/p99/max logged with the 5s census.
	TArray<float> GTickSamples;

	TSet<int64> MeshedOnce;
	TSet<int64> Renderable; // their mesh has something to draw (hasRenderableLayers)
	double StatsAccum = 0.0;
	double P2Elapsed = 0.0;
	int32 P2Stage = 0;      // spots teleported so far
	int32 P2ShotStage = 0;  // spots captured so far
	bool bP2LocalPlayerBound = false; // one-shot LocalPlayer rebind onto our controller
	bool bP2LocalFillDone = false;    // run-25: one-shot client-side terrain fill into chunk (-30,16)
};