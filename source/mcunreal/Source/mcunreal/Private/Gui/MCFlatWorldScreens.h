// A flat world: what it is made of, and the two pages where one says so.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCRowList.h"
#include "Gui/MCWidgets.h"
#include "Templates/Function.h"

struct FMCFlatWorld
{
	struct FLayer { int32 Height = 1; FString Block; }; TArray<FLayer> Layers; FString Biome = TEXT("minecraft:plains"); TArray<FString> Structures = { TEXT("minecraft:strongholds"), TEXT("minecraft:villages") }; bool bAllStructures = false, bLakes = false, bFeatures = false; // Layers: from the bottom up
	static FMCFlatWorld Read(const FString& Code, const FMCFlatWorld& Like = FMCFlatWorld()); static FMCFlatWorld ReadAgain(const FString& Extra); // "minecraft:bedrock,2*minecraft:dirt;minecraft:plains"; ReadAgain: with the structures, lakes and plants behind it. What cannot be read is the usual flat world
	FString Code() const; FString ServerLine() const; // the line for server.properties
};
struct FMCFlatScreen
{
	bool bOpen = false; TFunction<void(const FMCFlatWorld&)> OnDone; void Open(const FMCFlatWorld& Now) { World = Now; Row = -1; Layers.At = 0; bOpen = true; bPresets = false; }
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); void Click(int32 Mx, int32 My); void Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C) { if (bPresets && bTyping) Code.Char(C); } void Wheel(double By) { List().Wheel(By); } void Drag(double My, double By) { List().Drag(My, By); } void Release() { Layers.bHeld = Presets.bHeld = false; }
private:
	FMCFlatWorld World, Like; FMCRowList Layers, Presets; FMCEditBox Code; int32 GuiW = 427, GuiH = 240, Row = -1, Preset = -1; bool bPresets = false, bTyping = false; // Row: from the top; Like: the preset that was taken last
	FMCRowList& List() { return bPresets ? Presets : Layers; } void Fit(); void Take(int32 I); void Press(int32 I); TArray<FMCButton> Buttons() const;
};
