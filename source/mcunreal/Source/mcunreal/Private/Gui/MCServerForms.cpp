// Q162: ManageServerScreen.java + DirectJoinServerScreen.java + the delete question.
#include "Gui/MCServerForms.h"
#include "Net/MCServerAddress.h"
#include "Gui/MCTooltip.h" // MCLang(const TCHAR*) MCTooltip.h:27
#include "Gui/MCGuiDraw.h" // MCGui_Width MCGuiDraw.h:14
#include "Player/MCOptions.h" // GMCOptions.Strings "lastServer" = options.lastMpIp (MCOptions.cpp:176,342)
#include "HAL/PlatformApplicationMisc.h" // FPlatformApplicationMisc clipboard (EditBox.java:332,336)

// Options.genericValueLabel build: translatable "options.generic_value" ("%s: %s") with name and value substituted
// (AbstractCycleButton.java:122-124; CommonComponents.java:62-64; same build as MCOptionsScreens.cpp:7-15).
static FString MCServerGenericLabel(const FString& Name, const FString& Value)
{
	FString Label = MCLang(TEXT("options.generic_value"));
	const int32 First = Label.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (First != INDEX_NONE) Label = Label.Left(First) + Name + Label.Mid(First + 2);
	const int32 Second = Label.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Second != INDEX_NONE) Label = Label.Left(Second) + Value + Label.Mid(Second + 2);
	return Label;
}

// ServerAddress.parseString (SA:53-78) for validity only: the QueryProperties from the '?' part (SA:60-64) and the
// '_id' from the user part (SA:66-70) do not affect isValidAddress (SA:80-83); IDN aside (getHost SA:29-35).
// EditBox.setValue: the value cut to maxLength, the cursor moved to the end and scrolled into view
static void MCServerBoxEnd(FMCEditBox& Box)
{
	Box.Value.LeftInline(Box.MaxLength); const bool bWas = Box.bFocused; Box.bFocused = true;
	FString Clip; Box.Key(1073741901, false, false, Clip); Box.bFocused = bWas;
}

bool MCIsValidServerAddress(const FString& Input) // isValidAddress (SA:80-83)
{
	FString Host; uint16 Port = 0; return MCServerAddress_Parse(Input, Host, Port);
}

// JoinMultiplayerScreen.java:92-104: the delete button's ConfirmScreen texts and arguments.
FMCDeleteConfirm MCDeleteConfirmTexts(const FString& ServerName)
{
	FMCDeleteConfirm C;
	C.Title = MCPlainText(MCLang(TEXT("selectServer.deleteQuestion")));                                                     // :97
	C.Message = MCPlainText(MCLang(TEXT("selectServer.deleteWarning")).Replace(TEXT("%s"), *ServerName));                    // :98 translatable with serverName
	C.Yes = MCPlainText(MCLang(TEXT("selectServer.deleteButton")));                                                         // :99
	C.No = MCPlainText(MCLang(TEXT("gui.cancel")));                                                                         // :100 CommonComponents.GUI_CANCEL (CommonComponents.java:11)
	return C;
}

// --- FMCManageServerScreen ---

