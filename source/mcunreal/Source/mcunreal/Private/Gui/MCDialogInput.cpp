// MCDialogInput.cpp — Q187: FMCDialogScreen::Click, Wheel, Drag, Release, Key, Char — the server dialog screen input
// (DialogScreen.java + ScrollableLayout.Container, AbstractScrollArea, AbstractContainerWidget, ContainerEventHandler).
// Children are placed unscrolled (MCDialogLayout.cpp:292-311); the shift -(int)ScrollAmount (ScrollableLayout.java:263-266)
// is applied here, like MCDialogDraw.cpp:33,39 does for drawing.
#include "Gui/MCDialogScreen.h"
#include "Gui/MCHudChatShared.h"
#include "Internationalization/Regex.h"
#include "Gui/MCTooltip.h" // MCLang en_us table (MCTooltip.h:27), used by MCDInLangArgs below

namespace
{
	// Component.translatable(key, args): each %s takes the next arg in order (TranslatableContents.java; same port as MCDialogLayout.cpp:13-23).
	FString MCDInLangArgs(const TCHAR* Key, const TArray<FString>& Args)
	{
		FString S = MCLang(Key);
		for (const FString& A : Args)
		{
			const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
			if (I == INDEX_NONE) break;
			S = S.Left(I) + A + S.RightChop(I + 2);
		}
		return S;
	}

	// valueToString (InputControlHandlers.java:151-154): (int)v == v ? Integer.toString : Float.toString; same numbers as MCDialogActions.cpp:45-49.
	FString MCDInValueString(float V)
	{
		const int32 IV = (int32)V; // (int)v truncates (InputControlHandlers.java:152)
		return IV == V ? FString::FromInt(IV) : FString::SanitizeFloat(V);
	}

	// The slider message after a value change: setValue always calls updateMessage (AbstractSliderButton.java:136) ->
	// computeMessage = computeLabel(labelFormat, label, value) (InputControlHandlers.java:147-149), the same text
	// MCDialogLayout.cpp:163-175 writes at build time; the value goes through RangeInfo.computeScaledValue (NumberRangeInput.java:57-74).
	void MCDUpdateSliderText(FMCDlgChild& C)
	{
		const FMCMCDialogInput* In = C.Input; // the number_range input the child was built from (MCDialogLayout.cpp:151,160-175)
		if (!In) return;
		const float SV = (float)C.Slider.Value; // NumberRangeHandler.scaledValue casts the slider value (InputControlHandlers.java:135-141)
		float V = In->RangeStart + SV * (In->RangeEnd - In->RangeStart); // computeScaledValue valueInRange = Mth.lerp (NumberRangeInput.java:57-58)
		if (In->bHasStep)
		{
			const float Init = In->bHasRangeInitial ? In->RangeInitial : (In->RangeStart + In->RangeEnd) / 2.0F; // initialScaledValue (:81-83)
			const int32 Steps = FMath::FloorToInt((V - Init) / In->Step + 0.5F); // Math.round(deltaToInitial / step) (:64-66)
			V = Init + Steps * In->Step; // (:67)
			const float SliderPos = In->RangeStart == In->RangeEnd ? 0.5F : (V - In->RangeStart) / (In->RangeEnd - In->RangeStart); // scaledValueToSlider (:77,90-92)
			if (SliderPos < 0.0F || SliderPos > 1.0F)                             // isOutOfRange (:76-79)
				V = Init + (Steps - (Steps > 0 ? 1 : (Steps < 0 ? -1 : 0))) * In->Step; // oneStepLess = steps - sign(steps) (:72-73)
		}
		C.Slider.Text = MCPlainText(MCDInLangArgs(*In->LabelFormat, { MCTextString(In->Label), MCDInValueString(V) })); // computeLabel (:147-149; NumberRangeInput.java:30-32)
	}

