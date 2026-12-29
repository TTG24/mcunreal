// MCTestBlockScreens.cpp — Q184: TestBlockEditScreen + TestInstanceBlockEditScreen and their three packets. Java files as in the header; cites inline.
#include "Gui/MCTestBlockScreens.h"
#include "Gui/MCTooltip.h"  // MCLang: en_us table for titles/labels/button texts
#include "Gui/MCGuiDraw.h"  // MCGui_Width / MCGui_Split (MCGuiDraw.h:14,16)
#include "Gui/MCEditBox.h"  // FMCBoxInput::Bar

namespace {

// BlockPos.asLong (BlockPos.java:45-52,103-108), written by BlockPos.STREAM_CODEC; same formula as MCStructureScreens.cpp:9-12.
int64 MCtestPackBlockPos(int32 X, int32 Y, int32 Z)
{
	return ((int64)(X & 0x3FFFFFF) << 38) | (int64)(Y & 0xFFF) | ((int64)(Z & 0x3FFFFFF) << 12);
}

// Identifier.toString (Identifier.java:125-127) after tryParse: no separator, or an empty namespace -> default "minecraft" (withDefaultNamespace :48-50);
// same as MCIdentifierToString (MCStructureScreens.cpp:37-42).
FString MCInstanceIdToString(const FString& S)
{
	const int32 Sep = S.Find(TEXT(":"));
	if (Sep != INDEX_NONE) return Sep != 0 ? S.Left(Sep) + TEXT(":") + S.Mid(Sep + 1) : TEXT("minecraft:") + S.Mid(1);
	return TEXT("minecraft:") + S;
}

// TestBlockMode.getDisplayName = translatable("test_block.mode." + name) (TestBlockMode.java:26; names start/log/fail/accept :11-14).
const TCHAR* MCtestModeNameKey(EMCTestBlockMode M)
{
	switch (M)
	{
	case EMCTestBlockMode::Start: return TEXT("test_block.mode.start");
	case EMCTestBlockMode::Log: return TEXT("test_block.mode.log");
	case EMCTestBlockMode::Fail: return TEXT("test_block.mode.fail");
	case EMCTestBlockMode::Accept: return TEXT("test_block.mode.accept");
	}
	return TEXT("test_block.mode.fail");
}

// TestBlockMode.getDetailedMessage = translatable("test_block.mode_info." + name) (TestBlockMode.java:27; TBES:68).
const TCHAR* MCtestModeInfoKey(EMCTestBlockMode M)
{
	switch (M)
	{
	case EMCTestBlockMode::Start: return TEXT("test_block.mode_info.start");
	case EMCTestBlockMode::Log: return TEXT("test_block.mode_info.log");
	case EMCTestBlockMode::Fail: return TEXT("test_block.mode_info.fail");
	case EMCTestBlockMode::Accept: return TEXT("test_block.mode_info.accept");
	}
	return TEXT("test_block.mode_info.fail");
}

// rotationDisplay (TIBES:122-130): the literal "0"/"90"/"180"/"270" per Rotation.
const TCHAR* MCtestRotationDisplay(EMCStructureRotation R)
{
	switch (R)
	{
	case EMCStructureRotation::None: return TEXT("0");
	case EMCStructureRotation::Clockwise90: return TEXT("90");
	case EMCStructureRotation::Clockwise180: return TEXT("180");
	case EMCStructureRotation::Counterclockwise90: return TEXT("270");
	}
	return TEXT("0");
}

} // namespace

// ---- FMCTestBlockScreen ----

FMCTestBlockScreen FMCTestBlockScreen::Open(const FNbtTag& Nbt, const FIntVector& Pos)
{
	// TestBlockEntity.loadAdditional (TBE:40-44); the screen ctor takes position, mode and message from the block (TBES:27-32).
	FMCTestBlockScreen S;
	S.BlockX = Pos.X; S.BlockY = Pos.Y; S.BlockZ = Pos.Z;
	const FNbtTag* T = Nbt.Find(TEXT("mode")); // TestBlockMode.CODEC = StringRepresentable.fromEnum, the lowercase name (TestBlockMode.java:16,31-33); default FAIL (TBE:41).
	if (T && T->Type == ENbtType::String)
	{
		if (T->Str == TEXT("start")) S.Mode = EMCTestBlockMode::Start;
		else if (T->Str == TEXT("log")) S.Mode = EMCTestBlockMode::Log;
		else if (T->Str == TEXT("accept")) S.Mode = EMCTestBlockMode::Accept;
	}
	S.ModeIndex = (int32)S.Mode; // MODES = List.of(values()) (TBES:19): index = the ordinal (CycleButton.java:137-138).
	S.MessageEdit.MaxLength = 128;                               // setMaxLength(128) (TBES:37).
	S.MessageEdit.Hint = MCLang(TEXT("test_block.message"));     // the ctor hint component (TBES:36).
	const FNbtTag* M = Nbt.Find(TEXT("message"));
	S.MessageEdit.Value = M ? M->Str : TEXT("");                 // getStringOr("message", "") (TBE:42, default TBE:20,23); setValue(message) (TBES:38).
	return S;
}

void FMCTestBlockScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	KeyFocus.Mouse(Mx, My);
	L.InGameBackground(GuiW, GuiH); // isInGameUi true (TBES:71-74) -> fillGradient (Screen.extractTransparentBackground, as MCStructureScreens.cpp:227).
	const int32 HW = GuiW / 2;
	// EditBox geometry (TBES:36-38); Width lambda = font.width, as MCStructureScreens.cpp:240-241.
	MessageEdit.X = HW - 152; MessageEdit.Y = 80; MessageEdit.W = 240; MessageEdit.H = 20;
	MessageEdit.Width = [](const FString& S2) { return MCGui_Width(MCPlainText(S2)); };
	const bool bShowMessage = Mode != EMCTestBlockMode::Start; // updateMode setVisible(value != START) (TBES:91-94).
	// super.extractRenderState (TBES:62) draws the renderables in addRenderableWidget order (TBES:39-48).
	if (bShowMessage) MessageEdit.Draw(L, NowMs); // messageEdit (TBES:39); invisible in START mode.
	FMCButton ModeBtn; ModeBtn.X = HW - 4 - 150; ModeBtn.Y = 185; ModeBtn.W = 50; ModeBtn.H = 20; // the mode cycle bounds (TBES:45).
	ModeBtn.Text = MCPlainText(MCLang(MCtestModeNameKey(Mode))); // displayOnlyValue label = mode.getDisplayName() (TBES:41-44; TestBlockMode.java:26).
	KeyFocus.Mark(ModeBtn); ModeBtn.Draw(L, Mx, My, NowMs);
	FMCButton DoneBtn; DoneBtn.X = HW - 4 - 150; DoneBtn.Y = 210; DoneBtn.W = 150; DoneBtn.H = 20; DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done"))); // gui.done (TBES:47; CommonComponents.java:16).
	KeyFocus.Mark(DoneBtn); DoneBtn.Draw(L, Mx, My, NowMs);
	FMCButton CancelBtn; CancelBtn.X = HW + 4; CancelBtn.Y = 210; CancelBtn.W = 150; CancelBtn.H = 20; CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // gui.cancel (TBES:48; CommonComponents.java:18).
	KeyFocus.Mark(CancelBtn); CancelBtn.Draw(L, Mx, My, NowMs);
	// extractRenderState body (TBES:61-69), after super (:62).
	L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.test_block"))), HW, 10, -1); // TITLE = Blocks.TEST_BLOCK.getDescriptionId() (TBES:20,63; Blocks.java:4522-4523 "test_block").
	if (bShowMessage) L.String(MCPlainText(MCLang(TEXT("test_block.message"))), HW - 153, 70, -6250336); // MESSAGE_LABEL (TBES:21,64-66).
	L.String(MCPlainText(MCLang(MCtestModeInfoKey(Mode))), HW - 153, 174, -6250336); // mode.getDetailedMessage() (TBES:68; TestBlockMode.java:27).
}

FMCTestBlockScreen::EHit FMCTestBlockScreen::Hit(int32 GuiW, double Mx, double My) const
{
	const int32 HW = GuiW / 2;
	auto In = [&](int32 X, int32 Y, int32 W2) { return Mx >= X && My >= Y && Mx < X + W2 && My < Y + 20; }; // areCoordinatesInRectangle (AW:321-323).
	// children in addRenderableWidget order (TBES:39-48); mouseClicked takes the first active child, isActive = visible && active (AW:122-125,232-235).
	if (Mode != EMCTestBlockMode::Start && In(HW - 152, 80, 240)) return EHit::MessageBox; // messageEdit (TBES:36-39), visible outside START (TBES:93).
	if (In(HW - 4 - 150, 185, 50)) return EHit::Mode;    // the mode cycle (TBES:41-46).
	if (In(HW - 4 - 150, 210, 150)) return EHit::Done;   // gui.done (TBES:47).
	if (In(HW + 4, 210, 150)) return EHit::Cancel;       // gui.cancel (TBES:48).
	return EHit::None;
}

FMCEditBox* FMCTestBlockScreen::Box(EHit H)
{
	switch (H)
	{
	case EHit::MessageBox: return &MessageEdit;
	default: return nullptr;
	}
}

bool FMCTestBlockScreen::Cycles(EHit H) { return H == EHit::Mode; }
int32 FMCTestBlockScreen::Click(EHit H, int32 Delta)
{
	switch (H)
	{
	case EHit::Done: return 1; // onDone (TBES:76-80): message = messageEdit.getValue() (:77), send ServerboundSetTestBlockPacket (:78), close; the caller reads MessageEdit.Value for Write.
	case EHit::Cancel: return -1; // onCancel (TBES:87-89): close only.
	case EHit::Mode: // cycleValue over MODES (TBES:41-46; AbstractCycleButton): index = positiveModulo(index + delta, 4), then updateMode (TBES:91-94).
		ModeIndex = (ModeIndex + Delta + 4) % 4;
		Mode = (EMCTestBlockMode)(uint8)ModeIndex;
		return -1;
	default: return -1;
	}
}

