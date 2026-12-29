// MCCommandSuggest.cpp — Q33: command completion list. Sources as cited in MCCommandSuggest.h.
#include "Gui/MCCommandSuggest.h"
#include "Gui/MCNarrator.h" // GMCNarrator.SaySystemNow: select narrates the entry (CommandSuggestions.java:636-638)
#include "Gui/MCTooltip.h"  // MCLang: the narration.suggestion keys (MCLang.generated.h:6098-6099)

// Q286: the hovered flag of SuggestionsList.extractRenderState (CommandSuggestions.java:513, :528) for the callers'
// tooltip (:536-541). Draw is const and MCCommandSuggest.h is fixed by Q286, so it lives here; callers reset it
// before each Draw (Java's hovered is a local of one extractRenderState call).
bool GMC_SuggestHovered = false;

// SuggestionsList.lastNarratedEntry (CommandSuggestions.java:461): the ctor seeds it (:470, immediateNarration ? -1 : 0)
// and getNarrationMessage records the spoken entry (:654); FMCChat::ShowSuggestions (MCHudChat.cpp) seeds it per list.
int32 GMC_SuggestLastNarrated = 0;

// MCLangArgs mirror, MCHC_LangArgs in MCHudChat.cpp:88-98 (anonymous namespace there, static in MCCommandParse.cpp:13).
FString GMC_SuggestLangArgs(const TCHAR* Key, const TArray<FString>& Args)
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

// SuggestionsList.getNarrationMessage (CommandSuggestions.java:653-662): records lastNarratedEntry (:654), then
// "narration.suggestion.tooltip" with current + 1, size, text and the tooltip's translationArg (:657-660), else
// "narration.suggestion" with current + 1, size, text (:661). An empty FMCRichText tooltip is Java's null (:656).
FString GMC_SuggestNarration(const FMCCommandSuggest& List)
{
	GMC_SuggestLastNarrated = List.Current; // :654
	const FString Text = List.Items.IsValidIndex(List.Current) ? List.Items[List.Current] : FString();
	if (List.Tips.IsValidIndex(List.Current) && !List.Tips[List.Current].IsEmpty())
	{
		FString Tip; for (const FMCTextRun& R : List.Tips[List.Current]) Tip += R.Text; // Component.translationArg(tooltip) (:659): the tooltip's plain string
		return GMC_SuggestLangArgs(TEXT("narration.suggestion.tooltip"), { LexToString(List.Current + 1), LexToString(List.Items.Num()), Text, Tip });
	}
	return GMC_SuggestLangArgs(TEXT("narration.suggestion"), { LexToString(List.Current + 1), LexToString(List.Items.Num()), Text });
}

// ClientboundCommandSuggestionsPacket.java:19-29 STREAM_CODEC: VAR_INT id, VAR_INT start, VAR_INT length,
// then Entry.STREAM_CODEC.apply(ByteBufCodecs.list()) (:26). Entry (:61-68): STRING_UTF8 text + optional Component.
void FMCCommandSuggest::Read(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	Items.Reset(); Tips.Reset();
	Id = R.ReadVarInt();     // :20-21 ByteBufCodecs.VAR_INT
	Start = R.ReadVarInt();  // :22-23
	Length = R.ReadVarInt(); // :24-25
	// list codec: VarInt count; decode loop runs count times (capacity min(count, 65536) is only an ArrayList hint)
	// (ByteBufCodecs.java:429-437 readCount, :452-465 collection); negative count = no entries.
	const int32 Count = R.ReadVarInt();
	Items.Reserve(FMath::Max(0, FMath::Min(Count, 65536)));
	for (int32 i = 0; i < Count; ++i)
	{
		Items.Add(R.ReadUtf()); // STRING_UTF8 = stringUtf8(32767) (ByteBufCodecs.java:188, :298-307); VarInt byte length + UTF-8
		if (R.ReadBool())       // TRUSTED_OPTIONAL_STREAM_CODEC = optional(ComponentSerialization.TRUSTED_STREAM_CODEC) (ComponentSerialization.java:41-43)
		{
			FNbtTag T;
			FMCNbt_ReadTag(R, T, true); // Component on the wire is one NBT tag, same as MCScoreboard.cpp:104
			Tips.Add(Text(T));
		}
		else Tips.Add(FMCRichText());
	}
	Offset = 0;   // a fresh packet replaces the list; SuggestionsList is rebuilt on show (CommandSuggestions.java:160)
	Current = 0;  // select(0) in the SuggestionsList constructor (:472)
}