	// The old focused body child loses focus (AbstractContainerWidget.setFocused(false) :42-55): slider/editbox/multibox clear their flags.
	void MCDClearChildFocus(FMCDlgChild& Old)
	{
		if (Old.Kind == FMCDlgChild::EK_Slider) { Old.Slider.bFocused = false; Old.Slider.bCanChangeValue = false; }        // setFocused(false): canChangeValue = false (ASB:95-96)
		else if (Old.Kind == FMCDlgChild::EK_EditBox) { Old.Edit.bFocused = false; Old.Edit.bCanChangeValue = true; }      // EditBox.setFocused(false) (EditBox.java:561-565)
		else if (Old.Kind == FMCDlgChild::EK_MultiBox) Old.Multi.bFocused = false;                                       // MLEB.isFocused (MCMultiLineBox.h:19)
	}

	// The button grid child (ButtonListDialogScreen.populateBodyElements adds it last, :20-26); null when the dialog has no grid.
	FMCDlgChild* MCDGridChild(TArray<FMCDlgChild>& Children)
	{
		for (FMCDlgChild& C : Children) if (C.Kind == FMCDlgChild::EK_Buttons) return &C;
		return nullptr;
	}
}

// InputControlHandlers.checkForSignsOfPII (:43, :70-81), the responder of the text inputs: once an e-mail address has been typed the box stays marked.
static void MCD_CheckPii(FMCDlgChild& C, const FString& Before)
{
	const bool bMulti = C.Kind == FMCDlgChild::EK_MultiBox; if (!bMulti && C.Kind != FMCDlgChild::EK_EditBox) return; const FString& V = bMulti ? C.Multi.Value : C.Edit.Value; if (V.Equals(Before, ESearchCase::CaseSensitive)) return;
	static const FRegexPattern Address(TEXT("\\S*[A-Za-z0-9_]@[A-Za-z0-9_]\\S*\\.\\S+")); FRegexMatcher M(Address, V); if (!M.FindNext()) return;
	C.bPii = true; C.Edit.TextColor = C.Multi.TextColor = -65536;
}

