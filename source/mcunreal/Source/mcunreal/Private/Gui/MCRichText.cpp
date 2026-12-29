#include "Gui/MCRichText.h"
#include "Entity/MCSkins.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTextActs.h"
#include "Gui/MCTooltip.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Net/MCBuffer.h"
#include "Player/MCOptions.h"
THIRD_PARTY_INCLUDES_START
#include <unicode/ubidi.h>
#include <unicode/uchar.h>
#include <unicode/ushape.h>
#include <unicode/utf16.h>
THIRD_PARTY_INCLUDES_END

// ---- colours ----
struct FInk { TCHAR Code; const TCHAR* Name; int32 Rgb; };
static const FInk Inks[] = { { '0', TEXT("black"), 0x000000 }, { '1', TEXT("dark_blue"), 0x0000AA }, { '2', TEXT("dark_green"), 0x00AA00 }, { '3', TEXT("dark_aqua"), 0x00AAAA }, { '4', TEXT("dark_red"), 0xAA0000 }, { '5', TEXT("dark_purple"), 0xAA00AA }, { '6', TEXT("gold"), 0xFFAA00 }, { '7', TEXT("gray"), 0xAAAAAA },
	{ '8', TEXT("dark_gray"), 0x555555 }, { '9', TEXT("blue"), 0x5555FF }, { 'a', TEXT("green"), 0x55FF55 }, { 'b', TEXT("aqua"), 0x55FFFF }, { 'c', TEXT("red"), 0xFF5555 }, { 'd', TEXT("light_purple"), 0xFF55FF }, { 'e', TEXT("yellow"), 0xFFFF55 }, { 'f', TEXT("white"), 0xFFFFFF } };
bool MCTextColorParse(const FString& Color, int32& OutRgb)
{
	if (!Color.StartsWith(TEXT("#"))) { for (const FInk& I : Inks) if (Color == I.Name) { OutRgb = I.Rgb; return true; } return false; }
	int64 V = 0; if (Color.Len() < 2) return false; for (int32 I = 1; I < Color.Len(); ++I) { if (!FChar::IsHexDigit(Color[I])) return false; V = V * 16 + FParse::HexDigit(Color[I]); if (V > 0xFFFFFF) return false; } OutRgb = (int32)V; return true;
}
static bool FMCTextRun::* const Marks[] = { &FMCTextRun::bObfuscated, &FMCTextRun::bBold, &FMCTextRun::bStrikethrough, &FMCTextRun::bUnderlined, &FMCTextRun::bItalic }; // codes k to o
constexpr TCHAR Sign = 0x00A7;
static bool IsCode(TCHAR C) { C = FChar::ToLower(C); return FChar::IsHexDigit(C) || (C >= 'k' && C <= 'o') || C == 'r'; }
FMCRichText MCRichText_FromLegacy(const FString& S, const FMCTextRun& Base)
{
	FMCRichText Out; FMCTextRun Now = Base; Now.Text.Reset(); auto Shut = [&] { if (Now.Text.Len()) Out.Add(Now); Now.Text.Reset(); };
	for (int32 I = 0; I < S.Len(); ++I)
	{
		const TCHAR C = S[I]; const bool bMore = I + 1 < S.Len();
		if (C == Sign) { if (!bMore) break; const TCHAR Code = FChar::ToLower(S[++I]); if (!IsCode(Code)) continue; Shut(); if (Code >= 'k' && Code <= 'o') { Now.*Marks[Code - 'k'] = true; continue; } const FString None; Now = Base; Now.Text = None; for (const FInk& Ink : Inks) if (Ink.Code == Code) { for (auto M : Marks) Now.*M = false; Now.bHasColor = true; Now.Color = Ink.Rgb; } continue; }
		const bool bHigh = C >= 0xD800 && C < 0xDC00, bLow = C >= 0xDC00 && C < 0xE000; if (bHigh && bMore && S[I + 1] >= 0xDC00 && S[I + 1] < 0xE000) { Now.Text += C; Now.Text += S[++I]; } else Now.Text += bHigh || bLow ? (TCHAR)0xFFFD : C; // half a character is none
	}
	Shut(); return Out;
}

