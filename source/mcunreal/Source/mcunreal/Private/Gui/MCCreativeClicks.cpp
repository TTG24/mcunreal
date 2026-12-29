// MCCreativeClicks.cpp — Q158: creative-inventory click execution.
// CMIS = CreativeModeInventoryScreen.java, ACM = AbstractContainerMenu.java, IM = InventoryMenu.java, ACS = AbstractContainerScreen.java.
// Menus: ItemPickerMenu (CMIS:961-1045, picker tabs) and InventoryMenu (player inventory, INVENTORY tab + inventoryMenu.clicked).
#include "Gui/MCCreativeClicks.h"
#include "Gui/MCItemProps.h"
#include "Generated/MCItemIcons.generated.h"

using FSlot = FMCHudState::FSlot; // nested type of struct FMCHudState; needs an alias, not a using-declaration

typedef TFunctionRef<void(int32, const FSlot&)> FMAddFn;
typedef TFunctionRef<void(const FSlot&)> FMDropFn;

// Menu-level quickcraftStatus (ACM:63); FMCCreativeScreen has no field for it and its header is not editable here.
static int32 MCQuickcraftStatus = 0;

static FSlot MCEmpty() { return FSlot(); } // ItemStack.EMPTY: ItemId -1, Count 0
static bool MCIsEmpty(const FSlot& S) { return S.ItemId < 0 || S.Count <= 0; } // ItemStack.isEmpty (wire count <= 0)
static bool MCEqual(const FSlot& A, const FSlot& B) { return A.ItemId == B.ItemId && A.Ext.Patch == B.Ext.Patch; } // isSameItemSameComponents (ItemStack.java:645-651)
static int32 MCItemMax(const FSlot& S) { return MCItem_MaxStack(S.ItemId); } // ItemStack.getMaxStackSize
// Slot max stack: armor slots 5..8 hold 1 (card), else the container default 64 (SimpleContainer / Inventory).
static int32 MCSlotMaxStack(int32 InvSlot) { return (InvSlot >= 5 && InvSlot <= 8) ? 1 : 64; }
static int32 MCMaxOf(int32 InvSlot, const FSlot& S) { return FMath::Min(MCSlotMaxStack(InvSlot), MCItemMax(S)); } // Slot.getMaxStackSize(item) Slot.java:80-82
static bool MCIsStackable(const FSlot& S) { return MCItemMax(S) > 1 && !(S.MaxDamage > 0 && S.Damage > 0); } // ItemStack.java:421-427; UNBREAKABLE not tracked in FSlot
static FSlot MCCopyWithCount(const FSlot& S, int32 Count) { FSlot R = S; R.Count = Count; return R; } // copyWithCount ItemStack.java:596-604
static void MCNormalize(FSlot& S) { if (MCIsEmpty(S)) { S.ItemId = -1; S.Count = 0; } } // container keeps EMPTY when count reaches 0

// Player.getEquipmentSlotForItem as an InventoryMenu slot: 5 head, 6 chest, 7 legs, 8 feet, 45 offhand, -1 hand. By the names of the items with a player equippable component (Items.java).
static int32 MCEquipSlotOf(const FSlot& S)
{
    if (S.ItemId < 0 || S.ItemId >= (int32)MCItemIcons::GItemCount) return -1;
    const FString N(UTF8_TO_TCHAR(MCItemIcons::GItemNames[S.ItemId]));
    if (N.EndsWith(TEXT("_helmet")) || N.EndsWith(TEXT("_skull")) || N.EndsWith(TEXT("_head")) || N == TEXT("carved_pumpkin")) return 5;
    if (N.EndsWith(TEXT("_chestplate")) || N == TEXT("elytra")) return 6;
    if (N.EndsWith(TEXT("_leggings"))) return 7;
    if (N.EndsWith(TEXT("_boots"))) return 8;
    return N == TEXT("shield") ? 45 : -1;
}
// Slot.mayPlace: ResultSlot never, ArmorSlot only its own equipment (ArmorSlot.java:46-48), everything else always.
static bool MCMayPlace(int32 InvSlot, const FSlot& S) { return InvSlot == 0 ? false : InvSlot >= 5 && InvSlot <= 8 ? MCEquipSlotOf(S) == InvSlot : true; }

// One resolved menu slot. Menu: 0 = ItemPickerMenu, 1 = InventoryMenu. Idx = menu slot position (doClick slots.get, ACM:354).
// InvIdx = GMCHudState.Inventory index, -1 = CONTAINER SimpleContainer view slot (creative grid / destroy).
struct FMCCSlot
{
    int32 Menu = 0;
    int32 Idx = 0;
    int32 InvIdx = -1;
    bool bGrid = false;
};

// Slot id layout (card): INVENTORY tab 5..45 = InventoryMenu slots, 0 = destroy; other tabs 0..44 grid, 45..53 hotbar = InventoryMenu 36..44.
static FMCCSlot MCSlotOf(int32 Tab, int32 SlotId)
{
    FMCCSlot SL;
    if (Tab == FMCCreativeScreen::INVENTORY_TAB)
    {
        SL.Menu = 1; // INVENTORY tab clicks go through inventoryMenu.clicked (CMIS:347) / SlotWrapper targets (CMIS:660)
        SL.Idx = SlotId;
        SL.bGrid = SlotId == 0; // destroyItemSlot = Slot(CONTAINER, 0, ...) CMIS:664
        SL.InvIdx = SlotId == 0 ? -1 : SlotId;
    }
    else
    {
        SL.Menu = 0;
        SL.Idx = SlotId;
        SL.bGrid = SlotId < 45; // grid CustomCreativeSlot(CONTAINER, y*9+x, ...) CMIS:972
        SL.InvIdx = SlotId < 45 ? -1 : 36 + (SlotId - 45); // addInventoryHotbarSlots(inventory, x) ACM:74-78; hotbar wire slot = 36 + x
    }
    return SL;
}

static int32 MCSlotsSize(int32 Menu) { return Menu == 0 ? 54 : 46; } // ItemPickerMenu: 45 grid + 9 hotbar; InventoryMenu slots 0..45

