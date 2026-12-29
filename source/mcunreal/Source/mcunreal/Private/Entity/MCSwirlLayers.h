// The moving shells around charged creepers, the wither and the breeze.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCHumanoidGear.h" // FMCGearCtx (same context as MCMobLayers.h)
#include "World/MCItemModels.h"    // FMCItemMeshes

// Emits the swirl layers the type's renderer adds: creeper armor when isPowered, wither armor when
// isPowered, breeze wind always. The per-frame texture offset (xOffset(ageInTicks) % 1, ageInTicks
// * 0.01 % 1) is added to the UV of the vertices written here; the "|a" material repeats outside
// 0..1 (MCItemModels.h:12), so plain adding is enough (FMCModelMesh has no UV2, MCModelDraw.h:8).
void MCGear_Swirl(const FMCGearCtx& C, FMCItemMeshes& Out);