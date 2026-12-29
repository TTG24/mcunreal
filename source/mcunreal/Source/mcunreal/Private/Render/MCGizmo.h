// MCGizmo.h: lines, boxes and words over the world, for everything that F3 and its keys show. Places are in Minecraft's axes and blocks, colours are 0xAARRGGBB.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

enum class EMCGizmo : int32 { Values, Tests, Hitboxes, Borders, Outline, Overlays, Most = 24 }; // every drawer has its own mesh; Overlays: and all behind it
struct FMCGizmoDraw
{
	FMCModelMesh Shapes, Words; FVector Eye = FVector::ZeroVector; TFunction<FVector(const FVector&)> Bend; // Eye: of the camera, in blocks; Bend: moves every point, which is given from the camera in Unreal's axes

	bool Begin(UWorld* W, const FVector* Corner = nullptr); // Corner: where the meshes start (Unreal's axes), when they go into another mesh; false: nobody looks
	void End(UWorld* W, EMCGizmo Slot, int32 Plus = 0); static void Hide(UWorld* W, EMCGizmo Slot, int32 Plus = 0);

	void Line(const FVector& From, const FVector& To, uint32 Argb); void Arrow(const FVector& From, const FVector& To, uint32 Argb); void Circle(const FVector& Mid, double Radius, uint32 Argb); // lines are as thick near as far
	void Face(const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Argb);
	void Fill(const FVector& Lo, const FVector& Hi, uint32 Argb); void Stroke(const FVector& Lo, const FVector& Hi, uint32 Argb); // a box; its edges
	void Dot(const FVector& At, float Size, uint32 Argb);
	void Text(const FString& S, const FVector& At, uint32 Argb, float Size = 0.32f, bool bOnTop = false, float Left = -1); // turned to the viewer; OnTop: over everything. Left: how far to the left it starts, -1: in the middle
private:
	FVector Cam, Fwd, Right, Up, Base; double Thick = 0; FVector Ue(const FVector& P) const { const FVector Q = (FVector(P.X, P.Z, P.Y) * 100 - Cam) * (255.0 / 256); return Bend ? Bend(Q) : Q; } void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Argb); // a little closer to the camera than it is, so that it wins against the block below
};

// The edges of a body made of cells, each straight run as one line. Around: which of the four cells beside it are full (bit 0 this one, 1 one back in the next axis, 2 one back in the one after, 3 both). Keep: false leaves a piece out
void MCGizmo_Edges(const FIntVector& Cells, TFunctionRef<bool(const FIntVector&)> Full, TFunctionRef<void(const FIntVector& From, const FIntVector& To)> Do, TFunction<bool(const FIntVector& At, int32 Axis, int32 Around)> Keep = nullptr);
