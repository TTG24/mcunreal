// MCConfirmScreens.h — Q179: ConfirmScreen, ConfirmLinkScreen, AlertScreen, GenericWaitingScreen, NoticeWithLinkScreen
// (CL/gui/screens). GenericMessageScreen already exists in Gui/MCLoadingScreens.h:87. Layout numbers follow
// FMCWarningScreen in Gui/MCDialogWait.cpp:39-73 (the same ConfirmScreen LinearLayout).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCFocusNav.h" // Q401: FMCFocusNav — the vanilla Tab/arrow/Enter focus walk (Screen.java:134-165)

// ConfirmScreen (ConfirmScreen.java:15-109): title StringWidget + centred message (maxWidth width-50, maxRows 15) +
// yes/no button row (spacing 4, paddingTop 16), whole layout centred (:45-56,59-62). setDelay holds the buttons
// inactive until the ticker counts down (:76-89); escape only closes once delayTicker <= 0 (:97-108).
struct FMCConfirmScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title, Message;      // ctor args (:25-37)
	bool bInWorld = true;            // false = opened from the title pages (minecraft.level == null)
	FMCRichText YesText, NoText;     // yesButtonComponent / noButtonComponent, default GUI_YES / GUI_NO (:26)
	FMCButton YesButton, NoButton;   // default width 150 (Button.java:60-61; ConfirmScreen.java:72-73)
	int32 DelayTicker = 0;           // delayTicker (:22), 0 = no delay pending
	TFunction<void(bool)> Callback;  // BooleanConsumer (:23); yes -> true (:72), no -> false (:73), escape -> false (:99)
	FMCFocusNav Nav;                 // Q401: yes (payload 0) / no (payload 1) rectangles + focus index; setDelay leaves the buttons inactive so Tab skips them (AW:164-170)
	bool bKeyboardNav = false;       // last input was the keyboard: the focused button draws highlighted (AW:223-230)

	void Open(int32 W, int32 H);     // size + default yes/no labels from gui.yes / gui.no (:26); keeps Callback; the focus starts empty
	void SetDelay(int32 Delay);      // setDelay (:76-80): ticker = delay, both buttons inactive
	void Tick();                     // tick (:82-89): --delayTicker == 0 -> both buttons active
	void SetInitialFocus();          // Screen.setInitialFocus (:175-183): opened by the keyboard -> a forward Tab marks the first active button
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift = false); // escape when DelayTicker <= 0 (hasPressedEscape :106-108); Tab 9/43, arrows, selection 40/44/88 (Screen.java:134-165)
};

// ConfirmLinkScreen (ConfirmLinkScreen.java:15-96) over ConfirmScreen: message = confirmMessage(trusted) + " " + url
// (:39-45), optional warning line "chat.link.warning" coloured -13108 when !trusted (:16,35,54-58), three 100-wide
// buttons open / copy / no (:61-68). The screen itself never opens the link; OnOpen is the caller's callback.accept(true).
struct FMCConfirmLinkScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title;               // ctor title (:25-27)
	FMCRichText Message;             // confirmMessage(trusted) + SPACE + literal url (:22,39-45)
	FString Url;                     // url (:18), copied to the clipboard by CopyToClipboard (:70-72)
	bool bTrusted = true;            // trusted ctor arg (:21); showWarning = !trusted (:35)
	FMCButton YesButton, CopyButton, NoButton; // all width 100 (:62-67)
	FMCRichText YesText, CopyText, NoText;     // yes = chat.link.open or gui.yes (:33), copy = chat.copy (CommonComponents.java:22), no = gui.cancel or gui.no (:22,26)
	TFunction<void()> OnOpen;        // yes button -> callback.accept(true) (:62)
	TFunction<void()> OnCopy;        // copy button -> copyToClipboard then callback.accept(false) (:63-66)
	TFunction<void()> OnNo;          // no button and escape -> callback.accept(false) (:67,97-104)
	FMCFocusNav Nav;                 // Q401: open (0) / copy (1) / no (2) rectangles + focus index (ConfirmLinkScreen.java:62-67)
	bool bKeyboardNav = false;       // last input was the keyboard (AW:223-230)

	void Open(int32 W, int32 H, const FString& InUrl, bool bInTrusted); // size, url, trusted, labels and message (:21-37); keeps the callbacks; the focus starts empty
	void CopyToClipboard() const;    // keyboardHandler.setClipboard(url.toString()) (:70-72)
	void SetInitialFocus();          // Screen.setInitialFocus (:175-183): opened by the keyboard -> a forward Tab marks the first active button
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift = false); // escape -> callback.accept(false) (:97-104); Tab/arrows/selection (Screen.java:134-165)
};

