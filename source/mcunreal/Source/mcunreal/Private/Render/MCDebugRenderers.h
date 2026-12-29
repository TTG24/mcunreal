// The developer drawings of c264 renderer/debug that hang on the switches -MC_DEBUG_ENABLED -MC_DEBUG_<NAME> (SharedConstants.java): PATHFINDING, NEIGHBORSUPDATE,
// EXPERIMENTAL_REDSTONEWIRE_UPDATE_ORDER, STRUCTURES, VILLAGE_SECTIONS, BRAIN, POI, BEES, RAIDS, GOAL_SELECTOR, GAME_EVENT_LISTENERS, BREEZE_MOB, ENTITY_BLOCK_INTERSECTION.
// Their values are GMCDebugValues (Net/MCDebugValues.h). Without the switches nothing is asked for and nothing is drawn.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

struct FMCGizmoDraw // Gizmos.java for one frame. Positions are Minecraft x, y, z in blocks, colours ARGB.
{
	FVector Cam, Fwd, Rt, Up, Base; double Half = 0.0; // Unreal axes, cm; Base = the camera in the mesh
	FMCModelMesh Shapes, Texts;
	bool Begin(UWorld* W); // false: there is no camera
	void Fill(const FVector& Lo, const FVector& Hi, uint32 Argb);
	void Stroke(const FVector& Lo, const FVector& Hi, uint32 Argb);
	void Line(const FVector& Start, const FVector& End, uint32 Argb);
	void Arrow(const FVector& Start, const FVector& End, uint32 Argb);
	void Circle(const FVector& At, double Radius, uint32 Argb);
	void Text(const FString& S, const FVector& At, uint32 Argb, float Scale, bool bOnTop, float Left = -1.0f); // Left: Style.adjustLeft, below 0 = centred
	void End(UWorld* W, int32 Slot); // Slot: 0 the debug renderers, 1 the game test markers
private:
	FVector Ue(const FVector& P) const { return (FVector(P.X, P.Z, P.Y) * 100.0 - Cam) * (255.0 / 256.0); } // a little closer to the eye than the blocks, as Java's line layering
	void Quad(FMCModelMesh& M, const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Argb);
};

void MCDebugRenderers_Draw(UWorld* W, float Partial); // once per frame, from MCBlockFx::Draw
