// What single kinds of creatures wear or carry besides their body: glowing eyes, a block in the arms, a flower, a fish in the mouth, beams.
// Armour and items in the hands of two-legged ones: MCHumanoidGear.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCVisualCtx.h"
#include "World/MCBlockEmit.h"
#include "World/MCItemModels.h"

void MCGear_MobLayers(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out); // C.Body is posed already
