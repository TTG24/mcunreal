// Screen widgets: FMCButton, FMCSlider, FMCTextLine, MCScrollingLabel — ported from AbstractWidget/AbstractButton/Button/AbstractSliderButton/StringWidget and ActiveTextCollector's scrolling helper.
#include "Gui/MCWidgets.h"
#include "Sound/MCSoundManager.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split

FMCPressSound::~FMCPressSound() { Now = Outer; if (bHit && !bDone) MCSoundManager::PlayUi(); }
void MCUi_Click() { if (FMCPressSound::Now) FMCPressSound::Now->bDone = true; MCSoundManager::PlayUi(); }
void MCUi_SliderRelease(FMCSlider& S) { if (S.bDragging) MCSoundManager::PlayUi(); S.Release(); }

#include "Gui/MCTooltipBox.h" // MCTooltip_PositionMenu, MCTooltip_PositionBelowOrAbove, FMCWidgetRect
#include "Gui/MCTooltip.h"    // MCLang: en_us table, missing key -> the key itself (Language.java:96-97)

// defaultScrollingHelper (ActiveTextCollector.java:62-87): scrolling marquee when the message is wider than the box, else centred inside it.
void MCScrollingLabel(FMCGuiList& L, const FMCRichText& Message, int32 CenterX, int32 Left, int32 Right, int32 Top, int32 Bottom, double NowMs)
{
	const int32 LineWidth = L.WidthOf(Message); // lineWidth = font.width(message) (ATC:170, GGE:1477)
	const int32 LineHeight = 9; // lineHeight = 9 (ATC:171, GGE:1478)
	const int32 TextTop = (Top + Bottom - LineHeight) / 2 + 1; // textTop, Java int division truncates (ATC:73)
	const int32 AvailableWidth = Right - Left; // availableMessageWidth (ATC:74)
	if (LineWidth > AvailableWidth) // wider than the box: scroll (ATC:75)
	{
		const int32 MaxPosition = LineWidth - AvailableWidth; // maxPosition (ATC:76)
		const double Time = NowMs / 1000.0; // time = Util.getMillis() / 1000.0 (ATC:77); NowMs is the millis the caller already has
		const double Period = FMath::Max(MaxPosition * 0.5, 3.0); // period = Math.max(maxPosition * 0.5, 3.0) (ATC:78)
		const double Alpha = FMath::Sin((UE_DOUBLE_PI / 2.0) * FMath::Cos(UE_DOUBLE_PI * 2.0 * Time / Period)) / 2.0 + 0.5; // alpha = sin((PI/2) cos(2 PI time/period))/2 + 0.5 (ATC:79)
		const double Pos = Alpha * MaxPosition; // pos = Mth.lerp(alpha, 0.0, maxPosition) = 0 + alpha*(maxPosition - 0) (ATC:80; Mth.java:540-542)
		L.Clip(Left, Top, Right, Bottom); // parameters.withScissor(left, right, top, bottom) (ATC:81)
		L.String(Message, Left - (int32)Pos, TextTop, -1); // accept LEFT at left - (int)pos, (int) truncates (ATC:82); colour ARGB.white(1.0) = -1 (ATC:155)
		L.Unclip(); // disableScissor after the text (ATC:81 scissor is local to this accept)
	}
	else
	{
		const int32 TextX = FMath::Clamp(CenterX, Left + LineWidth / 2, Right - LineWidth / 2); // Math.clamp(centerX, left + lineWidth/2, right - lineWidth/2), int division (ATC:84)
		L.Centered(Message, TextX, TextTop, -1); // accept CENTER at (textX, textTop) (ATC:85); Centered draws at CX - width/2, matching TextAlignment.CENTER
	}
}

