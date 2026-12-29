// Entities inside screens: the player in the inventory box (InventoryScreen.java:78), the mount (AbstractMountInventoryScreen.java:41),
// the smithing armor stand. A software rasteriser as MCItemIcon.cpp and the portrait rotation of EntityPortraitWidget.extractEntityInInventoryFollowsMouse.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "World/MCItemModels.h"

// Lighting.java ENTITY_IN_UI = INVENTORY_DIFFUSE_LIGHT_0/1 with no pose applied (Lighting.java:21-22, 42). Put into GMCModelLight before emitting.
void MCGuiEntity_UiLight(FVector Out[2]);
// Draws every section of an emitted FMCItemMeshes (keys = png below Content/MCUnreal/Textures, suffixes |t |a |s |g as MCItemModels.h) into W x H pixels,
// straight alpha. The meshes were emitted with a pose that ends in pixels (x right, y down, larger z nearer), as MCItemIcon does.
bool MCGuiEntity_Raster(const FMCItemMeshes& Meshes, int32 W, int32 H, TArray<FColor>& Out);
// EntityPortraitWidget.extractEntityInInventoryFollowsMouse (:45-76) with the pose of PictureInPictureRenderer and GuiEntityRenderer: the outer pose for the
// entity's own pose stack, in pixels of a picture (X1 - X0) * GuiScale wide. BodyRot, YRot, XRot go into the render state (xRot 0 while FALL_FLYING).
FMCPose MCGuiEntity_FollowMouse(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float OffsetY, float MouseX, float MouseY, float RotationScale, float EntityHeight, float EyeHeight, double GuiScale, float& BodyRot, float& YRot, float& XRot);