// ---- a pattern and what goes into it ----
FMCRichText MCText_Fill(const FString& Pattern, const TArray<FMCRichText>& Args, const FMCTextRun& Look)
{
	FMCRichText Out; FMCTextRun Words = Look; Words.Text.Reset(); auto Shut = [&] { if (Words.Text.Len()) Out.Add(Words); Words.Text.Reset(); }; int32 Next = 0; const TCHAR* P = *Pattern;
	for (; *P; ++P)
	{
		if (*P != '%') { Words.Text += *P; continue; } if (P[1] == '%') { Words.Text += *++P; continue; } int32 Which = 0; const TCHAR* Q = P + 1; while (FChar::IsDigit(*Q)) Which = Which * 10 + *Q++ - '0'; if (*Q == '$' && Q > P + 1) ++Q; else if (Q > P + 1) Q = P; const int32 I = Which ? Which - 1 : Next++;
		if (*Q != 's' || !Args.IsValidIndex(I)) { Words.Text = Pattern; return { Words }; } Shut(); Out.Append(Args[I]); P = Q;
	}
	Shut(); return Out;
}

// ---- the texts of the server ----
namespace
{
const FString* Str(const FNbtTag* T) { return T && T->Type == ENbtType::String ? &T->Str : nullptr; }
FString NumberOf(const FNbtTag& T)
{
	switch (T.Type) { case ENbtType::Byte: return FString::FromInt(T.B); case ENbtType::Short: return FString::FromInt(T.S); case ENbtType::Int: return FString::FromInt(T.I); case ENbtType::Long: return LexToString(T.L); case ENbtType::Float: case ENbtType::Double: return FString::SanitizeFloat(T.Type == ENbtType::Float ? T.F : T.D, 1); default: return FString(); }
}
FString Uuid(const FNbtTag& T) { FGuid G; if (T.Type == ENbtType::IntArray && T.IntArray.Num() == 4) G = FGuid(T.IntArray[0], T.IntArray[1], T.IntArray[2], T.IntArray[3]); else if (!Str(&T) || !FGuid::ParseExact(T.Str, EGuidFormats::DigitsWithHyphens, G)) return FString(); return G.ToString(EGuidFormats::DigitsWithHyphensLower); }

struct FTextReader
{
	static constexpr int32 Deepest = 16; bool bNoCodes = false; FMCRichText Out;
	void Put(const FString& Words, const FMCTextRun& Look)
	{
		FMCTextRun R = Look; R.Text = Words; if (bNoCodes) { R.Text.Reset(); for (int32 I = 0; I < Words.Len(); ++I) if (Words[I] == Sign && I + 1 < Words.Len() && IsCode(Words[I + 1])) ++I; else R.Text += Words[I]; }
		int32 At; if (R.Text.FindChar(Sign, At)) Out.Append(MCRichText_FromLegacy(R.Text, R)); else if (R.Text.Len()) Out.Add(MoveTemp(R));
	}
	FMCRichText Part(const FNbtTag& T, const FMCTextRun& Look, int32 Depth) const { FTextReader Inner; Inner.bNoCodes = bNoCodes; Inner.Read(T, Look, Depth); return Inner.Out; }

