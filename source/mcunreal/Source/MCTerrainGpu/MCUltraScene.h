// MCUltraScene.h: the world as the rays see it (render thread): one acceleration structure (BLAS) per chunk column and kind of terrain, one over all of them (TLAS), and the list of lamps. Used by MCUltra.cpp.
#pragma once
#include "MCUltra.h"
#include "MCTerrainGpu.h"
#include "RenderGraphFwd.h"
#include "RHIResources.h"
#include "RHIGPUReadback.h"
#include "SpanAllocator.h"
#include "Tasks/Task.h"

struct FMCUltraLight { FVector4f Place, Hue, Half; }; // blocks: middle (from the column's corner, later from the origin of the rays), w level 0..1 | colour, w 1 lava | half its size
struct FMCUltraLamps { TArray<FMCUltraLight> Data; TArray<uint32> Cells, List; FIntVector Corner = FIntVector(0, 0, 0), For = FIntVector(0, 0, 0); }; // the lamps round the camera and which of them reach each cell of 8 blocks; For: the origin their places count from
struct FMCUltraDecoded // what a worker makes of the faces of a column
{
	int64 Key = 0; int32 Terrain = 0; uint32 Stamp = 0; TArray<FVector3f> Pos; TArray<uint32> Order; int32 NumOpaque = 0, NumCut = 0; TArray<FMCUltraLight> Lights; bool bShort = false;
};
struct FMCUltraFetch // columns on their way back from the card
{
	struct FItem { int64 Key; int32 Terrain; uint32 Stamp, VertsAt, ClustersAt; int32 NumVerts, NumClusters; }; TArray<FItem> Items; TUniquePtr<FRHIGPUBufferReadback> Back; uint32 Bytes = 0;
};

class FMCUltraScene
{
public:
	static constexpr int32 LampsACell = 64; // with 24, lamps behind a wall drove the one that is seen out of the list, and its light broke off every 8 blocks
	static constexpr int32 MaxPools = 32, SmallPools = 5, SegmentQuads = 98304;
	struct FColumn { uint32 Stamp = 0, Asked = 0; int32 Tries = 0; FRayTracingGeometryRHIRef Geometry; int32 OrderAt = -1, OrderNum = 0, NumOpaque = 0, NumCut = 0; TArray<FMCUltraLight> Lights; int32 At = INDEX_NONE; /* in Places */ };
	struct FKey { int32 Terrain; int64 Key; bool operator==(const FKey& O) const { return Terrain == O.Terrain && Key == O.Key; } friend uint32 GetTypeHash(const FKey& K) { return HashCombineFast(::GetTypeHash(K.Key), (uint32)K.Terrain); } };

	TArray<TWeakPtr<FMCUltraTerrain, ESPMode::ThreadSafe>> Terrains; TMap<FKey, FColumn> Columns; FMCUltraStats Stats;
	void Update(FRDGBuilder& G, const FVector& EyeBlocks, float DeltaSeconds); // once a frame before any ray: fetches, builds, throws away
	struct FSmall { TArray<FVector3f> Pos; TArray<FMCGpuVertex> Verts; FIntVector Base = FIntVector(0, 0, 0); int32 NumSolid = 0, Num = 0; bool bNew = false; FRayTracingGeometryRHIRef Geometry; FShaderResourceViewRHIRef SRV; FBufferRHIRef Places, Faces, Work; }; // faces of their own, four corners a quad, blocks from Base (Unreal's axes); first the solid ones, then glass
	TMap<const void*, FSmall> Moving; FSmall Near, Me; /* the own body */ // mobs and items, new every frame; chests, signs, near glass: when something has changed
	TRefCountPtr<FRDGPooledBuffer> LampList() const { return KeptCells; } // another one whenever the lamps have changed
	void WaterColumns(TArray<uint8>& Map) const; // 128 x 128 chunks, 255 where the water can be hit by rays
	void NearShines(FIntVector Base, TArray<FMCUltraLight>&& L) { if (L.Num() || NearLights.Num()) bLightsNew = true; NearLights = MoveTemp(L); NearBase = Base; } // lamps among the things with a mesh of their own
	void Clear(); // ULTRA is off: gives all memory back

