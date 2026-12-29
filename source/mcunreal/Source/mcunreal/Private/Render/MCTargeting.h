// The lines around the block that the player looks at.
#pragma once

#include "CoreMinimal.h"

class UWorld;

// BX/BY/BZ = MC block coords of the targeted block (feet-corner integer coords).
void MCDrawBlockOutline(UWorld* World, int32 BX, int32 BY, int32 BZ, uint32 State);
void MCClearBlockOutline(UWorld* World);