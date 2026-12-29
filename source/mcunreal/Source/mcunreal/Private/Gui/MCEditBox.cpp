// MCEditBox.cpp — Q32: single-line text field. Port of c264/net/minecraft/client/gui/components/EditBox.java and TextCursorUtils.java.
#include "Gui/MCEditBox.h"
#include "Gui/MCIme.h"
#include "Net/MCServerPacks.h" // MCPacks_OverlayUp
#include "Gui/MCGuiDraw.h"
#include "Gui/MCFocusNav.h" // GMCArrowNavFrame
#include "Framework/Application/SlateApplication.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

static struct { double X = 0, Y = 0; uint32 Serial = 0; bool bDown = false, bSlate = false; } GMCBoxPress; static struct { const void* Area = nullptr; uint32 Serial = 0; double Y = 0; } GMCBoxBar; // the last left press; the scroll bar it took
static const void* GMCBoxPressed = nullptr, *GMCBoxHeld = nullptr; static double GMCBoxPressMs = 0, GMCBoxHeldX = 0, GMCBoxHeldY = 0; static bool bGMCBoxHeldSeen = false; // compared only, never followed: the box may be gone
bool FMCBoxInput::Alt() { return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsAltDown(); }
bool FMCBoxInput::Shift() { return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown(); }
bool FMCBoxInput::Press(const void* Box)
{
	const double Now = FPlatformTime::Seconds() * 1000.0; const bool bTwice = GMCBoxPressed == Box && Now - GMCBoxPressMs < 250.0;
	GMCBoxPressed = GMCBoxHeld = Box; GMCBoxPressMs = Now; bGMCBoxHeldSeen = GMCBoxPress.bDown; GMCBoxHeldX = GMCBoxPress.X; GMCBoxHeldY = GMCBoxPress.Y; return bTwice;
}
bool FMCBoxInput::Dragged(const void* Box, const FMCGuiList& L, double& X, double& Y)
{
	if (GMCBoxHeld != Box) return false;
	if (!Held()) { GMCBoxHeld = nullptr; return false; }
	double Mx, My; if (!MCGui_MouseNow(Mx, My)) return false;
	const bool bMoved = bGMCBoxHeldSeen && (Mx != GMCBoxHeldX || My != GMCBoxHeldY); bGMCBoxHeldSeen = true; GMCBoxHeldX = Mx; GMCBoxHeldY = My; // mouseDragged comes with a move (MouseHandler.java:303)
	const double Sy = L.ScaleY != 0 ? L.ScaleY : L.Scale; X = L.Scale != 0 ? (Mx - L.OX) / L.Scale : Mx; Y = Sy != 0 ? (My - L.OY) / Sy : My; return bMoved;
}
static bool MCBox_SlateDown() { return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton); }
static double GMCBoxAnyMs = -1000.0; static bool bGMCBoxTwice = false; bool FMCBoxInput::Twice() { return bGMCBoxTwice; }
void FMCBoxInput::Pressed(double X, double Y) { const double Now = FPlatformTime::Seconds() * 1000.0; bGMCBoxTwice = Now - GMCBoxAnyMs < 250.0; GMCBoxAnyMs = Now; GMCBoxPress.X = X; GMCBoxPress.Y = Y; ++GMCBoxPress.Serial; GMCBoxPress.bDown = true; GMCBoxPress.bSlate = MCBox_SlateDown(); }
bool FMCBoxInput::Held()
{
	// A real button is Slate's to know: it hears of every release and forgets the button when the window loses the focus. The controller alone knows the simulated ones of the tests.
	if (!GMCBoxPress.bDown) return false; if (GMCBoxPress.bSlate) return GMCBoxPress.bDown = MCBox_SlateDown();
	const UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return GMCBoxPress.bDown = PC && PC->IsInputKeyDown(EKeys::LeftMouseButton);
}
uint32 FMCBoxInput::PressAt(double& X, double& Y) { X = GMCBoxPress.X; Y = GMCBoxPress.Y; return GMCBoxPress.Serial; }
bool FMCBoxInput::PressedIn(double X0, double Y0, double X1, double Y1) { return Held() && GMCBoxPress.X >= X0 && GMCBoxPress.Y >= Y0 && GMCBoxPress.X < X1 && GMCBoxPress.Y < Y1; }
void FMCBoxInput::Bar(const void* Area, double& Scroll, int32 BarX, int32 Y, int32 H, int32 MaxScroll, int32 ScrollerH, int32 BarW)
{
	if (MaxScroll <= 0 || !Held()) return; double Mx, My; if (!MCGui_MouseNow(Mx, My)) return;
	if (GMCBoxBar.Serial != GMCBoxPress.Serial) { if (GMCBoxPress.X < BarX || GMCBoxPress.X > BarX + BarW || GMCBoxPress.Y < Y || GMCBoxPress.Y >= Y + H) return; GMCBoxBar.Area = Area; GMCBoxBar.Serial = GMCBoxPress.Serial; GMCBoxBar.Y = GMCBoxPress.Y; }
	if (GMCBoxBar.Area != Area || My == GMCBoxBar.Y) return;
	Scroll = My < Y ? 0.0 : My > Y + H ? (double)MaxScroll : FMath::Clamp(Scroll + (My - GMCBoxBar.Y) * MaxScroll / (double)FMath::Max(1, H - ScrollerH), 0.0, (double)MaxScroll); GMCBoxBar.Y = My;
}