void FMCManageServerScreen::Layout()
{
	// Geometry from init (MSS:33,38,48-50,56,59); resize re-inits (MSS:69-76), so it is recomputed from GuiW/GuiH every call.
	NameEdit.X = GuiW / 2 - 100; NameEdit.Y = 66; NameEdit.W = 200; NameEdit.H = 20;   // MSS:33
	IpEdit.X = GuiW / 2 - 100; IpEdit.Y = 106; IpEdit.W = 200; IpEdit.H = 20;          // MSS:38
	CycleBtn.X = GuiW / 2 - 100; CycleBtn.Y = GuiH / 4 + 72; CycleBtn.W = 200; CycleBtn.H = 20;    // MSS:48-50
	DoneBtn.X = GuiW / 2 - 100; DoneBtn.Y = GuiH / 4 + 114; DoneBtn.W = 200; DoneBtn.H = 20;       // MSS:56 height/4 + 96 + 18
	CancelBtn.X = GuiW / 2 - 100; CancelBtn.Y = GuiH / 4 + 138; CancelBtn.W = 200; CancelBtn.H = 20; // MSS:59 height/4 + 120 + 18
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));      // CommonComponents.GUI_DONE (CommonComponents.java:10; MSS:56)
	CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // CommonComponents.GUI_CANCEL (CommonComponents.java:11; MSS:59)
	// CycleButton label: createFullName = optionNameValue(name, value) = "%s: %s" (AbstractCycleButton.java:122-124);
	// name = manageServer.resourcePack (MSS:51), value = ServerPackStatus.getName = manageServer.resourcePack.<name> (ServerData.java:153-157).
	static const TCHAR* const PackKeys[3] = { TEXT("manageServer.resourcePack.enabled"), TEXT("manageServer.resourcePack.disabled"), TEXT("manageServer.resourcePack.prompt") }; // ServerData.java:140-142,156
	CycleBtn.Text = MCPlainText(MCServerGenericLabel(MCLang(TEXT("manageServer.resourcePack")), MCLang(PackKeys[FMath::Clamp(PackIndex, 0, 2)])));
	CycleBtn.bActive = true; DoneBtn.bActive = true; CancelBtn.bActive = true; // active stays at its default except done (MSS:90-92)
	UpdateAddStatus();
}

void FMCManageServerScreen::Open(const FString& TitleKey, const FString& ServerName, const FString& ServerIp, int32 PackStatus, int32 W, int32 H)
{
	bOpen = true;
	GuiW = W; GuiH = H;                                            // the screen size init lays out against (MSS:31-62)
	Title = MCPlainText(MCLang(*TitleKey));                         // super(title) (MSS:24-29); key = manageServer.add.title / manageServer.edit.title (JoinMultiplayerScreen.java:81,89)
	NameEdit = FMCEditBox();
	NameEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // font.width, as MCCommandBlockScreen.cpp:72
	NameEdit.Value = ServerName;                                    // setValue(serverData.name) (MSS:34)
	NameEdit.Hint = MCLang(TEXT("selectServer.defaultName"));       // setHint(DEFAULT_SERVER_NAME) (MSS:16,35)
	IpEdit = FMCEditBox();
	IpEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	IpEdit.MaxLength = 128;                                         // setMaxLength(128) (MSS:39)
	IpEdit.Value = ServerIp;                                        // setValue(serverData.ip) (MSS:40)
	PackIndex = FMath::Clamp(PackStatus, 0, 2);                     // initial index = values.indexOf(status) (CycleButton.java:137-138) over [ENABLED, DISABLED, PROMPT] (ServerData.java:139-142)
	Layout();                                                       // init geometry (:33-60)
	MCServerBoxEnd(NameEdit); MCServerBoxEnd(IpEdit);
	SetFocus(0);                                                    // setInitialFocus(nameEdit) (:65-67)
	UpdateAddStatus();                                              // :61
}

void FMCManageServerScreen::Resize(int32 W, int32 H)
{
	// resize (MSS:69-76): init again with the new size, then put the edit values back; the values live in the members, so only the size changes.
	GuiW = W; GuiH = H;
	Layout();
}

void FMCManageServerScreen::SetFocus(int32 Idx)
{
	// changeFocus (Screen.java:205-208) = clearFocus + applyFocus(true); widget order MSS:37,42,43,55,58.
	FocusIdx = Idx;
	NameEdit.bFocused = Idx == 0; IpEdit.bFocused = Idx == 1;
	CycleBtn.bFocused = Idx == 2; DoneBtn.bFocused = Idx == 3; CancelBtn.bFocused = Idx == 4;
}

void FMCManageServerScreen::UpdateAddStatus()
{
	DoneBtn.bActive = MCIsValidServerAddress(IpEdit.Value); // updateAddButtonStatus (MSS:90-92): active = ServerAddress.isValidAddress(ipEdit.getValue())
}

void FMCManageServerScreen::OnAdd()
{
	Name = NameEdit.Value.IsEmpty() ? MCLang(TEXT("selectServer.defaultName")) : NameEdit.Value; // onAdd (MSS:78-83): empty name -> DEFAULT_SERVER_NAME.getString() (:16,80)
	Ip = IpEdit.Value;                                            // serverData.ip = ipEdit.getValue() (:81)
	if (OnCallback) OnCallback(true);                             // callback.accept(true) (:82)
}

void FMCManageServerScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Layout();
	L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground of a screen that is not an in-game one (Screen.java:446-456,480-500; MCGuiOps.h:62-63)
	// extractRenderState (MSS:94-102), in its order: title, labels; the widgets follow in add order (MSS:37,42,43,55,58).
	L.Centered(Title, GuiW / 2.0, 17, -1);                                                     // centeredText(title, width/2, 17, -1) (:97)
	L.String(MCPlainText(MCLang(TEXT("manageServer.enterName"))), GuiW / 2 - 100 + 1, 53, -6250336);  // NAME_LABEL (:14,98)
	L.String(MCPlainText(MCLang(TEXT("manageServer.enterIp"))), GuiW / 2 - 100 + 1, 94, -6250336);   // IP_LABEL (:15,99)
	NameEdit.Draw(L, NowMs);                                                                  // :100
	IpEdit.Draw(L, NowMs);                                                                    // :101
	CycleBtn.Draw(L, Mx, My, NowMs);                                                          // the renderable widgets (MSS:43-60)
	DoneBtn.Draw(L, Mx, My, NowMs);
	CancelBtn.Draw(L, Mx, My, NowMs);
}

bool FMCManageServerScreen::Click(int32 Mx, int32 My, bool bShift)
{
	Layout();
	CycleBtn.bKeyboard = DoneBtn.bKeyboard = CancelBtn.bKeyboard = false; // mouse input clears the keyboard focus highlight (AbstractWidget.java:223-230, as MCCommandBlockScreen.cpp:268)
	// super.mouseClicked: children in add order take the click and the focus (as MCCommandBlockScreen.cpp:279-297).
	if (Mx >= NameEdit.X && My >= NameEdit.Y && Mx < NameEdit.X + NameEdit.W && My < NameEdit.Y + NameEdit.H)
	{
		SetFocus(0); NameEdit.Click(Mx, bShift); return true; // EditBox.onClick (EditBox.java:406-413) needs bFocused, which SetFocus just set
	}
	if (Mx >= IpEdit.X && My >= IpEdit.Y && Mx < IpEdit.X + IpEdit.W && My < IpEdit.Y + IpEdit.H)
	{
		SetFocus(1); IpEdit.Click(Mx, bShift); return true;
	}
	if (CycleBtn.Hit(Mx, My)) // AbstractWidget.java:122-125 isActive && areCoordinatesInRectangle
	{
		SetFocus(2); PackIndex = ((PackIndex + (bShift ? -1 : 1)) % 3 + 3) % 3; return true; // onPress (AbstractCycleButton.java:60-74): shift -> -1, positiveModulo
	}
	if (DoneBtn.Hit(Mx, My)) { SetFocus(3); OnAdd(); return true; }                            // MSS:55-57 -> onAdd (:78-83)
	if (CancelBtn.Hit(Mx, My)) { SetFocus(4); if (OnCallback) OnCallback(false); return true; } // MSS:58-60 callback.accept(false)
	NameEdit.bFocused = IpEdit.bFocused = false; FocusIdx = -1; // a click elsewhere drops the edit focus (as MCSocialScreen.cpp:259)
	return false;
}

