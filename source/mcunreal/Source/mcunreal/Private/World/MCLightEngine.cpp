#include "World/MCLightEngine.h"
#include "Net/MCMods.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
struct FLit // what blocks do to light: how much they give, how much they take, and which part of each side they close
{
	TArray<uint8> Light; TArray<uint16> Shape; TArray<uint64> Sides; // Shape 0: closes nothing; Sides: 4 numbers of 64 bits for each of the 6 sides of a shape, a bit for each sixteenth of a block
	FLit()
	{
		TArray<uint8> B; const FString Path = MCMods_Table(TEXT("mclight.bin")); int32 At = 4; const auto Int = [&] { int32 V = 0; if (At + 4 <= B.Num()) FMemory::Memcpy(&V, &B[At], 4); At += 4; return V; }; Sides.SetNumZeroed(24);
		if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCL1", 4)) { UE_LOG(LogMCUnreal, Error, TEXT("LIGHT: cannot load %s (run tools/java/run_dump_light.sh)"), *Path); return; }
		const int32 Num = Int(); if (Num < 0 || At + Num * 3 > B.Num()) return; for (int32 I = 0; I < Num; ++I, At += 3) { Light.Add(B[At]); Shape.Add((uint16)(B[At + 1] | B[At + 2] << 8)); }
		const int32 Shapes = Int(); if (Shapes < 1 || At + Shapes * 192 > B.Num()) { Shape.Init(0, Num); return; } Sides.SetNumUninitialized(Shapes * 24); FMemory::Memcpy(Sides.GetData(), &B[At], Shapes * 192);
	}
	int32 Gives(uint32 S) const { return Light.IsValidIndex((int32)S) ? Light.GetData()[S] >> 4 : 0; }
	int32 Takes(uint32 S) const { return Light.IsValidIndex((int32)S) ? FMath::Max(Light.GetData()[S] & 15, 1) : 1; } bool Dims(uint32 S) const { return Light.IsValidIndex((int32)S) && Light.GetData()[S] & 15; }
	int32 ShapeOf(uint32 S) const { return Shape.IsValidIndex((int32)S) ? Shape.GetData()[S] : 0; }
	bool Closed(uint32 From, uint32 To, int32 Way) const // the two together leave no gap between them
	{
		const int32 A = ShapeOf(From), B = ShapeOf(To); if (!(A | B)) return false; const uint64 *P = Sides.GetData() + (A * 6 + Way) * 4, *Q = Sides.GetData() + (B * 6 + (Way ^ 1)) * 4; return ((P[0] | Q[0]) & (P[1] | Q[1]) & (P[2] | Q[2]) & (P[3] | Q[3])) == MAX_uint64;
	}
};
const FLit& Lit() { static const FLit L; return L; }

const FIntVector Steps[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; // down up north south west east; the way back is Way ^ 1
const int32 CellStep[6] = { -256, 256, -16, 16, -1, 1 }, Part[6] = { 0xF00, 0xF00, 0xF0, 0xF0, 0xF, 0xF }; // cell: y << 8 | z << 4 | x
bool Leaves(int32 Cell, int32 Way) { const int32 M = Part[Way]; return (Cell & M) == (Way & 1 ? M : 0); }                                      // a step that way ends in the next room
int32 Across(int32 Cell, int32 Way) { return Cell ^ Part[Way]; }                                                                             // and there in this cell
int64 KeyOf(int32 X, int32 Z) { return (int64)X << 32 | (uint32)Z; }
bool Keeps(const FMCSectionLight& L) { return L.bPresent || L.bHasData; }

int32 OpenFrom(const FMCChunk& C, int32 X, int32 Z) // from which height on the sun stands over this place; MIN_int32: down to the ground of the world
{
	const FLit& L = Lit(); uint32 Over = 0; for (int32 S = C.Sections.Num() - 1; S >= 0; --S)
	{
		if (!C.Sections[S].NonEmptyCount) { Over = 0; continue; } for (int32 Y = 15; Y >= 0; --Y) { const uint32 B = C.Sections[S].GetStateId(X, Y, Z); if (L.Dims(B) || L.Closed(Over, B, 0)) return (C.MinSectionY + S) * 16 + Y + 1; Over = B; }
	}
	return MIN_int32;
}
}

