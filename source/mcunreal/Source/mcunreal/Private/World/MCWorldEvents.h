// Numbered events of the world: the server says "1029 here", and we make the sound and the particles that belong to it.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
const FString& MCHeldItemName();                                                 // in the main hand of the player, "" when it is empty
bool MCParticlePlayer(UMCConnection& C, const TArray<int32>& Id, FVector& Feet);

namespace MCWorldEvents
{
	void Happen(int32 Event, const FIntVector& At, int32 Data, uint32 State); // State: the block that stands there now
	void HappenEverywhere(int32 Event, const FIntVector& At);                 // heard by everybody, from the direction of the place
}
