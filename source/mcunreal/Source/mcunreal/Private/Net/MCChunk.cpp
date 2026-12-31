#include "MCChunk.h"
#include "MCMem.h"
#include "Public/Generated/MCBlockModels.generated.h"
#include "Player/MCPhysics.h"
#include "World/MCBlockRegistry.h"
#include "World/MCSpecialBlocks.h"

bool MCChunk_IsAir(uint32 StateId)
{
	if (StateId == 0) return true;
	static uint32 Cave = 0, Void = 0; // one state each
	if (!Void) for (uint32 I = 1; I < 40000 && !(Cave && Void); ++I) if (const FMCBlockState* S = GMCBlockRegistry.GetState(I)) { if (S->Name == TEXT("cave_air")) Cave = I; else if (S->Name == TEXT("void_air")) Void = I; }
	return StateId == Cave || StateId == Void;
}

// ---- cells ----

#define MC_64(M) M(0), M(1), M(2), M(3), M(4), M(5), M(6), M(7), M(8), M(9), M(10), M(11), M(12), M(13), M(14), M(15), M(16), M(17), M(18), M(19), M(20), M(21), M(22), M(23), M(24), M(25), M(26), M(27), M(28), M(29), M(30), M(31), \
	M(32), M(33), M(34), M(35), M(36), M(37), M(38), M(39), M(40), M(41), M(42), M(43), M(44), M(45), M(46), M(47), M(48), M(49), M(50), M(51), M(52), M(53), M(54), M(55), M(56), M(57), M(58), M(59), M(60), M(61), M(62), M(63)
#define MC_PER(B) (uint8)(B ? 64 / (B + !B) : 0)
#define MC_INVERSE(B) (uint32)(B ? (1u << 24) / (64 / (B + !B)) + 1 : 0)
const uint8 FMCSection::PerWord[64] = { MC_64(MC_PER) };
const uint32 FMCSection::Inverse[64] = { MC_64(MC_INVERSE) };
#undef MC_PER
#undef MC_INVERSE
#undef MC_64

uint32 FMCSection::Entry(uint32 StateId)
{
	if (bGlobal) return StateId;
	if (const int32 Known = Palette.Find(StateId); Known != INDEX_NONE) return (uint32)Known;
	if (Palette.Num() < 1 << StorageBits) return (uint32)Palette.Add(StateId);
	TArray<uint64> Wide; Wide.SetNumZeroed(Cells / 4); // the palette is full: from now on every cell holds the number itself, in 16 bits
	for (int32 C = 0; C < Cells; ++C) Wide[C >> 2] |= (uint64)(At(C) & 0xFFFF) << (C & 3) * 16;
	Storage = MoveTemp(Wide); Palette.Empty(); StorageBits = 16; bGlobal = true; return StateId;
}

void FMCSection::SetStateId(int32 X, int32 Y, int32 Z, uint32 StateId)
{
	const int32 Cell = Y << 8 | Z << 4 | X; const uint32 Was = At(Cell); if (Was == StateId) return;
	if (bSingle) { bSingle = false; StorageBits = 4; Palette = { Was }; Storage.SetNumZeroed(WordsFor(4)); NonEmptyCount = Was ? Cells : 0; }
	if (!StorageBits) return;
	Put(Cell, Entry(StateId)); // Entry may give the storage another shape, so it runs first
	NonEmptyCount = (uint16)FMath::Clamp(NonEmptyCount + (StateId != 0) - (Was != 0), 0, Cells);
}

// ---- light ----

static bool AllSame(const uint8* D) { return (D[0] & 15) == D[0] >> 4 && !FMemory::Memcmp(D, D + 1, 2047); }

void FMCSectionLight::Take(const uint8* From, int32 Count)
{
	bPresent = true; bHasData = Count > 0; if (Count == 2048 && AllSame(From)) { Flat = From[0] & 15; Data.Empty(); return; }
	Data = TArray<uint8>(From, Count);
}
void FMCSectionLight::Compact() { if (bHasData && Data.Num() == 2048 && AllSame(Data.GetData())) { Flat = Data[0] & 15; Data.Empty(); } }
void FMCSectionLight::Open() { if (Data.Num() >= 2048) return; const uint8 V = bHasData ? Flat * 17 : 0; Data.Reset(2048); Data.SetNumUninitialized(2048); FMemory::Memset(Data.GetData(), V, 2048); bHasData = bPresent = true; }

