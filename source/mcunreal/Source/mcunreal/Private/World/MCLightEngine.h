// Light of sky and blocks where the server has not told it yet.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCChunk.h"

class FMCLightEngine
{
public:
	struct FChanged { int64 Key; int32 Section; bool bSky; };

	void BlockChanged(TMap<int64, FMCChunk>& Chunks, int32 X, int32 Y, int32 Z, uint32 Old, uint32 New, bool bSkyLight);
	// The chunk was replaced or dropped: its sky light source heights are no longer valid.
	void ChunkReplaced(int64 Key) { Sources.Remove(Key); }
	bool HasWork() const { return ToCheck.Num() > 0; }
	void Run(TMap<int64, FMCChunk>& Chunks, bool bSkyLight, TSet<int64>& OutKeys, TArray<FChanged>& OutSections);

private:
	struct FNode { int32 X, Y, Z; uint16 Data; };
	TSet<FIntVector> ToCheck;                 // blockNodesToCheck
	TMap<int64, TArray<int32>> Sources;       // ChunkSkyLightSources: lowest y with full sky light, MIN_int32 = open below the world
	TArray<FNode> Up, Down;                   // increaseQueue, decreaseQueue (FIFO)

	// State of one Run
	TMap<int64, FMCChunk>* Map = nullptr; bool bSky = false;
	TSet<int64>* Keys = nullptr; TSet<FIntVector> Written;
	int64 LastKey = MIN_int64; FMCChunk* LastChunk = nullptr; int64 LastDirty = MIN_int64;

	FMCChunk* Chunk(int32 CX, int32 CZ);
	FMCSectionLight* Layer(int32 X, int32 Y, int32 Z, int32* OutIndex = nullptr); // null: no light stored for that section
	bool Storing(int32 X, int32 Y, int32 Z) { return Layer(X, Y, Z) != nullptr; }
	int32 Level(int32 X, int32 Y, int32 Z);
	void SetLevel(int32 X, int32 Y, int32 Z, int32 Value);
	uint32 State(int32 X, int32 Y, int32 Z, bool& bOutside);
	const TArray<int32>* SourcesOf(int32 CX, int32 CZ);
	int32 LowestSource(int32 X, int32 Z, int32 Default);
	void CheckSky(int32 X, int32 Y, int32 Z);
	void CheckBlockLight(int32 X, int32 Y, int32 Z);
	void Increase(const FNode& N);
	void Decrease(const FNode& N);
	int32 EmptySectionsBelow(int32 X, int32 Y, int32 Z);
	void FromEmptySections(int32 X, int32 Y, int32 Z, int32 Dir, int32 ToLevel, bool bIncrease, int32 Below);
	void Propagate();
};
