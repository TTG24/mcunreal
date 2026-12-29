// MCTargeting.h — TASK-COMBAT JOB 1: block selection outline (the black wireframe box on the
// raycast-targeted block).
//
// Vanilla 26.4 cites:
//   * c264 LevelRenderer.submitBlockOutline (:1155-1187) — 26.4 renamed renderHitOutline:
//       color ARGB.black(102) (:1166) = (0,0,0) alpha 102/255 ~= 0.4;
//       linewidth = windowRenderState.appropriateLineWidth (:1182) =
//       Window.getAppropriateLineWidth() = Math.max(2.5F, width/1920.0F*2.5F)
//       (com/mojang/blaze3d/platform/Window.java:761-763; set at GameRenderer.java:730)
//       -> 2.5 px at 1280-wide windows;
//       shape = state.getShape(...) (LevelExtractor.extractBlockOutline :368-393); full-cube
//       blocks (stone etc.) -> unit cube edges.
//   * 0.002 inflate: NOT present in the 26.4 block-outline path. TASK-COMBAT mandates it
//     (classic renderHitOutline behavior). Nearest 26.4 precedent: SolidFaceRenderer.java:37
//     `outlineBox.move(blockPos).inflate(0.002)`. Documented as approximation.
//
// UE draw: MCBlockFx::SetOutline base pass (black(102) quad strips), plus the Q264 high contrast
// option (:1162-1174): opaque black -16777216 backing at 7.0 px (:1163) under the bright
// -11010079 (0xFF57FFE1) main line at appropriateLineWidth (:1166, :1182), drawn in MCTargeting.cpp.
#pragma once

#include "CoreMinimal.h"

class UWorld;

// BX/BY/BZ = MC block coords of the targeted block (feet-corner integer coords).
void MCDrawBlockOutline(UWorld* World, int32 BX, int32 BY, int32 BZ, uint32 State);
// Q264: drop the high contrast sections when the raycast finds no block (Java draws no outline then).
void MCClearBlockOutline(UWorld* World);