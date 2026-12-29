// MCDialog.cpp — Q147. Server dialogs, data only. Codecs ported from CM/server/dialog:
//   CommonDialogData.java:13-31, DialogAction.java:10-12, ActionButton.java:8-12, CommonButtonData.java:9-18,
//   Input.java:8-11, input/BooleanInput.java:10-18, input/NumberRangeInput.java:15-43, input/SingleOptionInput.java:15-49,
//   input/TextInput.java:15-42, body/DialogBody.java:10-11 (+ ExtraCodecs.java:414-420 compact list),
//   body/ItemBody.java:12-22, body/PlainMessage.java:10-21, action/* (ActionTypes.java:10-12),
//   ConfirmationDialog.java:10-17, NoticeDialog.java:11-17, ServerLinksDialog.java:9-17, DialogListDialog.java:11-20,
//   MultiActionDialog.java:10-18, DialogTypes.java:9-13.
//   Packets: ClientboundShowDialogPacket.java:11-16, ClientboundClearDialogPacket.java:9-10,
//   ServerboundCustomClickActionPacket.java:13-22.
#include "Net/MCDialog.h"

// NBT field access: only compounds have fields; everything else reads as missing (codec error path).
static const FNbtTag* MCD_Field(const FNbtTag& T, const TCHAR* Key)
{
	return T.Type == ENbtType::Compound ? T.Find(Key) : nullptr;
}

static FString MCD_Str(const FNbtTag* T, const FString& Def)
{
	return T && T->Type == ENbtType::String ? T->Str : Def;
}

static bool MCD_Bool(const FNbtTag* T, bool Def) // Codec.BOOL = byte tag
{
	if (!T) return Def;
	return T->Type == ENbtType::Byte ? T->B != 0 : T->Type == ENbtType::Short ? (int8)T->S != 0 : T->Type == ENbtType::Int ? (int8)T->I != 0 : Def;
}

// Codec.INT fields; Java validate() would reject out-of-range, we clamp (CommonButtonData.java:15 etc.).
static int32 MCD_Int(const FNbtTag* T, int32 Def, int32 Min, int32 Max)
{
	if (!T) return Def;
	int32 V = Def;
	if (T->Type == ENbtType::Byte) V = T->B;
	else if (T->Type == ENbtType::Short) V = T->S;
	else if (T->Type == ENbtType::Int) V = T->I;
	else if (T->Type == ENbtType::Long) V = (int32)T->L;
	return FMath::Clamp(V, Min, Max);
}

static float MCD_Float(const FNbtTag* T, float Def) // Codec.FLOAT (NumberRangeInput.java:37-40)
{
	if (!T) return Def;
	if (T->Type == ENbtType::Float) return T->F;
	if (T->Type == ENbtType::Double) return (float)T->D;
	if (T->Type == ENbtType::Byte) return T->B;
	if (T->Type == ENbtType::Short) return T->S;
	if (T->Type == ENbtType::Int) return (float)T->I;
	if (T->Type == ENbtType::Long) return (float)T->L;
	return Def;
}

// Deep copy: FNbtTag holds TUniquePtr children so it is move-only.
static TUniquePtr<FNbtTag> MCD_Clone(const FNbtTag& T)
{
	TUniquePtr<FNbtTag> N = MakeUnique<FNbtTag>();
	N->Type = T.Type; N->B = T.B; N->S = T.S; N->I = T.I; N->L = T.L; N->F = T.F; N->D = T.D; N->Str = T.Str;
	N->ByteArray = T.ByteArray; N->IntArray = T.IntArray; N->LongArray = T.LongArray; N->ListElementType = T.ListElementType;
	for (const TUniquePtr<FNbtTag>& E : T.List) N->List.Add(E ? MCD_Clone(*E) : MakeUnique<FNbtTag>());
	for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : T.Compound) N->Compound.Add(KV.Key, MCD_Clone(*KV.Value));
	return N;
}

