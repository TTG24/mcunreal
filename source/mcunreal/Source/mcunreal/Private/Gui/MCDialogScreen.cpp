#include "Gui/MCDialogScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTextActs.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCRowList.h"
#include "Gui/MCTooltip.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Internationalization/Regex.h"
#include "Net/MCServerPacks.h"

namespace
{
using P = FMCDialogPart; constexpr int32 HeadH = 33, LineH = 9, Edge = 4, Apart = 10, UnderLabel = 13, ButtonGap = 2, SignSize = 20;
bool Reads(P::EKind K) { return K == P::Text || K == P::Item; } bool Writes(P::EKind K) { return K == P::Line || K == P::Lines; } FString Short(float V) { return V == (int32)V ? LexToString((int32)V) : FString::SanitizeFloat(V); }
FString Safe(const FString& S) // so that it cannot end a quoted text in a command
{
	FString R; for (const TCHAR C : S) { static const TCHAR From[] = { '\b', '\t', '\n', '\f', '\r' }, To[] = { 'b', 't', 'n', 'f', 'r' }; int32 I = 0; while (I < 5 && C != From[I]) ++I; if (I < 5) (R += TEXT("\\")).AppendChar(To[I]); else if (C < ' ') R += FString::Printf(TEXT("\\x%02X"), (int32)C); else { if (C == '"' || C == '\'' || C == '\\') R += TEXT("\\"); R.AppendChar(C); } } return R;
}
FString Fill(const FString& Text, const TMap<FString, FString>& With) // "$(name)" becomes what was filled in; a text that is not right stays as it is
{
	FString R; int32 At = 0; for (int32 Open; (Open = Text.Find(TEXT("$("), ESearchCase::CaseSensitive, ESearchDir::FromStart, At)) >= 0;) { const int32 Shut = Text.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open); if (Shut < 0) return Text; const FString Name = Text.Mid(Open + 2, Shut - Open - 2); for (const TCHAR C : Name) if (!FChar::IsAlnum(C) && C != '_') return Text; R += Text.Mid(At, Open - At) + With.FindRef(Name); At = Shut + 1; } return R + Text.Mid(At);
}
FMCAction FromText(const FMCTextActs& E)
{
	using A = FMCAction; using T = FMCTextActs; static const TMap<uint8, A::EDoes> Kinds = { { T::Run, A::Run }, { T::Suggest, A::Suggest }, { T::OpenUrl, A::OpenUrl }, { T::ShowDialog, A::ShowDialog }, { T::Custom, A::Custom }, { T::ToPage, A::Page }, { T::Copy, A::Copy } }; A R; const A::EDoes* Does = Kinds.Find(E.Click); R.Does = Does ? *Does : A::Nothing; R.Text = E.Target; if (E.bData) R.Tag = E.Data; return R;
}
}
void FMCWaitScreen::Choices(TArray<FChoice>& Out) const { if (Ticks >= 20) Out.Add({ Left() ? MCPlainText(MCLang(TEXT("gui.waitingForResponse.button.inactive"), { LexToString(Left()) })) : Say(TEXT("gui.back")), Leave, 200, !Left() }); }

