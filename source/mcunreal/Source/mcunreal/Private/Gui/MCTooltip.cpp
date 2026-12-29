// MCTooltip.cpp — LANG track implementation. See MCTooltip.h for the cite map.
#include "Gui/MCTooltip.h"
#include "HAL/IConsoleManager.h"
#include "Gui/MCScreen.h" // GMCScr + MCScreen_HitTestSlot (mc.lang.customname hover target)
#include "MCUnreal.h"
#include "UObject/ObjectPtr.h" // TObjectPtr definition (CoreMinimal.h only forward-declares it) for the MCLang_GetAtlas cache
#include "Generated/MCLangEff.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Render/MCTextureUtil.h"
#include "Net/MCPackAtlas.h" // MCPacks_Languages
#include "Net/MCServerPacks.h" // GMCServerPackLang / GMCServerPackLangVersion: assets/*/lang/en_us.json overrides (Q266)
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/Paths.h"
#include "HAL/ConsoleManager.h"

FString MCGPackLangFormat(const FString& S); // Net/MCServerPacks.cpp: Language.java UNSUPPORTED_FORMAT_PATTERN
TArray<FMCLangEffect> GMCLEffects;
TMap<int32, FString> GMCSCustomNames;
TMap<int32, FString> GMCSTooltipStyles; // Q87: tooltip_style component per menu slot (mc.lang.tooltipstyle cvar)

// Gate drivers (TASK-LANG Jobs 2/3 — Net/MCConnection.cpp discards the 0x88/0x50
// payloads and the item DataComponentPatch, so both paths are cvar-driven).
static TAutoConsoleVariable<FString> CVarLangCustomName(
	TEXT("mc.lang.customname"),
	TEXT(""),
	TEXT("LANG: custom_name text applied to the slot under the cursor when the value changes (empty clears)."),
	ECVF_SetByConsole);

static TAutoConsoleVariable<FString> CVarLangTooltipStyle(
	TEXT("mc.lang.tooltipstyle"),
	TEXT(""),
	TEXT("Q87: tooltip_style identifier (DataComponents.java:208-209) applied to the slot under the cursor when the value changes (empty clears); selects the tooltip/background|frame sprite variants (TooltipRenderUtil.java:31,:35)."),
	ECVF_SetByConsole);

static TAutoConsoleVariable<FString> CVarLangEffects(
	TEXT("mc.lang.effects"),
	TEXT(""),
	TEXT("LANG: comma-separated name:amplifier:durationTicks effect list (e.g. \"speed:1:1200\"); re-applied on change. durationTicks < 0 = infinite."),
	ECVF_SetByConsole);

// --- UTF-8 -> UTF-16 decode (mirrors Net/MCBuffer.h FMCReader::ReadUtf :161-188) ---
static FString MCLang_DecodeUtf8(const char* Src, int32 Len)
{
	TArray<TCHAR> Chars;
	Chars.Reserve(Len);
	int32 i = 0;
	while (i < Len)
	{
		const uint8 B0 = (uint8)Src[i];
		auto At = [&](int32 K) -> uint8 { return (i + K < Len) ? (uint8)Src[i + K] : (uint8)0x3F; };
		uint32 Codepoint;
		if ((B0 & 0x80) == 0) { Codepoint = B0; i += 1; }
		else if ((B0 & 0xE0) == 0xC0) { Codepoint = ((uint32)(B0 & 0x1F) << 6) | (At(1) & 0x3F); i += 2; }
		else if ((B0 & 0xF0) == 0xE0) { Codepoint = ((uint32)(B0 & 0x0F) << 12) | ((uint32)(At(1) & 0x3F) << 6) | (At(2) & 0x3F); i += 3; }
		else { Codepoint = ((uint32)(B0 & 0x07) << 18) | ((uint32)(At(1) & 0x3F) << 12) | ((uint32)(At(2) & 0x3F) << 6) | (At(3) & 0x3F); i += 4; }
		if (Codepoint > 0xFFFF)
		{
			const uint32 V = Codepoint - 0x10000;
			Chars.Add((TCHAR)(0xD800 + (V >> 10)));
			Chars.Add((TCHAR)(0xDC00 + (V & 0x3FF)));
		}
		else
		{
			Chars.Add((TCHAR)Codepoint);
		}
	}
	FString Result;
	const int32 Num = Chars.Num();
	if (Num > 0) Result.AppendChars(Chars.GetData(), Num);
	return Result;
}

