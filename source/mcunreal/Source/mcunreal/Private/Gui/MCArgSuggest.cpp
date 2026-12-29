// MCArgSuggest.cpp — Q433: client-side command argument suggestions (no server ask).
// Java: m264/net/minecraft/commands/arguments/* listSuggestions, SuggestionContext helpers, and
// c264 ClientSuggestionContext. Dispatch ids: SerializableArgumentTypes.java:31-93 (registration order).
#include "Gui/MCArgSuggest.h"

#include "Gui/MCCommandParse.h"
#include "Gui/MCCommandSuggest.h"
#include "Gui/MCTooltip.h" // MCLang: the selector tooltip texts (EntitySelectorParser.fillSelectorSuggestions)
#include "Internationalization/LocKeyFuncs.h" // FLocKeySetFuncs: the case-sensitive dedup of the merged suggestions
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Player/MCBlockInteractor.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockRegistry.h"
#include "Entity/MCEntityPick.h"
#include "Gui/MCTabList.h" // MCJava_CompareIgnoreCase
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"

// Forward decls; defined below in this file (unity build: declared above first use).
static void GMC_SuggItemStack(const FString& Remain, TArray<FString>& Out, int32& Off);
static void GMC_SuggBlockState(const FString& Remain, TArray<FString>& Out, int32& Off);
static void GMC_SuggEntity(const FString& Remain, bool bPlayersOnly, TArray<FString>& Out, int32& Off);

// String.startsWith: every text starts with the empty text, but FString::StartsWith("") says false
static bool GMC_SuggStarts(const FString& S, const FString& Prefix) { return Prefix.IsEmpty() || S.StartsWith(Prefix, ESearchCase::CaseSensitive); }

// SuggestionContext.java:39 MATCH_SPLITTER = CharMatcher.anyOf("._/")
bool GMC_SuggMatchesSubStr(const FString& Pattern, const FString& Input, int32 Index)
{
	// matchesSubStr (:302-315): while !input.startsWith(pattern, index), jump past the next splitter.
	while (!GMC_SuggStarts(Input.Mid(Index), Pattern)) // startsWith(pattern, index): match exactly at Index; UE StartsWith has no start-index overload
	{
		int32 S = -1;
		for (int32 I = Index; I < Input.Len(); ++I)
		{
			const TCHAR Ch = Input[I];
			if (Ch == TEXT('.') || Ch == TEXT('_') || Ch == TEXT('/')) { S = I; break; }
		}
		if (S < 0) return false;
		Index = S + 1;
	}
	return true;
}

// SuggestionContext.suggest (:257-267): remaining lowercased; values whose lowercase matchesSubStr it.
static void GMC_SuggSuggest(const TArray<FString>& Values, const FString& Remaining, TArray<FString>& Out)
{
	const FString Lower = Remaining.ToLower();
	for (const FString& V : Values) if (GMC_SuggMatchesSubStr(Lower, V.ToLower())) Out.Add(V);
}

// SuggestionContext.filterResources (:124-138): ids are "namespace:path" strings.
static void GMC_SuggFilterResources(const TArray<FString>& Ids, const FString& Contents, TArray<FString>& Out)
{
	int32 ColonPos = 0;
	const bool bHasNamespace = Contents.FindChar(TEXT(':'), ColonPos);
	for (const FString& Id : Ids)
	{
		if (bHasNamespace)
		{
			if (GMC_SuggMatchesSubStr(Contents, Id)) Out.Add(Id);
		}
		else
		{
			int32 Colon = INDEX_NONE;
			if (!Id.FindLastChar(TEXT(':'), Colon)) { if (GMC_SuggMatchesSubStr(Contents, Id)) Out.Add(Id); continue; }
			const FString NS = Id.Left(Colon), Path = Id.Mid(Colon + 1);
			if (GMC_SuggMatchesSubStr(Contents, NS) || GMC_SuggMatchesSubStr(Contents, Path)) Out.Add(Id);
		}
	}
}

// Strings.commonPrefix (filterResources :146): length of the shared prefix of A and B.
static int32 GMC_SuggCommonPrefix(const FString& A, const FString& B)
{
	const int32 N = FMath::Min(A.Len(), B.Len());
	int32 I = 0;
	while (I < N && A[I] == B[I]) ++I;
	return I;
}

// SuggestionContext.filterResources prefix variant (:140-152): empty contents -> all; else strip the
// common prefix with `prefix` and re-filter (empty common prefix -> nothing suggested).
static void GMC_SuggFilterResourcesPrefix(const TArray<FString>& Ids, const FString& Contents, const FString& Prefix, TArray<FString>& Out)
{
	if (Contents.IsEmpty()) { Out.Append(Ids); return; }
	const int32 CP = GMC_SuggCommonPrefix(Contents, Prefix);
	if (CP > 0) GMC_SuggFilterResources(Ids, Contents.Mid(CP), Out);
}

// SuggestionContext.suggestResource (:164-168): contents = remaining lower; suggest v.toString().
static void GMC_SuggSuggestResource(const TArray<FString>& Ids, const FString& Remaining, TArray<FString>& Out)
{
	GMC_SuggFilterResources(Ids, Remaining.ToLower(), Out);
}

// SuggestionContext.suggestResource with prefix (:154-158): suggest prefix + v.
static void GMC_SuggSuggestResourcePrefix(const TArray<FString>& Ids, const FString& Remaining, const FString& Prefix, TArray<FString>& Out)
{
	TArray<FString> Matched;
	GMC_SuggFilterResourcesPrefix(Ids, Remaining.ToLower(), Prefix, Matched);
	for (const FString& M : Matched) Out.Add(Prefix + M);
}

// ItemParser.suggestComponent (:257-271): filterResources over DATA_COMPONENT_TYPE, suggest id + suffix.
static void GMC_SuggSuggestComponent(const TArray<FString>& Ids, const FString& Remaining, const FString& Suffix, TArray<FString>& Out)
{
	TArray<FString> Matched;
	GMC_SuggFilterResources(Ids, Remaining.ToLower(), Matched);
	for (const FString& M : Matched) Out.Add(M + Suffix);
}

// Block ids: GMCBlockRegistry.States deduped by BlockIdx, registration order, "minecraft:"+Name.
static const TArray<FString>& GMC_SuggBlockIds()
{
	static TArray<FString> Ids;
	if (Ids.Num() > 0) return Ids;
	static TArray<bool> Seen;
	Seen.SetNumZeroed(65536);
	for (const FMCBlockState& S : GMCBlockRegistry.States)
		if (!Seen[S.BlockIdx]) { Seen[S.BlockIdx] = true; Ids.Add(TEXT("minecraft:") + S.Name); }
	return Ids;
}

// Item ids: MCItemIcons wire order (GItemNames), "minecraft:"+path.
static const TArray<FString>& GMC_SuggItemIds()
{
	static TArray<FString> Ids;
	if (Ids.Num() > 0) return Ids;
	Ids.Reserve(MCItemIcons::GItemCount);
	for (int32 I = 0; I < MCItemIcons::GItemCount; ++I) Ids.Add(TEXT("minecraft:") + FString(MCItemIcons::GItemNames[I]));
	return Ids;
}

