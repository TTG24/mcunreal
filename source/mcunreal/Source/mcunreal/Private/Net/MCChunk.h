// MCChunk.h: a column of the world: its blocks, light, biomes and heights.
#pragma once

#include "CoreMinimal.h"
#include "MCBuffer.h"
#include "MCUnreal.h"
#ifndef ARRAY_COUNT
#define ARRAY_COUNT(A) UE_ARRAY_COUNT(A)
#endif
#include "Generated/MCWea.generated.h" // baked MOTION-opaque state table (Tools/wea_gate.py bake)
#include "Public/Generated/MCBlockModels.generated.h" // GCBStateSkip bit 6 = LeavesBlock (MCBlockRegistry.h:77), for MOTION_BLOCKING_NO_LEAVES
#include "Player/MCPhysics.h" // FMCPhysicsData::Get().State(Id).Fluid: fluid-non-empty side of the MOTION predicates (MCPhysics.h:44)

bool MCChunk_IsAir(uint32 StateId);
// LeavesBlock class check: bit 6 of GCBStateSkip (MCBlockRegistry.h:77), guarded as MCChunkMesher.cpp:738.
inline bool MCChunkStateIsLeaves(uint32 Id)
{
	return Id < 37840 && (GMCBlockModels::GCBStateSkip[Id] & 64) != 0;
}

struct FMCSection
{
	uint8 StorageBits = 0;
	bool bSingle = false;   // single-value palette (whole section one block)
	bool bGlobal = false;   // global palette (storage value is the block-state id directly)
	uint32 SingleStateId = 0;
	uint16 NonEmptyCount = 0;
	uint16 FluidCount = 0;
	TArray<uint32> Palette; // Palette[i] = block-state registry id
	TArray<uint64> Storage; // bit-packed palette indices

	uint32 GetStateId(int32 X, int32 Y, int32 Z) const
	{
		if (bSingle) return SingleStateId;
		const int32 Index = (Y << 8) | (Z << 4) | X;
		const int32 VPL = 64 / StorageBits;
		const int32 Cell = Index / VPL;
		const int32 Bit = (Index - Cell * VPL) * StorageBits;
		const uint64 Mask = (StorageBits >= 64) ? ~0ull : ((1ull << StorageBits) - 1);
		const uint32 Raw = (uint32)((Storage.IsValidIndex(Cell) ? Storage[Cell] : 0ull) >> Bit & Mask);
		if (bGlobal) return Raw; // global palette: index == block-state id
		return Palette.IsValidIndex(Raw) ? Palette[Raw] : 0;
	}

