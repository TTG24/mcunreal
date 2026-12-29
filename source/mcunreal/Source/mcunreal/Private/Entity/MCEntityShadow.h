// The soft round shadow under creatures and things, laid on the blocks below them.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

float MCEntityShadow_Radius(const FString& TypeName, bool bBaby, float Scale); // in blocks, 0: none; for slimes and pufferfish Scale is their size
void MCEntityShadow_Draw(const UWorld* World, const FVector& At, const FVector& Eye, float Radius, float Strength, FMCModelMesh& Out); // At and Eye in blocks; the mesh is made around At
