// MCGpuModels.h: the game's side of MCTerrainGpu/MCModelGpu. Entity/MCEntityRender.cpp, World/MCItemModels.cpp (Upload), World/MCParticles.cpp and Render/MCWeather.cpp hand over what they would have made a mesh of.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "MCModelGpu.h" // FMCGpuModelVertex

namespace MCGpuModels
{
	bool On(); // mc.render.gpumodels, read at the start
	// A model with its pose of now. The same picture as MCModel_Emit gives. At = where the pose's zero lies, Unreal units of the world.
	// Layer 0 is drawn before water and glass (solid things and shadows on the ground), layer 1 after them (particles, rain).
	void Model(const mcm::ModelPart& Root, const FMCPose& Pose, const FColor& Tint, uint8 Overlay, double Lift, const FVector2D& Light, UMaterialInterface* Material, const FVector& At);
	void Mesh(const FMCModelMesh& M, UMaterialInterface* Material, const FVector& At, int32 Layer = 0, bool bRays = true, const TSet<uint32>* Foil = nullptr); uint32 QuadKey(const FMCModelMesh& M, int32 A, int32 C); /* Foil: the faces (QuadKey of their first and third corner) that carry the enchantment glint: the realistic look draws it in the surface itself */ // finished triangles, two after each other a quad. bRays: ULTRA traces them (as plain squares, without the holes of their picture: not for particles)
	// The realistic look wants to know where everything was in the last frame, else it leaves ghosts. Who the things handed over next belong to (0: nobody, they count as standing still). Layer 2: the first person hand; casts no shadow, and goes this way only with the look.
	void Who(uint64 Id, int32 Layer = 0);
	// Snow and wetness lie where they fell. Each part of a body remembers from which side the weather came in the last seconds, in its own space: an arm that swings up for a moment does not turn white at once, and what is turned to the wind gets more.
	// FellFor: whose parts MCModel_Emit works on (0: nobody's); Who sets it too. Fell: that way, packed; 0 = nothing falls. FellOn: what it means for a face, 1 (from below) .. 255 (right on it), 0 = not known
	extern uint64 FellFor; uint32 Fell(const void* Part, const FMCPose& Ps); uint8 FellOn(uint32 Way, const float* Normal); bool Falling(FVector3f& From, float& Dt); // From: where it comes from now, the game's axes, Dt: seconds since the last picture in which it fell, 0 if it has stopped; false: nothing lies anywhere
	void FellFace(FMCModelMesh& M, const void* Part, const FMCPose& Ps, const FVector& Normal); // for the four corners that come next into M
	bool OnHead(uint64 Who, const FVector& Sixteenths, FVector& Out); // a point of the head as it was drawn last (Unreal units), in the head's own 1/16 blocks. The first question only orders it: the answer comes with the next picture
	void Each(const TArray<TPair<uint64, int32>>* Of); // for the next Mesh: it holds many small things, each with its key and its number of corners, in their order
	void Me(const FMCModelMesh& M, UMaterialInterface* Material, const FVector& At); // a mesh of the own body, only for the rays of ULTRA
	// What stands still is built once: between Keep(&K) and Keep(nullptr) everything Mesh hands over is remembered as well, places from its At. Play hands it over again, a copy and an addition; false: not possible, build it.
	struct FKept { struct FPart { TWeakObjectPtr<UMaterialInterface> M; TArray<FMCGpuModelVertex> V; }; TArray<FPart> Parts; TArray<FMCGpuModelVertex> Cut; bool bGood = false; };
	void Keep(FKept* K); bool Play(const FKept& K, const FVector& At);
	void Submit(UWorld* World); // once a frame, after everything was handed over
}