// DialogAction.java:10-12 names; default CLOSE (CommonDialogData.java:28).
static EMCMCDialogAction MCD_AfterAction(const FNbtTag* T)
{
	const FString S = MCD_Str(T, TEXT("close"));
	if (S == TEXT("none")) return EMCMCDialogAction::None;
	if (S == TEXT("wait_for_response")) return EMCMCDialogAction::WaitForResponse;
	return EMCMCDialogAction::Close;
}

// Registry names in "type" fields come with their namespace ("minecraft:notice"); a missing one means minecraft.
static FString MCD_Type(const FNbtTag& T)
{
	FString S = MCD_Str(MCD_Field(T, TEXT("type")), FString());
	S.RemoveFromStart(TEXT("minecraft:"));
	return S;
}

// DataOutput.writeUTF: length in bytes as a short, then modified UTF-8 (every UTF-16 unit on its own, zero as two bytes).
static void MCD_WriteUTF(FMCWriter& W, const FString& S)
{
	TArray<uint8> B;
	for (int32 I = 0; I < S.Len(); ++I)
	{
		const uint32 C = (uint16)S[I];
		if (C != 0 && C < 0x80) B.Add((uint8)C);
		else if (C < 0x800) { B.Add((uint8)(0xC0 | (C >> 6))); B.Add((uint8)(0x80 | (C & 63))); }
		else { B.Add((uint8)(0xE0 | (C >> 12))); B.Add((uint8)(0x80 | ((C >> 6) & 63))); B.Add((uint8)(0x80 | (C & 63))); }
	}
	if (B.Num() > 65535) B.Reset(); // writeUTF throws, StringTag then writes ""
	W.WriteUShort((uint16)B.Num());
	W.WriteBytes(B);
}

// Tag.write: the payload without the type byte.
static void MCD_WritePayload(FMCWriter& W, const FNbtTag& T)
{
	switch (T.Type)
	{
	case ENbtType::End: break;
	case ENbtType::Byte: W.WriteByte(T.B); break;
	case ENbtType::Short: W.WriteShort(T.S); break;
	case ENbtType::Int: W.WriteInt(T.I); break;
	case ENbtType::Long: W.WriteLong(T.L); break;
	case ENbtType::Float: W.WriteFloat(T.F); break;
	case ENbtType::Double: W.WriteDouble(T.D); break;
	case ENbtType::ByteArray: W.WriteInt(T.ByteArray.Num()); for (auto V : T.ByteArray) W.WriteByte((int8)V); break;
	case ENbtType::String: MCD_WriteUTF(W, T.Str); break;
	case ENbtType::List: // ListTag.write: a list of mixed types is a list of compounds, other elements wrapped as {"": x}
	{
		ENbtType ET = ENbtType::End;
		for (int32 I = 0; I < T.List.Num(); ++I) ET = I == 0 || T.List[I]->Type == ET ? T.List[I]->Type : ENbtType::Compound;
		for (const TUniquePtr<FNbtTag>& E : T.List) if (E->Type != ET) ET = ENbtType::Compound;
		W.WriteByte((int8)ET);
		W.WriteInt(T.List.Num());
		for (const TUniquePtr<FNbtTag>& E : T.List)
		{
			const bool bWrap = ET == ENbtType::Compound && (E->Type != ENbtType::Compound || (E->Compound.Num() == 1 && E->Compound.Contains(FString())));
			if (bWrap) { W.WriteByte((int8)E->Type); MCD_WriteUTF(W, FString()); }
			MCD_WritePayload(W, *E);
			if (bWrap) W.WriteByte(0);
		}
		break;
	}
	case ENbtType::Compound:
		for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : T.Compound) { W.WriteByte((int8)KV.Value->Type); MCD_WriteUTF(W, KV.Key); MCD_WritePayload(W, *KV.Value); }
		W.WriteByte(0);
		break;
	case ENbtType::IntArray: W.WriteInt(T.IntArray.Num()); for (int32 V : T.IntArray) W.WriteInt(V); break;
	case ENbtType::LongArray: W.WriteInt(T.LongArray.Num()); for (int64 V : T.LongArray) W.WriteLong(V); break;
	}
}

