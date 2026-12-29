#pragma once

#include "CoreMinimal.h"
#include "MCBuffer.h"
#include "MCUnreal.h"
// CONT3 unblock: UE 5.9 renamed ARRAY_COUNT to UE_ARRAY_COUNT but the baked table helper in
// MCWea.generated.h still uses the old name. Shim before the include (same shim as MCWeather.h).
#ifndef ARRAY_COUNT
#define ARRAY_COUNT(A) UE_ARRAY_COUNT(A)
#endif
#include "Generated/MCWea.generated.h" // baked MOTION-opaque state table (Tools/wea_gate.py bake)
#include "Public/Generated/MCBlockModels.generated.h" // GCBStateSkip bit 6 = LeavesBlock (MCBlockRegistry.h:77), for MOTION_BLOCKING_NO_LEAVES
#include "Player/MCPhysics.h" // FMCPhysicsData::Get().State(Id).Fluid: fluid-non-empty side of the MOTION predicates (MCPhysics.h:44)

bool MCChunk_IsAir(uint32 StateId); // air, cave_air, void_air (BlockState.isAir); MCConnection.cpp
// LeavesBlock class check: bit 6 of GCBStateSkip (MCBlockRegistry.h:77), guarded as MCChunkMesher.cpp:738.
inline bool MCChunkStateIsLeaves(uint32 Id)
{
	return Id < 37840 && (GMCBlockModels::GCBStateSkip[Id] & 64) != 0;
}

