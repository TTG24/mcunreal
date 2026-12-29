// MCHudChatShared.h — Q509: the chat hover/click machinery the book screen reuses (JOB: a small shared header, no copy).
// MCBookScreen.h cannot include MCHudChat.h (MCHud.h:9 includes MCBookScreen.h), so only MCBookScreen.cpp includes this.
#pragma once

#include "Gui/MCHudChat.h"      // FMCChatRunEv (:24-44), GMCChatRunEvents (:45); FMCEditBox via MCHud.h:13 -> MCEditBox.h
#include "Gui/MCTooltipBox.h"   // FMCBundleView (:12) for MCHC_HoverTip's show_item bundle branch

// Q509: ring of the parsed event arrays of every MCHudChat_ParseNbt2 call (newest last, capped at 1024, defined in
// MCHudChat.cpp). Book pages are parsed by MCConnection.cpp:2341 (MCHud_Text -> MCHudChat_ParseNbt2, MCHud.cpp:154-157)
// but only the runs land in Ext.Pages (MCHudState.h:74); MCBookScreen re-matches each page against this ring by the
// MCHC_MatchEvs convention (MCHudChat.cpp:672-677: same run count and same per-run text, first match wins).
extern TArray<TArray<FMCChatRunEv>> GMCBookEvRing;

// Screen.defaultHandleGameClickEvent (Screen.java:269-297) + defaultHandleClickEvent (:299-358) + clickUrlAction
// (:360-378), reached from ChatScreen.java:236-237 and from BookViewScreen.java:279-281 (BVS.handleClickEvent's
// default case). Defined in MCHudChat.cpp.
void MCHC_DispatchClick(const FMCChatRunEv& E, FMCEditBox& Box, UMCConnection* Conn);

// Q510: ClientPacketListener.sendUnattendedCommand (:2502-2517) for a CLICKED command (the chat/book run_command
// click and the dialog run_command action): verifyCommand (SuggestionBox.java:135-147) against GMCCommandTree
// first, the ConfirmScreen of the three problem cases (:2508-2515), else the ServerboundChatCommandPacket
// straight (:2504-2506). Typed chat input does not go through here (MCMenu_ChatSubmit, MCMainMenu.cpp:2482-2490).
// Defined in MCHudChat.cpp.
void MCHC_SendUnattended(const FString& Command, UMCConnection* Conn);

// Re-align source events to MCGui_Split's output runs: each output run inherits the event of the source run holding its
// first character (MCGui_Split cuts runs at width boundaries, MCGuiDraw.cpp:342-360). C: where Dst starts in the
// source's whole text. Defined in MCHudChat.cpp, used by FMCChat::AddRows (:1082) and the book's TextHit/Draw.
void MCHC_RealEv(const FMCRichText& Dst, const TArray<FMCChatRunEv>& Src, TArray<FMCChatRunEv>& Out, int32 C);

// Q509: the run under the mouse on one drawn line. Walks the runs from BaseX accumulating MCGui_WidthF per run measured
// on its own (like font.width(run.text())); when MY sits in the half-open band [BaseY, BaseY + H) and MX in a run's
// rect, returns the run index and stores Evs[ri] in OutEv, else -1. A clickable run asks the pointing hand
// (GuiGraphicsExtractor.java:1431-1433 clickableTextStyle, :1292-1294 POINTING_HAND). Was FMCChat::Draw's scan loop
// (MCHudChat.cpp:1192-1217), shared with the book screen. Defined in MCHudChat.cpp.
int32 MCHC_RunUnder(double MX, double MY, double BaseX, double BaseY, int32 H, const FMCRichText& Line, const TArray<FMCChatRunEv>& Evs, FMCChatRunEv& OutEv);

// Q509: the show_text/show_item/show_entity hover tooltip of a hovered run (GuiGraphicsExtractor.componentHoverEffect
// :1308-1355). Was FMCChat::Draw's tip block (MCHudChat.cpp:1247-1296), shared with the book screen. Returns whether a
// tip was built; bBundle marks the show_item bundle picture for MCTooltip_DrawBundle (BundleItem.java:242-247).
// Defined in MCHudChat.cpp.
bool MCHC_HoverTip(const FMCChatRunEv& HoverEv, int32 GuiW, TArray<FMCRichText>& Tip, int32& TipTitleLines, FMCBundleView& BundleView, bool& bBundle);