// Data component ids: GCompTypes order, "minecraft:"+Name (ItemParser suggests only codec!=null entries,
// :262-265; the port has no codec data, every generated component is serializable).
static const TArray<FString>& GMC_SuggCompIds()
{
	static TArray<FString> Ids;
	if (Ids.Num() > 0) return Ids;
	Ids.Reserve(MCItemIcons::GCompTypeCount);
	for (int32 I = 0; I < MCItemIcons::GCompTypeCount; ++I) Ids.Add(TEXT("minecraft:") + FString(MCItemIcons::GCompTypes[I].Name));
	return Ids;
}

// Entity type ids: MCEntityTypes wire order, "minecraft:"+path.
static const TArray<FString>& GMC_SuggEntityTypeIds()
{
	static TArray<FString> Ids;
	if (Ids.Num() > 0) return Ids;
	Ids.Reserve(MCEntityTypes::GEntityTypeIdCount);
	for (int32 I = 0; I < MCEntityTypes::GEntityTypeIdCount; ++I) Ids.Add(TEXT("minecraft:") + FString(MCEntityTypes::GEntityTypeIds[I]));
	return Ids;
}

// Identifier char scan: GMC_IsIdentifierChar set [0-9a-z_:/.-] (MCCommandParse.cpp:200-203); returns end cursor.
static int32 GMC_SuggScanIdentifier(const FString& S, int32 C)
{
	while (C < S.Len())
	{
		const TCHAR Ch = S[C];
		const bool bOk = (Ch >= TEXT('0') && Ch <= TEXT('9')) || (Ch >= TEXT('a') && Ch <= TEXT('z'))
			|| Ch == TEXT('_') || Ch == TEXT(':') || Ch == TEXT('/') || Ch == TEXT('.') || Ch == TEXT('-');
		if (!bOk) break;
		++C;
	}
	return C;
}

static void GMC_SuggSkipWhitespace(const FString& S, int32& C)
{
	while (C < S.Len() && S[C] == TEXT(' ')) ++C;
}

// StringReader.readString: quoted ('"' or '\'') or unquoted (up to ' '); empty unquoted -> fail.
static int32 GMC_SuggReadString(const FString& S, int32 C, FString& Out)
{
	Out.Empty();
	GMC_SuggSkipWhitespace(S, C);
	if (C < S.Len() && (S[C] == TEXT('"') || S[C] == TEXT('\'')))
	{
		const TCHAR Quote = S[C];
		++C;
		while (C < S.Len() && S[C] != Quote) { Out.AppendChar(S[C]); ++C; }
		if (C < S.Len()) ++C;
		return C;
	}
	const int32 Start = C;
	while (C < S.Len() && FMCParseReader::IsUnquotedChar(S[C])) { Out.AppendChar(S[C]); ++C; }
	if (C == Start) Out.Empty(); // brigadier readString: empty unquoted -> READER_EXPECTED_STRING
	return C;
}

// TimeArgument.listSuggestions (:88-98): readFloat over the remaining; failure -> no suggestions; else
// suggest(UNITS.keySet(), builder.createOffset(start + reader.getCursor())). UNITS insertion order (:39-41).
static void GMC_SuggTime(const FString& Remain, TArray<FString>& Out, int32& Off)
{
	FMCParseReader R(Remain);
	R.ReadFloat();
	if (R.Failed()) return;
	TArray<FString> Units;
	Units.Add(TEXT("d")); Units.Add(TEXT("s")); Units.Add(TEXT("t")); Units.Add(TEXT(""));
	Off = R.GetCursor(); GMC_SuggSuggest(Units, Remain.Mid(Off), Out);
}

// TagParser.parseAsArgument extent (ItemParser.java:209): balanced {..}/[..], quoted string, or bare word.
static int32 GMC_SuggReadTagValue(const FString& S, int32 C)
{
	GMC_SuggSkipWhitespace(S, C);
	if (C >= S.Len()) return C;
	const TCHAR Ch = S[C];
	if (Ch == TEXT('{') || Ch == TEXT('['))
	{
		const TCHAR Close = Ch == TEXT('{') ? TEXT('}') : TEXT(']');
		int32 Depth = 0;
		while (C < S.Len())
		{
			const TCHAR T = S[C];
			if (T == TEXT('"') || T == TEXT('\''))
			{
				++C;
				while (C < S.Len() && S[C] != T) ++C;
				if (C < S.Len()) ++C;
				continue;
			}
			if (T == Ch) ++Depth;
			else if (T == Close && --Depth == 0) return C + 1;
			++C;
		}
		return C; // unterminated: parse fails at end; suggestions stay suggestNothing (ItemParser.java:168)
	}
	if (Ch == TEXT('"') || Ch == TEXT('\''))
	{
		++C;
		while (C < S.Len() && S[C] != Ch) ++C;
		return C < S.Len() ? C + 1 : C;
	}
	while (C < S.Len() && S[C] != TEXT(' ') && S[C] != TEXT(',') && S[C] != TEXT(']') && S[C] != TEXT('}')) ++C;
	return C;
}

static bool GMC_SuggFindComp(const FString& Name)
{
	// readComponentType (:191-205): DATA_COMPONENT_TYPE lookup; unknown -> setCursor(cursor)+throw.
	const FString Bare = Name.Contains(TEXT(":")) ? Name.Right(Name.Len() - Name.Find(TEXT(":")) - 1) : Name;
	for (const FString& Id : GMC_SuggCompIds()) if (Id == TEXT("minecraft:") + Bare) return true;
	return false;
}