// mouseClicked: warning button, footer buttons, then the body children of the scroll container, then the scroll bar.
bool FMCDialogScreen::Click(int32 Mx, int32 My, bool bShift)
{
	bKeyboard = false; // lastInputType MOUSE (AbstractWidget.java:223-230 isHighlighted)
	// warningButton (DialogScreen.java:128-140): 20x20 ImageButton, onPress opens the WarningScreen (:135) -> bShowWarning.
	if (Mx >= WarnX && My >= WarnY && Mx < WarnX + 20 && My < WarnY + 20)
	{
		if (Children.IsValidIndex(Focused)) MCDClearChildFocus(Children[Focused]);                                      // clicking a button focuses it (AbstractButton.onClick -> setFocused, AW:135-141)
		Focused = -1; FocusedBtn = -2; MCUi_Mark();
		bShowWarning = true;
		return true;
	}
	// Footer buttons (SimpleDialogScreen.java:19-25 / ButtonListDialogScreen.java:30-35): Button.onPress runs the bound action (DialogControlSet.java:56-59).
	FMCDlgChild* GridCh = MCDGridChild(Children);                                                                      // grid buttons come before the footer in the FocusedBtn index space (DialogScreen.java:84-89 registration order)
	const int32 GridBtnCnt = GridCh ? GridCh->Buttons.Num() : 0;
	for (int32 i = 0; i < FooterButtons.Num(); ++i)
	{
		if (FooterButtons[i].Hit((double)Mx, (double)My)) // mouseClicked rectangle test (AbstractWidget.java:127-133,321-323)
		{
			if (Children.IsValidIndex(Focused)) MCDClearChildFocus(Children[Focused]);                                  // the clicked button takes the focus
			Focused = -1; FocusedBtn = GridBtnCnt + i;
			TFunction<void()> Act = i < FooterActions.Num() ? FooterActions[i] : nullptr; // copy out: the action may rebuild the lists (Relayout)
			if (Act) Act();
			return true;
		}
	}
	// updateScrolling (AbstractScrollArea.java:70-73): scrolling = scrollable && left button && isOverScrollbar (:75-77).
	const int32 MaxScroll = FMath::Max(0, BodyH - ContH);                                                        // maxScrollAmount = contentHeight - height (:83-85)
	bScrolling = MaxScroll > 0 && Mx >= ContX + ContW - 6 && Mx <= ContX + ContW && My >= ContY && My < ContY + ContH; // scrollBarX = getRight - 6 (:105-107), width 6 (:149)
	// ContainerEventHandler.mouseClicked (:38-55): the first child under the mouse (getChildAt :28-36; isMouseOver = active rectangle, AbstractWidget.java:173-175).
	const int32 ScOff = (int32)ScrollAmount;                                                                      // verticalOffset -(int)scrollAmount (ScrollableLayout.java:263-266)
	const bool bOverBody = Mx >= ContX && My >= ContY && Mx < ContX + ContW && My < ContY + ContH; // the screen asks the container first: what is scrolled out of it cannot be clicked
	for (int32 i = 0; bOverBody && i < Children.Num(); ++i)
	{
		FMCDlgChild& C = Children[i];
		if (C.bLabelOfNext) continue;                                                                              // the labeledElement StringWidget is inactive (MCWidgets.h:76; StringWidget.java:24): never hovered, never focused
		const int32 CY = C.Y - ScOff;                                                                              // children are placed unscrolled (MCDialogLayout.cpp:292-294)
		if (Mx < C.X || My < CY || Mx >= C.X + C.W || My >= CY + C.H) continue;                                   // the child rectangle (AbstractWidget.java:321-323)
		switch (C.Kind)
		{
		case FMCDlgChild::EK_Item:
		case FMCDlgChild::EK_Text:
			if (FMCChatRunEv Ev; C.TextUnder(ScOff, Mx, My, Ev) && Ev.Click != 0) { RunClick(Ev); return true; }                      // the word's click event (DialogBodyHandlers.java:51-58); the children may be gone now
			break;                                                                                                 // ItemDisplayWidget / FocusableTextWidget: AbstractWidget.onClick is a no-op, the click only takes focus (AbstractWidget.java:127-133)
		case FMCDlgChild::EK_Checkbox:
			MCUi_Mark(); C.bChecked = !C.bChecked;                                                                 // Checkbox.onPress: selected = !selected (Checkbox.java:73-77)
			break;
		case FMCDlgChild::EK_Slider:
			C.Slider.Click((double)Mx);                                                                             // onClick: dragging = active, setValueFromMouse (AbstractSliderButton.java:87-90,125-127)
			MCDUpdateSliderText(C);                                                                                 // setValue always calls updateMessage (ASB:136)
			break;
		case FMCDlgChild::EK_Cycle:
			if (C.CycleEntries.Num() > 0)
			{
				const int32 N = C.CycleEntries.Num();
				MCUi_Mark(); int32 Idx = (C.CycleIndex + (bShift ? -1 : 1)) % N;                                                // onPress: shift -> -1, else +1 (AbstractCycleButton.java:59-66)
				if (Idx < 0) Idx += N;                                                                             // Mth.positiveModulo (:70)
				C.CycleIndex = Idx;                                                                                // the label is rebuilt from CycleIndex by Draw (MCDialogDraw.cpp:120-126), like updateValue setMessage (AbstractCycleButton.java:107-109)
			}
			break;
		case FMCDlgChild::EK_EditBox:
			C.Edit.bFocused = true;                                                                                // ContainerEventHandler.setFocused (ContainerEventHandler.java:47-51)
			C.Edit.bCanChangeValue = true;                                                                          // onClick setCanChangeValue(true) (EditBox.java:407)
			C.Edit.Click((double)Mx, bShift);                                                                      // moveCursorTo(findClickedPositionInText, shift) (EditBox.java:411)
			break;
		case FMCDlgChild::EK_MultiBox:
			C.Multi.bFocused = true;                                                                                // ContainerEventHandler.setFocused (ContainerEventHandler.java:47-51)
			C.Multi.Click((double)Mx, (double)(My + ScOff), bShift);                                                          // MLEB.onClick (MCMultiLineBox.h:29)
			break;
		case FMCDlgChild::EK_Buttons:
			for (int32 j = 0; j < C.Buttons.Num(); ++j)                                                             // the grid buttons are screen renderables and take the focus on click (MCDialogDraw.cpp:154)
			{
				const FMCButton& B = C.Buttons[j];
				const int32 BY = B.Y - ScOff;                                                                       // the grid buttons follow their child unscrolled (MCDialogLayout.cpp:306)
				if (Mx >= B.X && My >= BY && Mx < B.X + B.W && My < BY + B.H)
				{
					if (Children.IsValidIndex(Focused) && Focused != i) MCDClearChildFocus(Children[Focused]);      // the clicked button takes the focus (AbstractButton.onClick setFocused, AW:135-141)
					MCUi_Mark(); Focused = -1; FocusedBtn = j;                                                                   // grid buttons keep their index in the grid child (MCDialogDraw.cpp draws the highlight from it)
					TFunction<void()> Act = j < C.ButtonActions.Num() ? C.ButtonActions[j] : nullptr;              // copy out: the action may rebuild the lists (Relayout)
					if (Act) Act();                                                                                 // Button.onPress runs the bound action (DialogControlSet.java:56-59)
					return true;
				}
			}
			continue;                                                                                               // the grid layout element itself has no click action
		}
		// Focus (ContainerEventHandler.java:47-51 + AbstractContainerWidget.setFocused :42-55): the old child loses focus, the clicked child gains it.
		if (Focused >= 0 && Focused != i && Children.IsValidIndex(Focused)) MCDClearChildFocus(Children[Focused]);
		FocusedBtn = -1;                                                                                                   // one focused widget at a time: the clicked body child takes focus from a button
		Focused = i;
		if (C.Kind == FMCDlgChild::EK_Slider) C.Slider.SetFocused(true, true);                                               // focus sets canChangeValue for MOUSE input (ASB:97-101); this was a mouse click
		return true;                                                                                                        // mouseClicked consumed (AbstractWidget.java:127-133)
	}
	return bScrolling;                                                                                                     // AbstractContainerWidget.mouseClicked (:72-76): childClicked || scrolling
}

