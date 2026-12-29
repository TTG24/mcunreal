// MCCommandParse.cpp — Q285 step 2: brigadier CommandDispatcher.parse port against GMCCommandTree.
// Cites: m264/net/minecraft/commands/BrigadierExceptions.java (exception keys), m264 argument
// classes under commands/arguments/, c264 CommandSuggestions.java (client wiring),
// MCCommandTree.h (wire model). brigadier itself is not in mc264src: algorithm cites name the
// brigadier class (CommandDispatcher.parse, StringReader, CommandSyntaxException).
#include "Gui/MCCommandParse.h"
#include "Gui/MCTooltip.h" // MCLang en_us table (Gui/MCTooltip.h:28); missing key -> key itself (:26-28)
#include "MCUnreal.h"      // LogMCUnreal
#include "HAL/ConsoleManager.h" // FAutoConsoleCommand for mc.test.cmdparse
#include "Internationalization/Regex.h" // FRegexMatcher for the pattern argument (PatternStringArgument.java:38-52)

// Component.translatable(key, args): each %s takes the next arg in order (MCLangArgs verbatim, MCStatsScreen.cpp:13-23).
static FString MCLangArgs(const TCHAR* Key, const TArray<FString>& Args)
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

// getExceptionMessage (CommandSuggestions.java:279-285) with brigadier CommandSyntaxException.getContext(): "..." when the cursor is
// past 10, then up to 10 characters before the cursor, then "<--[HERE]" (the same text the server prints).
FString GMC_ExceptionText(const FString& Msg, const FString& Input, int32 Cursor)
{
	const int32 C = FMath::Clamp(Cursor, 0, Input.Len()), From = FMath::Max(0, C - 10);
	return MCLangArgs(TEXT("command.context.parse_error"), { Msg, FString::FromInt(Cursor), (C > 10 ? FString(TEXT("...")) : FString()) + Input.Mid(From, C - From) + TEXT("<--[HERE]") });
}

// --- StringReader port (com.mojang.brigadier.StringReader) ---

// StringReader.skipWhitespace: only ' ' counts (brigadier).
void FMCParseReader::SkipWhitespace()
{
	while (CanRead() && Peek() == TEXT(' ')) Skip();
}

// StringReader.readUnquotedString: while canRead && peek != ' ' (brigadier).
bool FMCParseReader::IsUnquotedChar(TCHAR C) // StringReader.isAllowedInUnquotedString
{
	return (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('a') && C <= TEXT('z')) || C == TEXT('_') || C == TEXT('-') || C == TEXT('.') || C == TEXT('+');
}

FString FMCParseReader::ReadUnquotedString()
{
	const int32 Start = Cursor;
	while (CanRead() && IsUnquotedChar(Peek())) Skip();
	return Input->Mid(Start, Cursor - Start);
}

FString FMCParseReader::ReadUntilSpace()
{
	const int32 Start = Cursor;
	while (CanRead() && Peek() != TEXT(' ')) Skip();
	return Input->Mid(Start, Cursor - Start);
}

// StringReader.readString: peek '"' or '\'' -> readQuotedString, else readUnquotedString (brigadier).
FString FMCParseReader::ReadString()
{
	const TCHAR C = Peek();
	if (C == TEXT('"') || C == TEXT('\''))
	{
		FString Out;
		ReadQuotedString(Out); // unterminated: Fail set, Out partial
		return Out;
	}
	return ReadUnquotedString();
}

// StringReader.readQuotedString: opening quote consumed here; '\' escapes the next char;
// unterminated -> READER_EXPECTED_END_OF_QUOTE "parsing.quote.expected.end"
// (BrigadierExceptions.java:40-42). Returns false on unterminated.
bool FMCParseReader::ReadQuotedString(FString& Out)
{
	const TCHAR Quote = Read();
	bool bEscaped = false;
	while (CanRead())
	{
		const TCHAR C = Read();
		if (bEscaped) { Out.AppendChar(C); bEscaped = false; }
		else if (C == TEXT('\\')) bEscaped = true;
		else if (C == Quote) return true;
		else Out.AppendChar(C);
	}
	Fail(MCLang(TEXT("parsing.quote.expected.end")));
	return false;
}

// StringReader.readInt: optional '-' then digits; no digits -> READER_EXPECTED_INT
// "parsing.int.expected" (BrigadierExceptions.java:49-52), cursor reset to start.
int32 FMCParseReader::ReadInt()
{
	const int32 Start = Cursor;
	const bool bNeg = Peek() == TEXT('-');
	if (bNeg) Skip();
	int32 Value = 0;
	bool bAny = false;
	while (CanRead() && FChar::IsDigit(Peek())) { Value = Value * 10 + int32(Peek()) - TEXT('0'); Skip(); bAny = true; }
	if (!bAny) { SetCursor(Start); Fail(MCLang(TEXT("parsing.int.expected"))); return 0; }
	return bNeg ? -Value : Value;
}

// StringReader.readLong: same shape as readInt, 64-bit (BrigadierExceptions.java:53-56).
int64 FMCParseReader::ReadLong()
{
	const int32 Start = Cursor;
	const bool bNeg = Peek() == TEXT('-');
	if (bNeg) Skip();
	int64 Value = 0;
	bool bAny = false;
	while (CanRead() && FChar::IsDigit(Peek())) { Value = Value * 10 + int64(Peek()) - TEXT('0'); Skip(); bAny = true; }
	if (!bAny) { SetCursor(Start); Fail(MCLang(TEXT("parsing.long.expected"))); return 0; }
	return bNeg ? -Value : Value;
}

// Java Double.parseDouble / Float.parseFloat shape over the scanned charset [0-9+-+.eE]: optional
// sign, significand (at least one digit, at most one '.'), optional [eE][+-]?digits exponent.
// FString::ToDouble/ToFloat/ToInt32/ToInt64 do not exist on UE 5.9 FString (checked against
// UnrealString.h.inl), so validity is gated here and the value comes from FCString::Atod/Atof/
// Atoi/Atoi64, which parse exactly this shape.
static bool GMC_IsDoubleText(const FString& S)
{
	int32 Idx = 0;
	if (Idx < S.Len() && (S[Idx] == TEXT('-') || S[Idx] == TEXT('+'))) ++Idx;
	int32 Digits = 0;
	bool bHasDot = false;
	while (Idx < S.Len() && (FChar::IsDigit(S[Idx]) || S[Idx] == TEXT('.')))
	{
		if (S[Idx] == TEXT('.')) { if (bHasDot) return false; bHasDot = true; }
		else ++Digits;
		++Idx;
	}
	if (Digits == 0) return false;
	if (Idx < S.Len() && (S[Idx] == TEXT('e') || S[Idx] == TEXT('E')))
	{
		++Idx;
		if (Idx < S.Len() && (S[Idx] == TEXT('-') || S[Idx] == TEXT('+'))) ++Idx;
		int32 ExpDigits = 0;
		while (Idx < S.Len() && FChar::IsDigit(S[Idx])) { ++ExpDigits; ++Idx; }
		if (ExpDigits == 0) return false;
	}
	return Idx == S.Len();
}

