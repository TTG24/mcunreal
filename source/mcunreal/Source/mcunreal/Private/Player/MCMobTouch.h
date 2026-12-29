// MCMobTouch.h: what a right click on an entity does at once, before the server answers. Anything but Pass also keeps the held item from being used (eating the carrot meant for the pig).
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

class UMCConnection;
struct FMCEntityRecord;

enum class EMCTouch : uint8 { Pass, Consume, Success, Server }; // Consume: no swing; Server: the server swings the arm
struct FMCTouch { EMCTouch Result = EMCTouch::Pass; bool bTakesOne = false; const TCHAR* Sound = nullptr; int32 Source = 0; }; // bTakesOne: the client takes one off the stack itself; Sound: one that only this client hears from itself, at the player (0) or at the mob (1: players, 2: the mob's own source)
FMCTouch MCMobTouch(const UMCConnection& C, const FMCEntityRecord& E, const FMCHudState::FSlot& Held, int32 Hand, bool bSneak);
