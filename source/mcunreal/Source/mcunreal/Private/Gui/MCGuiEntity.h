// Creatures as pictures in the menus: the player in the inventory, a horse beside its chest.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "World/MCItemModels.h"

void MCGuiEntity_UiLight(FVector Out[2]);
// Draws every section of an emitted FMCItemMeshes (keys = png below Content/MCUnreal/Textures, suffixes |t |a |s |g as MCItemModels.h) into W x H pixels,
// straight alpha. The meshes were emitted with a pose that ends in pixels (x right, y down, larger z nearer), as MCItemIcon does.
bool MCGuiEntity_Raster(const FMCItemMeshes& Meshes, int32 W, int32 H, TArray<FColor>& Out);
FMCPose MCGuiEntity_FollowMouse(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float OffsetY, float MouseX, float MouseY, float RotationScale, float EntityHeight, float EyeHeight, double GuiScale, float& BodyRot, float& YRot, float& XRot);
