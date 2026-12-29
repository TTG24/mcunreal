#include "Gui/MCTooltipBox.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCTooltip.h"

namespace
{
constexpr int32 Rim = 3, Edge = 9, Line = 10, FromMouse = 12, Cell = 24, PerRow = 4, MostCells = 12, BundleW = PerRow * Cell, BarH = 13; // Edge: what the picture of the box has around it
void Box(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H, const FString& Style) { constexpr int32 Out = Rim + Edge; for (const TCHAR* Part : { TEXT("background"), TEXT("frame") }) L.Sprite(TEXT("tooltip/") + (Style.IsEmpty() ? FString() : Style + TEXT("_")) + Part, X - Out, Y - Out, W + 2 * Out, H + 2 * Out); }
TArray<FMCRichText> EmptyWords() { TArray<FMCRichText> R; MCGui_Split(MCPlainText(MCLang(TEXT("item.minecraft.bundle.empty.description"))), BundleW, R); return R; }
int32 Rows(const FMCBundleView& V) { return FMath::DivideAndRoundUp(FMath::Min(V.Items.Num(), MostCells), PerRow); }
void FillBar(FMCGuiList& L, int32 X, int32 Y, int32 Num, int32 Den) { const bool bFull = Num >= Den; L.Sprite(bFull ? TEXT("container/bundle/bundle_progressbar_full") : TEXT("container/bundle/bundle_progressbar_fill"), X + 1, Y, FMath::Clamp(Num * (BundleW - 2) / Den, 0, BundleW - 2), BarH); L.Sprite(TEXT("container/bundle/bundle_progressbar_border"), X, Y, BundleW, BarH); if (!Num || bFull) L.Centered(MCPlainText(MCLang(bFull ? TEXT("item.minecraft.bundle.full") : TEXT("item.minecraft.bundle.empty"))), X + BundleW / 2, Y + 3, -1); }

// The items of a bundle, the first one at the bottom right; when there are too many the last place counts the rest.
void Bundle(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 X, int32 Y, int32 W, const FMCBundleView& V)
{
	if (V.WeightDen <= 0) return; const int32 X0 = X + (W - BundleW) / 2, N = V.Items.Num(); if (!N) { constexpr int32 Grey = 0xFFAAAAAA; for (const FMCRichText& T : EmptyWords()) { L.String(T, X0, Y, Grey, true); Y += 9; } FillBar(L, X0, Y + 4, 0, 1); return; }
	const bool bMore = N > MostCells; const int32 Gap = (PerRow - N % PerRow) % PerRow, Shown = FMath::Min(N, MostCells - bMore - Gap), Low = Y + Rows(V) * Cell; for (int32 I = 0; I < Shown; ++I)
	{
		const int32 At = I + bMore, Of = Shown - 1 - I, Cx = X0 + BundleW - Cell * (At % PerRow + 1), Cy = Low - Cell * (At / PerRow + 1); const bool bOn = Of == V.Selected; L.Sprite(bOn ? TEXT("container/bundle/slot_highlight_back") : TEXT("container/bundle/slot_background"), Cx, Cy, Cell, Cell); L.Item(V.Items[Of].Key, Cx + 4, Cy + 4, FMCItemTints(), I + 1); MCItemDecor_Draw(L, Cx + 4, Cy + 4, V.Items[Of].Value, 0, 0, 0); if (bOn) L.Sprite(TEXT("container/bundle/slot_highlight_front"), Cx, Cy, Cell, Cell);
	}
	if (bMore) { int32 Rest = 0; for (int32 I = Shown; I < N; ++I) Rest += V.Items[I].Value; L.Centered(MCPlainText(FString::Printf(TEXT("+%d"), Rest)), X0 + BundleW - Cell / 2, Low - Cell + 10, -1); }
	if (V.Items.IsValidIndex(V.Selected)) { const FMCRichText Name = MCPlainText(MCLang_ItemName(V.Items[V.Selected].Key)); MCTooltip_Draw(L, GuiW, GuiH, X + W / 2 - FromMouse - L.WidthOf(Name) / 2, Y - 15, { Name }); } FillBar(L, X0, Low + 4, V.WeightNum, V.WeightDen);
}
int32 BundleHeight(const FMCBundleView& V) { return (V.Items.Num() ? Rows(V) * Cell : EmptyWords().Num() * 9) + BarH + 8; }
}

