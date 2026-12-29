// MCRealmsUi.cpp, see MCRealmsUi.h.
#include "Gui/MCRealmsUi.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "Sound/MCSoundManager.h"

static FRlmScreenPtr GRlmScreen; static bool GRlmKeys = false; static int32 GRlmW = 427, GRlmH = 240;
bool Rlm_Keyboard() { return GRlmKeys; } void Rlm_SetKeyboard(bool b) { GRlmKeys = b; } void Rlm_Size(int32& W, int32& H) { GRlmW = W; GRlmH = H; }
FRlmScreenPtr Rlm_Screen() { return GRlmScreen; }
bool FRlmScreen::Rlm_IsCurrent(const TWeakPtr<FRlmNode>& S) { const TSharedPtr<FRlmNode> P = S.Pin(); return P && P == GRlmScreen; }
void Rlm_SetScreen(FRlmScreenPtr S) // Gui.setScreen :260
{
	const FRlmScreenPtr Old = GRlmScreen; if (Old) { if (Old->CapturesInput()) Old->ClearFocus(); Old->Removed(); } else GRlmKeys = MCNarrate_LastWasKeyboard(); GRlmScreen = S; if (S) { S->Added(); S->Open(GRlmW, GRlmH); }
}
void Rlm_Click() { MCSoundManager::PlayUi(); }
void Rlm_Copy(const FString& S) { FPlatformApplicationMisc::ClipboardCopy(*S); }
void Rlm_OpenUri(const FString& Url) { if (Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) || Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase)) FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); }

