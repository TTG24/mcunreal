#include "Gui/MCExperimentsScreen.h"
#include "Gui/MCGuiDraw.h"

namespace
{
constexpr int32 High = 42, TextW = 310, NameW = 255, SwitchW = 44, Line = 9; TArray<FMCRichText> Lines(const FString& Text, int32 Wide, int32 Color = -1) { FMCRichText T = MCPlainText(Text); if (Color >= 0) for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Color; } TArray<FMCRichText> Out; MCGui_Split(T, Wide, Out); return Out; }
FString NameOf(const FMCExpPack& P) { const FString Key = TEXT("dataPack.") + P.Id + TEXT(".name"); return MCLang_Has(*Key) ? MCLang(*Key) : P.Title; }
bool Try(const TArray<FMCButton>& All, double Mx, double My, TFunctionRef<void(int32)> Press) { for (const FMCButton& B : All) if (B.Hit(Mx, My)) { Press(B.Id); return true; } return false; }
}
void FMCExperimentsScreen::Open(const TArray<FMCExpPack>& Packs) { All = Packs; Focus = -1; Pane = FMCScrollPane(); }
TArray<FMCButton> FMCExperimentsScreen::Buttons() const { TArray<FMCButton> R; const int32 N = All.Num(); for (int32 I = 0; I < N; ++I) R.Add(MCMenu_Button(I, All[I].bSelected ? TEXT("options.on") : TEXT("options.off"), SwitchX, Pane.First() + I * High + 4, SwitchW, Focus == I)); R.Add(MCMenu_Button(N, TEXT("gui.done"), GuiW / 2 - 154, GuiH - 26, 150, Focus == N)); R.Add(MCMenu_Button(N + 1, TEXT("gui.cancel"), GuiW / 2 + 4, GuiH - 26, 150, Focus == N + 1)); return R; }
void FMCExperimentsScreen::Press(int32 I) { if (All.IsValidIndex(I)) { All[I].bSelected ^= true; return; } if (I == All.Num() + 1 && OnCancel) OnCancel(); if (I != All.Num() || !OnDone) return; TArray<FMCExpPack> On; for (int32 K = All.Num() - 1; K >= 0; --K) if (All[K].bSelected) On.Add(All[K]); OnDone(On); }
void FMCExperimentsScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; int32 Names = NameW; for (const FMCExpPack& P : All) Names = FMath::Max(Names, L.WidthOf(MCPlainText(NameOf(P)))); const TArray<FMCRichText> Info = Lines(MCLang(TEXT("selectWorld.experiments.info")), TextW, 0xFF5555); const int32 Wide = FMath::Max(Names + SwitchW, TextW) + 20, Room = Info.Num() * Line + 15, Need = All.Num() * High, X = (W - Wide) / 2, From = FMath::Min(63, H - 33 - Room - FMath::Min(Need, 130));
	Pane.Fit(X, From + Room, Wide, FMath::Min(Need, H - 33 - From - Room), Need); SwitchX = X + 10 + Names; L.MenuBackground(W, H, false); L.Centered(MCPlainText(MCLang(TEXT("selectWorld.experiments"))), W / 2, 12, -1); for (int32 I = 0; I < Info.Num(); ++I) L.String(Info[I], X, From + I * Line, -1);
	const TArray<FMCButton> Row = Buttons(); const bool bIn = Pane.Over(Mx, My); L.Clip(Pane.X, Pane.Y, Pane.X + Pane.W, Pane.Y + Pane.H); for (int32 I = 0; I < All.Num(); ++I)
	{
		const int32 Y = Pane.First() + I * High; if (!Pane.Sees(Y, High)) continue; L.String(MCPlainText(NameOf(All[I])), X + 10, Y + 10, -1); Row[I].Draw(L, bIn ? Mx : -1, bIn ? My : -1, NowMs); const TArray<FMCRichText> About = Lines(All[I].Description, NameW, 0xAAAAAA); const FMCRichText Dots = MCPlainText(TEXT("...")); for (int32 K = 0; K < FMath::Min(2, About.Num()); ++K) { FMCRichText One = About[K]; if (K == 1 && About.Num() > 2) { One = MCGui_Head(One, MCGui_Width(One) - MCGui_Width(Dots)); FMCTextRun End = Dots[0]; End.bHasColor = true; End.Color = 0xAAAAAA; One.Add(End); } L.String(One, X + 10, Y + 24 + K * Line, -1); }
	}
	L.Unclip(); Pane.Bar(L); for (int32 I = All.Num(); I < Row.Num(); ++I) Row[I].Draw(L, Mx, My, NowMs);
}
bool FMCExperimentsScreen::Click(double Mx, double My) { if (Pane.Press(Mx, My)) return true; TArray<FMCButton> B = Buttons(); if (!Pane.Over(Mx, My)) B.RemoveAt(0, All.Num()); return Try(B, Mx, My, [this](int32 I) { if (I < All.Num()) Focus = I; Press(I); }); }
bool FMCExperimentsScreen::Key(int32 Vk, bool bShift, bool, FString&)
{
	const int32 N = All.Num(); if (Vk == MCMenuKey::Esc) Press(N + 1); else if (MCMenuKey::Tabs(Vk)) { Focus = MCMenuKey::Next(Focus, N + 2, bShift); if (Focus < N) Pane.Show(Pane.First() + Focus * High + 4, 20, 10); } else if (MCMenuKey::Presses(Vk) && Focus >= 0) Press(Focus); else return false; return true;
}

