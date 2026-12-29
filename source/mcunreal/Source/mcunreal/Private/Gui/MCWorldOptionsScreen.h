// The page "World Options" of a world that is played. Nothing changes before Apply is pressed.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCRowList.h"
#include "Net/MCOwnWorld.h"

struct FMCWorldOptionsScreen
{
	bool bClosed = false; TFunction<void()> OnRules, OnLimits; TFunction<void(const FMCWorldSettings&, const FMCWorldSettings&)> OnApply; void Open(const FMCWorldSettings& Is, bool bOwnWorld, bool bOnlyOneLife, int32 Rights); void ModeChanged(int32 Mode) { if (bOwn) Now.Mode = Was.Mode = FMath::Clamp(Mode, 0, 3); }
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, bool bShift); void Wheel(double Mx, double My, double By); void Drag(double My, double By) { Pane.Drag(My, By); } void Release() { Pane.bHeld = false; } bool Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C); void Escape();
private:
	enum EPart { Mode, OwnMode, Commands, Difficulty, Lock, Rules, Limits, Shared, Port, Guests, Forced, Apply, Cancel, Many }; FMCWorldSettings Was, Now; bool bOwn = false, bOneLife = false, bWrongPort = false; int32 Level = 0, Focus = -1, GuiW = 0, GuiH = 0; FString PortTip; FMCEditBox Box; FMCScrollPane Pane; FMCPopupPage Ask; // Level: the player's rights on the server
	bool May(EPart P) const; bool Changed() const; TArray<FMCButton> Parts() const; void Fit(); void Press(int32 P, int32 By); void Settle(bool bGuestsToo); void ReadPort(); void Typed(TFunctionRef<void()> Do); void Finish();
};
