// MCCommandBlockScreen.h — Q145: command block edit screen, block and minecart as one struct (bMinecart picks the subclass).
// Port of c264/net/minecraft/client/gui/screens/inventory/AbstractCommandBlockEditScreen.java (ACE),
// CommandBlockEditScreen.java (CES) and MinecartCommandBlockEditScreen.java (MCB). Command suggestions use
// FMCCommandSuggest the way FMCChat does (MCHudChat.cpp:136-253); its ACE:76 config is commandsOnly=true,
// onlyShowIfCursorPastError=true, lineStartOffset=0, suggestionLineLimit=7, anchorToBottom=false, fillColor=Integer.MIN_VALUE.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCCommandSuggest.h"
#include "Net/MCBuffer.h"

class UMCConnection;

struct FMCCommandBlockScreen
{
	bool bOpen = false, bMinecart = false;         // the screen is open; bMinecart selects MinecartCommandBlockEditScreen (MCB:10-12)
	FIntVector Pos = FIntVector::ZeroValue;        // autoCommandBlock.getBlockPos() for ServerboundSetCommandBlockPacket (CES:101)
	int32 Eid = -1;                                // minecart.getId() for ServerboundSetCommandMinecartPacket (MCB:34)
	FMCEditBox CommandEdit;                        // ACE:46-54 commandEdit; setMaxLength(32500) (:52), setResponder(onEdited) (:53)
	FMCEditBox PreviousEdit;                       // ACE:55-59 previousEdit; setEditable(false) (:57), setValue("-") (:58)
	FMCCommandSuggest Suggest;                     // ACE:76-78 commandSuggestions; setAllowSuggestions(true) (:77), updateCommandInfo (:78)
	bool bSuggest = false;                         // CommandSuggestions.isVisible (:169-171): suggestions != null
	int32 AskId = 0;                               // ClientSuggestionContext.java ClientSuggestionContext.java:126
	UMCConnection* Conn = nullptr;                 // minecraft.getConnection() (CES:97-99)
	int32 Mode = 2;                                // Mode.REDSTONE (CES:15); ordinals SEQUENCE=0, AUTO=1, REDSTONE=2 (CommandBlockEntity.java:178-181)
	bool bConditional = false, bAutoexec = false;  // CES:16-17
	bool bTrackOutput = true;                      // BaseCommandBlock.java:29 trackOutput = true; set by the output button (ACE:65)
	bool bControls = false;                        // enableControls: false in init (CES:36), true in updateGui (CES:86)
	int32 FocusIdx = 0;                            // setInitialFocus(commandEdit) (ACE:86-88); widget order ACE:54,59,60-68 + CES:41-63 + ACE:70-75
	FMCButton OutputBtn, ModeBtn, CondBtn, AutoBtn, DoneBtn, CancelBtn; // ACE:60-68, CES:41-63, ACE:70-75; cancelButton is never disabled (CES:66-72)
	FString LastOutput;                            // BaseCommandBlock.getLastOutput (:42-44) read as getString() (ACE:104)
	int32 GuiW = 0, GuiH = 0;                      // screen size; geometry is laid out from it every Draw/Click (ACE:96-101 resize)

	void OpenBlock(const FIntVector& InPos, const FNbtTag& Nbt, int32 InMode, bool bInConditional, bool bInAutoexec); // ACE:44-80 init + CES:74-87 updateGui
	void OpenMinecart(int32 InEid, const FString& Command, const FString& Out); // MCB:25-28 init + ACE:44-80
	void Close() { bOpen = false; bSuggest = false; CommandEdit.Suggestion.Empty(); } // onClose = setScreen(null) (Screen.java:214-216; ACE:114)
	void Tick(bool bIsValid);                      // ACE:33-37 tick: !getCommandBlock().isValid() -> onClose (CommandBlockEntity.java:57-59)
	bool Key(const FKey& K, bool bShift, bool bCtrl, FString& Clipboard, TArray<uint8>& OutBody); // ACE:129-140 keyPressed
	void Char(TCHAR C);                            // CharacterEvent to the focused EditBox (EditBox.java:369-383)
	void Click(bool bShift, int32 MouseX, int32 MouseY, TArray<uint8>& OutBody); // ACE:148-150 mouseClicked
	void Wheel(int32 Dir, int32 MouseX, int32 MouseY); // ACE:143-145 mouseScrolled
	void Done(TArray<uint8>& OutBody);              // ACE:107-115 onDone: populateAndSendPacket, clear LastOutput when not tracking, setScreen(null)
	void Suggestions(FMCReader& R);                 // the server's answer -> showSuggestions (CommandSuggestions.java:148-163)
	void Draw(FMCGuiList& L, double NowMs, int32 MouseX, int32 MouseY); // ACE:153-166 extractRenderState
	int32 PrevY() const { return bMinecart ? 150 : 135; } // getPreviousY: MCB:20-22, CES:29-31
	int32 SuggestX() const;                         // CommandSuggestions.getScreenX (:165-167)
	static void WriteSetBlock(FMCWriter& W, int32 X, int32 Y, int32 Z, const FString& Command, int32 ModeIn, bool bTrack, bool bConditional, bool bAutomatic); // ServerboundSetCommandBlockPacket.java:45-63
	static void WriteSetMinecart(FMCWriter& W, int32 EidIn, const FString& Command, bool bTrack); // ServerboundSetCommandMinecartPacket.java:32-36
private:
	void Layout();                                  // widget geometry and button labels (ACE:46,55,63,71,74; CES:52,57,62)
	void Edited();                                 // ACE:119-121 onEdited -> updateCommandInfo (CommandSuggestions.java:208-262)
	void ShowSuggestions();                        // CommandSuggestions.java:148-163 + sortSuggestions (:189-206)
	void Ghost();                                  // SuggestionsList.select (:633-635): setSuggestion(calculateSuggestionSuffix)
	void UpdatePreviousOutput();                   // ACE:103-105 updatePreviousOutput
	void SetCommandValue(const FString& V);        // EditBox.setValue (MCHudChat.cpp:112-115)
	void SetFocus(int32 Idx);                      // changeFocus (Screen.java:205-208)
	static int64 PackBlockPos(int32 X, int32 Y, int32 Z); // BlockPos.asLong (BlockPos.java:103-108; same as MCSignScreen.cpp:269-276)
};