// MCBookScreen.cpp — Q29. Vanilla cites (26.4 sources):
//   BookViewScreen.java   c264/net/minecraft/client/gui/screens/inventory/  (BVS)
//   BookEditScreen.java   same package                                      (BES)
//   BookSignScreen.java   same package                                      (BSS)
//   PageButton.java       same package                                      (PB)
//   LecternScreen.java    same package                                      (LS)
//   AbstractButton.java   c264/net/minecraft/client/gui/components/         (AB)
//   AbstractWidget.java   same package                                      (AW)
//   ActiveTextCollector.java c264/net/minecraft/client/gui/                 (ATC)
//   TextAlignment.java    same package                                      (TA)
//   GuiGraphicsExtractor.java c264/net/minecraft/client/gui/                (GG)
//   StringUtil.java       m264/net/minecraft/util/                          (SU)
//   CommonComponents.java m264/net/minecraft/network/chat/                  (CC)
#include "Gui/MCBookScreen.h"
#include "Gui/MCHudChatShared.h" // Q509: GMCBookEvRing + MCHC_RealEv/MCHC_RunUnder/MCHC_DispatchClick/MCHC_HoverTip shared with the chat (no copy)
#include "Gui/MCGuiDraw.h"       // MCGui_Split/MCGui_WidthF: the same split Draw paints the page with (BVS:183)
#include "Gui/MCTooltipBox.h"    // FMCBundleView + MCTooltip_Draw/MCTooltip_DrawBundle for the word hover tooltips
#include "Gui/MCLecternScreen.h" // FMCLecternScreen::PageJump: change_page on a lectern goes through the menu's button
#include "Net/MCConnection.h"    // UMCConnection::SendContainerClose for run_command's closeContainerOnServer

#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"

namespace
{
    // Button.extractContents: default sprite + centered label (Button.java Plain:132-136).
    // Sprite: widget/button, _disabled when !active, _highlighted when hovered (AB:17-21, AB:44-52).
    // Label: extractScrollingStringOverContents margin 2 (AB:40-42, AW:101-107): centerX = (x+2 + x+w-2)/2 = x + w/2,
    // textTop = (top + bottom - 9)/2 + 1 = y + 6 for height 20 (ATC:73), CENTER left = textX - width/2 (TA:16-21).
    // Inactive label colour -6250336 = 0xFFA0A0A0 (AW:342-344); active label default style colour = white.
    void DrawButton(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H, const FString& Label, bool bActive, int32 MouseX, int32 MouseY)
    {
        const bool bHover = MouseX >= X && MouseX < X + W && MouseY >= Y && MouseY < Y + H; // isHighlighted = hovered (AB:47-51)
        const FString& Sprite = !bActive ? TEXT("widget/button_disabled") : (bHover ? TEXT("widget/button_highlighted") : TEXT("widget/button")); // AB:17-21
        L.Sprite(Sprite, X, Y, W, H, -1); // blitSprite(..., ARGB.white(alpha)), alpha 255 -> -1 (AB:44-52)
        FMCRichText T = MCPlainText(Label);
        const int32 Tw = L.WidthOf(T);
        // textX = Math.clamp(centerX, left + lineWidth/2, right - lineWidth/2) (ATC:84); labels fit, clamp kept anyway.
        int32 TextX = X + W / 2; // centerX = (x + 2 + x + w - 2) / 2 (ATC:59, AW:102-103)
        TextX = FMath::Clamp(TextX, X + 2 + Tw / 2, X + W - 2 - Tw / 2);
        L.String(T, TextX - Tw / 2, Y + 6, bActive ? -1 : -6250336); // CENTER left = textX - width/2 (TA:18-20), y = y + 6 (ATC:73)
    }

    // Q509: the shown page's parsed click/hover events. Java keeps them with the component (BookAccess pages are
    // Components); the port's Ext.Pages holds bare runs (MCHudState.h:74), so the page is re-matched against
    // GMCBookEvRing (MCHudChat.cpp:683 captures every MCHudChat_ParseNbt2 result; MCConnection.cpp:2341 parses book
    // pages through it) by run count + per-run text, newest ring entry first. Rebuilt only when the shown page or
    // its text changes. An unmatched page degrades to no events (MCHC_RealEv fills defaults).
    TArray<FMCChatRunEv> GBookPageEvs;
    FString GBookPageSnap;   // the shown page's concatenated run text the match above was built from
    int32 GBookPageSnapIdx = -1;