	bool Click(const FNbtTag& T, FMCTextActs& A) const
	{
		using K = FMCTextActs; struct FWay { const TCHAR* Name; uint8 Click; const TCHAR* Key; }; static const FWay Ways[] = { { TEXT("run_command"), K::Run, TEXT("command") }, { TEXT("suggest_command"), K::Suggest, TEXT("command") }, { TEXT("open_url"), K::OpenUrl, TEXT("url") }, { TEXT("copy_to_clipboard"), K::Copy, TEXT("value") }, { TEXT("custom"), K::Custom, TEXT("id") }, { TEXT("show_dialog"), K::ShowDialog, TEXT("dialog") }, { TEXT("change_page"), K::ToPage, TEXT("page") } };
		const FString* Name = Str(T.Find(TEXT("action"))); const FWay* W = Name ? Algo::FindByPredicate(Ways, [Name](const FWay& X) { return *Name == X.Name; }) : nullptr; const FNbtTag* V = W ? T.Find(W->Key) : nullptr; if (!V) return false;
		if (W->Click == K::ToPage) { if (V->Type != ENbtType::Int || V->I < 1) return false; A.Page = V->I; } else if (W->Click == K::ShowDialog) { if (V->Type != ENbtType::String && V->Type != ENbtType::Compound) return false; A.Data = *V; A.bData = true; }
		else { const FString* Words = Str(V); if (!Words || (W->Click == K::OpenUrl && !Words->StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) && !Words->StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))) return false; A.Target = *Words; A.bData = false; if (const FNbtTag* More = W->Click == K::Custom ? T.Find(TEXT("payload")) : nullptr) { A.Data = *More; A.bData = true; } }
		A.Click = W->Click; return true;
	}
	void Hover(const FNbtTag& T, FMCTextActs& A, int32 Depth) const
	{
		const FString *Name = Str(T.Find(TEXT("action"))), *Id = Str(T.Find(TEXT("id"))); if (!Name) return; if (const FNbtTag* V = *Name == TEXT("show_text") ? T.Find(TEXT("value")) : nullptr) { A.Said = Part(*V, FMCTextRun(), Depth + 1); A.Hover = A.Said.Num() ? FMCTextActs::Words : FMCTextActs::Silent; return; } if (!Id) return;
		if (*Name == TEXT("show_item")) { const FNbtTag *N = T.Find(TEXT("count")), *Parts = T.Find(TEXT("components")); A.Count = N && N->Type == ENbtType::Int ? N->I : 1; if (A.Count < 1 || A.Count > 99) return; A.Thing = *Id; A.Parts = Parts ? *Parts : FNbtTag(); A.Hover = FMCTextActs::Item; }
		else if (const FNbtTag* U = *Name == TEXT("show_entity") ? T.Find(TEXT("uuid")) : nullptr) { A.Uuid = Uuid(*U); if (A.Uuid.IsEmpty()) return; const FNbtTag* Called = T.Find(TEXT("name")); A.Thing = *Id; A.Said = Called ? Part(*Called, FMCTextRun(), Depth + 1) : FMCRichText(); A.Hover = FMCTextActs::Entity; }
	}
	void Style(const FNbtTag& T, FMCTextRun& Look, int32 Depth) const // what is not said stays as it was around it
	{
		if (const FString* C = Str(T.Find(TEXT("color")))) if (int32 Rgb; MCTextColorParse(*C, Rgb)) { Look.bHasColor = true; Look.Color = Rgb; } if (const FString* F = Str(T.Find(TEXT("font")))) if (const int32 Font = MCGui_PackFontResolve(*F); Font >= 0) Look.Font = (uint8)Font; if (const FNbtTag* S = T.Find(TEXT("shadow_color")); S && S->Type == ENbtType::Int) { Look.bHasShadowColor = true; Look.ShadowColor = S->I; }
		static const TCHAR* const Names[] = { TEXT("obfuscated"), TEXT("bold"), TEXT("strikethrough"), TEXT("underlined"), TEXT("italic") }; for (int32 I = 0; I < 5; ++I) if (const FNbtTag* B = T.Find(Names[I]); B && B->Type == ENbtType::Byte) Look.*Marks[I] = B->B != 0;
		const FNbtTag *On = T.Find(TEXT("click_event")), *Over = T.Find(TEXT("hover_event")); const FString* In = Str(T.Find(TEXT("insertion"))); if (!On && !Over && !In) return; const TSharedRef<FMCTextActs> A = MakeShared<FMCTextActs>(); if (Look.Acts) *A = *Look.Acts;
		if (On && On->Type == ENbtType::Compound) Click(*On, *A); if (Over && Over->Type == ENbtType::Compound) Hover(*Over, *A, Depth); if (In) { A->Insertion = *In; A->bInserts = true; } Look.Acts = A;
	}
	bool Picture(const FNbtTag& T, const FMCTextRun& Look, int32 Depth) // a head or a sprite between the letters
	{
		const FNbtTag* Kind = T.Find(TEXT("object")); const FNbtTag& In = Kind && Kind->Type == ENbtType::Compound ? *Kind : T; const FString* Said = Str(In.Find(TEXT("object"))); const FNbtTag *Who = In.Find(TEXT("player")), *Hat = In.Find(TEXT("hat")); const FString *What = Str(In.Find(TEXT("sprite"))), *From = Str(In.Find(TEXT("atlas"))); const bool bHead = Said ? *Said == TEXT("player") : Who != nullptr, bSprite = Said ? *Said == TEXT("atlas") : !bHead && What; if (!bHead && !bSprite) return Said != nullptr;
		auto Bare = [](FString S) { S.RemoveFromStart(TEXT("minecraft:")); return S; }; FString Atlas = From ? *From : FString(TEXT("blocks")), Else; FMCTextRun Mark = Look; if (int32 At; Atlas.FindChar(':', At)) Atlas = Atlas.Mid(At + 1);
		if (FMCProfile P; bHead && Who && P.Read(*Who)) Mark.Text = FString::Printf(TEXT("\uFFFCP|%s|%d"), *MCSkin_Head(P), !Hat || Hat->Type != ENbtType::Byte || Hat->B); else if (bSprite && What && What->Len()) Mark.Text = FString::Printf(TEXT("\uFFFCA|%s|%s"), *Atlas, **What); if (Mark.Text.Len()) { Out.Add(MoveTemp(Mark)); return true; }
		if (const FNbtTag* Instead = T.Find(TEXT("fallback"))) { Read(*Instead, Look, Depth + 1); return true; } if (bHead) { const FString* Name = !Who ? nullptr : Str(Who) ? Str(Who) : Who->Type == ENbtType::Compound ? Str(Who->Find(TEXT("name"))) : nullptr; Else = Name ? FString::Printf(TEXT("[%s head]"), **Name) : FString(TEXT("[unknown player head]")); }
		else Else = !From || Atlas == TEXT("blocks") ? TEXT("[") + Bare(What ? *What : FString()) + TEXT("]") : FString::Printf(TEXT("[%s@%s]"), *Bare(What ? *What : FString()), *Bare(*From)); Put(Else, Look); return true;
	}
	void Contents(const FNbtTag& T, const FMCTextRun& Look, int32 Depth)
	{
		if (T.Type != ENbtType::Compound) { if (Str(&T)) Put(T.Str, Look); return; } if (const FString* S = Str(T.Find(TEXT("text")))) { Put(*S, Look); return; }
		if (const FString* Key = Str(T.Find(TEXT("translate"))))
		{
			FString Pattern = MCLang(**Key); if (const FString* Else = Str(T.Find(TEXT("fallback"))); Else && Pattern == *Key) Pattern = *Else; TArray<FMCRichText> Args; if (const FNbtTag* With = T.Find(TEXT("with")); With && With->Type == ENbtType::List) for (const TUniquePtr<FNbtTag>& A : With->List) if (A) Args.Add(Part(*A, Look, Depth + 1)); for (const FMCTextRun& R : MCText_Fill(Pattern, Args, Look)) if (R.Text.Contains(TEXT("\u00A7"))) Put(R.Text, R); else Out.Add(R); return;
		}
		if (const FString* Key = Str(T.Find(TEXT("keybind")))) { const FMCKeyMapping* K = GMCOptions.FindKey(*Key); Put(K && K->Key.Len() ? MCKey_Say(K->Key) : MCLang(**Key), Look); return; }
		if (T.Find(TEXT("score")) || T.Find(TEXT("nbt"))) return; if (const FString* S = Str(T.Find(TEXT("selector")))) { Put(*S, Look); return; } Picture(T, Look, Depth);
	}
	void Read(const FNbtTag& T, const FMCTextRun& Look, int32 Depth)
	{
		if (Depth > Deepest) return; if (T.Type == ENbtType::List) { for (const TUniquePtr<FNbtTag>& E : T.List) if (E) Read(*E, Look, Depth + 1); return; } if (T.Type != ENbtType::Compound) { Put(Str(&T) ? T.Str : NumberOf(T), Look); return; }
		FMCTextRun Mine = Look; Style(T, Mine, Depth); const FNbtTag *In = T.Find(TEXT("contents")), *More = T.Find(TEXT("extra")); Contents(In ? *In : T, Mine, Depth); if (More) Read(*More, Mine, Depth + 1);
	}
};
}
FMCRichText MCText_Read(const FNbtTag& Tag, bool bNoCodes) { FTextReader R; R.bNoCodes = bNoCodes; R.Read(Tag, FMCTextRun(), 0); return MoveTemp(R.Out); }

