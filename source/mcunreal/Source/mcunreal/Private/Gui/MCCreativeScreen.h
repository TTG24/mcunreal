// MCCreativeScreen.h — Q128: port of c264/net/minecraft/client/gui/screens/inventory/CreativeModeInventoryScreen.java
// (menu = ItemPickerMenu, same file :961-1045; tabs m264/net/minecraft/world/item/CreativeModeTabs.java).
// Cites in MCCreativeScreen.cpp unless prefixed. Screen is 195 x 136 (:153 super(..., 195, 136));
// leftPos/topPos = ((GuiW-195)/2, (GuiH-136)/2) (AbstractContainerScreen.java:118-119).
#pragma once
#include "Gui/MCEditBox.h"

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"

struct FMCCreativeScreen
{
    // Tab ids = CreativeModeTabs.tabs() registration order (CreativeModeTabs.java:119-1737;
    // row/column/alignedRight/title key/icon/background per tab in Private/Generated/MCCreativeTabs.generated.inl:5-4282)
    enum ETab : uint8
    {
        BUILDING_BLOCKS = 0, COLORED_BLOCKS, NATURAL_BLOCKS, FUNCTIONAL_BLOCKS, REDSTONE_BLOCKS, HOTBAR, SEARCH,
        TOOLS_AND_UTILITIES, COMBAT, FOOD_AND_DRINKS, INGREDIENTS, SPAWN_EGGS, OP_BLOCKS, INVENTORY_TAB,
        NUM_TABS = 14
    };
    bool bOpTab = false; // the operator items tab exists only with permission level 2 and its option on (set every tick)
    // Key() key codes: EK_CHAT = keyChat (CreativeModeInventoryScreen.java:471), EK_DIGIT_1..9 = number keys (:482-483,
    // ACS:568 checkHotbarKeyPressed -> checkHotbarSwap ACS:402-426), EK_UP/EK_DOWN feed tryScrollGrid's isDown/isUp (:497,:502),
    // EK_PICK = keyPickItem (ACS:608 CLONE), EK_DROP = keyDrop (ACS:610 THROW)
    enum EKey : uint8 { EK_CHAT = 0, EK_DIGIT_1, EK_DIGIT_2, EK_DIGIT_3, EK_DIGIT_4, EK_DIGIT_5, EK_DIGIT_6, EK_DIGIT_7, EK_DIGIT_8, EK_DIGIT_9, EK_UP, EK_DOWN, EK_PICK, EK_DROP };
    // Click/Release result kinds; slot id -999 = clicked outside the panel (AbstractContainerScreen.java:354-355)
    enum EClickKind : uint8 { CK_NONE = 0, CK_TAB, CK_SCROLLER, CK_CREATIVE_SLOT, CK_INV_SLOT, CK_DESTROY_SLOT, CK_OUTSIDE };
    // slotClicked input kinds (ContainerInput, CreativeModeInventoryScreen.java:291-296,373-383): SWAP (hotbar digit ACS:353-360),
    // PICKUP, QUICK_MOVE (shift), THROW (drop), CLONE (ctrl+pick ACS:340), PICKUP_ALL (double press ACS:493)
    enum EClickInput : uint8 { CI_SWAP = 0, CI_PICKUP, CI_QUICK_MOVE, CI_THROW, CI_CLONE, CI_PICKUP_ALL, CI_QUICK_CRAFT };
    struct FHit { EClickKind Kind = CK_NONE; int32 Tab = -1; int32 Slot = -1; FString Tooltip; }; // Slot = menu slot index; Tooltip = tab display name (ItemTabButton.java:47)
    // One slotClicked(slot, slotId, buttonNum, containerInput) call (CMIS:284). SlotId: -999 outside, -1 none, else the menu slot id.
    // bOutside = hasClickedOutside at that moment. Click, Release and Key add calls here; the owner runs and empties the list.
    struct FCall { int32 SlotId = -1; int32 Button = 0; EClickInput Input = CI_PICKUP; bool bOutside = false; };
    TArray<FCall> Calls;