// English as Minecraft has it, from the player's own copy: Data/lang/en_us.json, made by the setup (launcher/setup/build_content.py). None of these texts is in the program. Sorted, so that a lookup makes no string.
struct FMCEnglish { FString Key, Value; };
static const TArray<FMCEnglish>& MCLang_English()
{
	static const TArray<FMCEnglish> A = []
	{
		TArray<FMCEnglish> R; FString Text; TSharedPtr<FJsonObject> Root; const FString File = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/lang/en_us.json");
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) { UE_LOG(LogMCUnreal, Error, TEXT("LANG: %s is missing, the launcher makes it again"), *File); return R; }
		R.Reserve(Root->Values.Num()); for (const auto& KV : Root->Values) { FString S; if (KV.Value->TryGetString(S)) R.Add({ FString(KV.Key), MoveTemp(S) }); } R.Sort([](const FMCEnglish& X, const FMCEnglish& Y) { return FCString::Strcmp(*X.Key, *Y.Key) < 0; }); return R;
	}();
	return A;
}
static const FMCEnglish* MCLang_Find(const TCHAR* Key)
{
	const TArray<FMCEnglish>& A = MCLang_English(); int32 Lo = 0, Hi = A.Num() - 1;
	while (Lo <= Hi) { const int32 Mid = (Lo + Hi) / 2, C = FCString::Strcmp(*A[Mid].Key, Key); if (C == 0) return &A[Mid]; if (C < 0) Lo = Mid + 1; else Hi = Mid - 1; }
	return nullptr;
}
bool MCLang_Has(const TCHAR* Key) { return MCLang_Find(Key) != nullptr; } // Language.has

static TMap<FString, FString> GMCLangTable; static FString GMCLangCode = TEXT("en_us"), GMCLangWanted = TEXT("en_us"); static bool bMCLangRtl = false; // translations of the chosen language that differ from the English ones

FString MCLang_Code() { return GMCLangCode; }
bool MCLang_RightToLeft() { return bMCLangRtl; }

static const TArray<FMCLanguageRow>& MCLang_Own() // the languages of the game itself
{
	static const TArray<FMCLanguageRow> A = []
	{
		TArray<FMCLanguageRow> R; FString Text; TSharedPtr<FJsonValue> V; FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/lang/index.json")));
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), V) && V && V->Type == EJson::Array) for (const auto& E : V->AsArray()) { const TArray<TSharedPtr<FJsonValue>>& L = E->AsArray(); if (L.Num() == 4) R.Add({ L[0]->AsString(), L[1]->AsString(), L[2]->AsString(), L[3]->AsBool() }); }
		if (!R.Num()) R.Add({ TEXT("en_us"), TEXT("English"), TEXT("US"), false }); return R;
	}();
	return A;
}

const TArray<FMCLanguageRow>& MCLang_All() // LanguageManager.getLanguages: the game's and those of the packs (extractLanguages: the first definition counts), sorted by code
{
	static TArray<FMCLanguageRow> A; static int32 Of = -1; if (Of == MCPacks_Version()) return A; Of = MCPacks_Version(); A = MCLang_Own();
	for (const FMCPackLanguage& L : MCPacks_Languages()) if (!A.ContainsByPredicate([&L](const FMCLanguageRow& R) { return R.Code.Equals(L.Code, ESearchCase::CaseSensitive); })) A.Add({ L.Code, L.Name, L.Region, L.bRightToLeft });
	A.StableSort([](const FMCLanguageRow& X, const FMCLanguageRow& Y) { return X.Code.Compare(Y.Code, ESearchCase::CaseSensitive) < 0; }); return A;
}

FString MCLang_Selected() { return GMCLangWanted; }
void MCLang_PacksChanged()
{
	const FMCLanguageRow* L = MCLang_All().FindByPredicate([](const FMCLanguageRow& R) { return R.Code == GMCLangWanted; });
	if ((L ? GMCLangWanted : FString(TEXT("en_us"))) != GMCLangCode || (L && GMCLangCode != TEXT("en_us") && L->bRightToLeft != bMCLangRtl)) MCLang_Select(FString(GMCLangWanted));
}

