// The bar above the hotbar: experience, how far a jump is loaded, or where others are.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class FMCReader;

struct FMCContextEntity { FGuid Id; double EyeX = 0, EyeY = 0, EyeZ = 0; int32 BlockX = 0, BlockY = 0, BlockZ = 0; };
struct FMCContextInput
{
	bool bHasExperience = false, bRidingJumpable = false, bHasCameraEntity = false; float JumpRidingScale = 0, XpProgress = 0; int32 JumpCooldown = 0, XpLevel = 0, XpDisplayStartTick = MIN_int32, TickCount = 0; // XpDisplayStartTick: when experience was last won
	FGuid CameraUuid; double CamX = 0, CamY = 0, CamZ = 0, ViewX = 0, ViewY = 0, ViewZ = 0; float CamYaw = 0, CamPitch = 0, Fov = 70, DepthFar = 512; TArray<FMCContextEntity> Entities; // Cam: whose eyes they are, View: where the camera is
};
struct FMCWaypointStyle { FString Key; int32 NearDistance = 128, FarDistance = 332; TArray<FString> Sprites; }; // the pictures from near to far
struct FMCWaypoint { bool bIsUuid = true, bHasColor = false; FGuid Id; FString Name, Style = TEXT("minecraft/default"); int32 Color = 0, Type = 1, X = 0, Y = 0, Z = 0, ChunkX = 0, ChunkZ = 0; float Azimuth = 0; }; // Type: 0 nothing, 1 a place, 2 only a chunk, 3 only a direction
struct FMCWaypoints { TArray<FMCWaypoint> Waypoints; TArray<FMCWaypointStyle> Styles; void Read(FMCReader& R); void Reset() { Waypoints.Reset(); } bool HasWaypoints() const { return Waypoints.Num() > 0; } const FMCWaypointStyle& GetStyle(const FString& Key) const; };
void MCContextBar_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCContextInput& In, const FMCWaypoints& W);
