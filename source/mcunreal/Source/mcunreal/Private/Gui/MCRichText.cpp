// MCRichText: NBT chat components and legacy § strings to FMCRichText runs. Ported from CM/network/chat (Component, Style, ComponentSerialization, contents/*) and CM/util/StringDecomposer.
#include "Gui/MCRichText.h"
#include "Entity/MCSkins.h"
#include "Gui/MCGuiDraw.h"  // Q381: MCGui_PackFontResolve for the style value "font"
#include "Gui/MCTooltip.h"  // MCLang for the keybind display names
#include "Net/MCBuffer.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
THIRD_PARTY_INCLUDES_START
#include <unicode/ubidi.h>
#include <unicode/uchar.h>
#include <unicode/ushape.h>
#include <unicode/utf16.h>
THIRD_PARTY_INCLUDES_END
#include "Player/MCOptions.h" // GMCOptions.Keys = the KeyMapping ALL map (KeyMapping.java:20,103)

// Style with tri-state fields (Style.java:15-31: @Nullable per field, null = inherit); merged by Style.applyTo (Style.java:495-515).
struct FMCStyle
{
	bool bHasColor = false, bHasBold = false, bHasItalic = false, bHasUnderlined = false, bHasStrikethrough = false, bHasObfuscated = false, bHasShadowColor = false;
	int32 Color = 0; int32 Font = -1; int32 ShadowColor = 0; // -1 = inherit
	bool bBold = false, bItalic = false, bUnderlined = false, bStrikethrough = false, bObfuscated = false;
};

// Style.applyTo (Style.java:495-515): Child's set fields win, unset fields keep Parent's (covers both EMPTY cases).
static FMCStyle MC_ApplyTo(const FMCStyle& Parent, const FMCStyle& Child)
{
	FMCStyle R;
	R.Font = Child.Font >= 0 ? Child.Font : Parent.Font;
	R.bHasColor = Child.bHasColor || Parent.bHasColor; R.Color = Child.bHasColor ? Child.Color : Parent.Color;
	R.bHasBold = Child.bHasBold || Parent.bHasBold; R.bBold = Child.bHasBold ? Child.bBold : Parent.bBold;
	R.bHasItalic = Child.bHasItalic || Parent.bHasItalic; R.bItalic = Child.bHasItalic ? Child.bItalic : Parent.bItalic;
	R.bHasUnderlined = Child.bHasUnderlined || Parent.bHasUnderlined; R.bUnderlined = Child.bHasUnderlined ? Child.bUnderlined : Parent.bUnderlined;
	R.bHasStrikethrough = Child.bHasStrikethrough || Parent.bHasStrikethrough; R.bStrikethrough = Child.bHasStrikethrough ? Child.bStrikethrough : Parent.bStrikethrough;
	R.bHasObfuscated = Child.bHasObfuscated || Parent.bHasObfuscated; R.bObfuscated = Child.bHasObfuscated ? Child.bObfuscated : Parent.bObfuscated;
	R.bHasShadowColor = Child.bHasShadowColor || Parent.bHasShadowColor; R.ShadowColor = Child.bHasShadowColor ? Child.ShadowColor : Parent.ShadowColor; // Style.applyTo (Style.java:502-503)
	return R;
}

// One run from a resolved style; empty text dropped as PlainTextContents.create does (PlainTextContents.java:27-29).
static void MC_AddRun(FMCRichText& Out, const FMCStyle& S, const FString& Text)
{
	if (Text.IsEmpty()) return;
	FMCTextRun R;
	R.Text = Text; R.Font = (uint8)FMath::Max(0, S.Font);
	R.bHasColor = S.bHasColor; R.Color = S.Color;
	R.bBold = S.bBold; R.bItalic = S.bItalic; R.bUnderlined = S.bUnderlined; R.bStrikethrough = S.bStrikethrough; R.bObfuscated = S.bObfuscated;
	R.bHasShadowColor = S.bHasShadowColor; R.ShadowColor = S.ShadowColor;
	Out.Add(R);
}

