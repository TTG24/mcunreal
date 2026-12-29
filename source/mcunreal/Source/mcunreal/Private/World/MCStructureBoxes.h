// Q324: the BoundingBoxRenderable gizmos of structure_block and test_instance_block.
// Java: BlockEntityWithBoundingBoxRenderer.java (white stroke box + invisible-block marks),
// TestInstanceRenderer.java (beam, box, red error cuboids, billboard error text).
// Drawn into the chunk's SpecialMesh section map; keys are texture names with the "|a" suffix
// (parsed at MCSpecialBlocks.cpp:638) so the sections get the hitbox material
// MCWorldTextureMaterial("mob/beacon/beacon_beam", true, true) (MCEntityHitboxes.cpp:188).
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h" // FNbtTag

struct FMCSpecialBlock; // World/MCSpecialBlocks.h:15
struct FMCModelMesh;    // Entity/MCModelDraw.h:8

namespace MCStructureBoxes
{
	// One structure_block BE: Nbt per StructureBlockEntity.loadAdditional (:104-128), box per
	// getRenderableBox (:479-533), marks per BlockEntityWithBoundingBoxRenderer (:85-142).
	void DrawStructure(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& S, const FNbtTag* Nbt, float Pt);
	// One test_instance_block BE: beam + box per TestInstanceBlockEntity (:174-212) and
	// TestInstanceRenderer.java (:52-69), error markers per ErrorMarker (:460-469).
	void DrawTestInstance(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& S, const FNbtTag* Nbt, float Pt);
}