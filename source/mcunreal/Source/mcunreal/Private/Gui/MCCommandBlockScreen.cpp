// MCCommandBlockScreen.cpp — Q145: command block / minecart command block edit screen.
// ACE = AbstractCommandBlockEditScreen.java, CES = CommandBlockEditScreen.java, MCB = MinecartCommandBlockEditScreen.java,
// CS = CommandSuggestions.java, all under c264/net/minecraft/client. Geometry is laid out from GuiW/GuiH, which the caller sets.
#include "Gui/MCCommandBlockScreen.h"
#include "Gui/MCCommandParse.h" // Q286: GMC_ParseCommand / FMCParseResult against GMCCommandTree (Net/MCCommandTree.h comes with it)
#include "Gui/MCArgSuggest.h" // Q459: MCSugg_Local — the client-side completion shared with the chat (CommandSuggestions.java:239-246)
#include "Gui/MCFocusNav.h" // Q416: FMCFocusNav — the Tab/arrow focus navigation (Screen.java:144-162)
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGameScreens.h" // GMCGameScreens.CommandBlock: the screen the file-statics below serve
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h" // MCTooltip_Draw: the suggestion tooltip (CommandSuggestions.java:536-541)
#include "Gui/MCHud.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Player/MCOptions.h" // GMCOptions — autoSuggestions gate on the suggestion response (CS:338)

extern bool GMC_SuggestHovered; // MCCommandSuggest.cpp: the SuggestionsList hovered flag (CommandSuggestions.java:513, :528) for the tooltip (:536-541)

