// MCDisplayVisual.h: blocks, items and texts that a server puts anywhere in the world (holograms): how they glide from one shape into the next, and how they look.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCDisplayVisual
{
	static bool Handles(const FString& Type);
	void Tick(const FMCEntityRecord& R);
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);
private:
	struct FShape { FVector Move = FVector::ZeroVector, Size = FVector::OneVector; FQuat First = FQuat::Identity, Last = FQuat::Identity; int32 Solid = -1, Paper = 0x40000000; }; // First, Last: turned after and before it is sized; Solid: how solid the text is, a byte
	static FShape Between(const FShape& A, const FShape& B, float T);
	void Text(const FMCVisualCtx& Ctx, FMCPose P, const FShape& S, const FVector2D& Light, FMCItemMeshes& Out) const;
	FShape From, To; int32 Age = 0, Lasts = 0; int64 Began = MIN_int32; float Done = 0; bool bAny = false; // Done: how far it had come when it was last drawn
};
