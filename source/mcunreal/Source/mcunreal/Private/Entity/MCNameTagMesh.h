// Name tag world meshes: the port of SubmitNodeCollection.submitNameTag (c264 client 26.4) and the
// EntityRenderer.submitNameDisplay score/name stacking around it. Glyph quads follow the world emission
// pattern of World/MCSpecialBlocks.cpp DrawText (:81-104) with the BakedSheetGlyph geometry of the source.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCNameTag.h"
#include "Entity/MCVisualCtx.h"
#include "Gui/MCGuiOps.h"
#include "World/MCItemModels.h"

// Emits the name tag (and optional score text) as mcfont quads on the vanilla name tag pose:
// translate(Attach + (0, 0.5, 0)) -> rotate(camera.orientation) -> scale(0.025, -0.025, 0.025)
// (SubmitNodeCollection.java:132-135), text centred at x = -font.width/2 (SubmitNodeCollection.java:137),
// y = MCNameTag_Layers offset (deadmau5 -10); a crouching Avatar lowers the attach in world space by
// MCNameTagCrouchDrop * Scale before the rotation (Avatar.java:31-33,66-68). Non-discrete (bDiscrete false): the solid pass
// (opaque white text, emission light, SubmitNodeCollection.java:144) goes to Normal and the see-through pass
// (faded text + faded black background, :145) to SeeThrough; discrete: one NORMAL pass (:147) into Normal.
// Score is drawn first, then the name MCNameTagScoreStep higher (EntityRenderer.java:129-136).
void MCNameTag_Mesh(const FMCRichText& Name, const FMCRichText* Score, const FVector& Attach, bool bDiscrete, bool bDeadmau5, float BackgroundOpacity, const FMCVisualCtx& Ctx, FMCItemMeshes& SeeThrough, FMCItemMeshes& Normal);
