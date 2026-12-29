// Block geometry and per-state render facts baked by the 26.4 client itself (Tools/java/DumpModels.java -> Data/mcmodels.bin).
#pragma once

#include "CoreMinimal.h"

struct FMCBakedQuad
{
	int8 Cull = -1;       // neighbour direction that can hide it, -1 = never hidden
	uint8 Dir = 0;        // facing: 0 down 1 up 2 north 3 south 4 west 5 east
	int8 Tint = -1, ShadeDir = -1;
	uint8 Emission = 0, Layer = 0; // Layer: 0 solid, 1 cutout, 2 translucent
	uint16 Tile = 0xFFFF; // atlas texture index
	float Pos[12];        // blocks
	float AU[4], AV[4];   // atlas uv, top-down
};
struct FMCModelPart { bool bAO = true; TArray<FMCBakedQuad> Quads; };
struct FMCStateModel
{
	struct FEntry { int32 Part; int32 Weight; };
	struct FGroup { TArray<FEntry, TInlineAllocator<4>> Entries; int32 Total = 0; };
	bool bMultipart = false, bAnyQuads = false;
	TArray<FGroup> Groups;
};
struct FMCRenderState
{
	enum { CollisionFull = 1, Emissive = 2, LightPermeable = 4, SolidRender = 8, Air = 16, Solid = 32, WaterOverlay = 64, BlocksFlow = 128 };
	int32 Model = -1;
	uint8 Flags = 0, LightEmission = 0;
	float Shade = 1.0f;          // getShadeBrightness
	uint16 Occlusion[6] = {};    // face occlusion shape: 0 empty, 1 full, else index into the join table
	int8 SeedOffset[3] = {};     // getSeed position (upper door halves etc. use the lower block)
	uint8 OffsetType = 0;        // 0 none, 1 XZ, 2 XYZ
	float MaxH = 0.25f, MaxV = 0.2f;
	uint8 Skip = 0, Connect = 0; // skipRendering: 1 same block, 2 ice, 3 pane, 4 bars, 5 mangrove roots; Connect: N1 S2 W4 E8, 128 = face-occluding ice
	uint16 Block = 0;
	struct { uint8 Kind, R, G, B; } Tint[2] = {}; uint8 Fluid = 0, Amount = 0, Falling = 0; // 0 none, 1 water, 2 lava
	uint8 Cover[6] = {};         // per face: a fluid next to it is hidden up to this height (1/16)
	// 0 none, 1 constant, 2 grass, 3 foliage, 4 dry foliage, 5 water, 6 grass of the block below
};

class FMCModelStore
{
public:
	static const FMCModelStore& Get();       // the one of now; it never changes, a pack makes a new one
	static void ApplyPacks();                 // block states, models and textures of the packs of now, or back to the plain ones
	static bool PacksChangeBlocks() { return bPacked; }
	const FMCRenderState& State(uint32 Id) const { return States.IsValidIndex((int32)Id) ? States[(int32)Id] : States[0]; }
	const FMCStateModel* Model(uint32 Id) const { const int32 M = State(Id).Model; return Models.IsValidIndex(M) ? &Models[M] : nullptr; }
	bool ShouldRenderFace(const FMCRenderState& S, const FMCRenderState& N, int32 Dir) const; // Block.shouldRenderFace
	// The parts vanilla picks at this position (weighted variants by position seed).
	void Collect(const FMCStateModel& M, const FMCRenderState& S, int32 X, int32 Y, int32 Z, TArray<const FMCModelPart*, TInlineAllocator<8>>& Out) const;
	static FVector3f Offset(const FMCRenderState& S, int32 X, int32 Z); // blocks
	bool IsLoaded() const { return States.Num() > 1; }

private:
	void Load();
	struct FPlan; static void Gather(FPlan& P); void Build(const FPlan& P); static inline bool bPacked = false;
	static void Lift(FMCModelPart& P); static void FillUV(FMCBakedQuad& Q, const float U[4], const float V[4]);
	friend void MCModels_Compare();
	TArray<FMCModelPart> Parts; TArray<FMCStateModel> Models; TArray<FMCRenderState> States;
	int32 NumShapes = 0; TArray<uint8> Join;
};

// Biome colours by the server's biome registry order; immutable once published, so mesh workers may read it freely.
struct FMCBiomeColors { TArray<FColor> Grass, Foliage, Dry, Water; TArray<uint8> Modifier; };
TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> MCBiomeColors();
void MCBiomeColors_Build(const TArray<FString>& BiomeOrder);
FColor MCBiome_GrassAt(const FMCBiomeColors& C, int32 Biome, int32 X, int32 Z); // Biome.getGrassColor incl. swamp and dark forest