// ItemArgument.listSuggestions -> ItemParser.fillSuggestions (ItemParser.java:99-111): a State reader at the
// argument start parses ignoring errors; the last visited suggestion provider applies at
// builder.createOffset(reader.getCursor()) (SuggestionsVisitor.resolveSuggestions :282-286).
static void GMC_SuggItemStack(const FString& Remain, TArray<FString>& Out, int32& Off)
{
	int32 C = 0;
	int32 Mode = 0; // 0 suggestItem, 1 nothing, 2 startComponents, 3 compAssignmentOrRemoval, 4 comp bare, 5 assignment, 6 nextOrEnd
	const int32 IdEnd = GMC_SuggScanIdentifier(Remain, C);
	const FString ItemId = Remain.Left(IdEnd);
	if (GMC_SuggItemIds().Contains(ItemId.Contains(TEXT(":")) ? ItemId : TEXT("minecraft:") + ItemId)) // readItem (:132-139): an unknown item puts the cursor back
	{
		C = IdEnd;
		Mode = 2; // suggestStartComponents (:125)
	}
	TArray<FString> Visited;
	if (Mode == 2 && C < Remain.Len() && Remain[C] == TEXT('['))
	{
		Mode = 1; // suggestNothing (:127) before readComponents
		++C; // expect('[') (:142)
		Mode = 3; // suggestComponentAssignmentOrRemoval (:143)
		while (C < Remain.Len() && Remain[C] != TEXT(']'))
		{
			GMC_SuggSkipWhitespace(Remain, C);
			if (C < Remain.Len() && Remain[C] == TEXT('!'))
			{
				++C; // skip (:149)
				Mode = 4; // suggestComponent (:150)
				const int32 TypeStart = C;
				const int32 TypeEnd = GMC_SuggScanIdentifier(Remain, C);
				const FString Type = Remain.Mid(TypeStart, TypeEnd - TypeStart);
				if (TypeEnd == TypeStart || !GMC_SuggFindComp(Type)) { C = TypeStart; break; } // readComponentType unknown (:191-205)
				if (Visited.Contains(Type)) { C = TypeEnd; break; } // ERROR_REPEATED_COMPONENT (:152-154), suggestions stay suggestComponent
				Visited.Add(Type);
				C = TypeEnd;
				Mode = 1; // suggestNothing (:157)
				GMC_SuggSkipWhitespace(Remain, C);
			}
			else
			{
				const int32 KeyStart = C;
				const int32 KeyEnd = GMC_SuggScanIdentifier(Remain, C);
				const FString Key = Remain.Mid(KeyStart, KeyEnd - KeyStart);
				if (KeyEnd == KeyStart || !GMC_SuggFindComp(Key)) { C = KeyStart; break; } // readComponentType (:160)
				if (Visited.Contains(Key)) { C = KeyEnd; break; } // ERROR_REPEATED_COMPONENT (:161-163)
				Visited.Add(Key);
				C = KeyEnd;
				Mode = 5; // suggestAssignment (:165)
				GMC_SuggSkipWhitespace(Remain, C);
				if (C >= Remain.Len() || Remain[C] != TEXT('=')) { break; } // expect('=') throws, cursor unchanged (:167)
				++C;
				Mode = 1; // suggestNothing (:168)
				GMC_SuggSkipWhitespace(Remain, C);
				C = GMC_SuggReadTagValue(Remain, C); // readComponent TAG_PARSER (:170)
				GMC_SuggSkipWhitespace(Remain, C);
			}
			Mode = 6; // suggestNextOrEndComponents (:174)
			if (C >= Remain.Len() || Remain[C] != TEXT(',')) break;
			++C; // skip (:179)
			GMC_SuggSkipWhitespace(Remain, C);
			Mode = 3; // suggestComponentAssignmentOrRemoval (:181)
			if (C >= Remain.Len()) break; // ERROR_EXPECTED_COMPONENT (:182-184), suggestions stay mode 3 at end
		}
		if (C < Remain.Len() && Remain[C] == TEXT(']')) { ++C; Mode = 1; } // expect(']') (:187), suggestNothing (:188); an error before it leaves the suggestions
	}
	const FString Remaining = Remain.Mid(C); Off = C;
	switch (Mode)
	{
	case 0: GMC_SuggSuggestResource(GMC_SuggItemIds(), Remaining, Out); break; // suggestItem (:246-248) = ITEM ELEMENTS
	case 2: if (Remaining.IsEmpty()) Out.Add(TEXT("[")); break; // suggestStartComponents (:217-225)
	case 3: Out.Add(TEXT("!")); GMC_SuggSuggestComponent(GMC_SuggCompIds(), Remaining, TEXT("="), Out); break; // suggestComponentAssignmentOrRemoval (:250-255)
	case 4: GMC_SuggSuggestComponent(GMC_SuggCompIds(), Remaining, TEXT(""), Out); break; // suggestComponent (:257-259)
	case 5: if (Remaining.IsEmpty()) Out.Add(TEXT("=")); break; // suggestAssignment (:238-244)
	case 6: if (Remaining.IsEmpty()) { Out.Add(TEXT(",")); Out.Add(TEXT("]")); } break; // suggestNextOrEndComponents (:227-236)
	default: break; // 1: suggestNothing
	}
}

struct FMCSuggBlockProp { FString Key; TArray<FString> Values; };

// GMCBlockRegistry states sharing a block name: keys in the first state's Props order (TMap iteration is
// arbitrary), values unioned per key across sibling states.
static void GMC_SuggBlockProps(const FString& BlockName, TArray<FMCSuggBlockProp>& OutProps)
{
	int32 First = INDEX_NONE;
	for (int32 I = 0; I < GMCBlockRegistry.States.Num(); ++I) if (GMCBlockRegistry.States[I].Name == BlockName) { First = I; break; }
	if (First == INDEX_NONE) return;
	for (const TPair<FString, FString>& KV : GMCBlockRegistry.States[First].Props)
		OutProps.Add({ KV.Key, TArray<FString>{ KV.Value } });
	for (const FMCBlockState& S : GMCBlockRegistry.States)
	{
		if (S.Name != BlockName) continue;
		for (const TPair<FString, FString>& KV : S.Props)
			for (FMCSuggBlockProp& P : OutProps)
				if (P.Key == KV.Key && !P.Values.Contains(KV.Value)) P.Values.Add(KV.Value);
	}
}

// suggestPropertyName / suggestPropertyNameOrEnd (BlockStateParser.java:169-175, :187-197): properties not
// already set whose name startsWith the lowercased remaining, suggested with "=" suffix.
static void GMC_SuggSuggestBlockPropertyName(const TArray<FMCSuggBlockProp>& Props, const TArray<FString>& SetProps, const FString& Remaining, TArray<FString>& Out)
{
	const FString Prefix = Remaining.ToLower();
	for (const FMCSuggBlockProp& P : Props)
		if (!SetProps.Contains(P.Key) && GMC_SuggStarts(P.Key, Prefix)) Out.Add(P.Key + TEXT("="));
}