// ---- the order of the letters ----
bool MCText_NeedsBidi(const FString& S)
{
	if (MCLang_RightToLeft()) return !S.IsEmpty(); // a line without letters is laid out from the right then
	for (const TCHAR T : S) { const uint32 C = (uint16)T; if (C >= 0x590 && (C < 0x900 || C == 0x200F || C == 0x202B || C == 0x202E || C == 0x2067 || (C >= 0xD802 && C <= 0xD803) || (C >= 0xD83A && C <= 0xD83B) || (C >= 0xFB1D && C < 0xFE00) || (C >= 0xFE70 && C < 0xFF00))) return true; }
	return false; // nothing in it reads right to left: the visual order is the written order
}

void MCText_VisualOrder(const FString& Logical, TFunctionRef<void(uint32, int32)> Fn)
{
	static_assert(sizeof(TCHAR) == sizeof(UChar), "TCHAR is UTF-16"); TArray<UChar> T; UErrorCode E = U_ZERO_ERROR; T.SetNumZeroed(Logical.Len() + 1);
	int32 N = u_shapeArabic((const UChar*)*Logical, Logical.Len(), T.GetData(), T.Num(), U_SHAPE_LETTERS_SHAPE, &E); // lam + alef become one character, so the line may get shorter
	if (U_FAILURE(E)) { N = Logical.Len(); FMemory::Memcpy(T.GetData(), *Logical, N * sizeof(UChar)); } // shape(): the text itself on an exception
	// The C library also joins the letters of Persian and Urdu (page FB50), the Java one leaves those as they are: back to the letter, unless the line itself held the joined form.
	static const TMap<UChar, UChar> Plain = { {0xfb50, 0x671}, {0xfb51, 0x671}, {0xfb52, 0x67b}, {0xfb53, 0x67b}, {0xfb54, 0x67b}, {0xfb55, 0x67b}, {0xfb56, 0x67e}, {0xfb57, 0x67e}, {0xfb58, 0x67e}, {0xfb59, 0x67e}, {0xfb5a, 0x680}, {0xfb5b, 0x680}, {0xfb5c, 0x680}, {0xfb5d, 0x680}, {0xfb5e, 0x67a}, {0xfb5f, 0x67a}, {0xfb60, 0x67a}, {0xfb61, 0x67a}, {0xfb62, 0x67f}, {0xfb63, 0x67f}, {0xfb64, 0x67f}, {0xfb65, 0x67f}, {0xfb66, 0x679}, {0xfb67, 0x679}, {0xfb68, 0x679}, {0xfb69, 0x679}, {0xfb6a, 0x6a4}, {0xfb6b, 0x6a4}, {0xfb6c, 0x6a4}, {0xfb6d, 0x6a4}, {0xfb6e, 0x6a6}, {0xfb6f, 0x6a6}, {0xfb70, 0x6a6}, {0xfb71, 0x6a6}, {0xfb72, 0x684}, {0xfb73, 0x684}, {0xfb74, 0x684}, {0xfb75, 0x684}, {0xfb76, 0x683}, {0xfb77, 0x683}, {0xfb78, 0x683}, {0xfb79, 0x683}, {0xfb7a, 0x686}, {0xfb7b, 0x686}, {0xfb7c, 0x686}, {0xfb7d, 0x686}, {0xfb7e, 0x687}, {0xfb7f, 0x687}, {0xfb80, 0x687}, {0xfb81, 0x687}, {0xfb82, 0x68d}, {0xfb83, 0x68d}, {0xfb84, 0x68c}, {0xfb85, 0x68c}, {0xfb86, 0x68e}, {0xfb87, 0x68e}, {0xfb88, 0x688}, {0xfb89, 0x688}, {0xfb8a, 0x698}, {0xfb8b, 0x698}, {0xfb8c, 0x691}, {0xfb8d, 0x691}, {0xfb8e, 0x6a9}, {0xfb8f, 0x6a9}, {0xfb90, 0x6a9}, {0xfb91, 0x6a9}, {0xfb92, 0x6af}, {0xfb93, 0x6af}, {0xfb94, 0x6af}, {0xfb95, 0x6af}, {0xfb96, 0x6b3}, {0xfb97, 0x6b3}, {0xfb98, 0x6b3}, {0xfb99, 0x6b3}, {0xfb9a, 0x6b1}, {0xfb9b, 0x6b1}, {0xfb9c, 0x6b1}, {0xfb9d, 0x6b1}, {0xfb9e, 0x6ba}, {0xfb9f, 0x6ba}, {0xfba0, 0x6bb}, {0xfba1, 0x6bb}, {0xfba2, 0x6bb}, {0xfba3, 0x6bb}, {0xfba4, 0x6c0}, {0xfba5, 0x6c0}, {0xfba6, 0x6c1}, {0xfba7, 0x6c1}, {0xfba8, 0x6c1}, {0xfba9, 0x6c1}, {0xfbaa, 0x6be}, {0xfbab, 0x6be}, {0xfbac, 0x6be}, {0xfbad, 0x6be}, {0xfbae, 0x6d2}, {0xfbaf, 0x6d2}, {0xfbb0, 0x6d3}, {0xfbb1, 0x6d3}, {0xfbd3, 0x6ad}, {0xfbd4, 0x6ad}, {0xfbd5, 0x6ad}, {0xfbd6, 0x6ad}, {0xfbd7, 0x6c7}, {0xfbd8, 0x6c7}, {0xfbd9, 0x6c6}, {0xfbda, 0x6c6}, {0xfbdb, 0x6c8}, {0xfbdc, 0x6c8}, {0xfbde, 0x6cb}, {0xfbdf, 0x6cb}, {0xfbe0, 0x6c5}, {0xfbe1, 0x6c5}, {0xfbe2, 0x6c9}, {0xfbe3, 0x6c9}, {0xfbe4, 0x6d0}, {0xfbe5, 0x6d0}, {0xfbe6, 0x6d0}, {0xfbe7, 0x6d0}, {0xfbe8, 0x649}, {0xfbe9, 0x649}, {0xfbfc, 0x6cc}, {0xfbfd, 0x6cc}, {0xfbfe, 0x6cc}, {0xfbff, 0x6cc} };
	for (int32 i = 0; i < N; ++i) if (T[i] >= 0xFB50 && T[i] < 0xFC00) { int32 At; if (const UChar* C = Plain.Find(T[i]); C && !Logical.FindChar((TCHAR)T[i], At)) T[i] = *C; }
	E = U_ZERO_ERROR; UBiDi* B = ubidi_open(); ubidi_setPara(B, T.GetData(), N, MCLang_RightToLeft() ? UBIDI_DEFAULT_RTL : UBIDI_DEFAULT_LTR, /* 127 or 126, the first letter decides */ nullptr, &E); const int32 Runs = U_SUCCESS(E) ? ubidi_countRuns(B, &E) : 0;
	for (int32 r = 0; r < Runs; ++r)
	{
		int32 S = 0, Len = 0; const bool bRtl = ubidi_getVisualRun(B, r, &S, &Len) == UBIDI_RTL; const int32 End = S + Len;
		if (!bRtl) { for (int32 i = S; i < End;) { const int32 At = i; UChar32 C; U16_NEXT(T.GetData(), i, End, C); Fn((uint32)C, At); } }
		else for (int32 i = End; i > S;) { UChar32 C; U16_PREV(T.GetData(), S, i, C); Fn((uint32)u_charMirror(C), i); }
	}
	ubidi_close(B);
}