namespace {
// CS.getLastWordIndex (:264-277): end of the last whitespace run; empty or no whitespace -> 0
int32 LastWord(const FString& S) { int32 I = S.Len(); while (I > 0 && !FChar::IsWhitespace(S[I - 1])) --I; return I; }

// ---- Q286: the CommandSuggestions state of the command block screen (FMCCommandBlockScreen in MCCommandBlockScreen.h has no room for it) ----
FMCCommandBlockScreen& GMCB_Screen() { return GMCGameScreens.CommandBlock; }
FMCParseResult GCBParse;   // CommandSuggestions.java:232-236 currentParse
bool bGCBParseHas = false; // currentParse != null (:212, :373); commandsOnly = true (ACE:76) so it is set from the first keystroke (:228)
struct FMCGCBUsageState { TArray<FMCRichText> Lines; int32 Width = 0, Pos = 0; }; // commandUsage (:71), recomputeUsageBoxWidth (:362-369), commandUsagePosition (:332)
FMCGCBUsageState GCBUsage;
// CommandSuggestions.java:48-56 styles as ARGB ints: UNPARSED_STYLE red (:49), LITERAL_STYLE gray (:50),
// USAGE_FORMAT gray (:51), ARGUMENT_STYLES aqua/yellow/green/light_purple/gold (:52-56). Same ints as MCHC_* in MCHudChat.cpp.
const int32 GMCB_Red = -43691;    // 0xFFFF5555 ChatFormatting.RED
const int32 GMCB_Gray = -5592406; // 0xFFAAAAAA (:50)
const int32 GMCB_ArgColors[5] = { -11141121, -171, -11141291, -51969, -21760 }; // 0xFF55FFFF, 0xFFFFFF55, 0xFF55FF55, 0xFFFF55FF, 0xFFFFAA00

FString GMCB_LangArgs(const TCHAR* Key, const TArray<FString>& Args) // MCLangArgs mirror, MCCommandParse.cpp:13-23 (static there, unity build)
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

// CommandSuggestions.java:210-236: the stale-parse reset (:210-214) then one parse of the command. The Java
// StringReader reads the WHOLE value, skipping '/' when present (:222-226, skip only moves the cursor) while
// GMC_ParseCommand takes it without, so a slashed value's GCBParse positions are +1 in full-value coordinates.
void GMCB_UpdateParse()
{
	const FString Value = GMCB_Screen().CommandEdit.Value;
	const FString Cmd = Value.StartsWith(TEXT("/")) ? Value.RightChop(1) : Value; // :222-226; commandsOnly = true (ACE:76) -> isCommand always true (:228), so no slash gate
	GMC_ParseCommand(GMCCommandTree, Cmd, GCBParse, Value.StartsWith(TEXT("/")));
	bGCBParseHas = true; // :232-236 parse once when currentParse == null
}

// CommandSuggestions.java:380-416 formatText, the same port as MCHC_FormatText (MCHudChat.cpp): the argument
// ranges cycle ARGUMENT_STYLES (:386-401), everything else is LITERAL_STYLE gray, the unread tail is UNPARSED_STYLE
// red (:404-412). Offset = the formatChat position param (:372-373), displayPos for the first half and the cursor
// for the second (EditBox.java:441, :456). No draft formatter here: ChatScreen.java:65 adds it, ACE does not.
FMCRichText GMCB_FormatText(const FString& Text, int32 Offset)
{
	if (!bGCBParseHas) return FMCRichText(); // :372-374 currentParse == null -> null, the plain forward wins (EditBox.java:509)
	const FString& Value = GMCB_Screen().CommandEdit.Value;
	const int32 Slash = Value.StartsWith(TEXT("/")) ? 1 : 0; // GMC parsed the value without the leading '/' (:222-226)
	FMCRichText Parts; int32 UnformattedStart = 0, NextColor = -1; // :381-383
	auto AddLiteral = [&Parts, &Text, &UnformattedStart](int32 A, int32 B)
	{
		if (B > A) { FMCTextRun R; R.Text = Text.Mid(A, B - A); R.Color = GMCB_Gray; R.bHasColor = true; Parts.Add(R); } // :398, :408, :414 LITERAL_STYLE
		UnformattedStart = B;
	};
	for (const FMCParseNode& N : GCBParse.Nodes) // :384-386 the parse context's arguments
	{
		if (N.Kind != 2) continue; // literals are no ParsedArguments; they stay gray
		if (++NextColor >= 5) NextColor = 0; // :387-389 ++nextColor, wrap at ARGUMENT_STYLES.size()
		const int32 Start = FMath::Max(N.Start + Slash - Offset, 0); // :391-394 Math.max(range.start - offset, 0)
		if (Start >= Text.Len()) break; // :392-394
		const int32 End = FMath::Min(N.End + Slash - Offset, Text.Len()); // :396 Math.min(range.end - offset, text.length())
		if (End > 0) // :397-401
		{
			AddLiteral(UnformattedStart, Start);
			if (End > Start) { FMCTextRun R; R.Text = Text.Mid(Start, End - Start); R.Color = GMCB_ArgColors[NextColor]; R.bHasColor = true; Parts.Add(R); } // :399
			UnformattedStart = End; // :400
		}
	}
	const int32 ReaderCursor = GCBParse.StopPos + Slash; // the StringReader cursor in full-value coordinates (:222-226, :405)
	if (ReaderCursor < Value.Len()) // :404 reader.canRead()
	{
		const int32 Start = FMath::Max(ReaderCursor - Offset, 0); // :405
		if (Start < Text.Len()) // :406
		{
			const int32 End = FMath::Min(Start + (Value.Len() - ReaderCursor), Text.Len()); // :407 start + getRemainingLength, clamped
			AddLiteral(UnformattedStart, Start);
			if (End > Start) { FMCTextRun R; R.Text = Text.Mid(Start, End - Start); R.Color = GMCB_Red; R.bHasColor = true; Parts.Add(R); } // :409 UNPARSED_STYLE red (:49)
			UnformattedStart = End; // :410
		}
	}
	AddLiteral(UnformattedStart, Text.Len()); // :414 the rest stays LITERAL gray
	return Parts;
}

// CommandSuggestions.java:287-341 updateUsageInfo: the gray usage lines and the red error line above the input.
void GMCB_UpdateUsage()
{
	FMCCommandBlockScreen& S = GMCB_Screen();
	GCBUsage.Lines.Reset(); GCBUsage.Width = 0; GCBUsage.Pos = 0;
	const FString Value = S.CommandEdit.Value;
	const int32 Slash = Value.StartsWith(TEXT("/")) ? 1 : 0; // GMC parsed the value without the leading '/' (:222-226)
	bool bTrailing = false;
	if (S.CommandEdit.Cursor == Value.Len()) // :289 cursorPosition == value.length()
	{
		// :290-305 no suggestions and parse exceptions -> their messages; GMC's Error already applies the
		// literalIncorrect -> dispatcherUnknownArgument rule (MCCommandParse.cpp:1181-1197) and the context format (:279-285).
		if (S.Suggest.Items.Num() == 0 && bGCBParseHas && GCBParse.bHasError)
		{
			FMCTextRun R; R.Text = GCBParse.Error; R.Color = GMCB_Red; R.bHasColor = true; GCBUsage.Lines.Add({ R });
		}
		else if (bGCBParseHas && GCBParse.StopPos + Slash < Value.Len()) bTrailing = true; // :306-308 reader.canRead -> trailingCharacters
	}
	if (GCBUsage.Lines.Num() == 0 && bGCBParseHas) // :313-320 commandUsage empty -> fillNodeUsage(suggestionContextAtCursor.parent, USAGE_FORMAT, literals filtered) = GMC's Usage (MCCommandParse.h:74)
	{
		for (const FString& Line : GCBParse.Usage)
		{
			FMCTextRun R; R.Text = Line; R.Color = GMCB_Gray; R.bHasColor = true; GCBUsage.Lines.Add({ R }); // :355 USAGE_FORMAT gray (:51)
		}
		if (GCBParse.Usage.Num() == 0 && bTrailing) // :315-317 Commands.getParseException (Commands.java:409-419): no exceptions here, so an empty context range -> dispatcherUnknownCommand, else dispatcherUnknownArgument
		{
			const FString Msg = GCBParse.Nodes.Num() == 0 ? MCLang(TEXT("command.unknown.command")) : MCLang(TEXT("command.unknown.argument"));
			const int32 Cur = GCBParse.StopPos + Slash;
			const FString Text = GMC_ExceptionText(Msg, Value, Cur); // getExceptionMessage (:279-285)
				FMCTextRun R; R.Text = Text; R.Color = GMCB_Red; R.bHasColor = true; GCBUsage.Lines.Add({ R });
		}
	}
	for (const FMCRichText& Line : GCBUsage.Lines) GCBUsage.Width = FMath::Max(GCBUsage.Width, MCGui_Width(Line)); // :362-369 recomputeUsageBoxWidth
	if (!GCBUsage.Lines.Num()) return; // :332 commandUsagePosition = commandUsage.isEmpty() ? 0 : ...
	const int32 StartPos = LastWord(Value.Left(S.CommandEdit.Cursor)); // :311, :332 suggestionContextAtCursor.startPos: the word the cursor sits in
	auto ScreenX = [&S, &Value](int32 Idx) { return Idx >= Value.Len() ? S.CommandEdit.X : S.CommandEdit.X + S.CommandEdit.Width(Value.Left(Idx)); }; // EditBox.getScreenX (:664-666)
	// :165-167 clamp(getScreenX(startPos), 0, max(getScreenX(0) + innerWidth - maxWidth, 0)); the command box is bordered (ACE:46-54 never sets bordered false) -> innerWidth = width - 8 (EditBox.java:627-629)
	GCBUsage.Pos = FMath::Clamp(ScreenX(StartPos), 0, FMath::Max(ScreenX(0) + S.CommandEdit.W - 8 - GCBUsage.Width, 0));
}

// CommandSuggestions.java:434-443 extractUsage, command block configuration (ACE:76: anchorToBottom = false -> :438 lineY = 72 + 12*y,
// fillColor = Integer.MIN_VALUE).
void GMCB_DrawUsage(FMCGuiList& L)
{
	for (int32 I = 0; I < GCBUsage.Lines.Num(); ++I)
	{
		const int32 LineY = 72 + 12 * I; // :438 anchorToBottom = false (ACE:76)
		L.Fill(GCBUsage.Pos - 1, LineY, GCBUsage.Pos + GCBUsage.Width + 1, LineY + 12, (int32)0x80000000); // :439 fillColor Integer.MIN_VALUE (ACE:76)
		L.String(GCBUsage.Lines[I], GCBUsage.Pos, LineY + 2, -1); // :440 text(line, pos, lineY + 2, -1)
	}
}
}