// BlockStateArgument.listSuggestions (BlockStateArgument.java:47-49) -> BlockStateParser.fillSuggestions
// (:125-138, forTesting=false, allowNbt=true); same visitor-at-cursor pattern as the item parser.
static void GMC_SuggBlockState(const FString& Remain, TArray<FString>& Out, int32& Off)
{
	int32 C = 0;
	int32 Mode = 0; // 0 elements, 1 openPropsOrNbt, 2 propNameOrEnd, 3 propName, 4 equals, 5 values, 6 nextPropOrEnd, 7 openNbt, 8 nothing
	FString ValueProp;
	TArray<FMCSuggBlockProp> Props;
	TArray<FString> SetProps;
	const int32 IdStart = C;
	const int32 IdEnd = GMC_SuggScanIdentifier(Remain, C);
	if (IdEnd > IdStart)
	{
		const FString Id = Remain.Mid(IdStart, IdEnd - IdStart);
		const FString Path = Id.Contains(TEXT(":")) ? Id.Right(Id.Len() - Id.Find(TEXT(":")) - 1) : Id;
		bool bKnown = false;
		for (const FString& Bid : GMC_SuggBlockIds()) if (Bid.RightChop(10) == Path) { bKnown = true; break; } // readBlock (:355-364)
		if (bKnown)
		{
			C = IdEnd;
			GMC_SuggBlockProps(Path, Props);
			Mode = 1; // suggestOpenPropertiesOrNbt (:156)
		}
		else C = IdStart; // unknown block: setCursor(start)+throw (:360-363); suggestions stay suggestElement (:144) at start
	}
	// '#': readTag throws NO_TAGS_ALLOWED immediately when !forTesting (BlockStateParser.java:366-369), cursor stays
	// at '#'; suggestions stay suggestElement, and '#' is not a splitter so matchesSubStr matches no block id.
	if (Mode == 1 && C < Remain.Len() && Remain[C] == TEXT('['))
	{
		++C; // skip('[') (:382)
		Mode = 2; // suggestPropertyNameOrEnd (:383)
		GMC_SuggSkipWhitespace(Remain, C);
		bool bThrew = false;
		while (C < Remain.Len() && Remain[C] != TEXT(']'))
		{
			GMC_SuggSkipWhitespace(Remain, C);
			const int32 KeyStart = C;
			FString Key;
			C = GMC_SuggReadString(Remain, C, Key); // readString (:389)
			const FMCSuggBlockProp* Prop = Props.FindByPredicate([Key](const FMCSuggBlockProp& P) { return P.Key == Key; });
			if (!Prop) { C = KeyStart; bThrew = true; break; } // unknown property (:390-394): setCursor(keyStart)+throw
			if (SetProps.Contains(Key)) { C = KeyStart; bThrew = true; break; } // duplicate (:396-399)
			GMC_SuggSkipWhitespace(Remain, C);
			Mode = 4; // suggestEquals (:402)
			if (C >= Remain.Len() || Remain[C] != TEXT('=')) { bThrew = true; break; } // expect('=') (:403-405), cursor unchanged
			++C;
			GMC_SuggSkipWhitespace(Remain, C);
			Mode = 5; ValueProp = Key; // addSuggestions(builder, property) (:409): ALL possible values, unfiltered (:258-268)
			const int32 ValStart = C;
			FString Value;
			C = GMC_SuggReadString(Remain, C, Value); // setValue(property, readString) (:410-411)
			if (!Prop->Values.Contains(Value)) { C = ValStart; bThrew = true; break; } // setValue (:497): the cursor goes back to the value
			SetProps.Add(Key);
			Mode = 6; // suggestNextPropertyOrEnd (:412)
			GMC_SuggSkipWhitespace(Remain, C);
			if (C < Remain.Len())
			{
				if (Remain[C] == TEXT(',')) { ++C; Mode = 3; } // suggestPropertyName (:422-423)
				else if (Remain[C] != TEXT(']')) { bThrew = true; break; } // ERROR_EXPECTED_END_OF_PROPERTIES (:415-418), suggestions stay mode 6
				else break; // ']' ends the loop (:420-421)
			}
		}
		if (!bThrew)
		{
			if (C < Remain.Len()) { ++C; Mode = 7; } // skip ']' (:427-428), then suggestOpenNbt (:159); at end the throw (:430) leaves mode 6
		}
	}
	if (Mode == 7 && C < Remain.Len() && Remain[C] == TEXT('{'))
	{
		Mode = 8; // suggestNothing then readNbt (:163-166, allowNbt=true)
		C = GMC_SuggReadTagValue(Remain, C);
	}
	const FString Remaining = Remain.Mid(C); Off = C;
	switch (Mode)
	{
	case 0: GMC_SuggSuggestResource(GMC_SuggBlockIds(), Remaining, Out); break; // suggestElement (:345-347) = BLOCK ELEMENTS
	case 1: if (Remaining.IsEmpty() && Props.Num() > 0) Out.Add(TEXT("[")); break; // suggestOpenPropertiesOrNbt (:327-339); the "{" branch (:334-337) needs hasBlockEntity, FMCBlockState has no such flag
	case 2: if (Remaining.IsEmpty()) Out.Add(TEXT("]")); GMC_SuggSuggestBlockPropertyName(Props, SetProps, Remaining, Out); break; // suggestPropertyNameOrEnd (:169-175)
	case 3: GMC_SuggSuggestBlockPropertyName(Props, SetProps, Remaining, Out); break; // suggestPropertyName (:187-197)
	case 4: if (Remaining.IsEmpty()) Out.Add(TEXT("=")); break; // suggestEquals (:238-244)
	case 5: for (const FMCSuggBlockProp& P : Props) if (P.Key == ValueProp) for (const FString& V : P.Values) Out.Add(V); break; // addSuggestions (:258-268)
	case 6: if (Remaining.IsEmpty()) { Out.Add(TEXT("]")); if (SetProps.Num() < Props.Num()) Out.Add(TEXT(",")); } break; // suggestNextPropertyOrEnd (:246-256)
	default: break; // 7 openNbt: "{" needs hasBlockEntity (:214-220), skipped; 8: suggestNothing
	}
}

// EntityArgument.java:172-176: onlinePlayerNames, plus selectedEntities unless playersOnly.
static TArray<FString> GMC_SuggEntityNames(bool bPlayersOnly)
{
	TArray<FString> Names;
	for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) Names.Add(E.Name); // ClientSuggestionContext.java:61-69
	if (!bPlayersOnly)
	{
		// ClientSuggestionContext.selectedEntities (:81-85): the crosshair hitResult, if an entity, contributes its UUID.
		// Pick is a dup of MCHudArPick (MCHud.cpp:1043-1069) with the same eye/dir (:1088-1090).
		if (UMCConnection* Conn = MCSound_Connection())
		{
			const FVector Eye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.EyeHeight(), GMCPlayer.Pos.Z);
			const double PR = FMath::DegreesToRadians((double)GMCPlayer.XRot), YR = FMath::DegreesToRadians((double)GMCPlayer.YRot);
			const FVector Dir(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
			const double BlockRange = GMCPlayer.AttrBlockRange, EntityRange = GMCPlayer.AttrEntityRange;
			double Max = FMath::Max(BlockRange, EntityRange); int32 Eid = -1; FMCBlockHit Hit; MCEntityPick::FHit H;
			if (MCRaycastBlocks(*Conn, Eye, Dir, (float)Max, Hit)) Max = FVector::Dist(Eye, FVector(Hit.PosX + Hit.CursorX, Hit.PosY + Hit.CursorY, Hit.PosZ + Hit.CursorZ));
			if (MCEntityPick::Look(Conn->EntityStore, Eye, Dir, Max, H) && H.DistSqr < EntityRange * EntityRange) Eid = H.Owner;
			if (const FMCEntityRecord* Found = Eid >= 0 ? Conn->EntityStore.Entities.Find(Eid) : nullptr)
				Names.Add(Found->Uuid.ToString(EGuidFormats::DigitsWithHyphens)); // Entity.getStringUUID -> UUID.toString()
		}
	}
	return Names;
}

// fillSelectorSuggestions (EntitySelectorParser.java:465-472): the six selectors, unfiltered.
static void GMC_SuggAddSelectors(TArray<FString>& Out)
{
	Out.Add(TEXT("@p")); Out.Add(TEXT("@a")); Out.Add(TEXT("@r")); Out.Add(TEXT("@s")); Out.Add(TEXT("@e")); Out.Add(TEXT("@n"));
}