void FMCDialogScreen::Open(FMCDialogData In, const TArray<FMCDialogButton>& Links)
{
	Data = MoveTemp(In); if (Data.bLinks) { Data.Grid = Links; for (FMCDialogButton& B : Data.Grid) B.W = Data.GridW; } Rows.Reset(); Nav = FMCFocusNav(); Scroll = 0; bKeys = false; for (int32 I = 0; I < Data.Parts.Num(); ++I)
	{
		const P& Q = Data.Parts[I]; FRow& R = Rows.AddDefaulted_GetRef(); R.bOn = Q.bOn; R.Chosen = Q.Chosen; if (Q.Kind == P::Line) { R.Line.MaxLength = Q.MostLetters; R.Line.Value = Q.First; R.Line.W = Q.W; R.Line.H = 20; } if (Q.Kind == P::Lines) { R.Lines.MaxLength = Q.MostLetters; R.Lines.LineLimit = Q.MostLines ? Q.MostLines : MAX_int32; R.Lines.Value = Q.First; R.Lines.W = Q.W; R.Lines.H = Q.H; R.Lines.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; } if (Q.Kind == P::Slider) { R.Slide.Value = Q.To == Q.From ? 0.5 : (Q.Start - Q.From) / (Q.To - Q.From); R.Slide.W = Q.W; Label(I); }
	}
}
void FMCDialogScreen::Lay()
{
	Buttons.Reset(); for (int32 I = 0; I < Data.Grid.Num() + Data.Foot.Num(); ++I) { FMCButton B; B.Text = Of(I).Label; B.W = Of(I).W; Buttons.Add(B); } TArray<FIntPoint> Size; int32 BodyW = 0; BodyH = 0; auto Wide = [&BodyW](int32 W) { BodyW = FMath::Max(BodyW, W); return W; };
	for (int32 I = 0; I < Rows.Num(); ++I) // how much room everything needs
	{
		const P& Q = Data.Parts[I]; FRow& R = Rows[I]; FIntPoint S(Q.W, 20); R.Said.Reset(); if (Reads(Q.Kind) && Q.Says.Num()) MCGui_Split(Q.Says, (Q.Kind == P::Text ? Q.W : Q.SaysW) - 2 * Edge, R.Said); const int32 SaidH = R.Said.Num() ? R.Said.Num() * LineH + 2 * Edge : 0; if (Q.Kind == P::Text) S.Y = SaidH; else if (Q.Kind == P::Item) S = FIntPoint(Q.W + (SaidH ? 2 + Q.SaysW : 0), FMath::Max(Q.H, SaidH)); else if (Q.Kind == P::Tick) S = FIntPoint(21 + MCGui_Width(Q.Says), 17); else if (Q.Kind == P::Lines) S.Y = Q.H; if (Writes(Q.Kind) && Q.bLabel) { S.X = FMath::Max(S.X, MCGui_Width(Q.Says)); S.Y += UnderLabel; } Size.Add(S); Wide(S.X); BodyH += S.Y + (I ? Apart : 0);
	}
	const int32 N = Data.Grid.Num(), Cols = FMath::Clamp(Data.Columns, 1, FMath::Max(1, N)), Full = N / Cols * Cols; TArray<int32> ColW; ColW.SetNumZeroed(Cols); for (int32 I = 0; I < Full; ++I) ColW[I % Cols] = FMath::Max(ColW[I % Cols], Buttons[I].W); int32 GridW = ButtonGap * (Cols - 1), LastW = -ButtonGap; for (int32 I = Full; I < N; ++I) LastW += Buttons[I].W + ButtonGap; if (LastW > 0) for (int32 C = 0, Need = LastW - GridW; C < Cols; ++C) ColW[C] = FMath::Max(ColW[C], Need * (C + 1) / Cols - Need * C / Cols); for (const int32 W : ColW) GridW += W; if (N) { Wide(GridW); BodyH += FMath::DivideAndRoundUp(N, Cols) * 22 - 2 + (Rows.Num() ? Apart : 0); } // the last row, if it is not full, stands in the middle
	const int32 FootH = Data.Foot.Num() || !(N || Data.bLinks) ? 33 : 5, Mid = GuiW / 2, H = FMath::Min(BodyH, GuiH - HeadH - FootH), Top = FMath::Min(HeadH + 30, GuiH - FootH - H); Pane = FIntRect(Mid - BodyW / 2 - 10, Top, Mid - BodyW / 2 + BodyW + 10, Top + H); Scroll = FMath::Clamp(Scroll, 0.0, (double)FMath::Max(0, BodyH - H)); int32 Y = Top - (int32)Scroll; const int32 TitleW = MCGui_Width(Data.Title); Sign = FIntPoint((GuiW + TitleW + 10 - SignSize) / 2, 7); if (Sign.X < 0 || Sign.X > GuiW - SignSize) Sign = FIntPoint(GuiW - 40, 5);
	Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; Nav.Items = { { Sign.X, Sign.Y, SignSize, SignSize } }; for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const P& Q = Data.Parts[I]; FRow& R = Rows[I]; const int32 X = Mid - Size[I].X / 2, SaidH = R.Said.Num() * LineH + 2 * Edge; R.At = FIntRect(X, Y, X + Size[I].X, Y + Size[I].Y); R.Text = FIntPoint(Q.Kind == P::Item ? X + Q.W + 2 + Q.SaysW / 2 : Mid, Q.Kind == P::Item ? Y + (Size[I].Y - SaidH) / 2 + Edge : Y + Edge); const int32 Down = Writes(Q.Kind) && Q.bLabel ? UnderLabel : 0; R.Line.X = R.Lines.X = R.Slide.X = X; R.Line.Y = R.Lines.Y = R.Slide.Y = Y + Down; Nav.Items.Add({ X, Y + Down, Down ? Q.W : Size[I].X, Size[I].Y - Down }); Y += Size[I].Y + Apart;
	}
	for (int32 I = 0, X = Mid - GridW / 2; I < N; ++I) { const int32 C = I % Cols; if (I == Full) X = Mid - LastW / 2; else if (!C) X = Mid - GridW / 2; FMCButton& B = Buttons[I]; B.X = I < Full ? X + (ColW[C] - B.W) / 2 : X; B.Y = Y + I / Cols * 22; X += (I < Full ? ColW[C] : B.W) + ButtonGap; } int32 X = GuiW + 8; for (int32 I = N; I < Buttons.Num(); ++I) X -= Buttons[I].W + 8; X /= 2; for (int32 I = N; I < Buttons.Num(); ++I) { Buttons[I].X = X; Buttons[I].Y = GuiH - 26; X += Buttons[I].W + 8; } for (const FMCButton& B : Buttons) Nav.Items.Add({ B.X, B.Y, B.W, B.H });
}

