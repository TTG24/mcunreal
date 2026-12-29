// MCExperimentsScreen.cpp — Q217: the experiments trio. Geometry from ExperimentsScreen.java (ES),
// ConfirmExperimentalFeaturesScreen.java (CSEF), SwitchGrid.java (SG), HeaderAndFooterLayout.java (HFL),
// ScrollableLayout.java (SL), AbstractContainerWidget.java (ACW), AbstractScrollArea.java (ASA),
// ContainerEventHandler.java (CEH), AbstractWidget.java (AW), MultiLineTextWidget.java (MLTW),
// ObjectSelectionList.java (OSL), AbstractSelectionList.java (ASL), FrameLayout.java (FL), GridLayout.java (GL),
// LinearLayout.java (LL), StringWidget.java (SW), Button.java (B), FeatureFlags.java (FF).
#include "Gui/MCExperimentsScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split / MCGui_Head / MCGui_Width (MCGuiDraw.h:14-17)
#include "Gui/MCTooltip.h" // MCLang (MCTooltip.h:28)

namespace
{
    // Language.getInstance().has(translationKey): binary search over the UTF-8-sorted table (MCTooltip.cpp:71-83).
    bool GMCExpHasLang(const TCHAR* Key) { return MCLang_Has(Key); }

    // Component.translatable(key, args): each %s takes the next arg in order (TranslatableContents.java; MCStatsScreen.cpp:13-23).
    FString GMCExpLangArgs(const TCHAR* Key, const TArray<FString>& Args)
    {
        FString S = MCLang(Key);
        for (const FString& A : Args)
        {
            const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
            if (I == INDEX_NONE) break;
            S = S.Left(I) + A + S.RightChop(I + 2);
        }
        return S;
    }

    // Font.split at MaxWidth, capped at MaxRows with "..." appended to the last row (MultiLineLabel.java:75-90; MCConfirmScreens.cpp:12-22).
    void GMCExpSplitRows(const FMCRichText& Text, int32 MaxWidth, int32 MaxRows, TArray<FMCRichText>& Out)
    {
        MCGui_Split(Text, MaxWidth, Out);
        if (Out.Num() > MaxRows)
        {
            FMCRichText Last = MCGui_Head(Out[MaxRows - 1], MCGui_Width(Out[MaxRows - 1]) - MCGui_Width(MCPlainText(TEXT("..."))));
            FMCTextRun Ell; Ell.Text = TEXT("..."); Last.Add(Ell);
            Out[MaxRows - 1] = MoveTemp(Last);
            Out.RemoveAt(MaxRows, Out.Num() - MaxRows);
        }
    }
}

// Open (ES:43-49): the packs in repository order; each display label is translatable("dataPack.<id>.name") when the key
// exists, else the pack title (ES:74-77). init (ES:51-72) sets no initial focus.
void FMCExperimentsScreen::Open(const TArray<FMCExpPack>& InPacks)
{
    Packs = InPacks;
    Labels.Reset();
    for (const FMCExpPack& P : Packs)
    {
        const FString Key = FString::Printf(TEXT("dataPack.%s.name"), *P.Id); // ES:75
        Labels.Add(GMCExpHasLang(*Key) ? MCLang(*Key) : P.Title); // ES:76
    }
    ScrollAmount = 0.0;
    bScrolling = false;
    Focus = -1;
}

// scrollerHeight (ASA:99-103,148-150): resizing scrollbar -> clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)).
int32 FMCExperimentsScreen::ScrollerHeight() const
{
    return FMath::Clamp((int32)((float)(Lay.SLH * Lay.SLH) / (float)FMath::Max(1, Lay.GridH)), 32, FMath::Max(Lay.SLH - 8, 32));
}

// scrollBarY (ASA:109-113): getY() when not scrollable, else max(getY(), (int)scrollAmount * (height - scrollerHeight) / maxScrollAmount + getY()).
int32 FMCExperimentsScreen::ScrollBarY() const
{
    if (MaxScroll() == 0) return Lay.SLy;
    return FMath::Max(Lay.SLy, (int32)ScrollAmount * (Lay.SLH - ScrollerHeight()) / MaxScroll() + Lay.SLy);
}

void FMCExperimentsScreen::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // ASA:66-68

