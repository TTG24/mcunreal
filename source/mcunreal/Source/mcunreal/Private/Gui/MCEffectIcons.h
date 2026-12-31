// Potion effects: at the top of the screen, and beside the inventory.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCEffectView { int32 Id, Duration, Amplifier; bool bAmbient, bShowIcon; }; // Duration: ticks, -1 for ever
struct FMCEffectInfo { const TCHAR* Name; bool bBeneficial; int32 Color; };
const FMCEffectInfo* MCEffect_Info(int32 Id); // as the server numbers them; null: no such effect
FString MCEffect_Picture(const FMCEffectInfo& I); FString MCEffect_Said(const FMCEffectInfo& I); // its picture on the sheet; its name in the player's language
void MCEffects_Draw(FMCGuiList& L, TArray<FMCEffectView> Effects, int32 GuiW, bool bDemo);
void MCEffects_DrawInventory(FMCGuiList& L, const TArray<FMCEffectView>& Effects, int32 X0, int32 Y0, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY);