void MCLang_Select(const FString& Code) // LanguageManager.setSelected + onResourceManagerReload; the packs are read again by the caller
{
	GMCLangWanted = Code.IsEmpty() ? FString(TEXT("en_us")) : Code; GMCLangTable.Empty(); bMCLangRtl = false; GMCLangCode = TEXT("en_us"); ++GMCServerPackLangVersion; if (Code == TEXT("en_us")) return;
	const FMCLanguageRow* L = MCLang_All().FindByPredicate([&Code](const FMCLanguageRow& R) { return R.Code == Code; }); if (!L) return; // unknown: English only
	if (!MCLang_Own().ContainsByPredicate([&Code](const FMCLanguageRow& R) { return R.Code == Code; })) { GMCLangCode = Code; bMCLangRtl = L->bRightToLeft; UE_LOG(LogMCUnreal, Log, TEXT("LANG: %s, of a resource pack"), *Code); return; } // its translations are in the packs only (GMCServerPackLangOwn)
	FString Text; TSharedPtr<FJsonObject> Root; if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/lang") / Code + TEXT(".json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) { UE_LOG(LogMCUnreal, Warning, TEXT("LANG: cannot read %s"), *Code); return; }
	GMCLangCode = Code; bMCLangRtl = L->bRightToLeft; GMCLangTable.Reserve(Root->Values.Num()); for (const auto& KV : Root->Values) { FString S; if (KV.Value->TryGetString(S)) GMCLangTable.Add(FString(KV.Key), MCGPackLangFormat(S)); }
	UE_LOG(LogMCUnreal, Log, TEXT("LANG: %s, %d translations"), *Code, GMCLangTable.Num());
}

FString MCLang(const TCHAR* Key)
{
	// ClientLanguage.loadFrom: English, the packs' English, the chosen language, the packs' version of it; the last one wins.
	if (GMCServerPackLangOwn.Num()) if (const FString* Own = GMCServerPackLangOwn.Find(FString(Key))) return *Own;
	if (GMCLangTable.Num()) if (const FString* T = GMCLangTable.Find(FString(Key))) return *T;
	if (const FString* Pack = GMCServerPackLang.Find(FString(Key))) return *Pack;
	const FMCEnglish* Found = MCLang_Find(Key); return Found ? Found->Value : FString(Key); // missing key -> the key itself: Language.java:96-97
}

FString MCLang_ItemName(int32 ItemId)
{
	static TMap<int32, FString> Cache;
	static int32 Ver = -1; // MCLang now returns pack overrides: drop the cache when the pack lang reloads (Q266)
	if (Ver != GMCServerPackLangVersion) { Cache.Empty(); Ver = GMCServerPackLangVersion; }
	if (const FString* Cached = Cache.Find(ItemId)) return *Cached;
	FString Result;
	if (ItemId >= 0 && ItemId < (int32)MCItemIcons::GItemCount)
	{
		const char* Path = MCItemIcons::GItemNames[ItemId]; // bare jar path (build_item_icons.py)
		// descriptionId rules (Item.java:391-397): prefer the block key when present.
		const FString BlockKey = FString::Printf(TEXT("block.minecraft.%hs"), Path);
		if (MCLang_Has(*BlockKey))
			Result = MCLang(*BlockKey);
		else
			Result = MCLang(*FString::Printf(TEXT("item.minecraft.%hs"), Path));
	}
	Cache.Add(ItemId, Result);
	return Result;
}

// --- VarInt reader (m264 FriendlyByteBuf.readVarInt) ---
static bool MCLang_ReadVarInt(const uint8* Data, int32 Len, int32& Off, int32& Out)
{
	uint32 Result = 0;
	int32 Shift = 0;
	while (Off < Len)
	{
		const uint8 B = Data[Off++];
		Result |= (uint32)(B & 0x7F) << Shift;
		if ((B & 0x80) == 0) { Out = (int32)Result; return true; }
		Shift += 7;
		if (Shift > 28) return false;
	}
	return false;
}

