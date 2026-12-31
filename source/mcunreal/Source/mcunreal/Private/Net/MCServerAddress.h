// What a player types for a server: a name or a number, perhaps with a port.
#pragma once
#include "CoreMinimal.h"

bool MCServerAddress_Parse(const FString& Input, FString& Host, uint16& Port);                                // false: that is none; Host is a name then that nobody can have
bool MCServerAddress_Resolve(const FString& Host, uint16 Port, FString& OutIp, uint16& OutPort);              // asks the name servers, also where the game under that name really runs. Takes its time: never on the game thread
