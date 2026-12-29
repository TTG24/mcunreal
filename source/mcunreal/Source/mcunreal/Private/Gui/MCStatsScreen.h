// What a player has done: in general, with items, and with creatures.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCStats.h"

struct FMCStatsScreen
{
	FMCStats Stats; bool bLoading = true, bScrolling = false, bClosed = false; int32 Tab = 0; TArray<int32> GeneralRows, ItemRows, MobRows; // numbers of the counters, items and creatures that have something to show
	void Open(); void StatsUpdated(); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My); void Scroll(double Amount); void Drag(double My);
private:
	enum { General, Items, Mobs }; static constexpr int32 ListY = 24, RowW = 280, Columns = 6; double ScrollY = 0, HeldY = 0; int32 SortBy = -1, Order = 0, Chosen[3] = { -1, -1, -1 }, W = 0, H = 0; bool bFocus = false; // SortBy: a column, -1 none; Order: 1 up, -1 down
	int32 ListH() const { return H - 57; } int32 RowX() const { return (W - RowW) / 2; } int32 RowH() const { return Tab == Items ? 22 : Tab == Mobs ? 36 : 14; } int32 RowCount() const { return Tab == Items ? (ItemRows.Num() ? ItemRows.Num() + 1 : 0) : Tab == Mobs ? MobRows.Num() : GeneralRows.Num(); } int32 MaxScroll() const { return FMath::Max(0, RowCount() * RowH() + 4 - ListH()); } int32 BarH() const { return FMath::Clamp(ListH() * ListH() / (MaxScroll() + ListH()), 32, FMath::Max(ListH() - 8, 32)); }
	int32 Value(int32 Column, int32 Item) const; void Sort(int32 Column); FIntRect TabAt(int32 I) const; bool Has(int32 I) const { return I == General || (!bLoading && (I == Items ? ItemRows : MobRows).Num()); } void DrawItems(FMCGuiList& L, FIntPoint M, TArray<FMCRichText>& Tip, int32& Head) const;
};
