// Changes the whole picture: how spiders and creepers see.
#pragma once
#include "CoreMinimal.h"

class UMaterialInterface;

namespace MCPostEffects
{
	void SetActive(const TArray<FString>& InIds);
	const TArray<FString>& GetActive();

	UMaterialInterface* GetSpectatorMaterial();
}