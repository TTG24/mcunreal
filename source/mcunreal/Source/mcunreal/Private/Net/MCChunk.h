// MCChunk.h: a column of the world: its blocks, light, biomes and heights.
#pragma once

#include "CoreMinimal.h"
#include "MCBuffer.h"
#include "MCUnreal.h"
#ifndef ARRAY_COUNT
#define ARRAY_COUNT(A) UE_ARRAY_COUNT(A)
#endif
#include "Generated/MCWea.generated.h"

bool MCChunk_IsAir(uint32 StateId);

// 16 x 16 x 16 numbers: block states or biomes. Either one number for all, or cells of equal width in 64-bit words (a cell never crosses a word); a cell holds the number itself or its place in the palette.
struct FMCSection
{
	uint8 StorageBits = 0;
	bool bSingle = false, bGlobal = false; // one number for all; cells without a palette
	uint16 NonEmptyCount = 0, FluidCount = 0;
	uint32 SingleStateId = 0;
	TArray<uint32> Palette;
	TArray<uint64> Storage;

	static constexpr int32 Cells = 4096;
	static int32 WordsFor(int32 Bits) { const int32 Per = 64 / Bits; return (Cells + Per - 1) / Per; }

	uint32 GetStateId(int32 X, int32 Y, int32 Z) const { return At(Y << 8 | Z << 4 | X); }
	uint32 At(int32 Cell) const
	{
		if (bSingle) return SingleStateId;
		const FPlace P(Cell, StorageBits); if (!Storage.IsValidIndex(P.Word)) return Meaning(0);
		return Meaning((uint32)(Storage.GetData()[P.Word] >> P.Shift & P.Mask));
	}
	void SetStateId(int32 X, int32 Y, int32 Z, uint32 StateId);

private:
	struct FPlace
	{
		int32 Word, Shift; uint64 Mask;
		FPlace(int32 Cell, int32 Bits) { const uint32 Per = PerWord[Bits & 63]; Word = (int32)((uint64)Cell * Inverse[Bits & 63] >> 24); Shift = (Cell - Word * (int32)Per) * Bits; Mask = (1ull << (Bits & 63)) - 1; }
	};
	static const uint8 PerWord[64]; static const uint32 Inverse[64]; // cells in a word and 2^24 divided by them: asked for millions of times, so there is no division
	uint32 Meaning(uint32 Raw) const { return bGlobal ? Raw : Palette.IsValidIndex(Raw) ? Palette.GetData()[Raw] : 0; }
	void Put(int32 Cell, uint32 Raw) { const FPlace P(Cell, StorageBits); if (Storage.IsValidIndex(P.Word)) { uint64& W = Storage[P.Word]; W = (W & ~(P.Mask << P.Shift)) | (uint64)Raw << P.Shift; } }
	uint32 Entry(uint32 StateId); // its number in the cells; makes room for a new one
};

// The light of a section, four bits a block. Most are the same everywhere (full sun above the ground, darkness deep below) and keep one number only.
struct FMCSectionLight
{
	TArray<uint8> Data; // 2048 bytes, or empty: Flat for all
	uint8 Flat = 0;
	bool bHasData = false, bPresent = false; // present without data: dark

	void Take(const uint8* From, int32 Count); // as it comes from the server
	void Compact();
	void Open(); // before single values are written
	uint8 GetNibble(int32 X, int32 Y, int32 Z) const
	{
		if (!Data.Num()) return bHasData ? Flat : 0;
		const uint32 Cell = Y << 8 | Z << 4 | X; return bHasData && (int32)(Cell >> 1) < Data.Num() ? Data.GetData()[Cell >> 1] >> (Cell & 1) * 4 & 15 : 0;
	}
};

struct FMCChunk
{
	int32 ChunkX = 0, ChunkZ = 0;
	int32 MinSectionY = -4;
	TArray<FMCSection> Biomes, Sections;
	TArray<FMCSectionLight> SkyLight, BlockLight; // one more below and above than there are sections
	TArray<uint64> HeightmapsByType[6];           // by the number on the wire; the ones the server sends

	int32 BottomY() const { return MinSectionY * 16; }
	int32 HeightBits() const { return FMath::CeilLogTwo((uint32)Sections.Num() * 16 + 1); }
	bool HasHeightmap(int32 Kind) const { return Sections.Num() && HeightmapsByType[Kind].Num() * (64 / HeightBits()) >= 256; }
	int32 GetHeightmap(int32 Kind, int32 BX, int32 BZ) const; // the first free height above what counts for this kind
	int32 GetMotionHeight(int32 BX, int32 BZ) const { return HasHeightmap(4) ? GetHeightmap(4, BX, BZ) : -1; }
	bool UpdateMotionHeightmap(int32 BX, int32 BY, int32 BZ, bool bStops); // after a block has changed; true when a height did

	uint32 GetBlockStateId(int32 BX, int32 BY, int32 BZ) const { const int32 S = (BY >> 4) - MinSectionY; return Sections.IsValidIndex(S) ? Sections.GetData()[S].GetStateId(BX, BY & 15, BZ) : 0; }
	void SetBlockStateId(int32 BX, int32 BY, int32 BZ, uint32 StateId);
	int32 GetBiomeId(int32 BX, int32 BY, int32 BZ) const { return Biomes.Num() ? (int32)Biomes[FMath::Clamp((BY >> 4) - MinSectionY, 0, Biomes.Num() - 1)].GetStateId(BX, BiomeRow(BY), BZ) : -1; }

	uint8 GetSkyLight(int32 BX, int32 BY, int32 BZ) const
	{
		const int32 S = (BY >> 4) - MinSectionY + 1; if (!SkyLight.IsValidIndex(S)) return 15;
		const FMCSectionLight& L = SkyLight.GetData()[S]; if (L.bHasData) return L.GetNibble(BX, BY & 15, BZ);
		return L.bPresent ? 0 : SkyFromAbove(S, BX, BZ);
	}
	uint8 GetBlockLight(int32 BX, int32 BY, int32 BZ) const { const int32 S = (BY >> 4) - MinSectionY + 1; return BlockLight.IsValidIndex(S) ? BlockLight.GetData()[S].GetNibble(BX, BY & 15, BZ) : 0; }

private:
	int32 BiomeRow(int32 BY) const { const int32 Low = BottomY(); return BY < Low ? 0 : BY >= Low + Biomes.Num() * 16 ? 15 : BY & 15; }
	uint8 SkyFromAbove(int32 S, int32 BX, int32 BZ) const; // a section without light of its own has that of the lowest row above it
	int32 Highest(int32 Kind, int32 BX, int32 From, int32 BZ) const;
	struct FHeightPlace { int32 Word, Shift; uint64 Mask; }; FHeightPlace HeightPlace(int32 BX, int32 BZ) const;
};

// Off the wire.
FMCSection MCChunk_ReadSection(FMCReader& R, bool bBiomes);
FMCChunk MCChunk_Read(FMCReader& R, int32 MinSectionY);
void MCChunk_ReadLight(FMCReader& R, int32 Sections, TArray<FMCSectionLight>& Sky, TArray<FMCSectionLight>& Block);