// ---- a block has changed ----

void FMCLightEngine::BlockChanged(TMap<int64, FMCChunk>& Chunks, int32 X, int32 Y, int32 Z, uint32 Old, uint32 New, bool bSkyLight)
{
	if (Old == New) return; if (!Old) for (int32 A = 0; A < 9; ++A) if (FMCChunk* C = Chunks.Find(KeyOf((X >> 4) + A % 3 - 1, (Z >> 4) + A / 3 - 1))) for (int32 S = (Y >> 4) - C->MinSectionY, End = S + 3; S < End; ++S) // where there are blocks, light is kept one section further each way
	{
		if (C->BlockLight.IsValidIndex(S)) C->BlockLight[S].bPresent = true; if (!bSkyLight || !C->SkyLight.IsValidIndex(S) || Keeps(C->SkyLight[S])) continue;
		FMCSectionLight& To = C->SkyLight[S]; int32 Over = S + 1; while (Over < C->SkyLight.Num() && !Keeps(C->SkyLight[Over])) ++Over; const FMCSectionLight* From = Over < C->SkyLight.Num() ? &C->SkyLight[Over] : nullptr; To.bHasData = To.bPresent = true; // as it looked until now: its lowest row from above
		if (From && From->bHasData && From->Data.Num() >= 128) { To.Data.SetNumUninitialized(2048); for (int32 Row = 0; Row < 2048; Row += 128) FMemory::Memcpy(&To.Data[Row], From->Data.GetData(), 128); } else To.Flat = !From ? 15 : From->bHasData ? From->Flat : 0;
	}
	const FLit& L = Lit(); if (L.ShapeOf(Old) || L.ShapeOf(New) || L.Gives(Old) != L.Gives(New) || L.Takes(Old) != L.Takes(New) || L.Dims(Old) != L.Dims(New)) Places.Add(FIntVector(X, Y, Z));
}

// ---- rooms ----

int32 FMCLightEngine::RoomAt(const FIntVector& At)
{
	if (const int32* I = Known.Find(At)) return *I; FMCChunk* C = Map->Find(KeyOf(At.X, At.Z)); int32 I = None; if (C) if (TArray<FMCSectionLight>& All = bSky ? C->SkyLight : C->BlockLight; All.IsValidIndex(At.Y))
	{
		I = Rooms.Num(); FRoom& R = Rooms.AddDefaulted_GetRef(); R.Column = C; R.Light = Keeps(All[At.Y]) ? &All[At.Y] : nullptr; R.Blocks = C->Sections.IsValidIndex(At.Y - 1) ? &C->Sections[At.Y - 1] : nullptr; R.At = At; for (int32& B : R.Beside) B = Unknown;
	}
	return Known.Add(At, I);
}
int32 FMCLightEngine::Beside(int32 Room, int32 Way) { const int32 Seen = Rooms[Room].Beside[Way]; if (Seen != Unknown) return Seen; const int32 I = RoomAt(Rooms[Room].At + Steps[Way]); return Rooms[Room].Beside[Way] = I; }
uint32 FMCLightEngine::BlockAt(FPlace P) const { const FMCSection* S = Rooms[P >> CellBits].Blocks; return S ? S->At(CellOf(P)) : 0; }

