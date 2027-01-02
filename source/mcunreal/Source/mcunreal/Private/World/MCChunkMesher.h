// MCChunkMesher.h: builds the mesh of a column: which faces show, their light and their colour.
#pragma once

#include "CoreMinimal.h"
#include "MCBlockRegistry.h"
#include "Net/MCChunk.h"
#include "World/MCSpecialBlocks.h"

struct FMCVertex
{
	FVector3f Pos;  // chunk-local MC coords (x, y-up, z), float blocks
	FVector2f UV;  // normalized atlas coords (animation frame 0)
	FColor Color = FColor(255, 255, 255, 255);
	uint8 BlockLight = 0, SkyLight = 240;
	uint16 Tile = 0xFFFF; // atlas texture index (GCBTextureNames); used to step animated-tile UV frames
};

struct FMCGpuColumn; // module MCTerrainGpu

struct FMCChunkMeshData
{
	bool bFar = false; TSharedPtr<FMCGpuColumn> GpuClear; /* water and glass in one column */ // a chunk beyond the normal distance (World/MCFarChunks.cpp): water and glass packed as well
	TSharedPtr<FMCGpuColumn> Gpu; // the solid faces packed for the graphics card; SolidVerts and SolidTris are empty then
	TArray<FMCVertex> SolidVerts;
	TArray<int32> SolidTris;
	TArray<FMCVertex> FarVerts; TArray<int32> FarTris; // a far chunk once more, in blocks of four: shown instead of the other one still farther away
	TArray<FMCVertex> LiquidVerts;
	TArray<int32> LiquidTris;
	TArray<FMCVertex> SemiVerts; // glass, ice, slime: one sees through them
	TArray<int32> SemiTris;
	TArray<FMCSpecialBlock> Specials; // drawn by World/MCSpecialBlocks
};

// Cross-chunk world queries used while meshing (implemented by the world manager).
struct FMCWorldAccess
{
	virtual ~FMCWorldAccess() {}
	virtual uint32 GetStateId(int32 X, int32 Y, int32 Z) const = 0;
	virtual uint8 GetSkyLight(int32 X, int32 Y, int32 Z) const = 0;
	virtual uint8 GetBlockLight(int32 X, int32 Y, int32 Z) const = 0;
	virtual const FMCChunk* ColumnAt(int32 CX, int32 CZ) const { return nullptr; } // null: ask for single places with the ones above
	virtual int32 GetBiomeId(int32 X, int32 Y, int32 Z) const { return -1; } // registry id, -1 = unknown
};

// A far chunk made simple: every two blocks each way become one, with the picture of what one sees most of (and every four, FarVerts). Around: the nine chunks, this one in the middle
FMCChunkMeshData FMC_BuildLodMesh(const FMCChunk& Chunk, const TArray<TSharedPtr<const FMCChunk>>& Around, const UMCBlockRegistry& Reg, const FMCWorldAccess& World);
FMCChunkMeshData FMC_BuildChunkMesh(const FMCChunk& Chunk, const UMCBlockRegistry& Reg, const FMCWorldAccess& World, bool bFar = false); // bFar: a chunk beyond the normal distance, without the faces between leaves
FMCChunkMeshData FMC_BuildSingleBlock(uint32 StateId, int32 X, int32 Y, int32 Z, const FMCWorldAccess& World); // moving pistons, falling blocks

bool MCHang_At(uint32 Id, TFunctionRef<uint32(int32)> Rel, int32& D, int32& T); // a chain, lantern or sign that hangs: blocks above it on the same chain, length of the whole; false: it does not move
uint8 MCHang_Mark(const FIntVector& Place, uint32 Id, const FMCWorldAccess& World, float Up, int32 D, int32 T); // the mark of a corner that lies so high in its block
uint8 MCHang_Kind(uint32 State);