int64 FMCCommandBlockScreen::PackBlockPos(int32 X, int32 Y, int32 Z)
{
	return ((int64)(X & 0x3FFFFFF) << 38) | (int64)(Y & 0xFFF) | ((int64)(Z & 0x3FFFFFF) << 12); // BlockPos.asLong (BlockPos.java:103-108; same formula as MCSignScreen.cpp:269-276)
}

void FMCCommandBlockScreen::WriteSetBlock(FMCWriter& W, int32 X, int32 Y, int32 Z, const FString& Command, int32 ModeIn, bool bTrack, bool bConditional, bool bAutomatic)
{
	W.WriteLong(PackBlockPos(X, Y, Z));       // ServerboundSetCommandBlockPacket.java:46 writeBlockPos = writeLong(pos.asLong())
	W.WriteUtf(Command);                      // :47 writeUtf(command), default max 32767
	W.WriteVarInt(ModeIn);                    // :48 writeEnum(mode): SEQUENCE=0, AUTO=1, REDSTONE=2 (CommandBlockEntity.java:178-181)
	int32 Flags = 0;                          // :49-62
	if (bTrack) Flags |= 1;                   // FLAG_TRACK_OUTPUT (CommandBlockEntity.java:14)
	if (bConditional) Flags |= 2;             // FLAG_CONDITIONAL (:15)
	if (bAutomatic) Flags |= 4;               // FLAG_AUTOEXEC (:16)
	W.WriteByte((int8)Flags);
}

void FMCCommandBlockScreen::WriteSetMinecart(FMCWriter& W, int32 EidIn, const FString& Command, bool bTrack)
{
	W.WriteVarInt(EidIn);                     // ServerboundSetCommandMinecartPacket.java:33 writeVarInt(entity id)
	W.WriteUtf(Command);                      // :34 writeUtf(command)
	W.WriteBool(bTrack);                      // :35 writeBoolean(trackOutput)
}

void FMCCommandBlockScreen::SetCommandValue(const FString& V)
{
	// EditBox.setValue (EditBox.java:101-110): truncate to maxLength, moveCursorToEnd, highlight = cursor, responder; as FMCChat::SetValue (MCHudChat.cpp:112-115)
	CommandEdit.Value = V.Left(CommandEdit.MaxLength); CommandEdit.DisplayPos = 0; CommandEdit.Cursor = CommandEdit.Highlight = 0;
	FString Clip; CommandEdit.Key(1073741901, false, false, Clip); // End moves the cursor to the end (EditBox.java:307-309)
}

void FMCCommandBlockScreen::UpdatePreviousOutput()
{
	PreviousEdit.Value = bTrackOutput ? LastOutput : TEXT("-"); // ACE:103-105: setValue(isTracking ? getLastOutput().getString() : "-")
}

void FMCCommandBlockScreen::SetFocus(int32 Idx)
{
	// changeFocus (Screen.java:205-208) = clearFocus + applyFocus(true). Widget order: ACE:54,59,60 + CES:41,54,59 (addExtraControls at ACE:69) + ACE:70,73
	FocusIdx = FMath::Clamp(Idx, 0, 7);
	CommandEdit.bFocused = FocusIdx == 0; PreviousEdit.bFocused = FocusIdx == 1;
	OutputBtn.bFocused = FocusIdx == 2; ModeBtn.bFocused = FocusIdx == 3 && !bMinecart;
	CondBtn.bFocused = FocusIdx == 4 && !bMinecart; AutoBtn.bFocused = FocusIdx == 5 && !bMinecart;
	DoneBtn.bFocused = FocusIdx == 6; CancelBtn.bFocused = FocusIdx == 7;
}

void FMCCommandBlockScreen::OpenBlock(const FIntVector& InPos, const FNbtTag& Nbt, int32 InMode, bool bInConditional, bool bInAutoexec)
{
	bOpen = true; bMinecart = false; Pos = InPos; Eid = -1;                       // CES:19-21 holds the CommandBlockEntity
	// Q416: init (ACE:44-80) first; CES:34-37 init ends with enableControls(false), so the buttons open disabled and
	// updateGui (CES:74-87) enables them (CES:86). P gets the entity data before OpenBlock runs, so both phases happen
	// here in the packet-handler order (ClientPacketListener.java:1388-1411 loadWithComponents -> :1407-1408 updateGui).
	bTrackOutput = true;                                                           // BaseCommandBlock.java:29 trackOutput = true by default (ACE:45 isTrackOutput)
	if (const FNbtTag* T = Nbt.Find(TEXT("TrackOutput"))) bTrackOutput = T->B != 0; // BaseCommandBlock.load: default true when the tag is absent
	LastOutput.Empty();
	if (bTrackOutput) if (const FNbtTag* T = Nbt.Find(TEXT("LastOutput"))) LastOutput = MCTextString(MCHud_Text(*T)); // BaseCommandBlock.save: stored only while tracking
	CommandEdit = FMCEditBox(); CommandEdit.MaxLength = 32500;                     // ACE:46,52
	CommandEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	CommandEdit.Formatters.Add([](const FString& T, int32 Offset) { return GMCB_FormatText(T, Offset); }); // the CommandSuggestions formatChat formatter (:372-374); no draft formatter, that one is ChatScreen.java:65
	SetFocus(0);                                                                  // ACE:86-88 setInitialFocus(commandEdit); init runs before updateGui, so the box is focused when setValue lands
	PreviousEdit = FMCEditBox(); PreviousEdit.MaxLength = 32500; PreviousEdit.bEditable = false; PreviousEdit.Value = TEXT("-"); // ACE:55-58
	bControls = false;                                                            // CES:36 init -> enableControls(false): done/output/mode/conditional/autoexec stay off (CES:66-72)
	UpdatePreviousOutput();                                                       // ACE:79 updatePreviousOutput(isTracking) closes init
	Mode = FMath::Clamp(InMode, 0, 2); bConditional = bInConditional; bAutoexec = bInAutoexec; // CES:78-80 updateGui reads them off the entity
	const FNbtTag* Cmd = Nbt.Find(TEXT("Command"));
	SetCommandValue(Cmd ? Cmd->Str : FString());                                  // CES:76 setValue(getCommand())
	Edited();                                                                     // CES:76 setValue fires the responder (ACE:119-121) -> updateCommandInfo
	UpdatePreviousOutput();                                                       // CES:85 updatePreviousOutput(trackOutput) runs again in updateGui
	bControls = true;                                                             // CES:86 updateGui -> enableControls(true)
}

