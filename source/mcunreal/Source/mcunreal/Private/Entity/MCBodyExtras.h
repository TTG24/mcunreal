// MCGear_BodyExtras: player/mannequin body-stuck layers from AvatarRenderer.java:55,60-62 —
// ArrowLayer + BeeStingerLayer (StuckInBodyLayer random body placement), ParrotOnShoulderLayer,
// SpinAttackEffectLayer (trident riptide spin). Same pattern as MCGear_MobLayers (MCMobLayers.cpp).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCVisualCtx.h"
#include "Entity/MCEntityStore.h"
#include "World/MCItemModels.h"

// Emits every card-listed layer that applies to C.Type / C.S / R into Out. C.Body is already posed
// (setupAnim done by the caller); extra C.Model layers are posed here.
void MCGear_BodyExtras(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out);