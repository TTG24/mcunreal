// MCServerForms.h — Q162: ManageServerScreen.java (add/edit a server), DirectJoinServerScreen.java (direct connect) and the
// delete question of JoinMultiplayerScreen. Port of CL/gui/screens/ManageServerScreen.java (MSS), DirectJoinServerScreen.java (DJSS),
// ConfirmScreen.java (CS) and multiplayer/resolver/ServerAddress.java (SA).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"

// ServerAddress.isValidAddress (SA:80-83) over parseString (SA:53-78); IDN aside: getHost (SA:29-35) is IDN.toASCII(host),
// the host itself for the ASCII hosts these screens see. Invalid = parse threw (SA:74-77) or the host is empty (SA:73).
bool MCIsValidServerAddress(const FString& Input);

// ManageServerScreen: title is manageServer.add.title / manageServer.edit.title (JoinMultiplayerScreen.java:81,89).
struct FMCManageServerScreen
{
	bool bOpen = false;
	FMCRichText Title;                       // super(title) (MSS:24-29)
	FMCEditBox NameEdit, IpEdit;             // MSS:33-42; nameEdit MaxLength stays the default 32 (EditBox.java:42), ipEdit setMaxLength(128) (MSS:39)
	FMCButton CycleBtn, DoneBtn, CancelBtn;  // MSS:43-60, all 200x20 at width/2 - 100
	int32 PackIndex = 2;                     // index into ServerPackStatus.values() [ENABLED, DISABLED, PROMPT] (ServerData.java:139-142); initial index = indexOf(status) (CycleButton.java:137-138), ServerData defaults to PROMPT (ServerData.java:31)
	int32 FocusIdx = 0;                      // widget add order: nameEdit (MSS:37), ipEdit (:42), cycle (:43), done (:55), cancel (:58); setInitialFocus(nameEdit) (:65-67); -1 = nothing focused
	int32 GuiW = 427, GuiH = 240;
	FString Name, Ip;                        // the serverData fields onAdd writes (MSS:78-83), read by the caller's callback (JoinMultiplayerScreen.java:178-191)
	TFunction<void(bool)> OnCallback;        // callback (MSS:18): done -> true (:82), cancel -> false (:59)
	TFunction<void()> OnClose;               // onClose -> setScreen(lastScreen) (:86-88)

	void Open(const FString& TitleKey, const FString& ServerName, const FString& ServerIp, int32 PackStatus, int32 W, int32 H); // init (MSS:31-62)
	void Resize(int32 W, int32 H);            // resize (MSS:69-76): re-init keeping the edit values, which Layout restores from the members
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // extractRenderState (MSS:94-102) + the widgets in add order
	bool Click(int32 Mx, int32 My, bool bShift);
	bool Key(int32 Vk, bool bShift, bool bCtrl); // Screen.keyPressed (Screen.java:134-165) -> EditBox (EditBox.java:285-357) / AbstractButton (AbstractButton.java:61-71); Vk as in MCEditBox
	void Char(TCHAR C);                       // charTyped to the focused EditBox (EditBox.java:369-383)
	void SetFocus(int32 Idx);                 // changeFocus (Screen.java:205-208)
	void UpdateAddStatus();                   // updateAddButtonStatus (MSS:90-92): done active = isValidAddress(ipEdit)
	void OnAdd();                             // onAdd (MSS:78-83)
private:
	void Layout();                            // geometry from MSS:33,38,48-50,56,59 and the cycle label, recomputed every call since resize re-inits (MSS:69-76)
};

// DirectJoinServerScreen: title selectServer.direct (DJSS:22).
struct FMCDirectJoinScreen
{
	bool bOpen = false;
	FMCEditBox IpEdit;                        // DJSS:40-44; setMaxLength(128) (:41), value = options.lastMpIp (:42, GMCOptions "lastServer" MCOptions.cpp:176)
	FMCButton SelectBtn, CancelBtn;           // DJSS:45-52, both 200x20 at width/2 - 100
	int32 FocusIdx = 0;                       // ipEdit (:44), select (:45), cancel (:50); setInitialFocus(ipEdit) (:57-59); -1 = nothing focused
	int32 GuiW = 427, GuiH = 240;
	TFunction<void(bool)> OnCallback;         // callback (DJSS:18): select -> true (:70), cancel -> false (:51)
	TFunction<void()> OnClose;                // onClose -> setScreen(lastScreen) (:74-76)

	void Open(int32 W, int32 H);              // init (DJSS:38-54)
	void Resize(int32 W, int32 H);            // resize (DJSS:61-66): re-init keeping the edit value
	void Removed();                           // removed (DJSS:78-82): lastMpIp = ipEdit value, options.save()
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // extractRenderState (DJSS:88-94) + the widgets in add order
	bool Click(int32 Mx, int32 My, bool bShift);
	bool Key(int32 Vk, bool bShift, bool bCtrl); // the DJSS:29-36 confirmation override first, then Screen.keyPressed (Screen.java:134-165)
	void Char(TCHAR C);                       // charTyped to the focused EditBox (EditBox.java:369-383)
	void SetFocus(int32 Idx);                 // changeFocus (Screen.java:205-208)
	void UpdateSelectStatus();                // updateSelectButtonStatus (DJSS:84-86): select active = isValidAddress(ipEdit)
	void OnSelect();                          // onSelect (DJSS:68-71)
private:
	void Layout();                            // geometry from DJSS:40,47,51 and the labels, recomputed every call since resize re-inits (DJSS:61-66)
};

// The delete question (JoinMultiplayerScreen.java:92-104) for ConfirmScreen (CS:25-37): the ported ConfirmScreen is
// FMCWarningScreen in Gui/MCDialogScreen.h:124-136 (MCDialogScreen is the real ported file). Yes -> deleteCallback(true)
// removes the server and saves (JoinMultiplayerScreen.java:166-176); No / escape -> callback(false), straight back (CS:97-104).
struct FMCDeleteConfirm
{
	FMCRichText Title, Message, Yes, No; // selectServer.deleteQuestion / selectServer.deleteWarning(serverName) / selectServer.deleteButton / gui.cancel (JoinMultiplayerScreen.java:97-100)
};
FMCDeleteConfirm MCDeleteConfirmTexts(const FString& ServerName);