// Tab cycling (CEH.handleTabNavigation :148-176: +-1 with wrap from no focus) plus the keyboard scroll of the focused
// child (ACW Container.setFocused :241-255: topDelta < 0 or bottomDelta > 0 -> scroll by the delta +- scrollRate 10, SL:34).
void FMCExperimentsScreen::TabFocus(bool bShift)
{
    const int32 Count = 2 * Packs.Num() + 3;
    Focus = bShift ? (Focus <= 0 ? Count - 1 : Focus - 1) : (Focus + 1) % Count;
    if (Focus >= 1 && Focus <= 2 * Packs.Num())
    {
        const int32 I = (Focus - 1) / 2; // label i = 1 + 2i, button i = 2 + 2i
        const int32 ChildY = Focus % 2 == 1 ? Lay.GridY + 10 + 42 * I : Lay.GridY + 4 + 42 * I;
        const int32 ChildH = Focus % 2 == 1 ? 9 : 20;
        const int32 TopDelta = ChildY - Lay.SLy;
        const int32 BottomDelta = ChildY + ChildH - (Lay.SLy + Lay.SLH);
        if (TopDelta < 0) SetScrollAmount(ScrollAmount + TopDelta - 10);
        else if (BottomDelta > 0) SetScrollAmount(ScrollAmount + BottomDelta + 10);
    }
}

