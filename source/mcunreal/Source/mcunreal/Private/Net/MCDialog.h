// MCDialog.h — Q147. Server dialogs (data only): CM/server/dialog codecs as plain structs parsed from FNbtTag,
// ClientboundShowDialogPacket / ClientboundClearDialogPacket, ServerboundCustomClickActionPacket writer.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"
#include "Net/MCRecipeBook.h" // FRegistries shape (MCRecipeBook.h:71)
#include "Gui/MCGuiOps.h"    // FMCRichText

// DialogAction.java:10-12 (names on the wire; ids 0-2 only for the stream enum codec).
enum class EMCMCDialogAction : uint8 { Close = 0, None = 1, WaitForResponse = 2 };

// One Action from the DIALOG_ACTION_TYPE registry (ActionTypes.java:10-12 + ClickEvent.java:24-32 names).
struct FMCMCDialogActionData
{
	FString Type;                                  // registry name: open_url, run_command, suggest_command, show_dialog, change_page, copy_to_clipboard, custom, dynamic/run_command, dynamic/custom
	FString Url;                                   // open_url "url" (ClickEvent.java:126)
	FString Command;                               // run_command/suggest_command "command" (ClickEvent.java:136,160); dynamic/run_command "template" raw string (CommandTemplate.java:11)
	int32 Page = 1;                                // change_page "page" POSITIVE_INT (ClickEvent.java:66)
	FString Value;                                 // copy_to_clipboard "value" (ClickEvent.java:78)
	FString Id;                                    // custom "id" (ClickEvent.java:89); dynamic/custom "id" (CustomAll.java:13)
	bool bHasPayload = false;                      // custom "payload" optional NBT (ClickEvent.java:89) / dynamic/custom "additions" optional compound (CustomAll.java:13)
	FNbtTag Payload;
	FNbtTag Dialog;                                // show_dialog "dialog" holder tag, raw (ClickEvent.java:147)
};

// ActionButton.java:8-12: CommonButtonData + optional action.
struct FMCMCActionButton
{
	FMCRichText Label;                             // "label" required (CommonButtonData.java:12)
	bool bHasTooltip = false;                      // "tooltip" optional (CommonButtonData.java:13)
	FMCRichText Tooltip;
	int32 Width = 150;                             // "width" intRange(1,1024) default 150 (CommonButtonData.java:10,15; Dialog.java:19)
	bool bHasAction = false;                       // "action" optional (ActionButton.java:10)
	FMCMCDialogActionData Action;
};

// One DialogBody from the DIALOG_BODY_TYPE registry (DialogBodyTypes.java:10-11).
struct FMCMCDialogBody
{
	FString Type;                                  // "item" | "plain_message"
	// item (ItemBody.java:12-22)
	FString ItemId;                                // ItemStackTemplate "id" item name (ItemStackTemplate.java:23,29)
	int32 ItemCount = 1;                           // "count" intRange(1,99) default 1 (ItemStackTemplate.java:24)
	FNbtTag ItemComponents;                        // "components" optional DataComponentPatch (ItemStackTemplate.java:25)
	bool bHasDescription = false;                  // "description" optional PlainMessage (ItemBody.java:15)
	FMCRichText Description;                      // PlainMessage "contents" (PlainMessage.java:14)
	int32 DescriptionWidth = 200;                  // PlainMessage "width" default 200 (PlainMessage.java:11,15)
	bool bShowDecorations = true;                  // "show_decorations" default true (ItemBody.java:16)
	bool bShowTooltip = true;                      // "show_tooltip" default true (ItemBody.java:17)
	int32 Width = 16;                              // "width" intRange(1,256) default 16 (ItemBody.java:18)
	int32 Height = 16;                             // "height" intRange(1,256) default 16 (ItemBody.java:19)
	// plain_message (PlainMessage.java:12-18)
	FMCRichText Contents;                          // "contents" required
	int32 MessageWidth = 200;                      // "width" default 200 (PlainMessage.java:11,15)
};

