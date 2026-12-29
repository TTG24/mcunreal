// What the tabs of the creative inventory hold, and searching in it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"

const TArray<FMCHudState::FSlot>& MCCreative_Items(int32 Tab);
bool MCCreative_Holds(int32 Tab, const FMCHudState::FSlot& Stack); // the very same item, enchantment or potion
TArray<FMCHudState::FSlot> MCCreative_Search(const FString& Text); // "#..." searches the tags, "...:..." the names
TArray<FString> MCCreative_VisibleTags(const FString& Text);
