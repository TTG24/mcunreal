// A world with a single biome: the page where it is chosen.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

bool MCBiome_Exists(const FString& Id);
struct FMCBuffetWorldScreen
{
	TFunction<void(const FString&)> OnDone; TFunction<void()> OnCancel; void Open(const FString& Biome); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My); bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR C); void Drag(double My, double By) { List.Drag(My, By); } void Release() { List.bHeld = false; } void Wheel(double By) { List.Wheel(By); }
private:
	enum { Typing, Choosing, Done, Cancel, Parts }; struct FBiome { FString Id, Name; }; TArray<FBiome> Shown; FMCEditBox Search; FMCRowList List; int32 Focus = -1, Row = -1; void Find(); void Take(int32 I); void Press(int32 Id); TArray<FMCButton> Buttons() const;
};
