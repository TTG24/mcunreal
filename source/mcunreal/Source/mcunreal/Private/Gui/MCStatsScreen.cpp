#include "Gui/MCStatsScreen.h"
#include "Net/MCMods.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"

namespace
{
enum { Mined, Crafted, Used, Broken, PickedUp, Dropped, Killed, KilledBy, Custom }; constexpr int32 Light = 0xFFFFFFFF, Shade = 0xFFBABABA, Dim = 0xFF808080, Black = 0xFF000000, FirstX = 75, StepX = 40; struct FColumn { int32 Type; const TCHAR* Name; const TCHAR* Icon; }; // the numbers of the counters as the server sends them
const FColumn Cols[] = { { Mined, TEXT("mined"), TEXT("block_mined") }, { Broken, TEXT("broken"), TEXT("item_broken") }, { Crafted, TEXT("crafted"), TEXT("item_crafted") }, { Used, TEXT("used"), TEXT("item_used") }, { PickedUp, TEXT("picked_up"), TEXT("item_picked_up") }, { Dropped, TEXT("dropped"), TEXT("item_dropped") } };
const TMap<int32, int32>& BlockOf() { static TMap<int32, int32> All; if (!All.Num()) { TSet<FString> Had; for (const FMCBlockState& S : GMCBlockRegistry.States) { bool bTwice; Had.Add(S.Name, &bTwice); if (!bTwice) if (const int32 I = MCItemModels::IdOf(S.Name); I >= 0) All.Add(I, Had.Num() - 1); } } return All; } // the number of the block for an item
FMCRichText Say(const FString& Key) { return MCPlainText(MCLang(*Key)); } FString Number(int32 V) { return FMCStats::Format(TEXT("__builtin__"), V); }
}
int32 FMCStatsScreen::Value(int32 C, int32 Item) const { if (Cols[C].Type != Mined) return Stats.Get(Cols[C].Type, Item); const int32* B = BlockOf().Find(Item); return B ? Stats.Get(Mined, *B) : -1; } // -1: no block
void FMCStatsScreen::Open() { const FMCStats Had = Stats; *this = FMCStatsScreen(); Stats = Had; }
void FMCStatsScreen::StatsUpdated()
{
	if (!bLoading) return; bLoading = false; TArray<TPair<FString, int32>> Named; for (int32 I = 0; I < FMCStats::General().Num(); ++I) Named.Emplace(MCLang(*(TEXT("stat.minecraft.") + FMCStats::General()[I])), I); Named.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; }); GeneralRows.Reset(); for (const auto& N : Named) GeneralRows.Add(N.Value);
	ItemRows.Reset(); for (int32 I = 0; I < MCItem_Count(); ++I) for (int32 C = 0; C < Columns; ++C) if (Value(C, I) > 0) { ItemRows.Add(I); break; } MobRows.Reset(); for (int32 I = 0; I < (int32)MCEntityTypes::GEntityTypeIdCount; ++I) if (Stats.Get(Killed, I) > 0 || Stats.Get(KilledBy, I) > 0) MobRows.Add(I);
}
void FMCStatsScreen::Sort(int32 C) // down, up, then as it was
{
	if (C != SortBy) { SortBy = C; Order = -1; } else if (Order < 0) Order = 1; else { SortBy = -1; Order = 0; return; } ItemRows.Sort([this](int32 A, int32 B) { const int32 Va = Value(SortBy, A), Vb = Value(SortBy, B); return (Va != Vb ? Va < Vb : A < B) == (Order > 0); });
}
FIntRect FMCStatsScreen::TabAt(int32 I) const { auto Even = [](int32 V) { return (V + 1) / 2 * 2; }; const int32 All = FMath::Min(400, W) - 28, One = Even(All / 3), X = Even((W - All) / 2) + I * One; return FIntRect(X, 0, X + One, ListY); }

