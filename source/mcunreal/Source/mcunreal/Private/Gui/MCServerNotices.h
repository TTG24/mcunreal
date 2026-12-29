// MCServerNotices.h — Q182: the multiplayer warning screens. Sources (c264/net/minecraft/client/gui/screens/multiplayer/):
// WarningScreen.java (WS), SafetyScreen.java (SS), CodeOfConductScreen.java (CCS), ServerReconfigScreen.java (SRS),
// RestrictionsScreen.java (RS). Layout numbers cross-checked against FMCWarningScreen (Gui/MCDialogWait.cpp:39-73) and
// the dialog body scroll (Gui/MCDialogLayout.cpp:283-295).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

// SafetyScreen (SS:11-42) over WarningScreen: title multiplayerWarning.header BOLD (SS:12), message
// multiplayerWarning.message (SS:13), check multiplayerWarning.check coloured -2039584 (SS:14); footer buttons
// GUI_PROCEED / GUI_BACK, 150 wide, horizontal spacing 8 (SS:25-34).
struct FMCMultiplayerWarning
{
	int32 GuiW = 427, GuiH = 240;
	FMCRichText Title, Message, CheckLabel; // the three constants of SS:12-14, set by Open
	bool bChecked = false;                  // stopShowing.selected (WS:18), toggled by clicking the checkbox (Checkbox.java:74-77)
	FMCButton ProceedButton, BackButton;    // GUI_PROCEED (SS:26) / GUI_BACK (SS:34); Button.Builder defaults 150x20 (Button.java:60-61)
	TFunction<void(bool)> Accept;           // proceed: accept(stopShowing.selected()) (SS:27)
	TFunction<void()> Proceed;              // then skipMultiplayerWarning = true + options.save() + setScreen(JoinMultiplayerScreen(previous)) (SS:28-32)
	TFunction<void()> Back;                 // back button / escape -> onClose -> setScreen(previous) (SS:34,39-41)

	void Open(int32 W, int32 H);             // labels from lang, buttons 150x20 (SS:12-14,26,34); keeps the callbacks
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	double Scroll = 0; bool bScrolling = false; // the message box scrolls when it is taller than the screen - 100
	bool Wheel(double Mx, double My, double ScrollY);
	void Drag(double My, double DY);
	void Release() { bScrolling = false; }
	bool Click(int32 Mx, int32 My);          // checkbox first (WS:44-48), then the buttons (SS:26,34); the clicked widget takes the focus (ContainerEventHandler.java:47-52)
	bool Key(int32 Vk, bool bShift = false); // Screen.keyPressed (Screen.java:134-165): escape 41 -> Back (SS:39-41), Tab/arrows move the focus, enter/space press the focused button
	int32 FocusIdx = -1;                     // focused child: 0 title (never), 1 message, 2 checkbox, 3 proceed, 4 back; -1 none (Screen.focused, AbstractContainerEventHandler.java:6)
	bool bKeyboard = false;                  // last input was the keyboard: the focus highlights, not the mouse (AbstractWidget.java:223-230), set by Key
};

// CodeOfConductScreen (CCS:16-71) over WarningScreen: title multiplayer.codeOfConduct.title BOLD (CCS:17), message =
// the literal codeOfConductText (CCS:34-36), check multiplayer.codeOfConduct.check (CCS:18); footer buttons
// GUI_ACKNOWLEDGE / GUI_DISCONNECT (CCS:41-42). shouldCloseOnEsc false (CCS:60-62).
struct FMCCodeOfConductScreen
{
	int32 GuiW = 427, GuiH = 240;
	FMCRichText Title, CheckLabel;           // CCS:17-18, set by Open; Message is the caller's literal codeOfConductText (CCS:35)
	FMCRichText Message;
	bool bChecked = false;                   // stopShowing.selected (WS:18), read by onResult (CCS:49)
	FMCButton AcknowledgeButton, DisconnectButton; // GUI_ACKNOWLEDGE / GUI_DISCONNECT (CCS:41-42), 150x20 (Button.java:60-61)
	TFunction<void(bool)> Accept;            // acknowledge -> onResult(true), disconnect -> onResult(false) (CCS:41-42); onResult runs the consumer then the serverData bookkeeping with bChecked (CCS:46-57)

	void Open(int32 W, int32 H);             // title/check/button labels from lang (CCS:17-18,41-42); keeps Message and the callbacks
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	double Scroll = 0; bool bScrolling = false; // the message box scrolls when it is taller than the screen - 100
	bool Wheel(double Mx, double My, double ScrollY);
	void Drag(double My, double DY);
	void Release() { bScrolling = false; }
	bool Click(int32 Mx, int32 My);          // the clicked widget takes the focus (ContainerEventHandler.java:47-52)
	bool Key(int32 Vk, bool bShift = false); // Screen.keyPressed (Screen.java:134-165); escape does nothing: shouldCloseOnEsc false (CCS:60-62), Tab/arrows move the focus, enter/space press the focused button
	int32 FocusIdx = -1;                     // focused child: 0 title (never), 1 message, 2 checkbox, 3 acknowledge, 4 disconnect (CCS:17-18,34,41-42)
	bool bKeyboard = false;                  // last input was the keyboard: the focus highlights, not the mouse (AbstractWidget.java:223-230)
};