namespace {

// EditBox.java:55 textColorUneditable; :464 suggestion colour; :38 hint style DARK_GRAY.
const int32 MCEditBox_TextColorUneditable = -9408400;
const int32 MCEditBox_SuggestionColor = -8355712;
const int32 MCEditBox_HintColor = (int32)0xFF555555; // DARK_GRAY rgb 5592405 (m264 TextColor.java:28) with opaque alpha

// EditBox.java:627-629 getInnerWidth.
int32 MCEditBox_InnerWidth(const FMCEditBox& B) { return B.bBordered ? B.W - 8 : B.W; }

// EditBox.java:512-518 updateTextPosition; centered stays false (:47, :610-612) so textX = x + (bordered ? 4 : 0) (:515);
// textY int division truncates (:516). Java caches these; derived on the fly since Value/DisplayPos change.
int32 MCEditBox_TextX(const FMCEditBox& B) { return B.X + (B.bBordered ? 4 : 0); }
int32 MCEditBox_TextY(const FMCEditBox& B) { return B.bBordered ? B.Y + (B.H - 8) / 2 : B.Y; }

// font.width through the struct's Width callback (:117 canChangeValueTo usage pattern).
int32 MCEditBox_Width(const FMCEditBox& B, const FString& S) { return B.Width ? B.Width(S) : MCGui_Width(MCPlainText(S)); }

// StringUtil.java:62-64 isAllowedChatCharacter.
bool MCEditBox_IsAllowedChar(TCHAR C) { return C != 167 && C >= 32 && C != 127; }

// StringUtil.java:74-86 filterText(input) with multiline = false (:70-72): drop disallowed chars, keep the rest.
FString MCEditBox_FilterText(const FString& In)
{
	FString Out;
	for (int32 i = 0; i < In.Len(); ++i) if (MCEditBox_IsAllowedChar(In[i])) Out.AppendChar(In[i]);
	return Out;
}

// Surrogate range tests, as Character.isHighSurrogate/isLowSurrogate (Util.java:868, :875; EditBox.java:151).
bool MCEditBox_IsHigh(TCHAR C) { return C >= 0xD800 && C <= 0xDBFF; }
bool MCEditBox_IsLow(TCHAR C) { return C >= 0xDC00 && C <= 0xDFFF; }

// StringSplitter.java:59-67 plainIndexAtWidth/plainHeadByWidth with WidthLimitedCharSink (:451-476): subtract each
// codepoint's advance (StringSplitter.java:460) from maxWidth, stop when negative; position += Character.charCount (:462).
int32 MCEditBox_HeadIndex(const FMCEditBox& B, const FString& S, int32 MaxWidth)
{
	float W = (float)MaxWidth;
	int32 Pos = 0;
	for (int32 i = 0; i < S.Len();)
	{
		const int32 Count = (MCEditBox_IsHigh(S[i]) && i + 1 < S.Len() && MCEditBox_IsLow(S[i + 1])) ? 2 : 1;
		W -= (float)MCEditBox_Width(B, S.Mid(i, Count));
		if (W >= 0.0F) { Pos = i + Count; i += Count; }
		else break;
	}
	return Pos;
}

// Font.java:137-139 plainSubstrByWidth(str, width) = plainHeadByWidth.
FString MCEditBox_HeadByWidth(const FMCEditBox& B, const FString& S, int32 MaxWidth) { return S.Left(MCEditBox_HeadIndex(B, S, MaxWidth)); }

// StringSplitter.java:69-82 plainTailByWidth (Font.java:133-135, reverse = true): walk codepoints from the end adding
// their advance (:73), stop when over maxWidth (:74-76), result = position of the last codepoint that fit (:78).
FString MCEditBox_TailByWidth(const FMCEditBox& B, const FString& S, int32 MaxWidth)
{
	float Cur = 0.0F;
	int32 Result = S.Len();
	for (int32 i = S.Len(); i > 0;)
	{
		int32 Start = i - 1;
		if (Start > 0 && MCEditBox_IsLow(S[Start]) && MCEditBox_IsHigh(S[Start - 1])) --Start;
		Cur += (float)MCEditBox_Width(B, S.Mid(Start, i - Start));
		if (Cur > (float)MaxWidth) break;
		Result = Start;
		i = Start;
	}
	return S.Mid(Result);
}

// EditBox.java:636-654 scrollTo: keep the caret-visible window around Pos.
void MCEditBox_ScrollTo(FMCEditBox& B, int32 Pos)
{
	B.DisplayPos = FMath::Min(B.DisplayPos, B.Value.Len()); // :638
	const int32 InnerWidth = MCEditBox_InnerWidth(B);       // :639
	const FString Displayed = MCEditBox_HeadByWidth(B, B.Value.Mid(B.DisplayPos), InnerWidth); // :640 substring(displayPos)
	const int32 LastPos = Displayed.Len() + B.DisplayPos;   // :641
	if (Pos == B.DisplayPos) B.DisplayPos -= MCEditBox_TailByWidth(B, B.Value, InnerWidth).Len(); // :642-644 plainSubstrByWidth(value, innerWidth, true)
	if (Pos > LastPos) B.DisplayPos += Pos - LastPos;       // :646-647
	else if (Pos <= B.DisplayPos) B.DisplayPos = B.DisplayPos - (B.DisplayPos - Pos); // :648-650
	B.DisplayPos = FMath::Clamp(B.DisplayPos, 0, B.Value.Len()); // :652
}

// EditBox.java:271-274 setCursorPosition: clamp then scrollTo.
void MCEditBox_SetCursorPosition(FMCEditBox& B, int32 Pos)
{
	B.Cursor = FMath::Clamp(Pos, 0, B.Value.Len()); // :272 Math.clamp
	MCEditBox_ScrollTo(B, B.Cursor);                // :273
}

// EditBox.java:631-634 setHighlightPos: clamp then scrollTo.
void MCEditBox_SetHighlightPos(FMCEditBox& B, int32 Pos)
{
	B.Highlight = FMath::Clamp(Pos, 0, B.Value.Len()); // :632
	MCEditBox_ScrollTo(B, B.Highlight);                // :633
}

// EditBox.java:262-269 moveCursorTo(dir, extendSelection).
void MCEditBox_MoveCursorTo(FMCEditBox& B, int32 Pos, bool bExtendSelection)
{
	MCEditBox_SetCursorPosition(B, Pos); // :263
	if (!bExtendSelection) MCEditBox_SetHighlightPos(B, B.Cursor); // :264-266
	// :268 updateTextPosition — textX/textY derived on the fly (MCEditBox_TextX/TextY)
}

// EditBox.java:258-260 getCursorPos(dir) = Util.offsetByCodepoints(value, cursorPos, dir); Util.java:864-882,
// surrogate pairs step together (:868, :875-876).
int32 MCEditBox_GetCursorPos(const FMCEditBox& B, int32 Dir)
{
	const int32 Length = B.Value.Len();
	int32 Pos = B.Cursor;
	if (Dir >= 0)
	{
		for (int32 i = 0; Pos < Length && i < Dir; ++i)
		{
			const bool bHigh = MCEditBox_IsHigh(B.Value[Pos++]); // :868 charAt(pos++)
			if (bHigh && Pos < Length && MCEditBox_IsLow(B.Value[Pos])) ++Pos; // :868-869
		}
	}
	else
	{
		for (int32 i = Dir; Pos > 0 && i < 0; ++i)
		{
			--Pos; // :874
			if (MCEditBox_IsLow(B.Value[Pos]) && Pos > 0 && MCEditBox_IsHigh(B.Value[Pos - 1])) --Pos; // :875-876
		}
	}
	return Pos;
}

// EditBox.java:254-256 moveCursor(dir, hasShiftDown).
void MCEditBox_MoveCursor(FMCEditBox& B, int32 Dir, bool bShift) { MCEditBox_MoveCursorTo(B, MCEditBox_GetCursorPos(B, Dir), bShift); }

// EditBox.java:276-282 moveCursorToStart / moveCursorToEnd.
void MCEditBox_MoveCursorToStart(FMCEditBox& B, bool bShift) { MCEditBox_MoveCursorTo(B, 0, bShift); }
void MCEditBox_MoveCursorToEnd(FMCEditBox& B, bool bShift) { MCEditBox_MoveCursorTo(B, B.Value.Len(), bShift); }

// EditBox.java:224-252 getWordPosition(dir, from, stripSpaces = true — :220-222); space = 32 (:232, :236, :241, :245).
int32 MCEditBox_GetWordPosition(const FMCEditBox& B, int32 Dir, int32 From)
{
	int32 Result = From; // :225
	const bool bReverse = Dir < 0; // :226
	const int32 Abs = FMath::Abs(Dir); // :227
	for (int32 i = 0; i < Abs; ++i)
	{
		if (!bReverse)
		{
			const int32 Length = B.Value.Len(); // :231
			int32 Found = -1; // :232 value.indexOf(32, result)
			for (int32 j = Result; j < Length; ++j) if (B.Value[j] == 32) { Found = j; break; }
			if (Found == -1) Result = Length; // :233-234
			else for (Result = Found; Result < Length && B.Value[Result] == ' ';) ++Result; // :236-238 stripSpaces
		}
		else
		{
			while (Result > 0 && B.Value[Result - 1] == ' ') --Result; // :241-243
			while (Result > 0 && B.Value[Result - 1] != ' ') --Result; // :245-247
		}
	}
	return Result;
}

// EditBox.java:125-129 getHighlighted: substring between cursor and highlight.
FString MCEditBox_GetHighlighted(const FMCEditBox& B)
{
	const int32 Start = FMath::Min(B.Cursor, B.Highlight); // :126
	const int32 End = FMath::Max(B.Cursor, B.Highlight);   // :127
	return B.Value.Mid(Start, End - Start);                // :128
}

// EditBox.java:143-167 insertText(input): replace [min,max](cursor,highlight) with the filtered input, capped by MaxLength.
void MCEditBox_InsertText(FMCEditBox& B, const FString& Input)
{
	const int32 Start = FMath::Min(B.Cursor, B.Highlight); // :144
	const int32 End = FMath::Max(B.Cursor, B.Highlight);   // :145
	int32 MaxInsertionLength = B.MaxLength - B.Value.Len() - (Start - End); // :146
	if (MaxInsertionLength <= 0) return; // :147
	FString Text = MCEditBox_FilterText(Input); // :148 StringUtil.filterText
	int32 InsertionLength = Text.Len(); // :149
	if (MaxInsertionLength < InsertionLength) // :150
	{
		if (MCEditBox_IsHigh(Text[MaxInsertionLength - 1])) --MaxInsertionLength; // :151-153 don't split a surrogate pair
		Text = Text.Left(MaxInsertionLength); // :155
		InsertionLength = MaxInsertionLength; // :156
	}
	// :159 newValue = StringBuilder(value).replace(start, end, text)
	const FString NewValue = B.Value.Left(Start) + Text + B.Value.Mid(End);
	// :160 canChangeValueTo (:112-119): maxWidth is never lowered from Integer.MAX_VALUE (:43), so the check always passes.
	B.Value = NewValue; // :161
	MCEditBox_SetCursorPosition(B, Start + InsertionLength); // :162
	MCEditBox_SetHighlightPos(B, B.Cursor); // :163
	// :164 onValueChange (:169-175): no responder is set (:87-89 unused here); updateTextPosition derived on the fly
}

// EditBox.java:199-214 deleteCharsToPos(pos).
void MCEditBox_DeleteCharsToPos(FMCEditBox& B, int32 Pos)
{
	if (B.Value.IsEmpty()) return; // :200
	if (B.Highlight != B.Cursor) { MCEditBox_InsertText(B, FString()); return; } // :201-202 insertText("")
	const int32 Start = FMath::Min(Pos, B.Cursor); // :204
	const int32 End = FMath::Max(Pos, B.Cursor);   // :205
	if (Start == End) return; // :206
	B.Value = B.Value.Left(Start) + B.Value.Mid(End); // :207 StringBuilder(value).delete(start, end)
	MCEditBox_SetCursorPosition(B, Start); // :208
	// :209 onValueChange: no responder; updateTextPosition derived on the fly
	MCEditBox_MoveCursorTo(B, Start, false); // :210
}

void MCEditBox_DeleteWords(FMCEditBox& B, int32 Dir);
void MCEditBox_DeleteChars(FMCEditBox& B, int32 Dir);

// EditBox.java:177-197 deleteText / deleteWords / deleteChars.
void MCEditBox_DeleteText(FMCEditBox& B, int32 Dir, bool bWholeWord)
{
	if (bWholeWord) MCEditBox_DeleteWords(B, Dir); // :178-179
	else MCEditBox_DeleteChars(B, Dir);            // :180-182
}

void MCEditBox_DeleteWords(FMCEditBox& B, int32 Dir)
{
	if (B.Value.IsEmpty()) return; // :186
	if (B.Highlight != B.Cursor) MCEditBox_InsertText(B, FString()); // :187-188
	else MCEditBox_DeleteCharsToPos(B, MCEditBox_GetWordPosition(B, Dir, B.Cursor)); // :190, getWordPosition(dir) from cursorPos (:216-218)
}

void MCEditBox_DeleteChars(FMCEditBox& B, int32 Dir) { MCEditBox_DeleteCharsToPos(B, MCEditBox_GetCursorPos(B, Dir)); } // :195-197

// TextCursorUtils.java:19-21 isCursorVisible: Java long division truncates toward zero, as int64 division here.
bool MCEditBox_IsCursorVisible(double TimeInMs) { const int64 T = (int64)TimeInMs; return T / 300 % 2 == 0; }

// EditBox.java:391-395 findClickedPositionInText: Mth.floor(event.x()) (Mth.java:72-74) minus textX, capped at inner width.
int32 MCEditBox_FindClickedPosition(const FMCEditBox& B, double MouseX)
{
	const int32 PositionInText = FMath::Min(FMath::FloorToInt(MouseX) - MCEditBox_TextX(B), MCEditBox_InnerWidth(B)); // :392
	const FString Displayed = B.Value.Mid(B.DisplayPos); // :393 substring(displayPos)
	return B.DisplayPos + MCEditBox_HeadByWidth(B, Displayed, PositionInText).Len(); // :394 plainSubstrByWidth(displayed, positionInText)
}

} // namespace

