// The player's own body, seen from behind and in the inventory.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h"

class UMCConnection;
class UWorld;

void MCOwnBody_Tick(UMCConnection& Conn);                      // once per 20 Hz client tick, from TickEntities
bool MCOwnBody_Portrait(const FMCPose& Outer, const float Rot[3], FMCItemMeshes& Out); // the body for the inventory picture; Rot = bodyRot, yRot, xRot
uint32 MCOwnBody_TickCount(); int32 MCOwnBody_Pose();         // changes with every tick; Pose ordinal
void MCOwnBody_Draw(UWorld* World, float Partial, bool bShow); // per rendered frame, from UpdateMcView, bShow = McShowOwnBody()
bool MCOwnBody_Shown(); // drawn in this frame
void MCOwnBody_Legs(float Partial, float& At, float& Speed, float& Yaw); // the swing of the legs, whether the body is drawn or not
