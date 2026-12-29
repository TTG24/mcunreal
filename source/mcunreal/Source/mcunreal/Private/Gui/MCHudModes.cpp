// MCHudModes.cpp — vanilla per-gamemode HUD visibility.
//
// Source: <java-source>/c264/net/minecraft/client/gui/Hud.java
// (26.4 client; this tree names the render methods extract*), plus
//   c264/net/minecraft/client/multiplayer/MultiPlayerGameMode.java (canHurtPlayer/hasExperience)
//   m264/net/minecraft/world/level/GameType.java (mode ids, isSurvival)
// Every field cites Hud.java:<line>.
#include "Gui/MCHudModes.h"

FMCHudVisibility MCHud_VisibleParts(
	int32 GameMode,
	bool bRidingLivingEntity,
	bool bRidingJumpable,
	bool bHudHidden,
	bool bFirstPerson,
	bool bSpectatorTargetsMenuOrEntity
)
{
	FMCHudVisibility V;

	// F1 / hud.isHidden hides everything: Hud.java:234 `if (!
	// extractCrosshair (:236), extractHotbarAndDecorations (:238) and extractEffects (:239).
	if (bHudHidden)
	{
		return V; // all fields default false
	}

	// GameType ids: 0 SURVIVAL, 1 CREATIVE, 2 ADVENTURE, 3 SPECTATOR (GameType.java:18-21).
	const bool bSpectator = (GameMode == 3);

	// canHurtPlayer() == localPlayerMode.isSurvival() (MultiPlayerGameMode.java:116-118);
	// isSurvival() == SURVIVAL || ADVENTURE (GameType.java:94-96). Gates the whole
	// hearts/armor/food/air block: Hud.java:530-532 `
	const bool bSurvivalLike = (GameMode == 0 || GameMode == 2);

	// Hearts: extractHearts is drawn unconditionally inside the canHurtPlayer block
	// (Hud.java:767-768). Riding a living entity adds vehicle hearts on the right
	// (Hud.java:534 extractVehicleHealth, :955-986) but does not remove player hearts.
	V.bHearts = bSurvivalLike;

	// Armor: drawn only when armor value > 0 (Hud.java:786-787 `
	// if (armor > 0)`), inside the same canHurtPlayer block (Hud.java:765-766). The armor-value
	// runtime check stays in the widget; visibility here is the gamemode gate.
	V.bArmor = bSurvivalLike;

	// Food: drawn only when the vehicle shows no hearts — Hud.java:769-775
	//
	//
	//  getPlayerVehicleWithHealth (Hud.java:711-725) / getVehicleMaxHearts (:727-739).
	V.bFood = bSurvivalLike && !bRidingLivingEntity;

	// Air: inside the canHurtPlayer block (Hud.java:777-778); bubbles themselves render only
	// when underwater or air < max (Hud.java:871-872 `
	// if (isUnderWater || currentAirSupplyTicks < maxAirSupplyTicks)`). The underwater runtime
	// check stays in the widget; visibility here is the gamemode gate.
	V.bAir = bSurvivalLike;

	// Experience: Hud.java:541 `
	//
	// (MultiPlayerGameMode.java:532-534). While riding a jumpable vehicle the contextual bar
	// shows the jump bar instead of the XP bar (Hud.java:1297-1312, esp. :1299
	//
	// :1307-1308 `else if (canShowVehicleJumpInfo) return ContextualInfo.JUMPABLE_VEHICLE`).
	// The level>0 check (Hud.java:541) stays in the widget.
	V.bExperience = bSurvivalLike && !bRidingJumpable;

	// Crosshair: Hud.java:432-435 — first person, and either not spectator or the
	// spectator crosshair exception canRenderCrosshairForSpectator(hitResult)
	// (Hud.java:435 `
	//
	// entity target instanceof MenuProvider, block target showAsInteractableInSpectatorMode).
	V.bCrosshair = bFirstPerson && (!bSpectator || bSpectatorTargetsMenuOrEntity);

	// Hotbar: Hud.java:546-551 — spectator replaces the hotbar with the spectator GUI,
	// every other mode (survival, creative, adventure) draws extractItemHotbar (:554-606).
	// Vanilla creative keeps the hotbar.
	V.bHotbar = !bSpectator;

	// Held item name: extractSelectedItemName is called only in the non-spectator branch
	// (Hud.java:548-551 `} else {
	// The runtime toolHighlightTimer>0 check (Hud.java:609) stays in the widget.
	V.bHeldItemName = !bSpectator;

	// Effects: drawn whenever the HUD is not hidden (Hud.java:239 inside the !isHidden block);
	// extractEffects has no gamemode condition (Hud.java:481-483 — only "effects non-empty and
	// no screen showing effects"). Creative and spectator show effect icons.
	V.bEffects = true;

	return V;
}