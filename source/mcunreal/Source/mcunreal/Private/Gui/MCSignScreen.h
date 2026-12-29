// MCSignScreen.h — sign editing GUI.
// Sources (c264/net/minecraft/client/gui/screens/inventory): AbstractSignEditScreen.java (AS),
// SignEditScreen.java (SE), HangingSignEditScreen.java (HSES); gui/components: EditBox.java (EB),
// TextCursorUtils.java (TCU); gui/layouts: HeaderAndFooterLayout.java (HFL), FrameLayout.java (FL),
// AbstractLayout.java (AL), GridLayout.java (GL), LinearLayout.java (LL); components: StringWidget.java (SW),
// Button.java, AbstractButton.java (AB), AbstractWidget.java (AW); gui/: ActiveTextCollector.java (ATC);
// gui/GuiGraphicsExtractor.java (GG), Font.java, StringSplitter.java (SS), ChatFormatting.java (CF),
// StringUtil.java (SU), Util.java, input/InputWithModifiers.java (IWM),
// renderer/blockentity/AbstractSignRenderer.java (ASR); screens/Screen.java (SC).
// m264/net/minecraft: network/protocol/game packets, world/level/block/entity SignTextSlot.java,
// SignBlockEntity.java, HangingSignBlockEntity.java; world/level/block PlainSignBlock.java, ColorCollection.java;
// core/BlockPos.java, network/FriendlyByteBuf.java (FBB), Utf8String.java, codec/ByteBufCodecs.java (BC),
// util/ARGB.java, util/Mth.java. Cites in MCSignScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

struct FMCSignScreen
{
    FString Lines[4]; // messages, AS:31,44-56; edited via SetResponder -> setMessage (AS:78,181-188), maxLength 384 (AS:71)
    int32 Line = 0;   // focused box index; init focuses line 0 (AS:83, 105-107); call SetInitialFocus after setting Lines
    int32 Cursor = 0; // focused box EditBox cursorPos (EB:52); setValue parks it at line end (EB:106)
    int32 Selection = 0; // focused box EditBox highlightPos (EB:53); setValue parks it at cursorPos (EB:107); unfocused boxes park it at end (AS:203-205)
    int32 DisplayPos[4] = { 0, 0, 0, 0 }; // per-box EditBox displayPos (EB:51), persists across focus changes
    bool bHanging = false; // HangingSignEditScreen (HSES) vs SignEditScreen (SE)
    bool bFront = false; // SignTextSlot FRONT=1 / BACK=0 (SignTextSlot.java:8-9)
    FString Wood; // woodType.name() for the texture path (SE:19, HSES:16)
    int32 TextColor = -2039584; // sign text colour (AS:49-50 via SignTextColor); EB default -2039584 (EB:54)
    int32 Frame = 0; // PlainSignBlock.Attachment ordinal: 0 WALL, 1 GROUND (PlainSignBlock.java:14-16); SE:23-24
    bool bOnDone = false; // the Done button has the focus instead of a line (Tab, arrows)
    bool Click(double Mx, double My, int32 GuiH); // mouseClicked on a line: focus, cursor, word on a double click; false: no line there
    FIntRect LineRect(int32 I, int32 GuiW, int32 GuiH) const; // one edit box (AS:66, 90-98)
    int32 PosAt(double Mx, int32 GuiH) const; // findClickedPositionInText (EB:391-395) in the focused line
    void FocusLine(int32 I); // SignLineEditBox.setFocused (AS:198-206): the line left behind puts its cursor at the end
    int32 GuiWidth = 0; // screen width for box widths (AS AS:101

    void Char(TCHAR C, const TFunction<int32(const FString&)>& Width);
    void Key(int32 Vk, bool bShift, bool bCtrl);
    void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, TFunctionRef<FString(const FString& Key)> Translate) const;

    int32 MaxTextLineWidth() const; // HangingSignBlockEntity.java:9,22 (60) / SignBlockEntity.java:43,86-88 (90)
    int32 Measure(const FString& S) const { return WidthFn ? WidthFn(S) : 0; } // font.width mirror (EB holds this.font, EB:40-63); null reads 0 as in MCGuiOps.h:40
    int32 BoxWidth(const FString& Value, int32 ScreenW) const; // AS:92-94,100-102
    void SetInitialFocus(); // init: setValue (EB:101-110) -> signLines[0].moveCursorToEnd(true) (AS:83) -> setFocused(signLines[0]) (AS:105-107)
    void InsertText(const FString& Input); // EB:143-167
    void DeleteText(int32 Dir, bool bWholeWord); // EB:177-183
    void DeleteWords(int32 Dir); // EB:185-193
    void DeleteChars(int32 Dir); // EB:195-197
    void DeleteCharsToPos(int32 Pos); // EB:199-214
    int32 WordPosition(int32 Dir) const; // EB:216-252, from getCursorPosition() (EB:216-218), stripSpaces (EB:220-222)
    void MoveCursorTo(int32 Pos, bool bExtend); // EB:262-269
    void SetCursorPosition(int32 Pos); // EB:271-274
    void ScrollTo(int32 Pos, int32 ScreenW); // EB:636-654
    int32 HeadIndex(const FString& S, int32 MaxW) const; // SS:59-63 plainIndexAtWidth (head, forward)
    FString TailByWidth(const FString& S, int32 MaxW) const; // SS:69-82 plainTailByWidth (reverse)
    FString GetHighlighted() const; // EB:125-129

    static int64 PackBlockPos(int32 X, int32 Y, int32 Z); // BlockPos.asLong (BlockPos.java:103-108)
    static void WriteSignUpdate(FMCWriter& W, int32 X, int32 Y, int32 Z, const FString LinesIn[4], bool bFront); // ServerboundSignUpdatePacket.java:14-22, sent on close (AS:155-163)
    static void WriteOpenSignEditor(FMCWriter& W, int32 X, int32 Y, int32 Z, bool bFront); // ClientboundOpenSignEditorPacket.java:11-17
    static int32 SignTextColor(int32 DyeIndex, bool bGlowing); // (AS:49-50); ASR:28-31, ColorCollection.java:15-17, ARGB.java:138-148
    static FString StripFormatting(const FString& S); // AS:209-212 -> CF:47-49
    static FString FilterText(const FString& S); // SU:70-86
    static int32 OffsetByCodepoints(const FString& S, int32 Pos, int32 Offset); // Util.java:864-881

    mutable TFunction<int32(const FString&)> WidthFn; // font.width callback; Char/Draw mirror it in, Key uses it for scrollTo (EB holds this.font, EB:40-63)
};