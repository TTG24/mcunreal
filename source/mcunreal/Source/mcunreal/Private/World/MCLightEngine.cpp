// Port of net/minecraft/world/level/lighting: LightEngine, BlockLightEngine, SkyLightEngine, ChunkSkyLightSources and the parts of
// LayerLightSectionStorage/SkyLightSectionStorage that decide which sections store light.
#include "World/MCLightEngine.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace MCLight
{
	// Tools/java/DumpLight.java
	struct FStates
	{
		TArray<uint8> Light; TArray<uint16> Shape; TArray<uint16> Rows; // Rows: shape * 6 faces * 16
		int32 Emission(uint32 S) const { return Light.IsValidIndex((int32)S) ? Light[S] >> 4 : 0; }
		int32 Dampening(uint32 S) const { return Light.IsValidIndex((int32)S) ? Light[S] & 15 : 0; }
		bool EmptyShape(uint32 S) const { return !Shape.IsValidIndex((int32)S) || Shape[S] == 0; } // LightEngine.isEmptyShape (:67)
		// LightEngine.shapeOccludes (:82) -> Shapes.faceShapeOccludes: both faces together cover the whole square
		bool Occludes(uint32 From, uint32 To, int32 Dir) const
		{
			const int32 A = EmptyShape(From) ? 0 : Shape[From], B = EmptyShape(To) ? 0 : Shape[To];
			if (A == 0 && B == 0) return false;
			const uint16* Ra = &Rows[(A * 6 + Dir) * 16]; const uint16* Rb = &Rows[(B * 6 + (Dir ^ 1)) * 16];
			for (int32 i = 0; i < 16; ++i) if ((uint16)(Ra[i] | Rb[i]) != 0xFFFF) return false;
			return true;
		}
		bool EdgeOccluded(uint32 Top, uint32 Bottom) const { return Dampening(Bottom) != 0 || Occludes(Top, Bottom, 0); } // ChunkSkyLightSources.java isEdgeOccluded
	};
	const FStates& Get()
	{
		static const FStates D = []
		{
			FStates F; F.Rows.SetNumZeroed(6 * 16); TArray<uint8> B; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mclight.bin");
			if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCL1", 4) != 0) { UE_LOG(LogMCUnreal, Error, TEXT("LIGHT: cannot load %s (run tools/java/run_dump_light.sh)"), *Path); return F; }
			int32 O = 4; auto Int = [&] { int32 V; FMemory::Memcpy(&V, &B[O], 4); O += 4; return V; };
			const int32 N = Int(); if (B.Num() < 12 + N * 3) return F;
			F.Light.SetNum(N); F.Shape.SetNum(N);
			for (int32 i = 0; i < N; ++i, O += 3) { F.Light[i] = B[O]; F.Shape[i] = (uint16)(B[O + 1] | B[O + 2] << 8); }
			const int32 M = Int(); if (B.Num() < O + M * 192) { F.Shape.Init(0, N); return F; }
			F.Rows.SetNum(M * 96); FMemory::Memcpy(F.Rows.GetData(), &B[O], M * 192);
			return F;
		}();
		return D;
	}

	// Direction order: down up north south west east; the opposite is Dir ^ 1
	static const int32 DX[6] = { 0, 0, 0, 0, -1, 1 }, DY[6] = { -1, 1, 0, 0, 0, 0 }, DZ[6] = { 0, 0, -1, 1, 0, 0 };

	// LightEngine.QueueEntry: bits 0-3 level, 4-9 directions, 10 from an empty shape, 11 from emission
	constexpr uint16 AllDirs = 1008, FromEmpty = 1024, FromEmission = 2048;
	uint16 DownAll(int32 Lv) { return (uint16)(AllDirs | Lv); }
	uint16 Skip(int32 Lv, int32 Dir) { return (uint16)((AllDirs & ~(1 << (Dir + 4))) | Lv); }
	uint16 Only(int32 Lv, int32 Dir) { return (uint16)((1 << (Dir + 4)) | Lv); }

	int64 Key(int32 CX, int32 CZ) { return ((int64)CX << 32) | (uint32)CZ; }
	bool Has(const FMCSectionLight& L) { return L.bPresent || L.bHasData; }
}
using namespace MCLight;

FMCChunk* FMCLightEngine::Chunk(int32 CX, int32 CZ)
{
	const int64 K = Key(CX, CZ);
	if (K != LastKey) { LastKey = K; LastChunk = Map->Find(K); } // nothing adds or removes chunks while the engine runs
	return LastChunk;
}

FMCSectionLight* FMCLightEngine::Layer(int32 X, int32 Y, int32 Z, int32* OutIndex)
{
	FMCChunk* C = Chunk(X >> 4, Z >> 4); if (!C) return nullptr;
	TArray<FMCSectionLight>& A = bSky ? C->SkyLight : C->BlockLight; const int32 I = (Y >> 4) - C->MinSectionY + 1;
	if (OutIndex) *OutIndex = I;
	return A.IsValidIndex(I) && Has(A[I]) ? &A[I] : nullptr;
}

int32 FMCLightEngine::Level(int32 X, int32 Y, int32 Z)
{
	const FMCSectionLight* L = Layer(X, Y, Z);
	return L ? L->GetNibble(X & 15, Y & 15, Z & 15) : 0;
}

void FMCLightEngine::SetLevel(int32 X, int32 Y, int32 Z, int32 Value)
{
	int32 Index = 0; FMCSectionLight* L = Layer(X, Y, Z, &Index); if (!L) return;
	L->Open();
	const int32 I = (Y & 15) << 8 | (Z & 15) << 4 | (X & 15); uint8& B = L->Data[I >> 1]; const int32 Shift = (I & 1) * 4;
	B = (uint8)((B & ~(15 << Shift)) | (Value << Shift));
	Written.Add(FIntVector(X >> 4, Index, Z >> 4));
	// SectionPos.aroundAndAtBlockPos: the sections of all blocks next to this one are drawn again (a mesh here is a whole chunk)
	const int32 Lx = X & 15, Lz = Z & 15; const int64 K = Key(X >> 4, Z >> 4);
	if (Lx > 0 && Lx < 15 && Lz > 0 && Lz < 15) { if (K != LastDirty) { Keys->Add(K); LastDirty = K; } return; }
	for (int32 Cz = (Z - 1) >> 4; Cz <= (Z + 1) >> 4; ++Cz) for (int32 Cx = (X - 1) >> 4; Cx <= (X + 1) >> 4; ++Cx) Keys->Add(Key(Cx, Cz));
}

// LightEngine.getState (:71): a chunk that is not there counts as bedrock
uint32 FMCLightEngine::State(int32 X, int32 Y, int32 Z, bool& bOutside)
{
	const FMCChunk* C = Chunk(X >> 4, Z >> 4); bOutside = C == nullptr;
	return C ? C->GetBlockStateId(X & 15, Y, Z & 15) : 0;
}

// ChunkSkyLightSources.findLowestSourceY for one column; MIN_int32 = extendSourcesBelowWorld
static int32 MCLight_LowestSourceY(const FMCChunk& C, int32 X, int32 Z)
{
	const FStates& D = Get(); uint32 Top = 0;
	for (int32 S = C.Sections.Num() - 1; S >= 0; --S)
	{
		if (C.Sections[S].NonEmptyCount == 0) { Top = 0; continue; }
		for (int32 Y = 15; Y >= 0; --Y)
		{
			const uint32 Bottom = C.Sections[S].GetStateId(X, Y, Z);
			if (D.EdgeOccluded(Top, Bottom)) return (C.MinSectionY + S) * 16 + Y + 1;
			Top = Bottom;
		}
	}
	return MIN_int32;
}

const TArray<int32>* FMCLightEngine::SourcesOf(int32 CX, int32 CZ)
{
	const int64 K = Key(CX, CZ); if (const TArray<int32>* A = Sources.Find(K)) return A;
	const FMCChunk* C = Chunk(CX, CZ); if (!C) return nullptr;
	TArray<int32> A; A.SetNumUninitialized(256);
	for (int32 Z = 0; Z < 16; ++Z) for (int32 X = 0; X < 16; ++X) A[X + Z * 16] = MCLight_LowestSourceY(*C, X, Z);
	return &Sources.Add(K, MoveTemp(A));
}