// Button.Plain.extractContents (Button.java:133-138): default sprite then default label, inside extractWidgetRenderState's visible check (AW:58-71).
void FMCButton::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	if (!bVisible) return; // AW:59 isVisible gate
	// isHovered (AW:60-63): scissor and input-type checks have no state here; the rectangle test is areCoordinatesInRectangle (AW:321-323).
	const bool bHovered = bKeyboard ? bFocused : Mx >= X && My >= Y && Mx < X + W && My < Y + H; // isHighlighted (AW:223-230)
	// extractDefaultSprite (AB:43-53): SPRITES.get(active, isHighlighted) at (x, y, w, h), colour ARGB.white(alpha), alpha = 1.0 -> -1 (AB:51; AW:39).
	// isHighlighted (AW:223-230): mouse input -> isHovered, keyboard -> isFocused; no input type here, so mouse mode with hover decides.
	L.Sprite(MCButtonSprite(bActive, bHovered), X, Y, W, H, MCFadeWhite(Alpha)); // colour ARGB.white(alpha), alpha = 1.0 -> -1 (AB:51; AW:39)
	// extractDefaultLabel (AB:39-41) -> extractScrollingStringOverContents(message, TEXT_MARGIN 2) (AW:101-107).
	// fadeWidgets (Screen.java:414-420): the label style colour is multiplied by the widget alpha when it is below 1.
	FMCRichText Lab = MCWidgetLabel(Text, bActive);
	if (Alpha < 1.0) for (FMCTextRun& R : Lab) { R.bHasColor = true; R.Color = ((int32)((R.Color >> 16 & 0xFF) * Alpha) << 16) | ((int32)((R.Color >> 8 & 0xFF) * Alpha) << 8) | (int32)((R.Color & 0xFF) * Alpha); }
	MCScrollingLabelOverContents(L, Lab, X, Y, W, H, 2, NowMs);
	if (bHovered) MCGui_RequestCursor(bActive ? EMCCursor::PointingHand : EMCCursor::NotAllowed); // handleCursor (AB:34, AW:77-81): hand when active, not allowed when inactive
}

// font.split(message, 170) (Tooltip.java:142-144, MAX_WIDTH = 170 :22) over plain text: StringSplitter.splitLines
// (StringSplitter.java:161-182) with LineBreakFinder (:358-401) — same algorithm as MCTooltipBox.cpp:30-59.
static TArray<FString> MCWidgetSplitTooltip(const FString& S, const FMCGuiList& L)
{
	const float MaxW = 170.0f; // :369
	TArray<FString> Lines;
	int32 Start = 0;           // :162
	const int32 Size = S.Len(); // :163
	while (Start < Size) {     // :165 while (start < size)
		int32 LastSpace = -1, LineBreak = -1, LineCp = -1; // :361-364 finder state (resetForNewLine :374-381)
		float Width = 0.0f;    // :365 private float width
		bool bHadNonZero = false; // :364 hadNonZeroWidthChar
		bool bEndOfText = true;   // :166 iterateFormatted returns true when the finder never stops it
		for (int32 P = Start; P < Size; ++P) {
			const TCHAR Cp = S[P];
			if (Cp == TEXT('\n')) { LineBreak = P; LineCp = 10; bEndOfText = false; break; } // :386-387 case 10: lineBreakFound(position, 10)
			if (Cp == TEXT(' ')) LastSpace = P; // :388-390 case 32: lastSpace = adjustedPosition
			const float CharWidth = (float)L.WidthOf(MCPlainText(S.Mid(P, 1))); // :391-392 width += widthProvider.getWidth(codepoint, style)
			Width += CharWidth;                 // :392
			if (!bHadNonZero || !(Width > MaxW)) { bHadNonZero |= (CharWidth != 0.0f); continue; } // :393-396
			if (LastSpace != -1) { LineBreak = LastSpace; LineCp = 32; }  // :397 lineBreakFound(lastSpace, 32)
			else { LineBreak = P; LineCp = (int32)Cp; }                   // :397 else hard break at the current codepoint
			bEndOfText = false;
			break;
		}
		if (bEndOfText) { Lines.Add(S.Mid(Start, Size - Start)); break; } // :166-168
		const int32 AdjustedBreak = (LineCp != 10 && LineCp != 32) ? LineBreak : LineBreak + 1; // :171-172 adjustedBreak skips one space/newline
		Lines.Add(S.Mid(Start, LineBreak - Start)); // :173, :186
		Start = AdjustedBreak;                      // :174 start = adjustedBreak
	}
	return Lines;
}

// Holder timing state (WidgetTooltipHolder.java:16-19): tooltip, delay, displayStartTime, wasDisplayed. TooltipKey/TooltipDelayMs
// live on FMCButton; the two timing fields must persist between frames, so they live here keyed by the caller's widget id (FMCButton.Id).
struct FMCWidgetTooltipHolderState { double DisplayStartMs = 0; bool bWasDisplayed = false; };

