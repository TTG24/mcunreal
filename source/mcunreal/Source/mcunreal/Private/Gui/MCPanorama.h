// The slowly turning view behind the menus: six pictures round the eye. One rectangle, and a shader that looks from the middle of a cube through each pixel.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
class UMaterialInterface;

void MCPanorama_Draw(FMCGuiList& L, int32 W, int32 H); // once a picture; it turns on by the time since the last call
UMaterialInterface* MCPanorama_Material();             // for the painter, with the pictures of the packs and the way it looks now
