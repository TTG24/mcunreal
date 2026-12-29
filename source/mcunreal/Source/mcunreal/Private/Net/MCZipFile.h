// Reads zip files that lie in memory. They may come from a server, so every number in them is checked.
#pragma once
#include "CoreMinimal.h"

struct FMCZipIn
{
	struct FPart { FString Name; int64 At = 0; int32 Packed = 0, Size = 0, Way = 0; }; TArray<FPart> Parts; bool bZip = false; // At: where its data starts; bZip: it is a zip file at all
	explicit FMCZipIn(const TArray<uint8>& File); const FPart* Find(const TCHAR* Name) const { return Parts.FindByPredicate([Name](const FPart& P) { return P.Name.Equals(Name); }); }
	bool Take(const FPart& P, TArray<uint8>& Out) const; bool Take(const TCHAR* Name, TArray<uint8>& Out) const { const FPart* P = Find(Name); return P && Take(*P, Out); }
private:
	const TArray<uint8>& In; uint32 Num(int64 At, int32 Bytes) const { uint32 V = 0; if (At < 0 || At + Bytes > In.Num()) return 0; while (Bytes--) V = V << 8 | In[At + Bytes]; return V; }
};
