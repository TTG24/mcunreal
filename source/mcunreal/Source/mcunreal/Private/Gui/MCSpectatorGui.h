// The menu of someone who only watches: go to players and teams.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class UMCConnection;

void MCSpectatorGui_Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C);

// Input, from the player controller: hotbar keys 1-9 (Slot 0-8), middle mouse (key.spectatorHotbar), wheel (+1 up; false = menu closed).
void MCSpectatorGui_Slot(UMCConnection& C, int32 Slot);
void MCSpectatorGui_Action(UMCConnection& C);
bool MCSpectatorGui_Wheel(UMCConnection& C, int32 Wheel);
