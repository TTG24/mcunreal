// How high above its feet a creature or thing has its eyes, in blocks.
#pragma once
#include "CoreMinimal.h"

struct FMCEntityRecord;

float MCEntity_TypeEyeHeight(const FString& TypeName);   // grown, standing, of normal size; with or without "minecraft:"
float MCEntity_EyeHeight(const FMCEntityRecord& E);      // as it is right now: its pose, age and size