// ---- texts ----
FMCRichText Rlm_Clip(const FMCRichText& T, int32 MaxWidth) { return Rlm_Add(MCGui_Head(T, MaxWidth - MCGui_Width(Rlm_Lit(TEXT("...")))), Rlm_Lit(TEXT("..."))); }
FString Rlm_Dots(double Now) { static const TCHAR* const F[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; return F[(int64)Now / 300 % 4]; }
FRlmLines FRlmLines::Make(const FMCRichText& T, int32 MaxWidth, int32 MaxLines)
{
	FRlmLines R; TArray<FMCRichText> All; MCGui_Split(T, MaxWidth, All); if (All.Num() == 1 && !All[0].Num() && !MCTextString(T).Len()) return R; const int32 N = FMath::Min(All.Num(), MaxLines); // an empty text has no lines
	for (int32 i = 0; i < N; ++i) { if (i == N - 1 && N == MaxLines && N != All.Num()) R.Lines.Add(Rlm_Clip(All[i], MCGui_Width(All[i]))); else R.Lines.Add(All[i]); R.Width = FMath::Max(R.Width, MCGui_Width(R.Lines.Last())); } R.Width = FMath::Min(R.Width, MaxWidth); return R;
}
int32 FRlmLines::Draw(FMCGuiList& L, bool bCenter, int32 X, int32 Y, int32 LineHeight, int32 Color) const { for (const FMCRichText& T : Lines) { L.String(T, bCenter ? X - MCGui_Width(T) / 2 : X, Y, Color); Y += LineHeight; } return Y; }

// ---- FRlmG ----
bool FRlmG::Over(int32 X, int32 Y, int32 W, int32 H) const { return !bNoMouse && !GRlmKeys && Mx >= X && My >= Y && Mx < X + W && My < Y + H && (!L.bClip || (Mx >= L.CX0 && Mx < L.CX1 && My >= L.CY0 && My < L.CY1)); }
void FRlmG::Tip(const TArray<FMCRichText>& Lines, ETip At, const FRlmRect& Rect, bool bReplace) { if (!Lines.Num() || (bTip && !bReplace)) return; bTip = true; TipLines = Lines; TipAt = At; TipRect = Rect; TipX = Mx; TipY = My; }
void FRlmG::Finish() // GuiGraphicsExtractor.tooltip :1234
{
	if (!bTip) return; if (TipAt == ETip::Cursor) { MCTooltip_Draw(L, GuiW, GuiH, TipX, TipY, TipLines); return; } int32 TW = 0; for (const FMCRichText& T : TipLines) TW = FMath::Max(TW, MCGui_Width(T)); const int32 TH = TipLines.Num() * 10 - 2; int32 Px = 0, Py = 0; const FMCWidgetRect R{ TipRect.X, TipRect.Y, TipRect.W, TipRect.H };
	if (TipAt == ETip::Widget) MCTooltip_PositionBelowOrAbove(R, GuiW, GuiH, TW, TH, Px, Py); else MCTooltip_PositionMenu(R, GuiW, GuiH, TipX, TipY, TW, TH, Px, Py); L.Sprite(TEXT("tooltip/background"), Px - 12, Py - 12, TW + 24, TH + 24); L.Sprite(TEXT("tooltip/frame"), Px - 12, Py - 12, TW + 24, TH + 24); for (const FMCRichText& T : TipLines) { L.String(T, Px, Py, -1); Py += 10; }
}
void FRlmG::Outline(int32 X, int32 Y, int32 W, int32 H, int32 C) { L.Fill(X, Y, X + W, Y + 1, C); L.Fill(X, Y + H - 1, X + W, Y + H, C); L.Fill(X, Y + 1, X + 1, Y + H - 1, C); L.Fill(X + W - 1, Y + 1, X + W, Y + H - 1, C); }

// ---- focus: ScreenRectangle, CEH ----
FRlmRect FRlmRect::Border(ERlmDir D) const { switch (D) { case ERlmDir::Up: return { X, Y - 1, W, 1 }; case ERlmDir::Down: return { X, Y + H, W, 1 }; case ERlmDir::Left: return { X - 1, Y, 1, H }; default: return { X + W, Y, 1, H }; } }
static bool Rlm_Positive(ERlmDir D) { return D == ERlmDir::Down || D == ERlmDir::Right; } static bool Rlm_Vertical(ERlmDir D) { return D == ERlmDir::Down || D == ERlmDir::Up; } static ERlmDir Rlm_Opposite(ERlmDir D) { return D == ERlmDir::Up ? ERlmDir::Down : D == ERlmDir::Down ? ERlmDir::Up : D == ERlmDir::Left ? ERlmDir::Right : ERlmDir::Left; } static bool Rlm_After(ERlmDir D, int32 A, int32 B) { return Rlm_Positive(D) ? A > B : B > A; }
void Rlm_ApplyFocus(const FRlmPath& P, bool b) { for (int32 i = 0; i + 1 < P.Num(); ++i) P[i]->SetFocusedKid(b ? P[i + 1] : nullptr); if (P.Num()) P.Last()->SetFocused(b); }
FRlmPtr FRlmNode::KidAt(double Px, double Py) { for (const FRlmPtr& K : Kids()) if (K->MouseOver(Px, Py)) return K; return nullptr; }
void FRlmNode::SetFocusedKid(FRlmPtr N) { if (Focused == N) return; const FRlmPtr Old = Focused; if (Old) Old->SetFocused(false); if (N) N->SetFocused(true); Focused = N; }
bool FRlmNode::C_Clicked(const FRlmMouse& M, bool bDouble) { const FRlmPtr K = KidAt(M.X, M.Y); if (!K) return false; const FRlmPtr Me = AsShared(); const bool b = K->MouseClicked(M, bDouble); if (b && K->TakesFocus()) { SetFocusedKid(K); if (M.Button == 0) bDragging = true; } return b; }
bool FRlmNode::C_Released(const FRlmMouse& M) { if (M.Button || !bDragging) return false; bDragging = false; const FRlmPtr F = Focused; return F && F->MouseReleased(M); }
bool FRlmNode::C_Dragged(const FRlmMouse& M, double DX, double DY) { const FRlmPtr F = Focused; return F && bDragging && M.Button == 0 && F->MouseDragged(M, DX, DY); }
bool FRlmNode::C_Scrolled(double Px, double Py, double A) { const FRlmPtr K = KidAt(Px, Py); return K && K->MouseScrolled(Px, Py, A); }
FRlmPath FRlmNode::C_Next(const FRlmNav& N)
{
	if (Focused) { const FRlmPath P = Focused->NextFocus(N); if (P.Num()) return With(P); } if (N.Kind == FRlmNav::EKind::Arrow) return C_Arrow(N); if (N.Kind != FRlmNav::EKind::Tab) return {};
	TArray<FRlmPtr> S = Kids(); S.StableSort([](const FRlmPtr& A, const FRlmPtr& B) { return A->TabGroup < B->TabGroup; }); const int32 At = Focused ? S.IndexOfByKey(Focused) : INDEX_NONE; int32 i = At != INDEX_NONE ? At + (N.bForward ? 1 : 0) : N.bForward ? 0 : S.Num();
	while (N.bForward ? i < S.Num() : i > 0) { const FRlmPath P = S[N.bForward ? i++ : --i]->NextFocus(N); if (P.Num()) return With(P); } return {};
}
FRlmPath FRlmNode::C_Arrow(const FRlmNav& N)
{
	if (!Focused) return With(C_InDirection(N.bPrev ? N.Prev : Border(Rlm_Opposite(N.Dir)), nullptr, N)); const FRlmRect R = Focused->Border(N.Dir); FRlmNav M = N; M.bPrev = true; M.Prev = R; return With(C_InDirection(R, Focused, M));
}
FRlmPath FRlmNode::C_InDirection(const FRlmRect& F, const FRlmPtr& Ex, const FRlmNav& N)
{
	const ERlmDir D = N.Dir, O = Rlm_Opposite(D); const bool bV = Rlm_Vertical(D); const ERlmDir Lo = bV ? ERlmDir::Left : ERlmDir::Up, Hi = bV ? ERlmDir::Right : ERlmDir::Down; const int32 First = F.Bound(O); TArray<FRlmPtr> Can;
	for (const FRlmPtr& K : Kids()) if (K != Ex) { const FRlmRect R = K->Rect(); if (FMath::Max(R.Bound(Lo), F.Bound(Lo)) > FMath::Min(R.Bound(Hi), F.Bound(Hi))) continue; const int32 B = R.Bound(O); if (Rlm_After(D, B, First) || (B == First && Rlm_After(D, R.Bound(D), F.Bound(D)))) Can.Add(K); }
	Can.StableSort([&](const FRlmPtr& A, const FRlmPtr& B) { const FRlmRect X1 = A->Rect(), X2 = B->Rect(); const int32 P = X1.Bound(O), Q = X2.Bound(O); return P != Q ? (Rlm_Positive(D) ? P < Q : P > Q) : X1.Bound(Lo) < X2.Bound(Lo); }); for (const FRlmPtr& K : Can) { const FRlmPath P = K->NextFocus(N); if (P.Num()) return P; }
	// nextFocusPathVaguelyInDirection
	const auto Mid = [&](const FRlmRect& R) { return (R.Bound(Lo) + R.Bound(Hi)) / 2; }; TArray<TPair<FRlmPtr, int64>> Far; for (const FRlmPtr& K : Kids()) if (K != Ex) { const FRlmRect R = K->Rect(); if (Rlm_After(D, R.Bound(O), F.Bound(D))) { const int64 A = R.Bound(O) - F.Bound(D), B = Mid(R) - Mid(F); Far.Emplace(K, A * A + B * B); } }
	Far.StableSort([](const TPair<FRlmPtr, int64>& A, const TPair<FRlmPtr, int64>& B) { return A.Value < B.Value; }); for (const TPair<FRlmPtr, int64>& K : Far) { const FRlmPath P = K.Key->NextFocus(N); if (P.Num()) return P; } return {};
}

// ---- layouts ----
static int32 Rlm_Lerp(float A, float Lo, float Hi) { return (int32)(Lo + A * (Hi - Lo)); }
void FRlmLayout::FChild::PutX(int32 At, int32 Space) { Node->SetX(At + Rlm_Lerp(C.XA, (float)C.L, (float)(Space - Node->GetW() - C.R))); }
void FRlmLayout::FChild::PutY(int32 At, int32 Space) { const float Lo = (float)C.T, Hi = (float)(Space - Node->GetH() - C.B); Node->SetY(At + FMath::FloorToInt(Lo + C.YA * (Hi - Lo) + 0.5f)); }
void FRlmLayout::SetX(int32 V) { for (FChild& C : Childs) C.Node->SetX(C.Node->GetX() + V - GetX()); X = V; } void FRlmLayout::SetY(int32 V) { for (FChild& C : Childs) C.Node->SetY(C.Node->GetY() + V - GetY()); Y = V; }
void FRlmLayout::Arrange() { for (FChild& C : Childs) C.Node->Arrange(); } void FRlmLayout::VisitWidgets(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) { for (FChild& C : Childs) C.Node->VisitWidgets(F); }
struct FRlmDivisor { int32 Den, Quot, Mod, Rem = 0; FRlmDivisor(int32 N, int32 D) : Den(D), Quot(D > 0 ? N / D : 0), Mod(D > 0 ? N % D : 0) {} int32 Next() { int32 V = Quot; Rem += Mod; if (Rem >= Den) { Rem -= Den; ++V; } return V; } }; // util/Divisor.java
void FRlmGrid::Arrange()
{
	FRlmLayout::Arrange(); int32 MR = 0, MC = 0; for (const FChild& C : Childs) { MR = FMath::Max(MR, C.Row + C.Rows - 1); MC = FMath::Max(MC, C.Col + C.Cols - 1); } TArray<int32> CW, RH, CX, RY; CW.SetNumZeroed(MC + 1); RH.SetNumZeroed(MR + 1); CX.SetNumZeroed(MC + 1); RY.SetNumZeroed(MR + 1);
	for (const FChild& C : Childs) { FRlmDivisor A(C.FullH() - (C.Rows - 1) * RowGap, C.Rows), B(C.FullW() - (C.Cols - 1) * ColGap, C.Cols); for (int32 i = C.Row; i < C.Row + C.Rows; ++i) RH[i] = FMath::Max(RH[i], A.Next()); for (int32 i = C.Col; i < C.Col + C.Cols; ++i) CW[i] = FMath::Max(CW[i], B.Next()); }
	for (int32 i = 1; i <= MC; ++i) CX[i] = CX[i - 1] + CW[i - 1] + ColGap; for (int32 i = 1; i <= MR; ++i) RY[i] = RY[i - 1] + RH[i - 1] + RowGap;
	for (FChild& C : Childs) { int32 AW = ColGap * (C.Cols - 1), AH = RowGap * (C.Rows - 1); for (int32 i = C.Col; i < C.Col + C.Cols; ++i) AW += CW[i]; C.PutX(X + CX[C.Col], AW); for (int32 i = C.Row; i < C.Row + C.Rows; ++i) AH += RH[i]; C.PutY(Y + RY[C.Row], AH); } W = CX[MC] + CW[MC]; H = RY[MR] + RH[MR];
}
void FRlmFrame::Arrange() { FRlmLayout::Arrange(); int32 RW = MinW, RH = MinH; for (const FChild& C : Childs) { RW = FMath::Max(RW, C.FullW()); RH = FMath::Max(RH, C.FullH()); } for (FChild& C : Childs) { C.PutX(X, RW); C.PutY(Y, RH); } W = RW; H = RH; }
void FRlmFrame::AlignIn(FRlmNode& N, const FRlmRect& R, float AX, float AY) { N.SetX(R.X + Rlm_Lerp(AX, 0, (float)(R.W - N.GetW()))); N.SetY(R.Y + Rlm_Lerp(AY, 0, (float)(R.H - N.GetH()))); }
void FRlmEqual::Arrange() { FRlmLayout::Arrange(); if (!Childs.Num()) return; int32 Sum = 0, MaxH = H; for (const FChild& C : Childs) { Sum += C.FullW(); MaxH = FMath::Max(MaxH, C.FullH()); } int32 At = X; FRlmDivisor D(W - Sum, Childs.Num() - 1); for (int32 i = 0; i < Childs.Num(); ++i) { if (i) At += D.Next(); Childs[i].PutX(At, Childs[i].FullW()); At += Childs[i].FullW(); Childs[i].PutY(Y, MaxH); } H = MaxH; }
int32 FRlmFrameLayout::GetW() const { return Screen->W; } int32 FRlmFrameLayout::GetH() const { return Screen->H; } int32 FRlmFrameLayout::ContentH() const { return Screen->H - HeaderH - FooterH; }
void FRlmFrameLayout::Arrange() { Header->MinW = Footer->MinW = Contents->MinW = Screen->W; Header->MinH = HeaderH; Header->SetPos(0, 0); Header->Arrange(); Footer->MinH = FooterH; Footer->Arrange(); Footer->SetY(Screen->H - FooterH); Contents->Arrange(); Contents->SetPos(0, FMath::Min(HeaderH + MarginTop, Screen->H - FooterH - Contents->GetH())); }
void FRlmFrameLayout::TitleHeader(const FMCRichText& T) { Header->Add(MakeShared<FRlmString>(T)); }

// ---- AbstractWidget ----
void FRlmWidget::Render(FRlmG& G) // :58
{
	if (!bVisible) return; bHovered = G.Over(GetX(), GetY(), GetW(), GetH()); DrawWidget(G); if (!Tooltip.Num()) { bTipShown = false; return; }
	const bool bFoc = IsFocused(), bShow = bHovered || (bFoc && GRlmKeys); if (bShow != bTipShown) { if (bShow) TipStart = G.Now; bTipShown = bShow; } if (!bShow || G.Now - TipStart < TipDelayMs) return; // WidgetTooltipHolder
	TArray<FMCRichText> Lines; MCGui_Split(Tooltip, 170, Lines); G.Tip(Lines, !bHovered && bFoc && GRlmKeys ? FRlmG::ETip::Widget : FRlmG::ETip::Menu, Rect(), bFoc);
}
bool FRlmWidget::MouseClicked(const FRlmMouse& M, bool bDouble) { if (!IsActive() || M.Button || !MouseOver(M.X, M.Y)) return false; DownSound(); OnClick(M, bDouble); return true; }
void FRlmWidget::Narrate(const FMCNarrationOutput& O) { if (Msg.Num()) O.Add(EMCNarrated::Title, MCTextString(Msg)); if (Tooltip.Num()) O.Add(EMCNarrated::Hint, MCTextString(Tooltip)); }

void FRlmButton::DefaultSprite(FRlmG& G) const { G.L.Sprite(MCButtonSprite(bActive, Highlighted()), GetX(), GetY(), GetW(), GetH()); }
void FRlmButton::Contents(FRlmG& G) { DefaultSprite(G); MCScrollingLabelOverContents(G.L, Label(), GetX(), GetY(), GetW(), GetH(), 2, G.Now); }
bool FRlmButton::KeyPressed(const FRlmKey& K) { if (!IsActive() || !K.Selection()) return false; DownSound(); OnPress(K.bShift); return true; }
void FRlmButton::Narrate(const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, Narration.IsEmpty() ? MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(Msg) }) : Narration); if (bActive) O.Add(EMCNarrated::Usage, MCLang(IsFocused() ? TEXT("narration.button.usage.focused") : TEXT("narration.button.usage.hovered"))); if (Tooltip.Num()) O.Add(EMCNarrated::Hint, MCTextString(Tooltip)); }
void FRlmRealmsButton::Contents(FRlmG& G) { G.L.Sprite(!bActive ? TEXT("widget/realms_button_disabled") : Highlighted() ? TEXT("widget/realms_button_highlighted") : TEXT("widget/realms_button"), GetX(), GetY(), GetW(), GetH()); MCScrollingLabelOverContents(G.L, Label(), GetX(), GetY(), GetW(), GetH(), 2, G.Now); }
void FRlmIconButton::Contents(FRlmG& G)
{
	DefaultSprite(G); if (Show == EShow::Icon) { G.L.Sprite(Sprite, X + W / 2 - IconW / 2, Y + H / 2 - IconH / 2, IconW, IconH); return; } if (Show == EShow::Text) { MCScrollingLabelOverContents(G.L, Label(), X, Y, W, H, 2, G.Now); return; }
	const int32 L = X + 2, R = X + W - IconW - 4, C = X + W / 2; MCScrollingLabel(G.L, Label(), C, L, R, Y, Y + H, G.Now); int32 At = X + W - IconW - 2; if (Show == EShow::TextAndIcon) { const int32 MW = MCGui_Width(Msg); if (MW < R - L + 2) At = C + MW / 2 + 4; } G.L.Sprite(Sprite, At, Y + H / 2 - IconH / 2, IconW, IconH);
}
void FRlmImageButton::Contents(FRlmG& G) { G.L.Sprite(MCWidgetSprite(IsActive(), Highlighted(), Enabled, Disabled, EnabledFocused, DisabledFocused), X, Y, W, H); }
void FRlmCycle::Contents(FRlmG& G) { const FString S = SpriteOf ? SpriteOf(Value) : FString(); if (!S.IsEmpty()) G.L.Sprite(S, X, Y, W, H); else DefaultSprite(G); if (Show != EShow::Hide) MCScrollingLabelOverContents(G.L, Label(), X, Y, W, H, 2, G.Now); }
void FRlmCycle::Narrate(const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, !Narration.IsEmpty() ? Narration : MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(Show == EShow::NameAndValue ? Msg : Full(Value)) })); if (bActive) { const int32 N = (Value + 1) % Count; O.Add(EMCNarrated::Usage, MCNarrate_Text(IsFocused() ? TEXT("narration.cycle_button.usage.focused") : TEXT("narration.cycle_button.usage.hovered"), { MCTextString(Show == EShow::NameAndValue ? Full(N) : Text(N)) })); } if (Tooltip.Num()) O.Add(EMCNarrated::Hint, MCTextString(Tooltip)); }
TSharedRef<FRlmCycle> Rlm_OnOff(const FMCRichText& Name, bool bValue, TFunction<void(bool)> Changed, int32 W) { return MakeShared<FRlmCycle>(Name, 2, bValue ? 0 : 1, [](int32 V) { return Rlm_T(V ? TEXT("options.off") : TEXT("options.on")); }, [Changed = MoveTemp(Changed)](int32 V) { if (Changed) Changed(V == 0); }, W); }