float FMCDialogScreen::Number(int32 I) const // what the slider stands for, in whole steps from the first value
{
	const P& Q = Data.Parts[I]; const float V = FMath::Lerp(Q.From, Q.To, (float)Rows[I].Slide.Value); if (Q.Step <= 0) return V; float N = FMath::FloorToFloat((V - Q.Start) / Q.Step + 0.5f); const float At = Q.Start + N * Q.Step; if (At < FMath::Min(Q.From, Q.To) || At > FMath::Max(Q.From, Q.To)) N -= FMath::Sign(N); return Q.Start + N * Q.Step;
}
void FMCDialogScreen::Label(int32 I) { const P& Q = Data.Parts[I]; if (Q.Kind == P::Slider) Rows[I].Slide.Text = MCPlainText(MCLang(*Q.Format, { MCTextString(Q.Says), Short(Number(I)) })); }
FString FMCDialogScreen::Value(int32 I, FNbtTag& Tag) const
{
	const P& Q = Data.Parts[I]; const FRow& R = Rows[I]; if (Q.Kind == P::Tick) { Tag.Type = ENbtType::Byte; Tag.B = R.bOn; return R.bOn ? Q.IfOn : Q.IfOff; } if (Q.Kind == P::Slider) { Tag.Type = ENbtType::Float; Tag.F = Number(I); return Short(Tag.F); } Tag.Type = ENbtType::String; if (Q.Kind == P::Choice) return Tag.Str = Q.Options.IsValidIndex(R.Chosen) ? Q.Options[R.Chosen].Id : FString(); Tag.Str = Q.Kind == P::Lines ? R.Lines.Value : R.Line.Value; return Safe(Tag.Str);
}
void FMCDialogScreen::Run(FMCAction A, FMCDialogData::EAfter After)
{
	auto Call = [](auto Do, auto... With) { if (Do) Do(With...); }; if (A.Does == FMCAction::ShowDialog) { if (A.Tag && OpenDialog) { const auto Do = OpenDialog; Do(*A.Tag); } return; } if (A.Does == FMCAction::OpenUrl) { Call(OpenUrl, A.Text); return; } if (A.Does == FMCAction::Copy) FPlatformApplicationMisc::ClipboardCopy(*A.Text);
	if (A.Does == FMCAction::RunFilled || A.Does == FMCAction::CustomFilled) { TMap<FString, FString> Words; FNbtTag All = A.Tag ? *A.Tag : FNbtTag(); All.Type = ENbtType::Compound; for (int32 I = 0; I < Rows.Num(); ++I) if (!Reads(Data.Parts[I].Kind)) { FNbtTag One; Words.Add(Data.Parts[I].Key, Value(I, One)); All.Compound.Add(Data.Parts[I].Key, MakeUnique<FNbtTag>(MoveTemp(One))); } if (A.Does == FMCAction::RunFilled) A.Text = Fill(A.Text, Words); else A.Tag = MoveTemp(All); }
	if (A.Does == FMCAction::Run || A.Does == FMCAction::RunFilled) { A.Text.RemoveFromStart(TEXT("/")); Call(RunCommand, A.Text); } if ((A.Does == FMCAction::Custom || A.Does == FMCAction::CustomFilled) && SendCustom) SendCustom(A.Text, A.Tag ? &*A.Tag : nullptr); if (After == FMCDialogData::Close) Call(Leave); else if (After == FMCDialogData::Wait) Call(Wait);
}
void FMCDialogScreen::Focus(int32 Stop)
{
	const int32 Was = Nav.Focused - 1; if (Rows.IsValidIndex(Was) && Nav.Focused != Stop) { Rows[Was].Slide.SetFocused(false, false); Rows[Was].Line.bFocused = Rows[Was].Lines.bFocused = false; Rows[Was].Line.bCanChangeValue = true; } Nav.Focused = Stop; if (!Rows.IsValidIndex(Stop - 1)) return; FRow& R = Rows[Stop - 1]; const P::EKind K = Data.Parts[Stop - 1].Kind; if (K == P::Slider) R.Slide.SetFocused(true, true); R.Line.bFocused = K == P::Line; R.Lines.bFocused = K == P::Lines;
}
void FMCDialogScreen::Press(int32 Stop, bool bShift)
{
	if (Stop == 0) { bWarns = true; Warning = FMCConfirmScreen(); Warning.Title = MCPlainText(MCLang(TEXT("menu.custom_screen_info.title"))); Warning.Message = MCPlainText(MCLang(TEXT("menu.custom_screen_info.contents"))); Warning.YesText = MCPlainText(MCLang(GMCServerPacks.ServerKey == MCOwnWorldKey() ? TEXT("menu.returnToMenu") : TEXT("menu.disconnect"))); Warning.NoText = MCPlainText(MCLang(TEXT("gui.back"))); Warning.Callback = [this](bool bGo) { bWarns = false; if (const auto Do = bGo ? Disconnect : Stays) Do(); }; return; }
	if (const int32 I = Stop - 1; Rows.IsValidIndex(I)) { const P& Q = Data.Parts[I]; if (Q.Kind == P::Tick) Rows[I].bOn = !Rows[I].bOn; if (const int32 N = Q.Options.Num()) Rows[I].Chosen = (Rows[I].Chosen + (bShift ? N - 1 : 1)) % N; } else if (Buttons.IsValidIndex(I - Rows.Num())) Run(Of(I - Rows.Num()).Act, Data.After);
}
TSharedPtr<const FMCTextActs> FMCDialogScreen::LinkAt(int32 I, double Mx, double My) const
{
	const FRow& R = Rows[I]; const int32 N = FMath::FloorToInt32((My - R.Text.Y) / LineH); return R.Said.IsValidIndex(N) ? MCText_ActsAt(R.Said[N], Mx - R.Text.X + MCGui_Width(R.Said[N]) / 2) : nullptr;
}
void FMCDialogScreen::Look(int32 I, const FString& Was) // something that looks like a mail address is marked: the server gets to read it
{
	FRow& R = Rows[I]; const FString& Now = Data.Parts[I].Kind == P::Lines ? R.Lines.Value : R.Line.Value; static const FRegexPattern Address(TEXT("\\w@\\w\\S*\\.\\S")); if (Now != Was && FRegexMatcher(Address, Now).FindNext()) { R.bPrivate = true; R.Line.TextColor = R.Lines.TextColor = 0xFFFF0000; }
}

void FMCDialogScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; if (bWarns) { Warning.GuiW = W; Warning.GuiH = H; Warning.Draw(L, Mx, My, NowMs); return; } Lay(); const FIntPoint M(Mx, My); const bool bIn = Pane.Contains(M); auto Has = [&](int32 Stop) { const FMCFocusItem& I = Nav.Items[Stop]; return Mx >= I.X && Mx < I.X + I.W && My >= I.Y && My < I.Y + I.H; }; auto Lit = [&](int32 Stop) { return bKeys ? Nav.Focused == Stop : Has(Stop) && (Stop == 0 || Stop > Rows.Num() + Data.Grid.Num() || bIn); };
	L.MenuBackground(W, H); L.String(Data.Title, Sign.X - 10 - MCGui_Width(Data.Title), 13, -1); L.Sprite(Lit(0) ? TEXT("dialog/warning_button_highlighted") : TEXT("dialog/warning_button"), Sign.X, Sign.Y, SignSize, SignSize); L.Clip(Pane.Min.X, Pane.Min.Y, Pane.Max.X, Pane.Max.Y); auto Button = [&](int32 I) { FMCButton& B = Buttons[I]; B.bKeyboard = bKeys; B.bFocused = Nav.Focused == 1 + Rows.Num() + I; B.Draw(L, Mx, My, NowMs); };
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const P& Q = Data.Parts[I]; FRow& R = Rows[I]; if (R.At.Max.Y < Pane.Min.Y || R.At.Min.Y > Pane.Max.Y) continue; const int32 X = R.At.Min.X, Y = R.At.Min.Y; const bool bFocus = Nav.Focused == I + 1; if (Writes(Q.Kind) && Q.bLabel) L.String(Q.Says, X, Y, -1); switch (Q.Kind)
		{
		case P::Item: if (Q.Thing >= 0) { const int32 Py = Y + (R.At.Height() - Q.H) / 2; L.Item(Q.Thing, X, Py); if (Q.bCount) MCItemDecor_Draw(L, X, Py, Q.Count, 0, 0, 0); } [[fallthrough]];
		case P::Text: { if (bFocus && R.Said.Num()) { const int32 Tw = Q.Kind == P::Text ? Q.W : Q.SaysW, Tx = R.Text.X - Tw / 2, Ty = R.Text.Y - Edge, Th = R.Said.Num() * LineH + 2 * Edge; L.Fill(Tx, Ty, Tx + Tw, Ty + 1, -1); L.Fill(Tx, Ty + Th - 1, Tx + Tw, Ty + Th, -1); L.Fill(Tx, Ty, Tx + 1, Ty + Th, -1); L.Fill(Tx + Tw - 1, Ty, Tx + Tw, Ty + Th, -1); } for (int32 N = 0; N < R.Said.Num(); ++N) L.Centered(R.Said[N], R.Text.X, R.Text.Y + N * LineH, -1); break; }
		case P::Tick: L.Sprite(FString(R.bOn ? TEXT("widget/checkbox_selected") : TEXT("widget/checkbox")) + (Lit(I + 1) ? TEXT("_highlighted") : TEXT("")), X, Y, 17, 17); L.String(Q.Says, X + 21, Y + 4, -1); break;
		case P::Slider: R.Slide.bFocused = bFocus; R.Slide.bKeyboard = bKeys; R.Slide.Draw(L, Mx, My, NowMs); break; case P::Line: R.Line.Draw(L, NowMs); break; case P::Lines: R.Lines.Draw(L, NowMs); break;
		case P::Choice: { FMCButton B; B.X = X; B.Y = Y; B.W = Q.W; B.bKeyboard = bKeys; B.bFocused = bFocus; const FString Now = Q.Options.IsValidIndex(R.Chosen) ? MCTextString(Q.Options[R.Chosen].Shown) : FString(); B.Text = MCPlainText(Q.bLabel ? MCLang(TEXT("options.generic_value"), { MCTextString(Q.Says), Now }) : Now); B.Draw(L, Mx, My, NowMs); break; } default: break;
		}
	}
	for (int32 I = 0; I < Data.Grid.Num(); ++I) Button(I); L.Unclip(); if (const int32 Over = BodyH - Pane.Height(); Over > 0) { const int32 High = Pane.Height(), Knob = FMath::Clamp(High * High / BodyH, 32, FMath::Max(High - 8, 32)), Bx = Pane.Max.X - 6; FMCBoxInput::Bar(this, Scroll, Bx, Pane.Min.Y, High, Over, Knob); L.Sprite(TEXT("widget/scroller_background"), Bx, Pane.Min.Y, 6, High); L.Sprite(TEXT("widget/scroller"), Bx, Pane.Min.Y + (int32)Scroll * (High - Knob) / Over, 6, Knob); } for (int32 I = Data.Grid.Num(); I < Buttons.Num(); ++I) Button(I);
	auto Tip = [&](int32 Stop, const FMCRichText& T) { if (!T.Num()) return; const FMCFocusItem& I = Nav.Items[Stop]; TArray<FMCRichText> Lines; MCGui_Split(T, 170, Lines); MCTooltip_For(L, W, H, { I.X, I.Y, I.W, I.H }, bKeys ? nullptr : &M, Lines); }; for (int32 S = 0; S < Nav.Items.Num(); ++S) if (Lit(S)) // one of them at most has something to say
	{
		const int32 I = S - 1; if (S == 0) { Tip(S, MCPlainText(MCLang(TEXT("menu.custom_screen_info.tooltip")))); break; } if (I >= Rows.Num()) { Tip(S, Of(I - Rows.Num()).Tip); break; } if (Rows[I].bPrivate) { FMCRichText T = MCPlainText(MCLang(TEXT("menu.custom_screen_info.input.tooltip"))); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = 0xFF5555; } Tip(S, T); break; }
		if (const TSharedPtr<const FMCTextActs> E = LinkAt(I, Mx, My)) { MCText_Explain(L, *E, W, H, Mx, My); break; } if (const P& Q = Data.Parts[I]; Q.Kind == P::Item && Q.bTip && Q.Thing >= 0 && Mx < Rows[I].At.Min.X + Q.W) { FMCHudState::FSlot Slot; Slot.ItemId = Q.Thing; Slot.Count = Q.Count; TArray<FMCRichText> Lines; const int32 Head = MCItemTooltip_Wrap(Slot, Lines); MCTooltip_Draw(L, W, H, Mx, My, Lines, FString(), Head); } break;
	}
}
bool FMCDialogScreen::Click(int32 Mx, int32 My, bool bShift)
{
	if (bWarns) return Warning.Click(Mx, My); bKeys = false; const int32 FootAt = 1 + Rows.Num() + Data.Grid.Num(); for (int32 S = 0; S < Nav.Items.Num(); ++S)
	{
		const FMCFocusItem& N = Nav.Items[S]; if (Mx < N.X || Mx >= N.X + N.W || My < N.Y || My >= N.Y + N.H || (S > 0 && S < FootAt && !Pane.Contains(FIntPoint(Mx, My)))) continue; Focus(S); const int32 I = S - 1; if (Rows.IsValidIndex(I)) { FRow& R = Rows[I]; if (const TSharedPtr<const FMCTextActs> E = LinkAt(I, Mx, My); E && E->Click) { Run(FromText(*E), Data.After); return true; } if (const P::EKind K = Data.Parts[I].Kind; K == P::Slider) { R.Slide.Click(Mx); Label(I); return true; } else if (Writes(K)) { if (K == P::Line) R.Line.Click(Mx, bShift); else R.Lines.Click(Mx, My, bShift); return true; } else if (Reads(K)) return true; } MCUi_Mark(); Press(S, bShift); return true;
	}
	return false;
}
void FMCDialogScreen::Wheel(double Mx, double My, double By) { if (!bWarns && Pane.Contains(FIntPoint((int32)Mx, (int32)My))) Scroll = FMath::Clamp(Scroll - By * 10, 0.0, (double)FMath::Max(0, BodyH - Pane.Height())); }
void FMCDialogScreen::Drag(double Mx) { if (const int32 I = Nav.Focused - 1; !bWarns && Rows.IsValidIndex(I) && Data.Parts[I].Kind == P::Slider && Rows[I].Slide.bDragging) { Rows[I].Slide.Drag(Mx); Label(I); } }
void FMCDialogScreen::Release() { if (const int32 I = Nav.Focused - 1; Rows.IsValidIndex(I) && Data.Parts[I].Kind == P::Slider) MCUi_SliderRelease(Rows[I].Slide); }
void FMCDialogScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	using namespace MCMenuKey; if (bWarns) { Warning.Key(Vk, bShift); return; } bKeys = true; if (Vk == Esc) { if (Data.bEscapes) Run(Data.Foot.Num() ? Data.Foot.Last().Act : FMCAction(), FMCDialogData::Close); return; } const int32 I = Nav.Focused - 1; if (Rows.IsValidIndex(I) && !Tabs(Vk))
	{
		FRow& R = Rows[I]; const P::EKind K = Data.Parts[I].Kind; if (K == P::Slider && R.Slide.KeyPress(Presses(Vk), Vk == Left, Vk == Right)) { Label(I); return; } if (K == P::Line && Vk != Up && Vk != Down) { const FString Was = R.Line.Value; R.Line.KeyClip(Vk, bShift, bCtrl); Look(I, Was); return; } if (K == P::Lines) { const FString Was = R.Lines.Value; FString Clip, Had; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); Had = Clip; R.Lines.Key(Vk == Enter ? 13 : Vk, bShift, bCtrl, Clip); if (Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip); Look(I, Was); return; }
	}
	if (Presses(Vk)) { if (Nav.Focused >= 0) Press(Nav.Focused, bShift); return; } FMCFocusNav Next = Nav; if (Tabs(Vk)) Next.Tab(!bShift); else if (Vk == Up || Vk == Down || Vk == Left || Vk == Right) Next.Arrow(Vk == Up ? 0 : Vk == Down ? 1 : Vk == Left ? 2 : 3); Focus(Next.Focused); if (Rows.IsValidIndex(Next.Focused - 1) || Next.Focused > Rows.Num()) if (Next.Focused <= Rows.Num() + Data.Grid.Num()) { const FMCFocusItem& N = Nav.Items[Next.Focused]; if (N.Y < Pane.Min.Y) Scroll += N.Y - Pane.Min.Y - 10; else if (N.Y + N.H > Pane.Max.Y) Scroll += N.Y + N.H - Pane.Max.Y + 10; }
}
void FMCDialogScreen::Char(TCHAR C) { const int32 I = Nav.Focused - 1; if (bWarns || !Rows.IsValidIndex(I) || !Writes(Data.Parts[I].Kind)) return; FRow& R = Rows[I]; const bool bMany = Data.Parts[I].Kind == P::Lines; const FString Was = bMany ? R.Lines.Value : R.Line.Value; if (bMany) R.Lines.Char(C); else R.Line.Char(C); Look(I, Was); }