// Option state parsed so far, mirroring the EntitySelectorParser option states (EntitySelectorOptions.java
// canUse predicates :92-493). Registration order of the options (:92-493); Java's OPTIONS is a HashMap (:57).
struct FMCSuggSelState
{
	bool bNamePos = false, bNameNeg = false, bDistance = false, bLevel = false;
	bool bX = false, bY = false, bZ = false, bDX = false, bDY = false, bDZ = false, bRotX = false, bRotY = false;
	bool bLimit = false, bSort = false, bGamemodePos = false, bGamemodeNeg = false;
	bool bTeamPos = false, bTeamNeg = false, bTypePos = false, bTypeNeg = false;
	bool bScores = false, bAdvancements = false, bCurrent = false;
	bool CanUse(const FString& Key) const
	{
		if (Key == TEXT("name")) return !(bNamePos || bNameNeg);
		if (Key == TEXT("distance")) return !bDistance;
		if (Key == TEXT("level")) return !bLevel;
		if (Key == TEXT("x")) return !bX;
		if (Key == TEXT("y")) return !bY;
		if (Key == TEXT("z")) return !bZ;
		if (Key == TEXT("dx")) return !bDX;
		if (Key == TEXT("dy")) return !bDY;
		if (Key == TEXT("dz")) return !bDZ;
		if (Key == TEXT("x_rotation")) return !bRotX;
		if (Key == TEXT("y_rotation")) return !bRotY;
		if (Key == TEXT("limit")) return !bCurrent && !bLimit;
		if (Key == TEXT("sort")) return !bCurrent && !bSort;
		if (Key == TEXT("gamemode")) return !(bGamemodePos || bGamemodeNeg);
		if (Key == TEXT("team")) return !(bTeamPos || bTeamNeg);
		if (Key == TEXT("type")) return !(bTypePos || bTypeNeg);
		if (Key == TEXT("scores")) return !bScores;
		if (Key == TEXT("advancements")) return !bAdvancements;
		return true; // tag, nbt, predicate: ALWAYS_AVAILABLE (:318, :336, :493)
	}
};

// Option keys in registration order (EntitySelectorOptions.java:92-493); Java's OPTIONS is a HashMap (:57).
static const TArray<FString>& GMC_SuggSelOptionKeys()
{
	static TArray<FString> Keys;
	if (Keys.Num() == 0)
	{
		Keys.Add(TEXT("name")); Keys.Add(TEXT("distance")); Keys.Add(TEXT("level"));
		Keys.Add(TEXT("x")); Keys.Add(TEXT("y")); Keys.Add(TEXT("z"));
		Keys.Add(TEXT("dx")); Keys.Add(TEXT("dy")); Keys.Add(TEXT("dz"));
		Keys.Add(TEXT("x_rotation")); Keys.Add(TEXT("y_rotation"));
		Keys.Add(TEXT("limit")); Keys.Add(TEXT("sort")); Keys.Add(TEXT("gamemode"));
		Keys.Add(TEXT("team")); Keys.Add(TEXT("type")); Keys.Add(TEXT("tag"));
		Keys.Add(TEXT("nbt")); Keys.Add(TEXT("scores")); Keys.Add(TEXT("advancements")); Keys.Add(TEXT("predicate"));
	}
	return Keys;
}

// EntitySelectorOptions.suggestNames (:521-529): applicable option keys whose lowercase startsWith the
// lowercased remaining, suggested with "=" appended.
static void GMC_SuggSuggestSelNames(const FMCSuggSelState& S, const FString& Remaining, TArray<FString>& Out)
{
	const FString Prefix = Remaining.ToLower();
	for (const FString& K : GMC_SuggSelOptionKeys())
		if (S.CanUse(K) && GMC_SuggStarts(K.ToLower(), Prefix)) Out.Add(K + TEXT("="));
}

