// MCItemTooltip.h — Q191: the tooltip lines of an item stack.
// Port of ItemStack.getTooltipLines (m264/net/minecraft/world/item/ItemStack.java:865-876)
// and addDetailsToTooltip (:878-955), with every TooltipProvider component in source order.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"

// ItemStack.java:865-876: display = getOrDefault(TOOLTIP_DISPLAY, DEFAULT); if (!creative && display.hideTooltip())
// the stack shows nothing (the OP_NBT_WARNING branch is dead here: Item.java:383-385 shouldPrintOpWarning is false,
// and the BlockItem override at :180-188 needs a player, which a player-less client tooltip never has).
// Otherwise the first line is getStyledHoverName (:836-843: rarity colour, italic only for a real CUSTOM_NAME)
// followed by addDetailsToTooltip (:878-955). RegName(Registry, Id) resolves a wire id to "namespace:path".
// bHasPlayer = Java's player != null gate (:947-949 DISABLED_ITEM_TOOLTIP); false only for the crossbow sub-tooltip (ChargedProjectiles.java:124).
TArray<FMCRichText> MCItemTooltip_Lines(const FMCHudState::FSlot& S, bool bAdvanced, bool bCreative, TFunctionRef<FString(const TCHAR* Registry, int32 Id)> RegName, bool bHasPlayer = true);

// The colour of a potion, 0xRRGGBB or -1 for the default; Custom = (effect id, amplifier) of the visible custom effects.
int32 MCPotion_Color(int32 PotionId, const TArray<FIntPoint>& Custom = TArray<FIntPoint>());
