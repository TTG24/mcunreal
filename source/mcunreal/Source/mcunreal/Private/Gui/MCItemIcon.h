// 16 x 16 item pictures of the GUI: the real item models drawn at 16 x GUI scale pixels into an icon atlas, as GuiItemAtlas does. A small software rasteriser
// (nearest texel, depth buffer, no smoothing) stands in for the off-screen pass, so an icon costs nothing after it was drawn once.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h" // FMCItemTints

class UTexture2D;

struct FMCBigIcon // the picture of an item that reaches out of its slot
{
	FIntRect Rect;            // where it lies in GUI pixels, (0, 0) = the corner of the slot
	int32 Scale = 1;          // pixels per GUI pixel
	TArray<FColor> Px;        // Rect * Scale, straight alpha
	int32 Key = 0, Version = 0; uint64 Frame = 0; // Version: a new number whenever Px changes
};

namespace MCItemIcon
{
	// "oversized_in_gui": nullptr = an ordinary icon, use Get. The picture stays valid until the next call.
	const FMCBigIcon* Big(int32 ViewId, int32 GuiScale, const FMCItemTints* Tint = nullptr, bool bFoil = false, int32 Seed = 0);
	// ViewId = MCItemViewId(...) or an item id. Size = 16 * GUI scale. False when the item has no picture. UV = u0 v0 u1 v1 in Texture().
	bool Get(int32 ViewId, int32 Size, FVector4f& UV, const FMCItemTints* Tint = nullptr, bool bFoil = false, int32 Seed = 0); // bFoil = the enchantment glint, redrawn every frame; Seed = GuiGraphicsExtractor.item(stack, x, y, seed) (:882-890)
	UTexture2D* Texture();
	void Raster(int32 ViewId, int32 Size, TArray<FColor>& Out, const FMCItemTints* Tint = nullptr, TArray<FVector2f>* GlintUV = nullptr, int32 Seed = 0, FIntRect Box = FIntRect()); // Size x Size, or the pixels of Box around it; straight alpha; Tint = the stack's dye/potion/firework colors; Seed = the GuiGraphicsExtractor.item seed (ItemModelResolver.updateForTopItem, GuiGraphicsExtractor.java:893)
	void ReloadPackTextures(); // Q265: drop the icon image cache + slot map so the next Get picks up GMCServerPackTextures item overrides
}