// EntityArgument.listSuggestions (EntityArgument.java:161-177): EntitySelectorParser at the argument start
// (allowsSelectors: ParseContext.java:17-19 permission-based, true for normal players), parse ignoring errors,
// then the last suggestion set applies at reader cursor (EntitySelectorParser.fillSuggestions :531-533).
static void GMC_SuggEntity(const FString& Remain, bool bPlayersOnly, TArray<FString>& Out, int32& Off)
{
	FMCSuggSelState S;
	int32 C = 0;
	int32 Mode = 0; // 0 nameOrSelector, 1 openOptions, 2 keyOrClose, 3 key, 4 nextOrClose, 5 name, 6 nothing, 7 custom
	int32 Custom = -1; // 0 sort, 1 gamemode, 2 type (modifier setSuggestions :173, :186-212, :256-274)
	bool bThrew = false;
	// EntitySelectorParser.shouldInvertValue: skipWhitespace, then consume '!' when present.
	auto ShouldInvert = [&Remain, &C]() -> bool
	{
		GMC_SuggSkipWhitespace(Remain, C);
		if (C < Remain.Len() && Remain[C] == TEXT('!')) { ++C; return true; }
		return false;
	};
	auto ReadWord = [&Remain, &C]() -> FString // readUnquotedString
	{
		FString W;
		while (C < Remain.Len() && FMCParseReader::IsUnquotedChar(Remain[C])) { W.AppendChar(Remain[C]); ++C; }
		return W;
	};
	if (C < Remain.Len() && Remain[C] == TEXT('@'))
	{
		++C; // parse (:450-456)
		if (C >= Remain.Len()) { GMC_SuggAddSelectors(Out); return; } // ERROR_MISSING_SELECTOR_TYPE (:188-190); suggestions stay suggestSelector (:187)
		const TCHAR Type = Remain[C];
		if (Type != TEXT('a') && Type != TEXT('e') && Type != TEXT('n') && Type != TEXT('p') && Type != TEXT('r') && Type != TEXT('s'))
		{ GMC_SuggAddSelectors(Out); return; } // ERROR_UNKNOWN_SELECTOR_TYPE (:203-206), suggestions stay suggestSelector
		++C;
		S.bCurrent = (Type == TEXT('s')); // currentEntity (:233-238)
		Mode = 1; // suggestOpenOptions (:243)
		if (C < Remain.Len() && Remain[C] == TEXT('['))
		{
			++C; // (:245)
			Mode = 2; // suggestOptionsKeyOrClose (:246)
			Mode = 3; // suggestOptionsKey (:276)
			GMC_SuggSkipWhitespace(Remain, C);
			while (C < Remain.Len() && Remain[C] != TEXT(']'))
			{
				GMC_SuggSkipWhitespace(Remain, C);
				const int32 KeyStart = C;
				FString Key;
				C = GMC_SuggReadString(Remain, C, Key); // readString (:282)
				// EntitySelectorOptions.get (:283, :508-519): unknown key or failing predicate -> rollbackAndThrow;
				// suggestions stay mode 3 (suggestOptionsKey). Keys are matched exactly as registered (lowercase).
				if (!GMC_SuggSelOptionKeys().Contains(Key) || !S.CanUse(Key)) { C = KeyStart; bThrew = true; break; }
				GMC_SuggSkipWhitespace(Remain, C);
				if (C >= Remain.Len() || Remain[C] != TEXT('=')) { C = KeyStart; bThrew = true; break; } // ERROR_EXPECTED_OPTION_VALUE (:285-288)
				++C;
				GMC_SuggSkipWhitespace(Remain, C);
				Mode = 6; // SUGGEST_NOTHING (:292) before modifier.handle (:293)
				Custom = -1;
				if (Key == TEXT("name")) // (:92-103)
				{
					const int32 Start = C;
					const bool bInv = ShouldInvert();
					FString Name;
					C = GMC_SuggReadString(Remain, C, Name);
					if (bInv ? S.bNameNeg : S.bNamePos) { C = Start; bThrew = true; } // ERROR_INAPPLICABLE (:97-99)
					else if (!Name.IsEmpty()) { if (bInv) S.bNameNeg = true; else S.bNamePos = true; } // markParsedElement (:101)
				}
				else if (Key == TEXT("distance") || Key == TEXT("level")) // (:104-123)
				{
					const int32 Start = C;
					const int32 TokStart = C;
					while (C < Remain.Len())
					{
						const TCHAR T = Remain[C];
						// MinMaxBounds.Doubles/Ints.fromReader: single value, "min..max", or "*" wildcard (:106, :116).
						if ((T >= TEXT('0') && T <= TEXT('9')) || T == TEXT('.') || T == TEXT('-') || T == TEXT('+') || T == TEXT('*')) ++C;
						else break;
					}
					const FString Tok = Remain.Mid(TokStart, C - TokStart);
					if (Tok.IsEmpty() || Tok.StartsWith(TEXT("-"))) { C = Start; bThrew = true; } // ERROR_RANGE_NEGATIVE / ERROR_LEVEL_NEGATIVE (:107-112, :117-122)
					else if (Key == TEXT("distance")) S.bDistance = true;
					else S.bLevel = true;
				}
				else if (Key == TEXT("x") || Key == TEXT("y") || Key == TEXT("z") || Key == TEXT("dx") || Key == TEXT("dy") || Key == TEXT("dz")
					|| Key == TEXT("x_rotation") || Key == TEXT("y_rotation")) // (:124-159) readDouble / FloatDegrees extent: [0-9+-.eE] scan
				{
					const int32 Start = C;
					while (C < Remain.Len())
					{
						const TCHAR T = Remain[C];
						if ((T >= TEXT('0') && T <= TEXT('9')) || T == TEXT('.') || T == TEXT('-') || T == TEXT('+') || T == TEXT('e') || T == TEXT('E')) ++C;
						else break;
					}
					if (C == Start) bThrew = true; // READER_INVALID_DOUBLE, cursor unchanged, suggestions stay SUGGEST_NOTHING
					else if (Key == TEXT("x")) S.bX = true;
					else if (Key == TEXT("y")) S.bY = true;
					else if (Key == TEXT("z")) S.bZ = true;
					else if (Key == TEXT("dx")) S.bDX = true;
					else if (Key == TEXT("dy")) S.bDY = true;
					else if (Key == TEXT("dz")) S.bDZ = true;
					else if (Key == TEXT("x_rotation")) S.bRotX = true;
					else S.bRotY = true;
				}
				else if (Key == TEXT("limit")) // (:160-169): readInt, count < 1 -> ERROR_LIMIT_TOO_SMALL
				{
					const int32 Start = C;
					if (C < Remain.Len() && Remain[C] == TEXT('-')) ++C;
					int32 Val = 0, Digits = 0;
					while (C < Remain.Len() && Remain[C] >= TEXT('0') && Remain[C] <= TEXT('9')) { Val = Val * 10 + (Remain[C] - TEXT('0')); ++C; ++Digits; }
					if (Digits == 0 || Val < 1) { C = Start; bThrew = true; }
					else S.bLimit = true; // markParsed (:168)
				}
				else if (Key == TEXT("sort")) // (:170-183): setSuggestions custom (:173) BEFORE setOrder, so an unknown value throws with it active
				{
					const int32 Start = C;
					const FString Name = ReadWord();
					Custom = 0;
					if (Name != TEXT("nearest") && Name != TEXT("furthest") && Name != TEXT("random") && Name != TEXT("arbitrary"))
					{ C = Start; Mode = 7; bThrew = true; } // ERROR_SORT_UNKNOWN (:180, rollbackAndThrow :501-506)
					else S.bSort = true; // markParsed (:182)
				}
				else if (Key == TEXT("gamemode")) // (:184-235): setSuggestions custom (:186-212) first; start (:213) precedes shouldInvertValue (:214)
				{
					const int32 Start = C;
					const bool bInv = ShouldInvert();
					Custom = 1;
					const FString Name = ReadWord().ToLower(); // GameType.byName (:219-220)
					const bool bOk = Name == TEXT("survival") || Name == TEXT("creative") || Name == TEXT("adventure") || Name == TEXT("spectator");
					if ((bInv ? S.bGamemodeNeg : S.bGamemodePos) || !bOk)
					{ C = Start; Mode = 7; bThrew = true; } // ERROR_INAPPLICABLE (:215-217) / ERROR_GAME_MODE_INVALID (:221-223)
					// On throw the custom gamemode suggester (:186-212) is active with a fresh state, so both
					// canParsePositive/NegativeElement are true (canUse keeps a second gamemode= out).
					else { if (bInv) S.bGamemodeNeg = true; else S.bGamemodePos = true; } // markParsedElement (:234)
				}
				else if (Key == TEXT("team")) // (:236-251): start (:238), invert (:239), read (:240), canParseElement check (:241-243)
				{
					const int32 Start = C;
					const bool bInv = ShouldInvert();
					ReadWord();
					if (bInv ? S.bTeamNeg : S.bTeamPos) { C = Start; bThrew = true; } // ERROR_INAPPLICABLE
					else { if (bInv) S.bTeamNeg = true; else S.bTeamPos = true; } // markParsedElement (:250)
				}
				else if (Key == TEXT("type")) // (:252-313): setSuggestions custom (:256-274) first
				{
					const int32 Start = C;
					const bool bInv = ShouldInvert();
					Custom = 2;
					if (C < Remain.Len() && Remain[C] == TEXT('#')) { C = Start; Mode = 7; bThrew = true; } // isTag (:277): the port has no entity-type tag registry, canParseTag is always false (:283-285)
					else if (bInv ? S.bTypeNeg : S.bTypePos) { C = Start; Mode = 7; bThrew = true; } // ERROR_INAPPLICABLE (:291-293)
					else
					{
						const int32 IdStart = C;
						const int32 IdEnd = GMC_SuggScanIdentifier(Remain, C);
						const FString Id = Remain.Mid(IdStart, IdEnd - IdStart);
						const FString Path = Id.Contains(TEXT(":")) ? Id.Right(Id.Len() - Id.Find(TEXT(":")) - 1) : Id;
						bool bKnown = false;
						for (const FString& Tid : GMC_SuggEntityTypeIds()) if (Tid.RightChop(10) == Path) { bKnown = true; break; }
						if (IdEnd == IdStart || !bKnown) { C = Start; Mode = 7; bThrew = true; } // Identifier.read fail / ERROR_ENTITY_TYPE_INVALID (:295-298)
						else { C = IdEnd; if (bInv) S.bTypeNeg = true; else S.bTypePos = true; } // markParsedElement (:308)
					}
				}
				else if (Key == TEXT("tag")) { ShouldInvert(); ReadWord(); } // (:314-318): invert + readUnquotedString, never throws
				else if (Key == TEXT("nbt")) { ShouldInvert(); C = GMC_SuggReadTagValue(Remain, C); } // (:319-336): parseCompoundAsArgument
				else if (Key == TEXT("scores") || Key == TEXT("advancements")) // (:337+, :384+): expect('{') then the compound
				{
					if (C >= Remain.Len() || Remain[C] != TEXT('{')) bThrew = true; // READER_EXPECTED '{'
					else { C = GMC_SuggReadTagValue(Remain, C); if (Key == TEXT("scores")) S.bScores = true; else S.bAdvancements = true; }
				}
				else C = GMC_SuggReadTagValue(Remain, C); // predicate: SNBT value, ALWAYS_AVAILABLE (:464+)
				if (bThrew) break;
				GMC_SuggSkipWhitespace(Remain, C);
				Mode = 4; // suggestOptionsNextOrClose (:295) overwrites the custom setSuggestions when handle succeeded
				if (C < Remain.Len())
				{
					if (Remain[C] == TEXT(',')) { ++C; Mode = 3; } // (:304-305)
					else if (Remain[C] != TEXT(']')) { bThrew = true; break; } // ERROR_EXPECTED_END_OF_OPTIONS (:298-300) throws past the skip; suggestions stay mode 4
					else break; // ']' ends the loop (:301)
				}
			}
			if (!bThrew && C < Remain.Len()) { ++C; Mode = 6; } // skip ']' (:309-311): suggestions become SUGGEST_NOTHING (:311); at end the throw (:313) leaves mode 4
		}
	}
	else
	{
		// parseNameOrUUID (:458 -> :251-273): canRead -> suggestions = suggestName (:252-254).
		if (C < Remain.Len()) Mode = 5;
		FString Name;
		const int32 NameStart = C;
		C = GMC_SuggReadString(Remain, C, Name);
		if (Name.IsEmpty() || Name.Len() > 16) C = NameStart; // not a UUID and invalid (:259-266): setCursor(start)+throw; suggestions stay suggestName
	}
	const TArray<FString> Names = GMC_SuggEntityNames(bPlayersOnly);
	const FString Remaining = Remain.Mid(C); Off = C;
	switch (Mode)
	{
	case 0: GMC_SuggSuggest(Names, Remaining, Out); GMC_SuggAddSelectors(Out); break; // suggestNameOrSelector (:474-481)
	case 1: Out.Add(TEXT("[")); break; // suggestOpenOptions (:496-499)
	case 2: Out.Add(TEXT("]")); GMC_SuggSuggestSelNames(S, Remaining, Out); break; // suggestOptionsKeyOrClose (:501-505)
	case 3: GMC_SuggSuggestSelNames(S, Remaining, Out); break; // suggestOptionsKey (:507-510)
	case 4: Out.Add(TEXT(",")); Out.Add(TEXT("]")); break; // suggestOptionsNextOrClose (:512-516)
	case 5: Off = 0; GMC_SuggSuggest(Names, Remain, Out); break; // suggestName (:483-487): sub at startPosition -> the whole remaining from the argument start
	case 6: break; // SUGGEST_NOTHING (:292)
	case 7: // custom setSuggestions, applied at the cursor (:531-533)
		if (Custom == 0) GMC_SuggSuggest({ TEXT("nearest"), TEXT("furthest"), TEXT("random"), TEXT("arbitrary") }, Remaining, Out); // sort (:173)
		else if (Custom == 1) // gamemode (:186-212): '!' prefix drops the normal forms; plain startsWith, no matchesSubStr
		{
			FString Prefix = Remaining.ToLower();
			bool bAddNormal = !S.bGamemodePos; // canParsePositiveElement (:188); state is fresh when the custom fires
			bool bAddInverted = !S.bGamemodeNeg; // canParseNegativeElement (:189)
			if (!Prefix.IsEmpty())
			{
				if (Prefix[0] == TEXT('!')) { bAddNormal = false; Prefix = Prefix.Mid(1); }
				else bAddInverted = false;
			}
			const TArray<FString> Modes = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }; // GameType.values() (:199)
			for (const FString& Name : Modes)
			{
				if (GMC_SuggStarts(Name.ToLower(), Prefix))
				{
					if (bAddInverted) Out.Add(TEXT("!") + Name);
					if (bAddNormal) Out.Add(Name);
				}
			}
		}
		else if (Custom == 2) // type (:256-274): negative first with "!" prefix, then positive; tags skipped (no entity tag registry in the port)
		{
			if (!S.bTypeNeg) GMC_SuggSuggestResourcePrefix(GMC_SuggEntityTypeIds(), Remaining, TEXT("!"), Out); // canParseNegativeElement (:257), fresh state
			if (!S.bTypePos) GMC_SuggSuggestResource(GMC_SuggEntityTypeIds(), Remaining, Out); // canParsePositiveElement (:261)
		}
		break;
	}
}