// One Action, registry dispatch on "type" (Action.java:15; ActionTypes.java:10-12; ClickEvent.java:24-32).
static void MCD_ParseAction(const FNbtTag& Tag, FMCMCDialogActionData& Out, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	Out.Type = MCD_Type(Tag);
	if (Out.Type == TEXT("open_url")) Out.Url = MCD_Str(MCD_Field(Tag, TEXT("url")), FString()); // ClickEvent.java:126
	else if (Out.Type == TEXT("run_command")) Out.Command = MCD_Str(MCD_Field(Tag, TEXT("command")), FString()); // ClickEvent.java:136
	else if (Out.Type == TEXT("suggest_command")) Out.Command = MCD_Str(MCD_Field(Tag, TEXT("command")), FString()); // ClickEvent.java:160
	else if (Out.Type == TEXT("show_dialog")) // ClickEvent.java:147: holder tag kept raw (resolved by consumers)
	{
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("dialog"))) Out.Dialog = MoveTemp(*MCD_Clone(*T));
	}
	else if (Out.Type == TEXT("change_page")) Out.Page = MCD_Int(MCD_Field(Tag, TEXT("page")), 1, 1, TNumericLimits<int32>::Max()); // POSITIVE_INT ClickEvent.java:66
	else if (Out.Type == TEXT("copy_to_clipboard")) Out.Value = MCD_Str(MCD_Field(Tag, TEXT("value")), FString()); // ClickEvent.java:78
	else if (Out.Type == TEXT("custom")) // ClickEvent.java:86-91
	{
		Out.Id = MCD_Str(MCD_Field(Tag, TEXT("id")), FString());
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("payload"))) { Out.bHasPayload = true; Out.Payload = MoveTemp(*MCD_Clone(*T)); } // ExtraCodecs.NBT optional
	}
	else if (Out.Type == TEXT("dynamic/run_command")) Out.Command = MCD_Str(MCD_Field(Tag, TEXT("template")), FString()); // CommandTemplate.java:10-12; ParsedTemplate raw string
	else if (Out.Type == TEXT("dynamic/custom")) // CustomAll.java:12-14
	{
		Out.Id = MCD_Str(MCD_Field(Tag, TEXT("id")), FString());
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("additions"))) { Out.bHasPayload = true; Out.Payload = MoveTemp(*MCD_Clone(*T)); } // optional CompoundTag
	}
}

// ActionButton = CommonButtonData merged map + optional action (ActionButton.java:9-12; CommonButtonData.java:11-18).
static void MCD_ParseButton(const FNbtTag& Tag, FMCMCActionButton& Out, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	if (const FNbtTag* T = MCD_Field(Tag, TEXT("label"))) Out.Label = Text(*T); // CommonButtonData.java:12 required
	if (const FNbtTag* T = MCD_Field(Tag, TEXT("tooltip"))) { Out.bHasTooltip = true; Out.Tooltip = Text(*T); } // :13 optional
	Out.Width = MCD_Int(MCD_Field(Tag, TEXT("width")), 150, 1, 1024); // :10,15 default 150, WIDTH_CODEC intRange(1,1024) (Dialog.java:19)
	if (const FNbtTag* T = MCD_Field(Tag, TEXT("action"))) { Out.bHasAction = true; MCD_ParseAction(*T, Out.Action, Regs, Text); } // ActionButton.java:10
}

