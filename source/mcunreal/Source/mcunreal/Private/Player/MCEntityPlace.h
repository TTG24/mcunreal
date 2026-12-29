// Items that put an entity into the world when a block is clicked: armour stands, item frames, paintings, minecarts, fireworks; and the debug stick. What the client itself answers (useOn of the item classes):
// a success swings the arm at once, a failure stops the click. The entity, its sound and the final stack come from the server.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
struct FMCBlockHit;

enum class EMCEntityPlace : uint8 { Pass, Success, SuccessShrink, Stop }; // Stop: FAIL or CONSUME, no swing and the other hand is not asked
EMCEntityPlace MCEntityPlace_UseOn(const UMCConnection& C, const FString& Item, const FMCBlockHit& Hit); // Item without "minecraft:"