bool FMCTestBlockScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	if (Vk == 41) return true; // escape (InputWithModifiers.java:26-28): Screen.keyPressed -> onClose (TBES:82-85); the caller closes.
	// messageEdit holds the initial focus (setInitialFocus TBES:52-58) and takes the other keys (Screen.keyPressed);
	// Enter 40 and Space 44 press a button only when it has the keyboard focus — no button here has it.
	MessageEdit.Key(Vk, bShift, bCtrl, Clipboard);
	return true;
}

void FMCTestBlockScreen::Char(TCHAR C) { MessageEdit.Char(C); } // charTyped on the focused edit box (EditBox.java:369-383).

void FMCTestBlockScreen::Write(FMCWriter& W, const FIntVector& Pos, EMCTestBlockMode Mode, const FString& Message)
{
	// ServerboundSetTestBlockPacket.STREAM_CODEC (SSBT:12-20), fields in composite order.
	W.WriteLong(MCtestPackBlockPos(Pos.X, Pos.Y, Pos.Z)); // BlockPos.STREAM_CODEC (SSBT:13), the packed long as MCStructureScreens.cpp:206.
	W.WriteVarInt((int32)Mode); // TestBlockMode.STREAM_CODEC = enumCodec(mode.id) -> VarInt (SSBT:15; TestBlockMode.java:17; ids :11-14).
	W.WriteUtf(Message);        // STRING_UTF8 (SSBT:17).
}

// ---- FMCTestInstanceBlockScreen ----

FMCTestInstanceBlockScreen FMCTestInstanceBlockScreen::Open(const FNbtTag& Nbt, const FIntVector& Pos, const TFunctionRef<FMCRichText(const FNbtTag&)>& Text)
{
	// TestInstanceBlockEntity.loadAdditional reads "data" with Data.CODEC (TIBE:159-163,418-427); the field defaults TIBE:65-68.
	FMCTestInstanceBlockScreen S;
	S.BlockX = Pos.X; S.BlockY = Pos.Y; S.BlockZ = Pos.Z;
	const FNbtTag* Data = Nbt.Find(TEXT("data")); // (:160).
	const FNbtTag* T = Data ? Data->Find(TEXT("test")) : nullptr; // optionalFieldOf("test") (TIBE:420): the Identifier string.
	if (T && T->Type == ENbtType::String) S.IdEdit.Value = T->Str; // setValue(test.get().identifier().toString()) (TIBES:57-60); absent leaves the EditBox default "".
	S.IdEdit.MaxLength = 128;                                   // setMaxLength(128) (TIBES:56).
	S.IdEdit.Hint = MCLang(TEXT("test_instance_block.test_id")); // the ctor hint component (TIBES:55).
	// "size" (TIBE:421): Vec3i.CODEC = Codec.INT_STREAM with Util.fixedSize 3 (Vec3i.java:15-16); the default is Vec3i.ZERO (TIBE:67).
	int32 Sz[3] = { 0, 0, 0 };
	T = Data ? Data->Find(TEXT("size")) : nullptr;
	if (T && T->Type == ENbtType::List)
	{
		for (int32 I = 0; I < 3 && I < T->List.Num(); ++I) if (T->List[I] && T->List[I]->Type == ENbtType::Int) Sz[I] = T->List[I]->I;
	}
	else if (T && T->Type == ENbtType::IntArray)
	{
		for (int32 I = 0; I < 3 && I < T->IntArray.Num(); ++I) Sz[I] = T->IntArray[I];
	}
	S.SizeXEdit.MaxLength = 15; S.SizeXEdit.Value = LexToString(Sz[0]); // setSize (TIBES:77,132-136): Integer.toString; hints structure_block.size.x/y/z (TIBES:68,71,74).
	S.SizeYEdit.MaxLength = 15; S.SizeYEdit.Value = LexToString(Sz[1]);
	S.SizeZEdit.MaxLength = 15; S.SizeZEdit.Value = LexToString(Sz[2]);
	S.SizeXEdit.Hint = MCLang(TEXT("structure_block.size.x"));
	S.SizeYEdit.Hint = MCLang(TEXT("structure_block.size.y"));
	S.SizeZEdit.Hint = MCLang(TEXT("structure_block.size.z"));
	T = Data ? Data->Find(TEXT("rotation")) : nullptr; // Rotation.CODEC = StringRepresentable.fromEnum, the uppercase name (Rotation.java:22); default NONE (TIBE:67).
	if (T && T->Type == ENbtType::String)
	{
		if (T->Str == TEXT("CLOCKWISE_90")) S.Rotation = EMCStructureRotation::Clockwise90;
		else if (T->Str == TEXT("CLOCKWISE_180")) S.Rotation = EMCStructureRotation::Clockwise180;
		else if (T->Str == TEXT("COUNTERCLOCKWISE_90")) S.Rotation = EMCStructureRotation::Counterclockwise90;
	}
	S.RotationIndex = (int32)S.Rotation; // the cycle initial index over Rotation.values() (TIBES:79-80; CycleButton.java:137-138).
	T = Data ? Data->Find(TEXT("ignore_entities")) : nullptr; // Codec.BOOL (TIBE:423); default false (TIBE:67).
	S.bIncludeEntities = !T || T->B == 0; // the onOff initial value = !ignoreEntities (TIBES:85).
	T = Data ? Data->Find(TEXT("error_message")) : nullptr; // ComponentSerialization.CODEC optionalFieldOf (TIBE:425).
	if (T) { S.bHasError = true; S.Error = Text(*T); } // errorMessage() present (TIBES:190-197); the synced tag from the block entity goes to the caller's SetStatus path the same way.
	return S;
}

