#include "Gui/MCEditWorldScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"

namespace { enum { Tab = 9, BackTab = 43, Esc = 41, Enter = 40, PadEnter = 88, Space = 44 }; FMCRichText Say(const TCHAR* Key, int32 Ink = 0xFFFFFF) { FMCRichText T = MCPlainText(MCLang(Key)); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Ink; } return T; } }

void FMCEditWorldScreen::Open(const FString& InFolder, const FString& InName) { Folder = InFolder; NameBox.Value = InName; NameBox.Cursor = NameBox.Highlight = InName.Len(); NameBox.DisplayPos = 0; NameBox.W = 200; NameBox.H = 20; bIcon = !HasIcon || HasIcon(); Focused = Name; }
FMCButton FMCEditWorldScreen::Button(int32 I) const
{
	static const TCHAR* const Keys[] = { nullptr, TEXT("selectWorld.edit.resetIcon"), TEXT("selectWorld.edit.openFolder"), TEXT("selectWorld.edit.backup"), TEXT("selectWorld.edit.backupFolder"), TEXT("selectWorld.edit.optimize"), TEXT("selectWorld.edit.save"), TEXT("gui.cancel") }; const bool bLast = I >= Save; FMCButton B; B.X = Corner().X + (I == Cancel ? 102 : 0); B.Y = Corner().Y + (bLast ? 214 : 39 + 25 * I); B.W = bLast ? 98 : 200; B.Text = MCPlainText(MCLang(Keys[I])); B.bActive = I == Icon ? bIcon : I != Save || !NameBox.Value.TrimStartAndEnd().IsEmpty(); B.bFocused = Focused == I; B.bKeyboard = bKeyboard; return B;
}
void FMCEditWorldScreen::Press(int32 I) { if (I == Icon) bIcon = false; if (I == Save) { if (SaveAction) SaveAction(NameBox.Value.TrimStartAndEnd()); return; } const TFunction<void()> Do[] = { nullptr, ResetIconAction, OpenFolderAction, BackupAction, OpenBackupFolderAction, OptimizeAction, nullptr, CancelAction }; if (Do[I]) Do[I](); }
void FMCEditWorldScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) { L.MenuBackground(GuiW, GuiH, false); L.Centered(MCPlainText(MCLang(TEXT("selectWorld.edit.title"))), GuiW / 2, 15, -1); L.String(Say(TEXT("selectWorld.enterName"), 0xAAAAAA), Corner().X, Corner().Y + 25, -1); NameBox.X = Corner().X; NameBox.Y = Corner().Y + 39; NameBox.bFocused = Focused == Name; NameBox.Draw(L, NowMs); for (int32 I = Icon; I < Num; ++I) Button(I).Draw(L, Mx, My, NowMs); }
bool FMCEditWorldScreen::Click(int32 Mx, int32 My) { bKeyboard = false; if (Mx >= NameBox.X && Mx < NameBox.X + 200 && My >= NameBox.Y && My < NameBox.Y + 20) { Focused = Name; NameBox.Click(Mx, false); return true; } for (int32 I = Icon; I < Num; ++I) if (Button(I).Hit(Mx, My)) { Focused = I; Press(I); return true; } return false; }
bool FMCEditWorldScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == Esc) { Press(Cancel); return true; } if (Vk == Tab || Vk == BackTab) { Focused = (Focused + (bShift ? Num - 1 : 1)) % Num; bKeyboard = true; return true; } const bool bEnter = Vk == Enter || Vk == PadEnter; if (Focused == Name) { if (bEnter) { Press(Save); Press(Cancel); } else NameBox.KeyClip(Vk, bShift, bCtrl); return true; } if ((!bEnter && Vk != Space) || !Button(Focused).bActive) return false; Press(Focused); return true;
}

void FMCBackupConfirmScreen::Open(int32 W, int32 H, const FMCRichText& T, const FMCRichText& D, const FMCRichText& C, bool bPrompt) { GuiW = W; GuiH = H; Title = T; Description = D; Confirmation = C; bShowCheckbox = bPrompt; Focused = -1; }
TArray<FMCRichText> FMCBackupConfirmScreen::Lines() const { TArray<FMCRichText> R; MCGui_Split(Description, GuiW - 50, R); return R; }
FMCButton FMCBackupConfirmScreen::Item(int32 I) const
{
	const int32 X = GuiW / 2, Y = 85 + Lines().Num() * 9; FMCButton B; B.Text = I == Erase ? Say(TEXT("selectWorld.backupEraseCache"), 0xE0E0E0) : I == Backup ? Confirmation : MCPlainText(MCLang(I == Skip ? TEXT("selectWorld.backupJoinSkipButton") : TEXT("gui.cancel"))); B.W = I == Erase ? 21 + MCGui_Width(B.Text) : 150; B.H = I == Erase ? 17 : 20; B.X = X + (I == Backup ? -155 : I == Skip ? 5 : -75); B.Y = Y + (I == Erase ? 0 : I == Cancel ? 48 : 24); B.bVisible = I != Erase || bShowCheckbox; B.bFocused = Focused == I; B.bKeyboard = bKeyboard; return B;
}
void FMCBackupConfirmScreen::Press(int32 I) { if (I == Erase) bEraseSelected = !bEraseSelected; else if (I == Cancel) { if (CancelAction) CancelAction(); } else if (ProceedAction) ProceedAction(I == Backup, bEraseSelected); }
void FMCBackupConfirmScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	L.MenuBackground(GuiW, GuiH, false); L.Centered(Title, GuiW / 2, 50, -1); int32 Y = 70; for (const FMCRichText& T : Lines()) { L.Centered(T, GuiW / 2, Y, -1); Y += 9; } for (int32 I = Backup; I < Num; ++I) Item(I).Draw(L, Mx, My, NowMs); if (!bShowCheckbox) return; const FMCButton B = Item(Erase); const bool bOn = bKeyboard ? B.bFocused : Mx >= B.X && Mx < B.X + B.W && My >= B.Y && My < B.Y + B.H; L.Sprite(FString(bEraseSelected ? TEXT("widget/checkbox_selected") : TEXT("widget/checkbox")) + (bOn ? TEXT("_highlighted") : TEXT("")), B.X, B.Y, 17, 17); L.String(B.Text, B.X + 21, B.Y + 4, -1);
}
bool FMCBackupConfirmScreen::Click(int32 Mx, int32 My) { bKeyboard = false; for (int32 I = 0; I < Num; ++I) if (Item(I).Hit(Mx, My)) { Press(I); return true; } return false; }
bool FMCBackupConfirmScreen::Key(int32 Vk, bool bShift, bool) { if (Vk == Esc) { Press(Cancel); return true; } if (Vk == Tab || Vk == BackTab) { const int32 By = bShift ? -1 : 1; Focused = Focused < 0 ? (bShift ? Num - 1 : 0) : (Focused + By + Num) % Num; if (Focused == Erase && !bShowCheckbox) Focused = (Focused + By + Num) % Num; bKeyboard = true; return true; } if ((Vk != Enter && Vk != PadEnter && Vk != Space) || Focused < 0) return false; Press(Focused); return true; }
