// The one picture that holds the textures of all blocks. MCAtlasLayout.h says where each of them lies.
#pragma once
#include "CoreMinimal.h"
class UTexture2D;

UTexture2D* MCLoadBlockAtlas();            // the same object for as long as the game runs, whatever its size and pixels become. On the card the bottom row is first
void MCRebuildBlockAtlas();                // after another option or other packs; nothing happens before it is first loaded
int32 MCAtlasVersion();                    // another number after every change
const TArray<uint8>& MCAtlasPixels();      // blue, green, red, alpha; the top row first
void GMCAtlasGetTileMeanLin(uint16 Tile, float Mean[3]); // red, green, blue of a texture on average, 0 to 1; from any thread
int32 MCAtlas_Transparency(int32 Tile, float U0, float V0, float U1, float V1); // of a part, 0 to 1 within one frame: 0 all of it is there, 1 it has holes, 2 one sees through it. Asks the packs, not the sheet, which may still be the old one
void MCAtlas_TickAnimations(int64 GameTick); // water, lava, fire: once a tick