// WidgetTooltipHolder.refreshTooltipForNextRenderPass (holder.java:33-68), drawn through GuiGraphicsExtractor.tooltip (:1234-1281).
// Call after every widget's Draw: the tooltip stratum renders over everything (Screen renders deferred tooltips last).
void MCWidgetTooltip(FMCGuiList& L, const FMCButton& B, double Mx, double My, double NowMs, int32 GuiW, int32 GuiH)
{
	static TMap<int32, FMCWidgetTooltipHolderState> Holders; // per-widget holder state, keyed by B.Id
	if (B.TooltipKey.IsEmpty() && !B.TooltipText.Num()) { Holders.Remove(B.Id); return; } // :41-43 tooltip == null -> wasDisplayed = false, nothing drawn
	// isHovered (AW:60-63, 321-323): scissor check has no state here; same collapse as FMCButton::Draw — keyboard input focuses, mouse input hovers.
	const bool bIsHovered = B.bKeyboard ? B.bFocused : Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H;
	const bool bShouldDisplay = bIsHovered || (B.bFocused && B.bKeyboard); // :45 shouldDisplay = isHovered || isFocused && lastInputType.isKeyboard()
	FMCWidgetTooltipHolderState& St = Holders.FindOrAdd(B.Id);
	if (bShouldDisplay != St.bWasDisplayed) { if (bShouldDisplay) St.DisplayStartMs = NowMs; St.bWasDisplayed = bShouldDisplay; } // :46-52 displayStartTime = Util.getMillis() on the false -> true change
	if (!bShouldDisplay || NowMs - St.DisplayStartMs < (double)B.TooltipDelayMs) return; // :54 shouldDisplay && Util.getMillis() - displayStartTime >= delay.toMillis()
	// Tooltip.create(message) (Tooltip.java:59-61): title null, one message, extraSpaceAfterTitle/besideCursor false, splitLines true.
	// toCharSequence (:112-140): cachedTitleLineCount = 0 (:121, no title), lines = splitTooltip = font.split(message, 170) (:118, :142-144).
	// The message is the translatable TooltipKey; Language.getOrDefault resolves it, missing key -> the key itself (MCLang).
	TArray<FMCRichText> Lines; if (B.TooltipText.Num()) MCGui_Split(B.TooltipText, 170, Lines); else for (const FString& S : MCWidgetSplitTooltip(MCLang(*B.TooltipKey), L)) Lines.Add(MCPlainText(S));
	if (!Lines.Num()) return; // GGE:1227 !lines.isEmpty() gate: no lines, no deferred tooltip
	const int32 LinesBeforeExtraSpace = 0; // linesBeforeExtraSpace (:92-99): extraSpaceAfterTitle false -> 0
	// Size (GGE tooltip :1243-1258): hasExtraSpace = 0 > 0 && ... false (:1243) -> tempHeight starts at -2 (:1246); each line adds getHeight = 10 (:1253-1255, ClientTextTooltip.java:20-22).
	int32 TextWidth = 0; // :1245
	for (const FMCRichText& Line : Lines) TextWidth = FMath::Max(TextWidth, L.WidthOf(Line)); // :1248-1252 max line width, font.width per line
	const int32 TooltipW = TextWidth;               // :1257
	const int32 TooltipH = -2 + Lines.Num() * 10;
	// Positioner (holder :70-78): keyboard focus without hover -> BelowOrAbove; else besideCursor (false from create(), Tooltip.java:36) -> Menu.
	const FMCWidgetRect Rect{ B.X, B.Y, B.W, B.H }; // AW:74
	const int32 MouseX = (int32)Mx, MouseY = (int32)My; // holder :58-59 mouseX/mouseY = graphics.mouseX()/mouseY(), Java ints
	int32 PosX = 0, PosY = 0;
	if (!bIsHovered && B.bFocused && B.bKeyboard) MCTooltip_PositionBelowOrAbove(Rect, GuiW, GuiH, TooltipW, TooltipH, PosX, PosY); // holder :73-74
	else MCTooltip_PositionMenu(Rect, GuiW, GuiH, MouseX, MouseY, TooltipW, TooltipH, PosX, PosY); // holder :76 besideCursor false -> MenuTooltipPositioner
	// GGE:1262/:1280 pose.pushMatrix/popMatrix without translate or scale: the list pose is untouched.
	// Background (TooltipRenderUtil.java:20-28), style null (Tooltip.java:36, :60) -> default sprites; PADDING 3 (:14), MARGIN 9 (:18).
	const int32 BoxX = PosX - 3 - 9, BoxY = PosY - 3 - 9; // :22-23
	L.Sprite(TEXT("tooltip/background"), BoxX, BoxY, TooltipW + 3 + 3 + 18, TooltipH + 3 + 3 + 18); // :26 background blit, padded size :24-25
	L.Sprite(TEXT("tooltip/frame"), BoxX, BoxY, TooltipW + 3 + 3 + 18, TooltipH + 3 + 3 + 18);      // :27 frame blit
	int32 LocalY = PosY; // :1264
	for (const FMCRichText& Line : Lines) // :1266-1270 text pass; hasExtraSpace false so no +2 (:1269)
	{
		L.String(Line, PosX, LocalY, -1, true); // ClientTextTooltip.extractText (:24-27): graphics.text(font, text, x, y, -1, true)
		LocalY += 10; // :1269 localY += line.getHeight(font) = 10 (ClientTextTooltip.java:20-22)
	}
	// GGE:1274-1278 image pass: ClientTextTooltip leaves extractImage a no-op (ClientTooltipComponent.java:33-35).
}

