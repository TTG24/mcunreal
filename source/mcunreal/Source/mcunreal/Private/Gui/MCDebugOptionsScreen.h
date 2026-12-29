// The lines and pictures of the F3 view: which of them are shown when, and the page where that is chosen.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

struct FMCDebugLines
{
	enum { Always, WithF3, Never }; enum { Own = -1, Usual, Speed }; TMap<FString, int32> Set; int32 Profile = Usual; // Set: only those that differ from never; Profile: Own once the player has changed one
	void Load(); void Save() const; void Take(int32 InProfile); int32 GetStatus(const FString& Name) const { const int32* S = Set.Find(Name); return S ? *S : Never; } void SetStatus(const FString& Name, int32 When) { Profile = Own; Set.Add(Name, When); Save(); } bool AnyAlwaysOn() const; bool IsEnabledByStatus(const FString& Name) const;
};
extern FMCDebugLines GMCDebugEntries; bool MCDebugEntryAllowed(const TCHAR* Name, bool bReduced); // bReduced: a server or an option hides what tells the player where they are

struct FMCDebugLinesPage
{
	bool bOpen = false; void Open(); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, int32 Button); void Wheel(double By) { Pane.Wheel(By); } void Drag(double My, double By) { Pane.Drag(My, By); } void Release() { Pane.bHeld = false; } bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR C) { Search.Char(C); Find(); }
private:
	FMCEditBox Search; FMCScrollPane Pane; TArray<int32> Rows; int32 GuiW = 0, GuiH = 0; void Find(); TArray<FMCButton> Buttons() const; void Press(int32 Id); // a row: which line it is, or below 0 a heading
};
extern FMCDebugLinesPage GMCDebugOptionsScreen;