	// for the shaders, good for this frame
	FRDGBufferSRVRef Tlas = nullptr; FRDGBufferSRVRef Instances = nullptr, Lights = nullptr, LightCells = nullptr, LightList = nullptr; FShaderResourceViewRHIRef OrderSRV; FRHIShaderResourceView* PoolSRV[MaxPools] = {};
	bool bGlass = false; // there is ice or glass in it
	FIntVector Origin = FIntVector(0, 0, 0); // blocks, Unreal's axes: where the rays count from
	FIntVector LightCorner = FIntVector(0, 0, 0); static inline const FIntVector LightDim = FIntVector(20, 20, 12); // cells of 8 blocks; the corner in cells
	float Range = 0.0f; // blocks round the eye that are in the structure

private:
	TArray<FMCUltraLight> NearLights; FIntVector NearBase = FIntVector(0, 0, 0);
	// The columns as the structure over all of them wants them. They stay from picture to picture, and only what the terrain has touched is looked at: to go through some thousand columns three times a picture cost the drawing thread a fifth of its time
	struct FPlace { FKey Key; FIntPoint P; FRHIRayTracingGeometry* Geo; uint32 Seat, Verts, Base, CutBase; int32 Role; }; TArray<FPlace> Places; TArray<FKey> Fresh, Wanted; TArray<const void*> Known; TMap<FRHIShaderResourceView*, int32> Seats; FRHIShaderResourceView* SeatSRV[MaxPools] = {}; FIntPoint SeatsFor = FIntPoint(MAX_int32, 0), LastAt = FIntPoint(MAX_int32, 0), AskedAt = FIntPoint(MAX_int32, 0); int32 LastReach = 0, AskLeft = 0, Missed = 0; bool bCrowded = false, bTopNew = true;
	TArray<FUintVector4> TopInst; TArray<FRHIRayTracingGeometry*> TopGeo; FIntVector TopOrigin = FIntVector(MAX_int32, 0, 0); FIntPoint NearGlass = FIntPoint(0, 0); bool bTopGlass = false, bNearGlass = false; int32 TopNum = 0, Fits = 0; uint32 TopMoving = 0; // Fits: pictures since the structure was built from nothing
	void Follow(); void Place(const FKey& K, FColumn& C); void Unplace(FColumn& C); void NewSeats(); void Again() { AskLeft = Spiral.Num(); }
	void Ask(FRDGBuilder& G, const FVector& Eye); void Take(); void Build(FRDGBuilder& G, const FVector& Eye); FBufferRHIRef Between, Work; TArray<TUniquePtr<FRHIGPUBufferReadback>> Idle; void Top(FRDGBuilder& G); void Small(FRDGBuilder& G, FSmall& M); void MakeLights(FRDGBuilder& G, const FVector& Eye); void Drop(FColumn& C);
	TArray<TUniquePtr<FMCUltraFetch>> Fetches; TArray<TSharedPtr<FMCUltraDecoded, ESPMode::ThreadSafe>> Ready; TArray<UE::Tasks::TTask<TSharedPtr<FMCUltraDecoded, ESPMode::ThreadSafe>>> Tasks;
	FBufferRHIRef Verts, Index, Order; FSpanAllocator OrderSpans{ true }; FRayTracingSceneRHIRef Scene; TRefCountPtr<FRDGPooledBuffer> SceneBuffer; FBufferRHIRef Addresses; uint32 AddressBytes = 0;
	TArray<FIntPoint> Spiral; int32 SpiralRange = -1, SpiralAt = 0; bool bLightsNew = true; FIntVector LampAsked = FIntVector(MAX_int32, 0, 0); TSharedPtr<FMCUltraLamps, ESPMode::ThreadSafe> Lamps, SentLamps; TRefCountPtr<FRDGPooledBuffer> KeptCells, KeptList, KeptLights; FIntVector SentFor = FIntVector(0, 0, 0); UE::Tasks::TTask<TSharedPtr<FMCUltraLamps, ESPMode::ThreadSafe>> LampTask; TArray<FIntPoint> WaterNow, GlassNow; bool bFull = false; int32 Reach = 0, OrderUsed = 0, Calm = 0; // chunks the rays really reach: less than wished when the faces do not fit
};

struct FMCUltraTables // what a worker knows of the atlas, one byte per tile of 16 x 16 pixels: 1 has holes, 2 shines, 4 lava, from bit 4 the way it sways (MCUltra.ush MCUltraSway)
{
	int32 W = 0, H = 0; TArray<uint8> Tile; TArray<uint8> Alive; /* how the light of a tile moves, MCUltraRT.usf Flicker: 0 steady, 1 a small flame, 2 a fire, 3 lava and magma, 4 a slow pulse, 5 a flame behind glass, 6 redstone */
};
extern TSharedPtr<const FMCUltraTables, ESPMode::ThreadSafe> GMCUltraTables; // render thread
TSharedPtr<FMCUltraDecoded, ESPMode::ThreadSafe> MCUltra_Decode(const FMCUltraFetch::FItem& I, TArray<uint8> Data, int32 Role, TSharedPtr<const FMCUltraTables, ESPMode::ThreadSafe> T);
