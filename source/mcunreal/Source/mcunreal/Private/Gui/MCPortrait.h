// MCPortrait.h: a figure in a page (the player, a mount, the book of the enchanting table). It is drawn again only when something about it changed.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Entity/MCModelDraw.h"
#include "World/MCItemModels.h"

struct FMCPortrait
{
	using FEmit = TFunctionRef<bool(const FMCPose& Outer, const float* Turn, FMCItemMeshes& Out)>; // Turn: body, head, pitch in degrees
	explicit FMCPortrait(const TCHAR* InName) : Name(InName) {}
	void Watch(FMCGuiList& L, const FIntRect& At, int32 Scale, float Size, float Lift, const FVector2D& Mouse, float High, float Eyes, uint32 Stamp, bool bHeadLevel, FEmit Emit); // it looks at the mouse; High, Eyes: how tall it is and where its eyes are
	void Stand(FMCGuiList& L, const FIntRect& At, int32 Scale, float Size, float Lift, float Roll, float Pitch, uint32 Stamp, const FVector3f& Turn, FEmit Emit);                  // it stands still; Roll, Pitch in degrees
private:
	void Show(FMCGuiList& L, const FIntRect& At, int32 Scale, uint32 Stamp, const FMCPose& Pose, const FVector3f& Turn, FEmit Emit);
	FString Name; uint32 Had = 0; bool bDrawn = false;
};
