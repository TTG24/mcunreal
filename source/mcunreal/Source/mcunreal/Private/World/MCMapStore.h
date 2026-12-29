// The maps that the server has sent, and how they are drawn in hands and frames.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"
#include "World/MCItemModels.h"

struct FMCMapDecoration { FString Sprite; int8 X = 0, Y = 0, Rot = 0; bool bRenderOnFrame = false, bHasName = false; FNbtTag Name; }; // X, Y: half pixels from the middle; Rot: sixteenths of a turn
struct FMCMap
{
	uint8 Scale = 0; bool bLocked = false; int32 Id = -1, Revision = 0; TArray<uint8> Colors; TArray<FMCMapDecoration> Decorations; // Colors: 128 x 128, from the top left; Revision: grows with every change
	FMCMap() { Colors.SetNumZeroed(128 * 128); }
};
void MCMap_Read(FMCReader& R);
const FMCMap* MCMap_Find(int32 Id);
void MCMap_Pixels(const FMCMap& M, TArray<FColor>& Out);
void MCMap_Content(const FMCMap& Map, const FMCPose& P, const FVector2D& Light, bool bInFrame, FMCItemMeshes& Out); // one unit of the pose is one pixel; bInFrame: without the marks that only a held map has
