// What the tabs of the creative inventory hold, and searching in it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

struct FMCModTab { FString Title; FMCHudState::FSlot Icon; TArray<FMCHudState::FSlot> Items; }; const TArray<FMCModTab>& MCCreative_ModTabs(); // tabs of mods; their numbers follow those of the game (NUM_TABS + 0, 1, ...)
const TArray<FMCHudState::FSlot>& MCCreative_Items(int32 Tab);
bool MCCreative_Holds(int32 Tab, const FMCHudState::FSlot& Stack); // the very same item, enchantment or potion
TArray<FMCHudState::FSlot> MCCreative_Search(const FString& Text); // "#..." searches the tags, "...:..." the names
TArray<FString> MCCreative_VisibleTags(const FString& Text);
