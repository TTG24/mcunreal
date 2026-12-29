// The bars at the top of the screen.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"
#include "Templates/Function.h"

struct FMCBossEvent
{
	FGuid Id; FMCRichText Name; float From = 1, To = 1; double SetMs = 0; int32 Color = 0, Overlay = 0; bool bDarkenScreen = false, bPlayBossMusic = false, bCreateWorldFog = false; // Overlay: how it is notched
	float GetProgress(double NowMs) const { return FMath::Lerp(From, To, (float)FMath::Clamp((NowMs - SetMs) / 100, 0.0, 1.0)); } // slides to a new value
};
struct FMCBossBars
{
	TArray<FMCBossEvent> Events;
	void Read(FMCReader& R, double NowMs, TFunctionRef<FMCRichText(const FNbtTag&)> Text); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs) const; void Reset() { Events.Empty(); }
	bool DarkenScreen() const { return Events.ContainsByPredicate([](const FMCBossEvent& E) { return E.bDarkenScreen; }); } bool WorldFog() const { return Events.ContainsByPredicate([](const FMCBossEvent& E) { return E.bCreateWorldFog; }); } bool Music() const { return Events.ContainsByPredicate([](const FMCBossEvent& E) { return E.bPlayBossMusic; }); }
};
