// The glowing outline: assets/minecraft/post_effect/entity_outline.json (entity_sobel, two entity_outline_box_blur passes, ENTITY_OUTLINE_BLIT) as one
// post process pass over the custom stencil. Stencil 128..191 = palette entry of the outline colour; custom depth has no test against the scene, so it shows through walls.
#pragma once

#include "CoreMinimal.h"

class UPrimitiveComponent; class APlayerController;

void MCOutline_Set(UPrimitiveComponent* Mesh, bool bGlowing, int32 Rgb); // every drawn frame for every entity mesh (EntityRenderer.java:240-242)
bool MCOutline_Of(const UPrimitiveComponent* Mesh, FColor& Color); // it glows, in this colour
bool MCOutline_Active(); // something glows: its outline lives in the custom depth, and nothing else may write over it
void MCOutline_Frame(APlayerController* PC);                              // once a frame: switches the pass on while something glows
