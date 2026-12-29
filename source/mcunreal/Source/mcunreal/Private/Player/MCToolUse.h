// MCToolUse.h: what an item does to a block when it is used on it: strip wood, scrape copper, till earth, light a fire, wax, shear, feed with bone meal.
#pragma once
#include "CoreMinimal.h"

struct FMCToolUse
{
	bool bSuccess = false, bFail = false, bSwing = false;          // Fail: refused, nothing else is tried
	FString NewBlock; TMap<FString, FString> KeepProps;            // what the block becomes already here, and properties that change; empty: the server says it
	uint32 RelState = 0;                                           // a block that appears beside it: fire
	FString Sound; int32 LevelEvent = 0; bool bChestHalf = false, bHalfSound = false; // the event is an effect of the world; both also for the other half of a double chest
	int32 Consume = -1;                                            // 0, 1: whether the item is used up, -1: as usual
};
struct FMCToolTarget
{
	const struct FMCRuleWorld* World = nullptr; FIntVector Pos = FIntVector::ZeroValue; int32 Face = 1; bool bSneaking = false;
	bool bBlockingIntent = false;                                  // sneaks with a shield in the other hand: tools do not work
	bool bPortalDimension = true;                                  // fire can open a portal here
	FString Transformer;                                           // what a data pack says the item does; empty: as usual, "-": nothing
};
FMCToolUse MCToolUse_On(const FString& Item, const FString& Block, const TMap<FString, FString>& Props, const FMCToolTarget* Target); // names without "minecraft:". Without a target: only for signs, whether the hand swings
