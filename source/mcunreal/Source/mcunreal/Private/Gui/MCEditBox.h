// MCEditBox.h — Q32: single-line text field. Port of c264/net/minecraft/client/gui/components/EditBox.java (base widget;
// MultiLineEditBox/MultilineTextField are the multiline variants, not modelled by this struct) and TextCursorUtils.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// Fields mirror EditBox.java:41-62: Value (:41), MaxLength default 32 (:42), DisplayPos/Cursor/Highlight (:51-53),
// bBordered (:44), bEditable (:46), bFocused (setFocused :558-569), Suggestion (:56), FocusedMs = focusedTime (:61, ms).
// bCanChangeValue (:50, default true): isInEditMode = bFocused && bCanChangeValue (:581-583). A focus that came from an arrow key starts without it
// (nextFocusPath :571-578): no cursor, no typing, the arrows go on to the next widget; Enter, Space (:351-353) or a click (:407) turn it on, losing the focus as well (:564).
// Hint: setHint (:673-676) gives an unstyled hint the DARK_GRAY style (:38); empty = no hint (Java null).
// Width = font.width over a plain string. maxWidth (:43, default Integer.MAX_VALUE) is never lowered here, so
// canChangeValueTo (:112-119) always passes. centered/textShadow/etc. keep their defaults (:47-50).
struct FMCEditBox {
	FString Value;
	int32 X = 0, Y = 0, W = 0, H = 0, Cursor = 0, Highlight = 0, DisplayPos = 0, MaxLength = 32; // :41-53
	bool bBordered = true, bFocused = false, bEditable = true, bCanChangeValue = true;             // :44-50
	FString Suggestion, Hint;                                                                      // :56, :59
	double FocusedMs = 0;                                                                          // :61
	TFunction<int32(const FString&)> Width; // font.width
	int32 TextColor = -2039584;                                                                    // textColor (:54), setTextColor
	TArray<TFunction<FMCRichText(const FString&, int32)>> Formatters; // :58 formatters, addFormatter (:91-93); empty FMCRichText = Java null, try next (:501-508)

	void Char(TCHAR C);                                             // charTyped (EditBox.java:369-383)
	void Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); // keyPressed (EditBox.java:285-357); Vk = GLFW key/keycode (KeyEvent.java:16-18)
	void Click(double MouseX, bool bShift, bool bDouble = false);   // onClick (EditBox.java:406-413); MouseX screen-absolute like MouseButtonEvent.x(); bDouble -> selectWord (:397-403)
	void Drag(double MouseX);                                       // onDrag (EditBox.java:416-418); Draw calls it while the button that clicked the box is held, a screen need not
	bool NavMode() const { return bFocused && !bCanChangeValue; }   // focused by an arrow key and not in edit mode (:581-583): the screen navigates with every arrow
	bool TakeSelection(bool bSelection);                            // keyPressed :351-353 in that state: Enter/Space start the edit mode; true: the key is used up
	void Draw(FMCGuiList& L, double NowMs) const;                   // extractWidgetRenderState (EditBox.java:425-499); NowMs = Util.getMillis()
	int32 DrawnW = 0;                                               // the width at the last Draw: a box that became wider or narrower with the window shows its text from the start again, as the box that Java makes anew
	mutable bool bWasFocused = false;                               // the focus at the last Draw: setFocused/nextFocusPath (:558-578) run on its change, as the screens set bFocused directly
	uint64 SelectionFrame = 0;                                      // the frame TakeSelection used a key in: the space of that press is not typed
};

// Mouse and modifier state shared by the text fields (FMCEditBox, FMCMultiLineBox, the sign screen).
struct FMCBoxInput
{
	static bool Alt();                                              // hasAltDown: Ctrl+Alt (AltGr) is no shortcut (InputWithModifiers.java:66-79)
	static bool Shift();                                            // hasShiftDown
	static bool Press(const void* Box);                             // a click on Box: starts a possible drag; true: the second click within 250 ms (MouseHandler.java:98-102)
	static bool Dragged(const void* Box, const FMCGuiList& L, double& X, double& Y); // once a frame from Draw: the button is still held and the mouse moved; X/Y in L's pose
	static void Pressed(double X, double Y);                        // the player controller: the left button went down here (GUI pixels), before the screen gets the click
	static uint32 PressAt(double& X, double& Y);                    // where that was; the number of the press
	static bool Twice();                                            // that press was the second within 250 ms (MouseHandler.java:98-102); the screen knows whether the first was on it too
	static bool Held();                                             // the left button of that press is still down
	static bool PressedIn(double X0, double Y0, double X1, double Y1); // and the press was in this rectangle
	// updateScrolling, mouseDragged and onRelease of an AbstractScrollArea (:38-60, :70-77) for an area whose screen does not route drags: once a frame from Draw,
	// with the area's top, height, highest scroll and scroller height. The bar takes the press on both of its edges (:75-77).
	static void Bar(const void* Area, double& Scroll, int32 BarX, int32 Y, int32 H, int32 MaxScroll, int32 ScrollerH, int32 BarW = 6);
};