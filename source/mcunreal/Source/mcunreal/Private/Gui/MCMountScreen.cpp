// MCMountScreen.cpp — Q28. Vanilla cites (26.4 sources):
//   AbstractMountInventoryScreen.java c264/net/minecraft/client/gui/screens/inventory/ (AMIS)
//   HorseInventoryScreen.java         same package                                      (HIS)
//   NautilusInventoryScreen.java      same package                                      (NIS)
//   AbstractContainerScreen.java      same package                                      (ACS)
//   Screen.java                       c264/net/minecraft/client/gui/screens/            (SC)
//   AbstractMountInventoryMenu.java   m264/net/minecraft/world/inventory/               (AMM)
//   HorseInventoryMenu.java           same package                                      (HIM)
//   NautilusInventoryMenu.java        same package                                      (NIM)
//   AbstractContainerMenu.java        same package                                      (ACM)
//   Slot.java / ArmorSlot.java        same package                                      (SL / ASL)
#include "Gui/MCMountScreen.h"

void MCMount_Draw(FMCGuiList& L, int32 Left, int32 Top, const FMCMountInput& In)
{
    // AMIS.extractBackground (AMIS.java:24-42) in vanilla order. super.extractBackground (AMIS.java:25) is Screen.extractBackground
    // (no ACS override): fillGradient(0, 0, width, height, -1072689136, -804253680) (SC.java:446-459); it needs screen size, not in the struct.
    // Background texture blit (AMIS.java:26-28): xo = (width - imageWidth) / 2, yo = (height - imageHeight) / 2 (AMIS.java:26-27) are the
    // Left/Top args here; imageWidth x imageHeight = 176x166 (ACS.java:90-92, 3-arg ctor default) from a 256x256 texture (AMIS.java:28).
    // horse.png for horse/donkey/mule/llama (HIS.java:15), nautilus.png for nautilus (NIS.java:12).
    L.Texture(In.bNautilus ? TEXT("textures/gui/container/nautilus.png") : TEXT("textures/gui/container/horse.png"), Left, Top, 0, 0, 176, 166, 256, 256); // AMIS.java:28; HIS.java:15, NIS.java:12
    // Chest slots sprite (AMIS.java:29-31): only when inventoryColumns > 0 and the screen has one; nautilus returns null (NIS.java:29-31),
    // horse uses container/horse/chest_slots (HIS.java:14,32-34). blitSprite(pipeline, id, spriteW=90, spriteH=54, u=0, v=0, x=xo+79, y=yo+17, w=inventoryColumns*18, h=54).
    if (!In.bNautilus && In.InventoryColumns > 0)
        L.SpriteRegion(TEXT("container/horse/chest_slots"), 90, 54, 0, 0, Left + 79, Top + 17, In.InventoryColumns * 18, 54); // AMIS.java:30
    // Saddle slot backdrop (AMIS.java:33-35) at (xo+7, yo+35-18) = (xo+7, yo+17); extractSlot blits getSlotSpriteLocation() = container/slot, 18x18 (AMIS.java:44-46; HIS.java:13,27-29; NIS.java:11,24-26).
    // shouldRenderSaddleSlot: horse = canUseSlot(SADDLE) && is(CAN_EQUIP_SADDLE) (HIS.java:37-39); nautilus = canUseSlot(SADDLE) (NIS.java:34-36).
    const bool bSaddle = In.bNautilus ? In.bCanUseSaddle : (In.bCanUseSaddle && In.bCanEquipSaddle);
    if (bSaddle)
        L.Sprite(TEXT("container/slot"), Left + 7, Top + 17, 18, 18); // AMIS.java:34 (yo + 35 - 18), 45
    // Armor slot backdrop (AMIS.java:37-39) at (xo+7, yo+35), same container/slot sprite (AMIS.java:45).
    // shouldRenderArmorSlot: horse = canUseSlot(BODY) && (is(CAN_WEAR_HORSE_ARMOR) || instanceof Llama) (HIS.java:42-44); nautilus = canUseSlot(BODY) (NIS.java:39-41).
    const bool bArmor = In.bNautilus ? In.bCanUseArmor : (In.bCanUseArmor && (In.bCanWearHorseArmor || In.bLlama));
    if (bArmor)
        L.Sprite(TEXT("container/slot"), Left + 7, Top + 35, 18, 18); // AMIS.java:38, 45
    // Entity portrait (AMIS.java:41): EntityPortraitWidget.extractEntityInInventoryFollowsMouse(graphics, xo+26, yo+18, xo+78, yo+70, 17.0F, 0.25F, mount)
    // issues graphics.entity(...) (EPW.java:75-76), a 3D entity render, not a GuiList op — drawn in MCScreenWidget.cpp NativePaint via FMCPortrait (Q185).
}