// ClientboundUpdateMobEffectPacket (m264 .../game/ClientboundUpdateMobEffectPacket.java:48-55):
// VarInt entityId + MobEffect holder varint + VarInt amplifier + VarInt duration + byte flags.
bool MCLang_ParseUpdateMobEffect(const uint8* Data, int32 Len, int32& Off,
	int32& OutEntityId, int32& OutEffectId, int32& OutAmplifier, int32& OutDuration, uint8& OutFlags)
{
	int32 Save = Off;
	int32 RawFlags = 0;
	if (!MCLang_ReadVarInt(Data, Len, Off, OutEntityId)) { Off = Save; return false; }
	if (!MCLang_ReadVarInt(Data, Len, Off, OutEffectId)) { Off = Save; return false; }
	if (!MCLang_ReadVarInt(Data, Len, Off, OutAmplifier)) { Off = Save; return false; }
	if (!MCLang_ReadVarInt(Data, Len, Off, OutDuration)) { Off = Save; return false; }
	if (Off >= Len) { Off = Save; return false; }
	RawFlags = Data[Off++];
	OutFlags = (uint8)RawFlags;
	return true;
}

// ClientboundRemoveMobEffectPacket (m264 record :10-17): VarInt entityId + VarInt effect.
bool MCLang_ParseRemoveMobEffect(const uint8* Data, int32 Len, int32& Off,
	int32& OutEntityId, int32& OutEffectId)
{
	int32 Save = Off;
	if (!MCLang_ReadVarInt(Data, Len, Off, OutEntityId)) { Off = Save; return false; }
	if (!MCLang_ReadVarInt(Data, Len, Off, OutEffectId)) { Off = Save; return false; }
	return true;
}

static int32 MCLang_FindEffectId(const TCHAR* Name)
{
	FTCHARToUTF8 Conv(Name);
	for (uint32 i = 0; i < MCLangEffGen::GEffectIconCount; ++i)
		if (strcmp(MCLangEffGen::GEffectIcons[i].Name, Conv.Get()) == 0)
			return (int32)i;
	return -1;
}

void MCLang_ApplyEffect(int32 EffectId, int32 Amplifier, int32 Duration, uint8 Flags)
{
	if (EffectId < 0 || EffectId >= (int32)MCLangEffGen::GEffectIconCount) return;
	for (FMCLangEffect& E : GMCLEffects)
		if (E.EffectId == EffectId) { E.Amplifier = Amplifier; E.Duration = Duration; E.Flags = Flags; return; }
	FMCLangEffect E;
	E.EffectId = EffectId; E.Amplifier = Amplifier; E.Duration = Duration; E.Flags = Flags;
	GMCLEffects.Add(E);
}

void MCLang_RemoveEffect(int32 EffectId)
{
	for (int32 i = GMCLEffects.Num() - 1; i >= 0; --i)
		if (GMCLEffects[i].EffectId == EffectId) GMCLEffects.RemoveAtSwap(i);
}

void MCLang_SetCustomNameForHoveredSlot(const FString& Name)
{
	int32 SX = 0, SY = 0;
	const int32 Idx = MCScreen_HitTestSlot(SX, SY);
	if (Idx < 0) return; // -999 inside bg off-slot, -1000 outside (MCScreen.h:111-114)
	if (Name.IsEmpty()) GMCSCustomNames.Remove(Idx);
	else GMCSCustomNames.Add(Idx, Name);
}

// Q87: same hovered-slot gate as the custom name (MCScreen_HitTestSlot, MCScreen.h:111-114).
void MCLang_SetTooltipStyleForHoveredSlot(const FString& Style)
{
	int32 SX = 0, SY = 0;
	const int32 Idx = MCScreen_HitTestSlot(SX, SY);
	if (Idx < 0) return;
	if (Style.IsEmpty()) GMCSTooltipStyles.Remove(Idx);
	else GMCSTooltipStyles.Add(Idx, Style);
}

