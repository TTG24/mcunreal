// MCItemTooltip.h: what is told about a stack of items when the mouse is on it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"

TArray<FMCRichText> MCItemTooltip_Lines(const FMCHudState::FSlot& S, bool bAdvanced, bool bCreative, bool bLoaded = false); // the name first; Loaded: it lies in a crossbow
int32 MCItemTooltip_Wrap(const FMCHudState::FSlot& S, TArray<FMCRichText>& Out, int32 Width = 170);                          // the same, broken into lines; returns how many of them are the name
int32 MCPotion_Color(int32 Potion, const TArray<FIntPoint>& Custom = {});                                                  // 0xRRGGBB, -1: water; Custom: effect and level