void FMCLightEngine::Set(FPlace P, int32 Level)
{
	FRoom& R = Rooms[P >> CellBits]; const int32 C = CellOf(P), X = C & 15, Z = C >> 4 & 15; R.Light->Open(); uint8& B = R.Light->Data.GetData()[C >> 1]; B = C & 1 ? (B & 15) | Level << 4 : (B & 240) | Level; R.bChanged = true;
	static const uint8 Sees[3][3] = { { 0b00001011, 0b00000010, 0b00010110 }, { 0b00001000, 0, 0b00010000 }, { 0b01101000, 0b01000000, 0b11010000 } }; R.Near |= Sees[Z == 0 ? 0 : Z == 15 ? 2 : 1][X == 0 ? 0 : X == 15 ? 2 : 1]; // columns in rows from the north west, without the middle
}

template<typename F> void FMCLightEngine::Around(FPlace P, F Do) // Do(place, way, how): the six places beside it. One that keeps no light looks like the nearest one above it that does (Above), or like the sky (Open)
{
	const int32 Room = P >> CellBits, Cell = CellOf(P);
	for (int32 Way = 0; Way < 6; ++Way)
	{
		if (!Leaves(Cell, Way)) { Do((FPlace)(P + CellStep[Way]), Way, Itself); continue; } const int32 To = Beside(Room, Way); if (To < 0) continue; const int32 There = Across(Cell, Way); if (Rooms[To].Light) { Do((FPlace)(To << CellBits | There), Way, Itself); continue; } if (!bSky) continue;
		if (Way) { int32 Over = Way == 1 ? To : Beside(To, 1); while (Over >= 0 && !Rooms[Over].Light) Over = Beside(Over, 1); Do(Over < 0 ? 0 : (FPlace)(Over << CellBits | (There & 255)), Way, Over < 0 ? Open : Above); continue; }
		int32 Low = To; for (; Low >= 0 && !Rooms[Low].Light; Low = Beside(Low, 0)) for (int32 Side = 2; Side < 6; ++Side) if (Leaves(Cell, Side)) if (const int32 Next = Beside(Low, Side); Next >= 0 && Rooms[Next].Light) for (int32 Y = 15; Y >= 0; --Y) Do((FPlace)(Next << CellBits | (Across(Cell, Side) & 255) | Y << 8), Side, Itself); // below it nothing is kept for a while: its light goes all the way down, and out to the sides
		if (Low >= 0) Do((FPlace)(Low << CellBits | (Cell & 255) | 0xF00), 0, Itself);
	}
}

// ---- dark, then bright ----

void FMCLightEngine::Shine(FPlace P, int32 Level) { if (LevelAt(P) >= Level) return; Set(P, Level); Bright[Level].Add(P); }
void FMCLightEngine::Lose(FPlace P, int32 Had) { if (LevelAt(P)) Set(P, 0); Dark.Emplace(P, (uint8)Had); }

void FMCLightEngine::Darken()
{
	const FLit& L = Lit(); for (int32 I = 0; I < Dark.Num(); ++I)
	{
		const FPlace P = Dark[I].Key; const int32 Had = Dark[I].Value; Around(P, [&](FPlace Q, int32 Way, EHow How)
		{
			if (How == Open) { FromOpen.Emplace(P, Way); return; } const int32 V = LevelAt(Q); if (!V) return; if (V >= Had || How == Above) { Bright[V].Add(Q); return; } // it has its light from elsewhere
			Lose(Q, V); if (bSky) return; if (const int32 Own = L.Gives(BlockAt(Q))) Shine(Q, Own);
		});
	}
	for (const auto& O : FromOpen) { const uint32 B = BlockAt(O.Key); if (!L.Closed(0, B, O.Value ^ 1)) Shine(O.Key, FMath::Max(15 - L.Takes(B), 0)); } Dark.Reset(); FromOpen.Reset();
}

void FMCLightEngine::Spread()
{
	const FLit& L = Lit(); for (int32 Level = 15; Level > 0; --Level) // a level only adds places to lower ones
	{
		TArray<FPlace>& All = Bright[Level]; for (int32 I = 0; I < All.Num() && Level > 1; ++I)
		{
			const FPlace P = All[I]; if (LevelAt(P) != Level) continue; const uint32 Me = BlockAt(P);
			Around(P, [&](FPlace Q, int32 Way, EHow How) { if (How != Itself) return; const uint32 B = BlockAt(Q); const int32 To = Level - L.Takes(B); if (To <= LevelAt(Q) || L.Closed(Me, B, Way)) return; Shine(Q, To); });
		}
		All.Reset();
	}
}