// Block, column and exact coordinates (BlockPosArgument :76-81, ColumnPosArgument :46-51, Vec3Argument :65-70, Vec2Argument :63-68):
// Coordinates.suggestRelevant/AbsoluteCoordinates, SuggestionContext.suggestCoordinates / suggestXZCoordinates, validator = the type's own reader.
static void GMC_SuggCoords(int32 Type, const FString& Remain, TArray<FString>& Out)
{
	const bool bExact = Type == 60 || Type == 61, bXZ = Type == 5 || Type == 60;
	FString X = TEXT("~"), Y = TEXT("~"), Z = TEXT("~"); // DEFAULT_GLOBAL
	if (Remain.StartsWith(TEXT("^"))) { X = Y = Z = TEXT("^"); } // DEFAULT_LOCAL
	else if (UMCConnection* Conn = MCSound_Connection())
	{
		// ClientSuggestionContext.relevantCoordinates / absoluteCoordinates: the block or the point under the crosshair
		const FVector Eye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.EyeHeight(), GMCPlayer.Pos.Z);
		const double PR = FMath::DegreesToRadians((double)GMCPlayer.XRot), YR = FMath::DegreesToRadians((double)GMCPlayer.YRot);
		const FVector Dir(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
		FMCBlockHit Hit;
		if (MCRaycastBlocks(*Conn, Eye, Dir, (float)GMCPlayer.AttrBlockRange, Hit))
		{
			auto Num = [bExact](int32 Block, double Cursor) { return bExact ? FString::Printf(TEXT("%.2f"), Block + Cursor) : LexToString(Block); };
			X = Num(Hit.PosX, Hit.CursorX); Y = Num(Hit.PosY, Hit.CursorY); Z = Num(Hit.PosZ, Hit.CursorZ);
		}
	}
	TArray<FString> F, Result; Remain.ParseIntoArray(F, TEXT(" "), false); // String.split(" "): trailing empty fields are dropped
	while (F.Num() && F.Last().IsEmpty()) F.Pop();
	const TCHAR* S = TEXT(" ");
	auto Try = [&Result, Type](const FString& Full, std::initializer_list<FString> Parts) { if (GMC_ArgReads(Type, Full)) { for (const FString& Q : Parts) Result.Add(Q); Result.Add(Full); } };
	if (bXZ)
	{
		if (Remain.IsEmpty()) Try(X + S + Z, { X });
		else if (F.Num() == 1) Try(F[0] + S + Z, {});
	}
	else if (Remain.IsEmpty()) Try(X + S + Y + S + Z, { X, X + S + Y });
	else if (F.Num() == 1) Try(F[0] + S + Y + S + Z, { F[0] + S + Y });
	else if (F.Num() == 2) Try(F[0] + S + F[1] + S + Z, {});
	GMC_SuggSuggest(Result, Remain, Out);
}

