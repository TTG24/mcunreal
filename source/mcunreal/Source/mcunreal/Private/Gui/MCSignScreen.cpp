// MCSignScreen.cpp — Q30. Vanilla cites (26.4 sources):
//   AbstractSignEditScreen.java   c264/net/minecraft/client/gui/screens/inventory/  (AS)
//   SignEditScreen.java           same package                                      (SE)
//   HangingSignEditScreen.java    same package                                      (HSES)
//   EditBox.java                  c264/net/minecraft/client/gui/components/         (EB)
//   TextCursorUtils.java          same package                                      (TCU)
//   StringWidget.java, Button.java, AbstractButton.java, AbstractWidget.java
//                                 c264/net/minecraft/client/gui/components/         (SW, BT, AB, AW)
//   ActiveTextCollector.java      c264/net/minecraft/client/gui/                    (ATC)
//   HeaderAndFooterLayout.java, FrameLayout.java, AbstractLayout.java, GridLayout.java
//                                 c264/net/minecraft/client/gui/layouts/            (HFL, FL, AL, GL)
//   Font.java, GuiGraphicsExtractor.java, Screen.java  c264/net/minecraft/client/gui/ (FT, GG, SC)
//   StringSplitter.java           c264/net/minecraft/client/                        (SS)
//   InputWithModifiers.java, CharacterEvent.java  c264/net/minecraft/client/input/   (IWM, CE)
//   AbstractSignRenderer.java     c264/net/minecraft/client/renderer/blockentity/   (ASR)
//   SignBlockEntity.java, HangingSignBlockEntity.java, PlainSignBlock.java, ColorCollection.java,
//   BlockPos.java, SignTextSlot.java, ServerboundSignUpdatePacket.java, ClientboundOpenSignEditorPacket.java,
//   Utf8String.java, ByteBufCodecs.java, FriendlyByteBuf.java, ARGB.java, Mth.java, ChatFormatting.java,
//   StringUtil.java, Util.java    m264/net/minecraft/...                            (see below)
#include "Gui/MCSignScreen.h"
#include "Gui/MCEditBox.h" // FMCBoxInput
#include "Gui/MCWidgets.h"
#include "HAL/PlatformTime.h"
#include "Gui/MCGuiDraw.h"
#include "Net/MCServerPacks.h" // MCPacks_OverlayUp
#include "HAL/PlatformApplicationMisc.h"

int32 FMCSignScreen::MaxTextLineWidth() const
{
    // SignBlockEntity.MAX_TEXT_LINE_WIDTH = 90 (SignBlockEntity.java:43, getMaxTextLineWidth :86-88);
    // HangingSignBlockEntity overrides it to 60 (HangingSignBlockEntity.java:9, 22). Card: real numbers from the block entities.
    return bHanging ? 60 : 90;
}

int32 FMCSignScreen::BoxWidth(const FString& Value, int32 ScreenW) const
{
    // AS.getLineWidth (AS:100-102): Math.clamp(font.width(value), sign.getMaxTextLineWidth(), width); JDK Math.clamp
    // throws IllegalArgumentException when min > max (GuiW < 90/60 never happens at real GUI sizes).
    // this.width is the screen width (AS:101); ScreenW = GuiWidth (Key/Char) or GuiW (Draw).
    int32 W = Measure(Value);
    const int32 Min = MaxTextLineWidth();
    if (W < Min) W = Min;
    return W > ScreenW ? ScreenW : W;
}

void FMCSignScreen::InsertText(const FString& Input)
{
    // EditBox.insertText (EB:143-167); SignLineEditBox.insertText strips formatting codes first (AS:209-212
    // -> ChatFormatting.stripFormatting (CF:47-49)).
    FString Text = FilterText(StripFormatting(Input)); // EB:148 StringUtil.filterText, multiline=false (SU:70-72, 74-86)
    const FString& V = Lines[Line];
    const int32 Start = FMath::Min(Cursor, Selection); // EB:144
    const int32 End = FMath::Max(Cursor, Selection); // EB:145
    int32 MaxInsertionLength = 384 - V.Len() - (Start - End); // EB:146; maxLength 384 (AS:71 setMaxLength)
    if (MaxInsertionLength <= 0) return; // EB:147
    int32 InsertionLength = Text.Len(); // EB:149
    if (MaxInsertionLength < InsertionLength) // EB:150-157: truncate, dropping a lone high surrogate at the cut (EB:151-153)
    {
        if (StringConv::IsHighSurrogate(Text[MaxInsertionLength - 1])) --MaxInsertionLength; // EB:151-152
        Text.LeftInline(MaxInsertionLength); // EB:155 substring(0, maxInsertionLength)
        InsertionLength = MaxInsertionLength; // EB:156
    }
    const FString NewValue = V.Left(Start) + Text + V.Right(V.Len() - End); // EB:159 StringBuilder.replace(start, end, text)
    const int32 NewWidth = Measure(NewValue); // EB:117 canChangeValueTo (EB:112-119); font null guard EB:113-115 never hits
    if (NewWidth <= MaxTextLineWidth() || NewWidth <= Measure(V)) // EB:118; maxWidth = sign.getMaxTextLineWidth() (AS:79)
    {
        Lines[Line] = NewValue; // EB:161; onValueChange (EB:169-175) -> responder setMessage (AS:78, 181-188) persists to the sign: caller's job
        SetCursorPosition(Start + InsertionLength); // EB:162 (EB:271-274)
        Selection = Cursor; // EB:163 setHighlightPos(cursorPos) (EB:631-634); updateTextPosition (EB:174) happens in Draw
    }
}

