// What a right click on a block does on the client before the held item is asked: useItemOn and useWithoutItem of the block classes (MultiPlayerGameMode.performUseItemOn), for all of them that
// McStartUse (Player/MCActions.cpp) does not play out itself. Pass is the important answer: only then a torch goes to the fence, and one can eat, draw a bow or lift the shield while looking at it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

class UMCConnection;
struct FMCBlockHit;

enum class EMCBlockTouch : uint8 { Pass, Consume, Success, Server }; // Consume: done without a swing; Server: the server swings the arm
EMCBlockTouch MCBlockTouch(const UMCConnection& C, const FString& Block, const TMap<FString, FString>& Props, const FMCHudState::FSlot& Held, int32 Hand, const FMCBlockHit& Hit, bool bMayBuild, bool bItemPlaces); // bItemPlaces: a block item
