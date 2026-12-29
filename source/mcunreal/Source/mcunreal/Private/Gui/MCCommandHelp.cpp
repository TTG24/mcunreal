#include "Gui/MCCommandHelp.h"
#include "Gui/MCArgSuggest.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Player/MCOptions.h"

namespace
{
constexpr int32 LineH = 12, Red = 0xFF5555, Grey = 0xAAAAAA, Arguments[] = { 0x55FFFF, 0xFFFF55, 0x55FF55, 0xFF55FF, 0xFFAA00 };
int32 WordAt(const FString& S) { int32 I = S.Len(); while (I > 0 && !FChar::IsWhitespace(S[I - 1])) --I; return I; } FMCRichText Said(const FString& S, int32 Rgb) { FMCTextRun R; R.Text = S; R.bHasColor = true; R.Color = Rgb; return { R }; } bool Auto() { return GMCOptions.Get(TEXT("autoSuggestions")) != 0; }
}
int32 FMCCommandHelp::Slash() const { return Box->Value.StartsWith(TEXT("/")); }
bool FMCCommandHelp::IsCommand() const { return !bChat || Slash(); }
int32 FMCCommandHelp::Wide(const FString& S) const { return MCGui_Width(MCPlainText(S)); }
int32 FMCCommandHelp::Lines() const { return FMath::Min(Items.Num(), bChat ? 10 : 7); }
void FMCCommandHelp::Attach(FMCEditBox& To, UMCConnection* C, bool bInChat) { Box = &To; Conn = C; bChat = bInChat; Reset(); Box->Formatters.Add([this](const FString& T, int32 Offset) { return Ink(T, Offset); }); }
void FMCCommandHelp::Close() { bOpen = false; ++AskId; if (Box) Box->Suggestion.Empty(); }
void FMCCommandHelp::Reset() { Close(); Items.Reset(); Tips.Reset(); Notes.Reset(); Refusal.Empty(); bParsed = false; ++AskId; }
void FMCCommandHelp::Set(const FString& V) { Box->Value = V.Left(Box->MaxLength); Box->Cursor = Box->Highlight = Box->Value.Len(); Box->DisplayPos = 0; FString None; const bool bHad = Box->bFocused; Box->bFocused = true; Box->Key(1073741901 /* End */, false, false, None); Box->bFocused = bHad; }
void FMCCommandHelp::Read() { bParsed = IsCommand(); if (bParsed) GMC_ParseCommand(GMCCommandTree, Box->Value.Mid(Slash()), Parsed, Slash() != 0); }

