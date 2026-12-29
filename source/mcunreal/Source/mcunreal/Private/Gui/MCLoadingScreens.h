// Pages for waiting: for a world, for something with steps, or only with words.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCTooltip.h"

enum EMCLoadingReason : uint8 { MCLoadingOther, MCLoadingNetherPortal, MCLoadingEndPortal };
struct FMCLevelLoadingScreen
{
	EMCLoadingReason Reason = MCLoadingOther; float SmoothedProgress = 0; bool bHasProgress = false; void Tick(float Target); void DrawBackground(FMCGuiList& L, int32 GuiW, int32 GuiH) const; void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH) const; bool Click(double Mx, double My) const { return false; }
private:
	double Last = 0;
};
extern FMCLevelLoadingScreen GMCBootLoadingScreen; extern float GMCBootProgressTarget; extern bool GMCBootOwnWorld;
struct FMCProgressScreen
{
	FMCRichText Header, Stage; int32 Progress = 0; bool bStop = false; void Start(const FMCRichText& T) { Header = T; Stage_(MCPlainText(MCLang(TEXT("menu.working")))); } void Stage_(const FMCRichText& T) { Stage = T; Progress = 0; } void Percent(int32 P) { Progress = P; } void Stop() { bStop = true; } void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bInWorld) const; bool Click(double Mx, double My) const { return false; }
};
struct FMCGenericMessageScreen { FMCRichText Title; void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH) const; bool Click(double Mx, double My) const { return false; } };
