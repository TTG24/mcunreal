#pragma once

#include "CoreMinimal.h"
#include "Public/Generated/MCBlockModels.generated.h"
#include "Public/Generated/MCAtlas.generated.h"

// Every state of every block: its name and properties (Data/blockstatedump.tsv, made from the player's own copy), a few facts (MCBlockModels.generated.h)
// and the block picture sheet. The shapes are in FMCModelStore (World/MCModels.h).

struct FMCBlockState
{
	FString Name;        // "stone" (namespace stripped)
	TMap<FString, FString> Props;
	// Occlusion flags (GMCBlockModels MCOF_*): CAN_OCCLUDE/FULL/PARTIAL/DYNAMIC/FLUID/INVISIBLE/SKY_DOWN/EMPTY_SHAPE/TRANSLUCENT
	uint16 Flags = 0; // VIS2 JOB D: MCOF_TRANSLUCENT=256 needs >8 bits (FCBState.Flags is uint16)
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
	TArray<FMCTile> Tiles;
	int32 AtlasW = 512;
	int32 AtlasH = 2048;
	bool bLoaded = false;

	bool Load(const FString& DataDir);

	const FMCBlockState* GetState(uint32 StateId) const
	{
		return States.IsValidIndex(StateId) ? &States[StateId] : nullptr;
	}

	// Animation metadata for a texture (GAtlasAnims). FrameCount==0 => static.
	// Meshes bake frame 0; materials can step frames later (SpriteContents.createAnimatedTexture).
	const GMCAtlas::FCAtlasAnim* GetAnim(uint16 Tile) const
	{
		return Tile < GMCAtlas::GAtlasNumTextures ? &GMCAtlas::GAtlasAnims[Tile] : nullptr;
	}

private:
	bool LoadDump(const FString& Path);
	void LoadFacts();
};

extern UMCBlockRegistry GMCBlockRegistry;