	void SetStateId(int32 X, int32 Y, int32 Z, uint32 StateId)
	{
		const int32 Index = (Y << 8) | (Z << 4) | X;
		if (bSingle)
		{
			if (StateId == SingleStateId) return;
			// Promote to a 4-bit linear palette: id 0 = old value, id 1 = new value.
			bSingle = false;
			StorageBits = 4;
			Palette = { SingleStateId, StateId };
			Storage.SetNum((4096 + (64 / 4) - 1) / (64 / 4)); // 256 longs of 16 entries
			for (uint64& L : Storage) L = 0;
			NonEmptyCount = (SingleStateId != 0) ? (uint16)4096 : (uint16)0;
		}
		// Read the pre-write cell state so NonEmptyCount can be adjusted below.
		auto ReadRaw = [&](int32 Idx) -> uint32
		{
			const int32 VPL = 64 / StorageBits;
			const int32 Cell = Idx / VPL;
			const int32 Bit = (Idx - Cell * VPL) * StorageBits;
			const uint64 Mask = (StorageBits >= 64) ? ~0ull : ((1ull << StorageBits) - 1);
			return (uint32)((Storage.IsValidIndex(Cell) ? Storage[Cell] : 0ull) >> Bit & Mask);
		};
		const uint32 OldRaw = ReadRaw(Index);
		const uint32 OldState = bGlobal ? OldRaw : (Palette.IsValidIndex(OldRaw) ? Palette[OldRaw] : 0);
		if (bGlobal)
		{
			WriteCell(Index, StateId);
		}
		else
		{
			int32 PalId = INDEX_NONE;
			for (int32 i = 0; i < Palette.Num(); ++i)
			{
				if (Palette[i] == StateId) { PalId = i; break; }
			}
			if (PalId == INDEX_NONE)
			{
				const int32 Capacity = 1 << StorageBits;
				if (Palette.Num() < Capacity)
				{
					PalId = Palette.Num();
					Palette.Add(StateId);
				}
				else
				{
					TArray<uint64> Wide; Wide.SetNumZeroed(4096 / 4);
					for (int32 i = 0; i < 4096; ++i) Wide[i >> 2] |= (uint64)(GetStateId(i & 15, i >> 8, (i >> 4) & 15) & 0xFFFF) << ((i & 3) * 16);
					Storage = MoveTemp(Wide); StorageBits = 16; bGlobal = true; Palette.Reset();
					PalId = (int32)StateId; // global: the cell holds the id itself
				}
			}
			WriteCell(Index, (uint32)PalId);
		}
		const bool bOldEmpty = (OldState == 0), bNewEmpty = (StateId == 0);
		if (bOldEmpty != bNewEmpty)
		{
			int32 C = (int32)NonEmptyCount + (bNewEmpty ? -1 : 1);
			NonEmptyCount = (uint16)FMath::Clamp(C, 0, 4096);
		}
	}

private:
	void WriteCell(int32 Index, uint32 Value)
	{
		const int32 VPL = 64 / StorageBits;
		const int32 Cell = Index / VPL;
		const int32 Bit = (Index - Cell * VPL) * StorageBits;
		const uint64 Mask = (StorageBits >= 64) ? ~0ull : ((1ull << StorageBits) - 1);
		if (!Storage.IsValidIndex(Cell)) return;
		Storage[Cell] = (Storage[Cell] & ~(Mask << Bit)) | ((uint64)Value << Bit);
	}

public:
};

struct FMCSectionLight
{
	TArray<uint8> Data; // 2048 bytes when bHasData, or empty and Flat says the one value of all
	uint8 Flat = 0;      // full sun above the ground, darkness deep below: most sections. 390 MB at 32 chunks until 2026-12-28
	bool bHasData = false;
	bool bPresent = false;

	void Compact() { if (!bHasData || Data.Num() != 2048) return; const uint8 A = Data[0]; if ((A & 15) != A >> 4 || FMemory::Memcmp(&Data[0], &Data[1], 2047)) return; Flat = A & 15; Data.Empty(); }
	void Open() { if (Data.Num() >= 2048) return; const uint8 V = bHasData ? (uint8)(Flat * 17) : 0; Data.SetNumUninitialized(2048); FMemory::Memset(Data.GetData(), V, 2048); bHasData = bPresent = true; } // before single values are written

	uint8 GetNibble(int32 X, int32 Y, int32 Z) const
	{
		if (!bHasData) return 0; if (!Data.Num()) return Flat;
		const int32 Index = (Y << 8) | (Z << 4) | X;
		if (Index < 0 || (Index >> 1) >= Data.Num()) return 0;
		return (uint8)((Data[Index >> 1] >> (4 * (Index & 1))) & 15);
	}
};

struct FMCChunk
{
	int32 ChunkX = 0;
	int32 ChunkZ = 0;
	int32 MinSectionY = -4; // overworld: -64 / 16
	TArray<FMCSection> Biomes; // registry ids of minecraft:worldgen/biome, one container per section
	TArray<FMCSection> Sections;
	TArray<FMCSectionLight> SkyLight;   // index == section index (0-based from MinSectionY/16)
	TArray<FMCSectionLight> BlockLight;

	TArray<uint64> HeightmapsByType[6];

