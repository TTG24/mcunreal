// MCBookScreen.h — Q29: reading/writing books (c264/net/minecraft/client/gui/screens/inventory/:
// BookViewScreen.java BVS, BookEditScreen.java BES, BookSignScreen.java BSS, PageButton.java PB, LecternScreen.java LS).
// Cites in MCBookScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCBookScreen
{
    // BVS constants: TEXT_WIDTH 114 (BVS:43), IMAGE_WIDTH/HEIGHT 192 (BVS:45,47), PAGE_BUTTON_Y 157 (BVS:48),
    // PAGE_BACK_BUTTON_X 43 (BVS:49), PAGE_FORWARD_BUTTON_X 116 (BVS:50), PAGE_INDICATOR_X_OFFSET 148 (BVS:46),
    // PAGE_INDICATOR_TEXT_Y_OFFSET 16 (BVS:34), PAGE_TEXT_X_OFFSET 36 (BVS:35), PAGE_TEXT_Y_OFFSET 30 (BVS:36).
    TArray<FMCRichText> Pages; // BookAccess pages (BVS:294-301) / BES pages list (BES:46,58-61)
    int32 Page = 0;            // currentPage (BVS:52), clamped by getPageInRange (BVS:93-95)
    bool bEditable = false;    // screen is BookEditScreen (BES)
    bool bSigning = false;     // screen is BookSignScreen (BSS)
    bool bLectern = false;     // screen is LecternScreen (LS)
    FString Title;             // titleBox value, max length 15 (BSS:48-49)
    FString Author;            // owner.getName() for "book.byAuthor" (BSS:38)

    enum class EHit : uint8 { None, Back, Forward, Done, Sign, Finalize, Cancel, TakeBook };

    // Split = font.split(text, width) (BVS:183; GG:320-327). Translate = Component.translatable key -> string.
    // Not const: the lectern edge detection in Draw and the text pass in Hit call TextHit, which runs word click events
    // (change_page moves Page, BVS:258-259). Callers FMCHud::Draw / FMCHud::BookClick are non-const (MCHud.cpp:1529, :529).
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY,
              TFunctionRef<void(const FMCRichText& Text, int32 Width, TArray<FMCRichText>& Lines)> Split,
              TFunctionRef<FString(const FString& Key)> Translate);
    EHit Hit(int32 GuiW, int32 GuiH, double X, double Y); // widget mouseClicked (AW:122-131), text pass first (BVS:222-231)

    // Q509: BVS mouseClicked's text pass (:220-232) — the word under (X, Y) on the drawn page. Splits the page with the
    // same font.split(width 114) Draw uses (BVS:183), realigns the page's parsed events to the split runs (MCHC_RealEv),
    // and on a left click runs the word's click event (handleClickEvent :234-284). Returns whether a word was hit.
    bool TextHit(int32 GuiW, int32 GuiH, double X, double Y);
};