// mouseScrolled: the cycle button under the mouse takes it, else the body scrolls (AbstractScrollArea.java:27-35).
bool FMCDialogScreen::Wheel(double Mx, double My, double ScrollY)
{
	bKeyboard = false; // lastInputType MOUSE (AbstractWidget.java:223-230)
	// The container inherits AbstractScrollArea.mouseScrolled (a class method wins over ContainerEventHandler's default), so a cycle button in the body never gets the wheel.
	if (Mx < ContX || My < ContY || Mx >= ContX + ContW || My >= ContY + ContH) return false; // getChildAt (ContainerEventHandler.java:28-36)
	const int32 MaxScroll = FMath::Max(0, BodyH - ContH);                                                                 // maxScrollAmount (AbstractScrollArea.java:83-85)
	if (MaxScroll <= 0) return false;                                                                                     // scrollable() = maxScrollAmount > 0 (:87-89)
	ScrollAmount = FMath::Clamp(ScrollAmount - ScrollY * 10.0, 0.0, (double)MaxScroll);                                   // setScrollAmount(scrollAmount - scrollY * scrollRate) (:28-31); scrollRate 10 (ScrollableLayout.java:34 defaultSettings(10)); the clamp is setScrollAmount (:66-68)
	return true;                                                                                                          // (:31)
}

