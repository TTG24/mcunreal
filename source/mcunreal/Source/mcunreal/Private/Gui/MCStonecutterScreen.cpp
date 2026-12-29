// MCStonecutterScreen.cpp — Q38. Cites in the header: SS StonecutterScreen.java, ACS AbstractContainerScreen.java,
// ASA AbstractScrollArea.java, SL ScrollableLayout.java, IRB IconRadioButton.java, WS WidgetSprites.java,
// GL GridLayout.java, SM StonecutterMenu.java (26.4 sources).
#include "Gui/MCStonecutterScreen.h"
#include "Gui/MCScreen.h"      // GMCScr.LastGuiW/H tooltip clamps, Conn for registry names (same pattern as MCMerchantScreen.cpp:2)
#include "Gui/MCGuiDraw.h"     // MCGui_Split — Tooltip.splitTooltip (Tooltip.java:148-150)
#include "Gui/MCItemTooltip.h" // MCItemTooltip_Lines — getTooltipFromItem lines (SS:100 Tooltip.createForItem)
#include "Gui/MCTooltipBox.h"  // MCTooltip_Draw (Q87)
#include "Player/MCOptions.h"  // GMCOptions.Get("advancedItemTooltips") (MCMerchantScreen.cpp:6)
#include "Net/MCConnection.h"  // UMCConnection::EntityStore.ResolveRegistryName (MCMerchantScreen.cpp:7)

// Area geometry: position (leftPos+52, topPos+15) (SS:68,125); height clamped to [54,54] = 54 (SS:126-127; SL:100);
// width = max(content width, 64) + scrollbar reserve (spacing 3 + width 12) (SL:95-99; SS:120-122).
// Content = GridLayout of 16x18 buttons, 4 columns, row/column spacing 0 (SS:37-40,79-80; GL:13-14).
// Content height = rows*18 (GL:88); max scroll = max(0, contentHeight - 54) (ASA:83-85).
void FMCStonecutterScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const
{
    const int32 Count = ResultItemIds.Num();
    const int32 Rows = (Count + 3) / 4; // 4 columns (SS:37,80)
    const int32 AreaW = FMath::Max(FMath::Min(Count, 4) * 16, 64) + 3 + 12; // SL:95-99; SS:120-122
    const int32 AreaX = Left + 52, AreaY = Top + 15; // SS:68,125 (repositionElements + createScrollableLayout)
    const int32 Max = FMath::Max(0, Rows * 18 - 54); // ASA:83-85 with content height rows*18 (GL:88)
    // Screen.extractBackground draws the in-game fillGradient(0, 0, width, height, -1072689136, -804253680)
    // (Screen.java:501-503); it needs the screen size, not a struct field, so it is left to the caller as in the anvil card.
    // Labels (title at titleLabelY = 6-1 = 5, SS:53; "container.inventory" at imageHeight-94, ACS:102-105,260-263) are
    // screen-frame widgets with no struct field, as in the anvil card.
    L.Texture(TEXT("textures/gui/container/stonecutter.png"), Left, Top, 0, 0, 176, 166, 256, 256); // SS:110-113; 176x166 = ACS defaults (ACS:57-58,91-92)
    // Widget pass: the container draws its children, then the scrollbar (SL:184-195). Child y = areaY - (int)scrollAmount
    // (yAlignment 0, SL:263-272); only children intersecting the area are drawn (SL:188).
    L.Clip(AreaX, AreaY, AreaX + AreaW, AreaY + 54); // SL:185 enableScissor(getX(), getY(), getX()+width, getY()+height); height 54 (SS:126-127)
    int32 Hovered = -1; // hovered recipe button for the tooltip (IRB:68-74 extractTooltipForNextRenderPass sets the tooltip while hovered)
    for (int32 i = 0; i < Count; ++i)
    {
        const int32 BX = AreaX + (i % 4) * 16, BY = AreaY - (int32)ScrollAmount + (i / 4) * 18; // grid cell, spacing 0 (GL:58-66; SS:39-40,87 button 16x18)
        if (BY + 18 < AreaY || BY > AreaY + 54) continue; // child visibility filter (SL:188)
        const bool bHover = MouseX >= BX && MouseY >= BY && MouseX < BX + 16 && MouseY < BY + 18 && MouseY >= AreaY && MouseY < AreaY + 54; // areCoordinatesInRectangle (AW:321-323); isHighlighted = isHovered for mouse input (AW:223-228)
        if (bHover) { Hovered = i; MCGui_RequestCursor(EMCCursor::PointingHand); } // handleCursor (AW:77-81 via AB:34): IconRadioButton is a Button, always active -> hand when hovered (SS:87-102).
        // WidgetSprites(recipe_selected, recipe, recipe_selected, recipe_highlighted).get(selected, highlighted) (SS:29-34; WS:18-24):
        // selected -> recipe_selected either way; else hovered -> recipe_highlighted; else recipe.
        const FString Spr = SelectedIndex == i ? TEXT("container/stonecutter/recipe_selected")
            : (bHover ? TEXT("container/stonecutter/recipe_highlighted") : TEXT("container/stonecutter/recipe"));
        L.Sprite(Spr, BX, BY, 16, 18); // blitSprite at the button rect (IRB:51-54)
        L.Item(ResultItemIds[i], BX, BY + 1); // ItemIcon: graphics.item(stack, getX(), getY() + 1) (IRB:56-58; SS:86,92)
    }
    L.Unclip(); // SL:193 disableScissor, before the scrollbar (SL:194)
    // extractScrollbar (ASA:115-134): scroller 12x15 (scrollbarMinHeight, not resizing: ASA:99-103; SS:120),
    // scrollBarX = getRight() - 12 (ASA:105-107); scrollBarY with Java int arithmetic (ASA:109-113).
    const int32 BarX = AreaX + AreaW - 12;
    // isOverScrollbar: x in [scrollBarX, scrollBarX + scrollbarWidth], y in [getY(), getBottom()) (ASA:75-77).
    const bool bOverBar = MouseX >= BarX && MouseX <= BarX + 12 && MouseY >= AreaY && MouseY < AreaY + 54;
    if (Max > 0)
    {
        const int32 BarY = FMath::Max(AreaY, (int32)ScrollAmount * (54 - 15) / Max + AreaY); // ASA:110-112; (int) cast truncates, int division truncates
        L.Sprite(TEXT("container/stonecutter/scroller"), BarX, BarY, 12, 15); // ASA:127-129; sprite SS:35,120
        if (bOverBar) MCGui_RequestCursor(bScrolling ? EMCCursor::ResizeNS : EMCCursor::PointingHand); // extractScrollbar (ASA:130-132): resize NS while dragging, else hand.
    }
    else
    {
        L.Sprite(TEXT("container/stonecutter/scroller_disabled"), BarX, AreaY, 12, 15); // disabled sprite non-null (SS:120); ASA:119-121; sprite SS:36
        if (bOverBar) MCGui_RequestCursor(EMCCursor::NotAllowed); // extractScrollbar (ASA:119-124): not scrollable -> not allowed over the scroller.
    }
    // Tooltip of the hovered recipe button (IRB:68-74; SS:100 Tooltip.createForItem(getTooltipFromItem(mc, itemStack), itemStack)):
    // the full item tooltip lines of the recipe result, drawn like the merchant trade tooltip (MCMerchantScreen.cpp:190-210).
    if (Hovered >= 0 && Hovered < Count)
    {
        FMCHudState::FSlot TipStack; TipStack.Count = 1; TipStack.ItemId = ResultItemIds[Hovered]; // resolveForFirstStack display stack (SS:86)
        const bool bAdv = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // Options.java advancedItemTooltips (MCMerchantScreen.cpp:194)
        auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
        {
            return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143 (MCMerchantScreen.cpp:195-198)
        };
        const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(TipStack, bAdv, false, RegName); // getTooltipFromItem lines
        TArray<FMCRichText> TipLines;
        int32 TitleLines = 0;
        for (const FMCRichText& RawLine : RawLines)
        {
            TArray<FMCRichText> Out;
            MCGui_SplitLine(RawLine, 170, Out); // Tooltip.splitTooltip (:148-150)
            if (!TitleLines) TitleLines = Out.Num(); // linesBeforeExtraSpace = wrapped title lines (Tooltip.java:81,:92-99)
            TipLines.Append(Out);
        }
        MCTooltip_Draw(L, GMCScr.LastGuiW, GMCScr.LastGuiH, MouseX, MouseY, TipLines, FString(), TitleLines); // screen tooltip pass, drawn last (IRB:73; Screen.java:118-124)
    }
}

