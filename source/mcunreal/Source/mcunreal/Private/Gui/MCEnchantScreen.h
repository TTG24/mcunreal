// The enchanting table: three offers, and a book that opens and turns its pages.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCEnchantScreen
{
	int32 Costs[3] = { 0, 0, 0 }, Clue[3] = { -1, -1, -1 }, ClueLevel[3] = { -1, -1, -1 }, Seed = 0, Lapis = 0, PlayerLevel = 0; bool bCreative = false; // Clue: one enchantment that will be on it, -1 none
	bool CanPress(int32 I) const { return Costs[I] > 0 && (bCreative || (Lapis > I && PlayerLevel >= Costs[I])); } int32 ButtonAt(int32 Left, int32 Top, double MouseX, double MouseY) const; void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const; void Tooltip(int32 Button, TFunctionRef<FString(int32 EnchantId, int32 Level)> Name, TArray<FMCRichText>& Out) const;
	void Tick(bool bHasItem, int32 ItemHash); void DrawBook(FMCGuiList& L, int32 Left, int32 Top, int32 GuiScale, float Partial) const;
private:
	float Page = 0, WasPage = 0, ToPage = 0, Speed = 0, Open = 0, WasOpen = 0; int32 Had = 0;
};