// ---------------------------------------------------------------------------
// Minecraft 26.4 chunk data — parsed from ClientboundLevelChunkWithLightPacket.
//
// Wire layout (after chunk X/Z as fixed 4-byte ints):
//   heightmaps:  [varint count][ per: type varint + long[] (varint len + len longs) ]
//   chunk buffer:[varint byteLen][bytes = concatenated LevelChunkSections]
//   block entities: [varint count][ per: byte packedXZ + short y + varint typeId + optional compound tag ]
//
// Each LevelChunkSection:
//   [short nonEmptyBlockCount][short fluidCount][states PalettedContainer][biomes PalettedContainer]
//
// After the chunk buffer + block entities comes ClientboundLightUpdatePacketData:
//   [BitSet skyYMask][BitSet blockYMask][BitSet emptySkyYMask][BitSet emptyBlockYMask]
//   [VarInt count + per: VarInt byteLen + bytes(2048)] skyUpdates
//   [VarInt count + per: VarInt byteLen + bytes(2048)] blockUpdates
// BitSet wire = VarInt byteLen + bytes; bit i set = bytes[i>>3] & (1<<(i&7)).
// Light section index i <-> world section Y = MinSectionY/16 + i (same index as Sections[]).
// DataLayer nibble: index = (y<<8)|(z<<4)|x; value = data[index>>1] >> (4*(index&1)) & 15.
//
// PalettedContainer (FriendlyByteBuf.readNbt-style, see PalettedContainer.Data.write):
//   [byte storageBits][palette][fixed-size long array, no length prefix]
//   palette: storageBits==0 -> SingleValue (1 varint, no storage)
//            storageBits>8  -> Global (no palette data; storage value == registry id)
//            else           -> Linear/HashMap ([varint size][size varints])
//   Block-states strategy quantizes storageBits 1..4 -> 4; biomes use storageBits == newBits.
//   Index within a 16^3 section = (y<<8)|(z<<4)|x ; valuesPerLong = 64/storageBits.
// ---------------------------------------------------------------------------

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

	// Write a block-state id into the section (for block-update packets + run-25 local fill).
	// Handles single->linear promotion, global (direct id), and linear/hashmap palette
	// lookup/insertion. NonEmptyCount is kept in sync: the mesher skips sections with
	// NonEmptyCount==0 (MCChunkMesher.cpp:234), and the run-24 chunk packet delivered every
	// section as single-value AIR with NonEmptyCount=0 — without the sync the locally filled
	// sections would be culled and mesh to 0 verts.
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
					// Palette full: re-encode the section with direct 16-bit state ids (PalettedContainer.onResize goes to more bits).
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
	// Three states per light section, mirroring the server packet (ClientboundLightUpdatePacketData
	// .java:55-73 prepareSectionData + ClientPacketListener.java:2380-2390 readSectionList):
	//   bHasData=true            -> mask bit set: DataLayer with real nibbles
	//   bPresent, !bHasData      -> emptySkyYMask bit set: empty DataLayer (section exists, all light 0)
	//   both false               -> section absent from storage (getDataLayer == null)
	bool bPresent = false;

	void Compact() { if (!bHasData || Data.Num() != 2048) return; const uint8 A = Data[0]; if ((A & 15) != A >> 4 || FMemory::Memcmp(&Data[0], &Data[1], 2047)) return; Flat = A & 15; Data.Empty(); }
	void Open() { if (Data.Num() >= 2048) return; const uint8 V = bHasData ? (uint8)(Flat * 17) : 0; Data.SetNumUninitialized(2048); FMemory::Memset(Data.GetData(), V, 2048); bHasData = bPresent = true; } // before single values are written

	uint8 GetNibble(int32 X, int32 Y, int32 Z) const
	{
		if (!bHasData) return 0; if (!Data.Num()) return Flat;
		const int32 Index = (Y << 8) | (Z << 4) | X;
		// Bounds-safe: a desynced light parse can yield short arrays (observed 110 bytes instead
		// of DataLayer.SIZE=2048, DataLayer.java:11). Negative Index (raw world X/Z passed where
		// chunk-local is expected) also slips past the upper guard — check both. Return 0 instead
		// of crashing.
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

	// Heightmap storage by Heightmap.Type id (Heightmap.java:148-159). The packet sends only the
	// sendToClient types (ClientboundLevelChunkPacketData.java:46-49): WORLD_SURFACE(1),
	// MOTION_BLOCKING(4), MOTION_BLOCKING_NO_LEAVES(5). Empty array = the packet carried no map
	// of that type. Same packed format as before: SimpleBitStorage(longs), heightBits =
	// ceillog2(chunk.getHeight()+1) = 9 overworld (384 -> 511 mask), 256 entries (x + z*16,
	// Heightmap.java getIndex), 7 values per long (64/9), 37 longs. Stored value = absY -
	// chunk.getMinY() (Heightmap.setHeight).
	TArray<uint64> HeightmapsByType[6];

	// Heightmap.isOpaque predicate per type id for a state id (Heightmap.java:26-27, :149-158):
	// 0/1 = NOT_AIR (state 0 = air, MCConnection.h:201); 4 = tag BLOCKS_MOTION_IN_HEIGHTMAP member
	// || fluid non-empty (baked GMCWeaMotionOpaque, MCWea.generated.h:4-10); 5 = the no-leaves tag
	// || fluid: the baked table is tag + fluids, so drop leaves states unless they carry a fluid
	// (waterlogged leaves stay); 2/3 = MATERIAL_MOTION_BLOCKING (tag only: drop pure-fluid states,
	// keep leaves since they are tag members even waterlogged).
	bool HeightmapOpaqueIs(int32 TypeId, uint32 St) const
	{
		if (TypeId == 0 || TypeId == 1) return !MCChunk_IsAir(St);
		const bool bFluid = FMCPhysicsData::Get().State(St).Fluid != 0; // every water/lava state is non-empty in 26.4
		if (TypeId == 2 || TypeId == 3) return MCWeaMotionOpaqueIs(St) && (!bFluid || MCChunkStateIsLeaves(St));
		if (TypeId == 5) return MCWeaMotionOpaqueIs(St) && (!MCChunkStateIsLeaves(St) || bFluid);
		return MCWeaMotionOpaqueIs(St);
	}

	// Heightmap.getFirstAvailable(x, z) for a type: decoded packed value + minY. When the packet
	// carried no map of the type, Java primes it from the chunk blocks on first read
	// (ChunkAccess.getHeightmap:181-193, Heightmap.primeHeightmaps:44-83): first opaque from the
	// top, else 0 -> firstAvailable = minY.
	// Bits of one height: ceillog2(chunk.getHeight() + 1) (Heightmap.java), 9 for the 256 and 384 blocks of the three
	// worlds; a data pack's dimension may be 16 to 4064 blocks high: 5 to 12 bits.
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

	// Heightmap.getFirstAvailable for MOTION_BLOCKING (type id 4, Heightmap.java:153). Returns -1
	// when the packet had no MOTION_BLOCKING map (caller falls back to the section scan). Rain's
	// hot path (MCWeather.cpp) — kept byte-identical to the old MOTION_BLOCKING-only decoder.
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

	// Heightmap.update(localX, localY, localZ, state) port (m264 Heightmap.java:85-112) for every
	// map the chunk holds, each with its own type predicate. bOpaque = the MOTION_BLOCKING
	// predicate of the changed state (MCWorldManager.cpp:353 passes MCWeaMotionOpaqueIs(StateId));
	// the caller wrote the new state before this call (MCWorldManager.cpp:350). Returns true when
	// any map changed.
	bool UpdateMotionHeightmap(int32 BX, int32 BY, int32 BZ, bool bOpaque)
	{
		const int32 MinY = MinSectionY * 16;
		const uint32 St = GetBlockStateId(BX, BY, BZ);
		bool bChanged = false;
		for (int32 T = 0; T < 6; ++T)
		{
			if (!HasHeightmap(T)) continue; // Java chunks update only the maps they hold
			const int32 First = GetHeightmap(T, BX, BZ);
			if (BY <= First - 2) continue; // Heightmap.java:87-89
			const bool bThisOpaque = (T == 4) ? bOpaque : HeightmapOpaqueIs(T, St);
			if (bThisOpaque)
			{
				if (BY >= First) { SetHeightmap(T, BX, BZ, BY + 1); bChanged = true; } // :91-95
			}
			else if (First - 1 == BY) // :96-108
			{
				bool bSet = false;
				for (int32 Y = BY - 1; Y >= MinY; --Y)
				{
					if (HeightmapOpaqueIs(T, GetBlockStateId(BX, Y, BZ))) { SetHeightmap(T, BX, BZ, Y + 1); bSet = true; break; }
				}
				if (!bSet) SetHeightmap(T, BX, BZ, MinY); // :107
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
		UpdateMotionHeightmap(BX, BY, BZ, MCWeaMotionOpaqueIs(StateId)); // LevelChunk.setBlockState: the height maps follow in every copy of the chunk (F3 and the tools read the connection's one)
	}

	// Light sections are PADDED by one section on each side relative to chunk sections:
	// getMinLightSection() = levelHeightAccessor.getMinSectionY() - 1 and
	// getLightSectionCount() = getSectionsCount() + 2 (LevelLightEngine.java:157-163,
	// LIGHT_SECTION_PADDING=1 at LevelLightEngine.java:13). ClientboundLightUpdatePacketData
	// sets mask bit `sectionIndex` where the world section is getMinLightSection()+sectionIndex
	// (ClientboundLightUpdatePacketData.java:44-52,63-71). So light array index for world Y:
	//   L = (BY >> 4) - (MinSectionY - 1) = (BY >> 4) - MinSectionY + 1
	// Port of SkyLightSectionStorage.getLightValue(blockNode, false)
	// (m264 SkyLightSectionStorage.java:24-52) for one chunk column:
	//  - topSection = highest section with a layer (data OR empty) + 1; if the column has no
	//    layer at all, topSection == currentLowestY sentinel -> else branch -> 15.
	//  - sectionY < topSection: if this section has no layer, BlockPos.getFlatIndex clears the
	//    section-relative Y (BlockPos.java:110-112, `neighborBlockNode & -16L`) and the walk-up
	//    loop (++sectionY, stop at topSection -> 15) finds the first section WITH a layer and
	//    reads its BOTTOM ROW y=0 at the same x/z.
	//  - sectionY >= topSection (at/above the top data section) -> 15.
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

	// Diagnostic (run 3): hexdump the heightmap region start and the bytes around the
	// chunk-buffer length varint — the BufLen read is desynced on every chunk, so the
	// heightmap consumption must be wrong somewhere.
	auto DumpHex = [&R](int32 From, int32 Count)
	{
		FString Hex;
		for (int32 i = FMath::Max(0, From); i < FMath::Min(From + Count, R.RawSize()); ++i)
			Hex += FString::Printf(TEXT("%02X "), R.RawPtr()[i]);
		return Hex;
	};
	const int32 HmPos = R.Tell();

	// Heightmaps: keep every type that arrives by id (ClientboundLevelChunkPacketData.java:46-49
	// sends the sendToClient types 1, 4, 5); same packed format, 37 longs each.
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
		// OPTIONAL_COMPOUND_TAG = FriendlyByteBuf.readNbt -> NbtIo.readAnyTag
		// (NbtIo.java:145-148): the presence marker IS the tag type byte (0 = absent);
		// there is no separate bool field. Reading one first desynced every tagged BE
		// (chunk (-33,15): marker 0x0A consumed as bool, real type re-read, first
		// compound entry 0x00 seen as TAG_End => empty tag, light stream left mid-NBT).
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
		// LITTLE-endian BitSet.toByteArray() layout: bit n lives in bytes[n>>3] & (1<<(n&7)).
		// Proof: ByteBufCodecs.BIT_SET encode = FriendlyByteBuf.writeByteArray(value.toByteArray())
		// (ByteBufCodecs.java:179-187); java.util.BitSet.toByteArray is little-endian (LSB of
		// byte 0 = bit 0). 54/54 LIGHTDBG masks in the logs decode validly this way (e.g. sky
		// mask 00 1E = sections 9..12 set, empty FF 01 = sections 0..8 empty).
		const int32 ByteIdx = Bit >> 3;
		return ByteIdx < B.Num() && (B[ByteIdx] & (1 << (Bit & 7))) != 0;
	};
	const TArray<uint8> SkyMask = ReadBitSetBytes();
	const TArray<uint8> BlockMask = ReadBitSetBytes();
	const TArray<uint8> EmptySkyMask = ReadBitSetBytes();
	const TArray<uint8> EmptyBlockMask = ReadBitSetBytes();

	// Light sections are padded by one on each side vs chunk sections: the light engine's
	// section count is getSectionsCount()+2 and its min light section is minSectionY-1
	// (LevelLightEngine.java:157-163). Mask/empty bits and update order use that padded index.
	auto ReadLayers = [&R, BitSetGet, &Chunk](const TCHAR* LayerName, int32 MaxSections, const TArray<uint8>& Mask, const TArray<uint8>& EmptyMask)
	{
		TArray<FMCSectionLight> Out;
		Out.SetNum(MaxSections);
		const int32 Count = R.ReadVarInt();
		// P2-gate desync diagnostics: mask framing + update lengths must be VarInt(2048)+2048 bytes
		// (ClientboundLightUpdatePacketData.java:21 DATA_LAYER_STREAM_CODEC = byteArray(2048);
		//  FriendlyByteBuf.writeByteArray:192-195 = VarInt len + bytes).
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