int32 FMCStonecutterScreen::Hit(int32 Left, int32 Top, int32 MouseX, int32 MouseY) const
{
    const int32 AreaX = Left + 52, AreaY = Top + 15; // SS:68,125
    for (int32 i = 0; i < ResultItemIds.Num(); ++i)
    {
        const int32 BX = AreaX + (i % 4) * 16, BY = AreaY - (int32)ScrollAmount + (i / 4) * 18; // same cell math as Draw
        if (MouseX >= BX && MouseY >= BY && MouseX < BX + 16 && MouseY < BY + 18 && MouseY >= AreaY && MouseY < AreaY + 54) // areCoordinatesInRectangle (AW:321-323)
            return SelectedIndex == i ? -1 : i; // clickMenuButton returns false when the recipe is already selected -> no packet (SS:95-97; SM:111-114)
    }
    return -1;
}

bool FMCStonecutterScreen::Scroll(double Delta)
{
    const int32 Max = FMath::Max(0, ((ResultItemIds.Num() + 3) / 4) * 18 - 54); // ASA:83-85; content height rows*18 (GL:88)
    if (Max <= 0) return false; // mouseScrolled only acts when scrollable (ASA:28-35,87-89)
    ScrollAmount = FMath::Clamp(ScrollAmount - Delta * 18, 0.0, (double)Max); // setScrollAmount(scrollAmount - scrollY * scrollRate()) (ASA:30,66-68); rate 18 (SS:120)
    return true;
}

bool FMCStonecutterScreen::Drag(int32 Left, int32 Top, int32 MouseY, double DY)
{
    (void)Left; // mouseDragged reads only event.y() and dy (ASA:38-55)
    if (!bScrolling) return false; // only while the scrollbar press set scrolling (ASA:39,70-73)
    const int32 AreaY = Top + 15; // SS:125
    const int32 Max = FMath::Max(0, ((ResultItemIds.Num() + 3) / 4) * 18 - 54); // ASA:83-85
    if (MouseY < AreaY) ScrollAmount = 0.0; // above the area -> top (ASA:40-41)
    else if (MouseY > AreaY + 54) ScrollAmount = (double)Max; // below the area -> bottom (ASA:42-43); height 54 (SS:126-127)
    else ScrollAmount += DY * ((double)FMath::Max(1, Max) / (double)FMath::Max(1, 54 - 15)); // yDragScale = max(1, maxScroll) / max(1, height - scrollerHeight) (ASA:45-48); scroller height 15 (ASA:99-103)
    ScrollAmount = FMath::Clamp(ScrollAmount, 0.0, (double)Max); // setScrollAmount clamps to [0, maxScrollAmount] (ASA:66-68)
    return true;
}