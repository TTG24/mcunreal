// ItemStack.CODEC (ItemStack.java:112-121) from the data of a block entity: what the drawing of the stack needs (shelves, campfires, vaults, suspicious sand).
#pragma once

#include "CoreMinimal.h"

struct FNbtTag;
struct FMCEquipItem;

bool MCNbtItem_Read(const FNbtTag& Stack, FMCEquipItem& Out); // false = no item, or one that is not known
