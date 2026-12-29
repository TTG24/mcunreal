// Screen widgets 1:1 from CL/gui/components: AbstractWidget, AbstractButton, Button (Plain), AbstractSliderButton, StringWidget, WidgetSprites, plus the scrolling label of ActiveTextCollector.defaultScrollingHelper.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// WidgetSprites.java:5,18-24 get(enabled, focused): enabled ? (focused ? enabledFocused : enabled) : (focused ? disabledFocused : disabled).
inline FString MCWidgetSprite(bool bEnabled, bool bFocused, const FString& Enabled, const FString& Disabled, const FString& EnabledFocused, const FString& DisabledFocused)
{
	if (bEnabled) return bFocused ? EnabledFocused : Enabled;
	return bFocused ? DisabledFocused : Disabled;
}

// AbstractButton.SPRITES (AbstractButton.java:18-22): WidgetSprites(widget/button, widget/button_disabled, widget/button_highlighted); the 3-arg ctor sets disabledFocused = disabled (WidgetSprites.java:14-16).
inline FString MCButtonSprite(bool bActive, bool bHighlighted)
{
	return MCWidgetSprite(bActive, bHighlighted, TEXT("widget/button"), TEXT("widget/button_disabled"), TEXT("widget/button_highlighted"), TEXT("widget/button_disabled"));
}

// WithInactiveMessage.defaultInactiveMessage (AbstractWidget.java:342-344): the label of an inactive widget, -6250336 where the text has no colour of its own.
inline FMCRichText MCWidgetLabel(const FMCRichText& T, bool bActive) { FMCRichText R = T; if (!bActive) for (FMCTextRun& N : R) if (!N.bHasColor) { N.bHasColor = true; N.Color = -6250336 & 0xFFFFFF; } return R; }

// ARGB.white(a) (Color.java): each RGB channel times a; alpha 1.0 -> -1. Used for widget sprites (AB:51, SWS:16-19)
// and, per run, for the faded label style (Screen.fadeWidgets Screen.java:414-420; Q276 onboarding).
inline int32 MCFadeWhite(double A) { if (A >= 1.0) return -1; const int32 V = FMath::Clamp(FMath::FloorToInt(A * 255.0), 0, 255); return (int32)((uint32)0xFF000000 | ((uint32)V << 16) | ((uint32)V << 8) | (uint32)V); }

// defaultScrollingHelper (ActiveTextCollector.java:62-87), reached via GuiGraphicsExtractor acceptScrolling with lineWidth = font.width(message), lineHeight = 9 (GGE:1477-1479). NowMs = Util.getMillis() (ATC:77).
void MCScrollingLabel(FMCGuiList& L, const FMCRichText& Message, int32 CenterX, int32 Left, int32 Right, int32 Top, int32 Bottom, double NowMs);

// AbstractWidget.extractScrollingStringOverContents (AbstractWidget.java:101-107): left = x + margin, right = x + w - margin, top = y, bottom = y + h; centerX = (left + right) / 2 int division (ATC:58-60). Margin is TEXT_MARGIN 2 for buttons/sliders (AB:17,40; ASB:23,75).
inline void MCScrollingLabelOverContents(FMCGuiList& L, const FMCRichText& Message, int32 X, int32 Y, int32 W, int32 H, int32 Margin, double NowMs)
{
	MCScrollingLabel(L, Message, (X + Margin + X + W - Margin) / 2, X + Margin, X + W - Margin, Y, Y + H, NowMs);
}

// AbstractWidget.playDownSound (AW:127-132, 181-183) for a whole mouse press: the click dispatch of the screens (FMCGameScreens::Click,
// HandleMenuClick) holds one of these; FMCButton::Hit marks it when the press is on an active button, the screens that test their rectangles
// themselves call MCUi_Mark, and the one ui.button.click plays at the end.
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
void MCUi_SliderRelease(struct FMCSlider& S);   // AbstractSliderButton.onRelease (:149-153): a slider clicks when it is let go

