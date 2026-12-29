// MCBorderWall.h: draws the walls at the end of the world when the player comes near. Call it after GMCHud.Tick, once per frame.
#pragma once
#include "CoreMinimal.h"
class UWorld;
void MCBorderWall_Update(UWorld* World, float Partial);