    int32 Tab = BUILDING_BLOCKS;     // selectedTab = CreativeModeTabs.getDefaultTab() (CreativeModeInventoryScreen.java:96)
    float ScrollOffs = 0.0f;         // scrollOffs (:97)
    bool bScrolling = false;         // scrolling (:98; set on scroller grab :574-576, cleared on release :584-585)
    bool bIgnoreTextInput = false;   // ignoreTextInput (:103; set :472,:484, cleared :465)
    bool bKeyboardFocus = false;     // getLastInputType().isKeyboard(): the clicked slot counts as focused only after an arrow key
    bool bHasClickedOutside = false; // hasClickedOutside (:104; computed :739-742)
    FMCEditBox Search;              // searchBox (:199-210); cleared on every tab switch (:670,:673)
    bool CapturesInput() const { return Tab == SEARCH && Search.bFocused; } // Screen.isInputCaptured
    double TabAnimMs = -10000.0;     // selected-tab squeeze animation clock (ItemTabButton.java:54-56 animationTime = 15 ticks = 750 ms)
    bool bTabAnimPending = false;    // SelectTab stamps TabAnimMs on the next Draw (SelectTab has no time source)
    int32 FocusedCreativeSlot = -1;  // focused creative grid slot for tryScrollGrid (:492-511); set on grid click in Click (stand-in for Tab-navigation focus), cleared in SelectTab (:676)
    bool bQuickCrafting = false;     // isQuickCrafting (AbstractContainerScreen.java:76)
    int32 LastClickSlot = -1;        // lastClickSlotWidget (ACS:343; menu slot id, -1 = none)
    bool bDoubleClick = false;       // doubleclick (ACS:342,461; set by Click from the caller's double-click flag)
    int32 QuickCraftType = 0;        // quickCraftingType (:77; setupQuickCrafting :389-400: right 1, clone 2, left 0)
    int32 QuickCraftButton = 0;      // quickCraftingButton (:78)
    bool bSkipNextRelease = false;   // skipNextRelease (:79; set by tryPickUpItem :386)
    int32 QuickCraftRemainder = 0;   // quickCraftingRemainder (:80; recalculateQuickCraftRemaining :290-308)
    TArray<int32> QuickCraftSlots;   // quickCraftSlots (:441; menu slot ids added while dragging)
    int32 LastQuickMovedItem = -1;   // lastQuickMoved (ACS:85; updateLastQuickMoved CMIS:292-294,548-550; -1 = empty), shift double-press QUICK_MOVE loop (ACS:494-505)
    int32 LastQuickMovedCount = 0;   // lastQuickMoved count

    // Item view ids of a tab (menu.items, ItemPickerMenu.java:962; grid shows items[(y+rowToScroll)*9+x] via scrollTo :1000-1013).
    // INVENTORY tab has no items (showTab clears :601 and fills only HOTBAR/CATEGORY :602-626).
    TFunction<const TArray<FMCHudState::FSlot>&(int32 Tab)> Items; // full stacks (item, count 1, components); set by the owner before the first Draw
    TArray<FMCHudState::FSlot> HotbarMenuItems; // Q210: menu.items of the HOTBAR tab, refilled in SelectTab (CMIS:602-623); the owner Items callback returns empty for HOTBAR (MCCreativeStacks.cpp:284-295), so the HOTBAR grid/tooltip read from here instead

    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
    void DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My); // Q192: slot/tab/destroy tooltips (CMIS:121-150 tooltipProvider), after Draw
    FHit HitTest(int32 Mx, int32 My, int32 GuiW, int32 GuiH) const; // slot or tab under the mouse (slot rect (x-1,y-1,18,18) SlotWidget.java:45; tab rect 26x32 CreativeModeInventoryScreen.java:187)
    void SelectTab(int32 T); // showTab (CreativeModeInventoryScreen.java:598-679)
    EClickKind Click(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, bool bDoubleClick, int32 GuiW, int32 GuiH); // mouseClicked (:573-580) + AbstractContainerScreen.java:338-371; Button 0 left / 1 right (ACS:325-331)
    EClickKind Release(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, int32 GuiW, int32 GuiH); // mouseReleased (:583-592) + AbstractContainerScreen.java:450-487
    bool WheelBundle(int32 Mx, int32 My, double X, double Y, int32 GuiW, int32 GuiH); // BundleMouseActions.onMouseScrolled; true: it was over a bundle with something in it
    void Scroll(int32 Mx, int32 My, double ScrollY, int32 GuiW, int32 GuiH); // mouseScrolled (:724-736)
    void Drag(int32 Mx, int32 My, int32 GuiW, int32 GuiH); // mouseDragged (:755-766) + AbstractContainerScreen.java:438-447
    bool Key(int32 Key, bool bDown, bool bCtrl, int32 Mx, int32 My, int32 GuiW, int32 GuiH); // keyPressed (:464-490) + tryScrollGrid (:492-511) + ACS:557-616; bCtrl = getContainerClickButton (ACS:333-335) + ctrl+digit tab bar (TabNavigationBar.java:228-238); returns true when consumed
    bool Char(uint16 C); // charTyped (:446-452): false when ignoreTextInput or tab != SEARCH; else EditBox input capped at maxLength 50 (:200, EditBox.java:520-526)
    void HotbarLoadOrSave(int32 Index, bool bLoadPressed, bool bSavePressed); // Q210: handleHotbarLoadOrSave (CMIS:826-850); load -> setItem(36+i) + handleCreativeModeItemAdd (:836-837), save -> storeFrom + "inventory.hotbarSaved" overlay + manager.save (:842-848)
};