void FMCStatsScreen::DrawItems(FMCGuiList& L, FIntPoint M, TArray<FMCRichText>& Tip, int32& Head) const
{
	const int32 X = RowX() + 2; int32 Y = ListY + 4 - (int32)ScrollY; auto Over = [&](int32 Bx, int32 By) { return FIntRect(Bx, By, Bx + 18, By + 18).Contains(M) && M.Y >= ListY && M.Y < ListY + ListH(); }; for (int32 C = 0; C < Columns; ++C) { const int32 Bx = X + FirstX + StepX * C - 18; const bool bOn = Over(Bx, Y + 1); L.Sprite(bOn ? TEXT("container/slot") : TEXT("statistics/header"), Bx, Y + 1, 18, 18); L.Sprite(FString(TEXT("statistics/")) + Cols[C].Icon, Bx, Y + 1, 18, 18); if (bOn) Tip = { Say(FString(TEXT("stat_type.minecraft.")) + Cols[C].Name) }; }
	if (SortBy >= 0) L.Sprite(Order > 0 ? TEXT("statistics/sort_up") : TEXT("statistics/sort_down"), X + FirstX + StepX * SortBy - 36, Y + 1, 18, 18); for (int32 I = 0; I < ItemRows.Num(); ++I)
	{
		Y += RowH(); if (Y + RowH() < ListY || Y > ListY + ListH()) continue; const int32 Item = ItemRows[I]; L.Sprite(TEXT("container/slot"), X, Y, 18, 18); L.Item(Item, X + 1, Y + 1); for (int32 C = 0; C < Columns; ++C) { const int32 V = Value(C, Item); const FMCRichText T = V < 0 ? Say(TEXT("stats.none")) : MCPlainText(Number(V)); L.String(T, X + FirstX + StepX * C - L.WidthOf(T), Y + 5, I & 1 ? Light : Shade); }
		if (!Over(X, Y)) continue; FMCHudState::FSlot S; S.ItemId = Item; S.Count = 1; Tip.Reset(); Head = MCItemTooltip_Wrap(S, Tip);
	}
}
void FMCStatsScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	W = GuiW; H = GuiH; const FIntPoint M(Mx, My); TArray<FMCRichText> Tip; int32 Head = 0; L.Blur(W, H); L.Texture(TEXT("textures/gui/tab_header_background.png"), 0, 0, 0, 0, W, ListY, 16, 16); L.Texture(TEXT("textures/gui/menu_background.png"), 0, ListY, 0, 0, W, H, 32, 32); L.Texture(TEXT("textures/gui/header_separator.png"), 0, 22, 0, 0, TabAt(0).Min.X, 2, 32, 2); L.Texture(TEXT("textures/gui/header_separator.png"), TabAt(2).Max.X, 22, 0, 0, W, 2, 32, 2);
	static const TCHAR* const Names[] = { TEXT("stat.generalButton"), TEXT("stat.itemsButton"), TEXT("stat.mobsButton") }; for (int32 I = 0; I < 3; ++I)
	{
		const FIntRect T = TabAt(I); const int32 X = T.Min.X, Wide = T.Width(); const bool bOn = Tab == I, bOver = T.Contains(M); L.Sprite(FString(bOn ? TEXT("widget/tab_selected") : TEXT("widget/tab")) + (bOver ? TEXT("_highlighted") : TEXT("")), X, 0, Wide, ListY); const FMCRichText Name = MCWidgetLabel(Say(Names[I]), Has(I)); if (bOn) { L.Texture(TEXT("textures/gui/menu_background.png"), X + 2, 2, 0, 0, Wide - 4, 22, 32, 32); const int32 Line = FMath::Min(L.WidthOf(Name), Wide - 4); L.Fill(X + (Wide - Line) / 2, 22, X + (Wide + Line) / 2, 23, Light); }
		MCScrollingLabel(L, Name, X + Wide / 2, X + 1, X + Wide - 1, bOn ? 0 : 3, ListY, NowMs); if (bOver && !Has(I)) Tip = { Say(TEXT("gui.stats.none_found")) };
	}
	if (bLoading) { static const TCHAR* const Dots[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; L.Centered(Say(TEXT("multiplayer.downloadingStats")), W / 2, 11, -1); L.Centered(MCPlainText(Dots[(int64)NowMs / 300 % 4]), W / 2, H - 59, Dim); }
	else
	{
		ScrollY = FMath::Clamp(ScrollY, 0.0, (double)MaxScroll()); const int32 X = RowX(), Bottom = ListY + ListH(); L.Clip(0, ListY, W, Bottom); if (Tab == Items) { if (ItemRows.Num()) DrawItems(L, M, Tip, Head); } else for (int32 I = 0, Y = ListY + 2 - (int32)ScrollY; I < RowCount(); ++I, Y += RowH())
		{
			if (Y + RowH() < ListY || Y > Bottom) continue; if (const bool bOn = Chosen[Tab] == I; bOn || (FIntRect(X, FMath::Max(Y, ListY), X + RowW, FMath::Min(Y + RowH(), Bottom)).Contains(M))) { L.Fill(X, Y, X + RowW, Y + RowH(), bOn && bFocus ? Light : Dim); L.Fill(X + 1, Y + 1, X + RowW - 1, Y + RowH() - 1, Black); }
			if (Tab == General) { const int32 C = GeneralRows[I], Ink = I & 1 ? Shade : Light; const FString& Id = FMCStats::General()[C]; const FMCRichText V = MCPlainText(FMCStats::Format(Id, Stats.Get(Custom, C))); L.String(Say(TEXT("stat.minecraft.") + Id), X + 4, Y + 3, Ink); L.String(V, X + RowW - 6 - L.WidthOf(V), Y + 3, Ink); continue; }
			const FString Name = MCLang(*(FString(TEXT("entity.minecraft.")) + UTF8_TO_TCHAR(MCEntityTypes::GEntityTypeIds[MobRows[I]]))); L.String(MCPlainText(Name), X + 4, Y + 3, -1); int32 Ty = Y + 13; for (const int32 T : { (int32)Killed, (int32)KilledBy }) { const int32 N = Stats.Get(T, MobRows[I]); const FString Key = T == Killed ? TEXT("stat_type.minecraft.killed") : TEXT("stat_type.minecraft.killed_by"), Count = LexToString(N); L.String(MCPlainText(!N ? MCLang(*(Key + TEXT(".none")), { Name }) : T == Killed ? MCLang(*Key, { Count, Name }) : MCLang(*Key, { Name, Count })), X + 14, Ty, N ? Shade : Dim); Ty += 9; }
		}
		L.Unclip(); if (const int32 Most = MaxScroll()) { L.Sprite(TEXT("widget/scroller_background"), X + RowW + 8, ListY, 6, ListH()); L.Sprite(TEXT("widget/scroller"), X + RowW + 8, ListY + (int32)ScrollY * (ListH() - BarH()) / Most, 6, BarH()); }
	}
	FMCButton Done; Done.X = W / 2 - 100; Done.Y = H - 27; Done.Text = Say(TEXT("gui.done")); Done.Draw(L, Mx, My, NowMs); L.Texture(TEXT("textures/gui/footer_separator.png"), 0, H - 33, 0, 0, W, 2, 32, 2); if (Tip.Num()) MCTooltip_Draw(L, W, H, Mx, My, Tip, FString(), Head);
}