// Component style keys of one component compound (Style.Serializer.MAP_CODEC, Style.java:598-613): "color" is a String (TextColor.CODEC is Codec.STRING), the five flags are TAG_Byte.
static FMCStyle MC_ReadStyle(const FNbtTag& Tag)
{
	FMCStyle S;
	if (const FNbtTag* C = Tag.Find(TEXT("color")); C && C->Type == ENbtType::String)
	{
		int32 Rgb = 0;
		if (MCTextColorParse(C->Str, Rgb)) { S.bHasColor = true; S.Color = Rgb; } // parse failure = codec error = field unset
	}
	if (const FNbtTag* Fo = Tag.Find(TEXT("font")); Fo && Fo->Type == ENbtType::String) S.Font = MCGui_PackFontResolve(Fo->Str); // Q381: the value is an Identifier (FontDescription.java); a pack font id resolves to >= 3, the old illageralt/alt rules stay as the fallback
	if (const FNbtTag* Sc = Tag.Find(TEXT("shadow_color")); Sc && Sc->Type == ENbtType::Int) { S.bHasShadowColor = true; S.ShadowColor = Sc->I; } // Style.java:601, ExtraCodecs.java:140 ARGB_COLOR_CODEC = Codec.INT on the NBT side
	static const TCHAR* Keys[] = { TEXT("bold"), TEXT("italic"), TEXT("underlined"), TEXT("strikethrough"), TEXT("obfuscated") };
	for (int32 i = 0; i < 5; ++i)
	{
		const FNbtTag* B = Tag.Find(Keys[i]);
		if (!B || B->Type != ENbtType::Byte) continue; // Codec.BOOL on the NBT side is TAG_Byte; wrong type = field unset
		const bool V = B->B != 0;
		switch (i)
		{
		case 0: S.bHasBold = true; S.bBold = V; break;
		case 1: S.bHasItalic = true; S.bItalic = V; break;
		case 2: S.bHasUnderlined = true; S.bUnderlined = V; break;
		case 3: S.bHasStrikethrough = true; S.bStrikethrough = V; break;
		default: S.bHasObfuscated = true; S.bObfuscated = V; break;
		}
	}
	return S;
}

// Component.tryCollapseToString (Component.java:42-44): plain-text contents, no siblings, empty style -> the text itself.
static bool MC_TryCollapseToString(const FNbtTag& Tag, FString& Out)
{
	if (Tag.Type == ENbtType::String) { Out = Tag.Str; return true; } // a bare string tag is Component.literal with Style.EMPTY (Component.java:95-97)
	if (Tag.Type != ENbtType::Compound) return false;
	const FNbtTag* Contents = Tag.Find(TEXT("contents")); if (!Contents) Contents = &Tag; // the contents codec is a map codec: its fields sit in the component itself
	if (Contents->Type == ENbtType::String) { Out = Contents->Str; }
	else
	{
		const FNbtTag* Text = Contents->Find(TEXT("text"));
		if (!Text || Text->Type != ENbtType::String) return false;
		Out = Text->Str;
	}
	if (Tag.Find(TEXT("extra"))) return false; // siblings present
	const FMCStyle S = MC_ReadStyle(Tag);
	return !S.bHasColor && !S.bHasBold && !S.bHasItalic && !S.bHasUnderlined && !S.bHasStrikethrough && !S.bHasObfuscated && !S.bHasShadowColor && S.Font < 0; // Style.isEmpty (Style.java:113-115) is this == EMPTY, and EMPTY carries shadowColor == null (Style.java:16)
}

static void MC_ComponentRuns(const FNbtTag& Tag, const FMCStyle& Parent, FMCRichText& Out, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth);

// Translatable arg part: literal text, or a component that did not collapse (TranslatableContents.getArgument, TranslatableContents.java:157-168).
struct MC_TransArg { FString Text; const FNbtTag* Comp; };

