// MCLightEngine.h: works out the light again where a block has changed; the light of a new column comes from the server.
//
// First everything goes dark that may have got its light through the changed places; what is lit from elsewhere stays and is remembered as a rim. Then light spreads from the rim and from the lamps, the
// brightest first, so that every place gets its final value the first time it is reached. A section is a "room": a place is the number of its room and of its cell, and a step to the side is an addition.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCChunk.h"

class FMCLightEngine
{
public:
	struct FChanged { int64 Key; int32 Section; bool bSky; };
	void BlockChanged(TMap<int64, FMCChunk>& Chunks, int32 X, int32 Y, int32 Z, uint32 Old, uint32 New, bool bSkyLight); // after the block is in the column
	bool HasWork() const { return Places.Num() > 0; }
	void Run(TMap<int64, FMCChunk>& Chunks, bool bSkyLight, TSet<int64>& OutKeys, TArray<FChanged>& OutSections);        // OutKeys: columns that look different now

private:
	enum { None = -1, Unknown = -2 }; enum EHow { Itself, Above, Open };
	struct FRoom { FMCChunk* Column; FMCSectionLight* Light; const FMCSection* Blocks; FIntVector At; int32 Beside[6]; uint8 Near = 0; bool bChanged = false; }; // Light null: no light is kept there, for the sky it looks like the lowest row above; At.Y counts from the lowest section with light; Near: which columns beside see a change
	using FPlace = uint32; static constexpr int32 CellBits = 12; static int32 CellOf(FPlace P) { return P & 4095; }

	TSet<FIntVector> Places; TMap<int64, FMCChunk>* Map = nullptr; bool bSky = false;
	TArray<FRoom> Rooms; TMap<FIntVector, int32> Known; TArray<TPair<FPlace, uint8>> Dark; TArray<FPlace> Bright[16]; TArray<TPair<FPlace, int32>> FromOpen;

	int32 RoomAt(const FIntVector& At); int32 Beside(int32 Room, int32 Way);
	uint32 BlockAt(FPlace P) const; int32 LevelAt(FPlace P) const { const FMCSectionLight& L = *Rooms[P >> CellBits].Light; const int32 C = CellOf(P); return !L.bHasData ? 0 : !L.Data.Num() ? L.Flat : L.Data.GetData()[C >> 1] >> (C & 1) * 4 & 15; } void Set(FPlace P, int32 Level);
	template<typename F> void Around(FPlace P, F Do); void Pass(TSet<int64>& OutKeys, TArray<FChanged>& OutSections); void Lose(FPlace P, int32 Had); void Shine(FPlace P, int32 Level); void Column(int32 X, int32 Z); void Darken(); void Spread();
};
