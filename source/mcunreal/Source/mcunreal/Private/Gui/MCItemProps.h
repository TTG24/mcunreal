// Facts about items that the menus need: how many fit together, what is left over after crafting.
#pragma once
#include "CoreMinimal.h"

int32 MCItem_MaxStack(int32 ItemId);  // default max_stack_size component; 64 for an unknown id
int32 MCItem_Rarity(int32 ItemId);    // 0 common, 1 uncommon, 2 rare, 3 epic
int32 MCItem_Remainder(int32 ItemId); // crafting remainder (item id), -1 = none