void FMCExperimentsScreen::Draw(FMCGuiList& L, int32 NewGuiW, int32 NewGuiH, int32 Mx, int32 My, double NowMs)
{
    GuiW = NewGuiW;
    GuiH = NewGuiH;
    L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground: level == null -> menu_background
    const int32 N = Packs.Num();
    // Title header (ES:26,52; HFL:107,130-132): StringWidget centred in the 33px header frame (HFL:33; FL:113-116),
    // y = round(0.5 * (33 - 9)) = 12.
    const FMCRichText Title = MCPlainText(MCLang(TEXT("selectWorld.experiments"))); // ES:26; MCLang.generated.h:6802
    const int32 TitleW = L.WidthOf(Title);
    L.String(Title, (int32)(0.5 * (GuiW - TitleW)), 12, -1);
    // Grid column 0 (SG:78,139-141; GL:38-51): max of the 255-wide spacer and the widest label.
    Lay.LabelW.Reset();
    int32 Col0 = 255; // SG:78 SpacerElement.width(299 - 44)
    for (int32 I = 0; I < N; ++I)
    {
        const int32 W = L.WidthOf(MCPlainText(Labels[I]));
        Lay.LabelW.Add(W);
        Col0 = FMath::Max(Col0, W);
    }
    // Info line (ES:27-28,54): selectWorld.experiments.info in RED, split at 310, every line kept (no maxRows).
    Lay.InfoLines.Reset();
    MCGui_Split(MCPlainText(MCLang(TEXT("selectWorld.experiments.info"))), 310, Lay.InfoLines); // ES:28,54
    for (FMCRichText& Line : Lay.InfoLines)
        for (FMCTextRun& R : Line) { R.bHasColor = true; R.Color = 0xFF5555; } // ES:27 RED
    const int32 InfoH = Lay.InfoLines.Num() * 9 + 15; // lineHeight 9 (MLTW:53,61) + paddingBottom 15 (ES:54)
    // Grid (SG:76-91,137-180): two rows per switch — the label row 20 high and the info row 14 high (9L - 4 + 18 - 9L,
    // SG:174-179), rowSpacing 4 (SG:77); the spacer row is 0 high, so the first label row sits at y = 4 (GL:62-66).
    const int32 GridH = 42 * N;
    const int32 GridW = Col0 + 44; // the button column is 44 wide (SG:79,159)
    // ScrollableLayout (ES:64-65): minWidth 310; container width = max(content width, 310) + 2 * scrollbarReserve 10 (SL:58-61,95-99,274-276).
    const int32 SLW = FMath::Max(GridW, 310) + 20;
    const int32 SLH0 = FMath::Min(GridH, 130); // setMaxHeight(130) (ES:29,81; SL:68-72)
    // Contents frame (HFL:115-119): min width W, children centred (HFL:34; FL:113-116); y = min(63, H - 33 - content height).
    const int32 ContentsY = FMath::Min(63, GuiH - 33 - (InfoH + SLH0));
    const int32 LLx = (int32)(0.5 * (GuiW - SLW));
    Lay.SLx = LLx;
    Lay.SLy = ContentsY + InfoH; // the LL is vertical: the scroll area sits below the info row (ES:53-54)
    // repositionElements (ES:80-85): extra = H - 33 - scrollArea bottom; setMaxHeight(SLH0 + extra) -> SLH = min(gridH, H - 33 - SLy).
    const int32 SLH = FMath::Min(GridH, GuiH - 33 - Lay.SLy);
    Lay.GridX = Lay.SLx + 10; // content x = container x + scrollbarReserve 10 (SL:258-261,274-276)
    Lay.GridY = Lay.SLy - (int32)ScrollAmount; // verticalOffset = -(int)scrollAmount, yAlignment 0 (SL:263-266,269-272)
    Lay.TitleW = TitleW;
    Lay.Col0 = Col0;
    Lay.GridH = GridH;
    Lay.SLW = SLW;
    Lay.SLH = SLH; SetScrollAmount(ScrollAmount); // refreshScrollAmount
    Lay.InfoH = InfoH;
    Lay.ContentsY = ContentsY;
    // Info lines, left aligned at the scroll area x (MLTW:66 LEFT; ES:54 has no setCentered).
    for (int32 J = 0; J < Lay.InfoLines.Num(); ++J)
        L.String(Lay.InfoLines[J], Lay.SLx, ContentsY + 9 * J, -1);
    // Container (ACW Container:184-195): raw scissor at the container rect, children culled individually, then the scrollbar.
    L.Clip((double)Lay.SLx, (double)Lay.SLy, (double)(Lay.SLx + Lay.SLW), (double)(Lay.SLy + Lay.SLH));
    for (int32 I = 0; I < N; ++I)
    {
        const int32 BaseY = Lay.GridY + 42 * I; // the switch's label row position (GL:62-66)
        // Label (SG:138-141): StringWidget at (row, 0) centred in the 20px row -> y = row + round(0.5 * 11) = BaseY + 10, height 9 (SW).
        const int32 LabelY = BaseY + 10;
        if (LabelY + 9 >= Lay.SLy && LabelY <= Lay.SLy + Lay.SLH) // child cull (ACW Container:188)
            L.String(MCPlainText(Labels[I]), Lay.GridX, LabelY, -1);
        // Button (SG:143-164): CycleButton 44x20 at (row, 1), right aligned in the 44 column -> x = GridX + Col0, y = the label row.
        if (BaseY + 24 >= Lay.SLy && BaseY + 4 <= Lay.SLy + Lay.SLH)
        {
            FMCButton B;
            B.X = Lay.GridX + Col0;
            B.Y = BaseY + 4;
            B.W = 44;
            B.H = 20;
            B.Text = MCPlainText(MCLang(Packs[I].bSelected ? TEXT("options.on") : TEXT("options.off"))); // displayOnlyValue (SG:143-144)
            B.bActive = true;
            B.bFocused = Focus == 2 + 2 * I;
            B.bKeyboard = B.bFocused;
            B.Draw(L, Mx, My, NowMs);
        }
        // Info (SG:168-180): GRAY copy split at 255 (299 - 44), max 2 rows, paddingTop -4 -> y = info row (28 + 42i) - 4 = BaseY + 24.
        TArray<FMCRichText> Desc;
        GMCExpSplitRows(MCPlainText(Packs[I].Description), 255, 2, Desc); // SG:171-172
        for (FMCRichText& Line : Desc)
            for (FMCTextRun& R : Line) { R.bHasColor = true; R.Color = 0xAAAAAA; } // SG:168 GRAY
        const int32 InfoY = BaseY + 24;
        if (InfoY + Desc.Num() * 9 >= Lay.SLy && InfoY <= Lay.SLy + Lay.SLH)
            for (int32 J = 0; J < Desc.Num(); ++J)
                L.String(Desc[J], Lay.GridX, InfoY + 9 * J, -1);
    }
    L.Unclip();
    // Scrollbar (ACW Container:194 -> ASA:115-140): scrollable -> background then scroller.
    if (MaxScroll() > 0)
    {
        L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), Lay.SLy, 6, Lay.SLH);
        L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight());
    }
    // Footer (ES:67-70): horizontal LinearLayout spacing 8 with Done then Cancel, 150x20 (B:12-15), centred in the
    // 33px footer frame (HFL:34,111-114): y = H - 33 + round(0.5 * (33 - 20)) = H - 26 (FL:113-116).
    const int32 FooterY = GuiH - 26;
    const int32 FooterX = (int32)(0.5 * (GuiW - 308)); // LL width 150 + 8 + 150 (ES:67-69)
    FMCButton Done;
    Done.X = FooterX;
    Done.Y = FooterY;
    Done.W = 150;
    Done.H = 20;
    Done.Text = MCPlainText(MCLang(TEXT("gui.done"))); // ES:68; MCLang.generated.h:4345
    Done.bActive = true;
    Done.bFocused = Focus == 2 * N + 1;
    Done.bKeyboard = Done.bFocused;
    Done.Draw(L, Mx, My, NowMs);
    FMCButton Cancel;
    Cancel.X = FooterX + 158; // 150 + spacing 8 (ES:67)
    Cancel.Y = FooterY;
    Cancel.W = 150;
    Cancel.H = 20;
    Cancel.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // ES:69; MCLang.generated.h:4308
    Cancel.bActive = true;
    Cancel.bFocused = Focus == 2 * N + 2;
    Cancel.bKeyboard = Cancel.bFocused;
    Cancel.Draw(L, Mx, My, NowMs);
}

