// What the smithing table shows in its empty slots, and the map on the cartography table.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCSlotHint { TArray<FString> Icons; int32 Ticks = 0, At = 0; void Tick(const TArray<FString>& New); void Draw(FMCGuiList& L, int32 X, int32 Y, float Partial) const; }; // what an empty slot is for, one picture after the other
struct FMCSmithingScreen
{
	FMCSlotHint Hints[3]; void Tick(const FString& Template); void Draw(FMCGuiList& L, int32 Left, int32 Top, const bool (&Filled)[3], float Partial) const; // Template: the item in the first slot; the others follow from it
	static int32 WornAt(int32 ItemId); // where the figure beside it has the result: 1 in the other hand, 2 feet to 5 head
};
enum class EMCMapWork : uint8 { None, Copy, Grow, Lock }; // what the second slot does with the map
void MCCartography_Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MapId, bool bFilledMap, EMCMapWork Work);