	bool HeightmapOpaqueIs(int32 TypeId, uint32 St) const
	{
		if (TypeId == 0 || TypeId == 1) return !MCChunk_IsAir(St);
		const bool bFluid = FMCPhysicsData::Get().State(St).Fluid != 0; // every water/lava state is non-empty in 26.4
		if (TypeId == 2 || TypeId == 3) return MCWeaMotionOpaqueIs(St) && (!bFluid || MCChunkStateIsLeaves(St));
		if (TypeId == 5) return MCWeaMotionOpaqueIs(St) && (!MCChunkStateIsLeaves(St) || bFluid);
		return MCWeaMotionOpaqueIs(St);
	}

	int32 HeightBits() const { return FMath::CeilLogTwo((uint32)Sections.Num() * 16u + 1u); }
	bool HasHeightmap(int32 TypeId) const { return Sections.Num() && HeightmapsByType[TypeId].Num() >= (255 + 64 / HeightBits()) / (64 / HeightBits()); }
	int32 GetHeightmap(int32 TypeId, int32 BX, int32 BZ) const
	{
		const TArray<uint64>& M = HeightmapsByType[TypeId];
		if (HasHeightmap(TypeId))
		{
			const int32 Bits = HeightBits(), Per = 64 / Bits, Index = BX + BZ * 16;
			return (int32)((M[Index / Per] >> ((Index % Per) * Bits)) & ((1ull << Bits) - 1)) + MinSectionY * 16;
		}
		for (int32 Y = (MinSectionY + Sections.Num()) * 16 - 1; Y >= MinSectionY * 16; --Y)
			if (HeightmapOpaqueIs(TypeId, GetBlockStateId(BX, Y, BZ))) return Y + 1;
		return MinSectionY * 16;
	}

	int32 GetMotionHeight(int32 BX, int32 BZ) const
	{
		return HasHeightmap(4) ? GetHeightmap(4, BX, BZ) : -1;
	}

	void SetHeightmap(int32 TypeId, int32 BX, int32 BZ, int32 AbsY)
	{
		TArray<uint64>& M = HeightmapsByType[TypeId];
		if (!HasHeightmap(TypeId)) return;
		const int32 Bits = HeightBits(), Per = 64 / Bits, Index = BX + BZ * 16, Cell = Index / Per, Shift = (Index % Per) * Bits; const uint64 Mask = (1ull << Bits) - 1;
		M[Cell] = (M[Cell] & ~(Mask << Shift)) | (((uint64)(AbsY - MinSectionY * 16) & Mask) << Shift);
	}

	bool UpdateMotionHeightmap(int32 BX, int32 BY, int32 BZ, bool bOpaque)
	{
		const int32 MinY = MinSectionY * 16;
		const uint32 St = GetBlockStateId(BX, BY, BZ);
		bool bChanged = false;
		for (int32 T = 0; T < 6; ++T)
		{
			if (!HasHeightmap(T)) continue; // Java chunks update only the maps they hold
			const int32 First = GetHeightmap(T, BX, BZ);
			if (BY <= First - 2) continue;
			const bool bThisOpaque = (T == 4) ? bOpaque : HeightmapOpaqueIs(T, St);
			if (bThisOpaque)
			{
				if (BY >= First) { SetHeightmap(T, BX, BZ, BY + 1); bChanged = true; }
			}
			else if (First - 1 == BY)
			{
				bool bSet = false;
				for (int32 Y = BY - 1; Y >= MinY; --Y)
				{
					if (HeightmapOpaqueIs(T, GetBlockStateId(BX, Y, BZ))) { SetHeightmap(T, BX, BZ, Y + 1); bSet = true; break; }
				}
				if (!bSet) SetHeightmap(T, BX, BZ, MinY);
				bChanged = true;
			}
		}
		return bChanged;
	}