// mouseDragged: the scroll bar drag when grabbed, else the focused widget (AbstractContainerWidget.java:84-88).
bool FMCDialogScreen::Drag(double Mx, double My, double Dy, bool bDragging)
{
	bKeyboard = false; // lastInputType MOUSE (AbstractWidget.java:223-230)
	if (bScrolling) // AbstractScrollArea.mouseDragged (:37-55)
	{
		const int32 MaxScroll = FMath::Max(0, BodyH - ContH);                                                            // maxScrollAmount (:83-85)
		if (My < ContY) ScrollAmount = 0.0;                                                                              // event.y() < getY() (:40-41)
		else if (My > ContY + ContH) ScrollAmount = (double)MaxScroll;                                                   // event.y() > getBottom() (:42-43)
		else
		{
			const double Max = (double)FMath::Max(1, MaxScroll);                                                         // Math.max(1, maxScrollAmount) (:45)
			const int32 BarH = FMath::Clamp((int32)((float)(ContH * ContH) / (float)BodyH), 32, FMath::Max(ContH - 8, 32)); // scrollerHeight, resizing: clamp((int)((float)(h*h)/contentHeight), 32, max(h-8, 32)) (:99-103; minHeight 32, defaultSettings :149)
			const double YDragScale = Max / (double)FMath::Max(1, ContH - BarH);                                         // max / Math.max(1, height - barHeight) (:46-47)
			ScrollAmount = FMath::Clamp(ScrollAmount + Dy * YDragScale, 0.0, (double)MaxScroll);                        // setScrollAmount(scrollAmount + dy * yDragScale) (:48); the clamp is (:66-68)
		}
		return true;                                                                                                     // (:51)
	}
	if (!bDragging || !Children.IsValidIndex(Focused)) return false;                                                     // ContainerEventHandler.mouseDragged (:69-72): focused != null && isDragging && left button
	FMCDlgChild& C = Children[Focused];                                                                                 // the focused widget gets mouseDragged (ContainerEventHandler.java:71)
	if (C.Kind == FMCDlgChild::EK_Slider)
	{
		C.Slider.Drag(Mx);                                                                                               // onDrag setValueFromMouse (AbstractSliderButton.java:139-143,154-161)
		MCDUpdateSliderText(C);                                                                                         // setValue always calls updateMessage (ASB:136)
	}
	else if (C.Kind == FMCDlgChild::EK_MultiBox) C.Multi.Drag(Mx, My + (int32)ScrollAmount); // onDrag selects (MultiLineEditBox.java:96-100)
	else if (C.Kind == FMCDlgChild::EK_EditBox) C.Edit.Drag(Mx);                                                        // onDrag moveCursorTo(findClickedPositionInText, true) (EditBox.java:415-418)
	return true;                                                                                                        // AbstractWidget.mouseDragged returns true for the left button (AbstractWidget.java:153-161)
}

// mouseReleased: the scroll bar grab ends (AbstractScrollArea.java:57-60) and the focused widget gets onRelease (ContainerEventHandler.java:57-67).
void FMCDialogScreen::Release()
{
	bScrolling = false;                                                                                                 // onRelease: scrolling = false (AbstractScrollArea.java:57-60)
	if (Children.IsValidIndex(Focused) && Children[Focused].Kind == FMCDlgChild::EK_Slider) MCUi_SliderRelease(Children[Focused].Slider); // the slider stops dragging (ASB:149-153)
}

