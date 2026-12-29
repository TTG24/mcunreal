// Animal saddles and body armour: SimpleEquipmentLayer, LlamaDecorLayer, WolfArmorLayer (with the crackiness
// overlay), HorseMarkingLayer, RopesLayer, WolfCollarLayer, and every addLayer of the 13 animal renderers (Q50).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"     // FMCEntityRecord, FMCEquipItem (slot 6 body, 7 saddle)
#include "Entity/MCHumanoidGear.h"    // FMCGearCtx (exact definition per the card)
#include "World/MCItemModels.h"       // FMCItemMeshes

// C.S carries isBaby/isInvisible; the synched data the layers need (horse markings, horse chest, wolf collar,
// leash holder) is read from R. Draw order follows the renderers' addLayer order.
void MCGear_Animal(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out);