#include "Gui/MCAdvancementScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"

namespace
{
constexpr int32 WindowW = 252, WindowH = 140, InX = 9, InY = 18, InW = 234, InH = 113, Tile = 16, Frame = 26, Line = 9; // In: where the tree shows

// The tabs stand around the window: eight above and below, then five on the left and right.
struct FSide { int32 Places, W, H, X, Y, StepX, StepY, IconX, IconY; const TCHAR* Names[3]; }; // Names: of the first, the ones between and the last
const FSide Sides[] = { { 8, 28, 32, 0, -28, 32, 0, 6, 9, { TEXT("above_left"), TEXT("above_middle"), TEXT("above_right") } }, { 8, 28, 32, 0, 136, 32, 0, 6, 6, { TEXT("below_left"), TEXT("below_middle"), TEXT("below_right") } }, { 5, 32, 28, -28, 0, 0, 28, 10, 5, { TEXT("left_top"), TEXT("left_middle"), TEXT("left_bottom") } }, { 5, 32, 28, 248, 0, 0, 28, 6, 5, { TEXT("right_top"), TEXT("right_middle"), TEXT("right_bottom") } } };
struct FSpot { const FSide* Side = nullptr; int32 X = 0, Y = 0, Name = 0; bool Has(int32 Mx, int32 My) const { return Side && Mx > X && Mx < X + Side->W && My > Y && My < Y + Side->H; } };
FSpot SpotOf(FIntPoint Window, int32 I) { for (const FSide& S : Sides) { if (I < S.Places) return { &S, Window.X + S.X + S.StepX * I, Window.Y + S.Y + S.StepY * I, I == 0 ? 0 : I == S.Places - 1 ? 2 : 1 }; I -= S.Places; } return FSpot(); }
FIntPoint WindowAt(int32 W, int32 H) { return FIntPoint((W - WindowW) / 2, (H - WindowH) / 2); } FMCButton DoneButton(int32 W, int32 H) { FMCButton B; B.X = (W - B.W) / 2; B.Y = H - 27; B.Text = MCPlainText(MCLang(TEXT("gui.done"))); return B; }

FIntRect Extent(const FMCAdvTab& T) { FIntRect R(MAX_int32, MAX_int32, MIN_int32, MIN_int32); for (const FMCAdvNode& N : T.Nodes) { const FIntPoint P((int32)N.X, (int32)N.Y); R.Min = R.Min.ComponentMin(P); R.Max = R.Max.ComponentMax(P + FIntPoint(28, 27)); } return R; }
void Shift(FMCAdvTab& T, double X, double Y) { const FIntRect R = Extent(T); if (R.Width() > InW) T.ScrollX = FMath::Clamp(T.ScrollX + X, (double)(InW - R.Max.X), 0.0); if (R.Height() > InH) T.ScrollY = FMath::Clamp(T.ScrollY + Y, (double)(InH - R.Max.Y), 0.0); }
FIntPoint At(const FMCAdvTab& T, const FMCAdvNode& N) { return FIntPoint(FMath::FloorToInt32(T.ScrollX) + (int32)N.X, FMath::FloorToInt32(T.ScrollY) + (int32)N.Y); }
bool Shows(int32 X, int32 Y, int32 W, int32 H) { return X + W > 0 && Y + H > 0 && X < InW && Y < InH; } FString FrameOf(const FMCAdvNode& N, bool bGot) { static const TCHAR* const Kinds[] = { TEXT("task"), TEXT("challenge"), TEXT("goal") }; return FString::Printf(TEXT("advancements/%s_frame_%s"), Kinds[FMath::Clamp(N.Type, 0, 2)], bGot ? TEXT("obtained") : TEXT("unobtained")); }

void Tree(FMCGuiList& L, const FMCAdvTab& T)
{
	L.Clip(0, 0, InW, InH); const FIntPoint Off(FMath::FloorToInt32(T.ScrollX) % Tile, FMath::FloorToInt32(T.ScrollY) % Tile); for (int32 X = Off.X - Tile; X < InW; X += Tile) for (int32 Y = Off.Y - Tile; Y < InH; Y += Tile) { const int32 X0 = FMath::Max(X, 0), Y0 = FMath::Max(Y, 0), X1 = FMath::Min(X + Tile, InW), Y1 = FMath::Min(Y + Tile, InH); if (X1 > X0 && Y1 > Y0) L.Texture(T.Background, X0, Y0, X0 - X, Y0 - Y, X1 - X0, Y1 - Y0, Tile, Tile); }
	TMap<FString, const FMCAdvNode*> ById; for (const FMCAdvNode& N : T.Nodes) ById.Add(N.Id, &N); constexpr int32 Half = Frame / 2, Bend = Frame + 4;
	for (const bool bRim : { true, false }) for (const FMCAdvNode& N : T.Nodes) if (const FMCAdvNode* const* Up = N.Parent.IsEmpty() ? nullptr : ById.Find(N.Parent)) // from the middle of the one before, around one corner, to the middle of this one; a black rim under all lines
	{
		const FIntPoint A = At(T, **Up), B = At(T, N); const int32 R = bRim, Ink = bRim ? 0xFF000000 : 0xFFFFFFFF, Mid = A.X + Bend, Ya = A.Y + Half, Yb = B.Y + Half; auto Bar = [&](int32 X0, int32 Y0, int32 X1, int32 Y1) { if (Shows(X0, Y0, X1 - X0, Y1 - Y0)) L.Fill(X0, Y0, X1, Y1, Ink); }; Bar(A.X + Half, Ya - R, Mid + 1 + R, Ya + 1 + R); Bar(Mid - R, Yb - R, B.X + Half + 1, Yb + 1 + R); Bar(Mid - R, FMath::Min(Ya, Yb), Mid + 1 + R, FMath::Max(Ya, Yb) + 1);
	}
	for (const FMCAdvNode& N : T.Nodes) if (N.bDone || !N.bHidden) if (const FIntPoint P = At(T, N); Shows(P.X + 3, P.Y, Frame, Frame)) { L.Sprite(FrameOf(N, N.Percent >= 1), P.X + 3, P.Y, Frame, Frame); L.Item(N.IconItem, P.X + 8, P.Y + 5); } L.Unclip();
}

TArray<FMCRichText> Wrap(const FMCRichText& T, int32 Wide) { TArray<FMCRichText> R; if (MCTextString(T).Len()) MCGui_Split(T, Wide, R); return R; }
TArray<FMCRichText> Fit(const FMCRichText& T, int32 Wide) // breaks it so that the longest line comes close to a width
{
	TArray<FMCRichText> Best; float Least = MAX_flt; for (const int32 Try : { 0, -10, 10, -25, 25 }) { TArray<FMCRichText> R = Wrap(T, Wide + Try); float Longest = 0; for (const FMCRichText& I : R) Longest = FMath::Max(Longest, MCGui_WidthF(I)); const float Off = FMath::Abs(Longest - Wide); if (Off < Least) { Least = Off; Best = MoveTemp(R); } if (Least <= 10) break; } return Best;
}

// The one that is looked at opens: its title on a bar that fills with the progress, the description on a box below or above.
void Card(FMCGuiList& L, const FMCAdvTab& T, const FMCAdvNode& N, int32 WindowX, int32 GuiW)
{
	constexpr int32 Green = 0xFF00FF00, BarPicture = 200; const FIntPoint P = At(T, N); const TArray<FMCRichText> Title = Wrap(N.Title, 163); int32 TitleW = 80; for (const FMCRichText& I : Title) TitleW = FMath::Max(TitleW, L.WidthOf(I)); FString Of, All; const bool bCounts = N.ProgressText.Split(TEXT("/"), &Of, &All); const int32 Room = N.ProgressText.IsEmpty() ? 0 : L.WidthOf(MCPlainText(bCounts ? All + TEXT("/") + All : N.ProgressText + N.ProgressText)) + 8, Counted = N.ProgressText.IsEmpty() ? 0 : L.WidthOf(MCPlainText(N.ProgressText)); // room for the count when it is full
	FMCRichText Says = N.Description; for (FMCTextRun& R : Says) if (!R.bHasColor) { R.bHasColor = true; R.Color = N.Type == 1 ? 0xAA00AA : 0x55FF55; } int32 Wide = 29 + TitleW + Room; const TArray<FMCRichText> Text = Fit(Says, Wide); for (const FMCRichText& I : Text) Wide = FMath::Max(Wide, L.WidthOf(I)); Wide += 8;
	const int32 BarH = Line * Title.Num() + 17, Top = P.Y + (Frame - BarH) / 2, TextH = Text.Num() * Line, BoxH = BarH + 6 + TextH; const bool bLeft = WindowX + P.X + Wide + Frame >= GuiW, bAbove = Top + BoxH >= InH; const int32 X = bLeft ? P.X - Wide + Frame + 6 : P.X;
	if (Text.Num()) L.Sprite(TEXT("advancements/title_box"), X, bAbove ? Top + BarH - BoxH : Top, Wide, BoxH); const int32 Full = FMath::FloorToInt32(N.Percent * Wide); const bool bGot = N.Percent >= 1; auto Box = [](bool b) { return FString(b ? TEXT("advancements/box_obtained") : TEXT("advancements/box_unobtained")); };
	if (bGot || Full < 2 || Full > Wide - 2) L.Sprite(Box(bGot || Full >= 2), X, Top, Wide, BarH); else { L.SpriteRegion(Box(true), BarPicture, BarH, 0, 0, X, Top, Full, BarH); L.SpriteRegion(Box(false), BarPicture, BarH, BarPicture - (Wide - Full), 0, X + Full, Top, Wide - Full, BarH); }
	L.Sprite(FrameOf(N, bGot), P.X + 3, P.Y, Frame, Frame); auto Write = [&L](const TArray<FMCRichText>& Of2, int32 Tx, int32 Ty, int32 Ink) { for (const FMCRichText& I : Of2) { L.String(I, Tx, Ty, Ink); Ty += Line; } }; Write(Title, bLeft ? X + 5 : P.X + 32, Top + Line, -1); if (Counted) L.String(MCPlainText(N.ProgressText), bLeft ? P.X - Counted : P.X + Wide - Counted - 5, Top + Line, -1); Write(Text, X + 5, bAbove ? Top - TextH + 1 : Top + BarH, Green); L.Item(N.IconItem, P.X + 8, P.Y + 5);
}
}

