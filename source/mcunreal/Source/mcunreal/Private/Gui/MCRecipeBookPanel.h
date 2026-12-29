// The recipe book beside the crafting table, the furnaces and the inventory.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCRecipeBook.h"

struct FMCRecipeBookPanel
{
	enum EBook { Crafting, Furnace, BlastFurnace, Smoker }; bool bOpen = false, bNarrow = false; int32 PanelX = 0, PanelY = 0; FMCEditBox SearchBox; // bNarrow: no room beside the screen, it covers it
	void Begin(EBook InBook, int32 InW = 0, int32 InH = 0); void Show(bool bNow); bool Escape(); void Forget() { LastPlaced = -1; Ghosts.Reset(); } // W, H: the grid, 0 for a furnace; Forget: the player lays things themself
	void Tick(bool bCtrl); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); void DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My) const; bool Click(int32 Mx, int32 My, bool bRight, bool bAll);
	bool Search(); bool Repeat(bool bAll); bool Key(int32 Vk, bool bShift, bool bCtrl); bool Char(TCHAR C); void ShowGhost(); void DrawGhosts(FMCGuiList& L, int32 X0, int32 Y0, bool bBigResult) const; int32 GhostAt(int32 X, int32 Y) const; // Search: gives the box the focus; GhostAt: the item that is only shown there, or -1
private:
	static constexpr int32 PerPage = 20, Bounce = 15; struct FCell { TArray<int32> Ids; bool bDoable = false; }; struct FMini { int32 X, Y; TArray<FMCStackPair> Items; }; struct FMore { int32 Id; bool bDoable; TArray<FMini> Items; }; struct FGhost { int32 X, Y; TArray<FMCStackPair> Items; bool bResult; }; struct FHit { bool bBox = false, bFilter = false, bBack = false, bNext = false; int32 Tab = -1, Cell = -1; };
	EBook Book = Crafting; int32 GridW = 0, GridH = 0, Tab = -1, Page = 0, LastPlaced = -1, Focus = -1, KnownVersion = -1, OnScreen = -1; float Time = 0; TSet<int32> Doable; TMap<int32, int32> Had; TArray<int32> Tabs; TArray<FCell> Cells; TArray<FMore> More; TArray<FGhost> Ghosts; FIntRect MoreBox; int32 CellBounce[PerPage] = {}; TMap<int32, int32> TabBounce; // Tab -1: the search; Cells: all pages
	bool Only() const { return FMCRecipeBook::Setting(Book).bOnlyDoable; } int32 Pages() const { return FMath::DivideAndRoundUp(Cells.Num(), PerPage); } int32 OnPage() const { return FMath::Clamp(Cells.Num() - Page * PerPage, 0, PerPage); } const FCell& Cell(int32 I) const { return Cells[Page * PerPage + I]; } int32 Turn() const { return (int32)(Time / 30); } FIntPoint CellAt(int32 I) const { return FIntPoint(PanelX + 11 + I % 5 * 25, PanelY + 31 + I / 5 * 25); }
	void Count(); void Fill(); FHit At(int32 Mx, int32 My) const; void Tell(bool bNowOpen, bool bOnly); bool Place(int32 Id, bool bAll); void OpenMore(int32 I); FIntPoint MoreAt(int32 I) const; int32 Shown(const FCell& C, int32& Item) const;
};
