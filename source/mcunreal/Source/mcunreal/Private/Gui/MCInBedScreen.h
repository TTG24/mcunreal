// InBedChatScreen.java: the chat screen opened while the own player sleeps in a bed (Gui.java:111-113 ->
// hud.getChat().openScreen(MESSAGE
// (InBedChatScreen.java:13) plus the "Leave Bed" button; the button, Escape and onClose send STOP_SLEEPING.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCWidgets.h"

class UMCConnection;

struct FMCInBedScreen
{
	FMCButton LeaveBed;            // leaveBedButton (InBedChatScreen.java:10, built :19-22)
	UMCConnection* Conn = nullptr; // minecraft.player.connection, used by sendWakeUp (:31)

	void Layout(int32 GuiW, int32 GuiH);                       // init's bounds width / 2 - 100, height - 40, 200, 20 (:19-21)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; // the widget over the chat (Screen.extractRenderState :127-131 after ChatScreen :280-285)
	bool Click(double Mx, double My) const;                    // button onClick -> sendWakeUp (:19); true when the button took the click
	bool KeyEnter();                                           // ChatScreen.keyPressed :139-153 with closeOnSubmit = false: send, clear, keep the screen open
	void KeyEscape() const;                                    // Screen.keyPressed :135-138 -> onClose (:26-28): sendWakeUp, no setScreen(null)
	void WakeUp() const;                                       // sendWakeUp (:30-33): ServerboundPlayerCommandPacket STOP_SLEEPING
	bool PlayerWokeUp(FString& OutText) const;                 // onPlayerWokeUp (:35-44), called by Gui.java:106-108; true: reopen chat with OutText, false: setScreen(null)
};