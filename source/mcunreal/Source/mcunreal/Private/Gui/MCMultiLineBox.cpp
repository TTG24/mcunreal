// MCMultiLineBox.cpp — Q131: the book page box. MTF = MultilineTextField.java, MLEB = MultiLineEditBox.java,
// ATW = AbstractTextAreaWidget.java, BES = BookEditScreen.java under <java-source>/c264/net/minecraft/client.
#include "Gui/MCMultiLineBox.h"
#include "Gui/MCEditBox.h" // FMCBoxInput
#include "Gui/MCIme.h"
#include "Net/MCServerPacks.h" // MCPacks_OverlayUp
#include "Gui/MCHud.h"                   // Q455: GMCHud.MouseX/MouseY (MCHud.h:80,125), the per-frame mouse in GUI pixels (MCHudWidget.cpp:103-107)
#include "Gui/MCTooltip.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width (Font.width), as MCHud.cpp:5
#include "Engine/Engine.h"                  // Q455: GEngine->GetFirstLocalPlayerController for the left-button poll (MCHudChat.cpp:24 precedent)
#include "Engine/GameViewportClient.h"      // Q455: ->GetWorld() (MCHudChat.cpp:25 precedent)
#include "GameFramework/PlayerController.h" // Q455: APlayerController::IsInputKeyDown (MCHudChat.cpp:26 precedent)