// Screen mouseClicked visits the widgets in order (HFL:90-94): the title header, then the container, then the footer.
bool FMCExperimentsScreen::Click(double Mx, double My)
{
    const int32 N = Packs.Num();
    // Title header (ES:52): consumes clicks in its rect (AW:122-137).
    const int32 TitleX = (int32)(0.5 * (GuiW - Lay.TitleW));
    if (Mx >= TitleX && My >= 12 && Mx < TitleX + Lay.TitleW && My < 21) return true;
    // The scroll bar grab comes before the container's children (ACW:73-76 updateScrolling; ASA:70-77).
    if (MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= Lay.SLy && My < Lay.SLy + Lay.SLH)
    {
        bScrolling = true;
        return true;
    }
    // Container children in add order (SG:173-176): label, then button per switch; the info widgets are inactive
    // (MLTW:28) and never hit. A child is hit by its own rect (AW:173-175), even when scrolled outside the scissor.
    for (int32 I = 0; I < N; ++I)
    {
        const int32 BaseY = Lay.GridY + 42 * I;
        const int32 LabelW = I < Lay.LabelW.Num() ? Lay.LabelW[I] : 0;
        if (Mx >= Lay.GridX && My >= BaseY + 10 && Mx < Lay.GridX + LabelW && My < BaseY + 19)
        {
            Focus = 1 + 2 * I; // the clicked label takes the focus (CEH:46-52)
            return true;
        }
        if (Mx >= Lay.GridX + Lay.Col0 && My >= BaseY + 4 && Mx < Lay.GridX + Lay.Col0 + 44 && My < BaseY + 24)
        {
            MCUi_Mark(); Packs[I].bSelected = !Packs[I].bSelected; // CycleButton.onPress toggles the value (SG:143-144)
            Focus = 2 + 2 * I;
            return true;
        }
    }
    // Footer (ES:68-70).
    const int32 FooterY = GuiH - 26;
    const int32 FooterX = (int32)(0.5 * (GuiW - 308));
    if (Mx >= FooterX && My >= FooterY && Mx < FooterX + 150 && My < FooterY + 20)
    {
        MCUi_Mark(); if (OnDone)
        {
            // onDone (ES:97-108): the selected packs in Packs order, then reversed (Lists.reverse ES:104).
            TArray<FMCExpPack> Selected;
            for (int32 I = N - 1; I >= 0; --I)
                if (Packs[I].bSelected) Selected.Add(Packs[I]);
            OnDone(Selected);
        }
        return true;
    }
    if (Mx >= FooterX + 158 && My >= FooterY && Mx < FooterX + 308 && My < FooterY + 20)
    {
        MCUi_Mark(); if (OnCancel) OnCancel(); // onClose (ES:69,93-95)
        return true;
    }
    bScrolling = false;
    return false;
}

// mouseScrolled on the container (ASA:28-35): scrollAmount - scrollY * scrollRate; scrollRate 10 (SL:34 defaultSettings).
void FMCExperimentsScreen::Wheel(double ScrollY)
{
    if (MaxScroll() > 0 && MCGui_MouseIn(Lay.SLx, Lay.SLy, Lay.SLx + Lay.SLW, Lay.SLy + Lay.SLH)) SetScrollAmount(ScrollAmount - ScrollY * 10.0); // over the container
}

// keyPressed: Escape closes (ES:93-95); Tab cycles the focus (no initial focus); Enter (40) / Space (44) / keypad Enter
// (88) presses the focused widget — a button toggles, Done/Cancel fire; the title and labels have no press action.
bool FMCExperimentsScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
    if (Vk == 41) // Escape
    {
        if (OnCancel) OnCancel();
        return true;
    }
    const int32 N = Packs.Num();
    const int32 Count = 2 * N + 3; // title + label/button per switch + Done + Cancel (AW:164-170; the info widgets are inactive, MLTW:28)
    if (Vk == 9 || Vk == 43) // Tab
    {
        TabFocus(bShift);
        return true;
    }
    const bool bPress = Vk == 40 || Vk == 44 || Vk == 88;
    if (!bPress) return false;
    if (Focus >= 2 && Focus <= 2 * N && Focus % 2 == 0) // button i = 2 + 2i
    {
        Packs[(Focus - 2) / 2].bSelected = !Packs[(Focus - 2) / 2].bSelected; // CycleButton press toggles (SG:143-144)
        return true;
    }
    if (Focus == 2 * N + 1) // Done
    {
        if (OnDone)
        {
            TArray<FMCExpPack> Selected;
            for (int32 I = N - 1; I >= 0; --I)
                if (Packs[I].bSelected) Selected.Add(Packs[I]); // ES:99-105 Packs order, reversed by ES:104
            OnDone(Selected);
        }
        return true;
    }
    if (Focus == 2 * N + 2) // Cancel
    {
        if (OnCancel) OnCancel();
        return true;
    }
    return false; // title and labels are StringWidgets with no press action (AW:109-110, no keyPressed override)
}

void FMCExperimentsScreen::Char(TCHAR C)
{
    // No widget on the screen takes text input (no edit box; CEH.charTyped :94-96 routes to the focused widget only).
}