void FMCSignScreen::DeleteText(int32 Dir, bool bWholeWord)
{
    // EB.deleteText (EB:177-183); wholeWord = event.hasControlDownWithQuirk() (EB:294, 300; IWM:62-64) passed as bCtrl.
    if (bWholeWord) DeleteWords(Dir); // EB:178-179
    else DeleteChars(Dir); // EB:180-182
}

void FMCSignScreen::DeleteWords(int32 Dir)
{
    // EB.deleteWords (EB:185-193)
    if (Lines[Line].IsEmpty()) return; // EB:186
    if (Selection != Cursor) InsertText(""); // EB:187-188: selection present -> insertText("") deletes it
    else DeleteCharsToPos(WordPosition(Dir)); // EB:189-191
}

void FMCSignScreen::DeleteChars(int32 Dir)
{
    // EB.deleteChars (EB:195-197): deleteCharsToPos(getCursorPos(dir)); getCursorPos = Util.offsetByCodepoints (EB:258-260)
    DeleteCharsToPos(OffsetByCodepoints(Lines[Line], Cursor, Dir));
}

void FMCSignScreen::DeleteCharsToPos(int32 Pos)
{
    // EB.deleteCharsToPos (EB:199-214)
    if (Lines[Line].IsEmpty()) return; // EB:200
    if (Selection != Cursor) { InsertText(""); return; } // EB:201-202
    const int32 Start = FMath::Min(Pos, Cursor); // EB:204
    const int32 End = FMath::Max(Pos, Cursor); // EB:205
    if (Start != End) // EB:206
    {
        Lines[Line] = Lines[Line].Left(Start) + Lines[Line].Right(Lines[Line].Len() - End); // EB:207 StringBuilder.delete(start, end)
        SetCursorPosition(Start); // EB:208 (EB:271-274)
        Selection = Cursor; // EB:209 onValueChange -> updateTextPosition (EB:174) in Draw; EB:210 moveCursorTo(start, false) = setCursorPosition + setHighlightPos(cursor)
    }
}

int32 FMCSignScreen::WordPosition(int32 Dir) const
{
    // EB.getWordPosition core (EB:224-252) with stripSpaces=true (EB:220-222) from getCursorPosition() (EB:216-218).
    // abs = Math.abs(dir) (EB:227), reverse = dir < 0 (EB:226); dir is +-1 so the loop (EB:229) runs once.
    const FString& V = Lines[Line];
    int32 Result = Cursor; // EB:225 from
    if (Dir >= 0) // EB:230-239 forward
    {
        const int32 Length = V.Len(); // EB:231
        Result = INDEX_NONE; // EB:232 value.indexOf(32, result): first ' ' at or after Result
        for (int32 I = Cursor; I < Length; ++I) if (V[I] == 32) { Result = I; break; }
        if (Result == INDEX_NONE) Result = Length; // EB:233-234
        else while (Result < Length && V[Result] == 32) ++Result; // EB:236-238 stripSpaces
    }
    else // EB:240-248 backward
    {
        while (Result > 0 && V[Result - 1] == 32) --Result; // EB:241-243 stripSpaces
        while (Result > 0 && V[Result - 1] != 32) --Result; // EB:245-247
    }
    return Result; // EB:251
}

void FMCSignScreen::MoveCursorTo(int32 Pos, bool bExtend)
{
    // EB.moveCursorTo (EB:262-269): setCursorPosition, then setHighlightPos(cursorPos) unless extending
    // (EB:264-266; clamped in range so Selection = Cursor), then updateTextPosition (EB:268) in Draw.
    SetCursorPosition(Pos);
    if (!bExtend) Selection = Cursor;
}

void FMCSignScreen::SetCursorPosition(int32 Pos)
{
    // EB.setCursorPosition (EB:271-274): cursorPos = Math.clamp(pos, 0, value.length()); scrollTo(cursorPos)
    Cursor = FMath::Clamp(Pos, 0, Lines[Line].Len());
    ScrollTo(Cursor, GuiWidth);
}

void FMCSignScreen::ScrollTo(int32 Pos, int32 ScreenW)
{
    // EB.scrollTo (EB:636-654); font null guard EB:637 never hits. innerWidth = getInnerWidth(), no border so = box width (EB:627-629, AS:70).
    const FString& V = Lines[Line];
    int32 DP = FMath::Min(DisplayPos[Line], V.Len()); // EB:638
    const int32 InnerW = BoxWidth(V, ScreenW); // EB:639
    const int32 DL = HeadIndex(V.Mid(DP), InnerW); // EB:640 plainSubstrByWidth substring (head) length (FT:137-139 -> SS:59-67)
    const int32 LastPos = DL + DP; // EB:641
    if (Pos == DP) DP -= TailByWidth(V, InnerW).Len(); // EB:642-644 plainSubstrByWidth(value, innerWidth, true) = tail (FT:133-135 -> SS:69-82)
    if (Pos > LastPos) DP += Pos - LastPos; // EB:646-647
    else if (Pos <= DP) DP = DP - (DP - Pos); // EB:648-650 (DP here is the possibly-adjusted displayPos, as in Java)
    DisplayPos[Line] = FMath::Clamp(DP, 0, V.Len()); // EB:652 Math.clamp(displayPos, 0, value.length())
}

