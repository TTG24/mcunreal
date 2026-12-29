// MCStructureBoxes.h: the box that a structure block or a test block shows around what it saves or tests.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCSpecialBlock; struct FMCModelMesh;
namespace MCStructureBoxes // into the mesh of the block's chunk
{
	void DrawStructure(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& B, const FNbtTag* Data, float Partial);
	void DrawTestInstance(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& B, const FNbtTag* Data, float Partial); // also the beam of its state, and what went wrong
}
