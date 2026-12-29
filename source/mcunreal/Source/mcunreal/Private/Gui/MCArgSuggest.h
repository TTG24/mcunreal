// What this side knows of what can come next in a command, without asking the server.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCCommandHelp.h"

bool MCSugg_Fits(const FString& Written, const FString& Name); // the name, or one of its parts after . _ or /, begins with that
bool MCSugg_Local(const FString& Command, int32 Cursor, const FMCParseResult& Parse, FMCCommandHelp& Out); // Command: up to the cursor; true: the server has to be asked too