// ServerboundCommandSuggestionPacket.java:12, :29-37 STREAM_CODEC: VAR_INT id + stringUtf8(32500) command.
void FMCCommandSuggest::Ask(const FString& Command, TArray<uint8>& OutBody)
{
	FMCWriter W;
	W.WriteVarInt(Id);          // :31 ByteBufCodecs.VAR_INT
	W.WriteUtf(Command, 32500); // :32 stringUtf8(32500), max length of the chat packet (:12)
	OutBody = MoveTemp(W.Data);
}

// SuggestionsList.select (CommandSuggestions.java:623-639): wrap the index into the list, then narrate the entry when
// it changed (:636-638). The setSuggestion at :633-635 is the caller's ghost (FMCChat::Ghost, MCHudChat.cpp).
void FMCCommandSuggest::Select(int32 Index) const
{
	if (Items.Num() == 0) { Current = 0; return; }
	Current = Index;
	if (Current < 0) Current += Items.Num();          // :625-627
	if (Current >= Items.Num()) Current -= Items.Num(); // :629-631
	if (GMC_SuggestLastNarrated != Current) GMCNarrator.SaySystemNow(GMC_SuggestNarration(*this)); // :636-638
}

// SuggestionsList.cycle (CommandSuggestions.java:608-621): move the selection, scroll the window to keep it visible.
void FMCCommandSuggest::Cycle(int32 Dir)
{
	if (Items.Num() == 0) return;
	Select(Current + Dir); // :609
	const int32 First = Offset;                             // :610
	const int32 Last = Offset + LineLimit - 1;              // :611
	const int32 MaxOffset = FMath::Max(Items.Num() - LineLimit, 0); // Math.max(size - suggestionLineLimit, 0) (:613)
	if (Current < First) Offset = FMath::Clamp(Current, 0, MaxOffset); // :612-613
	else if (Current > Last) Offset = FMath::Clamp(Current + LineStartOffset - LineLimit, 0, MaxOffset); // :614-619
}

// useSuggestion (CommandSuggestions.java:641-651) with brigadier Suggestion.apply:
// value = contents.substring(0, range.getStart()) + text + contents.substring(range.getEnd()),
// range = StringRange.between(start, start + length) (ClientboundCommandSuggestionsPacket.java:57);
// cursor end = range.getStart() + text.length() (:645-647), which is NOT range.getEnd() when length != text length.
FString FMCCommandSuggest::Apply(const FString& Value, int32& OutCursor) const
{
	if (Items.Num() == 0) { OutCursor = Value.Len(); return Value; }
	const FString& SuggestionText = Items[Current];
	const int32 S = FMath::Clamp(Start, 0, Value.Len());           // substring(0, start)
	const int32 E = FMath::Clamp(Start + Length, 0, Value.Len());  // substring(range.getEnd())
	OutCursor = Start + SuggestionText.Len(); // :645
	return Value.Left(S) + SuggestionText + Value.RightChop(E);    // :644 setValue(suggestion.apply(getValue()))
}

// SuggestionsList.mouseClicked (CommandSuggestions.java:548-566) + useSuggestion (:641-651).
// Left click only (:549-551); rect = Rect2i(listX, listY, width + 1, min(size, limit) * 12) (:463-468),
// listX = X (input isBordered, EditBox.java:44), listY = (GuiH - 12) - 3 - min(size, limit) * 12 (:159, :465-466, anchorToBottom).
FString FMCCommandSuggest::Click(const FString& Value, int32 X, int32 MX, int32 MY, int32 GuiH, int32& OutCursor) const
{
	if (Items.Num() == 0) return Value;
	const int32 Limit = FMath::Min(Items.Num(), LineLimit);              // :468
	const int32 RW = RectW;                                              // width + 1 (:468), cached by Draw
	const int32 RY = GuiH - 12 - 3 - Limit * LineHeight;                 // :159, :465-466
	// Rect2i.contains (Rect2i.java:69-72): inclusive on both ends
	if (!(MX >= X && MX <= X + RW && MY >= RY && MY <= RY + Limit * LineHeight)) return Value; // :555-557
	const int32 Line = (MY - RY) / 12 + Offset;                          // :559, Java int division truncates toward zero; MY - RY >= 0 here
	if (Line >= 0 && Line < Items.Num())                                  // :560
	{
		Select(Line);                                                      // :561
		const FString NewValue = Apply(Value, OutCursor);                  // :644 setValue(suggestion.apply(...)), :646-647 setCursorPosition/HighlightPos(end)
		bTabCycles = true;                                                  // :650
		return NewValue;
	}
	return Value;                                                          // :565 click inside rect but outside the list still consumed
}