// One DialogBody, registry dispatch on "type" (DialogBody.java:10-11; DialogBodyTypes.java:10-11).
static void MCD_ParseBody(const FNbtTag& Tag, FMCMCDialogBody& Out, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	Out.Type = MCD_Type(Tag);
	if (Out.Type == TEXT("plain_message")) // PlainMessage.java:12-18
	{
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("contents"))) Out.Contents = Text(*T); // :14 required
		Out.MessageWidth = MCD_Int(MCD_Field(Tag, TEXT("width")), 200, 1, 1024); // :11,15 default 200
	}
	else if (Out.Type == TEXT("item")) // ItemBody.java:12-22
	{
		if (const FNbtTag* It = MCD_Field(Tag, TEXT("item"))) // ItemStackTemplate.CODEC (ItemBody.java:14)
		{
			if (It->Type == ENbtType::String) Out.ItemId = It->Str; // withAlternative: bare Item.CODEC name (ItemStackTemplate.java:29)
			else
			{
				Out.ItemId = MCD_Str(MCD_Field(*It, TEXT("id")), FString()); // "id" item holder name (ItemStackTemplate.java:23)
				Out.ItemCount = MCD_Int(MCD_Field(*It, TEXT("count")), 1, 1, 99); // :24
				if (const FNbtTag* C = MCD_Field(*It, TEXT("components"))) Out.ItemComponents = MoveTemp(*MCD_Clone(*C)); // :25 optional patch
			}
		}
		if (const FNbtTag* D = MCD_Field(Tag, TEXT("description"))) // optional PlainMessage (ItemBody.java:15)
		{
			Out.bHasDescription = true;
			if (D->Type == ENbtType::Compound && D->Find(TEXT("contents")))
			{
				Out.Description = Text(*D->Find(TEXT("contents"))); // PlainMessage.java:14
				Out.DescriptionWidth = MCD_Int(MCD_Field(*D, TEXT("width")), 200, 1, 1024); // :15
			}
			else Out.Description = Text(*D); // withAlternative: bare component (PlainMessage.java:19-21)
		}
		Out.bShowDecorations = MCD_Bool(MCD_Field(Tag, TEXT("show_decorations")), true); // ItemBody.java:16
		Out.bShowTooltip = MCD_Bool(MCD_Field(Tag, TEXT("show_tooltip")), true); // :17
		Out.Width = MCD_Int(MCD_Field(Tag, TEXT("width")), 16, 1, 256); // :18
		Out.Height = MCD_Int(MCD_Field(Tag, TEXT("height")), 16, 1, 256); // :19
	}
}