void FMCConfirmExperimentsScreen::Press(int32 Id) { if (Id == Details) { if (OnDetails) OnDetails(); } else if (Id >= 0 && OnResult) OnResult(Id == Proceed); }
void FMCConfirmExperimentsScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	const TArray<FMCRichText> Text = Lines(MCLang(TEXT("selectWorld.experimental.message")), TextW); const int32 Room = Text.Num() * Line, Y = (H - 109 - Room) / 2, M = W / 2; L.MenuBackground(W, H, false); L.Centered(MCPlainText(MCLang(TEXT("selectWorld.experimental.title"))), M, Y, -1); for (int32 I = 0; I < Text.Num(); ++I) L.Centered(Text[I], M, Y + 29 + I * Line, -1);
	Row = { MCMenu_Button(Details, TEXT("selectWorld.experimental.details"), M - 50, Y + 49 + Room, 100, Focus == Details), MCMenu_Button(Proceed, TEXT("gui.proceed"), M - 155, Y + 89 + Room, 150, Focus == Proceed), MCMenu_Button(Back, TEXT("gui.back"), M + 5, Y + 89 + Room, 150, Focus == Back) }; for (const FMCButton& B : Row) B.Draw(L, Mx, My, NowMs);
}
bool FMCConfirmExperimentsScreen::Click(double Mx, double My) { const TArray<FMCButton> Now = Row; return Try(Now, Mx, My, [this](int32 I) { Press(I); }); }
bool FMCConfirmExperimentsScreen::Key(int32 Vk, bool bShift, bool, FString&) { if (Vk == MCMenuKey::Esc) Press(Back); else if (MCMenuKey::Tabs(Vk)) Focus = MCMenuKey::Next(Focus, Many, bShift); else if (MCMenuKey::Presses(Vk)) Press(Focus); else return false; return true; }

void FMCConfirmDetailsScreen::Open(const TArray<FMCExpPack>& Packs) { All = Packs.FilterByPredicate([](const FMCExpPack& P) { return !P.MissingFlags.IsEmpty(); }); List.To(0); Row = -1; bOnList = bOnBack = false; }
void FMCConfirmDetailsScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	List.Fit(W, 33, H - 33, W * 3 / 4, 33, All.Num()); Back = MCMenu_Button(0, TEXT("gui.back"), W / 2 - 75, H - 26, 150, bOnBack); const int32 Over = List.RowAt(Mx, My), X = List.X() + 2; L.MenuBackground(W, H, false); L.Centered(MCPlainText(MCLang(TEXT("selectWorld.experimental.details.title"))), W / 2, 12, -1); List.Begin(L); for (int32 I = 0; I < All.Num(); ++I) if (List.Sees(I))
	{
		if (I == Row || I == Over) List.Mark(L, I, I == Row && bOnList); FMCRichText Name = MCPlainText(All[I].Title); for (FMCTextRun& R : Name) R.bBold = true; L.String(Name, X, List.Y(I) + 2, -1); int32 Y = List.Y(I) + 14; for (const FMCRichText& One : Lines(MCLang(TEXT("selectWorld.experimental.details.entry"), { All[I].MissingFlags }), List.RowW)) { L.String(One, X, Y, -1); Y += Line; }
	}
	List.End(L); Back.Draw(L, Mx, My, NowMs);
}
bool FMCConfirmDetailsScreen::Click(double Mx, double My) { if (List.Press(Mx, My)) return true; if (const int32 I = List.RowAt(Mx, My); I >= 0) { Row = I; bOnList = true; bOnBack = false; List.Show(I); return true; } if (!Back.Hit(Mx, My)) return false; if (OnBack) OnBack(); return true; }
bool FMCConfirmDetailsScreen::Key(int32 Vk, bool, bool, FString&)
{
	const bool bLeaves = Vk == MCMenuKey::Esc || (bOnBack && MCMenuKey::Presses(Vk)); if (bLeaves) { if (OnBack) OnBack(); return true; } if (MCMenuKey::Tabs(Vk)) { bOnList = !bOnList && All.Num(); bOnBack = !bOnList; if (bOnList) List.Show(Row = FMath::Max(Row, 0)); return true; } if (const int32 By = bOnList ? MCMenuKey::Way(Vk) : 0) if (const int32 I = List.Step(Row, By); I >= 0) { Row = I; List.Show(I); return true; } return false;
}