void FMCCommandBlockScreen::OpenMinecart(int32 InEid, const FString& Command, const FString& Out)
{
	bOpen = true; bMinecart = true; Eid = InEid; Pos = FIntVector::ZeroValue;     // MCB:10-12 holds the MinecartCommandBlock
	bTrackOutput = true;                                                           // BaseCommandBlock.java:29 default; MCB never reads a TrackOutput tag
	LastOutput = Out;                                                             // ACE:104 getLastOutput().getString()
	CommandEdit = FMCEditBox(); CommandEdit.MaxLength = 32500;                     // ACE:46,52
	CommandEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	CommandEdit.Formatters.Add([](const FString& T, int32 Offset) { return GMCB_FormatText(T, Offset); }); // the CommandSuggestions formatChat formatter (:372-374); no draft formatter, that one is ChatScreen.java:65
	SetFocus(0);                                                                  // ACE:86-88 setInitialFocus(commandEdit); init runs before the command lands, so the box is focused when setValue runs
	SetCommandValue(Command);                                                     // MCB:27 setValue(getCommand())
	PreviousEdit = FMCEditBox(); PreviousEdit.MaxLength = 32500; PreviousEdit.bEditable = false; PreviousEdit.Value = TEXT("-"); // ACE:55-58
	bControls = true;                                                             // MCB never calls enableControls; widgets stay active by default (AbstractWidget.java:37)
	UpdatePreviousOutput();                                                       // ACE:79
	Edited();                                                                     // MCB:27 setValue fires the responder (ACE:119-121)
}

void FMCCommandBlockScreen::Tick(bool bIsValid)
{
	if (!bIsValid) Close(); // ACE:33-37 tick: !getCommandBlock().isValid() -> onClose (setScreen(null), Screen.java:214-216)
}

void FMCCommandBlockScreen::Layout()
{
	// Geometry from ACE:46,55,63,71,74 and CES:52,57,62; resize relayouts (ACE:96-101), so this runs every Draw/Click/Wheel
	CommandEdit.X = GuiW / 2 - 150; CommandEdit.Y = 50; CommandEdit.W = 300; CommandEdit.H = 20;
	PreviousEdit.X = GuiW / 2 - 150; PreviousEdit.Y = PrevY(); PreviousEdit.W = 276; PreviousEdit.H = 20;
	OutputBtn.X = GuiW / 2 + 130; OutputBtn.Y = PrevY(); OutputBtn.W = 20; OutputBtn.H = 20; // ACE:63 width/2 + 150 - 20
	if (!bMinecart) // CES:41-63 addExtraControls; the minecart screen has none (MCB has no override)
	{
		ModeBtn.X = GuiW / 2 - 154; ModeBtn.Y = 165; ModeBtn.W = 100; ModeBtn.H = 20;   // CES:52 width/2 - 50 - 100 - 4
		CondBtn.X = GuiW / 2 - 50; CondBtn.Y = 165; CondBtn.W = 100; CondBtn.H = 20;    // CES:57
		AutoBtn.X = GuiW / 2 + 54; AutoBtn.Y = 165; AutoBtn.W = 100; AutoBtn.H = 20;    // CES:62 width/2 + 50 + 4
	}
	DoneBtn.X = GuiW / 2 - 154; DoneBtn.Y = GuiH / 4 + 132; DoneBtn.W = 150; DoneBtn.H = 20;   // ACE:71 width/2 - 4 - 150, height/4 + 120 + 12
	CancelBtn.X = GuiW / 2 + 4; CancelBtn.Y = GuiH / 4 + 132; CancelBtn.W = 150; CancelBtn.H = 20; // ACE:74
	// Labels: output is Component.literal("O"/"X") (ACE:61); the rest are translatable (CES:43-48,55,60; gui.done/gui.cancel = CommonComponents.java:10-11)
	OutputBtn.Text = MCPlainText(bTrackOutput ? TEXT("O") : TEXT("X"));
	ModeBtn.Text = MCPlainText(MCLang(Mode == 0 ? TEXT("advMode.mode.sequence") : Mode == 1 ? TEXT("advMode.mode.auto") : TEXT("advMode.mode.redstone")));
	CondBtn.Text = MCPlainText(MCLang(bConditional ? TEXT("advMode.mode.conditional") : TEXT("advMode.mode.unconditional")));
	AutoBtn.Text = MCPlainText(MCLang(bAutoexec ? TEXT("advMode.mode.autoexec.bat") : TEXT("advMode.mode.redstoneTriggered")));
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));
	CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel")));
	// enableControls (CES:66-72) gates done/output/mode/conditional/autoexec; cancelButton is never in the list, so always active
	OutputBtn.bActive = ModeBtn.bActive = CondBtn.bActive = AutoBtn.bActive = DoneBtn.bActive = bControls;
	CancelBtn.bActive = true;
	ModeBtn.bVisible = CondBtn.bVisible = AutoBtn.bVisible = !bMinecart;
}

