#include "Gui/MCSubtitles.h"

void FMCSubtitles::Play(const FMCRichText& Text, const FVector& Pos, float Range, double NowMs, bool bLooping)
{
	const FString Key = MCTextString(Text); FLine* N = Lines.FindByPredicate([&Key](const FLine& O) { return O.Key == Key; }); if (!N) { N = &Lines.AddDefaulted_GetRef(); N->Text = Text; N->Key = Key; N->Range = Range; N->bLoops = bLooping; } N->From.RemoveAll([&Pos](const FHeard& H) { return H.At == Pos; }); N->From.Add({ Pos, NowMs });
}
void FMCSubtitles::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, const FVector& Listener, const FVector& Forward, const FVector& Up) // the newest at the top, fading for three seconds
{
	constexpr double Stays = 3000, Bright = 255, Pale = 75; constexpr int32 RowH = 10, LineH = 9, Plate = 0xCC000000; struct FRow { const FLine* N; const FHeard* H; }; TArray<FRow> Rows; int32 Wide = 0;
	for (FLine& N : Lines)
	{
		N.From.RemoveAll([&](const FHeard& H) { return NowMs - H.Ms > Stays; }); const FHeard* Best = nullptr; double Far = 0; for (const FHeard& H : N.From) { const double D = FVector::Dist(H.At, Listener); if (FMath::IsFinite(N.Range) && D >= N.Range) continue; if (!Best || H.Ms > Best->Ms || (H.Ms == Best->Ms && D > Far)) { Best = &H; Far = D; } } if (Best) { Rows.Add({ &N, Best }); Wide = FMath::Max(Wide, L.WidthOf(N.Text)); }
	}
	if (!Rows.Num()) return; const FMCRichText ToLeft = MCPlainText(TEXT("<")), ToRight = MCPlainText(TEXT(">")); Wide += L.WidthOf(ToLeft) + L.WidthOf(ToRight) + 2 * L.WidthOf(MCPlainText(TEXT(" "))); const FVector Right = FVector::CrossProduct(Forward, Up); const int32 Half = Wide / 2, Mid = GuiW - Half - 2;
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const FRow& R = Rows[I]; const int32 Y = GuiH - 35 - I * RowH - LineH / 2; const double Rest = R.N->bLoops ? 500 : 0, Share = FMath::Clamp((NowMs - R.H->Ms - Rest) / (Stays - Rest), 0.0, 1.0); const int32 V = (int32)FMath::Lerp(Bright, Pale, Share), Ink = (int32)(0xFF000000 | V << 16 | V << 8 | V); const FVector Way = (R.H->At - Listener).GetSafeNormal(); const double Side = Right | Way;
		L.Fill(Mid - Half - 1, Y - 1, Mid + Half + 1, Y + LineH, Plate); if ((Forward | Way) <= 0.5) { if (Side > 0) L.String(ToRight, Mid + Half - L.WidthOf(ToRight), Y, Ink); else if (Side < 0) L.String(ToLeft, Mid - Half, Y, Ink); } L.String(R.N->Text, Mid - L.WidthOf(R.N->Text) / 2, Y, Ink);
	}
}
