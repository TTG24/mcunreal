// MCDialogScreen.h — Q148: server dialogs (CL/gui/screens/dialog/**). DialogScreen (DialogScreen.java:35-264) with
// SimpleDialogScreen / ButtonListDialogScreen / MultiButtonDialogScreen / ServerLinksDialogScreen / DialogListDialogScreen
// (DialogScreens.java:29-35), DialogControlSet.java, body handlers (body/DialogBodyHandlers.java) and input controls
// (input/InputControlHandlers.java), plus WaitingForResponseScreen.java and the DialogScreen.WarningScreen (ConfirmScreen).
// Layout is the Java layout system reduced to the numbers these screens produce: HeaderAndFooterLayout (header 33,
// footer 33 or 5, contentMarginTop 30, HeaderAndFooterLayout.java:10-12), LinearLayout/GridLayout/FrameLayout placement
// (GridLayout.java:25-89, FrameLayout.java:52-69, AbstractLayout.java:73-85) and ScrollableLayout (ScrollableLayout.java:91-103,
// scrollbar reserve 4 + 6 = 10, ScrollableLayout.java:22, AbstractScrollArea.java:12,148-150).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Net/MCDialog.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCMultiLineBox.h"

// One child of the body LinearLayout (DialogScreen.java:64-79, vertical, spacing 10), placed by Open.
struct FMCDlgChild
{
	enum EKind : uint8 { EK_Item, EK_Text, EK_EditBox, EK_MultiBox, EK_Checkbox, EK_Slider, EK_Cycle, EK_Buttons }; // body elements + input controls + the action-button grid; EK_ prefix avoids clashing with the Slider/Buttons members below
	int32 X = 0, Y = 0, W = 0, H = 0;
	bool bLabelOfNext = false; // labeledElement label (CommonLayouts.java:18-23): plain string, 4 px above the next child, left edges together
	EKind Kind = EK_Item;
	// Item (ItemBody.java:12-22 / ItemDisplayWidget.java:40-45): wire id from ItemId name, count, decorations.
	int32 ItemId = -1;
	int32 ItemCount = 1;
	bool bItemDecorations = true;
	bool bItemTooltip = false; // "show_tooltip" default true (ItemBody.java:17); the item tooltip shows when it is set (ItemDisplayWidget.java:53-56)
	int32 ItemYOff = 0; // item row with description: item centred vertically (DialogBodyHandlers.java:71-77)
	// Text (FocusableTextWidget.java:117-129): padding 4, centered (FocusableTextWidget.java:41), width = maxWidth.
	FMCRichText Contents;
	// EditBox (TextInput.java:188-193 single-line) / MultiBox (TextInput.java:174-187 multiline).
	FMCEditBox Edit;
	FMCMultiLineBox Multi;
	// Checkbox (BooleanInput.java:84-96): label inside the control (Checkbox.java:100-111).
	bool bChecked = false;
	FMCRichText CheckLabel;
	// Slider (NumberRangeHandler.SliderImpl, InputControlHandlers.java:114-155): message = computeLabel (:147-149).
	FMCSlider Slider;
	// Cycle (SingleOptionHandler, InputControlHandlers.java:158-167): displayState VALUE when !labelVisible (:163).
	int32 CycleIndex = 0;
	bool bCycleValueOnly = false;
	TArray<FMCMCDialogInput::FEntry> CycleEntries;
	FMCRichText CycleLabel;
	// Item body with a description: the row is item + FocusableTextWidget, spacing 2, item centred vertically
	// (DialogBodyHandlers.java:63-79); DescX/DescY are absolute once placed.
	bool bHasDesc = false;
	FMCRichText DescContents;
	int32 DescW = 200, DescX = 0, DescY = 0;
	// Buttons: packControlsIntoColumns grid (DialogScreen.java:206-230), columnSpacing/rowSpacing 2.
	TArray<FMCButton> Buttons;
	TArray<TFunction<void()>> ButtonActions; // parallel to Buttons: runAction on press (DialogControlSet.java:56-59)
	TArray<FMCRichText> ButtonTooltips; // parallel to Buttons: ActionButton tooltip (CommonButtonData.java:13; DialogControlSet.java:40-42), empty = none
	int32 Columns = 2;
	// The input this child was built from (value getters, DialogControlSet.java:29-35); null for body elements.
	const FMCMCDialogInput* Input = nullptr;
	bool bPii = false; // checkForSignsOfPII (InputControlHandlers.java:70-81): an address was typed here once: red text and the warning as tooltip
	TSharedPtr<TArray<struct FMCChatRunEv>> TextEvs; // the click and hover events of Contents / DescContents (Gui/MCHudChat.h), parallel to their runs
	bool TextUnder(int32 ScrollY, double Mx, double My, struct FMCChatRunEv& Out) const; // AbstractStringWidget.onClick / HoveredTextEffects: the run under the mouse; a clickable one asks for the hand
};