void MCMount_Slots(const FMCMountInput& In, TArray<FMCMountSlot>& Out)
{
    // Menu slots in addSlot order. Slot 0: saddle, ArmorSlot at (8, 18) with empty icon container/slot/saddle (HIM.java:13,22; NIM.java:10,18).
    FMCMountSlot Saddle; // AMM.SLOT_SADDLE = 0 (AMM.java:12)
    Saddle.X = 8; Saddle.Y = 18; // HIM.java:22, NIM.java:18
    Saddle.EmptyIcon = TEXT("container/slot/saddle"); // ArmorSlot.getNoItemIcon (ASL.java:64-66); SADDLE_SLOT_SPRITE (HIM.java:13, NIM.java:10)
    // isActive (ASL.java:51-53 overridden): horse = canUseSlot(SADDLE) && is(CAN_EQUIP_SADDLE) (HIM.java:24-26); nautilus = canUseSlot(SADDLE) (NIM.java:20-22).
    Saddle.bActive = In.bNautilus ? In.bCanUseSaddle : (In.bCanUseSaddle && In.bCanEquipSaddle);
    Out.Add(Saddle);
    // Slot 1: body armor, ArmorSlot at (8, 36) (HIM.java:31, NIM.java:25; AMM.SLOT_BODY_ARMOR = 1, AMM.java:13).
    FMCMountSlot Armor;
    Armor.X = 8; Armor.Y = 36; // HIM.java:31, NIM.java:25
    // Empty icon: horse uses llama_armor sprite for llamas, horse_armor otherwise (HIM.java:14-15,28-29); nautilus uses nautilus_armor_inventory (NIM.java:11,25).
    if (In.bNautilus) Armor.EmptyIcon = TEXT("container/slot/nautilus_armor_inventory"); // NIM.java:11
    else Armor.EmptyIcon = In.bLlama ? TEXT("container/slot/llama_armor") : TEXT("container/slot/horse_armor"); // HIM.java:29
    // isActive: horse = canUseSlot(BODY) && (is(CAN_WEAR_HORSE_ARMOR) || isLlama) (HIM.java:33-35); nautilus = canUseSlot(BODY) (NIM.java:26-28).
    Armor.bActive = In.bNautilus ? In.bCanUseArmor : (In.bCanUseArmor && (In.bCanWearHorseArmor || In.bLlama));
    Out.Add(Armor);
    // Horse chest slots (HIM.java:42-48), only when inventoryColumns > 0: y = 0..2, x = 0..inventoryColumns-1,
    // Slot(horseInventory, x + y * inventoryColumns, 80 + x * 18, 18 + y * 18) (HIM.java:45). Nautilus menu adds none (NIM.java:17-31).
    if (!In.bNautilus && In.InventoryColumns > 0)
    {
        for (int32 Y = 0; Y < 3; Y++) // HIM.java:43
            for (int32 X = 0; X < In.InventoryColumns; X++) // HIM.java:44
            {
                FMCMountSlot C; // plain Slot: no empty icon (SL.java:84-86), isActive true (SL.java:100-102)
                C.X = 80 + X * 18; C.Y = 18 + Y * 18; // HIM.java:45
                Out.Add(C);
            }
    }
    // Standard player inventory (HIM.java:50, NIM.java:31): addStandardInventorySlots(playerInventory, 8, 84) (ACM.java:88-93) =
    // 27 extended slots at (8 + x*18, 84 + y*18) (ACM.java:80-86) then 9 hotbar slots at top = 84 + 58 = 142 (ACM.java:74-77,92).
    for (int32 Y = 0; Y < 3; Y++) // ACM.java:81
        for (int32 X = 0; X < 9; X++) // ACM.java:82
        {
            FMCMountSlot S;
            S.X = 8 + X * 18; S.Y = 84 + Y * 18; // ACM.java:83 with left=8, top=84 (HIM.java:50)
            Out.Add(S);
        }
    for (int32 X = 0; X < 9; X++) // ACM.java:75
    {
        FMCMountSlot S;
        S.X = 8 + X * 18; S.Y = 142; // ACM.java:76 with left=8, top=84+58 (HIM.java:50, ACM.java:92)
        Out.Add(S);
    }
}