void FMCCommandHelp::Look()
{
	Close(); Items.Reset(); Tips.Reset(); Read(); ++AskId; const FString Before = Box->Value.Left(Box->Cursor); if (IsCommand()) // what this side does not know the server is asked for
	{
		const bool bAsk = Box->Cursor >= Slash() && MCSugg_Local(Before, Box->Cursor, Parsed, *this); if (!bAsk) { if (Auto() && Box->Cursor >= Slash()) Show(false); } else if (Conn && Conn->IsInPlay()) { FMCWriter W; W.WriteVarInt(AskId); W.WriteUtf(Before, 32500); Conn->SendPlayPacket(MC264::PLAY_SB_COMMAND_SUGGESTION, W.Data); }
	}
	else if (!Box->Value.TrimStartAndEnd().IsEmpty()) { Start = WordAt(Before); Length = Before.Len() - Start; const FString Word = Before.Mid(Start).ToLower(); auto Add = [&](const FString& N) { if (MCSugg_Fits(Word, N.ToLower())) Items.AddUnique(N); }; for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) Add(E.Name); if (Conn) for (const FString& N : Conn->CustomChatCompletions) Add(N); Items.Sort(); Tips.SetNum(Items.Num()); }
	Note();
}
void FMCCommandHelp::Answer(FMCReader& R)
{
	const int32 Id = R.ReadVarInt(), S = R.ReadVarInt(), N = R.ReadVarInt(); if (!Box || Id != AskId || !IsCommand()) return; Start = S; Length = N; Items.Reset(); Tips.Reset(); for (int32 I = R.ReadVarInt(); I > 0 && R.Remaining() > 0; --I) { Items.Add(R.ReadUtf()); FMCRichText Tip; if (R.ReadBool()) { FNbtTag T; FMCNbt_ReadTag(R, T, true); Tip = MCHud_Text(T); } Tips.Add(MoveTemp(Tip)); } if (Auto()) Show(false); Note();
}
void FMCCommandHelp::Show(bool bSay) // those that begin with what was written come first
{
	if (!Items.Num()) return; const FString Before = Box->Value.Left(Box->Cursor), Word = Before.Mid(WordAt(Before)).ToLower(); struct FOne { FString Text; FMCRichText Tip; bool bLate; }; TArray<FOne> All; for (int32 I = 0; I < Items.Num(); ++I) All.Add({ Items[I], Tips[I], !Word.IsEmpty() && !Items[I].StartsWith(Word, ESearchCase::CaseSensitive) && !Items[I].StartsWith(TEXT("minecraft:") + Word, ESearchCase::CaseSensitive) });
	All.StableSort([](const FOne& A, const FOne& B) { return A.bLate < B.bLate; }); for (int32 I = 0; I < All.Num(); ++I) { Items[I] = All[I].Text; Tips[I] = All[I].Tip; } From = Box->Value; First = On = 0; bTurns = false; bOpen = true; Pick(0, bSay); Ghost(); UE_LOG(LogMCNoise, Log, TEXT("SUGGEST start %d n %d: %s"), Start, Items.Num(), *FString::Join(TArrayView<const FString>(Items.GetData(), FMath::Min(6, Items.Num())), TEXT("|")));
}
void FMCCommandHelp::Ghost() { const FString V = From.Left(Start) + Items[On] + From.Mid(Start + Length); Box->Suggestion = V.StartsWith(Box->Value, ESearchCase::CaseSensitive) ? V.Mid(Box->Value.Len()) : FString(); }
void FMCCommandHelp::Take() { Set(From.Left(Start) + Items[On] + From.Mid(Start + Length)); Box->Cursor = Box->Highlight = FMath::Min(Start + Items[On].Len(), Box->Value.Len()); Box->Suggestion.Empty(); bTurns = true; Read(); }
void FMCCommandHelp::Pick(int32 I, bool bSay)
{
	const int32 N = Items.Num(); On = (I % N + N) % N; First = FMath::Clamp(First, FMath::Max(0, On - Lines() + 1), On); if (!bSay) return; const FString At = LexToString(On + 1), Of = LexToString(N); GMCNarrator.SaySystemNow(Tips[On].Num() ? MCLang(TEXT("narration.suggestion.tooltip"), { At, Of, Items[On], MCTextString(Tips[On]) }) : MCLang(TEXT("narration.suggestion"), { At, Of, Items[On] }));
}

void FMCCommandHelp::Note()
{
	Notes.Reset(); const int32 End = Box->Value.Len(); const bool bAtEnd = Box->Cursor == End; if (bParsed) { if (bAtEnd && !Items.Num() && Parsed.bHasError) Notes.Add(Said(Parsed.Error, Red)); else if (Parsed.Usage.Num()) for (const FString& U : Parsed.Usage) Notes.Add(Said(U, Grey)); else if (bAtEnd && Parsed.StopPos + Slash() < End) Notes.Add(Said(GMC_Pointed(MCLang(Parsed.Nodes.Num() ? TEXT("command.unknown.argument") : TEXT("command.unknown.command")), Box->Value, Parsed.StopPos + Slash()), Red)); }
	if (Refusal.Len()) Notes.Add(Said(Refusal, Red));
}
FMCRichText FMCCommandHelp::Ink(const FString& Text, int32 Offset) const // grey, each argument in a colour of its own, and red from where it makes no sense
{
	FMCRichText Out; if (!bParsed) return Out; const int32 Bad = Parsed.StopPos + Slash(); constexpr uint8 IsArgument = 2; int32 Was = -1; for (int32 I = 0; I < Text.Len(); ++I)
	{
		const int32 At = I + Offset; int32 C = Grey, N = 0; if (At >= Bad) C = Red; else for (const FMCParseNode& P : Parsed.Nodes) if (P.Kind == IsArgument) { if (At >= P.Start + Slash() && At < P.End + Slash()) C = Arguments[N % UE_ARRAY_COUNT(Arguments)]; ++N; } if (C != Was) { FMCTextRun R; R.bHasColor = true; R.Color = C; Out.Add(R); Was = C; } Out.Last().Text.AppendChar(Text[I]);
	} return Out;
}