// One Input: key + control, registry dispatch on "type" (Input.java:9-11; InputControlTypes.java:10-13).
static void MCD_ParseInput(const FNbtTag& Tag, FMCMCDialogInput& Out, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	Out.Key = MCD_Str(MCD_Field(Tag, TEXT("key")), FString()); // Input.java:10
	Out.Type = MCD_Type(Tag); // dispatch key
	if (const FNbtTag* T = MCD_Field(Tag, TEXT("label"))) Out.Label = Text(*T); // "label" required on all four controls
	Out.Width = MCD_Int(MCD_Field(Tag, TEXT("width")), 200, 1, 1024); // TextInput.java:17; NumberRangeInput.java:17; SingleOptionInput.java:16 (n/a for boolean)
	Out.bLabelVisible = MCD_Bool(MCD_Field(Tag, TEXT("label_visible")), true); // TextInput.java:19; SingleOptionInput.java:20
	if (Out.Type == TEXT("boolean")) // BooleanInput.java:10-18
	{
		Out.bInitial = MCD_Bool(MCD_Field(Tag, TEXT("initial")), false); // :13
		Out.OnTrue = MCD_Str(MCD_Field(Tag, TEXT("on_true")), TEXT("true")); // :14
		Out.OnFalse = MCD_Str(MCD_Field(Tag, TEXT("on_false")), TEXT("false")); // :15
	}
	else if (Out.Type == TEXT("number_range")) // NumberRangeInput.java:15-23; RangeInfo map merged into the same compound (:34-43)
	{
		Out.LabelFormat = MCD_Str(MCD_Field(Tag, TEXT("label_format")), TEXT("options.generic_value")); // :19
		Out.RangeStart = MCD_Float(MCD_Field(Tag, TEXT("start")), 0.f); // :37 required
		Out.RangeEnd = MCD_Float(MCD_Field(Tag, TEXT("end")), 0.f); // :38 required
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("initial"))) { Out.bHasRangeInitial = true; Out.RangeInitial = MCD_Float(T, 0.f); } // :39
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("step"))) { Out.bHasStep = true; Out.Step = MCD_Float(T, 0.f); } // POSITIVE_FLOAT :40
	}
	else if (Out.Type == TEXT("single_option")) // SingleOptionInput.java:15-23
	{
		if (const FNbtTag* Opts = MCD_Field(Tag, TEXT("options")); Opts && Opts->Type == ENbtType::List) // :18 non-empty list
			for (const TUniquePtr<FNbtTag>& E : Opts->List) if (E)
			{
				FMCMCDialogInput::FEntry En;
				if (E->Type == ENbtType::String) En.Id = E->Str; // withAlternative: bare string id (Entry CODEC :47-49)
				else
				{
					En.Id = MCD_Str(MCD_Field(*E, TEXT("id")), FString()); // :41
					if (const FNbtTag* D = MCD_Field(*E, TEXT("display"))) { En.bHasDisplay = true; En.Display = Text(*D); } // :42
					En.bInitial = MCD_Bool(MCD_Field(*E, TEXT("initial")), false); // :43
				}
				Out.Entries.Add(MoveTemp(En));
			}
	}
	else if (Out.Type == TEXT("text")) // TextInput.java:15-26
	{
		Out.Initial = MCD_Str(MCD_Field(Tag, TEXT("initial")), FString()); // :20 default ""
		Out.MaxLength = MCD_Int(MCD_Field(Tag, TEXT("max_length")), 32, 1, TNumericLimits<int32>::Max()); // POSITIVE_INT default 32 (:21)
		if (const FNbtTag* ML = MCD_Field(Tag, TEXT("multiline"))) // optional merged map (:22; MultilineOptions :33-42)
		{
			Out.bHasMultiline = true;
			if (const FNbtTag* M = MCD_Field(*ML, TEXT("max_lines"))) { Out.bHasMaxLines = true; Out.MaxLines = MCD_Int(M, 1, 1, TNumericLimits<int32>::Max()); } // POSITIVE_INT (:37)
			if (const FNbtTag* H = MCD_Field(*ML, TEXT("height"))) { Out.bHasMultilineHeight = true; Out.MultilineHeight = MCD_Int(H, 1, 1, 512); } // intRange(1,512) (:38)
		}
	}
}

// CommonDialogData merged into every dialog type's compound (e.g. ConfirmationDialog.java:11).
static void MCD_ParseCommon(const FNbtTag& Tag, FMCMCCommonDialogData& Out, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	if (const FNbtTag* T = MCD_Field(Tag, TEXT("title"))) Out.Title = Text(*T); // CommonDialogData.java:24 required
	if (const FNbtTag* T = MCD_Field(Tag, TEXT("external_title"))) { Out.bHasExternalTitle = true; Out.ExternalTitle = Text(*T); } // :25 optional
	Out.bCanCloseWithEscape = MCD_Bool(MCD_Field(Tag, TEXT("can_close_with_escape")), true); // :26 default true
	Out.bPause = MCD_Bool(MCD_Field(Tag, TEXT("pause")), true); // :27 default true
	Out.AfterAction = MCD_AfterAction(MCD_Field(Tag, TEXT("after_action"))); // :28 default CLOSE
	if (const FNbtTag* Body = MCD_Field(Tag, TEXT("body")); Body && Body->Type == ENbtType::List) { // COMPACT_LIST_CODEC :29; ExtraCodecs.java:414-420: element = one body or a list of bodies
		for (const TUniquePtr<FNbtTag>& E : Body->List) if (E)
		{
			if (E->Type == ENbtType::List)
			{
				for (const TUniquePtr<FNbtTag>& I : E->List) if (I) { FMCMCDialogBody B; MCD_ParseBody(*I, B, Text); Out.Body.Add(MoveTemp(B)); }
			}
			else { FMCMCDialogBody B; MCD_ParseBody(*E, B, Text); Out.Body.Add(MoveTemp(B)); }
		}
	} else if (Body) { FMCMCDialogBody B; MCD_ParseBody(*Body, B, Text); Out.Body.Add(MoveTemp(B)); } // a single body stands without a list
	if (const FNbtTag* Inputs = MCD_Field(Tag, TEXT("inputs")); Inputs && Inputs->Type == ENbtType::List) // :30 list default empty
		for (const TUniquePtr<FNbtTag>& E : Inputs->List) if (E) { FMCMCDialogInput In; MCD_ParseInput(*E, In, Text); Out.Inputs.Add(MoveTemp(In)); }
}