bool FMCManageServerScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	CycleBtn.bKeyboard = DoneBtn.bKeyboard = CancelBtn.bKeyboard = true; // last input type = keyboard
	if (Vk == 41) { if (OnClose) OnClose(); return true; } // Screen.java:135-138 escape (InputConstants KEY_ESCAPE 41) -> onClose (MSS:86-88); shouldCloseOnEsc stays true
	if (FocusIdx == 0 || FocusIdx == 1) // super.keyPressed (Screen.java:140) -> the focused EditBox (EditBox.java:285-357)
	{
		FMCEditBox& Box = FocusIdx == 0 ? NameEdit : IpEdit;
		int32 EditVk = 0;
		if (Vk == 8 || Vk == 127 || Vk == 1073741898 || Vk == 1073741901 || Vk == 1073741903 || Vk == 1073741904) EditVk = Vk; // :292-325 backspace/delete/home/end/right/left
		else if (bCtrl) { if (Vk == 97 || Vk == 99 || Vk == 118 || Vk == 120) EditVk = Vk; } // :327-346 isSelectAll/isCopy/isPaste/isCut (letter + ctrl)
		if (EditVk)
		{
			FString Clip;
			if (EditVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); // :334-339 getClipboard (as MCCommandBlockScreen.cpp:215)
			Box.Key(EditVk, bShift, bCtrl, Clip);
			UpdateAddStatus(); // setResponder fires on every value change (MSS:36,41)
			return true;
		}
		// Enter/Space in the edit box: isInEditMode, shortcutKey 13/32/1073741912 matches no case and no ctrl check, so :348 returns false and the key does nothing here.
	}
	if (FocusIdx >= 2) // a focused button takes the selection keys (AbstractButton.keyPressed AbstractButton.java:61-71)
	{
		const bool bSelection = Vk == 40 || Vk == 44 || Vk == 88; // isSelection = Enter/Space/KP_ENTER (InputWithModifiers.java:18-20; InputConstants KEY_RETURN 40, KEY_SPACE 44, KEY_NUMPADENTER 88)
		if (bSelection)
		{
			if (FocusIdx == 2) { if (!CycleBtn.bActive) return false; PackIndex = ((PackIndex + (bShift ? -1 : 1)) % 3 + 3) % 3; return true; } // AbstractCycleButton.java:60-74
			if (FocusIdx == 3) { if (!DoneBtn.bActive) return false; OnAdd(); return true; }  // MSS:55-57 -> onAdd (:78-83)
			if (FocusIdx == 4) { if (!CancelBtn.bActive) return false; if (OnCallback) OnCallback(false); return true; } // MSS:58-60
		}
	}
	if (Vk == 9) // Screen.java:144-145 shortcutKey 9 = KEYCODE_TAB (InputConstants.java:191): TabNavigation (Screen.java:152-161)
	{
		int32 To = FocusIdx < 0 ? (bShift ? 4 : 0) : ((FocusIdx + (bShift ? -1 : 1)) % 5 + 5) % 5;
		if (To == 3 && !DoneBtn.bActive) To += bShift ? -1 : 1; // an inactive button takes no focus (AbstractWidget.nextFocusPath)
		SetFocus(To);
		return true;
	}
	if (Vk == 82 || Vk == 1073741906 || Vk == 81 || Vk == 1073741905) // arrow navigation (Screen.java:146-165), the widgets stand in one column
	{
		const int32 D = Vk == 82 || Vk == 1073741906 ? -1 : 1; int32 To = FocusIdx < 0 ? (D > 0 ? 0 : 4) : FocusIdx + D;
		if (To == 3 && !DoneBtn.bActive) To += D;
		if (To >= 0 && To < 5) SetFocus(To);
		return true;
	}
	return false;
}

void FMCManageServerScreen::Char(TCHAR C)
{
	// charTyped goes to the focused widget (EditBox.java:369-383 via super); the responders update the add button (MSS:36,41).
	if (FocusIdx == 0) { NameEdit.Char(C); UpdateAddStatus(); }
	else if (FocusIdx == 1) { IpEdit.Char(C); UpdateAddStatus(); }
}

// --- FMCDirectJoinScreen ---

void FMCDirectJoinScreen::Layout()
{
	// Geometry from init (DJSS:40,47,51); resize re-inits (DJSS:61-66), so it is recomputed from GuiW/GuiH every call.
	IpEdit.X = GuiW / 2 - 100; IpEdit.Y = 116; IpEdit.W = 200; IpEdit.H = 20;                     // DJSS:40
	SelectBtn.X = GuiW / 2 - 100; SelectBtn.Y = GuiH / 4 + 108; SelectBtn.W = 200; SelectBtn.H = 20;  // DJSS:47 height/4 + 96 + 12
	CancelBtn.X = GuiW / 2 - 100; CancelBtn.Y = GuiH / 4 + 132; CancelBtn.W = 200; CancelBtn.H = 20; // DJSS:51 height/4 + 120 + 12
	SelectBtn.Text = MCPlainText(MCLang(TEXT("selectServer.select"))); // DJSS:46 selectButton label
	CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel")));     // DJSS:51 cancelButton label (gui.cancel)
	UpdateSelectStatus();
}

