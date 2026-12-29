// Fixed properties of the items from Items.java (Generated/MCItemProps.generated.inl, made by tools_gen/gen_item_props.py), by item id.
#pragma once
#include "CoreMinimal.h"

int32 MCItem_MaxStack(int32 ItemId);  // default max_stack_size component; 64 for an unknown id
int32 MCItem_Rarity(int32 ItemId);    // 0 common, 1 uncommon, 2 rare, 3 epic
int32 MCItem_Remainder(int32 ItemId); // crafting remainder (item id), -1 = none