void MCTooltip_PositionDefault(int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 W, int32 H, int32& OutX, int32& OutY) { OutX = X + FromMouse; if (OutX + W > ScreenW) OutX = FMath::Max(X - FromMouse - W, 4); OutY = FMath::Min(Y - FromMouse, ScreenH - H - Rim); } // right of the mouse, or left of it
void MCTooltip_PositionMenu(const FMCWidgetRect& R, int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 W, int32 H, int32& OutX, int32& OutY) // below what it is about, or above; close to its edge when the mouse is
{
	auto Off = [&R](int32 From) { const float A = (float)FMath::Min(FMath::Abs(From), R.H) / R.H; return FMath::RoundToInt32(FMath::Lerp(R.H - 3.0f, 5.0f, A)); }; OutX = X + FromMouse; if (OutX + W > ScreenW - 5) OutX = FMath::Max(X - FromMouse - W, Edge); const int32 At = Y + Rim, High = H + 2 * Rim; OutY = R.Y + R.H + Rim + Off(0) + High <= ScreenH - 5 ? At + Off(At - R.Y) : At - High - Off(At - R.Y - R.H);
}
void MCTooltip_PositionBelowOrAbove(const FMCWidgetRect& R, int32 ScreenW, int32 ScreenH, int32 W, int32 H, int32& OutX, int32& OutY) { OutX = R.X + Rim; if (OutX + W > ScreenW) OutX = FMath::Max(R.X + R.W - W - Rim, 4); OutY = R.Y + R.H + Rim + 1; if (OutY + H + Rim > ScreenH) OutY = R.Y - H - Rim - 1; }

void MCTooltip_For(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCWidgetRect& R, const FIntPoint* Mouse, const TArray<FMCRichText>& Lines)
{
	if (!Lines.Num()) return; int32 W = 0, X, Y; for (const FMCRichText& T : Lines) W = FMath::Max(W, L.WidthOf(T)); const int32 H = Lines.Num() * Line - 2; if (Mouse) MCTooltip_PositionMenu(R, GuiW, GuiH, Mouse->X, Mouse->Y, W, H, X, Y); else MCTooltip_PositionBelowOrAbove(R, GuiW, GuiH, W, H, X, Y); Box(L, X, Y, W, H, FString()); for (const FMCRichText& T : Lines) { L.String(T, X, Y, -1, true); Y += Line; }
}
static void Write(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FMCBundleView* In, const FString& Style, int32 Head) // Head: so many lines, then a little room
{
	const int32 Rows = Lines.Num() + (In != nullptr), At = In && Lines.Num() ? FMath::Clamp(Head, 1, Lines.Num()) : 0, Extra = In ? BundleHeight(*In) : 0; const bool bRoom = Head > 0 && Head < Rows; int32 W = In ? BundleW : 0; for (const FMCRichText& T : Lines) W = FMath::Max(W, L.WidthOf(T)); const int32 H = Lines.Num() * Line + Extra - (bRoom ? 0 : 2); int32 X, Y, InY = 0; MCTooltip_PositionDefault(GuiW, GuiH, MouseX, MouseY, W, H, X, Y); Box(L, X, Y, W, H, Style);
	for (int32 I = 0, N = 0; I < Rows; ++I) { if (In && I == At) { InY = Y; Y += Extra; } else { L.String(Lines[N++], X, Y, -1, true); Y += Line; } if (bRoom && I == Head - 1) Y += 2; } if (In) Bundle(L, GuiW, GuiH, X, InY, W, *In);
}
void MCTooltip_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FString& Style, int32 LinesBeforeExtraSpace) { Write(L, GuiW, GuiH, MouseX, MouseY, Lines, nullptr, Style, LinesBeforeExtraSpace); }
void MCTooltip_DrawBundle(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FMCBundleView& View, const FString& Style, int32 LinesBeforeExtraSpace) { Write(L, GuiW, GuiH, MouseX, MouseY, Lines, &View, Style, LinesBeforeExtraSpace); }