static FAutoConsoleCommand MCTestBidiCmd(TEXT("mc.test.bidi"), TEXT("mc.test.bidi HEX ...: logs the characters of a line in the order they are drawn"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	FString S, Out; for (const FString& X : A) S.AppendChar((TCHAR)FParse::HexNumber(*X)); MCText_VisualOrder(S, [&](uint32 C, int32 At) { Out += FString::Printf(TEXT(" %x:%d"), C, At); }); UE_LOG(LogMCUnreal, Log, TEXT("BIDI%s"), *Out);
}));

FMCRichText MCText_Visual(const FMCRichText& T)
{
	bool bAny = false; for (const FMCTextRun& R : T) bAny |= MCText_NeedsBidi(R.Text); if (!bAny) return T;
	FString S; TArray<int32> Own; for (int32 r = 0; r < T.Num(); ++r) for (const TCHAR C : T[r].Text) { S.AppendChar(C); Own.Add(r); }
	FMCRichText Out; int32 Last = -1;
	MCText_VisualOrder(S, [&](uint32 C, int32 At) { const int32 R = Own[FMath::Clamp(At, 0, Own.Num() - 1)]; if (R != Last) { FMCTextRun N = T[R]; N.Text.Empty(); Out.Add(MoveTemp(N)); Last = R; } if (C < 0x10000) Out.Last().Text.AppendChar((TCHAR)C); else { Out.Last().Text.AppendChar((TCHAR)(0xD800 + ((C - 0x10000) >> 10))); Out.Last().Text.AppendChar((TCHAR)(0xDC00 + (C & 0x3FF))); } });
	return Out;
}