void FMCDirectJoinScreen::Open(int32 W, int32 H)
{
	bOpen = true;
	GuiW = W; GuiH = H;                                    // the screen size init lays out against (DJSS:38-54)
	IpEdit = FMCEditBox();
	IpEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // font.width, as MCCommandBlockScreen.cpp:72
	IpEdit.MaxLength = 128;                                // setMaxLength(128) (DJSS:41)
	const FString* LastIp = GMCOptions.Strings.Find(TEXT("lastServer")); // setValue(minecraft.options.lastMpIp) (DJSS:42); lastMpIp is the "lastServer" string (MCOptions.cpp:176,342)
	IpEdit.Value = LastIp ? *LastIp : FString();
	Layout();                                              // init geometry (:40-52)
	MCServerBoxEnd(IpEdit);
	SetFocus(0);                                           // setInitialFocus(ipEdit) (:57-59)
	UpdateSelectStatus();                                  // updateSelectButtonStatus (:53,84-86)
}

void FMCDirectJoinScreen::Resize(int32 W, int32 H)
{
	// resize (DJSS:61-66): init again with the new size, then setValue back; the value lives in the member, so only the size changes.
	GuiW = W; GuiH = H;
	Layout();
}

void FMCDirectJoinScreen::Removed()
{
	// removed (DJSS:78-82)
	GMCOptions.Strings.FindOrAdd(TEXT("lastServer")) = IpEdit.Value; // no GMCOptions.Save caller exists in P yet; the orchestrator persists (DJSS:81)
}

void FMCDirectJoinScreen::SetFocus(int32 Idx)
{
	// changeFocus (Screen.java:205-208); widget order DJSS:44,45,50.
	FocusIdx = Idx;
	IpEdit.bFocused = Idx == 0; SelectBtn.bFocused = Idx == 1; CancelBtn.bFocused = Idx == 2;
}

void FMCDirectJoinScreen::UpdateSelectStatus()
{
	SelectBtn.bActive = MCIsValidServerAddress(IpEdit.Value); // updateSelectButtonStatus (DJSS:84-86): active = ServerAddress.isValidAddress(ipEdit.getValue())
}

void FMCDirectJoinScreen::OnSelect()
{
	// onSelect (DJSS:68-71): serverData.ip = ipEdit.getValue() is read by the caller from IpEdit.Value; then callback.accept(true) (:70)
	if (OnCallback) OnCallback(true);
}

void FMCDirectJoinScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Layout();
	L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground of a screen that is not an in-game one (Screen.java:446-456,480-500; MCGuiOps.h:62-63)
	// extractRenderState (DJSS:88-94), in its order: title, label; the widgets follow in add order (DJSS:44,45,50).
	L.Centered(MCPlainText(MCLang(TEXT("selectServer.direct"))), GuiW / 2.0, 20, -1);              // centeredText(title, width/2, 20, -1) (:22,91)
	L.String(MCPlainText(MCLang(TEXT("manageServer.enterIp"))), GuiW / 2 - 100 + 1, 100, -6250336); // ENTER_IP_LABEL (:14,92)
	IpEdit.Draw(L, NowMs);                                                                        // :93
	SelectBtn.Draw(L, Mx, My, NowMs);                                                             // the renderable widgets (DJSS:45-52)
	CancelBtn.Draw(L, Mx, My, NowMs);
}

bool FMCDirectJoinScreen::Click(int32 Mx, int32 My, bool bShift)
{
	Layout();
	SelectBtn.bKeyboard = CancelBtn.bKeyboard = false; // mouse input clears the keyboard focus highlight (AbstractWidget.java:223-230)
	// super.mouseClicked: children in add order take the click and the focus (as MCCommandBlockScreen.cpp:279-297).
	if (Mx >= IpEdit.X && My >= IpEdit.Y && Mx < IpEdit.X + IpEdit.W && My < IpEdit.Y + IpEdit.H)
	{
		SetFocus(0); IpEdit.Click(Mx, bShift); return true; // EditBox.onClick (EditBox.java:406-413) needs bFocused, which SetFocus just set
	}
	if (SelectBtn.Hit(Mx, My)) // AbstractWidget.java:122-125 isActive && areCoordinatesInRectangle
	{
		SetFocus(1); OnSelect(); return true; // DJSS:45-48 -> onSelect (:68-71)
	}
	if (CancelBtn.Hit(Mx, My)) { SetFocus(2); if (OnCallback) OnCallback(false); return true; } // DJSS:50-52 callback.accept(false)
	IpEdit.bFocused = false; FocusIdx = -1; // a click elsewhere drops the edit focus (as MCSocialScreen.cpp:259)
	return false;
}

