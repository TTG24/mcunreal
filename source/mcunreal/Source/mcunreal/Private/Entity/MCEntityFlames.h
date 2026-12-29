// The fire on burning creatures and things.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

bool MCFlame_IsBurning(const FMCVisualCtx& Ctx);
bool MCFlame_Display(const FMCVisualCtx& Ctx); // burning, and it shows
void MCFlame_Emit(const FMCVisualCtx& Ctx, float Width, float Height, float CameraYaw, FMCItemMeshes& Out); // around its feet, in blocks; yaw in degrees
