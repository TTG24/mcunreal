// MCDebugOverlays.h — Q395: the F3+F6 block debug overlays. Ports c264 renderer/debug WaterDebugRenderer.java
// (:24-52), HeightMapRenderer.java (:29-59), SolidFaceRenderer.java (:24-64) and CollisionBoxRenderer.java
// (:18-43): water-level fill cuboids + amount billboard text, MOTION_BLOCKING heightmap columns,
// collision-shape face quads on sturdy faces, and the cached collision boxes around the camera entity.
// Q396 extends it with LightDebugRenderer.java (:29-65), LightSectionDebugRenderer.java (:36-52) and
// SupportBlockRenderer.java (:30-51): block/sky light numbers, the sky light section wireframe and the
// entity/player supporting-block highlights.
// The seven entries ("visualize_water_levels", "visualize_heightmap", "visualize_collision_boxes",
// "visualize_solid_faces", "visualize_block_light_levels", "visualize_sky_light_levels",
// "visualize_sky_light_sections", "visualize_entity_supporting_blocks") already exist in
// MCDebugOptionsScreen.cpp:63-68,71; drawn from AMCUnrealPlayerController::Tick beside MCChunkBorders_Draw
// (MCUnrealPlayerController.cpp:999).
#pragma once

#include "CoreMinimal.h"

void MCDebugOverlays_Draw(UWorld* W);