namespace {


// font.width through the struct's Width callback, as MCEditBox.cpp:21.
int32 MCB_Width(const FMCMultiLineBox& B, const FString& S) { return B.Width ? B.Width(S) : 0; }

// StringUtil.java:62-64 isAllowedChatCharacter.
bool MCB_IsAllowedChar(TCHAR C) { return C != 167 && C >= 32 && C != 127; }

// StringUtil.java:74-86 filterText(input, multiline = true) (MTF:94): allowed chars, plus '\n' via the multiline branch (:80-82).
FString MCB_FilterText(const FString& In)
{
	FString Out;
	for (int32 i = 0; i < In.Len(); ++i) if (MCB_IsAllowedChar(In[i]) || In[i] == '\n') Out.AppendChar(In[i]);
	return Out;
}

// Character.isWhitespace as used by MTF:328-352: space and the ISO controls \t \n \v \f \r (ASCII range of the predicate).
bool MCB_IsWhitespace(TCHAR C) { return C == 32 || (C >= 9 && C <= 13); }

// StringUtil.java:31-37 truncateStringIfNecessary with addDotDotDotIfTruncated = false (MTF:389, :396).
FString MCB_Truncate(const FString& S, int32 Max) { return S.Len() <= Max ? S : S.Left(Max); }

// Surrogate range tests, as MCEditBox.cpp:35-36 (Util.java:868, :875).
bool MCB_IsHigh(TCHAR C) { return C >= 0xD800 && C <= 0xDBFF; }
bool MCB_IsLow(TCHAR C) { return C >= 0xDC00 && C <= 0xDFFF; }

// StringSplitter.java:59-67 plainIndexAtWidth with WidthLimitedCharSink, as MCEditBox.cpp:40-52: subtract each codepoint's
// advance from the width, stop when negative; position += Character.charCount.
int32 MCB_HeadIndex(const FMCMultiLineBox& B, const FString& S, int32 MaxWidth)
{
	float Wid = (float)MaxWidth;
	int32 Pos = 0;
	for (int32 i = 0; i < S.Len();)
	{
		const int32 Count = (MCB_IsHigh(S[i]) && i + 1 < S.Len() && MCB_IsLow(S[i + 1])) ? 2 : 1;
		Wid -= (float)MCB_Width(B, S.Mid(i, Count));
		if (Wid >= 0.0F) { Pos = i + Count; i += Count; }
		else break;
	}
	return Pos;
}

// Font.java:137-139 plainSubstrByWidth(str, width) = plainHeadByWidth; MTF:168, :177 take its .length().
int32 MCB_HeadByWidth(const FMCMultiLineBox& B, const FString& S, int32 MaxWidth) { return MCB_HeadIndex(B, S, MaxWidth); }

// MTF:122-124 getSelected: min/max of selectCursor and cursor.
FMCMultiLineBox::FLine MCB_GetSelected(const FMCMultiLineBox& B) { return { FMath::Min(B.SelectCursor, B.Cursor), FMath::Max(B.SelectCursor, B.Cursor) }; }

// MTF:300-304 getSelectedText.
FString MCB_SelectedText(const FMCMultiLineBox& B) { const FMCMultiLineBox::FLine Sel = MCB_GetSelected(B); return B.Value.Mid(Sel.Begin, Sel.End - Sel.Begin); }

// MTF:130-139 getLineAtCursor: first line whose [begin, end] holds the cursor, else -1.
int32 MCB_GetLineAtCursor(const FMCMultiLineBox& B)
{
	for (int32 i = 0; i < B.Lines.Num(); ++i) if (B.Cursor >= B.Lines[i].Begin && B.Cursor <= B.Lines[i].End) return i;
	return -1;
}

// MTF:141-143 getLineView: clamp(lineIndex, 0, size - 1).
FMCMultiLineBox::FLine MCB_GetLineView(const FMCMultiLineBox& B, int32 Idx)
{
	if (B.Lines.IsEmpty()) return FMCMultiLineBox::FLine(); // nothing reflowed yet
	return B.Lines[FMath::Clamp(Idx, 0, B.Lines.Num() - 1)];
}

// MTF:306-318 getCursorLineView(lineOffset): the cursor's line, offset and clamped; -1 falls back to the last line (:311-314).
FMCMultiLineBox::FLine MCB_CursorLineView(const FMCMultiLineBox& B, int32 Offset)
{
	if (B.Lines.IsEmpty()) return FMCMultiLineBox::FLine(); // Java LOGGER.error + getLast() (:312-314); nothing reflowed yet
	const int32 Idx = MCB_GetLineAtCursor(B);
	if (Idx < 0) return B.Lines.Last(); // :314 displayLines.getLast()
	return MCB_GetLineView(B, Idx + Offset); // :316 Math.clamp(lineIndex + lineOffset, 0, size - 1)
}

// MTF:358-366 getWordEndPosition: end of the run of non-whitespace from From.
int32 MCB_WordEnd(const FMCMultiLineBox& B, int32 From)
{
	int32 End = From; // :359
	while (End < B.Value.Len() && !MCB_IsWhitespace(B.Value[End])) ++End; // :361-363
	return End;
}

// MTF:321-337 getPreviousWord: skip whitespace back, then back to the word start; end = getWordEndPosition.
FMCMultiLineBox::FLine MCB_PreviousWord(const FMCMultiLineBox& B)
{
	if (B.Value.IsEmpty()) return FMCMultiLineBox::FLine(); // :322-324 StringView.EMPTY (:408)
	int32 Start = FMath::Clamp(B.Cursor, 0, B.Value.Len() - 1); // :326 Math.clamp
	while (Start > 0 && MCB_IsWhitespace(B.Value[Start - 1])) --Start; // :328-330
	while (Start > 0 && !MCB_IsWhitespace(B.Value[Start - 1])) --Start; // :332-334
	return { Start, MCB_WordEnd(B, Start) }; // :336
}

// MTF:340-356 getNextWord: forward to the word end, then over the whitespace.
FMCMultiLineBox::FLine MCB_NextWord(const FMCMultiLineBox& B)
{
	if (B.Value.IsEmpty()) return FMCMultiLineBox::FLine(); // :342-344
	int32 Start = FMath::Clamp(B.Cursor, 0, B.Value.Len() - 1); // :345
	while (Start < B.Value.Len() && !MCB_IsWhitespace(B.Value[Start])) ++Start; // :347-349
	while (Start < B.Value.Len() && MCB_IsWhitespace(B.Value[Start])) ++Start; // :351-353
	return { Start, MCB_WordEnd(B, Start) }; // :355
}

// MTF:374-386 reflowDisplayLines with StringSplitter.splitLines' index consumer (StringSplitter.java:161-182) and the
// LineBreakFinder rules (:369-434): maxWidth = Math.max(width, 1) (:370); a newline ends the line there (:387-388); a space is
// remembered (:389-391); over the width the line ends at the last space, else at the character (:399); the width check only
// applies once a non-zero-width char was seen (:395-397). adjustedBreak = break + 1 for a newline or space, else the break
// itself (:176); the emitted line is [start, lineBreak] (:177).
void MCB_Reflow(FMCMultiLineBox& B)
{
	B.Lines.Reset(); // :375
	B.SplitWidth = B.W - 8; // the field is built with width - totalInnerPadding (MLEB:52, ATW:89-91)
	if (B.Value.IsEmpty()) { B.Lines.Add(FMCMultiLineBox::FLine()); return; } // :376-378 StringView.EMPTY (:408)
	const int32 Size = B.Value.Len();
	int32 Start = 0;
	while (Start < Size)
	{
		float Wid = 0.0F;
		int32 LineBreak = -1, Space = -1;
		uint8 Kind = 2; // 0 newline, 1 space, 2 other (:176 tests the codepoint)
		bool bHadNonZero = false;
		int32 i = Start;
		for (; i < Size; )
		{
			const int32 Count = (MCB_IsHigh(B.Value[i]) && i + 1 < Size && MCB_IsLow(B.Value[i + 1])) ? 2 : 1; // Character.charCount
			const TCHAR C = B.Value[i];
			if (C == 10) { LineBreak = i; Kind = 0; break; }        // :387-388
			if (C == 32) Space = i;                                  // :389-391, falls through to the width below (:392-394)
			const float CharW = (float)MCGui_Width(MCPlainText(B.Value.Mid(i, Count))); // :393 widthProvider.getWidth(codepoint)
			Wid += CharW; // :394
			if (!bHadNonZero || !(Wid > (float)FMath::Max(B.SplitWidth, 1))) { bHadNonZero = bHadNonZero || CharW != 0.0F; i += Count; continue; } // :395-397
			if (Space != -1) { LineBreak = Space; Kind = 1; } else { LineBreak = i; Kind = 2; } // :399
			break;
		}
		if (i >= Size && LineBreak == -1) { B.Lines.Add({ Start, Size }); break; } // :168-172 endOfText: output(start, size)
		const int32 Adjusted = (Kind != 0 && Kind != 1) ? LineBreak : LineBreak + 1; // :176
		B.Lines.Add({ Start, LineBreak }); // :177 output(start, includeAll = false -> lineBreak)
		Start = Adjusted; // :178
	}
	if (B.Value[Size - 1] == '\n') B.Lines.Add({ Size, Size }); // :382-384 a trailing newline adds (length, length)
}

// MTF:402-405 overflowsLineLimit: hasLineLimit && splitLines(newValue, width).size() + endsWithNewLine > lineLimit.
// MCGui_Split-free count: the StringSplitter index loop above is exactly the Java consumer, and :382-384's extra line is
// already folded into the reflow rule, so the Java total is the emitted line count plus the trailing-newline one.
bool MCB_OverflowsLineLimit(const FMCMultiLineBox& B, const FString& NewValue)
{
	if (B.LineLimit == MAX_int32) return false; // :403 hasLineLimit (:62-64)
	if (NewValue.IsEmpty()) return false; // splitLines("") emits no line and endsWithNewLine is false (:404, StringSplitter.java:167)
	int32 Num = 0;
	// recount with the same walk as MCB_Reflow, on NewValue at the same width
	const int32 Size = NewValue.Len();
	int32 Start = 0;
	const float MaxW = (float)FMath::Max(B.W - 8, 1); // :404 splitLines MLEB:52
	while (Start < Size)
	{
		float Wid = 0.0F;
		int32 LineBreak = -1, Space = -1;
		uint8 Kind = 2;
		bool bHadNonZero = false;
		int32 i = Start;
		for (; i < Size; )
		{
			const int32 Count = (MCB_IsHigh(NewValue[i]) && i + 1 < Size && MCB_IsLow(NewValue[i + 1])) ? 2 : 1;
			const TCHAR C = NewValue[i];
			if (C == 10) { LineBreak = i; Kind = 0; break; }
			if (C == 32) Space = i;
			const float CharW = (float)MCGui_Width(MCPlainText(NewValue.Mid(i, Count)));
			Wid += CharW;
			if (!bHadNonZero || !(Wid > MaxW)) { bHadNonZero = bHadNonZero || CharW != 0.0F; i += Count; continue; }
			if (Space != -1) { LineBreak = Space; Kind = 1; } else { LineBreak = i; Kind = 2; }
			break;
		}
		++Num;
		if (i >= Size && LineBreak == -1) break; // :168-172
		Start = (Kind != 0 && Kind != 1) ? LineBreak : LineBreak + 1; // :176-178
	}
	if (Size > 0 && (NewValue[Size - 1] == 11 || (Size >= 2 && NewValue[Size - 2] == '\r' && NewValue[Size - 1] == '\n'))) ++Num; // :404 StringUtil.endsWithNewLine (:54-56, LINE_END_PATTERN (?:\r\n|\v)$ — a lone \n does not count)
	return Num > B.LineLimit;
}

// MLEB:242-255 scrollToCursor, the cursorListener (MLEB:53): keep the caret's line inside the visible window.
void MCB_ScrollToCursor(FMCMultiLineBox& B)
{
	double Amount = B.ScrollAmount; // :243
	const FMCMultiLineBox::FLine First = MCB_GetLineView(B, (int32)(Amount / 9.0)); // :244 (int) cast truncates
	if (B.Cursor <= First.Begin) Amount = (double)(MCB_GetLineAtCursor(B) * 9); // :245-246
	else
	{
		const FMCMultiLineBox::FLine Last = MCB_GetLineView(B, (int32)((Amount + (double)B.H) / 9.0) - 1); // :248
		if (B.Cursor > Last.End) Amount = (double)(MCB_GetLineAtCursor(B) * 9 - B.H + 9 + 8); // :249-251 totalInnerPadding = 8 (ATW:89-91)
	}
	// :254 setScrollAmount clamps to [0, maxScrollAmount] (AbstractScrollArea.java:66-68, :83-85); contentHeight = 9 * lineCount + 8 (MLEB:238-240, ATW:109-111)
	const int32 MaxScroll = FMath::Max(0, 9 * B.Lines.Num() + 8 - B.H);
	B.ScrollAmount = FMath::Clamp(Amount, 0.0, (double)MaxScroll);
}

// MTF:145-162 seekCursor(whence, cursor): move, clamp, run the cursor listener (scrollToCursor), then move selectCursor
// unless selecting (:159-161).
void MCB_SeekCursor(FMCMultiLineBox& B, FMCMultiLineBox::ESeek Whence, int32 Pos)
{
	if (Whence == FMCMultiLineBox::ESeek::Absolute) B.Cursor = Pos;            // :147-148
	else if (Whence == FMCMultiLineBox::ESeek::Relative) B.Cursor += Pos;      // :150-151
	else B.Cursor = B.Value.Len() + Pos;                                       // :153-154
	B.Cursor = FMath::Clamp(B.Cursor, 0, B.Value.Len());                       // :157 Math.clamp
	MCB_ScrollToCursor(B);                                                     // :158 cursorListener
	if (!B.bSelecting) B.SelectCursor = B.Cursor;                              // :159-161
}

// MTF:106-112 deleteText(dir): without a selection, selectCursor = clamp(cursor + dir), then insertText("").
void MCB_DeleteText(FMCMultiLineBox& B, int32 Dir)
{
	if (B.SelectCursor == B.Cursor) B.SelectCursor = FMath::Clamp(B.Cursor + Dir, 0, B.Value.Len()); // :107-109
	B.InsertText(FString()); // :111
}

// MTF:164-171 seekCursorLine(lineOffset): keep the caret's left offset in pixels (+2) on the target line.
void MCB_SeekCursorLine(FMCMultiLineBox& B, int32 Offset)
{
	if (Offset == 0) return;
	const FMCMultiLineBox::FLine Cur = MCB_CursorLineView(B, 0);
	const int32 OldLeft = MCB_Width(B, B.Value.Mid(Cur.Begin, B.Cursor - Cur.Begin)) + 2; // :166 font.width(...) + 2
	const FMCMultiLineBox::FLine Line = MCB_CursorLineView(B, Offset); // :167 getCursorLineView(lineOffset)
	const int32 NewCursor = MCB_HeadByWidth(B, B.Value.Mid(Line.Begin, Line.End - Line.Begin), OldLeft); // :168 plainSubstrByWidth(...).length()
	MCB_SeekCursor(B, FMCMultiLineBox::ESeek::Absolute, Line.Begin + NewCursor); // :169
}

// MTF:173-179 seekCursorToPoint(x, y): Mth.floor on both, the line from y / 9, the column from plainSubstrByWidth on x.
void MCB_SeekCursorToPoint(FMCMultiLineBox& B, double X, double Y)
{
	const int32 Left = FMath::FloorToInt(X);    // :174 Mth.floor(x)
	const int32 Top = FMath::FloorToInt(Y / 9.0); // :175 Mth.floor(y / 9.0)
	const FMCMultiLineBox::FLine Line = MCB_GetLineView(B, Top); // :176 Math.clamp(top, 0, size - 1)
	const int32 Col = MCB_HeadByWidth(B, B.Value.Mid(Line.Begin, Line.End - Line.Begin), Left); // :177
	MCB_SeekCursor(B, FMCMultiLineBox::ESeek::Absolute, Line.Begin + Col); // :178
}

// TextCursorUtils.java:19-21 isCursorVisible: Java long division truncates toward zero, as int64 division here.
bool MCB_IsCursorVisible(double TimeInMs) { const int64 T = (int64)TimeInMs; return T / 300 % 2 == 0; }

} // namespace

