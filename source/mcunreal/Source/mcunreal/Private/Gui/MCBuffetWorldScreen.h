// MCBuffetWorldScreen.h — the single biome customization screen, ported from CL/gui/screens/CreateBuffetWorldScreen.java (CBWS)
// over AbstractSelectionList.java (ASL), AbstractScrollArea.java (ASA), HeaderAndFooterLayout.java (HFL), FrameLayout.java (FL),
// LinearLayout.java (LL), GridLayout.java (GL), EditBox.java (EB), Button.java (B). Biome ids from m264
// world/level/biome/Biomes.java (Bi).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"

bool MCBiome_Exists(const FString& Id); // the biome registry: "minecraft:plains" or "plains"

struct FMCBuffetWorldScreen
{
    // Open: init (CBWS:58-76). InitialBiome: the overworld biome source's first possible biome (CBWS:49); empty falls back
    // to Biomes.PLAINS, else the first registered biome (CBWS:48). Builds the list filtered by the empty search (CBWS:97)
    // and selects the entry equal to InitialBiome (CBWS:73). Does not clear OnDone/OnCancel (the card).
    void Open(const FString& InitialBiome);
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
    bool Click(double Mx, double My);                            // mouseClicked: search box, list rows, then the footer buttons
    void Drag(double My, double DY) { if (bScrolling) SetScrollAmount(My < ListY() ? 0.0 : My > ListY() + ListH(GuiH) ? (double)MaxScroll() : ScrollAmount + DY * FMath::Max(1, MaxScroll()) / (double)FMath::Max(1, ListH(GuiH) - ScrollerHeight())); } // the scroll bar while it is held (ASA:38-55)
    void Release() { bScrolling = false; }
    void Wheel(double ScrollY);                                  // list scroll, scrollRate = 15 / 2 = 7 int division (ASL:40, ASA:30)
    bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); // keyPressed; Vk = GLFW keycode (KeyEvent.java:16-18)
    void Char(TCHAR C);                                          // charTyped on the focused search box (EB:369-383)
    // Done (CBWS:68-71): applySettings.accept(biome) then onClose — the selected biome id, "minecraft:<path>".
    TFunction<void(const FString&)> OnDone;
    // Cancel (CBWS:72) and Escape (onClose CBWS:53-55): back to the parent screen.
    TFunction<void()> OnCancel;

private:
    struct FMCBuffetEntry // Entry (CBWS:122-135)
    {
        FString Id;    // biome id, "minecraft:<path>" (CBWS:128)
        FString Name;  // translatable("biome.minecraft.<path>") when the key exists, else the literal id (CBWS:129-134)
    };

    TArray<FMCBuffetEntry> Entries;   // the filtered, sorted list children (CBWS:100-111 replaceEntries)
    FString BiomeId = TEXT("minecraft:plains"); // the current selection (CBWS:39,116)
    int32 SelectedIndex = -1;         // list.getSelected() (CBWS:73,85): index into Entries, -1 = null
    FMCEditBox Search;                // search box (CBWS:62): 200x15, hint createWorld.customize.buffet.search
    FString LastSearch;               // the filter the list was populated with (CBWS:65 responder -> filterEntries)
    int32 GuiW = 0, GuiH = 0;
    double ScrollAmount = 0.0;        // scrollAmount (ASA:17)
    bool bScrolling = false;          // scroll bar grabbed (ASA:18,70-73)
    int32 Focus = -1;                 // focused widget: -1 = none (CBWS has no setInitialFocus), 0 = search, 1..Num(Entries) = row,
                                      // Num+1 = Done, Num+2 = Cancel; Tab cycles (Screen traversal), a focused row is selected (ASL:301-314)

    int32 ListY() const { return 40; }                       // headerHeight = 13 + 9 + 3 + 15 (CBWS:46)
    int32 ListH(int32 H) const { return H - 40 - 33; }      // layout.getContentHeight = H - header - footer (HFL:85-87)
    int32 RowLeft(int32 W) const { return W / 2 - 110; }    // getX() + width / 2 - getRowWidth() / 2, rowWidth 220 (ASL:379-381,396-398)
    int32 ScrollBarX(int32 W) const { return RowLeft(W) + 220 + 6 + 2; } // getRowRight() + scrollbarWidth() + 2 (ASL:292-294)
    int32 RowTop(int32 Index) const;                        // repositionEntries (ASL:139-148), getFirstEntryY = getY() + 2 (ASL:100-102), rows 15 high (CBWS:95)
    int32 ContentHeight() const { return Entries.Num() * 15 + 4; } // sum of entry heights + 4 (ASL:194-202)
    int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH(GuiH)); } // (ASA:83-85)
    int32 ScrollerHeight() const;                           // resizing scrollbar (ASA:99-103)
    int32 ScrollBarY() const;                               // (ASA:109-113)
    void SetScrollAmount(double NewAmount);                 // clamp 0..maxScrollAmount (ASA:66-68)
    void Populate();                                        // filterEntries (CBWS:100-111): sort by name, filter, replaceEntries, refreshScrollAmount
    void DrawList(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // the biome list between the separators (ASL:216-223)
    void SelectEntry(int32 Index);                          // setSelected (CBWS:113-120): biome = entry, updateButtonValidity
    void SyncFocus();                                       // the search box's bFocused follows Focus (EditBox.java:558-569)
};