int32 FMCLightEngine::LowestSource(int32 X, int32 Z, int32 Default)
{
	const TArray<int32>* A = SourcesOf(X >> 4, Z >> 4);
	return A ? (*A)[(X & 15) + (Z & 15) * 16] : Default;
}

void FMCLightEngine::BlockChanged(TMap<int64, FMCChunk>& Chunks, int32 X, int32 Y, int32 Z, uint32 Old, uint32 New, bool bSkyLight)
{
	if (Old == New) return;
	const FStates& D = Get();
	if (Old == 0 && New != 0) // LayerLightSectionStorage.updateSectionStatus: a section with blocks and its 26 neighbours store light
	{
		for (int32 Ox = -1; Ox <= 1; ++Ox) for (int32 Oz = -1; Oz <= 1; ++Oz)
		{
			FMCChunk* C = Chunks.Find(Key((X >> 4) + Ox, (Z >> 4) + Oz)); if (!C) continue;
			for (int32 Oy = -1; Oy <= 1; ++Oy)
			{
				const int32 I = (Y >> 4) + Oy - C->MinSectionY + 1;
				if (C->BlockLight.IsValidIndex(I) && !Has(C->BlockLight[I])) C->BlockLight[I].bPresent = true;
				if (!bSkyLight || !C->SkyLight.IsValidIndex(I) || Has(C->SkyLight[I])) continue;
				// SkyLightSectionStorage.createDataLayer: the bottom row of the next layer above, or full light above all of them
				FMCSectionLight& L = C->SkyLight[I]; L.Data.SetNumUninitialized(2048); int32 A = I + 1;
				while (A < C->SkyLight.Num() && !Has(C->SkyLight[A])) ++A;
				if (A >= C->SkyLight.Num()) FMemory::Memset(L.Data.GetData(), 0xFF, 2048);
				else if (C->SkyLight[A].bHasData && !C->SkyLight[A].Data.Num()) FMemory::Memset(L.Data.GetData(), C->SkyLight[A].Flat * 17, 2048);
				else if (C->SkyLight[A].bHasData && C->SkyLight[A].Data.Num() >= 128) for (int32 r = 0; r < 16; ++r) FMemory::Memcpy(&L.Data[r * 128], C->SkyLight[A].Data.GetData(), 128);
				else FMemory::Memzero(L.Data.GetData(), 2048);
				L.bHasData = L.bPresent = true;
			}
		}
	}
	// LightEngine.hasDifferentLightProperties (:41)
	if (D.Dampening(Old) == D.Dampening(New) && D.Emission(Old) == D.Emission(New) && D.EmptyShape(Old) && D.EmptyShape(New)) return;
	if (TArray<int32>* A = Sources.Find(Key(X >> 4, Z >> 4))) if (const FMCChunk* C = Chunks.Find(Key(X >> 4, Z >> 4))) (*A)[(X & 15) + (Z & 15) * 16] = MCLight_LowestSourceY(*C, X & 15, Z & 15);
	ToCheck.Add(FIntVector(X, Y, Z));
}

// BlockLightEngine.checkNode
void FMCLightEngine::CheckBlockLight(int32 X, int32 Y, int32 Z)
{
	if (!Storing(X, Y, Z)) return;
	const FStates& D = Get(); bool bOut; const uint32 S = State(X, Y, Z, bOut); const int32 E = D.Emission(S), Old = Level(X, Y, Z);
	if (E < Old) { SetLevel(X, Y, Z, 0); Down.Add({ X, Y, Z, DownAll(Old) }); }
	else Down.Add({ X, Y, Z, DownAll(1) }); // PULL_LIGHT_IN_ENTRY
	if (E > 0) Up.Add({ X, Y, Z, (uint16)(AllDirs | FromEmission | (D.EmptyShape(S) ? FromEmpty : 0) | E) });
}