// ItemPickerMenu slot at menu position Idx (CMIS:970-976); InventoryMenu slot = InvIdx Idx.
static FMCCSlot MCSlotAt(int32 Menu, int32 Idx)
{
    FMCCSlot SL;
    SL.Menu = Menu;
    SL.Idx = Idx;
    if (Menu == 0) { SL.bGrid = Idx < 45; SL.InvIdx = Idx < 45 ? -1 : 36 + (Idx - 45); }
    else { SL.bGrid = false; SL.InvIdx = Idx; }
    return SL;
}

// Grid row offset (IPM:984-990, same math as MCCreativeScreen.cpp MCRowIndexOf which is file-static there).
static int32 MCGridRowToScroll(const FMCCreativeScreen& S)
{
    const int32 RowCount = (S.Items(S.Tab).Num() + 8) / 9 - 5; // calculateRowCount
    return FMath::Max((int32)(S.ScrollOffs * RowCount + 0.5f), 0);
}

// Slot stack: grid cell reads the scrolled tab view (IPM:1000-1013 scrollTo, out of range = empty), inv slot reads GMCHudState.
static FSlot MCSlotGet(const FMCCreativeScreen& S, const FMCCSlot& SL)
{
    if (SL.bGrid)
    {
        const TArray<FSlot>& TabItems = S.Items(S.Tab);
        const int32 Src = (SL.Idx % 9) + ((SL.Idx / 9) + MCGridRowToScroll(S)) * 9; // IPM:1005
        return Src >= 0 && Src < TabItems.Num() ? TabItems[Src] : MCEmpty(); // :1006-1010
    }
    if (SL.InvIdx < 0 || SL.InvIdx >= 46) return MCEmpty();
    return GMCHudState.Inventory[SL.InvIdx];
}

static bool MCSlotHasItem(const FMCCreativeScreen& S, const FMCCSlot& SL) { return !MCIsEmpty(MCSlotGet(S, SL)); }

// Write a slot: inv slots hit GMCHudState and are recorded in Touched for the broadcastChanges Add calls; CONTAINER grid writes
// are view-only (the screen re-reads S.Items every Draw) and are dropped, like the project's grid view in MCCreativeScreen.cpp.
static void MCSlotSet(const FMCCreativeScreen& S, const FMCCSlot& SL, const FSlot& V, TArray<int32>& Touched)
{
    if (SL.bGrid) return; // SimpleContainer view slot (CMIS:91), rebuilt by scrollTo
    if (SL.InvIdx < 0 || SL.InvIdx >= 46) return;
    GMCHudState.Inventory[SL.InvIdx] = V;
    MCNormalize(GMCHudState.Inventory[SL.InvIdx]);
    Touched.AddUnique(SL.InvIdx);
}

// broadcastChanges (CMIS:348,:356,:403,:413): CreativeInventoryListener sends handleCreativeModeItemAdd for every changed
// inventory-menu slot (CreativeInventoryListener.java:15-17); hotbar slot i = 36 + i, already the InvIdx here.
static void MCBroadcast(TArray<int32>& Touched, FMAddFn Add)
{
    for (int32 InvIdx : Touched) Add(InvIdx, GMCHudState.Inventory[InvIdx]);
    Touched.Reset();
}

static void MCSetCarried(const FSlot& V) { GMCHudState.CarriedItem = V; MCNormalize(GMCHudState.CarriedItem); } // menu.setCarried ACM:781-783

// canItemQuickReplace (ACM:739-744) with ignoreSize = true.
static bool MCCanItemQuickReplace(const FMCCreativeScreen& S, const FMCCSlot& SL, const FSlot& Carried)
{
    const FSlot SlotItem = MCSlotGet(S, SL);
    const bool bSlotIsEmpty = MCIsEmpty(SlotItem);
    return !bSlotIsEmpty && MCEqual(Carried, SlotItem)
        ? SlotItem.Count <= MCItemMax(Carried) // ignoreSize: count + 0 <= max
        : bSlotIsEmpty;
}

// canDragTo (ACM:755-757; ItemPickerMenu:1034-1036 grid slots false, hotbar true; InventoryMenu default true).
static bool MCCanDragTo(const FMCCSlot& SL) { return SL.Menu != 0 || !SL.bGrid; }

// canTakeItemForPickAll (ItemPickerMenu:1030-1032 grid false; InventoryMenu:171-173 craft-grid container slots 1..4 false).
static bool MCCanTakeItemForPickAll(const FMCCSlot& SL) { return SL.Menu == 0 ? !SL.bGrid : !(SL.InvIdx >= 1 && SL.InvIdx <= 4); }

// getQuickCraftPlaceCount (ACM:746-753); Mth.floor((float)count / size) truncates toward zero for positives.
static int32 MCQuickCraftPlaceCount(int32 SlotsSize, int32 Type, const FSlot& Stack)
{
    switch (Type)
    {
    case 0: return (int32)((float)Stack.Count / FMath::Max(SlotsSize, 1));
    case 1: return 1;
    case 2: return MCItemMax(Stack);
    default: return Stack.Count;
    }
}

// Slot.tryRemove (Slot.java:108-128) with maxAmount = Integer.MAX_VALUE: removes min(amount, count), empties the slot at 0.
static FSlot MCSlotTryRemove(const FMCCreativeScreen& S, const FMCCSlot& SL, int32 Amount, TArray<int32>& Touched)
{
    const FSlot Item = MCSlotGet(S, SL);
    const int32 Take = FMath::Min(Amount, Item.Count);
    if (Take <= 0) return MCEmpty();
    FSlot Result = MCCopyWithCount(Item, Take);
    FSlot Remainder = Item;
    Remainder.Count -= Take;
    MCNormalize(Remainder);
    MCSlotSet(S, SL, Remainder, Touched);
    return Result;
}

