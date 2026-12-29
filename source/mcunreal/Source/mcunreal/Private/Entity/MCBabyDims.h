// MCBabyDims.h: how large creatures and things are right now: young ones, those that crouch, sit or dig, and those of a size that the server gives.
#pragma once
#include "CoreMinimal.h"

struct FMCEntityRecord;
struct FMCBabyDims { float Width = 0, Height = 0, EyeHeight = 0; TArray<FVector> Passenger; bool bHasVehicle = false; FVector Vehicle = FVector::ZeroVector; bool bHasNameTag = false; float NameTagY = 0; }; // a young one that is not just half as large. Passenger: where riders sit; Vehicle: where it is held when it rides itself

const FMCBabyDims* MCBabyDims_Find(const FString& Type); float MCBabyDims_AgeScale(const FString& Type); // by the type without "minecraft:"; null: it is AgeScale times as large as a grown one
bool MCEntity_IsBaby(const FMCEntityRecord& R, const FString& Type);
FVector2f MCEntity_Box(const FMCEntityRecord& R); FVector2f MCEntity_Box(const FMCEntityRecord& R, const FString& ShortType); // width, height
bool MCEntity_WorldBox(const FMCEntityRecord& R, FVector& Lo, FVector& Hi);                                               // shulkers, item frames, paintings: a box that does not stand in the middle of its place. False for all others
bool MCEntity_IsPickable(const FMCEntityRecord& R, const FString& Type); float MCEntity_PickRadius(const FString& Type);  // can one aim at it; how much larger it is for that
