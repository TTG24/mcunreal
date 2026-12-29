// What clicks in the creative inventory do to the stacks.
#pragma once
#include "Gui/MCCreativeScreen.h"

void MCCreative_Run(FMCCreativeScreen& S, TFunctionRef<void(int32 Slot, const FMCHudState::FSlot& Stack)> Add, TFunctionRef<void(const FMCHudState::FSlot& Stack)> Drop); // Add: a place has another stack now
int32 MCCreative_Room(int32 Inv, const FMCHudState::FSlot& Stack); int32 MCCreative_Share(int32 Type, const FMCHudState::FSlot& Of, int32 Places); bool MCCreative_MayLie(int32 Inv, const FMCHudState::FSlot& Stack); // how many fit there; how many a drag puts on each place
