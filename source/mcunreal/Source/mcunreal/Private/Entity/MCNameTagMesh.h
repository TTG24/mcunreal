// Written words in the world: names over heads, signs of maps.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"
#include "Gui/MCGuiOps.h"
#include "World/MCItemModels.h"

enum class EMCWordsIn : uint8 { Solid, Soft, Through }; // cut out, see-through on both sides, and visible through walls
float MCWords_Width(const FMCRichText& Text);          // in pixels of the font
struct FMCWordsLook { FColor Ink = FColor::White, Paper = FColor(0, 0, 0, 0), Halo = FColor(0, 0, 0, 0); EMCWordsIn In = EMCWordsIn::Solid; bool bShade = false; }; // Paper: behind the words, Halo: around every letter, both with alpha 0 when there is none; Shade: a dark copy below
void MCWords_Draw(const FMCRichText& Text, const FMCPose& Pose, float X, float Y, const FMCWordsLook& Look, const FVector2D& Light, FMCItemMeshes& Out); // one unit of the pose is one pixel, y goes down
void MCWords_Paper(const FBox2D& Area, const FMCPose& Pose, const FMCWordsLook& Look, const FVector2D& Light, FMCItemMeshes& Out); // only the paper
void MCNameTag_Mesh(const FMCRichText& Name, const FMCRichText* Below, const FVector& Over, bool bSneaks, bool bEars, const FMCVisualCtx& Ctx, FMCItemMeshes& Out); // Below: a second line under the name; Over: the point it floats above; Ears: higher, there are ears in the way