// keyPressed (Screen.java:134-165): escape closes when allowed, then the focused widget, then Tab navigation.
bool FMCDialogScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	bKeyboard = true; // lastInputType KEYBOARD (AbstractWidget.java:223-230)
	// Screen.keyPressed (:135-138): escape && shouldCloseOnEsc -> onClose. shouldCloseOnEsc = canCloseWithEscape (DialogScreen.java:147-150).
	if (Vk == 41 && Dialog.Common.bCanCloseWithEscape) // isEscape = input() 41 (InputWithModifiers.java:26-28)
	{
		// onClose = runAction(onClose.get(), DialogAction.CLOSE) (DialogScreen.java:152-155); the supplier is bindAction(dialog.onCancel()) (:83, DialogControlSet.java:47-54).
		FMCMCDialogActionData EmptyAction;                                                                              // absent action -> EMPTY_ACTION (DialogControlSet.java:21,52) -> setScreen(previousScreen) (DialogScreen.java:170-172)
		const FMCMCDialogActionData* CloseAction = &EmptyAction;
		if (Dialog.Type == TEXT("notice") && Dialog.Action.bHasAction) CloseAction = &Dialog.Action.Action;             // NoticeDialog.onCancel -> action (NoticeDialog.java:25-27)
		else if (Dialog.Type == TEXT("confirmation") && Dialog.NoButton.bHasAction) CloseAction = &Dialog.NoButton.Action; // ConfirmationDialog.onCancel -> noButton (ConfirmationDialog.java:25-27)
		else if (Dialog.bHasExitAction && Dialog.ExitAction.bHasAction) CloseAction = &Dialog.ExitAction.Action;        // ButtonListDialog.onCancel -> exitAction (ButtonListDialog.java:16-18)
		RunAction(CloseAction, EMCMCDialogAction::Close);                                                              // afterAction CLOSE -> previousScreen (DialogScreen.java:154,164)
		return true;                                                                                                   // Screen.keyPressed (:137)
	}
	const bool bSelection = Vk == 40 || Vk == 44 || Vk == 88;                                                          // isSelection = RETURN / SPACE / KP_ENTER (InputWithModifiers.java:18-20)
	// Screen.keyPressed (:140-142): super.keyPressed dispatches to the focused widget (ContainerEventHandler.java:83-86).
	if (Children.IsValidIndex(Focused))
	{
		FMCDlgChild& C = Children[Focused];
		if (C.Kind == FMCDlgChild::EK_Slider)
		{
			if (C.Slider.KeyPress(bSelection, Vk == 80 || Vk == 1073741904, Vk == 79 || Vk == 1073741903))                                                      // keyPressed (ASB:106-123); isLeft 80, isRight 79 (InputWithModifiers.java:30-36)
			{
				MCDUpdateSliderText(C);                                                                                 // setValue always calls updateMessage (ASB:136)
				return true;
			}
		}
		else if (C.Kind == FMCDlgChild::EK_Checkbox || C.Kind == FMCDlgChild::EK_Cycle)
		{
			if (bSelection)                                                                                             // AbstractButton.keyPressed (:60-71): isSelection -> onPress, true
			{
				if (C.Kind == FMCDlgChild::EK_Checkbox) C.bChecked = !C.bChecked;                                      // Checkbox.onPress (Checkbox.java:73-77)
				else if (C.CycleEntries.Num() > 0)
				{
					const int32 N = C.CycleEntries.Num();
					int32 Idx = (C.CycleIndex + (bShift ? -1 : 1)) % N;                                                // onPress: shift -> -1, else +1 (AbstractCycleButton.java:59-66)
					if (Idx < 0) Idx += N;                                                                             // Mth.positiveModulo (:70)
					C.CycleIndex = Idx;                                                                                // the label is rebuilt from CycleIndex by Draw (MCDialogDraw.cpp:120-126)
				}
				return true;
			}
		}
		else if (C.Kind == FMCDlgChild::EK_EditBox)
		{
			// EditBox.keyPressed (:285-357): in edit mode the switch cases consume the key; outside edit mode only a selection key enters it.
			const bool bInEditMode = C.Edit.bFocused && C.Edit.bCanChangeValue;                                        // isInEditMode (:581-583)
			bool bHandled = false;
			if (bInEditMode)
			{
				if (Vk == 8 || Vk == 127 || Vk == 1073741898 || Vk == 1073741901 || Vk == 1073741903 || Vk == 1073741904) bHandled = true; // backspace/delete/home/end/right/left each return true (:292-325)
				else if (bCtrl && !bShift && (Vk == 97 || Vk == 99 || Vk == 118 || Vk == 120)) bHandled = true;        // isSelectAll/isCopy/isPaste/isCut (InputWithModifiers.java:66-80; EditBox.java:327-346)
			}
			else if (bSelection) { C.Edit.bCanChangeValue = true; bHandled = true; }                                   // :351-353 setCanChangeValue(true)
			const FString EditWas = C.Edit.Value; C.Edit.Key(Vk, bShift, bCtrl, Clipboard); MCD_CheckPii(C, EditWas);                                                                 // the box applies the key itself (MCEditBox.cpp:257-297)
			if (bHandled) return true; // Tab goes on to the navigation below
		}
		else if (C.Kind == FMCDlgChild::EK_MultiBox && Vk != 9 && Vk != 43)
		{
			const FString MultiWas = C.Multi.Value; C.Multi.Key(Vk, bShift, bCtrl, Clipboard); MCD_CheckPii(C, MultiWas);                                                                 // MTF.keyPressed (MCMultiLineBox.h:28); the card: everything else goes to the focused edit box
			return true;
		}
	}
	// A focused button presses on Enter/Space (AbstractButton.keyPressed :60-71: isSelection -> onPress, true).
	if (bSelection && FocusedBtn != -1)
	{
		if (FocusedBtn == -2) bShowWarning = true;                                                                       // warningButton onPress opens the WarningScreen (DialogScreen.java:135)
		else
		{
			FMCDlgChild* GridCh = MCDGridChild(Children);
			const int32 GridCnt = GridCh ? GridCh->Buttons.Num() : 0;
			if (GridCh && FocusedBtn < GridCnt)
			{
				TFunction<void()> Act = FocusedBtn < GridCh->ButtonActions.Num() ? GridCh->ButtonActions[FocusedBtn] : nullptr; // copy out: the action may rebuild the lists (Relayout)
				if (Act) Act();                                                                                           // Button.onPress runs the bound action (DialogControlSet.java:56-59)
			}
			else
			{
				const int32 FI = FocusedBtn - GridCnt;
				TFunction<void()> Act = FI < FooterActions.Num() ? FooterActions[FI] : nullptr;
				if (Act) Act();
			}
		}
		return true;                                                                                                     // AbstractButton.keyPressed (:70)
	}
	// Tab (Screen.java:144-145, shortcutKey 9; the card's Vk space is input(), KEY_TAB = 43): move the focus.
	if (Vk == 9 || Vk == 43)
	{
		const bool bForward = !bShift;                                                                                 // createTabEvent(!event.hasShiftDown()) (Screen.java:145)
		// Tab order: the warning button first (setTabOrderGroup(-10), DialogScreen.java:62; the group sorts first, Screen.java:637),
		// then the body children, then the grid buttons, then the footer buttons (registration order, DialogScreen.java:84-89).
		FMCDlgChild* GridCh = MCDGridChild(Children);
		const int32 GridCnt = GridCh ? GridCh->Buttons.Num() : 0;
		int32 BodyCnt = 0;
		for (const FMCDlgChild& Ch : Children) if (!Ch.bLabelOfNext) ++BodyCnt;                                         // the inactive label StringWidgets are not focusable (AbstractWidget.java:164-166)
		const int32 Total = 1 + BodyCnt + GridCnt + FooterButtons.Num();
		// The current slot in that order, -1 when nothing is focused.
		int32 Cur = -1;
		if (FocusedBtn == -2) Cur = 0;
		else if (Children.IsValidIndex(Focused))
		{
			Cur = 1;
			for (int32 i = 0; i < Focused; ++i) if (!Children[i].bLabelOfNext) ++Cur;
		}
		else if (FocusedBtn >= 0) Cur = 1 + BodyCnt + FocusedBtn;
		int32 NewSlot;
		if (Cur < 0) NewSlot = bForward ? 0 : Total - 1;                                                                // nothing focused: the scan starts at the first/last focusable
		else if (bForward && Cur + 1 >= Total) { Focused = -1; FocusedBtn = -1; NewSlot = 0; }                          // null path -> clearFocus and retry from the start (Screen.java:154-157)
		else if (!bForward && Cur - 1 < 0) { Focused = -1; FocusedBtn = -1; NewSlot = Total - 1; }                      // (:155-156: retry from the end)
		else NewSlot = bForward ? Cur + 1 : Cur - 1;
		if (NewSlot == 0)                                                                                               // the warning button
		{
			if (Children.IsValidIndex(Focused)) MCDClearChildFocus(Children[Focused]);                                  // changeFocus clears the old focus (Screen.java:205-207)
			Focused = -1; FocusedBtn = -2;
		}
		else if (NewSlot <= BodyCnt)                                                                                    // a body child
		{
			int32 Idx = -1;
			for (int32 i = 0, Seen = 0; i < Children.Num(); ++i) if (!Children[i].bLabelOfNext) { if (Seen == NewSlot - 1) { Idx = i; break; } ++Seen; }
			FocusedBtn = -1;                                                                                            // one focused widget at a time
			if (Children.IsValidIndex(Focused) && Focused != Idx) MCDClearChildFocus(Children[Focused]);
			Focused = Idx;
			if (Idx >= 0)
			{
				FMCDlgChild& NewC = Children[Idx];
				if (NewC.Kind == FMCDlgChild::EK_Slider) NewC.Slider.SetFocused(true, true);                           // KEYBOARD_TAB input sets canChangeValue (ASB:97-101)
				else if (NewC.Kind == FMCDlgChild::EK_EditBox) NewC.Edit.bFocused = true;                              // EditBox.setFocused(true) (EditBox.java:558-568); canChangeValue stays true
				else if (NewC.Kind == FMCDlgChild::EK_MultiBox) NewC.Multi.bFocused = true;
				// ScrollableLayout.Container.setFocused (:241-255): a keyboard focus scrolls the child into view.
				const int32 CY = NewC.Y - (int32)ScrollAmount;                                                         // focusedRect.top(): children move with the scroll (ScrollableLayout.java:263-271, yAlignment 0)
				const int32 TopDelta = CY - ContY;                                                                     // focusedRect.top() - area.top() (:244-246)
				const int32 BottomDelta = (CY + NewC.H) - (ContY + ContH);                                             // focusedRect.bottom() - area.bottom() (:247)
				const int32 MaxScroll = FMath::Max(0, BodyH - ContH);                                                  // maxScrollAmount (AbstractScrollArea.java:83-85)
				if (TopDelta < 0) ScrollAmount = FMath::Clamp(ScrollAmount + TopDelta - 10.0, 0.0, (double)MaxScroll);  // setScrollAmount(scrollAmount + topDelta - scrollRate) (:249-250); scrollRate 10 (ScrollableLayout.java:34)
				else if (BottomDelta > 0) ScrollAmount = FMath::Clamp(ScrollAmount + BottomDelta + 10.0, 0.0, (double)MaxScroll); // (:251-252); the clamp is AbstractScrollArea.setScrollAmount (:66-68)
			}
		}
		else                                                                                                           // a grid button, then a footer button (FocusedBtn index space)
		{
			if (Children.IsValidIndex(Focused)) MCDClearChildFocus(Children[Focused]);
			Focused = -1; FocusedBtn = NewSlot - 1 - BodyCnt;
		}
		return false;                                                                                                     // Screen.keyPressed returns false after the navigation (:164)
	}
	return false;                                                                                                       // (:164)
}

