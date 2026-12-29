// An item inside a tree of data: in a chest, on a shelf, in a frame.
#pragma once

#include "CoreMinimal.h"

struct FNbtTag;
struct FMCEquipItem;

bool MCNbtItem_Read(const FNbtTag& Stack, FMCEquipItem& Out); // false = no item, or one that is not known
