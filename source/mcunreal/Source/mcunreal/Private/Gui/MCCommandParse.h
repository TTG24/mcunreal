// MCCommandParse.h: reads a command while it is typed: which part is which word or value of the tree that the server sent, where it goes wrong and why, and what could follow.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCCommandTree.h"

struct FMCParseNode { int32 Start = 0, End = 0; uint8 Kind = 1; FString Text; int32 NodeIndex = -1, ArgTypeId = -1; };                                     // a word (1) or a value (2)
struct FMCParseResult { TArray<FMCParseNode> Nodes; int32 StopPos = 0, StopNode = -1; bool bHasError = false; FString Error; int32 ErrorPos = -1; TArray<FString> Usage; }; // Stop: how far it could be read, and up to which part of the tree
void GMC_ParseCommand(const FMCCommandTree& Tree, const FString& Command, FMCParseResult& Out, bool bSlash = false); // without the slash; bSlash: there was one, positions in messages count it
bool GMC_ArgReads(int32 ArgTypeId, const FString& Text);                                                              // whether a value of this kind stands at the start of it
bool GMC_IsPlain(TCHAR C);                                                                                          // may stand in a word without quotes
FString GMC_Pointed(const FString& Why, const FString& Text, int32 At);                                                // the message, with the last letters before the place that is wrong
