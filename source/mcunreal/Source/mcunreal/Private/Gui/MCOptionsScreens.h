// The options: a first page with a button for every other one, and pages of settings.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCOptionsExtra.h"
#include "Gui/MCOptionsList.h"
#include "Gui/MCPackScreen.h"
#include "Gui/MCWinScreen.h"

struct FMCOptionsScreens
{
	enum class EPage : uint8 { Main, Sound, Skin, Chat, Mouse, Controls, Online, Accessibility, Video, KeyBinds, Language, ResourcePacks, Telemetry, Credits, FontOptions, Look }; EPage Page = EPage::Main; bool bLeave = false; TFunction<void()> LeaveTo; // bLeave: the options are to be closed; LeaveTo: where the chat page goes back to instead
	void Open(EPage To); bool Back(); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(int32 Mx, int32 My); void Drag(int32 Mx, int32 My, double By); void Release(); void Letgo(); void Wheel(double By); bool KeyPress(const struct FKey& Key, bool bShift, bool bCtrl); void Char(TCHAR C); // Back: false on the first page
	bool DrawsOwnBackground() const { return Asks() || Page == EPage::Language || Page == EPage::Telemetry || Page == EPage::Credits; }
private:
	FMCOptionsList List; FMCPackScreen Packs; FMCLanguageScreen Language; FMCTelemetryInfoScreen Reports; FMCCreditsAndAttributionScreen Credits; FMCWinScreen Film; FMCLinkPage Link; FMCFriendsConfirmPage Friends; FMCFocusNav Nav; EPage ControlsFrom = EPage::Main; bool bFilm = false, bKeys = false; double FilmAt = -1, VideoScroll = 0, FirstBackend = -1, FirstPresent = -1; int32 GuiW = 0, GuiH = 0, LastMx = 0, LastMy = 0, FullMode = -1; // bKeys: the keys were used last; FullMode: the chosen picture size for the whole screen
	bool Asks() const { return Link.bOpen || Friends.bOpen; } FMCOptionPage* Special(); void Go(EPage To); void Fill(); void Do(const FString& What); void Follow(FMCOptionPage& P); void TakeMode(); void TakePacks(); void Key(int32 Vk, bool bShift, bool bCtrl); void MoveFocus(int32 Vk, bool bShift); void Focus(); TArray<FMCButton> Buttons() const; void Press(int32 Id); TArray<FMCOptionsList::FCell> Cells() const; void Tip(FMCGuiList& L, const FMCOptionsList::FCell& C, const FIntPoint* Mouse) const; void PlayFilm(FMCGuiList& L, double NowMs);
};