// Open (CSEF:34,37-41): the packs whose toggle is on — what Details lists. init (CSEF:49-64) sets no initial focus.
void FMCConfirmExperimentsScreen::Open(const TArray<FMCExpPack>& InEnabledPacks)
{
    EnabledPacks = InEnabledPacks;
    Focus = -1;
}

void FMCConfirmExperimentsScreen::Draw(FMCGuiList& L, int32 NewGuiW, int32 NewGuiH, int32 Mx, int32 My, double NowMs)
{
    GuiW = NewGuiW;
    GuiH = NewGuiH;
    L.MenuBackground(GuiW, GuiH, false);
    // Title (CSEF:28,53): StringWidget spanning both columns, horizontally centred (CSEF:52).
    const FMCRichText Title = MCPlainText(MCLang(TEXT("selectWorld.experimental.title"))); // MCLang.generated.h:6802
    TitleW = L.WidthOf(Title);
    // Message (CSEF:29,54-55): MLTW centred, max width 310, every line kept (no maxRows). Inactive (MLTW:28), white.
    MsgLines.Reset();
    MCGui_Split(MCPlainText(MCLang(TEXT("selectWorld.experimental.message"))), 310, MsgLines); // MCLang.generated.h:6801
    MsgW = 0;
    for (const FMCRichText& Line : MsgLines) MsgW = FMath::Max(MsgW, MCGui_Width(Line));
    MsgH = MsgLines.Num() * 9; // lineHeight 9 (MLTW:53,61)
    // Grid columns (CSEF:35,51-60; GL:38-51): columnSpacing 10. The span-2 children split their width with Divisor
    // (Divisor.java:31-45): col0 part = (w - 10) / 2, col1 part = (w - 10) / 2 + (w - 10) % 2. The 150-wide buttons
    // (Proceed/Back) and the 100-wide Details (span 2 -> 45 each) floor the columns.
    const int32 TitlePart0 = (TitleW - 10) / 2;
    const int32 TitlePart1 = TitlePart0 + (TitleW - 10) % 2;
    const int32 MsgPart0 = (MsgW - 10) / 2;
    const int32 MsgPart1 = MsgPart0 + (MsgW - 10) % 2;
    Col0 = FMath::Max(150, FMath::Max(TitlePart0, MsgPart0));
    Col1 = FMath::Max(150, FMath::Max(TitlePart1, MsgPart1));
    GridW = Col0 + 10 + Col1; // GL:87
    // Rows (GL:62-66, rowSpacing 20): title 9, message 9L, Details 20, buttons 20 -> GridH = 109 + 9L.
    const int32 GridH = 109 + MsgH;
    // Centred in the screen (CSEF:68; FL:113-116 alignInDimension).
    GridX = (int32)(0.5 * (GuiW - GridW));
    GridY = (int32)(0.5 * (GuiH - GridH));
    // Title (row 0, y = GridY; centred in the full grid width, AbstractChildWrapper.setX :73-78 with xAlign 0.5).
    TitleX = GridX + (int32)(0.5 * (GridW - TitleW));
    // Message (row 1, y = 9 + 20 = 29; the widget is centred, its lines centred at midX = getX + width / 2, MLTW:62-64).
    const int32 MsgX = GridX + (int32)(0.5 * (GridW - MsgW));
    MsgY = GridY + 29;
    MidX = MsgX + MsgW / 2;
    // Details (row 2, y = 29 + 9L + 20 = 49 + 9L; width 100 centred, CSEF:32,56-58).
    DetX = GridX + (int32)(0.5 * (GridW - 100));
    DetY = GridY + 49 + MsgH;
    // Proceed / Back (row 3, y = 49 + 9L + 20 + 20 = 89 + 9L; left aligned in their cells, CSEF:59-60).
    BtnX0 = GridX;              // Proceed at columnXOffsets[0] = 0 (GL:56)
    BtnX1 = GridX + Col0 + 10;  // Back at columnXOffsets[1] = Col0 + columnSpacing (GL:58-60)
    BtnY = GridY + 89 + MsgH;
    L.String(Title, TitleX, GridY, -1);
    for (int32 J = 0; J < MsgLines.Num(); ++J)
        L.Centered(MsgLines[J], MidX, MsgY + 9 * J, -1);
    // Details button (CSEF:56-58): always added, opens the missing-flags list.
    FMCButton Details;
    Details.X = DetX;
    Details.Y = DetY;
    Details.W = 100;
    Details.H = 20;
    Details.Text = MCPlainText(MCLang(TEXT("selectWorld.experimental.details"))); // MCLang.generated.h:6798
    Details.bActive = true;
    Details.bFocused = Focus == 1;
    Details.bKeyboard = Details.bFocused;
    Details.Draw(L, Mx, My, NowMs);
    // Proceed (CSEF:59).
    FMCButton Proceed;
    Proceed.X = BtnX0;
    Proceed.Y = BtnY;
    Proceed.W = 150;
    Proceed.H = 20;
    Proceed.Text = MCPlainText(MCLang(TEXT("gui.proceed"))); // GUI_PROCEED; MCLang.generated.h:4274
    Proceed.bActive = true;
    Proceed.bFocused = Focus == 2;
    Proceed.bKeyboard = Proceed.bFocused;
    Proceed.Draw(L, Mx, My, NowMs);
    // Back (CSEF:60).
    FMCButton Back;
    Back.X = BtnX1;
    Back.Y = BtnY;
    Back.W = 150;
    Back.H = 20;
    Back.Text = MCPlainText(MCLang(TEXT("gui.back"))); // GUI_BACK; MCLang.generated.h:4100
    Back.bActive = true;
    Back.bFocused = Focus == 3;
    Back.bKeyboard = Back.bFocused;
    Back.Draw(L, Mx, My, NowMs);
}