bool GMC_ArgSuggest(int32 ArgTypeId, const FString& Remain, bool bPlayersOnly, TArray<FString>& Out, int32& Off)
{
	Off = 0;
	switch (ArgTypeId)
	{
	case 28: GMC_SuggItemStack(Remain, Out, Off); return true;
	case 3: GMC_SuggBlockState(Remain, Out, Off); return true;
	case 12: GMC_SuggEntity(Remain, bPlayersOnly, Out, Off); return true;
	case 1: case 5: case 60: case 61: GMC_SuggCoords(ArgTypeId, Remain, Out); return true;
	case 4: // BoolArgumentType.listSuggestions
		for (const TCHAR* V : { TEXT("true"), TEXT("false") }) if (GMC_SuggStarts(V, Remain.ToLower())) Out.Add(V);
		return true;
	case 19: GMC_SuggSuggest({ TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }, Remain, Out); return true; // GameType.values()
	case 22: GMC_SuggSuggest({ TEXT("F00"), TEXT("FF0000") }, Remain, Out); return true; // HexColorArgument.EXAMPLES
	case 21: GMC_SuggSuggest({ TEXT("world_surface"), TEXT("ocean_floor"), TEXT("motion_blocking"), TEXT("motion_blocking_no_leaves") }, Remain, Out); return true; // keepAfterWorldgen
	case 58: GMC_SuggTime(Remain, Out, Off); return true;
	case 11: case 15: case 24: case 29: case 20: case 42: case 62: return true; // numbers and plain strings suggest nothing
	default: return false; // the server is asked
	}
}

// Q459: the client side of CommandDispatcher.getCompletionSuggestions, moved out of FMCChat::Edited (MCHudChat.cpp)
// and shared with the command block screen. Was MCHudChat.cpp:1410-1449, positions adapted: the leading '/' is
// optional here (CommandSuggestions.java:222-226 skips it when present; the chat always has it, ChatScreen.java:68).
bool MCSugg_Local(const FString& Command, int32 Cursor, const FMCParseResult& Parse, FMCCommandSuggest& Out)
{
	if (!GMCCommandTree.Nodes.IsValidIndex(GMCCommandTree.RootIndex)) return true; // no tree: the server has to answer
	const int32 Slash = Command.StartsWith(TEXT("/")) ? 1 : 0; // the node positions do not count the slash
	const FString Cmd = Slash ? Command.RightChop(1) : Command;
	const int32 Cur = Cursor - Slash; // Command is the input up to the cursor, so Cmd.Len() == Cursor - Slash
	auto Target = [](int32 I) { const FMCCommandNode& N = GMCCommandTree.Nodes[I]; return (N.Flags & 8) && GMCCommandTree.Nodes.IsValidIndex(N.Redirect) ? N.Redirect : I; };
	int32 Parent = GMCCommandTree.RootIndex, From = 0; // CommandContextBuilder.findSuggestionContext
	for (const FMCParseNode& PN : Parse.Nodes)
	{
		if (!GMCCommandTree.Nodes.IsValidIndex(PN.NodeIndex)) break;
		if (Cur <= PN.End) { From = PN.Start; break; }
		Parent = Target(PN.NodeIndex); From = PN.End + 1;
	}
	From = FMath::Clamp(From, 0, Cur); const FString Remain = Cmd.Mid(From);
	struct FSug { FString Text; int32 Off; FMCRichText Tip; }; TArray<FSug> All;
	bool bAsk = false;
	for (const int32 ChildIdx : GMCCommandTree.Nodes[Parent].Children)
	{
		if (!GMCCommandTree.Nodes.IsValidIndex(ChildIdx)) continue;
		const FMCCommandNode& Child = GMCCommandTree.Nodes[ChildIdx];
		if (Child.Type == 1) { if (Remain.IsEmpty() || Child.Name.ToLower().StartsWith(Remain.ToLower(), ESearchCase::CaseSensitive)) All.Add({ Child.Name, 0, FMCRichText() }); continue; }
		TArray<FString> Local; int32 Off = 0;
		if (Child.SuggestTypeId >= 0 || !GMC_ArgSuggest(Child.ArgTypeId, Remain, Child.bPlayersOnly, Local, Off)) { bAsk = true; continue; }
		for (const FString& T : Local)
		{
			FMCRichText Tip;
			if (Child.ArgTypeId == 12) // EntitySelectorParser.fillSelectorSuggestions, EntitySelectorOptions.suggestNames
			{
				static const TMap<FString, FString> Sel = { { TEXT("@p"), TEXT("nearestPlayer") }, { TEXT("@a"), TEXT("allPlayers") }, { TEXT("@r"), TEXT("randomPlayer") }, { TEXT("@s"), TEXT("self") }, { TEXT("@e"), TEXT("allEntities") }, { TEXT("@n"), TEXT("nearestEntity") } };
				if (const FString* K = Sel.Find(T)) Tip = MCPlainText(MCLang(*(TEXT("argument.entity.selector.") + *K)));
				else if (T.EndsWith(TEXT("="))) Tip = MCPlainText(MCLang(*(TEXT("argument.entity.options.") + T.LeftChop(1) + TEXT(".description"))));
			}
			All.Add({ T, Off, MoveTemp(Tip) });
		}
	}
	All.RemoveAll([&Remain](const FSug& S) { return S.Text.Equals(Remain.Mid(S.Off), ESearchCase::CaseSensitive); }); // SuggestionsBuilder.suggest: not what is typed already
	int32 Min = Remain.Len(); for (const FSug& S : All) Min = FMath::Min(Min, S.Off);
	for (FSug& S : All) S.Text = Remain.Mid(Min, S.Off - Min) + S.Text; // Suggestions.create: every one expanded to the widest range
	All.StableSort([](const FSug& A, const FSug& B) { return MCJava_CompareIgnoreCase(A.Text, B.Text) < 0; }); // Suggestion.compareToIgnoreCase
	TSet<FString, FLocKeySetFuncs> Seen;
	for (FSug& S : All) { bool bHad = false; Seen.Add(S.Text, &bHad); if (!bHad) { Out.Items.Add(S.Text); Out.Tips.Add(MoveTemp(S.Tip)); } }
	Out.Start = Slash + From + Min; Out.Length = Command.Len() - Out.Start;
	return bAsk;
}
