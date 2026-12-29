// F3 + 5: what the sky, the light and the rules of a place come from. The player picks one value and can take single layers out of it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

extern FString GMCEnvAttrSelected; // the value that is looked at, empty: none
int32 MCEnvAttrShape(const FString& Id); const TCHAR* MCEnvAttrTypeName(const FString& Id); const TCHAR* MCEnvLayerKindName(uint8 Kind); // Shape: 0 yes or no, 1 a number, 2 something else, 3 a color, 4 a color that lets light through
bool MCEnvLayerIsDisabled(const FString& Id, int32 Layer); bool MCEnvAnyLayerDisabled(const FString& Id); bool MCEnvIsWeatherAttr(const FString& Id);

struct FMCEnvironmentPage
{
	bool bOpen = false; void Open(); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, int32 Button); void Wheel(double By) { List().Wheel(By); } void Drag(double My, double By) { List().Drag(My, By); } void Release() { Lists[0].bHeld = Lists[1].bHeld = false; } bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR C) { if (Tab == Values && Search.bFocused) { Search.Char(C); Find(); } }
private:
	enum { Values, Layers, Tabs }; int32 Tab = Values, GuiW = 0, GuiH = 0; FMCEditBox Search; FMCRowList Lists[Tabs]; TArray<FString> Rows; TArray<uint8> Kinds; bool bOnList = false; FMCRowList& List() { return Lists[Tab]; } void Find(); void Fit(); void Turn(int32 To); FMCButton Done() const; FMCButton Layer(int32 I) const; int32 TabW() const { return (FMath::Min(400, GuiW) - 28 + 3) / 4 * 2; } int32 TabX() const { return (GuiW / 2 - TabW() + 1) / 2 * 2; } int32 TabAt(double Mx, double My) const;
};
extern FMCEnvironmentPage GMCEnvAttributeScreen;
