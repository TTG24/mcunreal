// Item frame entity render (port of c264 ItemFrameRenderer.java submit/extractRenderState).
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h"

// Direction: vanilla Direction 3D data value (m264 Direction.java:32-37):
// 0 DOWN (0,-1,0), 1 UP (0,1,0), 2 NORTH (0,0,-1), 3 SOUTH (0,0,1), 4 WEST (-1,0,0), 5 EAST (1,0,0).
// Light: FVector2D(block * 16, sky * 16), as produced by McEntityLightCoords (MCEntityActor.cpp:255-259).
// Glow frames override the item light with the vanilla constants (ItemFrameRenderer.java:27-28, 85-98):
// items 15728880 = FULL_BRIGHT (block 15, sky 15), maps 15728850 (block 13, sky 15), LightCoordsUtil.java:13-23.
// MapId = the framed stack's MAP_ID component, -1 when absent (m264 ItemFrame.java:253-255 getFramedMapId).
// The map branch runs when MapId >= 0 and the map data is synced (ItemFrameRenderer.java:126-132 state.mapId,
// the same condition the frame model selection uses at :137); an empty "map" item has no MAP_ID and renders
// through the item branch like any other item.
void MCItemFrame_Emit(bool bGlow, int32 Direction, int32 ItemId, int32 MapId, int32 Rotation0to7, bool bInvisible, const FVector2D& Light, FMCItemMeshes& Out, const FMCItemTints* Tint = nullptr);

// Applies the framed map pose on top of Pose (ItemFrameRenderer.java:77-84): no picture is submitted here,
// the caller renders the map texture with the resulting pose.
void MCItemFrame_MapPose(FMCPose& Pose, int32 Rotation0to7);