// Widgets in add order (CSEF:53-60); the message is inactive (MLTW:28) and never hit (AW:123-124).
bool FMCConfirmExperimentsScreen::Click(double Mx, double My)
{
    if (Mx >= TitleX && My >= GridY && Mx < TitleX + TitleW && My < GridY + 9) return true; // the title consumes (AW:122-137)
    if (Mx >= DetX && My >= DetY && Mx < DetX + 100 && My < DetY + 20)
    {
        if (OnDetails) OnDetails(); // CSEF:56-58
        return true;
    }
    if (Mx >= BtnX0 && My >= BtnY && Mx < BtnX0 + 150 && My < BtnY + 20)
    {
        if (OnResult) OnResult(true); // Proceed -> callback.accept(true) (CSEF:59)
        return true;
    }
    if (Mx >= BtnX1 && My >= BtnY && Mx < BtnX1 + 150 && My < BtnY + 20)
    {
        if (OnResult) OnResult(false); // Back -> callback.accept(false) (CSEF:60)
        return true;
    }
    return false;
}

void FMCConfirmExperimentsScreen::Wheel(double ScrollY)
{
    // Nothing on the screen scrolls (no scroll area).
}

// keyPressed: Escape -> onClose -> callback.accept(false) (CSEF:72-74); Tab cycles the four stops; Enter / Space /
// keypad Enter press the focused button. The title (StringWidget) has no press action.
bool FMCConfirmExperimentsScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
    if (Vk == 41)
    {
        if (OnResult) OnResult(false);
        return true;
    }
    const int32 Count = 4; // title, Details, Proceed, Back (the message is inactive, MLTW:28)
    if (Vk == 9 || Vk == 43) // Tab
    {
        Focus = bShift ? (Focus <= 0 ? Count - 1 : Focus - 1) : (Focus + 1) % Count;
        return true;
    }
    const bool bPress = Vk == 40 || Vk == 44 || Vk == 88;
    if (!bPress) return false;
    if (Focus == 1)
    {
        if (OnDetails) OnDetails();
        return true;
    }
    if (Focus == 2)
    {
        if (OnResult) OnResult(true);
        return true;
    }
    if (Focus == 3)
    {
        if (OnResult) OnResult(false);
        return true;
    }
    return false;
}

void FMCConfirmExperimentsScreen::Char(TCHAR C)
{
    // No widget takes text input.
}

// Open (CSEF:110-121): the entries are the enabled packs whose printMissingFlags result is non-empty (CSEF:114-115),
// in the order given. init (CSEF:86-93) sets no initial focus or selection.
void FMCConfirmDetailsScreen::Open(const TArray<FMCExpPack>& InEnabledPacks)
{
    Entries.Reset();
    for (const FMCExpPack& P : InEnabledPacks)
        if (!P.MissingFlags.IsEmpty()) Entries.Add(P); // CSEF:115 skips the empty ones
    SelectedIndex = -1;
    ScrollAmount = 0.0;
    Focus = -1;
}

// scrollerHeight (ASA:99-103,148-150): resizing scrollbar -> clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)).
int32 FMCConfirmDetailsScreen::ScrollerHeight() const
{
    return FMath::Clamp((int32)((float)(ListH(GuiH) * ListH(GuiH)) / (float)ContentHeight()), 32, FMath::Max(ListH(GuiH) - 8, 32));
}

// scrollBarY (ASA:109-113): getY() when not scrollable, else max(getY(), (int)scrollAmount * (height - scrollerHeight) / maxScrollAmount + getY()).
int32 FMCConfirmDetailsScreen::ScrollBarY() const
{
    if (MaxScroll() == 0) return ListY();
    return FMath::Max(ListY(), (int32)ScrollAmount * (ListH(GuiH) - ScrollerHeight()) / MaxScroll() + ListY());
}

