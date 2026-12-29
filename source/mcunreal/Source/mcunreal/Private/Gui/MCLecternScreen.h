// MCLecternScreen.h — Q130: LecternScreen.java (c264/net/minecraft/client/gui/screens/inventory/, LS) and
// LecternMenu.java (m264/net/minecraft/world/inventory/, LM). Clicks map to ServerboundContainerButtonClickPacket ids
// (m264/net/minecraft/network/protocol/game/, SCB). Cites in MCLecternScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCBookScreen.h"

struct FMCLecternScreen
{
    // Widget click -> button id to send: 1 prev page, 2 next page, 3 take book (LM:12-14), -2 close (Done/onClose), -1 none.
    // Page/Pages are the lectern state: Page = data slot 0 (LM:95-97), Pages = the book's page count.
    static int32 ButtonAt(const FMCBookScreen& B, int32 GuiW, int32 GuiH, double Mx, double My, int32 Page, int32 Pages, bool bMayBuild = true);
    // forcePage (LS:79-86): a ChangePage click on the page text jumps the lectern; returns 100 + page, or -1 when unchanged.
    static int32 PageJump(int32 TargetPage, int32 CurrentPage);
};