// setValue (ASB:129-137): clamp to 0..1; applyValue only when the value changed, updateMessage always. Both are abstract (ASB:155-157) — the owner reacts to Value.
void FMCSlider::SetValue(double NewValue)
{
	Value = FMath::Clamp(NewValue, 0.0, 1.0); // ASB:131
}

// setFocused (ASB:93-103): super.setFocused (AW:246-248); unfocus clears canChangeValue, focus sets it only for MOUSE or KEYBOARD_TAB input.
void FMCSlider::SetFocused(bool bNewFocused, bool bMouseOrTab)
{
	bFocused = bNewFocused; // AW:246-248
	if (!bNewFocused) bCanChangeValue = false; // ASB:95-96
	else if (bMouseOrTab) bCanChangeValue = true; // ASB:97-101 InputType.MOUSE or KEYBOARD_TAB
}

// setValueFromMouse (ASB:125-127): (mouseX - (x + 4)) / (width - 8), double division.
void FMCSlider::Click(double Mx)
{
	bDragging = bActive; // onClick ASB:87-90: dragging = this.active
	SetValue((Mx - (X + 4)) / (double)(W - 8)); // ASB:89, 126
}

// onDrag (ASB:139-143): drag keeps setting the value from the mouse.
void FMCSlider::Drag(double Mx)
{
	SetValue((Mx - (X + 4)) / (double)(W - 8)); // setValueFromMouse ASB:126, 141
}

// keyPressed (ASB:106-123): selection key toggles canChangeValue; while it can change, left/right step by 1/(width - 8). Note: no isActive gate here (unlike AbstractButton.keyPressed AB:61-71).
bool FMCSlider::KeyPress(bool bSelection, bool bLeft, bool bRight)
{
	if (bSelection) // event.isSelection() (ASB:107)
	{
		bCanChangeValue = !bCanChangeValue; // ASB:108
		return true; // ASB:109
	}
	if (bCanChangeValue) // ASB:112
	{
		if (bLeft || bRight) // ASB:113-115 event.isLeft()/isRight()
		{
			const double Direction = bLeft ? -1.0 : 1.0; // float direction (ASB:116)
			SetValue(Value + Direction / (double)(W - 8)); // ASB:117: direction / (width - 8), float division
			return true; // ASB:118
		}
	}
	return false; // ASB:122
}

// onRelease (ASB:149-153): stop dragging; playDownSound plays UI_BUTTON_CLICK (AW:177-183) — sound is the caller's.
void FMCSlider::Release()
{
	bDragging = false; // ASB:151
}

// extractWidgetRenderState (ASB:70-77), inside the visible gate (AW:58-71).
void FMCSlider::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	if (!bVisible) return; // AW:59
	// isHovered rectangle test (AW:61-63, 321-323); scissor and input-type checks have no state here.
	const bool bHovered = !bKeyboard && Mx >= X && My >= Y && Mx < X + W && My < Y + H;
	// getSprite (ASB:36-40): highlighted only when active && focused && !canChangeValue && keyboard input; no input type here, keyboard assumed (isKeyboard true). isActive = visible && active (AW:232-235).
	const FString Track = (bActive && bVisible && bKeyboard && bFocused && !bCanChangeValue) ? TEXT("widget/slider_highlighted") : TEXT("widget/slider"); // ASB:19-20, 37-39
	// getHandleSprite (ASB:42-46): plain handle when !active || (!hovered && (!canChangeValue || !keyboard)); keyboard assumed true, so the term reduces to !canChangeValue.
	const FString Handle = (!bActive || !bVisible || (!bHovered && !(bCanChangeValue && bKeyboard))) ? TEXT("widget/slider_handle") : TEXT("widget/slider_handle_highlighted"); // ASB:21-22, 43-45
	L.Sprite(Track, X, Y, W, H, -1); // blitSprite TEXTURED getSprite at (x, y, w, h), ARGB.white(alpha), alpha = 1 -> -1 (ASB:71; AW:39)
	L.Sprite(Handle, X + (int32)(Value * (W - 8)), Y, 8, H, -1); // handle at x + (int)(value * (width - 8)), 8 wide (HANDLE_WIDTH ASB:25), (int) truncates (ASB:72-74)
	MCScrollingLabelOverContents(L, MCWidgetLabel(Text, bActive), X, Y, W, H, 2, NowMs); // ASB:75 -> extractScrollingStringOverContents(message, TEXT_MARGIN 2) (ASB:23; AW:101-107)
	if (bHovered) MCGui_RequestCursor(!bActive ? EMCCursor::NotAllowed : (bDragging ? EMCCursor::ResizeEW : EMCCursor::PointingHand)); // handleCursor (ASB:76, :80-84): resize EW while dragging, else hand; not allowed when inactive
}