// AlertScreen (AlertScreen.java:11-58): centred title at y 70 (:50), message lines from y 90 lineHeight 9 (:51),
// one 150x20 button at y clamp(90 + lineCount * 9 + 12, height / 6 + 96, height - 24) (:40-43).
struct FMCAlertScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title, Message;      // ctor args (:19-29)
	FMCRichText OkText;              // okButton, default GUI_BACK (:20)
	bool bShouldCloseOnEsc = true;   // shouldCloseOnEsc field (:17,20,55-57)
	FMCButton OkButton;              // 150x20 at (width - 150) / 2 (:42-43)
	TFunction<void()> Callback;      // Runnable, button press (:15,43)
	TFunction<void()> OnClose;       // escape close (Screen.onClose); empty = the caller just closes
	FMCFocusNav Nav;                 // Q401: the single ok button (payload 0) + focus index (AlertScreen.java:43)
	bool bKeyboardNav = false;       // last input was the keyboard (AW:223-230)

	void Open(int32 W, int32 H);     // size + default ok label gui.back (:20); keeps Callback; the focus starts empty
	void SetInitialFocus();          // Screen.setInitialFocus (:175-183): opened by the keyboard -> a forward Tab marks the first active button
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift = false); // escape when bShouldCloseOnEsc (:55-57); Tab/arrows/selection (Screen.java:134-165)
};

// GenericWaitingScreen (GenericWaitingScreen.java:13-115): title centred at y 80, message from y 120 max width 360
// (:14-16,87-99), optional loading dots (:92-96, LoadingDotsText.java:4-10), one 150x20 button at
// min(120 + max(lineCount + 1, 5) * 9, height - 40) (:63-73), disabled for the first disableButtonTicks ticks (:76-84).
struct FMCGenericWaitingScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title, MessageText, ButtonLabel; // ctor args (:18-20)
	bool bShowLoadingDots = true;   // showLoadingDots (:17)
	bool bShowButton = true;        // showButton (:21)
	bool bCloseOnEscape = false;    // closeOnEscape (:22)
	bool bButtonActive = true;      // button.active, updated by Tick (:81-83)
	int32 DisableButtonTicks = 0;   // disableButtonTicks (:25)
	FMCButton Button;               // 150x20 (:65-66,71)
	TFunction<void()> ButtonCallback; // Runnable (:20), run by onClose (:107-109)
	FMCFocusNav Nav;                 // Q401: the button (payload 0) when shown + focus index; the disabled ticks leave it inactive so Tab skips it (AW:164-170)
	bool bKeyboardNav = false;       // last input was the keyboard (AW:223-230)

	// The three static factories (:27-39).
	static FMCGenericWaitingScreen CreateWaitingWithoutButton(const FMCRichText& InTitle, const FMCRichText& InMessage);   // (:27-29) dots, message, no button, no esc
	static FMCGenericWaitingScreen CreateWaiting(const FMCRichText& InTitle, const FMCRichText& InButtonLabel, const TFunction<void()>& InCallback); // (:31-33) dots, empty message, button
	static FMCGenericWaitingScreen CreateCompleted(const FMCRichText& InTitle, const FMCRichText& InMessage, const FMCRichText& InButtonLabel, const TFunction<void()>& InCallback); // (:35-39) no dots, 20 disabled ticks, esc

	void Open(int32 W, int32 H);     // size only; keeps the callbacks; the focus starts empty
	void Tick();                     // tick (:76-84)
	void SetInitialFocus();          // Screen.setInitialFocus (:175-183): opened by the keyboard -> a forward Tab marks the first active button
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift = false); // escape when closeOnEscape && button active (shouldCloseOnEsc :102-104) -> onClose (:107-109); Tab/arrows/selection (Screen.java:134-165)
};

// NoticeWithLinkScreen (NoticeWithLinkScreen.java:15-81): title + centred message (maxWidth width-50, no row cap) +
// three 120x20 buttons open / copy link / back in a row of spacing 5, rows spaced 10, layout centred (:27,44-70).
// Escape runs onClose (:78-80). The link is never opened here; OnOpen is the caller's Blaze3D.openUri (:54).
struct FMCNoticeWithLinkScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title, Message;      // ctor args (:24,29-34)
	FString Uri;                     // uri (:25), copied by the copy button (:56)
	FMCButton OpenButton, CopyButton, BackButton; // 120x20 (:51,54-60)
	FMCRichText OpenText, CopyText, BackText;     // chat.link.open / gui.copy_link_to_clipboard / gui.back (CommonComponents.java:21-23,18)
	TFunction<void()> OnOpen;        // open button (Blaze3D.openUri(uri), :54)
	TFunction<void()> OnBack;        // back button and onClose (:60,78-80)
	FMCFocusNav Nav;                 // Q401: open (0) / copy (1) / back (2) rectangles + focus index (NoticeWithLinkScreen.java:54-60)
	bool bKeyboardNav = false;       // last input was the keyboard (AW:223-230)

	void Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InMessage, const FString& InUri); // (:29-34) + labels; keeps the callbacks; the focus starts empty
	void CopyUri() const;            // keyboardHandler.setClipboard(uri.toString()) (:56)
	void SetInitialFocus();          // Screen.setInitialFocus (:175-183): opened by the keyboard -> a forward Tab marks the first active button
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift = false); // escape -> onClose (:78-80), shouldCloseOnEsc default true; Tab/arrows/selection (Screen.java:134-165)
};