int32 FMCSignScreen::HeadIndex(const FString& S, int32 MaxW) const
{
    // SS.plainIndexAtWidth (SS:59-63) with WidthLimitedCharSink (SS:451-476): float budget starts at maxWidth (SS:452, 455-457),
    // each codepoint subtracts its width (SS:460); budget < 0 stops (SS:461-465), position = start + charCount (SS:462).
    // Deviation: Java measures per codepoint with float widths; here WidthFn measures whole substrings as int32.
    float Budget = (float)MaxW;
    int32 Pos = 0; // SS:453 position defaults to 0, SS:469-471 getPosition
    for (int32 I = 0; I < S.Len();)
    {
        const int32 CC = (I + 1 < S.Len() && StringConv::IsHighSurrogate(S[I]) && StringConv::IsLowSurrogate(S[I + 1])) ? 2 : 1; // Character.charCount (SS:462)
        Budget -= (float)Measure(S.Mid(I, CC)); // SS:460 getWidth(codepoint, style)
        if (Budget < 0.0f) break; // SS:461, 464-465
        Pos = I + CC; // SS:462
        I += CC;
    }
    return Pos;
}

FString FMCSignScreen::TailByWidth(const FString& S, int32 MaxW) const
{
    // SS.plainTailByWidth (SS:69-82): currentWidth starts 0 (SS:70), result starts S.length() (SS:71); iterateBackwards
    // adds each codepoint's width, stops when the running width > maxWidth (SS:73-75), else result = codepoint start (SS:78);
    // returns substring(result) (SS:81). Same per-substring int32 deviation as HeadIndex.
    float CW = 0.0f; // SS:70 MutableFloat
    int32 Result = S.Len(); // SS:71 MutableInt(str.length())
    for (int32 I = S.Len() - 1; I >= 0;)
    {
        const int32 CPStart = (I > 0 && StringConv::IsHighSurrogate(S[I - 1]) && StringConv::IsLowSurrogate(S[I])) ? I - 1 : I; // codepoint start (iterateBackwards position)
        CW += (float)Measure(S.Mid(CPStart, I - CPStart + 1)); // SS:73 addAndGet(getWidth(codepoint, s))
        if (CW > (float)MaxW) break; // SS:74-75 return false stops the iteration
        Result = CPStart; // SS:78 result.setValue(position)
        I = CPStart - 1;
    }
    return S.Right(S.Len() - Result); // SS:81 str.substring(result)
}

FString FMCSignScreen::GetHighlighted() const
{
    // EB.getHighlighted (EB:125-129): substring(min(cursor, highlight), max(cursor, highlight))
    const int32 Start = FMath::Min(Cursor, Selection); // EB:126
    const int32 End = FMath::Max(Cursor, Selection); // EB:127
    return Lines[Line].Mid(Start, End - Start); // EB:128
}

FIntRect FMCSignScreen::LineRect(int32 I, int32 GuiW, int32 GuiH) const
{
    const int32 Spacing = bHanging ? 9 : 10, YOffset = bHanging ? -22 : -26; int32 ContentW = 0; for (const FString& V : Lines) ContentW = FMath::Max(ContentW, BoxWidth(V, GuiW)); // as Draw (4)
    const int32 W = BoxWidth(Lines[I], GuiW), X = (int32)(0.5f * (float)(GuiW - ContentW)) + (int32)(0.5f * (float)(ContentW - W)), Y = GuiH / 2 - 2 * Spacing + YOffset + I * Spacing; return FIntRect(X, Y, X + W, Y + Spacing);
}

void FMCSignScreen::FocusLine(int32 I)
{
    if (I == Line && !bOnDone) return;
    ScrollTo(Lines[Line].Len(), GuiWidth); // the line left behind: moveCursorToEnd(false) (AS:202-205)
    Line = I; bOnDone = false; Cursor = Selection = Lines[Line].Len(); // where its own cursor was put when it lost the focus
}

bool FMCSignScreen::Click(double Mx, double My, int32 GuiH)
{
    for (int32 I = 0; I < 4; ++I)
    {
        const FIntRect R = LineRect(I, GuiWidth, GuiH); if (Mx < R.Min.X || My < R.Min.Y || Mx >= R.Max.X || My >= R.Max.Y) continue;
        FocusLine(I); const int32 Pos = PosAt(Mx, GuiH); // findClickedPositionInText (EB:391-395)
        if (FMCBoxInput::Press(this)) { MoveCursorTo(Pos, false); const int32 From = WordPosition(-1), To = WordPosition(1); MoveCursorTo(From, false); MoveCursorTo(To, true); } // selectWord (EB:397-403)
        else MoveCursorTo(Pos, FMCBoxInput::Shift()); // EB:411
        return true;
    }
    return false;
}

int32 FMCSignScreen::PosAt(double Mx, int32 GuiH) const
{
    const FIntRect R = LineRect(Line, GuiWidth, GuiH); const FString& V = Lines[Line]; const int32 DP = FMath::Min(DisplayPos[Line], V.Len()), Inner = R.Width();
    const int32 TextX = R.Min.X + (Inner - Measure(V.Mid(DP, HeadIndex(V.Mid(DP), Inner)))) / 2; return DP + HeadIndex(V.Mid(DP), FMath::Min(FMath::FloorToInt32(Mx) - TextX, Inner));
}

void FMCSignScreen::SetInitialFocus()
{
    bOnDone = false;
    // init (AS:69-83): each box setValue(messages[i]) (AS:72); then signLines[0].moveCursorToEnd(true) (AS:83);
    // setInitialFocus focuses signLines[0] (AS:104-107). Caller sets Lines/GuiWidth first.
    Line = 0; // AS:105-107 setFocused(signLines[0])
    Lines[0].LeftInline(384); // setValue truncates to maxLength 384 (EB:102-104; AS:71 setMaxLength)
    Cursor = Lines[0].Len(); // setValue -> moveCursorToEnd(false) (EB:106); moveCursorToEnd(true) re-clamps to the same (AS:83, EB:280-282)
    Selection = Cursor; // setValue -> setHighlightPos(cursorPos) (EB:107, EB:631-634); moveCursorToEnd(true) skips it (EB:264-266)
    ScrollTo(Cursor, GuiWidth); // setCursorPosition -> scrollTo (EB:271-274, EB:636-654)
}

