// MCCreativeClicks.h — Q158: carries out the creative-inventory slotClicked calls queued by FMCCreativeScreen.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCCreativeScreen.h"
#include "Gui/MCHudState.h"

// Runs every S.Calls entry (CreativeModeInventoryScreen.java:284-418 slotClicked + AbstractContainerMenu.java:336-557 doClick)
// against GMCHudState.Inventory[46] / CarriedItem, then empties the list.
// Add = MultiPlayerGameMode.handleCreativeModeItemAdd (MultiPlayerGameMode.java:499-503); Slot = the InventoryMenu slot number
// Java passes (CreativeInventoryListener.java:15-17 sends every changed inventory-menu slot; hotbar slot i = 36 + i).
// Drop = handleCreativeModeItemDrop (MultiPlayerGameMode.java:505+).
void MCCreative_Run(FMCCreativeScreen& S, TFunctionRef<void(int32 Slot, const FMCHudState::FSlot& Stack)> Add, TFunctionRef<void(const FMCHudState::FSlot& Stack)> Drop);