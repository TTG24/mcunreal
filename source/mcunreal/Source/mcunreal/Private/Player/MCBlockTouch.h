// What happens when a block is clicked with an empty hand or an item: opens, turns, takes, or nothing.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

class UMCConnection;
struct FMCBlockHit;

enum class EMCBlockTouch : uint8 { Pass, Consume, Success, Server }; // Consume: done without a swing; Server: the server swings the arm
EMCBlockTouch MCBlockTouch(const UMCConnection& C, const FString& Block, const TMap<FString, FString>& Props, const FMCHudState::FSlot& Held, int32 Hand, const FMCBlockHit& Hit, bool bMayBuild, bool bItemPlaces); // bItemPlaces: a block item
