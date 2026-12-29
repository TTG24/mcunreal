// MCSectionGraph.h: which 16x16x16 sections can be seen from the camera: VisGraph + SectionOcclusionGraph of the 26.4 client. Unreal hides covered chunks itself;
// this one feeds the F3 numbers and the debug views chunk_section_paths, chunk_section_visibility and chunk_section_octree.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;

struct FMCSectionNode { FIntVector Pos = FIntVector::ZeroValue; uint8 Source = 0, Dirs = 0; int32 Step = 0; uint64 Vis = ~0ull; bool bFilled = false; }; // direction bits in Java's order: down up north south west east
struct FMCViewPlanes { FVector Eye = FVector::ZeroVector; FVector N[4]; int32 Test(const FVector& Lo, const FVector& Hi) const; }; // Minecraft axes, blocks. 0 outside, 1 partly, 2 inside
// Camera.createCullFrustum (Camera.java:198-212) + Frustum.isVisible (Frustum.java:91-94): the four sides plus the near (0.05) and far (depthFar :94) plane.
struct FMCCullFrustum : FMCViewPlanes { FVector Fwd = FVector(0, 0, 1); double Near = 0.05, Far = 0.0; bool IsVisible(const FVector& Lo, const FVector& Hi) const; bool HasPoint(const FVector& P) const; };
struct FMCOctNode { FVector Lo, Hi; int32 Depth = 0, Size = 1; bool bFull = false, bClose = false; };

class APlayerController;
const FMCCullFrustum& MCView_CullFrustum(const APlayerController* PC); // Camera.getCullFrustum of this frame, worked out once per frame
FMCViewPlanes MCDebug_ViewPlanes(const APlayerController* PC, const FVector& EyeMC); // the four sides of the cull frustum, from another eye

namespace MCSectionGraph
{
	bool CanSee(const FMCSectionNode& N, int32 A, int32 B); // facesCanSeeEachother
	const TMap<FIntVector, FMCSectionNode>& Update(const UMCConnection& C, const UMCWorldManager& W, const FMCViewPlanes& View); // found again when the camera changes its section or a chunk changes
	void Counts(const FMCViewPlanes& View, int32& Rendered, int32& Total);
	void Columns(const FMCViewPlanes& View, TSet<FIntPoint>& Out); // the chunk columns (x, z) of the visible sections
	void Octree(const FMCViewPlanes& View, TArray<FMCOctNode>& Out); // Octree.visitNodes(.., 32)
}
