// InBedChatScreen.java (+ the ChatScreen parts it inherits: keyPressed's Enter branch, onClose). Line cites are to
// CL/gui/screens/InBedChatScreen.java (IB) and CL/gui/screens/ChatScreen.java (CS) unless named otherwise.
#include "Gui/MCInBedScreen.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"

void FMCInBedScreen::Layout(int32 GuiW, int32 GuiH)
{
	LeaveBed.X = GuiW / 2 - 100; LeaveBed.Y = GuiH - 40; LeaveBed.W = 200; LeaveBed.H = 20; // bounds(this.width / 2 - 100, this.height - 40, 200, 20), Java int division truncates (IB:20)
	LeaveBed.Text = MCPlainText(MCLang(TEXT("multiplayer.stopSleeping"))); // Component.translatable("multiplayer.stopSleeping") (IB:19)
}

void FMCInBedScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	LeaveBed.Draw(L, Mx, My, NowMs); // addRenderableWidget(leaveBedButton) (IB:22); widgets draw after the chat content (Screen.extractRenderState :127-131, CS.extractRenderState :280-285)
}

bool FMCInBedScreen::Click(double Mx, double My) const
{
	if (!LeaveBed.Hit(Mx, My)) return false; // AbstractWidget.mouseClicked: isActive && areCoordinatesInRectangle (AW:122-125, 321-323)
	WakeUp(); // IB:19
	return true;
}

void FMCInBedScreen::WakeUp() const
{
	// IB:30-33
	// STOP_SLEEPING is ordinal 0 of the Action enum (ServerboundPlayerCommandPacket.java:60-68).
	if (Conn) Conn->SendPlayerCommand(UMCConnection::CMD_STOP_SLEEPING);
}

bool FMCInBedScreen::KeyEnter()
{
	// CS.keyPressed :139-153. The :140-142 hasAllowedInput gate reads ChatAbilities restrictions (CS:71-80), which P's
	// FMCChat does not track, as in the ported menu submit (MCMainMenu.cpp:618-627).
	FMCChat& Chat = GMCHud.Chat;
	const FString Msg = FMCChat::Normalize(Chat.Box.Value); // handleChatInput(value, true) (CS:144) -> normalizeChatMessage (CS:316-317, :331-333)
	if (!Msg.IsEmpty()) // (:318)
	{
		MCMCChatAddRecent(Msg); // addRecentChat (ChatComponent.java:352-363): Recent dedupe/cap-100 + command_history.txt for '/' lines
		if (Msg.StartsWith(TEXT("/"))) { if (Conn) Conn->SendChatCommand(Msg.RightChop(1)); } // sendCommand(msg.substring(1)) (CS:323-324)
		else if (Conn) Conn->SendChat(Msg); // sendChat(msg) (CS:326)
	}
	// closeOnSubmit is false for InBedChatScreen (IB:13), so the else branch runs: the screen stays open (CS:145-151).
	Chat.Box.Value.Empty(); // CS:149
	Chat.Scroll = 0; Chat.bNewSinceScroll = false; // resetChatScroll (CS:150; ChatComponent.java:366-369)
	return true;
}

void FMCInBedScreen::KeyEscape() const
{
	// Screen.keyPressed :135-138: isEscape && shouldCloseOnEsc (default true, Screen.java:210-212, not overridden here)
	// -> onClose. InBedChatScreen.onClose only sends the wake-up, without super.onClose(), so no setScreen(null) and
	// the screen stays until the server clears the sleep and Gui.java:106-108 calls onPlayerWokeUp (IB:26-28).
	WakeUp();
}

bool FMCInBedScreen::PlayerWokeUp(FString& OutText) const
{
	// onPlayerWokeUp (IB:35-44), called from Gui.tick when the screen is an InBedChatScreen and !player.isSleeping()
	// (Gui.java:106-108). isDraft is the ChatScreen field P keeps as FMCChat::bDraft (MCHud.h:34, set CS:123, cleared CS:120).
	const FString Text = GMCHud.Chat.Box.Value; // IB:36
	if (!GMCHud.Chat.bDraft && !Text.IsEmpty()) // (:37)
	{
		OutText = Text; // exitReason DONE IB:38-39
		return true;
	}
	OutText.Empty(); // exitReason INTERRUPTED, setScreen(null): the caller closes the chat screen (IB:41-42)
	return false;
}