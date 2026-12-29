#include "Gui/MCEditBox.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCIme.h"
#include "Gui/MCTextEdit.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Net/MCServerPacks.h"

namespace
{
constexpr double Quickly = 250; // ms between two clicks that belong together
struct FMouse { double X = 0, Y = 0, Ms = -1000; uint32 Serial = 0; bool bDown = false, bSlate = false, bTwice = false; } Mouse; // the last press; bSlate: Slate knows of it, else only the game does
struct FGrab { const void* Of = nullptr; double Ms = 0, X = 0, Y = 0; bool bHeld = false, bSeen = false; } Grab; struct FBar { const void* Of = nullptr; uint32 Serial = 0; double Y = 0; } BarGrab;
double Now() { return FPlatformTime::Seconds() * 1000; }
bool SlateDown() { return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton); }
}

bool FMCBoxInput::Alt() { return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsAltDown(); }
bool FMCBoxInput::Shift() { return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown(); }
void FMCBoxInput::Pressed(double X, double Y) { const double T = Now(); Mouse = { X, Y, T, Mouse.Serial + 1, true, SlateDown(), T - Mouse.Ms < Quickly }; }
uint32 FMCBoxInput::PressAt(double& X, double& Y) { X = Mouse.X; Y = Mouse.Y; return Mouse.Serial; }
bool FMCBoxInput::Twice() { return Mouse.bTwice; }
bool FMCBoxInput::Held()
{
	if (!Mouse.bDown) return false; if (Mouse.bSlate) return Mouse.bDown = SlateDown(); const UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; return Mouse.bDown = PC && PC->IsInputKeyDown(EKeys::LeftMouseButton);
}
bool FMCBoxInput::PressedIn(double X0, double Y0, double X1, double Y1) { return Held() && Mouse.X >= X0 && Mouse.Y >= Y0 && Mouse.X < X1 && Mouse.Y < Y1; }
bool FMCBoxInput::Press(const void* Box) { const double T = Now(); const bool bTwice = Grab.Of == Box && T - Grab.Ms < Quickly; Grab = { Box, T, Mouse.X, Mouse.Y, true, Mouse.bDown }; return bTwice; }
bool FMCBoxInput::Dragged(const void* Box, const FMCGuiList& L, double& X, double& Y)
{
	if (!Grab.bHeld || Grab.Of != Box) return false; if (!Held()) { Grab.bHeld = false; return false; } double Mx, My; if (!MCGui_MouseNow(Mx, My)) return false; const bool bMoved = Grab.bSeen && (Mx != Grab.X || My != Grab.Y); Grab.bSeen = true; Grab.X = Mx; Grab.Y = My; const double Sx = L.Scale, Sy = L.ScaleY != 0 ? L.ScaleY : Sx; X = Sx != 0 ? (Mx - L.OX) / Sx : Mx; Y = Sy != 0 ? (My - L.OY) / Sy : My; return bMoved;
}
void FMCBoxInput::Bar(const void* Area, double& Scroll, int32 BarX, int32 Y, int32 H, int32 MaxScroll, int32 ScrollerH, int32 BarW)
{
	double Mx, My; if (MaxScroll <= 0 || !Held() || !MCGui_MouseNow(Mx, My)) return; if (BarGrab.Serial != Mouse.Serial) { if (Mouse.X < BarX || Mouse.X > BarX + BarW || Mouse.Y < Y || Mouse.Y >= Y + H) return; BarGrab = { Area, Mouse.Serial, Mouse.Y }; } if (BarGrab.Of != Area || My == BarGrab.Y) return;
	Scroll = My < Y ? 0 : My > Y + H ? MaxScroll : FMath::Clamp(Scroll + (My - BarGrab.Y) * MaxScroll / FMath::Max(1, H - ScrollerH), 0.0, (double)MaxScroll); BarGrab.Y = My;
}