// charTyped goes to the focused box only (ContainerEventHandler.java:93-96); EditBox.charTyped needs canConsumeInput && isInEditMode (EditBox.java:368-383).
bool FMCDialogScreen::Char(TCHAR C)
{
	bKeyboard = true; // lastInputType KEYBOARD (AbstractWidget.java:223-230)
	if (C < 32 || C == 127) return false;                                                                                // isAllowedChatCharacter filter (EditBox.java:374; same as MCCreateWorldScreen.cpp:672)
	if (!Children.IsValidIndex(Focused)) return false;
	FMCDlgChild& Box = Children[Focused];
	if (Box.Kind == FMCDlgChild::EK_EditBox)
	{
		if (!Box.Edit.bFocused || !Box.Edit.bCanChangeValue || !Box.Edit.bEditable) return false;                        // canConsumeInput (:359-361) && isInEditMode (:581-583)
		const FString EditWas = Box.Edit.Value; Box.Edit.Char(C); MCD_CheckPii(Box, EditWas);                                                                                                // insertText (EditBox.java:374-379)
		return true;
	}
	if (Box.Kind == FMCDlgChild::EK_MultiBox) { const FString MultiWas = Box.Multi.Value; Box.Multi.Char(C); MCD_CheckPii(Box, MultiWas); return true; }                                        // MLEB.charTyped (MCMultiLineBox.h:27)
	return false;
}