// MCMenuRules.h: the client copy of the container menus (m264 world/inventory/*Menu.java, Slot.java and its subclasses).
// It works on the live slots of the open screen (MCScreen_GetSlot) and GMCScr.Carried, exactly as the Java client runs AbstractContainerMenu.clicked
// before it sends the click (MultiPlayerGameMode.handleContainerInput). What may go where comes from the components of the stack (patch over item default),
// the synced tags and the recipe property sets of the server, not from item names.
// Results: anvil, grindstone, loom, stonecutter and trades are worked out here as in Java; crafting, smithing, cartography and enchanting only by the server.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

class UMCConnection;

// Network ids of the component types used here (DataComponents.java registration order = GCompTypes index).
enum EMCComp : int32
{
	MCC_MAX_STACK_SIZE = 1, MCC_MAX_DAMAGE = 2, MCC_DAMAGE = 3, MCC_UNBREAKABLE = 4, MCC_CUSTOM_NAME = 6, MCC_ENCHANTMENTS = 13, MCC_REPAIR_COST = 19, MCC_EQUIPPABLE = 32, MCC_REPAIRABLE = 33, MCC_STORED_ENCHANTMENTS = 46, MCC_DYE = 47,
	MCC_MAP_ID = 49, MCC_BUNDLE_CONTENTS = 53, MCC_PROVIDES_BANNER_PATTERNS = 68, MCC_BANNER_PATTERNS = 75, MCC_BEES = 80, MCC_COOKING_FUEL = 86, MCC_BREWING_FUEL = 87
};

// ---- ItemStack ----
bool MCMenu_SameItem(const FMCHudState::FSlot& A, const FMCHudState::FSlot& B); // isSameItemSameComponents; the order of the patch entries does not matter
bool MCMenu_Matches(const FMCHudState::FSlot& A, const FMCHudState::FSlot& B);  // ItemStack.matches: also the count
bool MCMenu_Has(const FMCHudState::FSlot& S, int32 Comp);
bool MCMenu_PatchValue(const TArray<uint8>& Patch, int32 Comp, TArray<uint8>& Out, bool& bGone); // the bytes a patch gives a component, or that it takes the component away; false: it says nothing about it
int32 MCMenu_MaxStack(const FMCHudState::FSlot& S);                             // getMaxStackSize

// ---- RecipePropertySet: the first part of ClientboundUpdateRecipesPacket. R is a copy of the packet reader. ----
void MCMenu_ReadPropertySets(FMCReader R);
bool MCMenu_PropertySet(const TCHAR* Name, int32 ItemId); // Name without namespace: "smithing_base", "brewing_reagent", ...

// ---- slots of the open menu ----
bool MCMenu_MayPlace(int32 Slot, const FMCHudState::FSlot& S);
bool MCMenu_MayPickup(int32 Slot);
int32 MCMenu_SlotMax(int32 Slot, const FMCHudState::FSlot& S); // Slot.getMaxStackSize(stack)
bool MCMenu_CanTakeForPickAll(int32 Slot);
bool MCMenu_MoveItemStackTo(FMCHudState::FSlot& Stack, int32 Start, int32 End, bool bBackwards);

// AbstractContainerMenu.doClick. Input = ContainerInput ordinal. The caller compares the slots and sends the packet.
void MCMenu_DoClick(int32 Slot, int32 Button, int32 Input, UMCConnection* Conn);
void MCMenu_SlotsChanged(); // what slotsChanged does on the client; the trade list calls it too after it moved the payment
void MCMenu_ButtonResult(); // the result after a pattern or recipe button of loom and stonecutter
void MCMenu_AnvilNamed();   // the result after a new name in the anvil
bool MCMenu_CostTest(const FMCHudState::FSlot& Cost, const FMCHudState::FSlot& S); // ItemCost.test
