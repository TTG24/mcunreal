// What lies over the whole picture: dark rim, spyglass, frost, portals, sleep, water and fire before the eyes; and the hearts of what one rides.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCOverlayInput
{
	bool bVignetteOption = false, bFirstPerson = false, bScoping = false, bIsSpectator = false, bAvatarIsSleeping = false; float VignetteBrightness = 0, BorderWarning = 0, ScopeScale = 0.5f; FString CameraOverlayPath; // BorderWarning: 0 to 1: how close the border of the world is; CameraOverlayPath: below textures, of the helmet
	int32 TicksFrozen = 0; float PercentFrozen = 0, PartialTicks = 0, OPortalEffectIntensity = 0, PortalEffectIntensity = 0, NauseaIntensity = 0, ScreenEffectScale = 1, SleepTimer = 0; // ScreenEffectScale: how much the player wants the picture to sway
	bool bHasVehicle = false, bVehicleShowHealth = false; float VehicleMaxHealth = 0, VehicleHealth = 0;
	bool bHasBlockOverlay = false, bHasWaterOverlay = false, bOnFire = false; FString BlockOverlayPath; FBox2D BlockUv, FireUv; FVector2D WaterShift = FVector2D::ZeroVector; int32 WaterColor = -1, FireFrame = 0;
};
int32 MCGetVehicleMaxHearts(bool bShows, float MaxHealth);
int32 MCGetVisibleVehicleHeartRows(int32 Hearts);
void MCOverlays_CameraOverlays(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In);
void MCOverlays_VehicleHealth(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In);
void MCOverlays_Sleep(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In);
void MCOverlays_DrawEyeQuads(FMCGuiList& L, int32 W, int32 H, const FMCOverlayInput& In, float HudFov);
