// MCThingVisual.h: everything in the world that is no creature and no dropped item: boats and carts, frames and paintings, arrows, displays, hooks, cushions.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCCushionVisual.h"
#include "Entity/MCDisplayVisual.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCHangingVisual.h"
#include "Entity/MCObjectVisual.h"
#include "Entity/MCVehicleVisual.h"
#include "Entity/MCMobMemory.h"

struct FMCThingVisual
{
	TUniquePtr<FMCVehicleVisual> Vehicle; TUniquePtr<FMCObjectVisual> Object; TUniquePtr<FMCHangingVisual> Hanging; TUniquePtr<FMCDisplayVisual> Display; TUniquePtr<FMCCushionVisual> Cushion; bool bFishing = false, bOminous = false; FString Type; // one of them
	FVector Pos = FVector::ZeroVector, PosO = FVector::ZeroVector; FMCSlide Yaw, Pitch; float EyeHeight = 0, ShadowRadius = 0; int32 Age = 0, Sections = 0; // Age 0: no tick yet
	MCGpuModels::FKept Kept; uint32 KeptKey = 0; double KeptUntil = 0; TArray<FString> Glints; FVector BoxLo = FVector::ZeroVector, BoxHi = FVector::ZeroVector; uint32 BoxOf = 0; bool bBox = false; // what hangs on a wall is built once and kept until something about it changes

	static TSharedPtr<FMCThingVisual> Create(const FString& Type); // null: nothing to draw
	void Tick(const FMCEntityRecord& R, const FMCPhysWorld& World); void Emit(const FMCVisualCtx& C, FMCItemMeshes& Out); FVector Place(float Pt) const { return FMath::Lerp(PosO, Pos, (double)Pt); }
	bool Replay(const FMCVisualCtx& C, uint32 Look, const FVector& At); void Keep(const FMCVisualCtx& C, const FMCItemMeshes& M, bool bBurns); // Replay: draws what was kept, false when it has to be built anew
};