	int32 GetBiomeId(int32 BX, int32 BY, int32 BZ) const // local x/z, world y; the server sends one biome per block
	{
		if (!Biomes.Num()) return -1;
		const int32 Y = FMath::Clamp(BY, MinSectionY * 16, (MinSectionY + Biomes.Num()) * 16 - 1);
		return (int32)Biomes[(Y >> 4) - MinSectionY].GetStateId(BX, Y & 15, BZ);
	}
	uint32 GetBlockStateId(int32 BX, int32 BY, int32 BZ) const
	{
		const int32 SectionY = BY >> 4; // arithmetic shift == floor divide by 16
		const int32 SectionIdx = SectionY - MinSectionY;
		if (!Sections.IsValidIndex(SectionIdx)) return 0;
		const int32 YIn = BY - (SectionY << 4);
		return Sections[SectionIdx].GetStateId(BX, YIn, BZ);
	}

	void SetBlockStateId(int32 BX, int32 BY, int32 BZ, uint32 StateId)
	{
		const int32 SectionY = BY >> 4;
		const int32 SectionIdx = SectionY - MinSectionY;
		if (!Sections.IsValidIndex(SectionIdx)) return;
		const int32 YIn = BY - (SectionY << 4);
		Sections[SectionIdx].SetStateId(BX, YIn, BZ, StateId);
		UpdateMotionHeightmap(BX, BY, BZ, MCWeaMotionOpaqueIs(StateId));
	}

	uint8 GetSkyLight(int32 BX, int32 BY, int32 BZ) const
	{
		const int32 SectionIdx = (BY >> 4) - MinSectionY + 1;
		if (!SkyLight.IsValidIndex(SectionIdx)) return 15;
		// topSection in padded-index space: highest present section + 1, or 0 if none (sentinel
		// "no data" -> the vanilla else branch returns 15).
		int32 Top = 0;
		for (int32 i = SkyLight.Num() - 1; i >= 0; --i)
			if (SkyLight[i].bPresent || SkyLight[i].bHasData) { Top = i + 1; break; }
		if (Top == 0) return 15; // column has no sky layer anywhere
		if (SectionIdx >= Top) return 15;
		const FMCSectionLight& SL = SkyLight[SectionIdx];
		if (SL.bHasData)
			return SL.GetNibble(BX, BY - ((BY >> 4) << 4), BZ);
		if (SL.bPresent)
			return 0; // empty DataLayer: layer exists, every value 0
		// absent section (layer == null): walk up to the next section with a layer, read its
		// bottom row (y=0) — getFlatIndex cleared the section-relative Y.
		for (int32 i = SectionIdx + 1; i < Top; ++i)
		{
			const FMCSectionLight& U = SkyLight[i];
			if (U.bHasData)
				return U.GetNibble(BX, 0, BZ);
			if (U.bPresent)
				return 0;
		}
		return 15; // walked past topSection
	}

	uint8 GetBlockLight(int32 BX, int32 BY, int32 BZ) const
	{
		const int32 SectionIdx = (BY >> 4) - MinSectionY + 1;
		if (!BlockLight.IsValidIndex(SectionIdx)) return 0;
		return BlockLight[SectionIdx].GetNibble(BX, BY - ((BY >> 4) << 4), BZ);
	}
};

// Parse one PalettedContainer. bBiomes=true uses the biome strategy (linear storageBits==newBits for 1..4);
// block states quantize 1..4 -> 4 bits.
inline FMCSection FMC_ParsePalettedContainer(FMCReader& R, bool bBiomes)
{
	FMCSection S;
	const int32 NewBits = R.ReadUByte();
	if (NewBits == 0)
	{
		S.bSingle = true;
		S.SingleStateId = (uint32)R.ReadVarInt();
		return S;
	}
	if (NewBits > 8)
	{
		S.bGlobal = true;
		S.StorageBits = (uint8)NewBits;
		const int32 VPL = 64 / NewBits;
		const int32 Longs = (4096 + VPL - 1) / VPL;
		S.Storage.SetNum(Longs);
		for (int32 i = 0; i < Longs; ++i) S.Storage[i] = R.ReadULong();
		return S;
	}
	const int32 StorageBits = (!bBiomes && NewBits >= 1 && NewBits <= 4) ? 4 : NewBits;
	S.StorageBits = (uint8)StorageBits;
	const int32 PaletteSize = R.ReadVarInt();
	S.Palette.SetNum(PaletteSize);
	for (int32 i = 0; i < PaletteSize; ++i) S.Palette[i] = (uint32)R.ReadVarInt();
	const int32 VPL = 64 / StorageBits;
	const int32 Longs = (4096 + VPL - 1) / VPL;
	S.Storage.SetNum(Longs);
	for (int32 i = 0; i < Longs; ++i) S.Storage[i] = R.ReadULong();
	return S;
}

