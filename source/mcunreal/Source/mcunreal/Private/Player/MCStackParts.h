// MCStackParts.h: what a stack in the hand can do beyond its kind: the components that a server put on it, its cooldown, and where adventure mode lets it work.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

struct FMCStackParts
{
	FString CooldownGroup, PierceSound, EatSound; float CooldownSeconds = -1, EatSeconds = -1;       // -1: the server says nothing about it
	bool bReach = false, bPierces = false, bCursed = false, bSwaps = false, bEatSound = false, bCrumbs = true; // Cursed: cannot be taken off; Swaps: a use puts it on
	float Reach[6] = {}; int32 WornAt = -1;                                                           // Reach: near, far, both in creative mode, tolerance; WornAt: 1 feet to 4 head, 5 off hand
};
const FMCStackParts& MCStackParts_Of(const TArray<uint8>& Patch); // good until the next call
FString MCStack_Group(const FMCHudState::FSlot& S);               // the stacks that cool down together
bool MCStack_Cools(const FMCHudState::FSlot& S);
void MCStack_Cool(const FMCHudState::FSlot& S, int32 Ticks);
bool MCStack_WorksOn(const FMCHudState::FSlot& S, uint32 State, bool bToPlace); // in adventure mode; else for breaking
bool MCStack_Reaches(const FMCHudState::FSlot& Weapon, double Far, bool bCreative); // spears hit only from some way off
