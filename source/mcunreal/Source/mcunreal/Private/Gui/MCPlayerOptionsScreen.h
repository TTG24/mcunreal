// MCPlayerOptionsScreen.h — Q302: the player options screen, opened from a social list row. Port of
// CL/gui/screens/social/PlayerOptionsScreen.java (POS), EntityPortraitWidget.java (EPW),
// components/SpriteIconButton.java (SIB), screens/friends/PlayerProfileWidget.java (PPW) and
// PresenceStatusWidget.java (PSW), layouts/HeaderAndFooterLayout.java (HAF). P has no Microsoft account
// service: the friend list state is never SUCCESS (POS:219-224) and there is no ReportingContext
// (POS:96-97), so the friend and report buttons draw as Java draws them when the service is unavailable —
// inactive, the report one with its disabled tooltip (POS:143-146). The avatar has the default skin of the
// row player id: this client does not download skins.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCSocialScreen;

struct FMCPlayerOptionsScreen
{
	bool bOpen = false;                                  // a row click opens it (FE:77-86, PE:36-41); Done/ESC close it back to the social screen (POS:311-313)
	FGuid PlayerId;                                      // the row's player (POS:63)
	FString PlayerName;                                  // the row's name (POS:64), the mute feedback and the clipboard copy use it
	FMCSocialScreen* Owner = nullptr;                    // the social screen that owns the hidden/blocked sets and the OnClose (POS:62 lastScreen)

	void Open(const FGuid& Id, const FString& Name);     // a row click (FE:77-86): the avatar re-rasterizes on the first Draw (LastAge -1)
	void Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, int32 Button);     // the widgets: Done, the profile name button, mute (AW:122-125, left only)
	bool Key(int32 Vk, bool bShift, bool bCtrl);        // Screen.keyPressed: no widget is focused, every key is handled and does nothing
	void Char(TCHAR C);                                 // charTyped: no focused widget takes it
	void MuteOrUnmute();                                 // POS:365-379: toggle the owner's hidden set + the chat feedback line

	bool bAvatar = false;                                // a rasterized body exists
	int32 LastAge = -1;                                  // the re-rasterize gate (MCPortrait.cpp:15): age stand-in + mouse
	int32 LastMx = 0, LastMy = 0;
	int32 LastScale = 0;
	// Layout cache for Click: the font-measured name width and the widget rects, only known in Draw (as MCFriendsScreen's DrawNameW)
	int32 DoneX = 0, DoneY = 0;
	int32 NameX = 0, NameY = 0, DrawNameW = 0;
	int32 MuteX = 0, MuteY = 0;
};