struct FMCDialogScreen
{
	FMCMCServerDialog Dialog;
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title;                       // dialog.common().title() (DialogScreen.java:52)
	int32 TitleW = 0, TitleX = 0, TitleY = 0; // header row: StringWidget + warning button (DialogScreen.java:111-117)
	int32 WarnX = 0, WarnY = 0;               // 20x20 ImageButton (DialogScreen.java:128-140)
	bool bShowWarning = false;                 // warningButton onPress -> WarningScreen (DialogScreen.java:135)
	// Body scroll container (ScrollableLayout.java:163-292): children stacked with spacing 10, scrolled by ScrollAmount.
	int32 ContX = 0, ContY = 0, ContW = 0, ContH = 0, BodyW = 0, BodyH = 0;
	double ScrollAmount = 0;
	bool bScrolling = false;                   // AbstractScrollArea.mouseDragged scrolling flag (:38-55)
	int32 Focused = -1;                        // focused body child index for typing (-1 none)
	int32 FocusedBtn = -1;                     // focused button: -1 none, -2 warning button (setTabOrderGroup(-10) comes first, DialogScreen.java:62), >=0 grid button index then footer index (registration order, DialogScreen.java:84-89)
	bool bKeyboard = false;                    // lastInputType (AbstractWidget.java:223-230 isHighlighted); same field as MCCommandBlockScreen.cpp:249,268
	TArray<FMCDlgChild> Children;
	// Footer (SimpleDialogScreen.java:19-25 / ButtonListDialogScreen.java:34): exit/main action buttons, height 33 (5 without exit).
	TArray<FMCButton> FooterButtons;
	TArray<TFunction<void()>> FooterActions; // parallel: runAction on press (DialogControlSet.java:56-59)
	TArray<FMCRichText> FooterTooltips;     // parallel to FooterButtons: ActionButton tooltip (DialogControlSet.java:40-42), empty = none
	int32 FooterY = 0;
	FString Clipboard;                         // copy_to_clipboard payload host (FPlatformApplicationMisc by the caller)
	TArray<FMCMCActionButton> ServerLinks;     // server_links entries: Label = displayName, Action = StaticAction(OpenUrl(link)) (ServerLinksDialogScreen.java:19-25); the host fills this from connectionAccess before Open

	// Connection access (DialogConnectionAccess.java:14-22) + screen changes (DialogScreen.java:161-173).
	TFunction<void(const FString& Command)> RunCommand;   // runCommand(Commands.trimOptionalPrefix(command), screen) (:188)
	TFunction<void(const FString& Url)> OpenUrl;          // defaultHandleClickEvent OpenUrl (ClickEvent.java:126)
	TFunction<void(const FString& Value)> Copy;           // copy_to_clipboard (ClickEvent.java:78)
	TFunction<void(const FString& Id, const FNbtTag* Payload)> SendCustom; // sendCustomAction (DialogScreen.java:194)
	TFunction<void(const FNbtTag& DialogTag)> OpenDialog; // openDialog(holder tag) (DialogScreen.java:191)
	TFunction<void(int32 Page)> ChangePage;               // change_page (ClickEvent.java:66)
	TFunction<void()> LeaveToPrevious;                    // gui.setScreen(previousScreen) (DialogScreen.java:171)
	TFunction<void()> OpenWaiting;                        // DialogScreen.java:165

