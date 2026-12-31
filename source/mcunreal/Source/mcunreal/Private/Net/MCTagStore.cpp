#include "Net/MCTagStore.h"

FMCTagStore GMCTags;

static FString AddNamespace(const FString& Name)
{
	return Name.Contains(TEXT(":")) ? Name : FString(TEXT("minecraft:")) + Name;
}

void FMCTagStore::Read(FMCReader& R) // for each registry all its groups anew
{
	++Stamp; for (int32 Left = R.ReadVarInt(); Left > 0 && R.Remaining() > 0; --Left)
	{
		auto& Groups = Registries.FindOrAdd(R.ReadUtf()); Groups.Reset();
		for (int32 More = R.ReadVarInt(); More > 0 && R.Remaining() > 0; --More) { TArray<int32>& Ids = Groups.Add(R.ReadUtf()); const int32 Num = FMath::Clamp(R.ReadVarInt(), 0, R.Remaining()); Ids.Reserve(Num); for (int32 I = 0; I < Num; ++I) Ids.Add(R.ReadVarInt()); }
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