float FMCTestInstanceBlockScreen::ExactWidgetSize(int32 Count) { return (float)(316 - (Count - 1) * 8) / Count; } // exactWidgetSize (TIBES:148-150): WIDTH 316 (TIBES:32), BUTTON_PADDING 8 (TIBES:31).

int32 FMCTestInstanceBlockScreen::WidgetSize(int32 Count) { return (int32)ExactWidgetSize(Count); } // widgetSize (TIBES:144-146): (int) truncates; widgetSize(5) = 56 (284/5 = 56.8F).

int32 FMCTestInstanceBlockScreen::WidgetX(int32 GuiW, int32 Index, int32 Count)
{
	// widgetX (TIBES:138-142): (int)(leftEdge + index * (8.0F + exactWidgetSize(count))); leftEdge = width / 2 - 158 (TIBES:139,51).
	return (int32)((float)(GuiW / 2 - 158) + Index * (8.0f + ExactWidgetSize(Count)));
}

int32 FMCTestInstanceBlockScreen::ParseSize(const FString& V)
{
	// parseSize (TIBES:207-213): Math.clamp(Integer.parseInt(value), 1, 48), NumberFormatException -> 1.
	int32 Out = 1;
	return LexTryParseString(Out, *V) ? FMath::Clamp(Out, 1, 48) : 1;
}

void FMCTestInstanceBlockScreen::UpdateTestInfo()
{
	// updateTestInfo (TIBES:163-170): valid = sendToServer(isInit ? INIT : QUERY) — the caller sent that packet through WriteAction;
	// when the id does not parse the info widget shows the red invalid-id note (:165-167). updateSaveState (:169) is derived by AllowSaving() in Draw/Hit (:114-120).
	if (!IdValid())
	{
		Description = MCPlainText(MCLang(TEXT("test_instance.description.invalid_id")));
		if (Description.Num()) { Description[0].bHasColor = true; Description[0].Color = 0xFF0000; } // withStyle(ChatFormatting.RED) (TIBES:166).
	}
}

void FMCTestInstanceBlockScreen::SetStatus(const FMCRichText& Status, bool bHasSize, int32 SX, int32 SY, int32 SZ)
{
	// setStatus (TIBES:188-201).
	FMCRichText D; // description = Component.empty() (:189).
	if (bHasError) // errorMessage.ifPresent (:190-197).
	{
		// translatable("test_instance.description.failed", [arg]) (:194): the lang string is "Failed: %s" (MCLang.generated.h:8717),
		// so the styled error takes the %s place — prefix text, the red component, then any suffix.
		FString Failed = MCLang(TEXT("test_instance.description.failed"));
		const int32 At = Failed.Find(TEXT("%s"));
		if (At != INDEX_NONE) { D = MCPlainText(Failed.Left(At)); Failed = Failed.RightChop(At + 2); }
		else D = MCPlainText(Failed);
		FMCTextRun Red; Red.bHasColor = true; Red.Color = 0xFF0000; D.Add(Red); // Component.empty().withStyle(ChatFormatting.RED) (:194).
		for (const FMCTextRun& N : Error) D.Add(N); // .append(error) (:194).
		if (!Failed.IsEmpty()) { FMCTextRun Suf; Suf.Text = Failed; D.Add(Suf); }
		FMCTextRun Nl; Nl.Text = TEXT("\n\n"); D.Add(Nl); // .append("\n\n") (:196).
	}
	D.Append(Status); // description.append(status) (:198).
	Description = D;
	if (bHasSize) // size.ifPresent(this::setSize) (:200).
	{
		SizeXEdit.Value = LexToString(SX); SizeYEdit.Value = LexToString(SY); SizeZEdit.Value = LexToString(SZ); // setSize (TIBES:132-136).
	}
}

