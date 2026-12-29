// MCGear_Swirl (Q71): scrolling energy layers ported from the MC 26.4 client:
// CreeperPowerLayer + WitherArmorLayer (via EnergySwirlLayer) and BreezeWindLayer, with the
// energySwirl / breezeWind render types (offset texture transform). Sources:
// c264/net/minecraft/client/renderer/entity/layers/{EnergySwirlLayer, CreeperPowerLayer,
// WitherArmorLayer, BreezeWindLayer}.java and rendertype/RenderTypes.java:720-743.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCHumanoidGear.h" // FMCGearCtx (same context as MCMobLayers.h)
#include "World/MCItemModels.h"    // FMCItemMeshes

// Emits the swirl layers the type's renderer adds: creeper armor when isPowered, wither armor when
// isPowered, breeze wind always. The per-frame texture offset (xOffset(ageInTicks) % 1, ageInTicks
// * 0.01 % 1) is added to the UV of the vertices written here; the "|a" material repeats outside
// 0..1 (MCItemModels.h:12), so plain adding is enough (FMCModelMesh has no UV2, MCModelDraw.h:8).
void MCGear_Swirl(const FMCGearCtx& C, FMCItemMeshes& Out);