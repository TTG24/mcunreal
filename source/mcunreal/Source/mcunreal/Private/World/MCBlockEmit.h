// A block model drawn as part of an entity: BlockModelRenderState.submit as used by TntMinecartRenderer.submitWhiteSolidBlock,
// AbstractMinecartRenderer and CarriedBlockLayer, with the quads FMCModelStore bakes on the "mcatlas" atlas.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "World/MCItemModels.h"

// bWorldShade: the faces are as bright as those of a block that stands in the world (submitMovingBlock: CardinalLighting), not lit like an item.
// State: block state id. Light: external light x 16 (block, sky) at the entity. Overlay: vertex alpha, 255 none.
void MCBlock_Emit(uint32 State, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, uint8 Overlay = 255, bool bWorldShade = false);