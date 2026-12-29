// World border wall strips (WorldBorderRenderer.java): draws the FMCWorldBorder::Build quads as an additive
// forcefield mesh on one camera-attached UProceduralMeshComponent (RenderPipelines.java:1056-1083 WORLD_BORDER).
#pragma once

#include "CoreMinimal.h"

class UWorld;

void MCBorderWall_Update(UWorld* World, float Partial); // once per frame while in a world (LevelRenderer.java:662-665 prepare, :719 render)