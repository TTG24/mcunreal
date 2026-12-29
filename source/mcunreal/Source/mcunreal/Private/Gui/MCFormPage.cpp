#include "Gui/MCFormPage.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiDraw.h"

FMCFormPage::FPart FMCFormPage::Button(int32 Id, const FString& Text, int32 X, int32 Y, int32 W, bool bActive, const FString& Tip) const { FPart P; P.Id = Id; P.Button = MCMenu_Button(Id, MCPlainText(Text), X, Y, W, bKeys && Focus == Id, bActive); P.Button.bKeyboard = bKeys; P.Button.TooltipKey = Tip; return P; }
FMCFormPage::FPart FMCFormPage::Box(int32 Id, FMCEditBox& B, int32 X, int32 Y, int32 W) const { FPart P = Button(Id, FString(), X, Y, W); P.Box = &B; B.X = X; B.Y = Y; B.W = W; B.H = 20; B.bFocused = Focus == Id; return P; }
void FMCFormPage::Put(FMCEditBox& B, const FString& Text, int32 Most) { const FString Hint = B.Hint; B = FMCEditBox(); B.Hint = Hint; B.MaxLength = Most; B.Value = Text.Left(Most); B.bFocused = true; B.W = 200; B.Press(EKeys::End, false, false); }
FMCEditBox* FMCFormPage::BoxOf(int32 Id) { for (const FPart& P : Parts()) if (P.Id == Id) return P.Box; return nullptr; }
void FMCFormPage::DrawParts(FMCGuiList& L, int32 Mx, int32 My, double NowMs, bool bTips) { const TArray<FPart> All = Parts(); for (const FPart& P : All) if (P.Box) P.Box->Draw(L, NowMs); else P.Button.Draw(L, Mx, My, NowMs); if (bTips) for (const FPart& P : All) MCWidgetTooltip(L, P.Button, Mx, My, NowMs, GuiW, GuiH); }
bool FMCFormPage::Click(double Mx, double My, bool bShift)
{
	bKeys = false; for (const FPart& P : Parts()) { const FMCButton& B = P.Button; if (!B.bActive || Mx < B.X || My < B.Y || Mx >= B.X + B.W || My >= B.Y + B.H) continue; Focus = P.Id; if (P.Box) { P.Box->bFocused = true; P.Box->Click(Mx, bShift); } else { MCUi_Mark(); Press(P.Id, bShift ? -1 : 1); } return true; } Focus = -1; return false;
}
bool FMCFormPage::Key(int32 Vk, bool bShift, bool bCtrl)
{
	using namespace MCMenuKey; if (Vk == Esc) { Leave(); return true; } const TArray<FPart> All = Parts(); const int32 At = All.IndexOfByPredicate([this](const FPart& P) { return P.Id == Focus; }), Up = Way(Vk); FMCEditBox* In = All.IsValidIndex(At) ? All[At].Box : nullptr;
	if (Tabs(Vk) || Up || (!In && (Vk == Left || Vk == Right))) { FMCFocusNav Nav; Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; for (const FPart& P : All) Nav.Items.Add({ P.Button.X, P.Button.Y, P.Button.W, P.Button.H, P.Button.bActive, P.Id }); Nav.Focused = At; if (Tabs(Vk)) Nav.Tab(!bShift); else Nav.Arrow(Up ? (Up > 0 ? 1 : 0) : Vk == Right ? 3 : 2); if (Nav.Has()) Focus = Nav.Items[Nav.Focused].Payload; bKeys = true; return true; }
	if (In) { if (Vk == Enter || Vk == PadEnter) { EnterIn(Focus); return true; } if (Vk == Space) return false; const FString Was = In->Value; In->bFocused = true; In->KeyClip(Vk, bShift, bCtrl); if (In->Value != Was) Typed(Focus); return true; } if (!Presses(Vk) || At < 0 || !All[At].Button.bActive) return false; bKeys = true; MCUi_Click(); Press(Focus, bShift ? -1 : 1); return true;
}
void FMCFormPage::Char(TCHAR C) { if (FMCEditBox* In = Focus >= 0 && C >= ' ' && C != 127 ? BoxOf(Focus) : nullptr) { const FString Was = In->Value; In->bFocused = true; In->Char(C); if (In->Value != Was) Typed(Focus); } }
void FMCFormPage::Wheel(double Mx, double My, double By) { if (By != 0) for (const FPart& P : Parts()) if (const FMCButton& B = P.Button; B.bActive && Turns(P.Id) && Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H) { Press(P.Id, By > 0 ? -1 : 1); return; } }

void FMCTabBar::Draw(FMCGuiList& L, const TArray<FMCRichText>& Names, int32 On, int32 Mx, int32 My, double NowMs) const
{
	const TCHAR* const Line = TEXT("textures/gui/header_separator.png"); const int32 Hot = At(Mx, My), Tw = W(), X0 = X(); L.Texture(Line, 0, 22, 0, 0, X0, 2, 32, 2); L.Texture(Line, X0 + Num * Tw, 22, 0, 0, GuiW, 2, 32, 2); for (int32 I = 0; I < Num; ++I)
	{
		const int32 Tx = X0 + I * Tw; const bool bOn = I == On; L.Sprite(FString(TEXT("widget/tab")) + (bOn ? TEXT("_selected") : TEXT("")) + (I == Hot ? TEXT("_highlighted") : TEXT("")), Tx, 0, Tw, 24); if (bOn) { L.Texture(TEXT("textures/gui/menu_background.png"), Tx + 2, 2, 0, 0, Tw - 4, 22, 32, 32); const int32 Under = FMath::Min(L.WidthOf(Names[I]), Tw - 4); L.Fill(Tx + (Tw - Under) / 2, 22, Tx + (Tw + Under) / 2, 23, -1); } MCScrollingLabel(L, Names[I], Tx + Tw / 2, Tx + 1, Tx + Tw - 1, bOn ? 0 : 3, 24, NowMs);
	}
}
