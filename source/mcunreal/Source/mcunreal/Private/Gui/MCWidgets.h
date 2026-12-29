// MCWidgets.h: buttons, sliders and labels of the menus, and the sounds they make.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

inline FString MCWidgetSprite(bool bEnabled, bool bFocused, const FString& Enabled, const FString& Disabled, const FString& EnabledFocused, const FString& DisabledFocused)
{
	if (bEnabled) return bFocused ? EnabledFocused : Enabled;
	return bFocused ? DisabledFocused : Disabled;
}

inline FString MCButtonSprite(bool bActive, bool bHighlighted)
{
	return MCWidgetSprite(bActive, bHighlighted, TEXT("widget/button"), TEXT("widget/button_disabled"), TEXT("widget/button_highlighted"), TEXT("widget/button_disabled"));
}

inline FMCRichText MCWidgetLabel(const FMCRichText& T, bool bActive) { FMCRichText R = T; if (!bActive) for (FMCTextRun& N : R) if (!N.bHasColor) { N.bHasColor = true; N.Color = -6250336 & 0xFFFFFF; } return R; }

inline int32 MCFadeWhite(double A) { if (A >= 1.0) return -1; const int32 V = FMath::Clamp(FMath::FloorToInt(A * 255.0), 0, 255); return (int32)((uint32)0xFF000000 | ((uint32)V << 16) | ((uint32)V << 8) | (uint32)V); }

void MCScrollingLabel(FMCGuiList& L, const FMCRichText& Message, int32 CenterX, int32 Left, int32 Right, int32 Top, int32 Bottom, double NowMs);

inline void MCScrollingLabelOverContents(FMCGuiList& L, const FMCRichText& Message, int32 X, int32 Y, int32 W, int32 H, int32 Margin, double NowMs)
{
	MCScrollingLabel(L, Message, (X + Margin + X + W - Margin) / 2, X + Margin, X + W - Margin, Y, Y + H, NowMs);
}

struct FMCPressSound
{
	static inline FMCPressSound* Now = nullptr;
	FMCPressSound* Outer; bool bHit = false, bDone = false; // bDone: the sound has been played, or the caller plays it
	explicit FMCPressSound(bool bLeft) : Outer(Now), bDone(!bLeft) { Now = this; }
	~FMCPressSound();
	FMCPressSound(const FMCPressSound&) = delete; FMCPressSound& operator=(const FMCPressSound&) = delete;
};
inline void MCUi_Mark() { if (FMCPressSound::Now) FMCPressSound::Now->bHit = true; }
void MCUi_Click();                              // plays ui.button.click now; the press that is going on plays no other
void MCUi_SliderRelease(struct FMCSlider& S);

struct FMCButton
{
	int32 X = 0, Y = 0, W = 200, H = 20;
	FMCRichText Text;
	bool bActive = true, bVisible = true, bFocused = false; // active (AW:37), visible (AW:38), focused (AW:41)
	bool bKeyboard = false; // last input was the keyboard: the focus highlights, not the mouse
	int32 Id = 0; // caller's widget id
	FMCRichText TooltipText; // a tooltip with styles, used in place of TooltipKey
	FString TooltipKey;
	int32 TooltipDelayMs = 0; // setTooltipDelay (AW:87-89) -> holder.delay.toMillis() (holder:17, 21-23); 0 = Duration.ZERO (holder:17)
	double Alpha = 1.0;
	// mouseClicked's isActive() && areCoordinatesInRectangle (AW:122-125, 321-323); isActive = visible && active (AW:232-235); the input-type check (AW:174) has no state here.
	bool Hit(double Mx, double My) const { if (!bVisible || !bActive || Mx < X || My < Y || Mx >= X + W || My >= Y + H) return false; MCUi_Mark(); return true; }
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
};

void MCWidgetTooltip(FMCGuiList& L, const FMCButton& B, double Mx, double My, double NowMs, int32 GuiW, int32 GuiH);

// The keyboard highlight of a screen that builds its buttons while it draws: isHighlighted (AW:223-230) is the focus while the keyboard was used last, else the mouse.
struct FMCKeyHighlight
{
	bool bOn = false; int32 X = -1, Y = -1; double Mx = 0, My = 0; // the focused widget; the mouse when the key came
	void Key(int32 InX, int32 InY, double InMx, double InMy) { bOn = true; X = InX; Y = InY; Mx = InMx; My = InMy; }
	void Mouse(double NewMx, double NewMy) { if (bOn && FMath::Abs(NewMx - Mx) + FMath::Abs(NewMy - My) > 3.0) bOn = false; } // the mouse is in use again once it has really moved
	void Mark(FMCButton& B) const { B.bKeyboard = bOn; B.bFocused = bOn && B.X == X && B.Y == Y; }
};

struct FMCSlider
{
	int32 X = 0, Y = 0, W = 200, H = 20; // geometry, DEFAULT_HEIGHT 20 (ASB:24)
	FMCRichText Text; // message (AW:35)
	bool bActive = true, bVisible = true, bFocused = false; // active (AW:37), visible (AW:38), focused (AW:41)
	int32 Id = 0; // caller's widget id
	double Value = 0; // value (ASB:27)
	bool bCanChangeValue = false; // canChangeValue (ASB:28)
	bool bDragging = false; // dragging (ASB:29)
	bool bKeyboard = false;
	// Same rectangle test as FMCButton::Hit (AW:122-125, 321-323).
	bool Hit(double Mx, double My) const { return bVisible && bActive && Mx >= X && My >= Y && Mx < X + W && My < Y + H; }
	void SetValue(double NewValue);                            // ASB:129-137
	void SetFocused(bool bNewFocused, bool bMouseOrTab);       // ASB:93-103; input type has no state here, the caller passes MOUSE/KEYBOARD_TAB as bMouseOrTab
	void Click(double Mx);                                     // onClick ASB:87-90 -> setValueFromMouse ASB:125-127
	void Drag(double Mx);                                      // mouseDragged -> onDrag ASB:154-161, 139-143
	bool KeyPress(bool bSelection, bool bLeft, bool bRight);   // keyPressed ASB:106-123; isSelection = Enter/Space
	void Release();                                            // onRelease ASB:149-153
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
};

struct FMCTextLine
{
	int32 X = 0, Y = 0, W = 0, H = 9;
	FMCRichText Text;
	int32 MaxWidth = 0; // maxWidth (SW:9); <= 0 means use the widget width (SW:61)
	bool bScrolling = false; // TextOverflow SCROLLING; default CLAMPED (SW:12, 66-73)
	bool bCentered = false;
	void Draw(FMCGuiList& L, double NowMs) const;
};