FRlmString::FRlmString(const FMCRichText& T) { Msg = T; W = MCGui_Width(T); H = 9; bActive = false; }
void FRlmString::SetMsg(const FMCRichText& T) { Msg = T; W = MCGui_Width(T); } int32 FRlmString::GetW() const { return MaxW > 0 ? FMath::Min(MaxW, MCGui_Width(Msg)) : W; }
void FRlmString::DrawWidget(FRlmG& G) { const int32 M = MaxW > 0 ? MaxW : GetW(), TW = MCGui_Width(Msg), TY = GetY() + (GetH() - 9) / 2; if (TW <= M) G.L.String(Msg, GetX(), TY, -1); else if (bScroll) MCScrollingLabelOverContents(G.L, Msg, GetX(), GetY(), GetW(), GetH(), 2, G.Now); else G.L.String(Rlm_Clip(Msg, M), GetX(), TY, -1); }
const FRlmLines& FRlmText::Lines() const { if (!bCached || CacheW != MaxW) { Cache = FRlmLines::Make(Msg, MaxW, MaxRows); CacheW = MaxW; bCached = true; } return Cache; }
void FRlmText::DrawWidget(FRlmG& G) { Lines().Draw(G.L, bCentered, bCentered ? GetX() + GetW() / 2 : GetX(), GetY()); }

