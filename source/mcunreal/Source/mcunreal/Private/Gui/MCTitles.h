// Large words in the middle of the screen, the line above the hotbar and the name of the item just taken in hand.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCTitles
{
	FMCRichText Title, Subtitle, OverlayMessage, LastItemName; int32 TitleTime = 0, FadeInTime = 10, StayTime = 70, FadeOutTime = 20, OverlayMessageTime = 0, ToolHighlightTimer = 0; bool bAnimateOverlayColor = false; // ticks that are left of each
	bool bBackgroundForChatOnly = true; float TextBackgroundOpacity = 0.5f, NotificationDisplayTime = 1; // the player's settings, read once a tick
	void SetTitle(const FMCRichText& T); void SetSubtitle(const FMCRichText& S) { Subtitle = S; } void SetTimes(int32 In, int32 Stay, int32 Out); // below zero: stays as it is
	void Clear(bool bResetTimes); void ResetTitleTimes() { FadeInTime = 10; StayTime = 70; FadeOutTime = 20; } void SetActionBar(const FMCRichText& M, bool bAnimate) { OverlayMessage = M; OverlayMessageTime = 60; bAnimateOverlayColor = bAnimate; } void ShowItemName(const FMCRichText& Name);
	void Tick(); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, float Partial, bool bCanHurtPlayer) const;
};
int32 MCTextBackgroundArgb(float DefaultOpacity); // black behind words, as the player wants it
void MCText_OnPlate(FMCGuiList& L, const FMCRichText& T, int32 X, int32 Y, int32 Ink); // words with it behind them