uint8 FMCChunk::SkyFromAbove(int32 S, int32 BX, int32 BZ) const
{
	while (++S < SkyLight.Num()) if (const FMCSectionLight& L = SkyLight[S]; L.bHasData || L.bPresent) return L.GetNibble(BX, 0, BZ);
	return 15; // nothing above: open sky
}

// ---- heights ----

// Which blocks a height stops at. 0 and 1: anything but air. 2 and 3, the sea floor: what stops a body, water does not count. 4: what stops a body, and water. 5: like 4 without leaves.
static bool Counts(int32 Kind, uint32 State)
{
	if (Kind < 2) return !MCChunk_IsAir(State);
	if (!MCWeaMotionOpaqueIs(State)) return false; if (Kind == 4) return true;
	const bool bLeaves = State < UE_ARRAY_COUNT(GMCBlockModels::GCBStateSkip) && GMCBlockModels::GCBStateSkip[State] & 64, bWet = FMCPhysicsData::Get().State(State).Fluid != 0;
	return Kind == 5 ? bWet || !bLeaves : bLeaves || !bWet;
}

FMCChunk::FHeightPlace FMCChunk::HeightPlace(int32 BX, int32 BZ) const { const int32 Bits = HeightBits(), Per = 64 / Bits, N = BZ * 16 + BX; return { N / Per, N % Per * Bits, (1ull << Bits) - 1 }; }

int32 FMCChunk::Highest(int32 Kind, int32 BX, int32 From, int32 BZ) const
{
	int32 Y = From; const int32 Low = BottomY();
	while (Y > Low)
	{
		const FMCSection& S = Sections[((Y - 1) >> 4) - MinSectionY];
		if (S.bSingle && !Counts(Kind, S.SingleStateId)) { Y = (Y - 1) & ~15; continue; } // the whole section is the same and does not count
		if (Counts(Kind, S.GetStateId(BX, (Y - 1) & 15, BZ))) return Y;
		--Y;
	}
	return Low;
}

int32 FMCChunk::GetHeightmap(int32 Kind, int32 BX, int32 BZ) const
{
	if (!HasHeightmap(Kind)) return Highest(Kind, BX, BottomY() + Sections.Num() * 16, BZ);
	const FHeightPlace P = HeightPlace(BX, BZ); return BottomY() + (int32)(HeightmapsByType[Kind][P.Word] >> P.Shift & P.Mask);
}

bool FMCChunk::UpdateMotionHeightmap(int32 BX, int32 BY, int32 BZ, bool bStops)
{
	if (!Sections.Num()) return false;
	const FHeightPlace P = HeightPlace(BX, BZ); const uint32 State = GetBlockStateId(BX, BY, BZ); bool bAny = false;
	for (int32 Kind = 0; Kind < 6; ++Kind)
	{
		if (!HasHeightmap(Kind)) continue;
		uint64& W = HeightmapsByType[Kind][P.Word]; const int32 Now = BottomY() + (int32)(W >> P.Shift & P.Mask); if (BY < Now - 1) continue; // below the top nothing changes
		const int32 Then = (Kind == 4 ? bStops : Counts(Kind, State)) ? FMath::Max(Now, BY + 1) : BY == Now - 1 ? Highest(Kind, BX, BY, BZ) : Now;
		if (Then != Now) { W = (W & ~(P.Mask << P.Shift)) | (uint64)(Then - BottomY()) << P.Shift; bAny = true; }
	}
	return bAny;
}

void FMCChunk::SetBlockStateId(int32 BX, int32 BY, int32 BZ, uint32 StateId)
{
	const int32 S = (BY >> 4) - MinSectionY; if (!Sections.IsValidIndex(S)) return;
	Sections[S].SetStateId(BX, BY & 15, BZ, StateId); UpdateMotionHeightmap(BX, BY, BZ, MCWeaMotionOpaqueIs(StateId));
}

// ---- off the wire ----

