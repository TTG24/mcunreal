// MCEntityEyes.h: the eye that looks at the creatures and things, and what it can see of them.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCCullFrustum;
namespace MCEyes
{
	bool See(const UWorld* World, FMCVisualCtx& C, float* Yaw = nullptr); // sets where the eye is and how it is turned; false: there is none
	FVector2D LightAt(const UWorld* World, const FVector& P);             // block and sky light a block above, times 16
	void Box(const FMCEntityRecord& R, const FString& Type, const FVector& At, FVector& Lo, FVector& Hi); // around everything that is drawn of it
	bool InView(const FMCEntityRecord& R, const FString& Type, const FVector& At, float Pt, const FMCCullFrustum& Cull, const FVector* From, bool bFlat); // From: a shulker still comes from there; bFlat: a display without a size, always drawn
}