void FMCCommandBlockScreen::Edited()
{
	// ACE:119-121 onEdited -> updateCommandInfo (CS:208-262); !keepSuggestions clears the ghost and the list (CS:216-219)
	bSuggest = false; CommandEdit.Suggestion.Empty(); Suggest.Items.Reset(); Suggest.Tips.Reset();
	const FString Part = CommandEdit.Value.Left(CommandEdit.Cursor);
	GMCB_UpdateParse(); // CS:232-236 one parse; commandsOnly = true (ACE:76) so isCommand is always true (CS:228)
	// CS:239-246 computeSuggestions when the cursor is past parseStart (:238, onlyShowIfCursorPastError = true -> reader.getCursor(),
	// +1 for the skipped '/'); the client side part is MCSugg_Local (MCArgSuggest.cpp), the same code the chat runs
	bool bAsk = false; // before the place where the parser stopped nothing is computed (:238-239)
	if (CommandEdit.Cursor >= GCBParse.StopPos + (CommandEdit.Value.StartsWith(TEXT("/")) ? 1 : 0)
		&& GCBParse.StopNode >= 0 && GCBParse.StopNode < GMCCommandTree.Nodes.Num())
		bAsk = MCSugg_Local(Part, CommandEdit.Cursor, GCBParse, Suggest);
	GMCB_UpdateUsage(); // CS:241-245 thenAccept -> updateUsageInfo: the gray usage lines / the red error line
	// commandsOnly = true (ACE:76) so isCommand is always true (CS:228); parseStart = reader.getCursor() after the skipped '/' (CS:223-226,238)
	if (CommandEdit.Value.StartsWith(TEXT("/")) && CommandEdit.Cursor < 1) return;
	if (!bAsk) { if (GMCOptions.Get(TEXT("autoSuggestions")) != 0.0) ShowSuggestions(); return; } // CS:338-339: the local list needs no server answer
	if (!Conn || !Conn->IsInPlay()) return;
	TArray<uint8> Body; Suggest.Id = ++AskId; Suggest.Ask(Part, Body); Conn->SendPlayPacket(MC264::PLAY_SB_COMMAND_SUGGESTION, Body);
}

void FMCCommandBlockScreen::Suggestions(FMCReader& R)
{
	FMCCommandSuggest N; N.Read(R, [](const FNbtTag& T) { return MCHud_Text(T); });
	if (N.Id != AskId || !bOpen) return; // a stale answer for another ask, or the screen is gone (as MCHudChat.cpp:156)
	// the packet result -> showSuggestions (CS:148-163), gated by CS:338: allowSuggestions (AbstractCommandBlockEditScreen
	// sets it true) && options.autoSuggestions().get()
	Suggest = MoveTemp(N);
	if (GMCOptions.Get(TEXT("autoSuggestions")) != 0.0) ShowSuggestions();
}

void FMCCommandBlockScreen::ShowSuggestions()
{
	if (Suggest.Items.Num() == 0) return; // CS:149-161: only a non-empty result builds a SuggestionsList
	// sortSuggestions (CS:189-206): entries starting with the typed word, with or without the minecraft: namespace, first
	const FString Part = CommandEdit.Value.Left(CommandEdit.Cursor), Word = Part.RightChop(LastWord(Part)).ToLower();
	TArray<FString> A; TArray<FMCRichText> T;
	for (int32 Pass = 0; Pass < 2; ++Pass) for (int32 i = 0; i < Suggest.Items.Num(); ++i)
	{
		const bool bFirst = Suggest.Items[i].StartsWith(Word, ESearchCase::CaseSensitive) || Suggest.Items[i].StartsWith(TEXT("minecraft:") + Word, ESearchCase::CaseSensitive);
		if (bFirst == (Pass == 0)) { A.Add(Suggest.Items[i]); T.Add(Suggest.Tips.IsValidIndex(i) ? Suggest.Tips[i] : FMCRichText()); }
	}
	Suggest.Items = MoveTemp(A); Suggest.Tips = MoveTemp(T); Suggest.Offset = Suggest.Current = 0; Suggest.bTabCycles = false; bSuggest = true; Ghost(); // CS:160 + the list ctor
}

void FMCCommandBlockScreen::Ghost() // SuggestionsList.select (CS:633-635): input.setSuggestion(calculateSuggestionSuffix(value, apply(...)))
{
	int32 C = 0; const FString V = Suggest.Apply(CommandEdit.Value, C);
	CommandEdit.Suggestion = V.StartsWith(CommandEdit.Value, ESearchCase::CaseSensitive) ? V.RightChop(CommandEdit.Value.Len()) : FString();
}

int32 FMCCommandBlockScreen::SuggestX() const
{
	// CS.getScreenX (:165-167): clamp(input.getScreenX(start), 0, max(getScreenX(0) + getInnerWidth() - maxWidth, 0));
	// getScreenX (EditBox.java:664-666): past the end -> getX(), else getX() + font.width(substring(0, charIndex))
	int32 Widest = 0; for (const FString& S : Suggest.Items) Widest = FMath::Max(Widest, CommandEdit.Width(S));
	const int32 At = Suggest.Start > CommandEdit.Value.Len() ? CommandEdit.X : CommandEdit.X + CommandEdit.Width(CommandEdit.Value.Left(Suggest.Start));
	return FMath::Clamp(At, 0, FMath::Max(CommandEdit.X + CommandEdit.W - 8 - Widest, 0)); // bordered: getInnerWidth = width - 8 (EditBox.java:627-629)
}