    void MCB_SyncEvs(const TArray<FMCRichText>& Pages, int32 Page)
    {
        if (!Pages.IsValidIndex(Page)) { GBookPageEvs.Reset(); GBookPageSnap.Reset(); GBookPageSnapIdx = -1; return; }
        FString Whole; for (const FMCTextRun& R : Pages[Page]) Whole += R.Text;
        if (GBookPageSnapIdx == Page && GBookPageSnap == Whole) return; // same page, same text: keep the matched events
        GBookPageSnap = MoveTemp(Whole); GBookPageSnapIdx = Page; GBookPageEvs.Reset();
        for (int32 ri = GMCBookEvRing.Num() - 1; ri >= 0; --ri)
        {
            const TArray<FMCChatRunEv>& Evs = GMCBookEvRing[ri];
            if (Evs.Num() != Pages[Page].Num()) continue;
            bool bSame = true;
            for (int32 i = 0; i < Evs.Num(); ++i) if (Evs[i].RunText != Pages[Page][i].Text) { bSame = false; break; }
            if (bSame) { GBookPageEvs = Evs; return; }
        }
    }

    // Q509: BVS.handleClickEvent (:234-284) for the click event of the word under the mouse.
    void MCB_ClickEvent(const FMCChatRunEv& E, FMCBookScreen& Book)
    {
        if (E.Click == 7) // ChangePage (:256-260): forcePage(page - 1); the boolean result is ignored
        {
            const int32 Target = E.Page - 1;
            if (Book.bLectern && GMCHud.LecternContainerId >= 0 && GMCHud.Chat.Conn)
            {
                // The lectern's page lives in the menu: LS.forcePage (:78-86) sends sendButtonClick(100 + page) (:88-90)
                // when the page differs, exactly as the page arrows do (MCUnrealPlayerController.cpp:1834); the server's
                // data update comes back through SyncLectern (LS:97-104 dataChanged -> setPage).
                if (const int32 Id = FMCLecternScreen::PageJump(Target, Book.Page); Id >= 0 && GMCHud.SendLecternButton) GMCHud.SendLecternButton(Id);
            }
            else
                Book.Page = FMath::Clamp(Target, 0, FMath::Max(Book.Pages.Num() - 1, 0)); // setPage -> getPageInRange (BVS:81-95)
            return;
        }
        if (E.Click == 1 && Book.bLectern && GMCHud.LecternContainerId >= 0 && GMCHud.Chat.Conn)
            // RunCommand (:272-276) closes the container on the server first: BVS.closeContainerOnServer is empty
            // (:286-287), the lectern override closes the menu (LS:106-109 player.closeContainer()), mirroring the
            // Done-button path (MCUnrealPlayerController.cpp:1833).
        {
            GMCHud.Chat.Conn->SendContainerClose(GMCHud.LecternContainerId);
            GMCHud.CloseBook(); GMCHud.LecternContainerId = -1; // closeContainer -> setScreen(null) already here
        }
        // clickCommandAction(player, command, null): MCHC_SendUnattended closes the book when it sends, or lays the question over it.
        FMCEditBox Scratch; // Screen.insertText is empty for BVS (Screen.java:266-267): a suggested command vanishes
        MCHC_DispatchClick(E, Scratch, GMCHud.Chat.Conn); // ChangePage/RunCommand handled above; the rest is defaultHandleGameClickEvent (:278-281)
    }
}

void FMCBookScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY,
                         TFunctionRef<void(const FMCRichText&, int32, TArray<FMCRichText>&)> Split,
                         TFunctionRef<FString(const FString& Key)> Translate)
{
    const int32 Left = (GuiW - 192) / 2;      // backgroundLeft() (BVS:208-210; BES:105-107; BSS:92)
    const int32 Top = 2;                      // backgroundTop() (BVS:212-214; BES:109-111; BSS:93)
    const int32 MenuTop = Top + 192 + 2;      // menuControlsTop() = 196 (BVS:216-218; BES:113-115)

    // extractBackground: blit book.png at (Left, Top), u=v=0, dst 192x192 from 256x256 (BVS:202-206, BOOK_LOCATION BVS:42; BES:221-224; BSS:102-105).
    L.Texture(TEXT("textures/gui/book.png"), Left, Top, 0, 0, 192, 192, 256, 256);

    if (bSigning)
    {
        // Widget order from init(): titleBox (BSS:48), finalizeButton (BSS:56), cancelButton (BSS:57-60).
        // titleBox: EditBox((width - 114)/2 - 3, 50, 114, 20), maxLength 15, bordered false, centered, text colour
        // -16777216 = 0xFF000000, no shadow (BSS:48-53) — painted by the edit-box widget, not this list.
        // Finalize active only while the title is not blank: finalizeButton.active = !StringUtil.isBlank(value) (BSS:47,54);
        // isBlank = null/empty or all whitespace (SU:92-94).
        const bool bFinalizeActive = !(Title.IsEmpty() || Title.TrimStartAndEnd().IsEmpty()); // SU:92-94 whitespace check via trim
        DrawButton(L, GuiW / 2 - 100, 196, 98, 20, Translate(TEXT("book.finalizeButton")), bFinalizeActive, MouseX, MouseY); // BSS:43-46
        DrawButton(L, GuiW / 2 + 2, 196, 98, 20, Translate(TEXT("gui.cancel")), true, MouseX, MouseY); // GUI_CANCEL (CC:11), BSS:57-60
        // extractRenderState (BSS:90-99) runs after super (widgets) and draws three labels, colour -16777216, shadow false:
        FMCRichText EditTitle = MCPlainText(Translate(TEXT("book.editTitle"))); // EDIT_TITLE_LABEL (BSS:20, 94-95)
        L.String(EditTitle, Left + 36 + (114 - L.WidthOf(EditTitle)) / 2, 34, -16777216, false); // xo + 36 + (114 - titleHeaderWidth)/2, y 34 (BSS:95)
        // ownerText = translatable("book.byAuthor", owner.getName()).withStyle(DARK_GRAY): run colour 0x555555 (BSS:38).
        FString ByAuthor = Translate(TEXT("book.byAuthor")); // "Book by %s" (BSS:38)
        ByAuthor.ReplaceInline(TEXT("%1$s"), *Author);       // translatable argument owner.getName() (BSS:38)
        FMCRichText OwnerText;
        FMCTextRun Run; Run.Text = ByAuthor; Run.bHasColor = true; Run.Color = 0x555555; // ChatFormatting.DARK_GRAY (BSS:38)
        OwnerText.Add(Run);
        L.String(OwnerText, Left + 36 + (114 - L.WidthOf(OwnerText)) / 2, 60, -16777216, false); // y 60 (BSS:96-97)
        // FINALIZE_WARNING_LABEL via textWithWordWrap: font.split at width 114, each line y += 9 (BSS:21,98; GG:320-327).
        TArray<FMCRichText> Lines;
        Split(MCPlainText(Translate(TEXT("book.finalizeWarning"))), 114, Lines); // BSS:98 width 114
        for (int32 i = 0; i < Lines.Num(); ++i)
            L.String(Lines[i], Left + 36, 82 + i * 9, -16777216, false); // (xo + 36, 82), y += 9 per line (GG:321-323)
        return;
    }

    // Widgets first (Screen.extractRenderState draws the widget list, BVS/BES:175-178, 209-212), then visitText.
    const int32 NumPages = Pages.Num();
    // Page buttons, 23x13 at (Left + 43, Top + 157) back and (Left + 116, Top + 157) forward (BVS:122-128, PB:26; BES:90-91).
    // Sprites widget/page_forward(_highlighted) / widget/page_backward(_highlighted) (PB:14-19, PB:31-41); no label (PB:32-40).
    // Visible: view forward when Page < count - 1, edit forward when Page < 99; back when Page > 0 (BVS:150-153; BES:159-162).
    const int32 BackX = Left + 43, FwdX = Left + 116, PageBtnY = Top + 157; // PAGE_BACK/FORWARD_BUTTON_X 43/116, PAGE_BUTTON_Y 157 (BVS:48-50)
    const bool bBackVisible = Page > 0;                                       // setVisible(currentPage > 0) (BVS:152; BES:160)
    const bool bFwdVisible = bEditable ? Page < 99 : Page < NumPages - 1;     // BES:161 vs BVS:151

    // Menu buttons at menuControlsTop = 196, widget order from init().
    if (bEditable)
    {
        // BES widget order: page box (BES:87, see below), back, forward, sign, Done (BES:90-101).
        if (bBackVisible)
        {
            const bool bHover = MouseX >= BackX && MouseX < BackX + 23 && MouseY >= PageBtnY && MouseY < PageBtnY + 13;
            L.Sprite(bHover ? TEXT("widget/page_backward_highlighted") : TEXT("widget/page_backward"), BackX, PageBtnY, 23, 13, -1); // PB:17-19,33-40
        }
        if (bFwdVisible)
        {
            const bool bHover = MouseX >= FwdX && MouseX < FwdX + 23 && MouseY >= PageBtnY && MouseY < PageBtnY + 13;
            L.Sprite(bHover ? TEXT("widget/page_forward_highlighted") : TEXT("widget/page_forward"), FwdX, PageBtnY, 23, 13, -1); // PB:14-16,33-40
        }
        DrawButton(L, GuiW / 2 - 98 - 2, MenuTop, 98, 20, Translate(TEXT("book.signButton")), true, MouseX, MouseY); // SIGN_BOOK_LABEL (BES:41,93-97)
        DrawButton(L, GuiW / 2 + 2, MenuTop, 98, 20, Translate(TEXT("gui.done")), true, MouseX, MouseY);            // GUI_DONE (CC:10), BES:98-101
    }
    else if (bLectern)
    {
        // LS.createMenuControls: mayBuild -> Done + Take Book, else the base single Done (LS:57-66). No mayBuild field
        // in the struct, so both lectern buttons are drawn; vanilla picks per player permission (LS:58).
        DrawButton(L, GuiW / 2 - 98 - 2, MenuTop, 98, 20, Translate(TEXT("gui.done")), true, MouseX, MouseY);        // LS:61
        DrawButton(L, GuiW / 2 + 2, MenuTop, 98, 20, Translate(TEXT("lectern.take_book")), true, MouseX, MouseY);    // TAKE_BOOK_LABEL (LS:16,62)
        if (bFwdVisible)
        {
            const bool bHover = MouseX >= FwdX && MouseX < FwdX + 23 && MouseY >= PageBtnY && MouseY < PageBtnY + 13;
            L.Sprite(bHover ? TEXT("widget/page_forward_highlighted") : TEXT("widget/page_forward"), FwdX, PageBtnY, 23, 13, -1); // PB:14-16,33-40
        }
        if (bBackVisible)
        {
            const bool bHover = MouseX >= BackX && MouseX < BackX + 23 && MouseY >= PageBtnY && MouseY < PageBtnY + 13;
            L.Sprite(bHover ? TEXT("widget/page_backward_highlighted") : TEXT("widget/page_backward"), BackX, PageBtnY, 23, 13, -1); // PB:17-19,33-40
        }
    }
    else
    {
        // BVS widget order: Done first (init -> createMenuControls, BVS:102-105, 116-120), then forward, then back (BVS:122-128).
        DrawButton(L, (GuiW - 200) / 2, MenuTop, 200, 20, Translate(TEXT("gui.done")), true, MouseX, MouseY); // GUI_DONE (CC:10), BVS:118
        if (bFwdVisible)
        {
            const bool bHover = MouseX >= FwdX && MouseX < FwdX + 23 && MouseY >= PageBtnY && MouseY < PageBtnY + 13;
            L.Sprite(bHover ? TEXT("widget/page_forward_highlighted") : TEXT("widget/page_forward"), FwdX, PageBtnY, 23, 13, -1); // PB:14-16,33-40
        }
        if (bBackVisible)
        {
            const bool bHover = MouseX >= BackX && MouseX < BackX + 23 && MouseY >= PageBtnY && MouseY < PageBtnY + 13;
            L.Sprite(bHover ? TEXT("widget/page_backward_highlighted") : TEXT("widget/page_backward"), BackX, PageBtnY, 23, 13, -1); // PB:17-19,33-40
        }
    }

    // visitText after the widgets (BVS:175-178). Page indicator, right-aligned at (Left + 148, Top + 16), colour
    // -16777216 = 0xFF000000 without shadow (BVS:40 PAGE_TEXT_STYLE, BVS:190-192; BES:214-218).
    // TextAlignment.RIGHT: left = anchor - width (TA:23-28, GG:1442-1445). "book.pageIndicator" args: page + 1 and page
    // count; view clamps the count with Math.max(getNumPages(), 1) (BVS:112-114), edit uses the raw count (BES:127-129).
    FString Indicator = Translate(TEXT("book.pageIndicator")); // "Page %1$s of %2$s"
    Indicator.ReplaceInline(TEXT("%1$s"), *FString::FromInt(Page + 1));                     // currentPage + 1 (BVS:113; BES:128)
    Indicator.ReplaceInline(TEXT("%2$s"), *FString::FromInt(bEditable ? NumPages : FMath::Max(NumPages, 1))); // BVS:113 vs BES:128
    FMCRichText IndicatorText = MCPlainText(Indicator);
    L.String(IndicatorText, Left + 148 - L.WidthOf(IndicatorText), Top + 16, -16777216, false); // RIGHT anchor Left+148, y Top+16 (BVS:191; BES:217)

    // Page text, view mode: split the current page at width 114 (BVS:182-183), show at most 128/9 = 14 lines
    // (integer division, BVS:194), each at (Left + 36, Top + 30 + i * 9) (BVS:196-199). Merged style: colour
    // -16777216, no shadow (BVS:40,182). Q509: extractRenderState visits the text with the TOOLTIP_AND_CURSOR
    // collector (BVS:174-178): the run under the mouse gets its tooltip, clickable words ask the pointing hand.
    if (!bEditable && Pages.IsValidIndex(Page))
    {
        MCB_SyncEvs(Pages, Page);
        TArray<FMCRichText> Lines;
        Split(Pages[Page], 114, Lines); // font.split(pageText, 114) (BVS:183), TEXT_WIDTH 114 (BVS:43)
        const int32 ShownLines = FMath::Min(128 / 9, Lines.Num()); // Math.min(128 / 9, size), 128/9 = 14 truncated (BVS:194)
        const TArray<FMCChatRunEv>& PageEvs = GBookPageEvs;
        FString Whole; for (const FMCChatRunEv& Ev : PageEvs) Whole += Ev.RunText; // the page's whole text, as AddRows (MCHudChat.cpp:1167)
        int32 At = 0;
        FMCChatRunEv HoverEv; bool bHasHoverEv = false;
        for (int32 i = 0; i < ShownLines; ++i)
        {
            const int32 LineY = Top + 30 + i * 9;
            L.String(Lines[i], Left + 36, LineY, -16777216, false); // BVS:196-199
            // MCGui_Split drops the space it breaks at, so each line is looked up from the previous line's end
            // (the AddRows convention, MCHudChat.cpp:1168-1173), then the page's events realign to the split runs.
            FString Line; for (const FMCTextRun& R : Lines[i]) Line += R.Text;
            if (const int32 Found = Line.IsEmpty() ? INDEX_NONE : Whole.Find(Line, ESearchCase::CaseSensitive, ESearchDir::FromStart, At); Found != INDEX_NONE) At = Found;
            TArray<FMCChatRunEv> LineEvs;
            MCHC_RealEv(Lines[i], PageEvs, LineEvs, At);
            At += Line.Len();
            // ActiveTextCollector with TOOLTIP_AND_CURSOR (BVS:177): the run under the mouse drives the hover;
            // MCHC_RunUnder asks the pointing hand for clickable runs (GuiGraphicsExtractor.java:1431-1433, :1292-1294).
            if (MCHC_RunUnder((double)MouseX, (double)MouseY, (double)(Left + 36), (double)LineY, 9, Lines[i], LineEvs, HoverEv) >= 0 && HoverEv.Hover != 0) bHasHoverEv = true;
        }
        if (bHasHoverEv)
        {
            // componentHoverEffect's show_text/show_item/show_entity (GuiGraphicsExtractor.java:1308-1355), at the mouse.
            TArray<FMCRichText> Tip; int32 TipTitleLines = 0; FMCBundleView BundleView; bool bBundle = false;
            if (MCHC_HoverTip(HoverEv, GuiW, Tip, TipTitleLines, BundleView, bBundle))
            {
                if (bBundle) MCTooltip_DrawBundle(L, GuiW, GuiH, MouseX, MouseY, Tip, BundleView, FString(), TipTitleLines); // Q402 bundle picture (BundleItem.java:242-247)
                else MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, Tip, FString(), TipTitleLines);
            }
        }
        // Word clicks on a lectern come from the controller (its lectern branch calls TextHit first), on a book through Hit.
    }
    // Edit mode: the page text is painted by the MultiLineEditBox widget at ((width - 114)/2 - 8, 28), 122x134,
    // no decorations/background, colour -16777216, no shadow, character limit 1024, line limit 126/9 = 14 (BES:74-86).
}

