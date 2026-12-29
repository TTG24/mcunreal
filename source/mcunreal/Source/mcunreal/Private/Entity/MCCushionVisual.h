// FMCCushionVisual: the cushion entity, porting CushionRenderer.java (extractRenderState + submit),
// CushionRenderState.java, CushionModel.java and the Cushion.java synced colour (DATA_COLOR, default WHITE).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCCushionVisual
{
	std::unique_ptr<mcm::Model> Model;  // Built lazily in Emit: mcm::MakeModel("CushionModel", "cushion#main"), null when unknown (CushionRenderer.java:28, ModelLayers.java:84)

	static bool Handles(const FString& Type);
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out); // extractRenderState + submit of CushionRenderer.java:31-47
};