// Slot.safeInsert (Slot.java:145-165): moves up to InputAmount of Input into the slot, returns what is left of Input.
static FSlot MCSlotSafeInsert(const FMCCreativeScreen& S, const FMCCSlot& SL, FSlot Input, int32 InputAmount, TArray<int32>& Touched)
{
    if (MCIsEmpty(Input) || !MCMayPlace(SL.InvIdx, Input)) return Input;
    const FSlot SlotStack = MCSlotGet(S, SL);
    const int32 Transferable = FMath::Min(FMath::Min(InputAmount, Input.Count), MCMaxOf(SL.InvIdx, Input) - SlotStack.Count);
    if (Transferable <= 0) return Input; // ACM:148-151
    if (MCIsEmpty(SlotStack)) { MCSlotSet(S, SL, MCCopyWithCount(Input, Transferable), Touched); Input.Count -= Transferable; MCNormalize(Input); } // slot gets the split, Input keeps the rest :153-155
    else if (MCEqual(SlotStack, Input)) { Input.Count -= Transferable; MCNormalize(Input); MCSlotSet(S, SL, MCCopyWithCount(SlotStack, SlotStack.Count + Transferable), Touched); } // :155-159
    return Input;
}

// moveItemStackTo (ACM:650-712) on the InventoryMenu; writes GMCHudState directly and records Touched.
static bool MCMoveItemStackTo(const FMCCreativeScreen& S, FSlot& Stack, int32 StartSlot, int32 EndSlot, bool bBackwards, TArray<int32>& Touched)
{
    (void)S; // grid view slots are not part of moveItemStackTo here; every destination is a GMCHudState.Inventory slot
    bool bAnythingChanged = false;
    int32 DestSlot = bBackwards ? EndSlot - 1 : StartSlot;
    if (MCIsStackable(Stack))
    {
        while (!MCIsEmpty(Stack) && (bBackwards ? DestSlot >= StartSlot : DestSlot < EndSlot))
        {
            FSlot Target = GMCHudState.Inventory[DestSlot]; // ACM:659-660
            if (!MCIsEmpty(Target) && MCEqual(Stack, Target))
            {
                const int32 TotalStack = Target.Count + Stack.Count;
                const int32 MaxStackSize = MCMaxOf(DestSlot, Target); // slot.getMaxStackSize(target) ACM:663
                if (TotalStack <= MaxStackSize) { Stack.Count = 0; Target.Count = TotalStack; GMCHudState.Inventory[DestSlot] = Target; Touched.AddUnique(DestSlot); bAnythingChanged = true; } // :664-668
                else if (Target.Count < MaxStackSize) { Stack.Count -= MaxStackSize - Target.Count; MCNormalize(Stack); Target.Count = MaxStackSize; GMCHudState.Inventory[DestSlot] = Target; Touched.AddUnique(DestSlot); bAnythingChanged = true; } // :669-674
            }
            DestSlot += bBackwards ? -1 : 1;
        }
    }
    if (!MCIsEmpty(Stack))
    {
        DestSlot = bBackwards ? EndSlot - 1 : StartSlot;
        while (bBackwards ? DestSlot >= StartSlot : DestSlot < EndSlot)
        {
            const FSlot Target = GMCHudState.Inventory[DestSlot];
            if (MCIsEmpty(Target) && MCMayPlace(DestSlot, Stack))
            {
                const int32 MaxStackSize = MCMaxOf(DestSlot, Stack);
                const int32 Place = FMath::Min(Stack.Count, MaxStackSize);
                GMCHudState.Inventory[DestSlot] = MCCopyWithCount(Stack, Place); // slot.setByPlayer(itemStack.split(...)) ACM:697
                MCNormalize(GMCHudState.Inventory[DestSlot]);
                Stack.Count -= Place;
                MCNormalize(Stack);
                Touched.AddUnique(DestSlot);
                bAnythingChanged = true;
                break;
            }
            DestSlot += bBackwards ? -1 : 1;
        }
    }
    return bAnythingChanged;
}

// InventoryMenu.quickMoveStack (IM:109-168). The equipment-slot branches (IM:130-138) need the item registry to tell armor
// from non-armor; FSlot carries none, so humanoid-armor/offhand auto-equipping falls through to the 9..45 move.
static FSlot MCInvQuickMove(const FMCCreativeScreen& S, int32 SlotIndex, TArray<int32>& Touched)
{
    FSlot Clicked = MCEmpty();
    const FSlot SlotItem = GMCHudState.Inventory[SlotIndex];
    if (MCIsEmpty(SlotItem)) return Clicked; // IM:112 slot.hasItem
    FSlot Stack = SlotItem; // IM:113-114 stack = slot.getItem().copy(); clicked = stack.copy()
    Clicked = Stack;
    bool bMoved;
    if (SlotIndex == 0) { bMoved = MCMoveItemStackTo(S, Stack, 9, 45, true, Touched); if (!bMoved) return MCEmpty(); } // IM:116-121
    else if (SlotIndex >= 1 && SlotIndex < 5) { bMoved = MCMoveItemStackTo(S, Stack, 9, 45, false, Touched); if (!bMoved) return MCEmpty(); } // IM:122-125
    else if (SlotIndex >= 5 && SlotIndex < 9) { bMoved = MCMoveItemStackTo(S, Stack, 9, 45, false, Touched); if (!bMoved) return MCEmpty(); } // IM:126-129
    else if (const int32 Eq = MCEquipSlotOf(Stack); Eq >= 5 && MCIsEmpty(GMCHudState.Inventory[Eq])) { bMoved = MCMoveItemStackTo(S, Stack, Eq, Eq + 1, false, Touched); if (!bMoved) return MCEmpty(); } // IM:130-138
    else if (SlotIndex >= 9 && SlotIndex < 36) { bMoved = MCMoveItemStackTo(S, Stack, 36, 45, false, Touched); if (!bMoved) return MCEmpty(); } // IM:139-142
    else if (SlotIndex >= 36 && SlotIndex < 45) { bMoved = MCMoveItemStackTo(S, Stack, 9, 36, false, Touched); if (!bMoved) return MCEmpty(); } // IM:143-146
    else { bMoved = MCMoveItemStackTo(S, Stack, 9, 45, false, Touched); if (!bMoved) return MCEmpty(); } // IM:147-148
    // IM:151-155: the source slot holds the (mutated) stack — empty it, or keep the partial remainder; setChanged is a no-op here.
    GMCHudState.Inventory[SlotIndex] = Stack;
    MCNormalize(GMCHudState.Inventory[SlotIndex]);
    Touched.AddUnique(SlotIndex);
    if (Stack.Count == Clicked.Count) return MCEmpty(); // IM:157-159 nothing moved
    // IM:161 onTake is a no-op; IM:162-164 slotIndex == 0 drops the leftover via player.drop with no handleCreativeModeItemDrop.
    return Clicked;
}

