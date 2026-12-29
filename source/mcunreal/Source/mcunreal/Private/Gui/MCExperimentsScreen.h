// MCExperimentsScreen.h — Q217: the experiments trio from CL/gui/screens/worldselection: ExperimentsScreen.java (ES),
// ConfirmExperimentalFeaturesScreen.java (CSEF) with its DetailsScreen/PackList (DT), over HeaderAndFooterLayout.java (HFL),
// ScrollableLayout.java (SL), LinearLayout.java (LL), GridLayout.java (GL), FrameLayout.java (FL), SwitchGrid.java (SG),
// MultiLineTextWidget.java (MLTW), ObjectSelectionList.java (OSL), AbstractSelectionList.java (ASL),
// AbstractScrollArea.java (ASA), AbstractContainerWidget.java (ACW), m264 world/flag/FeatureFlags.java (FF).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

// One experimental feature pack. Id = the pack id, in FeatureFlags registry order (FF:34-37); Title = pack.getTitle()
// (SG:138 label source, DT:116); Description = pack.getDescription() (ES:61); MissingFlags = the
// printMissingFlags(VANILLA_SET, requested) result — the requested-minus-allowed identifiers joined ", " in registry
// order (FF:18-26), empty for the vanilla pack which requests nothing (FF:40); bSelected = the user's toggle (ES:45).
struct FMCExpPack
{
    FString Id;
    FString Title;
    FString Description;
    FString MissingFlags;
    bool bSelected = false;
};

struct FMCExperimentsScreen
{
    // Open: the FEATURE packs in repository order with their current selected state (ES:43-47); each display label is
    // translatable("dataPack.<id>.name") when the key exists, else the pack title (ES:74-77). No initial focus.
    void Open(const TArray<FMCExpPack>& InPacks);
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
    bool Click(double Mx, double My); // the scroll container's children (labels, buttons), then Done, Cancel (ES:68-70)
    void Drag(double My, double DY) { if (bScrolling) SetScrollAmount(My < Lay.SLy ? 0.0 : My > Lay.SLy + Lay.SLH ? (double)MaxScroll() : ScrollAmount + DY * FMath::Max(1, MaxScroll()) / (double)FMath::Max(1, Lay.SLH - ScrollerHeight())); } // the scroll bar while it is held (ASA:38-55)
    void Release() { bScrolling = false; }
    void Wheel(double ScrollY);       // scrollRate 10 (SL:34 defaultSettings; ASA:28-35)
    bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard);
    void Char(TCHAR C); // nothing on the screen takes text input (no edit box)
    // Done (ES:68,97-108): the selected packs with the selection reversed (Lists.reverse ES:104).
    TFunction<void(const TArray<FMCExpPack>&)> OnDone;
    // Cancel / Escape (ES:69,93-95): onClose, back to world selection.
    TFunction<void()> OnCancel;

private:
    struct GMCExpLayout // computed in Draw (needs the font widths), reused by Click/Key
    {
        int32 TitleW = 0;
        int32 Col0 = 255;             // maxColumnWidths[0] = max of the 255-wide spacer and the widest label (SG:78,139-141; GL:38-51)
        int32 GridH = 0;              // 42 per switch: label row 20 + info row 14, rowSpacing 4 (SG:77,174-179; GL:62-66,88)
        int32 SLW = 330;              // max(grid width, minWidth 310) + 2 * scrollbarReserve 10 (ES:65; SL:95-99,274-276)
        int32 SLH = 0;                // min(grid height, H - 33 - scrollY) (ES:81-84)
        int32 SLx = 0, SLy = 0;       // the container rectangle (SL:127-134)
        int32 GridX = 0, GridY = 0;   // the grid inside the container: x + 10, y - (int)scrollAmount (SL:258-261,269-272)
        int32 InfoH = 0;              // the info widget height + paddingBottom 15 (ES:54; MLTW:51-54)
        int32 ContentsY = 0;          // contents frame y = min(63, H - 33 - content height) (HFL:117-119)
        TArray<int32> LabelW;         // per-switch label widths (StringWidget width = font.width)
        TArray<FMCRichText> InfoLines; // selectWorld.experimental.info split at 310, every line RED (ES:27,54)
    };

    TArray<FMCExpPack> Packs;  // the FEATURE packs, repository order (ES:43-47)
    TArray<FString> Labels;    // the resolved display labels (ES:74-77)
    double ScrollAmount = 0.0; // scrollAmount (ASA:17)
    bool bScrolling = false;   // the scroll bar is grabbed (ASA:18,70-73)
    int32 Focus = -1;          // focus stop: 0 = title, 1 + 2i = label i, 2 + 2i = button i, 2N + 1 = Done, 2N + 2 = Cancel
    int32 GuiW = 0, GuiH = 0;
    GMCExpLayout Lay;

    int32 MaxScroll() const { return FMath::Max(0, Lay.GridH - Lay.SLH); } // (ASA:83-85)
    int32 ScrollerHeight() const; // resizing scrollbar (ASA:99-103)
    int32 ScrollBarY() const;     // (ASA:109-113)
    int32 ScrollBarX() const { return Lay.SLx + Lay.SLW - 6; } // getRight() - scrollbarWidth() (ASA:105-107)
    void SetScrollAmount(double NewAmount);                    // clamp 0..maxScrollAmount (ASA:66-68)
    void TabFocus(bool bShift);                                // Tab cycling plus the keyboard scroll of the focused child (ACW Container:241-255)
};

