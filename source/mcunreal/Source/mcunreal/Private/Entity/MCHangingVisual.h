// Paintings and item frames on walls, floors and ceilings.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

FIntPoint MCPainting_Size(const FString& Name); // in blocks; 0, 0: no such painting

struct FMCHangingVisual
{
	static bool Handles(const FString& Type);
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);
	FVector Position(const FMCEntityRecord& R) const; // its middle, close to the wall
};
