// MCGameRulesScreen.h — the game rules screen, ported from CL/gui/screens/worldselection/AbstractGameRulesScreen.java (AGRS),
// WorldCreationGameRulesScreen.java (WCS) and CL/gui/screens/options/InWorldGameRulesScreen.java (IWGS) over
// m264 world/level/gamerules/GameRules.java (GR), GameRule.java (Rule), GameRuleCategory.java (GRC).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"

// One game rule of the static table (GR:26-90, registration order = BuiltInRegistries.GAME_RULE order).
struct FMCGameRuleDef
{
    const TCHAR* Id = nullptr;   // registry id, GR:26-90 first argument
    int32 Category = 0;          // index into GMCGameRuleCategoryIds (display order, GRC:12-18 sorted by id at AGRS:312-314)
    bool bIsBool = true;         // visitBoolean vs visitInteger (GR:165-199 registerBoolean/registerInteger)
    bool bBoolDefault = true;    // boolean default (GR:26-90 third argument)
    int32 IntDefault = 0;        // integer default (GR:39,49-56,62-68,72,74)
    int32 IntMin = 0;            // bounds min: atLeast(min) (GR:171-173) or between(min,max) (GR:175-177)
    int32 IntMax = 0;            // bounds max; bHasMax false = unbounded (MinMaxBounds.Bounds.atLeast)
    bool bHasMax = false;
    bool bNeedsMinecartImprovements = false; // requiredFeatures FeatureFlagSet.of(FeatureFlags.MINECART_IMPROVEMENTS) (GR:53-55)
};

// Category ids in display order: GRC:12-18 registers player, mobs, spawning, drops, updates, chat, misc but the
// list sorts categories by getDescriptionId = the id string (AGRS:312-314): chat, drops, misc, mobs, player, spawning, updates.
extern const TCHAR* const GMCGameRuleCategoryIds[7];

struct FMCRuleRow
{
    bool bIsCategory = false;
    int32 Category = 0;   // category header row
    int32 RuleIndex = 0;  // rule row: index into the static table
};

struct FMCGameRulesScreen
{
    // Open: init (AGRS:68-80) + setInitialFocus (AGRS:94-99, the search box). bInWorld: the in-world screen shows
    // loading dots until the server values arrive (IWGS:40-45); the world creation screen lists the defaults at once (WCS:12-15).
    // Does not clear OnDone/OnCancel (the card: Open must not clear the callbacks).
    void Open(bool bInWorld);
    // onGameRuleValuesUpdated (IWGS:88-107): id -> serialized value from the server; only rules the server sent are listed (IWGS:91-97),
    // a value that fails to deserialize keeps the rule default (IWGS:109-114). Removes the loading dots and populates the list.
    void Values(const TMap<FString,FString>& FromServer);
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
    bool Click(double Mx, double My);                       // mouseClicked: widgets then the list rows (Screen.java:127-131)
    bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); // keyPressed; Vk = GLFW keycode (KeyEvent.java:16-18)
    void Char(TCHAR C);                                     // charTyped on the focused edit box (EditBox.java:369-383)
    void Wheel(double ScrollY);                             // list scroll, scrollRate = 24 / 2 = 12 (AbstractSelectionList.java:40)
    void Drag(double My, double DY);                        // scroll bar drag; Release ends it
    void Release() { bScrolling = false; }
    void Preset(const TMap<FString,FString>& Changed);      // after Open(false): rules changed earlier on the create world screen
    bool HasPendingChanges() const;                         // in world: Cancel asks first (IWGS:66-78)
    bool bMinecartImprovements = false;                     // the world has the minecart_improvements feature; set before Open
    // Done (AGRS:76, IWGS:48-56): the changed values only, id -> serialized current value, against the initial values.
    TFunction<void(const TMap<FString,FString>&)> OnDone;
    // Cancel / onClose discard (AGRS:77,117-119; WCS:22-25). The in-world discard confirmation (IWGS:66-78) is the caller's screen.
    TFunction<void()> OnCancel;

