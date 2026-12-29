#pragma once

#include "CoreMinimal.h"
#include "Public/Generated/MCBlockModels.generated.h"
#include "Public/Generated/MCAtlas.generated.h"

// Minecraft 26.4 block-state registry + baked block models.
//
// State ids come from the client's built-in BLOCK_STATE_REGISTRY (IdMapper, NOT network-synced —
// the client builds it in the same deterministic order as the server). blockstatedump.tsv columns:
//   stateId \t networkId \t minecraft:name \t Block{minecraft:name}[prop=val,...]
//
// Model geometry, occlusion flags and the texture atlas come from the generated headers
// (Tools/build_block_models.py + Tools/build_atlas.py, resolved from client-26.4.jar blockstate/
// model JSON and mc264 Java sources):
//   GMCBlockModels::GCBStates[37840]  per-state part list + occlusion flags (MCOF_*)
//   GMCBlockModels::GCBModels/GCBElems/GCBCrossQuads/GCBParts  baked geometry
//   GMCBlockModels::GCBStateBlock/GCBStateSkip  skipRendering test data (Block.java:303-334)
//   GMCAtlas::GAtlasRects/GAtlasAnims/GAtlasFrameUV  atlas layout (Content/.../mcatlas.png)

struct FMCModelFace
{
	int8 TintIndex = -1;   // -1 = no tint; else layer index into the block's tint sources
	uint8 UVRot = 0;       // 0..3 = 0/90/180/270 degrees (CuboidFace rotation quadrant)
	int8 NX = 0, NY = 0, NZ = 0; // post-rotation face normal (axis-aligned, FaceBakery.calculateFacing)
	float U0 = 0, V0 = 0, U1 = 0, V1 = 0; // uv rect in 0..16 tile space (CuboidFace.UVs minU,minV,maxU,maxV)
	float AU[4] = { 0, 0, 0, 0 }; // per-vertex normalized atlas u (FaceInfo vertex order, baked frame 0)
	float AV[4] = { 0, 0, 0, 0 }; // per-vertex normalized atlas v
	uint16 Tile = 0xFFFF;  // texture index (GCBTextureNames); 0xFFFF = no texture (void face)
};

struct FMCModelElem
{
	// 4 verts per face in FaceInfo vertex order (FaceInfo.java), 0..16 block units,
	// post element rotation (CuboidRotation) + part quadrant rotation (around block middle).
	float FaceVerts[6][12];
	float Corners[24]; // 8 AABB corners x (x,y,z), post-rotation (for bbox/full-cube tests)
	FMCModelFace Faces[6]; // DOWN, UP, NORTH, SOUTH, WEST, EAST
};

// MCRT_CROSS geometry: one diagonal-plane quad (FaceInfo vertex order, 0..16 units).
struct FMCModelCrossQuad
{
	float Verts[12];      // 4 verts x (x,y,z), 0..16 units, element rotation baked
	float UVs[8];         // per-vertex (u,v) in 0..16 tile space
	float AU[4] = { 0, 0, 0, 0 }; // per-vertex normalized atlas u (baked frame 0)
	float AV[4] = { 0, 0, 0, 0 }; // per-vertex normalized atlas v
	uint16 Tile = 0xFFFF;
	int8 TintIndex = -1;
};

enum EMCRenderType : uint8
{
	MC_RT_CUBE = 0,     // element-based cube geometry, face culling + AO
	MC_RT_CROSS = 1,    // plants: crossed quads, double-sided, no culling/AO
	MC_RT_FLUID = 2,    // water/lava/bubble column: procedural full cube, translucent pass
	MC_RT_VOID = 3,     // invisible (air, barrier, light, ...)
};

struct FMCModel
{
	uint8 RenderType = MC_RT_VOID;
	uint8 Translucent = 0; // force_translucent textures (glass) -> translucent pass
	uint8 bFullCube = 0;   // occlusion shape == Shapes.block() (MCOF_FULL of the referencing state)
	TArray<FMCModelElem> Elems;
	TArray<FMCModelCrossQuad> CrossQuads;
};

struct FMCBlockState
{
	FString Name;        // "stone" (namespace stripped)
	TMap<FString, FString> Props;
	uint32 ModelId = 0;
	// Occlusion flags (GMCBlockModels MCOF_*): CAN_OCCLUDE/FULL/PARTIAL/DYNAMIC/FLUID/INVISIBLE/SKY_DOWN/EMPTY_SHAPE/TRANSLUCENT
	uint16 Flags = 0; // VIS2 JOB D: MCOF_TRANSLUCENT=256 needs >8 bits (FCBState.Flags is uint16)
	uint8 TouchMask = 0; // MCDIR face-plane bits the occlusion shape reaches
	uint8 Skip = 0;      // GCBStateSkip: bits0-2 skip category, bits3-5 dynamic family, bit6 leaves
	uint16 BlockIdx = 0; // unique registered block name index (MCSKIP_SAME_BLOCK equality)
};

struct FMCTile
{
	FString Key;   // atlas texture key, e.g. "block/stone"
	uint16 X = 0, Y = 0, W = 0, H = 0;
};

class UMCBlockRegistry
{
public:
	TArray<FMCBlockState> States;   // indexed by block-state id
	TArray<FMCModel> Models;
	TArray<FMCTile> Tiles;
	int32 AtlasW = 512;
	int32 AtlasH = 2048;
	bool bLoaded = false;

	// Per-block tint layers (from c264 BlockColors.createDefault). Each entry: layer index -> RGB
	// (0,0,0)=blank/no tint is encoded as an empty TArray slot with bBlank.
	struct FTintLayer
	{
		bool bBlank = false;
		FVector4f Color = FVector4f(1, 1, 1, 1);
	};
	TMap<FString, TArray<FTintLayer>> BlockTints;

	bool Load(const FString& DataDir);

	const FMCModel* GetModel(uint32 StateId) const
	{
		if (!States.IsValidIndex(StateId)) return nullptr;
		const uint32 Mid = States[StateId].ModelId;
		return Models.IsValidIndex(Mid) ? &Models[Mid] : nullptr;
	}

	const FMCBlockState* GetState(uint32 StateId) const
	{
		return States.IsValidIndex(StateId) ? &States[StateId] : nullptr;
	}

	// Resolve a face tint to an RGB multiplier. Layer index = model face tintindex.
	FVector4f GetFaceTint(const FString& BlockName, int8 TintIndex) const;

	// Animation metadata for a texture (GAtlasAnims). FrameCount==0 => static.
	// Meshes bake frame 0; materials can step frames later (SpriteContents.createAnimatedTexture).
	const GMCAtlas::FCAtlasAnim* GetAnim(uint16 Tile) const
	{
		return Tile < GMCAtlas::GAtlasNumTextures ? &GMCAtlas::GAtlasAnims[Tile] : nullptr;
	}

private:
	bool LoadDump(const FString& Path);
	bool LoadGenerated();
	void BuildTintTable();
};

extern UMCBlockRegistry GMCBlockRegistry;