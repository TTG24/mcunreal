// MCRecipeSync.h: what the server says about the stonecutter and the loom.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCStonecutterEntry { TArray<int32> ItemIds; FString TagName; int32 ResultItemId = -1, ResultCount = 1; bool Takes(int32 Item) const; }; // the items it takes, or a tag that names them
bool MC_RecipeSkipTemplate(FMCReader& R, int32& Item, int32& Count); // an item in a recipe; in MCConnection.cpp

class FMCRecipeSync
{
public:
	static void Read(FMCReader& R); static int32 SyncGeneration();                                             // the last one grows with every new list
	static TArray<const FMCStonecutterEntry*> StonecutterFor(int32 Item);                                     // in the order of its buttons
	static TArray<FString> LoomPatternsFor(int32 PatternItem, const TArray<uint8>* Patch = nullptr);          // -1: without such an item; Patch: what is special about this one
};
