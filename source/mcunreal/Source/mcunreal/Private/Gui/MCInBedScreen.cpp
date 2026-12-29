#include "Gui/MCInBedScreen.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"

void FMCInBedScreen::Layout(int32 W, int32 H) { LeaveBed.X = W / 2 - 100; LeaveBed.Y = H - 40; LeaveBed.Text = MCPlainText(MCLang(TEXT("multiplayer.stopSleeping"))); }
void FMCInBedScreen::WakeUp() const { if (Conn) Conn->SendPlayerCommand(UMCConnection::CMD_STOP_SLEEPING); }
bool FMCInBedScreen::Click(double Mx, double My) const { const bool bHit = LeaveBed.Hit(Mx, My); if (bHit) WakeUp(); return bHit; }
bool FMCInBedScreen::PlayerWokeUp(FString& Left) const { Left = GMCHud.Chat.bDraft ? FString() : GMCHud.Chat.Box.Value; return !Left.IsEmpty(); }
bool FMCInBedScreen::KeyEnter()
{
	FMCChat& C = GMCHud.Chat; const FString Said = FMCChat::Normalize(C.Box.Value); C.Box.Value.Empty(); C.Scroll = 0; C.bNewSinceScroll = false; if (Said.IsEmpty()) return true; C.Remember(Said); if (Conn && Said[0] == '/') Conn->SendChatCommand(Said.Mid(1)); else if (Conn) Conn->SendChat(Said); return true;
}
