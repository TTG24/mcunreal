// Client prediction of item-on-block use for tools and tool-like items, from m264.
// NOTE: this snapshot has no AxeItem/ShovelItem/HoeItem classes — tool block transforms are the
// data-driven BLOCK_TRANSFORMER component (Item.useOn -> BlockTransformer.transformBlock,
// Item.java :192-196; tables bootstrapped in BlockTransformers.java :38-90).
#pragma once

#include "CoreMinimal.h"

struct FMCToolUse
{
	bool bSuccess = false;
	bool bFail = false;               // InteractionResult.FAIL: no swing, and the item's own use does not follow (Minecraft.java :1879-1881)
	bool bSwing = false;              // SwingSource.PREDICTED on Success -> client swings (Minecraft.java :1868-1872, InteractionResult.java :11-13)
	FString NewBlock;                 // namespace-stripped id replacing the clicked block; empty = block unchanged (state props may still change via KeepProps)
	TMap<FString, FString> KeepProps; // block state properties to carry onto / set on the new state
	uint32 RelState = 0;              // state set at pos.relative(face) (fire), 0 = none
	FString Sound;                    // full sound event id ("minecraft:..."), empty = none
	int32 LevelEvent = 0;             // levelEvent the client itself runs at the block (3003/3004/3005), 0 = none; those the server sends to everybody are not listed here
	bool bChestHalf = false;          // the event runs at the other half of a double copper chest too
	int32 Consume = -1;               // a data pack's consume_on_use: 1 = one less when the stack can hold more than one, 0 = none; -1 = as the item does by itself
	bool bHalfSound = false;          // ... and the sound a second time (HoneycombItem.java :84-89)
};

struct FMCToolTarget // UseOnContext
{
	const struct FMCRuleWorld* World = nullptr;
	FIntVector Pos = FIntVector::ZeroValue; int32 Face = 1; // Direction ordinal
	bool bSneaking = false;         // isSecondaryUseActive
	bool bBlockingIntent = false;   // BlockTransformer.playerHasBlockingItemUseIntent (:120-131)
	bool bPortalDimension = true;   // BaseFireBlock.inPortalDimension: overworld or nether
	FString Transformer;            // the stack's BLOCK_TRANSFORMER: "minecraft:axe"; "-" = taken away; empty = the item's own
};

// Item/Block: namespace-stripped ids. Props: clicked block state properties ("lit", "age", "waterlogged", "eye"...).
// Target null: only the sign branch (MCPActSignUse).
FMCToolUse MCToolUse_On(const FString& Item, const FString& Block, const TMap<FString, FString>& Props, const FMCToolTarget* Target);
