// The own world, open to others in the same network: the server listens and calls out by itself.
#pragma once
#include "CoreMinimal.h"

struct FMCLanShare { bool bIsOpen = false; int32 Port = -1; bool Start(int32 At); void Stop() { bIsOpen = false; Port = -1; } }; extern FMCLanShare GMCLanShare;
bool MCLocalPortFree(int32 Port);                                              // nobody listens there
FString MCLocalConsole(int32 Port, const char* Password, const char* Command); // one command to the console of a server on this computer; empty: no answer. Waits for it
