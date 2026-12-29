// MCPortrait.h — Q185: the entity portraits of the container screens, EntityPortraitWidget.extractEntityInInventoryFollowsMouse
// (EntityPortraitWidget.java:45-83). Used three times: the survival inventory (InventoryScreen.java:76-78), the creative
// inventory INVENTORY tab (CreativeModeInventoryScreen.java:805-809) and the mount screen (AbstractMountInventoryScreen.java:41).
// One texture per portrait, re-rasterized in place only when tick, mouse or size changed (createRenderState(entity, 1.0F),
// EntityPortraitWidget.java:88, changes once per tick and with the mouse).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h" // TFunctionRef (Templates/FunctionRef.h does not exist)
#include "Entity/MCModelDraw.h"
#include "World/MCItemModels.h"

class UTexture2D;

struct FMCPortrait
{
	UTexture2D* Tex = nullptr;
	int32 W = 0, H = 0;
	uint32 LastTick = 0;
	FVector2D LastMouse = FVector2D(-1.0e9, 0.0); // what the texture shows
	FString TexName = TEXT("mcport"); // texture name for MCCreateTextureFromBGRA; distinct per instance

	// X0,Y0,X1,Y1 = the portrait rect in gui px; Size/OffsetY the extractEntityInInventoryFollowsMouse ones; Scale = GuiScale (S);
	// BoxH/EyeH = boundingBoxHeight/scale and eyeHeight/scale of the entity type (EntityPortraitWidget.java:88-107); Tick changes
	// when the render state does; Pose the pose ordinal (1 = FALL_FLYING -> xRot 0, EntityPortraitWidget.java:67-71). Emit renders
	// the entity like MCOwnBody_Portrait (Outer pose, Rot = bodyRot/yRot/xRot, meshes out). Returns the texture or null.
	UTexture2D* Update(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float OffsetY,
		const FVector2D& Mouse, double Scale, float BoxH, float EyeH, uint32 Tick, int32 Pose,
		TFunctionRef<bool(const FMCPose&, const float*, FMCItemMeshes&)> Emit);

	// The same texture handling with the fixed outer pose of graphics.entity's GuiEntityRenderer path instead of the
	// mouse follow: T((X1-X0)*g/2, (Y1-Y0)*g/2, 0) * Scale(Size*g, Size*g, -Size*g) (PictureInPictureRenderer.prepare
	// :37-49, getTranslateY = height/2 GuiEntityRenderer.java:41-43) * T(0, TranslateY, 0) * Rot(ZP, ZRad) * Rot(XP, XRad)
	// (GuiEntityRenderer.java:29-30; SM:53 q = qz*qx, X first). RotIn = bodyRot/yRot/xRot of the render state (SM:71-72).
	// Used by the smithing armor stand (MCScreenWidget.cpp MC_SCR_SMITHING, Q211).
	UTexture2D* UpdateFixedPose(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float TranslateY, float ZRad, float XRad,
		double Scale, uint32 Tick, const float* RotIn, TFunctionRef<bool(const FMCPose&, const float*, FMCItemMeshes&)> Emit);
};