// MTF:78-86 setValue: truncate to the character limit, then set unless the line limit would overflow (bypassed by
// allowOverflow; the book passes true, BES:155 updatePageContent).
void FMCMultiLineBox::SetValue(const FString& V, bool bAllowOverflow)
{
	FString NewValue = V;
	if (MaxLength != MAX_int32) NewValue = MCB_Truncate(NewValue, MaxLength); // :79 truncateFullText (:388-390), hasCharacterLimit (:58-60)
	if (bAllowOverflow || !MCB_OverflowsLineLimit(*this, NewValue))           // :80
	{
		Value = NewValue; Cursor = Value.Len(); SelectCursor = Cursor;        // :81-83
		MCB_Reflow(*this);                                                    // :84 onValueChange (:368-372): reflow, valueListener (external), cursorListener
		MCB_ScrollToCursor(*this);
	}
}

// MTF:92-104 insertText: replace the selection with the filtered, limit-truncated input unless the line limit overflows.
void FMCMultiLineBox::InsertText(const FString& Input)
{
	if (Input.IsEmpty() && SelectCursor == Cursor) return; // :93 !input.isEmpty() || hasSelection()
	FString Text = MCB_FilterText(Input);                  // :94 StringUtil.filterText(input, true)
	if (MaxLength != MAX_int32) Text = MCB_Truncate(Text, MaxLength - Value.Len()); // :94 truncateInsertionText (:392-400): remaining = characterLimit - value.length()
	const FMCMultiLineBox::FLine Sel = MCB_GetSelected(*this); // :95 getSelected
	const FString NewValue = Value.Left(Sel.Begin) + Text + Value.Mid(Sel.End);     // :96 StringBuilder(value).replace(begin, end, text)
	if (!MCB_OverflowsLineLimit(*this, NewValue))          // :97
	{
		Value = NewValue; Cursor = Sel.Begin + Text.Len(); SelectCursor = Cursor;   // :98-100
		MCB_Reflow(*this);                             // :101 onValueChange (:368-372)
		MCB_ScrollToCursor(*this);
	}
}

