// The commands that the server knows, as a tree of words and values.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCCommandNode
{
	enum { Root, Word, Value, Kinds = 3, Runs = 4, GoesOn = 8, Suggests = 16 }; uint8 Flags = 0; int32 Type = 0, Redirect = 0, ArgTypeId = -1, ContextSetId = 0, SuggestTypeId = -1; TArray<int32> Children; FString Name, RegistryId, Pattern; TArray<FString> SuggestLiterals; // GoesOn: with Redirect instead of Children; ArgTypeId and below: only for values
	bool bHasMin = false, bHasMax = false, bSingleResult = false, bPlayersOnly = false, bFlag = false, bHasPatternError = false; int64 Min = 0, Max = 0; double DMin = 0, DMax = 0; FNbtTag PatternError; // DMin, DMax: for numbers with a point
};
struct FMCCommandTree { TArray<FMCCommandNode> Nodes; int32 RootIndex = 0; void Reset() { Nodes.Empty(); RootIndex = 0; } void Read(FMCReader& R); };
extern FMCCommandTree GMCCommandTree;
