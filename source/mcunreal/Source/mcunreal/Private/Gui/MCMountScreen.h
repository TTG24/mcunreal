// MCMountScreen.h — Q28: horse/donkey/mule/llama and nautilus inventory screens (c264/net/minecraft/client/gui/screens/inventory/
// AbstractMountInventoryScreen.java, HorseInventoryScreen.java, NautilusInventoryScreen.java; menus m264/net/minecraft/world/
// inventory/AbstractMountInventoryMenu.java, HorseInventoryMenu.java, NautilusInventoryMenu.java). Cites in MCMountScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCMountSlot
{
    int32 X = 0, Y = 0;    // menu slot x, y relative to leftPos/topPos (Slot ctor args, e.g. HorseInventoryMenu.java:22)
    FString EmptyIcon;     // ArmorSlot.getNoItemIcon() sprite id; plain Slot.getNoItemIcon() is null -> empty (Slot.java:84-86)
    bool bActive = true;   // Slot.isActive(): true for plain Slot (Slot.java:100-102), overridden by ArmorSlot (ArmorSlot.java:51-53)
};

struct FMCMountInput
{
    bool bNautilus = false;          // NautilusInventoryMenu vs HorseInventoryMenu (NautilusInventoryScreen.java:10 vs HorseInventoryScreen.java:12)
    int32 InventoryColumns = 0;      // AbstractMountInventoryScreen.inventoryColumns (AMIS.java:14,19)
    bool bCanUseSaddle = false;      // mount.canUseSlot(EquipmentSlot.SADDLE) (HorseInventoryMenu.java:25; NautilusInventoryMenu.java:21)
    bool bCanUseArmor = false;       // mount.canUseSlot(EquipmentSlot.BODY) (HorseInventoryMenu.java:34; NautilusInventoryMenu.java:27)
    bool bCanEquipSaddle = false;    // horse.is(EntityTypeTags.CAN_EQUIP_SADDLE), horse menu only (HorseInventoryMenu.java:25)
    bool bCanWearHorseArmor = false; // horse.is(EntityTypeTags.CAN_WEAR_HORSE_ARMOR), horse menu only (HorseInventoryMenu.java:34)
    bool bLlama = false;             // horse instanceof Llama (HorseInventoryMenu.java:28,34)
};

void MCMount_Draw(FMCGuiList& L, int32 Left, int32 Top, const FMCMountInput& In);
void MCMount_Slots(const FMCMountInput& In, TArray<FMCMountSlot>& Out);