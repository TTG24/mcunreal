// MCOwnRide.h: what the player rides: steers it, keeps the player on it, tells the server where it is.
#pragma once
#include "CoreMinimal.h"
#include "Player/MCPhysics.h"

class UMCConnection;
bool MCOwnRide_Tick(UMCConnection& C, const FMCKeys& In); // 20 times a second; false: the player rides nothing
struct FMCOwnRideHud { bool bRiding = false, bJumpable = false, bHandsBusy = false; float JumpScale = 0; int32 Cooldown = 0; }; extern FMCOwnRideHud GMCOwnRideHud; // HandsBusy: rows a boat
void MCOwnRide_BoatEvent(int32 Eid, uint8 Event);                                  // bubbles below a boat
void MCOwnRide_Snap(int32 Eid, const FVector& Pos, float YRot, float XRot);       // the server puts it somewhere else