void FMCLightEngine::Column(int32 X, int32 Z) // the sun of a column whose blocks have changed: above a height all has full light, below it nothing has it from the sun itself
{
	FMCChunk* C = Map->Find(KeyOf(X >> 4, Z >> 4)); if (!C) return; const int32 Bottom = (C->MinSectionY - 1) * 16, Top = Bottom + C->SkyLight.Num() * 16, From = FMath::Max(OpenFrom(*C, X & 15, Z & 15), Bottom), Flat = (Z & 15) << 4 | (X & 15);
	const auto Walk = [&](int32 Y, int32 Step, auto Do) { while (Y >= Bottom && Y < Top) { const int32 Up = Y - Bottom, Room = RoomAt({ X >> 4, Up >> 4, Z >> 4 }); if (Room < 0) return; if (!Rooms[Room].Light) { Y = Bottom + (Step > 0 ? (Up | 15) + 1 : (Up & ~15) - 1); continue; } if (!Do((FPlace)(Room << CellBits | (Up & 15) << 8 | Flat))) return; Y += Step; } };
	Walk(FMath::Min(From, Top) - 1, -1, [this](FPlace P) { if (LevelAt(P) != 15) return false; Lose(P, 15); return true; }); Walk(From, 1, [this](FPlace P) { if (LevelAt(P) == 15) return false; Shine(P, 15); return true; });
}

void FMCLightEngine::Pass(TSet<int64>& OutKeys, TArray<FChanged>& OutSections)
{
	const FLit& L = Lit(); Rooms.Reset(); Known.Reset(); if (bSky) { TSet<FIntPoint> Done; for (const FIntVector& P : Places) { bool bWas = false; Done.Add(FIntPoint(P.X, P.Z), &bWas); if (!bWas) Column(P.X, P.Z); } }
	for (const FIntVector& At : Places)
	{
		const FMCChunk* C = Map->Find(KeyOf(At.X >> 4, At.Z >> 4)); const int32 Up = C ? At.Y - (C->MinSectionY - 1) * 16 : -1, Room = Up < 0 ? None : RoomAt({ At.X >> 4, Up >> 4, At.Z >> 4 }); if (Room < 0 || !Rooms[Room].Light) continue;
		const FPlace P = (FPlace)(Room << CellBits | (Up & 15) << 8 | (At.Z & 15) << 4 | (At.X & 15)); const int32 Own = !bSky ? L.Gives(BlockAt(P)) : At.Y >= OpenFrom(*C, At.X & 15, At.Z & 15) ? 15 : 0; Lose(P, FMath::Max(LevelAt(P), 1)); if (Own) Shine(P, Own); // Had 1: even in the dark, what is beside it may now shine in
	}
	Darken(); Spread();
	for (const FRoom& R : Rooms) if (R.bChanged) { const int64 Key = KeyOf(R.At.X, R.At.Z); OutSections.Add({ Key, R.At.Y, bSky }); OutKeys.Add(Key); for (int32 I = 0; I < 8; ++I) if (R.Near >> I & 1) { const int32 K = I + (I > 3); OutKeys.Add(KeyOf(R.At.X + K % 3 - 1, R.At.Z + K / 3 - 1)); } }
}

void FMCLightEngine::Run(TMap<int64, FMCChunk>& Chunks, bool bSkyLight, TSet<int64>& OutKeys, TArray<FChanged>& OutSections)
{
	Map = &Chunks; for (const bool bNow : { false, true }) if (!bNow || bSkyLight) { bSky = bNow; Pass(OutKeys, OutSections); } Places.Reset(); Map = nullptr; if (Rooms.Max() > 4096) { Rooms.Empty(); Known.Empty(); }
}