void FMCSignScreen::Char(TCHAR C, const TFunction<int32(const FString&)>& Width)
{
    if (MCPacks_OverlayUp()) return; // KeyboardHandler.charTyped: no text while the reload overlay is up
    // EB.charTyped (EB:369-383): canConsumeInput (EB:359-361: active, focused, editable — all true here, AS:105-107, EB:46)
    // and isInEditMode; isAllowedChatCharacter (CE:10-12 -> SU:62-64): C != 167 ('§'), C >= 32, C != 127 (DEL); then insertText (EB:375-377).
    // Java passes the whole codepoint as a string; a surrogate pair arrives here as two Char calls (deviation).
    if (bOnDone) return; // a button takes no text
    WidthFn = Width; // mirror for Key's scrollTo (EB holds this.font, EB:40-63)
    if (C != 167 && C >= 32 && C != 127)
        InsertText(FString::Chr(C)); // EB:376 insertText(event.codepointAsString())
}

void FMCSignScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
    // AS.keyPressed (AS:120-134) runs before the box: isConfirmation (HID inputs 40/88, IWM:22-24; VK_RETURN 13 here)
    // finds the focused box, focuses the next one and parks its cursor at the end (AS:122-131).
    // Tab and the arrows walk the four lines and the Done button (Screen.java:144-162); a line is ready for typing at once (AS:200-201)
    if (Vk == 9 || Vk == 1073741905 || Vk == 1073741906 || (bOnDone && (Vk == 37 || Vk == 39)))
    {
        if (bOnDone && (Vk == 1073741905 || Vk == 37 || Vk == 39)) return; const int32 At = bOnDone ? 4 : Line; const bool bNext = Vk == 9 ? !bShift : Vk == 1073741905;
        const int32 To = bNext ? At + 1 : At - 1; if (Vk != 9 && To < 0) return; // nothing above the first line; a Tab goes round
        if ((To + 5) % 5 == 4) { FocusLine(3); Cursor = Selection = Lines[3].Len(); bOnDone = true; } else FocusLine((To + 5) % 5);
        return;
    }
    if (bOnDone) return; // Enter and Space press it (FMCHud::SignKey)
    if (bCtrl && (Vk == 65 || Vk == 67 || Vk == 86 || Vk == 88) && FMCBoxInput::Alt()) return; // !hasAltDown (IWM:66-79)
    if (Vk == 13)
    {
        ScrollTo(Lines[Line].Len(), GuiWidth); // setFocused un-focuses the current box: moveCursorToEnd(false) + setHighlightPos(cursor) (AS:203-205)
        Line = (Line + 1) % 4; // AS:125-126 nextIndex = (i + 1) % signLines.length, setFocused(next)
        Cursor = Lines[Line].Len(); // AS:127 moveCursorToEnd(false) (EB:280-282 -> EB:262-269, 271-274)
        Selection = Cursor; // EB:264-266 setHighlightPos(cursorPos) (EB:631-634)
        ScrollTo(Cursor, GuiWidth); // setCursorPosition -> scrollTo (EB:271-274)
        return;
    }
    // EB.keyPressed (EB:285-357): guard isActive/isFocused (EB:286-288) true here; the box is always in edit mode
    // (focused widgets are, AS:105-107), so the else-branch isSelection -> setCanChangeValue(true) (EB:351-353) is dead.
    // isEditable is true everywhere (EB:46, never set false on this screen). Windows VK codes for the Java shortcutKey cases (EB:291).
    switch (Vk)
    {
    case 8: DeleteText(-1, bCtrl); return; // case 8 (EB:292-297), VK_BACK; wholeWord = hasControlDownWithQuirk (IWM:62-64)
    case 46: DeleteText(1, bCtrl); return; // case 127 (EB:298-303), VK_DELETE
    case 33: MoveCursorTo(0, bShift); return; // case 1073741898 (EB:304-306), VK_HOME: moveCursorToStart (EB:276-278)
    case 35: MoveCursorTo(Lines[Line].Len(), bShift); return; // case 1073741901 (EB:307-309), VK_END: moveCursorToEnd (EB:280-282)
    case 39: // case 1073741903 (EB:310-317), VK_RIGHT
        if (bCtrl) MoveCursorTo(WordPosition(1), bShift); // EB:311-312
        else MoveCursorTo(OffsetByCodepoints(Lines[Line], Cursor, 1), bShift); // EB:314 moveCursor(1, shift) (EB:254-256, 258-260)
        return;
    case 37: // case 1073741904 (EB:318-325), VK_LEFT
        if (bCtrl) MoveCursorTo(WordPosition(-1), bShift); // EB:319-320
        else MoveCursorTo(OffsetByCodepoints(Lines[Line], Cursor, -1), bShift); // EB:322 moveCursor(-1, shift)
        return;
    default: break;
    }
    // default (EB:326-350): ctrl shortcuts (IWM:66-79).
    // shortcutKeys are Java 'a'=97, 'c'=99, 'v'=118, 'x'=120 (IWM:66-79); Windows VK_A/C/V/X = 65/67/86/88.
    if (Vk == 65 && bCtrl && !bShift) // isSelectAll (IWM:66-67)
    {
        Cursor = Lines[Line].Len(); // EB:328 moveCursorToEnd(false) (EB:280-282, 271-274)
        ScrollTo(Cursor, GuiWidth);
        Selection = 0; // EB:329 setHighlightPos(0) (EB:631-634)
        ScrollTo(Selection, GuiWidth); // scrollTo(0): pos <= displayPos -> displayPos = 0 (EB:648-650)
        return;
    }
    if (Vk == 67 && bCtrl && !bShift) { FPlatformApplicationMisc::ClipboardCopy(*GetHighlighted()); return; } // isCopy 'c' (IWM:70-71; EB:331-333 setClipboard(getHighlighted()))
    if (Vk == 86 && bCtrl && !bShift) { FString Clip; FPlatformApplicationMisc::ClipboardPaste(Clip); InsertText(Clip); return; } // isPaste 'v' (IWM:74-75; EB:334-339 insertText(getClipboard()))
    if (Vk == 88 && bCtrl && !bShift) { FPlatformApplicationMisc::ClipboardCopy(*GetHighlighted()); InsertText(""); return; } // isCut 'x' (IWM:78-79; EB:340-346)
    // EB:347-349: anything else returns false (no state change).
}