// SuggestionsList.mouseScrolled (CommandSuggestions.java:568-577): scroll only when the pointer is over the rect.
void FMCCommandSuggest::Scroll(int32 X, int32 MX, int32 MY, int32 GuiH, double Delta) const
{
	if (Items.Num() == 0) return;
	const int32 Limit = FMath::Min(Items.Num(), LineLimit); // :468
	const int32 RW = RectW;
	const int32 RY = GuiH - 12 - 3 - Limit * LineHeight;    // :159, :465-466
	if (MX >= X && MX <= X + RW && MY >= RY && MY <= RY + Limit * LineHeight) // Rect2i.contains (Rect2i.java:69-72)
		// :572 clamp((int)(offset - scroll), 0, max(size - limit, 0)); Java (int) truncates toward zero
		Offset = FMath::Clamp((int32)(Offset - Delta), 0, FMath::Max(Items.Num() - LineLimit, 0));
}

// SuggestionsList.extractRenderState (CommandSuggestions.java:476-546), chat configuration (ChatScreen.java:68).
// Every graphics call below becomes one FMCGuiList call in the same order.
void FMCCommandSuggest::Draw(FMCGuiList& L, int32 X, int32 GuiH, int32 MouseX, int32 MouseY) const
{
	const int32 Limit = FMath::Min(Items.Num(), LineLimit); // :477 min(suggestionList.size(), suggestionLineLimit)
	int32 MaxW = 0;
	for (const FString& S : Items) MaxW = FMath::Max(MaxW, L.WidthOf(MCPlainText(S))); // showSuggestions :152-156 maxSuggestionWidth over ALL suggestions
	const int32 RW = MaxW + 1;                              // :160 width, :468 rect width = width + 1
	const int32 RY = GuiH - 12 - 3 - Limit * LineHeight;    // :159 y = screen.height - 12 (anchorToBottom); :465-466 listY = y - 3 - min(size, limit) * 12
	RectW = RW;                                             // cached for Click/Scroll (:555, :571 rect tests)
	const bool bHasPrevious = Offset > 0;                   // :479
	const bool bHasNext = Items.Num() > Offset + Limit;     // :480
	const bool bLimited = bHasPrevious || bHasNext;         // :481
	const bool bMouseMoved = LastMouseX != MouseX || LastMouseY != MouseY; // :482-485
	LastMouseX = MouseX;                                    // :483-485
	LastMouseY = MouseY;

	if (bLimited)
	{
		L.Fill(X, RY - 1, X + RW, RY, FillColor);            // :487-488 top edge band
		L.Fill(X, RY + Limit * LineHeight, X + RW, RY + Limit * LineHeight + 1, FillColor); // :489-495 bottom edge band
		if (bHasPrevious)                                    // :496-502 dotted scroll indicator, every other pixel
			for (int32 Px = 0; Px < RW; ++Px)
				if (Px % 2 == 0) L.Fill(X + Px, RY - 1, X + Px + 1, RY, -1);
		if (bHasNext)                                        // :504-510
			for (int32 Px = 0; Px < RW; ++Px)
				if (Px % 2 == 0) L.Fill(X + Px, RY + Limit * LineHeight, X + Px + 1, RY + Limit * LineHeight + 1, -1);
	}

	bool bHovered = false;                                    // :513 hovered = false
	for (int32 I = 0; I < Limit; ++I)
	{
		if (!Items.IsValidIndex(I + Offset)) continue;       // guard a stale Offset; vanilla would throw IndexOutOfBounds (:516)
		L.Fill(X, RY + LineHeight * I, X + RW, RY + LineHeight * I + LineHeight, FillColor); // :517-519 row background
		// Hover test (:520-523): strict inequalities, unlike Rect2i.contains used by click/scroll
		if (MouseX > X && MouseX < X + RW && MouseY > RY + LineHeight * I && MouseY < RY + LineHeight * I + LineHeight)
		{
			if (bMouseMoved) Select(I + Offset);             // :524-526 hovering selects the row
			bHovered = true;                                 // :528
		}
		// :531-533 text at rect.x + 1, rect.y + 2 + 12*i; selected -256 (0xFFFFFF00), unselected -5592406 (0xFFAAAAAA); shadow default true (GuiGraphicsExtractor.java:285-287)
		L.String(MCPlainText(Items[I + Offset]), X + 1, RY + 2 + LineHeight * I, I + Offset == Current ? -256 : -5592406);
	}
	GMC_SuggestHovered = bHovered;                           // :513, :528 for the caller's tooltip (:536-541)
	// :536-541 tooltip for the hovered entry (setTooltipForNextFrame at the mouse) is drawn by the caller, which knows
	// the tooltip stack; :543-545 requestCursor(POINTING_HAND) inside rect.contains has no FMCGuiList equivalent (MCWidgets.cpp:45).
}