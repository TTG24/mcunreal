// Capes as cloth with weight, for FABULOUS and ULTRA: they swing, trail and settle by themselves. FAST and FANCY keep Minecraft's stiff cape.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCVisualCtx.h"

// While one creature is drawn: where it stands in the world (Minecraft axes, blocks). Without it (pictures in menus) a cape hangs as in Minecraft.
struct FMCCapeScope { FMCCapeScope(const UWorld* World, const FVector& At); ~FMCCapeScope(); };
bool MCCape_Draw(const FMCGearCtx& C, int32 Eid, const FMCPose& P, mcm::Model& M, const FString& Picture, FMCItemMeshes& Out); // false: draw the stiff one. M: the model of the cape, posed anew here