struct FMCConfirmExperimentsScreen
{
    // Open: the packs whose toggle is on (CSEF:34,37-41) — what Details lists. No initial focus.
    void Open(const TArray<FMCExpPack>& InEnabledPacks);
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
    bool Click(double Mx, double My); // title consumed, then Details, Proceed, Back in add order (CSEF:53-61)
    void Wheel(double ScrollY);       // nothing on the screen scrolls
    bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard);
    void Char(TCHAR C); // nothing takes text input
    // Proceed / Back (CSEF:59-60): the BooleanConsumer with true / false.
    TFunction<void(bool)> OnResult;
    // Details (CSEF:56-58): open the missing-flags list.
    TFunction<void()> OnDetails;

private:
    // Layout computed in Draw: the grid (columnSpacing 10, rowSpacing 20, CSEF:35) centred in the screen (CSEF:68).
    TArray<FMCExpPack> EnabledPacks;
    int32 Focus = -1; // focus stop: 0 = title, 1 = Details, 2 = Proceed, 3 = Back (the message is inactive, MLTW:28)
    int32 GuiW = 0, GuiH = 0;
    int32 TitleW = 0, MsgW = 0, MsgH = 0;
    int32 Col0 = 150, Col1 = 150; // maxColumnWidths: max of the 150 buttons and the span-2 Divisor parts (GL:38-51; Divisor.java)
    int32 GridW = 0, GridX = 0, GridY = 0;
    int32 TitleX = 0, MsgY = 0, MidX = 0, DetX = 0, DetY = 0, BtnX0 = 0, BtnX1 = 0, BtnY = 0;
    TArray<FMCRichText> MsgLines; // selectWorld.experimental.message split at 310 (CSEF:29,54-55)
};

struct FMCConfirmDetailsScreen
{
    // Open: the enabled packs that miss non-vanilla features become entries (CSEF:113-119). No initial focus.
    void Open(const TArray<FMCExpPack>& InEnabledPacks);
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
    bool Click(double Mx, double My); // title, the scroll bar grab, the rows (select), Back (CSEF:87-91; OSL:65-67; ASL:302-314)
    void Wheel(double ScrollY);       // scrollRate 33 / 2 = 16 int division (CSEF:111; ASL:40, ASA:148-150)
    bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard);
    void Char(TCHAR C); // nothing takes text input
    // Back / Escape (CSEF:90,105-107): return to the confirm screen.
    TFunction<void()> OnBack;

private:
    TArray<FMCExpPack> Entries;  // the packs with a non-empty MissingFlags (CSEF:114-115)
    int32 SelectedIndex = -1;    // the selected entry (initial focus selects the first/last entry, OSL:36-42; ASL:302-314)
    double ScrollAmount = 0.0;   // scrollAmount (ASA:17)
    int32 Focus = -1;            // focus stop: 0 = title, 1 = the list (only with entries), then Back
    int32 GuiW = 0, GuiH = 0;
    int32 TitleW = 0;            // the title width, cached from Draw (StringWidget width = font.width)

    int32 RowWidth() const { return GuiW * 3 / 4; }             // getRowWidth (CSEF:124-126)
    int32 RowLeft() const { return GuiW / 2 - RowWidth() / 2; } // getRowLeft = getX() + width / 2 - rowWidth / 2 (ASL:379-381), getX() = 0
    int32 ListY() const { return 33; }                          // the header height (HFL:81-83; CSEF:111)
    int32 ListH(int32 H) const { return H - 66; }               // the content height H - header - footer (HFL:85-87)
    int32 RowTop(int32 Index) const { return ListY() + 2 - (int32)ScrollAmount + Index * 33; } // repositionEntries (ASL:139-148; getFirstEntryY ASL:100-102)
    int32 ContentHeight() const { return Entries.Num() * 33 + 4; } // sum of entry heights + 4 (ASL:193-202)
    int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH(GuiH)); } // (ASA:83-85)
    int32 ScrollerHeight() const; // resizing scrollbar (ASA:99-103)
    int32 ScrollBarY() const;     // (ASA:109-113)
    int32 ScrollBarX() const { return RowLeft() + RowWidth() + 8; } // getRowRight() + scrollbarWidth() + 2 (ASL:292-294)
    void SetScrollAmount(double NewAmount);                       // clamp 0..maxScrollAmount (ASA:66-68)
    void ScrollToEntry(int32 Index);                              // (ASL:254-264)
    int32 BackIndex() const { return Entries.Num() > 0 ? 2 : 1; } // the list is a focus stop only with entries (OSL:23-25)
};