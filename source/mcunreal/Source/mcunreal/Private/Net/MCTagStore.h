// Which blocks, items, fluids and creatures belong to which group, as the server says.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCTagStore
{
	TMap<FString, TMap<FString, TArray<int32>>> Registries; // keys as on the wire ("namespace:path")

	void Read(FMCReader& R);
	const TArray<int32>* Find(const FString& Registry, const FString& Tag) const;
	bool Has(const FString& Registry, const FString& Tag, int32 Id) const;
	void Reset() { Registries.Reset(); }
};

extern FMCTagStore GMCTags;