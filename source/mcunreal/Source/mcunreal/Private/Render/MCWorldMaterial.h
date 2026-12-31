// The materials of everything that is lit by Minecraft's light and lies in its air: land, creatures, items, special blocks, weather; and the cracks over what is mined.
#pragma once
#include "CoreMinimal.h"
class UMaterialInterface; class UTexture2D;

// The mesh brings: channel 0 the place in the picture (bottom row first), 1 the light of lamps and sky x 16, 2 something to add to channel 0. The alpha of its corners: 255 plain, 179 hurt, below 25 flashing white; with bFades how much of it is there.
// bThrough: seen through walls; bGlows: is added to what is there; bBehindBoats: not drawn inside of boats. All with the same switches are instances of one material: never change its graph
UMaterialInterface* MCMakeWorldMaterial(const TCHAR* Name, UTexture2D* Picture, bool bClear, bool bTwoSided, bool bFades = false, bool bBehindBoats = false, bool bThrough = false, bool bGlows = false);
UMaterialInterface* MCTerrainMaterial(int32 Kind); // of the block sheet: 0 what is solid or has holes, others what one sees through
UMaterialInterface* MCCrackMaterial(UTexture2D* Sheet); // makes what is behind it darker or lighter
UMaterialInterface* MCBlockCracks();               // with the sheet for whole blocks: ten pictures side by side
float MCTexFilterValue();                          // the options for pictures seen at a slant as one number: 0 off, 1 four places, 2 and more so many along the long side
void MCApplyTextureFiltering();
