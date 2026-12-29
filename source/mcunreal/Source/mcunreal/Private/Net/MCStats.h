// MCStats.h: what a server counted about the player: blocks mined, ways walked, time played ...
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCStats
{
	TMap<TPair<int32, int32>, int32> Values; // list and place in it: mined, crafted, used, broken, picked up, dropped (blocks or items), killed, killed by (creatures), and the general ones below
	void Read(FMCReader& R); int32 Get(int32 List, int32 Id) const { return Values.FindRef(TPair<int32, int32>(List, Id)); }
	static const TArray<FString>& General();                          // the names of the general ones, as the server numbers them
	static FString Format(const FString& Name, int32 Value);          // "1.25 km"
};