bool FMCTestInstanceBlockScreen::Cycles(EHit H) { return H == EHit::Rotation || H == EHit::IncludeEntities; }
int32 FMCTestInstanceBlockScreen::Click(EHit H, int32 Delta)
{
	switch (H)
	{
	case EHit::Reset: return (int32)EMCTestInstanceAction::Reset;   // the reset button (TIBES:90-93): sendToServer(RESET), then close.
	case EHit::Save: return (int32)EMCTestInstanceAction::Save;     // the save button (TIBES:94-97): SAVE, then close.
	case EHit::Export: return (int32)EMCTestInstanceAction::Export; // the export button (TIBES:98-103): EXPORT, then close.
	case EHit::Run: return (int32)EMCTestInstanceAction::Run;       // the run button (TIBES:105-108): RUN, then close.
	case EHit::Done: return (int32)EMCTestInstanceAction::Set;      // onDone (TIBES:172-175): sendToServer(SET), then onClose.
	case EHit::IncludeEntities: // the onOff cycle (TIBES:84-88): clicking toggles the displayed value; no listener.
		bIncludeEntities = !bIncludeEntities;
		return -1;
	case EHit::Rotation: // cycleValue(1) over Rotation.values() (TIBES:78-83; AbstractCycleButton), listener updateSaveState (TIBES:82,114-120) — derived by AllowSaving().
		RotationIndex = (RotationIndex + Delta + 4) % 4;
		Rotation = (EMCStructureRotation)(uint8)RotationIndex;
		return -1;
	default: return -1; // Cancel closes only (TIBES:203-205); the edit boxes and the info widget send nothing.
	}
}

// setFocused handoff (EditBox.java:558-569 via AbstractContainerEventHandler.java:25-37): the focused box's bFocused follows Focus;
// input events arrive between frames, so Key/Char/Click sync the flags instead of waiting for Draw (MCGameRulesScreen.cpp:282-292 precedent).
void FMCTestInstanceBlockScreen::SyncFocus()
{
	IdEdit.bFocused = Focus == (int32)EHit::IdBox;
	SizeXEdit.bFocused = Focus == (int32)EHit::SizeXBox;
	SizeYEdit.bFocused = Focus == (int32)EHit::SizeYBox;
	SizeZEdit.bFocused = Focus == (int32)EHit::SizeZBox;
}

bool FMCTestInstanceBlockScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	if (Vk == 41) return true; // escape: Screen.keyPressed -> onClose (the default), the caller closes (TIBES:203-205).
	// The focused edit box takes the keys (Screen.java:134-165 routes to the focused child; EditBox.java:285-357): idEdit has the initial
	// focus (Screen.java:175-183 setInitialFocus, the first child TIBES:55-63), a click on a size box moves it (ContainerEventHandler.java:47-51).
	// Its responder updateTestInfo(false) (TIBES:62) — after an idEdit change the caller sends QUERY through WriteAction and calls UpdateTestInfo.
	// Enter 40 and Space 44 press a button only with keyboard focus; none has it here.
	SyncFocus();
	if (FMCEditBox* B = Box((EHit)Focus)) B->Key(Vk, bShift, bCtrl, Clipboard);
	return true;
}

void FMCTestInstanceBlockScreen::Char(TCHAR C) // charTyped on the focused edit box (EditBox.java:369-383).
{
	SyncFocus();
	if (FMCEditBox* B = Box((EHit)Focus)) B->Char(C);
}

bool FMCTestInstanceBlockScreen::Wheel(int32 GuiW, double Mx, double My, double ScrollY)
{
	// AbstractScrollArea mouseScrolled with scrollRate 9 (as MCServerNotices.cpp:52-57), over the info widget or its bar.
	const int32 LeftEdge = GuiW / 2 - 158; // leftEdge (TIBES:51).
	TArray<FMCRichText> Lines; MCGui_Split(Description, 316 - 8, Lines); // maxWidth = width - totalInnerPadding 8 (AbstractTextAreaWidget.java:85-91).
	const int32 ContentH = Lines.Num() * 9 + 8; // contentHeight = innerHeight (lineHeight 9) + inner padding (as MCServerNotices.cpp:20).
	const int32 MaxScroll = ContentH - 72; // the widget is 316x72 (TIBES:64).
	if (MaxScroll <= 0 || Mx < LeftEdge || My < 70 || Mx >= LeftEdge + 316 + 6 || My >= 70 + 72) return false; // the box or the 6px bar to its right.
	Scroll = FMath::Clamp(Scroll - ScrollY * 9.0, 0.0, (double)MaxScroll);
	return true;
}

void FMCTestInstanceBlockScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	KeyFocus.Mouse(Mx, My);
	L.InGameBackground(GuiW, GuiH); // isInGameUi true (TIBES:215-218).
	const int32 HW = GuiW / 2, LeftEdge = HW - 158; // leftEdge (TIBES:51).
	const int32 ActionCount = bIncludeExport ? 3 : 2; // actionButtonCount (TIBES:52-53); includeExport = DevUtil.IS_RUNNING_IN_IDE (TIBES:52), false in the built client (DevUtil.java:7-31).
	const int32 ButtonSize = WidgetSize(ActionCount); // buttonSize (TIBES:54).
	const bool bAllowSaving = AllowSaving(); // updateSaveState (TIBES:114-120): save and export active only with Rotation.NONE and a parseable id.
	// EditBox geometry (TIBES:55,68-77); Width lambda = font.width, as MCStructureScreens.cpp:240-241.
	IdEdit.X = LeftEdge; IdEdit.Y = 40; IdEdit.W = 316; IdEdit.H = 20;
	SizeXEdit.X = WidgetX(GuiW, 0, 5); SizeXEdit.Y = 160; SizeXEdit.W = WidgetSize(5); SizeXEdit.H = 20;
	SizeYEdit.X = WidgetX(GuiW, 1, 5); SizeYEdit.Y = 160; SizeYEdit.W = WidgetSize(5); SizeYEdit.H = 20;
	SizeZEdit.X = WidgetX(GuiW, 2, 5); SizeZEdit.Y = 160; SizeZEdit.W = WidgetSize(5); SizeZEdit.H = 20;
	IdEdit.Width = SizeXEdit.Width = SizeYEdit.Width = SizeZEdit.Width =
		[](const FString& S2) { return MCGui_Width(MCPlainText(S2)); };
	// super.extractRenderState (TIBES:154) draws the renderables in addRenderableWidget order (TIBES:63-110).
	IdEdit.Draw(L, NowMs); // idEdit (TIBES:55-63).
	// infoWidget (FittingMultiLineTextWidget TIBES:64-65) at (LeftEdge, 70, 316, 72): the AbstractTextAreaWidget background widget/text_field,
	// highlighted when hovered (AbstractTextAreaWidget.java:12-14,113-120; as MCServerNotices.cpp:83-86).
	const int32 IX = LeftEdge, IY = 70;
	TArray<FMCRichText> Lines; MCGui_Split(Description, 316 - 8, Lines); // maxWidth = width - totalInnerPadding 8 (AbstractTextAreaWidget.java:85-91).
	const int32 ContentH = Lines.Num() * 9 + 8; // contentHeight = innerHeight + inner padding (as MCServerNotices.cpp:20).
	const bool bInfoHl = Mx >= IX && My >= IY && Mx < IX + 316 && My < IY + 72; // isHighlighted (AbstractWidget.java:223-230).
	L.Sprite(MCWidgetSprite(true, bInfoHl, TEXT("widget/text_field"), TEXT("widget/text_field"), TEXT("widget/text_field_highlighted"), TEXT("widget/text_field_highlighted")), IX, IY, 316, 72, -1);
	const int32 MaxScroll = FMath::Max(0, ContentH - 72);
	const double Sc = FMath::Clamp(Scroll, 0.0, (double)MaxScroll);
	L.Clip(IX + 1, IY + 1, IX + 316 - 1, IY + 72 - 1); // scissor (AbstractTextAreaWidget.java extractWidgetRenderState; as MCServerNotices.cpp:89).
	int32 LineY = IY + 4 - (int32)Sc; // inner padding 4 and translate(0, -scrollAmount) (AbstractTextAreaWidget.java:130-136).
	for (const FMCRichText& Ln : Lines) { L.String(Ln, IX + 4, LineY, -1); LineY += 9; } // left aligned, lineHeight 9 (MultiLineTextWidget.java:57-67).
	L.Unclip();
	if (MaxScroll > 0) // the scroll bar sits right of the box (AbstractScrollArea; as MCServerNotices.cpp:93-98).
	{
		const int32 BarH = FMath::Clamp(72 * 72 / ContentH, 32, FMath::Max(72 - 8, 32)); // scrollerHeight (MCServerNotices.cpp:50).
		FMCBoxInput::Bar(&Description, Scroll, IX + 316, IY, 72, MaxScroll, BarH); // the held bar (AbstractScrollArea.java:38-55)
		L.Sprite(TEXT("widget/scroller_background"), IX + 316, IY, 6, 72);
		L.Sprite(TEXT("widget/scroller"), IX + 316, FMath::Max(IY, (int32)Sc * (72 - BarH) / MaxScroll + IY), 6, BarH);
	}
	SizeXEdit.Draw(L, NowMs); // sizeXEdit (TIBES:68-70), added after the info widget (:65).
	SizeYEdit.Draw(L, NowMs); // sizeYEdit (TIBES:71-73).
	SizeZEdit.Draw(L, NowMs); // sizeZEdit (TIBES:74-76).
	// the rotation cycle and the includeEntities onOff, displayOnlyValue (TIBES:78-88).
	FMCButton RotBtn; RotBtn.X = WidgetX(GuiW, 3, 5); RotBtn.Y = 160; RotBtn.W = WidgetSize(5); RotBtn.H = 20;
	RotBtn.Text = MCPlainText(MCtestRotationDisplay(Rotation)); // the rotationDisplay literals (TIBES:122-130).
	KeyFocus.Mark(RotBtn); RotBtn.Draw(L, Mx, My, NowMs);
	FMCButton EntBtn; EntBtn.X = WidgetX(GuiW, 4, 5); EntBtn.Y = 160; EntBtn.W = WidgetSize(5); EntBtn.H = 20;
	EntBtn.Text = MCPlainText(MCLang(bIncludeEntities ? TEXT("options.on") : TEXT("options.off"))); // the onOff displayOnlyValue label (CycleButton.java:17).
	KeyFocus.Mark(EntBtn); EntBtn.Draw(L, Mx, My, NowMs);
	// the action buttons (TIBES:89-103); save/export active per updateSaveState (TIBES:114-120), the disabled sprite when not (AW:37).
	auto Btn = [&](const FMCRichText& T, int32 X, int32 Y, int32 W2, bool bActive)
	{
		FMCButton B; B.X = X; B.Y = Y; B.W = W2; B.H = 20; B.Text = T; B.bActive = bActive; KeyFocus.Mark(B); B.Draw(L, Mx, My, NowMs);
	};
	Btn(MCPlainText(MCLang(TEXT("test_instance.action.reset"))), WidgetX(GuiW, 0, ActionCount), 185, ButtonSize, true);          // (:90-93).
	Btn(MCPlainText(MCLang(TEXT("test_instance.action.save"))), WidgetX(GuiW, 1, ActionCount), 185, ButtonSize, bAllowSaving);  // (:94-97,116).
	if (bIncludeExport) Btn(MCPlainText(TEXT("Export Structure")), WidgetX(GuiW, 2, ActionCount), 185, ButtonSize, bAllowSaving); // the literal (TIBES:99,117-119).
	// the bottom row (TIBES:105-110).
	Btn(MCPlainText(MCLang(TEXT("test_instance.action.run"))), WidgetX(GuiW, 0, 3), 210, WidgetSize(3), true);  // (:105-108).
	Btn(MCPlainText(MCLang(TEXT("gui.done"))), WidgetX(GuiW, 1, 3), 210, WidgetSize(3), true);                   // (:109).
	Btn(MCPlainText(MCLang(TEXT("gui.cancel"))), WidgetX(GuiW, 2, 3), 210, WidgetSize(3), true);                 // (:110).
	// extractRenderState body (TIBES:153-161), after super (:154).
	L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.test_instance_block"))), HW, 10, -1); // the title = the block name (TIBES:45; Blocks.java:4525-4526 "test_instance_block").
	L.String(MCPlainText(MCLang(TEXT("test_instance_block.test_id"))), LeftEdge, 30, -6250336);   // ID_LABEL (TIBES:27,157).
	L.String(MCPlainText(MCLang(TEXT("test_instance_block.size"))), LeftEdge, 150, -6250336);    // SIZE_LABEL (TIBES:28,158).
	L.String(MCPlainText(MCLang(TEXT("test_instance_block.rotation"))), RotBtn.X, 150, -6250336); // ROTATION_LABEL at the rotation button's x (TIBES:30,159).
	L.String(MCPlainText(MCLang(TEXT("test_instance_block.entities"))), EntBtn.X, 150, -6250336);  // INCLUDE_ENTITIES_LABEL (TIBES:29,160).
}

