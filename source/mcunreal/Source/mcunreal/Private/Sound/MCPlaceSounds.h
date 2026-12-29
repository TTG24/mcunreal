// What one hears because of where one is: the music, the hum of a cave, a loop that never stops. A biome says it, else its dimension.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;
struct FMCSong { FString Sound; int32 Min = 0, Max = 0; bool bAtOnce = false; }; // Min, Max: the silence before it, in ticks; bAtOnce: another song has to stop for it
struct FMCSongs { TOptional<FMCSong> Usual, Creative, Underwater; };
struct FMCAir { struct FNow { FString Sound; double Chance = 0; }; FString Loop, Mood; int32 MoodTicks = 6000, MoodReach = 8; double MoodAway = 2; TArray<FNow> Now; }; // Mood: comes when it is dark around one for long; Now: things that happen with some chance in every tick
namespace MCPlaceSounds
{
	const FMCSongs& Songs(); const FMCAir& Air(); float Volume(); // of the place where the player is; Volume: of the music, 0 to 1
	void FromServer(const FJsonObject& Raw); // its own biomes and dimensions
}
