// What Java's client itself answers when a mob is right-clicked: Mob.interact and the mobInteract of the classes that MCInteractEntityResult (Player/MCActions.cpp) does not know.
// A success swings the arm at once; anything but Pass keeps the held item from being used as well (eating the carrot meant for the pig).
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

class UMCConnection;
struct FMCEntityRecord;

enum class EMCTouch : uint8 { Pass, Consume, Success, Server }; // Consume: no swing; Server: the server swings the arm
struct FMCTouch { EMCTouch Result = EMCTouch::Pass; bool bTakesOne = false; const TCHAR* Sound = nullptr; int32 Source = 0; }; // bTakesOne: the client takes one off the stack itself; Sound: one that only this client hears from itself, at the player (0) or at the mob (1: players, 2: the mob's own source)
FMCTouch MCMobTouch_First(const UMCConnection& C, const FMCEntityRecord& E, const FMCHudState::FSlot& Held, bool bSneak); // before the class has its say: spawn eggs, shears, leads (Mob.checkAndHandleImportantInteractions, Entity.interact)
FMCTouch MCMobTouch_Mob(const UMCConnection& C, const FMCEntityRecord& E, const FMCHudState::FSlot& Held, int32 Hand, bool bSneak); // mobInteract
FMCTouch MCMobTouch_Last(const UMCConnection& C, const FMCEntityRecord& E, const FMCHudState::FSlot& Held);                       // ItemStack.interactLivingEntity: saddles, harnesses, nautilus armour