// TranslatableContents.decomposeTemplate (TranslatableContents.java:105-152) over the resolved pattern; on TranslatableFormatException the whole pattern is one literal part (decompose():99-101).
static void MC_TranslatableRuns(const FNbtTag& Contents, const FString& Key, const FString& Fallback, const FMCStyle& Eff, FMCRichText& Out,
	TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
{
	// decompose():93: format = fallback != null ? getOrDefault(key, fallback) : getOrDefault(key) (getOrDefault without default yields the key).
	const FString Pattern = Fallback.IsEmpty() ? Translate(Key, Key) : Translate(Key, Fallback);

	// "with" args (TranslatableContents.MAP_CODEC:45, ARG_CODEC:36-40): a string tag is the arg itself; a component collapses to its text or stays a component.
	TArray<MC_TransArg> Args;
	if (const FNbtTag* With = Contents.Find(TEXT("with")); With && With->Type == ENbtType::List)
	{
		for (const auto& El : With->List)
		{
			if (!El) continue;
			MC_TransArg A;
			const FNbtTag& E = *El;
			switch (E.Type) // ARG_CODEC (TranslatableContents.java:36-40): primitives render via arg.toString() (:163), components collapse or stay components
			{
			case ENbtType::String: A.Text = E.Str; A.Comp = nullptr; break;
			case ENbtType::Byte: A.Text = FString::FromInt(E.B); A.Comp = nullptr; break;
			case ENbtType::Short: A.Text = FString::FromInt(E.S); A.Comp = nullptr; break;
			case ENbtType::Int: A.Text = FString::FromInt(E.I); A.Comp = nullptr; break;
			case ENbtType::Long: A.Text = LexToString(E.L); A.Comp = nullptr; break;
			case ENbtType::Float: case ENbtType::Double:
				A.Text = FString::SanitizeFloat(E.Type == ENbtType::Float ? E.F : (float)E.D); // Java's toString always shows a decimal point
				if (!A.Text.Contains(TEXT(".")) && !A.Text.Contains(TEXT("e"))) A.Text += TEXT(".0");
				A.Comp = nullptr;
				break;
			default:
				if (MC_TryCollapseToString(E, A.Text)) A.Comp = nullptr;
				else A.Comp = &E;
				break;
			}
			Args.Add(A);
		}
	}

	auto IsDigit = [](TCHAR C) { return C >= TEXT('0') && C <= TEXT('9'); };
	auto IsAlpha = [](TCHAR C) { return (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('A') && C <= TEXT('Z')); };

	// Parts as (literal text, component) pairs; bFailed = TranslatableFormatException -> whole pattern literal (decompose():99-101).
	TArray<MC_TransArg> Parts;
	bool bFailed = false;
	int32 ReplacementIndex = 0, Current = 0;
	const int32 Len = Pattern.Len();
	while (!bFailed)
	{
		// FORMAT_PATTERN %(?:(\d+)\$)?([A-Za-z%]|$) (TranslatableContents.java:56): leftmost match from Current.
		int32 Start = INDEX_NONE, MatchEnd = -1;
		FString PosIndex;
		TCHAR FormatType = 0;
		bool bPos = false;
		for (int32 i = Current; i < Len; ++i)
		{
			if (Pattern[i] != TEXT('%')) continue;
			int32 J = i + 1;
			const int32 DStart = J;
			while (J < Len && IsDigit(Pattern[J])) ++J;
			int32 K = J;
			if (J > DStart)
			{
				if (K < Len && Pattern[K] == TEXT('$')) { bPos = true; K++; } // (\d+)\$ group matched
				else continue; // digits without '$': the optional group matches empty, so group 2 would need a digit at i+1 -> no match at i (regex backtracking)
			}
			if (K < Len)
			{
				if (!IsAlpha(Pattern[K]) && Pattern[K] != TEXT('%')) continue; // group 2 [A-Za-z%] fails, no match at i
				FormatType = Pattern[K];
				MatchEnd = K + 1;
			}
			else { FormatType = 0; MatchEnd = Len; } // group 2 matches $ (empty) at end of input
			if (bPos) PosIndex = Pattern.Mid(DStart, J - DStart);
			Start = i;
			break;
		}

		if (Start == INDEX_NONE)
		{
			const FString Tail = Pattern.Mid(Current); // decomposeTemplate():141-148
			if (Tail.Contains(TEXT("%"))) bFailed = true; // tail.indexOf(37) != -1 -> IllegalArgumentException
			else if (!Tail.IsEmpty()) { MC_TransArg P; P.Comp = nullptr; P.Text = Tail; Parts.Add(P); }
			break;
		}

		if (Start > Current)
		{
			const FString Prefix = Pattern.Mid(Current, Start - Current); // decomposeTemplate():115-122
			if (Prefix.Contains(TEXT("%"))) bFailed = true;
			else { MC_TransArg P; P.Comp = nullptr; P.Text = Prefix; Parts.Add(P); }
		}

		const FString FormatString = Pattern.Mid(Start, MatchEnd - Start); // substring(start, end), :125
		if (FormatType == TEXT('%') && FormatString == TEXT("%%"))
		{
			MC_TransArg P; P.Comp = nullptr; P.Text = TEXT("%"); Parts.Add(P); // TEXT_PERCENT, :126-127
		}
		else if (FormatType != TEXT('s'))
		{
			bFailed = true; // unsupported format -> TranslatableFormatException, :129-131
		}
		else
		{
			int32 Index;
			if (bPos)
			{
				int64 V = 0;
				for (TCHAR C : PosIndex) V = V * 10 + (C - TEXT('0'));
				Index = (int32)V - 1; // Integer.parseInt(group(1)) - 1, :134
			}
			else Index = ReplacementIndex++;
			if (Index < 0 || Index >= Args.Num()) bFailed = true; // getArgument out of range -> TranslatableFormatException, :157-167
			else Parts.Add(Args[Index]);
		}
		Current = MatchEnd;
	}

	if (bFailed)
	{
		MC_TransArg P; P.Comp = nullptr; P.Text = Pattern; Parts.Reset(); Parts.Add(P); // decompose():100 single literal part
	}

	for (const MC_TransArg& P : Parts)
	{
		if (P.Comp) MC_ComponentRuns(*P.Comp, Eff, Out, Translate, Depth + 1); // component arg visited with the current style, Component.java:57-62
		else MC_AddRun(Out, Eff, P.Text);
	}
}

// ObjectContents.java:18-49, shared with MCHudChat.cpp's reader. Fields are flattened into the contents map: the ObjectInfo
// discriminator "object" is "atlas"/"player" (ObjectInfos.java:9-13) and a compact form without the discriminator also matches (ComponentSerialization.java:87-90).
bool MCRichText_ObjectContents(const FNbtTag& Contents, FString& Out, bool& bResolved)
{
	bResolved = false; Out.Reset();
	const FNbtTag* ObjDisc = Contents.Find(TEXT("object"));
	const FNbtTag* ObjInfo = ObjDisc && ObjDisc->Type == ENbtType::Compound ? ObjDisc : &Contents; // the info map is the object compound when nested, else the contents itself
	const FNbtTag* ObjTypeTag = ObjDisc && ObjDisc->Type == ENbtType::String ? ObjDisc : ObjInfo->Find(TEXT("object"));
	const FString ObjType = ObjTypeTag && ObjTypeTag->Type == ENbtType::String ? ObjTypeTag->Str
		: ObjInfo->Find(TEXT("player")) ? TEXT("player") : ObjInfo->Find(TEXT("sprite")) ? TEXT("atlas") : FString();
	if (ObjType.IsEmpty()) return false; // no object fields at all
	if (ObjType != TEXT("player") && ObjType != TEXT("atlas")) return true; // unknown discriminator: the ObjectInfos codec would not match, nothing to draw (ObjectContents.java:36-38)
	if (ObjType == TEXT("player"))
	{
		// PlayerSprite.MAP_CODEC (PlayerSprite.java:10-13): "player" is a required ResolvableProfile, "hat" an optional bool defaulting true.
		const FNbtTag* Pl = ObjInfo->Find(TEXT("player"));
		FString Uuid; bool bHat = true, bOk = false;
		FMCProfile Pr; if (Pl && Pr.Read(*Pl)) { bOk = true; Uuid = MCSkin_Head(Pr); } // ResolvableProfile.CODEC: a name, or a compound
		if (const FNbtTag* H = ObjInfo->Find(TEXT("hat")); H && H->Type == ENbtType::Byte) bHat = H->B != 0; // Codec.BOOL on the NBT side is TAG_Byte; wrong type = the default true
		if (bOk) { bResolved = true; Out = FString::Printf(TEXT("\uFFFCP|%s|%d"), *Uuid, bHat ? 1 : 0); return true; } // ObjectContents.java:19,47-49: one '\uFFFC' placeholder, the picture rides after the char
		// PlayerSprite.defaultFallback (PlayerSprite.java:21-23): "[name head]" when the profile has a name, else "[unknown player head]". ResolvableProfile.CODEC (ResolvableProfile.java:35) is a bare name String or a compound with an optional "name" String (ResolvableProfile.java:139).
		FString Name; bool bHasName = false;
		if (Pl)
		{
			if (Pl->Type == ENbtType::String) { Name = Pl->Str; bHasName = true; }
			else if (const FNbtTag* Nm = Pl->Type == ENbtType::Compound ? Pl->Find(TEXT("name")) : nullptr; Nm && Nm->Type == ENbtType::String) { Name = Nm->Str; bHasName = true; }
		}
		Out = bHasName ? FString::Printf(TEXT("[%s head]"), *Name) : TEXT("[unknown player head]");
		return true;
	}
	// AtlasSprite.MAP_CODEC (AtlasSprite.java:11-16): "sprite" is a required Identifier, "atlas" an optional one defaulting minecraft:blocks (:10,13; AtlasIds.java:7).
	const FNbtTag* Sp = ObjInfo->Find(TEXT("sprite"));
	const FNbtTag* At = ObjInfo->Find(TEXT("atlas"));
	const FString Atlas = At && At->Type == ENbtType::String ? At->Str : FString();
	if (Sp && Sp->Type == ENbtType::String && !Sp->Str.IsEmpty())
	{
		FString AtlasPath = TEXT("blocks"); // the default id minecraft:blocks, its path part only
		if (!Atlas.IsEmpty()) { int32 C; AtlasPath = Atlas.FindChar(TEXT(':'), C) ? Atlas.Mid(C + 1) : Atlas; } // a bare id is namespace minecraft (Identifier.CODEC)
		bResolved = true; Out = FString::Printf(TEXT("\uFFFCA|%s|%s"), *AtlasPath, *Sp->Str); return true;
	}
	// AtlasSprite.defaultFallback (AtlasSprite.java:33-36): "[short]" for the default atlas, else "[short@atlasShort]"; toShortName (:28-30) is the path when the namespace is minecraft, else the full id. The atlas field is optional and defaults to minecraft:blocks (AtlasSprite.java:10,13; AtlasIds.java:7).
	auto ShortName = [](const FString& Id) { int32 C = INDEX_NONE; Id.FindChar(TEXT(':'), C); return C == INDEX_NONE ? Id : Id.Left(C) == TEXT("minecraft") ? Id.Mid(C + 1) : Id; };
	const FString Sprite = Sp && Sp->Type == ENbtType::String ? Sp->Str : FString();
	int32 AC = INDEX_NONE; Atlas.FindChar(TEXT(':'), AC);
	const bool bDefaultAtlas = Atlas.IsEmpty() || (AC == INDEX_NONE ? Atlas == TEXT("blocks") : Atlas.Left(AC) == TEXT("minecraft") && Atlas.Mid(AC + 1) == TEXT("blocks"));
	Out = bDefaultAtlas ? FString::Printf(TEXT("[%s]"), *ShortName(Sprite)) : FString::Printf(TEXT("[%s@%s]"), *ShortName(Sprite), *ShortName(Atlas));
	return true;
}

// Contents dispatch in bootstrap order (ComponentSerialization.java:115-123): text, translatable, keybind, score, selector, nbt, object; a codec only matches when its required field is present.
static void MC_ContentsRuns(const FNbtTag& Contents, const FMCStyle& Eff, FMCRichText& Out, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
{
	if (Contents.Type != ENbtType::Compound) { if (Contents.Type == ENbtType::String) MC_AddRun(Out, Eff, Contents.Str); return; }
	if (const FNbtTag* T = Contents.Find(TEXT("text")); T && T->Type == ENbtType::String)
	{
		MC_AddRun(Out, Eff, T->Str); // PlainTextContents MAP_CODEC, PlainTextContents.java:12-14
		return;
	}
	if (const FNbtTag* K = Contents.Find(TEXT("translate")); K && K->Type == ENbtType::String)
	{
		FString Fallback;
		if (const FNbtTag* F = Contents.Find(TEXT("fallback")); F && F->Type == ENbtType::String) Fallback = F->Str; // lenientOptionalFieldOf, TranslatableContents.java:44
		MC_TranslatableRuns(Contents, K->Str, Fallback, Eff, Out, Translate, Depth);
		return;
	}
	if (const FNbtTag* Kb = Contents.Find(TEXT("keybind")); Kb && Kb->Type == ENbtType::String)
	{
		// KeybindContents visits the resolved component with the current style (KeybindContents.java:34-41); the resolver (set at Minecraft.java:447) shows the bound key's name (KeyMapping.java:153-155,178-180).
		for (const FMCTextRun& KR : MCRichText_Keybind(Kb->Str, Translate)) MC_AddRun(Out, Eff, KR.Text); // the resolved component is a literal, so its runs keep Eff
		return;
	}
	if (const FNbtTag* Sc = Contents.Find(TEXT("score")); Sc && Sc->Type == ENbtType::Compound) return; // ScoreContents has no visitUnbounded override: the ComponentContents.java:8-14 default draws nothing client-side (the server resolves the score before sending, ScoreContents.java:59-86)
	if (const FNbtTag* Sel = Contents.Find(TEXT("selector")); Sel && Sel->Type == ENbtType::String)
	{
		MC_AddRun(Out, Eff, Sel->Str); // visitUnbounded emits selector.source(), SelectorContents.java:46-48
		return;
	}
	if (const FNbtTag* Nbt = Contents.Find(TEXT("nbt")); Nbt && Nbt->Type == ENbtType::String) return; // NbtContents has no visit override either: draws nothing client-side
	// ObjectContents, last in bootstrap order (ComponentSerialization.java:122); the contents to run text lives in MCRichText_ObjectContents, shared with MCHudChat.cpp's reader.
	FString ObjTxt; bool bResolved = false;
	if (MCRichText_ObjectContents(Contents, ObjTxt, bResolved))
	{
		// ObjectContents.java:33-49 resolve(): the validated object emits the '\uFFFC' placeholder run (ObjectContents.java:47-49), a failed one the "fallback" component (ObjectContents.java:22) or defaultFallback.
		if (bResolved) MC_AddRun(Out, Eff, ObjTxt);
		else if (const FNbtTag* Fb = Contents.Find(TEXT("fallback"))) MC_ComponentRuns(*Fb, Eff, Out, Translate, Depth + 1);
		else if (!ObjTxt.IsEmpty()) MC_AddRun(Out, Eff, ObjTxt);
	}
}

// InputConstants.getDisplayName port, mirroring MCBoundKeyMessage at MCKeyBindsScreen.cpp:15-40 (duplicated here under a unique name for the unity build).
static FString MC_KeyDisplayName(const FString& KeyName)
{
	if (KeyName.StartsWith(TEXT("key.mouse.")))
	{
		const FString Value = MCLang(*KeyName);
		if (Value != KeyName) return Value; // Language.getInstance().has(name) (InputConstants.java:320)
		FString Label = MCLang(TEXT("key.mouse")); int32 Dot = INDEX_NONE; KeyName.FindLastChar(TEXT('.'), Dot);
		return Dot != INDEX_NONE ? Label.Replace(TEXT("%1$s"), *KeyName.Mid(Dot + 1)) : Label;
	}
	if (KeyName == TEXT("key.keyboard.unknown")) return MCLang(TEXT("key.keyboard.unknown"));
	const FString Suffix = KeyName.StartsWith(TEXT("key.keyboard.")) ? KeyName.Mid(13) : FString();
	if (Suffix.Len() == 1 && (FChar::IsAlpha(Suffix[0]) || FChar::IsDigit(Suffix[0]))) return Suffix.ToUpper(); // single-char SDL name -> literal uppercased (InputConstants.java:314-315)
	return MCLang(*KeyName); // translatable(keyboardTranslationKey(name)) = the name itself (InputConstants.java:316)
}

// KeybindContents.getNestedComponent (KeybindContents.java:25-31) through the resolver set at Minecraft.java:447 = KeyMapping.createNameSupplier (KeyMapping.java:153-155):
// a known key mapping shows its bound key's display name (KeyMapping.java:178 KeyMapping.java:178-180
FMCRichText MCRichText_Keybind(const FString& Name, TFunctionRef<FString(const FString&, const FString&)> Translate)
{
	FMCRichText R; FMCTextRun T;
	const FMCKeyMapping* KM = GMCOptions.FindKey(Name); // KeyMapping.ALL.get(key) (KeyMapping.java:154); GMCOptions.Keys is the ported keyMappings array (MCOptions.h:29)
	if (KM && !KM->Key.IsEmpty()) T.Text = MC_KeyDisplayName(KM->Key);
	else T.Text = Translate(Name, Name); // Component.translatable(key): the key itself when the translation is missing
	if (!T.Text.IsEmpty()) R.Add(T);
	return R;
}

static void MC_ComponentRuns(const FNbtTag& Tag, const FMCStyle& Parent, FMCRichText& Out, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
{
	if (Depth > 16) return; // guard against runaway nesting in malformed tags
	switch (Tag.Type)
	{
	case ENbtType::String:
		MC_AddRun(Out, Parent, Tag.Str); // a plain string tag is Component.literal, inheriting the parent style (Component.java:95-97, :57-62)
		break;
	case ENbtType::List:
		// A list tag = first element with the rest appended as siblings (ComponentSerialization.createFromList, ComponentSerialization.java:74-82); every element keeps the inherited style.
		for (const auto& El : Tag.List) if (El) MC_ComponentRuns(*El, Parent, Out, Translate, Depth + 1);
		break;
	case ENbtType::Compound:
	{
		const FMCStyle Eff = MC_ApplyTo(Parent, MC_ReadStyle(Tag)); // visitUnbounded: selfStyle = style.applyTo(parentStyle), Component.java:58
		const FNbtTag* Contents = Tag.Find(TEXT("contents")); MC_ContentsRuns(Contents ? *Contents : Tag, Eff, Out, Translate, Depth + 1); // fields inline on the wire
		if (const FNbtTag* Extra = Tag.Find(TEXT("extra")))
		{
			if (Extra->Type == ENbtType::List) { for (const auto& El : Extra->List) if (El) MC_ComponentRuns(*El, Eff, Out, Translate, Depth + 1); } // siblings get selfStyle, Component.java:64-66
			else if (Extra->Type == ENbtType::String) MC_AddRun(Out, Eff, Extra->Str); // wire leniency, as MCConnection.cpp:205
		}
		break;
	}
	default:
		break;
	}
}

FMCRichText MCRichText_FromNbt(const FNbtTag& Tag, TFunctionRef<FString(const FString& Key, const FString& Fallback)> Translate)
{
	FMCRichText Out;
	MC_ComponentRuns(Tag, FMCStyle(), Out, Translate, 0); // top-level parent style is Style.EMPTY (Style.java:16)
	// Font and StringSplitter read every piece of text through StringDecomposer.iterateFormatted: section-sign codes style the rest of their own piece.
	bool bCodes = false; for (const FMCTextRun& R : Out) bCodes |= R.Text.Contains(TEXT("\u00A7")); if (!bCodes) return Out;
	FMCRichText Styled; for (const FMCTextRun& R : Out) { FMCRichText Part = MCRichText_FromLegacy(R.Text, R); for (FMCTextRun& Q : Part) { FMCTextRun Full = R; Full.Text = MoveTemp(Q.Text); Full.bHasColor = Q.bHasColor; Full.Color = Q.Color; Full.bBold = Q.bBold; Full.bItalic = Q.bItalic; Full.bUnderlined = Q.bUnderlined; Full.bStrikethrough = Q.bStrikethrough; Full.bObfuscated = Q.bObfuscated; Styled.Add(MoveTemp(Full)); } }
	return Styled;
}

bool MCTextColorParse(const FString& Color, int32& OutRgb)
{
	// TextColor.parseColor (TextColor.java:118-132).
	if (Color.StartsWith(TEXT("#")))
	{
		const FString Hex = Color.RightChop(1); // substring(1), Integer.parseInt(hex, 16)
		int32 Idx = 0;
		bool bNeg = false;
		const int32 L = Hex.Len();
		if (L && (Hex[0] == TEXT('+') || Hex[0] == TEXT('-'))) { bNeg = Hex[0] == TEXT('-'); Idx = 1; } // parseInt accepts a sign
		if (Idx >= L) return false; // parseInt("") -> NumberFormatException
		int64 V = 0;
		for (; Idx < L; ++Idx)
		{
			const TCHAR C = Hex[Idx];
			int32 D;
			if (C >= TEXT('0') && C <= TEXT('9')) D = C - TEXT('0');
			else if (C >= TEXT('a') && C <= TEXT('f')) D = C - TEXT('a') + 10;
			else if (C >= TEXT('A') && C <= TEXT('F')) D = C - TEXT('A') + 10;
			else return false; // NumberFormatException
			V = V * 16 + D;
			if (V > INT32_MAX) return false; // parseInt overflow -> NumberFormatException
		}
		if (bNeg) V = -V;
		if (V < 0 || V > 16777215) return false; // value out of range check, TextColor.java:122
		OutRgb = (int32)V & 16777215; // TextColor ctor masks with 16777215, TextColor.java:40
		return true;
	}
	// Named colours, TextColor.java:20-35.
	static const TCHAR* Names[] = { TEXT("black"), TEXT("dark_blue"), TEXT("dark_green"), TEXT("dark_aqua"), TEXT("dark_red"), TEXT("dark_purple"), TEXT("gold"), TEXT("gray"), TEXT("dark_gray"), TEXT("blue"), TEXT("green"), TEXT("aqua"), TEXT("red"), TEXT("light_purple"), TEXT("yellow"), TEXT("white") };
	static const int32 Rgb[] = { 0, 170, 43520, 43690, 11141120, 11141290, 16755200, 11184810, 5592405, 5592575, 5635925, 5636095, 16733525, 16733695, 16777045, 16777215 };
	for (int32 i = 0; i < 16; ++i)
		if (Color == Names[i]) { OutRgb = Rgb[i]; return true; }
	return false; // invalid colour name
}

namespace
{
	// ChatFormatting codes (ChatFormatting.java:8-29): colours 0-9 a-f, k obfuscated, l bold, m strikethrough, n underlined, o italic, r reset.
	bool MC_LegacyIsStyleCode(TCHAR C) { return C == TEXT('k') || C == TEXT('l') || C == TEXT('m') || C == TEXT('n') || C == TEXT('o'); }
	bool MC_LegacyIsColorCode(TCHAR C) { return (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f')); }

	// ChatFormatting colour -> RGB (TextColor.fromLegacyFormat TextColor.java:92-112, values TextColor.java:20-35).
	int32 MC_LegacyColorRgb(TCHAR C)
	{
		switch (C)
		{
		case TEXT('0'): return 0;        // black
		case TEXT('1'): return 170;      // dark_blue
		case TEXT('2'): return 43520;    // dark_green
		case TEXT('3'): return 43690;    // dark_aqua
		case TEXT('4'): return 11141120; // dark_red
		case TEXT('5'): return 11141290; // dark_purple
		case TEXT('6'): return 16755200; // gold
		case TEXT('7'): return 11184810; // gray
		case TEXT('8'): return 5592405;  // dark_gray
		case TEXT('9'): return 5592575;  // blue
		case TEXT('a'): return 5635925;  // green
		case TEXT('b'): return 5636095;  // aqua
		case TEXT('c'): return 16733525; // red
		case TEXT('d'): return 16733695; // light_purple
		case TEXT('e'): return 16777045; // yellow
		default: return 16777215;        // white ('f')
		}
	}
}

FMCRichText MCRichText_FromLegacy(const FString& S, const FMCTextRun& Base)
{
	// StringDecomposer.iterateFormatted (StringDecomposer.java:83-125) with current = reset = Base (:79-81).
	FMCStyle Cur;
	Cur.bHasColor = Base.bHasColor; Cur.Color = Base.Color;
	Cur.bHasShadowColor = Base.bHasShadowColor; Cur.ShadowColor = Base.ShadowColor; // current = reset = Base (StringDecomposer.java:80), so RESET restores the base shadow too (:97)
	Cur.bHasBold = Cur.bHasItalic = Cur.bHasUnderlined = Cur.bHasStrikethrough = Cur.bHasObfuscated = true; // Base is a concrete style
	Cur.bBold = Base.bBold; Cur.bItalic = Base.bItalic; Cur.bUnderlined = Base.bUnderlined; Cur.bStrikethrough = Base.bStrikethrough; Cur.bObfuscated = Base.bObfuscated;
	const FMCStyle BaseStyle = Cur;

	FMCRichText Out;
	FString Buf;
	FMCStyle RunStyle = Cur;
	auto Flush = [&]()
	{
		if (Buf.IsEmpty()) return;
		FMCTextRun R;
		R.Text = Buf;
		R.bHasColor = RunStyle.bHasColor; R.Color = RunStyle.Color;
		R.bBold = RunStyle.bBold; R.bItalic = RunStyle.bItalic; R.bUnderlined = RunStyle.bUnderlined; R.bStrikethrough = RunStyle.bStrikethrough; R.bObfuscated = RunStyle.bObfuscated;
		R.bHasShadowColor = RunStyle.bHasShadowColor; R.ShadowColor = RunStyle.ShadowColor; // legacy format codes never touch shadowColor (Style.applyLegacyFormat, Style.java:431-454)
		Out.Add(R);
		Buf.Reset();
	};

	const TCHAR ReplacementChar = (TCHAR)0xFFFD; // StringDecomposer.REPLACEMENT_CHAR, StringDecomposer.java:9
	const int32 Len = S.Len();
	for (int32 i = 0; i < Len; ++i)
	{
		const TCHAR Ch = S[i];
		if (Ch == TEXT('\u00A7')) // 167, StringDecomposer.java:89
		{
			if (i + 1 >= Len) break; // trailing section sign ends iteration, :90-92
			const TCHAR Code = FChar::ToLower(S[i + 1]); // ChatFormatting.getByCode lowercases, ChatFormatting.java:51-61
			if (MC_LegacyIsStyleCode(Code) || MC_LegacyIsColorCode(Code) || Code == TEXT('r'))
			{
				Flush(); // style change: close the current run
				if (Code == TEXT('r')) Cur = BaseStyle; // RESET -> resetStyle, StringDecomposer.java:97
				else if (MC_LegacyIsStyleCode(Code))
				{
					// Style.applyLegacyFormat style codes (Style.java:431-447): set the one flag, keep the rest.
					switch (Code)
					{
					case TEXT('k'): Cur.bObfuscated = true; break;
					case TEXT('l'): Cur.bBold = true; break;
					case TEXT('m'): Cur.bStrikethrough = true; break;
					case TEXT('n'): Cur.bUnderlined = true; break;
					default: Cur.bItalic = true; break; // 'o'
					}
				}
				else
				{
					// Colour code, Style.applyLegacyFormat default branch (Style.java:448-454): clears the other styles and sets the colour.
					Cur.bBold = Cur.bItalic = Cur.bUnderlined = Cur.bStrikethrough = Cur.bObfuscated = false;
					Cur.bHasColor = true;
					Cur.Color = MC_LegacyColorRgb(Code);
				}
				RunStyle = Cur;
			}
			++i; // the code char is consumed even when unknown, StringDecomposer.java:100
			continue;
		}
		if (Ch >= 0xD800 && Ch <= 0xDBFF) // high surrogate, StringDecomposer.java:101-118
		{
			if (i + 1 < Len && S[i + 1] >= 0xDC00 && S[i + 1] <= 0xDFFF) { Buf += Ch; Buf += S[i + 1]; ++i; } // pair passes through as UTF-16
			else Buf += ReplacementChar; // lone high surrogate -> 65533
			continue;
		}
		if (Ch >= 0xDC00 && Ch <= 0xDFFF) { Buf += ReplacementChar; continue; } // lone low surrogate -> 65533 (feedChar, StringDecomposer.java:11-13)
		Buf += Ch;
	}
	Flush();
	return Out;
}

// FormattedBidiReorder.reorder (:14-35)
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