int32 FMCAdvancementScreen::TabAt(FIntPoint Window, int32 X, int32 Y) const { for (int32 I = 0; I < Tabs.Num(); ++I) if (SpotOf(Window, I).Has(X, Y)) return I; return -1; }
int32 FMCAdvancementScreen::HitTab(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY) { bClosed |= DoneButton(GuiW, GuiH).Hit(MouseX, MouseY); return TabAt(WindowAt(GuiW, GuiH), MouseX, MouseY); }
void FMCAdvancementScreen::Drag(double DX, double DY) { if (FMCAdvTab* T = bScrolling ? Open() : nullptr) Shift(*T, DX, DY); bScrolling = true; }
void FMCAdvancementScreen::Wheel(double ScrollX, double ScrollY) { if (FMCAdvTab* T = Open()) Shift(*T, -ScrollX * 16, ScrollY * 16); }
void FMCAdvancementScreen::Tick(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	const FMCAdvTab* T = Open(); if (!T) return; const FIntPoint M = FIntPoint(MouseX, MouseY) - WindowAt(GuiW, GuiH) - FIntPoint(InX, InY); const bool bIn = M.X > 0 && M.Y > 0 && M.X < InW && M.Y < InH; Hovered = !bIn ? -1 : T->Nodes.IndexOfByPredicate([&](const FMCAdvNode& N) { const FIntPoint D = M - At(*T, N); return (N.bDone || !N.bHidden) && D.X >= 0 && D.Y >= 0 && D.X <= Frame && D.Y <= Frame; }); Fade = Hovered >= 0 ? FMath::Min(Fade + 0.06f, 0.3f) : FMath::Max(Fade - 0.12f, 0.0f);
}

void FMCAdvancementScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	const FIntPoint W = WindowAt(GuiW, GuiH), In = W + FIntPoint(InX, InY); FMCAdvTab* T = Open(); const FMCRichText Head = MCPlainText(MCLang(TEXT("gui.advancements"))); L.String(Head, (GuiW - L.WidthOf(Head)) / 2, 12, -1); DoneButton(GuiW, GuiH).Draw(L, MouseX, MouseY, 0); const double Ox = L.OX, Oy = L.OY;
	if (!T) { L.Fill(In.X, In.Y, In.X + InW, In.Y + InH, 0xFF000000); L.Centered(MCPlainText(MCLang(TEXT("advancements.empty"))), In.X + InW / 2, In.Y + 52, -1); L.Centered(MCPlainText(MCLang(TEXT("advancements.sad_label"))), In.X + InW / 2, In.Y + InH - Line, -1); }
	else { if (!T->bCentered) { const FIntRect R = Extent(*T); T->ScrollX = InW / 2 - (R.Min.X + R.Max.X) / 2; T->ScrollY = InH / 2 - (R.Min.Y + R.Max.Y) / 2; T->bCentered = true; } L.OX = In.X; L.OY = In.Y; Tree(L, *T); L.OX = Ox; L.OY = Oy; }
	L.Texture(TEXT("textures/gui/advancements/window.png"), W.X, W.Y, 0, 0, WindowW, WindowH); const int32 Over = Tabs.Num() > 1 ? TabAt(W, MouseX, MouseY) : -1; if (Tabs.Num() > 1) for (int32 I = 0; I < Tabs.Num(); ++I) if (const FSpot S = SpotOf(W, I); S.Side) { L.Sprite(FString::Printf(TEXT("advancements/tab_%s%s"), S.Side->Names[S.Name], I == Selected ? TEXT("_selected") : TEXT("")), S.X, S.Y, S.Side->W, S.Side->H); L.Item(Tabs[I].IconItem, S.X + S.Side->IconX, S.Y + S.Side->IconY); }
	L.String(T ? T->Title : Head, W.X + 8, W.Y + 6, 0xFF404040, false); if (Over >= 0 && Over != Selected) MCGui_RequestCursor(EMCCursor::PointingHand);
	if (T) { const FIntRect R = Extent(*T); const bool bX = R.Width() > InW, bY = R.Height() > InH; if (bScrolling && (bX || bY)) MCGui_RequestCursor(bX && bY ? EMCCursor::ResizeAll : bX ? EMCCursor::ResizeEW : EMCCursor::ResizeNS); L.OX += In.X; L.OY += In.Y; L.Fill(0, 0, InW, InH, FMath::FloorToInt32(Fade * 255) << 24); if (T->Nodes.IsValidIndex(Hovered)) Card(L, *T, T->Nodes[Hovered], W.X, GuiW); L.OX = Ox; L.OY = Oy; } if (Over >= 0) MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, { Tabs[Over].Title });
}
