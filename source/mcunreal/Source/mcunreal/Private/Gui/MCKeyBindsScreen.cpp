#include "Gui/MCKeyBindsScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"
#include "Net/MCShadow.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOptions.h"

namespace
{
const TCHAR* const Groups[] = { TEXT("movement"), TEXT("misc"), TEXT("multiplayer"), TEXT("gameplay"), TEXT("inventory"), TEXT("creative"), TEXT("spectator"), TEXT("debug") }; constexpr int32 ChangeX = 208, ChangeW = 75, ResetX = 288, ResetW = 50, Yellow = 0xFFFF55;
FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } bool Changed(const FMCKeyMapping& K) { return K.Key != K.DefaultKey; } FMCButton At(int32 X, int32 Y, int32 W, FMCRichText Text, bool bActive = true) { FMCButton B; B.X = X; B.Y = Y; B.W = W; B.Text = MoveTemp(Text); B.bActive = bActive; return B; }
FMCButton ResetAll(int32 W, int32 H) { return At(W / 2 - 154, H - 27, 150, Say(TEXT("controls.resetAll")), GMCOptions.Keys.ContainsByPredicate(&Changed)); } FMCButton Done(int32 W, int32 H) { return At(W / 2 + 4, H - 27, 150, Say(TEXT("gui.done"))); }
FString Called(const FMCKeyMapping& K) { return K.Title.IsEmpty() ? MCLang(*K.Name) : K.Title; } // keys of mods bring their names
int32 Group(const FMCKeyMapping& K) { for (int32 G = 0; G < UE_ARRAY_COUNT(Groups); ++G) if (K.Category.Equals(Groups[G], ESearchCase::IgnoreCase) || (!K.Title.IsEmpty() && K.Category == MCLang(*(FString(TEXT("key.category.minecraft.")) + Groups[G])))) return G; return -1; } // one of the game's own groups, or -1
TArray<FString> Twins(const FMCKeyMapping& K) { TArray<FString> R; if (MCKey_Named(K.Key).IsValid()) for (const FMCKeyMapping& O : GMCOptions.Keys) if (&O != &K && O.Key == K.Key && (Changed(O) || Changed(K))) R.Add(Called(O)); return R; } // two that share a key from the start are meant so
FMCRichText Between(const TCHAR* Open, FMCRichText In, const TCHAR* Close, bool bLine) { for (FMCTextRun& R : In) { if (!R.bHasColor) { R.bHasColor = true; R.Color = 0xFFFFFF; } R.bUnderlined |= bLine; } FMCTextRun A; A.bHasColor = true; A.Color = Yellow; A.Text = Open; In.Insert(A, 0); A.Text = Close; In.Add(A); return In; }
}
void FMCKeyBindsScreen::Layout(int32 W, int32 H)
{
	Rows.Reset(); All.Reset(); for (const TCHAR* G : Groups) All.Add(G); for (const FMCKeyMapping& K : GMCOptions.Keys) if (!K.Title.IsEmpty() && Group(K) < 0) All.AddUnique(K.Category); for (int32 G = 0; G < All.Num(); ++G) { TArray<TPair<FString, int32>> In; for (int32 I = 0; I < GMCOptions.Keys.Num(); ++I) if (const int32 Own = Group(GMCOptions.Keys[I]); Own >= 0 ? Own == G : GMCOptions.Keys[I].Category == All[G]) In.Emplace(Called(GMCOptions.Keys[I]), I); In.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; }); if (In.Num()) Rows.Add(-1 - G); for (const auto& K : In) Rows.Add(K.Value); }
	GuiH = H; List.Fit(W, 33, H - 33, 340, 20, Rows.Num());
}
void FMCKeyBindsScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	const int32 X = List.X(), Over = List.RowAt(Mx, My); FString Shared; L.Centered(Say(TEXT("controls.keybinds.title")), List.GuiW / 2, 12, -1); List.Begin(L); for (int32 I = 0; I < Rows.Num(); ++I)
	{
		if (!List.Sees(I)) continue; const int32 Y = List.Y(I); if (Rows[I] < 0) { const int32 G = -1 - Rows[I]; FMCRichText T = G < UE_ARRAY_COUNT(Groups) ? Say(*(FString(TEXT("key.category.minecraft.")) + Groups[G])) : MCPlainText(All[G]); for (FMCTextRun& R : T) R.bBold = R.bUnderlined = true; L.Centered(T, List.GuiW / 2, Y + 5, -1); continue; }
		const FMCKeyMapping& K = GMCOptions.Keys[Rows[I]]; FMCRichText Key = MCPlainText(MCKey_Say(K.Key)); const TArray<FString> Same = Twins(K); if (Same.Num()) { Key = Between(TEXT("[ "), Key, TEXT(" ]"), false); L.Fill(X + ChangeX - 6, Y + 1, X + ChangeX - 3, Y + 18, 0xFFFFFF00); if (Over == I && Mx >= X + ChangeX && Mx < X + ChangeX + ChangeW) Shared = FString::Join(Same, TEXT(", ")); }
		if (SelectedKey == Rows[I]) Key = Between(TEXT("> "), Key, TEXT(" <"), true); L.String(MCPlainText(Called(K)), X + 2, Y + 6, -1); At(X + ChangeX, Y, ChangeW, Key).Draw(L, Mx, My, NowMs); At(X + ResetX, Y, ResetW, Say(TEXT("controls.reset")), Changed(K)).Draw(L, Mx, My, NowMs);
	}
	List.End(L); ResetAll(List.GuiW, GuiH).Draw(L, Mx, My, NowMs); Done(List.GuiW, GuiH).Draw(L, Mx, My, NowMs); if (Shared.IsEmpty()) return; TArray<FString> Said; MCLang(TEXT("controls.keybinds.duplicateKeybinds"), { Shared }).ParseIntoArrayLines(Said, false); TArray<FMCRichText> Tip; for (const FString& S : Said) Tip.Add(MCPlainText(S)); const int32 Px = X + ChangeX, Py = List.Y(Over); const FIntPoint M(Mx, My); MCTooltip_For(L, List.GuiW, GuiH, { Px, Py, ChangeW, 20 }, &M, Tip);
}
void FMCKeyBindsScreen::Set(const FString& Name) { GMCOptions.Keys[SelectedKey].Key = Name; SelectedKey = INDEX_NONE; MCShadow_KeysChanged(); if (OnChanged) OnChanged(); }
bool FMCKeyBindsScreen::Click(double Mx, double My, int32 Button)
{
	if (GMCOptions.Keys.IsValidIndex(SelectedKey)) { static const TCHAR* const Three[] = { TEXT("left"), TEXT("middle"), TEXT("right") }; Set(TEXT("key.mouse.") + (Button >= 1 && Button <= 3 ? FString(Three[Button - 1]) : LexToString(Button))); return true; } const bool bBar = List.Press(Mx, My);
	if (const int32 I = List.RowAt(Mx, My); I >= 0) { const double In = Mx - List.X(); if (Rows[I] < 0) return true; if (In >= ChangeX && In < ChangeX + ChangeW) { MCUi_Mark(); SelectedKey = Rows[I]; return true; } if (In >= ResetX && In < ResetX + ResetW) { MCUi_Mark(); SelectedKey = Rows[I]; Set(GMCOptions.Keys[Rows[I]].DefaultKey); return true; } }
	const bool bAll = ResetAll(List.GuiW, GuiH).Hit(Mx, My); if (bAll) { for (FMCKeyMapping& K : GMCOptions.Keys) K.Key = K.DefaultKey; MCShadow_KeysChanged(); } if (!bAll && !Done(List.GuiW, GuiH).Hit(Mx, My)) return bBar; if (OnChanged) OnChanged(); return true;
}
bool FMCKeyBindsScreen::KeyPressed(const FKey& Key) { if (!GMCOptions.Keys.IsValidIndex(SelectedKey)) return false; const FString Name = Key == EKeys::Escape ? FString(TEXT("key.keyboard.unknown")) : MCKey_Name(Key); if (Name.Len()) Set(Name); return true; }
