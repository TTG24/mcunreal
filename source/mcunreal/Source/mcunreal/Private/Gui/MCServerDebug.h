// MCServerDebug.h: what Java's F3 reads straight from its built-in server. The own server sends it (tools/ownserver F3Values.java; with -mcpaper the plugin in tools/serverdebug)
// that sends these four times a second while F3 is open. Remote servers never send them, as in Java.
#pragma once

#include "CoreMinimal.h"

class UMCConnection; class FMCReader;

struct FMCServerDebug
{
	float TickMs = 0; bool bSprinting = false; int32 Chunks = 0; FString Entities; bool bSpawns = false; int32 SpawnChunks = 0; TArray<TPair<FString, int32>> Spawns;
	TArray<TPair<FString, FString>> Generation; bool bChunk = false; int64 Inhabited = 0; int32 Heights[6] = {}; int32 Radius = 0; TArray<uint8> Status; // columns by x, then z; index into LevelLoadingScreen.COLORS, 255 none
	bool Fresh() const;                                  // came within the last seconds, from the own server
	void Tick(UMCConnection& C, bool bWanted); void Read(UMCConnection& C, FMCReader& R); void Reset() { bAsked = false; At = 0; }
	static uint32 StatusColor(uint8 S);
private:
	bool bAsked = false; double At = 0;
};
extern FMCServerDebug GMCServerDebug;
