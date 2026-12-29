// Where riders sit on animals, in boats and carts, and where a name floats.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"

FVector MCRiders_Position(const FMCEntityRecord& Vehicle, const FString& VehicleType, const FMCEntityRecord& Rider, const FString& RiderType, int32 Seat);
void MCRiders_Tick(TMap<int32, FMCEntityRecord>& Entities);             // puts every rider on their seat
FVector MCRiders_NameTag(const FString& Type, const FMCEntityRecord& R); // from its feet