void FMCCommandBlockScreen::Done(TArray<uint8>& OutBody)
{
	FMCWriter W;
	if (bMinecart) WriteSetMinecart(W, Eid, CommandEdit.Value, bTrackOutput); // MCB:31-35 populateAndSendPacket
	else WriteSetBlock(W, Pos.X, Pos.Y, Pos.Z, CommandEdit.Value, Mode, bTrackOutput, bConditional, bAutoexec); // CES:96-108 populateAndSendPacket
	OutBody = MoveTemp(W.Data); // the caller sends ServerboundSetCommandBlock/MinecartPacket (no EPlaySb entries yet)
	if (!bTrackOutput) LastOutput.Empty(); // ACE:107-115 onDone: !isTrackOutput -> setLastOutput(null)
	Close();                             // ACE:114 setScreen(null)
}

bool FMCCommandBlockScreen::Key(const FKey& K, bool bShift, bool bCtrl, FString& Clipboard, TArray<uint8>& OutBody)
{
	const bool bTab = K == EKeys::Tab, bUp = K == EKeys::Up, bDown = K == EKeys::Down;
	// ACE:129-131: the suggestions list gets the key first (CommandSuggestions.java:126-138)
	if (bSuggest) // SuggestionsList.keyPressed (CS:579-606)
	{
		if (bUp || bDown) { Suggest.Cycle(bUp ? -1 : 1); Suggest.bTabCycles = false; Ghost(); return true; } // :580-590 cycle, :633-635 select -> ghost
		if (bTab) // :592-598: Tab uses the highlighted entry, then re-arms tab cycling
		{
			if (Suggest.bTabCycles) Suggest.Cycle(bShift ? -1 : 1);
			int32 Cur = 0; const FString V = Suggest.Apply(CommandEdit.Value, Cur); // useSuggestion (:641-651) applies the entry
			SetCommandValue(V); CommandEdit.Cursor = CommandEdit.Highlight = FMath::Clamp(Cur, 0, CommandEdit.Value.Len());
			Suggest.Length = Cur - Suggest.Start; Suggest.bTabCycles = true; CommandEdit.Suggestion.Empty(); // :645-650
			return true;
		}
		if (K == EKeys::Escape) { bSuggest = false; CommandEdit.Suggestion.Empty(); return true; } // :599-602 hide + input.setSuggestion(null)
	}
	// CommandSuggestions.java:132: allowHiding is true here (:81), so with the list hidden Tab is not taken and moves the focus
	if (K == EKeys::Escape) { Close(); return true; } // Screen.java:135-138 shouldCloseOnEsc (:210-212)
	if (FocusIdx <= 1 && (FocusIdx == 0 ? CommandEdit : PreviousEdit).TakeSelection(K == EKeys::Enter || K == EKeys::SpaceBar)) return true;
	if (FocusIdx <= 1 && !(FocusIdx == 0 ? CommandEdit : PreviousEdit).NavMode()) // Screen.java:140 super.keyPressed -> the focused edit box (EditBox.java:285-357)
	{
		FMCEditBox& Box = FocusIdx == 0 ? CommandEdit : PreviousEdit;
		int32 Vk = 0;
		if (K == EKeys::BackSpace) Vk = 8; else if (K == EKeys::Delete) Vk = 127; else if (K == EKeys::Home) Vk = 1073741898; else if (K == EKeys::End) Vk = 1073741901;
		else if (K == EKeys::Right) Vk = 1073741903; else if (K == EKeys::Left) Vk = 1073741904;
		else if (bCtrl) { if (K == EKeys::A) Vk = 97; else if (K == EKeys::C) Vk = 99; else if (K == EKeys::V) Vk = 118; else if (K == EKeys::X) Vk = 120; } // isSelectAll/Copy/Paste/Cut (AbstractButton.java:66-80)
		if (Vk)
		{
			const FString Before = CommandEdit.Value, Had = Clipboard;
			if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clipboard); // :334-339 getClipboard
			Box.Key(Vk, bShift, bCtrl, Clipboard);
			if (Vk != 118 && Clipboard != Had) FPlatformApplicationMisc::ClipboardCopy(*Clipboard); // :331-333, :340-346 setClipboard (as MCHudChat.cpp:217-219)
			if (FocusIdx == 0 && CommandEdit.Value != Before) Edited(); // insert/delete/select-all fire the responder (ACE:119-121)
			return true; // every handled branch of EditBox.keyPressed returns true (:297-350)
		}
	}
	else if (FocusIdx > 1) // focused button: AbstractButton.keyPressed (:61-71), isSelection = Enter/Space/KP_ENTER (InputWithModifiers.java:18-20)
	{
		const bool bSelection = K == EKeys::Enter || K == EKeys::SpaceBar; // numpad Enter is VK_RETURN, which UE maps to EKeys::Enter (no separate EKeys member)
		FMCButton* Btn = nullptr;
		if (FocusIdx == 2) Btn = &OutputBtn; else if (FocusIdx == 3) Btn = &ModeBtn; else if (FocusIdx == 4) Btn = &CondBtn;
		else if (FocusIdx == 5) Btn = &AutoBtn; else if (FocusIdx == 6) Btn = &DoneBtn; else if (FocusIdx == 7) Btn = &CancelBtn;
		if (Btn && bSelection && Btn->bActive) // :62-64 isSelection -> onPress
		{
			if (FocusIdx == 2) { bTrackOutput = !bTrackOutput; UpdatePreviousOutput(); } // ACE:63-67
			else if (FocusIdx == 3) Mode = (Mode + (bShift ? -1 : 1) + 3) % 3;           // ACB:60-66 onPress: shift -> cycleValue(-1)
			else if (FocusIdx == 4) bConditional = !bConditional;
			else if (FocusIdx == 5) bAutoexec = !bAutoexec;
			else if (FocusIdx == 6) { Done(OutBody); return true; }
			else Close();                                                                 // ACE:74 cancelButton -> onClose
			return true;
		}
	}
	// Q416: focus navigation through FMCFocusNav (Screen.java:144-162; ContainerEventHandler.java:148-273): Tab =
	// handleTabNavigation(!shift) (:145-152), arrows = handleArrowNavigation with Dir 0 UP/1 DOWN/2 LEFT/3 RIGHT (:153-161);
	// inactive buttons are left out of the pick (AW:164-170), a focus change returns false (:164).
	if (bTab || bUp || bDown || K == EKeys::Left || K == EKeys::Right)
	{
		Layout(); // the nav rectangles use the same geometry as Draw/Click (ACE:96-101 resize relayouts)
		FMCFocusNav Nav; Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;
		auto AddNav = [&](const int32 NX, const int32 NY, const int32 NW, const int32 NH, const bool bActive, const int32 Payload)
		{
			FMCFocusItem FI; FI.X = NX; FI.Y = NY; FI.W = NW; FI.H = NH; FI.bActive = bActive; FI.Payload = Payload; Nav.Items.Add(FI);
		};
		AddNav(CommandEdit.X, CommandEdit.Y, CommandEdit.W, CommandEdit.H, true, 0);                  // ACE:46 commandEdit
		AddNav(PreviousEdit.X, PreviousEdit.Y, PreviousEdit.W, PreviousEdit.H, true, 1);              // ACE:55 previousEdit
		AddNav(OutputBtn.X, OutputBtn.Y, OutputBtn.W, OutputBtn.H, OutputBtn.bActive, 2);            // ACE:60 outputButton
		if (!bMinecart) // the minecart screen has no mode/conditional/autoexec (MCB has no addExtraControls override)
		{
			AddNav(ModeBtn.X, ModeBtn.Y, ModeBtn.W, ModeBtn.H, ModeBtn.bActive, 3);                  // CES:41 modeButton
			AddNav(CondBtn.X, CondBtn.Y, CondBtn.W, CondBtn.H, CondBtn.bActive, 4);                  // CES:54 conditionalButton
			AddNav(AutoBtn.X, AutoBtn.Y, AutoBtn.W, AutoBtn.H, AutoBtn.bActive, 5);                  // CES:59 autoexecButton
		}
		AddNav(DoneBtn.X, DoneBtn.Y, DoneBtn.W, DoneBtn.H, DoneBtn.bActive, 6);                      // ACE:70 doneButton
		AddNav(CancelBtn.X, CancelBtn.Y, CancelBtn.W, CancelBtn.H, CancelBtn.bActive, 7);            // ACE:73 cancelButton
		for (int32 N = 0; N < Nav.Items.Num(); ++N) if (Nav.Items[N].Payload == FocusIdx) { Nav.Focused = N; break; } // keep the nav focus in step with SetFocus
		if (bTab) Nav.Tab(!bShift);                                                                  // Screen.java:145-152
		else Nav.Arrow(bUp ? 0 : bDown ? 1 : K == EKeys::Left ? 2 : 3);                              // Screen.java:153-161
		if (Nav.Focused >= 0 && Nav.Focused < Nav.Items.Num()) SetFocus(Nav.Items[Nav.Focused].Payload); // changeFocus (Screen.java:159-161)
		OutputBtn.bKeyboard = ModeBtn.bKeyboard = CondBtn.bKeyboard = AutoBtn.bKeyboard = DoneBtn.bKeyboard = CancelBtn.bKeyboard = true; // AW:223-230 keyboard focus highlights
		return false; // Screen.java:164 keyPressed returns false after a focus change
	}
	// ACE:134-136 isConfirmation (InputWithModifiers.java:22-24: RETURN, KP_ENTER) -> onDone
	if (K == EKeys::Enter) { Done(OutBody); return true; } // numpad Enter (KP_ENTER) is VK_RETURN -> EKeys::Enter
	return false;
}