// EditBox.java:369-383 charTyped: canConsumeInput (:359-361 isActive && isFocused && isEditable; isActive has no field,
// always true) and isInEditMode (:581-583); allowed character (:374, StringUtil.java:62-64) inserted when editable (:375-376).
void FMCEditBox::Char(TCHAR C)
{
	if (MCPacks_OverlayUp()) return; // KeyboardHandler.charTyped: no text while the reload overlay is up
	if (!bFocused || !bEditable || !bCanChangeValue) return; // :370
	if (!MCEditBox_IsAllowedChar(C)) return;                 // :374, :381-382 else return false
	if (C == ' ' && SelectionFrame && GFrameCounter - SelectionFrame <= 1) return; // the space that started the edit mode: the text input was still off (updateTextInput :592-600)
	FString S; S.AppendChar(C);                              // :376 insertText(event.codepointAsString())
	MCEditBox_InsertText(*this, S);                          // :376
}

// EditBox.java:285-357 keyPressed. Vk = event.shortcutKey() = keycode (KeyEvent.java:9, :16-18). bCtrl =
// hasControlDownWithQuirk (Windows: ctrl mask 192, InputQuirks.java:9-11). bShift = hasShiftDown (InputWithModifiers.java:44-46).
void FMCEditBox::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	if (!bFocused) return; // :286-288 (!isActive || !isFocused)
	const bool bInEditMode = bFocused && bCanChangeValue; // :581-583 isInEditMode
	if (bInEditMode)
	{
		switch (Vk)
		{
		case 8: // :292-297 backspace
			if (bEditable) MCEditBox_DeleteText(*this, -1, bCtrl); // :293-294 deleteText(-1, ctrl)
			return;
		case 127: // :298-303 delete
			if (bEditable) MCEditBox_DeleteText(*this, 1, bCtrl); // :299-300 deleteText(1, ctrl)
			return;
		case 1073741898: // :304-306 GLFW_KEY_HOME
			MCEditBox_MoveCursorToStart(*this, bShift); // :305
			return;
		case 1073741901: // :307-309 GLFW_KEY_END
			MCEditBox_MoveCursorToEnd(*this, bShift); // :308
			return;
		case 1073741903: // :310-317 GLFW_KEY_RIGHT
			if (bCtrl) MCEditBox_MoveCursorTo(*this, MCEditBox_GetWordPosition(*this, 1, Cursor), bShift); // :311-312 word move (:216-218 from cursorPos)
			else MCEditBox_MoveCursor(*this, 1, bShift); // :313-314
			return;
		case 1073741904: // :318-325 GLFW_KEY_LEFT
			if (bCtrl) MCEditBox_MoveCursorTo(*this, MCEditBox_GetWordPosition(*this, -1, Cursor), bShift); // :319-320
			else MCEditBox_MoveCursor(*this, -1, bShift); // :321-322
			return;
		default:
			// :326-349. isSelectAll/isCopy/isPaste/isCut (InputWithModifiers.java:51-66): letter + ctrl, no shift, no alt.
			if (bCtrl && FMCBoxInput::Alt()) return; // AltGr types a character (IWM:66-79 !hasAltDown)
			if (Vk == 97 && bCtrl && !bShift) // :327-330 isSelectAll ('A')
			{
				MCEditBox_MoveCursorToEnd(*this, false); // :328
				MCEditBox_SetHighlightPos(*this, 0);     // :329
				return;
			}
			if (Vk == 99 && bCtrl && !bShift) // :331-333 isCopy ('C')
			{
				Clipboard = MCEditBox_GetHighlighted(*this); // :332 setClipboard(getHighlighted())
				return;
			}
			if (Vk == 118 && bCtrl && !bShift) // :334-339 isPaste ('V')
			{
				if (bEditable) MCEditBox_InsertText(*this, Clipboard); // :335-336
				return;
			}
			if (Vk == 120 && bCtrl && !bShift) // :340-346 isCut ('X')
			{
				Clipboard = MCEditBox_GetHighlighted(*this); // :341
				if (bEditable) MCEditBox_InsertText(*this, FString()); // :342-343
				return;
			}
			return; // :347-348 else return false
		}
	}
	// :351-353 not in edit mode: isSelection (input() == 40 || 44 || 88, InputWithModifiers.java:31-33) -> setCanChangeValue(true) (:585-590)
	TakeSelection(Vk == 40 || Vk == 44 || Vk == 88 || Vk == 13 || Vk == 32); // the callers pass scancodes or key codes
}
bool FMCEditBox::TakeSelection(bool bSelection)
{
	if (!bSelection || !NavMode()) return false; bCanChangeValue = true; SelectionFrame = GFrameCounter; return true;
}