// ServerReconfigScreen (SRS:13-61): title from the constructor (SRS:20-23); vertical LinearLayout spacing 0 with
// cell padding 10 (SRS:32; LinearLayout.java:11-13,13; GridLayout.java:13-14), centred by the FrameLayout (SRS:43-45):
// title StringWidget (h 9) then the disconnect button, inactive until delayTicker reaches DISCONNECT_TIME 600 (SRS:14,36,48-53).
// shouldCloseOnEsc false (SRS:26-28).
struct FMCServerReconfigScreen
{
	int32 GuiW = 427, GuiH = 240;
	FMCRichText Title;                       // super(title) (SRS:22), set by the caller
	int32 DelayTicker = 0;                   // delayTicker (SRS:17), advanced by Tick
	FMCButton DisconnectButton;              // GUI_DISCONNECT (SRS:35), 150x20 (Button.java:60-61), bActive false until the delay passes (SRS:36)
	TFunction<void()> Disconnect;            // connection.disconnect(ConnectScreen.ABORT_CONNECTION) (SRS:35)

	void Open(int32 W, int32 H);             // label menu.disconnect, width 150, active false (SRS:34-36); keeps Title and the callback
	void Tick();                             // delayTicker++, at 600 the button becomes active (SRS:48-53); the connection tick is the caller's (SRS:55-59)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);          // the clicked widget takes the focus (ContainerEventHandler.java:47-52)
	bool Key(int32 Vk, bool bShift = false); // Screen.keyPressed (Screen.java:134-165); escape does nothing: shouldCloseOnEsc false (SRS:26-28), Tab/arrows move the focus, enter/space press the focused button
	int32 FocusIdx = -1;                     // focused child: 0 title (never), 1 the disconnect button (SRS:32-36)
	bool bKeyboard = false;                  // last input was the keyboard: the focus highlights, not the mouse (AbstractWidget.java:223-230)
};

// RestrictionsScreen (RS:26-122): HeaderAndFooterLayout header 33 / footer 33 / contentMarginTop 30 (RS:31;
// HeaderAndFooterLayout.java:11-12); body = vertical LinearLayout spacing 0 (RS:43; LinearLayout.java:11-13) in a
// ScrollableLayout defaultSettings(10), scrollbar spacing 4, reserve BOTH (RS:82; ScrollableLayout.java:22,34,95-99):
// per restriction a FocusableTextWidget width 250 (RS:45,50-57; FocusableTextWidget.java:117-129) and, when the
// restriction has an action, a button width 200 (RS:58-61); a 10x10 spacer when any restrictions exist (RS:64-66);
// then the joined permission status text widget (RS:68-81). Footer: XBOX_SETTINGS + GUI_DONE, 150 wide, spacing 8 (RS:84-88).
struct FMCRestrictionsScreen
{
	struct FRow { FMCRichText Display; FMCRichText ActionTitle; bool bHasAction = false; }; // one restrictions() entry: display red+bold (RS:51), optional action title (RS:58-61)
	int32 GuiW = 427, GuiH = 240;
	FMCRichText Title;                       // restrictions_screen.title (RS:27), set by Open
	TArray<FRow> Rows;                       // chatAbilities.restrictions(), filled by the caller (RS:46-62)
	FMCRichText PermissionStatus;            // joinLines of the four permission statuses: GREEN allowed / RED denied / YELLOW friends only (RS:68-73,93-109), filled by the caller
	bool bHasAnyRestrictions = false;        // chatAbilities.hasAnyRestrictions() -> the 10x10 spacer (RS:64-66)
	double ScrollAmount = 0;                 // ScrollableLayout scrollAmount (AbstractScrollArea.java:17)
	FMCButton SettingsButton, DoneButton;    // XBOX_SETTINGS / GUI_DONE (RS:86,88), 150x20 (Button.java:60-61)
	TFunction<void()> Back;                  // done button / escape -> onClose -> setScreen(previousScreen) (RS:88,112-114)
	TFunction<void()> OpenSettings;          // XBOX_SETTINGS -> PrivacyConfirmLinkScreen.confirmLinkNow(this, PRIVACY_AND_ONLINE_SETTINGS) (RS:86)
	TFunction<void(int32)> RunRowAction;     // action.runnable().accept(minecraft, previousScreen) with the row index (RS:58-61)

	void Open(int32 W, int32 H);             // title + footer labels from lang, buttons 150x20 (RS:27,86,88); keeps the rest
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);          // row and permission widgets take the focus on click (AW:122-137; CEH:47-52), then the row action buttons and the footer (RS:58-61,84-88)
	bool Wheel(double Mx, double My, double ScrollY); // mouseScrolled: scrollAmount - scrollY * scrollRate 10 (RS:82; AbstractScrollArea.java:28-35,144-146)
	bool Key(int32 Vk, bool bShift = false); // Screen.keyPressed (Screen.java:134-165): escape 41 -> Back (RS:112-114), Tab/arrows move the focus, enter/space press only the footer buttons; the rows are FocusableTextWidgets and consume no selection keys (FocusableTextWidget.java:150-160)
	int32 FocusIdx = -1;                     // focused child index in the visit order: 0 title (never), then the row widgets in Rows order, then the permission text, then the two footer buttons (HeaderAndFooterLayout.java:90-93)
	bool bKeyboard = false;                  // last input was the keyboard: the focus highlights, not the mouse (AbstractWidget.java:223-230)
};