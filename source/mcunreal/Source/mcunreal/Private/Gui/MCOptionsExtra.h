// Pages of the options that are more than a list of settings: the language, what the game reports, and who made it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

struct FMCOptionPage // buttons that the mouse and the keys can press; what one of them wants stands in Does until the owner has done it
{
	enum EDoes { Nothing, Leave, Fonts, Film, Folder }; EDoes Does = Nothing; FString Link; virtual ~FMCOptionPage() {} // Link: a page of the web that is to be opened
	virtual void Open() { Focus = -1; Does = Nothing; Link.Empty(); } virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) = 0; virtual bool Click(int32 Mx, int32 My); virtual void Drag(double My, double By) { } virtual void Release() { } virtual void Wheel(double By) { } virtual void Key(int32 Vk, bool bShift, bool bCtrl); virtual void Char(TCHAR C) { }
protected:
	int32 GuiW = 0, GuiH = 0, Focus = -1; virtual TArray<FMCButton> Buttons() const = 0; virtual void Press(int32 Id) = 0; void DrawButtons(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const { for (const FMCButton& B : Buttons()) B.Draw(L, Mx, My, NowMs); }
};
struct FMCLanguageScreen : FMCOptionPage
{
	virtual void Open() override; virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; virtual bool Click(int32 Mx, int32 My) override; virtual void Drag(double My, double By) override { List.Drag(My, By); } virtual void Release() override { List.bHeld = false; } virtual void Wheel(double By) override { List.Wheel(By); } virtual void Key(int32 Vk, bool bShift, bool bCtrl) override; virtual void Char(TCHAR C) override { if (bTyping) { Search.Char(C); Find(); } }
private:
	struct FOne { FString Code, Name; }; TArray<FOne> Shown; FMCEditBox Search; FMCRowList List; FString Chosen; bool bTyping = true, bMiddle = true; void Find(); int32 Row() const { return Shown.IndexOfByPredicate([this](const FOne& O) { return O.Code == Chosen; }); } void Take(); virtual TArray<FMCButton> Buttons() const override; virtual void Press(int32 Id) override; // bMiddle: the list is to stand with the chosen one in its middle
};
struct FMCCreditsAndAttributionScreen : FMCOptionPage { virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; private: virtual TArray<FMCButton> Buttons() const override; virtual void Press(int32 Id) override; };
struct FMCTelemetryInfoScreen : FMCOptionPage
{
	virtual void Open() override; virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; virtual bool Click(int32 Mx, int32 My) override; virtual void Drag(double My, double By) override { Pane.Drag(My, By); } virtual void Release() override { Pane.bHeld = false; } virtual void Wheel(double By) override { Pane.Wheel(By, 9); } virtual void Key(int32 Vk, bool bShift, bool bCtrl) override;
private:
	struct FLine { FMCRichText Text; int32 Y; bool bMiddle; }; FMCScrollPane Pane; bool bMore = false, bMoreAllowed = true; int32 TopY = 0, TickX = 0, TickY = 0, TickW = 0; TArray<FLine> Lines(int32 Wide, int32& High) const; virtual TArray<FMCButton> Buttons() const override; virtual void Press(int32 Id) override; void Tick(); // bMore: the player also sends what need not be sent
};
