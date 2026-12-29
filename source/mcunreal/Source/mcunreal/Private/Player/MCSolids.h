// Things to bump into that are no blocks: boats, shulkers, moving pistons, the border.
#pragma once

#include "CoreMinimal.h"
struct FMCPhysWorld;
class UMCConnection;
void MCSolids_Fill(FMCPhysWorld& W, const UMCConnection& Conn);   // before the player's tick
void MCSolids_TickShulkers(const FMCPhysWorld& W, UMCConnection& Conn); // after it: opening shulkers push the player
float MCSolids_ShulkerPeek(int32 Eid);
