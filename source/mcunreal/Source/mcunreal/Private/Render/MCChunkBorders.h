// MCChunkBorders.h — F3+G chunk borders (c264 ChunkBorderRenderer.java emitGizmos :27-84): red corner lines of
// the camera chunk and its four neighbours, 2-block cell lines (every 4th teal CELL_BORDER else YELLOW), horizontal
// squares every 2 y (every 8th teal), major MAJOR_LINES corners/squares every 16 y and the section cuboid stroke.
// Line quads follow MCEntityHitboxes.cpp (MC -> UE (X, Z, Y) * 100, camera-relative, beacon_beam material).
#pragma once

#include "CoreMinimal.h"

// DebugScreenEntries.CHUNK_BORDERS (KeyboardHandler.java:215-219), toggled by G while F3 is held
// (key.debug.showChunkBorders = key.keyboard.g, MCOptions.cpp:307). Flag lives in Player/MCDebugKeys.h;
// written by AMCUnrealPlayerController::MCHandleDebugKeys, drawn from AMCUnrealPlayerController::Tick.
void MCChunkBorders_Draw(UWorld* W);