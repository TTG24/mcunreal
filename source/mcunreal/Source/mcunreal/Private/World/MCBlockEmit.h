// MCBlockEmit.h: a block that is no part of the world: in a hand, in a cart, falling, on a mooshroom.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "World/MCItemModels.h"

void MCBlock_Emit(uint32 State, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, uint8 Overlay = 255, bool bWorldShade = false); // Light: block and sky, times 16; bWorldShade: shaded like the blocks of the world and not like creatures
