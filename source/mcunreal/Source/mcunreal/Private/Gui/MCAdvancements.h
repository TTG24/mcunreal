// What the player has achieved: the tree the server sends and how far each part is done.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

struct FMCAdvancements
{
	struct FEntry
	{
		FString Id;
		FString Parent;
		bool bDisplay = false;
		FMCRichText Title;
		FMCRichText Description;
		int32 IconItem = 0;
		FString Background;
		int32 Type = 0;
		bool bToast = false;
		bool bHidden = false;
		float X = 0, Y = 0;
		TArray<TArray<FString>> Requirements;
		TMap<FString, int64> Done;
	};

	TMap<FString, FEntry> All;
	TArray<FString> NewToasts;

	bool Read(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text, TFunctionRef<bool(FMCReader&, int32& ItemId)> ReadIcon);
	bool IsDone(const FEntry& E) const;
	float Percent(const FEntry& E) const;
	void Reset() { All.Reset(); NewToasts.Reset(); }
};