// One dialog holder tag: string = minecraft:dialog registry name, compound = inline dialog (Dialog.java:20-22).
static void MCD_ParseDialogHolder(const FNbtTag& Tag, FMCMCServerDialog& Out, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	if (Tag.Type == ENbtType::String)
	{
		if (Regs)
			if (const TArray<TPair<FString, FNbtTag>>* Reg = Regs->Find(TEXT("minecraft:dialog")))
				for (const TPair<FString, FNbtTag>& KV : *Reg)
					if (KV.Key == (Tag.Str.Contains(TEXT(":")) ? Tag.Str : TEXT("minecraft:") + Tag.Str)) { FMCDialog::ParseDialog(KV.Value, Out, Regs, Text); return; }
		return;
	}
	FMCDialog::ParseDialog(Tag, Out, Regs, Text);
}

bool FMCDialog::ParseDialog(const FNbtTag& Tag, FMCMCServerDialog& Out, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	Out.Type = MCD_Type(Tag); // dispatch key (DialogTypes.java:9-13)
	if (Out.Type.IsEmpty()) return false;
	MCD_ParseCommon(Tag, Out.Common, Text);
	if (Out.Type == TEXT("notice")) // NoticeDialog.java:10-17
	{
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("action"))) MCD_ParseButton(*T, Out.Action, Regs, Text); // :14 optional
		else // DEFAULT_ACTION: CommonButtonData(CommonComponents.GUI_OK, 150), no action (NoticeDialog.java:11-14)
		{
			FNbtTag OkLabel; OkLabel.Type = ENbtType::Compound; // GUI_OK = translatable "gui.ok" (CommonComponents.java:15)
			FNbtTag KeyTag; KeyTag.Type = ENbtType::String; KeyTag.Str = TEXT("gui.ok");
			OkLabel.Compound.Add(TEXT("translate"), MakeUnique<FNbtTag>(MoveTemp(KeyTag)));
			Out.Action.Label = Text(OkLabel);
			Out.Action.Width = 150; // NoticeDialog.java:11
		}
	}
	else if (Out.Type == TEXT("confirmation")) // ConfirmationDialog.java:10-17
	{
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("yes"))) MCD_ParseButton(*T, Out.YesButton, Regs, Text); // :14 required
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("no"))) MCD_ParseButton(*T, Out.NoButton, Regs, Text); // :15 required
	}
	else if (Out.Type == TEXT("server_links") || Out.Type == TEXT("dialog_list") || Out.Type == TEXT("multi_action"))
	{
		if (const FNbtTag* T = MCD_Field(Tag, TEXT("exit_action"))) { Out.bHasExitAction = true; MCD_ParseButton(*T, Out.ExitAction, Regs, Text); } // ServerLinksDialog.java:12; DialogListDialog.java:15; MultiActionDialog.java:14
		Out.Columns = MCD_Int(MCD_Field(Tag, TEXT("columns")), 2, 1, TNumericLimits<int32>::Max()); // POSITIVE_INT default 2 (ServerLinksDialog.java:13; DialogListDialog.java:16; MultiActionDialog.java:15)
		if (Out.Type != TEXT("multi_action")) Out.ButtonWidth = MCD_Int(MCD_Field(Tag, TEXT("button_width")), 150, 1, 1024); // ServerLinksDialog.java:14; DialogListDialog.java:17 (multi_action has none, MultiActionDialog.java:10-18)
		if (Out.Type == TEXT("dialog_list")) // HolderSet<Dialog> "dialogs" required (DialogListDialog.java:14)
		{
			if (const FNbtTag* D = MCD_Field(Tag, TEXT("dialogs")))
			{
				if (D->Type == ENbtType::List) {
					for (const TUniquePtr<FNbtTag>& E : D->List) if (E) { FMCMCServerDialog Sub; MCD_ParseDialogHolder(*E, Sub, Regs, Text); Out.Dialogs.Add(MoveTemp(Sub)); }
				} else if (D->Type == ENbtType::String && D->Str.StartsWith(TEXT("#"))) Out.DialogsTag = D->Str.Mid(1); // tag of the dialog registry
				else { FMCMCServerDialog Sub; MCD_ParseDialogHolder(*D, Sub, Regs, Text); Out.Dialogs.Add(MoveTemp(Sub)); }
			}
		}
		else if (Out.Type == TEXT("multi_action")) // non-empty list "actions" required (MultiActionDialog.java:13)
		{
			if (const FNbtTag* A = MCD_Field(Tag, TEXT("actions")); A && A->Type == ENbtType::List)
				for (const TUniquePtr<FNbtTag>& E : A->List) if (E) { FMCMCActionButton Act; MCD_ParseButton(*E, Act, Regs, Text); Out.Actions.Add(MoveTemp(Act)); }
		}
	}
	return true;
}

