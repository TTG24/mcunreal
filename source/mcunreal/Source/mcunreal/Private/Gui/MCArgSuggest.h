#pragma once

#include "CoreMinimal.h"
#include "Gui/MCCommandParse.h"   // FMCParseResult
#include "Gui/MCCommandSuggest.h" // FMCCommandSuggest

// The listSuggestions methods of the command argument types (net/minecraft/commands/arguments), by the wire id of SerializableArgumentTypes.java.
// Remain: the typed text from the start of the argument to the cursor. Out: suggestions, not sorted. Off: where in Remain they start
// (SuggestionsBuilder.createOffset). False = this type is not known here, the server has to be asked.
bool GMC_SuggMatchesSubStr(const FString& Pattern, const FString& Input, int32 Index = 0); // SuggestionContext.matchesSubStr, both lower case
bool GMC_ArgSuggest(int32 ArgTypeId, const FString& Remain, bool bPlayersOnly, TArray<FString>& Out, int32& Off);

// The client side of CommandDispatcher.getCompletionSuggestions (SuggestionBox.java:190-192, shared by the chat and
// the command block screen): the children of the node before the cursor suggest here — literal children by prefix,
// GMC_ArgSuggest per argument, selector tooltips — then merged, sorted and deduped into Out (Items/Tips/Start/Length
// in Command's coordinates). True = the server has to be asked (an ask_server child or an argument type this client
// can not work out); its answer replaces the list. Command: the input up to the cursor, the leading '/' optional
// (CommandSuggestions.java:222-226, the command block screen allows text without one); Cursor: the cursor position
// in Command; Parse: the parse of the slashless text, node positions do not count the slash.
bool MCSugg_Local(const FString& Command, int32 Cursor, const FMCParseResult& Parse, FMCCommandSuggest& Out);