void MCLang_TickEffects()
{
	// Duration tick-down; expiry at 0 (MobEffectInstance tick). Duration < 0 = infinite
	// (MobEffectUtil.java:18-20 isInfiniteDuration -> "effect.duration.infinite").
	for (int32 i = GMCLEffects.Num() - 1; i >= 0; --i)
	{
		FMCLangEffect& E = GMCLEffects[i];
		if (E.Duration > 0)
		{
			--E.Duration;
			if (E.Duration == 0) GMCLEffects.RemoveAtSwap(i);
		}
	}

	// mc.lang.effects cvar: re-apply the whole list on change.
	static FString LastEffects;
	const FString EffectsSpec = CVarLangEffects.GetValueOnGameThread();
	if (EffectsSpec != LastEffects)
	{
		LastEffects = EffectsSpec;
		GMCLEffects.Empty();
		TArray<FString> Entries;
		EffectsSpec.ParseIntoArray(Entries, TEXT(","), true);
		for (const FString& Entry : Entries)
		{
			FString Name, Rest, AmpStr, DurStr;
			if (!Entry.Split(TEXT(":"), &Name, &Rest)) continue;
			if (!Rest.Split(TEXT(":"), &AmpStr, &DurStr)) continue;
			const int32 EffectId = MCLang_FindEffectId(*Name);
			if (EffectId >= 0)
				MCLang_ApplyEffect(EffectId, FCString::Atoi(*AmpStr), FCString::Atoi(*DurStr),
					/*flags*/ 6); // VISIBLE|SHOW_ICON (ClientboundUpdateMobEffectPacket.java:17,:19-21)
		}
	}

	// mc.lang.customname cvar: apply to the hovered slot on change.
	static FString LastCustomName;
	const FString CustomName = CVarLangCustomName.GetValueOnGameThread();
	if (CustomName != LastCustomName)
	{
		LastCustomName = CustomName;
		MCLang_SetCustomNameForHoveredSlot(CustomName);
	}

	// Q87: mc.lang.tooltipstyle cvar: apply to the hovered slot on change (same gate as custom name).
	static FString LastTooltipStyle;
	const FString TooltipStyle = CVarLangTooltipStyle.GetValueOnGameThread();
	if (TooltipStyle != LastTooltipStyle)
	{
		LastTooltipStyle = TooltipStyle;
		MCLang_SetTooltipStyleForHoveredSlot(TooltipStyle);
	}
}

UTexture2D* MCLang_GetAtlas()
{
	static TObjectPtr<UTexture2D> Cached;
	if (Cached) return Cached;
	// Same proven path as the HUD/screen atlases (MCHudWidget.cpp:101-120):
	// PNG -> BGRA -> MCCreateTextureFromBGRA path A_ManualMipFill, bEotf=false (SRGB=1), nearest.
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mclangeff.png");
	TArray<uint8> Png;
	if (!FFileHelper::LoadFileToArray(Png, *Path))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("LANG atlas: cannot read %s"), *Path);
		return nullptr;
	}
	int32 W = 0, H = 0;
	TArray<uint8> BGRA;
	if (!MCDecodePngToBGRA(Png, W, H, BGRA))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("LANG atlas: PNG decode failed (%s)"), *Path);
		return nullptr;
	}
	Cached = MCCreateTextureFromBGRA(TEXT("mclangeff"), EMCVecTexPath::A_ManualMipFill,
		BGRA.GetData(), W, H, /*bEotf=*/false);
	UE_LOG(LogMCUnreal, Log, TEXT("LANG atlas loaded %dx%d from %s"), W, H, *Path);
	return Cached;
}

static FAutoConsoleCommand GMCTestLangs(TEXT("mc.test.langs"), TEXT("Loads every language in turn and logs a few of its lines"), FConsoleCommandDelegate::CreateLambda([]
{
	const FString Was = MCLang_Code();
	for (const FMCLanguageRow& R : MCLang_All()) { MCLang_Select(R.Code); UE_LOG(LogMCUnreal, Log, TEXT("LANGTEST %s|%d|%s|%s|%s"), *R.Code, MCLang_RightToLeft() ? 1 : 0, *MCLang(TEXT("menu.singleplayer")), *MCLang(TEXT("block.minecraft.stone")), *MCLang(TEXT("options.title"))); }
	MCLang_Select(Was);
}));