bool FMCStatsScreen::Click(double Mx, double My)
{
	const FIntPoint M((int32)Mx, (int32)My); for (int32 I = 0; I < 3; ++I) if (TabAt(I).Contains(M)) { bFocus = false; if (Has(I) && Tab != I) { MCUi_Mark(); Tab = I; } return true; } if (FIntRect(W / 2 - 100, H - 27, W / 2 + 100, H - 7).Contains(M)) { MCUi_Mark(); return bClosed = true; } if (bLoading || M.Y < ListY || M.Y >= ListY + ListH()) return false;
	const int32 X = RowX(), Y = ListY + 2 - (int32)ScrollY; if (Tab == Items && ItemRows.Num()) for (int32 C = 0; C < Columns; ++C) { const int32 Bx = X + 2 + FirstX + StepX * C - 18; if (FIntRect(Bx, Y + 3, Bx + 18, Y + 21).Contains(M)) { MCUi_Mark(); Sort(C); return true; } } if (Tab != Items && M.X >= X && M.X < X + RowW) if (const int32 I = (M.Y - Y) / RowH(); M.Y >= Y && I < RowCount()) { Chosen[Tab] = I; return bFocus = true; }
	if (MaxScroll() && M.X >= X + RowW + 8 && M.X <= X + RowW + 14) { HeldY = My; return bScrolling = true; } return false;
}
void FMCStatsScreen::Scroll(double By) { if (MCGui_MouseIn(0, ListY, W, ListY + ListH())) ScrollY = FMath::Clamp(ScrollY - By * (RowH() / 2), 0.0, (double)MaxScroll()); }
void FMCStatsScreen::Drag(double My) { if (!bScrolling) return; const double By = My - HeldY; HeldY = My; const int32 Most = MaxScroll(); ScrollY = My < ListY ? 0 : My > ListY + ListH() ? Most : FMath::Clamp(ScrollY + By * FMath::Max(1, Most) / FMath::Max(1, ListH() - BarH()), 0.0, (double)Most); }