// Button.Plain (Button.java:120-138) over AbstractButton (AbstractButton.java:16-76) over AbstractWidget (AbstractWidget.java:30-362).
struct FMCButton
{
	int32 X = 0, Y = 0, W = 200, H = 20; // geometry; vanilla widths SMALL/DEFAULT/BIG = 120/150/200, DEFAULT_HEIGHT 20 (Button.java:12-15)
	FMCRichText Text; // message (AbstractWidget.java:35)
	bool bActive = true, bVisible = true, bFocused = false; // active (AW:37), visible (AW:38), focused (AW:41)
	bool bKeyboard = false; // last input was the keyboard: the focus highlights, not the mouse
	int32 Id = 0; // caller's widget id
	FMCRichText TooltipText; // a tooltip with styles, used in place of TooltipKey
	FString TooltipKey; // setTooltip (AW:83-85) via Tooltip.create(message) (Tooltip.java:59-61): lang key of the hover tooltip, empty = none (holder:41-43 tooltip null)
	int32 TooltipDelayMs = 0; // setTooltipDelay (AW:87-89) -> holder.delay.toMillis() (holder:17, 21-23); 0 = Duration.ZERO (holder:17)
	double Alpha = 1.0; // AbstractWidget.alpha (AW:39) set by Screen.fadeWidgets (Screen.java:414-420); 1.0 = no change (Q276 onboarding fade)
	// mouseClicked's isActive() && areCoordinatesInRectangle (AW:122-125, 321-323); isActive = visible && active (AW:232-235); the input-type check (AW:174) has no state here.
	bool Hit(double Mx, double My) const { if (!bVisible || !bActive || Mx < X || My < Y || Mx >= X + W || My >= Y + H) return false; MCUi_Mark(); return true; }
	// extractWidgetRenderState when visible (AW:58-71) -> Button.Plain.extractContents: default sprite + default label (Button.java:133-138).
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
};

// WidgetTooltipHolder.refreshTooltipForNextRenderPass (holder.java:33-68) + createTooltipPositioner (:70-78); tooltip lines from
// Tooltip.create (Tooltip.java:59-61) -> toCharSequence (:112-140), font.split(message, 170) (:142-144, MAX_WIDTH 170 :22).
// The TOOLTIP stratum draws over every widget, so the caller calls this after all Draw calls; NowMs = Util.getMillis().
// The holder's timing state (holder:16-19 displayStartTime/wasDisplayed) is kept per B.Id inside the function.
void MCWidgetTooltip(FMCGuiList& L, const FMCButton& B, double Mx, double My, double NowMs, int32 GuiW, int32 GuiH);

// The keyboard highlight of a screen that builds its buttons while it draws: isHighlighted (AW:223-230) is the focus while the keyboard was used last, else the mouse.
struct FMCKeyHighlight
{
	bool bOn = false; int32 X = -1, Y = -1; double Mx = 0, My = 0; // the focused widget; the mouse when the key came
	void Key(int32 InX, int32 InY, double InMx, double InMy) { bOn = true; X = InX; Y = InY; Mx = InMx; My = InMy; }
	void Mouse(double NewMx, double NewMy) { if (bOn && FMath::Abs(NewMx - Mx) + FMath::Abs(NewMy - My) > 3.0) bOn = false; } // the mouse is in use again once it has really moved
	void Mark(FMCButton& B) const { B.bKeyboard = bOn; B.bFocused = bOn && B.X == X && B.Y == Y; }
};

// AbstractSliderButton (AbstractSliderButton.java:18-158).
struct FMCSlider
{
	int32 X = 0, Y = 0, W = 200, H = 20; // geometry, DEFAULT_HEIGHT 20 (ASB:24)
	FMCRichText Text; // message (AW:35)
	bool bActive = true, bVisible = true, bFocused = false; // active (AW:37), visible (AW:38), focused (AW:41)
	int32 Id = 0; // caller's widget id
	double Value = 0; // value (ASB:27)
	bool bCanChangeValue = false; // canChangeValue (ASB:28)
	bool bDragging = false; // dragging (ASB:29)
	bool bKeyboard = false; // Minecraft.getLastInputType().isKeyboard(), set by the owner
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

// StringWidget (StringWidget.java:7-83) over AbstractStringWidget (AbstractStringWidget.java:13-82); active = false in the ctor (SW:24), height 9 like the ctors (SW:15).
struct FMCTextLine
{
	int32 X = 0, Y = 0, W = 0, H = 9;
	FMCRichText Text;
	int32 MaxWidth = 0; // maxWidth (SW:9); <= 0 means use the widget width (SW:61)
	bool bScrolling = false; // TextOverflow SCROLLING; default CLAMPED (SW:12, 66-73)
	bool bCentered = false; // draw centred instead of left (plain accept is TextAlignment.LEFT, ActiveTextCollector.java:30-32)
	void Draw(FMCGuiList& L, double NowMs) const;
};