FRlmFocusText::FRlmFocusText(const FMCRichText& T, int32 InPadding, int32 InMaxW) : FRlmText(T, MAX_int32, true), Padding(InPadding), FixedW(InMaxW) { bActive = true; if (FixedW != -1) { W = FixedW; SetMaxWidth(FixedW); } else W = MCGui_Width(Msg) + Padding * 2; UpdateHeight(); }
void FRlmFocusText::UpdateHeight() { H = Lines().Lines.Num() * 9 + Padding * 2; } void FRlmFocusText::SetMsg(const FMCRichText& T) { FRlmText::SetMsg(T); W = FixedW != -1 ? FixedW : MCGui_Width(T) + Padding * 2; UpdateHeight(); }
void FRlmFocusText::DrawWidget(FRlmG& G)
{
	const bool F = IsFocused(); if (Fill == EFill::Always || (Fill == EFill::OnFocus && F)) G.L.Fill(X + 1, Y, Right(), Bottom(), -16777216); if (F || bAlwaysBorder) G.Outline(X, Y, W, H, bAlwaysBorder && !F ? -6250336 : -1); Lines().Draw(G.L, bCentered, bCentered ? X + W / 2 : X + Padding, Y + Padding); if (Link && bHovered) MCGui_RequestCursor(EMCCursor::PointingHand);
}
bool FRlmFocusText::KeyPressed(const FRlmKey& K) { if (IsActive() && K.Selection() && Link) { Link(); return true; } return false; } void FRlmFocusText::OnClick(const FRlmMouse&, bool) { if (Link) Link(); } void FRlmFocusText::Narrate(const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCTextString(Msg)); }
FRlmDots::FRlmDots(const FMCRichText& T) { Msg = T; W = MCGui_Width(T); H = 28; } void FRlmDots::DrawWidget(FRlmG& G) { const int32 C = GetX() + GetW() / 2; G.L.String(Msg, C - MCGui_Width(Msg) / 2, GetY() + 2, -1); const FMCRichText D = Rlm_Lit(Rlm_Dots(G.Now)); G.L.String(D, C - MCGui_Width(D) / 2, Bottom() - 11, -8355712); }

