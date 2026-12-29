// What sticks to a player: arrows and bee stings, parrots on the shoulders, the whirl of a riptide trident.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCVisualCtx.h"

void MCGear_BodyExtras(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out); // C.Body is posed already