FMCBookScreen::EHit FMCBookScreen::Hit(int32 GuiW, int32 GuiH, double X, double Y)
{
    const int32 Left = (GuiW - 192) / 2;   // backgroundLeft() (BVS:208-210)
    const int32 Top = 2;                   // backgroundTop() (BVS:212-214)
    const int32 MenuTop = Top + 192 + 2;   // menuControlsTop() = 196 (BVS:216-218)
    // Widget mouseClicked: !active -> false; else button-over test, left click (AW:122-131). GuiH bounds nothing here:
    // every widget sits at y 157..216.
    if (bSigning)
    {
        // Finalize only while active (title not blank, SU:92-94; BSS:47,54), rect (width/2 - 100, 196, 98, 20) (BSS:46).
        const bool bFinalizeActive = !(Title.IsEmpty() || Title.TrimStartAndEnd().IsEmpty());
        if (bFinalizeActive && X >= GuiW / 2 - 100 && X < GuiW / 2 - 100 + 98 && Y >= 196 && Y < 196 + 20)
            return EHit::Finalize;
        if (X >= GuiW / 2 + 2 && X < GuiW / 2 + 2 + 98 && Y >= 196 && Y < 196 + 20)
            return EHit::Cancel; // Cancel button rect (BSS:60)
        return EHit::None;
    }
    // Q509: BVS.mouseClicked's text pass runs before the widgets (:220-231): a word with a click event consumes the
    // left click — handleClickEvent returns true for ChangePage (:256-260), RunCommand (:261-276) and every default
    // event (:278-281). Edit mode has no text collector lines (BES.visitText accepts only the page indicator,
    // BES:214-218); TextHit guards that. The bands are disjoint anyway: text ends y 158, page buttons start y 159.
    if (TextHit(GuiW, GuiH, X, Y)) return EHit::None;
    const int32 NumPages = Pages.Num();
    // Page buttons: hidden ones are not widgets to click (BVS:150-153; BES:159-162), rects 23x13 (PB:26).
    const bool bBackVisible = Page > 0;                                       // (BVS:152; BES:160)
    const bool bFwdVisible = bEditable ? Page < 99 : Page < NumPages - 1;     // BES:161 vs BVS:151
    if (bFwdVisible && X >= Left + 116 && X < Left + 116 + 23 && Y >= Top + 157 && Y < Top + 157 + 13)
        return EHit::Forward; // forward button (BVS:125; BES:91)
    if (bBackVisible && X >= Left + 43 && X < Left + 43 + 23 && Y >= Top + 157 && Y < Top + 157 + 13)
        return EHit::Back;    // back button (BVS:126; BES:90)
    if (bEditable)
    {
        if (X >= GuiW / 2 - 98 - 2 && X < GuiW / 2 - 98 - 2 + 98 && Y >= MenuTop && Y < MenuTop + 20)
            return EHit::Sign; // sign button (BES:92-97)
        if (X >= GuiW / 2 + 2 && X < GuiW / 2 + 2 + 98 && Y >= MenuTop && Y < MenuTop + 20)
            return EHit::Done; // Done (BES:98-101)
    }
    else if (bLectern)
    {
        if (X >= GuiW / 2 - 98 - 2 && X < GuiW / 2 - 98 - 2 + 98 && Y >= MenuTop && Y < MenuTop + 20)
            return EHit::Done;     // Done (LS:61)
        if (X >= GuiW / 2 + 2 && X < GuiW / 2 + 2 + 98 && Y >= MenuTop && Y < MenuTop + 20)
            return EHit::TakeBook; // Take Book, sendButtonClick(3) (LS:62,88-90)
    }
    else
    {
        if (X >= (GuiW - 200) / 2 && X < (GuiW - 200) / 2 + 200 && Y >= MenuTop && Y < MenuTop + 20)
            return EHit::Done; // Done, onClose (BVS:116-120)
    }
    return EHit::None;
}