// MLEB:108-115 charTyped: visible && focused && isAllowedChatCharacter (StringUtil.java:62-64) -> insertText(codepointAsString).
void FMCMultiLineBox::Char(TCHAR C)
{
	if (MCPacks_OverlayUp()) return; // KeyboardHandler.charTyped: no text while the reload overlay is up
	if (!bFocused || !MCB_IsAllowedChar(C)) return; // :109; isVisible always true here
	FString S; S.AppendChar(C);                     // :110
	InsertText(S);                                  // :110
}

// MTF:188-290 keyPressed. bCtrl = hasControlDownWithQuirk; the letter shortcuts are isSelectAll/isCopy/isPaste/isCut
// (InputWithModifiers.java:66-79: letter + ctrl, no shift, no alt).
void FMCMultiLineBox::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	bSelecting = bShift; // :189 selecting = event.hasShiftDown()
	if (bCtrl && (Vk == 97 || Vk == 99 || Vk == 118 || Vk == 120) && FMCBoxInput::Alt()) return; // AltGr types a character
	if (Vk == 97 && bCtrl && !bShift) { Cursor = Value.Len(); SelectCursor = 0; return; }        // :190-194 isSelectAll
	if (Vk == 99 && bCtrl && !bShift) { Clipboard = MCB_SelectedText(*this); return; }            // :196-199 isCopy
	if (Vk == 118 && bCtrl && !bShift) { InsertText(Clipboard); return; }                         // :201-204 isPaste
	if (Vk == 120 && bCtrl && !bShift) { Clipboard = MCB_SelectedText(*this); InsertText(FString()); return; } // :206-210 isCut
	switch (Vk)
	{
	case 8: // :213-221 backspace: ctrl deletes the word before the cursor, else one character
		if (bCtrl) { const FMCMultiLineBox::FLine Word = MCB_PreviousWord(*this); MCB_DeleteText(*this, Word.Begin - Cursor); } // :214-216
		else MCB_DeleteText(*this, -1); // :218
		return;
	case 13:
	case 1073741912: // :222-225 enter / numpad enter
		InsertText(TEXT("\n"));
		return;
	case 127: // :226-234 delete: ctrl deletes the word after the cursor, else one character
		if (bCtrl) { const FMCMultiLineBox::FLine Word = MCB_NextWord(*this); MCB_DeleteText(*this, Word.Begin - Cursor); } // :227-229
		else MCB_DeleteText(*this, 1); // :231
		return;
	case 1073741898: // :235-242 HOME: ctrl to the very start, else to the line start
		if (bCtrl) MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, 0); // :236-237
		else MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, MCB_CursorLineView(*this, 0).Begin); // :238-239
		return;
	case 1073741899: // :243-245 PAGEUP: to the very start
		MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, 0);
		return;
	case 1073741901: // :246-253 END: ctrl to the very end, else to the line end
		if (bCtrl) MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::End, 0); // :247-248
		else MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, MCB_CursorLineView(*this, 0).End); // :249-250
		return;
	case 1073741902: // :254-256 PAGEDOWN: to the very end
		MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::End, 0);
		return;
	case 1073741903: // :257-265 RIGHT: ctrl jumps a word, else one character
		if (bCtrl) MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, MCB_NextWord(*this).Begin); // :258-260
		else MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Relative, 1); // :261-262
		return;
	case 1073741904: // :266-274 LEFT: ctrl jumps a word back, else one character back
		if (bCtrl) MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, MCB_PreviousWord(*this).Begin); // :267-269
		else MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Relative, -1); // :270-271
		return;
	case 1073741905: // :275-280: without ctrl, one line toward offset 1
		if (!bCtrl) MCB_SeekCursorLine(*this, 1);
		return;
	case 1073741906: // :281-286: without ctrl, one line toward offset -1
		if (!bCtrl) MCB_SeekCursorLine(*this, -1);
		return;
	default:
		return; // :287-288
	}
}