int64 FMCSignScreen::PackBlockPos(int32 X, int32 Y, int32 Z)
{
    // BlockPos.asLong (BlockPos.java:103-108): node |= (x & PACKED_X_MASK) << X_OFFSET; node |= y & PACKED_Y_MASK;
    // return node | (z & PACKED_Z_MASK) << Z_OFFSET. Offsets/masks (BlockPos.java:45-52): PACKED_HORIZONTAL_LENGTH =
    // 1 + Mth.log2(smallestEncompassingPowerOfTwo(30000000)) = 1 + 25 = 26 (Mth.java:273-281, 300-306), PACKED_Y_LENGTH = 64 - 2*26 = 12,
    // X/Z masks (1 << 26) - 1 = 0x3FFFFFF, Y mask (1 << 12) - 1 = 0xFFF, Y_OFFSET 0, Z_OFFSET 12, X_OFFSET 38.
    return ((int64)(X & 0x3FFFFFF) << 38) | (int64)(Y & 0xFFF) | ((int64)(Z & 0x3FFFFFF) << 12);
}

void FMCSignScreen::WriteSignUpdate(FMCWriter& W, int32 X, int32 Y, int32 Z, const FString LinesIn[4], bool bFront)
{
    // ServerboundSignUpdatePacket.STREAM_CODEC (ServerboundSignUpdatePacket.java:14-22): BlockPos, lines as
    // stringUtf8(384).apply(fixedSizeList(4)), SignTextSlot. Sent when the screen closes with new messages (AS:155-163, esp. :159).
    // BlockPos writes writeLong(pos.asLong()) (FBB:305-307); fixedSizeList(4) writes 4 elements with no count prefix (BC:527-529);
    // stringUtf8 writes VarInt(UTF-8 byte length) + UTF-8 bytes (Utf8String.java:33-49; MAX_STRING_LENGTH 384 ServerboundSignUpdatePacket.java:13);
    // slot enum id via VarInt (SignTextSlot.java:8-9, 12; BC:639-649 enumCodec -> idMapper).
    W.WriteLong(PackBlockPos(X, Y, Z));
    for (int32 I = 0; I < 4; ++I)
        W.WriteUtf(LinesIn[I], 384); // WriteUtf truncates at 384 chars; insertText caps lines at 384 anyway (EB:146)
    W.WriteVarInt(bFront ? 1 : 0); // FRONT = 1, BACK = 0 (SignTextSlot.java:8-9)
}

void FMCSignScreen::WriteOpenSignEditor(FMCWriter& W, int32 X, int32 Y, int32 Z, bool bFront)
{
    // ClientboundOpenSignEditorPacket.STREAM_CODEC (ClientboundOpenSignEditorPacket.java:11-17): BlockPos + SignTextSlot.
    W.WriteLong(PackBlockPos(X, Y, Z)); // FBB:305-307
    W.WriteVarInt(bFront ? 1 : 0); // SignTextSlot.java:8-9, 12
}

int32 FMCSignScreen::SignTextColor(int32 DyeIndex, bool bGlowing)
{
    // AS ctor (AS:49-50): textColor = (hasGlowingText ? BRIGHT_TEXT_COLORS : DARK_TEXT_COLORS).pick(color).
    // BRIGHT_TEXT_COLORS: 16 ints in dye order white, orange, magenta, lightBlue, yellow, lime, pink, gray, lightGray,
    // cyan, purple, blue, brown, green, red, black (ASR:28-30; ColorCollection.java:15-17 fields, pick switch :92-109).
    // DARK = BRIGHT.map(c -> ARGB.scaleRGB(c, 0.4F)) (ASR:31; ARGB.java:138-148): alpha kept, each channel
    // Math.clamp((int)(channel * scale), 0, 255) — (int) float truncates toward zero. Opaque ARGB ints are negative (card rule 1).
    static const int32 Bright[16] = { -1, -38881, -65281, -6635315, -256, -4194560, -38476, -8355712,
        -2894893, -16711681, -6283024, -16776961, -7650029, -16711936, -65536, -16777216 }; // ASR:28-30
    const int32 C = Bright[DyeIndex & 15]; // DyeColor ordinal 0-15 (ColorCollection.java:15-17)
    if (bGlowing) return C; // AS:49-50 pick
    const int32 A = (C >> 24) & 0xFF; // ARGB.alpha (ARGB.java:54)
    return (A << 24)
        | (FMath::Clamp((int)(((C >> 16) & 0xFF) * 0.4f), 0, 255) << 16) // ARGB.red (ARGB.java:58) + scaleRGB (ARGB.java:142-148)
        | (FMath::Clamp((int)(((C >> 8) & 0xFF) * 0.4f), 0, 255) << 8)
        | FMath::Clamp((int)((C & 0xFF) * 0.4f), 0, 255);
}

