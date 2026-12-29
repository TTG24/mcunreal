// The screen of the advancements: a tab for each tree, which can be dragged around.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCAdvNode { FString Id, Parent, ProgressText; FMCRichText Title, Description; int32 IconItem = 0, Type = 0; float X = 0, Y = 0, Percent = 0; bool bDone = false, bHidden = false; }; // Type: 0 task, 1 challenge, 2 goal; Percent: 0 to 1
struct FMCAdvTab { FString Root, Background; FMCRichText Title; int32 IconItem = 0; TArray<FMCAdvNode> Nodes; double ScrollX = 0, ScrollY = 0; bool bCentered = false; };

struct FMCAdvancementScreen
{
	TArray<FMCAdvTab> Tabs; int32 Selected = -1, Hovered = -1; float Fade = 0; bool bScrolling = false, bClosed = false; // Fade: how dark the tree is behind the one that is looked at
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY); void Tick(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY); int32 HitTab(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY); void Drag(double DX, double DY); void Wheel(double ScrollX, double ScrollY);
private:
	FMCAdvTab* Open() { return Tabs.IsValidIndex(Selected) ? &Tabs[Selected] : nullptr; } int32 TabAt(FIntPoint Window, int32 X, int32 Y) const;
};