// ClientboundShowDialogPacket.java:11-16: Dialog.STREAM_CODEC holder (Dialog.java:23-25):
// VAR_INT id, 0 = inline codec NBT, else registry index id - 1 in minecraft:dialog.
void FMCDialog::ReadShow(FMCReader& R, const FMCRecipeBook::FRegistries* Regs, TFunctionRef<FMCRichText(const FNbtTag&)> Text, FMCMCServerDialog& Out, bool bConfig)
{
	const int32 V = bConfig ? 0 : R.ReadVarInt(); // CONTEXT_FREE_STREAM_CODEC: the bare dialog
	if (V == 0)
	{
		FNbtTag T;
		FMCNbt_ReadTag(R, T, true); // inline dialog in codec (NBT) form
		ParseDialog(T, Out, Regs, Text);
		return;
	}
	if (!Regs) return;
	const TArray<TPair<FString, FNbtTag>>* Reg = Regs->Find(TEXT("minecraft:dialog"));
	if (!Reg || !Reg->IsValidIndex(V - 1)) return;
	ParseDialog((*Reg)[V - 1].Value, Out, Regs, Text);
}

// ClientboundClearDialogPacket.java:9-10: StreamCodec.unit — nothing on the wire.
void FMCDialog::ReadClear(FMCReader&)
{
}

// ServerboundCustomClickActionPacket.java:14-22: Identifier, then the payload tag with its size in bytes in front
// (lengthPrefixed(65536)); FriendlyByteBuf.writeNbt: type byte + payload without a name, no payload = one END byte.
void FMCDialog::WriteCustomClick(FMCWriter& W, const FString& Id, const FNbtTag* Payload)
{
	W.WriteUtf(Id);
	FMCWriter N;
	N.WriteByte(Payload ? (int8)Payload->Type : 0);
	if (Payload) MCD_WritePayload(N, *Payload);
	W.WriteVarInt(N.Data.Num());
	W.WriteBytes(N.Data);
}
