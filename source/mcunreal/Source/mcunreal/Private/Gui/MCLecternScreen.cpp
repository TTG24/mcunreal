// MCLecternScreen.cpp — Q130. Vanilla cites (26.4 sources):
//   LecternScreen.java   c264/net/minecraft/client/gui/screens/inventory/  (LS)
//   BookViewScreen.java  same package                                      (BVS)
//   LecternMenu.java     m264/net/minecraft/world/inventory/               (LM)
//   ServerboundContainerButtonClickPacket.java m264/net/minecraft/network/protocol/game/ (SCB)
#include "Gui/MCLecternScreen.h"

int32 FMCLecternScreen::ButtonAt(const FMCBookScreen& B, int32 GuiW, int32 GuiH, double Mx, double My, int32 Page, int32 Pages, bool bMayBuild)
{
    const int32 Left = (GuiW - 192) / 2;   // backgroundLeft() (BVS:208-210)
    const int32 Top = 2;                   // backgroundTop() (BVS:212-214)
    const int32 MenuTop = Top + 192 + 2;   // menuControlsTop() = 196 (BVS:216-218)
    // mouseClicked only hits visible widgets (BVS:150-153). Lectern extends BVS in view mode, so visibility is BVS's.
    // Page buttons sit at y Top+157..Top+170, menu buttons at y MenuTop..MenuTop+20: no overlap, so widget order
    // (Done LS:61, Take Book LS:62, forward BVS:125, back BVS:126) cannot change the result.
    const bool bBackVisible = Page > 0;                                    // backButton.setVisible(currentPage > 0) (BVS:152)
    const bool bFwdVisible = Page < Pages - 1;                             // forwardButton.setVisible(currentPage < getNumPages() - 1) (BVS:151)
    if (bBackVisible && Mx >= Left + 43 && Mx < Left + 43 + 23 && My >= Top + 157 && My < Top + 157 + 13)
        return 1; // pageBack -> sendButtonClick(1) (LS:68-71); BUTTON_PREV_PAGE (LM:12); rect 23x13 (PB, BVS:126)
    if (bFwdVisible && Mx >= Left + 116 && Mx < Left + 116 + 23 && My >= Top + 157 && My < Top + 157 + 13)
        return 2; // pageForward -> sendButtonClick(2) (LS:73-76); BUTTON_NEXT_PAGE (LM:13); rect 23x13 (PB, BVS:125)
    // Without build rights (adventure, spectator) only the wide Done button of BookViewScreen is there (LS:59-66).
    if (!bMayBuild)
        return Mx >= (GuiW - 200) / 2 && Mx < (GuiW - 200) / 2 + 200 && My >= MenuTop && My < MenuTop + 20 ? -2 : -1;
    // Take Book: sendButtonClick(3) (LS:62, 88-90); BUTTON_TAKE_BOOK (LM:14). Server re-checks mayBuild (LM:58-61).
    if (Mx >= GuiW / 2 + 2 && Mx < GuiW / 2 + 2 + 98 && My >= MenuTop && My < MenuTop + 20)
        return 3;
    // Done: onClose -> player.closeContainer (LS:44-48, 60-61); client-side close, so -2. Rect (middle - 98 - 2, y, 98, 20) (LS:14-15, 61).
    if (Mx >= GuiW / 2 - 98 - 2 && Mx < GuiW / 2 - 98 - 2 + 98 && My >= MenuTop && My < MenuTop + 20)
        return -2;
    return -1; // no widget hit; B keeps the drawn state (Done/Take Book rects above, MCBookScreen.cpp:102-118)
}

int32 FMCLecternScreen::PageJump(int32 TargetPage, int32 CurrentPage)
{
    if (TargetPage == CurrentPage)
        return -1; // forcePage returns false when page == menu.getPage() (LS:79-86); getPage = data slot 0 (LM:95-97)
    return 100 + TargetPage; // sendButtonClick(100 + page) (LS:81); BUTTON_PAGE_JUMP_RANGE_START (LM:15); setData(0, page) server-side (LM:41-44)
}