bool FMCDirectJoinScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	SelectBtn.bKeyboard = CancelBtn.bKeyboard = true; // last input type = keyboard
	// The DJSS:29-36 override runs first: a confirmation key (isConfirmation, InputWithModifiers.java:22-24: Enter/KP_ENTER)
	// while the select button is active and ipEdit is focused confirms directly instead of going through the button.
	if (SelectBtn.bActive && FocusIdx == 0 && (Vk == 40 || Vk == 88)) { OnSelect(); return true; } // DJSS:30-35
	if (Vk == 41) { if (OnClose) OnClose(); return true; } // Screen.java:135-138 escape (KEY_ESCAPE 41) -> onClose (DJSS:74-76)
	if (FocusIdx == 0) // super.keyPressed (Screen.java:140) -> the focused EditBox (EditBox.java:285-357)
	{
		int32 EditVk = 0;
		if (Vk == 8 || Vk == 127 || Vk == 1073741898 || Vk == 1073741901 || Vk == 1073741903 || Vk == 1073741904) EditVk = Vk; // :292-325 backspace/delete/home/end/right/left
		else if (bCtrl) { if (Vk == 97 || Vk == 99 || Vk == 118 || Vk == 120) EditVk = Vk; } // :327-346 isSelectAll/isCopy/isPaste/isCut
		if (EditVk)
		{
			FString Clip;
			if (EditVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); // :334-339 getClipboard (as MCCommandBlockScreen.cpp:215)
			IpEdit.Key(EditVk, bShift, bCtrl, Clip);
			UpdateSelectStatus(); // setResponder fires on every value change (DJSS:43)
			return true;
		}
		// Enter/Space in the edit box: the :29-36 override above already took Enter; Space falls through to :348 false and does nothing.
	}
	if (FocusIdx >= 1) // a focused button takes the selection keys (AbstractButton.keyPressed AbstractButton.java:61-71)
	{
		const bool bSelection = Vk == 40 || Vk == 44 || Vk == 88; // isSelection = Enter/Space/KP_ENTER (InputWithModifiers.java:18-20)
		if (bSelection)
		{
			if (FocusIdx == 1) { if (!SelectBtn.bActive) return false; OnSelect(); return true; } // DJSS:45-48 -> onSelect (:68-71)
			if (FocusIdx == 2) { if (!CancelBtn.bActive) return false; if (OnCallback) OnCallback(false); return true; } // DJSS:50-52
		}
	}
	if (Vk == 9) // Screen.java:144-145 shortcutKey 9 = KEYCODE_TAB (InputConstants.java:191): TabNavigation (Screen.java:152-161)
	{
		int32 To = FocusIdx < 0 ? (bShift ? 2 : 0) : ((FocusIdx + (bShift ? -1 : 1)) % 3 + 3) % 3;
		if (To == 1 && !SelectBtn.bActive) To += bShift ? -1 : 1; // an inactive button takes no focus (AbstractWidget.nextFocusPath)
		SetFocus(To);
		return true;
	}
	if (Vk == 82 || Vk == 1073741906 || Vk == 81 || Vk == 1073741905) // arrow navigation (Screen.java:146-165), the widgets stand in one column
	{
		const int32 D = Vk == 82 || Vk == 1073741906 ? -1 : 1; int32 To = FocusIdx < 0 ? (D > 0 ? 0 : 2) : FocusIdx + D;
		if (To == 1 && !SelectBtn.bActive) To += D;
		if (To >= 0 && To < 3) SetFocus(To);
		return true;
	}
	return false;
}

void FMCDirectJoinScreen::Char(TCHAR C)
{
	// charTyped goes to the focused widget (EditBox.java:369-383 via super); the responder updates the select button (DJSS:43).
	if (FocusIdx == 0) { IpEdit.Char(C); UpdateSelectStatus(); }
}