// Parse a full ClientboundLevelChunkWithLightPacket body (reader positioned right after the packet id).
inline FMCChunk FMC_ParseChunk(FMCReader& R)
{
	FMCChunk Chunk;
	Chunk.ChunkX = R.ReadInt();
	Chunk.ChunkZ = R.ReadInt();

	auto DumpHex = [&R](int32 From, int32 Count)
	{
		FString Hex;
		for (int32 i = FMath::Max(0, From); i < FMath::Min(From + Count, R.RawSize()); ++i)
			Hex += FString::Printf(TEXT("%02X "), R.RawPtr()[i]);
		return Hex;
	};
	const int32 HmPos = R.Tell();

	const int32 HmCount = R.ReadVarInt();
	UE_LOG(LogMCUnreal, Log, TEXT("CHUNKPARSE x=%d z=%d hmCount=%d"), Chunk.ChunkX, Chunk.ChunkZ, HmCount);
	for (int32 i = 0; i < HmCount; ++i)
	{
		const int32 HmType = R.ReadVarInt(); // heightmap type id
		const int32 Len = R.ReadVarInt();
		UE_LOG(LogMCUnreal, Log, TEXT("  hm[%d] type=%d len=%d longs"), i, HmType, Len);
		if (HmType >= 0 && HmType < 6)
		{
			for (int32 j = 0; j < Len; ++j) { const uint64 V = R.ReadULong(); if (j < 64) Chunk.HeightmapsByType[HmType].Add(V); } // 52 longs at most (12 bits a height)
		}
		else
			for (int32 j = 0; j < Len; ++j) R.ReadULong();
	}

	// Chunk buffer = concatenated sections
	const int32 BufLenPos = R.Tell();
	const int32 BufLen = R.ReadVarInt();
	const TArray<uint8> Buf = R.ReadBytes(BufLen);
	UE_LOG(LogMCUnreal, Log, TEXT("CHUNKHEX (%d,%d) hm@%d: %s || bufLen@%d=%d pre8: %s"),
		Chunk.ChunkX, Chunk.ChunkZ, HmPos, *DumpHex(HmPos, 40), BufLenPos, BufLen, *DumpHex(BufLenPos - 8, 16));
	{
		FString Hex;
		for (int32 i = 0; i < FMath::Min(BufLen, 96); ++i) Hex += FString::Printf(TEXT("%02X "), Buf[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("CHUNKBUF (%d,%d) len=%d head: %s"), Chunk.ChunkX, Chunk.ChunkZ, BufLen, *Hex);
	}
	FMCReader BR(Buf.GetData(), Buf.Num());
	while (BR.Remaining() > 0)
	{
		const uint16 NonEmpty = (uint16)BR.ReadShort();
		const uint16 Fluid = (uint16)BR.ReadShort();
		FMCSection States = FMC_ParsePalettedContainer(BR, false); // block states
		FMCSection Biomes = FMC_ParsePalettedContainer(BR, true);  // biomes (consumed; used later)
		States.NonEmptyCount = NonEmpty;
		States.FluidCount = Fluid;
		Chunk.Sections.Add(MoveTemp(States));
	}

	// Block entities (consume; used later for chests/signs/etc.)
	const int32 BeCountPos = R.Tell();
	const int32 BeCount = R.ReadVarInt();
	UE_LOG(LogMCUnreal, Log, TEXT("CHUNKBE (%d,%d) beCount@%d=%d pre16: %s"),
		Chunk.ChunkX, Chunk.ChunkZ, BeCountPos, BeCount, *DumpHex(BeCountPos, 24));
	for (int32 i = 0; i < BeCount; ++i)
	{
		R.ReadUByte();  // packedXZ
		R.ReadShort();  // y
		R.ReadVarInt(); // block entity type id
		FNbtTag Tmp;
		FMCNbt_ReadTag(R, Tmp, true);
		if (i < 4)
			UE_LOG(LogMCUnreal, Log, TEXT("  be[%d] pos=%d after@%d"), i, BeCount, R.Tell());
	}
	const int32 LightPos = R.Tell();
	UE_LOG(LogMCUnreal, Log, TEXT("CHUNKLIGHTPOS (%d,%d) lightdata@%d head16: %s"),
		Chunk.ChunkX, Chunk.ChunkZ, LightPos, *DumpHex(LightPos, 16));

	// Light data (ClientboundLightUpdatePacketData)
	auto ReadBitSetBytes = [&R]()
	{
		const int32 Len = R.ReadVarInt();
		return R.ReadBytes(Len);
	};
	auto BitSetGet = [](const TArray<uint8>& B, int32 Bit)
	{
		const int32 ByteIdx = Bit >> 3;
		return ByteIdx < B.Num() && (B[ByteIdx] & (1 << (Bit & 7))) != 0;
	};
	const TArray<uint8> SkyMask = ReadBitSetBytes();
	const TArray<uint8> BlockMask = ReadBitSetBytes();
	const TArray<uint8> EmptySkyMask = ReadBitSetBytes();
	const TArray<uint8> EmptyBlockMask = ReadBitSetBytes();

	auto ReadLayers = [&R, BitSetGet, &Chunk](const TCHAR* LayerName, int32 MaxSections, const TArray<uint8>& Mask, const TArray<uint8>& EmptyMask)
	{
		TArray<FMCSectionLight> Out;
		Out.SetNum(MaxSections);
		const int32 Count = R.ReadVarInt();
		int32 BadLens = 0;
		int32 FirstBadI = -1, FirstBadLen = -1, FirstBadBit = -1;
		int32 NextMaskBit = 0;
		for (int32 i = 0; i < Count; ++i)
		{
			// updates are ordered by set mask bits
			while (NextMaskBit < MaxSections && !BitSetGet(Mask, NextMaskBit)) ++NextMaskBit;
			const int32 Len = R.ReadVarInt();
			const TArray<uint8> Bytes = R.ReadBytes(Len);
			if (Len != 2048)
			{
				++BadLens;
				if (FirstBadI < 0) { FirstBadI = i; FirstBadLen = Len; FirstBadBit = NextMaskBit; }
			}
			if (NextMaskBit < MaxSections)
			{
				Out[NextMaskBit].Data = Bytes;
				Out[NextMaskBit].bHasData = Len >= 2048 || !Bytes.IsEmpty();
				Out[NextMaskBit].bPresent = true;
			}
			++NextMaskBit;
		}
		// empty-mask sections: an (all-zero) DataLayer exists — present, no nibble data.
		for (int32 i = 0; i < MaxSections; ++i)
		{
			if (BitSetGet(EmptyMask, i)) { Out[i].bHasData = false; Out[i].bPresent = true; }
		}
		if (BadLens > 0 || Count > MaxSections + 2)
			UE_LOG(LogMCUnreal, Warning, TEXT("LIGHTDESYNC chunk(%d,%d) %s: maskBytes=%d count=%d maxSections=%d badLens=%d first[i=%d bit=%d len=%d]"),
				Chunk.ChunkX, Chunk.ChunkZ, LayerName, Mask.Num(), Count, MaxSections, BadLens, FirstBadI, FirstBadBit, FirstBadLen);
		return Out;
	};

	const int32 SecCount = Chunk.Sections.Num();
	Chunk.SkyLight = ReadLayers(TEXT("sky"), SecCount + 2, SkyMask, EmptySkyMask);
	Chunk.BlockLight = ReadLayers(TEXT("block"), SecCount + 2, BlockMask, EmptyBlockMask);

	return Chunk;
}