void FMCEditBox::Drag(double MouseX) { MCEditBox_MoveCursorTo(*this, MCEditBox_FindClickedPosition(*this, MouseX), true); } // :417

// EditBox.java:406-413 onClick: setCanChangeValue(true), then on doubleClick selectWord (:408-409, :397-403),
// else move the cursor to the clicked position with shift extending (:411).
void FMCEditBox::Click(double MouseX, bool bShift, bool bDouble)
{
	bCanChangeValue = true; if (bFocused) bWasFocused = true; // :407 setCanChangeValue(true)
	if (FMCBoxInput::Press(this) && !bShift) bDouble = true;  // a click with bShift may be a drag of the Realms boxes (FRlmBox::OnDrag)
	if (!bShift && FMCBoxInput::Shift()) bShift = true;       // for the screens whose Click has no modifiers
	if (bDouble)
	{
		const int32 ClickedPos = MCEditBox_FindClickedPosition(*this, MouseX); // :398 findClickedPositionInText
		const int32 WordStart = MCEditBox_GetWordPosition(*this, -1, ClickedPos); // :399 getWordPosition(-1, clickedPosition)
		const int32 WordEnd = MCEditBox_GetWordPosition(*this, 1, ClickedPos);    // :400 getWordPosition(1, clickedPosition)
		MCEditBox_MoveCursorTo(*this, WordStart, false); // :401 moveCursorTo(wordStart, false)
		MCEditBox_MoveCursorTo(*this, WordEnd, true);    // :402 moveCursorTo(wordEnd, true)
		return;
	}
	MCEditBox_MoveCursorTo(*this, MCEditBox_FindClickedPosition(*this, MouseX), bShift); // :411
}