FMCTestInstanceBlockScreen::EHit FMCTestInstanceBlockScreen::Hit(int32 GuiW, double Mx, double My) const
{
	const int32 LeftEdge = GuiW / 2 - 158; // leftEdge (TIBES:51).
	const int32 ActionCount = bIncludeExport ? 3 : 2; // actionButtonCount (TIBES:52-53).
	const int32 ButtonSize = WidgetSize(ActionCount); // buttonSize (TIBES:54).
	const bool bAllowSaving = AllowSaving(); // updateSaveState (TIBES:114-120).
	auto In = [&](int32 X, int32 Y, int32 W2) { return Mx >= X && My >= Y && Mx < X + W2 && My < Y + 20; }; // areCoordinatesInRectangle (AW:321-323).
	// children in addRenderableWidget order (TIBES:63-110); mouseClicked takes the first active child, isActive = visible && active (AW:122-125,232-235).
	if (In(LeftEdge, 40, 316)) return EHit::IdBox; // idEdit (TIBES:55-63).
	// infoWidget (TIBES:64-65) at (LeftEdge, 70, 316, 72); its 6px bar sits right of the box when it scrolls (AbstractScrollArea.isOverScrollbar, as MCServerNotices.cpp:108).
	TArray<FMCRichText> Lines; MCGui_Split(Description, 316 - 8, Lines);
	const int32 ContentH = Lines.Num() * 9 + 8;
	if (ContentH > 72 && Mx >= LeftEdge + 316 && Mx <= LeftEdge + 316 + 6 && My >= 70 && My < 70 + 72) return EHit::InfoScroll;
	if (Mx >= LeftEdge && My >= 70 && Mx < LeftEdge + 316 && My < 70 + 72) return EHit::InfoBox;
	if (In(WidgetX(GuiW, 0, 5), 160, WidgetSize(5))) return EHit::SizeXBox;             // sizeXEdit (TIBES:68-70).
	if (In(WidgetX(GuiW, 1, 5), 160, WidgetSize(5))) return EHit::SizeYBox;             // sizeYEdit (TIBES:71-73).
	if (In(WidgetX(GuiW, 2, 5), 160, WidgetSize(5))) return EHit::SizeZBox;             // sizeZEdit (TIBES:74-76).
	if (In(WidgetX(GuiW, 3, 5), 160, WidgetSize(5))) return EHit::Rotation;             // the rotation cycle (TIBES:78-83).
	if (In(WidgetX(GuiW, 4, 5), 160, WidgetSize(5))) return EHit::IncludeEntities;      // the onOff (TIBES:84-88).
	if (In(WidgetX(GuiW, 0, ActionCount), 185, ButtonSize)) return EHit::Reset;         // (:90-93).
	if (bAllowSaving && In(WidgetX(GuiW, 1, ActionCount), 185, ButtonSize)) return EHit::Save;    // (:94-97,116).
	if (bIncludeExport && bAllowSaving && In(WidgetX(GuiW, 2, ActionCount), 185, ButtonSize)) return EHit::Export; // (:98-103,117-119).
	if (In(WidgetX(GuiW, 0, 3), 210, WidgetSize(3))) return EHit::Run;    // (:105-108).
	if (In(WidgetX(GuiW, 1, 3), 210, WidgetSize(3))) return EHit::Done;   // (:109).
	if (In(WidgetX(GuiW, 2, 3), 210, WidgetSize(3))) return EHit::Cancel; // (:110).
	return EHit::None;
}