// SkyLightEngine.checkNode with updateSourcesInColumn
void FMCLightEngine::CheckSky(int32 X, int32 Y, int32 Z)
{
	const FMCChunk* C = Chunk(X >> 4, Z >> 4); if (!C) return;
	const int32 Bottom = (C->MinSectionY - 1) * 16, TopEnd = Bottom + C->SkyLight.Num() * 16; // the padded sections
	const int32 Low = LowestSource(X, Z, MAX_int32);
	const uint16 RemoveSource = Skip(15, 1), AddSource = Skip(15, 1);
	if (Low > Bottom) // removeSourcesBelow
	{
		for (int32 y = FMath::Min(Low, TopEnd) - 1; y >= Bottom; --y)
		{
			if (!Storing(X, y, Z)) { y = (y >> 4) * 16; continue; }
			if (Level(X, y, Z) != 15) break;
			SetLevel(X, y, Z, 0); Down.Add({ X, y, Z, y == Low - 1 ? DownAll(15) : RemoveSource });
		}
	}
	const int32 Near = FMath::Max(FMath::Max(LowestSource(X - 1, Z, MIN_int32), LowestSource(X + 1, Z, MIN_int32)), FMath::Max(LowestSource(X, Z - 1, MIN_int32), LowestSource(X, Z + 1, MIN_int32)));
	for (int32 y = FMath::Max(Low, Bottom); y < TopEnd; ++y) // addSourcesAbove
	{
		if (!Storing(X, y, Z)) { y |= 15; continue; }
		if (Level(X, y, Z) == 15) break;
		SetLevel(X, y, Z, 15); if (y < Near || y == Low) Up.Add({ X, y, Z, AddSource });
	}
	if (!Storing(X, Y, Z)) return;
	if (Y >= Low) { Down.Add({ X, Y, Z, RemoveSource }); Up.Add({ X, Y, Z, AddSource }); return; }
	const int32 Old = Level(X, Y, Z);
	if (Old > 0) { SetLevel(X, Y, Z, 0); Down.Add({ X, Y, Z, DownAll(Old) }); }
	else Down.Add({ X, Y, Z, DownAll(1) });
}

// SkyLightEngine.countEmptySectionsBelowIfAtBorder
int32 FMCLightEngine::EmptySectionsBelow(int32 X, int32 Y, int32 Z)
{
	const int32 Lx = X & 15, Lz = Z & 15; if (!bSky || (Y & 15) != 0 || (Lx != 0 && Lx != 15 && Lz != 0 && Lz != 15)) return 0;
	const FMCChunk* C = Chunk(X >> 4, Z >> 4); if (!C) return 0;
	const int32 BottomSection = C->MinSectionY - 1; int32 N = 0;
	while ((Y >> 4) - N - 1 >= BottomSection && !Storing(X, Y - (N + 1) * 16, Z)) ++N;
	return N;
}

// SkyLightEngine.propagateFromEmptySections: sections without light below the source let the light into the next chunk's column
void FMCLightEngine::FromEmptySections(int32 X, int32 Y, int32 Z, int32 Dir, int32 ToLevel, bool bIncrease, int32 Below)
{
	if (Below == 0) return;
	const int32 Lx = X & 15, Lz = Z & 15; // crossedSectionEdge
	if (!((Dir == 2 && Lz == 15) || (Dir == 3 && Lz == 0) || (Dir == 4 && Lx == 15) || (Dir == 5 && Lx == 0))) return;
	for (int32 S = (Y >> 4) - 1, End = S - Below + 1; S >= End; --S)
	{
		if (!Storing(X, S * 16, Z)) continue;
		for (int32 y = S * 16 + 15; y >= S * 16; --y)
			if (bIncrease) { SetLevel(X, y, Z, ToLevel); if (ToLevel > 1) Up.Add({ X, y, Z, (uint16)(Skip(ToLevel, Dir ^ 1) | FromEmpty) }); }
			else { SetLevel(X, y, Z, 0); Down.Add({ X, y, Z, Skip(ToLevel, Dir ^ 1) }); }
	}
}

