// Looks after the server of the own world: when it stops by itself, the player is told why.
#pragma once
#include "CoreMinimal.h"

struct FMCDisconnectScreen;
void MCOwnCrash_Watch(FMCDisconnectScreen& Page, bool bJustLost); // every frame while the page of a lost own world is open; bJustLost in the first one