// ItemPickerMenu.quickMoveStack (CMIS:1019-1028): hotbar-row slots (menu position >= size - 9) are emptied, grid slots do nothing.
static FSlot MCPickerQuickMove(const FMCCreativeScreen& S, int32 SlotIndex, TArray<int32>& Touched)
{
    if (SlotIndex >= 54 - 9 && SlotIndex < 54) // CMIS:1020
    {
        const FMCCSlot SL = MCSlotAt(0, SlotIndex);
        if (MCSlotHasItem(S, SL)) MCSlotSet(S, SL, MCEmpty(), Touched); // CMIS:1022-1024
    }
    return MCEmpty(); // CMIS:1027
}

// resetQuickCraft (ACM:734-737): quickcraftStatus = 0, quickcraftSlots cleared. The menu-level slot set is S.QuickCraftSlots.
static void MCResetQuickCraft(FMCCreativeScreen& S) { MCQuickcraftStatus = 0; S.QuickCraftSlots.Reset(); }

// AbstractContainerMenu.doClick (ACM:336-557). Menu 0 = ItemPickerMenu (menu.clicked from CMIS:401), Menu 1 = InventoryMenu
// (inventoryMenu.clicked from CMIS:347). Touched collects the InventoryMenu slots changed for the broadcastChanges Add calls.
static void MCDoClick(FMCCreativeScreen& S, int32 Menu, int32 SlotIndex, int32 Button, int32 Input, TArray<int32>& Touched, FMAddFn Add, FMDropFn Drop)
{
    const int32 SlotsSize = MCSlotsSize(Menu);
    if (Input == FMCCreativeScreen::CI_QUICK_CRAFT)
    {
        const int32 ExpectedStatus = MCQuickcraftStatus; // ACM:339
        MCQuickcraftStatus = Button & 3; // getQuickcraftHeader ACM:718-720
        if ((ExpectedStatus != 1 || MCQuickcraftStatus != 2) && ExpectedStatus != MCQuickcraftStatus) MCResetQuickCraft(S); // ACM:341-342
        else if (MCIsEmpty(GMCHudState.CarriedItem)) MCResetQuickCraft(S); // ACM:343-344
        else if (MCQuickcraftStatus == 0)
        {
            const int32 QCType = (Button >> 2) & 3; // getQuickcraftType ACM:714-716; equals S.QuickCraftType (quickCraftToSlots ACS:702-710 builds the mask from it)
            // isValidQuickcraftType ACM:726-732: type 0/1 always, type 2 needs infinite materials (creative: always true)
            MCQuickcraftStatus = 1;
            S.QuickCraftSlots.Reset(); // ACM:348-349
        }
        else if (MCQuickcraftStatus == 1)
        {
            if (SlotIndex < 0 || SlotIndex >= SlotsSize) { MCResetQuickCraft(S); return; }
            const FMCCSlot SL = MCSlotAt(Menu, SlotIndex);
            const FSlot Carried = GMCHudState.CarriedItem;
            // ACM:356-361: mayPlace is true everywhere; the menu quickcraftType == S.QuickCraftType (set from the same mask at status 0)
            if (MCCanItemQuickReplace(S, SL, Carried) && MCMayPlace(SL.InvIdx, Carried) && (S.QuickCraftType == 2 || Carried.Count > S.QuickCraftSlots.Num()) && MCCanDragTo(SL))
                S.QuickCraftSlots.AddUnique(SlotIndex); // quickcraftSlots is a Set (ACM:64)
        }
        else if (MCQuickcraftStatus == 2)
        {
            if (!S.QuickCraftSlots.IsEmpty())
            {
                if (S.QuickCraftSlots.Num() == 1)
                {
                    const int32 OneSlot = S.QuickCraftSlots[0]; // ACM:364-365 iterator().next().index
                    MCResetQuickCraft(S);
                    MCDoClick(S, Menu, OneSlot, S.QuickCraftType, FMCCreativeScreen::CI_PICKUP, Touched, Add, Drop); // ACM:366-368 doClick(slot, quickcraftType, PICKUP)
                    return;
                }
                FSlot Source = GMCHudState.CarriedItem; // ACM:371 source = getCarried().copy()
                if (MCIsEmpty(Source)) { MCResetQuickCraft(S); return; } // ACM:372-375
                int32 Remaining = GMCHudState.CarriedItem.Count; // ACM:377
                for (int32 QIdx : S.QuickCraftSlots)
                {
                    const FSlot Carried = GMCHudState.CarriedItem; // ACM:380 re-read per slot
                    if (QIdx < 0 || QIdx >= SlotsSize) continue;
                    const FMCCSlot SL = MCSlotAt(Menu, QIdx);
                    // ACM:381-385: mayPlace true; quickcraftType == S.QuickCraftType
                    if (MCCanItemQuickReplace(S, SL, Carried) && MCMayPlace(SL.InvIdx, Carried) && (S.QuickCraftType == 2 || Carried.Count >= S.QuickCraftSlots.Num()) && MCCanDragTo(SL))
                    {
                        const FSlot SlotItem = MCSlotGet(S, SL);
                        const int32 Carry = MCIsEmpty(SlotItem) ? 0 : SlotItem.Count; // ACM:386
                        const int32 MaxSize = FMath::Min(MCItemMax(Source), MCSlotMaxStack(SL.InvIdx)); // ACM:387 min(source max, slot max); grid view slots use the container default
                        const int32 NewCount = FMath::Min(MCQuickCraftPlaceCount(S.QuickCraftSlots.Num(), S.QuickCraftType, Source) + Carry, MaxSize); // ACM:388
                        Remaining -= NewCount - Carry; // ACM:389
                        MCSlotSet(S, SL, MCCopyWithCount(Source, NewCount), Touched); // ACM:390 slot.setByPlayer(source.copyWithCount(newCount))
                    }
                }
                Source.Count = Remaining; // ACM:394 source.setCount(remaining)
                MCNormalize(Source);
                MCSetCarried(Source); // ACM:395 setCarried(source)
            }
            MCResetQuickCraft(S); // ACM:398
        }
        else MCResetQuickCraft(S); // ACM:399-401
    }
    else if (MCQuickcraftStatus != 0) MCResetQuickCraft(S); // ACM:402-403
    else if ((Input == FMCCreativeScreen::CI_PICKUP || Input == FMCCreativeScreen::CI_QUICK_MOVE) && (Button == 0 || Button == 1)) // ACM:404, isContainerClickButton :559-561
    {
        if (SlotIndex == -999) // ACM:406-414 drop the carried item outside the panel
        {
            if (!MCIsEmpty(GMCHudState.CarriedItem))
            {
                if (Button == 0) { Drop(GMCHudState.CarriedItem); MCSetCarried(MCEmpty()); } // ACM:408-410 player.drop + setCarried(EMPTY)
                else { FSlot Split = GMCHudState.CarriedItem; Split.Count -= 1; MCNormalize(Split); const FSlot Removed = MCCopyWithCount(GMCHudState.CarriedItem, 1); GMCHudState.CarriedItem = Split; MCNormalize(GMCHudState.CarriedItem); Drop(Removed); } // ACM:412 getCarried().split(1) + drop
            }
        }
        else if (Input == FMCCreativeScreen::CI_QUICK_MOVE) // ACM:415-429
        {
            if (SlotIndex < 0) return;
            if (SlotIndex >= SlotsSize) return;
            const FMCCSlot SL = MCSlotAt(Menu, SlotIndex);
            FSlot Clicked = Menu == 0 ? MCPickerQuickMove(S, SlotIndex, Touched) : MCInvQuickMove(S, SlotIndex, Touched); // ACM:425 quickMoveStack
            // ACM:427-429: while the clicked stack is the same item as the slot's, quick-move again (isSameItem; MCEqual here)
            while (!MCIsEmpty(Clicked) && MCEqual(MCSlotGet(S, SL), Clicked))
                Clicked = Menu == 0 ? MCPickerQuickMove(S, SlotIndex, Touched) : MCInvQuickMove(S, SlotIndex, Touched);
        }
        else // ACM:430-472 PICKUP
        {
            if (SlotIndex < 0 || SlotIndex >= SlotsSize) return; // ACM:431-433
            const FMCCSlot SL = MCSlotAt(Menu, SlotIndex);
            const FSlot Clicked = MCSlotGet(S, SL); // ACM:436 slot.getItem()
            FSlot Carried = GMCHudState.CarriedItem; // ACM:437 getCarried()
            // ACM:438 updateTutorialInventoryAction and :439 tryItemClickBehaviourOverride (false by default) are not ported.
            if (MCIsEmpty(Clicked))
            {
                if (!MCIsEmpty(Carried))
                {
                    const int32 Amount = Button == 0 ? Carried.Count : 1; // ACM:442
                    MCSetCarried(MCSlotSafeInsert(S, SL, Carried, Amount, Touched)); // ACM:443 setCarried(slot.safeInsert(carried, amount))
                }
            }
            else
            {
                if (MCIsEmpty(Carried))
                {
                    const int32 Amount = Button == 0 ? Clicked.Count : (Clicked.Count + 1) / 2; // ACM:447 Java int division truncates
                    const FSlot Taken = MCSlotTryRemove(S, SL, Amount, Touched); // ACM:448 slot.tryRemove(amount, MAX)
                    if (!MCIsEmpty(Taken)) MCSetCarried(Taken); // ACM:449-452 setCarried(itemsTaken); onTake no-op
                }
                else if (MCEqual(Clicked, Carried) && MCMayPlace(SL.InvIdx, Carried)) // ACM:453-456 slot.mayPlace always true
                {
                    const int32 Amount = Button == 0 ? Carried.Count : 1; // ACM:455
                    MCSetCarried(MCSlotSafeInsert(S, SL, Carried, Amount, Touched)); // ACM:456
                }
                else if (MCMayPlace(SL.InvIdx, Carried) && Carried.Count <= MCMaxOf(SL.InvIdx, Carried)) // ACM:457 carried.getCount() <= slot.getMaxStackSize(carried)
                {
                    MCSetCarried(Clicked); // ACM:458 setCarried(clicked)
                    MCSlotSet(S, SL, Carried, Touched); // ACM:459 slot.setByPlayer(carried)
                }
                else if (MCEqual(Clicked, Carried)) // ACM:461-467 unreachable after :453 (mayPlace true), kept for parity
                {
                    const FSlot Taken = MCSlotTryRemove(S, SL, Clicked.Count, Touched); // ACM:462 tryRemove(clicked.getCount(), carried max - carried count)
                    if (!MCIsEmpty(Taken)) { Carried.Count += Taken.Count; MCSetCarried(Carried); } // ACM:463-465 carried.grow
                }
            }
            // ACM:471 slot.setChanged() is a no-op in this port.
        }
    }
    else if (Input == FMCCreativeScreen::CI_SWAP && (Button >= 0 && Button < 9 || Button == 40)) // ACM:473
    {
        if (SlotIndex < 0 || SlotIndex >= SlotsSize) return;
        // inventory.getItem(buttonNum): hotbar container slot b = InventoryMenu 36 + b; offhand (40) = InventoryMenu 45.
        const int32 SourceInv = Button == 40 ? 45 : 36 + Button;
        FSlot Source = GMCHudState.Inventory[SourceInv]; // ACM:474
        const FMCCSlot Target = MCSlotAt(Menu, SlotIndex); // ACM:475 slots.get(slotIndex)
        const FSlot TargetItem = MCSlotGet(S, Target); // ACM:476
        if (!MCIsEmpty(Source) || !MCIsEmpty(TargetItem))
        {
            if (MCIsEmpty(Source)) // ACM:478-484: target.mayPickup true
            {
                GMCHudState.Inventory[SourceInv] = TargetItem; Touched.AddUnique(SourceInv); // inventory.setItem(buttonNum, targetItemStack)
                MCSlotSet(S, Target, MCEmpty(), Touched);
            }
            else if (!MCMayPlace(Target.InvIdx, Source)) {} // target.mayPlace
            else if (MCIsEmpty(TargetItem)) // ACM:485-494: target.mayPlace true
            {
                const int32 MaxStackSize = MCMaxOf(Target.InvIdx, Source); // ACM:487
                if (Source.Count > MaxStackSize) { MCSlotSet(S, Target, MCCopyWithCount(Source, MaxStackSize), Touched); Source.Count -= MaxStackSize; MCNormalize(Source); GMCHudState.Inventory[SourceInv] = Source; Touched.AddUnique(SourceInv); } // ACM:488-489 target.setByPlayer(source.split(max))
                else { GMCHudState.Inventory[SourceInv] = MCEmpty(); Touched.AddUnique(SourceInv); MCSlotSet(S, Target, Source, Touched); } // ACM:490-493
            }
            else if (Source.Count > MCMaxOf(Target.InvIdx, Source)) // ACM:495-502: mayPickup && mayPlace true
            {
                const int32 MaxStackSize = MCMaxOf(Target.InvIdx, Source); // ACM:496
                MCSlotSet(S, Target, MCCopyWithCount(Source, MaxStackSize), Touched); // ACM:498 target.setByPlayer(source.split(max)); onTake no-op
                Source.Count -= MaxStackSize;
                MCNormalize(Source);
                GMCHudState.Inventory[SourceInv] = Source;
                Touched.AddUnique(SourceInv);
                // ACM:500-502 inventory.add(targetItemStack): merge into container slots 0..39 (hotbar 36..44, main 9..35, armor 36..39 =
                // InventoryMenu 5..8), then an empty slot; on failure player.drop (creative: the item is simply lost).
                FSlot Left = TargetItem;
                for (int32 C = 0; C < 40 && !MCIsEmpty(Left); ++C)
                {
                    const int32 GIdx = C < 9 ? 36 + C : (C < 36 ? C : 5 + (39 - C));
                    FSlot Cur = GMCHudState.Inventory[GIdx];
                    if (!MCIsEmpty(Cur) && MCEqual(Cur, Left))
                    {
                        const int32 Max = MCMaxOf(GIdx, Left);
                        const int32 Move = FMath::Min(FMath::Min(Left.Count, Max - Cur.Count), Max);
                        if (Move > 0) { Cur.Count += Move; Left.Count -= Move; MCNormalize(Left); GMCHudState.Inventory[GIdx] = Cur; Touched.AddUnique(GIdx); }
                    }
                }
                for (int32 C = 0; C < 40 && !MCIsEmpty(Left); ++C)
                {
                    const int32 GIdx = C < 9 ? 36 + C : (C < 36 ? C : 5 + (39 - C));
                    if (MCIsEmpty(GMCHudState.Inventory[GIdx]))
                    {
                        const int32 Max = MCMaxOf(GIdx, Left);
                        const int32 Move = FMath::Min(Left.Count, Max);
                        GMCHudState.Inventory[GIdx] = MCCopyWithCount(Left, Move);
                        MCNormalize(GMCHudState.Inventory[GIdx]);
                        Left.Count -= Move;
                        MCNormalize(Left);
                        Touched.AddUnique(GIdx);
                    }
                }
            }
            else // ACM:503-507 plain swap
            {
                GMCHudState.Inventory[SourceInv] = TargetItem; Touched.AddUnique(SourceInv); // inventory.setItem(buttonNum, targetItemStack)
                MCSlotSet(S, Target, Source, Touched);
            }
        }
    }
    else if (Input == FMCCreativeScreen::CI_CLONE && SlotIndex >= 0 && SlotIndex < SlotsSize) // ACM:510-514; hasInfiniteMaterials always true in creative
    {
        const FMCCSlot SL = MCSlotAt(Menu, SlotIndex);
        const FSlot Item = MCSlotGet(S, SL);
        if (!MCIsEmpty(Item)) MCSetCarried(MCCopyWithCount(Item, MCItemMax(Item))); // safeClone = copyWithCount(getMaxStackSize) Slot.java:136-139
    }
    else if (Input == FMCCreativeScreen::CI_THROW && MCIsEmpty(GMCHudState.CarriedItem) && SlotIndex >= 0 && SlotIndex < SlotsSize) // ACM:515-535
    {
        const FMCCSlot SL = MCSlotAt(Menu, SlotIndex);
        const FSlot SlotItem = MCSlotGet(S, SL);
        const int32 Amount = Button == 0 ? 1 : SlotItem.Count; // ACM:517; player.canDropItems always true in creative (:518-520)
        FSlot ItemStack = MCSlotTryRemove(S, SL, Amount, Touched); // ACM:522 safeTake(amount, MAX)
        if (!MCIsEmpty(ItemStack)) Drop(ItemStack); // ACM:523-524 player.drop + handleCreativeModeItemDrop
        if (Button == 1)
        {
            // ACM:525-535: right button keeps taking while the slot still holds the same item (isSameItem).
            while (!MCIsEmpty(ItemStack) && MCEqual(MCSlotGet(S, SL), ItemStack))
            {
                ItemStack = MCSlotTryRemove(S, SL, Amount, Touched);
                if (!MCIsEmpty(ItemStack)) Drop(ItemStack);
            }
        }
    }
    else if (Input == FMCCreativeScreen::CI_PICKUP_ALL && SlotIndex >= 0 && SlotIndex < SlotsSize) // ACM:536-556
    {
        const FMCCSlot SL = MCSlotAt(Menu, SlotIndex);
        FSlot Carried = GMCHudState.CarriedItem; // ACM:538
        if (!MCIsEmpty(Carried) && !MCSlotHasItem(S, SL)) // ACM:539: !slot.hasItem() || !mayPickup (mayPickup true)
        {
            const int32 Start = Button == 0 ? 0 : SlotsSize - 1; // ACM:540
            const int32 Step = Button == 0 ? 1 : -1; // ACM:541
            for (int32 Pass = 0; Pass < 2; ++Pass) // ACM:543
            {
                for (int32 I = Start; I >= 0 && I < SlotsSize && Carried.Count < MCItemMax(Carried); I += Step) // ACM:544
                {
                    const FMCCSlot Target = MCSlotAt(Menu, I);
                    const FSlot ItemStack = MCSlotGet(S, Target);
                    if (!MCIsEmpty(ItemStack) && MCCanItemQuickReplace(S, Target, Carried) && MCCanTakeItemForPickAll(Target)) // ACM:546
                    {
                        if (Pass != 0 || ItemStack.Count != MCItemMax(ItemStack)) // ACM:548: pass 0 skips full stacks
                        {
                            // ACM:549 safeTake(itemStack.getCount(), carried.getMaxStackSize() - carried.getCount())
                            const FSlot Removed = MCSlotTryRemove(S, Target, FMath::Min(ItemStack.Count, MCItemMax(Carried) - Carried.Count), Touched);
                            if (!MCIsEmpty(Removed)) { Carried.Count += Removed.Count; MCNormalize(Carried); } // ACM:550 carried.grow
                        }
                    }
                }
            }
            MCSetCarried(Carried);
        }
    }
}

