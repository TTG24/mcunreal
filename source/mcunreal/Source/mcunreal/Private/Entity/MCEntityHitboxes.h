// MCEntityHitboxes.h — F3+B entity hit boxes (c264 EntityHitboxDebugRenderer.java): white bounding box,
// white position point, yellow passenger plate, red living eye-height line, magenta ender dragon parts,
// blue view vector arrow, drawn as camera-relative line quads like MCBlockFx.cpp DrawOutline (:305-335).
#pragma once

#include "CoreMinimal.h"

// DebugScreenEntries.ENTITY_HITBOXES (DebugEntries.java), toggled by B while the debug modifier F3 is
// held (KeyboardHandler.java:204-208 via handleDebugKeys :563-564; key.debug.showHitboxes = key.keyboard.b,
// MCOptions.cpp:304). Written by AMCUnrealPlayerController::MCHitboxesKey.
extern bool GMCRenderHitboxes;

// One frame of hit box gizmos for every rendered entity; called at the end of MCBlockFx::Draw.
void MCEntityHitboxes_Draw(UWorld* W, float Partial);