// MCSpectatorGui.h — Q212: the spectator hotbar menu.
// Port of c264/net/minecraft/client/gui/components/spectator/SpectatorGui.java and c264/net/minecraft/client/gui/spectator
// (SpectatorMenu, RootSpectatorMenuCategory, TeleportToPlayerMenuCategory, TeleportToTeamMenuCategory + TeamSelectionItem,
// PlayerMenuItem, SpectatorPage).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class UMCConnection;

// The spectator branch of FMCHud::Draw: Hud.java:546-551 sends the spectator to spectatorGui.extractRenderState.
void MCSpectatorGui_Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C);

// Input, from the player controller: hotbar keys 1-9 (Slot 0-8), middle mouse (key.spectatorHotbar), wheel (+1 up; false = menu closed).
void MCSpectatorGui_Slot(UMCConnection& C, int32 Slot);
void MCSpectatorGui_Action(UMCConnection& C);
bool MCSpectatorGui_Wheel(UMCConnection& C, int32 Wheel);