void FMCConfirmDetailsScreen::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // ASA:66-68

// scrollToEntry (ASL:254-264): topDelta = entryY - getY() - 2, bottomDelta = getBottom() - entryY - height - 2; each scrolls when negative.
void FMCConfirmDetailsScreen::ScrollToEntry(int32 Index)
{
    const int32 Top = RowTop(Index);
    const int32 TopDelta = Top - ListY() - 2;
    if (TopDelta < 0) SetScrollAmount(ScrollAmount + TopDelta);
    const int32 BottomDelta = ListY() + ListH(GuiH) - Top - 33 - 2;
    if (BottomDelta < 0) SetScrollAmount(ScrollAmount - BottomDelta);
}

// The details screen (CSEF:76-152): the title header, the pack list, then the Back button (CSEF:87-91).
void FMCConfirmDetailsScreen::Draw(FMCGuiList& L, int32 NewGuiW, int32 NewGuiH, int32 Mx, int32 My, double NowMs)
{
    GuiW = NewGuiW;
    GuiH = NewGuiH;
    L.MenuBackground(GuiW, GuiH, false);
    const int32 N = Entries.Num();
    // Title (CSEF:77,87; HFL:33,107,130-132): StringWidget centred in the 33px header frame, y = round(0.5 * (33 - 9)) = 12.
    const FMCRichText Title = MCPlainText(MCLang(TEXT("selectWorld.experimental.details.title"))); // CSEF:77; MCLang.generated.h:6800
    TitleW = L.WidthOf(Title);
    L.String(Title, (int32)(0.5 * (GuiW - TitleW)), 12, -1);
    const int32 ListBottom = ListY() + ListH(GuiH);
    const int32 RowL = RowLeft();
    // extractListBackground (ASL:229-243): level == null -> menu_list_background; blit(0, 33, getRight(), getBottom() + (int)scrollAmount, W, H - 66, 32, 32).
    L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, ListBottom + (int32)ScrollAmount, GuiW, ListH(GuiH), 32, 32);
    // enableScissor (ASL:245-252): each corner clamped to the screen.
    L.Clip(0.0, FMath::Clamp((double)ListY(), 0.0, (double)GuiH), (double)GuiW, FMath::Clamp((double)ListBottom, 0.0, (double)GuiH));
    for (int32 I = 0; I < N; ++I)
    {
        const int32 Top = RowTop(I);
        if (Top + 33 < ListY() || Top > ListBottom) continue; // child cull (ASL:349-355)
        const bool bSelected = SelectedIndex == I;
        const bool bHover = Mx >= RowL && My >= Top && Mx < RowL + RowWidth() && My < Top + 33; // the entry rectangle (ASL:448-450)
        if (bSelected || bHover)
        {
            // extractItem (ASL:357-368): selected -> outline isFocused() ? -1 : -8355712; hovered (mouse input) -> -8355712.
            const int32 Outline = bSelected ? (Focus == 1 ? -1 : -8355712) : -8355712;
            // extractSelection (ASL:370-377): the outline fill, then the inner -16777216 one pixel in.
            L.Fill(RowL, Top, RowL + RowWidth(), Top + 33, Outline);
            L.Fill(RowL + 1, Top + 1, RowL + RowWidth() - 1, Top + 32, -16777216);
        }
        // extractContent (CSEF:141-145): the bold title (CSEF:116) at (getContentX(), getContentY()) = row + 2 (ASL:470-476), colour -1.
        FMCRichText PackTitle = MCPlainText(Entries[I].Title);
        if (PackTitle.Num() > 0) PackTitle[0].bBold = true; // mergeStyles BOLD (CSEF:116)
        L.String(PackTitle, RowL + 2, Top + 2, -1);
        // The message (CSEF:117-118): translatable(".details.entry", flags) split at getRowWidth() (CSEF:124-126), every line kept.
        TArray<FString> Args;
        Args.Add(Entries[I].MissingFlags); // CSEF:117
        TArray<FMCRichText> Lines;
        MCGui_Split(MCPlainText(GMCExpLangArgs(TEXT("selectWorld.experimental.details.entry"), Args)), RowWidth(), Lines); // CSEF:118
        for (int32 J = 0; J < Lines.Num(); ++J)
            L.String(Lines[J], RowL + 2, Top + 14 + 9 * J, -1); // getContentY() + 12, lineHeight 9 (CSEF:144)
    }
    L.Unclip(); // disableScissor (ASL:220)
    // extractListSeparators (ASL:225-227): header at top - 2, footer at bottom, height 2, 32x2 texture (level == null).
    L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
    L.Texture(TEXT("textures/gui/footer_separator.png"), 0, ListBottom, 0, 0, GuiW, 2, 32, 2);
    // extractScrollbar (ASA:115-140): scrollable -> background then scroller.
    if (MaxScroll() > 0)
    {
        L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), ListY(), 6, ListH(GuiH));
        L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight());
    }
    // Back (CSEF:90): 150x20 centred in the 33px footer frame (HFL:34,111-114) -> y = H - 33 + round(0.5 * (33 - 20)) = H - 26.
    FMCButton Back;
    Back.X = (int32)(0.5 * (GuiW - 150));
    Back.Y = GuiH - 26;
    Back.W = 150;
    Back.H = 20;
    Back.Text = MCPlainText(MCLang(TEXT("gui.back"))); // GUI_BACK; MCLang.generated.h:4100
    Back.bActive = true;
    Back.bFocused = Focus == BackIndex();
    Back.bKeyboard = Back.bFocused;
    Back.Draw(L, Mx, My, NowMs);
}