void FMCCommandBlockScreen::Char(TCHAR C)
{
	if (C < 32 || C == 127) return; // same filter as FMCChat::Char (MCHudChat.cpp:190)
	FMCEditBox& Box = FocusIdx == 0 ? CommandEdit : PreviousEdit; // ContainerEventHandler.java:94-96 -> focused.charTyped (EditBox.java:369-383)
	const FString Before = CommandEdit.Value; Box.Char(C); // previousEdit is not editable, so its Char is a no-op (EditBox.java:375)
	if (FocusIdx == 0 && CommandEdit.Value != Before) Edited(); // insertText fires the responder (ACE:119-121)
}

void FMCCommandBlockScreen::Click(bool bShift, int32 MouseX, int32 MouseY, TArray<uint8>& OutBody)
{
	Layout();
	OutputBtn.bKeyboard = ModeBtn.bKeyboard = CondBtn.bKeyboard = AutoBtn.bKeyboard = DoneBtn.bKeyboard = CancelBtn.bKeyboard = false; // AW:223-230 mouse input clears keyboard focus
	if (bSuggest) // ACE:148-149 -> SuggestionsList.mouseClicked (CS:548-566): a click inside the list rect selects that entry
	{
		int32 Cur = -1; const FString V = Suggest.Click(CommandEdit.Value, SuggestX(), MouseX, MouseY, 84, Cur);
		if (V != CommandEdit.Value) // useSuggestion (CS:641-651) applied it; GuiH 84 puts the list at vanilla's y = 72 (CS:159)
		{
			SetCommandValue(V); CommandEdit.Cursor = CommandEdit.Highlight = FMath::Clamp(Cur, 0, CommandEdit.Value.Len());
			CommandEdit.Suggestion.Empty(); // select (:648) -> empty suffix after applying
			return;
		}
	}
	// super.mouseClicked (ContainerEventHandler.java:39-55): first child under the mouse in add order; it takes focus after the click
	if (MouseX >= CommandEdit.X && MouseX < CommandEdit.X + CommandEdit.W && MouseY >= CommandEdit.Y && MouseY < CommandEdit.Y + CommandEdit.H)
	{
		SetFocus(0); CommandEdit.Click(MouseX, bShift); // EditBox.onClick (:406-413) needs bFocused, which SetFocus just set
		return;
	}
	if (MouseX >= PreviousEdit.X && MouseX < PreviousEdit.X + PreviousEdit.W && MouseY >= PreviousEdit.Y && MouseY < PreviousEdit.Y + PreviousEdit.H)
	{
		SetFocus(1); PreviousEdit.Click(MouseX, bShift); return;
	}
	if (OutputBtn.Hit(MouseX, MouseY)) { SetFocus(2); bTrackOutput = !bTrackOutput; UpdatePreviousOutput(); return; } // ACE:63-67
	if (!bMinecart)
	{
		if (ModeBtn.Hit(MouseX, MouseY)) { SetFocus(3); Mode = (Mode + (bShift ? -1 : 1) + 3) % 3; return; } // ACB:60-66 onPress
		if (CondBtn.Hit(MouseX, MouseY)) { SetFocus(4); bConditional = !bConditional; return; }
		if (AutoBtn.Hit(MouseX, MouseY)) { SetFocus(5); bAutoexec = !bAutoexec; return; }
	}
	if (DoneBtn.Hit(MouseX, MouseY)) { SetFocus(6); Done(OutBody); return; }
	if (CancelBtn.Hit(MouseX, MouseY)) { SetFocus(7); Close(); return; }
}

