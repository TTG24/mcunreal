// Status effect icons top right: port of Hud.extractEffects (CL/gui/Hud.java:481) and MobEffectInstance.compareTo (CM/world/effect/MobEffectInstance.java:340).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCEffectView { int32 Id; int32 Duration; int32 Amplifier; bool bAmbient, bShowIcon; }; // one MobEffectInstance as the HUD sees it
struct FMCEffectInfo { const TCHAR* Name; bool bBeneficial; int32 Color; }; // one entry of the MobEffects.java table, Name = registration id
const FMCEffectInfo* MCEffect_Info(int32 Id); // table indexed by registration order in CM/world/effect/MobEffects.java, nullptr if out of range
void MCEffects_Draw(FMCGuiList& L, TArray<FMCEffectView> Effects, int32 GuiW, bool bDemo); // Hud.extractEffects: sort, background sprites, effect icons
// EffectsInInventory.extractRenderState (c264/net/minecraft/client/gui/screens/inventory/EffectsInInventory.java:45-122): the active-effects column
// beside the survival/creative inventory screen. X0 = leftPos + imageWidth + 2 (:46), Y0 = topPos (:64), GuiW = screen.width, MouseX/MouseY = graphics.mouseX/Y.
void MCEffects_DrawInventory(FMCGuiList& L, const TArray<FMCEffectView>& Effects, int32 X0, int32 Y0, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY);