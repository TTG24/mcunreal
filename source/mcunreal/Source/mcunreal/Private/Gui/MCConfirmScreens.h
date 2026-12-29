// Pages that say something and have a few buttons below: questions, warnings, waiting.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

struct FMCNotice
{
	int32 GuiW = 0, GuiH = 0; FMCRichText Title, Message; FMCFocusNav Nav; bool bKeyboardNav = false, bInWorld = true;
	virtual ~FMCNotice() = default; void Open(int32 W, int32 H) { GuiW = W; GuiH = H; Nav.Items.Reset(); Nav.Focused = -1; } void SetInitialFocus();
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const { Back(L); DrawParts(L, Mx, My, NowMs); } void DrawParts(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; bool Click(int32 Mx, int32 My); bool Key(int32 Vk, bool bShift = false); // true: something was chosen
	struct FPlan { int32 TitleY = 0, TextY = 0, ButtonY = 0, Gap = 4; TArray<FMCRichText> Lines; TArray<FMCButton> Buttons; }; FPlan Plan() const; // where all of it stands
protected:
	struct FChoice { FMCRichText Text; TFunction<void()> Do; int32 W = 150; bool bActive = true; }; static FMCRichText Say(const TCHAR* Key); static FMCRichText Or(const FMCRichText& T, const TCHAR* Key) { return T.Num() ? T : Say(Key); }
	virtual void Choices(TArray<FChoice>& Out) const = 0; virtual void Place(FPlan& P, int32 TextH) const; virtual int32 Wrap() const { return GuiW - 50; } virtual void Back(FMCGuiList& L) const { L.MenuBackground(GuiW, GuiH, bInWorld); } virtual void More(FMCGuiList& L, const FPlan& P, double NowMs) const {} virtual bool Escape() { return false; }
};
struct FMCConfirmScreen : FMCNotice
{
	FMCRichText YesText, NoText; void Open(int32 W, int32 H) { FMCNotice::Open(W, H); YesText.Reset(); NoText.Reset(); } int32 DelayTicker = 0; TFunction<void(bool)> Callback; void SetDelay(int32 Ticks) { DelayTicker = Ticks; } void Tick() { if (DelayTicker > 0) --DelayTicker; } // empty texts: yes and no; nobody can answer before the ticks are over
protected:
	virtual void Choices(TArray<FChoice>& Out) const override; virtual bool Escape() override;
};
struct FMCConfirmLinkScreen : FMCNotice // may a page of the web be opened?
{
	FString Url; bool bTrusted = true; FMCRichText YesText, NoText; TFunction<void()> OnOpen, OnCopy, OnNo; void Open(int32 W, int32 H, const FString& InUrl, bool bInTrusted);
protected:
	virtual void Choices(TArray<FChoice>& Out) const override; virtual void Place(FPlan& P, int32 TextH) const override; virtual void More(FMCGuiList& L, const FPlan& P, double NowMs) const override; virtual bool Escape() override { if (OnNo) OnNo(); return true; }
};
struct FMCAlertScreen : FMCNotice
{
	FMCRichText OkText; void Open(int32 W, int32 H) { FMCNotice::Open(W, H); OkText.Reset(); } bool bShouldCloseOnEsc = true; TFunction<void()> Callback, OnClose;
protected:
	virtual void Choices(TArray<FChoice>& Out) const override { Out.Add({ Or(OkText, TEXT("gui.back")), Callback }); } virtual void Place(FPlan& P, int32 TextH) const override; virtual bool Escape() override { if (bShouldCloseOnEsc && OnClose) OnClose(); return bShouldCloseOnEsc; }
};
struct FMCGenericWaitingScreen : FMCNotice
{
	FMCRichText ButtonLabel; bool bShowLoadingDots = true, bShowButton = true, bCloseOnEscape = false, bButtonActive = true; int32 DisableButtonTicks = 0; TFunction<void()> ButtonCallback; void Tick() { if (DisableButtonTicks > 0) --DisableButtonTicks; bButtonActive = !DisableButtonTicks; }
	static FMCGenericWaitingScreen CreateWaitingWithoutButton(const FMCRichText& InTitle, const FMCRichText& InMessage); static FMCGenericWaitingScreen CreateWaiting(const FMCRichText& InTitle, const FMCRichText& Label, const TFunction<void()>& Done); static FMCGenericWaitingScreen CreateCompleted(const FMCRichText& InTitle, const FMCRichText& InMessage, const FMCRichText& Label, const TFunction<void()>& Done);
protected:
	virtual void Choices(TArray<FChoice>& Out) const override { if (bShowButton) Out.Add({ ButtonLabel, ButtonCallback, 150, bButtonActive }); } virtual int32 Wrap() const override { return 360; } virtual void Place(FPlan& P, int32 TextH) const override; virtual void More(FMCGuiList& L, const FPlan& P, double NowMs) const override; virtual bool Escape() override;
};
struct FMCNoticeWithLinkScreen : FMCNotice
{
	FString Uri; TFunction<void()> OnOpen, OnBack; void Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InMessage, const FString& InUri) { FMCNotice::Open(W, H); Title = InTitle; Message = InMessage; Uri = InUri; }
protected:
	virtual void Choices(TArray<FChoice>& Out) const override; virtual void Place(FPlan& P, int32 TextH) const override; virtual bool Escape() override { if (OnBack) OnBack(); return true; }
};
