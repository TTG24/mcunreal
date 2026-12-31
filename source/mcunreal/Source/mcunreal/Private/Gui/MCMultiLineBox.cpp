#include "Gui/MCMultiLineBox.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCIme.h"
#include "Gui/MCTextEdit.h"
#include "Gui/MCTooltip.h"
#include "Net/MCServerPacks.h"

namespace { constexpr int32 LineH = 9, Pad = 4, BarW = 6; bool IsGap(TCHAR C) { return C == TEXT(' ') || (C >= 9 && C <= 13); } }

TArray<FMCMultiLineBox::FLine> FMCMultiLineBox::Split(const FString& S) const // breaks at the last space that fits, or in the middle of a word that is too long
{
	TArray<FLine> Out; const float Room = FMath::Max(W - 2 * Pad, 1); int32 At = 0; while (At < S.Len())
	{
		float Used = 0; int32 I = At, Space = -1; while (I < S.Len() && S[I] != TEXT('\n')) { const int32 Next = MCTextEdit::Step(S, I, 1); if (S[I] == TEXT(' ')) Space = I; const float Letter = MCGui_Width(MCPlainText(S.Mid(I, Next - I))); if (Used > 0 && Used + Letter > Room) break; Used += Letter; I = Next; }
		const bool bFull = I < S.Len() && S[I] != TEXT('\n'); const int32 End = bFull && Space >= 0 ? Space : I; Out.Add({ At, End }); At = End + (End < S.Len() && (!bFull || Space >= 0) ? 1 : 0);
	}
	if (S.IsEmpty() || S[S.Len() - 1] == TEXT('\n')) Out.Add({ S.Len(), S.Len() }); return Out;
}
int32 FMCMultiLineBox::LineOf(int32 Pos) const { const int32 I = Lines.IndexOfByPredicate([Pos](const FLine& L) { return Pos >= L.Begin && Pos <= L.End; }); return I >= 0 ? I : Lines.Num() - 1; }
int32 FMCMultiLineBox::Overflow() const { return LineH * Lines.Num() + 2 * Pad - H; }
int32 FMCMultiLineBox::Thumb() const { return FMath::Clamp(H * H / (Overflow() + H), 32, FMath::Max(H - 8, 32)); }
void FMCMultiLineBox::Go(int32 Pos)
{
	Cursor = FMath::Clamp(Pos, 0, Value.Len()); if (!bSelecting) SelectCursor = Cursor; const int32 I = LineOf(Cursor), Last = Lines.Num() - 1; double S = ScrollAmount; if (Cursor <= Lines[FMath::Clamp((int32)(S / LineH), 0, Last)].Begin) S = I * LineH; else if (Cursor > Lines[FMath::Clamp((int32)((S + H) / LineH) - 1, 0, Last)].End) S = (I + 1) * LineH + 2 * Pad - H; ScrollAmount = FMath::Clamp(S, 0.0, (double)FMath::Max(Overflow(), 0)); // and scrolls there
}
bool FMCMultiLineBox::Take(const FString& New, int32 To, bool bAnyway) { TArray<FLine> L = Split(New); if (!bAnyway && L.Num() > LineLimit && !New.IsEmpty() && !(L.Num() == LineLimit + 1 && New.EndsWith(TEXT("\n")))) return false; Value = New; Lines = MoveTemp(L); SplitWidth = W - 2 * Pad; const TGuardValue<bool> Free(bSelecting, false); Go(To); return true; }
void FMCMultiLineBox::SetValue(const FString& V, bool bAllowOverflow) { const FString New = MCTextEdit::Cut(V, MaxLength); Take(New, New.Len(), bAllowOverflow); }
void FMCMultiLineBox::InsertText(const FString& Input) { const FLine M = Marked(); if (Input.IsEmpty() && M.Begin == M.End) return; FString New = MCTextEdit::Clean(Input, true); if (MaxLength != MAX_int32) New = MCTextEdit::Cut(New, MaxLength - Value.Len() + M.End - M.Begin); Take(Value.Left(M.Begin) + New + Value.Mid(M.End), M.Begin + New.Len(), false); }
void FMCMultiLineBox::Char(TCHAR C) { if (bFocused && !MCPacks_OverlayUp() && MCTextEdit::Allowed(C)) InsertText(FString().AppendChar(C)); }
void FMCMultiLineBox::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	using namespace MCTextEdit; if (!Lines.Num()) Lines = Split(Value); bSelecting = bShift; const FLine M = Marked(), &Here = Lines[LineOf(Cursor)]; auto Next = [&](bool bBack) { return bCtrl ? Word(Value, Cursor, bBack, IsGap) : Step(Value, Cursor, bBack ? -1 : 1); }; auto Erase = [&](int32 To) { if (M.Begin == M.End) SelectCursor = To; InsertText(FString()); };
	auto Row = [&](int32 By) { if (bCtrl) return; const FLine& L = Lines[FMath::Clamp(LineOf(Cursor) + By, 0, Lines.Num() - 1)]; Go(Fit(Value, L.Begin, L.End, Wide(Here.Begin, Cursor) + 2, [this](const FString& S) { return Width ? Width(S) : 0; })); }; // to the letter above or below
	if (bCtrl && !bShift && !FMCBoxInput::Alt()) switch (Vk) { case KeyA: Cursor = Value.Len(); SelectCursor = 0; return; case KeyC: Clipboard = Value.Mid(M.Begin, M.End - M.Begin); return; case KeyV: InsertText(Clipboard); return; case KeyX: Clipboard = Value.Mid(M.Begin, M.End - M.Begin); InsertText(FString()); return; default: break; }
	switch (Vk) { case Backspace: Erase(Next(true)); break; case Delete: Erase(Next(false)); break; case Return: case PadReturn: InsertText(TEXT("\n")); break; case Home: Go(bCtrl ? 0 : Here.Begin); break; case End: Go(bCtrl ? Value.Len() : Here.End); break; case PageUp: Go(0); break; case PageDown: Go(Value.Len()); break; case Right: Go(Next(false)); break; case Left: Go(Next(true)); break; case Down: Row(1); break; case Up: Row(-1); break; default: break; }
}
void FMCMultiLineBox::Aim(double MouseX, double MouseY) { if (!Lines.Num()) Lines = Split(Value); const FLine& L = Lines[FMath::Clamp(FMath::FloorToInt32((MouseY - Y - Pad + ScrollAmount) / LineH), 0, Lines.Num() - 1)]; Go(MCTextEdit::Fit(Value, L.Begin, L.End, FMath::FloorToInt32(MouseX - X - Pad), [this](const FString& S) { return Width ? Width(S) : 0; })); }
void FMCMultiLineBox::Click(double MouseX, double MouseY, bool bShift, bool bDouble)
{
	bOnBar = Overflow() > 0 && MouseX >= X + W && MouseX <= X + W + BarW && MouseY >= Y && MouseY < Y + H; if (FMCBoxInput::Press(this) || bDouble) { int32 A = Cursor; while (A > 0 && IsGap(Value[A - 1])) --A; while (A > 0 && !IsGap(Value[A - 1])) --A; int32 B = A; while (B < Value.Len() && !IsGap(Value[B])) ++B; bSelecting = false; Go(A); bSelecting = true; Go(B); return; } bSelecting = bShift || FMCBoxInput::Shift(); Aim(MouseX, MouseY); // twice marks a word
}
void FMCMultiLineBox::Drag(double MouseX, double MouseY) { bSelecting = true; Aim(MouseX, MouseY); bSelecting = FMCBoxInput::Shift(); }
void FMCMultiLineBox::Draw(FMCGuiList& L, double NowMs)
{
	if (W - 2 * Pad != SplitWidth) { Lines = Split(Value); SplitWidth = W - 2 * Pad; } if (double Mx, My; FMCBoxInput::Dragged(this, L, Mx, My) && bFocused && !bOnBar) Drag(Mx, My); const int32 More = Overflow(), Top = (int32)(L.OY + Y * L.Scale); if (More > 0 && (!L.bClip || (Top + H > L.Edge.Y0 && Top < L.Edge.Y1))) FMCBoxInput::Bar(&Lines, ScrollAmount, (int32)(L.OX + (X + W) * L.Scale), Top, H, More, Thumb());
	if (bBackground) L.Sprite(bFocused ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), X, Y, W, H); L.Clip(X + 1, Y + 1, X + W - 1, Y + H - 1); constexpr int32 White = -1, Blue = 0xFF0000FF, Grey = 0xFFA0A0A0; const int32 Left = X + Pad, First = Y + Pad - (int32)ScrollAmount, On = LineOf(Cursor); const FLine M = Marked(); auto RowY = [&](int32 I) { return First + I * LineH; }; auto Seen = [&](int32 Ty) { return Ty + LineH >= Y && Ty <= Y + H; };
	for (int32 I = 0; I < Lines.Num(); ++I) if (Seen(RowY(I))) L.String(MCPlainText(Value.Mid(Lines[I].Begin, Lines[I].End - Lines[I].Begin)), Left, RowY(I), TextColor, bShadow).bLogical = true;
	if (const int32 Cx = Left + Wide(Lines[On].Begin, Cursor), Cy = RowY(On); bFocused && Seen(Cy)) { MCIme_At(L, Cx, Cy); if (MCTextEdit::Blink(NowMs - FocusedMs)) { if (Cursor < Value.Len()) L.Fill(Cx, Cy - 1, Cx + 1, Cy + 10, CursorColor); else L.String(MCPlainText(TEXT("_")), Cx, Cy, CursorColor, bShadow); } }
	if (M.Begin != M.End) for (int32 I = 0; I < Lines.Num(); ++I) if (const FLine& R = Lines[I]; M.Begin <= R.End && M.End >= R.Begin && Seen(RowY(I))) { const int32 A = Left + Wide(R.Begin, FMath::Max(M.Begin, R.Begin)), B = M.End > R.End ? Left + W - Pad : Left + Wide(R.Begin, M.End); for (const int32 C : { White, Blue }) L.Fill(A, RowY(I), B, RowY(I) + LineH, C); }
	L.Unclip(); auto Over = [&](int32 X0, int32 X1) { return GMCHud.MouseX >= X0 && GMCHud.MouseX < X1 && GMCHud.MouseY >= Y && GMCHud.MouseY < Y + H; }; if (!GMCursorHidden && Over(X, X + W)) MCGui_RequestCursor(EMCCursor::IBeam); if (!bOnBar || !FMCBoxInput::Held()) bOnBar = false;
	if (More > 0) { const int32 T = Thumb(); L.Sprite(TEXT("widget/scroller_background"), X + W, Y, BarW, H); L.Sprite(TEXT("widget/scroller"), X + W, Y + FMath::Max(0, (int32)(ScrollAmount * (H - T) / More)), BarW, T); if (Over(X + W, X + W + BarW + 1)) MCGui_RequestCursor(bOnBar ? EMCCursor::ResizeNS : EMCCursor::PointingHand); }
	if (bBackground && MaxLength != MAX_int32) { const FMCRichText N = MCPlainText(MCLang(TEXT("gui.multiLineEditBox.character_limit")).Replace(TEXT("%s/%s"), *FString::Printf(TEXT("%d/%d"), Value.Len(), MaxLength))); L.String(N, X + W - L.WidthOf(N), Y + H + Pad, Grey); }
}