// One slotClicked call (CMIS:284-418). CMIS:285-288 searchBox cursor moves and :298-300 slotWidget.clickSlot (the
// itemSlotMouseAction hook) have no counterpart in this port; updateLastQuickMoved (CMIS:292-294) already ran in
// MCSlotClicked (MCCreativeScreen.cpp:220-227). player.canDropItems() is true for the creative player (CMIS:297,:304).
static void MCSlotClickedRun(FMCCreativeScreen& S, const FMCCreativeScreen::FCall& Call, TArray<int32>& Touched, FMAddFn Add, FMDropFn Drop)
{
    const int32 SlotId = Call.SlotId;
    const int32 Button = Call.Button;
    const bool bQuickKey = Call.Input == FMCCreativeScreen::CI_QUICK_MOVE; // CMIS:291
    int32 Input = Call.Input;
    if (SlotId == -999 && Input == FMCCreativeScreen::CI_PICKUP) Input = FMCCreativeScreen::CI_THROW; // CMIS:296
    const bool bHasSlot = SlotId >= 0; // slotWidget != null: a slot was under the cursor (-999 outside and -1 none are null)
    const FMCCSlot SL = bHasSlot ? MCSlotOf(S.Tab, SlotId) : FMCCSlot();

    if (!bHasSlot && S.Tab != FMCCreativeScreen::INVENTORY_TAB && Input != FMCCreativeScreen::CI_QUICK_CRAFT) // CMIS:302
    {
        if (!MCIsEmpty(GMCHudState.CarriedItem) && Call.bOutside) // CMIS:303 hasClickedOutside
        {
            if (Button == 0) { Drop(GMCHudState.CarriedItem); MCSetCarried(MCEmpty()); } // CMIS:308-312 player.drop + handleCreativeModeItemDrop + setCarried(EMPTY)
            if (Button == 1) { const FSlot Removed = MCCopyWithCount(GMCHudState.CarriedItem, 1); GMCHudState.CarriedItem.Count -= 1; MCNormalize(GMCHudState.CarriedItem); Drop(Removed); } // CMIS:314-318 carried.split(1) + drop
        }
    }
    else if (SlotId == 0 && S.Tab == FMCCreativeScreen::INVENTORY_TAB && bQuickKey) // CMIS:325-329 destroyItemSlot + shift: clear every inventory-menu slot
    {
        for (int32 I = 0; I < 46; ++I) // CMIS:326-329 inventoryMenu.getItems().size() = 46 slots
        {
            GMCHudState.Inventory[I] = MCEmpty();
            Add(I, MCEmpty()); // CMIS:328 handleCreativeModeItemAdd(ItemStack.EMPTY, i)
        }
    }
    else if (S.Tab == FMCCreativeScreen::INVENTORY_TAB) // CMIS:330-349
    {
        if (SlotId == 0) MCSetCarried(MCEmpty()); // CMIS:331-332 destroy slot clicked: setCarried(EMPTY)
        else if (Input == FMCCreativeScreen::CI_THROW && bHasSlot && !MCIsEmpty(MCSlotGet(S, SL))) // CMIS:333 slot.hasItem
        {
            const FSlot Item = GMCHudState.Inventory[SlotId];
            const int32 Rem = Button == 0 ? 1 : MCItemMax(Item); // CMIS:334 slot.remove(buttonNum == 0 ? 1 : slot.getItem().getMaxStackSize())
            const int32 Take = FMath::Min(Rem, Item.Count);
            const FSlot ToDrop = MCCopyWithCount(Item, Take);
            FSlot AfterDrop = Item;
            AfterDrop.Count -= Take;
            MCNormalize(AfterDrop);
            GMCHudState.Inventory[SlotId] = AfterDrop;
            Touched.AddUnique(SlotId);
            Drop(ToDrop); // CMIS:336-337 player.drop + handleCreativeModeItemDrop
            Add(SlotId, AfterDrop); // CMIS:338 handleCreativeModeItemAdd(afterDrop, target.index); target.index = InventoryMenu slot
        }
        else if (Input == FMCCreativeScreen::CI_THROW && SlotId == -999 && !MCIsEmpty(GMCHudState.CarriedItem)) // CMIS:339-342
        {
            Drop(GMCHudState.CarriedItem);
            MCSetCarried(MCEmpty());
        }
        else // CMIS:343-348 inventoryMenu.clicked + broadcastChanges
        {
            MCDoClick(S, 1, SlotId, Button, Input, Touched, Add, Drop); // CMIS:347 slot == null ? slotId : target.index (SlotWrapper.index == SlotId on the INVENTORY tab; slot == null → -1/-999)
            MCBroadcast(Touched, Add); // CMIS:348
        }
    }
    else if (Input != FMCCreativeScreen::CI_QUICK_CRAFT && bHasSlot && SL.bGrid) // CMIS:350-398 slot.container == CONTAINER (creative grid)
    {
        const FSlot Carried = GMCHudState.CarriedItem; // CMIS:351
        const FSlot Clicked = MCSlotGet(S, SL); // CMIS:352 slot.getItem() (scrolled tab view)
        if (Input == FMCCreativeScreen::CI_SWAP) // CMIS:353-360
        {
            if (!MCIsEmpty(Clicked))
            {
                const int32 SourceInv = Button == 40 ? 45 : 36 + Button; // player.getInventory().setItem(buttonNum, ...); hotbar b = 36 + b, offhand 40 = 45
                GMCHudState.Inventory[SourceInv] = MCCopyWithCount(Clicked, MCItemMax(Clicked)); // CMIS:355 copyWithCount(getMaxStackSize)
                MCNormalize(GMCHudState.Inventory[SourceInv]);
                Touched.AddUnique(SourceInv);
                MCBroadcast(Touched, Add); // CMIS:356 broadcastChanges
            }
            return; // CMIS:359
        }
        if (Input == FMCCreativeScreen::CI_CLONE) // CMIS:362-369
        {
            if (MCIsEmpty(GMCHudState.CarriedItem) && !MCIsEmpty(Clicked))
                MCSetCarried(MCCopyWithCount(Clicked, MCItemMax(Clicked))); // CMIS:363-366 item.copyWithCount(getMaxStackSize)
            return; // CMIS:368
        }
        if (Input == FMCCreativeScreen::CI_THROW) // CMIS:371-379
        {
            if (!MCIsEmpty(Clicked))
            {
                const FSlot ToDrop = MCCopyWithCount(Clicked, Button == 0 ? 1 : MCItemMax(Clicked)); // CMIS:373
                Drop(ToDrop); // CMIS:374-375 player.drop + handleCreativeModeItemDrop; the grid view keeps its item
            }
            return; // CMIS:378
        }
        // CMIS:381-398 PICKUP / QUICK_MOVE on the grid view.
        if (!MCIsEmpty(Carried) && !MCIsEmpty(Clicked) && MCEqual(Carried, Clicked)) // CMIS:381 isSameItemSameComponents
        {
            FSlot NewCarried = Carried;
            if (Button == 0)
            {
                if (bQuickKey) NewCarried.Count = MCItemMax(NewCarried); // CMIS:383-384 carried.setCount(getMaxStackSize)
                else if (NewCarried.Count < MCItemMax(NewCarried)) NewCarried.Count += 1; // CMIS:385-386 carried.grow(1)
            }
            else NewCarried.Count -= 1; // CMIS:388-389 carried.shrink(1)
            MCNormalize(NewCarried);
            MCSetCarried(NewCarried); // the menu carried stack is mutated in place (CMIS:384-397)
        }
        else if (!MCIsEmpty(Clicked) && MCIsEmpty(Carried)) // CMIS:391-393
        {
            const int32 Count = bQuickKey ? MCItemMax(Clicked) : Clicked.Count; // CMIS:392 quickKey ? getMaxStackSize : getCount
            MCSetCarried(MCCopyWithCount(Clicked, Count)); // CMIS:393 setCarried(clicked.copyWithCount(count)); the grid view keeps its item
        }
        else if (Button == 0) MCSetCarried(MCEmpty()); // CMIS:394-395
        else if (!MCIsEmpty(GMCHudState.CarriedItem)) { FSlot NewCarried = GMCHudState.CarriedItem; NewCarried.Count -= 1; MCNormalize(NewCarried); MCSetCarried(NewCarried); } // CMIS:396-397 carried.shrink(1)
    }
    else // CMIS:399-414 menu != null: picker hotbar row (45..53), QUICK_CRAFT on any slot, or no slot with QUICK_CRAFT
    {
        const FSlot OldItemStack = bHasSlot ? MCSlotGet(S, SL) : MCEmpty(); // CMIS:400 menu.getSlot(slot.index).getItem()
        MCDoClick(S, 0, SlotId, Button, Input, Touched, Add, Drop); // CMIS:401 , ACM:126
        if ((Button & 3) == 2) MCBroadcast(Touched, Add); // CMIS:402-403 getQuickcraftHeader(buttonNum) == 2 -> broadcastChanges
        else if (bHasSlot)
        {
            // CMIS:404 Inventory.isHotbarSlot(slot.getContainerSlot()): picker hotbar slot x = SlotId - 45 (ACM:74-78),
            // a grid slot never changes the inventory.
            const bool bHotbar = !SL.bGrid; // Inventory.isHotbarSlot = 0..8 (Inventory.java)
            if (bHotbar && S.Tab != FMCCreativeScreen::INVENTORY_TAB)
            {
                if (Input == FMCCreativeScreen::CI_THROW && !MCIsEmpty(OldItemStack) && !MCIsEmpty(GMCHudState.CarriedItem)) // CMIS:405
                {
                    const int32 NumToDrop = Button == 0 ? 1 : OldItemStack.Count; // CMIS:406
                    const FSlot ToDrop = MCCopyWithCount(OldItemStack, NumToDrop); // CMIS:407
                    FSlot Shrunk = OldItemStack;
                    Shrunk.Count -= NumToDrop;
                    MCNormalize(Shrunk);
                    if (SL.InvIdx >= 0) { GMCHudState.Inventory[SL.InvIdx] = Shrunk; Touched.AddUnique(SL.InvIdx); } // CMIS:408 oldItemStack.shrink(numToDrop)
                    Drop(ToDrop); // CMIS:409-410 player.drop + handleCreativeModeItemDrop
                }
                MCBroadcast(Touched, Add); // CMIS:413 broadcastChanges
            }
        }
    }
}

void MCCreative_Run(FMCCreativeScreen& S, TFunctionRef<void(int32 Slot, const FMCHudState::FSlot& Stack)> Add, TFunctionRef<void(const FMCHudState::FSlot& Stack)> Drop)
{
    for (const FMCCreativeScreen::FCall& Call : S.Calls)
    {
        TArray<int32> Touched; // inventory-menu slots changed by this call, sent by the broadcastChanges Add calls
        MCSlotClickedRun(S, Call, Touched, Add, Drop);
    }
    S.Calls.Empty(); // the owner runs and empties the list (MCCreativeScreen.h:33)
}