// Q69: the own player rides a vehicle. Simulates the vehicle client-side (boat / mount),
// places the player on it (Entity.rideTick + positionRider), and sends the packets
// LocalPlayer.sendChanges sends while isPassenger (c264/net/minecraft/client/player/
// LocalPlayer.java:275-293, rideTick :979-987). Called once per tick from TickMcPhysics.
#pragma once

#include "CoreMinimal.h"
#include "Player/MCPhysics.h"

class UMCConnection;

// One client tick: returns true when the own player rides a vehicle (the caller skips
// GMCPlayer.Tick and sendPosition); false when no vehicle -> normal player physics.
bool MCOwnRide_Tick(UMCConnection& Conn, const FMCKeys& In);

// What the jump bar reads (Hud.java:1293-1299).
struct FMCOwnRideHud { bool bRiding = false, bJumpable = false, bHandsBusy = false; /* LocalPlayer.isHandsBusy: rowing */ float JumpScale = 0.0f; int32 Cooldown = 0; };
extern FMCOwnRideHud GMCOwnRideHud;

// Entity events 71 and 72 of the boat the own player steers.
void MCOwnRide_BoatEvent(int32 Eid, uint8 Event);
// The server puts the vehicle the own player steers somewhere else (ClientPacketListener.handleMoveVehicle: absSnapTo): the simulation goes on from there.
void MCOwnRide_Snap(int32 Eid, const FVector& Pos, float YRot, float XRot);
