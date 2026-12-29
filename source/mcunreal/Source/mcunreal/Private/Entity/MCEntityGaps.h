// What still has no picture or no sound among creatures and things, for the tests.
#pragma once

#include "Entity/MCModelDraw.h" // FMCPose, FMCModelMesh, MCModel_Emit
#include "World/MCItemModels.h" // FMCItemMeshes

void MCGaps_TridentGlint(const mcm::ModelPart& Root, const FMCPose& P, const FVector2D& Light, FMCItemMeshes& Out);
void MCGaps_WindCharge(const mcm::ModelPart& Root, const FMCPose& P, float AgeInTicks, const FVector2D& Light, FMCItemMeshes& Out);