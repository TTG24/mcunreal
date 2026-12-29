// What the player can change in a world while it is played: read from the world, and told to it.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
struct FMCWorldSettings { int32 Difficulty = 2, Mode = 0, OwnMode = 0, Port = 0; bool bLocked = false, bCommands = false, bShared = false, bGuests = false, bForced = true; }; // Mode: what new players get; bShared: open to the local network; bGuests: may they use commands; bForced: everyone plays Mode
namespace MCOwnWorld
{
	bool IsHere(); // played in a world of this computer, not on a server
	FMCWorldSettings Read(const UMCConnection& C, int32 Difficulty, bool bLocked);
	void Apply(UMCConnection& C, const FMCWorldSettings& Was, const FMCWorldSettings& Now);
	void Tick(UMCConnection* C); void Left(); // Left: the world is closed
	const TCHAR* ModeName(int32 Mode); int32 FreePort(int32 Wanted = 0); // -1: it is taken; 0: any
}