// Q509: BVS.mouseClicked's text pass (:220-232). ClickableStyleFinder(font, (int)mouseX, (int)mouseY) (:223) +
// visitText(finder, true) (:180-200): the page split exactly as Draw paints it (BVS:183), each line accepted at
// (left + 36, top + 30 + i * 9) (:196-199); the collector keeps the run under the mouse only when it carries a click
// event (clickableOnly). A found style runs handleClickEvent, whose true result consumes the click (:225-231).
bool FMCBookScreen::TextHit(int32 GuiW, int32 GuiH, double X, double Y)
{
    if (bEditable || bSigning || !Pages.IsValidIndex(Page)) return false; // BES:214-218 accepts only the page indicator; BSS has no page text
    MCB_SyncEvs(Pages, Page);
    const int32 Left = (GuiW - 192) / 2, Top = 2; // backgroundLeft/Top (BVS:208-214)
    TArray<FMCRichText> Lines;
    MCGui_Split(Pages[Page], 114, Lines); // font.split(pageText, 114) (BVS:183), the same split Draw uses
    const int32 ShownLines = FMath::Min(128 / 9, Lines.Num()); // Math.min(128 / 9, size) (BVS:194)
    const TArray<FMCChatRunEv>& PageEvs = GBookPageEvs;
    FString Whole; for (const FMCChatRunEv& Ev : PageEvs) Whole += Ev.RunText; // the page's whole text (AddRows convention, MCHudChat.cpp:1167)
    int32 At = 0;
    const int32 IX = (int32)X, IY = (int32)Y; // ClickableStyleFinder takes (int)event.x(), (int)event.y() (BVS:223)
    for (int32 i = 0; i < ShownLines; ++i)
    {
        const int32 LineY = Top + 30 + i * 9; // BVS:196-199
        FString Line; for (const FMCTextRun& R : Lines[i]) Line += R.Text;
        // MCGui_Split drops the space it breaks at, so each line is looked up from the previous line's end (MCHudChat.cpp:1168-1173)
        if (const int32 Found = Line.IsEmpty() ? INDEX_NONE : Whole.Find(Line, ESearchCase::CaseSensitive, ESearchDir::FromStart, At); Found != INDEX_NONE) At = Found;
        TArray<FMCChatRunEv> LineEvs;
        MCHC_RealEv(Lines[i], PageEvs, LineEvs, At);
        At += Line.Len();
        FMCChatRunEv RunEv;
        // ActiveTextCollector.accept at (left + 36, lineY), line height 9 (:196-199); MCHC_RunUnder also asks the
        // pointing hand for clickable runs (GuiGraphicsExtractor.java:1431-1433, :1292-1294).
        if (MCHC_RunUnder((double)IX, (double)IY, (double)(Left + 36), (double)LineY, 9, Lines[i], LineEvs, RunEv) >= 0)
        {
            // clickableOnly: the finder keeps runs with a click event (Click != 0) only. handleClickEvent's true result
            // consumes the click (BVS:225-231); a non-clickable run or no run falls through to the widgets.
            if (RunEv.Click != 0) { MCB_ClickEvent(RunEv, *this); return true; }
            return false;
        }
    }
    return false;
}