FMCEditBox* FMCTestInstanceBlockScreen::Box(EHit H)
{
	switch (H)
	{
	case EHit::IdBox: return &IdEdit;
	case EHit::SizeXBox: return &SizeXEdit;
	case EHit::SizeYBox: return &SizeYEdit;
	case EHit::SizeZBox: return &SizeZEdit;
	default: return nullptr;
	}
}

void FMCTestInstanceBlockScreen::WriteAction(FMCWriter& W, const FIntVector& Pos, EMCTestInstanceAction Action, bool bHasTest, const FString& TestId,
	int32 SX, int32 SY, int32 SZ, EMCStructureRotation Rot, bool bIgnoreEntities)
{
	// ServerboundTestInstanceBlockActionPacket.STREAM_CODEC (STIBA:19-27): pos, action, data.
	W.WriteLong(MCtestPackBlockPos(Pos.X, Pos.Y, Pos.Z)); // BlockPos.STREAM_CODEC (STIBA:20), the packed long as MCStructureScreens.cpp:206.
	W.WriteVarInt((int32)Action); // Action.STREAM_CODEC = enumCodec(id) -> VarInt (STIBA:22,58-60); ids INIT 0 .. RUN 6 (STIBA:50-56).
	// Data.STREAM_CODEC (TIBE:429-443); the convenience ctor fills Status.CLEARED and an empty errorMessage (STIBA:29-38).
	W.WriteBool(bHasTest); // optional(ResourceKey.streamCodec) (TIBE:430); sendToServer: id = Optional.ofNullable(Identifier.tryParse(idEdit.getValue())) (TIBES:178,185).
	if (bHasTest) W.WriteUtf(MCInstanceIdToString(TestId)); // ResourceKey.streamCodec = Identifier.STREAM_CODEC = STRING_UTF8 "namespace:path" (ResourceKey.java:25-27; Identifier.java:20,125-127).
	W.WriteVarInt(SX); W.WriteVarInt(SY); W.WriteVarInt(SZ); // Vec3i.STREAM_CODEC = 3 VAR_INT (TIBE:432; Vec3i.java:17-19); the values are parseSize of the edits (TIBES:180).
	W.WriteByte((int8)Rot);       // Rotation.STREAM_CODEC writes getIndex as a byte (TIBE:434; Rotation.java:23); the rotation cycle value (TIBES:184).
	W.WriteBool(bIgnoreEntities); // BOOL (TIBE:436); ignoreEntities = !includeEntitiesButton.getValue() (TIBES:181).
	W.WriteVarInt(0);             // Status enumCodec, CLEARED index 0 (TIBE:438,472; STIBA:37).
	W.WriteBool(false);           // optional(Component) errorMessage, empty (TIBE:440; STIBA:37).
}

bool FMCTestInstanceBlockScreen::ReadStatus(FMCReader& R, FNbtTag& OutStatus, bool& bHasSize, FIntVector& OutSize)
{
	// ClientboundTestInstanceBlockStatus.STREAM_CODEC (CTIBS:14-20).
	if (!FMCNbt_ReadTag(R, OutStatus, true)) return false; // status: ComponentSerialization.STREAM_CODEC reads one named-root NBT tag (CTIBS:15; the same read as MCBossBars.cpp:51).
	bHasSize = R.ReadBool(); // ByteBufCodecs.optional(Vec3i.STREAM_CODEC) (CTIBS:17).
	if (bHasSize) { OutSize.X = R.ReadVarInt(); OutSize.Y = R.ReadVarInt(); OutSize.Z = R.ReadVarInt(); } // Vec3i.STREAM_CODEC = 3 VAR_INT (Vec3i.java:17-19).
	return true;
}