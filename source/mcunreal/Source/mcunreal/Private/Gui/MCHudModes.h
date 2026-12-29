// MCHudModes.h — vanilla per-gamemode HUD visibility (26.4 client sources).
//
// Ported from <java-source>/c264/net/minecraft/client/gui/Hud.java
// and m264/net/minecraft/world/level/GameType.java. Fixes the bug where hearts, food and the
// hotbar were drawn in creative and spectator.
//
// GameMode values are GameType ids (GameType.java:18-21):
//   0 SURVIVAL, 1 CREATIVE, 2 ADVENTURE, 3 SPECTATOR
#pragma once

#include "CoreMinimal.h"

struct FMCHudVisibility
{
	bool bHotbar = false;         // hotbar strip + offhand slot
	bool bHearts = false;         // player health row (left, above hotbar)
	bool bFood = false;           // hunger row (right, above hotbar)
	bool bArmor = false;          // armor row (above hearts)
	bool bAir = false;            // air bubbles (above food)
	bool bExperience = false;     // XP bar / level text above hotbar
	bool bCrosshair = false;      // center crosshair
	bool bHeldItemName = false;   // "picked up X" item-name popup above hotbar
	bool bEffects = false;        // active mob-effect icons (top right)
};

// All conditions per Hud.java; see MCHudModes.cpp for the file:line cites of each field.
FMCHudVisibility MCHud_VisibleParts(
	int32 GameMode,              // 0 survival, 1 creative, 2 adventure, 3 spectator (GameType.java:18-21)
	bool bRidingLivingEntity,    // camera player rides a LivingEntity (Hud.java:711-725 getPlayerVehicleWithHealth)
	bool bRidingJumpable,        // player.jumpableVehicle() != null (Hud.java:1299 nextContextualInfoState)
	bool bHudHidden,             // hud.isHidden, F1 debug hide toggle (Hud.java:206-212, :234)
	bool bFirstPerson,           // options.getCameraType().isFirstPerson() (Hud.java:434)
	bool bSpectatorTargetsMenuOrEntity // canRenderCrosshairForSpectator(hitResult) (Hud.java:435, :465-479)
);