// The slowly turning view behind the menus.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCPanoVert { double X = 0, Y = 0; float U = 0, V = 0; int32 Face = 0; }; // screen position in GUI pixels, UV in the face picture, Face = panorama_0..5 index

struct FMCPanorama
{
	bool Load(const FString& Dir);
	void Draw(FMCGuiList& L, int32 W, int32 H, float SpinDelta);

	TArray<FMCPanoVert> Verts; // 6 faces * 32 * 32 cells * 2 triangles * 3 = 36864 vertices worst case
	float Spin = 0.0f;
	FString Dir;         // directory Load was given, for the painter to find panorama_<Face>.png
};
void MCPanorama_Draw(FMCGuiList& L, int32 W, int32 H);
extern const FMCPanorama* GMCPanorama; // the one drawn last, for the painter