FMCSection MCChunk_ReadSection(FMCReader& R, bool bBiomes)
{
	FMCSection S; int32 Bits = R.ReadUByte();
	if (Bits == 0) { S.bSingle = true; S.SingleStateId = (uint32)R.ReadVarInt(); return S; }
	S.bGlobal = Bits > (bBiomes ? 3 : 8); if (!bBiomes) Bits = FMath::Max(Bits, 4); // the server never packs blocks tighter than four bits
	if (Bits > 32) { UE_LOG(LogMCUnreal, Warning, TEXT("CHUNK: cells of %d bits, the packet is not what it should be"), Bits); Bits = 16; }
	S.StorageBits = (uint8)Bits;
	if (!S.bGlobal) { const int32 N = R.ReadCount(); S.Palette.Reserve(N); for (int32 I = 0; I < N; ++I) S.Palette.Add((uint32)R.ReadVarInt()); }
	const int32 Words = FMCSection::WordsFor(Bits); S.Storage.Reserve(Words); S.Storage.SetNumUninitialized(Words); R.ReadLongs(S.Storage.GetData(), Words);
	return S;
}

void MCChunk_ReadLight(FMCReader& R, int32 Sections, TArray<FMCSectionLight>& Sky, TArray<FMCSectionLight>& Block)
{
	FMCReader Bits[4] = { R, R, R, R }; for (FMCReader& B : Bits) B = R.Part(R.ReadVarInt()); // which sections come with sky light, with block light, and which are dark
	const auto On = [](const FMCReader& B, int32 I) { return I >> 3 < B.RawSize() && B.RawPtr()[I >> 3] >> (I & 7) & 1; };
	for (int32 Kind = 0; Kind < 2; ++Kind)
	{
		TArray<FMCSectionLight>& To = Kind ? Block : Sky; To.Reset(); To.SetNum(Sections + 2); int32 Left = R.ReadVarInt();
		for (int32 I = 0; I < To.Num(); ++I)
		{
			if (Left > 0 && On(Bits[Kind], I)) { --Left; const FMCReader P = R.Part(R.ReadVarInt()); To[I].Take(P.RawPtr(), P.RawSize()); }
			if (On(Bits[Kind + 2], I)) { To[I] = FMCSectionLight(); To[I].bPresent = true; }
		}
		for (; Left > 0 && !R.Eof(); --Left) R.Skip(R.ReadVarInt()); // for sections that this world does not have
	}
}

FMCChunk MCChunk_Read(FMCReader& R, int32 MinSectionY)
{ MC_MEM("Chunks");
	FMCChunk C; C.ChunkX = R.ReadInt(); C.ChunkZ = R.ReadInt(); C.MinSectionY = MinSectionY;
	for (int32 N = R.ReadCount(); N > 0; --N)
	{
		const int32 Kind = R.ReadVarInt(), Words = R.ReadCount(8);
		if (Kind >= 0 && Kind < 6 && Words <= 64) { C.HeightmapsByType[Kind].SetNumUninitialized(Words); R.ReadLongs(C.HeightmapsByType[Kind].GetData(), Words); } else R.Skip(Words * 8);
	}
	FMCReader In = R.Part(R.ReadVarInt()); C.Sections.Reserve(24); C.Biomes.Reserve(24);
	while (!In.Eof())
	{
		const uint16 Blocks = In.ReadUShort(), Fluids = In.ReadUShort();
		if (Blocks > FMCSection::Cells || Fluids > FMCSection::Cells) { UE_LOG(LogMCUnreal, Warning, TEXT("CHUNK (%d,%d): section %d says %u blocks and %u fluids, %d bytes left out"), C.ChunkX, C.ChunkZ, C.Sections.Num(), Blocks, Fluids, In.Remaining()); break; }
		FMCSection& S = C.Sections.Add_GetRef(MCChunk_ReadSection(In, false)); S.NonEmptyCount = Blocks; S.FluidCount = Fluids;
		C.Biomes.Add(MCChunk_ReadSection(In, true));
	}
	for (int32 N = R.ReadCount(); N > 0; --N)
	{
		const uint8 Side = R.ReadUByte(); const int32 Y = R.ReadShort(); R.ReadVarInt(); FNbtTag Data; FMCNbt_ReadTag(R, Data);
		MCSpecial::SetData(C.ChunkX * 16 + (Side >> 4), Y, C.ChunkZ * 16 + (Side & 15), MoveTemp(Data));
	}
	MCChunk_ReadLight(R, C.Sections.Num(), C.SkyLight, C.BlockLight);
	return C;
}
