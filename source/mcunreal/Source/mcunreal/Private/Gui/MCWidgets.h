// Buttons, sliders and lines of text that the pages are made of, and the click they make.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// ---- how a widget looks
inline FString MCWidgetSprite(bool bOn, bool bLit, const FString& On, const FString& Off, const FString& OnLit, const FString& OffLit) { return bLit ? (bOn ? OnLit : OffLit) : bOn ? On : Off; }
inline FString MCButtonSprite(bool bOn, bool bLit) { return !bOn ? TEXT("widget/button_disabled") : bLit ? TEXT("widget/button_highlighted") : TEXT("widget/button"); }
inline FMCRichText MCWidgetLabel(FMCRichText T, bool bOn) { if (!bOn) for (FMCTextRun& Piece : T) if (!Piece.bHasColor) { Piece.bHasColor = true; Piece.Color = 0xA0A0A0; } return T; } // grey when nobody can press it
inline int32 MCFadeWhite(double Seen) { return (int32)(0x01010101u * (uint32)FMath::Clamp(FMath::FloorToInt32(Seen * 255), 0, 255) | 0xFF000000u); }
void MCScrollingLabel(FMCGuiList& L, const FMCRichText& T, int32 Middle, int32 Left, int32 Right, int32 Top, int32 Bottom, double NowMs);
inline void MCScrollingLabelOverContents(FMCGuiList& L, const FMCRichText& T, int32 X, int32 Y, int32 W, int32 H, int32 Rim, double NowMs) { MCScrollingLabel(L, T, X + W / 2, X + Rim, X + W - Rim, Y, Y + H, NowMs); }

// ---- the click: it sounds when a press has hit something that has not made a sound itself
struct FMCPressSound
{
	static inline FMCPressSound* Now = nullptr; FMCPressSound* const Outer; bool bHit = false, bDone;
	explicit FMCPressSound(bool bLeft) : Outer(Now), bDone(!bLeft) { Now = this; } ~FMCPressSound(); UE_NONCOPYABLE(FMCPressSound);
};
inline void MCUi_Mark() { if (FMCPressSound* P = FMCPressSound::Now) P->bHit = true; } void MCUi_Click(); void MCUi_SliderRelease(struct FMCSlider& S); // Click: right now, and the press that goes on stays silent

// ---- widgets
struct FMCWidget // a rectangle with words that can have the keys (Focused) and be out of use (not Active)
{
	int32 X = 0, Y = 0, W = 200, H = 20, Id = 0; bool bActive = true, bVisible = true, bFocused = false, bKeyboard = false; FMCRichText Text; // bKeyboard: keys were used last, so the mouse lights up nothing
	bool Under(double Mx, double My) const { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; } bool Takes(double Mx, double My) const { return bVisible && bActive && Under(Mx, My); }
};
struct FMCButton : FMCWidget
{
	FString TooltipKey; FMCRichText TooltipText; int32 TooltipDelayMs = 0; double Alpha = 1; // the text goes before the key
	bool Hit(double Mx, double My) const { const bool bHit = Takes(Mx, My); if (bHit) MCUi_Mark(); return bHit; } void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
};
void MCWidgetTooltip(FMCGuiList& L, const FMCButton& B, double Mx, double My, double NowMs, int32 GuiW, int32 GuiH);
struct FMCSlider : FMCWidget
{
	double Value = 0; bool bCanChangeValue = false, bDragging = false; // from 0 to 1; the arrow keys move it
	bool Hit(double Mx, double My) const { return Takes(Mx, My); } void Click(double Mx); void Drag(double Mx); void Release(); void SetValue(double To); void SetFocused(bool bNew, bool bAtOnce); bool KeyPress(bool bEnter, bool bLeft, bool bRight); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; // by the mouse or Tab, the arrows work without Enter first
};
struct FMCTextLine { int32 X = 0, Y = 0, W = 0, H = 9; FMCRichText Text; void Draw(FMCGuiList& L) const; }; // cut off with "..." when it is too long