// EditBox.java:501-510 applyFormat: first non-null formatter wins, else FormattedCharSequence.forward(text, Style.EMPTY) (:509).
// An empty FMCRichText stands for Java null; the fallback is one plain run (MCPlainText).
static FMCRichText MCEditBox_ApplyFormat(const FMCEditBox& Box, const FString& Text, int32 CursorPos)
{
	for (const TFunction<FMCRichText(const FString&, int32)>& F : Box.Formatters)
	{
		const FMCRichText R = F(Text, CursorPos);
		if (R.Num() > 0) return R; // :503-507 formatted != null
	}
	return MCPlainText(Text); // :509 Style.EMPTY forward
}

// EditBox.java:425-499 extractWidgetRenderState. isVisible (:426) always true (no field). NowMs = Util.getMillis() (:436, :61).
void FMCEditBox::Draw(FMCGuiList& L, double NowMs) const
{
	FMCEditBox& Self = const_cast<FMCEditBox&>(*this); // the focus change and the drag, which the screens do not report
	if (bFocused != bWasFocused)
	{
		bWasFocused = bFocused; if (!bFocused) Self.bCanChangeValue = true; else if (GMCArrowNavFrame && GFrameCounter - GMCArrowNavFrame <= 2) Self.bCanChangeValue = false; // setFocused(false) :564, nextFocusPath :571-578
		if (bFocused) Self.FocusedMs = NowMs; // :562
	}
	if (DrawnW != W) { if (DrawnW) { Self.DisplayPos = 0; MCEditBox_ScrollTo(Self, Cursor); } Self.DrawnW = W; }
	if (double Dx = 0, Dy = 0; FMCBoxInput::Dragged(this, L, Dx, Dy) && bFocused) Self.Drag(Dx);
	const bool bInEditMode = bFocused && bCanChangeValue; // :581-583 isInEditMode
	// :427-430 bordered look: WidgetSprites(text_field, text_field_highlighted) (:32-34); WidgetSprites.get(enabled = isActive true,
	// focused) picks enabledFocused when focused (WidgetSprites.java:18-24); focused = isInEditMode || isHighlighted (:428), and
	// isHighlighted is isFocused for keyboard input (AbstractWidget.java:223-230; no hover/input-type field here).
	if (bBordered)
	{
		const bool bHighlighted = bFocused; // AbstractWidget.java:223-230 keyboard branch
		L.Sprite(bInEditMode || bHighlighted ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), X, Y, W, H); // :429 blitSprite(TEXTURED, sprite, x, y, width, height)
	}
	const int32 Color = bEditable ? TextColor : MCEditBox_TextColorUneditable; // :432
	const int32 RelCursorPos = Cursor - DisplayPos; // :433
	const FString Displayed = MCEditBox_HeadByWidth(*this, Value.Mid(DisplayPos), MCEditBox_InnerWidth(*this)); // :434 plainSubstrByWidth(value.substring(displayPos), innerWidth)
	const bool bCursorOnScreen = RelCursorPos >= 0 && RelCursorPos <= Displayed.Len(); // :435
	const bool bShowCursor = bInEditMode && MCEditBox_IsCursorVisible(NowMs - FocusedMs) && bCursorOnScreen; // :436, TextCursorUtils.java:19-21
	const int32 TextX = MCEditBox_TextX(*this); // :437 drawX = textX (:512-518)
	const int32 TextY = MCEditBox_TextY(*this); // :516
	int32 DrawX = TextX; // :437
	const int32 RelHighlightPos = FMath::Clamp(Highlight - DisplayPos, 0, Displayed.Len()); // :438 Math.clamp
	if (!Displayed.IsEmpty()) // :439
	{
		const FString Half = bCursorOnScreen ? Displayed.Left(RelCursorPos) : Displayed; // :440
		FMCRichText Runs = MCEditBox_ApplyFormat(*this, Half, DisplayPos); // :441 applyFormat(half, displayPos) (:501-510)
		L.String(Runs, DrawX, TextY, Color, true).bLogical = true; // :442 graphics.text(font, seq, drawX, textY, color, textShadow = true default :48)
		DrawX += L.WidthOf(Runs) + 1; // :443 drawX += font.width(charSequence) + 1
	}
	const bool bInsert = Cursor < Value.Len() || Value.Len() >= MaxLength; // :446
	int32 CursorX = DrawX; // :447
	if (!bCursorOnScreen) CursorX = RelCursorPos > 0 ? TextX + W : TextX; // :448-449 textX + width / textX
	else if (bInsert) { --CursorX; --DrawX; } // :450-452
	if (!Displayed.IsEmpty() && bCursorOnScreen && RelCursorPos < Displayed.Len()) // :455
		L.String(MCEditBox_ApplyFormat(*this, Displayed.Mid(RelCursorPos), Cursor), DrawX, TextY, Color, true).bLogical = true; // :456 applyFormat(displayed.substring(relCursorPos), cursorPos) (:501-510)
	if (!Hint.IsEmpty() && Displayed.IsEmpty() && !bInEditMode) // :459 hint != null && displayed.isEmpty() && !isInEditMode
	{
		// :460, :38, :673-676
		FMCRichText HintRuns = MCPlainText(Hint);
		if (HintRuns.Num() > 0) { HintRuns[0].Color = MCEditBox_HintColor; HintRuns[0].bHasColor = true; }
		L.String(HintRuns, DrawX, TextY, Color); // :460 shadow defaults true (GuiGraphicsExtractor.java:275-277)
	}
	if (!bInsert && !Suggestion.IsEmpty()) // :463-465 suggestion != null
		L.String(MCPlainText(Suggestion), CursorX - 1, TextY, MCEditBox_SuggestionColor, true).bLogical = true; // :464 text(font, suggestion, cursorX - 1, textY, -8355712, textShadow)
	if (RelHighlightPos != RelCursorPos) // :467
	{
		const int32 HighlightX = TextX + MCEditBox_Width(*this, Displayed.Left(RelHighlightPos)); // :468 font.width(displayed.substring(0, relHighlightPos))
		// :469-475 textHighlight(min(cursorX, x + width), textY - 1, min(highlightX - 1, x + width), textY + 1 + 9, invertHighlightedTextColor = true default :49)
		const int32 X0 = FMath::Min(CursorX, X + W);
		const int32 Y0 = TextY - 1;
		const int32 X1 = FMath::Min(HighlightX - 1, X + W);
		const int32 Y1 = TextY + 1 + 9;
		// GuiGraphicsExtractor.java:267-273: invert -> INVERT-pipeline fill(-1), then TEXT_HIGHLIGHT fill(-16776961).
		// FMCGuiList has no pipeline, so both become plain fills in the same order.
		L.Fill(X0, Y0, X1, Y1, -1);
		L.Fill(X0, Y0, X1, Y1, -16776961);
	}
	const bool bComposing = bInEditMode && bCursorOnScreen && MCIme_At(L, CursorX, TextY); // :489-497 the composed text replaces the cursor
	if (bShowCursor && !bComposing) // :478
	{
		if (bInsert) L.Fill(CursorX, TextY - 1, CursorX + 1, TextY + 10, Color); // :479-480 extractInsertCursor (TextCursorUtils.java:11-13 fill(x, y - 1, x + 1, y + lineHeight)), lineHeight = 9 + 1 (:480)
		else L.String(MCPlainText(TEXT("_")), CursorX, TextY, Color, true); // :481-483 extractAppendCursor (TextCursorUtils.java:15-17 text(font, "_", x, y, color, shadow))
	}
	// :486-497 not drawable ops: requestCursor (no FMCGuiList equivalent), IME preedit overlay (no field), setTextInputArea (input manager, not drawing).
}