// mouseClicked order (HFL:90-94): the title, the list, then Back.
bool FMCConfirmDetailsScreen::Click(double Mx, double My)
{
    const int32 N = Entries.Num();
    // Title (CSEF:87): StringWidget, consumes clicks in its rect (AW:122-137).
    const int32 TitleX = (int32)(0.5 * (GuiW - TitleW));
    if (Mx >= TitleX && My >= 12 && Mx < TitleX + TitleW && My < 21) return true;
    // The scroll bar grab (ACW:73-76 -> ASA:70-77): consumes the click; this port has no drag support.
    if (MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListY() + ListH(GuiH)) return true;
    // The rows (ASL:296-299 getChildAt; OSL:65-67 mouseClicked -> CEH:46-52 setFocused -> ASL:302-314 -> setSelected ASL:49-58).
    const int32 RowL = RowLeft();
    if (My >= ListY() && My < ListY() + ListH(GuiH)) for (int32 I = 0; I < N; ++I) // a row under the title or the buttons takes no clicks
    {
        const int32 Top = RowTop(I);
        if (Mx >= RowL && My >= Top && Mx < RowL + RowWidth() && My < Top + 33)
        {
            SelectedIndex = I;
            Focus = 1; // the list takes the focus with its selected entry (ASL:308-313,441-443)
            // setSelected (ASL:52-56): mouse input scrolls only when the entry is clipped (getContentY / getContentBottom ASL:474-488).
            if (Top + 2 < ListY() || Top + 31 > ListY() + ListH(GuiH)) ScrollToEntry(I);
            return true;
        }
    }
    // Back (CSEF:90).
    const int32 BackX = (int32)(0.5 * (GuiW - 150));
    if (Mx >= BackX && My >= GuiH - 26 && Mx < BackX + 150 && My < GuiH - 6)
    {
        if (OnBack) OnBack(); // onClose (CSEF:90,105-107)
        return true;
    }
    return false; // clicks in the list margins hit no child (CEH:41-43)
}

// mouseScrolled on the list (ASA:28-35): scrollAmount - scrollY * scrollRate; scrollRate = (9 + 2) * 3 / 2 = 16 int division
// (CSEF:111; ASL:40 defaultSettings; ASA:144-150).
void FMCConfirmDetailsScreen::Wheel(double ScrollY)
{
    if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 16.0);
}

// keyPressed: Escape -> onClose (CSEF:105-107); Tab cycles title / list / Back — entering the list selects the first
// (forward) or last (backward) entry when nothing is selected (OSL:36-42), and keyboard selection always scrolls (ASL:52-56);
// Enter (40) / Space (44) / keypad Enter (88) press the focused Back button.
bool FMCConfirmDetailsScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
    if (Vk == 41) // Escape
    {
        if (OnBack) OnBack();
        return true;
    }
    const int32 N = Entries.Num();
    const int32 Count = N > 0 ? 3 : 2; // the list is a focus stop only with entries (OSL:23-25)
    if (Vk == 9 || Vk == 43) // Tab
    {
        const int32 Prev = Focus;
        Focus = bShift ? (Focus <= 0 ? Count - 1 : Focus - 1) : (Focus + 1) % Count;
        if (Focus == 1 && Prev != 1 && N > 0) // entering the list (OSL:36-42: the selected entry, else nextEntry)
        {
            if (SelectedIndex < 0) SelectedIndex = bShift ? N - 1 : 0;
            ScrollToEntry(SelectedIndex); // keyboard input always scrolls the selected entry into view (ASL:52-56)
        }
        return true;
    }
    const bool bPress = Vk == 40 || Vk == 44 || Vk == 88;
    if (!bPress) return false;
    if (Focus == BackIndex())
    {
        if (OnBack) OnBack(); // the Back button press (CSEF:90)
        return true;
    }
    return false; // the title (StringWidget) and the list entries have no press action
}

void FMCConfirmDetailsScreen::Char(TCHAR C)
{
    // No widget takes text input.
}