// propagateIncrease of both engines
void FMCLightEngine::Increase(const FNode& N)
{
	const FStates& D = Get(); int32 From = Level(N.X, N.Y, N.Z); const int32 Target = N.Data & 15;
	if ((N.Data & FromEmission) && From < Target) { SetLevel(N.X, N.Y, N.Z, Target); From = Target; }
	if (From != Target) return;
	const int32 Below = EmptySectionsBelow(N.X, N.Y, N.Z); bool bHaveFrom = false, bOut; uint32 FromState = 0;
	for (int32 d = 0; d < 6; ++d)
	{
		if (!(N.Data & (1 << (d + 4)))) continue;
		const int32 X = N.X + DX[d], Y = N.Y + DY[d], Z = N.Z + DZ[d]; if (!Storing(X, Y, Z)) continue;
		const int32 To = Level(X, Y, Z); if (From - 1 <= To) continue;
		const uint32 S = State(X, Y, Z, bOut); const int32 New = From - FMath::Max(1, bOut ? 15 : D.Dampening(S)); if (New <= To) continue;
		if (!bHaveFrom) { bHaveFrom = true; FromState = (N.Data & FromEmpty) ? 0 : State(N.X, N.Y, N.Z, bOut); }
		if (D.Occludes(FromState, S, d)) continue;
		SetLevel(X, Y, Z, New);
		if (New > 1) Up.Add({ X, Y, Z, (uint16)(Skip(New, d ^ 1) | (D.EmptyShape(S) ? FromEmpty : 0)) });
		FromEmptySections(X, Y, Z, d, New, true, Below);
	}
}

// propagateDecrease of both engines
void FMCLightEngine::Decrease(const FNode& N)
{
	const FStates& D = Get(); const int32 Below = EmptySectionsBelow(N.X, N.Y, N.Z), OldFrom = N.Data & 15; bool bOut;
	for (int32 d = 0; d < 6; ++d)
	{
		if (!(N.Data & (1 << (d + 4)))) continue;
		const int32 X = N.X + DX[d], Y = N.Y + DY[d], Z = N.Z + DZ[d]; if (!Storing(X, Y, Z)) continue;
		const int32 To = Level(X, Y, Z); if (To == 0) continue;
		if (To > OldFrom - 1) { Up.Add({ X, Y, Z, Only(To, d ^ 1) }); continue; }
		const uint32 S = bSky ? 0 : State(X, Y, Z, bOut); const int32 E = bSky ? 0 : D.Emission(S);
		SetLevel(X, Y, Z, 0);
		if (E < To) Down.Add({ X, Y, Z, Skip(To, d ^ 1) });
		if (E > 0) Up.Add({ X, Y, Z, (uint16)(AllDirs | FromEmission | (D.EmptyShape(S) ? FromEmpty : 0) | E) });
		if (bSky) FromEmptySections(X, Y, Z, d, To, false, Below);
	}
}

void FMCLightEngine::Propagate()
{
	for (int32 i = 0; i < Down.Num(); ++i) { const FNode N = Down[i]; Decrease(N); } // all decreases first, then the increases (LightEngine.java:147-148)
	Down.Reset();
	for (int32 i = 0; i < Up.Num(); ++i) { const FNode N = Up[i]; Increase(N); }
	Up.Reset();
}

void FMCLightEngine::Run(TMap<int64, FMCChunk>& Chunks, bool bSkyLight, TSet<int64>& OutKeys, TArray<FChanged>& OutSections)
{
	Map = &Chunks; Keys = &OutKeys; LastKey = LastDirty = MIN_int64; LastChunk = nullptr;
	for (int32 Pass = 0; Pass < (bSkyLight ? 2 : 1); ++Pass) // block light, then sky light (LevelLightEngine.runLightUpdates)
	{
		bSky = Pass == 1; Written.Reset();
		for (const FIntVector& P : ToCheck) if (bSky) CheckSky(P.X, P.Y, P.Z); else CheckBlockLight(P.X, P.Y, P.Z);
		Propagate();
		for (const FIntVector& W : Written) OutSections.Add({ Key(W.X, W.Z), W.Y, bSky });
	}
	ToCheck.Reset(); Map = nullptr; Keys = nullptr; LastChunk = nullptr;
}