// One Input: key + InputControl from the INPUT_CONTROL_TYPE registry (Input.java:8-11; InputControlTypes.java:10-13).
struct FMCMCDialogInput
{
	FString Key;                                   // "key" valid variable name (Input.java:10)
	FString Type;                                  // "boolean" | "number_range" | "single_option" | "text"
	// shared (text/number_range/single_option width default 200; boolean/label fields)
	FMCRichText Label;                             // "label" required (BooleanInput.java:12; TextInput.java:18; NumberRangeInput.java:18; SingleOptionInput.java:19)
	int32 Width = 200;                             // "width" intRange(1,1024) default 200 (TextInput.java:17; NumberRangeInput.java:17; SingleOptionInput.java:16)
	bool bLabelVisible = true;                     // "label_visible" default true (TextInput.java:19; SingleOptionInput.java:20)
	// boolean (BooleanInput.java:10-18)
	bool bInitial = false;                         // "initial" default false (:13)
	FString OnTrue = TEXT("true");                 // "on_true" default "true" (:14)
	FString OnFalse = TEXT("false");               // "on_false" default "false" (:15)
	// number_range (NumberRangeInput.java:15-23; RangeInfo :34-43)
	FString LabelFormat = TEXT("options.generic_value"); // "label_format" default (:19)
	float RangeStart = 0.f;                        // "start" required float (:37)
	float RangeEnd = 0.f;                          // "end" required float (:38)
	bool bHasRangeInitial = false;                 // "initial" optional float (:39)
	float RangeInitial = 0.f;
	bool bHasStep = false;                         // "step" optional positive float (:40)
	float Step = 0.f;
	// single_option (SingleOptionInput.java:15-23; Entry :38-49)
	struct FEntry
	{
		FString Id;                                // "id" required string (:41)
		bool bHasDisplay = false;                  // "display" optional component (:42)
		FMCRichText Display;
		bool bInitial = false;                     // "initial" default false (:43)
	};
	TArray<FEntry> Entries;                        // "options" non-empty list, entry = compound or bare string (:18,47-49)
	// text (TextInput.java:15-26; MultilineOptions :33-42)
	FString Initial;                               // "initial" default "" (:20)
	int32 MaxLength = 32;                          // "max_length" POSITIVE_INT default 32 (:21)
	bool bHasMultiline = false;                    // "multiline" optional (:22)
	bool bHasMaxLines = false;                     // "max_lines" optional POSITIVE_INT (:37)
	int32 MaxLines = 0;
	bool bHasMultilineHeight = false;              // "height" optional intRange(1,512) (:38)
	int32 MultilineHeight = 0;
};

// CommonDialogData.java:13-31.
struct FMCMCCommonDialogData
{
	FMCRichText Title;                             // "title" required component (:24)
	bool bHasExternalTitle = false;                // "external_title" optional (:25)
	FMCRichText ExternalTitle;
	bool bCanCloseWithEscape = true;               // "can_close_with_escape" default true (:26)
	bool bPause = true;                            // "pause" default true (:27)
	EMCMCDialogAction AfterAction = EMCMCDialogAction::Close; // "after_action" default CLOSE (:28; DialogAction.java:28)
	TArray<FMCMCDialogBody> Body;                  // COMPACT_LIST_CODEC "body" default empty (:29; ExtraCodecs.java:414-420: element = body or list of bodies)
	TArray<FMCMCDialogInput> Inputs;               // "inputs" list default empty (:30)
};

// One server dialog: type dispatch by "type" (DialogTypes.java:9-13) over CommonDialogData.
struct FMCMCServerDialog
{
	FString Type;                                  // notice | server_links | dialog_list | multi_action | confirmation
	FMCMCCommonDialogData Common;
	FMCMCActionButton Action;                      // notice "action" default OK button (NoticeDialog.java:11-14)
	FMCMCActionButton YesButton;                   // confirmation "yes" required (ConfirmationDialog.java:11,14)
	FMCMCActionButton NoButton;                    // confirmation "no" required (ConfirmationDialog.java:12,15)
	bool bHasExitAction = false;                   // server_links/dialog_list/multi_action "exit_action" optional (ServerLinksDialog.java:12; DialogListDialog.java:15; MultiActionDialog.java:14)
	FMCMCActionButton ExitAction;
	int32 Columns = 2;                             // "columns" POSITIVE_INT default 2 (ServerLinksDialog.java:13; DialogListDialog.java:16; MultiActionDialog.java:15)
	int32 ButtonWidth = 150;                       // "button_width" intRange(1,1024) default 150 (ServerLinksDialog.java:14; DialogListDialog.java:17)
	TArray<FMCMCActionButton> Actions;         // multi_action "actions" non-empty list (MultiActionDialog.java:13)
	FString DialogsTag;                            // "dialogs" given as "#tag" of the dialog registry (without the #), Dialogs is empty then
	TArray<FMCMCServerDialog> Dialogs;             // dialog_list "dialogs" HolderSet (DialogListDialog.java:14)
};

class FMCDialog
{
public:
	// ClientboundShowDialogPacket.java:11-16 + Dialog.java:23-25 (Dialog.STREAM_CODEC = holder of DIALOG registry):
	// VAR_INT holder id; 0 = inline NBT tag (codec form), else registry id - 1 in minecraft:dialog.
	static void ReadShow(FMCReader& R, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text, FMCMCServerDialog& Out, bool bConfig = false); // bConfig: packet of the configuration phase
	// ClientboundClearDialogPacket.java:9-10: StreamCodec.unit — empty body, nothing on the wire.
	static void ReadClear(FMCReader& R);
	// ServerboundCustomClickActionPacket.java:16-22: Identifier, byte count, nameless tag (or END).
	static void WriteCustomClick(FMCWriter& W, const FString& Id, const FNbtTag* Payload);
	// Parse one dialog NBT tag (MapCodec dispatch adds "type"); string holder tags resolve through minecraft:dialog in Regs.
	static bool ParseDialog(const FNbtTag& Tag, FMCMCServerDialog& Out, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
};