void FMCCommandBlockScreen::Wheel(int32 Dir, int32 MouseX, int32 MouseY)
{
	Layout();
	if (bSuggest) // ACE:143-145 -> CS.mouseScrolled (:140-142, clamps scroll to -1..1) -> SuggestionsList.mouseScrolled (:568-577)
	{
		const int32 X = SuggestX(), Limit = FMath::Min(Suggest.Items.Num(), FMCCommandSuggest::LineLimit);
		const int32 RY = 84 - 12 - 3 - Limit * FMCCommandSuggest::LineHeight; // list top for GuiH 84 (CS:159 y = 72)
		if (MouseX >= X && MouseX <= X + Suggest.RectW && MouseY >= RY && MouseY <= RY + Limit * FMCCommandSuggest::LineHeight)
		{
			Suggest.Scroll(X, MouseX, MouseY, 84, Dir); return;
		}
	}
	// super.mouseScrolled (ContainerEventHandler.java:79-80): first child under the mouse; cycle buttons scroll their value (ACB:82-90)
	const int32 D = !MCOptions_WheelCycles() ? 0 : Dir > 0 ? -1 : Dir < 0 ? 1 : 0;
	if (OutputBtn.Hit(MouseX, MouseY)) { if (D) { bTrackOutput = !bTrackOutput; UpdatePreviousOutput(); } return; } // ACE:63-67
	if (!bMinecart)
	{
		if (ModeBtn.Hit(MouseX, MouseY)) { if (D) Mode = (Mode + D + 3) % 3; return; }
		if (CondBtn.Hit(MouseX, MouseY)) { if (D) bConditional = !bConditional; return; }
		if (AutoBtn.Hit(MouseX, MouseY)) { if (D) bAutoexec = !bAutoexec; return; }
	}
}

void FMCCommandBlockScreen::Draw(FMCGuiList& L, double NowMs, int32 MouseX, int32 MouseY)
{
	Layout();
	L.InGameBackground(GuiW, GuiH); // isInGameUi (ACE:124-126) -> Screen.extractTransparentBackground (:502-504)
	// Screen.extractRenderState (:127-131): renderables in add order; addExtraControls (ACE:69) sits between output and done
	OutputBtn.Draw(L, MouseX, MouseY, NowMs);
	if (!bMinecart) { ModeBtn.Draw(L, MouseX, MouseY, NowMs); CondBtn.Draw(L, MouseX, MouseY, NowMs); AutoBtn.Draw(L, MouseX, MouseY, NowMs); }
	DoneBtn.Draw(L, MouseX, MouseY, NowMs);
	CancelBtn.Draw(L, MouseX, MouseY, NowMs);
	L.Centered(MCPlainText(MCLang(TEXT("advMode.setCommand"))), GuiW / 2.0, 20, -1); // ACE:155 centeredText(label, width/2, 20, -1)
	L.String(MCPlainText(MCLang(TEXT("advMode.command"))), GuiW / 2 - 149, 40, -6250336); // ACE:156 width/2 - 150 + 1
	CommandEdit.Draw(L, NowMs); // ACE:157
	int32 Y = 75; // ACE:158
	if (!PreviousEdit.Value.IsEmpty()) // ACE:159: the output row only shows when the previous output is not "-"
	{
		Y += 5 * 9 + 1 + PrevY() - 135; // ACE:160
		L.String(MCPlainText(MCLang(TEXT("advMode.previousOutput"))), GuiW / 2 - 149, Y + 4, -6250336); // ACE:161
		PreviousEdit.Draw(L, NowMs); // ACE:162
	}
	// CommandSuggestions.java:418-423 extractRenderState: the list replaces the usage lines while it is shown.
	GMC_SuggestHovered = false; // :513 hovered is a local of one extractRenderState call
	if (bSuggest && Suggest.Items.Num() > 0)
	{
		Suggest.Draw(L, SuggestX(), 84, MouseX, MouseY); // ACE:165; GuiH 84 -> RY = 69 - Limit*12, exactly vanilla's listY for the y = 72 anchor (CS:159, :465-466)
		// :536-541 the hovered entry's tooltip at the mouse (:539 setTooltipForNextFrame; an empty Tips entry is Java's null);
		// :543-545 requestCursor(POINTING_HAND) inside rect.contains has no FMCGuiList equivalent (MCWidgets.cpp:45).
		if (GMC_SuggestHovered && Suggest.Tips.IsValidIndex(Suggest.Current) && !Suggest.Tips[Suggest.Current].IsEmpty())
			MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, TArray<FMCRichText>{ Suggest.Tips[Suggest.Current] }, FString(), 0);
	}
	else GMCB_DrawUsage(L); // :421-422 extractUsage (ACE:76 config: lineY = 72 + 12*y, fill Integer.MIN_VALUE)
}