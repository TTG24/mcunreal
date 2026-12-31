// The pictures of items in menus: their real models, drawn once at 16 x GUI scale pixels into one sheet by a small painter of our own (the nearest pixel, a depth for each, no smoothing). Those that move or shine are drawn again.
#pragma once
#include "CoreMinimal.h"
#include "World/MCItemModels.h"
class UTexture2D;

struct FMCBigIcon { FIntRect Rect; int32 Scale = 1; TArray<FColor> Px; int32 Key = 0, Version = 0; uint64 Frame = 0; }; // an item that reaches out of its slot. Rect: in GUI pixels from the corner of the slot; Scale: pixels for one of them; Version: another number whenever Px changes
namespace MCItemIcon // ViewId: MCItemViewId(...) or an item id
{
	bool Get(int32 ViewId, int32 Size, FVector4f& UV, const FMCItemTints* Tint = nullptr, bool bFoil = false, int32 Seed = 0); UTexture2D* Texture(); // false: it has no picture. UV: left, top, right, bottom in Texture()
	const FMCBigIcon* Big(int32 ViewId, int32 GuiScale, const FMCItemTints* Tint = nullptr, bool bFoil = false, int32 Seed = 0);                      // null: an ordinary one, use Get. Good until the next call
	void Raster(int32 ViewId, int32 Size, TArray<FColor>& Out, const FMCItemTints* Tint = nullptr); void ReloadPackTextures();
}
