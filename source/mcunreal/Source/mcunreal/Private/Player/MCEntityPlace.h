// MCEntityPlace.h: things that a click on a block puts into the world and that are no blocks: frames, paintings, armour stands, minecarts. The client only decides whether the arm swings; the thing itself comes from the server.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
struct FMCBlockHit;

enum class EMCEntityPlace : uint8 { Pass, Success, SuccessShrink, Stop }; // SuccessShrink: one less in the hand; Stop: it does not fit, and the other hand is not asked
EMCEntityPlace MCEntityPlace_UseOn(const UMCConnection& C, const FString& Item, const FMCBlockHit& Hit); // Item without "minecraft:"
