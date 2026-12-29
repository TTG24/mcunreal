// Painting and item frame entity visuals (card Q65): port of c264 client/renderer/entity/PaintingRenderer.java and
// ItemFrameRenderer.java, with m264 world/entity/decoration/{HangingEntity,ItemFrame}.java and the painting folder.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCHangingVisual
{
	static bool Handles(const FString& Type); // "painting", "item_frame", "glow_item_frame"
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out); // extractRenderState + submit of the two renderers
	FVector Position(const FMCEntityRecord& R) const; // the synced AABB centre (HangingEntity.java:74-81), interpolated when moving
};