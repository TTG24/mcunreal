// MCMultiLineBox.h — Q131: the book-and-quill page box. Port of c264/net/minecraft/client/gui/components/MultilineTextField.java
// (value, cursor, selectCursor, displayLines) plus the book flavour of MultiLineEditBox.java and AbstractTextAreaWidget.java:
// no decorations, no background, inner padding 4 (ATW:15, :85-91), no text shadow, colours -16777216, line height 9 (BES:77-80).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"

// Member names follow FMCEditBox (Gui/MCEditBox.h) where the meaning is the same.
struct FMCMultiLineBox {
	enum ESeek : uint8 { Absolute, Relative, End }; // MultilineTextField.seekCursor Whence (MTF:145-155)
	struct FLine { int32 Begin = 0, End = 0; };     // MTF.StringView record (:407-409)
	FString Value;                                   // MTF:22
	int32 X = 0, Y = 0, W = 0, H = 0;                // MLEB builder x/y/width/height (BES:81-83)
	int32 Cursor = 0, SelectCursor = 0;              // MTF:23-24
	int32 MaxLength = MAX_int32, LineLimit = MAX_int32; // MTF:26-27 characterLimit/lineLimit, Integer.MAX_VALUE; the book sets 1024 and 126/9 (BES:84-85)
	double ScrollAmount = 0;                         // AbstractScrollArea.scrollAmount (:20, :62-64)
	bool bFocused = false, bSelecting = false;       // MLEB.isFocused (:137), MTF:25 selecting
	double FocusedMs = 0;                            // MLEB.focusedTime (:30), ms; setFocused refreshes it (:264-271)
	int32 TextColor = -2039584, CursorColor = -3092272; bool bShadow = true, bBackground = true; // MLEB.Builder defaults (:285-289); background also stands for showDecorations
	int32 SplitWidth = -1;                           // W - 8 at the last reflow; Draw reruns it when the per-frame geometry changes W
	TArray<FLine> Lines;                             // MTF.displayLines (:21)
	TFunction<int32(const FString&)> Width;          // font.width

	void SetValue(const FString& V, bool bAllowOverflow);                // MTF.setValue (:78-86)
	void InsertText(const FString& Input);                               // MTF.insertText (:92-104)
	void Char(TCHAR C);                                                  // MLEB.charTyped (:108-115)
	void Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard);     // MTF.keyPressed (:188-290); Vk = GLFW keycode as FMCEditBox::Key
	void Click(double MouseX, double MouseY, bool bShift, bool bDouble = false); // MLEB.onClick (:86-93); bDouble -> selectWordAtCursor (MTF:181-186), else seekCursorScreen (:257-261)
	void Drag(double MouseX, double MouseY);                             // MLEB.onDrag (:95-100); Draw calls it while the button that clicked the box is held
	void Draw(FMCGuiList& L, double NowMs);                              // MLEB.extractContents (:129-225) inside ATW.extractWidgetRenderState (:63-80); NowMs = Util.getMillis()
};