private:
    struct FMCRowState // per rule: the integer input and the invalid flag (AGRS:216-244, IWGS)
    {
        FMCEditBox Input;
        bool bInvalid = false; // invalidEntries (AGRS:47,101-109): a failed deserialize marks the entry and disables Done (AGRS:111-115)
    };

    bool bInWorld = false;
    bool bLostInvalid = false;    // an invalid entry was filtered away: Done stays off, as in Java
    bool bWaitingServer = false;  // loading dots until Values (IWGS:31-32,40-45)
    TArray<FMCGameRuleDef> Table; // copy of the static table, registry order
    TArray<FString> Current;      // current serialized value per rule (gameRules.getAsString, GR:219-221)
    TArray<FString> Initial;      // initialValues (IWGS:27): the server values or the defaults
    TArray<FMCRowState> States;   // per rule index
    TArray<FMCRuleRow> Rows;      // populated list (AGRS:270-329)
    FMCEditBox Search;            // searchBox (AGRS:62-66): 200x15, hint gui.game_rule.search
    FString LastSearch;           // the filter the list was populated with (AGRS:65 responder -> filterGameRules :125-131)
    TSet<FString> ServerIds;      // serverProvidedRules (IWGS:28,91-97): in-world only these rules are listed
    int32 GuiW = 0, GuiH = 0;
    double ScrollAmount = 0.0;    // scrollAmount (AbstractScrollArea.java:17)
    bool bScrolling = false;      // scroll bar grabbed (AbstractScrollArea.java:18,70-73)
    int32 Focus = 0;              // focused widget: 0 = search, 1..Num(Rows) = row widget, Num(Rows)+1 = Done, +2 = Cancel; setInitialFocus (AGRS:94-99)

    int32 ListY() const { return 36; }                       // headerHeight (int)(12.0 + 9.0 + 15.0) (AGRS:59)
    int32 ListH(int32 H) const { return H - 36 - 33; }       // getContentHeight (HeaderAndFooterLayout.java:85-87), footer 33 (AGRS:59)
    int32 RowLeft(int32 W) const { return W / 2 - 110; }    // getX() + width / 2 - getRowWidth() / 2, rowWidth 220 (AbstractSelectionList.java:379-381,396-398)
    int32 ScrollBarX(int32 W) const { return RowLeft(W) + 220 + 6 + 2; } // getRowRight() + scrollbarWidth() + 2 (AbstractSelectionList.java:292-294)
    int32 RowTop(int32 Index) const;                        // repositionEntries (AbstractSelectionList.java:139-148), rows 24 high (AGRS:255)
    int32 ContentHeight() const { return Rows.Num() * 24 + 4; } // sum of entry heights + 4 (AbstractSelectionList.java:194-202)
    int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH(GuiH)); }
    int32 ScrollerHeight() const;                           // resizing scrollbar (AbstractScrollArea.java:99-103)
    int32 ScrollBarY() const;                               // (AbstractScrollArea.java:109-113)
    void SetScrollAmount(double NewAmount);                 // clamp 0..maxScrollAmount (AbstractScrollArea.java:66-68)
    void Populate();                                       // populateChildren (AGRS:270-329): filter, group by category, sort
    void DrawList(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // the rule list between the separators
    void ResponderSearch();                                // the search box responder (AGRS:65 -> filterGameRules :125-131)
    void ResponderInt(int32 RuleIndex);                     // the integer edit box responder (AGRS:223-233)
    void ToggleBool(int32 RuleIndex);                       // cycleValue(1) over [TRUE, FALSE] (AbstractCycleButton.java:68-74; CycleButton.java:17)
    void DonePressed();                                     // onDone (AGRS:76): collect changed entries (IWGS:48-56) then closeAndApplyChanges
    void SyncFocus();                                       // setFocused handoff (EditBox.java:558-569): the bFocused flags follow Focus
};