	void Open(const FMCGuiList& L, int32 W, int32 H); // init (DialogScreen.java:59-91) + repositionElements (:104-109)
	void Resize(int32 W, int32 H);                    // repositionElements (:104-109) alone: the same widgets at new places
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My, bool bShift);     // mouseClicked (AbstractWidget.java:122-125)
	bool Wheel(double Mx, double My, double ScrollY); // mouseScrolled (AbstractScrollArea.java:28-35; AbstractCycleButton.java:82-90)
	bool Drag(double Mx, double My, double Dy, bool bDragging); // mouseDragged(event, dx, dy) (AbstractScrollArea.java:38-55; AbstractSliderButton.java:154-161)
	void Release();                                   // onRelease (AbstractScrollArea.java:57-60)
	bool Key(int32 Vk, bool bShift, bool bCtrl);      // keyPressed; escape closes when canCloseWithEscape (DialogScreen.java:148-150)
	bool Char(TCHAR C);                               // charTyped to the focused box (EditBox.java:369-383)

private:
	TFunction<int32(const FMCRichText&)> WidthFn; // FMCGuiList.Width (MCGuiOps.h:35,71): Relayout measures text after a dialog_list swap
	void Relayout(); // rebuilds Title/Children/Footer from Dialog; dialog_list navigation swaps the dialog in place — openDialog(holder, activeScreen) (DialogScreen.java:190-192), parsed holder tags discarded (MCDialog.cpp:321-330)
	void RunClick(const struct FMCChatRunEv& Ev); // DialogBodyHandlers.runActionOnParent (:51-58): the click event of a body text, with the dialog's after_action
	void RunAction(const FMCMCDialogActionData* Action, EMCMCDialogAction AfterAction); // DialogScreen.java:161-173 + handleDialogClickEvent (:175-200)
};

// WaitingForResponseScreen.java:11-84: title header, back button inactive for 5 s, labels BUTTON_LABELS (:13-20).
struct FMCMCWaitingScreen
{
	int32 GuiW = 0, GuiH = 0;
	int32 Ticks = 0;
	bool bActive = false;     // closeButton.active (:41, set at 5 s, :59-62)
	FMCRichText ButtonLabel;  // closeButton message (:58)
	FMCButton CloseButton;    // width 200 (:32)
	TFunction<void()> LeaveToPrevious; // onClose (WaitingForResponseScreen.java:77-79)

	void Open(int32 W, int32 H);
	void Tick();                                   // tick (WaitingForResponseScreen.java:53-64)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk);                             // escape only when active (shouldCloseOnEsc :72-74)
};

// DialogScreen.WarningScreen (DialogScreen.java:232-263) over ConfirmScreen (ConfirmScreen.java:15-109):
// title + message (maxWidth width-50, maxRows 15, centered) + disconnect/back buttons in a horizontal row spacing 4,
// the button row padded 16 on top (ConfirmScreen.java:51-52), whole layout centred (ConfirmScreen.java:60-62).
struct FMCWarningScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCButton DisconnectButton, BackButton;
	int32 TitleX = 0, TitleY = 0, MsgX = 0, MsgY = 0, MsgW = 0, MsgH = 0;
	TFunction<void()> Disconnect;  // connectionAccess.disconnect(DISCONNECT) (DialogScreen.java:242-243)
	TFunction<void()> GoBack;      // gui.setScreen(returnScreen) (:245)

	void Open(int32 W, int32 H, bool bLocalServer); // yes button = CommonComponents.disconnectButtonLabel (DialogScreen.java:250)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk); // escape -> callback(false) = back (ConfirmScreen.java:97-104)
};