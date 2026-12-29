// Leads between animals and whoever holds them, and fishing lines.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

bool MCRope_Leash(const UWorld* World, const FMCEntityRecord& Tied, const FVector& At, float Yaw, float Partial, FMCModelMesh& Out); // the mesh is made around At; false: nobody holds it
void MCRope_Fishing(const FMCVisualCtx& Bobber, float Partial, FMCItemMeshes& Out);                                                 // the bobber and the line to the rod
