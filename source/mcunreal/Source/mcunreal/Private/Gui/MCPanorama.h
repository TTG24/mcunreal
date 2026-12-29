// Q167: the title-screen panorama, CL/renderer/Panorama.java + CubeMap.java. The cube is drawn first (GuiRenderer.java:113-115,
// cubeMap.render(10.0F, spin)), the overlay picture is blitted over it afterwards (Panorama.java:32). FMCGuiList only draws flat
// quads, so each cube face is split into a 32 x 32 grid, the corners are pushed through the 85 degree perspective (CubeMap.java:30,46),
// clipped against the near plane 0.05 (CubeMap.java:28), and the triangles land in FMCPanorama::Verts for a painter to connect.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCPanoVert { double X = 0, Y = 0; float U = 0, V = 0; int32 Face = 0; }; // screen position in GUI pixels, UV in the face picture, Face = panorama_0..5 index

struct FMCPanorama
{
	bool Load(const FString& Dir); // panorama_0..5.png must exist and be at least 16 x 16 pixels, else false (card)
	void Draw(FMCGuiList& L, int32 W, int32 H, float SpinDelta); // SpinDelta = realtimeDeltaTicks (Panorama.java:25); the panoramaScrollSpeed option and the 0.1 are applied inside (Panorama.java:26-28); rebuilds Verts, then adds the overlay (Panorama.java:32)

	TArray<FMCPanoVert> Verts; // 6 faces * 32 * 32 cells * 2 triangles * 3 = 36864 vertices worst case
	float Spin = 0.0f;   // Panorama.java:12, wrapped with Mth.wrapDegrees (Panorama.java:28, Mth.java:206-216)
	FString Dir;         // directory Load was given, for the painter to find panorama_<Face>.png
};
void MCPanorama_Draw(FMCGuiList& L, int32 W, int32 H); // Screen.extractPanorama: the one turning panorama behind every screen without a world
extern const FMCPanorama* GMCPanorama; // the one drawn last, for the painter