// ---- EditBox ----
FRlmBox::FRlmBox(int32 InW, int32 InH, const FMCRichText& Name) { Msg = Name; W = InW; H = InH; B.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; }
void FRlmBox::SetValue(const FString& V) { Place(); B.Value = V.Left(B.MaxLength); B.bFocused = bFocus; B.DisplayPos = 0; B.Cursor = B.Highlight = B.Value.Len(); const int32 Inner = B.bBordered ? B.W - 8 : B.W; while (B.DisplayPos < B.Cursor && B.Width(B.Value.Mid(B.DisplayPos)) > Inner) ++B.DisplayPos; if (Responder) Responder(B.Value); }
void FRlmBox::SetMaxLength(int32 V) { B.MaxLength = V; if (B.Value.Len() > V) { B.Value = B.Value.Left(V); B.Cursor = FMath::Min(B.Cursor, V); B.Highlight = FMath::Min(B.Highlight, V); if (Responder) Responder(B.Value); } }
void FRlmBox::SetFocused(bool b) { bFocus = b; B.bFocused = b; if (b) B.FocusedMs = MCRealms_NowMs(); else B.bCanChangeValue = true; }
FRlmPath FRlmBox::NextFocus(const FRlmNav& N) { const FRlmPath P = FRlmWidget::NextFocus(N); if (P.Num()) B.bCanChangeValue = N.Kind != FRlmNav::EKind::Arrow; return P; }
void FRlmBox::OnClick(const FRlmMouse& M, bool bDouble) { Place(); B.bCanChangeValue = true; B.Click(M.X, M.bShift, bDouble); } void FRlmBox::OnDrag(const FRlmMouse& M, double, double) { Place(); B.Click(M.X, true, false); }
bool FRlmBox::KeyPressed(const FRlmKey& K)
{
	if (!IsActive() || !IsFocused()) return false; Place(); B.bFocused = true; const FString Old = B.Value; const bool bEdit = B.bCanChangeValue; const bool bLetter = K.bCtrl && !K.bShift && (K.Vk == 97 || K.Vk == 99 || K.Vk == 118 || K.Vk == 120); const bool bMine = bEdit ? K.Vk == 8 || K.Vk == 127 || K.Vk == 1073741898 || K.Vk == 1073741901 || K.Vk == 1073741903 || K.Vk == 1073741904 || bLetter : K.Selection(); if (!bMine) return false;
	FString Clip; if (bLetter && K.Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Was = Clip; B.Key(K.Vk, K.bShift, K.bCtrl, Clip); if (bLetter && (K.Vk == 99 || K.Vk == 120) && !Clip.Equals(Was, ESearchCase::CaseSensitive)) Rlm_Copy(Clip); if (Filter) { const FString F = Filter(B.Value); if (F != B.Value) { B.Value = F; B.Cursor = FMath::Min(B.Cursor, F.Len()); B.Highlight = B.Cursor; } } Changed(Old); return true;
}
bool FRlmBox::CharTyped(TCHAR C) { if (!IsActive() || !IsFocused() || !bEditable || !B.bCanChangeValue || C == 167 || C < ' ' || C == 127) return false; Place(); B.bFocused = true; const FString Old = B.Value; B.Char(C); if (Filter) { const FString F = Filter(B.Value); if (F != B.Value) { B.Value = F; B.Cursor = FMath::Min(B.Cursor, F.Len()); B.Highlight = B.Cursor; } } Changed(Old); return true; }
void FRlmBox::DrawWidget(FRlmG& G) { Place(); const int32 At = G.L.Ops.Num(); B.Draw(G.L, G.Now); if (B.bBordered && G.L.Ops.IsValidIndex(At) && G.L.Ops[At].Kind == FMCGuiOp::EKind::Sprite) G.L.Ops[At].Id = (bFocus && B.bCanChangeValue) || Highlighted() ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"); if (bHovered) MCGui_RequestCursor(bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed); }
void FRlmBox::Narrate(const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.editBox"), { MCTextString(Msg), B.Value })); }

// ---- AbstractSliderButton ----
void FRlmSlider::SetFocused(bool b) { bFocus = b; Sync(); S.SetFocused(b, true); } void FRlmSlider::OnClick(const FRlmMouse& M, bool) { Sync(); const double Old = S.Value; S.Click(M.X); After(Old); } void FRlmSlider::OnDrag(const FRlmMouse& M, double, double) { Sync(); const double Old = S.Value; S.Drag(M.X); After(Old); }
void FRlmSlider::OnRelease(const FRlmMouse&) { S.Release(); Rlm_Click(); if (Released) Released(S.Value); } bool FRlmSlider::KeyPressed(const FRlmKey& K) { Sync(); const double Old = S.Value; if (!S.KeyPress(K.Selection(), K.Vk == 1073741904, K.Vk == 1073741903)) return false; After(Old); return true; }
void FRlmSlider::DrawWidget(FRlmG& G) { Sync(); S.Text = Msg; S.Draw(G.L, G.bNoMouse ? MIN_int32 : G.Mx, G.bNoMouse ? MIN_int32 : G.My, G.Now); }
void FRlmSlider::Narrate(const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.slider"), { MCTextString(Msg) })); if (bActive) O.Add(EMCNarrated::Usage, MCLang(!IsFocused() ? TEXT("narration.slider.usage.hovered") : S.bCanChangeValue ? TEXT("narration.slider.usage.focused") : TEXT("narration.slider.usage.focused.keyboard_cannot_change_value"))); if (Tooltip.Num()) O.Add(EMCNarrated::Hint, MCTextString(Tooltip)); }

// ---- ASA + AbstractContainerWidget ----
void FRlmArea::DrawBar(FRlmG& G) { if (!Scrollable()) return; const int32 BX = ScrollBarX(); G.L.Sprite(TEXT("widget/scroller_background"), BX, GetY(), 6, GetH()); G.L.Sprite(TEXT("widget/scroller"), BX, ScrollBarY(), 6, ScrollerH()); if (!G.bNoMouse && OverBar(G.Mx, G.My)) MCGui_RequestCursor(bScrolling ? EMCCursor::ResizeNS : EMCCursor::PointingHand); }
bool FRlmArea::MouseClicked(const FRlmMouse& M, bool bDouble) { bScrolling = Scrollable() && M.Button == 0 && OverBar(M.X, M.Y); const bool b = bScrolling; return C_Clicked(M, bDouble) || b; }
bool FRlmArea::MouseReleased(const FRlmMouse& M) { FRlmWidget::MouseReleased(M); return C_Released(M); }
bool FRlmArea::MouseDragged(const FRlmMouse& M, double DX, double DY)
{
	if (bScrolling) { if (M.Y < GetY()) SetScroll(0); else if (M.Y > Bottom()) SetScroll(MaxScroll()); else SetScroll(Scroll + DY * FMath::Max(1, MaxScroll()) / FMath::Max(1, GetH() - ScrollerH())); } return C_Dragged(M, DX, DY);
}
bool FRlmArea::MouseScrolled(double Px, double Py, double A) { const FRlmPtr K = KidAt(Px, Py); if (K && K->MouseScrolled(Px, Py, A)) return true; if (!bVisible || !Scrollable()) return false; SetScroll(Scroll - A * Rate); return true; }
FRlmPath FRlmArea::NextFocus(const FRlmNav& N) { if (!IsActive()) return {}; if (!bTabInside && N.Kind == FRlmNav::EKind::Tab) { if (IsFocused()) return {}; FRlmNav F; return C_Next(F); } return C_Next(N); }
void FRlmScrollBox::DrawWidget(FRlmG& G) { G.L.Clip(GetX(), GetY(), Right(), Bottom()); for (const TSharedPtr<FRlmWidget>& I : Items) if (I->Bottom() >= GetY() && I->GetY() <= Bottom()) I->Render(G); G.L.Unclip(); DrawBar(G); }
void FRlmScrollBox::SetFocusedKid(FRlmPtr N) { FRlmArea::SetFocusedKid(N); if (!N || !GRlmKeys) return; const FRlmRect A = Rect(), F = N->Rect(); const int32 Top = F.Y - A.Y, Low = F.Y + F.H - A.Y - A.H; if (Top < 0) SetScroll(Scroll + Top - Rate); else if (Low > 0) SetScroll(Scroll + Low + Rate); }
FRlmRect FRlmScrollBox::Border(ERlmDir D) { return Focused ? Focused->Border(D) : FRlmRect{ GetX(), GetY(), GetW(), ContentHeight() }.Border(D); }
void FRlmScrollLayout::Arrange() { Box->Content->Arrange(); Box->SetW(FMath::Max(Box->Content->GetW(), Box->MinW) + (Box->bBoth ? 2 : 1) * Box->Reserve()); Box->SetH(FMath::Clamp(Box->GetH(), Box->MinH, FMath::Max(Box->MinH, Box->MaxH))); Box->Refresh(); Box->SetScroll(Box->Scroll); }

// ---- ASL ----
bool FRlmEntry::IsFocused() const { return List && List->Focused.Get() == this; }
void FRlmEntry::Narrate(const FMCNarrationOutput& O) { const FString S = Narration(); if (!S.IsEmpty()) O.Add(EMCNarrated::Title, S); if (bContainer) for (const FRlmPtr& K : Kids()) if (FRlmWidget* N = static_cast<FRlmWidget*>(K.Get())) if (N->IsFocused() || N->bHovered) { N->Narrate(O.Nest()); break; } }
FRlmPath FRlmEntry::NextFocus(const FRlmNav& N)
{
	if (!bContainer) return IsFocused() ? FRlmPath() : Leaf(); if (N.Kind != FRlmNav::EKind::Arrow) return C_Next(N); const int32 D = N.Dir == ERlmDir::Left ? -1 : N.Dir == ERlmDir::Right ? 1 : 0; if (!D) return {}; const TArray<FRlmPtr> K = Kids(); if (K.Num()) for (int32 i = FMath::Clamp(D + (Focused ? K.IndexOfByKey(Focused) : -1), 0, K.Num() - 1); i >= 0 && i < K.Num(); i += D) { const FRlmPath P = K[i]->NextFocus(N); if (P.Num()) return With(P); } return C_Next(N);
}
FRlmPath FRlmEntry::FocusAt(const FRlmNav& N, int32 i) { const TArray<FRlmPtr> K = Kids(); return K.Num() ? With(K[FMath::Min(i, K.Num() - 1)]->NextFocus(N)) : FRlmPath(); }
void FRlmList::SetSelected(FRlmEntryPtr E) { Selected = E; if (E && (GRlmKeys || E->CY() < GetY() || E->CBottom() > Bottom())) ScrollTo(*E); }
void FRlmList::AddEntry(FRlmEntryPtr E, int32 InH) { E->List = this; E->X = RowLeft(); E->W = RowW(); int32 Ny = GetY() + 2 - (int32)Scroll; for (const FRlmEntryPtr& I : Items) Ny += I->H; E->SetX(RowLeft()); E->SetY(Ny); E->SetW(RowW()); E->SetH(InH < 0 ? ItemH : InH); Items.Add(E); }
void FRlmList::RemoveEntry(const FRlmEntryPtr& E) { if (!Items.Remove(E)) return; Reposition(); if (E == Selected) SetSelected(nullptr); }
void FRlmList::Reposition() { int32 Ny = GetY() + 2 - (int32)Scroll; for (const FRlmEntryPtr& E : Items) { E->SetY(Ny); Ny += E->H; E->SetX(RowLeft()); E->SetW(RowW()); } }
void FRlmList::UpdateSize(int32 InW, int32 InH, int32 InX, int32 InY) { SetSize(InW, InH); SetPos(InX, InY); Reposition(); if (Selected) ScrollTo(*Selected); SetScroll(Scroll); }
void FRlmList::ScrollTo(const FRlmEntry& E) { const int32 Top = E.Y - GetY() - 2; if (Top < 0) SetScroll(Scroll + Top); const int32 Low = Bottom() - E.Y - E.H - 2; if (Low < 0) SetScroll(Scroll - Low); }
FRlmEntryPtr FRlmList::At(double Px, double Py) const { for (const FRlmEntryPtr& E : Items) if (E->MouseOver(Px, Py)) return E; return nullptr; }
FRlmEntryPtr FRlmList::NextEntry(ERlmDir D, TFunctionRef<bool(FRlmEntry&)> Can, const FRlmEntryPtr& From) const { const int32 S = D == ERlmDir::Up ? -1 : D == ERlmDir::Down ? 1 : 0; if (S && Items.Num()) for (int32 i = From ? Items.IndexOfByKey(From) + S : S > 0 ? 0 : Items.Num() - 1; i >= 0 && i < Items.Num(); i += S) if (Can(*Items[i])) return Items[i]; return nullptr; }
void FRlmList::SetFocusedKid(FRlmPtr N)
{
	if (!bObjects && Focused == N) return; const FRlmPtr Old = Focused; if (Old != N && Old && static_cast<FRlmEntry*>(Old.Get())->bContainer) Old->SetFocusedKid(nullptr); FRlmArea::SetFocusedKid(N); if (N) { const int32 i = Items.IndexOfByPredicate([&N](const FRlmEntryPtr& E) { return E == N; }); if (i >= 0) SetSelected(Items[i]); } else if (!bObjects) SetSelected(nullptr);
}
FRlmPath FRlmList::NextFocus(const FRlmNav& N)
{
	if (!Items.Num()) return {}; const auto Any = [](FRlmEntry&) { return true; };
	if (bObjects) // ObjectSelectionList.nextFocusPath
	{
		if (IsFocused() && N.Kind == FRlmNav::EKind::Arrow) { const FRlmEntryPtr E = NextEntry(N.Dir, Any, Selected); if (E) return { AsShared(), E }; SetFocusedKid(nullptr); SetSelected(nullptr); return {}; }
		if (IsFocused()) return {}; const FRlmEntryPtr E = Selected ? Selected : NextEntry(N.First(), Any, nullptr); return E ? FRlmPath{ AsShared(), E } : FRlmPath();
	}
	if (N.Kind != FRlmNav::EKind::Arrow) return FRlmArea::NextFocus(N); const FRlmEntryPtr F = StaticCastSharedPtr<FRlmEntry>(Focused); if ((N.Dir == ERlmDir::Left || N.Dir == ERlmDir::Right) && F) return With(F->NextFocus(N));
	int32 i = F && F->Focused ? F->Kids().IndexOfByKey(F->Focused) : -1; ERlmDir D = N.Dir; if (i == -1) { if (D == ERlmDir::Left) { i = MAX_int32; D = ERlmDir::Down; } else { i = 0; if (D == ERlmDir::Right) D = ERlmDir::Down; } } FRlmEntryPtr E = F; for (;;) { E = NextEntry(D, [](FRlmEntry& K) { return K.Kids().Num() > 0; }, E); if (!E) return {}; const FRlmPath P = E->FocusAt(N, i); if (P.Num()) return With(P); }
}
void FRlmList::DrawBackground(FRlmG& G) { G.L.Texture(TEXT("textures/gui/menu_list_background.png"), GetX(), GetY(), Right(), Bottom() + (int32)Scroll, GetW(), GetH(), 32, 32); }
void FRlmList::DrawSeparators(FRlmG& G) { G.L.Texture(TEXT("textures/gui/header_separator.png"), GetX(), GetY() - 2, 0, 0, GetW(), 2, 32, 2); G.L.Texture(TEXT("textures/gui/footer_separator.png"), GetX(), Bottom(), 0, 0, GetW(), 2, 32, 2); }
void FRlmList::DrawWidget(FRlmG& G)
{
	DrawBackground(G); G.L.Clip(FMath::Clamp(GetX(), 0, G.GuiW), FMath::Clamp(GetY(), 0, G.GuiH), FMath::Clamp(Right(), 0, G.GuiW), FMath::Clamp(Bottom(), 0, G.GuiH)); const TArray<FRlmEntryPtr> A = Items;
	for (const FRlmEntryPtr& E : A) if (E->Y + E->H >= GetY() && E->Y <= Bottom()) { const bool bHov = Hovered == E; if (bObjects) { const bool bSel = Selected == E; if (bSel || (bHov && !GRlmKeys)) { G.L.Fill(E->X, E->Y, E->X + E->W, E->Y + E->H, bSel && IsFocused() ? -1 : -8355712); G.L.Fill(E->X + 1, E->Y + 1, E->X + E->W - 1, E->Y + E->H - 1, -16777216); } } E->Draw(G, bHov); }
	G.L.Unclip(); DrawSeparators(G); DrawBar(G);
}
void FRlmList::Narrate(const FMCNarrationOutput& O) { const FRlmEntryPtr F = bObjects ? Selected : StaticCastSharedPtr<FRlmEntry>(Focused), E = O.Trigger != EMCNarrationTrigger::Keyboard && Hovered ? Hovered : F; if (E) { O.Nest().ListPosition(Items.IndexOfByKey(E), Items.Num()); E->Narrate(O); } if (bObjects && IsFocused()) O.Add(EMCNarrated::Usage, MCLang(TEXT("narration.selection.usage"))); }

// ---- tabs ----
FRlmLoadingTab::FRlmLoadingTab(const FMCRichText& InTitle, const FMCRichText& InLoading) : Loading(InLoading) { Title = InTitle; Layout->Default.Align(0.5f, 0.5f); Layout->Add(MakeShared<FRlmDots>(InLoading), Layout->Cell().PadBottom(30)); }
void FRlmTabManager::Set(FRlmTabPtr T, bool bSound) { if (Current == T) return; if (Current) Current->VisitChildren(RemoveWidget); const FRlmTabPtr Old = Current; Current = T; T->VisitChildren(AddWidget); if (bArea) T->DoLayout(Area); if (bSound) Rlm_Click(); if (OnDeselected) OnDeselected(Old); if (OnSelected) OnSelected(T); }
void FRlmTabButton::DrawWidget(FRlmG& G)
{
	const bool S = IsSelected(); G.L.Sprite(MCWidgetSprite(S, Highlighted(), TEXT("widget/tab_selected"), TEXT("widget/tab"), TEXT("widget/tab_selected_highlighted"), TEXT("widget/tab_highlighted")), X, Y, W, H);
	if (S) { G.L.Texture(TEXT("textures/gui/menu_background.png"), X + 2, Y + 2, 0, 0, W - 4, H - 2, 32, 32); const int32 LW = FMath::Min(MCGui_Width(Msg), W - 4), L = X + (W - LW) / 2; G.L.Fill(L, Y + H - 2, L + LW, Y + H - 1, bActive ? -1 : -6250336); } const int32 L = X + 1, R = X + W - 1; MCScrollingLabel(G.L, Label(), (L + R) / 2, L, R, Y + (S ? 0 : 3), Y + H, G.Now); HandleCursor();
}
void FRlmTabButton::Narrate(const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.tab"), { MCTextString(Msg) })); const FString E = Tab->ExtraNarration(); if (!E.IsEmpty()) O.Add(EMCNarrated::Hint, E); }
void FRlmTabBar::ArrangeBar(int32 InW) // MenuTabBar.arrangeElements; the group is centred in the frame's minimum width, then moved to its place
{
	W = InW; const int32 TabsW = FMath::Min(400, InW) - 28, Each = FMath::DivideAndRoundUp(TabsW / Buttons.Num(), 2) * 2; BarX = FMath::DivideAndRoundUp((InW - TabsW) / 2, 2) * 2; BarW = Each * Buttons.Num(); int32 At = BarX; for (const TSharedPtr<FRlmTabButton>& B : Buttons) { B->SetW(Each); B->SetPos(At, 0); At += Each; }
}
int32 FRlmTabBar::CurrentIndex() const { return Buttons.IndexOfByPredicate([this](const TSharedPtr<FRlmTabButton>& B) { return B->Tab == M->Current; }); }
void FRlmTabBar::SetFocusedKid(FRlmPtr N) { FRlmArea::SetFocusedKid(N); if (N) { FRlmTabButton* B = static_cast<FRlmTabButton*>(N.Get()); if (B->IsActive()) M->Set(B->Tab, true); } }
FRlmPath FRlmTabBar::NextFocus(const FRlmNav& N) { if (!IsFocused()) { const int32 i = CurrentIndex(); if (i >= 0) return { AsShared(), Buttons[i] }; } return N.Kind == FRlmNav::EKind::Tab ? FRlmPath() : FRlmArea::NextFocus(N); }
void FRlmTabBar::Select(int32 i, bool bSound) { if (IsFocused()) SetFocusedKid(Buttons[i]); else if (Buttons[i]->IsActive()) M->Set(Buttons[i]->Tab, bSound); }
bool FRlmTabBar::KeyPressed(const FRlmKey& K) { if (!K.bCtrl) return false; int32 i = -1; if (K.Vk >= 48 && K.Vk <= 57) i = (K.Vk - 48 + 9) % 10; else if (K.Vk == 9) { const int32 C = CurrentIndex(), N = Buttons.Num(); if (C >= 0) { i = C; for (int32 k = 0; k < N; ++k) { i = (i + (K.bShift ? N - 1 : 1)) % N; if (Buttons[i]->bActive) break; } } } if (i < 0) return false; Select(FMath::Clamp(i, 0, Buttons.Num() - 1), true); return true; }
void FRlmTabBar::DrawWidget(FRlmG& G) { G.L.Texture(TEXT("textures/gui/header_separator.png"), 0, 22, 0, 0, Buttons[0]->GetX(), 2, 32, 2); G.L.Texture(TEXT("textures/gui/header_separator.png"), Buttons.Last()->Right(), 22, 0, 0, W, 2, 32, 2); for (const TSharedPtr<FRlmTabButton>& B : Buttons) B->Render(G); }
void FRlmTabBar::Narrate(const FMCNarrationOutput& O) { int32 i = CurrentIndex(); if (O.Trigger != EMCNarrationTrigger::Keyboard) for (int32 k = 0; k < Buttons.Num(); ++k) if (Buttons[k]->bHovered) { i = k; break; } if (i >= 0) { O.Nest().ListPosition(i, Buttons.Num(), TEXT("narrator.position.tab")); Buttons[i]->Narrate(O); } if (IsFocused()) O.Add(EMCNarrated::Usage, MCLang(TEXT("narration.tab_navigation.usage"))); }

// ---- Screen ----
void FRlmScreen::OnClose() { Rlm_SetScreen(nullptr); }
void FRlmScreen::Open(int32 InW, int32 InH) { const FRlmPtr Me = AsShared(); W = InW; H = InH; OpenedMs = MCRealms_NowMs(); if (!bInit) { Init(); SetInitialFocus(); } else Reposition(); bInit = true; }
void FRlmScreen::SetInitialFocus() { if (GRlmKeys) { const FRlmPath P = C_Next(FRlmNav()); if (P.Num()) ChangeFocus(P); } }
void FRlmScreen::InitialFocus(const FRlmPtr& N) { FRlmNav I; I.Kind = FRlmNav::EKind::Initial; const FRlmPath P = With(N->NextFocus(I)); if (P.Num()) ChangeFocus(P); }
void FRlmScreen::ClearFocus() { FRlmPath P; FRlmPtr N = AsShared(); while (N) { P.Add(N); N = N->Focused; } if (P.Num() > 1) Rlm_ApplyFocus(P, false); }
void FRlmScreen::Remove(const FRlmPtr& N) { Renderables.RemoveAll([&N](const TSharedPtr<FRlmWidget>& R) { return R == N; }); if (Focused == N) ClearFocus(); Children.Remove(N); }
void FRlmScreen::Background(FRlmG& G) { MCPanorama_Draw(G.L, W, H); G.L.MenuBackground(W, H, false); }
bool FRlmScreen::KeyPressed(const FRlmKey& K)
{
	if (K.Escape() && CloseOnEsc()) { OnClose(); return true; } if (C_Key(K)) return true; FRlmNav N; if (K.Vk == 9) N.bForward = !K.bShift; else if (K.Vk >= 1073741903 && K.Vk <= 1073741906) { N.Kind = FRlmNav::EKind::Arrow; N.Dir = K.Vk == 1073741903 ? ERlmDir::Right : K.Vk == 1073741904 ? ERlmDir::Left : K.Vk == 1073741905 ? ERlmDir::Down : ERlmDir::Up; } else return false;
	FRlmPath P = C_Next(N); if (!P.Num() && N.Kind == FRlmNav::EKind::Tab) { ClearFocus(); P = C_Next(N); } if (P.Num()) ChangeFocus(P); return false;
}
void FRlmScreen::DrawAll(FRlmG& G)
{
	Background(G); Render(G); G.Finish(); if (GRlmScreen.Get() != this) return;
	MCNarrate_Screen(FString::Printf(TEXT("realms %p %.0f"), this, OpenedMs), Narration(), G.Now, [this](TArray<FMCNarratable>& Out) { TArray<TSharedPtr<FRlmWidget>> A; for (const FRlmPtr& C : Children) static_cast<FRlmWidget*>(C.Get())->Narratables(A); A.StableSort([](const TSharedPtr<FRlmWidget>& P, const TSharedPtr<FRlmWidget>& Q) { return P->TabGroup < Q->TabGroup; }); for (const TSharedPtr<FRlmWidget>& N : A) if (N->NarrationActive()) { FMCNarratable E; E.Id = (int32)GetTypeHash(N.Get()); E.bFocused = N->IsFocused(); E.bHovered = N->bHovered; E.Update = [N](const FMCNarrationOutput& O) { N->Narrate(O); }; Out.Add(MoveTemp(E)); } }, NarrateNavigation());
}

// ---- PopupScreen, ConfirmScreen, ConfirmLinkScreen, AlertScreen, GenericMessageScreen ----
void FRlmPopup::Init()
{
	if (Behind) Behind->Open(W, H); Layout->Default.Center(); const int32 CW = Width - 36; Layout->Add(MakeShared<FRlmText>(Rlm_Bold(Title), CW, true)); if (!Image.IsEmpty()) Layout->Add(MakeShared<FRlmImage>(130, 64, Image, false)); for (const FMCRichText& M : Messages) Layout->Add(MakeShared<FRlmText>(M, CW, true));
	const TSharedRef<FRlmLinear> Row = Rlm_Row(6); const int32 BW = FMath::Min((CW - 6 * (Buttons.Num() - 1)) / FMath::Max(Buttons.Num(), 1), 150); for (const FButton& B : Buttons) Row->Add(Rlm_Button(B.Text, [this, A = B.Action] { A(*this); }, BW)); Layout->Add(Row); AddAll(*Layout); Layout->Arrange(); FRlmFrame::CenterIn(*Layout, { 0, 0, W, H });
}
void FRlmPopup::Reposition() { if (Behind) Behind->Resize(W, H); Layout->Arrange(); FRlmFrame::CenterIn(*Layout, { 0, 0, W, H }); }
void FRlmPopup::Background(FRlmG& G) { if (Behind) { const bool Was = G.bNoMouse; G.bNoMouse = true; Behind->Background(G); Behind->Render(G); G.bNoMouse = Was; G.bTip = false; G.L.InGameBackground(W, H); } else FRlmScreen::Background(G); G.L.Sprite(TEXT("popup/background"), Layout->GetX() - 18, Layout->GetY() - 18, Layout->GetW() + 36, Layout->GetH() + 36); }
FString FRlmPopup::Narration() { FString S = MCTextString(Title); for (const FMCRichText& M : Messages) S += (&M == &Messages[0] ? TEXT(". ") : TEXT("\n")) + MCTextString(M); return S; }
void FRlmConfirm::Init() { Layout->Default.Center(); Layout->Add(MakeShared<FRlmString>(Title)); Layout->Add(MakeShared<FRlmText>(Message, W - 50, true, 15)); Extra(); const TSharedRef<FRlmLinear> Row = Layout->Add(Rlm_Row(4)); Row->Default.PadTop(16); AddButtons(*Row); AddAll(*Layout); Reposition(); }
void FRlmConfirm::AddButtons(FRlmLinear& Row) { YesB = Row.Add(Rlm_Button(Yes, [this] { Callback(true); })); NoB = Row.Add(Rlm_Button(No, [this] { Callback(false); })); }
bool FRlmConfirm::KeyPressed(const FRlmKey& K) { if (Delay <= 0 && K.Escape()) { Callback(false); return true; } return FRlmScreen::KeyPressed(K); } FString FRlmConfirm::Narration() { return MCTextString(Title) + TEXT(". ") + MCTextString(Message); }
FRlmConfirmLink::FRlmConfirmLink(TFunction<void(bool)> C, const FString& InUrl, bool b) : FRlmConfirm(MoveTemp(C), Rlm_T(b ? TEXT("chat.link.confirmTrusted") : TEXT("chat.link.confirm")), Rlm_Lit(InUrl), Rlm_T(b ? TEXT("chat.link.open") : TEXT("gui.yes")), Rlm_T(b ? TEXT("gui.cancel") : TEXT("gui.no"))), Url(InUrl), bTrusted(b) {}
void FRlmConfirmLink::Extra() { if (!bTrusted) Layout->Add(MakeShared<FRlmString>(Rlm_Color(Rlm_T(TEXT("chat.link.warning")), -13108))); }
void FRlmConfirmLink::AddButtons(FRlmLinear& Row) { YesB = Row.Add(Rlm_Button(Yes, [this] { Callback(true); }, 100)); Row.Add(Rlm_Button(Rlm_T(TEXT("chat.copy")), [this] { Rlm_Copy(Url); Callback(false); }, 100)); NoB = Row.Add(Rlm_Button(No, [this] { Callback(false); }, 100)); }
void FRlmConfirmLink::Now(FRlmScreenPtr Parent, const FString& Url) { Rlm_SetScreen(MakeShared<FRlmConfirmLink>([Parent, Url](bool b) { if (b) Rlm_OpenUri(Url); Rlm_SetScreen(Parent); }, Url, true)); }
void FRlmAlert::Init() { Lines = FRlmLines::Make(Message, W - 50); const int32 By = FMath::Min(FMath::Max(90 + Lines.Lines.Num() * 9 + 12, H / 6 + 96), H - 24); Add(MakeShared<FRlmButton>(Ok, [this] { Callback(); }, 150, 20, (W - 150) / 2, By)); }
void FRlmAlert::Render(FRlmG& G) { FRlmScreen::Render(G); G.L.Centered(Title, W / 2, 70, -1); Lines.Draw(G.L, true, W / 2, 90); }
void FRlmMessage::Init() { Text = Add(MakeShared<FRlmFocusText>(Title, 12, MCGui_Width(Title) + 24)); Reposition(); }