bool FMCCommandHelp::Key(const FKey& K, bool bShift)
{
	const bool bTab = K == EKeys::Tab; if (!bOpen) { if (bTab) Show(true); return bTab && (bChat || bOpen); } if (K == EKeys::Up || K == EKeys::Down) { Pick(On + (K == EKeys::Up ? -1 : 1), true); bTurns = false; Ghost(); return true; }
	if (bTab) { if (bTurns) Pick(On + (bShift ? -1 : 1), true); Take(); return true; } if (K == EKeys::Escape) { Close(); return true; } return false;
}
FIntRect FMCCommandHelp::Area() const
{
	int32 W = 0; for (const FString& S : Items) W = FMath::Max(W, Wide(S)); const int32 Room = Box->W - (Box->bBordered ? 8 : 0), At = Box->X + (Start > Box->Value.Len() ? 0 : Wide(Box->Value.Left(Start))), X = FMath::Clamp(At, 0, FMath::Max(Box->X + Room - W, 0)) - bChat, Tall = Lines() * LineH, Y = bChat ? H - LineH - 3 - Tall : 72; return FIntRect(X, Y, X + W + 1, Y + Tall);
}
bool FMCCommandHelp::Click(int32 Mx, int32 My) { if (!bOpen || !Area().Contains(FIntPoint(Mx, My))) return false; const int32 I = (My - Area().Min.Y) / LineH + First; if (Items.IsValidIndex(I)) { Pick(I, true); Take(); } return true; }
bool FMCCommandHelp::Wheel(int32 Mx, int32 My, double Delta) { if (!bOpen || !Area().Contains(FIntPoint(Mx, My))) return false; First = FMath::Clamp((int32)(First - Delta), 0, Items.Num() - Lines()); return true; }
void FMCCommandHelp::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My)
{
	H = GuiH; const int32 Back = bChat ? 0xD0000000 : 0x80000000; if (!bOpen) // no list: the notes
	{
		int32 W = 0; for (const FMCRichText& N : Notes) W = FMath::Max(W, L.WidthOf(N)); const int32 Word = WordAt(Box->Value.Left(Box->Cursor)), Room = Box->W - (Box->bBordered ? 8 : 0), X = !IsCommand() ? 0 : FMath::Clamp(Box->X + (Word >= Box->Value.Len() ? 0 : Wide(Box->Value.Left(Word))), 0, FMath::Max(Box->X + Room - W, 0)); int32 Y = bChat ? H - 27 : 72; for (const FMCRichText& N : Notes) { L.Fill(X - 1, Y, X + W + 1, Y + LineH, Back); L.String(N, X, Y + 2, -1); Y += bChat ? -LineH : LineH; } return;
	}
	const FIntRect A = Area(); const int32 N = Lines(); const FIntPoint M(Mx, My); const bool bMoved = M != Mouse, bIn = A.Contains(M); Mouse = M; const bool bUp = First > 0, bDown = Items.Num() > First + N; if (bUp || bDown) for (const bool bTop : { true, false }) { const int32 Y = bTop ? A.Min.Y - 1 : A.Max.Y; L.Fill(A.Min.X, Y, A.Max.X, Y + 1, Back); if (bTop ? bUp : bDown) for (int32 X = A.Min.X; X < A.Max.X; X += 2) L.Fill(X, Y, X + 1, Y + 1, -1); } // dots: there are more
	if (bIn) { const int32 I = (My - A.Min.Y) / LineH + First; if (bMoved && I != On) Pick(I, true); MCGui_RequestCursor(EMCCursor::PointingHand); } for (int32 I = 0; I < N; ++I) { const int32 Y = A.Min.Y + I * LineH; L.Fill(A.Min.X, Y, A.Max.X, Y + LineH, Back); L.String(MCPlainText(Items[First + I]), A.Min.X + 1, Y + 2, First + I == On ? 0xFFFFFF00 : 0xFFAAAAAA); } if (bIn && Tips[On].Num()) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, { Tips[On] });
}