static bool IsSpace(TCHAR C) { return C == TEXT(' '); }
int32 FMCEditBox::Wide(const FString& S) const { return Width ? Width(S) : MCGui_Width(MCPlainText(S)); }
int32 FMCEditBox::ShownEnd() const { return MCTextEdit::Fit(Value, FMath::Min(DisplayPos, Value.Len()), Value.Len(), Room(), [this](const FString& S) { return Wide(S); }); }
int32 FMCEditBox::At(double MouseX) const { return MCTextEdit::Fit(Value, DisplayPos, Value.Len(), FMath::Min(FMath::FloorToInt32(MouseX) - TextX(), Room()), [this](const FString& S) { return Wide(S); }); }
void FMCEditBox::Show(int32 Pos) // scrolls until this place can be seen; at the left edge a whole box back
{
	DisplayPos = FMath::Min(DisplayPos, Value.Len()); const int32 End = ShownEnd(); if (Pos == DisplayPos) { int32 At = Value.Len(); float Left = Room(); while (At > 0) { const int32 Before = MCTextEdit::Step(Value, At, -1); Left -= Wide(Value.Mid(Before, At - Before)); if (Left < 0) break; At = Before; } DisplayPos -= Value.Len() - At; } if (Pos > End) DisplayPos += Pos - End; else if (Pos <= DisplayPos) DisplayPos = Pos; DisplayPos = FMath::Clamp(DisplayPos, 0, Value.Len());
}
void FMCEditBox::Go(int32 Pos, bool bMarks) { Cursor = FMath::Clamp(Pos, 0, Value.Len()); Show(Cursor); if (!bMarks) { Highlight = Cursor; Show(Cursor); } }
void FMCEditBox::Insert(const FString& Text)
{
	const int32 A = FMath::Min(Cursor, Highlight), B = FMath::Max(Cursor, Highlight), Free = MaxLength - Value.Len() + B - A; if (Free <= 0) return; const FString New = MCTextEdit::Cut(MCTextEdit::Clean(Text, false), Free); Value = Value.Left(A) + New + Value.Mid(B); Go(A + New.Len(), false);
}
void FMCEditBox::Erase(int32 To) { if (Highlight == Cursor) Highlight = To; if (Highlight != Cursor) { const int32 A = FMath::Min(Cursor, Highlight), B = FMath::Max(Cursor, Highlight); Value.RemoveAt(A, B - A); Go(A, false); } }
void FMCEditBox::Char(TCHAR C) { if (!MCPacks_OverlayUp() && bFocused && bEditable && bCanChangeValue && MCTextEdit::Allowed(C) && !(C == TEXT(' ') && SelectionFrame && GFrameCounter - SelectionFrame <= 1)) Insert(FString().AppendChar(C)); }
void FMCEditBox::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	using namespace MCTextEdit; if (!bFocused) return; if (!bCanChangeValue) { TakeSelection(Vk == 32 || Vk == Return || Vk == 40 || Vk == 44 || Vk == 88); return; } // Enter and Space, by either numbering
	auto Next = [&](bool bBack) { return bCtrl ? Word(Value, Cursor, bBack, IsSpace) : Step(Value, Cursor, bBack ? -1 : 1); };
	switch (Vk) { case Backspace: if (bEditable) Erase(Next(true)); return; case Delete: if (bEditable) Erase(Next(false)); return; case Home: Go(0, bShift); return; case End: Go(Value.Len(), bShift); return; case Right: Go(Next(false), bShift); return; case Left: Go(Next(true), bShift); return; default: break; } if (!bCtrl || bShift || FMCBoxInput::Alt()) return;
	if (Vk == KeyA) { Go(Value.Len(), false); Highlight = 0; Show(0); } else if (Vk == KeyC) Clipboard = Marked(); else if (Vk == KeyV && bEditable) Insert(Clipboard); else if (Vk == KeyX) { Clipboard = Marked(); if (bEditable) Erase(Highlight); }
}
void FMCEditBox::KeyClip(int32 Vk, bool bShift, bool bCtrl) { using namespace MCTextEdit; FString Clip; if (Vk == KeyV) FPlatformApplicationMisc::ClipboardPaste(Clip); Key(Vk, bShift, bCtrl, Clip); if ((Vk == KeyC || Vk == KeyX) && Clip.Len()) FPlatformApplicationMisc::ClipboardCopy(*Clip); } // with the clipboard of the computer
bool FMCEditBox::Press(const FKey& K, bool bShift, bool bCtrl)
{
	using namespace MCTextEdit; const TPair<FKey, int32> Moves[] = { { EKeys::BackSpace, Backspace }, { EKeys::Delete, Delete }, { EKeys::Home, Home }, { EKeys::End, End }, { EKeys::Right, Right }, { EKeys::Left, Left } }, Marks[] = { { EKeys::A, KeyA }, { EKeys::C, KeyC }, { EKeys::V, KeyV }, { EKeys::X, KeyX } };
	int32 Vk = 0; for (const auto& M : Moves) if (K == M.Key) Vk = M.Value; if (bCtrl) for (const auto& M : Marks) if (K == M.Key) Vk = M.Value; if (!Vk) return false; KeyClip(Vk, bShift, bCtrl); return true;
}
bool FMCEditBox::TakeSelection(bool bSelection) { if (!bSelection || !NavMode()) return false; bCanChangeValue = true; SelectionFrame = GFrameCounter; return true; }
void FMCEditBox::Drag(double MouseX) { Go(At(MouseX), true); }
void FMCEditBox::Click(double MouseX, bool bShift, bool bDouble)
{
	bCanChangeValue = true; if (bFocused) bWasFocused = true; const int32 P = At(MouseX); if ((FMCBoxInput::Press(this) && !bShift) || bDouble) { Go(MCTextEdit::Word(Value, P, true, IsSpace), false); Go(MCTextEdit::Word(Value, P, false, IsSpace), true); } else Go(P, bShift || FMCBoxInput::Shift()); // twice marks a word
}
void FMCEditBox::Draw(FMCGuiList& L, double NowMs) const
{
	FMCEditBox& Me = const_cast<FMCEditBox&>(*this); if (bFocused != bWasFocused) { bWasFocused = bFocused; if (bFocused) Me.FocusedMs = NowMs; Me.bCanChangeValue = !bFocused || !GMCArrowNavFrame || GFrameCounter - GMCArrowNavFrame > 2; } if (DrawnW != W) { if (DrawnW) { Me.DisplayPos = 0; Me.Show(Cursor); } Me.DrawnW = W; } // after the window has changed the text shows from its start again
	if (double Mx, My; FMCBoxInput::Dragged(this, L, Mx, My) && bFocused) Me.Drag(Mx); if (bBordered) L.Sprite(bFocused ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), X, Y, W, H);
	constexpr int32 Locked = 0xFF707070, Pale = 0xFF808080, Dark = 0xFF555555, White = -1, Blue = 0xFF0000FF; const int32 Ink = bEditable ? TextColor : Locked, Tx = TextX(), Ty = bBordered ? Y + (H - 8) / 2 : Y, Shown = ShownEnd(); const bool bWrites = bFocused && bCanChangeValue, bSeen = Cursor >= DisplayPos && Cursor <= Shown, bInside = Cursor < Value.Len() || Value.Len() >= MaxLength;
	auto Look = [&](int32 A, int32 B) { const FString S = Value.Mid(A, B - A); for (const auto& F : Formatters) if (FMCRichText R = F(S, A); R.Num()) return R; return MCPlainText(S); }; int32 At = Tx, Bar = Cursor > Shown ? Tx + W : Tx; if (Shown > DisplayPos) { const FMCRichText R = Look(DisplayPos, bSeen ? Cursor : Shown); L.String(R, At, Ty, Ink, true).bLogical = true; At += L.WidthOf(R) + 1; } if (bSeen) { if (bInside) --At; Bar = At; }
	if (bSeen && Cursor < Shown) L.String(Look(Cursor, Shown), At, Ty, Ink, true).bLogical = true; if (Shown == DisplayPos && !Hint.IsEmpty() && !bWrites) L.String(MCPlainText(Hint), At, Ty, Dark); if (!bInside && !Suggestion.IsEmpty()) L.String(MCPlainText(Suggestion), Bar - 1, Ty, Pale, true).bLogical = true;
	if (const int32 Other = FMath::Clamp(Highlight, DisplayPos, Shown); Other != Cursor) { const int32 A = FMath::Min(Bar, X + W), B = FMath::Min(Tx + Wide(Value.Mid(DisplayPos, Other - DisplayPos)) - 1, X + W); for (const int32 C : { White, Blue }) L.Fill(A, Ty - 1, B, Ty + 10, C); } if (!bWrites || !bSeen || MCIme_At(L, Bar, Ty) || !MCTextEdit::Blink(NowMs - FocusedMs)) return; // letters are turned inside out where they are marked
	if (bInside) L.Fill(Bar, Ty - 1, Bar + 1, Ty + 10, Ink); else L.String(MCPlainText(TEXT("_")), Bar, Ty, Ink, true);
}
