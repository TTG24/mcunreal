#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

// Tag sync: body of ClientboundUpdateTagsPacket (ClientboundUpdateTagsPacket.java:14-20) ->
// TagNetworkSerialization.NetworkPayload.STREAM_CODEC (TagNetworkSerialization.java:61-68).
// Map registry name -> tag name -> network ids, exactly as the packet sends them.
struct FMCTagStore
{
	TMap<FString, TMap<FString, TArray<int32>>> Registries; // keys as on the wire ("namespace:path")

	void Read(FMCReader& R);
	const TArray<int32>* Find(const FString& Registry, const FString& Tag) const;
	bool Has(const FString& Registry, const FString& Tag, int32 Id) const;
	void Reset() { Registries.Reset(); }
};

extern FMCTagStore GMCTags;