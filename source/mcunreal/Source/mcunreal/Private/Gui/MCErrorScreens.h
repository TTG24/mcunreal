// Pages for when something went wrong, and the page of the very first start.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCConfirmScreens.h"

struct FMCErrorScreen : FMCNotice // red
{
	TFunction<void()> OnCancel; void Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InMessage) { FMCNotice::Open(W, H); Title = InTitle; Message = InMessage; }
protected:
	virtual void Choices(TArray<FChoice>& Out) const override { Out.Add({ Say(TEXT("gui.cancel")), OnCancel, 200 }); } virtual void Place(FPlan& P, int32) const override { P.TitleY = 90; P.TextY = 110; P.ButtonY = 140; } virtual void Back(FMCGuiList& L) const override { L.Gradient(0, 0, GuiW, GuiH, 0xFF402020, 0xFF501010); }
};
struct FMCDatapackLoadFailureScreen : FMCNotice
{
	TFunction<void()> OnSafeMode, OnCancel; void Open(int32 W, int32 H) { FMCNotice::Open(W, H); Message = Say(TEXT("datapackFailure.title")); }
protected:
	virtual void Choices(TArray<FChoice>& Out) const override { Out.Add({ Say(TEXT("datapackFailure.safeMode")), OnSafeMode }); Out.Add({ Say(TEXT("gui.back")), OnCancel }); } virtual void Place(FPlan& P, int32) const override { P.Gap = 10; P.TextY = 70; P.ButtonY = GuiH / 6 + 96; }
};
struct FMCOutOfMemoryScreen : FMCNotice
{
	TFunction<void()> OnToTitle, OnQuit; void Open(int32 W, int32 H) { FMCNotice::Open(W, H); Title = Say(TEXT("outOfMemory.title")); Message = Say(TEXT("outOfMemory.message")); }
protected:
	virtual void Choices(TArray<FChoice>& Out) const override { Out.Add({ Say(TEXT("gui.toTitle")), OnToTitle }); Out.Add({ Say(TEXT("menu.quit")), OnQuit }); } virtual int32 Wrap() const override { return 300; } virtual void Place(FPlan& P, int32 TextH) const override { P.Gap = 8; P.TitleY = 12; P.TextY = FMath::Min(63, GuiH - 33 - TextH) + 4; P.ButtonY = GuiH - 26; }
};
struct FMCAccessibilityOnboardingScreen
{
	int32 GuiW = 0, GuiH = 0; double FadeAlpha = 1; FMCRichText NarratorText; TFunction<void()> OnFinished, OnClose, OnNarrator, OnSound, OnAccessibility, OnLanguage; void Open(int32 W, int32 H); void Tick(double NowMs); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; bool Click(int32 Mx, int32 My); bool Key(int32 Vk);
private:
	double Since = 0; bool bLeaving = false, bFinished = false; TArray<FMCRichText> Lines; enum { Narrator, Sound, Accessibility, Language, Go }; TArray<FMCButton> Buttons(int32& TextY) const; void Leave() { if (!bLeaving) { bLeaving = true; Since = 0; } } // Since: when the fading began
};
extern FMCAlertScreen GMCMenuSafeModeFailed; extern FMCErrorScreen GMCMenuError; extern FMCDatapackLoadFailureScreen GMCMenuDatapackFailure; extern FMCOutOfMemoryScreen GMCMenuOutOfMemory; extern FMCAccessibilityOnboardingScreen GMCMenuOnboarding; extern bool GMCMenuSafeModeFailedOpen, GMCMenuErrorOpen, GMCMenuDatapackFailureOpen, GMCMenuOutOfMemoryOpen, GMCMenuOnboardingOpen;
