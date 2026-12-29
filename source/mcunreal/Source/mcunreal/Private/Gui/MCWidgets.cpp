#include "Gui/MCWidgets.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "Sound/MCSoundManager.h"

FMCPressSound::~FMCPressSound() { Now = Outer; if (bHit && !bDone) MCSoundManager::PlayUi(); }
void MCUi_Click() { if (FMCPressSound::Now) FMCPressSound::Now->bDone = true; MCSoundManager::PlayUi(); }
void MCUi_SliderRelease(FMCSlider& S) { if (S.bDragging) MCSoundManager::PlayUi(); S.Release(); }

void MCScrollingLabel(FMCGuiList& L, const FMCRichText& T, int32 CenterX, int32 Left, int32 Right, int32 Top, int32 Bottom, double NowMs) // too long words go slowly from one end to the other and back
{
	const int32 Wide = L.WidthOf(T), Over = Wide - (Right - Left), Y = (Top + Bottom - 9) / 2 + 1; if (Over <= 0) { L.Centered(T, FMath::Clamp(CenterX, Left + Wide / 2, Right - Wide / 2), Y, -1); return; } const double Turn = NowMs / 1000 / FMath::Max(Over / 2.0, 3.0), At = 0.5 + 0.5 * FMath::Sin(UE_DOUBLE_HALF_PI * FMath::Cos(UE_DOUBLE_TWO_PI * Turn)); L.Clip(Left, Top, Right, Bottom); L.String(T, Left - (int32)(At * Over), Y, -1); L.Unclip();
}
void FMCButton::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	if (!bVisible) return; const bool bOn = bKeyboard ? bFocused : Mx >= X && My >= Y && Mx < X + W && My < Y + H; L.Sprite(MCButtonSprite(bActive, bOn), X, Y, W, H, MCFadeWhite(Alpha)); FMCRichText T = MCWidgetLabel(Text, bActive); if (Alpha < 1) for (FMCTextRun& R : T) { const int32 C = R.bHasColor ? R.Color : 0xFFFFFF; R.Color = 0; R.bHasColor = true; for (const int32 S : { 16, 8, 0 }) R.Color |= (int32)((C >> S & 255) * Alpha) << S; } MCScrollingLabelOverContents(L, T, X, Y, W, H, 2, NowMs); if (bOn) MCGui_RequestCursor(bActive ? EMCCursor::PointingHand : EMCCursor::NotAllowed);
}
void MCWidgetTooltip(FMCGuiList& L, const FMCButton& B, double Mx, double My, double NowMs, int32 GuiW, int32 GuiH)
{
	static TMap<int32, double> Since; const bool bHas = B.TooltipText.Num() || B.TooltipKey.Len(), bOn = B.bKeyboard ? B.bFocused : Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H; if (!bHas || !bOn) { Since.Remove(B.Id); return; } if (NowMs - Since.FindOrAdd(B.Id, NowMs) < B.TooltipDelayMs) return;
	TArray<FMCRichText> Lines; MCGui_Split(B.TooltipText.Num() ? B.TooltipText : MCPlainText(MCLang(*B.TooltipKey)), 170, Lines); const FIntPoint M((int32)Mx, (int32)My); MCTooltip_For(L, GuiW, GuiH, { B.X, B.Y, B.W, B.H }, B.bKeyboard ? nullptr : &M, Lines);
}

void FMCSlider::SetValue(double V) { Value = FMath::Clamp(V, 0.0, 1.0); }
void FMCSlider::SetFocused(bool bNew, bool bMouseOrTab) { bFocused = bNew; bCanChangeValue = bNew && (bCanChangeValue || bMouseOrTab); }
void FMCSlider::Drag(double Mx) { SetValue((Mx - X - 4) / (W - 8.0)); }
void FMCSlider::Click(double Mx) { bDragging = bActive; Drag(Mx); }
void FMCSlider::Release() { bDragging = false; }
bool FMCSlider::KeyPress(bool bSelection, bool bLeft, bool bRight) { if (bSelection) { bCanChangeValue = !bCanChangeValue; return true; } if (!bCanChangeValue || !(bLeft || bRight)) return false; SetValue(Value + (bLeft ? -1 : 1) / (W - 8.0)); return true; }
void FMCSlider::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	if (!bVisible) return; const bool bOver = !bKeyboard && Mx >= X && My >= Y && Mx < X + W && My < Y + H, bChosen = bActive && bKeyboard && bFocused; L.Sprite(bChosen && !bCanChangeValue ? TEXT("widget/slider_highlighted") : TEXT("widget/slider"), X, Y, W, H); L.Sprite(bActive && (bOver || (bKeyboard && bCanChangeValue)) ? TEXT("widget/slider_handle_highlighted") : TEXT("widget/slider_handle"), X + (int32)(Value * (W - 8)), Y, 8, H); MCScrollingLabelOverContents(L, MCWidgetLabel(Text, bActive), X, Y, W, H, 2, NowMs); if (bOver) MCGui_RequestCursor(!bActive ? EMCCursor::NotAllowed : bDragging ? EMCCursor::ResizeEW : EMCCursor::PointingHand);
}

static FMCRichText Shorten(const FMCRichText& T, const FMCGuiList& L, int32 Wide) // ends with "..." when it does not fit
{
	const FMCRichText Dots = MCPlainText(TEXT("...")); Wide -= L.WidthOf(Dots); FMCRichText Out; for (const FMCTextRun& R : T) { int32 Low = 0, High = R.Text.Len(); auto Cut = [&R](int32 N) { FMCTextRun P = R; P.Text = R.Text.Left(N); return P; }; while (Low < High) { const int32 M = (Low + High + 1) / 2; if (L.WidthOf({ Cut(M) }) <= Wide) Low = M; else High = M - 1; } Out.Add(Cut(Low)); Wide -= L.WidthOf({ Out.Last() }); if (Low < R.Text.Len()) break; } Out.Append(Dots); return Out;
}
void FMCTextLine::Draw(FMCGuiList& L, double NowMs) const { const int32 Most = MaxWidth > 0 ? MaxWidth : W, Ty = Y + (H - 9) / 2; if (bCentered) L.Centered(Text, X + W / 2, Ty, -1); else if (L.WidthOf(Text) <= Most) L.String(Text, X, Ty, -1); else if (bScrolling) MCScrollingLabelOverContents(L, Text, X, Y, W, H, 2, NowMs); else L.String(Shorten(Text, L, Most), X, Ty, -1); }