// clipText (ComponentRenderUtils.java:38-41): substrByWidth(text, width - font.width(ELLIPSIS)) + "..."; ELLIPSIS is CommonComponents' plain "...".
static FMCRichText MCWidgetClipText(const FMCRichText& T, const FMCGuiList& L, int32 MaxWidth)
{
	const int32 EllipsisWidth = L.WidthOf(MCPlainText(TEXT("..."))); // font.width(CommonComponents.ELLIPSIS) (CRU:39)
	const int32 Target = MaxWidth - EllipsisWidth; // substrByWidth budget (CRU:39)
	FMCRichText Out;
	int32 Used = 0;
	for (const FMCTextRun& Run : T)
	{
		if (Used >= Target) break; // no room left for another run
		FMCRichText OneRun{ Run };
		const int32 RunWidth = L.WidthOf(OneRun);
		if (Used + RunWidth <= Target) { Out.Add(Run); Used += RunWidth; continue; } // whole run fits
		// substrByWidth cuts inside the run: keep the longest character prefix that fits (font.substrByWidth, measured per prefix).
		FMCRichText Part{ Run };
		FString Kept;
		for (int32 i = 1; i <= Run.Text.Len(); ++i)
		{
			FMCRichText Probe{ Run };
			Probe[0].Text = Run.Text.Left(i);
			if (Used + L.WidthOf(Probe) > Target) break;
			Kept = Run.Text.Left(i);
		}
		Part[0].Text = Kept;
		Out.Append(Part);
		break;
	}
	FMCRichText Ellipsis = MCPlainText(TEXT("..."));
	Out.Append(Ellipsis); // composite(clippedText, ELLIPSIS) (CRU:40)
	return Out;
}

// StringWidget.visitLines (StringWidget.java:58-77): left- or centred text at y = getY() + (getHeight() - 9)/2, clamped (ellipsised) or scrolling when wider than the max width.
void FMCTextLine::Draw(FMCGuiList& L, double NowMs) const
{
	const int32 MaxW = MaxWidth > 0 ? MaxWidth : W; // maxWidth > 0 ? maxWidth : getWidth(); getWidth returns width when maxWidth <= 0 (SW:61, 44-55)
	const int32 TextWidth = L.WidthOf(Text); // textWidth = font.width(message) (SW:62); the Java cachedWidth (SW:10-11, 46-50) is recomputed, same value
	const int32 YText = Y + (H - 9) / 2; // y = getY() + (getHeight() - 9)/2, Java int division truncates (SW:64)
	if (bCentered) // card's centred variant; vanilla StringWidget is LEFT (ActiveTextCollector.java:30-32)
	{
		L.Centered(Text, X + W / 2, YText, -1); // centred on the widget; colour ARGB.white(1.0) = -1 (ATC:155)
		return;
	}
	if (TextWidth > MaxW) // textOverflow = textWidth > maxWidth (SW:65-66)
	{
		if (bScrolling) MCScrollingLabelOverContents(L, Text, X, Y, W, H, 2, NowMs); // SCROLLING (SW:71-72), margin 2 (SW:8)
		else L.String(MCWidgetClipText(Text, L, MaxW), X, YText, -1); // CLAMPED (SW:68-69) -> clipText (SW:12 default)
	}
	else L.String(Text, X, YText, -1); // output.accept(x, y, message) (SW:75), LEFT alignment (ATC:30-32)
}