FString FMCSignScreen::StripFormatting(const FString& S)
{
    // ChatFormatting.stripFormatting (CF:47-49) replacesAll of pattern (?i)§[0-9A-FK-OR] (CF:32): each '§' (167)
    // followed by 0-9, a-f (case-insensitive), k or o-r drops both characters.
    FString Out;
    for (int32 I = 0; I < S.Len(); ++I)
    {
        if (S[I] == 167 && I + 1 < S.Len())
        {
            const TCHAR N = FChar::ToLower(S[I + 1]);
            if ((N >= TEXT('0') && N <= TEXT('9')) || (N >= TEXT('a') && N <= TEXT('f')) || N == TEXT('k') || (N >= TEXT('o') && N <= TEXT('r')))
            {
                ++I; // skip the format char too
                continue;
            }
        }
        Out.AppendChar(S[I]);
    }
    return Out;
}

FString FMCSignScreen::FilterText(const FString& S)
{
    // StringUtil.filterText, multiline=false (SU:70-72, 74-86): keep chars passing isAllowedChatCharacter (SU:62-64):
    // ch != 167 ('§'), ch >= 32, ch != 127 (DEL). Java iterates UTF-16 units; UE iterates code points — astral chars pass both ways.
    FString Out;
    for (TCHAR C : S)
        if (C != 167 && C >= 32 && C != 127)
            Out.AppendChar(C);
    return Out;
}

int32 FMCSignScreen::OffsetByCodepoints(const FString& S, int32 Pos, int32 Offset)
{
    // Util.offsetByCodepoints (Util.java:864-881): forward moves whole surrogate pairs, backward too.
    if (Offset > 0) // Util.java forward loop
    {
        for (int32 I = 0; Pos < S.Len() && I < Offset; ++I)
        {
            Pos++;
            if (StringConv::IsHighSurrogate(S[Pos - 1]) && Pos < S.Len() && StringConv::IsLowSurrogate(S[Pos])) ++Pos;
        }
    }
    else if (Offset < 0) // Util.java backward loop
    {
        for (int32 I = Offset; Pos > 0 && I < 0; ++I)
        {
            Pos--;
            if (StringConv::IsLowSurrogate(S[Pos]) && Pos > 0 && StringConv::IsHighSurrogate(S[Pos - 1])) --Pos;
        }
    }
    return Pos; // Util.java:880
}

void FMCSignScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, TFunctionRef<FString(const FString& Key)> Translate) const
{
    WidthFn = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // kept after this draw: it must not hold on to L
    // // font.width mirror for Key (FT:125-127 = Mth.ceil of per-codepoint sum)
    // Widget order: header, contents, footer (HFL:90-94 visitChildren).

    // (1) Background gradient. AS.extractBackground (AS:142-148) calls super first (AS:143): Screen.extractBackground
    // (SC:446-459) with isInGameUi true (AS:170-173) -> extractTransparentBackground: fillGradient(0, 0, GuiW, GuiH,
    // -1072689136, -804253680) (SC:502-504) = 0xC0101010 top -> 0xD0101010 bottom, only alpha differs. Java fills per
    // pixel; drawn as 32 lerped strips (MCDeathScreen.cpp:220-236 precedent).
    const int32 Strips = 32;
    for (int32 I = 0; I < Strips; ++I)
    {
        const int32 A = (int32)FMath::Lerp(0xC0, 0xD0, (float)I / (float)(Strips - 1));
        L.Fill(0, GuiH * I / Strips, GuiW, GuiH * (I + 1) / Strips, (A << 24) | 0x101010); // R=G=B=0x10 at both ends
    }

    // (2) Sign texture inside pose().translate(GuiW / 2.0, GuiH / 2.0) (AS:145), restored after (AS:147 popMatrix).
    L.OX = GuiW / 2.0;
    L.OY = GuiH / 2.0;
    if (bHanging)
    {
        // HSES.extractSignBackground (HSES:23-26): scale(4.5, 4.5) (HSES:11, 24), blit(texture, -8, -16, 0, 0, 16, 16, 16, 16) (HSES:25);
        // path "textures/gui/hanging_signs/" + wood + ".png" (HSES:16).
        L.Scale = 4.5;
        L.Texture(TEXT("textures/gui/hanging_signs/") + Wood + TEXT(".png"), -8, -16, 0, 0, 16, 16, 16, 16);
    }
    else
    {
        // SE.extractSignBackground (SE:33-36): scale(3.9, 3.9) (SE:12, 34), blit(texture, -12, -13, 0, 0, 24, displayedHeight, 24, 26) (SE:35);
        // displayedHeight = isWallSign ? 12 : 26 (SE:23-24), isWallSign = attachment WALL (SE:23; PlainSignBlock.java:10-16: WALL ordinal 0);
        // path "textures/gui/signs/" + woodType.name() + ".png" (SE:19). TEXTURE_WIDTH/HEIGHT 24x26 (SE:13-14).
        L.Scale = 3.9;
        L.Texture(TEXT("textures/gui/signs/") + Wood + TEXT(".png"), -12, -13, 0, 0, 24, Frame == 0 ? 12 : 26, 24, 26);
    }
    L.OX = 0;
    L.OY = 0;
    L.Scale = 1; // AS:147 pose().popMatrix()

    // (3) Title StringWidget. headerFrame min (GuiW, 33) at (0, 0) (HFL:107-110); child align(0.5, 0.5) (FL:14):
    // x = (int)(0.5f * (GuiW - titleW)) — (int)Mth.lerp truncates (AL:73-78); y = Math.round(0.5f * (33 - 9)) = 12 (AL:80-85).
    // Title: translatable "sign.edit" (AS:39 default) / "hanging_sign.edit" (HSES:19 ctor). StringWidget width = font.width(message) (SW:14-16),
    // drawn left-aligned at (getX(), getY() + (9 - 9) / 2) (SW:58-77, esp. :63-64, :74-75); colour -1, shadow true (GG:1446-1457 base ARGB.white).
    const FMCRichText Title = MCPlainText(Translate(bHanging ? TEXT("hanging_sign.edit") : TEXT("sign.edit")));
    L.String(Title, (int32)(0.5f * (float)(GuiW - L.WidthOf(Title))), 12, -1);

    // (4) Edit boxes. repositionElements (AS:90-98): each box setWidth(getLineWidth(value)) (AS:92-94, 100-102),
    // layout.arrangeElements (AS:96), then content.setY(GuiH / 2 - contentH / 2 + getSignTextYOffset()) (AS:97) which shifts the boxes (AL:28-34).
    const int32 Spacing = bHanging ? 9 : 10; // getSignTextSpacing: HSES:33-36 (TEXT_SPACING 9, HSES:15) / SE:39-41 (SE:17)
    const int32 YOffset = bHanging ? -22 : -26; // getSignTextYOffset: HSES:29-31 (-22) / SE:28-30 (-26)
    // GridLayout single column, rowSpacing 0 (GL:13): rowYOffsets[i] = i * spacing (GL:62-66); contentH = 3 * spacing + spacing = 4 * spacing (GL:88).
    const int32 ContentH = 4 * Spacing;
    int32 BoxW[4];
    int32 ContentW = 0;
    for (int32 I = 0; I < 4; ++I)
    {
        BoxW[I] = BoxWidth(Lines[I], GuiW); // maxColumnWidths[0] = max child width (GL:38-52)
        ContentW = FMath::Max(ContentW, BoxW[I]);
    }
    const int32 ContentY = GuiH / 2 - ContentH / 2 + YOffset; // AS:97
    // contentsFrame (FrameLayout, min width GuiW) at x = 0 (HFL:115-116, 119); grid child align(0.5, 0.5) (FL:14, 52-69):
    // ContentX = (int)(0.5f * (GuiW - ContentW)) since GuiW >= ContentW (boxes clamped to GuiW, AS:101) (AL:73-78).
    const int32 ContentX = (int32)(0.5f * (float)(GuiW - ContentW));
    // Per-box render state (EB:425-499); no border (AS:70 setBordered(false)) so no sprite (:427-430) and textY = getY() (EB:516).
    auto DrawBox = [&](int32 I, int32 BoxX, int32 BoxW, int32 BoxY)
    {
        const FString& V = Lines[I];
        const bool bFocused = (I == Line) && !bOnDone; // only the focused box is in edit mode (AS:105-107); cursor drawn only then (EB:436)
        const int32 Cur = bFocused ? Cursor : V.Len(); // unfocused boxes park cursor and highlight at the end (AS:203-205)
        const int32 Sel = bFocused ? Selection : V.Len();
        const int32 DP = DisplayPos[I];
        const int32 RelCursor = Cur - DP; // EB:433 cursorPos - displayPos
        const int32 DL = HeadIndex(V.Mid(DP), BoxW); // EB:434 displayed = font.plainSubstrByWidth(value.substring(displayPos), getInnerWidth()) (EB:627-629 no border)
        const FString Displayed = V.Mid(DP, DL);
        const bool bCursorOnScreen = RelCursor >= 0 && RelCursor <= DL; // EB:435
        // EB:436 showCursor = isInEditMode && TextCursorUtils.isCursorVisible(millis - focusedTime) && cursorOnScreen.
        // focusedTime is set on focus (EB:562) and not stored here — blink uses absolute time (deviation).
        // TCU:9, 19-21: visible when (t / 300) % 2 == 0.
        const int32 NowMs = (int32)(FPlatformTime::Seconds() * 1000.0);
        const bool bShowCursor = bFocused && (NowMs / 300) % 2 == 0 && bCursorOnScreen;
        // updateTextPosition (EB:512-518): centered (AS:74 setCentered(true)), no border -> textX = getX() + (width - font.width(displayed)) / 2 (EB:515, Java int division truncates).
        const int32 TextX = BoxX + (BoxW - L.WidthOf(MCPlainText(Displayed))) / 2;
        const int32 TextY = BoxY; // EB:516 textY = getY() when not bordered
        int32 DrawX = TextX; // EB:437
        int32 RelHighlight = FMath::Clamp(Sel - DP, 0, DL); // EB:438 Math.clamp(highlightPos - displayPos, 0, displayed.length())
        if (DL > 0) // EB:439 !displayed.isEmpty()
        {
            const FString Half = bCursorOnScreen ? Displayed.Left(RelCursor) : Displayed; // EB:439-440
            L.String(MCPlainText(Half), DrawX, TextY, TextColor, false); // EB:442 , AS:75
            DrawX += L.WidthOf(MCPlainText(Half)) + 1; // EB:443 font.width(charSequence) + 1
        }
        const bool bInsert = Cur < V.Len() || V.Len() >= 384; // EB:446 cursorPos < value.length() || value.length() >= getMaxLength(); maxLength 384 (AS:71)
        int32 CursorX = DrawX; // EB:447
        if (!bCursorOnScreen) CursorX = RelCursor > 0 ? TextX + BoxW : TextX; // EB:448-449
        else if (bInsert) { --CursorX; --DrawX; } // EB:450-452
        if (DL > 0 && bCursorOnScreen && RelCursor < DL)
            L.String(MCPlainText(Displayed.Mid(RelCursor)), DrawX, TextY, TextColor, false); // EB:455-457 second half of the displayed text
        // EB:459-465: hintText and suggestion are always null here (no setHint/setSuggestion calls, AS:68-80) — nothing drawn.
        if (RelHighlight != RelCursor) // EB:467
        {
            const int32 HighlightX = TextX + L.WidthOf(MCPlainText(Displayed.Left(RelHighlight))); // EB:468 textX + font.width(displayed.substring(0, relHighlightPos))
            // EB:469-475 textHighlight(min(cursorX, getX() + getWidth()), textY - 1, min(highlightX - 1, getX() + getWidth()), textY + 1 + 9, invert):
            // invertHighlightedTextColor defaults true (EB:49, never changed on this screen), so GG:267-273 draws an INVERT pass fill(-1)
            // then the TEXT_HIGHLIGHT fill(-16776961 = 0xFF0000FF); FMCGuiList has no pipelines, so only the visible blue fill is emitted.
            L.Fill(FMath::Min(CursorX, BoxX + BoxW), TextY - 1, FMath::Min(HighlightX - 1, BoxX + BoxW), TextY + 10, -16776961);
        }
        if (bShowCursor) // EB:478-483
        {
            if (bInsert) L.Fill(CursorX, TextY - 1, CursorX + 1, TextY + 10, TextColor); // TCU:11-13 extractInsertCursor fill(x, y - 1, x + 1, y + lineHeight); lineHeight 9 + 1 (EB:479-480)
            else L.String(MCPlainText(TEXT("_")), CursorX, TextY, TextColor, false); // TCU:15-17 extractAppendCursor draws "_"; shadow = textShadow false (AS:75)
        }
    };
    for (int32 I = 0; I < 4; ++I)
    {
        // Box x: grid column offset 0 (GL:56), child alignHorizontallyCenter (AS:66) within maxColumnWidths (GL:69-76):
        // boxX = ContentX + (int)(0.5f * (ContentW - BoxW[I])) (AL:73-78 truncates).
        const int32 BoxX = ContentX + (int32)(0.5f * (float)(ContentW - BoxW[I]));
        // Box y: rowYOffsets[i] = i * (rowHeight + rowSpacing 0) (GL:62-66); round(0.5 * 0) = 0 (AL:80-85).
        DrawBox(I, BoxX, BoxW[I], ContentY + I * Spacing);
    }

    // (5) Done button (footer). AS:84 Button.builder(CommonComponents.GUI_DONE, onClose).build(); default size 150x20 (BT:60-61).
    // footerFrame min (GuiW, 33) (HFL:111-112), arrangeElements at y = 0 (HFL:113) then setY(GuiH - 33) (HFL:114) shifts children (AL:28-34):
    // child align(0.5, 0.5) (FL:14): x = (int)(0.5f * (GuiW - 150)) (AL:73-78), y = Math.round(0.5f * (33 - 20)) = 7 (AL:80-85) -> GuiH - 26.
    const int32 BtnX = (int32)(0.5f * (float)(GuiW - 150));
    const int32 BtnY = GuiH - 33 + 7;
    double HMx = -1, HMy = -1; MCGui_MouseNow(HMx, HMy); const bool bOver = HMx >= BtnX && HMx < BtnX + 150 && HMy >= BtnY && HMy < BtnY + 20;
    if (bOver) MCGui_RequestCursor(EMCCursor::PointingHand); else for (int32 I = 0; I < 4; ++I) if (const FIntRect R = LineRect(I, GuiW, GuiH); HMx >= R.Min.X && HMx < R.Max.X && HMy >= R.Min.Y && HMy < R.Max.Y) MCGui_RequestCursor(EMCCursor::IBeam);
    L.Sprite(bOver || bOnDone ? TEXT("widget/button_highlighted") : TEXT("widget/button"), BtnX, BtnY, 150, 20); // extractDefaultSprite blitSprite(TEXTURED, SPRITES widget/button, getX(), getY(), getWidth(), getHeight(), ...) (AB:18-22, 43-50); colour ARGB white
    // Label "gui.done" (AS:84 GUI_DONE): extractDefaultLabel -> extractScrollingStringOverContents(message, TEXT_MARGIN 2) (AB:17, 39-41; AW:101-107);
    // it fits, so the centred branch runs (ATC:84-85): centerX = (left + right) / 2 = BtnX + 75 (ATC:58-60, left = BtnX + 2, right = BtnX + 148),
    // textX = Math.clamp(centerX, left + w / 2, right - w / 2) (ATC:84), y = (top + bottom - 9) / 2 + 1 = BtnY + 6 (ATC:75).
    // Colour -1, shadow true (GG:1446-1457); CENTER anchor subtracts half the width (GG:1445; MCGuiOps.h:38 Centered).
    const FMCRichText Done = MCPlainText(Translate(TEXT("gui.done")));
    const int32 DoneW = L.WidthOf(Done);
    const int32 CenterX = FMath::Clamp(BtnX + 75, BtnX + 2 + DoneW / 2, BtnX + 148 - DoneW / 2);
    L.Centered(Done, CenterX, BtnY + 6, -1);
}