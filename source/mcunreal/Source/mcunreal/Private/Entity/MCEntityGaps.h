// Q201: the parts of the trident and wind charge renderers MCObjectVisual.cpp could not express inline.
#pragma once

#include "Entity/MCModelDraw.h" // FMCPose, FMCModelMesh, MCModel_Emit
#include "World/MCItemModels.h" // FMCItemMeshes

void MCGaps_TridentGlint(const mcm::ModelPart& Root, const FMCPose& P, const FVector2D& Light, FMCItemMeshes& Out);
void MCGaps_WindCharge(const mcm::ModelPart& Root, const FMCPose& P, float AgeInTicks, const FVector2D& Light, FMCItemMeshes& Out);