// DoubleArgumentType scan set: digits + '-' + '+' + '.' (brigadier DoubleArgumentType.isAllowedDoubleChar,
// ported from memory) plus 'e'/'E' for exponent notation. Parse failure -> READER_INVALID_DOUBLE
// with the scanned string, cursor reset (BrigadierExceptions.java:57-59); empty scan ->
// READER_EXPECTED_DOUBLE (:60).
double FMCParseReader::ReadDouble()
{
	const int32 Start = Cursor;
	FString Scanned;
	while (CanRead())
	{
		const TCHAR C = Peek();
		if ((C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('-') || C == TEXT('+') || C == TEXT('.') || C == TEXT('e') || C == TEXT('E'))
		{
			Scanned.AppendChar(C);
			Skip();
		}
		else break;
	}
	if (Scanned.IsEmpty()) { SetCursor(Start); Fail(MCLang(TEXT("parsing.double.expected"))); return 0.0; }
	double D;
	if (!GMC_IsDoubleText(Scanned)) { SetCursor(Start); Fail(MCLangArgs(TEXT("parsing.double.invalid"), { Scanned })); return 0.0; }
	D = FCString::Atod(*Scanned);
	return D;
}

// Float mirror of ReadDouble (BrigadierExceptions.java:61-64).
float FMCParseReader::ReadFloat()
{
	const int32 Start = Cursor;
	FString Scanned;
	while (CanRead())
	{
		const TCHAR C = Peek();
		if ((C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('-') || C == TEXT('+') || C == TEXT('.') || C == TEXT('e') || C == TEXT('E'))
		{
			Scanned.AppendChar(C);
			Skip();
		}
		else break;
	}
	if (Scanned.IsEmpty()) { SetCursor(Start); Fail(MCLang(TEXT("parsing.float.expected"))); return 0.0f; }
	float F;
	if (!GMC_IsDoubleText(Scanned)) { SetCursor(Start); Fail(MCLangArgs(TEXT("parsing.float.invalid"), { Scanned })); return 0.0f; }
	F = FCString::Atof(*Scanned);
	return F;
}

// BoolArgumentType.bool() (BooleanArgument.java:12 wraps brigadier BoolArgumentType): word read,
// "true"/"false" else READER_INVALID_BOOL(word) (BrigadierExceptions.java:46-48); empty ->
// READER_EXPECTED_BOOL (:65).
bool FMCParseReader::ReadBool()
{
	const FString Word = ReadUnquotedString();
	if (Word.IsEmpty()) { Fail(MCLang(TEXT("parsing.bool.expected"))); return false; }
	if (Word == TEXT("true")) return true;
	if (Word == TEXT("false")) return false;
	Fail(MCLangArgs(TEXT("parsing.bool.invalid"), { Word }));
	return false;
}

// --- shared extent helpers ---

// Identifier.isAllowedInIdentifier (Identifier.java:226-228).
static bool GMC_IsIdentifierChar(TCHAR C)
{
	return (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('z')) || C == TEXT('_') || C == TEXT(':') || C == TEXT('/') || C == TEXT('.') || C == TEXT('-');
}

// Identifier.read: readGreedy scan (Identifier.java:189-197) then parse; failure -> setCursor(start)
// + ERROR_INVALID "argument.id.invalid" (Identifier.java:21, :199-209). Registry existence lookup
// skipped client-side: no holder getters here; the read extent is identical.
static bool GMC_ReadIdentifier(FMCParseReader& R)
{
	const int32 Start = R.GetCursor();
	while (R.CanRead() && GMC_IsIdentifierChar(R.Peek())) R.Skip();
	if (R.GetCursor() == Start) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.id.invalid"))); return false; }
	return true;
}

// Balanced [..]/ {..} extent honouring quoted strings; false = unterminated.
static bool GMC_SkipBalanced(FMCParseReader& R, TCHAR Open, TCHAR Close)
{
	R.Skip(); // opening bracket
	int32 Depth = 1;
	while (R.CanRead())
	{
		const TCHAR C = R.Peek();
		if (C == TEXT('"') || C == TEXT('\''))
		{
			FString Str;
			R.ReadQuotedString(Str);
			if (R.Failed()) return false;
			continue;
		}
		R.Skip();
		if (C == Open) ++Depth;
		else if (C == Close && --Depth == 0) return true;
	}
	return false;
}

// SNBT name stop chars for bare words: NbtPathArgument readUnquotedName set (NbtPathArgument.java
// parseNode default branch): chars not in ' "'\''[].{}' plus ' ' end.
static bool GMC_IsSnbtNameChar(TCHAR C)
{
	return C != TEXT(' ') && C != TEXT('"') && C != TEXT('\'') && C != TEXT('[') && C != TEXT(']') && C != TEXT('.') && C != TEXT('{') && C != TEXT('}');
}

// SNBT/JSON value extent for component/style/nbt/predicate arguments (m264 ComponentArgument.java:16-17,
// StyleArgument.java:12-13, NbtTagArgument.java:10-11 ParserBasedArgument packrat grammars; the grammar
// itself is not ported, only the extent): quoted string, balanced [..]/ {..}, or a bare word.
// bRequireCompound: TagParser.parseCompoundAsArgument must yield a compound, else
// "argument.nbt.expected.compound" (MCLang.generated.h:379; CompoundTagArgument.java:33-35).
static bool GMC_ReadSnbtValue(FMCParseReader& R, bool bRequireCompound)
{
	const int32 Start = R.GetCursor();
	const TCHAR C = R.Peek();
	if (bRequireCompound && C != TEXT('{')) { R.Fail(MCLang(TEXT("argument.nbt.expected.compound"))); return false; }
	if (C == TEXT('{')) return GMC_SkipBalanced(R, TEXT('{'), TEXT('}'));
	if (C == TEXT('[')) return GMC_SkipBalanced(R, TEXT('['), TEXT(']'));
	if (C == TEXT('"') || C == TEXT('\''))
	{
		FString Str;
		return R.ReadQuotedString(Str);
	}
	while (R.CanRead() && GMC_IsSnbtNameChar(R.Peek())) R.Skip();
	if (R.GetCursor() == Start) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.nbt.expected.value"))); return false; }
	return true;
}

// UUID.fromString shape: 8-4-4-4-12 hex digits with dashes (UuidArgument.java:38-53 regex
// ^([-A-Fa-f0-9]+) then UUID.fromString; EntitySelectorParser.java:251-273 accepts the same).
static bool GMC_IsUuidText(const FString& S)
{
	if (S.Len() != 36) return false;
	static const int32 DashAt[] = { 8, 13, 18, 23 };
	for (int32 I = 0; I < 36; ++I)
	{
		const TCHAR C = S[I];
		const bool bDash = I == DashAt[0] || I == DashAt[1] || I == DashAt[2] || I == DashAt[3];
		if (bDash) { if (C != TEXT('-')) return false; continue; }
		if (!((C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f')) || (C >= TEXT('A') && C <= TEXT('F')))) return false;
	}
	return true;
}

// EntitySelectorParser.parse (EntityArgument.java:136-158; EntitySelectorParser.java:185-311,
// :447-463): '@' + type char a/e/n/p/r/s + optional [options]; or name/uuid word. Option keys are
// readString, '=' required (else ERROR_EXPECTED_OPTION_VALUE, cursor reset to key start); values
// scanned to ',' or ']' at depth 0 (per-option handlers not ported, extent identical).
static bool GMC_ReadEntitySelector(FMCParseReader& R, bool bAllowSelectors)
{
	const int32 Start = R.GetCursor();
	if (!bAllowSelectors || R.Peek() != TEXT('@'))
	{
		// parseNameOrUUID (EntitySelectorParser.java:251-273): readString; UUID or name <= 16 chars.
		const FString Name = R.ReadString();
		if (Name.IsEmpty() || (!GMC_IsUuidText(Name) && Name.Len() > 16))
		{
			R.SetCursor(Start);
			R.Fail(MCLang(TEXT("argument.entity.name.uuid.invalid"))); // key absent from table -> key itself (MCTooltip.h:26-28)
			return false;
		}
		return true;
	}
	R.Skip(); // '@'
	if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.entity.selector.missing"))); return false; } // ERROR_MISSING_SELECTOR_TYPE (EntitySelectorParser.java:185-195)
	const TCHAR Type = R.Peek();
	if (Type != TEXT('a') && Type != TEXT('e') && Type != TEXT('n') && Type != TEXT('p') && Type != TEXT('r') && Type != TEXT('s'))
	{
		R.SetCursor(Start);
		R.Fail(MCLangArgs(TEXT("argument.entity.selector.unknown"), { FString::Printf(TEXT("@%c"), Type) })); // ERROR_UNKNOWN_SELECTOR_TYPE
		return false;
	}
	R.Skip();
	if (R.CanRead() && R.Peek() == TEXT('['))
	{
		R.Skip(); // parseOptions (EntitySelectorParser.java:275-311)
		while (R.CanRead())
		{
			R.SkipWhitespace();
			if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.entity.options.unterminated"))); return false; }
			if (R.Peek() == TEXT(']')) { R.Skip(); break; }
			const int32 KeyStart = R.GetCursor();
			const FString Key = R.ReadString();
			R.SkipWhitespace();
			if (!R.CanRead() || R.Peek() != TEXT('='))
			{
				R.SetCursor(KeyStart);
				R.Fail(MCLangArgs(TEXT("argument.entity.options.valueless"), { Key })); // ERROR_EXPECTED_OPTION_VALUE
				return false;
			}
			R.Skip(); // '='
			R.SkipWhitespace();
			int32 Depth = 0; // value extent: scan to ',' or ']' at depth 0, quoted strings whole
			while (R.CanRead())
			{
				const TCHAR C = R.Peek();
				if (C == TEXT('"') || C == TEXT('\'')) { FString Str; if (!R.ReadQuotedString(Str)) break; continue; }
				if (C == TEXT('[') || C == TEXT('{')) { ++Depth; R.Skip(); continue; }
				if (C == TEXT(']') || C == TEXT('}'))
				{
					if (Depth == 0) break;
					--Depth;
					R.Skip();
					continue;
				}
				if (C == TEXT(',') && Depth == 0) break;
				R.Skip();
			}
			R.SkipWhitespace();
			if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.entity.options.unterminated"))); return false; }
			const TCHAR Next = R.Peek();
			if (Next == TEXT(',')) { R.Skip(); continue; }
			if (Next == TEXT(']')) { R.Skip(); break; }
			R.Fail(MCLang(TEXT("argument.entity.options.unterminated")));
			return false;
		}
	}
	return true;
}

// --- coordinates (m264 .../arguments/coordinates/) ---

// WorldCoordinate.parseDouble/parseInt (WorldCoordinate.java:24-66): ']' '^' -> ERROR_MIXED_TYPE
// "argument.pos.mixed", EOF -> missing.int/missing.double (:10-11), '~' relative skipped, empty
// number -> 0.0, absolute non-relative with center and no '.' -> +0.5 (:68-78).
static bool GMC_ParseWorldCoordinate(FMCParseReader& R, bool bInt, bool bCenter)
{
	if (!R.CanRead()) { R.Fail(MCLang(bInt ? TEXT("argument.pos.missing.int") : TEXT("argument.pos.missing.double"))); return false; }
	if (R.Peek() == TEXT('^')) { R.Fail(MCLang(TEXT("argument.pos.mixed"))); return false; }
	const bool bRelative = R.Peek() == TEXT('~');
	if (bRelative) R.Skip();
	const int32 CompStart = R.GetCursor();
	double Value = 0.0;
	if (R.CanRead() && R.Peek() != TEXT(' '))
	{
		if (bInt && !bRelative) Value = static_cast<double>(R.ReadInt()); // relative ints read as double (WorldCoordinate.java:48-66)
		else Value = R.ReadDouble();
		if (R.Failed()) return false;
	}
	const FString Number = R.Input->Mid(CompStart, R.GetCursor() - CompStart);
	if (bRelative && Number.IsEmpty()) return true;
	if (!Number.Contains(TEXT(".")) && !bRelative && bCenter) Value += 0.5;
	return true;
}

// LocalCoordinates.readDouble (LocalCoordinates.java:66-76): '^' required, else cursor reset + mixed.
static bool GMC_ParseLocalCoordinate(FMCParseReader& R)
{
	const int32 CompStart = R.GetCursor();
	if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.pos.missing.double"))); return false; }
	if (R.Peek() != TEXT('^')) { R.SetCursor(CompStart); R.Fail(MCLang(TEXT("argument.pos.mixed"))); return false; }
	R.Skip();
	if (R.CanRead() && R.Peek() != TEXT(' '))
	{
		R.ReadDouble();
		return !R.Failed();
	}
	return true;
}

// Coordinates.java:15-25 dispatch: '^' -> LocalCoordinates (always double), else WorldCoordinates.
static bool GMC_ParseCoordinateComponent(FMCParseReader& R, bool bInt, bool bCenter)
{
	if (R.CanRead() && R.Peek() == TEXT('^')) return GMC_ParseLocalCoordinate(R);
	return GMC_ParseWorldCoordinate(R, bInt, bCenter);
}

// WorldCoordinates.parseXYZ (WorldCoordinates.java:45-63): three components separated by ' ',
// missing separator -> setCursor(start) + ERROR_NOT_COMPLETE_3D "argument.pos3d.incomplete".
static bool GMC_ParseXYZ(FMCParseReader& R, bool bInt, bool bCenter)
{
	const int32 Start = R.GetCursor();
	if (!GMC_ParseCoordinateComponent(R, bInt, bCenter)) return false;
	if (!R.CanRead() || R.Peek() != TEXT(' ')) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.pos3d.incomplete"))); return false; }
	R.Skip();
	if (!GMC_ParseCoordinateComponent(R, bInt, bCenter)) return false;
	if (!R.CanRead() || R.Peek() != TEXT(' ')) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.pos3d.incomplete"))); return false; }
	R.Skip();
	return GMC_ParseCoordinateComponent(R, bInt, bCenter);
}

// WorldCoordinates.parseXZ (WorldCoordinates.java:65-80): EOF -> ERROR_NOT_COMPLETE_2D
// "argument.pos2d.incomplete"; missing separator -> setCursor(start) + same.
static bool GMC_ParseXZ(FMCParseReader& R, bool bInt)
{
	const int32 Start = R.GetCursor();
	if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.pos2d.incomplete"))); return false; }
	if (!GMC_ParseCoordinateComponent(R, bInt, false)) return false;
	if (!R.CanRead() || R.Peek() != TEXT(' ')) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.pos2d.incomplete"))); return false; }
	R.Skip();
	return GMC_ParseCoordinateComponent(R, bInt, false);
}

// --- ranges (MinMaxBounds) ---

struct FGMCRangeBounds
{
	bool bHasMin = false;
	bool bHasMax = false;
	int64 IMin = 0;
	int64 IMax = 0;
	double DMin = 0.0;
	double DMax = 0.0;
};

// MinMaxBounds.Bounds.readNumber scan (MinMaxBounds.java:172-199): digits and '-', '.' only when
// not followed by another '.'.
static FString GMC_ScanRangeNumber(FMCParseReader& R)
{
	const int32 NumStart = R.GetCursor();
	while (R.CanRead())
	{
		const TCHAR C = R.Peek();
		if ((C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('-')) { R.Skip(); continue; }
		if (C == TEXT('.') && !(R.CanRead(1) && R.Peek(1) == TEXT('.'))) { R.Skip(); continue; }
		break;
	}
	return R.Input->Mid(NumStart, R.GetCursor() - NumStart);
}

// Java Integer.parseInt shape: optional leading '-' then digits (the range scanner only produces
// digits and '-', MinMaxBounds.java:193-199). FString::IsNumeric rejects '-' so it is not usable.
static bool GMC_IsIntText(const FString& S)
{
	const int32 Idx = S.StartsWith(TEXT("-")) ? 1 : 0;
	if (Idx >= S.Len()) return false;
	for (int32 Ci = Idx; Ci < S.Len(); ++Ci)
	{
		if (!(S[Ci] >= TEXT('0') && S[Ci] <= TEXT('9'))) return false;
	}
	return true;
}

// MinMaxBounds.Bounds.fromNumberReader (MinMaxBounds.java:141-170) + Ints/Doubles.fromReader
// (:241-252, :306-317): '..' splits min..max else max = min; both empty -> argument.range.empty;
// parse failure -> setCursor(start) + parsing.int/
// setCursor(start) + argument.range.swapped (keys MCLang.generated.h:395-396).
static bool GMC_ReadNumberRange(FMCParseReader& R, bool bInt, FGMCRangeBounds& Out)
{
	const int32 Start = R.GetCursor();
	if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.range.empty"))); return false; }
	const FString MinStr = GMC_ScanRangeNumber(R);
	FString MaxStr = MinStr;
	if (R.CanRead(1) && R.Peek() == TEXT('.') && R.Peek(1) == TEXT('.'))
	{
		R.Skip(2);
		MaxStr = GMC_ScanRangeNumber(R);
	}
	if (MinStr.IsEmpty() && MaxStr.IsEmpty()) { R.Fail(MCLang(TEXT("argument.range.empty"))); return false; }
	if (bInt)
	{
		if (!MinStr.IsEmpty())
		{
			if (!GMC_IsIntText(MinStr)) { R.SetCursor(Start); R.Fail(MCLangArgs(TEXT("parsing.int.invalid"), { MinStr })); return false; }
			Out.bHasMin = true;
			Out.IMin = FCString::Atoi64(*MinStr);
		}
		if (!MaxStr.IsEmpty())
		{
			if (!GMC_IsIntText(MaxStr)) { R.SetCursor(Start); R.Fail(MCLangArgs(TEXT("parsing.int.invalid"), { MaxStr })); return false; }
			Out.bHasMax = true;
			Out.IMax = FCString::Atoi64(*MaxStr);
		}
		if (Out.bHasMin && Out.bHasMax && Out.IMin > Out.IMax) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.range.swapped"))); return false; }
	}
	else
	{
		double Lo = 0.0;
		double Hi = 0.0;
		if (!MinStr.IsEmpty())
		{
			if (!GMC_IsDoubleText(MinStr)) { R.SetCursor(Start); R.Fail(MCLangArgs(TEXT("parsing.double.invalid"), { MinStr })); return false; }
			Lo = FCString::Atod(*MinStr);
			Out.bHasMin = true;
			Out.DMin = Lo;
		}
		if (!MaxStr.IsEmpty())
		{
			if (!GMC_IsDoubleText(MaxStr)) { R.SetCursor(Start); R.Fail(MCLangArgs(TEXT("parsing.double.invalid"), { MaxStr })); return false; }
			Hi = FCString::Atod(*MaxStr);
			Out.bHasMax = true;
			Out.DMax = Hi;
		}
		if (Out.bHasMin && Out.bHasMax && Out.DMin > Out.DMax) { R.SetCursor(Start); R.Fail(MCLang(TEXT("argument.range.swapped"))); return false; }
	}
	return true;
}

// --- slot names (SlotRanges.java:24-53 with addSingleSlot/addSlotRange/addSlots :70-88) ---

static bool GMC_IsSlotName(const FString& Name)
{
	if (Name == TEXT("contents") || Name == TEXT("weapon") || Name == TEXT("weapon.mainhand") || Name == TEXT("weapon.offhand") || Name == TEXT("weapon.*")
		|| Name == TEXT("armor.head") || Name == TEXT("armor.chest") || Name == TEXT("armor.legs") || Name == TEXT("armor.feet")
		|| Name == TEXT("armor.body") || Name == TEXT("armor.*") || Name == TEXT("saddle") || Name == TEXT("horse.chest") || Name == TEXT("player.cursor"))
	{
		return true;
	}
	static const struct { const TCHAR* Prefix; int32 Count; } Ranges[] = {
		{ TEXT("container."), 54 }, { TEXT("hotbar."), 9 }, { TEXT("inventory."), 18 }, { TEXT("enderchest."), 27 },
		{ TEXT("mob.inventory."), 8 }, { TEXT("horse."), 15 }, { TEXT("player.crafting."), 4 },
	};
	for (const auto& Range : Ranges)
	{
		if (!Name.StartsWith(Range.Prefix)) continue;
		const FString Suffix = Name.Mid(FString(Range.Prefix).Len());
		if (Suffix == TEXT("*")) return true;
		if (Suffix.IsNumeric())
		{
			const int32 Index = FCString::Atoi(*Suffix);
			if (Index >= 0 && Index < Range.Count) return true;
		}
	}
	return false;
}

// --- named-word argument types ---

// GameModeArgument.java:36-44 (GameMode.byName names).
static bool GMC_ReadGameMode(FMCParseReader& R)
{
	static const TCHAR* const Modes[] = { TEXT("creative"), TEXT("survival"), TEXT("adventure"), TEXT("spectator") };
	const FString Word = R.ReadUnquotedString();
	bool bOk = false;
	for (const TCHAR* Mode : Modes) { if (Word == Mode) { bOk = true; break; } }
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.gamemode.invalid"), { Word })); // no cursor reset (GameModeArgument.java:36-44)
	return bOk;
}

// HeightmapTypeArgument.java (names lowercased, Heightmap.java:149-157); enum-style failure
// StringRepresentableArgument.java:36-39.
static bool GMC_ReadHeightmap(FMCParseReader& R)
{
	static const TCHAR* const Maps[] = { TEXT("world_surface"), TEXT("ocean_floor"), TEXT("motion_blocking"), TEXT("motion_blocking_no_leaves") };
	const FString Word = R.ReadUnquotedString();
	bool bOk = false;
	for (const TCHAR* Map : Maps) { if (Word == Map) { bOk = true; break; } }
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.enum.invalid"), { Word }));
	return bOk;
}

// SwingAnimationArgument.java:38-46 (SwingAnimationType.java:11-13).
static bool GMC_ReadSwingAnimation(FMCParseReader& R)
{
	static const TCHAR* const Animations[] = { TEXT("none"), TEXT("whack"), TEXT("stab") };
	const FString Word = R.ReadUnquotedString();
	bool bOk = false;
	for (const TCHAR* Animation : Animations) { if (Word == Animation) { bOk = true; break; } }
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.swing_animation.invalid"), { Word })); // no cursor reset
	return bOk;
}

// TemplateMirrorArgument (Mirror.java:11-13) / TemplateRotationArgument (Rotation.java:17-20),
// both StringRepresentableArgument.java:36-39.
static bool GMC_ReadTemplateMirror(FMCParseReader& R)
{
	static const TCHAR* const Mirrors[] = { TEXT("none"), TEXT("left_right"), TEXT("front_back") };
	const FString Word = R.ReadUnquotedString();
	bool bOk = false;
	for (const TCHAR* Mirror : Mirrors) { if (Word == Mirror) { bOk = true; break; } }
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.enum.invalid"), { Word }));
	return bOk;
}

static bool GMC_ReadTemplateRotation(FMCParseReader& R)
{
	static const TCHAR* const Rotations[] = { TEXT("none"), TEXT("clockwise_90"), TEXT("180"), TEXT("counterclockwise_90") };
	const FString Word = R.ReadUnquotedString();
	bool bOk = false;
	for (const TCHAR* Rotation : Rotations) { if (Word == Rotation) { bOk = true; break; } }
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.enum.invalid"), { Word }));
	return bOk;
}

// TeamColor.java:12-27 name order.
static const TCHAR* const GMC_TeamColorNames[] = {
	TEXT("black"), TEXT("dark_blue"), TEXT("dark_green"), TEXT("dark_aqua"), TEXT("dark_red"), TEXT("dark_purple"), TEXT("gold"), TEXT("gray"),
	TEXT("dark_gray"), TEXT("blue"), TEXT("green"), TEXT("aqua"), TEXT("red"), TEXT("light_purple"), TEXT("yellow"), TEXT("white"),
};

// TeamColorArgument.java:41-49.
static bool GMC_ReadTeamColor(FMCParseReader& R)
{
	const FString Word = R.ReadUnquotedString();
	bool bOk = false;
	for (const TCHAR* Name : GMC_TeamColorNames) { if (Word == Name) { bOk = true; break; } }
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.color.invalid"), { Word })); // no cursor reset
	return bOk;
}

// ScoreboardSlotArgument.java:42-50 (DisplaySlot.java:8-26: list, sidebar, below_name,
// sidebar.team.<16 TeamColor names>).
static bool GMC_ReadScoreboardSlot(FMCParseReader& R)
{
	static const TCHAR* const Prefix = nullptr;
	const FString Word = R.ReadUnquotedString();
	bool bOk = Word == TEXT("list") || Word == TEXT("sidebar") || Word == TEXT("below_name");
	for (const TCHAR* Color : GMC_TeamColorNames)
	{
		if (bOk) break;
		if (Word == FString::Printf(TEXT("sidebar.team.%s"), Color)) bOk = true;
	}
	(void)Prefix;
	if (!bOk) R.Fail(MCLangArgs(TEXT("argument.scoreboardDisplaySlot.invalid"), { Word })); // no cursor reset
	return bOk;
}

// --- the argument switch (SerializableArgumentTypes.java:31-93 registration order) ---

static bool GMC_ReadArgument(const FMCCommandTree& Tree, int32 NodeIdx, FMCParseReader& R)
{
	if (!Tree.Nodes.IsValidIndex(NodeIdx)) return false;
	const FMCCommandNode& Node = Tree.Nodes[NodeIdx];
	switch (Node.ArgTypeId)
	{
	case 0: // angle (AngleArgument.java:38-50): optional '~', float, non-finite -> invalid
	{
		if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.angle.incomplete"))); return false; }
		if (R.Peek() == TEXT('~')) R.Skip(); // WorldCoordinate.isRelative consumes '~'
		const float Angle = R.CanRead() && R.Peek() != TEXT(' ') ? R.ReadFloat() : 0.0f;
		if (R.Failed()) return false;
		if (!FMath::IsFinite(static_cast<double>(Angle))) { R.Fail(MCLang(TEXT("argument.angle.invalid"))); return false; }
		return true;
	}
	case 1: // block_pos (Vec3Argument, center=true)
		return GMC_ParseXYZ(R, false, true);
	case 2: // block_predicate: id + optional [states] + optional {nbt} (BlockPredicateArgument.java, ported from memory)
		if (!GMC_ReadIdentifier(R)) return false;
		if (R.CanRead() && R.Peek() == TEXT('[') && !GMC_SkipBalanced(R, TEXT('['), TEXT(']'))) return false;
		if (R.CanRead() && R.Peek() == TEXT('{')) return GMC_ReadSnbtValue(R, true);
		return true;
	case 3: // block_state (BlockStateArgument.java:36-40 = BlockStateParser.parseForBlock)
		if (!GMC_ReadIdentifier(R)) return false;
		if (R.CanRead() && R.Peek() == TEXT('[') && !GMC_SkipBalanced(R, TEXT('['), TEXT(']'))) return false;
		if (R.CanRead() && R.Peek() == TEXT('{')) return GMC_ReadSnbtValue(R, true);
		return true;
	case 4: // bool (BooleanArgument.java:12 -> brigadier BoolArgumentType)
		return R.ReadBool();
	case 5: // column_pos (IntColumnArgument -> parseXZ int)
		return GMC_ParseXZ(R, true);
	case 6: // component (ComponentArgument.java:16-17: snbt/json value extent)
		return GMC_ReadSnbtValue(R, false);
	case 7: // context_float_provider (ValidatableResourceOrIdArgument -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 8: // context_int_provider (ValidatableResourceOrIdArgument -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 9: // dialog (DialogArgument.java: ResourceOrIdArgument.Simple -> Identifier)
		return GMC_ReadIdentifier(R);
	case 10: // dimension (DimensionArgument.java: ResourceKey -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 11: // double (DoubleArgument.java:23 bounds; keys BrigadierExceptions.java:10-15, args (min, found))
	{
		const double Value = R.ReadDouble();
		if (R.Failed()) return false;
		if (Node.bHasMin && Value < Node.DMin) { R.Fail(MCLangArgs(TEXT("argument.double.low"), { LexToString(Node.DMin), LexToString(Value) })); return false; }
		if (Node.bHasMax && Value > Node.DMax) { R.Fail(MCLangArgs(TEXT("argument.double.big"), { LexToString(Node.DMax), LexToString(Value) })); return false; }
		return true;
	}
	case 12: // entity (EntityArgument.java:136-158 -> EntitySelectorParser)
		return GMC_ReadEntitySelector(R, true);
	case 13: // entity_anchor (EntityAnchorArgument.java:48-58, feet/eyes :71-72)
	{
		const int32 AnchorStart = R.GetCursor();
		const FString Word = R.ReadUnquotedString();
		if (Word != TEXT("feet") && Word != TEXT("eyes"))
		{
			R.SetCursor(AnchorStart);
			R.Fail(MCLangArgs(TEXT("argument.anchor.invalid"), { Word }));
			return false;
		}
		return true;
	}
	case 14: // feature (FeatureArgument.java -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 15: // float (FloatArgument.java bounds; keys BrigadierExceptions.java:16-21)
	{
		const float Value = R.ReadFloat();
		if (R.Failed()) return false;
		if (Node.bHasMin && Value < static_cast<float>(Node.DMin)) { R.Fail(MCLangArgs(TEXT("argument.float.low"), { LexToString(Node.DMin), LexToString(static_cast<double>(Value)) })); return false; }
		if (Node.bHasMax && Value > static_cast<float>(Node.DMax)) { R.Fail(MCLangArgs(TEXT("argument.float.big"), { LexToString(Node.DMax), LexToString(static_cast<double>(Value)) })); return false; }
		return true;
	}
	case 16: // float_range (RangeArgument.Floats.parse :40-42 -> MinMaxBounds.Doubles.fromReader :241-252)
	{
		FGMCRangeBounds Bounds;
		return GMC_ReadNumberRange(R, false, Bounds);
	}
	case 17: // function (ResourceKey functions -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 18: // game_profile (GameProfileArgument.java:52-74: '@' selector or name/uuid word)
		if (R.CanRead() && R.Peek() == TEXT('@')) return GMC_ReadEntitySelector(R, true);
		R.ReadUntilSpace(); // name lookup happens after parse (GameProfileArgument.java:62-68)
		return true;
	case 19: // gamemode
		return GMC_ReadGameMode(R);
	case 20: // greedy_string (StringArgumentType.greedyString: entire remaining)
		R.Skip(R.GetRemaining().Len());
		return true;
	case 21: // heightmap
		return GMC_ReadHeightmap(R);
	case 22: // hex_color (HexColorArgument.java:43-55: 3 or 6 hex digits, no cursor reset)
	{
		const FString Word = R.ReadUnquotedString();
		bool bHex = Word.Len() == 3 || Word.Len() == 6;
		for (TCHAR C : Word)
		{
			if (!((C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f')) || (C >= TEXT('A') && C <= TEXT('F')))) { bHex = false; break; }
		}
		if (!bHex) { R.Fail(MCLangArgs(TEXT("argument.hexcolor.invalid"), { Word })); return false; }
		return true;
	}
	case 23: // int_range (RangeArgument.Ints.parse :67-69 -> MinMaxBounds.Ints.fromReader :306-317)
	{
		FGMCRangeBounds Bounds;
		return GMC_ReadNumberRange(R, true, Bounds);
	}
	case 24: // integer (IntegerArgument.java:23 bounds; keys BrigadierExceptions.java:22-27)
	{
		const int32 Value = R.ReadInt();
		if (R.Failed()) return false;
		if (Node.bHasMin && int64(Value) < Node.Min) { R.Fail(MCLangArgs(TEXT("argument.integer.low"), { LexToString(Node.Min), LexToString(int64(Value)) })); return false; }
		if (Node.bHasMax && int64(Value) > Node.Max) { R.Fail(MCLangArgs(TEXT("argument.integer.big"), { LexToString(Node.Max), LexToString(int64(Value)) })); return false; }
		return true;
	}
	case 25: // item_predicate: id + optional [components] + optional {nbt} (ItemPredicateArgument.java, ported from memory)
		if (!GMC_ReadIdentifier(R)) return false;
		if (R.CanRead() && R.Peek() == TEXT('[') && !GMC_SkipBalanced(R, TEXT('['), TEXT(']'))) return false;
		if (R.CanRead() && R.Peek() == TEXT('{')) return GMC_ReadSnbtValue(R, true);
		return true;
	case 26: // item_slot (SlotArgument.java:42-49 -> SlotRanges.read :107-115; single-slot check)
	{
		const FString Word = R.ReadUntilSpace();
		if (!GMC_IsSlotName(Word)) { R.Fail(MCLangArgs(TEXT("slot.unknown"), { Word })); return false; }
		if (Word.EndsWith(TEXT("*"))) { R.Fail(MCLangArgs(TEXT("slot.only_single_allowed"), { Word })); return false; } // multi-slot names all end '*' (SlotRanges.java:83)
		return true;
	}
	case 27: // item_slots (SlotsArgument.java:37-39 = SlotRanges.read)
	{
		const FString Word = R.ReadUntilSpace();
		if (!GMC_IsSlotName(Word)) { R.Fail(MCLangArgs(TEXT("slot.unknown"), { Word })); return false; }
		return true;
	}
	case 28: // item_stack (ItemParser.java:126-134, :197: id + optional [components])
		if (!GMC_ReadIdentifier(R)) return false;
		if (R.CanRead() && R.Peek() == TEXT('[') && !GMC_SkipBalanced(R, TEXT('['), TEXT(']'))) return false;
		return true;
	case 29: // long (LongArgument.java bounds; keys BrigadierExceptions.java:28-33)
	{
		const int64 Value = R.ReadLong();
		if (R.Failed()) return false;
		if (Node.bHasMin && Value < Node.Min) { R.Fail(MCLangArgs(TEXT("argument.long.low"), { LexToString(Node.Min), LexToString(Value) })); return false; }
		if (Node.bHasMax && Value > Node.Max) { R.Fail(MCLangArgs(TEXT("argument.long.big"), { LexToString(Node.Max), LexToString(Value) })); return false; }
		return true;
	}
	case 30: // loot_modifier (LootModifierArgument.java -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 31: // loot_predicate: id + optional {nbt} (LootPredicateArgument.java, ported from memory)
		if (!GMC_ReadIdentifier(R)) return false;
		if (R.CanRead() && R.Peek() == TEXT('{')) return GMC_ReadSnbtValue(R, true);
		return true;
	case 32: // loot_table (LootTableArgument.java -> Identifier.read)
		return GMC_ReadIdentifier(R);
	case 33: // message (MessageArgument.Message.parseText :127-170: whole remaining; selector parts
			// scanned after the extent is fixed, so skipping them changes nothing here)
	{
		const int32 RemLen = R.GetTotalLength() - R.GetCursor();
		if (RemLen > 256) { R.Fail(MCLangArgs(TEXT("argument.message.too_long"), { FString::FromInt(RemLen), TEXT("256") })); return false; }
		R.Skip(RemLen);
		return true;
	}
	case 34: // nbt_compound_tag (CompoundTagArgument.java:33-35)
		return GMC_ReadSnbtValue(R, true);
	case 35: // nbt_path (NbtPathArgument.parse :69-91, parseNode :93-122, readUnquotedName :135-147)
	{
		bool bFirstNode = true;
		while (R.CanRead() && R.Peek() != TEXT(' '))
		{
			const TCHAR C = R.Peek();
			if (C == TEXT('"') || C == TEXT('\''))
			{
				FString Str;
				if (!R.ReadQuotedString(Str)) return false;
				if (Str.IsEmpty()) { R.Fail(MCLang(TEXT("arguments.nbtpath.node.invalid"))); return false; } // readObjectNode :124-127
				if (R.CanRead() && R.Peek() == TEXT('{') && !GMC_ReadSnbtValue(R, true)) return false; // MatchObjectNode :127-129
			}
			else if (C == TEXT('['))
			{
				R.Skip();
				if (!R.CanRead()) { R.Fail(MCLangArgs(TEXT("parsing.expected"), { FString(TEXT("]")) })); return false; }
				const TCHAR Next = R.Peek();
				if (Next == TEXT('{')) { if (!GMC_SkipBalanced(R, TEXT('{'), TEXT('}'))) return false; } // MatchElementNode :99-102
				else if (Next == TEXT(']')) R.Skip(); // AllElementsNode :103-105
				else { R.ReadInt(); if (R.Failed()) return false; } // IndexedElementNode :106-109
				if (!R.CanRead() || R.Peek() != TEXT(']')) { R.Fail(MCLangArgs(TEXT("parsing.expected"), { FString(TEXT("]")) })); return false; } // reader.expect(']')
				R.Skip();
			}
			else if (C == TEXT('{'))
			{
				if (!bFirstNode) { R.Fail(MCLang(TEXT("arguments.nbtpath.node.invalid"))); return false; } // parseNode :112-115
				if (!GMC_ReadSnbtValue(R, true)) return false; // MatchRootObjectNode :116-118
			}
			else
			{
				const int32 NameStart = R.GetCursor();
				while (R.CanRead() && GMC_IsSnbtNameChar(R.Peek())) R.Skip();
				if (R.GetCursor() == NameStart) { R.Fail(MCLang(TEXT("arguments.nbtpath.node.invalid"))); return false; } // readUnquotedName :142-144
				if (R.CanRead() && R.Peek() == TEXT('{') && !GMC_ReadSnbtValue(R, true)) return false; // readObjectNode :127-129
			}
			bFirstNode = false;
			if (R.CanRead())
			{
				const TCHAR Next = R.Peek();
				if (Next != TEXT(' ') && Next != TEXT('[') && Next != TEXT('{'))
				{
					if (Next != TEXT('.')) { R.Fail(MCLangArgs(TEXT("parsing.expected"), { FString(TEXT(".")) })); return false; } // reader.expect('.') :80-85
					R.Skip();
				}
			}
		}
		return true;
	}
	case 36: // nbt_tag (NbtTagArgument.java:10-11)
		return GMC_ReadSnbtValue(R, false);
	case 37: // objective (ObjectiveArgument.java:62-64: readUnquotedString; registry check after parse)
		R.ReadUnquotedString();
		return true;
	case 38: // objective_criteria (ObjectiveCriteriaArgument.java:45; registry existence skipped client-side)
	{
		const FString Word = R.ReadUntilSpace();
		if (Word.IsEmpty()) { R.Fail(MCLang(TEXT("argument.criteria.invalid"))); return false; }
		return true;
	}
	case 39: // operation (OperationArgument.java:41-53, VALUES :21)
	{
		static const TCHAR* const Ops[] = { TEXT("="), TEXT("+="), TEXT("-="), TEXT("*="), TEXT("/="), TEXT("%="), TEXT("<"), TEXT(">"), TEXT("><") };
		if (!R.CanRead()) { R.Fail(MCLang(TEXT("arguments.operation.invalid"))); return false; }
		const FString Op = R.ReadUntilSpace(); // scan to ' '
		bool bOk = false;
		for (const TCHAR* Candidate : Ops) { if (Op == Candidate) { bOk = true; break; } }
		if (!bOk) R.Fail(MCLang(TEXT("arguments.operation.invalid")));
		return bOk;
	}
	case 40: // particle (ParticleArgument.java:54-83: id + optional {snbt}; registry check after parse)
		if (!GMC_ReadIdentifier(R)) return false;
		if (R.CanRead() && R.Peek() == TEXT('{')) return GMC_ReadSnbtValue(R, false);
		return true;
	case 41: // pattern (PatternStringArgument.parse :38-52): java lookingAt emulated with a ^ anchor
	{
		const FString Remaining = R.GetRemaining();
		// UE 5.9 Regex.h:50,62: FRegexMatcher takes (pattern, input) and matching is FindNext().
		FRegexMatcher Matcher(FRegexPattern(FString::Printf(TEXT("^(?:%s)"), *Node.Pattern)), Remaining);
		if (!Matcher.FindNext()) { R.Fail(MCLang(TEXT("argument.pattern.not_matched"))); return false; }
		R.Skip(Matcher.GetMatchEnding());
		return true;
	}
	case 42: // quoted_string (StringArgument.Quoted -> brigadier StringArgumentType.string -> readString)
	{
		R.ReadString();
		return !R.Failed();
	}
	case 43: // resource (ResourceArgument.java:127-132: Identifier.read; registry lookup after parse)
		return GMC_ReadIdentifier(R);
	case 44: // resource_location (IdentifierArgument.java:32-34)
		return GMC_ReadIdentifier(R);
	case 45: // resource_or_tag (ResourceOrTagArgument.java:75-97: optional '#' then Identifier.read)
		if (R.CanRead() && R.Peek() == TEXT('#')) R.Skip();
		return GMC_ReadIdentifier(R);
	case 46: // resource_selector (ResourceSelectorArgument.readPattern :60-68, isAllowedPatternCharacter :70-72)
	{
		const int32 PatternStart = R.GetCursor();
		while (R.CanRead())
		{
			const TCHAR C = R.Peek();
			if (GMC_IsIdentifierChar(C) || C == TEXT('*') || C == TEXT('?')) { R.Skip(); continue; }
			break;
		}
		if (R.GetCursor() == PatternStart) { R.SetCursor(PatternStart); R.Fail(MCLang(TEXT("argument.id.invalid"))); return false; }
		return true;
	}
	case 47: // rotation (RotationArgument.parse :37-52: yaw [pitch], center=false)
	{
		const int32 RotStart = R.GetCursor();
		if (!R.CanRead()) { R.Fail(MCLang(TEXT("argument.rotation.incomplete"))); return false; }
		if (!GMC_ParseWorldCoordinate(R, false, false)) return false;
		if (R.CanRead() && R.Peek() == TEXT(' '))
		{
			R.Skip();
			return GMC_ParseWorldCoordinate(R, false, false);
		}
		R.SetCursor(RotStart);
		R.Fail(MCLang(TEXT("argument.rotation.incomplete")));
		return false;
	}
	case 48: // score_holder (ScoreHolderArgument.parse :117-185: '@' selector or word; resolution
			// errors like scoreHolder.empty happen after parse, extent identical)
		if (R.CanRead() && R.Peek() == TEXT('@')) return GMC_ReadEntitySelector(R, true);
		R.ReadUntilSpace();
		return true;
	case 49: // scoreboard_slot
		return GMC_ReadScoreboardSlot(R);
	case 50: // slot_source (SlotSourceArgument.java:52-62: SlotRanges.tryRead nullable, else resource id)
	{
		const int32 SlotStart = R.GetCursor();
		const FString Word = R.ReadUntilSpace(); // ParserUtils.readWhile(c != ' ') (SlotRanges.java:102-105)
		if (GMC_IsSlotName(Word)) return true;
		R.SetCursor(SlotStart);
		return GMC_ReadIdentifier(R); // ValidatableResourceOrIdArgument -> Identifier.read
	}
	case 51: // style (StyleArgument.java:12-13)
		return GMC_ReadSnbtValue(R, false);
	case 52: // swing_animation
		return GMC_ReadSwingAnimation(R);
	case 53: // swizzle (SwizzleArgument.parse :37-57: x/y/z chars, no duplicates)
	{
		bool bSeen[3] = { false, false, false };
		while (R.CanRead() && R.Peek() != TEXT(' '))
		{
			const TCHAR C = R.Read();
			const int32 Idx = C == TEXT('x') ? 0 : C == TEXT('y') ? 1 : C == TEXT('z') ? 2 : -1;
			if (Idx < 0 || bSeen[Idx]) { R.Fail(MCLang(TEXT("arguments.swizzle.invalid"))); return false; }
			bSeen[Idx] = true;
		}
		return true;
	}
	case 54: // team (TeamArgument.java:50-52: readUnquotedString; lookup after parse)
		R.ReadUnquotedString();
		return true;
	case 55: // team_color
		return GMC_ReadTeamColor(R);
	case 56: // template_mirror
		return GMC_ReadTemplateMirror(R);
	case 57: // template_rotation
		return GMC_ReadTemplateRotation(R);
	case 58: // time (TimeArgument.parse :65-85; UNITS d/s/t/"" factors 24000/20/1 :39-41)
	{
		const double Value = R.ReadDouble();
		if (R.Failed()) return false;
		const FString Unit = R.ReadUnquotedString();
		const int32 Factor = Unit == TEXT("d") ? 24000 : Unit == TEXT("s") ? 20 : (Unit == TEXT("t") || Unit.IsEmpty()) ? 1 : 0;
		if (Factor == 0) { R.Fail(MCLang(TEXT("argument.time.invalid_unit"))); return false; }
		const int64 Ticks = int64(FMath::FloorToDouble(Value * Factor + 0.5)); // Math.round (TimeArgument.java:72)
		if (Node.bHasMin && Ticks < Node.Min) { R.Fail(MCLangArgs(TEXT("argument.time.tick_count_too_low"), { LexToString(Node.Min), LexToString(Ticks) })); return false; }
		if (Node.bHasMax && Ticks > Node.Max) { R.Fail(MCLangArgs(TEXT("argument.time.tick_count_too_high"), { LexToString(Node.Max), LexToString(Ticks) })); return false; }
		return true;
	}
	case 59: // uuid (UuidArgument.parse :38-53: scan [-A-Fa-f0-9]+ then UUID.fromString shape)
	{
		const int32 UuidStart = R.GetCursor();
		int32 Len = 0;
		while (R.CanRead())
		{
			const TCHAR C = R.Peek();
			if ((C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f')) || (C >= TEXT('A') && C <= TEXT('F')) || C == TEXT('-')) { R.Skip(); ++Len; }
			else break;
		}
		if (Len == 0 || !GMC_IsUuidText(R.Input->Mid(UuidStart, Len))) { R.SetCursor(UuidStart); R.Fail(MCLang(TEXT("argument.uuid.invalid"))); return false; }
		return true;
	}
	case 60: // vec2 (Vec2Argument -> Coordinates.parseXZ, center=false)
		return GMC_ParseXZ(R, false);
	case 61: // vec3 (Vec3Argument -> Coordinates.parseXYZ, center=true)
		return GMC_ParseXYZ(R, false, true);
	case 62: // word (StringArgument.Word -> brigadier StringArgumentType.word -> readUnquotedString)
		R.ReadUnquotedString();
		return true;
	default: // unknown ArgTypeId: read as a word rather than fail the whole tree
		R.ReadUntilSpace();
		return true;
	}
}

// ArgumentCommandNode.parse: one read; a failure is the exception the caller keeps.
static bool GMC_ParseArgument(const FMCCommandTree& Tree, int32 NodeIdx, FMCParseReader& R)
{
	R.bFailed = false;
	R.Pending = FMCFail();
	return GMC_ReadArgument(Tree, NodeIdx, R);
}

// Commands.createValidator: does this argument type read the text without an error (what follows it does not matter)?
bool GMC_ArgReads(int32 ArgTypeId, const FString& Text)
{
	FMCCommandTree T; T.Nodes.AddDefaulted(); T.Nodes[0].Type = 2; T.Nodes[0].ArgTypeId = ArgTypeId;
	FMCParseReader R(Text); return GMC_ParseArgument(T, 0, R) && !R.Failed();
}

// --- smart usage (brigadier CommandDispatcher.getSmartUsage) ---

static FString GMC_GetUsageText(const FMCCommandNode& Node) { return Node.Type == 2 ? TEXT("<") + Node.Name + TEXT(">") : Node.Name; } // CommandNode.getUsageText

// getSmartUsage(node, source, optional, deep): "<targets> <message>", "(add|set)", "[<page>]", "..." for a redirect to the root.
static FString GMC_SmartUsage(const FMCCommandTree& Tree, const FMCCommandNode& Node, bool bOptional, bool bDeep)
{
	const FString Self = bOptional ? TEXT("[") + GMC_GetUsageText(Node) + TEXT("]") : GMC_GetUsageText(Node);
	if (bDeep) return Self;
	const bool bChildOptional = (Node.Flags & 4) != 0; // FLAG_EXECUTABLE = getCommand() != null
	if ((Node.Flags & 8) != 0 && Tree.Nodes.IsValidIndex(Node.Redirect))
		return Self + TEXT(" ") + (Node.Redirect == Tree.RootIndex ? FString(TEXT("...")) : TEXT("-> ") + GMC_GetUsageText(Tree.Nodes[Node.Redirect]));
	TArray<const FMCCommandNode*> Kids;
	for (const int32 I : Node.Children) if (Tree.Nodes.IsValidIndex(I)) Kids.Add(&Tree.Nodes[I]);
	if (Kids.Num() == 1) return Self + TEXT(" ") + GMC_SmartUsage(Tree, *Kids[0], bChildOptional, bChildOptional);
	if (Kids.Num() > 1)
	{
		TArray<FString> Usages;
		for (const FMCCommandNode* K : Kids) Usages.AddUnique(GMC_SmartUsage(Tree, *K, bChildOptional, true));
		if (Usages.Num() == 1) return Self + TEXT(" ") + (bChildOptional ? TEXT("[") + Usages[0] + TEXT("]") : Usages[0]);
		FString Names;
		for (const FMCCommandNode* K : Kids) { if (!Names.IsEmpty()) Names += TEXT("|"); Names += GMC_GetUsageText(*K); }
		return Self + TEXT(" ") + (bChildOptional ? TEXT("[") + Names + TEXT("]") : TEXT("(") + Names + TEXT(")"));
	}
	return Self;
}

// CommandSuggestions.fillNodeUsage (:343-360): one line per child of the node, literal children left out.
void GMC_GetSmartUsage(const FMCCommandTree& Tree, int32 NodeIndex, TArray<FString>& OutLines)
{
	if (!Tree.Nodes.IsValidIndex(NodeIndex)) return;
	const FMCCommandNode& Node = Tree.Nodes[NodeIndex];
	for (const int32 I : Node.Children)
		if (Tree.Nodes.IsValidIndex(I) && Tree.Nodes[I].Type != 1) OutLines.Add(GMC_SmartUsage(Tree, Tree.Nodes[I], (Node.Flags & 4) != 0, false));
}

// --- CommandDispatcher.parse port ---

// brigadier CommandDispatcher.parse (ported from memory): loop { redirect follow (Flags&8);
// children empty -> terminal: cursor != totalLength -> dispatcherUnknownCommand, else done;
// else required-children contest: i = cursor; per REQUIRED child: k = cursor captured BEFORE
// setCursor(i), parse, success && cursor > k -> best child, j = furthest cursor; no best ->
// furthest exception or dispatcherUnknownArgument; setCursor(j); node = best. Error text and
// literal counting per CommandSuggestions.updateUsageInfo (c264 CommandSuggestions.java:287-341).
void GMC_ParseCommand(const FMCCommandTree& Tree, const FString& Cmd, FMCParseResult& Out, bool bSlash)
{
	Out = FMCParseResult();
	if (!Tree.Nodes.IsValidIndex(Tree.RootIndex)) return;
	FMCParseReader R(Cmd);
	int32 Cur = Tree.RootIndex;
	for (;;)
	{
		if (!Tree.Nodes.IsValidIndex(Cur)) break;
		const FMCCommandNode& Node = Tree.Nodes[Cur]; // reference: FMCCommandNode holds FNbtTag (TUniquePtr members, move-only)
		if ((Node.Flags & 8) != 0) // FLAG_REDIRECT
		{
			if (!Tree.Nodes.IsValidIndex(Node.Redirect)) break;
			Cur = Node.Redirect;
			continue;
		}
		// CommandNode.getRelevantNodes: the text up to the next space picks its literal; only without one are the arguments tried.
		const int32 I = R.GetCursor();
		int32 WordEnd = I; while (WordEnd < Cmd.Len() && Cmd[WordEnd] != TEXT(' ')) ++WordEnd;
		const FString Word = Cmd.Mid(I, WordEnd - I);
		int32 Best = -1, J = I, BestFailCursor = INDEX_NONE; FString BestFailMsg;
		for (int32 ChildIdx : Node.Children)
			if (Tree.Nodes.IsValidIndex(ChildIdx) && Tree.Nodes[ChildIdx].Type == 1 && Tree.Nodes[ChildIdx].Name.Equals(Word, ESearchCase::CaseSensitive)) { Best = ChildIdx; J = WordEnd; break; }
		if (Best < 0) for (int32 ChildIdx : Node.Children)
		{
			if (!Tree.Nodes.IsValidIndex(ChildIdx) || Tree.Nodes[ChildIdx].Type == 1) continue;
			R.SetCursor(I);
			if (GMC_ParseArgument(Tree, ChildIdx, R))
			{
				const int32 E = R.GetCursor();
				if (E < Cmd.Len() && Cmd[E] != TEXT(' ')) // dispatcherExpectedArgumentSeparator
				{
					if (E > BestFailCursor) { BestFailCursor = E; BestFailMsg = MCLang(TEXT("command.expected.separator")); }
				}
				else if (Best < 0 || E > J) { Best = ChildIdx; J = E; }
			}
			else if (R.Pending.Cursor > BestFailCursor) { BestFailCursor = R.Pending.Cursor; BestFailMsg = R.Pending.Msg; }
		}
		if (Best < 0)
		{
			// An unknown word alone leaves no exception: the screens then show getParseException (Commands.java:409-419).
			R.SetCursor(I);
			Out.StopPos = I;
			Out.StopNode = Cur;
			Out.ErrorPos = BestFailCursor != INDEX_NONE ? BestFailCursor : I;
			if (BestFailCursor != INDEX_NONE)
			{
				Out.bHasError = true; const int32 Off = bSlash ? 1 : 0;
				Out.Error = GMC_ExceptionText(BestFailMsg, bSlash ? TEXT("/") + Cmd : Cmd, BestFailCursor + Off);
			}
			break;
		}
		const FMCCommandNode& BestNode = Tree.Nodes[Best];
		FMCParseNode Rec;
		Rec.Start = I;
		Rec.End = J;
		Rec.Kind = static_cast<uint8>(BestNode.Type);
		Rec.Text = Cmd.Mid(I, J - I);
		Rec.NodeIndex = Best;
		Rec.ArgTypeId = BestNode.ArgTypeId;
		Out.Nodes.Add(Rec);
		R.SetCursor(J);
		// CommandContextBuilder.findSuggestionContext: a cursor right behind a word still belongs to the word's parent, behind the space to the node.
		if (J >= Cmd.Len()) { Out.StopPos = J; Out.StopNode = Cur; break; }
		int32 Next = Best; // parse goes on when "canRead(redirect == null ? 2 : 1)"
		const bool bRedirect = (BestNode.Flags & 8) != 0 && Tree.Nodes.IsValidIndex(BestNode.Redirect); if (bRedirect) Next = BestNode.Redirect;
		if (Cmd.Len() - J < (bRedirect ? 1 : 2) || Tree.Nodes[Next].Children.IsEmpty())
		{
			Out.StopPos = J; Out.StopNode = Next; Out.ErrorPos = J;
			break;
		}
		R.SetCursor(J + 1);
		Cur = Next;
	}
	// usage of the stop node, literal entries filtered out (fillNodeUsage
	// CommandSuggestions.java:343-360, filter at :354).
	GMC_GetSmartUsage(Tree, Out.StopNode, Out.Usage);
}

// Console test hook: mc.test.cmdparse TEXT — logs nodes, stop position, error and usage.
static FAutoConsoleCommand GMCCTestCmdParseCommand(
	TEXT("mc.test.cmdparse"),
	TEXT("Parse TEXT against GMCCommandTree like brigadier CommandDispatcher.parse and log the result."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		const FString Text = Args.Num() > 0 ? Args[0] : FString();
		FMCParseResult Result;
		GMC_ParseCommand(GMCCommandTree, Text.StartsWith(TEXT("/")) ? Text.RightChop(1) : Text, Result, Text.StartsWith(TEXT("/")));
		UE_LOG(LogMCUnreal, Log, TEXT("mc.test.cmdparse: input='%s' nodes=%d"), *Text, Result.Nodes.Num());
		for (int32 Ni = 0; Ni < Result.Nodes.Num(); ++Ni)
		{
			const FMCParseNode& N = Result.Nodes[Ni];
			UE_LOG(LogMCUnreal, Log, TEXT("  node[%d] start=%d end=%d kind=%d argType=%d nodeIndex=%d text='%s'"), Ni, N.Start, N.End, static_cast<int32>(N.Kind), N.ArgTypeId, N.NodeIndex, *N.Text);
		}
		UE_LOG(LogMCUnreal, Log, TEXT("  stopPos=%d stopNode=%d"), Result.StopPos, Result.StopNode);
		if (Result.bHasError) UE_LOG(LogMCUnreal, Log, TEXT("  error at %d: %s"), Result.ErrorPos, *Result.Error);
		for (int32 Ui = 0; Ui < Result.Usage.Num(); ++Ui) UE_LOG(LogMCUnreal, Log, TEXT("  usage[%d]: %s"), Ui, *Result.Usage[Ui]);
	}));