// Q455: the scrolling member (AbstractScrollArea.java:18, set in updateScrolling :70-73 on mouseClicked, cleared in onRelease :58-59).
// MCMultiLineBox.h is not writable and the port has no release hook for this box, so the mirror lives here; Draw pairs it with a live
// left-button poll (MCHudChat.cpp:1029-1035 precedent) to stand in for onRelease.
static bool MCBQ455Scrolling = false;

// MLEB:86-93 onClick: on doubleClick selectWordAtCursor (:87-88, MTF:181-186), else setSelecting(hasShift) (:90) and
// seekCursorScreen (:91, :257-261): mouse minus the box origin minus the inner padding 4, plus the scroll.
void FMCMultiLineBox::Click(double MouseX, double MouseY, bool bShift, bool bDouble)
{
	// Q455: ATW:42-44 mouseClicked runs updateScrolling (AS:70-73) before MLEB.onClick, even on the double-click branch. scrolling =
	// scrollable() (:87-89, content height from the last reflow) && left button (:149-151 isValidClickButton, which the port's Click
	// does not receive; Draw's poll re-checks it) && isOverScrollbar (:75-77, x <= right end inclusive).
	{
		const int32 Q455ContentH = 9 * Lines.Num() + 8; // MLEB:238-240 contentHeight
		const int32 Q455BarX = X + W;                   // AbstractTextAreaWidget.java:104-106 scrollBarX = getRight; width 6 (AS:149)
		MCBQ455Scrolling = Q455ContentH - H > 0 && MouseX >= Q455BarX && MouseX <= Q455BarX + 6 && MouseY >= Y && MouseY < Y + H;
	}
	if (!bShift && FMCBoxInput::Shift()) bShift = true;
	if (FMCBoxInput::Press(this) || bDouble)
	{
		const FMCMultiLineBox::FLine Word = MCB_PreviousWord(*this);              // MTF:182 getPreviousWord
		MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, Word.Begin);      // MTF:183 seekCursor(ABSOLUTE, beginIndex)
		bSelecting = true;                                                         // MTF:184 setSelecting(true)
		MCB_SeekCursor(*this, FMCMultiLineBox::ESeek::Absolute, Word.End);        // MTF:185 seekCursor(ABSOLUTE, endIndex)
		return;
	}
	bSelecting = bShift; // :90
	MCB_SeekCursorToPoint(*this, MouseX - (double)X - 4.0, MouseY - (double)Y - 4.0 + ScrollAmount); // :91, :258-260
}

