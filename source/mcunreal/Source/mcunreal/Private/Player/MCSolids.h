// What blocks the own player besides blocks: solid entities (Entity.canBeCollidedWith: boats, shulkers, happy ghasts) and the world border.
#pragma once

#include "CoreMinimal.h"
struct FMCPhysWorld;
class UMCConnection;
void MCSolids_Fill(FMCPhysWorld& W, const UMCConnection& Conn);   // before the player's tick
void MCSolids_TickShulkers(const FMCPhysWorld& W, UMCConnection& Conn); // after it: opening shulkers push the player
float MCSolids_ShulkerPeek(int32 Eid); // Shulker.currentPeekAmount of the last client tick, 0 for an unknown one
