#pragma once

#include "CoreMinimal.h"
#include "MCBlockRegistry.h"
#include "Net/MCChunk.h"
#include "World/MCSpecialBlocks.h"

// Chunk meshing: walks every block of a parsed FMCChunk, resolves its baked model from the
// registry, culls hidden faces (Block.shouldRenderFace semantics via the generated per-state
// flags), bakes per-vertex color = tint * vanilla lightmap (lightmap.fsh / Lightmap.java) *
// face-shade * AO, and emits normalized atlas UVs. Geometry stays in MC block-local units
// (0..16 per block); the chunk actor scales to UE units (x100, Y-flip) when building the
// procedural mesh.

struct FMCVertex
{
	FVector3f Pos;  // chunk-local MC coords (x, y-up, z), float blocks
	FVector2f UV;  // normalized atlas coords (animation frame 0)
	FColor Color = FColor(255, 255, 255, 255);
	uint8 BlockLight = 0, SkyLight = 240; // LightCoordsUtil smooth coordinates, 0..240
	uint16 Tile = 0xFFFF; // atlas texture index (GCBTextureNames); used to step animated-tile UV frames
};

struct FMCGpuColumn; // module MCTerrainGpu

struct FMCChunkMeshData
{
	bool bFar = false; TSharedPtr<FMCGpuColumn> GpuClear; /* water and glass in one column */ // a chunk beyond the normal distance (World/MCFarChunks.cpp): water and glass packed as well
	TSharedPtr<FMCGpuColumn> Gpu; // mc.render.gputerrain: the solid faces packed for the graphics card; SolidVerts and SolidTris are empty then
	TArray<FMCVertex> SolidVerts;
	TArray<int32> SolidTris;
	TArray<FMCVertex> LiquidVerts;
	TArray<int32> LiquidTris;
	// VIS2 JOB D: ChunkSectionLayer.TRANSLUCENT second pass (glass, stained glass, ice, slime,
	// honey, tinted glass, tripwire — MCOF_TRANSLUCENT states). Alpha-blended like vanilla's
	// TRANSLUCENT layer; fluids stay in the Liquid buffers (their own Blend pass).
	TArray<FMCVertex> SemiVerts;
	TArray<int32> SemiTris;
	TArray<FMCSpecialBlock> Specials; // drawn by World/MCSpecialBlocks

	// P2-gate light instrumentation (G2): stats over every sky/block light sample taken for an
	// emitted face, plus how many emitted quads ended up with zero combined light (black).
	int32 LightSampleCount = 0;
	int32 LightSkyMin = 255;
	int32 LightSkyMax = 0;
	int32 LightBlockMax = 0;
	double LightSkySum = 0.0;
	int32 ZeroLightQuads = 0;
};

// Cross-chunk world queries used while meshing (implemented by the world manager).
struct FMCWorldAccess
{
	virtual ~FMCWorldAccess() {}
	virtual uint32 GetStateId(int32 X, int32 Y, int32 Z) const = 0;
	virtual uint8 GetSkyLight(int32 X, int32 Y, int32 Z) const = 0;
	virtual uint8 GetBlockLight(int32 X, int32 Y, int32 Z) const = 0;
	virtual int32 GetBiomeId(int32 X, int32 Y, int32 Z) const { return -1; } // registry id, -1 = unknown
};

FMCChunkMeshData FMC_BuildChunkMesh(const FMCChunk& Chunk, const UMCBlockRegistry& Reg, const FMCWorldAccess& World, bool bFar = false); // bFar: a chunk beyond the normal distance, without the faces between leaves
FMCChunkMeshData FMC_BuildSingleBlock(uint32 StateId, int32 X, int32 Y, int32 Z, const FMCWorldAccess& World); // moving pistons, falling blocks

bool MCHang_At(uint32 Id, TFunctionRef<uint32(int32)> Rel, int32& D, int32& T); // a chain, lantern or sign that hangs: blocks above it on the same chain, length of the whole; false: it does not move
