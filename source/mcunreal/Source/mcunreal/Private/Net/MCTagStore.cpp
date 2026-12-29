#include "Net/MCTagStore.h"

FMCTagStore GMCTags;

// Identifier.STREAM_CODEC = STRING_UTF8 (Identifier.java:20); ResourceKey.REGISTRY_STREAM_CODEC = same (ResourceKey.java:15-16).
static FString AddNamespace(const FString& Name)
{
	return Name.Contains(TEXT(":")) ? Name : FString(TEXT("minecraft:")) + Name;
}

// ClientboundUpdateTagsPacket.STREAM_CODEC (ClientboundUpdateTagsPacket.java:16-20):
// map: VarInt registry count, then per registry Identifier key + NetworkPayload.
// No Component appears anywhere in this codec chain (NetworkPayload is Identifier->IntList only).
void FMCTagStore::Read(FMCReader& R)
{
	const int32 RegistryCount = R.ReadVarInt(); // ByteBufCodecs.readCount = VarInt (ByteBufCodecs.java:429-430)
	for (int32 i = 0; i < RegistryCount && R.Remaining() > 0; ++i)
	{
		const FString Registry = R.ReadUtf(); // ResourceKey.REGISTRY_STREAM_CODEC = Identifier "namespace:path"
		TMap<FString, TArray<int32>>& Tags = Registries.FindOrAdd(Registry);
		Tags.Reset(); // a packet replaces the registries it names

		const int32 TagCount = R.ReadVarInt(); // NetworkPayload map count (TagNetworkSerialization.java:64-68)
		for (int32 t = 0; t < TagCount && R.Remaining() > 0; ++t)
		{
			const FString Tag = R.ReadUtf(); // tag Identifier
			const int32 IdCount = R.ReadVarInt(); // ID_LIST_STREAM_CODEC = VAR_INT collection (TagNetworkSerialization.java:63)
			TArray<int32>& Ids = Tags.Add(Tag);
			Ids.Reset(IdCount > 0 ? IdCount : 0);
			for (int32 j = 0; j < IdCount && R.Remaining() > 0; ++j)
			{
				Ids.Add(R.ReadVarInt());
			}
		}
	}
}

const TArray<int32>* FMCTagStore::Find(const FString& Registry, const FString& Tag) const
{
	const TMap<FString, TArray<int32>>* Found = Registries.Find(AddNamespace(Registry));
	return Found ? Found->Find(AddNamespace(Tag)) : nullptr;
}

bool FMCTagStore::Has(const FString& Registry, const FString& Tag, int32 Id) const
{
	const TArray<int32>* Ids = Find(Registry, Tag);
	return Ids && Ids->Contains(Id);
}