void FMCMultiLineBox::Drag(double MouseX, double MouseY)
{
	bSelecting = true; MCB_SeekCursorToPoint(*this, MouseX - (double)X - 4.0, MouseY - (double)Y - 4.0 + ScrollAmount); bSelecting = FMCBoxInput::Shift(); // :97-99
}

// MLEB.extractContents (:129-225) inside ATW.extractWidgetRenderState (:63-80): no background (BES:79 showBackground false,
// ATW:65-67), scissor (:69), contents translated by -scrollAmount (:71), no decorations (BES:76, ATW:76-78).
void FMCMultiLineBox::Draw(FMCGuiList& L, double NowMs)
{
	if (W - 8 != SplitWidth) MCB_Reflow(*this); // the geometry is set per frame (MCHud.cpp); Java fixes the width at construction (MLEB:52)
	if (double Dx = 0, Dy = 0; FMCBoxInput::Dragged(this, L, Dx, Dy) && bFocused && !MCBQ455Scrolling) Drag(Dx, Dy);
	if (const int32 Max = 9 * Lines.Num() + 8 - H, Top = (int32)(L.OY + Y * L.Scale); Max > 0 && (!L.bClip || (Top + H > L.CY0 && Top < L.CY1))) // AbstractScrollArea.mouseDragged (:38-55)
		FMCBoxInput::Bar(&Lines, ScrollAmount, (int32)(L.OX + (X + W) * L.Scale), Top, H, Max, FMath::Clamp((int32)((float)(H * H) / (Max + H)), 32, FMath::Max(H - 8, 32)));
	const bool bShowCursor = bFocused && MCB_IsCursorVisible(NowMs - FocusedMs); // :137, TextCursorUtils.java:19-21
	const bool bNeedsCursorPos = bFocused; // :138 capturesInput (:118-120); isVisible always true
	const bool bInsertCursor = Cursor < Value.Len(); // :139
	int32 CursorX = 0, CursorY = 0; // :140-141
	const int32 InnerLeft = X + 4;  // :143 getInnerLeft (ATW:130-132)
	bool bHasDrawnCursor = false;   // :144
	// :131-135 empty && unfocused draws the placeholder; the book's is CommonComponents.EMPTY (BES:83), nothing to draw.
	if (bBackground) L.Sprite(bFocused ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), X, Y, W, H); // ATW:65-67 extractBackground
	L.Clip((double)(X + 1), (double)(Y + 1), (double)(X + W - 1), (double)(Y + H - 1)); // ATW:69 enableScissor
	int32 DrawTop = Y + 4 - (int32)ScrollAmount; // :142 getInnerTop (ATW:134-136), minus the pose translate (:71)
	for (const FMCMultiLineBox::FLine& Line : Lines) // :146 iterateLines
	{
		const bool bWithin = DrawTop + 9 >= Y && DrawTop <= Y + H; // :147 withinContentAreaTopBottom (ATW:122-124) on the scrolled top
		if (!bHasDrawnCursor && (bNeedsCursorPos || bShowCursor) && bInsertCursor && Cursor >= Line.Begin && Cursor <= Line.End) // :148
		{
			const FString Before = Value.Mid(Line.Begin, Cursor - Line.Begin); // :149
			const int32 Right = InnerLeft + MCB_Width(*this, Before);           // :150
			CursorX = Right; CursorY = DrawTop;                                 // :151-152
			if (bWithin) // :153
			{
				const FString After = Value.Mid(Cursor, Line.End - Cursor);     // :154
				L.String(MCPlainText(Before), (double)InnerLeft, (double)DrawTop, TextColor, bShadow).bLogical = true; // :155 graphics.text(font, ..., textColor, textShadow = false)
				L.String(MCPlainText(After), (double)Right, (double)DrawTop, TextColor, bShadow).bLogical = true;      // :156
				if (bShowCursor) L.Fill((double)CursorX, (double)(CursorY - 1), (double)(CursorX + 1), (double)(CursorY + 10), CursorColor); // :158 extractInsertCursor, lineHeight 9 + 1 (TextCursorUtils.java:11-13)
			}
			bHasDrawnCursor = true; // :162
		}
		else
		{
			const FString Sub = Value.Mid(Line.Begin, Line.End - Line.Begin); // :164
			if (bWithin) L.String(MCPlainText(Sub), (double)InnerLeft, (double)DrawTop, TextColor, bShadow).bLogical = true; // :165-167
			if ((bNeedsCursorPos || bShowCursor) && !bInsertCursor) { CursorX = InnerLeft + MCB_Width(*this, Sub); CursorY = DrawTop; } // :169-172
		}
		DrawTop += 9; // :175
	}
	if (bShowCursor && !bInsertCursor && CursorY + 9 >= Y && CursorY <= Y + H) // :178 withinContentAreaTopBottom(cursorY, cursorY + 9)
		L.String(MCPlainText(TEXT("_")), (double)CursorX, (double)CursorY, CursorColor, bShadow); // :179 extractAppendCursor (TextCursorUtils.java:15-17), shadow = textShadow false
	if (bFocused && CursorY + 9 >= Y && CursorY <= Y + H) MCIme_At(L, CursorX, CursorY); // the input method composes at the cursor
	if (SelectCursor != Cursor) // :182 hasSelection (:296-298)
	{
		const FMCMultiLineBox::FLine Sel = MCB_GetSelected(*this); // :183 getSelected
		const int32 SelLeft = X + 4;                               // :184 drawX = getInnerLeft
		int32 SelTop = Y + 4 - (int32)ScrollAmount;                // :185 drawTop = getInnerTop, scrolled
		for (const FMCMultiLineBox::FLine& Line : Lines)           // :187 iterateLines
		{
			if (Sel.Begin > Line.End) { SelTop += 9; continue; }   // :188-190
			if (Line.Begin > Sel.End) break;                       // :191-193
			if (SelTop + 9 >= Y && SelTop <= Y + H)                // :195 withinContentAreaTopBottom
			{
				const int32 BeginW = MCB_Width(*this, Value.Mid(Line.Begin, FMath::Max(Sel.Begin, Line.Begin) - Line.Begin)); // :196 font.width(substring(begin, max(selBegin, lineBegin)))
				const int32 EndW = Sel.End > Line.End ? W - 4 : MCB_Width(*this, Value.Mid(Line.Begin, Sel.End - Line.Begin)); // :198-202 width - innerPadding, else font.width(substring(begin, selEnd))
				const int32 X0 = SelLeft + BeginW, X1 = SelLeft + EndW; // :204 textHighlight(drawX + drawBegin, drawTop, drawX + drawEnd, drawTop + 9, true)
				// GuiGraphicsExtractor.java:267-273: invert -> INVERT-pipeline fill(-1), then TEXT_HIGHLIGHT fill(-16776961); no pipeline here, both plain fills in order (as MCEditBox.cpp:376-379).
				L.Fill((double)X0, (double)SelTop, (double)X1, (double)(SelTop + 9), -1);
				L.Fill((double)X0, (double)SelTop, (double)X1, (double)(SelTop + 9), -16776961);
			}
			SelTop += 9; // :207
		}
	}
	L.Unclip(); // ATW:74 disableScissor
	// Q455: MLEB:212-213 (end of extractContents, so before extractScrollbar at ATW:75) the hovered box asks IBEAM unconditionally. Hovered =
	// mouse as last input (AbstractWidget.java:61-63; GMCursorHidden mirrors InputType.java:5-15) over the full widget rect (:321-323). Draw
	// takes no mouse, so it reads the per-frame global and floors it as MCHud.cpp:1363 does; MouseX -1 (MCHud.h:80) hovers nothing, as Java's -1 does.
	if (!GMCursorHidden)
	{
		const int32 Q455MX = FMath::FloorToInt32(GMCHud.MouseX), Q455MY = FMath::FloorToInt32(GMCHud.MouseY);
		if (Q455MX >= X && Q455MX < X + W && Q455MY >= Y && Q455MY < Y + H) MCGui_RequestCursor(EMCCursor::IBeam);
	}
	const int32 ContentH = 9 * Lines.Num() + 8, MaxScroll = ContentH - H; // MLEB:238-240, ATW.contentHeight; extractScrollbar (AbstractScrollArea.java:115-140)
	if (MaxScroll > 0)
	{
		const int32 ScrollerH = FMath::Clamp((int32)((float)(H * H) / ContentH), 32, FMath::Max(H - 8, 32));
		const int32 ScrollerY = FMath::Max(Y, (int32)(ScrollAmount * (H - ScrollerH) / MaxScroll) + Y);
		L.Sprite(TEXT("widget/scroller_background"), X + W, Y, 6, H);
		L.Sprite(TEXT("widget/scroller"), X + W, ScrollerY, 6, ScrollerH);
		// Q455: AS:127-133 over the strip (isOverScrollbar :75-77, doubles as Java's, x <= right end inclusive) the box asks RESIZE_NS while
		// scrolling, else POINTING_HAND. scrolling (AS:18) is mirrored by MCBQ455Scrolling set in Click; the left-button poll (MCHudChat.cpp:
		// 1029-1035 precedent) stands in for onRelease (:58-59), which has no port hook. The disabled branch (:119-125) never runs: MLEB uses
		// defaultSettings (MLEB:46) whose disabledScrollerSprite is null (:149).
		const int32 Q455BarX = X + W; // AbstractTextAreaWidget.java:104-106
		if (GMCHud.MouseX >= Q455BarX && GMCHud.MouseX <= Q455BarX + 6 && GMCHud.MouseY >= Y && GMCHud.MouseY < Y + H)
		{
			UWorld* Q455GameW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr;
			APlayerController* Q455PC = GEngine ? GEngine->GetFirstLocalPlayerController(Q455GameW) : nullptr;
			const bool bQ455Left = Q455PC && Q455PC->IsInputKeyDown(EKeys::LeftMouseButton);
			MCGui_RequestCursor(MCBQ455Scrolling && bQ455Left ? EMCCursor::ResizeNS : EMCCursor::PointingHand);
		}
	}
	if (bBackground && MaxLength != MAX_int32) // MLEB.extractDecorations :228-235
	{
		const FMCRichText Count = MCPlainText(MCLang(TEXT("gui.multiLineEditBox.character_limit")).Replace(TEXT("%s/%s"), *FString::Printf(TEXT("%d/%d"), Value.Len(), MaxLength)));
		L.String(Count, X + W - L.WidthOf(Count), Y + H + 4, -6250336);
	}
	// :216-223 not drawable ops: the IME preedit overlay and setTextInputArea (input manager); the IBEAM request moved above (MLEB:212-213).
}