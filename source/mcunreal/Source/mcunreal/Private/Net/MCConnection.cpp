#include "MCConnection.h"
#include "MCMem.h"
#include "Render/MCEnter.h"
#include "Net/MCProtocol.h"
#include "Net/MCRegistryData.h"
#include "Gui/MCServerDebug.h"
#include "Entity/MCSkins.h"
#include "Net/MCSignedChat.h"
#include "Gui/MCCommandParse.h"
#include "Gui/MCMenuRules.h"
#include "Net/MCAccount.h"
#include "Net/MCDebugValues.h"
#include "Net/MCItemHash.h"
#include "Net/MCLanFinder.h"
#include "Player/MCOwnRide.h"
#include "Net/MCServerSleep.h"
#include "Player/MCActions.h" // MCAct_CollidesWithState
#include "Entity/MCBodyPose.h" // MCBody_BedPosition
#include "Entity/MCEntityKeys.generated.h"
#include "Gui/MCKeyBindsScreen.h" // MCBoundKeyMessage
#include "Gui/MCNarrator.h"
#include "Player/MCHand.h"
#include "Entity/MCEyeHeight.h" // MCEntity_TypeEyeHeight — Entity.getEyeHeight stand-in for look-at/camera targets (Q485b)
#include "Player/MCPhysics.h"
#include "Player/MCOptions.h" // GMCOptions — SendClientInformation reads modelPart_/mainHand options (Options.buildPlayerInformation :1910-1928)
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h" // Q240: PLAY_CB_BLOCK_DESTRUCTION -> RecordBlockDestruction
#include "World/MCModels.h"
#include "World/MCBlockFx.h"
#include "World/MCSpecialBlocks.h"
#include "MCUnreal.h"
#include "Gui/MCItemTooltip.h" // MCPotion_Color
#include "Gui/MCHud.h"
#include "Net/MCServerPinger.h"
#include "Gui/MCGameScreens.h" // Q132: ClientboundAwardStatsPacket (0x04) -> GMCGameScreens.Stats
#include "Gui/MCMainMenu.h"    // Q189: GMCServerList accepted-code-of-conduct hash + MCMenu_SaveServerList + MCMenu_OpenCodeOfConduct
#include "Gui/MCHudState.h" // P5H HUD state (SET_HEALTH/SET_EXPERIENCE/SET_HELD_SLOT/SET_EQUIPMENT)
#include "World/MCPackItems.h"
#include "Gui/MCChat.h" // P6M: chat ring buffer (0x7D/0x22/0x41/0x20/0x18) + boot state
#include "Gui/MCHudChat.h" // Q305: MCHudChat_Flush — ChatListener.flushQueue (ChatListener.java:73-77) at handleConfigurationStart (CL.java:874)
#include "Gui/MCScreen.h" // P5INV: container screen model (0x13/0x14/0x15 non-zero containers, 0x3D OPEN_SCREEN)
#include "Net/MCRecipeSync.h" // Q103: ClientboundUpdateRecipesPacket (0x89) stonecutter/loom list state
#include "Net/MCRecipeBook.h" // Q133: recipe book store (0x4C add / 0x4D remove / 0x4E settings / 0x41 ghost)
#include "Net/MCDialog.h"     // Q150: ClientboundShowDialogPacket / ClientboundClearDialogPacket (CFG 0x12/0x13, play 0x8F/0x90)
#include "Net/MCGameRulePackets.h" // Q188: GMC_GAME_RULE_VALUES_PACKET (0x29) + MCGameRules_Read (MCGameRulePackets.h:12,21)
#include "Gui/MCRichText.h"   // Q133: MCRichText_FromNbt — recipe book trim-pattern Component NBT -> FMCRichText
#include "Net/MCTagStore.h" // Q176: ClientboundUpdateTagsPacket (CFG 0x0E / play 0x8A) -> GMCTags
#include "Net/MCCommandTree.h" // Q284: ClientboundCommandsPacket (CFG 0x15 / play 0x11) -> GMCCommandTree
#include "Net/MCServerPacks.h" // Q252: GMCServerPacks server resource packs (push/pop handlers, confirm screen, download feedback)
#include "Gui/MCTooltip.h" // TASK-LANG2 item 5: MCLang() en_us table for translatable components; item 3/4: effect + custom-name state
#include "Gui/MCDeathScreen.h" // TASK-COMBAT: GMCRespawnPackets (0x55) + GMCAddEntityCount (0x01) probes
#include "Entity/MCEntityTypeIds.generated.h" // entity_type net-id fallback (server omits the registry in 26.4)
#include "Generated/MCItemIcons.generated.h" // P5F: item wire-id → name table + component type kinds
#include "Sound/MCSoundManager.h"
#include "Sound/MCSoundLoops.h" // Q383: MCSoundLoops::StopPlaying on ClientboundRespawnPacket dimension change (handleRespawn :1221-1223)
#include "World/MCItemModels.h"
#include "World/MCMapStore.h" // Q81: ClientboundMapItemDataPacket (0x35) -> GMCMaps store
#include "World/MCAmbientParticles.h"
#include "World/MCParticleHooks.h"
#include "World/MCParticles.h"
#include "World/Particles/MCFireworkExplosion.h" // P7S: level-event (0x30) + server-sound (0x78) dispatch, place-sound hook on BLOCK_UPDATE
#include "Render/MCPostEffects.h" // Q307 item 2: ClientboundPostEffectsPacket (play 0x54 / cfg 0x0A) -> MCPostEffects::SetActive
#include "Gui/MCDebugCharts.h" // Q380: GMCChartTickTime (0x1F debug sample -> tickTimeLogger) + MCDChart_ShowFps (subscription request)
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
using namespace MCItemIcons;
#include "Misc/SecureHash.h"
#include "HAL/ConsoleManager.h" // P5F mc.inv.log cvar read
#include "Misc/Compression.h"
#include "zlib.h" // direct inflate in DecompressPayload (UE wrapper sanity-checks exact output size)
#include "Misc/FileHelper.h"
#include "Net/MCServerAddress.h" // Q171: MCServerAddress_Parse / MCServerAddress_Resolve (ServerAddress.java + ServerNameResolver SRV)
#include "Async/Async.h" // Q171: EAsyncExecution::Thread resolve off the game thread
#include "Misc/Paths.h"
#include "HAL/FileManager.h" // IFileManager::CreateFileWriter — append-only frames.bin dump (run5 fix 3)
#include "UObject/UnrealNames.h"

bool MCChunk_IsAir(uint32 StateId)
{
	if (StateId == 0) return true;
	static uint32 Other[2] = { 0, 0 }; // cave_air and void_air, one state each
	if (Other[1] == 0)
		for (uint32 I = 1, N = 0; I < 40000 && N < 2; ++I)
			if (const FMCBlockState* S = GMCBlockRegistry.GetState(I)) if (S->Name == TEXT("cave_air") || S->Name == TEXT("void_air")) Other[N++] = I;
	return StateId == Other[0] || StateId == Other[1];
}
bool GMCMenuJoinWasTransfer = false; // MCMainMenu.h: the failed-join title flag (CS:68-75 transferState != null -> connect.failed.transfer), set by ConnectToServer
// Q497: ClientPacketListener.clientLoaded (CPL.java:399), defined in Gui/MCGameScreens.cpp next to the level-load
// tracker port (the card's WRITE list has no headers): false at handleLogin (:485) / handleRespawn (:1217), true
// once notifyPlayerLoaded (:2597-2601) has sent ServerboundPlayerLoadedPacket for this level load.
extern bool GMCMinecartImprovements; // Entity/MCEntityStore.cpp
extern bool GMCLevelLoadClientLoaded;

// ---------- helpers ----------

// Component.translatable(key, args): each %s takes the next arg in order (MCLangArgs verbatim, MCCommandParse.cpp:13-23).
static FString MC_Q461_LangArgs(const TCHAR* Key, const TArray<FString>& Args)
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

// TickRateManager state (declared Net/MCProtocol.h): written by TICKING_STATE/TICKING_STEP below,
// read by the controller's entity tick (MCUnrealPlayerController.cpp TickEntities).
FMCTickRateManager GMC264TickRateManager;

// Q243: LocalPlayer.doLimitedCrafting — JoinGame bLimitedCrafting + game event 12 LIMITED_CRAFTING
// (ClientPacketListener.java:1504-1505 player.setDoLimitedCrafting(paramFloat == 1.0F)).
bool GMCDoLimitedCrafting = false;

// Extract the longest run of printable ASCII from a raw byte blob. Used to pull the human-readable
// reason out of 26.4 Component-serialized disconnect packets (a recursive NBT codec, not plain Utf).
static FString FMC_ExtractPrintable(const uint8* Data, int32 Size)
{
	FString Best, Cur;
	for (int32 i = 0; i < Size; ++i)
	{
		const uint8 C = Data[i];
		if (C >= 0x20 && C < 0x7F) Cur += (TCHAR)C;
		else { if (Cur.Len() > Best.Len()) Best = Cur; Cur.Empty(); }
	}
	if (Cur.Len() > Best.Len()) Best = Cur;
	return Best;
}

int32 FMC_ReadVarInt(const uint8* Data, int32 Size, int32& Cursor, int32& OutValue)
{
	// Returns: 1 = complete, 0 = incomplete (need more bytes, cursor at end), -1 = malformed
	uint32 Result = 0;
	uint32 Shift = 0;
	const int32 Start = Cursor;
	while (Cursor < Size)
	{
		const uint8 B = Data[Cursor++];
		Result |= (uint32)(B & 0x7F) << Shift;
		if ((B & 0x80) == 0)
		{
			OutValue = static_cast<int32>(Result);
			return 1;
		}
		Shift += 7;
		if (Shift > 28) break;
	}
	if (Cursor >= Size)
	{
		Cursor = Start;
		return 0; // incomplete
	}
	Cursor = Start;
	return -1; // malformed
}

// ---------- P6M chat component extraction (TASK-P6M JOB 4) ----------

// ChatFormatting color name -> legacy § code (net.minecraft.network.chat.ChatFormatting:
// BLACK('0'), DARK_BLUE('1') ... WHITE('f')). NBT component styles carry the color as this
// name string; hex "#rrggbb" colors (Style.Serializer) have no § equivalent -> dropped.
static TCHAR MC_LegacyColorCode(const FString& ColorName)
{
	if (ColorName == TEXT("black")) return TEXT('0');
	if (ColorName == TEXT("dark_blue")) return TEXT('1');
	if (ColorName == TEXT("dark_green")) return TEXT('2');
	if (ColorName == TEXT("dark_aqua")) return TEXT('3');
	if (ColorName == TEXT("dark_red")) return TEXT('4');
	if (ColorName == TEXT("dark_purple")) return TEXT('5');
	if (ColorName == TEXT("gold")) return TEXT('6');
	if (ColorName == TEXT("gray")) return TEXT('7');
	if (ColorName == TEXT("dark_gray")) return TEXT('8');
	if (ColorName == TEXT("blue")) return TEXT('9');
	if (ColorName == TEXT("green")) return TEXT('a');
	if (ColorName == TEXT("aqua")) return TEXT('b');
	if (ColorName == TEXT("red")) return TEXT('c');
	if (ColorName == TEXT("light_purple")) return TEXT('d');
	if (ColorName == TEXT("yellow")) return TEXT('e');
	if (ColorName == TEXT("white")) return TEXT('f');
	return TEXT('\0');
}

// Vanilla translatable-arg formatting (ComponentTranslationFormat.java / ChatFragment.java):
// "%s" consumes the next argument sequentially, "%n$s" argument n-1, "%%" a literal percent;
// anything else passes through. Args absent -> placeholder dropped.
static FString MC_FormatTranslateArgs(const FString& Pattern, const TArray<FString>& Args)
{
	FString Out;
	int32 Next = 0;
	for (int32 i = 0; i < Pattern.Len(); ++i)
	{
		const TCHAR C = Pattern[i];
		if (C != TEXT('%')) { Out += C; continue; }
		int32 J = i + 1, Num = -1;
		while (J < Pattern.Len() && Pattern[J] >= TEXT('0') && Pattern[J] <= TEXT('9'))
		{
			Num = Num < 0 ? Pattern[J] - TEXT('0') : Num * 10 + (Pattern[J] - TEXT('0'));
			++J;
		}
		if (J < Pattern.Len() && Pattern[J] == TEXT('$')) ++J; // "%n$s" positional marker (ComponentTranslationFormat.java)
		if (J < Pattern.Len() && Pattern[J] == TEXT('s'))
		{
			const int32 Idx = Num >= 0 ? Num - 1 : Next++;
			if (Idx >= 0 && Idx < Args.Num()) Out += Args[Idx];
			i = J;
			continue;
		}
		if (J < Pattern.Len() && Pattern[J] == TEXT('%')) { Out += TEXT('%'); i = J; continue; }
		Out += C;
	}
	return Out;
}

// Recursive text extraction from a chat Component NBT tag. Wire format per
// ComponentSerialization.java:93-113 (TRUSTED_STREAM_CODEC): a plain literal string component
// serializes as TAG_String; a styled component as a Compound with keys "contents" (string or
// nested component), "extra" (List of sibling components), style keys "color"/"bold"/"italic"/
// "underlined"/"strikethrough"/"obfuscated", and translatables as "translate"/"key" + "with".
// The JSON shape ("text" key) is also accepted — it appears in 0x41 SignedMessageBody content
// strings and SLS status JSON. Output carries vanilla legacy § codes.
static void MC_ExtractJsonText(const FString& Json, FString& Out); // defined below

// TAG_String component path: a renamed block's CustomName / title arrives as a String NBT
// CONTAINING a JSON component ({"text":"Cont2Chest"}) — Paper serializes the stored String
// verbatim — so parse the JSON shape instead of dumping raw JSON into the UI (run-4
// 0a_renamed FAIL: title showed "{"text":"Cont2Chest"}"). Plain literals pass through.
static void MC_AppendComponentString(const FString& Str, FString& Out)
{
	if (Str.StartsWith(TEXT("{"))) MC_ExtractJsonText(Str, Out);
	else Out += Str;
}

static void MC_ExtractComponentText(const FNbtTag& Tag, FString& Out, int32 Depth = 0)
{
	if (Depth > 16) return;
	switch (Tag.Type)
	{
	case ENbtType::String:
		MC_AppendComponentString(Tag.Str, Out); // server literals may already carry § codes
		break;
	case ENbtType::List:
		for (const auto& El : Tag.List) MC_ExtractComponentText(*El, Out, Depth + 1);
		break;
	case ENbtType::Compound:
	{
		// Style prefix for THIS component's own text.
		FString Prefix;
		if (const FNbtTag* Color = Tag.Find(TEXT("color")); Color && Color->Type == ENbtType::String && !Color->Str.StartsWith(TEXT("#")))
		{
			const TCHAR Code = MC_LegacyColorCode(Color->Str);
			if (Code) Prefix += FString::Printf(TEXT("§%c"), Code);
		}
		{
			static const TCHAR* StyleKeys[] = { TEXT("bold"), TEXT("italic"), TEXT("underlined"), TEXT("strikethrough"), TEXT("obfuscated") };
			static const TCHAR StyleCodes[] = { TEXT('l'), TEXT('o'), TEXT('n'), TEXT('m'), TEXT('k') };
			for (int32 i = 0; i < 5; ++i)
				if (const FNbtTag* B = Tag.Find(StyleKeys[i]); B && B->Type == ENbtType::Byte && B->B != 0)
					Prefix += FString::Printf(TEXT("§%c"), StyleCodes[i]);
		}
		FString Payload;
		if (const FNbtTag* Contents = Tag.Find(TEXT("contents")))
		{
			if (Contents->Type == ENbtType::String) MC_AppendComponentString(Contents->Str, Payload);
			else MC_ExtractComponentText(*Contents, Payload, Depth + 1);
		}
		else if (const FNbtTag* TextTag = Tag.Find(TEXT("text")))
		{
			if (TextTag->Type == ENbtType::String) MC_AppendComponentString(TextTag->Str, Payload);
			else MC_ExtractComponentText(*TextTag, Payload, Depth + 1);
		}
		else if (const FNbtTag* KeyTag = Tag.Find(TEXT("translate")))
		{
			// TASK-LANG2 item 5: resolve the key through the vanilla en_us table (MCLang,
			// MCTooltip.cpp binary search; miss -> key itself) and format "with" args
			// java-style. Vanilla fallback order (ComponentTranslationFormat.java):
			// lang entry -> component "fallback" -> raw key.
			const FString Key = KeyTag->Type == ENbtType::String ? KeyTag->Str : FString();
			TArray<FString> Args;
			if (const FNbtTag* With = Tag.Find(TEXT("with")); With && With->Type == ENbtType::List)
				for (const auto& El : With->List) { FString S; MC_ExtractComponentText(*El, S, Depth + 1); Args.Add(S); }
			FString Pattern = MCLang(*Key);
			if (Pattern == Key)
				if (const FNbtTag* Fb = Tag.Find(TEXT("fallback")); Fb && Fb->Type == ENbtType::String)
					Pattern = Fb->Str;
			Payload = MC_FormatTranslateArgs(Pattern, Args);
		}
		if (!Payload.IsEmpty())
		{
			if (Prefix.IsEmpty()) Out += Payload;
			else Out += Prefix + Payload + TEXT("§r"); // §r resets at the component boundary
		}
		if (const FNbtTag* Extra = Tag.Find(TEXT("extra")); Extra && (Extra->Type == ENbtType::List || Extra->Type == ENbtType::String))
			MC_ExtractComponentText(*Extra, Out, Depth + 1);
		break;
	}
	default:
		break;
	}
}

// Extract display text from a chat JSON string (0x41 SignedMessageBody.Packed content,
// stringUtf8(256)). Two shapes: a bare legacy string ("hello" — § codes pass through) and a
// JSON object with a "text" key ({"text":"hello","color":"gold"}). Hand-rolled minimal parser
// (top-level "text"/"color" values only; no nesting).
static void MC_ExtractJsonText(const FString& Json, FString& Out)
{
	const FString Trimmed = Json.TrimStartAndEnd();
	if (!Trimmed.StartsWith(TEXT("{")))
	{
		Out += Trimmed;
		return;
	}
	auto ParseStringValue = [&Trimmed](int32 FromIdx, FString& Val) -> bool
	{
		int32 i = FromIdx;
		while (i < Trimmed.Len() && Trimmed[i] != TEXT(':')) ++i;
		if (i >= Trimmed.Len()) return false;
		++i;
		while (i < Trimmed.Len() && Trimmed[i] == TEXT(' ')) ++i;
		if (i >= Trimmed.Len() || Trimmed[i] != TEXT('"')) return false;
		++i;
		while (i < Trimmed.Len() && Trimmed[i] != TEXT('"'))
		{
			if (Trimmed[i] == TEXT('\\') && i + 1 < Trimmed.Len())
			{
				++i;
				const TCHAR E = Trimmed[i];
				if (E == TEXT('n')) Val += TEXT('\n');
				else if (E == TEXT('t')) Val += TEXT('\t');
				else Val += E; // \" \\ \/ — \u escapes passed through (not decoded)
			}
			else Val += Trimmed[i];
			++i;
		}
		return true;
	};
	FString ColorCode;
	{
		const int32 ColorIdx = Trimmed.Find(TEXT("\"color\""));
		FString ColorName;
		if (ColorIdx != INDEX_NONE && ParseStringValue(ColorIdx, ColorName))
		{
			const TCHAR Code = MC_LegacyColorCode(ColorName);
			if (Code) ColorCode = FString::Printf(TEXT("§%c"), Code);
		}
	}
	FString TextVal;
	const int32 TextIdx = Trimmed.Find(TEXT("\"text\""));
	if (TextIdx != INDEX_NONE && ParseStringValue(TextIdx, TextVal))
	{
		if (ColorCode.IsEmpty()) Out += TextVal;
		else Out += ColorCode + TextVal + TEXT("§r");
	}
	else
	{
		Out += Trimmed; // unrecognized JSON shape: dump raw
	}
}

// P6M MessageSignatureCache replica (MessageSignatureCache.java:12-77): 128-entry array of
// recently received signatures; the packed id used by DELETE_CHAT (0x20) is the cache index.
// Approximation vs vanilla: push() is a plain append (no LRU reshuffle of evicted entries),
// and only the packet's own signature is pushed (lastSeen entries are skipped when reading).
static TArray<TArray<uint8>> GMCChatSigCache;

static TArray<uint8> MC_CopySignature(const uint8* Sig256)
{
	TArray<uint8> Out;
	Out.Append(Sig256, 256);
	return Out;
}

static void MC_PushSignature(const uint8* Sig256)
{
	GMCChatSigCache.Add(MC_CopySignature(Sig256));
	while (GMCChatSigCache.Num() > 128) GMCChatSigCache.RemoveAt(0);
}

static int32 MC_PackSignature(const uint8* Sig256)
{
	const TArray<uint8> Key = MC_CopySignature(Sig256);
	for (int32 i = GMCChatSigCache.Num() - 1; i >= 0; --i)
		if (GMCChatSigCache[i] == Key) return i;
	return -1;
}

// Skip an inline ChatType holder payload (ChatType.STREAM_CODEC = ByteBufCodecs.holder(CHAT_TYPE,
// DIRECT_STREAM_CODEC), ChatType.java:26). HolderId == 0 -> Identifier Utf + two
// ChatTypeDecorations (chat + narration; ChatTypeDecoration.java:22-28: Utf translation key +
// VarInt parameter count + VarInt Parameter enum ids + TRUSTED Style NBT tag each).
static void MC_SkipInlineChatType(FMCReader& R)
{
	R.ReadUtf(); // Identifier
	for (int32 d = 0; d < 2; ++d)
	{
		R.ReadUtf(); // translation key
		const int32 ParamCount = R.ReadVarInt();
		for (int32 p = 0; p < ParamCount; ++p) R.ReadVarInt(); // Parameter enum ids (0 sender/1 target/2 content)
		FNbtTag Style;
		FMCNbt_ReadTag(R, Style, false); // Style.Serializer TRUSTED NBT
	}
}

// ---- P6M chat component NBT reader (key-preserving) ----
// FMCNbt_ReadPayload's Compound branch (MCBuffer.cpp:76-90) stashes the entry name in
// FNbtTag::Str and then lets the String payload OVERWRITE Str with the value — so for
// {"translate":"multiplayer.player.joined"} the map key becomes "multiplayer.player.joined"
// and Find("translate") misses (run-52 SYSHex ground truth). MCBuffer.* is off-limits for P6M,
// so chat cases use this local replica of the same wire format (NbtIo writeUTF names,
// [type][name][payload] entries, 0 = TAG_End) that keeps the entry name out of FNbtTag::Str.
static FString MC_ChatNbt_ReadName(FMCReader& R)
{
	const int32 Len = (int32)R.ReadUShort();
	const int32 Take = FMath::Max(0, FMath::Min(Len, R.Remaining()));
	const uint8* Src = R.Peek(Take);
	R.Skip(Take);
	TArray<TCHAR> Chars;
	Chars.Reserve(Take);
	int32 i = 0;
	while (i < Take)
	{
		const uint8 B0 = Src[i];
		uint32 Cp;
		if ((B0 & 0x80) == 0) { Cp = B0; i += 1; }
		else if ((B0 & 0xE0) == 0xC0) { Cp = ((uint32)(B0 & 0x1F) << 6) | (Src[i + 1] & 0x3F); i += 2; }
		else if ((B0 & 0xF0) == 0xE0) { Cp = ((uint32)(B0 & 0x0F) << 12) | ((uint32)(Src[i + 1] & 0x3F) << 6) | (Src[i + 2] & 0x3F); i += 3; }
		else { Cp = ((uint32)(B0 & 0x07) << 18) | ((uint32)(Src[i + 1] & 0x3F) << 12) | ((uint32)(Src[i + 2] & 0x3F) << 6) | (Src[i + 3] & 0x3F); i += 4; }
		if (Cp > 0xFFFF)
		{
			const uint32 V = Cp - 0x10000;
			Chars.Add((TCHAR)(0xD800 + (V >> 10)));
			Chars.Add((TCHAR)(0xDC00 + (V & 0x3FF)));
		}
		else Chars.Add((TCHAR)Cp);
	}
	FString Result;
	const int32 Num = Chars.Num();
	if (Num > 0) Result.AppendChars(Chars.GetData(), Num);
	return Result;
}

static bool MC_ChatNbt_ReadPayload(FMCReader& R, FNbtTag& Out, ENbtType Type)
{
	// Broken data must not end the game: no count larger than what is left, no nesting deeper than NbtAccounter allows (512), no reading on at the end. The packet is then given up, as in Java.
	static thread_local int32 Depth = 0; struct FDeeper { FDeeper() { ++Depth; } ~FDeeper() { --Depth; } } Deeper; if (Depth > 513) return false;
	switch (Type)
	{
	case ENbtType::End: return true;
	case ENbtType::Byte: Out.B = R.ReadByte(); Out.Type = Type; return true;
	case ENbtType::Short: Out.S = R.ReadShort(); Out.Type = Type; return true;
	case ENbtType::Int: Out.I = R.ReadInt(); Out.Type = Type; return true;
	case ENbtType::Long: Out.L = R.ReadLong(); Out.Type = Type; return true;
	case ENbtType::Float: Out.F = R.ReadFloat(); Out.Type = Type; return true;
	case ENbtType::Double: Out.D = R.ReadDouble(); Out.Type = Type; return true;
	case ENbtType::ByteArray:
	{
		const int32 Len = R.ReadInt();
		Out.ByteArray = R.ReadBytes(Len);
		Out.Type = Type;
		return true;
	}
	case ENbtType::String:
		Out.Str = MC_ChatNbt_ReadName(R);
		Out.Type = Type;
		return true;
	case ENbtType::List:
	{
		const int8 ElemType = R.ReadByte();
		const int32 Len = R.ReadInt(); if (Len > R.Remaining() || (Len > 0 && ElemType == 0)) return false; if (Len <= 0) { Out.Type = Type; return true; }
		Out.Type = Type;
		Out.ListElementType.SetNum(Len);
		for (int32 i = 0; i < Len; ++i) Out.ListElementType[i] = static_cast<ENbtType>(ElemType);
		Out.List.SetNum(Len);
		for (int32 i = 0; i < Len; ++i)
		{
			TUniquePtr<FNbtTag> Elem = MakeUnique<FNbtTag>();
			if (!MC_ChatNbt_ReadPayload(R, *Elem, static_cast<ENbtType>(ElemType))) return false;
			Out.List[i] = MoveTemp(Elem);
		}
		return true;
	}
	case ENbtType::Compound:
	{
		Out.Type = Type;
		while (true)
		{
			if (R.Remaining() <= 0) return false;
			const int8 TagType = R.ReadByte();
			if (TagType == 0) break; // TAG_End
			FString EntryName = MC_ChatNbt_ReadName(R); // name kept separate from Str
			FNbtTag Entry;
			if (!MC_ChatNbt_ReadPayload(R, Entry, static_cast<ENbtType>(TagType))) return false;
			Out.Compound.Add(MoveTemp(EntryName), MakeUnique<FNbtTag>(MoveTemp(Entry)));
		}
		return true;
	}
	case ENbtType::IntArray:
	{
		const int32 Len = R.ReadInt(); if (Len < 0 || Len > R.Remaining() / 4) return false;
		Out.IntArray.SetNum(Len);
		for (int32 i = 0; i < Len; ++i) Out.IntArray[i] = R.ReadInt();
		Out.Type = Type;
		return true;
	}
	case ENbtType::LongArray:
	{
		const int32 Len = R.ReadInt(); if (Len < 0 || Len > R.Remaining() / 8) return false;
		Out.LongArray.SetNum(Len);
		for (int32 i = 0; i < Len; ++i) Out.LongArray[i] = R.ReadLong();
		Out.Type = Type;
		return true;
	}
	}
	return false;
}

static bool MC_ChatNbt_ReadTag(FMCReader& R, FNbtTag& Out)
{
	const int8 TagType = R.ReadByte();
	if (TagType == 0) { Out.Type = ENbtType::End; return true; }
	Out.Type = static_cast<ENbtType>(TagType);
	return MC_ChatNbt_ReadPayload(R, Out, static_cast<ENbtType>(TagType));
}

// Holder<SoundEvent>: 0 = name and optional fixed range in the packet, else registry id + 1 (built-in registry, the same ids on both sides).
template <typename TRegs> static FString MC_ReadSoundHolder(FMCReader& R, const TRegs& Registries)
{
	const int32 Id = R.ReadVarInt();
	if (Id == 0) { const FString N = R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); return N; }
	const auto* Entries = Registries.Find(TEXT("minecraft:sound_event"));
	return Entries && Entries->IsValidIndex(Id - 1) ? (*Entries)[Id - 1].Key : FString(MCBlockFx::SoundName(Id - 1));
}

FGuid UMCConnection::DeriveOfflineProfileId(const FString& Name)
{
	// Vanilla offline-mode UUID: Java UUID.nameUUIDFromBytes(("OfflinePlayer:" + name).getBytes(UTF_8))
	// = MD5 with UUID v3 version/variant bits set.
	const FString Input = FString::Printf(TEXT("OfflinePlayer:%s"), *Name);
	const FString Hex = FMD5::HashAnsiString(*Input);
	uint8 Md5[16];
	for (int32 i = 0; i < 16; ++i)
	{
		FString ByteStr = Hex.Mid(i * 2, 2);
		Md5[i] = (uint8)FCString::Atoi(*ByteStr);
	}
	uint64 Most = 0, Least = 0;
	for (int32 i = 0; i < 8; ++i) Most = (Most << 8) | Md5[i];
	for (int32 i = 8; i < 16; ++i) Least = (Least << 8) | Md5[i];
	Most = (Most & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000003000ULL; // version 3
	Least = (Least & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL; // IETF variant: java.util.UUID.nameUUIDFromBytes clears bits 62-63, sets bit 63

	FGuid G;
	G.A = (uint32)(Most >> 32);
	G.B = (uint32)(Most & 0xFFFFFFFFULL);
	G.C = (uint32)(Least >> 32);
	G.D = (uint32)(Least & 0xFFFFFFFFULL);
	return G;
}

// ---------- lifecycle ----------

UMCConnection::UMCConnection()
{
	// Entity store resolves type/component names from the configuration-phase registry sync
	// (filled in wire order at MCConnection.cpp registry parse; network id = array index).
	EntityStore.Registries = &Registries;
}

bool UMCConnection::ConnectToServer(const FString& Host, uint16 Port, const FString& InUsername)
{
	Username = InUsername;
	ProfileId = DeriveOfflineProfileId(Username); Crypto.Reset(); bLoginWaits = false;
	if (!GMCBootOwnWorld && MCAccount().IsValid()) { Username = MCAccount().Name; ProfileId = MCAccount().Id; } // Minecraft.getUser; the own worlds are played under the name they were made with
	ServerHost = Host; // Q189: typed address kept for the code-of-conduct per-server bookkeeping
	ServerPort = Port;
	// Q252: GMCServerPacks keys the per-server pack status by "host:port"; the saved FMCServerEntry.PackStatus (Q405) is the
	// source at connect, converting to the manager's prompt status (ConnectScreen.java:136 configureForServerControl,
	// convertPackStatus :185-191: ENABLED -> ALLOWED, DISABLED -> DECLINED, PROMPT -> PENDING).
	{
		const FString PackKey = FString::Printf(TEXT("%s:%d"), *Host, Port);
		// CS:136 configureForServerControl reads the SAVED entry's pack status (ServerData.packStatus, ServerData.java:31);
		// the GMCServerPacks map (keyed "host:port") stands in when the entry has no saved record.
		const FMCServerEntry* PackEntry = GMCServerList.FindByPredicate([Host, Port](const FMCServerEntry& E) { return E.Host == Host && E.Port == Port; });
		GMCServerPacks.BeginConnection(this, PackKey, PackEntry ? PackEntry->PackStatus : GMCServerPacks.GetStatus(PackKey));
	}
	bSeenCodeOfConduct = false; // CCPLI.seenCodeOfConduct is per connection (:56)
	CodeOfConductHash = 0;
	Registries.Empty();
	GMCTags.Reset(); // Q176: new connection starts with an empty tag store (vanilla resyncs tags per connection)
	KnownPacks.Empty();
	// Q244: ClientHandshakePacketListenerImpl.java:109-112: cookies = transferState != null ? copy : new HashMap;
	// wasTransferredTo = transferState != null. A transfer (HandleTransfer set HandshakeIntent) keeps the cookies.
	const int32 Intent = HandshakeIntent;
	bTransferring = (Intent == MC264::IntentTransfer);
	GMCMenuJoinWasTransfer = bTransferring; // CS:68-75 startConnecting: the failed-join title follows transferState, picked here
	if (!bTransferring) ServerCookies.Empty();
	HandshakeIntent = MC264::IntentLogin; // one handshake per connection (CHPLI:112)
	CustomChatCompletions.Empty(); // a fresh ClientSuggestionContext per listener (ClientSuggestionContext.java:47), transfer or not
	if (Intent == MC264::IntentLogin) bSeenInsecureChatWarning = false; // fresh listener: CHPLI.java:111 transferState null -> false; a transfer carries it over (CCPLI.java:330)
	CustomReportDetails.Empty();    // CCPLI.customReportDetails (:98) is per-listener, starts empty
	PingRttMs = -1;                 // fresh connection: the new level's PingDebugMonitor has no sample yet (PingDebugMonitor.java:12-15)
	ServerBrand.Empty();           // CCPLI:92 serverBrand is a per-connection field, set by the first brand payload (:169-171)
	SentPackets = 0; ReceivedPackets = 0;           // Connection.java:76-77 — a fresh Connection object per connection starts the counts at zero
	AverageSentPackets = 0; AverageReceivedPackets = 0; PacketSecondAccum = 0.0; // :78-79 averages start at zero too
	BytesReceivedAccum = 0; BandwidthTickAccum = 0.0; // a fresh Connection gets a fresh BandwidthDebugMonitor (ConnectScreen.java:124 setBandwidthLogger on the new connection)
	InBuf.Empty();
	InBufCursor = 0;
	bInboundCompression = false;
	bOutboundCompression = false;
	CompressionThreshold = -1;
	PendingCompressionThreshold = -1;
	State = EMCNetState::Handshake;
	// Q199: ConnectScreen becomes the open screen while the server is contacted (ConnectScreen.java:26-247; the
	// status starts at connect.connecting, CS:47, or connect.transferring on a transfer, CS:78-80 / State.CONNECTING :311).
	GMCConnectStatusKey = bTransferring ? TEXT("connect.transferring") : TEXT("connect.connecting");
	GMCGameScreens.Kind = FMCGameScreens::EKind::Connect;

	// ConnectScreen.java:93-160: a background thread looks the address up and connects, the game never waits. The socket uses
	// the resolved address, the handshake packet the TYPED host and port. A newer attempt or a disconnect makes this one stale.
	Transport.Close();
	bConnecting = true;
	const int32 Attempt = ++ConnectAttempt;
	TWeakObjectPtr<UMCConnection> WeakSelf(this);
	Async(EAsyncExecution::Thread, [WeakSelf, Attempt, Host, Port, Intent]()
	{
		FString Ip;
		uint16 ResolvedPort = Port;
		const bool bResolved = MCServerAddress_Resolve(Host, Port, Ip, ResolvedPort);
		FString Why; const SOCKET S = bResolved ? FMCTransport::Open(Ip, ResolvedPort, &Why) : INVALID_SOCKET;
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, Attempt, Host, Port, Ip, ResolvedPort, bResolved, S, Intent, Why]()
		{
			UMCConnection* Self = WeakSelf.Get();
			if (!Self || Self->ConnectAttempt != Attempt) { FMCTransport::Discard(S); return; }
			Self->bConnecting = false;
			if (S == INVALID_SOCKET) { Self->OnConnectFailed(!bResolved ? MCLang(TEXT("disconnect.unknownHost")) : Why.IsEmpty() ? MCLang(TEXT("connect.failed")) : Why, Host); return; }
			Self->Transport.Adopt(S, Ip, ResolvedPort);
			Self->SendHandshakeAndHello(Host, Port, Intent);
			Self->State = EMCNetState::Login;
		});
	});
	return true;
}

void UMCConnection::OnConnectFailed(const FString& Message, const FString& Host)
{
	// ConnectScreen.java:108-114: empty resolve -> DisconnectedScreen with UNKNOWN_HOST_MESSAGE
	// (translatable("disconnect.genericReason", translatable("disconnect.unknownHost")), :40-42).
	InBuf.Empty();
	InBufCursor = 0;
	State = EMCNetState::Disconnected;
	GMCGameScreens.Kind = FMCGameScreens::EKind::None; // the ConnectScreen closes with the failed connection (CS:229-232 setScreen(parent))
	GMCBootState = EMCBootState::Menu; GMCGameScreens.bJoinFailed = true;
	// CS:108-114 + :174-181: the failed join shows DisconnectedScreen(parent, connectFailedTitle, translatable("disconnect.genericReason", message));
	// Message is the translated disconnect.unknownHost (CS:40-42) or the cause message of the failed connect (CS:171-173).
	GMCBootStatus = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { Message });
	UE_LOG(LogMCUnreal, Warning, TEXT("Joining failed: %s (%s)"), *Message, *Host);
}

// storeDisconnectionReport (ClientCommonPacketListenerImpl.java:140-149): debug/disconnect-<time>-client.txt, and the server's bug link for the disconnect screen.
static void FMC_NetReport(UMCConnection* C, const FString& Reason)
{
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("debug")), File = Dir / TEXT("disconnect-") + FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H.%M.%S")) + TEXT("-client.txt");
	FString T = TEXT("---- Minecraft Network Protocol Error Report ----\n"); if (!C->BugReportLink.IsEmpty()) T += TEXT("// Server bug reporting link: ") + C->BugReportLink + TEXT("\n");
	T += TEXT("\nTime: ") + FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")) + TEXT("\nDescription: Packet handling error\n\n") + Reason + TEXT("\n");
	GMCGameScreens.Disconnect.ReportDir = FFileHelper::SaveStringToFile(T, *File) ? Dir : FString(); GMCGameScreens.Disconnect.BugReportLink = C->BugReportLink;
}

void UMCConnection::Disconnect(const FString& Reason)
{
	UE_LOG(LogMCUnreal, Log, TEXT("Disconnected: %s"), *Reason);
	MCSoundManager::StopAll();
	++ConnectAttempt; bConnecting = false; // an attempt still under way is dropped
	Transport.Close();
	InBuf.Empty();
	InBufCursor = 0;
	const bool bWas = State == EMCNetState::Disconnected;
	const bool bJoining = GMCBootState == EMCBootState::Joining || State == EMCNetState::Handshake || State == EMCNetState::Login || (State == EMCNetState::Configuration && GMCBootState != EMCBootState::Playing);
	State = EMCNetState::Disconnected;
	MCPostEffects::SetActive({});
	GMCCommandTree.Reset(); // the command tree is per-connection; cleared on disconnect (Q284)
	if (!bWas) GMCGameScreens.Disconnect.Reason = MCPlainText(MCLang(TEXT("disconnect.endOfStream"))); // Connection.channelInactive; a disconnect packet puts its own reason below
	// Q199: a disconnect while the ConnectScreen is up closes it back to the menu (CS:229-232: disconnect then setScreen(parent)).
	// Any other page of the join (dialog, code of conduct) goes as well, and the menu shows the reason.
	if (bJoining)
	{
		GMCBootStatus.Empty(); GMCGameScreens.bJoinFailed = true;
		GMCGameScreens.Kind = FMCGameScreens::EKind::None;
		GMCBootState = EMCBootState::Menu;
	}
}

void UMCConnection::ResolveCodeOfConduct(bool bAccepted, bool bChecked)
{
	// CodeOfConductScreen.onResult (CCS:46-57): the result consumer runs first, then the ServerData bookkeeping.
	if (bAccepted)
	{
		// ServerboundAcceptCodeOfConductPacket — empty body (m264 ServerboundAcceptCodeOfConductPacket.java).
		FMCWriter W;
		W.WriteVarInt(MC264::CFG_SB_ACCEPT_CODE_OF_CONDUCT);
		SendFramed(MoveTemp(W.Data));
	}
	else
	{
		// createDialogAccess().disconnect(DISCONNECTED_MESSAGE) (CCPLI:154; DISCONNECTED_MESSAGE = the translatable below, :48).
		Disconnect(MCLang(TEXT("multiplayer.disconnect.code_of_conduct")));
		GMCGameScreens.Disconnect.Reason = MCPlainText(MCLang(TEXT("multiplayer.disconnect.code_of_conduct"))); // the disconnect screen shows it
	}
	// serverData bookkeeping (CCS:49-55): accepted && stopShowing.selected -> acceptCodeOfConduct, else clearCodeOfConduct,
	// then ServerList.saveSingleServer. The saved-list entry for this host is the ServerData; null (console join) skips it.
	for (FMCServerEntry& E : GMCServerList)
	{
		if (E.Host == ServerHost && E.Port == ServerPort)
		{
			E.AcceptedCoC = (bAccepted && bChecked) ? CodeOfConductHash : 0; // ServerData.acceptCodeOfConduct / clearCodeOfConduct (:96-102)
			MCMenu_SaveServerList();
			break;
		}
	}
}

void UMCConnection::SendHandshakeAndHello(const FString& Host, uint16 Port, int32 Intent)
{
	const double T0 = FPlatformTime::Seconds();

	// Handshake: ClientIntentionPacket — packetId 0x00, then VarInt protocol, Utf host(1024), UShort port, VarInt intent
	FMCWriter W;
	W.WriteVarInt(MC264::HS_CLIENT_INTENTION);
	W.WriteVarInt(MC264::ProtocolVersion);
	W.WriteUtf(Host, 1024);
	W.WriteUShort(Port);
	W.WriteVarInt(Intent); // Q244: LOGIN=2 or TRANSFER=3 after ClientboundTransferPacket (Connection.java:256)
	SendFramed(MoveTemp(W.Data));
	const double T1 = FPlatformTime::Seconds();

	// Login: ServerboundHelloPacket — Utf name(16), UUID
	FMCWriter H;
	H.WriteVarInt(MC264::LOGIN_SB_HELLO);
	H.WriteUtf(Username, 16);
	H.WriteUUID(ProfileId);
	SendFramed(MoveTemp(H.Data));
	const double T2 = FPlatformTime::Seconds();

	UE_LOG(LogMCUnreal, Log, TEXT("SEND TIMING: handshake=%.2fms hello=%.2fms total=%.2fms"), (T1 - T0) * 1000.0, (T2 - T1) * 1000.0, (T2 - T0) * 1000.0);
}

// ---------- framing ----------

void UMCConnection::SendFramed(TArray<uint8>&& FramePayload)
{
	++SentPackets; // Connection.java:304-305 sendPacket counts every outbound packet
	{ // a paused own world still answers packets (IntegratedServer.tickPaused); the mere answers of this client wait for its next wake, or every chunk that arrives would let the player tick on
		int32 Id = 0; for (int32 i = 0; i < FMath::Min(FramePayload.Num(), 5); ++i) { Id |= (FramePayload[i] & 0x7F) << (7 * i); if (!(FramePayload[i] & 0x80)) break; }
		if (!IsInPlay() || (Id != MC264::PLAY_SB_CHUNK_BATCH_RECEIVED && Id != MC264::PLAY_SB_KEEP_ALIVE && Id != MC264::PLAY_SB_PING_REQUEST && Id != MC264::PLAY_SB_CLIENT_TICK_END)) MCServerSleep::Pulse();
	}
	// Wire format (26.4, verified against Connection.java pipeline):
	//   compression OFF: [VarInt frameLen][VarInt packetId][body]
	//   compression ON:  [VarInt frameLen][VarInt dataLen][zlib(VarInt packetId + body)]  (dataLen=0 => raw)
	// FramePayload already contains [VarInt packetId][body].
	TArray<uint8> Out;
	if (bOutboundCompression && CompressionThreshold >= 0)
	{
		if (FramePayload.Num() >= CompressionThreshold)
		{
			FMCWriter LW;
			LW.WriteVarInt(FramePayload.Num());
			const TArray<uint8> Z = CompressPayload(FramePayload.GetData(), FramePayload.Num());
			LW.Data.Append(Z);
			Out = MoveTemp(LW.Data);
		}
		else
		{
			FMCWriter LW;
			LW.WriteVarInt(0);
			LW.Data.Append(FramePayload);
			Out = MoveTemp(LW.Data);
		}
	}
	else
	{
		Out = MoveTemp(FramePayload);
	}

	// [VarInt frameLen][frame]
	FMCWriter FW;
	FW.WriteVarInt(Out.Num());
	FW.Data.Append(Out);

	// Diagnostic: dump first frames on the wire
	static int32 GFrameDumpCount = 0;
	if (GFrameDumpCount < 6)
	{
		++GFrameDumpCount;
		FString Hex;
		const int32 N = FMath::Min(FW.Data.Num(), 48);
		for (int32 i = 0; i < N; ++i) Hex += FString::Printf(TEXT("%02X "), FW.Data[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("TX frame %d (%d bytes): %s"), GFrameDumpCount, FW.Data.Num(), *Hex);
	}

	// Diagnostic: on-demand frame dump (mc.test.dumpmove)
	if (FrameDumpRemaining > 0)
	{
		--FrameDumpRemaining;
		FString Hex;
		const int32 N = FMath::Min(FW.Data.Num(), 80);
		for (int32 i = 0; i < N; ++i) Hex += FString::Printf(TEXT("%02X "), FW.Data[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("TXDUMP (%d bytes): %s"), FW.Data.Num(), *Hex);
	}

	Crypto.Encrypt(FW.Data.GetData(), FW.Data.Num()); Transport.SendRaw(FW.Data.GetData(), FW.Data.Num());
}

TArray<uint8> UMCConnection::CompressPayload(const uint8* Data, int32 Size) const
{
	// FCompression NAME_Zlib produces exactly the zlib stream MC expects (2-byte header + deflate + adler32)
	const int32 Bound = Size + Size / 2 + 64;
	TArray<uint8> Dest;
	Dest.SetNum(Bound);
	int32 Result = Bound; // goes in as the room there is; with 0 every packet of 256 bytes or more left empty and the server hung up
	if (!FCompression::CompressMemory(NAME_Zlib, Dest.GetData(), Result, Data, Size, COMPRESS_NoFlags, 15))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("zlib compress failed"));
		Dest.SetNum(0);
		return Dest;
	}
	Dest.SetNum(Result);
	return Dest;
}

bool UMCConnection::DecompressPayload(const uint8* Data, int32 Size, int32 UncompressedLen, TArray<uint8>& Out) const
{
	// GC2 19:13:38Z disconnect hardening, round 2 (19:31Z ZFAIL-every-frame): UE's
	// appUncompressMemoryZLIB (Compression.cpp:381-385) sanity-checks that the size PASSED IN equals
	// the stream's actual total_out, so an output buffer with headroom ALWAYS fails. Drive zlib
	// directly: inflate into a generous cap, take total_out as the truth, and treat Z_OK (input fully
	// consumed without Z_STREAM_END) as failure just like UE does — MC frames are complete zlib
	// streams, so anything else means genuine stream corruption worth the ZFAIL instrumentation.
	const int32 Cap = FMath::Max(UncompressedLen, 1) * 2 + 1048576;
	Out.SetNumUninitialized(Cap);
	z_stream S;
	FMemory::Memzero(&S, sizeof(S));
	S.next_in = const_cast<Bytef*>(Data);
	S.avail_in = Size;
	S.next_out = Out.GetData();
	S.avail_out = Cap;
	const int InitR = inflateInit2(&S, 15); // 15 = window bits, plain zlib (MC sends 78 9C headers)
	int Total = 0;
	bool bOk = false;
	if (InitR == Z_OK)
	{
		const int R = inflate(&S, Z_FINISH);
		Total = (int)S.total_out;
		bOk = (R == Z_STREAM_END) || (R == Z_OK && S.avail_in == 0 && Total > 0);
		if (!bOk)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("zlib decompress failed (R=%d %hs, %d bytes in, declared %d, inflated %d, cap %d)"), R, zError(R), Size, UncompressedLen, Total, Cap);
		}
		inflateEnd(&S);
	}
	else
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("zlib inflateInit2 failed R=%d %hs (%d bytes in, declared %d)"), InitR, zError(InitR), Size, UncompressedLen);
	}
	if (!bOk)
	{
		Out.SetNum(0);
		return false;
	}
	Out.SetNum(Total);
	return true;
}

// Q282: Options.broadcastOptions (Options.java:1930-1934), called by Options.save (:1898) — re-send
// ClientInformation when the chat options change. The port saves options where the screens close
// (MCUnrealPlayerController.cpp:1319/:1351), outside this file, so TickConnection compares the values
// last sent by SendClientInformation instead. -1 = not sent yet.
static FString GMcLastSentInfo, GMcSeenInfo; static double GMcSeenInfoAt = 0.0; // empty = not sent yet
static FString MCClientInfoSignature() // every value of Options.buildPlayerInformation (Options.java:1910-1928)
{
	return FString::Printf(TEXT("%s|%d|%d|%d|%d|%d|%d|%d"), *MCLang_Code(), MCRenderDistanceOption(), (int32)GMCOptions.Get(TEXT("chatVisibility")), GMCOptions.Get(TEXT("chatColors")) != 0.0 ? 1 : 0, MCModelPartsMask(),
		(int32)GMCOptions.Get(TEXT("mainHand")), GMCOptions.Get(TEXT("allowServerListing")) != 0.0 ? 1 : 0, (int32)GMCOptions.Get(TEXT("particles")));
}

void UMCConnection::TickConnection()
{
	if (State == EMCNetState::Disconnected || bConnecting) return;

	// Q252: ServerPackManager.updateDownloads (ServerPackManager.java:199-227): the accepted REQUESTED packs start downloading.
	GMCServerPacks.TickDownloads(this);

	static int32 GTickCount = 0;
	if (++GTickCount % 3600 == 1)
	{
		UE_LOG(LogMCUnreal, Log, TEXT("TickConnection alive #%d, InBuf=%d, connected=%d, this=%p state=%d posvalid=%d"), GTickCount, InBuf.Num() - InBufCursor, Transport.IsConnected() ? 1 : 0, this, (int)State, bClientPositionValid ? 1 : 0);
	}

	// Position sending: exact 20Hz replica of c264 LocalPlayer.sendPosition (:305-345), driven by
	// a wall-clock accumulator because TickConnection runs at frame rate. The old 2Hz fixed
	// heartbeat was replaced per TASK-B: send rules are now move>2e-4 or rot changed, forced
	// reminder every 20 ticks, and CLIENT_TICK_END every tick (resets server receivedPositionThisTick).
	{
		const double Now = FPlatformTime::Seconds();
		double Dt = (LastTickTime > 0.0) ? (Now - LastTickTime) : 0.0;
		LastTickTime = Now;
		if (Dt > 0.25) Dt = 0.25; // clamp hitches (world-gen bursts) so we don't fire a burst of catch-up ticks
		if (State == EMCNetState::Play)
		{
			// Q380: ClientDebugSubscriber.tick (ClientDebugSubscriber.java:74-86) — send the debug subscription
			// request when the F3 chart visibility changes. Frame-rate poll (subscription set is boolean here).
			TickDebugSubscription(); GMCServerDebug.Tick(*this, GMCF3Open);
			// Q282: broadcastOptions (Options.java:1930-1934) — the chat options changed since the last
			// ClientInformation send (options.txt saved on screen close), so re-send it.
			const FString Info = MCClientInfoSignature(); // sent once it has rested for half a second, so that dragging a slider is one packet (Java sends when the screen saves)
			if (Info != GMcSeenInfo) { GMcSeenInfo = Info; GMcSeenInfoAt = Now; }
			if (GMcLastSentInfo.IsEmpty()) GMcLastSentInfo = Info; // the configuration phase sent these values
			else if (Info != GMcLastSentInfo && Now - GMcSeenInfoAt > 0.5) SendClientInformation(MC264::PLAY_SB_CLIENT_INFORMATION);
			// Chunk-batch ACK backstop (1 Hz): Paper 26.4 sends the join chunk without the
			// START/FINISHED envelope, so our FINISHED-triggered ACK never fires and the server's
			// unacknowledgedBatches stays >=1, stalling all further streaming. Extra ACKs clamp at 0.
			static double LastBatchAck = 0.0;
			if (Now - LastBatchAck > 1.0)
			{
				LastBatchAck = Now;
				SendChunkBatchReceived(ChunkBatchDesired()); // measured rate (ChunkBatchSizeCalculator.getDesiredChunksPerTick :26-28), not the old fixed 50
			}
			if (bClientPositionValid)
			{
				MoveSendAccum += Dt;
				int32 TicksThisFrame = 0;
				while (!bExternalMoveTick && MoveSendAccum >= 0.05 && TicksThisFrame < 4)
				{
					MoveSendAccum -= 0.05;
					++TicksThisFrame;
					TickSendPosition();
				}
				if (MoveSendAccum > 0.2) MoveSendAccum = 0.2; // drop excessive backlog

				// Periodic move summary (no per-packet spam) — V1 evidence.
				MoveLogTimer += Dt;
				if (MoveLogTimer >= 10.0)
				{
					MoveLogTimer = 0.0;
					UE_LOG(LogMCUnreal, Log, TEXT("MOVES sent last 10s: total=%d (PosRot=%d Pos=%d Rot=%d StatusOnly=%d) pos=(%.2f,%.2f,%.2f)"),
						MoveTotalCount, MovePosRotCount, MovePosCount, MoveRotCount, MoveStatusCount, ClientX, ClientY, ClientZ);
					MoveTotalCount = 0; MovePosRotCount = 0; MovePosCount = 0; MoveRotCount = 0; MoveStatusCount = 0;
				}
			}
		}
		// Q268: Connection.java:365-367 ticks at 20Hz and calls tickSecond every 20th tick (:374-379);
		// TickConnection runs at frame rate, so the 1s cadence is a wall-clock accumulator on Dt.
		// Mth.lerp(0.75F, count, average) = count + 0.75*(average - count) (Mth.java:540-542), then the counts reset.
		PacketSecondAccum += Dt;
		if (PacketSecondAccum >= 1.0)
		{
			PacketSecondAccum = 0.0;
			AverageSentPackets = SentPackets + 0.75f * (AverageSentPackets - SentPackets);
			AverageReceivedPackets = ReceivedPackets + 0.75f * (AverageReceivedPackets - ReceivedPackets);
			SentPackets = 0;
			ReceivedPackets = 0;
		}
		// BandwidthDebugMonitor.tick() on every Connection.tick (Connection.java:369-371): logSample(bytesReceived.getAndSet(0))
		// (BandwidthDebugMonitor.java:18-20). Connection.tick runs at 20 Hz, TickConnection at frame rate -> 50 ms accumulator.
		BandwidthTickAccum += Dt;
		while (BandwidthTickAccum >= 0.05)
		{
			BandwidthTickAccum -= 0.05;
			const int64 BwSample = BytesReceivedAccum;
			BytesReceivedAccum = 0;
			GMCChartBandwidth.LogSample(&BwSample); // GMCChartBandwidth = bandwidthLogger, LocalSampleLogger(1) (DebugScreenOverlay.java:64)
		}
	}

	TArray<uint8> Received;
	Transport.PollReceived(Received); Crypto.Decrypt(Received.GetData(), Received.Num());
	if (Received.Num() > 0)
	{
		static int32 GRxDumpCount = 0;
		if (GRxDumpCount < 6)
		{
			++GRxDumpCount;
			FString Hex;
			const int32 N = FMath::Min(Received.Num(), 64);
			for (int32 i = 0; i < N; ++i) Hex += FString::Printf(TEXT("%02X "), Received[i]);
			UE_LOG(LogMCUnreal, Log, TEXT("RX raw %d (%d bytes): %s"), GRxDumpCount, Received.Num(), *Hex);
		}
		InBuf.Append(Received);
	}
	// Q458 (2): ReadTimeoutHandler(30) on the remote pipelines (Connection.java:453,525) — the local in-memory
	// connection to the own world's bundled server has none (:506-517). Nothing from the server for 30 s
	// (real time since the last received bytes, also while playing) -> disconnect.timeout + the normal screen.
	if (GMCServerPacks.ServerKey != MCOwnWorldKey() && !GMCGameScreens.Disconnect.bLeaving) // own world: no handler; leaving: the quit already closed the connection
	{
		static double MCTORxLastSec = 0.0;      // last received bytes, wall clock (ReadTimeoutHandler resets on every read)
		static double MCTOLastFrameSec = 0.0;   // previous TickConnection call, for the >5 s frame check
		static bool MCTOWasConnecting = true;   // the handler is added when the channel connects (:453), so counting starts with the connection
		const double MCTONowSec = FPlatformTime::Seconds();
		if (bConnecting != MCTOWasConnecting) { MCTOWasConnecting = bConnecting; MCTORxLastSec = MCTONowSec; } // also when a new attempt starts: the time of the last connection does not count
		else if (Received.Num() > 0) MCTORxLastSec = MCTONowSec;
		else if (MCTOLastFrameSec > 0.0 && MCTONowSec - MCTOLastFrameSec > 5.0) MCTORxLastSec = MCTONowSec; // a frame over 5 s (debugger stop / world-gen burst): start counting anew
		MCTOLastFrameSec = MCTONowSec;
		if (!bConnecting && Transport.IsConnected() && MCTORxLastSec > 0.0 && MCTONowSec - MCTORxLastSec > 30.0)
		{
			const FString MCTOReason = MCLang(TEXT("disconnect.timeout")); // disconnect.timeout "Timed out" (MCLang.generated.h:3555)
			Disconnect(MCTOReason);
			GMCGameScreens.Disconnect.Reason = MCPlainText(MCTOReason);    // overwrite the disconnect.endOfStream default (:640)
			GMCGameScreens.Disconnect.bBackToServerList = true;            // Q458 item (3): a remote server -> back lands on the server list (CCPLI.java:378-380)
			// the controller's IsInPlay drop (MCUnrealPlayerController.cpp:1240-1244) opens the normal DisconnectedScreen
			return;
		}
	}
	ProcessInBuf();

	// Server closed the connection and we've drained everything
	if (!Transport.IsConnected() && InBuf.Num() - InBufCursor <= 0)
	{
		Disconnect(TEXT("connection closed by server"));
		return;
	}

	// Drop consumed prefix occasionally to keep the array small. Skip while a frame payload is
	// partially buffered: RemoveAt(0, InBufCursor) would discard the pending frame's already-
	// received bytes and desync the varint stream (run-8 disconnect after tp8's chunk burst).
	if (InBufCursor > 65536 && !bAwaitingFramePayload)
	{
		InBuf.RemoveAt(0, InBufCursor);
		InBufCursor = 0;
	}
}

void UMCConnection::ProcessInBuf()
{
	while (true)
	{
		// Run5 (2026-12-21 20:07:44Z): AV reading 0x2a034480000 in the varint below — an external
		// heap stomp during the GC2 teleport chunk burst (right after the (-6,37) chunk parse +
		// remesh enqueue) smashed InBuf's TArray header (Data ptr / Num live in the UMCConnection
		// object itself). Detect the smashed state and disconnect cleanly with diagnostics instead
		// of faulting on the wild pointer. 64MB is far above any legitimate unconsumed tail.
		if (InBuf.Num() > (64 << 20) || (InBuf.Num() > 0 && InBuf.GetData() == nullptr)
			|| InBufCursor < 0 || InBufCursor > InBuf.Num())
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("InBuf header smashed: num=%d cursor=%d ptr=%p — disconnecting (heap stomp during burst)"),
				InBuf.Num(), InBufCursor, (const void*)InBuf.GetData());
			Disconnect(TEXT("InBuf header smashed (heap stomp)"));
			return;
		}
		const int32 FrameStart = InBufCursor; // FMC_ReadVarInt advances the cursor past the length
		int32 FrameLen = 0;
		const int32 VarIntResult = FMC_ReadVarInt(InBuf.GetData(), InBuf.Num(), InBufCursor, FrameLen);
		if (VarIntResult == 0)
		{
			bAwaitingFramePayload = false; // varint itself incomplete: its bytes sit at cursor, trim-safe
			break; // incomplete varint — wait for more bytes
		}
		if (VarIntResult < 0)
		{
			// Varint21FrameDecoder.java:38: a length varint wider than 3 bytes -> CorruptedFrameException("length wider than
			// 21-bit"); Connection.exceptionCaught (:116-151): not a TimeoutException -> disconnect.genericReason("Internal Exception: " + cause).
			const FString MCVILReason = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { TEXT("Internal Exception: io.netty.handler.codec.CorruptedFrameException: length wider than 21-bit") });
			Disconnect(MCVILReason);
			GMCGameScreens.Disconnect.Reason = MCPlainText(MCVILReason); FMC_NetReport(this, MCVILReason); // the disconnect screen shows it, as the timeout path does (:956)
			return;
		}
		if (FrameLen == 0)
		{
			// Varint21FrameDecoder.java:50: CorruptedFrameException("Frame length cannot be zero") -> the same genericReason (Connection.java:120).
			const FString MCZFReason = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { TEXT("Internal Exception: io.netty.handler.codec.CorruptedFrameException: Frame length cannot be zero") });
			Disconnect(MCZFReason);
			GMCGameScreens.Disconnect.Reason = MCPlainText(MCZFReason); FMC_NetReport(this, MCZFReason);
			return;
		}
		if (FrameLen > 2097152 + 5)
		{
			// GC2 instrumentation: dump context at the death point — if the varint was read at a
			// desynced offset, head32 shows mid-stream bytes instead of a clean frame start.
			FString Hex;
			const int32 Avail = InBuf.Num() - InBufCursor;
			for (int32 i = 0; i < FMath::Min(Avail, 32); ++i) Hex += FString::Printf(TEXT("%02X "), InBuf.GetData()[InBufCursor + i]);
			UE_LOG(LogMCUnreal, Warning, TEXT("FRAME TOO LARGE: len=%d avail=%d cursor=%d inbuf=%d head32[%s]"), FrameLen, Avail, InBufCursor, InBuf.Num(), *Hex);
			// A frame length past the 21-bit maximum can only come from a wider length varint (Varint21FrameDecoder.java:38)
			// -> CorruptedFrameException -> disconnect.genericReason("Internal Exception: " + cause) (Connection.java:120).
			const FString MCTLReason = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { TEXT("Internal Exception: io.netty.handler.codec.CorruptedFrameException: length wider than 21-bit") });
			Disconnect(MCTLReason);
			GMCGameScreens.Disconnect.Reason = MCPlainText(MCTLReason); FMC_NetReport(this, MCTLReason);
			return;
		}
		if (FrameLen > 262144)
		{
			UE_LOG(LogMCUnreal, Log, TEXT("BIGFRAME len=%d cursor=%d inbuf=%d"), FrameLen, InBufCursor, InBuf.Num());
		}
		if (InBuf.Num() - InBufCursor < FrameLen)
		{
			// Payload only partly received: rewind to the length varint. Without this the next tick read payload
			// bytes as a new frame length and desynced the stream. With it, trimming the consumed prefix is safe.
			InBufCursor = FrameStart;
			bAwaitingFramePayload = false;
			break; // incomplete frame — wait
		}
		// Varint21FrameDecoder.java:56-58: once the frame's payload is readable the monitor counts
		// length + VarInt.getByteSize(length); InBufCursor - FrameStart is the varint's byte count here.
		BytesReceivedAccum += FrameLen + (InBufCursor - FrameStart);

		// P4 crashfix: the 0x21 disconnect-packet handler calls Disconnect(), which empties InBuf.
		// Snapshot the frame's hex BEFORE ProcessFrame, and bail out of the loop if the handler
		// cleared the buffer — otherwise GetData() is NULL below and we read address 0x0.
		static int32 GFrameDump = 0;
		const bool bDump = GFrameDump < 400;
		FString Hex;
		if (bDump)
		{
			const uint8* FData = InBuf.GetData() + InBufCursor;
			for (int32 i = 0; i < FMath::Min(FrameLen, 16); ++i) Hex += FString::Printf(TEXT("%02X "), FData[i]);
		}
		ProcessFrame(InBuf.GetData() + InBufCursor, FrameLen);
		if (InBuf.Num() == 0)
		{
			InBufCursor = 0; // handler (Disconnect) emptied the buffer
			break;
		}
		InBufCursor += FrameLen;
		bAwaitingFramePayload = false; // frame fully consumed
		if (bDump)
		{
			++GFrameDump;
			UE_LOG(LogMCUnreal, Log, TEXT("FRAME %d len=%d: %s"), GFrameDump, FrameLen, *Hex);
		}
	}
}

void UMCConnection::ProcessFrame(const uint8* FrameData, int32 FrameSize)
{
	int32 Cursor = 0;
	const uint8* Payload = FrameData;
	int32 PayloadSize = FrameSize;

	// dataLen field only exists while compression is active on this connection
	if (bInboundCompression)
	{
		int32 UncompressedLen = 0;
		if (!FMC_ReadVarInt(FrameData, FrameSize, Cursor, UncompressedLen)) return;
		if (UncompressedLen == 0)
		{
			Payload = FrameData + Cursor;
			PayloadSize = FrameSize - Cursor;
		}
		else
		{
			// Run5 forensics: streak of CONSECUTIVE inflate failures. Run5 (20:07:40.794Z) ate 8
			// ZFAIL frames during the GC2 teleport burst — frame #1 had a genuine boundary (AE DF 02
			// 78 9C) but corrupt deflate bytes ~250 in, i.e. an in-place stomp of the InBuf data,
			// not a lost frame boundary. The stream then SELF-RECOVERED (frames.bin shows clean
			// 0x37/0x38/0x56 mob packets for the next 3.3s), so a storm is survivable: keep going,
			// but capture the InBuf context at the first failure so a recurrence is pinpointable.
			static int32 GZFailStreak = 0;
			TArray<uint8> Decompressed;
			if (!DecompressPayload(FrameData + Cursor, FrameSize - Cursor, UncompressedLen, Decompressed))
			{
				++GZFailStreak;
				// GC2 instrumentation: first 20 inflate failures get full frame context so a
				// stream desync can be pinpointed to the exact frame (19:13:38Z run died here).
				static int32 GZFail = 0;
				if (GZFail < 20)
				{
					++GZFail;
					FString Hex;
					for (int32 i = 0; i < FMath::Min(FrameSize, 24); ++i) Hex += FString::Printf(TEXT("%02X "), FrameData[i]);
					UE_LOG(LogMCUnreal, Warning, TEXT("ZFAIL frame #%d (streak %d): FrameSize=%d uncompressedLen=%d zlibStartsAt=%d head24[%s]"),
						GZFail, GZFailStreak, FrameSize, UncompressedLen, Cursor, *Hex);
					if (GZFailStreak == 1 && InBufCursor >= 16)
					{
						FString PreHex;
						for (int32 i = 0; i < 16; ++i) PreHex += FString::Printf(TEXT("%02X "), InBuf.GetData()[InBufCursor - 16 + i]);
						UE_LOG(LogMCUnreal, Warning, TEXT("ZFAIL storm start: InBufCursor=%d InBufNum=%d prev16[%s]"), InBufCursor, InBuf.Num(), *PreHex);
					}
				}
				// A failed inflate leaves CompressionDecoder.inflate (:62-81) with a java.util.zip.DataFormatException;
				// Connection.exceptionCaught (:116-151): not a TimeoutException -> disconnect.genericReason("Internal Exception: " + cause).
				const FString MCZReason = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { TEXT("Internal Exception: java.util.zip.DataFormatException") });
				Disconnect(MCZReason);
				GMCGameScreens.Disconnect.Reason = MCPlainText(MCZReason); FMC_NetReport(this, MCZReason);
				return;
			}
			GZFailStreak = 0;
			ScratchCompressed = MoveTemp(Decompressed);
			Payload = ScratchCompressed.GetData();
			PayloadSize = ScratchCompressed.Num();
			if (PayloadSize != UncompressedLen)
			{
				// CompressionDecoder.java:70-74: inflated size != declared -> DecoderException("Badly compressed packet - actual
				// length of uncompressed payload X is does not match declared size Y") (Java's "is does not" typo kept);
				// -> disconnect.genericReason("Internal Exception: " + cause) (Connection.java:120).
				const FString MCCCReason = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { FString::Printf(TEXT("Internal Exception: io.netty.handler.codec.DecoderException: Badly compressed packet - actual length of uncompressed payload %d is does not match declared size %d"), PayloadSize, UncompressedLen) });
				Disconnect(MCCCReason);
				GMCGameScreens.Disconnect.Reason = MCPlainText(MCCCReason); FMC_NetReport(this, MCCCReason);
				return;
			}
		}
		// Payload was rebased (raw: FrameData+cursor; compressed: fresh decompressed buffer).
		// The packetId starts at Payload[0], so reset the cursor.
		Cursor = 0;
	}

	int32 PacketId = 0;
	if (FMC_ReadVarInt(Payload, PayloadSize, Cursor, PacketId) < 1) return;
	if (State == EMCNetState::Play && PacketId == MC264::PLAY_CB_LEVEL_CHUNK_WITH_LIGHT)
	{
		FString Hex;
		for (int32 i = 0; i < FMath::Min(PayloadSize, 176); ++i) Hex += FString::Printf(TEXT("%02X "), Payload[i]);
		UE_LOG(LogMCNoise, Log, TEXT("CHUNKPKT raw (%d bytes): %s"), PayloadSize, *Hex);
	}

	// Full decompressed-frame dump for offline protocol decoding (mc.dumpframes).
	// Run5 (20:07:40.807Z -> 44.076Z): the old code rewrote the ENTIRE GDump file on every frame
	// (2.8MB x hundreds of frames during the GC2 teleport burst = a 3.3s game-thread I/O stall).
	// Now: open once, append [4-byte LE len][payload] per record, flush every 256 records.
	{
		static TAutoConsoleVariable<int32> CDump(TEXT("mc.dumpframes"), 0, TEXT("Append every decompressed frame to Saved/frames.bin."));
		if (CDump.GetValueOnGameThread() > 0)
		{
			// UE 5.9: IFileManager::CreateFileWriter returns FArchive* (FileManager.h:97).
			static FArchive* GFrameDumpFile = nullptr;
			static int32 GFrameDumpRecs = 0;
			if (!GFrameDumpFile)
			{
				const FString DumpPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("frames.bin"));
				GFrameDumpFile = IFileManager::Get().CreateFileWriter(*DumpPath);
				UE_LOG(LogMCUnreal, Log, TEXT("frames.bin append-writer %s (%s)"), GFrameDumpFile ? TEXT("opened") : TEXT("OPEN FAILED"), *DumpPath);
			}
			if (GFrameDumpFile)
			{
				int32 RecLen = PayloadSize;
				GFrameDumpFile->Serialize(&RecLen, sizeof(RecLen));
				GFrameDumpFile->Serialize((void*)Payload, RecLen);
				if (++GFrameDumpRecs % 256 == 0) GFrameDumpFile->Flush();
			}
		}
	}
	FMCReader R(Payload + Cursor, PayloadSize - Cursor);
	DispatchPacket(State, (uint8)PacketId, R);
}

// ---------- dispatch ----------

void UMCConnection::DispatchPacket(EMCNetState ForState, uint8 PacketId, FMCReader& R)
{
	++ReceivedPackets; // Connection.java:174 receivedPackets++ per dispatched inbound packet
	UE_LOG(LogMCUnreal, Verbose, TEXT("RX [%d] packet 0x%02X (%d bytes remain)"), (int8)ForState, PacketId, R.Remaining());
	switch (ForState)
	{
	case EMCNetState::Login:
		HandleLoginCb(PacketId, R);
		break;	case EMCNetState::Configuration:
		HandleConfigCb(PacketId, R);
		break;
	case EMCNetState::Play:
		HandlePlayCb(PacketId, R);
		if (const int32 Left = R.Remaining(); Left > 0) { static uint8 Said[256] = {}; if (Said[PacketId & 255] < 3) { ++Said[PacketId & 255]; UE_LOG(LogMCUnreal, Log, TEXT("PACKET 0x%02X: %d bytes were not read"), PacketId, Left); } } // Java throws "was larger than I expected" here; a field read in a wrong way shows up like this
		break;
	default: break;
	}
}

// ---------- Q244: common-phase packets (ClientCommonPacketListenerImpl.java; identical codec in login/config/play) ----------

void UMCConnection::HandleTransfer(FMCReader& R)
{
	// ClientboundTransferPacket.java:12-19: Utf host (:13) + VarInt port (:15) + VarInt propertyCount + propertyCount * (Utf key + Utf value) (map, :17).
	const FString NewHost = R.ReadUtf();
	const int32 NewPort = R.ReadVarInt();
	const int32 PropCount = R.ReadVarInt();
	for (int32 i = 0; i < PropCount; ++i) { R.ReadUtf(); R.ReadUtf(); } // QueryProperties.fromMap (CCPLI:323); client reconnect uses host/port only
	// CCPLI.handleTransfer (:313-332): isTransferring = true (:314); connection.disconnect(Component.translatable("disconnect.transfer")) (:320);
	// connection.setReadOnly + handleDisconnection (:321-322); ConnectScreen.startConnecting with a fresh
	// TransferState(serverCookies, seenPlayers, seenInsecureChatWarning) (:324-331) — cookies carry into the new handshake (CHPLI:109).
	bTransferring = true;
	Disconnect(MCLang(TEXT("disconnect.transfer")));
	GMCGameScreens.Disconnect.Reason = MCPlainText(MCLang(TEXT("disconnect.transfer"))); // the disconnect screen shows it, as with any disconnect packet
	HandshakeIntent = MC264::IntentTransfer; // Connection.java:256: the new connection's ClientIntentionPacket carries TRANSFER
	ConnectToServer(NewHost, (uint16)NewPort, Username);
}

void UMCConnection::HandleStoreCookie(FMCReader& R)
{
	// ClientboundStoreCookiePacket.java:15-19: Identifier key (Utf) + byte[] payload = VarInt length (byteArray(5120)) + bytes.
	const FString Key = R.ReadUtf();
	const int32 Len = R.ReadVarInt();
	const int32 Take = FMath::Clamp(Len, 0, 5120); // PAYLOAD_STREAM_CODEC = ByteBufCodecs.byteArray(5120) (:15-16)
	const TArray<uint8> Payload = R.ReadBytes(Take);
	if (Len > Take) R.Skip(Len - Take); // oversized payload: keep the first 5120 bytes, drop the rest
	ServerCookies.Add(Key, Payload); // CCPLI.handleStoreCookie (:231-234): serverCookies.put(key, payload)
}

void UMCConnection::HandleCookieRequest(FMCReader& R, uint8 SbId)
{
	// ClientboundCookieRequestPacket.java:9-16: Identifier key only. CCPLI.handleRequestCookie (:226-229):
	//
	// ServerboundCookieResponsePacket.java:20-23: Utf key + writeNullable(PAYLOAD) = bool present + VarInt length + bytes.
	const FString Key = R.ReadUtf();
	FMCWriter W;
	W.WriteVarInt(SbId);
	W.WriteUtf(Key);
	const TArray<uint8>* Payload = ServerCookies.Find(Key);
	W.WriteBool(Payload != nullptr);
	if (Payload)
	{
		W.WriteVarInt(Payload->Num());
		W.WriteBytes(*Payload);
	}
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::HandleCustomPayloadBrand(FMCReader& R)
{
	// ClientboundCustomPayloadPacket.java:17-25: Identifier channel + payload (brand is the only registered type
	// in both GAMEPLAY and CONFIG codecs; BrandPayload.java:8-12: Utf brand). Anything else is a
	// DiscardedPayload (:8-17: skip all readable bytes).
	// CCPLI.handleCustomPayload (:165-176): BrandPayload -> serverBrand = payload.brand().
	const FString Channel = R.ReadUtf();
	if (Channel == TEXT("minecraft:brand"))
		ServerBrand = R.ReadUtf(); // CCPLI:169-171; exposed via serverBrand() (:386-388), quoted on the F3 screen (DebugEntryTps.java:51-53)
	else if (Channel == TEXT("mcunreal:debug")) GMCServerDebug.Read(*this, R); // the own server's helper only
	if (R.Remaining() > 0) R.Skip(R.Remaining()); // DiscardedPayload: read nothing, skip all remaining bytes
}

void UMCConnection::ReadServerLinksBody(FMCReader& R)
{
	// ClientboundServerLinksPacket (Q178: play 0x8D / config): UNTRUSTED_LINKS_STREAM_CODEC = VarInt count +
	// UntrustedEntry* (ServerLinks.java:18-19,77-85); per entry TYPE_STREAM_CODEC either (ByteBufCodecs.java:580-592:
	// true = left known type VarInt id, false = right Component) + STRING_UTF8 link. handleServerLinks
	// (ClientCommonPacketListenerImpl.java:241-256) keeps the list; ServerLinksDialogScreen.java:23-25 turns each
	// entry into an ActionButton (Label = displayName, StaticAction(OpenUrl(link))).
	const int32 Count = R.ReadVarInt();
	ServerLinks.Empty(); BugReportLink.Empty();
	for (int32 i = 0; i < Count; ++i)
	{
		FMCMCActionButton Act; bool bBug = false;
		if (R.ReadBool()) // known type: VarInt id (enumCodec -> idMapper VarInt, ByteBufCodecs.java:639-644)
		{
			const int32 Id = R.ReadVarInt(); // KnownLinkType ids 0..9 (ServerLinks.java:48-57)
			FString Name;
			switch (Id)
			{
			case 0: Name = TEXT("report_bug"); break;
			case 1: Name = TEXT("community_guidelines"); break;
			case 2: Name = TEXT("support"); break;
			case 3: Name = TEXT("status"); break;
			case 4: Name = TEXT("feedback"); break;
			case 5: Name = TEXT("community"); break;
			case 6: Name = TEXT("website"); break;
			case 7: Name = TEXT("forums"); break;
			case 8: Name = TEXT("news"); break;
			case 9: Name = TEXT("announcements"); break;
			default: break;
			}
			// displayName = Component.translatable("known_server_link." + name) (ServerLinks.java:68-70)
			bBug = Id == 0;
			Act.Label = Name.IsEmpty() ? FMCRichText() : MCPlainText(MCLang(*FString::Printf(TEXT("known_server_link.%s"), *Name)));
		}
		else // custom displayName: Component = one NBT tag on the wire, same as PLAY_CB_DISCONNECT (MCConnection.cpp:2273)
		{
			FNbtTag T;
			if (!FMCNbt_ReadTag(R, T, true)) break; // malformed stream: drop the rest (Java skips the invalid entry, ServerLinks.java handleServerLinks :246-253)
			Act.Label = MCHud_Text(T); // Entry.displayName() right branch (ServerLinks.java:42-44)
		}
		Act.bHasAction = true; // ServerLinksDialogScreen.java:24
		Act.Action.Type = TEXT("open_url");
		Act.Action.Url = R.ReadUtf(); // STRING_UTF8 link (ServerLinks.java:81)
		if (bBug && BugReportLink.IsEmpty()) BugReportLink = Act.Action.Url; // findKnownType(BUG_REPORT)
		ServerLinks.Add(MoveTemp(Act));
	}
	UE_LOG(LogMCUnreal, Log, TEXT("SERVER LINKS: %d entries"), ServerLinks.Num());
}

void UMCConnection::HandleLoginCb(uint8 Id, FMCReader& R)
{
	switch (Id)
	{
	case MC264::LOGIN_CB_LOGIN_DISCONNECT:
	{
		const TArray<uint8> Raw = R.ReadBytes(R.Remaining());
		const FString Reason = FMC_ExtractPrintable(Raw.GetData(), Raw.Num());
		Disconnect(FString::Printf(TEXT("login disconnect: %s"), *Reason));
		FMCReader RR(Raw.GetData(), Raw.Num()); GMCGameScreens.Disconnect.Reason = MCStatus_ComponentFromJson(RR.ReadUtf(262144)); // ClientboundLoginDisconnectPacket: the component as JSON text
		break;
	}
	case MC264::LOGIN_CB_KEY:
	{
		// salt long, serverId Utf(20), X509 XDH public key, shouldAuthenticate bool
		const int64 Salt = R.ReadLong();
		const FString ServerId = R.ReadUtf(20);
		const int32 KeyLen = R.ReadVarInt(); const TArray<uint8> ServerKey = KeyLen > 0 && KeyLen <= 128 && KeyLen <= R.Remaining() ? R.ReadBytes(KeyLen) : TArray<uint8>(); // X509_XDH_PUBLIC_KEY
		const bool bAuth = R.ReadBool();
		// Q199: handleKey -> switchState(AUTHORIZING) (ClientHandshakePacketListenerImpl.java:126-127).
		GMCConnectStatusKey = TEXT("connect.authorizing");
		UE_LOG(LogMCUnreal, Log, TEXT("Login Key packet: serverId=%s auth=%d"), *ServerId, bAuth);
		if (!Crypto.Exchange(Username, MC264::ProtocolVersion, Salt, bAuth, ServerId, ServerKey))
		{
			const FString Why = MC_Q461_LangArgs(TEXT("disconnect.genericReason"), { TEXT("Internal Exception: java.lang.IllegalStateException: Protocol error") }); Disconnect(Why); GMCGameScreens.Disconnect.Reason = MCPlainText(Why); break;
		}
		if (!bAuth) { SendLoginKey(); break; }
		TWeakObjectPtr<UMCConnection> Weak(this); const int32 Attempt = ConnectAttempt; const bool bLan = MCLan_IsLanServer(ServerHost, ServerPort);
		MCAccount_FetchServiceKeys([Weak, Attempt, bLan] { if (UMCConnection* K = Weak.Get(); K && K->ConnectAttempt == Attempt) MCAccount_JoinServer(K->Crypto.AuthDigest(), [Weak, Attempt, bLan](const FString& ErrorKey) // CHPLI:143-160
		{
			UMCConnection* C = Weak.Get(); if (!C || C->ConnectAttempt != Attempt || C->State != EMCNetState::Login) return;
			if (!ErrorKey.IsEmpty() && !bLan) { const FString Why = MC_Q461_LangArgs(TEXT("disconnect.loginFailedInfo"), { MCLang(*ErrorKey) }); C->Disconnect(Why); GMCGameScreens.Disconnect.Reason = MCPlainText(Why); return; }
			C->SendLoginKey();
		}); });
		break;
	}
	case MC264::LOGIN_CB_SETUP_COMPRESSION:
	{
		PendingCompressionThreshold = R.ReadVarInt();
		UE_LOG(LogMCUnreal, Log, TEXT("Setup compression threshold=%d"), PendingCompressionThreshold);
		break;
	}
	case MC264::LOGIN_CB_LOGIN_FINISHED:
		OnLoginFinished(R);
		break;
	case MC264::LOGIN_CB_CUSTOM_QUERY:
	{
		// CHPLI.handleCustomQuery (:242-245): updateStatus(NEGOTIATING) then send a null answer.
		GMCConnectStatusKey = TEXT("connect.negotiating");
		// transactionId varint + payload (channel + data) — respond with null answer
		const int32 TxId = R.ReadVarInt();
		FMCWriter W;
		W.WriteVarInt(MC264::LOGIN_SB_CUSTOM_QUERY_ANSWER);
		W.WriteVarInt(TxId);
		W.WriteBool(false); // no payload
		SendFramed(MoveTemp(W.Data));
		break;
	}
	case MC264::LOGIN_CB_COOKIE_REQUEST:
		// Q244: CCPLI.handleRequestCookie (ClientCommonPacketListenerImpl.java:226-229) — was answering empty.
		HandleCookieRequest(R, MC264::LOGIN_SB_COOKIE_RESPONSE);
		break;
	case MC264::LOGIN_CB_APPLY_OPTIONS:
	{
		const uint8 Options = R.ReadUByte(); // applyConnectionOptions: what comes in, the answer still in the old form, what goes out
		ApplyConnectionOptions(Options, true, false);
		FMCWriter W;
		W.WriteVarInt(MC264::LOGIN_SB_OPTIONS_APPLIED);
		SendFramed(MoveTemp(W.Data));
		ApplyConnectionOptions(Options, false, true);
		break;
	}
	default:
		UE_LOG(LogMCUnreal, Warning, TEXT("Unhandled login clientbound packet 0x%02X"), Id);
		break;
	}
}

void UMCConnection::OnLoginFinished(FMCReader& R)
{
	// ClientboundLoginFinishedPacket: GAME_PROFILE (UUID + name Utf16 + properties), sessionId UUID, options byte
	FGuid ProfileUuid = R.ReadUUID(); ProfileId = ProfileUuid; // the server decides
	const FString ProfileName = R.ReadUtf(16);
	const int32 PropCount = R.ReadVarInt();
	for (int32 i = 0; i < PropCount; ++i)
	{
		R.ReadUtf(64);   // property name
		R.ReadUtf(32767); // property value
		if (R.ReadBool()) R.ReadUtf(1024); // optional signature
	}
	const FGuid SessionId = R.ReadUUID();
	const uint8 Options = R.ReadUByte();
	// Q199: handleLoginFinished -> switchState(JOINING) (ClientHandshakePacketListenerImpl.java:186-187).
	GMCConnectStatusKey = TEXT("connect.joining");

	UE_LOG(LogMCUnreal, Log, TEXT("LoginFinished: profile=%s (%s) sessionId=%s options=0x%02X"),
		*ProfileName, *ProfileUuid.ToString(), *SessionId.ToString(), Options);

	State = EMCNetState::Configuration;

	// Remember compression settings but DON'T activate yet.
	const bool bCompress = (Options & MC264::OptFlagCompression) != 0;
	if (bCompress)
	{
		CompressionThreshold = PendingCompressionThreshold >= 0 ? PendingCompressionThreshold : 256;
	}
	if (Options & MC264::OptFlagEncryption) Crypto.EnableInbound();

	// LoginAcknowledged is sent RAW. The server decodes it BEFORE enabling inbound decompression
	// (setupCompression runs inside handleLoginAcknowledgement, after this packet is read). bOutboundCompression
	// is still false here, so SendFramed emits [frameLen][packetId][body] with no dataLen prefix.
	FMCWriter Ack;
	Ack.WriteVarInt(MC264::LOGIN_SB_LOGIN_ACKNOWLEDGED);
	SendFramed(MoveTemp(Ack.Data)); if (Options & MC264::OptFlagEncryption) Crypto.EnableOutbound();

	// Now activate compression in both directions, mirroring the server (which turns it on at the ack).
	// From here: client->server frames are [frameLen][dataLen][zlib|raw]; server->client frames arrive
	// compressed and ProcessFrame decompresses them (bInboundCompression).
	if (bCompress)
	{
		bInboundCompression = true;
		bOutboundCompression = true;
		UE_LOG(LogMCUnreal, Log, TEXT("Compression activated after ack, threshold=%d"), CompressionThreshold);
	}

	SendBrandAndModList();
	SendClientInformation(MC264::CFG_SB_CLIENT_INFORMATION);
}

void UMCConnection::ApplyConnectionOptions(uint8 Options, bool bIn, bool bOut)
{
	if (Options & MC264::OptFlagCompression)
	{
		CompressionThreshold = PendingCompressionThreshold >= 0 ? PendingCompressionThreshold : 256;
		bInboundCompression |= bIn; bOutboundCompression |= bOut;
	}
	if (Options & MC264::OptFlagEncryption) { if (bIn) Crypto.EnableInbound(); if (bOut) Crypto.EnableOutbound(); UE_LOG(LogMCUnreal, Log, TEXT("Encryption on, %s"), bIn ? TEXT("inbound") : TEXT("outbound")); }
}

void UMCConnection::SendLoginKey() // sendKeys: ServerboundKeyPacket(public key, 32 bytes of signature)
{
	GMCConnectStatusKey = TEXT("connect.encrypting"); FMCWriter W; W.WriteVarInt(MC264::LOGIN_SB_KEY); W.WriteVarInt(Crypto.PublicKeyDer().Num()); W.Data.Append(Crypto.PublicKeyDer()); W.Data.Append(Crypto.Integrity()); SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendBrandAndModList()
{
	// ServerboundCustomPayloadPacket: Identifier channel + payload
	// BrandPayload: channel "minecraft:brand", Utf brand
	FMCWriter Brand;
	Brand.WriteVarInt(MC264::CFG_SB_CUSTOM_PAYLOAD);
	Brand.WriteUtf(TEXT("minecraft:brand"));
	Brand.WriteUtf(TEXT("mcunreal"));
	SendFramed(MoveTemp(Brand.Data));

	// ModListPayload: channel "minecraft:mod_list", map count (empty for vanilla client)
	FMCWriter ModList;
	ModList.WriteVarInt(MC264::CFG_SB_CUSTOM_PAYLOAD);
	ModList.WriteUtf(TEXT("minecraft:mod_list"));
	ModList.WriteVarInt(0);
	SendFramed(MoveTemp(ModList.Data));
}

static TAutoConsoleVariable<int32> CVarRenderDistance(TEXT("mc.renderdistance"), 12, TEXT("Render distance in chunks (vanilla default 12)."));
// OptionInstance.OptionInstanceSliderButton: the render distance is applied 600 ms after the slider stood still (DELAYED_APPLY), so that dragging it does not throw the world away on the way.
int32 MCSettled(int32 Now, FMCSettle& S)
{
	const double T = FPlatformTime::Seconds(); if (S.Raw == MIN_int32) S.Raw = S.Used = Now; if (Now != S.Raw) { S.Raw = Now; S.At = T; } if (S.Used != S.Raw && T - S.At >= 0.6) S.Used = S.Raw; return S.Used;
}
int32 MCRenderDistanceOption() { const int32 Now = FMath::Clamp(CVarRenderDistance.GetValueOnAnyThread(), 2, 32); static FMCSettle S; return IsInGameThread() ? MCSettled(Now, S) : S.Used == MIN_int32 ? Now : S.Used; }

// Effects that change fog, sky or light (MobEffects registry ids).
static void MC_SetVisionEffect(int32 Id, int32 Duration)
{
	FMCEnvironment::FVisionEffects& V = FMCEnvironment::Get().Effects;
	if (Id == 15) V.NightVision = Duration; else if (Id == 14) V.Blindness = Duration; else if (Id == 32) V.Darkness = Duration; else if (Id == 11) V.FireResistance = Duration;
}

void UMCConnection::SendClientInformation(uint8 PacketId)
{
	// ServerboundClientInformationPacket (ClientInformation.write):
	// Utf language, byte viewDistance, varint chatVisibility, bool chatColors, byte modelCustomisation,
	// varint mainHand, bool textFiltering, bool allowsListing, varint particleStatus
	FMCWriter W;
	W.WriteVarInt(PacketId);
	W.WriteUtf(MCLang_Code());
	W.WriteByte((uint8)MCRenderDistanceOption()); // viewDistance
	W.WriteVarInt((int32)GMCOptions.Get(TEXT("chatVisibility"))); // ChatVisiblity ordinal FULL 0 / SYSTEM 1 / HIDDEN 2 (Options.java Options.java:1920
	W.WriteBool(GMCOptions.Get(TEXT("chatColors")) != 0.0); // chatColors (Options.java Options.java:1921
	W.WriteByte((uint8)MCModelPartsMask()); // modelCustomisation, OR of the enabled modelPart_ masks (Options.buildPlayerInformation :1910-1922; default all shown = 127)
	W.WriteVarInt((int32)GMCOptions.Get(TEXT("mainHand"))); // HumanoidArm ordinal LEFT 0 / RIGHT 1 (ClientInformation.java:38-39), option default RIGHT (Options.java:359-366)
	W.WriteBool(false); // textFilteringEnabled
	W.WriteBool(GMCOptions.Get(TEXT("allowServerListing")) != 0.0); // allowsListing
	W.WriteVarInt((int32)GMCOptions.Get(TEXT("particles"))); // ParticleStatus ordinal ALL 0 / DECREASED 1 / MINIMAL 2 (Options.java:1926)
	{
		// P6M run-59 diagnostic: exact wire bytes (id 0x00 config / 0x0E play, "en_us", viewDist 2, FULL, colors, ...)
		FString Hex;
		for (int32 i = 0; i < W.Data.Num(); ++i) Hex += FString::Printf(TEXT("%02X "), W.Data[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("SendClientInformation(id=0x%02X) %d bytes: %s"), PacketId, W.Data.Num(), *Hex);
	}
	SendFramed(MoveTemp(W.Data));
	GMcLastSentInfo = MCClientInfoSignature(); // Q282: TickConnection re-sends on change (Options.broadcastOptions :1930-1934)
}

// Q306 item 14: ClientboundCustomReportDetailsPacket body (config + play share the CCPLI handler, :236-239).
// Codec (ClientboundCustomReportDetailsPacket.java:12-19): VarInt count (max 32) + count pairs of
// stringUtf8(128) key + stringUtf8(4096) value; customReportDetails = packet.details(), read by the crash
// report's "Custom Server Details" category (CCPLI.java:371-373).
static void MCConnection_ReadCustomReportDetails(UMCConnection* Conn, FMCReader& R)
{
	Conn->CustomReportDetails.Empty();
	const int32 Count = R.ReadVarInt();
	for (int32 i = 0; i < Count && i < 32; ++i)
	{
		FString Key = R.ReadUtf(128);
		FString Val = R.ReadUtf(4096);
		Conn->CustomReportDetails.Add(TPair<FString, FString>(MoveTemp(Key), MoveTemp(Val)));
	}
}

void UMCConnection::HandleConfigCb(uint8 Id, FMCReader& R)
{
	UE_LOG(LogMCUnreal, Log, TEXT("Config CB packet 0x%02X (%d bytes remaining)"), Id, R.Remaining());
	if (Id == 0x00)
	{
		// ClientboundBundleDelimiter: [00][subpacket id+body]*[00]
		while (R.Remaining() > 0)
		{
			const int32 SubId = R.ReadVarInt();
			if (SubId == 0) break;
			HandleConfigCb((uint8)SubId, R);
		}
		return;
	}
	switch (Id)
	{
	case MC264::CFG_CB_DISCONNECT:
	{
		const TArray<uint8> Raw = R.ReadBytes(R.Remaining());
		const FString Reason = FMC_ExtractPrintable(Raw.GetData(), Raw.Num());
		Disconnect(FString::Printf(TEXT("config disconnect: %s"), *Reason));
		FMCReader RR(Raw.GetData(), Raw.Num()); FNbtTag T; if (FMCNbt_ReadTag(RR, T, true)) GMCGameScreens.Disconnect.Reason = MCHud_Text(T);
		break;
	}
	case MC264::CFG_CB_FINISH_CONFIGURATION:
		OnConfigurationFinished();
		break;
	case MC264::CFG_CB_KEEP_ALIVE:
	{
		// ClientboundKeepAlivePacket: int64 id; answer with ServerboundKeepAlivePacket (same id).
		// (Answering with PONG makes the server decode our 8-byte long as pong+4 stray bytes.)
		const int64 KeepAliveId = R.ReadLong();
		FMCWriter W;
		W.WriteVarInt(MC264::CFG_SB_KEEP_ALIVE);
		W.WriteLong(KeepAliveId);
		SendFramed(MoveTemp(W.Data));
		break;
	}
	case MC264::CFG_CB_PING:
	{
		const int32 PingId = R.ReadInt();
		FMCWriter W;
		W.WriteVarInt(MC264::CFG_SB_PONG);
		W.WriteInt(PingId);
		SendFramed(MoveTemp(W.Data));
		break;
	}
	case MC264::CFG_CB_REGISTRY_DATA:
	{
		const FString RegistryId = R.ReadUtf(); bRegistriesNew = true;
		int32 EntryCount = R.ReadVarInt();
		TArray<TPair<FString, FNbtTag>>& Entries = Registries.FindOrAdd(RegistryId);
		Entries.Reset(EntryCount);
		for (int32 i = 0; i < EntryCount; ++i)
		{
			if (R.Remaining() <= 0)
			{
				UE_LOG(LogMCUnreal, Warning, TEXT("Registry %s: entry %d/%d — buffer exhausted, dropping rest"), *RegistryId, i, EntryCount);
				EntryCount = i;
				break;
			}
			FString EntryId = R.ReadUtf();
			FNbtTag Data;
			const bool bHasData = R.ReadBool() && FMCNbt_ReadTag(R, Data, true); // TAG.apply(optional) = BOOL + tag (RegistrySynchronization.java:92-97)
			Entries.Add(TPair<FString, FNbtTag>(MoveTemp(EntryId), bHasData ? MoveTemp(Data) : FNbtTag()));
		}
		UE_LOG(LogMCUnreal, Log, TEXT("RegistryData %s: %d entries"), *RegistryId, EntryCount);
		break;
	}
	case MC264::CFG_CB_SELECT_KNOWN_PACKS:
	{
		const int32 Count = R.ReadVarInt();
		KnownPacks.Empty(Count);
		UE_LOG(LogMCUnreal, Log, TEXT("SelectKnownPacks: count=%d"), Count);
		for (int32 i = 0; i < Count; ++i)
		{
			FString Ns = R.ReadUtf();
			FString PackId = R.ReadUtf();
			FString Version = R.ReadUtf();
			if (i < 5) UE_LOG(LogMCUnreal, Log, TEXT("  pack[%d] = %s:%s:%s"), i, *Ns, *PackId, *Version);
			KnownPacks.Add(MakeTuple(MoveTemp(Ns), MoveTemp(PackId), MoveTemp(Version)));
		}
		EchoKnownPacks();
		break;
	}
	case MC264::CFG_CB_CODE_OF_CONDUCT:
	{
		// ClientboundCodeOfConductPacket: [utf codeOfConduct] only (m264 ClientboundCodeOfConductPacket.java STREAM_CODEC).
		const FString Text = R.ReadUtf();
		if (bSeenCodeOfConduct) break;             // Java throws on a duplicate (CCPLI:139-143); one screen per connection here
		bSeenCodeOfConduct = true;                 // (:143)
		int32 H = 0;                               // Java String.hashCode: h = 31*h + c, int32 wrap (ServerData.java:92-98)
		for (int32 i = 0; i < Text.Len(); ++i) H = 31 * H + (int32)Text[i];
		CodeOfConductHash = H;
		const FMCServerEntry* Entry = nullptr;     // serverData when joined from the server list, null otherwise (CCPLI:145)
		for (const FMCServerEntry& E : GMCServerList) if (E.Host == ServerHost && E.Port == ServerPort) { Entry = &E; break; }
		if (Entry && Entry->AcceptedCoC == H)      // ServerData.hasAcceptedCodeOfConduct (:92-94): accepted before -> accept at once (CCPLI:145-147)
		{
			// ServerboundAcceptCodeOfConductPacket — empty body (m264 ServerboundAcceptCodeOfConductPacket.java).
			FMCWriter W;
			W.WriteVarInt(MC264::CFG_SB_ACCEPT_CODE_OF_CONDUCT);
			SendFramed(MoveTemp(W.Data));
			break;
		}
		// Otherwise the screen opens on the game thread and the connection waits for the answer (CCPLI:148-155).
		TWeakObjectPtr<UMCConnection> WeakSelf(this);
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, Text]()
		{
			if (UMCConnection* Conn = WeakSelf.Get()) MCMenu_OpenCodeOfConduct(Text);
		});
		break;
	}
	case MC264::CFG_CB_UPDATE_TAGS:
		// Q176: ClientboundUpdateTagsPacket in configuration (ClientConfigurationPacketListenerImpl.java:85-88 -> appendTags).
		GMCTags.Read(R);
		UE_LOG(LogMCUnreal, Log, TEXT("TAGS cfg: %d registries synced"), GMCTags.Registries.Num());
		break;
	case MC264::CFG_CB_COMMANDS:
		// ClientboundCommandsPacket in configuration (ConfigurationProtocols.java:72): replaces GMCCommandTree
		GMCCommandTree.Read(R);
		break;
	case MC264::CFG_CB_UPDATE_ENABLED_FEATURES:
	{
		// ClientConfigurationPacketListenerImpl.handleEnabledFeatures (CfgPLI.java:90-92):
		// enabledFeatures = FeatureFlags.REGISTRY.fromNames(packet.features()) — replaces the set.
		// Wire (ClientboundUpdateEnabledFeaturesPacket.java:12-17): collection(Identifier) =
		// VarInt count + per-feature stringUtf8 "namespace:path".
		EnabledFeatures.Reset();
		const int32 FeatureCount = R.ReadVarInt();
		EnabledFeatures.Reserve(FMath::Clamp(FeatureCount, 0, R.Remaining()));
		for (int32 i = 0; i < FeatureCount; ++i) EnabledFeatures.Add(R.ReadUtf());
		GMCMinecartImprovements = EnabledFeatures.Contains(TEXT("minecraft:minecart_improvements")); // AbstractMinecart.useExperimentalMovement
		UE_LOG(LogMCUnreal, Log, TEXT("EnabledFeatures: %d feature flags"), FeatureCount);
	}
	break;
	case MC264::CFG_CB_RESET_CHAT:
		// CfgPLI.handleResetChat (:104-106): chatState = null — the server reset chat, so the chat clears.
		GMCHud.bKeepChat = false; GMCChatStore.Clear();
		break;
	case MC264::CFG_CB_POST_EFFECTS:
	{
		// The same packet in configuration (ConfigurationProtocols.java:61 addPacket, handled by the
		// shared CCPLI.handlePostEffects :203-210). Wire: VarInt count + Identifier strings
		// (ClientboundPostEffectsPacket.java:12-14, Identifier.STREAM_CODEC = utf "namespace:path").
		const int32 PeCount = R.ReadVarInt();
		TArray<FString> PeIds;
		PeIds.Reserve(FMath::Clamp(PeCount, 0, R.Remaining()));
		for (int32 PeI = 0; PeI < PeCount; ++PeI) PeIds.Add(R.ReadUtf());
		MCPostEffects::SetActive(PeIds); // LocalPlayer.setActivePostEffects (:1292-1295) clear + addAll
	}
	break;
	case MC264::CFG_CB_RESOURCE_PACK_PUSH:
		// Q252: ClientboundResourcePackPushPacket in configuration (CCPLI.handleResourcePackPush,
		// ClientCommonPacketListenerImpl.java:180-196); feedback goes out on CFG_SB_RESOURCE_PACK (State is Configuration)
		HandleResourcePackPush(R);
		break;
	case MC264::CFG_CB_RESOURCE_PACK_POP:
		// Q252: ClientboundResourcePackPopPacket in configuration (CCPLI.handleResourcePackPop :198-201)
		HandleResourcePackPop(R);
		break;
	case MC264::CFG_CB_CUSTOM_REPORT_DETAILS:
		// Q306 item 14: same packet + handler as play 0x8C (CCPLI.handleCustomReportDetails :236-239).
		MCConnection_ReadCustomReportDetails(this, R);
		break;
	case MC264::CFG_CB_SERVER_LINKS:
		// Q244: ClientboundServerLinksPacket in configuration (CCPLI.handleServerLinks, ClientCommonPacketListenerImpl.java:241-256).
		ReadServerLinksBody(R);
		break;
	case MC264::CFG_CB_COOKIE_REQUEST:
		// Q244: CCPLI.handleRequestCookie (:226-229) answers with the stored cookie; the response id is the
		// current phase's (ConfigurationProtocols.java:38 -> cookie response = config SB id 1).
		HandleCookieRequest(R, MC264::CFG_SB_COOKIE_RESPONSE);
		break;
	case MC264::CFG_CB_CUSTOM_PAYLOAD:
		// Q244: ClientboundCustomPayloadPacket, same codec in config/play; only minecraft:brand is registered.
		HandleCustomPayloadBrand(R);
		break;
	case MC264::CFG_CB_STORE_COOKIE:
		// Q244: CCPLI.handleStoreCookie (:231-234).
		HandleStoreCookie(R);
		break;
	case MC264::CFG_CB_TRANSFER:
		// Q244: CCPLI.handleTransfer (:313-332) — disconnect with disconnect.transfer and reconnect with TRANSFER intent.
		HandleTransfer(R);
		break;
	case MC264::CFG_CB_CLEAR_DIALOG:
		// ClientboundClearDialogPacket: empty body (MCDialog.h:134-135). ClientConfigurationPacketListenerImpl -> CCPLI.clearDialog (ClientCommonPacketListenerImpl.java:301-311)
		FMCDialog::ReadClear(R);
		GMCGameScreens.ClearDialog();
		break;
	case MC264::CFG_CB_SHOW_DIALOG:
	{
		// ClientboundShowDialogPacket of the configuration phase: bConfig = true (MCDialog.h:133); handleShowDialog -> CCPLI.showDialog (:258-261, :269-296)
		FMCMCServerDialog Dlg;
		FMCDialog::ReadShow(R, &Registries, MCHud_Text, Dlg, true);
		GMCGameScreens.ShowDialog(MoveTemp(Dlg));
	}
	break;
	default:
		UE_LOG(LogMCUnreal, Warning, TEXT("Unhandled config clientbound packet 0x%02X"), Id);
		break;
	}
}

void UMCConnection::EchoKnownPacks()
{
	// ServerboundSelectKnownPacks: the packs of the server's list that this client has (KnownPacksManager.trySelectingPacks): core and the
	// built-in data packs of the client jar, all "minecraft" in this version (KnownPack.vanilla).
	KnownPacks.RemoveAll([](const TTuple<FString, FString, FString>& P)
	{
		const FString& PackId = P.Get<1>();
		return P.Get<0>() != TEXT("minecraft") || P.Get<2>() != MC_VERSION_NAME || !(PackId == TEXT("core") || PackId == TEXT("minecart_improvements") || PackId == TEXT("redstone_experiments") || PackId == TEXT("trade_rebalance"));
	});
	FMCWriter W;
	W.WriteVarInt(MC264::CFG_SB_SELECT_KNOWN_PACKS);
	W.WriteVarInt(KnownPacks.Num());
	for (const auto& Pack : KnownPacks)
	{
		W.WriteUtf(Pack.Get<0>()); // namespace
		W.WriteUtf(Pack.Get<1>()); // id
		W.WriteUtf(Pack.Get<2>()); // version
	}
	// Dump the serialized echo frame for debugging
	{
		FString Hex;
		const int32 N = FMath::Min(W.Data.Num(), 80);
		for (int32 i = 0; i < N; ++i) Hex += FString::Printf(TEXT("%02X "), W.Data[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("EchoKnownPacks: %d packs, payload %d bytes: %s"), KnownPacks.Num(), W.Data.Num(), *Hex);
	}
	SendFramed(MoveTemp(W.Data));
}

// ---------- Q252: server resource packs ----------

// CCPLI.parseResourcePackUrl (ClientCommonPacketListenerImpl.java:216-224): the protocol must be http or https.
static bool MCServerPackUrlIsHttp(const FString& Url)
{
	const FString L = Url.ToLower();
	return L.StartsWith(TEXT("http://")) || L.StartsWith(TEXT("https://"));
}

// The PackConfirmScreen (ClientCommonPacketListenerImpl.java:433-499), opened by addOrUpdatePackPrompt (:398-405);
// GMCGameScreens.RulesDiscard (FMCConfirmScreen) stands in for the screen instance.
static void MCOpenPackPrompt(const TArray<uint8>& PackId, const FString& Url, const FString& Hash, const bool bRequired, const FNbtTag* Prompt)
{
	GMCServerPacks.AddPromptRequest(PackId, Url, Hash, bRequired); // the request joins the screen's list (CCPLI:398-405)
	// title (:471): requiredTexturePrompt.line1 when required, texturePrompt.line1 otherwise
	GMCGameScreens.RulesDiscard.Title = MCPlainText(MCLang(bRequired ? TEXT("multiplayer.requiredTexturePrompt.line1") : TEXT("multiplayer.texturePrompt.line1")));
	// message (:472-477) = preparePackPrompt(header, prompt) (:212-214); the required header carries the YELLOW + BOLD
	// style (:474), YELLOW 'e' = 16777045 (MCRichText.cpp:353)
	FMCTextRun Header;
	Header.Text = MCLang(bRequired ? TEXT("multiplayer.requiredTexturePrompt.line2") : TEXT("multiplayer.texturePrompt.line2"));
	Header.bHasColor = bRequired; // only the required header carries the style (:474); the optional one is plain (:475)
	Header.Color = 16777045;      // YELLOW 'e' (MCRichText.cpp:353)
	Header.bBold = bRequired;
	FMCRichText Message;
	Message.Add(Header);
	if (Prompt)
	{
		// preparePackPrompt (:213): translatable("multiplayer.texturePrompt.serverPrompt", header, prompt) = header, empty line, "Message from server:", prompt
		FString Mid = MCLang(TEXT("multiplayer.texturePrompt.serverPrompt")); Mid.RemoveFromStart(TEXT("%s")); Mid.RemoveFromEnd(TEXT("%s"));
		Message.Append(MCPlainText(Mid));
		Message.Append(MCRichText_FromNbt(*Prompt, [](const FString& Key, const FString&) { return MCLang(*Key); }));
	}
	GMCGameScreens.RulesDiscard.Message = Message;
	GMCGameScreens.RulesDiscard.Open(GMCGameScreens.OptGuiW, GMCGameScreens.OptGuiH); // size + default gui.yes / gui.no labels (ConfirmScreen.java:26)
	// yes / no labels (:478-479): GUI_PROCEED / GUI_DISCONNECT when required, GUI_YES / GUI_NO otherwise (CommonComponents.java:12-24)
	GMCGameScreens.RulesDiscard.YesText = MCPlainText(MCLang(bRequired ? TEXT("gui.proceed") : TEXT("gui.yes")));
	GMCGameScreens.RulesDiscard.NoText = MCPlainText(MCLang(bRequired ? TEXT("menu.disconnect") : TEXT("gui.no")));
	GMCGameScreens.RulesDiscard.Callback = [](bool bYes)
	{
		GMCServerPacks.ResolvePrompt(bYes); // yes -> ENABLED + accept, no -> DISABLED + decline (CCPLI:445-460 setResourcePackStatus)
		// CCPLI:467-469 saveSingleServer: the resolved status lands on the saved entry (ServerData.setResourcePackStatus)
		const uint8 Resolved = GMCServerPacks.GetStatus(GMCServerPacks.ServerKey);
		for (FMCServerEntry& E : GMCServerList)
			if (FString::Printf(TEXT("%s:%d"), *E.Host, E.Port) == GMCServerPacks.ServerKey) { E.PackStatus = Resolved; MCMenu_SaveServerList(); break; }
	};
	GMCGameScreens.Kind = FMCGameScreens::EKind::GameRulesDiscard; // setScreen (CCPLI:404)
	// The game screens only draw while Playing (MCHudWidget.cpp:62-73); during Joining the menu draws the ConnectScreen
	// with GMCConnectStatusKey instead (MCMainMenu.cpp:2437-2444), so the prompt's title line takes its place there.
	if (GMCBootState == EMCBootState::Joining)
		GMCConnectStatusKey = bRequired ? TEXT("multiplayer.requiredTexturePrompt.line1") : TEXT("multiplayer.texturePrompt.line1");
}

// ServerboundResourcePackPacket (m264 ServerboundResourcePackPacket.java:18-21): writeUUID + writeEnum(Action).
void UMCConnection::SendResourcePackAction(const TArray<uint8>& PackId, const int32 Action)
{
	FMCWriter W;
	W.WriteVarInt(State == EMCNetState::Configuration ? (int32)MC264::CFG_SB_RESOURCE_PACK : (int32)GMCServerPackIds::PLAY_SB_RESOURCE_PACK);
	for (int32 i = 0; i < 16 && i < PackId.Num(); ++i) W.Data.Add(PackId[i]);
	W.WriteVarInt(Action);
	SendFramed(MoveTemp(W.Data));
}

// ClientboundResourcePackPushPacket codec (m264 ClientboundResourcePackPushPacket.java:17-29):
// [uuid 16 raw bytes][url stringUtf8][hash stringUtf8][required bool][prompt optional Component = bool + TRUSTED_CONTEXT_FREE NBT].
// The feedback id follows the current phase (State): config 0x06 / play 0x32 — Java resolves the packet id at send time too.
void UMCConnection::HandleResourcePackPush(FMCReader& R)
{
	const TArray<uint8> PackId = R.ReadBytes(16);
	const FString Url = R.ReadUtf();
	const FString Hash = R.ReadUtf();
	const bool bRequired = R.ReadBool();
	FNbtTag PromptTag;
	const bool bHasPrompt = R.ReadBool();
	if (bHasPrompt) FMCNbt_ReadTag(R, PromptTag, true); // the optional prompt component (ClientboundResourcePackPushPacket.java:24)
	// CCPLI.handleResourcePackPush (:180-196): an url that does not parse (parseResourcePackUrl :216-224) -> INVALID_URL
	if (!MCServerPackUrlIsHttp(Url)) { SendResourcePackAction(PackId, GMCServerPackAction::INVALID_URL); return; }
	const uint8 Status = GMCServerPacks.GetStatus(GMCServerPacks.ServerKey); // serverData != null ? status : PROMPT (:189)
	// status != PROMPT && (!required || status != DISABLED) -> pushPack (:190-193); otherwise the confirm screen (:194-195)
	if (Status != (uint8)EMCServerPackStatus::Prompt && (!bRequired || Status != (uint8)EMCServerPackStatus::Disabled))
		GMCServerPacks.Push(this, PackId, Url, Hash);
	else MCOpenPackPrompt(PackId, Url, Hash, bRequired, bHasPrompt ? &PromptTag : nullptr);
}

// ClientboundResourcePackPopPacket (m264 ClientboundResourcePackPopPacket.java:16-21): [optional uuid = bool present
// + 16 raw bytes]. CCPLI.handleResourcePackPop (:198-201): id present -> popPack(id), else popAll().
void UMCConnection::HandleResourcePackPop(FMCReader& R)
{
	const bool bHas = R.ReadBool();
	TArray<uint8> Id;
	if (bHas) Id = R.ReadBytes(16);
	GMCServerPacks.Pop(bHas ? &Id : nullptr);
}

void UMCConnection::OnConfigurationFinished()
{
	// ServerboundFinishConfigurationPacket (empty), then switch to play protocol
	FMCWriter W;
	W.WriteVarInt(MC264::CFG_SB_FINISH_CONFIGURATION);
	SendFramed(MoveTemp(W.Data));
	State = EMCNetState::Play;
	UE_LOG(LogMCUnreal, Log, TEXT("Configuration finished — entering PLAY state"));
	// P6M run-59: re-send ClientInformation in PLAY (SB id 0x0E, GameProtocols.java:77 -> 77-63 = 14).
	// The login-ack-time config-phase send evidently never landed as CFG_SB_CLIENT_INFORMATION (run-58:
	// server answered chat/commands with chat.disabled.options => ChatVisibility==HIDDEN). Frames are
	// TCP-ordered, so the server processes SB FinishConfiguration (-> PLAY protocol) before this frame.
	SendClientInformation(MC264::PLAY_SB_CLIENT_INFORMATION);
}

// ---------- m264 chunk parse (session 9: corrected biome storage; MCChunk.h is read-only for B123) ----------
//
// Wire format verified against m264 sources (<java-source>/net/minecraft/):
// ClientboundLevelChunkWithLightPacket STREAM_CODEC = INT x, INT z, ClientboundLevelChunkPacketData codec,
// ClientboundLightUpdatePacketData codec. Chunk data = heightmaps (map codec [varint count][per: registry
// varint + LONG_ARRAY]) + section buffer (ByteBufCodecs.byteArray(2097152) = [varint len][bytes], sections
// concatenated via extractChunkData) + block entities ([varint count][per: BYTE packedXZ + SHORT y +
// registry varint + OPTIONAL_COMPOUND_TAG]).
// LevelChunkSection.write (LevelChunkSection.java:177-181): short nonEmptyBlockCount, short fluidCount,
// states PC, biomes PC. Each PC (PalettedContainer.java:342-346 Data.write): byte storageBits, palette
// (if bits>0), then RAW storage longs with no length prefix (FriendlyByteBuf.java:256-260 writeFixedSizeLongArray
// = writeLong per element; only writeLongArray/readLongArray :271-278 add the VarInt count).
// Palette on wire: bits==0 -> SingleValuePalette = 1 varint state id, no storage (ZeroBitStorage getRaw()=long[0],
// getBits()=0); bits 1..3 / 5..8 -> [varint size][size varints] (LinearPalette/HashMapPalette); blocks bits>8 and
// biomes bits>=4 -> GlobalPalette = NOTHING on wire (GlobalPalette.java:36-42 read/write empty), storage values
// are raw registry ids.
// Storage length = ceil(entryCount / (64/bits)) (SimpleBitStorage.java:245-257 requiredLength). entryCount:
// block states 4096 (bitsPerAxis=4, Strategy.java:39-51), biomes 64 (bitsPerAxis=2, Strategy.java:52-64).
// Block bits 1..4 clamp storage to 4 bits (FOUR_BITS_LINEAR, Strategy.java:41-44); biome bits 1..3 keep
// LinearPalette with storage bits == the wire byte.
// WHY NOT FMC_ParsePalettedContainer (MCChunk.h:208-238, read-only): it computes biome storage longs with
// the 4096-entry formula ((4096+VPL-1)/VPL instead of (64+VPL-1)/VPL) — biome byte 1 reads 65 longs where
// 1 was written (512-byte desync), byte 2 -> 128 vs 2 (1008B), byte 3 -> 196 vs 3 (1544B), byte 4 -> 256
// vs 4 (2016B) — and for biome byte >=4 (GlobalPalette) it reads a palette VarInt that was never written.
// Every multi-biome section desyncs the section buffer; single-biome (byte 0) sections parse correctly,
// which is why session-8 chunks (-30,16)/(0,0)/(-3,1)/(0,1) all looked sane.
static FString FMC_PaletteHex(const TArray<uint32>& Pal)
{
	FString H;
	for (int32 i = 0; i < Pal.Num() && i < 8; ++i) H += FString::Printf(TEXT("%u "), Pal[i]);
	if (Pal.Num() > 8) H += FString::Printf(TEXT("...(%d)"), Pal.Num());
	return H;
}
static FMCSection FMC_ParsePC264(FMCReader& R, bool bBiomes)
{
	FMCSection S;
	const int32 NewBits = R.ReadUByte();
	// m264 / Paper 26.4 wire: BOTH block states and biomes are stored per-block (16*16*16 = 4096 cells).
	// Verified empirically on chunk (0,0): sec[0] biome storage = 1024 bytes at bits=2 (4096 cells, vpl=32,
	// Longs=128); with entryCount=4096 the entire 41150-byte section buffer parses cleanly sec[0]..sec[23]
	// ending exactly at EOF. (Strategy.java:30 entryCount = 1 << bitsPerAxis*3; the runtime biome strategy
	// resolves to 4096 cells, not the 64-cell 4x4x4 grid the decompiled createForBiomes bitsPerAxis=2 implies.)
	const int32 EntryCount = 4096;
	if (NewBits == 0)
	{
		S.bSingle = true;
		S.SingleStateId = (uint32)R.ReadVarInt();
		return S; // SingleValuePalette: no storage words on the wire
	}
	if (bBiomes)
	{
		// Strategy.java:52-64 createForBiomes: bits 1..3 -> LinearPalette (varint size + ids on wire);
		// bits >=4 -> GlobalPalette (no palette on wire, storage values are biome registry ids).
		S.StorageBits = (uint8)NewBits;
		if (NewBits < 4)
		{
			const int32 PaletteSize = FMath::Clamp(R.ReadVarInt(), 0, EntryCount);
			S.Palette.SetNum(PaletteSize);
			for (int32 i = 0; i < PaletteSize; ++i) S.Palette[i] = (uint32)R.ReadVarInt();
		}
		else
		{
			S.bGlobal = true;
		}
	}
	else
	{
		if (NewBits > 8)
		{
			// GlobalPalette: no palette on wire; storage bits == newBits, values are raw state ids.
			S.bGlobal = true;
			S.StorageBits = (uint8)NewBits;
		}
		else
		{
			// Bits 1..4 -> LinearPalette with storage clamped to 4 bits (FOUR_BITS_LINEAR);
			// bits 5..8 -> HashMapPalette (storage bits == newBits). Both: varint size + varint ids.
			const int32 StorageBits = (NewBits <= 4) ? 4 : NewBits;
			S.StorageBits = (uint8)StorageBits;
			const int32 PaletteSize = FMath::Clamp(R.ReadVarInt(), 0, EntryCount);
			S.Palette.SetNum(PaletteSize);
			for (int32 i = 0; i < PaletteSize; ++i) S.Palette[i] = (uint32)R.ReadVarInt();
		}
	}
	int32 VPL = 64 / (S.StorageBits ? S.StorageBits : 1);
	if (VPL == 0)
	{
		// StorageBits > 64: garbage byte (desync). Clamp to the global-palette width (16 bits for
		// the 37840-state registry, ceillog2(37840)=16) and keep parsing instead of crashing.
		UE_LOG(LogMCUnreal, Warning, TEXT("PC264 DESYNC: StorageBits=%d (biomes=%d) — clamping to 16"), S.StorageBits, bBiomes ? 1 : 0);
		S.StorageBits = 16;
		VPL = 4;
	}
	const int32 Longs = (EntryCount + VPL - 1) / VPL;
	S.Storage.SetNum(Longs);
	for (int32 i = 0; i < Longs; ++i) S.Storage[i] = R.ReadULong();
	return S;
}

// Full ClientboundLevelChunkWithLightPacket body parse (reader positioned right after the packet id).
// Identical layout to MCChunk.h:241-380 FMC_ParseChunk except: corrected biomes (FMC_ParsePC264),
// per-section wire accounting log (SECPKT), and the sec[] dump y-label fix ((MinSectionY+SIdx)*16).
static FMCChunk FMC_ParseChunk264(FMCReader& R)
{ MC_MEM("Chunks");
	FMCChunk Chunk;
	Chunk.ChunkX = R.ReadInt();
	Chunk.ChunkZ = R.ReadInt();
	Chunk.MinSectionY = FMCEnvironment::Get().MinY() >> 4; // -4 overworld, 0 nether and end

	// Heightmaps: keep every type that arrives by id (ClientboundLevelChunkPacketData.java:46-49
	// sends the sendToClient types: WORLD_SURFACE 1, MOTION_BLOCKING 4, MOTION_BLOCKING_NO_LEAVES 5)
	// — the longs are the raw SimpleBitStorage data (heightBits=ceillog2(getHeight()+1)=9 overworld,
	// 256 entries, 7 values per long, 37 longs; stored value = absY - chunk.getMinY(), Heightmap.setHeight).
	const int32 HmCount = R.ReadVarInt();
	for (int32 i = 0; i < HmCount; ++i)
	{
		const int32 HmType = R.ReadVarInt();
		const int32 Len = R.ReadVarInt();
		if (HmType >= 0 && HmType < 6)
		{
			for (int32 j = 0; j < Len; ++j) { const uint64 V = R.ReadULong(); if (j < 64) Chunk.HeightmapsByType[HmType].Add(V); } // 52 longs at most (12 bits a height)
		}
		else
		{
			for (int32 j = 0; j < Len; ++j) R.ReadULong();
		}
	}

	// Section buffer = concatenated sections
	const int32 BufLen = R.ReadVarInt();
	const TArray<uint8> Buf = R.ReadBytes(BufLen);
	FMCReader BR(Buf.GetData(), Buf.Num());
	int32 SecIdx = 0;
	while (BR.Remaining() > 0)
	{
		const int32 SecOff = BR.Tell();
		const uint16 NonEmpty = (uint16)BR.ReadShort();
		const uint16 Fluid = (uint16)BR.ReadShort();
		const int32 StByteOff = BR.Tell();
		FMCSection States = FMC_ParsePC264(BR, false); // block states
		const int32 BiByteOff = BR.Tell();
		FMCSection Biomes = FMC_ParsePC264(BR, true);  // biomes (consumed; used later)
		States.NonEmptyCount = NonEmpty;
		States.FluidCount = Fluid;
		Chunk.Biomes.Add(Biomes);
		auto HexRange = [&Buf](int32 From, int32 To)
		{
			FString H;
			for (int32 i = FMath::Max(0, From); i < FMath::Min(To, Buf.Num()); ++i) H += FString::Printf(TEXT("%02X "), Buf[i]);
			return H;
		};
		const int32 SecEnd = BR.Tell();
		UE_LOG(LogMCUnreal, Verbose, TEXT("SECPKT (%d,%d) sec[%d] @%d len=%d head12[%s] nonEmpty=%u fluid=%u stByte=%u stBits=%d stLongs=%d pal=[%s] biByte=%u biBits=%d biPal=[%s] biLongs=%d end@%d rem=%d"),
			Chunk.ChunkX, Chunk.ChunkZ, SecIdx, SecOff, SecEnd - SecOff, *HexRange(SecOff, SecOff + 12), NonEmpty, Fluid,
			Buf.Num() > StByteOff ? Buf[StByteOff] : 255, States.StorageBits, States.Storage.Num(), *FMC_PaletteHex(States.Palette),
			Buf.Num() > BiByteOff ? Buf[BiByteOff] : 255, Biomes.StorageBits, *FMC_PaletteHex(Biomes.Palette), Biomes.Storage.Num(), SecEnd, BR.Remaining());
		Chunk.Sections.Add(MoveTemp(States));
		++SecIdx;
		if (NonEmpty > 4096 || Fluid > 4096)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("SECPKT (%d,%d) GARBAGE section %d @%d: nonEmpty=%u fluid=%u — boundary desync, dumping raw tail; stopping section loop"),
				Chunk.ChunkX, Chunk.ChunkZ, SecIdx - 1, SecOff, NonEmpty, Fluid);
			UE_LOG(LogMCUnreal, Log, TEXT("SECPKT (%d,%d) tail@%d: %s"), Chunk.ChunkX, Chunk.ChunkZ, FMath::Max(0, SecOff - 24), *HexRange(FMath::Max(0, SecOff - 24), SecOff + 64));
			break;
		}
	}
	if (BR.Remaining() != 0 || SecIdx == 0)
		UE_LOG(LogMCUnreal, Warning, TEXT("SECPKT (%d,%d) DESYNC: sections=%d rem=%d bufLen=%d"), Chunk.ChunkX, Chunk.ChunkZ, SecIdx, BR.Remaining(), BufLen);

	// Block entities (consume; used later for chests/signs/etc.)
	const int32 BeCount = R.ReadVarInt();
	for (int32 i = 0; i < BeCount; ++i)
	{
		const uint8 XZ = R.ReadUByte(); const int32 BY = R.ReadShort(); R.ReadVarInt(); // block entity type id
		FNbtTag Tag; // the tag type byte doubles as the presence marker (0 = absent)
		FMCNbt_ReadTag(R, Tag, true);
		MCSpecial::SetData(Chunk.ChunkX * 16 + (XZ >> 4), BY, Chunk.ChunkZ * 16 + (XZ & 15), MoveTemp(Tag));
	}

	// Light data (ClientboundLightUpdatePacketData)
	auto ReadBitSetBytes = [&R]()
	{
		const int32 Len = R.ReadVarInt();
		return R.ReadBytes(Len);
	};
	auto BitSetGet = [](const TArray<uint8>& B, int32 Bit)
	{
		// LITTLE-endian BitSet.toByteArray() layout: bit n lives in bytes[n>>3] & (1<<(n&7)).
		// ByteBufCodecs.BIT_SET encode = FriendlyByteBuf.writeByteArray(value.toByteArray())
		// (ByteBufCodecs.java:179-187); java.util.BitSet.toByteArray() is little-endian.
		// Orchestrator proof 2026-12-21: all 54 LIGHTDBG masks in the logs decode validly this
		// way (sky 00 1E = sections 9..12, empty FF 01 = sections 0..8 empty), 38/54 decoded the
		// old big-endian way into nonsense. The 2026-12-20 "black world" was the mask mapping,
		// not the endianness direction claimed in the old comment here.
		const int32 ByteIdx = Bit >> 3;
		return ByteIdx < B.Num() && (B[ByteIdx] & (1 << (Bit & 7))) != 0;
	};
	const TArray<uint8> SkyMask = ReadBitSetBytes();
	const TArray<uint8> BlockMask = ReadBitSetBytes();
	const TArray<uint8> EmptySkyMask = ReadBitSetBytes();
	const TArray<uint8> EmptyBlockMask = ReadBitSetBytes();

	// Light sections are padded by one on each side vs chunk sections (LevelLightEngine.java:157-163).
	auto ReadLayers = [&R, BitSetGet, &Chunk](const TCHAR* LayerName, int32 MaxSections, const TArray<uint8>& Mask, const TArray<uint8>& EmptyMask)
	{
		TArray<FMCSectionLight> Out;
		Out.SetNum(MaxSections);
		const int32 Count = R.ReadVarInt();
		int32 BadLens = 0;
		int32 NextMaskBit = 0;
		for (int32 i = 0; i < Count; ++i)
		{
			while (NextMaskBit < MaxSections && !BitSetGet(Mask, NextMaskBit)) ++NextMaskBit;
			const int32 Len = R.ReadVarInt();
			const TArray<uint8> Bytes = R.ReadBytes(Len);
			if (Len != 2048) ++BadLens;
			if (NextMaskBit < MaxSections)
			{
				Out[NextMaskBit].Data = Bytes;
				Out[NextMaskBit].bHasData = Len >= 2048 || !Bytes.IsEmpty();
				Out[NextMaskBit].bPresent = true;
			}
			++NextMaskBit;
		}
		// empty-mask sections: an all-zero DataLayer exists (present, no nibble data).
		for (int32 i = 0; i < MaxSections; ++i)
		{
			if (BitSetGet(EmptyMask, i)) { Out[i].bHasData = false; Out[i].bPresent = true; }
		}
		// LIGHTDBG: temporary black-world root-cause probe (spawn-area chunks only, capped).
		static int32 LightDbgCount = 0;
		if (LightDbgCount < 24 && ((Chunk.ChunkX >= -32 && Chunk.ChunkX <= -28 && Chunk.ChunkZ >= 15 && Chunk.ChunkZ <= 19)
			|| (Chunk.ChunkX >= 7 && Chunk.ChunkX <= 9 && Chunk.ChunkZ >= -1 && Chunk.ChunkZ <= 1)))
		{
			++LightDbgCount;
			FString MaskHex, EmptyHex;
			for (int32 i = 0; i < FMath::Min(Mask.Num(), 8); ++i) MaskHex += FString::Printf(TEXT("%02X "), Mask[i]);
			for (int32 i = 0; i < FMath::Min(EmptyMask.Num(), 8); ++i) EmptyHex += FString::Printf(TEXT("%02X "), EmptyMask[i]);
			int32 HasData = 0, FirstIdx = -1, LastIdx = -1;
			for (int32 i = 0; i < Out.Num(); ++i)
				if (Out[i].bHasData) { ++HasData; if (FirstIdx < 0) FirstIdx = i; LastIdx = i; }
			// Surface sample: spawn surface ~y72 -> light section 9 (world section 4, y64..79), YIn=8.
			const int32 S72 = Out.IsValidIndex(9) ? (int32)Out[9].GetNibble(8, 8, 8) : -1;
			const int32 S200 = Out.IsValidIndex(17) ? (int32)Out[17].GetNibble(8, 8, 8) : -1;
			UE_LOG(LogMCUnreal, Log, TEXT("LIGHTDBG chunk(%d,%d) %s mask[%d]=%s empty[%d]=%s count=%d hasData=%d first=%d last=%d sky@y72=%d sky@y200=%d"),
				Chunk.ChunkX, Chunk.ChunkZ, LayerName, Mask.Num(), *MaskHex, EmptyMask.Num(), *EmptyHex, Count, HasData, FirstIdx, LastIdx, S72, S200);
		}
		if (BadLens > 0 || Count > MaxSections + 2)
			UE_LOG(LogMCUnreal, Warning, TEXT("LIGHTDESYNC chunk(%d,%d) %s: count=%d maxSections=%d badLens=%d"),
				Chunk.ChunkX, Chunk.ChunkZ, LayerName, Count, MaxSections, BadLens);
		return Out;
	};

	const int32 SecCount = Chunk.Sections.Num();
	Chunk.SkyLight = ReadLayers(TEXT("sky"), SecCount + 2, SkyMask, EmptySkyMask);
	Chunk.BlockLight = ReadLayers(TEXT("block"), SecCount + 2, BlockMask, EmptyBlockMask);

	return Chunk;
}

// ---------- P5F: container-0 inventory parsing (0x13 SET_CONTENT / 0x14 SET_DATA / 0x15 SET_SLOT) ----------
//
// ItemStack.OPTIONAL (m264/net/minecraft/world/item/ItemStack.java:125,:172-197):
//   VarInt count; <= 0 → EMPTY; else VarInt item id (holderRegistry wire id, Items.java
//   declaration order = Generated/MCItemIcons.generated.h GItemNames index) + DataComponentPatch.
// DataComponentPatch (DataComponentPatch.java:64-93):
//   VarInt positiveCount + VarInt negativeCount; positive entries = VarInt type id + payload;
//   negative entries = type id only.
// Component type ids: config-sync registry "minecraft:data_component_type" preferred; fallback =
// GCompTypes table (Tools/build_item_icons.py, DataComponents.java:125-240 declaration order).
// Every payload codec below is transcribed from m264/net/minecraft/world/item/component/*.java
// (cite inline). Wire ids: GameProtocols.java play-CB addPacket order + 1 (bundle = 0):
// set_content 18→0x13, set_data 19→0x14, set_slot 20→0x15; cross-checked against the P5H-verified
// set_equipment/set_experience/set_health/set_held_slot (counts 104-107 → 0x69-0x6C).

struct FMCInvItem
{
	int32 Count = 0;
	int32 ItemId = -1;
	int32 Damage = 0;     // "minecraft:damage" VARINT (wire id 3)
	int32 MaxDamage = 0;  // "minecraft:max_damage" VARINT (wire id 2)
	FString CustomName;   // TASK-LANG2 item 3: "minecraft:custom_name" DataComponentPatch entry
	FMCHudState::FItemExtra Ext;
	int32 Dye = -1, Glint = -1, Enchants = 0; TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks; // Glint: enchantment_glint_override, -1 not set
	TArray<int32> ExplosionColors; // FIREWORK_EXPLOSION colors (Firework.java:26-27), for the firework star item tint
	int32 Bees = 0; // Q254: bees component entity count (BundleContents.java:79-80 weight = ONE when non-empty)
	FString TrimMaterial, TrimPattern; // TRIM component (ArmorTrim.java): trim_material + trim_pattern registry names without "minecraft:"
	// Q337: BANNER_PATTERNS / BASE_COLOR live in Ext (FItemExtra.BannerPatterns / Ext.BaseColor), per stack.
};

// Q337: per-stack banner/shield pattern data for the identity-free item draw path. MCItemModels::Emit feeds it via
// MCSpecial::SetItemBannerData from the emitting stack's FMCItemTints right before MCSpecial::EmitItem (declared
// World/MCItemModels.h), so the table always holds the emitting stack's patterns, not the last packet read of the item id.
struct FMCItemBannerData { TArray<TPair<FString, int32>> Patterns; int32 BaseColor = -1; };
static TMap<int32, FMCItemBannerData> GMCItemBannerTint;
void MCSpecial::SetItemBannerData(int32 ItemId, const TArray<TPair<FString, int32>>& Pats, int32 BaseColor)
{
	GMCItemBannerTint.Add(ItemId, FMCItemBannerData{ Pats, BaseColor });
}
void MCSpecial::ItemBannerData(int32 ItemId, TArray<TPair<FString, int32>>& OutPatterns, int32& OutBaseColor)
{
	if (const FMCItemBannerData* D = GMCItemBannerTint.Find(ItemId)) { OutPatterns = D->Patterns; OutBaseColor = D->BaseColor; }
	else { OutPatterns.Empty(); OutBaseColor = -1; }
}

void MCSpecial_HeadSkinOf(int32 ItemId, FString& OutSkin) { if (const FMCItemBannerData* D = GMCItemBannerTint.Find(ItemId)) for (const TPair<FString, int32>& P : D->Patterns) if (P.Key.Contains(TEXT("/"))) OutSkin = P.Key; } // of the stack being drawn

// GF4 diagnostic toggle (MCUnrealPlayerController.cpp mc.inv.log): log non-player containers
// and 0x14 SET_DATA too, on top of the always-on container-0 parse log.
static bool FMC_InvLogEnabled()
{
	const IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.log"));
	return C && C->GetInt() != 0;
}

static const TMap<FString, int32>& FMC_InvCompKindMap()
{
	static TMap<FString, int32> Map;
	if (Map.IsEmpty())
		for (int32 i = 0; i < (int32)GCompTypeCount; ++i)
			Map.Add(FString(UTF8_TO_TCHAR(GCompTypes[i].Name)), i);
	return Map;
}

static bool FMC_InvCompName(int32 TypeId,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, FString& OutShort)
{
	const TArray<TPair<FString, FNbtTag>>* CompArr =
		Regs ? Regs->Find(TEXT("minecraft:data_component_type")) : nullptr;
	if (CompArr && CompArr->IsValidIndex(TypeId)) OutShort = (*CompArr)[TypeId].Key;
	else if (TypeId >= 0 && TypeId < (int32)GCompTypeCount) OutShort = FString(UTF8_TO_TCHAR(GCompTypes[TypeId].Name));
	else return false;
	const int32 Colon = OutShort.Find(TEXT(":"));
	if (Colon != INDEX_NONE) OutShort = OutShort.Mid(Colon + 1); // strip namespace
	return true;
}

static FIntVector MC_UnpackPos(int64 P) { return FIntVector((int32)(P >> 38), (int32)((P << 52) >> 52), (int32)((P << 26) >> 38)); } // BlockPos.of

// holderSet (ByteBufCodecs.java:712-730): VarInt n; n < 0 → Identifier UTF string; else n holder varints.
static bool FMC_InvSkipHolderSet(FMCReader& R)
{
	const int32 N = R.ReadVarInt(); // the count + 1; 0 = a tag name (ByteBufCodecs.java:718-722)
	if (N == 0) { R.ReadUtf(); return true; }
	for (int32 i = 1; i < N; ++i) R.ReadVarInt();
	return true;
}

// MobEffectInstance (MobEffectInstance.java:36-38 + Details :426-443): effect holder varint +
// Details { VAR_INT amplifier, VAR_INT duration, BOOL ambient, BOOL showParticles, BOOL showIcon,
// optional(recursive Details) }. optional() = BOOL flag first.
static bool FMC_InvSkipMobEffectInstance(FMCReader& R, TArray<FIntPoint>* Visible = nullptr) // Visible: (effect id, amplifier) when it shows particles
{
	const int32 Effect = R.ReadVarInt(); bool bFirst = true;
	for (;;)
	{
		const int32 Amp = R.ReadVarInt(); R.ReadVarInt();
		R.ReadBool(); const bool bShow = R.ReadBool(); R.ReadBool();
		if (bFirst && bShow && Visible) Visible->Add(FIntPoint(Effect, Amp)); bFirst = false;
		if (!R.ReadBool()) return true; // optional sub-Details absent
	}
}

// ConsumeEffect (ConsumeEffect.java:16-40): registry varint type dispatch.
static bool FMC_InvSkipConsumeEffect(FMCReader& R)
{
	const int32 Type = R.ReadVarInt();
	switch (Type)
	{
	case 0: // apply_effects: list(MobEffectInstance) + FLOAT probability
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!FMC_InvSkipMobEffectInstance(R)) return false;
		R.ReadFloat();
		return true;
	}
	case 1: return FMC_InvSkipHolderSet(R); // remove_effects: holderSet(ENTITY_TYPE)
	case 2: return true;                    // clear_all_effects: unit
	case 3: R.ReadFloat(); R.ReadBool(); return true; // teleport_randomly: FLOAT + BOOL
	case 4: R.SkipSound(); return true;       // play_sound: identifier
	}
	return false;
}

static bool FMC_InvSkipCompPatch(FMCReader& R,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, FMCInvItem* Cap);

// Book contents are classified MC_COMP_NBT_TAGGED (MCItemIcons.generated.h:5237-5238) but are NOT NBT on the wire:
// writable_book_content = ByteBufCodecs.list(100) of Filterable<stringUtf8(1024)> (WritableBookContent.java:21-23);
// written_book_content = composite Filterable title + author STRING_UTF8 + VAR_INT generation +
// list() of Filterable<Component NBT> + BOOL resolved (WrittenBookContent.java:54-66).
// Filterable = raw value then optional filtered value (BOOL flag + value, Filterable.java:21-23). Vanilla pages use
// get(filterEnabled) with the client's text filtering (BookViewScreen.java:304-311), off by default → store the raw value.
static bool FMC_InvReadBookContent(FMCReader& R, const FString& ShortName, FMCInvItem* Cap)
{
	if (ShortName == TEXT("writable_book_content"))
	{
		const int32 N = FMath::Min(R.ReadVarInt(), 100); // list(100) (WritableBookContent.java:22)
		for (int32 i = 0; i < N; ++i)
		{
			const FString Page = R.ReadUtf(); // Filterable raw (Filterable.java:22)
			if (R.ReadBool()) R.ReadUtf();    // optional filtered
			if (Cap) Cap->Ext.Pages.Add(MCPlainText(Page));
		}
		return true;
	}
	FString Title = R.ReadUtf();   // Filterable title raw (WrittenBookContent.java:55-56, stringUtf8(32))
	if (R.ReadBool()) R.ReadUtf(); // optional filtered title
	if (Cap) Cap->Ext.BookTitle = Title;
	const FString Author = R.ReadUtf(); // author STRING_UTF8 (:57-58)
	if (Cap) Cap->Ext.BookAuthor = Author;
	R.ReadVarInt();                // generation VAR_INT (:59-60), not shown by the book screens
	const int32 N = R.ReadVarInt(); // list() of Filterable<Component> (:61-62), no max
	for (int32 i = 0; i < N; ++i)
	{
		FNbtTag T;
		if (!FMCNbt_ReadTag(R, T, true)) return false; // raw Component (ComponentSerialization.STREAM_CODEC)
		if (R.ReadBool()) { FNbtTag F; if (!FMCNbt_ReadTag(R, F, true)) return false; } // optional filtered Component
		if (Cap) Cap->Ext.Pages.Add(MCHud_Text(T));    // component on the wire -> runs (MCHud.h:116)
	}
	R.ReadBool(); // resolved BOOL (:63-64)
	return true;
}

// Skip one component payload by EMCCompKind (Generated/MCItemIcons.generated.h).
// Cap != null only for the top-level item: captures damage/max_damage VARINTs (durability bar).
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // defined at the bottom of this file: registry names in the order the server synced them

static FMCPackComps& FMC_PackComps(FMCInvItem& It) { if (!It.Ext.Pack) It.Ext.Pack = MakeShared<FMCPackComps>(); return *It.Ext.Pack; }

static bool FMC_InvSkipCompPayload(FMCReader& R, uint8 Kind, const FString& ShortName,
	FMCInvItem* Cap, const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs)
{
	// Components whose wire form is more than the kind of the generated table says: values written in place (holder id 0), one NBT tag where Java has no network codec,
	// block predicates, optional container slots, fuel values. The complete readers are in Net/MCItemHash.cpp.
	static const TSet<FString> Whole = { TEXT("intangible_projectile"), TEXT("dispense_behavior"), TEXT("can_place_on"), TEXT("can_break"), TEXT("provides_trim_material"), TEXT("jukebox_playable"), TEXT("painting/variant"), TEXT("mob_visibility"),
		TEXT("container"), TEXT("compostable"), TEXT("cooking_fuel"), TEXT("brewing_fuel"), TEXT("instrument"), TEXT("trim") };
	if (Whole.Contains(ShortName))
	{
		if (Cap && ShortName == TEXT("instrument")) { FMCReader P = R; Cap->Ext.Instrument = MCReg_ReadHolder(TEXT("instrument"), P); } // InstrumentItem.java:32-33; -2 and below: written in place
		if (Cap && ShortName == TEXT("trim")) // ArmorTrim.java: material + pattern holders
		{
			FMCReader P = R; Cap->TrimMaterial = MCReg_HolderName(TEXT("trim_material"), P); Cap->TrimPattern = MCReg_HolderName(TEXT("trim_pattern"), P);
		}
		int32 H = 0; bool bExact = true; return MCItemHash_Component(R, ShortName, H, bExact);
	}
	switch (Kind)
	{
	case MC_COMP_UNIT: return true;
	case MC_COMP_VARINT:
		if (Cap)
		{
			const int32 V = R.ReadVarInt(); FMC_PackComps(*Cap).Values.Add(ShortName, FString::FromInt(V));
			if (ShortName == TEXT("damage")) Cap->Damage = V;
			else if (ShortName == TEXT("max_damage")) Cap->MaxDamage = V;
			else if (ShortName == TEXT("map_id")) Cap->Ext.MapId = V;
		}
		else R.ReadVarInt();
		return true;
	case MC_COMP_BOOL: { const bool V = R.ReadBool(); if (Cap) FMC_PackComps(*Cap).Values.Add(ShortName, V ? TEXT("true") : TEXT("false")); if (Cap && ShortName == TEXT("enchantment_glint_override")) Cap->Glint = V ? 1 : 0; return true; }
	case MC_COMP_FLOAT: R.ReadFloat(); return true;
	case MC_COMP_INT32: { const int32 V = R.ReadInt(); if (Cap) FMC_PackComps(*Cap).Values.Add(ShortName, FString::FromInt(V)); if (Cap && ShortName == TEXT("dyed_color")) Cap->Dye = V & 0xFFFFFF; return true; }
	case MC_COMP_IDENT: { const FString V = R.ReadUtf(); if (Cap) FMC_PackComps(*Cap).Values.Add(ShortName, V); if (Cap && ShortName == TEXT("item_model")) FMC_PackComps(*Cap).Model = V; else if (Cap && ShortName == TEXT("tooltip_style")) FMC_PackComps(*Cap).TooltipStyle = V; return true; } // Identifier = VarInt-len UTF
	case MC_COMP_REG_VARINT: { const int32 V = R.ReadVarInt(); if (V == 0 && ShortName == TEXT("break_sound")) { R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); } if (Cap) { if (ShortName == TEXT("base_color")) Cap->Ext.BaseColor = V; } return true; } // DataComponents.java:326-328 BASE_COLOR = DyeColor.STREAM_CODEC (DyeColor.java:42 enum varint id); shield item base (ShieldSpecialRenderer.java:52); Q337: per stack in FItemExtra
	case MC_COMP_HOLDER_SET: return FMC_InvSkipHolderSet(R);
	case MC_COMP_NBT_TAGGED:
	{
		// Book contents carry a Filterable payload, not an NBT tag (see FMC_InvReadBookContent above).
		if (ShortName == TEXT("writable_book_content") || ShortName == TEXT("written_book_content"))
			return FMC_InvReadBookContent(R, ShortName, Cap);
		FNbtTag T;
		if (!FMCNbt_ReadTag(R, T, true)) return false;
		// TASK-LANG2 item 3: "minecraft:custom_name" carries the item's name Component
		// (DataComponentPatch: NBT_TAGGED kind); extract it like chat components so the
		// tooltip can show the /give-anme name in italic (ItemStack.java:836-842).
		if (Cap && ShortName == TEXT("custom_name")) MC_ExtractComponentText(T, Cap->CustomName);
		return true;
	}
	case MC_COMP_NBT_LIST: // VarInt count + N named NBT tags
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		return true;
	}
	case MC_COMP_ENCH_MAP: // ItemEnchantments.java:38-40: map = VarInt count + (holder varint + VAR_INT level) pairs
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { const int32 Hold = R.ReadVarInt(), Lvl = R.ReadVarInt(); if (!Cap) continue; const FString En = MCEntity_RegistryName(TEXT("minecraft:enchantment"), Hold); (ShortName == TEXT("enchantments") ? FMC_PackComps(*Cap).Enchants : FMC_PackComps(*Cap).Stored).Add(En, Lvl); if (ShortName == TEXT("enchantments")) { const FNbtTag* D = MCReg_Find(TEXT("enchantment"), En); float& Time = Cap->Ext.CrossbowTime; if (D) Time = MCReg_ValueEffect(MCReg_Get(D, TEXT("effects.minecraft:crossbow_charge_time")), Lvl, Time); else if (En == TEXT("minecraft:quick_charge")) Time -= 0.25f * Lvl; } }
		if (Cap && ShortName == TEXT("enchantments")) Cap->Enchants = N;
		return true;
	}
	case MC_COMP_FOOD: // FoodProperties.java:30-37: VAR_INT nutrition + FLOAT saturation + BOOL canAlwaysEat
		R.ReadVarInt(); R.ReadFloat(); R.ReadBool(); return true;
	case MC_COMP_CONSUMABLE: // Consumable.java:49-61: FLOAT + ItemUseAnimation enum varint
		// + optional(SoundEvent IDENT) + BOOL hasConsumeParticles + list(ConsumeEffect)
	{
		const float Sec = R.ReadFloat();
		const int32 Anim = R.ReadVarInt(); if (Cap) { FMCPackComps& C = FMC_PackComps(*Cap); C.bConsume = true; C.ConsumeSeconds = Sec; C.ConsumeAnim = Anim; }
		if (R.ReadBool()) R.SkipSound();
		R.ReadBool();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!FMC_InvSkipConsumeEffect(R)) return false;
		return true;
	}
	case MC_COMP_TOOL: // Tool.java:27-35: list(Rule) + FLOAT + VAR_INT + BOOL.
		// Rule (Tool.java:68-76): holderSet(BLOCK) + optional(FLOAT speed) + optional(BOOL correctForDrops)
	{
		const int32 Rules = R.ReadVarInt(); if (Rules < 0 || Rules > R.Remaining()) return false;
		FMCPackComps Tool;
		for (int32 i = 0; i < Rules; ++i)
		{
			FMCPackComps::FToolRule& Rule = Tool.ToolRules.AddDefaulted_GetRef(); const int32 N = R.ReadVarInt(); if (N < 0 || N > R.Remaining() + 1) return false;
			if (N == 0) Rule.Tag = R.ReadUtf(); else for (int32 k = 1; k < N; ++k) Rule.Blocks.Add(R.ReadVarInt()); // holderSet: count + 1, 0 = a tag
			if (R.ReadBool()) Rule.Speed = R.ReadFloat();
			if (R.ReadBool()) Rule.Correct = R.ReadBool() ? 1 : 0;
		}
		Tool.ToolSpeed = R.ReadFloat(); R.ReadVarInt(); Tool.bToolCreative = R.ReadBool();
		if (Cap) { FMCPackComps& Pack = FMC_PackComps(*Cap); Pack.ToolRules = MoveTemp(Tool.ToolRules); Pack.ToolSpeed = Tool.ToolSpeed; Pack.bToolCreative = Tool.bToolCreative; }
		return true;
	}
	case MC_COMP_WEAPON: R.ReadVarInt(); R.ReadFloat(); return true; // Weapon.java:19-21
	case MC_COMP_ATTRMOD: // ItemAttributeModifiers.java:39-40 list(Entry); Entry :126-135:
		// attribute holder varint + Identifier name + DOUBLE amount + operation enum varint
		// (AttributeModifier.java:22-30,:38-43) + EquipmentSlotGroup enum varint (EquipmentSlotGroup.java:26)
		// + Display.Type varint (:250-258: 0 DEFAULT unit, 1 HIDDEN unit, 2 OVERRIDE → NBT)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadVarInt();
			R.ReadUtf();
			R.ReadDouble();
			R.ReadVarInt();
			R.ReadVarInt();
			const int32 Disp = R.ReadVarInt();
			if (Disp == 2) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		}
		return true;
	}
	case MC_COMP_EQUIPPABLE: // Equippable.java:63-84: EquipmentSlot enum varint + optional(IDENT)×3
		// + optional(holderSet ENTITY_TYPE) + BOOL×5 + optional(shearingSound IDENT)
	{
		const int32 Slot = R.ReadVarInt(); FString Asset, Over;
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) Asset = R.ReadUtf();
		if (R.ReadBool()) Over = R.ReadUtf();
		if (Cap) { FMCPackComps& C = FMC_PackComps(*Cap); C.bEquip = true; C.EquipSlot = Slot; C.EquipAsset = Asset; C.Overlay = Over; }
		if (R.ReadBool()) if (!FMC_InvSkipHolderSet(R)) return false;
		for (int32 i = 0; i < 5; ++i) R.ReadBool();
		if (R.ReadBool()) R.SkipSound();
		return true;
	}
	case MC_COMP_SWING: { const int32 Ty = R.ReadVarInt(), Tk = R.ReadVarInt(); if (Cap) { FMCPackComps& C = FMC_PackComps(*Cap); if (ShortName == TEXT("attack_animation")) { C.AttackType = Ty; C.AttackTicks = Tk; } else { C.InteractType = Ty; C.InteractTicks = Tk; } } return true; } // SwingAnimation.java:20-22
	case MC_COMP_BLOCK_STATE: // BlockItemStateProperties.java:28-33: map(STRING_UTF8, STRING_UTF8)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { const FString K = R.ReadUtf(), V = R.ReadUtf(); if (Cap) FMC_PackComps(*Cap).BlockState.Add(K, V); }
		return true;
	}
	case MC_COMP_LODESTONE: // LodestoneTracker.java:22-24: optional(GlobalPos = IDENT dim + packed LONG) + BOOL
	{
		const bool bTarget = R.ReadBool(); FString Dim; FIntVector Pos = FIntVector::ZeroValue; if (bTarget) { Dim = R.ReadUtf(); Pos = MC_UnpackPos(R.ReadLong()); }
		R.ReadBool();
		if (Cap) { Cap->Ext.bLodestone = true; Cap->Ext.bLodestoneTarget = bTarget; Cap->Ext.LodestoneDim = Dim; Cap->Ext.Lodestone = Pos; }
		return true;
	}
	case MC_COMP_TYPED_ENTITY:
		R.ReadVarInt();
		{ FNbtTag T; return FMCNbt_ReadTag(R, T, true); }
	case MC_COMP_SIGN_TEXT: // SignText.java:39-47: fixedSizeList(4) NBT (NO count prefix) + optional(4 NBT)
		// + DyeColor enum varint + BOOL glowingText
	{
		for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		if (R.ReadBool()) for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		R.ReadVarInt(); R.ReadBool();
		return true;
	}
	case MC_COMP_FIREWORKS: // Fireworks.java:26-28: VAR_INT flightDuration + list(max 256) of FireworkExplosion:
		// Shape enum varint + INT-list + INT-list + BOOL + BOOL.
	{
		R.ReadVarInt(); TSharedPtr<TArray<FMCFireworkExplosion>> All = MakeShared<TArray<FMCFireworkExplosion>>();
		for (int32 N = FMath::Min(R.ReadVarInt(), 256); N > 0; --N)
		{
			FMCFireworkExplosion& X = All->AddDefaulted_GetRef(); X.Shape = R.ReadVarInt();
			for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) X.Colors.Add(R.ReadInt());
			for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) X.FadeColors.Add(R.ReadInt());
			X.bTrail = R.ReadBool(); X.bTwinkle = R.ReadBool();
		}
		if (Cap) Cap->Fireworks = All; return true;
	}
	case MC_COMP_FIREWORK_EXP: // FireworkExplosion.java:40-47: Shape enum varint + INT-list×2 + BOOL×2
	{
		R.ReadVarInt();
		const int32 L = FMath::Clamp(R.ReadVarInt(), 0, R.Remaining() / 4); TArray<int32> C; C.SetNumUninitialized(L); for (int32 j = 0; j < L; ++j) C[j] = R.ReadInt();
		const int32 E = R.ReadVarInt(); for (int32 j = 0; j < E; ++j) R.ReadInt();
		R.ReadBool(); R.ReadBool();
		if (Cap) Cap->ExplosionColors = MoveTemp(C);
		return true;
	}
	case MC_COMP_BANNER_PATTERNS: // BannerPatternLayers.java:30-32,:88-89: list(Layer: BannerPattern holder varint + DyeColor enum varint)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			FString Pat = MCReg_HolderName(TEXT("banner_pattern"), R); // a registry's name, or the one of a pattern written in place
			const int32 DyeId = R.ReadVarInt(); // DyeColor.java:42 enum varint id 0-15 (composite order BannerPatternLayers.java:88-89)
			if (Cap) Cap->Ext.BannerPatterns.Add(TPair<FString, int32>(MoveTemp(Pat), DyeId)); // Q337: per stack in FItemExtra (BannerPatternLayers.java:88-89)
		}
		return true;
	}
	case MC_COMP_POTION: // PotionContents.java:59-67: optional(varint Potion) + optional(INT color)
		// + list(MobEffectInstance) + optional(STRING_UTF8 custom name)
	{
		if (Cap) Cap->Ext.bHasPotion = true; // POTION_CONTENTS present; Potion.java:25-26 colours by contents, not id
		bool bOwnColor = false; TArray<FIntPoint> Eff; if (R.ReadBool()) { int32 PId = R.ReadVarInt(); if (Cap) Cap->Ext.PotionId = PId; }
		if (R.ReadBool()) { const int32 PCol = R.ReadInt(); if (Cap) Cap->Ext.PotionColor = PCol & 0xFFFFFF; bOwnColor = true; } // PotionContents.java:125-126 customColor overrides
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!FMC_InvSkipMobEffectInstance(R, &Eff)) return false;
		if (Cap && !bOwnColor) Cap->Ext.PotionColor = MCPotion_Color(Cap->Ext.PotionId, Eff);
		if (R.ReadBool()) R.ReadUtf();
		return true;
	}
	case MC_COMP_STEW: // SuspiciousStewEffects.java:30-32,:66-68: list(varint effect + VAR_INT duration)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); }
		return true;
	}
	case MC_COMP_BEE_LIST: // Bees.java: list(BeehiveBlockEntity.Occupant, :369-378: TypedEntityData + VAR_INT + VAR_INT)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadVarInt();
			FNbtTag T;
			if (!FMCNbt_ReadTag(R, T, true)) return false;
			R.ReadVarInt(); R.ReadVarInt();
		}
		if (Cap) Cap->Bees = N; // Q254: bundle weight reads the bee count (BundleContents.java:79-80)
		return true;
	}
	case MC_COMP_ITEM_TEMPLATE: // ItemStackTemplate.java:30-37: item varint + VAR_INT count + patch
	{
		R.ReadVarInt(); R.ReadVarInt();
		return FMC_InvSkipCompPatch(R, Regs, nullptr);
	}
	case MC_COMP_ITEM_TEMPLATE_LIST: // ChargedProjectiles.java, BundleContents.java: list(ItemStackTemplate), each item varint + VAR_INT count + patch (ItemStackTemplate.java:30-37)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			const int32 Item = R.ReadVarInt();
			const int32 ItemCount = R.ReadVarInt();
			if (Cap && i == 0 && ShortName == TEXT("charged_projectiles")) Cap->Ext.Charged = Item >= 0 && Item < (int32)GItemCount && FString(GItemNames[Item]).EndsWith(TEXT("firework_rocket")) ? 2 : 1;
			if (Cap && ShortName == TEXT("bundle_contents"))
			{
				// Q254 gap10: BundleContents.STREAM_CODEC = list(ItemStackTemplate) (BundleContents.java:33-35).
				// An entry that is itself a bundle carries its own bundle_contents in its patch (:74-77).
				FMCHudState::FMCBundleSlotEntry BE; BE.ItemId = Item; BE.Count = ItemCount;
				FMCInvItem SubCap;
				if (!FMC_InvSkipCompPatch(R, Regs, &SubCap)) return false;
				BE.bBees = SubCap.Bees > 0; // BundleContents.java:79-80: non-empty BEES -> weight ONE
				BE.Nested = MoveTemp(SubCap.Ext.BundleItems);
				Cap->Ext.BundleItems.Add(MoveTemp(BE));
			}
			else if (!FMC_InvSkipCompPatch(R, Regs, nullptr)) return false;
		}
		return true;
	}
	case MC_COMP_USE_COOLDOWN: // UseCooldown.java:23-25: FLOAT + optional(IDENT)
		R.ReadFloat();
		if (R.ReadBool()) R.ReadUtf();
		return true;
	case MC_COMP_USE_EFFECTS: // UseEffects.java:19-23: BOOL + BOOL + FLOAT
		R.ReadBool(); R.ReadBool(); R.ReadFloat(); return true;
	case MC_COMP_DEATH_PROT: // DeathProtection.java:22-24: list(ConsumeEffect)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!FMC_InvSkipConsumeEffect(R)) return false;
		return true;
	}
	case MC_COMP_ATTACK_RANGE: // AttackRange.java:39-49: 6 FLOAT fields
		for (int32 i = 0; i < 6; ++i) R.ReadFloat();
		return true;
	case MC_COMP_PIERCING: // PiercingWeapon.java:36-46: BOOL + BOOL + optional(IDENT)×2
		R.ReadBool(); R.ReadBool();
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.SkipSound();
		return true;
	case MC_COMP_KINETIC: // KineticWeapon.java:56-75: VAR_INT + VAR_INT + optional(Condition)×3
		// (dismount/knockback/damage, Condition STREAM_CODEC = VAR_INT + FLOAT + FLOAT)
		// + FLOAT + FLOAT + optional(IDENT)×2
	{
		R.ReadVarInt(); R.ReadVarInt();
		for (int32 i = 0; i < 3; ++i)
			if (R.ReadBool()) { R.ReadVarInt(); R.ReadFloat(); R.ReadFloat(); }
		R.ReadFloat(); R.ReadFloat();
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.SkipSound();
		return true;
	}
	case MC_COMP_BLOCKS_ATKS: // BlocksAttacks.java:52-67: FLOAT + FLOAT + list(DamageReduction)
		// (DamageReduction :139-149 = FLOAT + optional(holderSet) + FLOAT + FLOAT)
		// + ItemDamageFunction (:170-176 = 3 FLOAT) + optional(holderSet) + optional(IDENT)×2
	{
		if (Cap) FMC_PackComps(*Cap).bBlocks = true;
		R.ReadFloat(); R.ReadFloat();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadFloat();
			if (R.ReadBool()) if (!FMC_InvSkipHolderSet(R)) return false;
			R.ReadFloat(); R.ReadFloat();
		}
		R.ReadFloat(); R.ReadFloat(); R.ReadFloat();
		if (R.ReadBool()) if (!FMC_InvSkipHolderSet(R)) return false;
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.SkipSound();
		return true;
	}
	case MC_COMP_TOOLTIP_DISPLAY: // TooltipDisplay.java:26-33: BOOL + BOOL + collection of
		// DataComponentType varints (DataComponentType.java:18 = registry varint; collection = VarInt count + n)
	{
		R.ReadBool(); R.ReadBool();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) R.ReadVarInt();
		return true;
	}
	case MC_COMP_CMD: // CustomModelData.java:23-33: FLOAT list + BOOL list + STRING_UTF8 list + INT list
	{
		const int32 F = R.ReadVarInt(); for (int32 i = 0; i < F; ++i) { const float V = R.ReadFloat(); if (Cap) FMC_PackComps(*Cap).Floats.Add(V); }
		const int32 B = R.ReadVarInt(); for (int32 i = 0; i < B; ++i) { const bool V = R.ReadBool(); if (Cap) FMC_PackComps(*Cap).Flags.Add(V); }
		const int32 S = R.ReadVarInt(); for (int32 i = 0; i < S; ++i) { const FString V = R.ReadUtf(); if (Cap) FMC_PackComps(*Cap).Strings.Add(V); }
		const int32 C = R.ReadVarInt(); for (int32 i = 0; i < C; ++i) { const int32 V = R.ReadInt(); if (Cap) FMC_PackComps(*Cap).Colors.Add(V); }
		return true;
	}
	case MC_COMP_PROFILE: // ResolvableProfile.java:36-40: either(GAME_PROFILE | Partial) + PlayerSkin.Patch.
		// GAME_PROFILE (ByteBufCodecs.java:256-257): UUID(16B) + name utf + properties (:229-253:
		// VarInt count + per property utf name + utf value + optional(utf signature)).
		// Partial (ResolvableProfile.java:145-153): optional(name utf) + optional(UUID) + properties.
		// Patch (PlayerSkin.java:49-58): optional(ResourceTexture = IDENT, ClientAsset.java:22)×3
		// + optional(PlayerModelType BOOL, PlayerModelType.java:18).
	{
		FMCProfile Pr; Pr.Read(R); if (Cap) { Cap->Ext.BannerPatterns.RemoveAll([](const TPair<FString, int32>& B) { return B.Key.Contains(TEXT("/")); }); Cap->Ext.BannerPatterns.Add({ MCSkin_Head(Pr), 0 }); } // the skin of a head travels with its stack in the place of a banner's patterns, which a head never has
		return true;
	}
	case MC_COMP_POT_DECORATIONS: // PotDecorations.java:35-43: 4× optional(ItemStackTemplate)
		for (const TCHAR* Side : { TEXT("back"), TEXT("left"), TEXT("right"), TEXT("front") }) // kept beside the banner patterns, like the skin of a head: every way of drawing a stack carries those (MCSpecial::EmitItem)
			if (R.ReadBool())
			{
				const int32 SideItem = R.ReadVarInt(); R.ReadVarInt(); if (Cap) Cap->Ext.BannerPatterns.Add({ FString::Printf(TEXT("pot/%s/%s"), Side, *MCItemModels::NameOf(SideItem)), 0 });
				if (!FMC_InvSkipCompPatch(R, Regs, nullptr)) return false;
			}
		return true;
	}
	UE_LOG(LogMCUnreal, Warning, TEXT("INV: component kind %d ('%s') unhandled, item patch truncated"), Kind, *ShortName);
	return false;
}

static bool FMC_InvSkipCompPatch(FMCReader& R,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, FMCInvItem* Cap)
{
	const int32 PosCount = R.ReadVarInt();
	const int32 NegCount = R.ReadVarInt();
	if (PosCount == 0 && NegCount == 0) return true;
	for (int32 i = 0; i < PosCount; ++i)
	{
		const int32 TypeId = R.ReadVarInt();
		FString Name;
		if (!FMC_InvCompName(TypeId, Regs, Name))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("INV: component type id %d unresolvable, patch truncated"), TypeId);
			return false;
		}
		const int32* KindIdx = FMC_InvCompKindMap().Find(Name);
		if (!KindIdx)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("INV: component '%s' (id %d) not in GCompTypes, patch truncated"), *Name, TypeId);
			return false;
		}
		if (Cap) FMC_PackComps(*Cap).Has.Add(Name);
		if (!FMC_InvSkipCompPayload(R, GCompTypes[*KindIdx].Kind, Name, Cap, Regs)) return false;
	}
	for (int32 i = 0; i < NegCount; ++i) { const int32 T = R.ReadVarInt(); FString Name; if (Cap && FMC_InvCompName(T, Regs, Name)) FMC_PackComps(*Cap).Gone.Add(Name); }
	return true;
}

// Q103: ItemStackTemplate (ItemStackTemplate.java:30-38) = Item.STREAM_CODEC holder VarInt +
// VAR_INT count + DataComponentPatch — the stonecutter result display carrier
// (SlotDisplay ItemStackSlotDisplay, SlotDisplay.java:265-267).
bool MC_RecipeSkipTemplate(FMCReader& R, int32& OutItemId, int32& OutCount)
{
	OutItemId = R.ReadVarInt(); // item holder = VarInt registry id (ByteBufCodecs.java:693-695)
	OutCount = R.ReadVarInt();  // ItemStackTemplate.java:33
	return FMC_InvSkipCompPatch(R, nullptr, nullptr); // ItemStackTemplate.java:35; GCompTypes fallback (MCConnection.cpp:1580-1581)
}

// Q485: the "minecraft:damage" VARINT of the item stack MC_ReadItemPatch parsed last (captured at :2366). FMCEquipItem/FMCMetaValue
// have no damage field and their headers are not in this card's WRITE, so the SET_ENTITY_DATA handler folds this into the record's
// item-stack entry (FMCMetaValue.LongVal, untouched by serializer 7) right after the frame read — the frame's own stack re-parses first.
static int32 GMCItemStackDamageSeen = 0;

bool MC_ReadItemPatch(FMCReader& R, const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, FMCEquipItem* Out)
{
	FMCInvItem It; if (!FMC_InvSkipCompPatch(R, Regs, &It)) return false;
	GMCItemStackDamageSeen = It.Damage;
	if (Out) { Out->Damage = It.Damage; Out->Pack = It.Ext.Pack; Out->Dye = It.Dye; Out->bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; Out->Fireworks = It.Fireworks; Out->MapId = It.Ext.MapId; Out->CustomName = MoveTemp(It.CustomName);
		Out->Charged = It.Ext.Charged; Out->bHasPotion = It.Ext.bHasPotion; Out->PotionColor = It.Ext.PotionColor; Out->FireworkExplosion = It.ExplosionColors;
		Out->TrimMaterial = MoveTemp(It.TrimMaterial); Out->TrimPattern = MoveTemp(It.TrimPattern);
		Out->BannerPatterns = MoveTemp(It.Ext.BannerPatterns); Out->BaseColor = It.Ext.BaseColor; } // Q337: the stack's own BANNER_PATTERNS / BASE_COLOR (BannerPatternLayers.java:88-89, DataComponents.java:326-328)
	return true; // MapId: map_id component captured at :1694; CustomName: Q156 custom_name payload (:1791); Charged: charged_projectiles (:2358); Trim: MC_COMP_TRIM holders (:2314)
}

// ItemStack.OPTIONAL → FMCInvItem. Returns false only on a truncated/malformed patch.
static bool FMC_InvReadItemStack(FMCReader& R, FMCInvItem& Out,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs)
{
	Out = FMCInvItem();
	const int32 Count = R.ReadVarInt();
	if (Count <= 0) return true; // empty stack (ItemStack.java:172-197)
	Out.Count = Count;
	Out.ItemId = R.ReadVarInt();
	const int32 PatchStart = R.Tell(); // Q156: reader position before the DataComponentPatch
	if (!FMC_InvSkipCompPatch(R, Regs, &Out)) return false;
	// Q156: keep the raw patch bytes (counts + entries, DataComponentPatch.java:64-93); empty when
	// both counts are 0 (:69-71) — the two 0x00 count bytes carry no information.
	const int32 PatchEnd = R.Tell();
	Out.Ext.Patch.Append(R.RawPtr() + PatchStart, PatchEnd - PatchStart);
	if (Out.Ext.Patch.Num() == 2 && Out.Ext.Patch[0] == 0 && Out.Ext.Patch[1] == 0) Out.Ext.Patch.Empty();
	// Q262 entry 2: remember the head skin per item id for the identity-free item draw path.
	return true; // Q337: banner/shield patterns are per stack in Out.Ext now, no per-item-id record here
}

// A slot from an item id, a count and raw DataComponentPatch bytes: what the menu simulation takes out of a bundle or changes in it (Gui/MCMenuRules.cpp).
static bool FMC_StackFromPatch(const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, int32 ItemId, int32 Count, const TArray<uint8>& Patch, FMCHudState::FSlot& Out)
{
	FMCInvItem It; if (Patch.Num()) { FMCReader R(Patch.GetData(), Patch.Num()); if (!FMC_InvSkipCompPatch(R, Regs, &It)) return false; }
	Out = FMCHudState::FSlot{ Count, ItemId, It.Damage, It.MaxDamage }; Out.CustomName = It.CustomName; Out.Ext = It.Ext; Out.Ext.Patch = Patch;
	Out.Ext.Dye = It.Dye; Out.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; Out.Ext.FireworkExplosion = It.ExplosionColors; Out.Ext.TrimMaterial = It.TrimMaterial; Out.Ext.TrimPattern = It.TrimPattern; return true;
}
bool MCConnection_StackFromPatch(const UMCConnection* Conn, int32 ItemId, int32 Count, const TArray<uint8>& Patch, FMCHudState::FSlot& Out) { return Conn && FMC_StackFromPatch(Conn->EntityStore.Registries, ItemId, Count, Patch, Out); }

// CONT3: ItemCost (m264 world/item/trading/ItemCost.java:26-28) = Item.STREAM_CODEC
// (holderRegistry wire = VarInt id only) + VAR_INT count + DataComponentExactPredicate
// (DataComponentExactPredicate.java:23-25 = TypedDataComponent list = VarInt count +
// per entry VarInt type registry id + value payload — same shapes as the DataComponentPatch
// positive entries above, minus the positive/negative split).
static bool FMC_InvReadItemCost(FMCReader& R, FMCHudState::FSlot& Out,
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs)
{
	Out = FMCHudState::FSlot();
	const int32 Item = R.ReadVarInt();
	const int32 Count = R.ReadVarInt();
	const int32 PredCount = R.ReadVarInt(); const int32 From = R.Tell();
	for (int32 i = 0; i < PredCount; ++i)
	{
		const int32 TypeId = R.ReadVarInt();
		FString Name;
		if (!FMC_InvCompName(TypeId, Regs, Name)) return false;
		const int32* KindIdx = FMC_InvCompKindMap().Find(Name);
		if (!KindIdx) return false;
		if (!FMC_InvSkipCompPayload(R, GCompTypes[*KindIdx].Kind, Name, nullptr, Regs)) return false;
	}
	// ItemCost.itemStack: the stack with the named components, which is also what the predicate asks for (MCMenu_CostTest)
	TArray<uint8> Patch; if (PredCount > 0) { FMCWriter W; W.WriteVarInt(PredCount); W.WriteVarInt(0); Patch = W.Data; Patch.Append(R.RawPtr() + From, R.Tell() - From); }
	return FMC_StackFromPatch(Regs, Item, Count, Patch, Out);
}

// Q133: recipe book Text callback — wire Component NBT tag -> FMCRichText with the client language
// (same rule as MCHud.cpp:134); used by FMCRecipeBook::ReadAdd / ReadGhost for smithing-trim descriptions.
static FMCRichText MCBook_Text(const FNbtTag& N)
{
	return MCRichText_FromNbt(N, [](const FString& Key, const FString& Fallback) { const FString S = MCLang(*Key); return S == Key && !Fallback.IsEmpty() ? Fallback : S; });
}

void UMCConnection::DropLevel()
{
	MCSoundManager::StopAll(); MCParticles::Clear(); MCAmbientParticles::Clear();
	// A fresh ClientLevel starts with rainLevel = thunderLevel = 0 (Level.java float fields default to 0; the new
	// level is built here by handleRespawn :1193-1195 on a dimension change and by handleLogin :473-475 on join).
	FMCEnvironment::Get().SetRain(0.0f); FMCEnvironment::Get().SetThunder(0.0f);
	RemovedPlayerVehicleId = -1; ServerVerifiedStates.Reset(); // the new ClientLevel has its own prediction handler
	OnLevelDropped.ExecuteIfBound(); const TArray<int64> Keys = Chunks.Keys();
	for (const int64 Key : Keys) { OnChunkForgotten.ExecuteIfBound((int32)(Key >> 32), (int32)(uint32)Key); MCSpecial::ForgetChunk((int32)(Key >> 32), (int32)(uint32)Key); }
	TArray<int32> Eids; EntityStore.Entities.GetKeys(Eids);
	for (const int32 Eid : Eids) { EntityStore.Remove(Eid); OnEntityRemove.ExecuteIfBound(Eid); }
	// ClientDebugSubscriber.dropLevel (:195-198, ClientPacketListener.java:1198): the values go, the subscriptions stay; a new login clears those too.
	GMCDebugValues.DropLevel(); GMCGameTestHighlights.Clear(); // the highlights: LevelExtractor.java:503
	// A fresh ClientPacketListener owns the DebugQueryHandler: transactionId back to -1 and no callback (DebugQueryHandler.java:13-14).
	DebugQueryTransactionId = -1; DebugQueryCallback = nullptr;
}

// ---- Q380: F3+I server tag query + debug sample packet (state in MCConnection.h, DebugQueryHandler block) ----

// DebugQueryHandler.startTransaction (DebugQueryHandler.java:30-33): callback stored, transactionId = ++transactionId
// (:32). queryEntityTag (:35-38): ServerboundEntityTagQueryPacket(transactionId, entityId); codec (m264
// ServerboundEntityTagQueryPacket.java:20-28): writeVarInt transactionId + writeVarInt entityId; SB id 0x1F
// (GameProtocols.java:94, id = 94 - 63). The callback (MCCopyRecreateCommand, MCDebugKeys.cpp) fills the
// clipboard when the 0x7F answer arrives; nothing client-side happens here.
void UMCConnection::QueryEntityTag(int32 Eid, TFunction<void(const FNbtTag*)> Callback)
{
	DebugQueryCallback = MoveTemp(Callback); // :31
	const int32 TxId = ++DebugQueryTransactionId; // :32 return ++transactionId
	FMCWriter W;
	W.WriteVarInt(0x19); // SERVERBOUND_ENTITY_TAG_QUERY
	W.WriteVarInt(TxId);
	W.WriteVarInt(Eid);
	SendFramed(MoveTemp(W.Data));
}

// queryBlockEntityTag (DebugQueryHandler.java:40-43): callback stored, ++transactionId, ServerboundBlockEntityTagQueryPacket;
// codec (m264 ServerboundBlockEntityTagQueryPacket.java:21-29): writeVarInt transactionId + writeBlockPos (packed long,
// BlockPos.asLong); SB id 0x02 (GameProtocols.java:65, id = 65 - 63).
void UMCConnection::QueryBlockEntityTag(int32 X, int32 Y, int32 Z, TFunction<void(const FNbtTag*)> Callback)
{
	DebugQueryCallback = MoveTemp(Callback); // :41 startTransaction stores the callback
	const int64 Packed = ((int64)(X & 0x3FFFFFF) << 38) | (int64)(Y & 0xFFF) | ((int64)(Z & 0x3FFFFFF) << 12); // BlockPos.asLong
	const int32 TxId = ++DebugQueryTransactionId;
	FMCWriter W;
	W.WriteVarInt(0x02);
	W.WriteVarInt(TxId);
	W.WriteLong(Packed);
	SendFramed(MoveTemp(W.Data));
}

// ClientDebugSubscriber.tick (ClientDebugSubscriber.java:74-98): the wanted set (requestedSubscriptions :45-67: TICK_TIME while the F3 charts show,
// the others with the MC_DEBUG_* switches, Net/MCDebugValues.h) is sent when it changes; then the expired values go. ServerboundDebugSubscriptionRequestPacket
// (m264 :14-18): VarInt set size + the registry ids; SB id 0x17 (GameProtocols.java, counted by position).
void UMCConnection::TickDebugSubscription()
{
	const TSet<EMCDebugSub> Want = IsInPlay() ? FMCDebugValues::Requested(MCDChart_ShowFps()) : TSet<EMCDebugSub>();
	if (Want.Num() != GMCDebugValues.Remote.Num() || !Want.Includes(GMCDebugValues.Remote))
	{
		GMCDebugValues.SetRemote(Want);
		FMCWriter W;
		W.WriteVarInt(0x17); // SERVERBOUND_DEBUG_SUBSCRIPTION_REQUEST
		W.WriteVarInt(Want.Num());
		for (const EMCDebugSub S : Want) W.WriteVarInt((int32)S);
		SendFramed(MoveTemp(W.Data));
	}
	GMCDebugValues.Tick(FMCEnvironment::Get().GetGameTime());
}

void UMCConnection::HandlePlayCb(uint8 Id, FMCReader& R)
{ MC_MEM("Net");
	UE_LOG(LogMCNoise, Log, TEXT("RXCB 0x%02X (%d bytes remain)"), Id, R.Remaining());
	if (Id == 0x00)
	{
		// ClientboundBundleDelimiter: [00][subpacket id+body]*[00]
		while (R.Remaining() > 0)
		{
			const int32 SubId = R.ReadVarInt();
			if (SubId == 0) break;
			HandlePlayCb((uint8)SubId, R);
		}
		return;
	}
	if (Id == 0x10 && GMCGameScreens.CommandBlock.bOpen)
	{
		// ClientboundCommandSuggestionsPacket while the command block screen is open: feed BOTH its list
		// (FMCCommandBlockScreen::Suggestions, gated on its own AskId, MCCommandBlockScreen.cpp:140-145) and the
		// chat's (GMCHud.Packet 0x10 -> FMCChat::Suggestions, MCHudChat.cpp:153-157) from two readers over the same body.
		const TArray<uint8> Raw = R.ReadBytes(R.Remaining());
		FMCReader R2(Raw.GetData(), Raw.Num());
		GMCGameScreens.CommandBlock.Suggestions(R2);
		FMCReader R3(Raw.GetData(), Raw.Num());
		GMCHud.Packet(*this, Id, R3);
		return;
	}
	if (Id == MC264::PLAY_CB_SET_PASSENGERS) // the maps are GMCHud's; the rest of handleSetEntityPassengersPacket (:1069-1103) is here
	{
		const TArray<uint8> Raw = R.ReadBytes(R.Remaining());
		FMCReader Peek(Raw.GetData(), Raw.Num()), Whole(Raw.GetData(), Raw.Num());
		const int32 VehicleId = Peek.ReadVarInt(), Num = Peek.ReadVarInt(); bool bOwn = false;
		for (int32 i = 0; i < Num && Peek.Remaining() > 0; ++i) bOwn |= Peek.ReadVarInt() == JoinGamePlayerId;
		const bool bWasMounted = RidesOn(VehicleId); GMCHud.Packet(*this, Id, Whole);
		const FMCEntityRecord* Ve = EntityStore.Find(VehicleId); if (!Ve || !bOwn) return;
		RemovedPlayerVehicleId = -1; if (bWasMounted) return;
		if (Ve->TypeName.EndsWith(TEXT("boat")) || Ve->TypeName.EndsWith(TEXT("raft"))) { GMCPlayer.YRot = Ve->Yaw; GMCPlayer.bLookFromServer = true; } // :1087-1091
		const FString Hint = MCLang(Ve->TypeName.EndsWith(TEXT("cushion")) ? TEXT("mount.sit") : TEXT("mount.onboard")).Replace(TEXT("%1$s"), *MCTextString(MCBoundKeyMessage(TEXT("key.sneak"))));
		GMCHud.Titles.SetActionBar(MCPlainText(Hint), false); GMCNarrator.SaySystemNow(Hint); // :1093-1098
		return;
	}
	if (GMCHud.Packet(*this, Id, R)) return;
	switch (Id)
	{
	case 0x11: // ClientboundCommandsPacket (GameProtocols.java:158, id = 158 - 141 = 17; anchors :157 -> 0x10, :159 -> 0x12): replaces GMCCommandTree
		GMCCommandTree.Read(R);
		break;
	case 0x1F: // ClientboundDebugSamplePacket (GameProtocols.java:172, id = 172 - 141 = 0x1F): server tick times for the F3+2 tps chart
	{
		// Codec (m264 ClientboundDebugSamplePacket.java:14-21): readLongArray (VarInt count + count longs) + readEnum(RemoteDebugSampleType) VarInt ordinal.
		const int32 Q380Count = R.ReadVarInt();
		const int32 Q380N = FMath::Max(0, FMath::Min(Q380Count, R.Remaining() / 8)); // checked read: never run past the packet
		TArray<int64> Q380Sample; Q380Sample.SetNumZeroed(Q380N);
		for (int32 I = 0; I < Q380N; ++I) Q380Sample[I] = R.ReadLong();
		const int32 Q380Type = R.ReadVarInt(); // RemoteDebugSampleType ordinal; the enum has only TICK_TIME (m264 RemoteDebugSampleType.java) -> 0
		if (Q380Type == 0) // remoteSupportingLoggers = Map.of(TICK_TIME, tickTimeLogger) (DebugScreenOverlay.java:65)
		{
			// logRemoteSample (:463-468) -> logFullSample (AbstractSampleLogger.java:17-21): arraycopy(sample, 0, this.sample, 0, sample.length) then useSample.
			//
			TArray<int64> Q380Full; Q380Full.SetNumZeroed(4);
			for (int32 I = 0; I < FMath::Min(Q380N, 4); ++I) Q380Full[I] = Q380Sample[I];
			GMCChartTickTime.LogSample(Q380Full.GetData());
		}
		// logger == null (:464-467): nothing, no else branch in Java.
	}
	break;
	case 0x7F: // ClientboundTagQueryPacket (GameProtocols.java:268, id = 268 - 141 = 0x7F): the F3+I server tag query answer
	{
		// Codec (m264 ClientboundTagQueryPacket.java:22-25): readVarInt transactionId + readNbt @Nullable tag.
		const int32 Q380TxId = R.ReadVarInt();
		FNbtTag Q380Tag;
		FMCNbt_ReadOptional(R, Q380Tag); // type byte 0 => null tag (MCBuffer.cpp:126-137)
		// CL.java:1619-1624 handleTagQueryPacket: !handleResponse -> LOGGER.debug("Got unhandled response to tag query {}").
		// DebugQueryHandler.handleResponse (DebugQueryHandler.java:20-28): id match && callback != null -> accept(tag), callback = null, true; else false.
		if (Q380TxId == DebugQueryTransactionId && DebugQueryCallback)
		{
			TFunction<void(const FNbtTag*)> Q380Cb = MoveTemp(DebugQueryCallback);
			DebugQueryCallback = nullptr; // :23
			Q380Cb(Q380Tag.Type == ENbtType::End ? nullptr : &Q380Tag); // :22 callback.accept(tag) — the null tag stays null for copyCreate*Command
		}
		else UE_LOG(LogMCUnreal, Verbose, TEXT("Got unhandled response to tag query %d"), Q380TxId);
	}
	break;
	case MC264::PLAY_CB_LOGIN:
		MCPostEffects::SetActive({}); // a new LocalPlayer starts without effects
		DropLevel(); GMCDebugValues.Clear(); // handleLogin (:473-476) builds a NEW ClientLevel: a second login on this connection or another server drops the old level's chunks, entities and looping sounds (MCSoundManager::StopAll)
		Self = FMCEntityRecord(); MCParticles::Clear(); MCAmbientParticles::Clear();
		// handleLogin (:477-483): the fresh player (P's Self record is new on every login, like Java's
		// player == null branch) gets setYRot(-180.0F); :488 resetPos (LocalPlayer.java:744-756): Pose
		// STANDING, Delta ZERO, XRot 0 (the up-scan is moot — the server's first position packet places
		// the player). Health max / deathTime 0 are GMCHud.Reset(false) and the fresh Self record.
		// bLookFromServer lets TickMcPhysics adopt the reset look into McYaw instead of the old session's.
		GMCPlayer.Pose = EMCPose::Standing; GMCPlayer.YRot = -180.0f; GMCPlayer.XRot = 0.0f;
		GMCPlayer.Delta = FVector::ZeroVector; GMCPlayer.bLookFromServer = true;
		OnJoinGame(R);
		GMCGameScreens.OpenLevelLoad(MCLoadingOther); MCEnter_Loading(0, false, FString(), JoinGameSpawnDimension); // handleLogin: startWaitingForNewLevel(player, level, Reason.OTHER) (ClientPacketListener.java:494, 1544-1556)
		break;
	case 0x79: // ClientboundStartConfigurationPacket (GameProtocols.java:262, id = 262 - 141 = 0x79): empty body — the server reconfigures mid-play
	{
		// ClientPacketListener.handleConfigurationStart (CL.java:872-905), in Java's order:
		// :874 minecraft.gui.chatListener().flushQueue() — everything waiting in the delayed chat queue shows now (ChatListener.java:73-77).
		MCHudChat_Flush();
		// :875 sendChatAcknowledgement (CL.java:2471-2475): offset = lastSeenMessages.getAndClearOffset(),
		// ServerboundChatAckPacket(offset) only when offset > 0. P tracks no lastSeen offset (SendChat always
		// writes offset 0), so the offset is always 0 and no packet goes out.
		// :876 chatState = hud.getChat().storeState() — P carries no chat state into configuration; the server's
		// CFG 0x06 reset chat clears GMCChatStore instead (HandleConfigCb CFG_CB_RESET_CHAT).
		// The new listener (CfgPLI ctor :58-65) also starts seenCodeOfConduct = false (:56) and carries
		// enabledFeatures over from the cookie (:63, so EnabledFeatures stays), so the once-per-listener
		// code-of-conduct guard resets here.
		bSeenCodeOfConduct = false;
		//
		// Minecraft.clearClientLevel (Minecraft.java:2307-2331) nulls level and player — the world is thrown away
		// the way the login case above does; the next Login packet rebuilds it.
		DropLevel(); GMCDebugValues.Clear(); Self = FMCEntityRecord(); GMCHud.Reset(true); // the screens of the old level close too
		// The screen text: RECONFIGURE_SCREEN_MESSAGE = Component.translatable("connect.reconfiguring") (CL.java:354;
		// ServerReconfigScreen.java:20-23 keeps it as the title). P's menu-background title page is the
		// DisconnectedScreen surface (bDisconnected), same as a lost connection but with the reconfiguring text.
		GMCGameScreens.Disconnect.Title = MCPlainText(MCLang(TEXT("connect.reconfiguring")));
		GMCGameScreens.Disconnect.Reason.Reset(); GMCGameScreens.Disconnect.ReconfigSince = FPlatformTime::Seconds() * 1000.0;
		GMCGameScreens.bDisconnected = true; GMCHud.bKeepChat = true; // chatState goes with the cookie and comes back at the next login (:876)
		GMCGameScreens.Disconnect.bBackToServerList = !(GMCServerPacks.ServerKey == MCOwnWorldKey()); // Q458 item (3): CCPLI.java:378-380 serverData != null -> server list
		// :878-902 setupInboundProtocol(ConfigurationProtocols.CLIENTBOUND, ...): inbound flips to configuration first.
		State = EMCNetState::Configuration;
		// :903 send(ServerboundConfigurationAcknowledgedPacket.INSTANCE): empty body, sent on the still-play
		// outbound protocol (GameProtocols.java:85 SERVERBOUND_CONFIGURATION_ACKNOWLEDGED, counted from :63 = 0x10).
		// :904 setupOutboundProtocol(ConfigurationProtocols.SERVERBOUND) then applies: IsInPlay() is false now,
		// so later sends route through the configuration ids.
		FMCWriter W;
		W.WriteVarInt(0x10);
		SendFramed(MoveTemp(W.Data));
		UE_LOG(LogMCNoise, Log, TEXT("RXCB 0x79 START_CONFIGURATION: reconfiguring — chat flushed, world dropped, ack 0x10 sent"));
	}
	break;
	case 0x04: // ClientboundAwardStatsPacket (GameProtocols.java:145, id = 145 - 141 = 4): [VarInt count + (VarInt stat type id + VarInt value id)*] (ClientboundAwardStatsPacket.java:12-18)
	{
		GMCGameScreens.Stats.Stats.Read(R);
		// handleAwardStats (ClientPacketListener.java:1626-1638): onStatsUpdated only while the StatsScreen is the open screen.
		if (GMCGameScreens.Kind == FMCGameScreens::EKind::Stats) GMCGameScreens.Stats.StatsUpdated();
		break;
	}
	case 0x0B: // ClientboundChangeDifficultyPacket (GameProtocols.java:152, id = 152 - 141 = 11): VarInt difficulty + bool locked
	{
		// CPL.handleChangeDifficulty (ClientPacketListener.java:1737-1743): difficulty / isDifficultyLocked — the WorldOptions screen reads them (WOS:662-663,732-734)
		GMCGameScreens.WorldDifficulty = R.ReadVarInt();
		GMCGameScreens.WorldDifficultyLocked = R.ReadBool();
	}
	break;
	case GMCServerPackIds::PLAY_CB_RESOURCE_PACK_PUSH: // Q252: ClientboundResourcePackPushPacket (GameProtocols.java:224, id = 224 - 141 = 83 = 0x53): CCPLI.handleResourcePackPush (ClientCommonPacketListenerImpl.java:180-196)
		HandleResourcePackPush(R);
		break;
	case GMCServerPackIds::PLAY_CB_RESOURCE_PACK_POP: // Q252: ClientboundResourcePackPopPacket (GameProtocols.java:223, id = 223 - 141 = 82 = 0x52): CCPLI.handleResourcePackPop (:198-201)
		HandleResourcePackPop(R);
		break;
	case GMC_GAME_RULE_VALUES_PACKET: // ClientboundGameRuleValuesPacket (GameProtocols.java:182, id 41 = 0x29): VarInt count + [ResourceKey id + value]* (ClientboundGameRuleValuesPacket.java:14-18)
	{
		// CPL.handleGameRuleValues (ClientPacketListener.java:1962-1967) -> InWorldGameRulesScreen.onGameRuleValuesUpdated (IWGS:88-107);
		// the screen filters it to Kind == GameRules (MCGameScreens.cpp GameRulesValues). HandlePlayCb runs on the game thread like its neighbours.
		TMap<FString, FString> Values;
		if (MCGameRules_Read(R, Values)) GMCGameScreens.GameRulesValues(Values);
	}
	break;
	case 0x8F: // ClientboundClearDialogPacket (GameProtocols.java:284, id = 284 - 141 = 143 = 0x8F): empty body (MCDialog.h:134-135)
		// handleClearDialog -> CCPLI.clearDialog (ClientCommonPacketListenerImpl.java:301-311)
		FMCDialog::ReadClear(R);
		GMCGameScreens.ClearDialog();
		break;
	case 0x90: // ClientboundShowDialogPacket (GameProtocols.java:285, id = 285 - 141 = 144 = 0x90): play phase, bConfig = false (MCDialog.h:133)
	{
		// handleShowDialog -> CCPLI.showDialog (ClientCommonPacketListenerImpl.java:258-261, :269-296)
		FMCMCServerDialog Dlg;
		FMCDialog::ReadShow(R, &Registries, MCHud_Text, Dlg, false);
		GMCGameScreens.ShowDialog(MoveTemp(Dlg));
	}
	break;
	case MC264::PLAY_CB_KEEP_ALIVE:
	{
		const int64 KeepAliveId = R.ReadLong();
		FMCWriter W;
		W.WriteVarInt(MC264::PLAY_SB_KEEP_ALIVE);
		W.WriteLong(KeepAliveId);
		SendFramed(MoveTemp(W.Data));
		// TX-debug: challenge must be server epoch millis (~0x01A2xxxxxxxx for Dec 2026) if this is a
		// real ServerboundKeepAlive challenge (ServerCommonPacketListenerImpl.java:141-152 sends
		// ClientboundKeepAlivePacket(System.currentTimeMillis())).
		const int64 NowMs = FDateTime::Now().ToUnixTimestamp() * 1000;
		UE_LOG(LogMCUnreal, Log, TEXT("KA challenge=%lld now=%lld delta=%lldms -> SB 0x1C echoed"),
			KeepAliveId, NowMs, NowMs - KeepAliveId);
		break;
	}
	case MC264::PLAY_CB_DISCONNECT:
	{
		// ClientboundDisconnectPacket: Component (26.4 recursive NBT codec) — extract printable reason
		const TArray<uint8> Raw = R.ReadBytes(R.Remaining());
		const FString Reason = FMC_ExtractPrintable(Raw.GetData(), Raw.Num());
		Disconnect(FString::Printf(TEXT("disconnect: %s"), *Reason));
		FMCReader RR(Raw.GetData(), Raw.Num()); FNbtTag T; if (FMCNbt_ReadTag(RR, T, true)) GMCGameScreens.Disconnect.Reason = MCHud_Text(T); // DisconnectionDetails.reason
		break;
	}
	case MC264::PLAY_CB_CHUNK_BATCH_START:
		ChunkBatchStartNanos = FPlatformTime::Seconds() * 1e9; // ChunkBatchSizeCalculator.onBatchStart (:12-14): chunkBatchStartTime = Util.getNanos()
		break;
	case MC264::PLAY_CB_CHUNK_BATCH_FINISHED:
	{
		// ClientboundChunkBatchFinishedPacket.java:13-15: VAR_INT batchSize.
		const int32 BatchSize = R.ReadVarInt();
		if (BatchSize > 0) // ChunkBatchSizeCalculator.onBatchFinished (:16-24)
		{
			const double BatchDuration = FPlatformTime::Seconds() * 1e9 - ChunkBatchStartNanos;                                          // :18 Util.getNanos() - chunkBatchStartTime
			const double Clamped = FMath::Clamp(BatchDuration / BatchSize, ChunkBatchAggregatedNanos / 3.0, ChunkBatchAggregatedNanos * 3.0); // :19-20 nanosPerChunk, Math.clamp CLAMP_COEFFICIENT 3
			ChunkBatchAggregatedNanos = (ChunkBatchAggregatedNanos * ChunkBatchOldWeight + Clamped) / (ChunkBatchOldWeight + 1);        // :21 weighted average
			ChunkBatchOldWeight = FMath::Min(49, ChunkBatchOldWeight + 1);                                                             // :22 Math.min(MAX_OLD_SAMPLES_WEIGHT = 49, weight + 1)
		}
		SendChunkBatchReceived(ChunkBatchDesired()); // CPL:2313-2315 handleChunkBatchFinished: onBatchFinished then ServerboundChunkBatchReceivedPacket(getDesiredChunksPerTick)
		UE_LOG(LogMCUnreal, Log, TEXT("CB chunk batch FINISHED (%d chunks) — acked CHUNK_BATCH_RECEIVED(%.1f)"), BatchSize, ChunkBatchDesired());
	}
	break;
	case MC264::PLAY_CB_FORGET_LEVEL_CHUNK:
	{
		// ClientboundForgetLevelChunkPacket: ChunkPos.unpack (ChunkPos.java:49-51, 73-75): x = low half, z = high half of the long
		const int64 Packed = R.ReadLong();
		const int32 FX = (int32)Packed, FZ = (int32)(Packed >> 32);
		const int64 Key = ((int64)FX << 32) | (uint32)FZ;
		OnChunkForgotten.ExecuteIfBound(FX, FZ); GMCDebugValues.DropChunk(FX, FZ); // debugSubscriber.dropChunk (ClientPacketListener.java:845)
		MCSpecial::ForgetChunk(FX, FZ); MCBlockFx::ForgetChunk(FX, FZ);
		UE_LOG(LogMCNoise, Log, TEXT("Forget chunk (%d,%d)"), FX, FZ);
	}
	break;
	case MC264::PLAY_CB_ADD_TRANSIENT_BLOCK:
	{
		// ClientboundAddTransientBlockPacket.java:23-26: BlockPos packed long + Block.BLOCK_STATE_REGISTRY_STREAM_CODEC (registry VarInt id).
		// CL.java:1105-1110: queueTransientBlock(pos, state, TransientBlock.DEFAULT_TIME_TO_LIVE = 1.0s, now).
		const int64 Packed = R.ReadLong();
		int32 TX, TY, TZ;
		FMCReader::UnpackBlockPos(Packed, TX, TY, TZ);
		MCBlockFx::AddTransient(TX, TY, TZ, (uint32)R.ReadVarInt());
	}
	break;
	case MC264::PLAY_CB_BLOCK_UPDATE:
	{
		// ClientboundBlockUpdatePacket: BlockPos (packed long) + block-state id (varint)
		const int64 Packed = R.ReadLong();
		int32 BX, BY, BZ;
		FMCReader::UnpackBlockPos(Packed, BX, BY, BZ);
		const uint32 NewState = (uint32)R.ReadVarInt();
		// Session-9 instrumentation: every server block update, with position + new state.
		UE_LOG(LogMCNoise, Log, TEXT("BLOCK_UPDATE pos=(%d,%d,%d) state=%u"), BX, BY, BZ, NewState);
		if (!UpdateKnownServerState(FIntVector(BX, BY, BZ), NewState)) ApplyServerBlock(BX, BY, BZ, NewState); // ClientLevel.setServerVerifiedBlockState (:212-216)
	}
	break;
	case MC264::PLAY_CB_BLOCK_ENTITY_DATA:
	{
		int32 X, Y, Z; FMCReader::UnpackBlockPos(R.ReadLong(), X, Y, Z); R.ReadVarInt(); // block entity type
		FNbtTag Tag; FMCNbt_ReadTag(R, Tag, true); MCSpecial::SetData(X, Y, Z, MoveTemp(Tag));
	}
	break;
	case MC264::PLAY_CB_BLOCK_EVENT:
	{
		int32 X, Y, Z; FMCReader::UnpackBlockPos(R.ReadLong(), X, Y, Z); const int32 B0 = R.ReadUByte(), B1 = R.ReadUByte(); R.ReadVarInt(); // block id
		MCAmbientParticles::BlockEvent(X, Y, Z);
		if (!MCBlockFx::BlockEvent(*this, X, Y, Z, B0, B1)) MCSpecial::BlockEvent(X, Y, Z, B0, B1);
	}
	break;
	case MC264::PLAY_CB_SECTION_BLOCKS_UPDATE:
	{
		// VIS4 JOB A — ClientboundSectionBlocksUpdatePacket (m264 ClientboundSectionBlocksUpdatePacket.java).
		// Wire format: SectionPos.STREAM_CODEC = ByteBufCodecs.LONG (ByteBufCodecs.java:125-133,
		// readLong/writeLong — FIXED 8-byte big-endian, NOT varlong), then VarInt count, then
		// count x VarLong packedChange (ClientboundSectionBlocksUpdatePacket.java write()/handle()):
		//   state = (int)(packedChange >>> 12)   (block-state registry id)
		//   pos   = (short)(packedChange & 4095) -> rel x = p>>>8&15, rel z = p>>>4&15, rel y = p&15
		//         (SectionPos.sectionRelativePos = x<<8 | z<<4 | y, SectionPos.java)
		// SectionPos unpack (SectionPos.java X_OFFSET=42/Y_OFFSET=0/Z_OFFSET=20, arithmetic shifts):
		//   x = (int)(s >> 42), y = (int)(s << 44) >> 44, z = (int)(s << 22) >> 42; block = section*16.
		// This packet is what the server sends for MULTI-block changes (fill, recursive setblock,
		// fluid spread) instead of per-block 0x09. It was declared in MCProtocol.h but had NO case
		// here: 5 arrived in agentVIS4.log (RXCB 0x57 at 22:53:20 x2, 22:53:37, 22:54:10, 22:54:12)
		// and every one was dropped — the VIS3 12-block row at y73 z270 never rendered because of
		// this, not stale chunks.
		// Per block: same as PLAY_CB_BLOCK_UPDATE — write the Conn copy (raycast/outline reads) and
		// fire OnBlockUpdated (bound to UMCWorldManager::SetBlockState, MCUnrealPlayerController.cpp:505,
		// which writes the WorldManager copy + enqueues the remesh). EnqueueRemesh dedupes by chunk
		// key internally, so a 5x5x5 fill collapses to one remesh job per touched chunk per packet.
		const int64 SPos = R.ReadLong();
		const int32 SX = (int32)(SPos >> 42);
		const int32 SY = (int32)((SPos << 44) >> 44);	// C4293 fix: shifts must stay in int64 (cast bound tighter than >>)
		const int32 SZ = (int32)((SPos << 22) >> 42);
		const int32 MinX = SX * 16, MinY = SY * 16, MinZ = SZ * 16;
		const int32 Count = R.ReadVarInt();
		uint32 FirstState = 0;
		for (int32 i = 0; i < Count; ++i)
		{
			const int64 V = R.ReadVarLong();
			const uint32 NewState = (uint32)(V >> 12);
			const int32 P = (int32)(V & 4095);
			const int32 WX = MinX + ((P >> 8) & 15);
			const int32 WY = MinY + (P & 15);
			const int32 WZ = MinZ + ((P >> 4) & 15);
			if (i == 0) { FirstState = NewState; }
			if (!UpdateKnownServerState(FIntVector(WX, WY, WZ), NewState)) ApplyServerBlock(WX, WY, WZ, NewState); // ClientPacketListener.handleChunkBlocksUpdate -> setServerVerifiedBlockState
		}
		UE_LOG(LogMCNoise, Log, TEXT("SECTION_BLOCKS_UPDATE section=(%d,%d,%d) count=%d firstState=%u"),
			SX, SY, SZ, Count, FirstState);
	}
	break;
	case MC264::PLAY_CB_LEVEL_EVENT:
	{
		// ClientboundLevelEventPacket (m264 :26-33): type Int, pos packed long, data Int, globalEvent bool.
		// Sound-relevant types (c264 LevelEventHandler.java): 2001 block break (:266-277, data = GLOBAL block
		// state id), 2020 mining hit (:390-394, pos-relative state), 1001/1002 etc. are visual-only (deferred).
		const int32 Type = R.ReadInt();
		const int64 Packed = R.ReadLong();
		int32 BX, BY, BZ;
		FMCReader::UnpackBlockPos(Packed, BX, BY, BZ);
		const int32 Data = R.ReadInt();
		const bool bGlobal = R.ReadBool();
		// For 2020 the client uses the state AT the pos (ClientLevel.java:1143-1160); Conn copy is pre-update
		// but level events lag the matching block state by design (break event arrives with the update).
		const uint32 StateAtPos = (uint32)GetBlockStateAt(BX, BY, BZ);
		UE_LOG(LogMCUnreal, Log, TEXT("LEVEL_EVENT type=%d pos=(%d,%d,%d) data=%d global=%d"), Type, BX, BY, BZ, Data, bGlobal ? 1 : 0);
		MCSoundManager::OnLevelEvent(Type, Data, BX, BY, BZ, bGlobal, StateAtPos);
	}
	break;
	case MC264::PLAY_CB_SOUND: // sound holder, source, x y z * 8, volume, pitch, seed
	{
		const FString EventId = MC_ReadSoundHolder(R, Registries); const int32 Source = R.ReadVarInt();
		const int32 IX = R.ReadInt(), IY = R.ReadInt(), IZ = R.ReadInt(); const float Vol = R.ReadFloat(), Pitch = R.ReadFloat(); const int64 Seed = R.ReadLong();
		MCSoundManager::OnServerSound(EventId, Source, IX / 8.0, IY / 8.0, IZ / 8.0, Vol, Pitch, Seed);
	}
	break;
	case MC264::PLAY_CB_SOUND_ENTITY:
	{
		const FString EventId = MC_ReadSoundHolder(R, Registries); const int32 Source = R.ReadVarInt(), Eid = R.ReadVarInt(); const float Vol = R.ReadFloat(), Pitch = R.ReadFloat(); const int64 Seed = R.ReadLong();
		MCSoundManager::PlayOnEntity(Eid, EventId, (EMCSoundSource)FMath::Clamp(Source, 0, (int32)EMCSoundSource::Num - 1), Vol, Pitch, Seed);
	}
	break;
	case MC264::PLAY_CB_STOP_SOUND: // flags: 1 source, 2 name
	{
		const uint8 F = R.ReadUByte(); const int32 Source = (F & 1) ? R.ReadVarInt() : -1; const FString EventId = (F & 2) ? R.ReadUtf() : FString();
		FMCSoundEngine::Get().StopBy(EventId, Source);
	}
	break;
	case MC264::PLAY_CB_EXPLODE: // centre, radius, block count, optional particle (explosion, explosion_emitter, gust: no data), optional sound, block particles
	{
		const double EX = R.ReadDouble(), EY = R.ReadDouble(), EZ = R.ReadDouble(); const FVector At(EX, EY, EZ); const float Radius = R.ReadFloat(); const int32 Blocks = R.ReadInt();
		mcp::ParticleOptions Big; const bool bBig = R.ReadBool(); if (bBig && !MCParticles::Read(R, Big, *this)) break;
		if (R.ReadBool())
		{
			const FString EventId = MC_ReadSoundHolder(R, Registries); const float A = MCSoundManager::Rand(), B = MCSoundManager::Rand();
			MCSoundManager::Play(EventId, EMCSoundSource::Blocks, At, 4.0f, (1.0f + (A - B) * 0.2f) * 0.7f);
		}
		if (bBig) MCParticles::Add(Big, At, FVector(1, 0, 0));
		TArray<FMCExplosionParticle> Parts; bool bOk = true;
		for (int32 N = R.ReadVarInt(); N > 0 && bOk; --N) { FMCExplosionParticle& P = Parts.AddDefaulted_GetRef(); bOk = MCParticles::Read(R, P.Particle, *this); if (bOk) { P.Scaling = R.ReadFloat(); P.Speed = R.ReadFloat(); P.Weight = R.ReadVarInt(); } }
		if (bOk) MCParticles::Explosion(At, Radius, Blocks, Parts);
	}
	break;
	case MC264::PLAY_CB_LEVEL_PARTICLES: MCParticles::Packet(R, *this); break;
	case MC264::PLAY_CB_ANIMATE: // 0 wake up, 1 critical hit, 2 magic critical hit
	{
		const int32 Eid = R.ReadVarInt(), Act = R.ReadUByte(); static const mcp::ParticleOptions Crit(TEXT("crit")), Magic(TEXT("enchanted_hit"));
		// CL.java:1031-1033: act 0 on a player = Player.stopSleepInBed(false, false) (ClientboundAnimatePacket.java:13 WAKE_UP);
		// Gui.tick (MCHud.cpp:611-616) closes the in-bed screen once bSleeping clears.
		if (Act == 0 && Eid == JoinGamePlayerId) GMCHud.bSleeping = false;
		if (Act == 1 || Act == 2) MCParticles::Emitter(Eid, Act == 1 ? Crit : Magic);
	}
	break;
	case MC264::PLAY_CB_LEVEL_CHUNK_WITH_LIGHT:
	{
		FMCChunk Chunk = FMC_ParseChunk264(R);
		// ChunkTrackingView.isWithinDistance: what lies outside the normal distance comes from our own server only
		if (MCFarSender() && !MCTrackedChunk(Chunk.ChunkX - ChunkCacheCenterX, Chunk.ChunkZ - ChunkCacheCenterZ, JoinGameChunkRadius)) { if (MCFarDistance()) OnFarChunk.ExecuteIfBound(MoveTemp(Chunk)); break; } // one that was still on its way when the distance was made smaller belongs to nobody: taken as a normal chunk it was never forgotten again
		OnChunkReceived.ExecuteIfBound(MoveTemp(Chunk));
	}
	break;
	case MC264::PLAY_CB_CHUNKS_BIOMES:
	{
		// ClientboundChunksBiomesPacket.java:16-18: VarInt count, then per entry ChunkPos packed long +
		// byteArray (VarInt length + raw bytes) of concatenated per-section biome paletted containers (:36-43, :70-78).
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			const int64 PackedPos = R.ReadLong(); const int32 CX = (int32)PackedPos, CZ = (int32)(PackedPos >> 32); // ChunkPos.unpack: x = (int)key, z = (int)(key >> 32) (ChunkPos.java:49-51)
			const TArray<uint8> Buf = R.ReadBytes(R.ReadVarInt());
			const int64 Key = ((int64)CX << 32) | (uint32)CZ;
			FMCChunk* EC = Chunks.Find(Key);
			if (!EC) { UE_LOG(LogMCUnreal, Warning, TEXT("CHUNKS_BIOMES (%d,%d): chunk not present — ignored like ClientChunkCache.java:86-88"), CX, CZ); continue; }
			FMCReader BR(Buf.GetData(), Buf.Num());
			int32 Sec = 0;
			while (BR.Remaining() > 0 && EC->Biomes.IsValidIndex(Sec))
			{
				EC->Biomes[Sec] = FMC_ParsePC264(BR, true); // LevelChunk.replaceBiomes (:528-532): one container per section, in order
				++Sec;
			}
			// CL.java:813-825: onChunkLoaded + setSectionDirty for the 3x3 chunk neighbourhood, all Y sections;
			// WM->AddChunk copies the patched chunk, bumps ChunkVersions and remeshes it plus its 4 neighbours.
			OnChunkReceived.ExecuteIfBound(FMCChunk(*EC));
		}
	}
	break;
	case MC264::PLAY_CB_LIGHT_UPDATE:
	{
		// ClientboundLightUpdatePacket (m264 ClientboundLightUpdatePacket.java:14-22):
		// VAR_INT chunkX + VAR_INT chunkZ + ClientboundLightUpdatePacketData
		// (ClientboundLightUpdatePacketData.java:23-34):
		//   [BitSet skyYMask][BitSet blockYMask][BitSet emptySkyYMask][BitSet emptyBlockYMask]
		//   [VarInt count + per: VarInt byteLen + bytes(2048)] skyUpdates
		//   [VarInt count + per: VarInt byteLen + bytes(2048)] blockUpdates
		// BitSet = VarInt byteLen + BitSet.toByteArray() LITTLE-endian bytes (ByteBufCodecs.java:
		// 179-187, same fix as FMC_ParseChunk264 BitSetGet above). Updates are ordered by set mask
		// bits (prepareSectionData :44-52); mask/empty bit i = light section index in the PADDED
		// space (min = MinSectionY-1, count = sections+2, LevelLightEngine.java:157-163).
		// WORLD GW5: 28x "RXCB 0x32" (01:57:38+) arrived and were silently dropped by
		// default:break before this case existed — setblock/torch block light never reached the
		// mesher (remesh ran off the 0x09 block update, meanVC stayed ~(1,1,1)).
		const int32 LX = R.ReadVarInt();
		const int32 LZ = R.ReadVarInt();
		auto ReadBS = [&R]()
		{
			const int32 L = R.ReadVarInt();
			return R.ReadBytes(L);
		};
		auto BSGet = [](const TArray<uint8>& B, int32 Bit)
		{
			// little-endian BitSet.toByteArray(): bit n = bytes[n>>3] & (1<<(n&7))
			const int32 ByteIdx = Bit >> 3;
			return ByteIdx < B.Num() && (B[ByteIdx] & (1 << (Bit & 7))) != 0;
		};
		const TArray<uint8> SkyMask = ReadBS();
		const TArray<uint8> BlockMask = ReadBS();
		const TArray<uint8> EmptySkyMask = ReadBS();
		const TArray<uint8> EmptyBlockMask = ReadBS();
		// Light section count = chunk sections + 2 (padding). Conn copy has the section count;
		// fall back to the overworld 24+2 if the chunk isn't stored here.
		int32 MaxSections = 26;
		if (const FMCChunk* EC = Chunks.Find(((int64)LX << 32) | (uint32)LZ))
			MaxSections = EC->Sections.Num() + 2;
		auto ReadLayers = [&R, BSGet, MaxSections](const TArray<uint8>& Mask, const TArray<uint8>& EmptyMaskIn)
		{
			TArray<FMCSectionLight> Out;
			Out.SetNum(MaxSections);
			const int32 Count = R.ReadVarInt();
			int32 NextMaskBit = 0;
			for (int32 i = 0; i < Count; ++i)
			{
				while (NextMaskBit < MaxSections && !BSGet(Mask, NextMaskBit)) ++NextMaskBit;
				const int32 Len = R.ReadVarInt();
				TArray<uint8> Bytes = R.ReadBytes(Len);
				if (Len != 2048)
					UE_LOG(LogMCUnreal, Warning, TEXT("LIGHTUPD chunk-layer desync: len=%d (want 2048)"), Len);
				if (NextMaskBit < MaxSections)
				{
					Out[NextMaskBit].Data = MoveTemp(Bytes);
					Out[NextMaskBit].bHasData = Len >= 2048 || !Bytes.IsEmpty();
					Out[NextMaskBit].bPresent = true;
				}
				++NextMaskBit;
			}
			for (int32 i = 0; i < MaxSections; ++i)
				if (BSGet(EmptyMaskIn, i)) { Out[i].bHasData = false; Out[i].bPresent = true; }
			return Out;
		};
		const TArray<FMCSectionLight> Sky = ReadLayers(SkyMask, EmptySkyMask);
		const TArray<FMCSectionLight> Block = ReadLayers(BlockMask, EmptyBlockMask);
		UE_LOG(LogMCNoise, Log, TEXT("LIGHTUPD chunk(%d,%d): skyLayers=%d blockLayers=%d skyMaskBytes=%d blockMaskBytes=%d remain=%d"),
			LX, LZ, Sky.Num(), Block.Num(), SkyMask.Num(), BlockMask.Num(), R.Remaining());
		OnLightUpdated.ExecuteIfBound(LX, LZ, Sky, Block);
	}
	break;
	case MC264::PLAY_CB_PLAYER_POSITION:
	{
		// ClientboundPlayerPositionPacket: [id varint][PositionMoveRotation][relatives INT bitmask]
		// PositionMoveRotation = pos(Vec3 3x double) + deltaMovement(Vec3 3x double) + yRot(float) + xRot(float)
		const int32 TelId = R.ReadVarInt();
		const double Px = R.ReadDouble(), Py = R.ReadDouble(), Pz = R.ReadDouble();
		const double Dx = R.ReadDouble(), Dy = R.ReadDouble(), Dz = R.ReadDouble();
		const float YRot = R.ReadFloat(), XRot = R.ReadFloat();
		const int32 Relatives = R.ReadInt(); // Relative.SET_STREAM_CODEC = ByteBufCodecs.INT: read as a varint it was always 0, and "up by 3/16 of a block" (an eye in the frame under the feet, Block.pushEntitiesUp) became "to 0, 0.19, 0"

		// ClientPacketListener.handleMovePlayer (:738-750): while riding, the vehicle drives the position, so
		// setValuesFromPositionPacket only runs when !player.isPassenger() (:741-743). The accept packet (:745)
		// always reports the player's CURRENT position and rotation.
		double SX, SY, SZ; float SYaw, SPitch;
		if (!GMCPlayer.bPassenger) SetPlayerFromPacket(FVector(Px, Py, Pz), FVector(Dx, Dy, Dz), YRot, XRot, Relatives);
		SX = GMCPlayer.Pos.X; SY = GMCPlayer.Pos.Y; SZ = GMCPlayer.Pos.Z; SYaw = GMCPlayer.YRot; SPitch = GMCPlayer.XRot;
		bClientPositionValid = true;
		PendingTeleportId = TelId;
		// BlockStatePredictionHandler.onTeleport (BlockStatePredictionHandler.java:67-69): lastTeleportSequence = currentSequenceNr.
		LastTeleportSequence = PredictionSequence;

		// Confirm the teleport with our resolved position; server snaps the player here and streams chunks around it.
		SendAcceptTeleportation(TelId, SX, SY, SZ, SYaw, SPitch);
		OnTeleport.Broadcast(SX, SY, SZ, SYaw, SPitch);
		UE_LOG(LogMCUnreal, Log, TEXT("Teleport #%d -> (%.1f, %.1f, %.1f) yaw=%.1f pitch=%.1f relatives=0x%X — confirmed"),
			TelId, SX, SY, SZ, SYaw, SPitch, Relatives);
	}
	break;
	case MC264::PLAY_CB_GAME_EVENT:
	{
		// ClientboundGameEventPacket: unsigned byte type, float param. Type 3 = CHANGE_GAME_MODE.
		const uint8 Type = R.ReadUByte();
		const float Param = R.ReadFloat();
		// handleGameEvent; vanilla really does set 0 on START_RAINING and 1 on STOP_RAINING, the level changes follow.
		FMCEnvironment& Env = FMCEnvironment::Get();
		if (Type == 1) Env.SetRain(0.0f); else if (Type == 2) Env.SetRain(1.0f); else if (Type == 7) Env.SetRain(Param); else if (Type == 8) Env.SetThunder(Param);
		if (Type == 3) { JoinGameGameType = FMath::RoundToInt(Param); GMCPlayer.bSpectator = JoinGameGameType == 3; bInstabuild = JoinGameGameType == MC264::GT_CREATIVE; } // setLocalMode -> GameType.updatePlayerAbilities (:67-80)
		if (Type == 4) GMCGameScreens.OpenWin(); // ClientPacketListener.java:1457-1461
		MCSoundManager::OnGameEvent(Type, Param);
		if (Type == 0) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("block.minecraft.spawn.not_valid"))), FMCChat::System); // NO_RESPAWN_BLOCK_AVAILABLE: player.sendSystemMessage(translatable) (ClientPacketListener.java:1449-1450)
		// DEMO_EVENT (ClientPacketListener.java:1462-1488): chat tips via hud.getChat().addClientSystemMessage; paramFloat 0 = the demo intro screen.
		if (Type == 5)
		{
			if (Param == 0.0f) GMCGameScreens.OpenDemoIntro();
			else if (Param == 101.0f) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("demo.help.movement"))), FMCChat::System);
			else if (Param == 102.0f) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("demo.help.jump"))), FMCChat::System);
			else if (Param == 103.0f) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("demo.help.inventory"))), FMCChat::System);
			else if (Param == 104.0f) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("demo.day.6"))), FMCChat::System);
		}
		if (Type == 10) MCParticles::Add(TEXT("elder_guardian"), FVector(ClientX, ClientY, ClientZ)); // GUARDIAN_ELDER_EFFECT: addParticle(ELDER_GUARDIAN, player pos) (ClientPacketListener.java:1497-1498); the param==1 curse sound is already played by MCSoundManager::OnGameEvent below
		if (Type == 11) GMCShowDeathScreen = Param == 0.0f; // IMMEDIATE_RESPAWN (ClientPacketListener.handleGameEvent)
		if (Type == 12) GMCDoLimitedCrafting = Param == 1.0f; // LIMITED_CRAFTING: player.setDoLimitedCrafting (ClientPacketListener.java:1504-1505)
		// Q199: LEVEL_CHUNKS_LOAD_START (13): loadingPacketsReceived — WaitingForServer -> WaitingForPlayerChunk (ClientPacketListener.java:1506-1507; LevelLoadTracker.java:56-60,130-135).
		if (Type == 13) GMCGameScreens.LevelLoadPacketsReceived();
	}
	break;
	case MC264::PLAY_CB_SET_TIME:
	{
		// ClientboundSetTimePacket: gameTime long, map { world clock holder VarInt, totalTicks VarLong, partialTick float, rate float }.
		FMCEnvironment& Env = FMCEnvironment::Get();
		Env.SetTimeFromServer(R.ReadLong());
		const int32 Num = R.ReadVarInt();
		const TArray<TPair<FString, FNbtTag>>* ClockReg = Registries.Find(TEXT("minecraft:world_clock"));
		for (int32 i = 0; i < Num && i < 16; ++i)
		{
			const int32 ClockId = R.ReadVarInt(); const int64 Total = R.ReadVarLong(); const float Part = R.ReadFloat(), Rate = R.ReadFloat();
			Env.SetClock(ClockReg && ClockReg->IsValidIndex(ClockId) ? (*ClockReg)[ClockId].Key : ClockId == 0 ? FString(TEXT("minecraft:overworld")) : FString(TEXT("minecraft:the_end")), Total, Part, Rate);
		}
	}
	break;
	case MC264::PLAY_CB_PLAYER_ROTATION:
	{
		// ClientboundPlayerRotationPacket: yRot float, relativeY bool, xRot float, relativeX bool.
		const float Y = R.ReadFloat(); const bool bRelY = R.ReadBool();
		const float X = R.ReadFloat(); const bool bRelX = R.ReadBool();
		GMCPlayer.YRot = (bRelY ? GMCPlayer.YRot : 0.0f) + Y;
		GMCPlayer.XRot = FMath::Clamp((bRelX ? GMCPlayer.XRot : 0.0f) + X, -90.0f, 90.0f);
		GMCPlayer.bLookFromServer = true;
		// ClientPacketListener.handleRotatePlayer (:774-784): echo the resolved rotation straight back,
		// :783
		// horizontalCollision both hardcoded false, unlike the sendPosition rot packet (:321).
		const bool bSavedHC = bClientHorizontalCollision;
		bClientHorizontalCollision = false;
		SendMovePlayerRot(GMCPlayer.YRot, GMCPlayer.XRot, false);
		bClientHorizontalCollision = bSavedHC;
	}
	break;
	case MC264::PLAY_CB_PLAYER_LOOK_AT:
	{
		// ClientboundPlayerLookAtPacket.java:46-59 read order: byte fromAnchor + double x/y/z +
		// bool atEntity + optional (VarInt entity, byte toAnchor); anchors are EntityAnchorArgument
		// ordinals (EntityAnchorArgument.java:70-72: FEET=0 -> p, EYES=1 -> p + (0, getEyeHeight(), 0)).
		// c264 handleLookAt (:1611-1617): player.lookAt(fromAnchor, packet.getPosition(level)).
		const int32 FromAnchor = R.ReadByte();
		const double LookX = R.ReadDouble(); const double LookY = R.ReadDouble(); const double LookZ = R.ReadDouble();
		FVector Target(LookX, LookY, LookZ);
		const bool bAtEntity = R.ReadBool();
		if (bAtEntity)
		{
			const int32 TargetEid = R.ReadVarInt();
			const int32 ToAnchor = R.ReadByte();
			// getPosition (:86-93): unknown entity -> raw wire coords, else the entity's live position
			// (toAnchor.apply uses entity.position()), EYES raising y by its eye height (EntityAnchorArgument.java:72).
			const FMCEntityRecord* TargetEnt = TargetEid == JoinGamePlayerId ? &Self : EntityStore.Find(TargetEid);
			if (TargetEnt)
			{
				const bool bTargetSelf = TargetEid == JoinGamePlayerId;
				Target = (bTargetSelf ? GMCPlayer.Pos : TargetEnt->GetRenderPos())
					+ FVector(0.0, 0.0, ToAnchor == 1 ? (double)(bTargetSelf ? GMCPlayer.EyeHeight() : MCEntity_TypeEyeHeight(TargetEnt->TypeName)) : 0.0);
			}
		}
		// Entity.lookAt (Entity.java:3793-3804)
		// target, sd = sqrt(xd*xd + zd*zd); xRot = wrap(-atan2(yd, sd) * 180/PI), yRot = wrap(atan2(zd, xd) * 180/PI - 90).
		const FVector FromPos = GMCPlayer.Pos + (FromAnchor == 1 ? FVector(0.0, 0.0, (double)GMCPlayer.EyeHeight()) : FVector::ZeroVector);
		const double Xd = Target.X - FromPos.X, Yd = Target.Y - FromPos.Y, Zd = Target.Z - FromPos.Z;
		const double Sd = FMath::Sqrt(Xd * Xd + Zd * Zd);
		// MCEntityStore.cpp MCWrapDegrees convention: fmod 360, <= -180 += 360, > 180 -= 360.
		auto MC264WrapLookDeg = [](double Deg)
		{
			float Wrapped = (float)FMath::Fmod(Deg, 360.0);
			if (Wrapped <= -180.0f) Wrapped += 360.0f;
			return Wrapped > 180.0f ? Wrapped - 360.0f : Wrapped;
		};
		GMCPlayer.XRot = MC264WrapLookDeg(-FMath::Atan2(Yd, Sd) * 180.0 / UE_DOUBLE_PI); // sd >= 0 so this is already within +-90
		GMCPlayer.YRot = MC264WrapLookDeg(FMath::Atan2(Zd, Xd) * 180.0 / UE_DOUBLE_PI - 90.0);
		GMCPlayer.bLookFromServer = true; // GMCPlayer has no yHeadRot/xRotO/yRotO fields — those Entity.lookAt writes (:3802-3803) have no counterpart.
	}
	break;
	case MC264::PLAY_CB_UPDATE_ATTRIBUTES:
	{
		// ClientboundUpdateAttributesPacket: VarInt eid, list { attribute holder, double base, list { id, double amount, VarInt operation } }.
		const int32 Eid = R.ReadVarInt();
		const int32 Num = R.ReadVarInt();
		const bool bSelf = Eid == JoinGamePlayerId;
		for (int32 i = 0; i < Num && i < 128; ++i)
		{
			const int32 Attr = R.ReadVarInt();
			const double Base = R.ReadDouble();
			double Add = 0.0, MulBase = 0.0, MulTotal = 1.0; // AttributeInstance.calculateValue
			const int32 Mods = R.ReadVarInt();
			for (int32 m = 0; m < Mods; ++m)
			{
				const FString ModId = R.ReadUtf();
				const double Amount = R.ReadDouble();
				const int32 Op = R.ReadVarInt();
				if (bSelf && ModId == TEXT("minecraft:sprinting")) continue; // the local player applies its own sprint modifier
				if (Op == 0) Add += Amount; else if (Op == 1) MulBase += Amount; else MulTotal *= 1.0 + Amount;
			}
			const double V = (Base + Add) * (1.0 + MulBase) * MulTotal;
			if (FMCEntityRecord* E = bSelf ? &Self : EntityStore.Find(Eid)) E->Attr.Add(Attr, V);
			if (!bSelf) { if (Attr == 23) GMCHud.MaxHealthOf.Add(Eid, (float)V); continue; }
			switch (Attr) // Attributes.java registration order
			{
			case 1: GMCHud.Armor = FMath::FloorToInt32(V); break;
			case 22: GMCHud.MaxAbsorption = (float)V; break;
			case 23: GMCHud.MaxHealth = (float)V; break;
			case 0: GMCPlayer.AttrAirDragModifier = V; break;
			case 5: GMCPlayer.AttrAttackSpeed = V; break; // attack_speed (Attributes.java:19-20, wire id 5 = registration order), holds item modifiers + haste + fatigue
			case 7: GMCPlayer.AttrBlockBreakSpeed = V; break;
			case 8: GMCPlayer.AttrBlockRange = V; break;
			case 13: GMCPlayer.AttrEntityRange = V; break;
			case 24: GMCPlayer.AttrMiningEfficiency = V; break;
			case 34: GMCPlayer.AttrSubmergedMining = V; break;
			case 14: GMCPlayer.AttrFallDamageMult = V; break;
			case 29: GMCPlayer.AttrSafeFall = V; break;
			case 17: GMCPlayer.AttrFrictionModifier = V; break;
			case 18: GMCPlayer.AttrGravity = V; break;
			case 19: GMCPlayer.AttrJumpStrength = V; break;
			case 25: GMCPlayer.AttrMovementEfficiency = V; break;
			case 26: GMCPlayer.AttrMovementSpeed = V; break;
			case 31: GMCPlayer.AttrSneakingSpeed = V; break;
			case 33: GMCPlayer.AttrStepHeight = V; break;
			case 37: GMCPlayer.AttrWaterEfficiency = V; break;
			default: break;
			}
		}
	}
	break;
	case MC264::PLAY_CB_BLOCK_CHANGED_ACK:
	{
		// ClientboundBlockChangedAckPacket: single VarInt sequence. Server acks every predicted
		// block action (ServerGamePacketListenerImpl.handlePlayerAction :1367-1368 and
		// handleUseItemOn :1395 ackBlockChangesUpTo(sequence)). Drop pending sequences <= ack.
		const int32 Seq = R.ReadVarInt();
		EndPredictionsUpTo(Seq);
		UE_LOG(LogMCUnreal, Log, TEXT("BLOCK_CHANGED_ACK seq=%d (pending=%d)"), Seq, ServerVerifiedStates.Num());
	}
	break;
	case MC264::PLAY_CB_BLOCK_DESTRUCTION:
	{
		// ClientboundBlockDestructionPacket (m264 :23-33): VarInt playerId + packed long BlockPos +
		// unsigned byte progress. -> ClientLevel.destroyBlockProgress (c264 ClientPacketListener.java
		// :1438-1441 -> ClientLevel.java :847-868) via the UMCWorldManager static bridge.
		const int32 PlayerId = R.ReadVarInt();
		const int64 Packed = R.ReadLong();
		int32 BX, BY, BZ;
		FMCReader::UnpackBlockPos(Packed, BX, BY, BZ);
		const int32 Progress = (int32)R.ReadUByte(); // the byte IS the stage 0..9 (ClientLevel.java:848)
		UMCWorldManager::RecordBlockDestruction(PlayerId, BX, BY, BZ, Progress);
	}
	break;
	case MC264::PLAY_CB_PLAYER_ABILITIES:
	{
		// ClientboundPlayerAbilitiesPacket (m264 :25-55): byte bitfield (bit0 invulnerable, bit1 flying,
		// bit2 canFly, bit3=8 instabuild) + float flyingSpeed + float walkingSpeed.
		const uint8 Flags = R.ReadUByte();
		GMCPlayer.AbilityFlySpeed = R.ReadFloat();
		R.ReadFloat(); // walking speed
		bInstabuild = (Flags & 8) != 0;
		GMCPlayer.bFlying = (Flags & 2) != 0;
		GMCPlayer.bMayFly = (Flags & 4) != 0;
		bInvulnerable = (Flags & 1) != 0; // bit0 -> abilities.invulnerable (ClientPacketListener.java:1956 player.getAbilities().invulnerable = packet.isInvulnerable())
		UE_LOG(LogMCUnreal, Log, TEXT("PLAYER_ABILITIES flags=0x%X instabuild=%d invulnerable=%d"), Flags, bInstabuild ? 1 : 0, bInvulnerable ? 1 : 0);
	}
	break;
	// ================= ENTITY PACKETS (TASK-P4) =================
	// All wire layouts cite m264 packet classes; handler semantics cite c264
	// ClientPacketListener.java (handleAddEntity :522, handleMoveEntity :676,
	// handleEntityPositionSync :601, handleTeleportEntity :629, setValuesFromPositionPacket :752).
	case MC264::PLAY_CB_ADD_ENTITY:
	{
		// ClientboundAddEntityPacket (ClientboundAddEntityPacket.java:95-121):
		// VarInt id, UUID(16B), VarInt entityType network id, 3x double pos, LpVec3 movement,
		// byte xRot, byte yRot, byte yHeadRot, VarInt data.
		const int32 Eid = R.ReadVarInt();
		if (Eid == RemovedPlayerVehicleId) RemovedPlayerVehicleId = -1; // ClientPacketListener.java:524-526
		++GMCAddEntityCount; // TASK-COMBAT GW6 starvation probe: RXCB 0x01 arrival counter
		// Self-entity hygiene (TASK-P4 step 5): the client's own entity is driven locally.
		if (Eid == JoinGamePlayerId)
		{
			UE_LOG(LogMCUnreal, Log, TEXT("ADD_ENTITY eid=%d is self (JoinGamePlayerId) — skipped"), Eid);
			return;
		}
		FGuid Uuid = R.ReadUUID();
		const int32 TypeNetId = R.ReadVarInt();
		// Sequential locals: MSVC evaluates constructor args right-to-left, so
		// FVector(R.ReadDouble(), R.ReadDouble(), R.ReadDouble()) reads z,x,y off the wire.
		const double Px = R.ReadDouble();
		const double Py = R.ReadDouble();
		const double Pz = R.ReadDouble();
		const FVector Pos(Px, Py, Pz);
		const FVector Movement = FMCEntityStore::ReadLpVec3(R);
		const int8 XRotByte = R.ReadByte(), YRotByte = R.ReadByte(), YHeadByte = R.ReadByte();
		const int32 ObjectData = R.ReadVarInt(); // entity specific: owner, block state, facing

		FMCEntityRecord& E = *EntityStore.GetOrAdd(Eid);
		E.Uuid = Uuid; E.ObjectData = ObjectData;
		E.TypeNetId = TypeNetId;
		E.TypeName = EntityStore.ResolveRegistryName(TEXT("minecraft:entity_type"), TypeNetId);
		if (E.TypeName.IsEmpty())
		{
			// MC 26.4 server does not sync entity_type (RegistryDataLoader.java:171-206
			// SYNCHRONIZED_REGISTRIES omits it; fixed registries ride the client's bundled
			// minecraft:core pack). Fall back to the generated registration-order table.
			if (const char* TypeName = MCEntityTypes::ResolveEntityTypeName(TypeNetId))
				E.TypeName = FString(TypeName);
		}
		// Entity.recreateFromPacket (Entity.java:4001-4011): syncPacketPositionCodec(x,y,z)
		// (:364-366 base = raw pos) + snapTo(x,y,z,yRot,xRot) + setDeltaMovement(movement).
		E.DeltaBase = Pos;
		E.Pos = Pos;
		E.Yaw = FMCEntityStore::UnpackDegrees(YRotByte);   // Mth.unpackDegrees (Mth.java:176-178)
		E.Pitch = FMCEntityStore::UnpackDegrees(XRotByte);
		E.HeadYaw = FMCEntityStore::UnpackDegrees(YHeadByte);
		E.Delta = Movement;
		E.LerpHeadSteps = 0;
		EntityStore.SnapTo(E, Pos, E.Yaw, E.Pitch);
		OnEntitySpawn.Broadcast(E);
		MCSoundManager::OnEntityAdded(E);
		if (E.TypeName == TEXT("player") || E.TypeName == TEXT("minecraft:player")) GMCHud.Tab.SeeEntity(Uuid);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT SPAWN eid=%d type=%s(net %d) pos=(%.2f, %.2f, %.2f) yaw=%.1f pitch=%.1f"),
				Eid, *E.TypeName, TypeNetId, Pos.X, Pos.Y, Pos.Z, E.Yaw, E.Pitch);
	}
	break;
	case MC264::PLAY_CB_ADD_ENTITY_MOTION:
	{
		// ClientboundAddEntityMotionPacket: VarInt id + LpVec3 impulse.
		// c264 handleAddEntityMotion (:585-591): lerpMotion(deltaMovement.add(impulse)).
		const int32 Eid = R.ReadVarInt();
		const FVector Impulse = FMCEntityStore::ReadLpVec3(R);
		if (Eid == JoinGamePlayerId) { GMCPlayer.Delta += Impulse; break; } // the push of an explosion (ServerExplosion.java:197): wind charges, tnt
		if (FMCEntityRecord* E = EntityStore.Find(Eid))
		{
			E->Delta = E->Delta + Impulse;
			if (EntityStore.bDebugLog)
				UE_LOG(LogMCUnreal, Log, TEXT("ENT ADD_MOTION eid=%d delta=(%.3f, %.3f, %.3f)"), Eid, E->Delta.X, E->Delta.Y, E->Delta.Z);
		}
	}
	break;
	case MC264::PLAY_CB_SET_ENTITY_MOTION:
	{
		// ClientboundSetEntityMotionPacket: VarInt id + LpVec3.
		// c264 handleSetEntityMotion (:577-583): lerpMotion(movement) — replaces delta.
		const int32 Eid = R.ReadVarInt();
		const FVector Movement = FMCEntityStore::ReadLpVec3(R);
		if (Eid == JoinGamePlayerId) { GMCPlayer.Delta = Movement; break; } // knockback
		if (FMCEntityRecord* E = EntityStore.Find(Eid))
		{
			E->Delta = Movement;
			if (EntityStore.bDebugLog)
				UE_LOG(LogMCUnreal, Log, TEXT("ENT SET_MOTION eid=%d delta=(%.3f, %.3f, %.3f)"), Eid, Movement.X, Movement.Y, Movement.Z);
		}
	}
	break;
	case MC264::PLAY_CB_MOVE_ENTITY_POS:
	case MC264::PLAY_CB_MOVE_ENTITY_POS_ROT:
	{
		// ClientboundMoveEntityPacket Pos/PosRot: VarInt id, VarInt properties
		// (onGround = props&1, stepCount = props>>>1), VecDelta delta (+ byte yRot, byte xRot for PosRot).
		// c264 handleMoveEntity (:676-706): decode against positionCodec, setBase(end),
		// moveOrInterpolateTo(path[, yRot, xRot]), setOnGround.
		const int32 Eid = R.ReadVarInt();
		const int32 Props = R.ReadVarInt();
		const bool bOnGround = (Props & 1) != 0;
		const int32 StepCount = Props >> 1;
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E) break;
		E->bOnGround = bOnGround;

		bool bStartImmediately = false;
		TArray<FMCEntityStep> PathSteps;
		FVector EndPos = FVector::ZeroVector;
		FMCEntityStore::ReadVecDelta(R, *E, StepCount, bStartImmediately, PathSteps, EndPos);

		float YRot = E->GetRenderYaw(), XRot = E->GetRenderPitch();
		const bool bHasRotation = (Id == MC264::PLAY_CB_MOVE_ENTITY_POS_ROT);
		if (bHasRotation)
		{
			YRot = FMCEntityStore::UnpackDegrees(R.ReadByte());
			XRot = FMCEntityStore::UnpackDegrees(R.ReadByte());
		}
		EntityStore.StartInterpolating(*E, PathSteps, EndPos, YRot, XRot, bHasRotation,
			StepCount > 0, bStartImmediately);
		OnEntityPosition.ExecuteIfBound(Eid, EndPos, E->HeadYaw);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT MOVE%s eid=%d -> (%.3f, %.3f, %.3f) steps=%d ground=%d"),
				bHasRotation ? TEXT("_POSROT") : TEXT("_POS"), Eid, EndPos.X, EndPos.Y, EndPos.Z, PathSteps.Num(), bOnGround ? 1 : 0);
	}
	break;
	case MC264::PLAY_CB_MOVE_ENTITY_ROT:
	{
		// ClientboundMoveEntityPacket Rot: VarInt id, bool onGround, byte yRot, byte xRot.
		// c264 handleMoveEntity (:694-696): moveOrInterpolateTo(yRot, xRot) — no position,
		// path = PositionPath.of(current position) (AbstractInterpolationHandler :29-31).
		const int32 Eid = R.ReadVarInt();
		const bool bOnGround = R.ReadBool();
		const float YRot = FMCEntityStore::UnpackDegrees(R.ReadByte());
		const float XRot = FMCEntityStore::UnpackDegrees(R.ReadByte());
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E) break;
		E->bOnGround = bOnGround;
		const FVector CurPos = E->IsInterpolating() ? E->TargetEnd : E->Pos; // interpolateTo with no position keeps the current target
		EntityStore.StartInterpolating(*E, TArray<FMCEntityStep>(), CurPos, YRot, XRot, true, false, false);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT MOVE_ROT eid=%d yaw=%.1f pitch=%.1f"), Eid, YRot, XRot);
	}
	break;
	case MC264::PLAY_CB_MOVE_MINECART_ALONG_TRACK:
	{
		// ClientboundMoveMinecartPacket.java:14-21: VarInt entityId + VarInt count + MinecartStep list
		// (NewMinecartBehavior.java:555-569: Vec3 pos 3d + Vec3 movement 3d + ROTATION_BYTE yRot/xRot + FLOAT weight).
		// c264 handleMinecartAlongTrack (:705-712): behavior.lerpSteps.addAll(packet.lerpSteps) — consumed by
		// FMCEntityStore::TickMinecartLerp (NewMinecartBehavior.lerpClientPositionAndRotation :65-88).
		const int32 CartEid = R.ReadVarInt();
		const int32 CartCount = R.ReadVarInt();
		if (!EntityStore.Find(CartEid)) break;
		FMCMinecartLerp& CartLerp = EntityStore.MinecartLerps.FindOrAdd(CartEid);
		for (int32 i = 0; i < CartCount && i < 256; ++i) // cap: a corrupt count must not drain the buffer
		{
			FMCMinecartStep CartStep;
			const double StepPx = R.ReadDouble(); const double StepPy = R.ReadDouble(); const double StepPz = R.ReadDouble();
			const double StepMx = R.ReadDouble(); const double StepMy = R.ReadDouble(); const double StepMz = R.ReadDouble();
			CartStep.Pos = FVector(StepPx, StepPy, StepPz);        // Vec3.STREAM_CODEC (Vec3.java:25-27)
			CartStep.Movement = FVector(StepMx, StepMy, StepMz);
			CartStep.YRot = FMCEntityStore::UnpackDegrees(R.ReadByte()); // ROTATION_BYTE (ByteBufCodecs.java:85, Mth.unpackDegrees)
			CartStep.XRot = FMCEntityStore::UnpackDegrees(R.ReadByte());
			CartStep.Weight = R.ReadFloat();
			CartLerp.LerpSteps.Add(CartStep);
		}
	}
	break;
	case MC264::PLAY_CB_MOVE_VEHICLE:
	{
		// ClientboundMoveVehiclePacket.java:10-16: Vec3 pos (3 doubles) + FLOAT yRot + FLOAT xRot.
		// c264 handleMoveVehicle (:2010-2027)
		// vehicle.isLocalInstanceAuthoritative() (every client vehicle is — MCOwnRide bSimmed path),
		// targetPos.distanceTo(getClientPosition()) > 1.0E-5 -> interpolation.cancel() + absSnapTo;
		// then connection.send(ServerboundMoveVehiclePacket.fromEntity(vehicle)).
		const double VehPx = R.ReadDouble(); const double VehPy = R.ReadDouble(); const double VehPz = R.ReadDouble();
		const FVector VehicleTargetPos(VehPx, VehPy, VehPz);
		const float VehicleYaw = R.ReadFloat(), VehiclePitch = R.ReadFloat();
		FMCEntityRecord* RootVehicle = &Self; // getRootVehicle: walk the vehicle chain up from the own player
		for (int32 VehGuard = 0; RootVehicle->Vehicle != 0 && VehGuard < 16; ++VehGuard)
		{
			FMCEntityRecord* NextVehicle = EntityStore.Find(RootVehicle->Vehicle);
			if (!NextVehicle) break;
			RootVehicle = NextVehicle;
		}
		if (RootVehicle != &Self) // :2013 vehicle != player
		{
			// getClientPosition() = the render (interpolated) position; SnapTo cancels interpolation + absSnapTo (:2015-2022).
			if (FVector::Dist(VehicleTargetPos, RootVehicle->GetRenderPos()) > 1.0E-5)
			{
				EntityStore.SnapTo(*RootVehicle, VehicleTargetPos, VehicleYaw, VehiclePitch); MCOwnRide_Snap(RootVehicle->Eid, VehicleTargetPos, VehicleYaw, VehiclePitch);
			}
			// :2025 ServerboundMoveVehiclePacket.fromEntity (ServerboundMoveVehiclePacket.java:20-22):
			// getClientPositionAndRotation (the interpolated pose) + onGround; body = pos 3 doubles +
			// FLOAT yRot + FLOAT xRot + BOOL onGround, same as MCOwnRide.cpp:152-156.
			const FVector VehSendPos = RootVehicle->GetRenderPos();
			FMCWriter VehicleBody;
			VehicleBody.WriteDouble(VehSendPos.X); VehicleBody.WriteDouble(VehSendPos.Y); VehicleBody.WriteDouble(VehSendPos.Z);
			VehicleBody.WriteFloat(RootVehicle->GetRenderYaw()); VehicleBody.WriteFloat(RootVehicle->GetRenderPitch());
			VehicleBody.WriteBool(RootVehicle->bOnGround);
			SendPlayPacket(0x22, VehicleBody.Data);
		}
	}
	break;
	case MC264::PLAY_CB_ENTITY_POSITION_SYNC:
	{
		// ClientboundEntityPositionSyncPacket: VarInt id, PositionPath, FLOAT yRot, FLOAT xRot,
		// FLOAT yHeadRot, BOOL onGround.
		// c264 handleEntityPositionSync (:601-627)
		// lerpHeadTo(yHeadRot); tooBig = distSq(cur, end) > 4096; isTicking && !tooBig ->
		// moveOrInterpolateTo(path, yRot, xRot), else snapTo(pos, yRot, xRot); setOnGround.
		const int32 Eid = R.ReadVarInt();
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E) break;
		TArray<FMCEntityStep> PathSteps;
		FVector EndPos = FVector::ZeroVector;
		bool bStartImmediately = false, bStepped = false;
		FMCEntityStore::ReadPositionPath(R, PathSteps, EndPos, bStartImmediately, bStepped);
		const float YRot = R.ReadFloat(), XRot = R.ReadFloat(), YHeadRot = R.ReadFloat();
		E->bOnGround = R.ReadBool();
		E->DeltaBase = EndPos; // positionCodec.setBase(pos) (:607)
		EntityStore.LerpHeadTo(*E, YHeadRot);
		const float DistSq = FVector::DistSquared(E->GetRenderPos(), EndPos);
		const bool bTooBig = DistSq > 4096.0f;
		if (!bTooBig)
			EntityStore.StartInterpolating(*E, PathSteps, EndPos, YRot, XRot, true, bStepped, bStartImmediately);
		else
			EntityStore.SnapTo(*E, EndPos, YRot, XRot);
		OnEntityPosition.ExecuteIfBound(Eid, EndPos, E->HeadYaw);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT POS_SYNC eid=%d -> (%.3f, %.3f, %.3f) stepped=%d tooBig=%d headYaw=%.1f"),
				Eid, EndPos.X, EndPos.Y, EndPos.Z, bStepped ? 1 : 0, bTooBig ? 1 : 0, YHeadRot);
	}
	break;
	case MC264::PLAY_CB_SET_CAMERA:
	{
		// ClientboundSetCameraPacket.java:11-27: VarInt cameraId only.
		// c264 handleSetCamera (:1746-1752)
		// minecraft.setCameraEntity(entity). Null entity: vanilla keeps the previous camera — GMCPlayer.CameraEntityId
		// is set only when the id resolves (own player or the store), else 0 = the player.
		const int32 CameraEid = R.ReadVarInt();
		GMCPlayer.CameraEntityId = CameraEid == JoinGamePlayerId || EntityStore.Find(CameraEid) ? CameraEid : 0;
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("SET_CAMERA eid=%d -> camera=%d"), CameraEid, GMCPlayer.CameraEntityId);
	}
	break;
	case MC264::PLAY_CB_TICKING_STATE:
	{
		// ClientboundTickingStatePacket.java:9-25: FLOAT tickRate + BOOL isFrozen.
		// c264 handleTickingState (:652-659)
		GMC264TickRateManager.SetTickRate(R.ReadFloat());
		GMC264TickRateManager.SetFrozen(R.ReadBool());
	}
	break;
	case MC264::PLAY_CB_TICKING_STEP:
	{
		// ClientboundTickingStepPacket.java:9-24: VarInt tickSteps.
		// c264 handleTickingStep (:661-667): tickRateManager.setFrozenTicksToRun(steps).
		GMC264TickRateManager.SetFrozenTicksToRun(R.ReadVarInt());
	}
	break;
	case MC264::PLAY_CB_TELEPORT_ENTITY:
	{
		// ClientboundTeleportEntityPacket (ClientboundTeleportEntityPacket.java):
		// VarInt id, PositionMoveRotation (3x double pos + 3x double delta + FLOAT yRot + FLOAT xRot),
		// INT relatives bitmask, BOOL onGround.
		// c264 handleTeleportEntity (:629-655) + setValuesFromPositionPacket (:752-775):
		// calculateAbsolute (PositionMoveRotation.java:37-59), tooBig = distSq > 4096,
		// interpolate -> moveOrInterpolateTo + setDeltaMovement; else snap + setOldPosAndRot.
		const int32 Eid = R.ReadVarInt();
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E && Eid != RemovedPlayerVehicleId) break;
		// Sequential locals (MSVC right-to-left ctor arg eval would swap x/z).
		const double Cpx = R.ReadDouble();
		const double Cpy = R.ReadDouble();
		const double Cpz = R.ReadDouble();
		const FVector ChangePos(Cpx, Cpy, Cpz);
		const double Cdx = R.ReadDouble();
		const double Cdy = R.ReadDouble();
		const double Cdz = R.ReadDouble();
		const FVector ChangeDelta(Cdx, Cdy, Cdz);
		const float ChangeYaw = R.ReadFloat(), ChangePitch = R.ReadFloat();
		const int32 Relatives = R.ReadInt(); // ByteBufCodecs.INT
		if (!E) // :632-636: the vehicle of the player is gone, its teleport is for the player
		{
			SetPlayerFromPacket(ChangePos, ChangeDelta, ChangeYaw, ChangePitch, Relatives); MoveOwnPlayer(GMCPlayer.Pos);
			break;
		}
		E->bOnGround = R.ReadBool();

		// Relative bits (Relative.java:11-19): X=0 Y=1 Z=2 Y_ROT=3 X_ROT=4 DELTA_X=5 DELTA_Y=6
		// DELTA_Z=7 ROTATE_DELTA=8. Current = rendered values (PositionMoveRotation.of(entity)
		// uses getClientPositionAndRotation = interpolated pose).
		const FVector Cur(E->GetRenderPos());
		const float CurYaw = E->GetRenderYaw(), CurPitch = E->GetRenderPitch();
		FVector NewPos(
			ChangePos.X + ((Relatives & (1 << 0)) ? Cur.X : 0.0),
			ChangePos.Y + ((Relatives & (1 << 1)) ? Cur.Y : 0.0),
			ChangePos.Z + ((Relatives & (1 << 2)) ? Cur.Z : 0.0));
		float NewYaw = ChangeYaw + ((Relatives & (1 << 3)) ? CurYaw : 0.0f);
		float NewPitch = FMath::Clamp(ChangePitch + ((Relatives & (1 << 4)) ? CurPitch : 0.0f), -90.0f, 90.0f);
		FVector NewDelta = ChangeDelta
			+ FVector((Relatives & (1 << 5)) ? E->Delta.X : 0.0,
				(Relatives & (1 << 6)) ? E->Delta.Y : 0.0,
				(Relatives & (1 << 7)) ? E->Delta.Z : 0.0);
		if (Relatives & (1 << 8))
		{
			// ROTATE_DELTA: rotate current delta by (source - absolute) rot diffs
			// (PositionMoveRotation.java:47-52; Vec3.xRot/yRot standard rotations).
			const float DiffYaw = CurYaw - NewYaw;
			const float DiffPitch = CurPitch - NewPitch;
			FVector V = E->Delta;
			{ // xRot(DiffPitch)
				const float F = FMath::Cos(FMath::DegreesToRadians(DiffPitch)), H = FMath::Sin(FMath::DegreesToRadians(DiffPitch));
				V = FVector(V.X, V.Y * F - V.Z * H, V.Y * H + V.Z * F);
			}
			{ // yRot(DiffYaw)
				const float F = FMath::Cos(FMath::DegreesToRadians(DiffYaw)), H = FMath::Sin(FMath::DegreesToRadians(DiffYaw));
				V = FVector(V.X * F + V.Z * H, V.Y, -V.X * H + V.Z * F);
			}
			NewDelta = ChangeDelta + V;
		}

		const float DistSq = FVector::DistSquared(Cur, NewPos);
		const bool bTooBig = DistSq > 4096.0f;
		// interpolate = isTickingEntity || !isLocalInstanceAuthoritative || hasRelative (:637-639).
		// Tracked non-player entities tick and are not locally authoritative -> true.
		const bool bInterpolate = true;
		if (bInterpolate && !bTooBig)
		{
			EntityStore.StartInterpolating(*E, TArray<FMCEntityStep>(), NewPos, NewYaw, NewPitch, true, false, false);
			E->Delta = NewDelta;
		}
		else
		{
			EntityStore.SnapTo(*E, NewPos, NewYaw, NewPitch);
			E->Delta = NewDelta;
		}
		OnEntityTeleport.ExecuteIfBound(*E);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT TELEPORT eid=%d -> (%.3f, %.3f, %.3f) yaw=%.1f pitch=%.1f relatives=0x%X interpolated=%d"),
				Eid, NewPos.X, NewPos.Y, NewPos.Z, NewYaw, NewPitch, Relatives, (bInterpolate && !bTooBig) ? 1 : 0);
	}
	break;
	case MC264::PLAY_CB_REMOVE_ENTITIES:
	{
		// ClientboundRemoveEntitiesPacket: VarInt count + VarInt ids (collection codec).
		// c264 handleRemoveEntities (:722-732): remove each.
		const int32 Count = R.ReadVarInt();
		for (int32 i = 0; i < Count; ++i)
		{
			const int32 Eid = R.ReadVarInt();
			if (RidesOn(Eid)) RemovedPlayerVehicleId = Eid; // ClientPacketListener.java:727-730
			if (Self.Vehicle == Eid) { Self.Vehicle = 0; GMCPlayer.bPassenger = false; } // the own record is not in the store: Entity.setRemoved ejects the passengers
			EntityStore.Remove(Eid); GMCHud.EntityRemoved(Eid); GMCDebugValues.DropEntity(Eid); // debugSubscriber.dropEntity (ClientPacketListener.java:733)
			OnEntityRemove.ExecuteIfBound(Eid);
			if (EntityStore.bDebugLog)
				UE_LOG(LogMCUnreal, Log, TEXT("ENT REMOVE eid=%d"), Eid);
		}
	}
	break;
	case MC264::PLAY_CB_SET_ENTITY_DATA:
	{
		// ClientboundSetEntityDataPacket: VarInt id, then synched entity data frame
		// (loop UByte key, 255 = end; VarInt serializerId + payload).
		const int32 Eid = R.ReadVarInt();
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (Eid == JoinGamePlayerId) // LocalPlayer.onSyncedDataUpdated
		{
			const TMap<int32, FMCMetaValue> Before = MoveTemp(Self.Metadata); Self.Metadata.Reset(); FMCEntityStore::ReadMetadataFrame(R, Self, EntityStore.Registries); // the packet's own keys first
			if (const FMCMetaValue* V = Self.Metadata.Find(8)) // DATA_LIVING_ENTITY_FLAGS: 1 using an item, 2 with the off hand, 4 riptide
			{
				if ((V->IntVal & 1) && !GMCHand.bUsing) GMCHand.StartUse((V->IntVal & 2) ? 1 : 0); else if (!(V->IntVal & 1) && GMCHand.bUsing) GMCHand.StopUse();
				GMCHand.bAutoSpin = (V->IntVal & 4) != 0;
			}
			if (const FMCMetaValue* V = Self.Metadata.Find(0)) GMCHand.bInvisible = (V->IntVal & 0x20) != 0;
			if (FVector Bed; Self.Metadata.Contains(MCKey::LivingEntity::SLEEPING_POS_ID) && MCBody_BedPosition(Self, Bed)) MoveOwnPlayer(Bed); // LivingEntity.java:3500-3503 setPosToBed
			GMCHud.SelfData(Self); for (const auto& KV : Before) if (!Self.Metadata.Contains(KV.Key)) Self.Metadata.Add(KV.Key, KV.Value);
			break;
		}
		if (!E) break;
		const auto BedOf = [](const FMCEntityRecord& Rec) { const FMCMetaValue* V = Rec.Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID); return V && V->IntVal ? TOptional<int64>(V->LongVal) : TOptional<int64>(); };
		const TOptional<int64> BedBefore = E->IsLiving() ? BedOf(*E) : TOptional<int64>();
		const bool bOk = FMCEntityStore::ReadMetadataFrame(R, *E, EntityStore.Registries);
		if (FVector Bed; E->IsLiving() && BedOf(*E).IsSet() && BedOf(*E) != BedBefore && MCBody_BedPosition(*E, Bed)) EntityStore.SnapTo(*E, Bed, E->Yaw, E->Pitch); // LivingEntity.java:3500-3503 setPosToBed
		// Q485 entry 3: the Java cluster jitter seed = Item.getId(item) + getDamageValue() (ItemClusterRenderState.java:21-23).
		// Fold the "minecraft:damage" MC_ReadItemPatch just parsed into the record's item-stack metadata (serializer 7 never
		// touches LongVal, MCEntityStore.cpp:556-562); DrawItem reads it back. ItemEntity syncs only DATA_ITEM (ItemEntity.java:41,103),
		// so the frame's own stack always re-parses before this fold; stale folds into other entities' LongVal are read by nobody.
		for (TPair<int32, FMCMetaValue>& KV : E->Metadata) if (KV.Value.SerializerId == 7 && KV.Value.ItemId > 0) KV.Value.LongVal = GMCItemStackDamageSeen;
		OnEntityData.ExecuteIfBound(Eid, E->Metadata);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT DATA eid=%d keys=%d ok=%d"), Eid, E->Metadata.Num(), bOk ? 1 : 0);
	}
	break;
	// ================= P4F: DAMAGE / ENTITY EVENT / HURT ANIM / TAKE ITEM =================
	case MC264::PLAY_CB_DAMAGE_EVENT:
	{
		// ClientboundDamageEventPacket.java:33-48: VarInt entityId, DamageType.STREAM_CODEC
		// (registry VarInt), readOptionalEntityId sourceCause + sourceDirect (EntityIdCodec:
		// encoded = entityId+1 when present, 0 when absent), OPTIONAL sourcePosition
		// (bool + 3 doubles).
		const int32 Eid = R.ReadVarInt();
		const int32 DamageType = R.ReadVarInt();
		const int32 CauseRaw = R.ReadVarInt();
		const int32 DirectRaw = R.ReadVarInt();
		const bool bHasSrcPos = R.ReadBool();
		double SrcX = 0.0, SrcY = 0.0, SrcZ = 0.0;
		if (bHasSrcPos) { SrcX = R.ReadDouble(); SrcY = R.ReadDouble(); SrcZ = R.ReadDouble(); }
		if (Eid == JoinGamePlayerId)
		{
			GMCHud.Hurt(); const auto* Types = Registries.Find(TEXT("minecraft:damage_type"));
			MCSoundManager::OnOwnHurt(Types && Types->IsValidIndex(DamageType) ? (*Types)[DamageType].Key : FString());
		}
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E) break;
		// LivingEntity.handleDamageEvent (LivingEntity.java:2071-2082):
		//   walkAnimation.setSpeed(1.5F)                     :2072
		//   damageCooldownTime = 20                          :2073
		//   hurtDuration = 10; hurtTime = hurtDuration       :2074-2075
		//   playHurtSound(getHurtSound())                    :2076-2079
		E->HurtTime = 10;            // red tint 0.5 s: LivingEntityRenderer.java:280 red = hurtTime/hurtDuration * 0.5
		E->Anim.Speed = 1.5f;        // setSpeed(1.5F) — walk animation snaps to 1.5 on damage
		// the hurt sound comes from the server as its own packet
		UE_LOG(LogMCUnreal, Log, TEXT("ENT DAMAGE eid=%d cause=%d direct=%d srcpos=%d(%.1f,%.1f,%.1f) hurtTime=10 speed=1.5"),
			Eid, CauseRaw > 0 ? CauseRaw - 1 : -1, DirectRaw > 0 ? DirectRaw - 1 : -1,
			bHasSrcPos ? 1 : 0, SrcX, SrcY, SrcZ);
	}
	break;
	case MC264::PLAY_CB_ENTITY_EVENT:
	{
		// ClientboundEntityEventPacket.java:24-31: FIXED 4-byte int entityId (readInt, NOT VarInt!)
		// + byte eventId.
		const int32 Eid = R.ReadInt();
		const int8 EventId = (int8)R.ReadByte();
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (Eid == JoinGamePlayerId && EventId == 9) GMCHand.CompleteUse();
		if (Eid == JoinGamePlayerId && EventId == 35) GMCHand.ActivateTotem(); // ClientPacketListener.java:1145-1146: own player -> displayItemActivation(findTotem(player))
		// Q134: own-player permission sets, LocalPlayer.handleEntityEvent :516-531 (24 none .. 28 owner).
		if (Eid == JoinGamePlayerId && EventId >= 24 && EventId <= 28) PermLevel = (int32)EventId - 24;
		if (FMCEntityRecord* Rec = Eid == JoinGamePlayerId ? &Self : E) Rec->Events.Add((uint8)EventId);
		MCOwnRide_BoatEvent(Eid, (uint8)EventId);
		MCSoundManager::OnEntityEvent(*this, Eid, (uint8)EventId); MCParticleHooks::EntityEvent(*this, Eid, (uint8)EventId);
		// LivingEntity.handleEntityEvent case 3 = death (ClientPacketListener.java:2088-2095):
		// play death sound, pitch (rand-rand)*0.2+1 (:2091-2095).
		if (E && EventId == 3)
		{
			E->DeathTime = 10; // death animation window (vanilla: 20-tick fall over after death sound)
		}
		UE_LOG(LogMCUnreal, Log, TEXT("ENT EVENT eid=%d eventId=%d%s"), Eid, (int32)EventId,
			(E && EventId == 3) ? TEXT(" -> DEATH") : TEXT(""));
	}
	break;
	case MC264::PLAY_CB_SWING_ANIMATION: // entity, hand, swing animation (type, ticks)
	{
		const int32 Eid = R.ReadVarInt(), Hand = R.ReadVarInt(), Type = R.ReadVarInt(), Ticks = R.ReadVarInt();
		if (Eid == JoinGamePlayerId) GMCHand.Swing(Hand, Type, Ticks);
		if (FMCEntityRecord* E = Eid == JoinGamePlayerId ? &Self : EntityStore.Find(Eid)) { ++E->SwingSerial; E->SwingHand = Hand; E->SwingType = Type; E->SwingTicks = Ticks; }
	}
	break;
	case MC264::PLAY_CB_SET_DEFAULT_SPAWN_POSITION: // GlobalPos, yaw, pitch
		GMCHand.Spawn.Dim = R.ReadUtf(); GMCHand.Spawn.Pos = MC_UnpackPos(R.ReadLong()); GMCHand.Spawn.bSet = true; R.ReadFloat(); R.ReadFloat(); /* yaw and pitch: Java keeps them and uses them nowhere in the client */
	break;
	case MC264::PLAY_CB_SET_CHUNK_CACHE_RADIUS: // ClientboundSetChunkCacheRadiusPacket: single VarInt radius (GameProtocols.java:239 -> 0x62)
		JoinGameChunkRadius = R.ReadVarInt(); // CL.java:2271-2276: serverChunkRadius + options.setServerRenderDistance; controller recomputes Env.RenderDistance from this member every tick (MCUnrealPlayerController.cpp:2754)
	break;
	case MC264::PLAY_CB_SET_SIMULATION_DISTANCE: // ClientboundSetSimulationDistancePacket: single VarInt (GameProtocols.java:255 -> 0x72)
		JoinGameSimulationDistance = R.ReadVarInt(); // CL.java:2278-2282: serverSimulationDistance + level.setServerSimulationDistance
	break;
	case 0x2B: // Q86: ClientboundMountScreenOpenPacket — raw literal, MCProtocol.h has no
		// MC264::PLAY_CB_MOUNT_SCREEN_OPEN. Wire id: GameProtocols.java:184 registers
		// CLIENTBOUND_MOUNT_SCREEN_OPEN as packet 184; P ids = Java line - 141 (MCProtocol.h
		// convention) -> 184 - 141 = 43 = 0x2B (0x2C = PLAY_CB_HURT_ANIMATION, next one).
		// Fields (ClientboundMountScreenOpenPacket.java:22-26): containerId VarInt
		// (readContainerId = ByteBufCodecs.CONTAINER_ID VarInt, FriendlyByteBuf.java:544-557),
		// inventoryColumns VarInt, entityId FIXED 4-byte BE readInt.
		// ClientPacketListener.handleMountScreenOpen (ClientPacketListener.java:1300-1315).
	{
		const int32 ContainerId = R.ReadVarInt();
		const int32 Columns = R.ReadVarInt();
		const int32 EntityId = R.ReadInt(); // fixed 4-byte BE, NOT VarInt (:24 writeInt)
		MCScreen_OpenMount(ContainerId, Columns, EntityId);
		UE_LOG(LogMCUnreal, Log, TEXT("MOUNT SCREEN OPEN cid=%d cols=%d eid=%d"), ContainerId, Columns, EntityId);
	}
	break;
	case MC264::PLAY_CB_HURT_ANIMATION:
	{
		// ClientboundHurtAnimationPacket.java:19-22: VarInt id + float yaw (getHurtDir).
		// LivingEntity.animateHurt (LivingEntity.java:1894-1898): hurtDuration = 10, hurtTime = 10.
		// (yaw only used by boat/minecart overrides — mobs ignore it.)
		const int32 Eid = R.ReadVarInt();
		const float Yaw = R.ReadFloat();
		if (Eid == JoinGamePlayerId) { GMCHud.HurtDir = Yaw; const int32 Cooldown = GMCHud.DamageCooldown; GMCHud.Hurt(); GMCHud.DamageCooldown = Cooldown; }
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E) break;
		E->HurtTime = 10;
		UE_LOG(LogMCUnreal, Log, TEXT("ENT HURT_ANIM eid=%d yaw=%.1f hurtTime=10"), Eid, Yaw);
	}
	break;
	case MC264::PLAY_CB_TAKE_ITEM_ENTITY:
	{
		// ClientboundTakeItemEntityPacket.java:14-24: VAR_INT itemId (entity id), VAR_INT playerId,
		// VAR_INT amount. c264 handleTakeItemEntity (ClientPacketListener.java:907-958): plays
		// ITEM_PICKUP, shrinks the ItemEntity stack, removeEntity(DISCARDED) only when it becomes empty.
		const int32 ItemEid = R.ReadVarInt();
		const int32 PlayerId = R.ReadVarInt();
		const int32 Amount = R.ReadVarInt();
		{ const FMCEntityRecord* By = EntityStore.Find(PlayerId); const FMCMetaValue* Quiet = By ? By->Metadata.Find(4) : nullptr; MCSoundManager::OnTakeItem(EntityStore.Find(ItemEid), Quiet && Quiet->IntVal != 0); }
		MCParticles::PickupItem(ItemEid, PlayerId); // the flying pickup copy stays as it is
		bool bRemoved = false;
		if (FMCEntityRecord* E = EntityStore.Find(ItemEid)) // CPL:909-911 from = level.getEntity(itemId), null -> nothing happens
		{
			bool bTakeAway = true;
			if (E->TypeName == TEXT("item")) // CPL:945 from instanceof ItemEntity
			{
				if (FMCMetaValue* MV = E->Metadata.Find(8)) // MCKey::ItemEntity::DATA_ITEM (MCEntityKeys.generated.h:62); ItemCount captured by serializer 7 (MCEntityStore.cpp:556-558)
				{
					if (MV->ItemCount > 0) MV->ItemCount = FMath::Max(0, MV->ItemCount - Amount); // CPL:947-949 !isEmpty -> itemStack.shrink(amount)
					bTakeAway = MV->ItemCount <= 0; // CPL:951-953 itemStack.isEmpty() -> removeEntity(DISCARDED)
				}
			}
			else bTakeAway = E->TypeName != TEXT("experience_orb"); // CPL:954-955 else if !(from instanceof ExperienceOrb) -> removeEntity(DISCARDED)
			if (bTakeAway) { EntityStore.Remove(ItemEid); OnEntityRemove.ExecuteIfBound(ItemEid); bRemoved = true; }
		}
		UE_LOG(LogMCUnreal, Log, TEXT("ENT TAKE_ITEM eid=%d by player=%d amount=%d removed=%d"), ItemEid, PlayerId, Amount, bRemoved ? 1 : 0);
	}
	break;
	case MC264::PLAY_CB_ROTATE_HEAD:
	{
		// ClientboundRotateHeadPacket: VarInt id + byte yHeadRot (Mth.packDegrees).
		// c264 handleRotateMob (:714-720): lerpHeadTo(unpackDegrees(yHeadRot)).
		const int32 Eid = R.ReadVarInt();
		const float YHeadRot = FMCEntityStore::UnpackDegrees(R.ReadByte());
		FMCEntityRecord* E = EntityStore.Find(Eid);
		if (!E) break;
		EntityStore.LerpHeadTo(*E, YHeadRot);
		OnEntityHeadRot.ExecuteIfBound(Eid, YHeadRot);
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT ROTATE_HEAD eid=%d headYaw=%.1f"), Eid, YHeadRot);
	}
	break;
	case MC264::PLAY_CB_OPEN_SCREEN:
	{
		// ClientboundOpenScreenPacket (m264 :14-22): containerId VarInt
		// (ByteBufCodecs.CONTAINER_ID = VarInt, FriendlyByteBuf.java:544-557), menu type =
		// registry(MENU) VarInt id (ByteBufCodecs.java:665-673), title = Component NBT
		// (ComponentSerialization.TRUSTED_STREAM, root named compound).
		const int32 ContainerId = R.ReadVarInt();
		const int32 MenuTypeId = R.ReadVarInt();
		FNbtTag TitleTag;
		FMCNbt_ReadTag(R, TitleTag, true);
		// Run 10 evidence: Paper 26.4 chest OPEN_SCREEN carried an empty title tag (0=End);
		// log the raw type so the MCScreen_OpenChest fallback can be tied to the wire.
		UE_LOG(LogMCUnreal, Log, TEXT("INV OPEN_SCREEN raw title tag type=%d"), (int32)TitleTag.Type);
		// TASK-LANG2 item 6: full Component extraction (MC_ExtractComponentText) so the
		// chest title's translatable component ("container.chest" -> "Chest", resolved
		// through MCLang by the item-5 fix) renders instead of coming out empty.
		FString TitleText;
		// CONT2 JOB 0a fix: NBT network format has NO root name ([type byte][payload],
		// NbtUtils.java readNbt). The old "unwrap single-entry compound" step assumed a
		// named root and collapsed {translate:"container.chest"} down to the bare String
		// "container.chest", losing the translatable key (title rendered empty / wrong).
		// Pass the tag straight to MC_ExtractComponentText, which handles Compound by
		// looking for "contents"/"text"/"translate" entries itself.
		MC_ExtractComponentText(TitleTag, TitleText);
		// generic_9x1..generic_9x6 = registry(MENU) ids 0..5 (MenuType.java static order);
		// sanity-check against the config-sync menu registry if present.
		FString MenuName = TEXT("?");
		if (EntityStore.Registries)
			if (const TArray<TPair<FString, FNbtTag>>* Menus = EntityStore.Registries->Find(TEXT("minecraft:menu")))
				if (MenuTypeId >= 0 && MenuTypeId < Menus->Num()) MenuName = (*Menus)[MenuTypeId].Key;
		MCScreen_OpenMenu(ContainerId, MenuTypeId, TitleText); // CONT2: dispatch by menu wire id
		// LANG2 run15: Paper 26.4's chest OPEN_SCREEN carries an EMPTY title tag (run 10 evidence),
		// so title= below would always log "". Log the post-fallback screen title (MCScreen.cpp
		// :254-255: menuType 2 -> "Chest") as title= so the gate's title="Chest" check ties the
		// on-screen title to the wire; the raw extraction stays as wireTitle=.
		UE_LOG(LogMCUnreal, Log, TEXT("INV OPEN_SCREEN 0x3D container=%d menuType=%d ('%s') wireTitle=\"%s\" title=\"%s\""),
			ContainerId, MenuTypeId, *MenuName, *TitleText, *GMCScr.Title);
	}
	break;
	case MC264::PLAY_CB_CONTAINER_CLOSE: // ClientPacketListener.handleContainerClose (:1428-1431): clientSideCloseContainer = setScreen(null), whatever screen is open
		R.ReadVarInt();
		MCScreen_Close(false, this);
		if (GMCHud.bBookOpen) GMCHud.CloseBook();
		if (GMCHud.bSignOpen) GMCHud.CloseSign();
		GMCHud.bAdvOpen = false; GMCGameScreens.Close();
		break;
	case MC264::PLAY_CB_CONTAINER_SET_CONTENT:
	{
		// ClientboundContainerSetContentPacket: containerId VarInt, stateId VarInt,
		// VarInt count + OPTIONAL(ItemStack) slots, then OPTIONAL carried item.
		const int32 ContainerId = R.ReadVarInt();
		const int32 StateId = R.ReadVarInt();
		const int32 SlotCount = FMath::Clamp(R.ReadVarInt(), 0, R.Remaining());
		bool bOk = true;
		if (ContainerId == 0)
		{
			// Player inventory (InventoryMenu.java): 0 craft result, 1-4 crafting grid,
			// 5-8 armor, 9-35 main, 36-44 hotbar (inv i = 36+i, Hud.java:576-580), 45 offhand.
			GMCHudState.ContainerStateId = StateId;
			GMCScr.ContainersStateId.FindOrAdd(0) = StateId;
			// P5F one-shot diagnostic: dump config-sync registry keys + item wire ids.
			static bool bRegDumped = false;
			if (!bRegDumped)
			{
				bRegDumped = true;
				if (EntityStore.Registries)
				{
					for (const auto& KV : *EntityStore.Registries)
						UE_LOG(LogMCUnreal, Log, TEXT("INV REG key='%s' n=%d"), *KV.Key, KV.Value.Num());
					if (const TArray<TPair<FString, FNbtTag>>* Items = EntityStore.Registries->Find(TEXT("minecraft:item")))
					{
						for (int32 i = 0; i < Items->Num(); ++i)
						{
							const FString& N = (*Items)[i].Key;
							if (N == TEXT("minecraft:diamond_sword") || N == TEXT("minecraft:lava_bucket") ||
								N == TEXT("minecraft:stone") || N == TEXT("minecraft:diamond_pickaxe") ||
								N == TEXT("minecraft:bread") || N == TEXT("minecraft:air") ||
								N == TEXT("minecraft:diamond") || N == TEXT("minecraft:cobblestone"))
								UE_LOG(LogMCUnreal, Log, TEXT("INV REG item id=%d name='%s'"), i, *N);
						}
						UE_LOG(LogMCUnreal, Log, TEXT("INV REG item ids 0..15:"));
						for (int32 i = 0; i < FMath::Min(16, Items->Num()); ++i)
							UE_LOG(LogMCUnreal, Log, TEXT("  [%d] '%s'"), i, *(*Items)[i].Key);
					}
				}
				else UE_LOG(LogMCUnreal, Warning, TEXT("INV REG: Registries null"));
			}
			int32 NonEmpty = 0;
			FString FirstSlots;
			const int32 N = FMath::Min(SlotCount, 46);
			for (int32 i = 0; i < N; ++i)
			{
				FMCInvItem It;
				bOk = FMC_InvReadItemStack(R, It, EntityStore.Registries);
				if (!bOk) break;
				FMCHudState::FSlot& S = GMCHudState.Inventory[i];
				S.Count = It.Count; S.ItemId = It.ItemId; S.Damage = It.Damage; S.MaxDamage = It.MaxDamage;
				S.CustomName = It.CustomName; S.Ext = It.Ext; S.Ext.Dye = It.Dye; S.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; S.Ext.FireworkExplosion = It.ExplosionColors; S.Ext.TrimMaterial = It.TrimMaterial; S.Ext.TrimPattern = It.TrimPattern; // TASK-LANG2 item 3; FIREWORK_EXPLOSION colors for the star tint; TRIM names for the own body trims
				if (It.Count > 0)
				{
					++NonEmpty;
					if (FirstSlots.Len() < 200)
					{
						const char* In = (It.ItemId >= 0 && It.ItemId < (int32)GItemCount) ? GItemNames[It.ItemId] : "?";
						FirstSlots += FString::Printf(TEXT("[%d]%s(id=%d) x%d%s%s"), i, UTF8_TO_TCHAR(In), It.ItemId, It.Count,
							It.Damage > 0 ? TEXT(" dmg") : TEXT(""), It.MaxDamage > 0 ? *FString::Printf(TEXT("/%d"), It.MaxDamage) : TEXT(""));
					}
				}
			}
			// trailing OPTIONAL carried item (cursor)
			FMCInvItem Carried;
			bOk = FMC_InvReadItemStack(R, Carried, EntityStore.Registries);
			GMCHudState.CarriedItem = FMCHudState::FSlot{ Carried.Count, Carried.ItemId, Carried.Damage, Carried.MaxDamage };
			GMCHudState.CarriedItem.CustomName = Carried.CustomName; GMCHudState.CarriedItem.Ext = Carried.Ext; GMCHudState.CarriedItem.Ext.Dye = Carried.Dye; GMCHudState.CarriedItem.Ext.bFoil = Carried.Glint >= 0 ? Carried.Glint == 1 : Carried.Enchants > 0; GMCHudState.CarriedItem.Ext.TrimMaterial = Carried.TrimMaterial; GMCHudState.CarriedItem.Ext.TrimPattern = Carried.TrimPattern; // TASK-LANG2 item 3
			if (bOk) GMCHudState.bInventoryEverArrived = true;
			// P5INV: keep the open inventory screen (container 0) in sync — 0x13 is the
			// full-state echo (broadcastFullState, AbstractContainerMenu.java:217-224).
			if (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.ContainerId == 0)
			{
				GMCScr.StateId = StateId;
				GMCScr.LastEchoedStateId = StateId;
				GMCScr.Carried = GMCHudState.CarriedItem;
			}
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_CONTENT 0x13 slots=%d nonEmpty=%d ok=%d %s%s"),
				SlotCount, NonEmpty, bOk ? 1 : 0, *FirstSlots,
				Carried.Count > 0 ? *FString::Printf(TEXT(" carried=%d"), Carried.Count) : TEXT(""));
		}
		else
		{
			// P5INV: non-zero containers (chests etc.) — store the full state.
			// Chest menu layout: rows*9 chest slots then 36 inventory slots (ChestMenu.java:50-58),
			// so rows = (SlotCount - 36) / 9 for a 63/45-slot generic chest broadcast.
			GMCHudState.ContainerStateId = StateId; // last seen overall (diagnostic)
			GMCScr.ContainersStateId.FindOrAdd(ContainerId) = StateId;
			TArray<FMCHudState::FSlot>& Model = GMCScr.Containers.FindOrAdd(ContainerId);
			Model.SetNum(SlotCount);
			int32 NonEmpty = 0;
			for (int32 i = 0; i < SlotCount; ++i)
			{
				FMCInvItem It;
				bOk = FMC_InvReadItemStack(R, It, EntityStore.Registries);
				if (!bOk) break;
				FMCHudState::FSlot& S = Model[i];
				S.Count = It.Count; S.ItemId = It.ItemId; S.Damage = It.Damage; S.MaxDamage = It.MaxDamage;
				S.CustomName = It.CustomName; S.Ext = It.Ext; S.Ext.Dye = It.Dye; S.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; S.Ext.FireworkExplosion = It.ExplosionColors; S.Ext.TrimMaterial = It.TrimMaterial; S.Ext.TrimPattern = It.TrimPattern; // TASK-LANG2 item 3; FIREWORK_EXPLOSION colors for the star tint; TRIM names for the own body trims
				if (It.Count > 0) ++NonEmpty;
			}
			FMCInvItem Carried;
			bOk = FMC_InvReadItemStack(R, Carried, EntityStore.Registries);
			if (SlotCount >= 36 && (SlotCount - 36) % 9 == 0) GMCScr.ContainerRows.Add(ContainerId, (SlotCount - 36) / 9);
			// Mirror into the open screen when this is the active container.
			if (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.ContainerId == ContainerId)
			{
				GMCScr.StateId = StateId;
				GMCScr.LastEchoedStateId = StateId;
				const int32 ChestN = GMCScr.ChestSlots.Num();
				// CONT3 crafter (CrafterMenu.java:218+): wire slots 0-8 = grid
				// (ChestSlots[0-8]), 9-44 = player inventory, 45 = NonInteractiveResultSlot
				// (ChestSlots[9]). Every other menu keeps the plain ChestSlots-then-inventory
				// layout.
				const bool bCrafter = (GMCScr.Kind == MC_SCR_CRAFTER);
				for (int32 i = 0; i < ChestN && i < SlotCount; ++i)
				{
					if (bCrafter && i >= 9) break;
					GMCScr.ChestSlots[i] = Model[i];
				}
				if (bCrafter && SlotCount > 45 && GMCScr.ChestSlots.Num() > 9) GMCScr.ChestSlots[9] = Model[45];
				// inventory half of the chest menu aliases GMCHudState.Inventory (MCScreen_GetSlot)
				for (int32 i = (bCrafter ? 9 : ChestN); i < SlotCount; ++i)
				{
					if (bCrafter && i == 45) continue; // result slot, handled above
					const int32 j = bCrafter ? i - 9 : i - ChestN;
					const int32 InvSlot = (j < 27) ? 9 + j : 36 + (j - 27);
					if (InvSlot >= 0 && InvSlot < 46) GMCHudState.Inventory[InvSlot] = Model[i];
				}
				if (Carried.Count > 0 || Carried.ItemId >= 0)
				{
					GMCScr.Carried = FMCHudState::FSlot{ Carried.Count, Carried.ItemId, Carried.Damage, Carried.MaxDamage };
					GMCScr.Carried.CustomName = Carried.CustomName; GMCScr.Carried.Ext = Carried.Ext; GMCScr.Carried.Ext.Dye = Carried.Dye; GMCScr.Carried.Ext.bFoil = Carried.Glint >= 0 ? Carried.Glint == 1 : Carried.Enchants > 0; GMCScr.Carried.Ext.TrimMaterial = Carried.TrimMaterial; GMCScr.Carried.Ext.TrimPattern = Carried.TrimPattern; // TASK-LANG2 item 3
				}
			}
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_CONTENT 0x13 container=%d state=%d slots=%d nonEmpty=%d ok=%d%s"),
				ContainerId, StateId, SlotCount, NonEmpty, bOk ? 1 : 0,
				(GMCScr.Kind != MC_SCR_CLOSED && GMCScr.ContainerId == ContainerId) ? TEXT(" (mirrored to open screen)") : TEXT(""));
		}
	}
	break;
	case MC264::PLAY_CB_CONTAINER_SET_DATA:
	{
		// ClientboundContainerSetDataPacket: containerId VarInt, id Short, value Short.
		const int32 ContainerId = R.ReadVarInt();
		const int16 DataId = R.ReadShort();
		const int16 Value = R.ReadShort();
		// P5INV: store per-container data (e.g. furnace burn time); chest menus carry none.
		GMCScr.ContainerData.FindOrAdd(ContainerId).Add(DataId, Value);
		// CONT3 beacon: data slots 1/2 carry the encoded primary/secondary effect
		// (BeaconScreen.dataChanged decodes them; 0 = none).
		if (GMCScr.Kind == MC_SCR_BEACON && ContainerId == GMCScr.ContainerId)
		{
			if (DataId == 1) GMCScr.BeaconPrimary = Value;
			else if (DataId == 2) GMCScr.BeaconSecondary = Value;
		}
		if (EntityStore.bDebugLog || FMC_InvLogEnabled())
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_DATA 0x14 container=%d id=%d value=%d"), ContainerId, DataId, Value);
	}
	break;
	case MC264::PLAY_CB_CONTAINER_SET_SLOT:
	{
		// ClientboundContainerSetSlotPacket: containerId VarInt, stateId VarInt,
		// slot Short, OPTIONAL(ItemStack).
		const int32 ContainerId = R.ReadVarInt();
		const int32 StateId = R.ReadVarInt();
		const int32 Slot = R.ReadShort();
		FMCInvItem It;
		const bool bOk = FMC_InvReadItemStack(R, It, EntityStore.Registries);
		// P5INV: predicted-vs-echoed stateId. The client sends the last server-known stateId
		// with each click; the server echoes the post-click stateId (broadcastChanges path
		// keeps it equal — AbstractContainerMenu.java:196-206; broadcastFullState increments,
		// :834-837). Log any divergence.
		// P5INV: the menu object (and its stateId) exists from spawn regardless of screen
		// visibility (ServerPlayer ctor containerMenu; vanilla InventoryScreen reads
		// menu.getStateId() at open). Track the last echoed stateId per container unconditionally
		// so a re-open seeds GMCScr.StateId from it (AbstractContainerMenu.java:196-206
		// broadcastChanges keeps menu.stateId equal to the echoed value).
		if (bOk) GMCScr.ContainersStateId.FindOrAdd(ContainerId) = StateId;
		if (bOk && ContainerId == 0) GMCHudState.ContainerStateId = StateId;
		if (bOk && GMCScr.Kind != MC_SCR_CLOSED && GMCScr.ContainerId == ContainerId)
		{
			GMCScr.StateId = StateId;
			GMCScr.LastEchoedStateId = StateId;
			if (GMCScr.LastSentStateId >= 0 && StateId != GMCScr.LastSentStateId)
				UE_LOG(LogMCUnreal, Log, TEXT("INV SET_SLOT 0x15 cid=%d stateId echoed=%d != sent=%d (full resync happened)"),
					ContainerId, StateId, GMCScr.LastSentStateId);
		}
		if (bOk && ContainerId == 0 && Slot >= 0 && Slot < 46)
		{
			FMCHudState::FSlot& S = GMCHudState.Inventory[Slot];
			GMCHud.SetSlot(Slot, S.Count, It.Count);
			S.Count = It.Count; S.ItemId = It.ItemId; S.Damage = It.Damage; S.MaxDamage = It.MaxDamage;
			S.CustomName = It.CustomName; S.Ext = It.Ext; S.Ext.Dye = It.Dye; S.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; S.Ext.FireworkExplosion = It.ExplosionColors; S.Ext.TrimMaterial = It.TrimMaterial; S.Ext.TrimPattern = It.TrimPattern; // TASK-LANG2 item 3; FIREWORK_EXPLOSION colors for the star tint; TRIM names for the own body trims
			const char* In = (It.ItemId >= 0 && It.ItemId < (int32)GItemCount) ? GItemNames[It.ItemId] : "?";
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_SLOT 0x15 container=0 state=%d slot=%d id=%d item=%s count=%d dmg=%d/%d"),
				StateId, Slot, It.ItemId, UTF8_TO_TCHAR(In), It.Count, It.Damage, It.MaxDamage);
		}
		else if (bOk && ContainerId != 0 && Slot >= 0)
		{
			// P5INV: chest (and any other non-zero) container. Slot indexing follows the menu:
			// chest menus index the player-inventory half too (ChestMenu.java:57-58), so apply
			// through the same mapping MCScreen_GetSlot uses when this container is open, and
			// always keep the persistent Containers[] model in sync.
			FMCHudState::FSlot NS{ It.Count, It.ItemId, It.Damage, It.MaxDamage };
			NS.CustomName = It.CustomName; NS.Ext = It.Ext; NS.Ext.Dye = It.Dye; NS.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; NS.Ext.FireworkExplosion = It.ExplosionColors; NS.Ext.TrimMaterial = It.TrimMaterial; NS.Ext.TrimPattern = It.TrimPattern; // TASK-LANG2 item 3; FIREWORK_EXPLOSION colors for the star tint; TRIM names for the own body trims
			TArray<FMCHudState::FSlot>& Model = GMCScr.Containers.FindOrAdd(ContainerId);
			if (Model.Num() <= Slot) Model.SetNum(Slot + 1);
			Model[Slot] = NS;
			// CONT2: any open container menu (chest/furnace/crafting/brewing) indexes the
			// player-inventory half through the same MCScreen_GetSlot mapping.
			const int32 ChestN = (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Kind != MC_SCR_INVENTORY && GMCScr.ContainerId == ContainerId) ? GMCScr.ChestSlots.Num() : -1;
			// CONT3 crafter: wire slots 0-8 grid, 9-44 inventory, 45 result (ChestSlots[9]).
			const bool bCrafter = (ChestN > 0 && GMCScr.Kind == MC_SCR_CRAFTER);
			if (ChestN > 0)
			{
				if (bCrafter)
				{
					if (Slot < 9) GMCScr.ChestSlots[Slot] = NS;
					else if (Slot == 45 && GMCScr.ChestSlots.Num() > 9) GMCScr.ChestSlots[9] = NS;
					else
					{
						const int32 j = Slot - 9;
						const int32 InvSlot = (j < 27) ? 9 + j : 36 + (j - 27);
						if (InvSlot >= 0 && InvSlot < 46) GMCHudState.Inventory[InvSlot] = NS;
					}
				}
				else if (Slot < ChestN) GMCScr.ChestSlots[Slot] = NS;
				else
				{
					const int32 j = Slot - ChestN; // inventory half of the chest menu
					const int32 InvSlot = (j < 27) ? 9 + j : 36 + (j - 27);
					if (InvSlot >= 0 && InvSlot < 46) GMCHudState.Inventory[InvSlot] = NS;
				}
			}
			const char* In = (It.ItemId >= 0 && It.ItemId < (int32)GItemCount) ? GItemNames[It.ItemId] : "?";
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_SLOT 0x15 container=%d state=%d slot=%d id=%d item=%s count=%d%s"),
				ContainerId, StateId, Slot, It.ItemId, UTF8_TO_TCHAR(In), It.Count,
				(ChestN > 0) ? TEXT(" (applied to open chest screen)") : TEXT(""));
		}
		else if (EntityStore.bDebugLog || FMC_InvLogEnabled())
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_SLOT 0x15 container=%d slot=%d ok=%d (skipped)"), ContainerId, Slot, bOk ? 1 : 0);
	}
	break;
	case MC264::PLAY_CB_SET_CURSOR_ITEM:
	{
		// ClientboundSetCursorItemPacket.java:10-12: single OPTIONAL(ItemStack) (the dragged stack).
		// CL.java:1354-1360 handleSetCursorItem: containerMenu.setCarried unless the creative screen is open
		// (the creative screen keeps its own carried; MCCreativeScreen reads GMCHudState.CarriedItem).
		FMCInvItem It;
		const bool bOk = FMC_InvReadItemStack(R, It, EntityStore.Registries);
		if (bOk)
		{
			FMCHudState::FSlot NS{ It.Count, It.ItemId, It.Damage, It.MaxDamage };
			NS.CustomName = It.CustomName; NS.Ext = It.Ext; NS.Ext.Dye = It.Dye; NS.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; NS.Ext.FireworkExplosion = It.ExplosionColors; NS.Ext.TrimMaterial = It.TrimMaterial; NS.Ext.TrimPattern = It.TrimPattern; // TASK-LANG2 item 3; FIREWORK_EXPLOSION colors for the star tint; TRIM names for the own body trims
			GMCHudState.CarriedItem = NS; // menu.setCarried (AbstractContainerMenu.java:781-783), same as MCSetCarried MCCreativeClicks.cpp:126
			if (GMCScr.Kind != MC_SCR_CLOSED && !(GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative)) GMCScr.Carried = NS; // CL.java:1357 creative-screen exception
		}
		if (EntityStore.bDebugLog || FMC_InvLogEnabled())
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_CURSOR_ITEM 0x63 id=%d count=%d ok=%d"), It.ItemId, It.Count, bOk ? 1 : 0);
	}
	break;
	case MC264::PLAY_CB_SET_PLAYER_INVENTORY:
	{
		// ClientboundSetPlayerInventoryPacket.java:11-17: VarInt slot + OPTIONAL(ItemStack).
		// CL.java:1362-1366: player.getInventory().setItem(slot, contents) with the raw player-inventory
		// index (0-8 hotbar, 9-35 main, 36-39 armor boots..helmet, 40 offhand — InventoryMenu.java:57-64
		// ArmorSlot inv slot 39-i for menu 5+i; addStandardInventorySlots main 9-35 then hotbar 0-8 at
		// menu 9-35/36-44). GMCHudState.Inventory is indexed by the InventoryMenu slot layout (0-45).
		const int32 InvSlot = R.ReadVarInt();
		FMCInvItem It;
		const bool bOk = FMC_InvReadItemStack(R, It, EntityStore.Registries);
		if (bOk && InvSlot >= 0 && InvSlot <= 40)
		{
			const int32 MenuSlot = InvSlot < 9 ? 36 + InvSlot : InvSlot < 36 ? InvSlot : InvSlot < 40 ? 44 - InvSlot : 45;
			FMCHudState::FSlot& S = GMCHudState.Inventory[MenuSlot];
			S.Count = It.Count; S.ItemId = It.ItemId; S.Damage = It.Damage; S.MaxDamage = It.MaxDamage;
			S.CustomName = It.CustomName; S.Ext = It.Ext; S.Ext.Dye = It.Dye; S.Ext.bFoil = It.Glint >= 0 ? It.Glint == 1 : It.Enchants > 0; S.Ext.FireworkExplosion = It.ExplosionColors; S.Ext.TrimMaterial = It.TrimMaterial; S.Ext.TrimPattern = It.TrimPattern; // TASK-LANG2 item 3; FIREWORK_EXPLOSION colors for the star tint; TRIM names for the own body trims
		}
		if (EntityStore.bDebugLog || FMC_InvLogEnabled())
			UE_LOG(LogMCUnreal, Log, TEXT("INV SET_PLAYER_INVENTORY 0x6F slot=%d id=%d count=%d ok=%d"), InvSlot, It.ItemId, It.Count, bOk ? 1 : 0);
	}
	break;
	case 0x35: // ClientboundMapItemDataPacket (GameProtocols.java:194, id = 194-141 = 53): mapId VarInt + scale byte + locked bool + Optional decoration list + Optional MapPatch, read by Q74 MCMap_Read
		MCMap_Read(R);
		break;
	case MC264::PLAY_CB_MERCHANT_OFFERS:
	{
		// CONT3 ClientboundMerchantOffersPacket (0x36): containerId VarInt +
		// MerchantOffers.STREAM_CODEC (VarInt count + MerchantOffer*) + villagerLevel VarInt +
		// villagerXp VarInt + showProgress bool + canRestock bool. MerchantOffer wire
		// (MerchantOffer.java:237-248): ItemCost A, ItemStack result, OPTIONAL ItemCost B,
		// bool isOutOfStock, int uses (BE), int maxUses, int xp, int specialPriceDiff,
		// float priceMultiplier (BE), int demand.
		const int32 ContainerId = R.ReadVarInt();
		const int32 OfferCount = FMath::Clamp(R.ReadVarInt(), 0, 128);
		TArray<FMCScrMerchantOffer> Offers;
		Offers.SetNum(OfferCount);
		bool bOk = true;
		for (int32 i = 0; i < OfferCount; ++i)
		{
			FMCScrMerchantOffer& O = Offers[i];
			bOk &= FMC_InvReadItemCost(R, O.CostA, EntityStore.Registries);
			FMCInvItem Res;
			bOk &= FMC_InvReadItemStack(R, Res, EntityStore.Registries);
			O.Result = FMCHudState::FSlot{ Res.Count, Res.ItemId, Res.Damage, Res.MaxDamage };
			O.Result.CustomName = Res.CustomName; O.Result.Ext = Res.Ext; O.Result.Ext.Dye = Res.Dye; O.Result.Ext.bFoil = Res.Glint >= 0 ? Res.Glint == 1 : Res.Enchants > 0; O.Result.Ext.TrimMaterial = Res.TrimMaterial; O.Result.Ext.TrimPattern = Res.TrimPattern;
			O.bHasCostB = R.ReadBool();
			if (O.bHasCostB) bOk &= FMC_InvReadItemCost(R, O.CostB, EntityStore.Registries);
			O.bOutOfStock = R.ReadBool();
			O.Uses = R.ReadInt();
			O.MaxUses = R.ReadInt();
			O.Xp = R.ReadInt();
			O.SpecialPriceDiff = R.ReadInt();
			O.PriceMultiplier = R.ReadFloat(); // priceMultiplier (MerchantOffer.java:247, feeds getModifiedCostCount :123-127)
			O.Demand = R.ReadInt();             // demand (MerchantOffer.java:248)
			if (!bOk) break;
		}
		const int32 VillagerLevel = R.ReadVarInt();
		const int32 VillagerXp = R.ReadVarInt();
		const bool bShowProgress = R.ReadBool();  // showProgress (ClientboundMerchantOffersPacket.java:36)
		const bool bCanRestock = R.ReadBool();    // canRestock (:37)
		if (bOk && GMCScr.Kind == MC_SCR_MERCHANT && GMCScr.ContainerId == ContainerId)
		{
			GMCScr.MerchantOffers = MoveTemp(Offers);
			GMCScr.MerchantVillagerLevel = VillagerLevel;
			GMCScr.MerchantVillagerXp = VillagerXp;
			GMCScr.MerchantShowProgress = bShowProgress;
			GMCScr.MerchantCanRestock = bCanRestock;
			GMCScr.MerchantSelected = -1; // fresh offer list clears the selection (MerchantScreen :1690-1695)
		}
		UE_LOG(LogMCUnreal, Log, TEXT("INV MERCHANT_OFFERS 0x36 container=%d offers=%d ok=%d level=%d xp=%d%s"),
			ContainerId, OfferCount, bOk ? 1 : 0, VillagerLevel, VillagerXp,
			(GMCScr.Kind == MC_SCR_MERCHANT && GMCScr.ContainerId == ContainerId) ? TEXT(" (applied to open merchant screen)") : TEXT(""));
	}
	break;
	case MC264::PLAY_CB_SET_EQUIPMENT:
	{
		// ClientboundSetEquipmentPacket (:25-36): VarInt entity, then
		// do { byte slotId (bit7 = more slots follow) + ItemStack.OPTIONAL } while (slotId & -128).
		// P5H stretch: for the local player, count non-empty armor pieces (EquipmentSlot.java:11-17
		// declaration order: MAINHAND=0, OFFHAND=1, FEET=2, LEGS=3, CHEST=4, HEAD=5, BODY=6).
		const int32 Eid = R.ReadVarInt();
		const bool bIsPlayer = (Eid == JoinGamePlayerId);
		int32 SlotCount = 0;
		int32 ArmorPieces = 0;
		bool bOk = true;
		int8 SlotId = 0;
		do
		{
			SlotId = R.ReadByte();
			const uint8 Slot = (uint8)(SlotId & 127);
			FMCEquipItem It; It.Count = R.ReadVarInt(); // ItemStack.OPTIONAL
			if (It.Count > 0) { It.ItemId = R.ReadVarInt(); bOk = MC_ReadItemPatch(R, EntityStore.Registries, &It); It.bFoil |= MCItemModels::HasFoil(It.ItemId); if (Slot >= 2 && Slot <= 5) ++ArmorPieces; }
			if (Slot < 8) (bIsPlayer ? Self : EntityStore.GetOrAdd(Eid) ? *EntityStore.GetOrAdd(Eid) : Self).Equip[Slot] = MoveTemp(It);
			++SlotCount;
			if (!bOk) break;
		} while ((SlotId & -128) != 0);
		if (bIsPlayer && bOk) GMCHudState.ArmorPieces = ArmorPieces;
		if (EntityStore.bDebugLog)
			UE_LOG(LogMCUnreal, Log, TEXT("ENT EQUIPMENT eid=%d slots=%d armorPieces=%d ok=%d"), Eid, SlotCount, ArmorPieces, bOk ? 1 : 0);
	}
	break;
	case 0x46: // ClientboundPlayerCombatKillPacket: id = GameProtocols.java:211 - 141 = 70 (MCProtocol.h convention "id = line - 141"); 0x46 has no MC264:: name yet
	{
		// Body (m264 ClientboundPlayerCombatKillPacket.java): VAR_INT playerId + Component message
		// (ComponentSerialization.TRUSTED_STREAM_CODEC = root NBT tag).
		const int32 PlayerId = R.ReadVarInt();
		FNbtTag T;
		if (FMCNbt_ReadTag(R, T, true) && PlayerId == JoinGamePlayerId) { GMCDeathCause = MCHud_Text(T); GMCDeathCauseEvs = GMCChatRunEvents; } // cause of the own player only (DeathScreen.java:33-35)
		UE_LOG(LogMCUnreal, Log, TEXT("COMBAT RXCB 0x46 PLAYER_COMBAT_KILL playerId=%d (own=%d) cause set=%d"), PlayerId, JoinGamePlayerId, GMCDeathCause.Num() ? 1 : 0);
	}
	break;
	case MC264::PLAY_CB_RESPAWN:
	{
		// MusicManager.stopPlaying (MusicManager.java:102-110); declared in Sound/MCSoundLoops.h, defined in Sound/MCSoundLoops.cpp.
		// ClientboundRespawnPacket (0x55): sent by the server after PERFORM_RESPAWN
		// (ServerGamePacketListenerImpl handleClientCommand :1929 -> PlayerList.respawn ->
		// respawn player -> ClientboundRespawnPacket). Body (GameProtocols.java:234 mapping):
		// VarInt clientId + UUID + game mode byte + VarInt previousGamemode + optional flat-world
		// bool + dimension regen bitmask etc. — we only need the arrival signal: the death screen
		// closes and the GW6 starvation probe (entity packets resume) is observable.
		++GMCRespawnPackets;
		UE_LOG(LogMCUnreal, Log, TEXT("COMBAT RXCB 0x55 RESPAWN (#%d) — death screen should close"), GMCRespawnPackets);
		// ClientPacketListener.handleRespawn: a new dimension is a new level, so everything of the old one goes.
		const FString OldDim = JoinGameSpawnDimension;
		ReadSpawnInfo(R); MCPostEffects::SetActive({}); // handleRespawn makes a new LocalPlayer, without effects
		const uint8 DataToKeep = R.ReadByte(); // ClientboundRespawnPacket.dataToKeep (ClientboundRespawnPacket.java:9-16): bit0 KEEP_ATTRIBUTE_MODIFIERS, bit1 KEEP_ENTITY_DATA
		if (OldDim != JoinGameSpawnDimension)
		{
			UE_LOG(LogMCUnreal, Log, TEXT("DIMENSION %s -> %s: dropping %d chunks"), *OldDim, *JoinGameSpawnDimension, Chunks.Num());
			DropLevel();
		}
		// handleRespawn (:1202-1204): if (oldPlayer.hasContainerOpen())
		// hasContainerOpen (Player.java:1316-1318) = containerMenu != inventoryMenu: the plain inventory
		// (MC_SCR_INVENTORY, containerId 0) is NOT an open container and stays open across the respawn.
		// LocalPlayer.closeContainer (:358-361) sends ServerboundContainerClosePacket(containerId) then
		//
		if (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Kind != MC_SCR_INVENTORY) MCScreen_Close(true, this);
		// Q199: handleRespawn ports the level loading screen for the respawn (ClientPacketListener.java:1178-1260).
		// determineLevelLoadingReason (:1262-1275): OTHER; when the player did not die, NETHER_PORTAL if either
		// dimension is the nether (:1266-1268), else END_PORTAL if either is the end (:1269-1271).
		const bool bPlayerDied = GMCDeathOpen || GMCPlayer.bDead; /* until 2026-12-27 this asked whether death screens are shown at all, so the pictures of the portals never came */                                        // oldPlayer.isDeadOrDying() (CPL:1186)
		const bool bNether = JoinGameSpawnDimension.Contains(TEXT("the_nether")) || OldDim.Contains(TEXT("the_nether"));
		const bool bEnd = JoinGameSpawnDimension.Contains(TEXT("the_end")) || OldDim.Contains(TEXT("the_end"));
		EMCLoadingReason LoadReason = MCLoadingOther;
		if (!bPlayerDied)
		{
			if (bNether) LoadReason = MCLoadingNetherPortal;
			else if (bEnd) LoadReason = MCLoadingEndPortal;
		}
		GMCLevelLoadClientLoaded = false; // handleRespawn (:1217) setClientLoaded(false) — ServerboundPlayerLoadedPacket goes out again when the loading screen closes (notifyPlayerLoaded, CPL:2597-2601)
		GMCGameScreens.OpenLevelLoad(LoadReason); // startWaitingForNewLevel(newPlayer, level, reason) (CPL:1218)
		// handleRespawn (:1221-1223): if (dimensionChanged) minecraft.getMusicManager().stopPlaying().
		if (OldDim != JoinGameSpawnDimension) MCSoundLoops::StopPlaying();
		const float OldYRot = GMCPlayer.YRot, OldXRot = GMCPlayer.XRot; // oldPlayer.getYRot/getXRot (:1233-1234)
		const FVector OldDelta = GMCPlayer.Delta; // oldPlayer.getDeltaMovement() (:1232)
		const float OldPortal = GMCHud.Portal, OldPortalO = GMCHud.PortalO; // handleRespawn (:1253-1254): newPlayer.portalEffectIntensity/oPortalEffectIntensity = the old player's
		GMCHud.Reset(true); GMCGameScreens.Close(); /* a portal just changes the dimension, without a picture between (user, 2026-12-27); World Arrival is for joining and leaving */ Self = FMCEntityRecord(); // a respawn makes a new LocalPlayer
		GMCHud.Portal = OldPortal; GMCHud.PortalO = OldPortalO; // (:1253-1254) the residual portal swirl survives the respawn instead of Reset's zero
		if (DataToKeep & 2) // shouldKeep(KEEP_ENTITY_DATA) (:1226-1234): keep entity data, delta and rotation
		{
			GMCPlayer.YRot = OldYRot; GMCPlayer.XRot = OldXRot; GMCPlayer.Delta = OldDelta;
		}
		else // (:1235-1238)
		// STANDING with zero delta (LocalPlayer.java:744-745, Entity constructor); resetPos scans up for a
		// free spot but the server's next position packet places the player anyway.
		{
			GMCPlayer.Pose = EMCPose::Standing; GMCPlayer.YRot = -180.0f; GMCPlayer.XRot = 0.0f;
			GMCPlayer.Delta = FVector::ZeroVector;
			GMCPlayer.bLookFromServer = true; // adopt the reset look into McYaw/McPitch (MCUnrealPlayerController.cpp:3747-3748) instead of the dead player's
		}
		// (:1240-1244): shouldKeep(KEEP_ATTRIBUTE_MODIFIERS) false -> assignBaseValues drops every modifier;
		// the vanilla base values are the FMCPlayerPhysics defaults (MCPhysics.h:131-136).
		if (!(DataToKeep & 1))
		{
			GMCPlayer.AttrMovementSpeed = 0.1; GMCPlayer.AttrSneakingSpeed = 0.3; GMCPlayer.AttrStepHeight = 0.6;
			GMCPlayer.AttrGravity = 0.08; GMCPlayer.AttrJumpStrength = 0.42; GMCPlayer.AttrWaterEfficiency = 0.0;
			GMCPlayer.AttrMovementEfficiency = 0.0; GMCPlayer.AttrFrictionModifier = 1.0; GMCPlayer.AttrAirDragModifier = 1.0;
			GMCPlayer.AttrSafeFall = 3.0; GMCPlayer.AttrFallDamageMult = 1.0; GMCPlayer.AttrMiningEfficiency = 0.0;
			GMCPlayer.AttrBlockBreakSpeed = 1.0; GMCPlayer.AttrSubmergedMining = 0.2; GMCPlayer.AttrBlockRange = 4.5;
			GMCPlayer.AttrEntityRange = 3.0; GMCPlayer.AttrScale = 1.0; GMCPlayer.AttrAttackSpeed = 4.0;
		}
		// handleRespawn (:1255-1257): gui.setScreen(null) only when the open screen is the DeathScreen or its
		// TitleConfirmScreen — GMCDeathOpen covers both (the confirm screen replaces the death one, MCDeathScreen.cpp:113).
		// Closing here skips the controller's death-close block (MCUnrealPlayerController.cpp:5262-5281, gated on
		// GMCDeathOpen), so its respawn resets go here too; McLastRespawnPackets needs no update (re-armed at :5252).
		if (GMCDeathOpen)
		{
			GMCDeathOpen = false;
			GMCDeathCause.Reset(); GMCDeathCauseEvs.Reset(); GMCDeathScore = 0; // Q193/Q300: the cause and score of the death go with the screen
			MCHudResetState(); // HUD resets; server re-sends 0x6B/0x13 after respawn (MCUnrealPlayerController.cpp:5278)
		}
		GMCPlayer.bValid = false; // no movement until the server places the player
	}
	break;
	case MC264::PLAY_CB_SET_HEALTH:
	{
		// ClientboundSetHealthPacket: float health + VarInt food + float saturation
		// (no absorption field in the 26.4 wire format).
		const float Health = R.ReadFloat();
		const int32 Food = R.ReadVarInt();
		const float Saturation = R.ReadFloat();
		GMCHud.SetHealth(Health);
		GMCHudState.Food = Food;
		GMCHudState.Saturation = Saturation;
		GMCHudState.bHealthEverArrived = true;
		GMCHudState.bFoodEverArrived = true;
		UE_LOG(LogMCUnreal, Log, TEXT("HUD SET_HEALTH 0x6B health=%.1f food=%d saturation=%.1f (ceil=%d)"),
			Health, Food, Saturation, FMath::CeilToInt(Health));
	}
	break;
	case MC264::PLAY_CB_SET_EXPERIENCE:
	{
		// ClientboundSetExperiencePacket: float progress + VarInt level + VarInt total.
		const float Progress = R.ReadFloat();
		const int32 Level = R.ReadVarInt();
		const int32 Total = R.ReadVarInt();
		GMCHud.SetXp(GMCHudState.XpProgress, Progress);
		GMCHudState.XpProgress = Progress;
		GMCHudState.XpLevel = Level;
		GMCHudState.XpTotal = Total;
		GMCHudState.bXpEverArrived = true;
		UE_LOG(LogMCUnreal, Log, TEXT("HUD SET_EXPERIENCE 0x6A progress=%.3f level=%d total=%d"),
			Progress, Level, Total);
	}
	break;
	case MC264::PLAY_CB_SET_HELD_SLOT:
	{
		// ClientboundSetHeldSlotPacket (26.4 rename of SET_CARRIED_ITEM): single VarInt slot (0..8).
		const int32 Slot = R.ReadVarInt();
		if (Slot < 0 || Slot > 8) break; // Inventory.isHotbarSlot (ClientPacketListener.java:669)
		GMCHudState.SelectedSlot = Slot;
		GMCHudState.bSlotEverArrived = true;
		UE_LOG(LogMCUnreal, Log, TEXT("HUD SET_HELD_SLOT 0x6C slot=%d"), Slot);
	}
	break;
	case MC264::PLAY_CB_CUSTOM_CHAT_COMPLETIONS:
	{
		// ClientboundCustomChatCompletionsPacket.java:12-18: Action + VarInt count + STRING_UTF8 entries.
		// Action.STREAM_CODEC = ByteBufCodecs.enumCodec (VarInt via idMapper, :34-36), NOT a raw byte.
		const int32 Action = R.ReadVarInt(); // ADD=0 / REMOVE=1 / SET=2 (:30-32)
		const int32 Count = R.ReadVarInt();
		TArray<FString> Entries;
		if (Count > 0) Entries.Reserve(FMath::Min(Count, 1000000));
		for (int32 i = 0; i < Count; ++i) Entries.Add(R.ReadUtf());
		// ClientPacketListener.handleCustomChatCompletions (:1812-1815) -> ClientSuggestionContext.modifyCustomCompletions
		// (:200-212): ADD addAll / REMOVE remove each entry / SET clear + addAll (customCompletionSuggestions is a HashSet, :47).
		switch (Action)
		{
		case 0:
			for (const FString& E : Entries) if (!CustomChatCompletions.Contains(E)) CustomChatCompletions.Add(E);
			break;
		case 1:
			for (const FString& E : Entries) CustomChatCompletions.Remove(E);
			break;
		case 2:
			CustomChatCompletions.Empty();
			for (const FString& E : Entries) CustomChatCompletions.Add(E);
			break;
		default: break;
		}
		// customTabSuggestions (:71-79) merges these with onlinePlayerNames for Tab completion. The ported
		// FMCChat::Edited fills Suggest.Items from the tab list only, so feed the open suggestion list here:
		// append entries not yet present (HashSet semantics); Tips empty = no tooltip (Entry.tooltip, :65-66).
		if (GMCChatOpen)
		{
			FMCCommandSuggest& Sug = GMCHud.Chat.Suggest;
			for (const FString& E : CustomChatCompletions)
				if (!Sug.Items.Contains(E)) { Sug.Items.Add(E); Sug.Tips.AddDefaulted(); }
		}
		UE_LOG(LogMCUnreal, Log, TEXT("CHAT COMPLETIONS 0x18 action=%d count=%d total=%d"), Action, Count, CustomChatCompletions.Num());
	}
	break;
	case MC264::PLAY_CB_COOKIE_REQUEST:
		// Q244: CCPLI.handleRequestCookie (:226-229); play-phase response id (GameProtocols.java:90 -> 90-69 = 0x15).
		HandleCookieRequest(R, MC264::PLAY_SB_COOKIE_RESPONSE);
		break;
	case MC264::PLAY_CB_STORE_COOKIE:
		// Q244: CCPLI.handleStoreCookie (:231-234).
		HandleStoreCookie(R);
		break;
	case MC264::PLAY_CB_TRANSFER:
		// Q244: CCPLI.handleTransfer (:313-332) — the cross-server hop; disconnect.transfer + TRANSFER intent.
		HandleTransfer(R);
		break;
	case MC264::PLAY_CB_CUSTOM_PAYLOAD:
		// Q244: ClientboundCustomPayloadPacket (GameProtocols.java:166); only minecraft:brand is registered.
		HandleCustomPayloadBrand(R);
		break;
	case MC264::PLAY_CB_UPDATE_MOB_EFFECT:
	{
		// TASK-LANG2 item 4: ClientboundUpdateMobEffectPacket — VarInt entityId + VarInt effect
		// holder id + VarInt amplifier + VarInt duration + byte flags (AMBIENT/VISIBLE/SHOW_ICON/
		// BLEND). Parsed by the pure MCTooltip parser; only the local player's effects feed the HUD.
		int32 Off = R.Tell();
		int32 Eid = -1, EffId = -1, Amp = 0, Dur = 0;
		uint8 Flags = 0;
		if (MCLang_ParseUpdateMobEffect(R.RawPtr(), R.RawSize(), Off, Eid, EffId, Amp, Dur, Flags))
		{
			R.Skip(Off - R.Tell());
			if (Eid == JoinGamePlayerId)
			{
				MCLang_ApplyEffect(EffId, Amp, Dur, Flags);
				MC_SetVisionEffect(EffId, Dur);
				UE_LOG(LogMCUnreal, Log, TEXT("LANG UPDATE_MOB_EFFECT 0x88 eid=%d eff=%d amp=%d dur=%d flags=%02x"),
					Eid, EffId, Amp, Dur, Flags);
			}
		}
	}
	break;
	case MC264::PLAY_CB_REMOVE_MOB_EFFECT:
	{
		// ClientboundRemoveMobEffectPacket — VarInt entityId + VarInt effect id.
		int32 Off = R.Tell();
		int32 Eid = -1, EffId = -1;
		if (MCLang_ParseRemoveMobEffect(R.RawPtr(), R.RawSize(), Off, Eid, EffId))
		{
			R.Skip(Off - R.Tell());
			if (Eid == JoinGamePlayerId)
			{
				MCLang_RemoveEffect(EffId);
				MC_SetVisionEffect(EffId, 0);
				UE_LOG(LogMCUnreal, Log, TEXT("LANG REMOVE_MOB_EFFECT 0x50 eid=%d eff=%d"), Eid, EffId);
			}
		}
	}
	break;
	case 0x54:
	{
		// Q307 item 2: ClientboundPostEffectsPacket — GameProtocols.java:225 addPacket order ->
		// id 225-141 = 84 = 0x54 (cross-checked: PLAY_CB_RESPAWN 0x55 = :226). Wire: VarInt count +
		// Identifier strings (ClientboundPostEffectsPacket.java:12-14). CCPLI.handlePostEffects
		// (:203-210) -> player.setActivePostEffects (LocalPlayer.java:1292-1295). MCProtocol.h is
		// not in this card's WRITE list, so the literal id stands in for the enum entry.
		const int32 PeCount = R.ReadVarInt();
		TArray<FString> PeIds;
		PeIds.Reserve(FMath::Clamp(PeCount, 0, R.Remaining()));
		for (int32 PeI = 0; PeI < PeCount; ++PeI) PeIds.Add(R.ReadUtf());
		MCPostEffects::SetActive(PeIds);
		UE_LOG(LogMCUnreal, Log, TEXT("POST_EFFECTS 0x54: %d active"), PeCount);
	}
	break;
	case 0x89:
	{
		// Q103: ClientboundUpdateRecipesPacket — GameProtocols.java:278 addPacket order →
		// id 278-141 = 137 = 0x89 (cross-checked: PLAY_CB_UPDATE_MOB_EFFECT 0x88 = :277,
		// MCProtocol.h:315). MCProtocol.h is not in this card's WRITE list, so the literal
		// id stands in for the enum entry.
		MCMenu_ReadPropertySets(R); // a copy of the reader: what the slots of furnace, brewing stand and smithing table take
		FMCRecipeSync::Read(R);
		UE_LOG(LogMCUnreal, Log, TEXT("RECIPES 0x89: %d stonecutter entries synced"), FMCRecipeSync::StonecutterEntries().Num());
	}
	break;
	case 0x8A:
		// Q176: ClientboundUpdateTagsPacket in play — GameProtocols.java:279 addPacket order ->
		// id 279-141 = 138 = 0x8A (recipes 0x89 = :278, MOB_EFFECT 0x88 = :277); handled by
		// ClientPacketListener.handleUpdateTags (ClientPacketListener.java:1707-1711).
		GMCTags.Read(R);
		UE_LOG(LogMCUnreal, Log, TEXT("TAGS play: %d registries synced"), GMCTags.Registries.Num());
		break;
	case MCPacketClientboundTestInstanceBlockStatus:
	{
		// Q200: ClientboundTestInstanceBlockStatus — GameProtocols.java:271 addPacket order -> id 271-141 = 130 = 0x82
		// (MCTestBlockScreens.h:20; cross-checked UPDATE_TAGS 0x8A = :279). Body: one named-root NBT tag (the status
		// Component, CTIBS:15) + optional Vec3i (3 VAR_INT). handleTestInstanceBlockStatus (c264
		// ClientPacketListener.java:2326-2331): setStatus only while the test instance screen is open.
		FNbtTag StatusTag; bool bHasSize = false; FIntVector Size(0, 0, 0);
		if (FMCTestInstanceBlockScreen::ReadStatus(R, StatusTag, bHasSize, Size))
			GMCGameScreens.TestInstanceStatus(MCHud_Text(StatusTag), bHasSize, Size.X, Size.Y, Size.Z);
		break;
	}
	case 0x8D:
		// Q244: ClientboundServerLinksPacket body moved to ReadServerLinksBody (same codec in configuration).
		ReadServerLinksBody(R);
		break;
	case 0x4C:
		// Q133: ClientboundRecipeBookAddPacket — GameProtocols.java:217, 217-141 = 76 = 0x4C.
		FMCRecipeBook::ReadAdd(R, &Registries, MCBook_Text);
		break;
	case 0x4D:
		// Q133: ClientboundRecipeBookRemovePacket — GameProtocols.java:218 = 0x4D.
		FMCRecipeBook::ReadRemove(R);
		break;
	case 0x4E:
		// Q133: ClientboundRecipeBookSettingsPacket — GameProtocols.java:219 = 0x4E.
		FMCRecipeBook::ReadSettings(R);
		break;
	case 0x41:
	{
		// Q133: ClientboundPlaceGhostRecipePacket — GameProtocols.java:206, 206-141 = 65 = 0x41.
		FMCRecipeBook::ReadGhost(R, &Registries, MCBook_Text);
		// ClientPacketListener.java:2230-2235: containerId match + the open screen is a
		// RecipeUpdateListener -> fillGhostRecipe. MCScreen_HasBook = an AbstractRecipeBookScreen kind.
		const FMCRecipeBookEntry* GEntry = FMCRecipeBook::GhostFor(GMCScr.ContainerId);
		if (GEntry && MCScreen_HasBook(GMCScr.Kind))
		{
			// Slot positions in the open screen (MCScreen.cpp:234, screen-local coords): inventory result
			// 0 + 2x2 grid 1-4 (InventoryScreen.java:37-40); crafting result 0 + 3x3 grid 1-9
			// (CraftingScreen.java:30-34); furnace family result 2 + inputs 0,1 (FRBC:43-48).
			int32 ResSlot = 0, InStart = 1, InCount = 4;
			if (GMCScr.Kind == MC_SCR_CRAFTING) InCount = 9;
			else if (GMCScr.Kind == MC_SCR_FURNACE || GMCScr.Kind == MC_SCR_BLAST_FURNACE || GMCScr.Kind == MC_SCR_SMOKER) { ResSlot = 2; InStart = 0; InCount = 2; }
			int32 Rx = 0, Ry = 0;
			TArray<FIntPoint> InXY;
			if (MCScreen_SlotGeom(ResSlot, Rx, Ry))
			{
				for (int32 i = 0; i < InCount; ++i) { int32 SX = 0, SY = 0; if (MCScreen_SlotGeom(InStart + i, SX, SY)) InXY.Add(FIntPoint(SX, SY)); }
				GMCScr.Book.FillGhosts(Rx, Ry, InXY);
			}
		}
	}
	break;
	case 0x34:
	{
		// Q306 item 5: ClientboundLowDiskSpaceWarningPacket — GameProtocols.java:193 -> id 193-141 = 52 = 0x34;
		// unit body (ClientboundLowDiskSpaceWarningPacket.java STREAM_CODEC). handleLowDiskSpaceWarning
		// (ClientPacketListener.java:2366-2368) -> Minecraft.sendLowDiskSpaceWarning (:1575-1577) ->
		// SystemToast.onLowDiskSpace (SystemToast.java:168-175), displayTime 10000 (:203).
		// SystemToast.onLowDiskSpace (SystemToast.java:168-175): addOrUpdate with LOW_DISK_SPACE, displayTime 10000 (:203)
		GMCHud.Toasts.AddSystemToast(MCToastId::LowDiskSpace, MCPlainText(MCLang(TEXT("chunk.toast.lowDiskSpace"))), MCPlainText(MCLang(TEXT("chunk.toast.lowDiskSpace.description"))), 10000.0);
	}
	break;
	case 0x3F:
	{
		// Q306 item 6: ClientboundPingPacket — GameProtocols.java:204 -> id 204-141 = 63 = 0x3F; body = readInt id,
		// fixed 4 bytes (ClientboundPingPacket.java STREAM_CODEC). handlePing (CCPLI.java:160-163) answers with
		// ServerboundPongPacket(id): wire id 0x2D = entry 45 counting addPacket from GameProtocols.java:63
		// (:114; cross-checked PING_REQUEST :107 -> 38 = 0x26 = PLAY_SB_PING_REQUEST) + writeInt fixed 4 bytes
		// (ServerboundPongPacket.java:20-22).
		const int32 PingId = R.ReadInt();
		FMCWriter W;
		W.WriteVarInt(0x2D);
		W.WriteInt(PingId);
		SendFramed(MoveTemp(W.Data));
	}
	break;
	case 0x40:
	{
		// Q306 item 7: ClientboundPongResponsePacket — GameProtocols.java:205 -> id 205-141 = 64 = 0x40;
		// body = readLong time (ClientboundPongResponsePacket.java STREAM_CODEC). handlePongResponse
		// (ClientPacketListener.java:2322-2324) -> PingDebugMonitor.onPongReceived (PingDebugMonitor.java:21-23):
		// delayTimer.logSample(Util.getMillis() - packet.time()).
		const int64 TimeMs = R.ReadLong();
		const int64 NowMs = (int64)(FPlatformTime::Seconds() * 1000.0); // Util.getMillis() stand-in (MCServerPinger.cpp:50 pattern)
		PingRttMs = (double)(NowMs - TimeMs);
	}
	break;
	case 0x59:
	{
		// Q306 item 13: ClientboundServerDataPacket — GameProtocols.java:230 -> id 230-141 = 89 = 0x59.
		// Codec (ClientboundServerDataPacket.java:13-19): motd Component (TRUSTED_CONTEXT_FREE_STREAM_CODEC =
		// unnamed-root NBT) + optional byte[] icon (bool present + VarInt length + bytes).
		// handleServerData (ClientPacketListener.java:1803-1810): serverData != null (a saved entry for this
		// address; null = console join, skipped) -> motd = packet.motd() (:1806), icon via validateIcon
		// (ServerData.java:124-136: PNG width/height <= 1024 else dropped), ServerList.saveSingleServer (:1808).
		FNbtTag MotdTag;
		if (!FMCNbt_ReadTag(R, MotdTag, true)) break;
		if (R.ReadBool())
		{
			const int32 IconLen = FMath::Max(0, R.ReadVarInt());
			const TArray<uint8> Icon = R.ReadBytes(IconLen);
			// ServerData.validateIcon (ServerData.java:124-136): PngInfo.fromBytes, kept when width and height
			// <= 1024. IHDR is the first chunk: magic at 0-7, width BE at 16-19, height BE at 20-23.
			// FMCServerEntry has no icon field (MCMainMenu.h:82-98, not in this card's WRITE list), so the validated
			// bytes have nowhere to persist; the saved-list icon stays the ping one (MCMainMenu.cpp:1271).
			bool bIconOk = Icon.Num() >= 24 && Icon[1] == 'P' && Icon[2] == 'N' && Icon[3] == 'G';
			if (bIconOk)
			{
				const uint32 IconW = ((uint32)Icon[16] << 24) | ((uint32)Icon[17] << 16) | ((uint32)Icon[18] << 8) | Icon[19];
				const uint32 IconH = ((uint32)Icon[20] << 24) | ((uint32)Icon[21] << 16) | ((uint32)Icon[22] << 8) | Icon[23];
				bIconOk = IconW <= 1024 && IconH <= 1024;
			}
			UE_LOG(LogMCUnreal, Log, TEXT("SERVER DATA 0x59: icon %d bytes %s"), Icon.Num(), bIconOk ? TEXT("valid") : TEXT("dropped (ServerData.java:124-136)"));
		}
		for (FMCServerEntry& E : GMCServerList)
		{
			if (E.Host == ServerHost && E.Port == ServerPort)
			{
				E.Motd = MCTextString(MCHud_Text(MotdTag)); // serverData.motd = packet.motd() (:1806); §-coded like the ping path (MCMainMenu.cpp:1274)
				MCMenu_SaveServerList();                     // ServerList.saveSingleServer (:1808), same bookkeeping as ResolveCodeOfConduct (:648)
				break;
			}
		}
	}
	break;
	case 0x61:
	{
		// Q306 item 3: ClientboundSetChunkCacheCenterPacket — GameProtocols.java:238 -> id 238-141 = 97 = 0x61
		// (PLAY_CB_SET_CHUNK_CACHE_CENTER, MCProtocol.h:302). Codec: VarInt x + VarInt z, chunk coords
		// (ClientboundSetChunkCacheCenterPacket.java). handleSetChunkCacheCenter (ClientPacketListener.java:2284-2287):
		// level.getChunkSource().updateViewCenter(x, z); P has no ChunkSource, the connection stores the center.
		ChunkCacheCenterX = R.ReadVarInt();
		ChunkCacheCenterZ = R.ReadVarInt();
	}
	break;
	case 0x8B:
	{
		// Q306 item 4: ClientboundProjectilePowerPacket — GameProtocols.java:280 -> id 280-141 = 139 = 0x8B.
		// Codec (ClientboundProjectilePowerPacket.java:20-23): VarInt id + double accelerationPower.
		// handleProjectilePowerPacket (ClientPacketListener.java:2302-2307): an AbstractHurtingProjectile at that
		// id gets accelerationPower = the packet value (default 0.1, AbstractHurtingProjectile.java:24).
		const int32 Eid = R.ReadVarInt();
		const double Power = R.ReadDouble();
		if (FMCEntityRecord* E = EntityStore.Find(Eid)) E->AccelerationPower = Power;
	}
	break;
	case 0x8C:
		// Q306 item 14: ClientboundCustomReportDetailsPacket — GameProtocols.java:281 -> id 281-141 = 140 = 0x8C;
		// body parsed by MCConnection_ReadCustomReportDetails (same CCPLI handler as the config phase).
		MCConnection_ReadCustomReportDetails(this, R);
		break;
	// Debug values and the game test highlight (GameProtocols.java:168-171, 183: ids 0x1B-0x1E, 0x2A; ClientPacketListener.java:2338-2364), stored in Net/MCDebugValues.h.
	case 0x1B: GMCDebugValues.ReadBlock(R, FMCEnvironment::Get().GetGameTime()); break;
	case 0x1C: GMCDebugValues.ReadChunk(R, FMCEnvironment::Get().GetGameTime()); break;
	case 0x1D: { const int32 Eid = R.ReadVarInt(); if (EntityStore.Find(Eid)) GMCDebugValues.ReadEntity(R, Eid, FMCEnvironment::Get().GetGameTime()); } break; // unknown entity: ignored (:2351)
	case 0x1E: GMCDebugValues.ReadEvent(R, FMCEnvironment::Get().GetGameTime()); break;
	case 0x2A: { const FIntVector Abs = MCDebug_Pos(R); const FIntVector Rel = MCDebug_Pos(R); GMCGameTestHighlights.Highlight(Abs, Rel); } break;
	default:
		// Every clientbound play id of GameProtocols.java is handled above or in GMCHud.Packet; anything else is not a 26.4 packet.
		break;
	}
}

static TMap<FString, TArray<FString>> GRegistryNames;
int32 MCEntity_RegistryNum(const TCHAR* Registry) { const TArray<FString>* R = GRegistryNames.Find(Registry); return R ? R->Num() : 0; }
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id) { if (Id <= -2) return MCReg_DirectName(Registry, Id); const TArray<FString>* R = GRegistryNames.Find(Registry); return R && R->IsValidIndex(Id) ? (*R)[Id] : FString(); }

// CommonPlayerSpawnInfo, shared by login and respawn.
void UMCConnection::ReadSpawnInfo(FMCReader& R)
{
	if (bRegistriesNew) { bRegistriesNew = false; FMCEnvironment::Get().SyncRegistries(Registries); MCReg_Sync(Registries); }
	if (const TArray<TPair<FString, FNbtTag>>* Bio = Registries.Find(TEXT("minecraft:worldgen/biome"))) { TArray<FString> Order; for (const auto& B : *Bio) Order.Add(B.Key); MCBiomeColors_Build(Order); }
	GRegistryNames.Reset(); for (const auto& KV : Registries) { TArray<FString>& N = GRegistryNames.Add(KV.Key); for (const auto& E : KV.Value) N.Add(E.Key); }
	const int32 TypeId = R.ReadVarInt(); // dimension_type holder id, in the order the server synced the registry
	const TArray<TPair<FString, FNbtTag>>* Types = Registries.Find(TEXT("minecraft:dimension_type"));
	JoinGameSpawnDimension = R.ReadUtf();
	FMCEnvironment::Get().SetDimensionType(Types && Types->IsValidIndex(TypeId) ? (*Types)[TypeId].Key : FString(TEXT("minecraft:overworld")), JoinGameSpawnDimension);
	JoinGameGameType = (uint8)R.ReadVarInt();
	GMCPlayer.bSpectator = JoinGameGameType == 3; bInstabuild = JoinGameGameType == MC264::GT_CREATIVE; // setLocalMode -> updatePlayerAbilities; the abilities packet follows
	JoinGamePrevType = R.ReadVarInt() - 1; // previous game type, OPTIONAL_VAR_INT: one number, 0 = none, else the mode + 1
	FMCEnvironment::Get().bFlatWorld = R.ReadBool(); // ClientLevelData.isFlat: the dark near the bottom of the world begins 1 block above it, not 32
	GMCHand.Recovery = FMCHand::FTarget(); if (R.ReadBool()) { GMCHand.Recovery.Dim = R.ReadUtf(); GMCHand.Recovery.Pos = MC_UnpackPos(R.ReadLong()); GMCHand.Recovery.bSet = true; } // last death location
	GMCHand.Dim = JoinGameSpawnDimension;
	PortalCooldown = R.ReadVarInt();  // CommonPlayerSpawnInfo.portalCooldown (CommonPlayerSpawnInfo.java:38-39) -> newPlayer.setPortalCooldown (ClientPacketListener.handleRespawn :1252)
	JoinGameSeaLevel = R.ReadVarInt();
	UE_LOG(LogMCNoise, Log, TEXT("SPAWNINFO %s mode %d before %d flat %d death %s %s sea %d, %d bytes left"), *JoinGameSpawnDimension, JoinGameGameType, JoinGamePrevType, FMCEnvironment::Get().bFlatWorld ? 1 : 0, *GMCHand.Recovery.Dim, *GMCHand.Recovery.Pos.ToString(), JoinGameSeaLevel, R.Remaining());
}

void UMCConnection::OnJoinGame(FMCReader& R)
{
	// P6M: fresh world = fresh chat (vanilla ChatComponent history is per-client-session;
	// the signature cache replica resets with it).
	GMCHud.Reset(false);

	// ClientboundLoginPacket (JoinGame), 26.4 layout:
	JoinGamePlayerId = R.ReadInt();
	const bool bHardcore = R.ReadBool();
	const int32 LevelCount = R.ReadVarInt();
	JoinGameSpawnDimension = TEXT("minecraft:overworld");
	for (int32 i = 0; i < LevelCount; ++i)
	{
		const FString LevelId = R.ReadUtf();
		if (LevelId.Contains(TEXT("overworld"))) JoinGameSpawnDimension = LevelId;
	}
	const int32 MaxPlayers = R.ReadVarInt();
	JoinGameChunkRadius = R.ReadVarInt();
	JoinGameSimulationDistance = R.ReadVarInt();
	const bool bReducedDebug = R.ReadBool();
	const bool bShowDeathScreen = R.ReadBool(); GMCShowDeathScreen = bShowDeathScreen; // ClientPacketListener.java:496
	const bool bLimitedCrafting = R.ReadBool(); GMCDoLimitedCrafting = bLimitedCrafting; // ClientPacketListener.java:497 player.setDoLimitedCrafting(packet.doLimitedCrafting())

	ReadSpawnInfo(R);
	const bool bOnlineMode = R.ReadBool();
	const bool bSecureChat = R.ReadBool();
	GMCHud.bHardcore = bHardcore; GMCDeathHardcore = bHardcore; // death screen title/label pick (DeathScreen.java:34,46)
	GMCHud.bOnline = bOnlineMode; GMCHud.bReducedDebug = bReducedDebug; GMCSignedChat.Login(*this, bOnlineMode, bSecureChat); GMCServerDebug.Reset();

	// Q306 item 17: ClientPacketListener.handleLogin (:514-518)
	// when a saved server-list entry exists (serverData != null; null = console join) and the warning has not shown yet
	// on this listener and the server does not enforce secure chat -> UNSECURE_SERVER_WARNING SystemToast
	// (SystemToast.java:206 displayTime 10000L; title/message keys ClientPacketListener.java:351-352).
	if (!bSeenInsecureChatWarning && !GMCSignedChat.bEnforced)
	{
		bool bHasServerEntry = false;
		for (const FMCServerEntry& SE : GMCServerList) if (SE.Host == ServerHost && SE.Port == ServerPort) { bHasServerEntry = true; break; }
		if (bHasServerEntry)
		{
			// ClientPacketListener.java:516 ClientPacketListener.java:516-517, SystemToast.java:206
			GMCHud.Toasts.AddSystemToast(MCToastId::UnsecureServerWarning, MCPlainText(MCLang(TEXT("multiplayer.unsecureserver.toast.title"))), MCPlainText(MCLang(TEXT("multiplayer.unsecureserver.toast"))), 10000.0);
			bSeenInsecureChatWarning = true; // ClientPacketListener.java:518
		}
	}

	UE_LOG(LogMCUnreal, Log, TEXT("=== JOIN GAME ==="));
	UE_LOG(LogMCUnreal, Log, TEXT("playerId=%d hardcore=%d levels=%d maxPlayers=%d"), JoinGamePlayerId, bHardcore, LevelCount, MaxPlayers);
	UE_LOG(LogMCUnreal, Log, TEXT("chunkRadius=%d simDistance=%d reducedDebug=%d deathScreen=%d limitedCrafting=%d"),
		JoinGameChunkRadius, JoinGameSimulationDistance, bReducedDebug, bShowDeathScreen, bLimitedCrafting);
	UE_LOG(LogMCUnreal, Log, TEXT("dimension=%s gameType=%d seaLevel=%d online=%d secureChat=%d"), *JoinGameSpawnDimension, JoinGameGameType, JoinGameSeaLevel, bOnlineMode, bSecureChat);

	OnJoinedGame.Broadcast(FString::Printf(TEXT("Joined %s as %s (gamemode %d)"), *JoinGameSpawnDimension, *Username, JoinGameGameType));

	// Play-state handshake: Java does NOT send ServerboundPlayerLoadedPacket here — handleLogin (:485) only
	// setClientLoaded(false); the packet goes out from notifyPlayerLoaded (CPL:2597-2601) when the level load
	// completes (MCGameScreens.cpp TickLevelLoad closes the loading screen). ChunkBatchReceived keeps its
	// immediate send (Paper backstop). The server streams chunks anyway: clientLoadedTimeoutTimer is 0 at join
	// (ServerGamePacketListenerImpl.java:2266-2268 hasClientLoaded true without the packet).
	GMCLevelLoadClientLoaded = false; // handleLogin (:485) setClientLoaded(false)
	SendChunkBatchReceived(ChunkBatchDesired()); // calculator default 7000000/2000000 = 3.5 (ChunkBatchSizeCalculator.java:8, :26-28); Java sends only on FINISHED (:2315), this is our Paper backstop value
	UE_LOG(LogMCUnreal, Log, TEXT("Armed PlayerLoaded (goes out when the level load completes) + sent ChunkBatchReceived(%.1f/tick)"), ChunkBatchDesired());

	// Q205 gap 2: rules applied on the create world page (GMCMenuGameRulesApplied, CreateWorldScreen.java:726-727) go to
	// the server once after the first join of the new world — ServerboundSetGameRulePacket body (MCGameRulePackets.h:23-25),
	// same packet as the in-world overlay (MCGameScreens.cpp:148-150). The map is emptied after the send.
	if (!GMCMenuGameRulesApplied.IsEmpty())
	{
		const int32 RuleCount = GMCMenuGameRulesApplied.Num();
		FMCWriter RuleW;
		MCGameRules_Write(RuleW, GMCMenuGameRulesApplied);
		SendPlayPacket(GMC_SET_GAME_RULE_PACKET, RuleW.Data);
		GMCMenuGameRulesApplied.Reset(); // sent once per created world
		UE_LOG(LogMCUnreal, Log, TEXT("Q205: sent %d create-screen game rules after join"), RuleCount);
	}
}

// ---------- play-state sends ----------

void UMCConnection::SendPlayPacket(uint8 PacketId, const TArray<uint8>& Body)
{
	FMCWriter W;
	W.WriteVarInt(PacketId);
	W.Data.Append(Body);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendConfigPacket(uint8 PacketId, const TArray<uint8>& Body)
{
	FMCWriter W;
	W.WriteVarInt(PacketId);
	W.Data.Append(Body);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendLoginPacket(uint8 PacketId, const TArray<uint8>& Body)
{
	FMCWriter W;
	W.WriteVarInt(PacketId);
	W.Data.Append(Body);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendPlayerLoaded()
{
	// ServerboundPlayerLoadedPacket: unit (empty body), signals the client is ready for chunks
	SendPlayPacket(MC264::PLAY_SB_PLAYER_LOADED, TArray<uint8>());
}

void UMCConnection::SendPingRequest(int64 Time)
{
	// ServerboundPingRequestPacket: [long time] (m264 ServerboundPingRequestPacket STREAM_CODEC)
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_PING_REQUEST);
	W.WriteLong(Time);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendClientCommand(int32 ActionOrdinal)
{
	// ServerboundClientCommandPacket: [varint action] (m264 ServerboundClientCommandPacket write():
	//
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_CLIENT_COMMAND);
	W.WriteVarInt(ActionOrdinal);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendChunkBatchReceived(float DesiredChunksPerTick)
{
	// ServerboundChunkBatchReceivedPacket: [float desiredChunksPerTick]
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_CHUNK_BATCH_RECEIVED);
	W.WriteFloat(DesiredChunksPerTick);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX ServerboundChunkBatchReceived(%.1f)"), DesiredChunksPerTick);
}

void UMCConnection::SendAcceptTeleportation(int32 TeleportId, double X, double Y, double Z, float Yaw, float Pitch)
{
	// ServerboundAcceptTeleportationPacket: [id varint][x,y,z doubles][yRot,xRot floats]
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_ACCEPT_TELEPORTATION);
	W.WriteVarInt(TeleportId);
	W.WriteDouble(X);
	W.WriteDouble(Y);
	W.WriteDouble(Z);
	W.WriteFloat(Yaw);
	W.WriteFloat(Pitch);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendMovePlayerPosRot(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_MOVE_PLAYER_POS_ROT);
	W.WriteDouble(X);
	W.WriteDouble(Y);
	W.WriteDouble(Z);
	W.WriteFloat(Yaw);
	W.WriteFloat(Pitch);
	W.WriteByte(uint8((bOnGround ? 1 : 0) | (bClientHorizontalCollision ? 2 : 0))); // packFlags
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendMovePlayerPos(double X, double Y, double Z, bool bOnGround)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_MOVE_PLAYER_POS);
	W.WriteDouble(X);
	W.WriteDouble(Y);
	W.WriteDouble(Z);
	W.WriteByte(uint8((bOnGround ? 1 : 0) | (bClientHorizontalCollision ? 2 : 0))); // packFlags
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendMovePlayerRot(float Yaw, float Pitch, bool bOnGround)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_MOVE_PLAYER_ROT);
	W.WriteFloat(Yaw);
	W.WriteFloat(Pitch);
	W.WriteByte(uint8((bOnGround ? 1 : 0) | (bClientHorizontalCollision ? 2 : 0))); // packFlags
	SendFramed(MoveTemp(W.Data));
}

// ServerboundMovePlayerPacket.StatusOnly (0x21): [flags byte]. packFlags (m264
// ServerboundMovePlayerPacket.java :22-33): bit0 onGround, bit1 horizontalCollision.
void UMCConnection::SendMovePlayerStatusOnly(bool bOnGround, bool bHorizontalCollision)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_MOVE_PLAYER_STATUS_ONLY);
	W.WriteByte(uint8((bOnGround ? 1 : 0) | (bHorizontalCollision ? 2 : 0)));
	SendFramed(MoveTemp(W.Data));
}

// m264 BlockPos wire format: ONE packed long. FriendlyByteBuf.writeBlockPos (:296-303) =
// writeLong(pos.asLong()); BlockPos.asLong (:105-110) with constants (:47-54):
// PACKED_HORIZONTAL_LENGTH = 1 + log2(smallestEncompassingPowerOfTwo(30000000)) = 26,
// PACKED_Y_LENGTH = 64 - 2*26 = 12, Z_OFFSET = 12, X_OFFSET = 38:
//   (x & 0x3FFFFFF) << 38 | (y & 0xFFF) | (z & 0x3FFFFFF) << 12
// Mirror of FMCReader::UnpackBlockPos (MCBuffer.h:203-213). SESSION-9 FIX: was 3x int (12 bytes);
// Paper 26.4 rejected player_action with DecoderException "found 4 bytes extra" (12-8=4) at
// 10:29:13 UTC, kicking the client mid-break.
static int64 FMC_PackBlockPos(int32 X, int32 Y, int32 Z)
{
	return ((int64)X & 0x3FFFFFFLL) << 38 | ((int64)Y & 0xFFFLL) | ((int64)Z & 0x3FFFFFFLL) << 12;
}

// ServerboundPlayerActionPacket (m264, ServerboundPlayerActionPacket.java:37-42):
// writeEnum(Action) = writeVarInt(ordinal) (FriendlyByteBuf.java:376-378; ordinals 0-8 -> single
// byte, WriteByte is wire-identical) + writeBlockPos (packed long, see FMC_PackBlockPos above) +
// writeByte(direction.get3DDataValue()) (RAW byte, :40) + writeVarInt(sequence) (:41).
// Sequence: c264 MultiPlayerGameMode.startPredicting (:285-291) increments currentSequenceNr
// and the packet carries the NEW value; server acks with BLOCK_CHANGED_ACK (ServerGamePacketListenerImpl
// handlePlayerAction :1367-1368 ackBlockChangesUpTo(sequence)).
void UMCConnection::SendPlayerAction(uint8 Action, int32 PosX, int32 PosY, int32 PosZ, int8 Face, int32 Sequence)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_PLAYER_ACTION);
	W.WriteByte(Action);
	W.WriteLong(FMC_PackBlockPos(PosX, PosY, PosZ));
	W.WriteByte(Face);
	W.WriteVarInt(Sequence);
	SendFramed(MoveTemp(W.Data));
}

// ServerboundUseItemOnPacket (m264, ServerboundUseItemOnPacket.java:11-20): InteractionHand
// (ByteBufCodecs.idMapper -> VAR_INT of id, ByteBufCodecs.java:623-635; MAIN_HAND=0/OFF_HAND=1 ->
// single byte, WriteByte wire-identical) + BlockHitResult (BlockHitResult.java:21-31): BlockPos
// PACKED LONG (:23, see FMC_PackBlockPos), Direction idMapper VAR_INT (:24; faces 0-5 -> single
// byte), cursor 3x float location-blockPos (:26-28), inside bool (:29), worldBorderHit bool (:30),
// then VAR_INT sequence (ServerboundUseItemOnPacket.java:17-18).
// c264 MultiPlayerGameMode.useItemOn (:315-327) startPredicting + packet(hand, hit, seq).
// SESSION-9 FIX: pos was 3x int; same 4-byte-extra class of bug as player_action.
void UMCConnection::SendUseItemsOn(int32 PosX, int32 PosY, int32 PosZ, int8 Face, uint8 Hand,
	float CursorX, float CursorY, float CursorZ, bool bInside, bool bWorldBorderHit, int32 Sequence)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_USE_ITEM_ON);
	W.WriteByte(Hand);
	W.WriteLong(FMC_PackBlockPos(PosX, PosY, PosZ));
	W.WriteByte(Face);
	W.WriteFloat(CursorX);
	W.WriteFloat(CursorY);
	W.WriteFloat(CursorZ);
	W.WriteBool(bInside);
	W.WriteBool(bWorldBorderHit);
	W.WriteVarInt(Sequence);
	// P5INV GI2 diag: raw wire dump of ServerboundUseItemOn (packed pos long must be BE).
	{
		FString Hex;
		for (int32 i = 0; i < W.Data.Num() && i < 40; ++i)
			Hex += FString::Printf(TEXT("%02X "), W.Data[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("INV useon TX 0x42 bytes: %s"), *Hex);
	}
	SendFramed(MoveTemp(W.Data));
}

// ServerboundPunchPacket (26.4 replaced swing): empty unit packet, id 0x2E.
// Sent by vanilla at Minecraft.java:1747 (continueDestroyBlock completion) and :1826 (startAttack).
void UMCConnection::SendPunch()
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_PUNCH);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("PUNCH sent (ServerboundPunchPacket 0x2E empty unit)"));
}

// --- TASK-COMBAT senders (JOB 2/3) ---

// ServerboundAttackPacket (SB 0x01): [varint entityId] only (m264 ServerboundAttackPacket.java
// record(int entityId)). Sent by c264 MultiPlayerGameMode.attack (:430-438) right before the
// damage/knockback prediction; server handleAttack (ServerGamePacketListenerImpl.java:1849-1875)
// gate: entity within isWithinAttackRange(..., 3.0) (:1858).
void UMCConnection::SendAttack(int32 Eid)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_ATTACK);
	W.WriteVarInt(Eid);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("COMBAT TX ATTACK 0x01 eid=%d"), Eid);
}

// LpVec3 write — exact transcription of m264 net/minecraft/network/LpVec3.java (:8-18 constants,
// :41-63 write, :65-67 sanitize, :69-71 pack). Quantized 3-axis vector: chessboardLength =
// max(|x|,|y|,|z|); if < ABS_MIN (3.051944088384301E-5) a single 0 byte; else scale =
// ceilLong(chessboardLength), isPartial = (scale & 3) != scale, markers = isPartial ? (scale&3)|4
// : scale; buffer = markers | pack(x)<<3 | pack(y)<<18 | pack(z)<<33 where pack(v) =
// round((v/scale*0.5+0.5)*32766) (DATA_BITS 15, MAX_QUANTIZED 32766.0, SCALE_BITS 2,
// CONTINUATION_FLAG 4). Bytes: buffer&0xFF, (buffer>>8)&0xFF, (int)(buffer>>16) BE; if
// isPartial, VarInt(scale>>2) follows. X_OFFSET 3 / Y_OFFSET 18 / Z_OFFSET 33 (:14-16).
static void MCLpVec3Write(FMCWriter& W, double X, double Y, double Z)
{
	auto Sanitize = [](double V) {
		if (FMath::IsNaN(V)) return 0.0;
		return FMath::Clamp(V, -1.7179869183E10, 1.7179869183E10); // ABS_MAX (:12)
	};
	X = Sanitize(X); Y = Sanitize(Y); Z = Sanitize(Z);
	const double ChessboardLength = FMath::Max(FMath::Abs(X), FMath::Max(FMath::Abs(Y), FMath::Abs(Z)));
	if (ChessboardLength < 3.051944088384301E-5)
	{
		W.WriteByte(0);
		return;
	}
	const int64 Scale = (int64)FMath::CeilToDouble(ChessboardLength);
	const bool bIsPartial = (Scale & 3) != Scale;
	const int64 Markers = bIsPartial ? (Scale & 3) | 4 : Scale;
	auto Pack = [](double V, double ScaleD) -> int64 {
		return (int64)FMath::RoundToDouble((V / ScaleD * 0.5 + 0.5) * 32766.0);
	};
	const double ScaleD = (double)Scale;
	const int64 Buffer = Markers
		| (Pack(X, ScaleD) << 3)
		| (Pack(Y, ScaleD) << 18)
		| (Pack(Z, ScaleD) << 33);
	W.WriteByte((int8)(Buffer & 0xFF));
	W.WriteByte((int8)((Buffer >> 8) & 0xFF));
	W.WriteUInt((uint32)(Buffer >> 16));
	if (bIsPartial) W.WriteVarInt((int32)(Scale >> 2));
}

// ServerboundInteractPacket (SB 0x1A): [varint entityId][varint hand][LpVec3 location (relative
// to entity pos)][bool usingSecondaryAction=shift]. Hand enumCodec = VAR_INT ordinal
// (InteractionHand.java:10-13). Location = interact hit location - entity position
// (c264 MultiPlayerGameMode.interact :448-452). Server handleInteract
// (ServerGamePacketListenerImpl.java:1879-1895): range gate 3.0 (:1887).
void UMCConnection::SendInteract(int32 Eid, uint8 Hand, double RelX, double RelY, double RelZ, bool bShift)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_INTERACT);
	W.WriteVarInt(Eid);
	W.WriteVarInt((int32)Hand);
	MCLpVec3Write(W, RelX, RelY, RelZ);
	W.WriteBool(bShift);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("COMBAT TX INTERACT 0x1A eid=%d hand=%d loc=(%.3f,%.3f,%.3f) shift=%d"),
		Eid, (int32)Hand, RelX, RelY, RelZ, bShift ? 1 : 0);
}

// ServerboundUseItemPacket (SB 0x43): [varint hand][varint sequence][float yRot][float xRot]
// (m264 ServerboundUseItemPacket.java codec order; c264 MultiPlayerGameMode.useItem :388 builds
// packet(hand, sequence, player.getYRot(), player.getXRot()); sequence = startPredicting value,
// MultiPlayerGameMode.java:285-291). Server handleUseItem (ServerGamePacketListenerImpl
// :1795-1810) -> gameMode.useItem.
void UMCConnection::SendUseItem(uint8 Hand, int32 Sequence, float YRot, float XPitch)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_USE_ITEM);
	W.WriteVarInt((int32)Hand);
	W.WriteVarInt(Sequence);
	W.WriteFloat(YRot);
	W.WriteFloat(XPitch);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("COMBAT TX USE_ITEM 0x43 hand=%d seq=%d yRot=%.2f xRot=%.2f"),
		(int32)Hand, Sequence, YRot, XPitch);
}

void UMCConnection::SendPlayerCommand(EPlayerCommand Action, int32 Data)
{
	// ServerboundPlayerCommandPacket.write: VarInt entity id, enum ordinal, VarInt data (0).
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_PLAYER_COMMAND);
	W.WriteVarInt(JoinGamePlayerId);
	W.WriteVarInt((int32)Action);
	W.WriteVarInt(Data);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendPlayerInput(uint8 Packed)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_PLAYER_INPUT);
	W.WriteByte(Packed); // Input.STREAM_CODEC
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendPlayerAbilities(bool bFlying)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_PLAYER_ABILITIES);
	W.WriteByte(bFlying ? 2 : 0);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SetClientTransform(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround)
{
	ClientX = X; ClientY = Y; ClientZ = Z;
	ClientYaw = Yaw; ClientPitch = Pitch;
	bClientOnGround = bOnGround;
	bClientPositionValid = true;
}

// Exact replica of c264 LocalPlayer.sendPosition (:305-345):
//   positionReminder++ (:313)
//   move = x/y/z delta lengthSquared > square(2.0E-4) || positionReminder >= 20 (:314)
//   rot = deltaYRot != 0 || deltaXRot != 0
//   PosRot if move&&rot (:318), Pos if move only (:321), Rot if rot only (:324),
//   StatusOnly if lastOnGround/lastHorizontalCollision changed (:327)
//   on move: xLast/yLast/zLast = current, positionReminder = 0 (:330)
//   on rot: yRotLast/xRotLast = current
// Wire flags byte: packFlags(onGround, horizontalCollision) — bit0 onGround, bit1 horizontalCollision
// (ServerboundMovePlayerPacket.java :10-11, :22-33, written :131-136/:169-176/:202-206/:230-232).
// onGround comes from the controller's client gravity sim (vanilla-style: vy=(vy-0.08)*0.98/tick,
// ground = top of highest solid block under feet; full-cube approximation, unloaded chunks = air).
// CLIENT_TICK_END every tick resets server receivedPositionThisTick (ServerGamePacketListenerImpl).
bool UMCConnection::TickSendPosition()
{
	if (!bClientPositionValid || State != EMCNetState::Play) return false;

	if (GMCPlayer.CameraEntityId != 0 && GMCPlayer.CameraEntityId != JoinGamePlayerId) // LocalPlayer.java:307 isControlledCamera: no position while the camera is another entity
	{
		SendPlayPacket(MC264::PLAY_SB_CLIENT_TICK_END, TArray<uint8>());
		return false;
	}
	++PositionReminder; // :313
	const double DX = ClientX - XLast, DY = ClientY - YLast, DZ = ClientZ - ZLast;
	const double DeltaSq = DX * DX + DY * DY + DZ * DZ;
	const bool bMove = DeltaSq > (2.0e-4 * 2.0e-4) || PositionReminder >= 20; // :314 square(2.0E-4)
	const float DeltaYRot = ClientYaw - YRotLast;
	const float DeltaXRot = ClientPitch - XRotLast;
	const bool bRot = DeltaYRot != 0.0f || DeltaXRot != 0.0f;

	// onGround now comes from the client gravity sim (controller TickMcGame: vy=(vy-0.08)*0.98 per tick,
	// ground = top of highest solid block under feet via GetBlockStateAt, full-cube approximation).
	// horizontalCollision stays false (no client wall-collision detection; documented approximation).
	const bool bOnGround = bClientOnGround;
	const bool bHorizontalCollision = bClientHorizontalCollision;
	bool bSent = false;

	if (bMove && bRot)
	{
		SendMovePlayerPosRot(ClientX, ClientY, ClientZ, ClientYaw, ClientPitch, bOnGround);
		++MovePosRotCount; ++MoveTotalCount; bSent = true;
	}
	else if (bMove)
	{
		SendMovePlayerPos(ClientX, ClientY, ClientZ, bOnGround);
		++MovePosCount; ++MoveTotalCount; bSent = true;
	}
	else if (bRot)
	{
		SendMovePlayerRot(ClientYaw, ClientPitch, bOnGround);
		++MoveRotCount; ++MoveTotalCount; bSent = true;
	}
	else if (bOnGround != bLastOnGround || bHorizontalCollision != bLastHorizontalCollision)
	{
		// :311-312 StatusOnly when neither move nor rot fired and the flags changed.
		SendMovePlayerStatusOnly(bOnGround, bHorizontalCollision);
		++MoveStatusCount; ++MoveTotalCount; bSent = true;
	}

	if (bMove)
	{
		XLast = ClientX; YLast = ClientY; ZLast = ClientZ;
		PositionReminder = 0; // :330
	}
	if (bRot)
	{
		YRotLast = ClientYaw; XRotLast = ClientPitch;
	}
	// :331-332 lastOnGround/lastHorizontalCollision update on EVERY sendPosition call.
	bLastOnGround = bOnGround;
	bLastHorizontalCollision = bHorizontalCollision;

	// CLIENT_TICK_END (0x0D) every tick — server resets receivedPositionThisTick.
	SendPlayPacket(MC264::PLAY_SB_CLIENT_TICK_END, TArray<uint8>());
	return bSent;
}

// c264 MultiPlayerGameMode.startPredicting (:285-291) / BlockStatePredictionHandler:
// currentSequenceNr starts 0; startPredicting() increments it and the packet carries the new value.
void UMCConnection::SendPausePing()
{
	TGuardValue<bool> Quiet(MCServerSleep::bQuiet, true); SendPlayPacket(MC264::PLAY_SB_CLIENT_TICK_END, TArray<uint8>());
}

int32 UMCConnection::BeginPredictedAction()
{
	++PredictionSequence;
	return PredictionSequence;
}

bool UMCConnection::RidesOn(int32 Eid) const
{
	int32 Guard = 0;
	for (int32 V = Self.Vehicle; V != 0 && Guard++ < 64; ) { if (V == Eid) return true; const FMCEntityRecord* E = EntityStore.Find(V); V = E ? E->Vehicle : 0; }
	return false;
}

void UMCConnection::MoveOwnPlayer(const FVector& To)
{
	GMCPlayer.Pos = To; ClientX = To.X; ClientY = To.Y; ClientZ = To.Z;
	OnTeleport.Broadcast(To.X, To.Y, To.Z, GMCPlayer.YRot, GMCPlayer.XRot); // the controller takes the position over
}

void UMCConnection::SetPlayerFromPacket(const FVector& Change, const FVector& ChangeDelta, float YRot, float XRot, int32 Relatives)
{
	// relatives bitmask: bit0=X bit1=Y bit2=Z bit3=Y_ROT bit4=X_ROT. For the initial spawn teleport the set is
	// empty => change is absolute. Otherwise add the client's current component.
	if (GMCPlayer.bValid) { ClientX = GMCPlayer.Pos.X; ClientY = GMCPlayer.Pos.Y; ClientZ = GMCPlayer.Pos.Z; ClientYaw = GMCPlayer.YRot; ClientPitch = GMCPlayer.XRot; } // PositionMoveRotation.of(player): where the player is now, not where the last move told
	const FVector To(Change.X + ((Relatives & (1 << 0)) ? ClientX : 0.0), Change.Y + ((Relatives & (1 << 1)) ? ClientY : 0.0), Change.Z + ((Relatives & (1 << 2)) ? ClientZ : 0.0));
	const float AYaw = YRot + ((Relatives & (1 << 3)) ? ClientYaw : 0.0f), APitch = FMath::Clamp(XRot + ((Relatives & (1 << 4)) ? ClientPitch : 0.0f), -90.0f, 90.0f);
	// Relative bits 5..7 = DELTA_X/Y/Z, 8 = ROTATE_DELTA.
	FVector Cur = GMCPlayer.Delta;
	if (Relatives & (1 << 8))
	{
		auto XRotV = [](const FVector& V, float A) { const double C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X, V.Y * C + V.Z * S, V.Z * C - V.Y * S); };
		auto YRotV = [](const FVector& V, float A) { const double C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X * C + V.Z * S, V.Y, V.Z * C - V.X * S); };
		Cur = YRotV(XRotV(Cur, FMath::DegreesToRadians(ClientPitch - APitch)), FMath::DegreesToRadians(ClientYaw - AYaw));
	}
	GMCPlayer.Place(To, FVector(ChangeDelta.X + (Relatives & (1 << 5) ? Cur.X : 0.0), ChangeDelta.Y + (Relatives & (1 << 6) ? Cur.Y : 0.0), ChangeDelta.Z + (Relatives & (1 << 7) ? Cur.Z : 0.0)));
	GMCPlayer.YRot = AYaw; GMCPlayer.XRot = APitch;
	ClientX = To.X; ClientY = To.Y; ClientZ = To.Z; ClientYaw = AYaw; ClientPitch = APitch;
}

void UMCConnection::RetainKnownServerState(const FIntVector& P, uint32 Known)
{
	if (FMCServerVerified* V = ServerVerifiedStates.Find(P)) V->Sequence = PredictionSequence; // the state the server told last stays
	else ServerVerifiedStates.Add(P, { PredictionSequence, Known, GMCPlayer.Pos });
}

bool UMCConnection::UpdateKnownServerState(const FIntVector& P, uint32 Told)
{
	FMCServerVerified* V = ServerVerifiedStates.Find(P); if (V) V->State = Told;
	return V != nullptr;
}

void UMCConnection::EndPredictionsUpTo(int32 Sequence)
{
	TArray<TPair<FIntVector, FMCServerVerified>> Done;
	for (auto It = ServerVerifiedStates.CreateIterator(); It; ++It) if (It->Value.Sequence <= Sequence) { Done.Emplace(It->Key, It->Value); It.RemoveCurrent(); }
	for (const TPair<FIntVector, FMCServerVerified>& D : Done) // ClientLevel.syncBlockState (:218-227)
	{
		const FIntVector& P = D.Key; if (GetBlockStateAt(P.X, P.Y, P.Z) == D.Value.State) continue;
		UE_LOG(LogMCUnreal, Log, TEXT("PREDICTION: (%d,%d,%d) was guessed as %u, the server says %u"), P.X, P.Y, P.Z, GetBlockStateAt(P.X, P.Y, P.Z), D.Value.State);
		ApplyServerBlock(P.X, P.Y, P.Z, D.Value.State);
		if (LastTeleportSequence >= Sequence || !MCAct_CollidesWithState(D.Value.State, P, GMCPlayer.Bounds())) continue; // :59 no snap back when the server has moved the player since
		GMCPlayer.Pos = GMCPlayer.PrevPos = FVector(FMath::Clamp(D.Value.PlayerPos.X, -3.0e7, 3.0e7), D.Value.PlayerPos.Y, FMath::Clamp(D.Value.PlayerPos.Z, -3.0e7, 3.0e7)); // Entity.absSnapTo (Entity.java:1824-1831)
	}
}

void UMCConnection::ApplyServerBlock(int32 X, int32 Y, int32 Z, uint32 Told)
{
	const uint32 Old = (uint32)GetBlockStateAt(X, Y, Z); const bool bWasPiston = MCBlockFx::IsMovingPiston(Old); // a piston set a block down: no place sound
	OnBlockUpdated.ExecuteIfBound(X, Y, Z, Told); // the world and its mesh; first, what follows reads the new state
	if (!bWasPiston) MCSoundManager::OnBlockUpdate(X, Y, Z, Old, Told); // sound of a block the player just placed: the server sends no event for it (BlockItem.java:94-97)
	MCBlockFx::StateChanged(X, Y, Z, Told);
}

TMap<int64, FMCChunk>* UMCConnection::FWorldChunks::Of = nullptr;

uint32 UMCConnection::GetBlockStateAt(int32 X, int32 Y, int32 Z) const
{
	const int32 CX = X >> 4;
	const int32 CZ = Z >> 4;
	const int64 Key = ((int64)CX << 32) | (uint32)CZ;
	const FMCChunk* Chunk = Chunks.Find(Key);
	if (!Chunk) return 0; // unloaded chunk = air (documented approximation)
	return Chunk->GetBlockStateId(X - CX * 16, Y, Z - CZ * 16);
}

void UMCConnection::SendSetCarriedItem(int16 SlotId)
{
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_SET_CARRIED_ITEM);
	W.WriteShort(SlotId);
	SendFramed(MoveTemp(W.Data));
}

// HashedStack (m264 HashedStack.java:23-47) with the real component hashes: Net/MCItemHash.cpp.
void UMCConnection::SendContainerClick(int32 ContainerId, int32 StateId, int32 SlotNum, int8 ButtonNum,
	int32 ContainerInput, const TArray<TPair<int32, FMCHudState::FSlot>>& ChangedSlots,
	const FMCHudState::FSlot& Carried)
{
	// ServerboundContainerClickPacket (m264 :14-45), STREAM_CODEC order:
	// containerId VarInt, stateId VarInt, slotNum Short BE, buttonNum byte,
	// containerInput enum VarInt, changedSlots (VarInt count + map entries Short slot +
	// HashedStack), carriedItem HashedStack.
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_CONTAINER_CLICK);
	W.WriteVarInt(ContainerId);
	W.WriteVarInt(StateId);
	W.WriteShort(SlotNum);
	W.WriteByte(ButtonNum);
	W.WriteVarInt(ContainerInput);
	W.WriteVarInt(ChangedSlots.Num());
	for (const TPair<int32, FMCHudState::FSlot>& P : ChangedSlots)
	{
		W.WriteShort(P.Key);
		MCItemHash_WriteStack(W, P.Value);
	}
	MCItemHash_WriteStack(W, Carried);
	SendFramed(MoveTemp(W.Data));
}

// Q134: ServerboundSetCreativeModeSlotPacket (m264 :10-21): SHORT slotNum BE + ItemStack
// OPTIONAL_UNTRUSTED_STREAM_CODEC (MCItemHash_WriteUntrusted). Sent by MultiPlayerGameMode.handleCreativeModeItemAdd
// (:499-503, slot index) and handleCreativeModeItemDrop (:505-515, slot -1).
// Wire id 0x39 = GameProtocols.java:126 addPacket registration order 57.
void UMCConnection::SendSetCreativeModeSlot(int16 SlotNum, const FMCHudState::FSlot& Stack)
{
	FMCWriter W;
	W.WriteVarInt(0x39); // PLAY_SB_SET_CREATIVE_MODE_SLOT (GameProtocols.java:126)
	W.WriteShort(SlotNum);
	FString Why;
	if (!MCItemHash_WriteUntrusted(W, Stack, Why)) { UE_LOG(LogMCUnreal, Warning, TEXT("CREATIVE: slot %d not sent, the stack is not certain: %s of %s"), SlotNum, *Why, *MCItemModels::NameOf(Stack.ItemId)); return; } // a stack the server cannot read would end the connection
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendContainerClose(int32 ContainerId)
{
	// ServerboundContainerClosePacket (m264 :14-20): containerId VarInt.
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_CONTAINER_CLOSE);
	W.WriteVarInt(ContainerId);
	SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendContainerButtonClick(int32 ContainerId, int32 ButtonId)
{
	// ServerboundContainerButtonClickPacket (m264 :14-19): containerId VarInt + buttonId VarInt.
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_CONTAINER_BUTTON_CLICK);
	W.WriteVarInt(ContainerId);
	W.WriteVarInt(ButtonId);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX ContainerButtonClick cid=%d button=%d"), ContainerId, ButtonId);
}

void UMCConnection::SendContainerSlotStateChanged(int32 SlotId, int32 ContainerId, bool bEnabled)
{
	// ServerboundContainerSlotStateChangedPacket (m264 :14-20): slotId VarInt +
	// containerId VarInt + newState bool (CrafterScreen toggle, CrafterScreen.java:1433-1438).
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_CONTAINER_SLOT_STATE_CHANGED);
	W.WriteVarInt(SlotId);
	W.WriteVarInt(ContainerId);
	W.WriteBool(bEnabled);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX ContainerSlotStateChanged slot=%d cid=%d enabled=%d"), SlotId, ContainerId, bEnabled ? 1 : 0);
}

void UMCConnection::SendRenameItem(const FString& Name)
{
	// ServerboundRenameItemPacket (m264 :14-18): writeUtf(name) = VarInt byte-length + UTF-8.
	const FTCHARToUTF8 Utf(*Name);
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_RENAME_ITEM);
	W.WriteVarInt(Utf.Length());
	W.Data.Append(reinterpret_cast<const uint8*>(Utf.Get()), Utf.Length());
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX RenameItem 0x31 \"%s\" (%d bytes)"), *Name, Utf.Length());
}

void UMCConnection::SendSelectTrade(int32 TradeIndex)
{
	// ServerboundSelectTradePacket (m264 :14-17): VarInt item (MerchantScreen.selectTrade).
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_SELECT_TRADE);
	W.WriteVarInt(TradeIndex);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX SelectTrade 0x34 index=%d"), TradeIndex);
}

void UMCConnection::SendSetBeacon(int32 PrimaryEncoded, int32 SecondaryEncoded)
{
	// ServerboundSetBeaconPacket (m264 :14-20): MobEffect.STREAM_CODEC.apply(optional) x2.
	// optional = bool present; holderRegistry value (ByteBufCodecs.java:693-702) = VarInt
	// registryId+1 (0 = the inline direct value, never used here). BeaconMenu encodeEffect:
	// 0 = none, else registry id + 1 (speed=1, haste=3, jump_boost=8, strength=5,
	// resistance=11, regeneration=10).
	FMCWriter W;
	W.WriteVarInt(MC264::PLAY_SB_SET_BEACON);
	auto WriteEffect = [&W](int32 Encoded)
	{
		W.WriteBool(Encoded != 0);
		if (Encoded != 0) W.WriteVarInt(Encoded);
	};
	WriteEffect(PrimaryEncoded);
	WriteEffect(SecondaryEncoded);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX SetBeacon 0x35 primary=%d secondary=%d"), PrimaryEncoded, SecondaryEncoded);
}

// m264 ServerboundChatPacket STREAM_CODEC (ServerboundChatPacket.java:15-27):
// [stringUtf8(256)][INSTANT long ms][LONG salt][Optional<MessageSignature> = bool hasSig]
// [LastSeenMessages.Update = VAR_INT offset + fixedBitSet(20) (ceil(20/8)=3 raw bytes) + BYTE checksum]
// (LastSeenMessages.java:65-77 Update codec; FriendlyByteBuf.readFixedBitSet = raw ceil(n/8) bytes)
// Empty update: offset 0, bitset all-zero, checksum 0 = IGNORE_CHECKSUM (LastSeenMessages.java:64) ->
// LastSeenMessagesValidator.applyUpdate accepts (offset 0 <= maxOffset 0, no acks, checksum bypass).
void UMCConnection::SendChat(const FString& Message)
{
	FMCWriter W; W.WriteVarInt(MC264::PLAY_SB_CHAT); GMCSignedChat.WriteChat(W, Message); SendFramed(MoveTemp(W.Data));
}

void UMCConnection::SendChatCommand(const FString& Command, bool bUnattended)
{
	// sendCommand (:2486-2500): with message arguments the signed packet, signed or not; a click event's command always goes out plain (sendUnattendedCommand)
	TArray<TPair<FString, FString>> Args; if (!bUnattended) { FMCParseResult P; GMC_ParseCommand(GMCCommandTree, Command, P, false); for (const FMCParseNode& N : P.Nodes) if (N.ArgTypeId == 33 && GMCCommandTree.Nodes.IsValidIndex(N.NodeIndex)) Args.Add({ GMCCommandTree.Nodes[N.NodeIndex].Name, N.Text }); }
	FMCWriter W; if (Args.Num()) { W.WriteVarInt(0x08); GMCSignedChat.WriteCommand(W, Command, Args); } else { W.WriteVarInt(MC264::PLAY_SB_CHAT_COMMAND); W.WriteUtf(Command, 32767); }
	SendFramed(MoveTemp(W.Data)); UE_LOG(LogMCUnreal, Log, TEXT("TX ServerboundChatCommand \"%s\"%s"), *Command, Args.Num() ? TEXT(" (signed form)") : TEXT(""));
}

// --- Q77 book/sign/advancements senders ---

void UMCConnection::SendEditBook(int32 Slot, const TArray<FString>& Pages, bool bHasTitle, const FString& Title)
{
	// m264 ServerboundEditBookPacket.java:12-20: VAR_INT slot + stringUtf8(1024).list(100) pages
	// (list codec = varint size then elements, FriendlyByteBuf.java readCollection) +
	// stringUtf8(32).optional title (bool present, then utf only when present).
	FMCWriter W;
	W.WriteVarInt(0x18); // SB wire id: GameProtocols.java:93 SERVERBOUND_EDIT_BOOK (93-69=24)
	W.WriteVarInt(Slot);
	const int32 PageCount = FMath::Min(Pages.Num(), 100); // list(100) cap
	W.WriteVarInt(PageCount);
	for (int32 i = 0; i < PageCount; ++i)
		W.WriteUtf(Pages[i], 1024);
	W.WriteBool(bHasTitle);
	if (bHasTitle)
		W.WriteUtf(Title, 32);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX EditBook 0x18 slot=%d pages=%d title=%s"), Slot, PageCount, *Title);
}

void UMCConnection::SendSignUpdate(int32 PosX, int32 PosY, int32 PosZ, bool bFront, const TArray<FString>& Lines)
{
	// m264 ServerboundSignUpdatePacket.java:12-22: BlockPos.STREAM_CODEC = writeBlockPos =
	// writeLong(pos.asLong()) single BE long (FriendlyByteBuf.java:305-307; BlockPos.asLong
	// :103-107 = x<<38 | y | z<<12, masks 26/12/26) + fixedSizeList(4) stringUtf8(384)
	// (fixed size list = NO varint count, just 4 elements) + SignTextSlot.STREAM_CODEC
	// = enumCodec writeEnum ordinal (BACK=0, FRONT=1).
	FMCWriter W;
	W.WriteVarInt(0x3E); // SB wire id: GameProtocols.java:131 SERVERBOUND_SIGN_UPDATE (131-69=62)
	W.WriteLong(FMC_PackBlockPos(PosX, PosY, PosZ));
	for (int32 i = 0; i < 4; ++i)
		W.WriteUtf(i < Lines.Num() ? Lines[i] : FString(), 384);
	W.WriteByte(bFront ? 1 : 0); // SignTextSlot ordinals: BACK=0, FRONT=1
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX SignUpdate 0x3E pos=(%d,%d,%d) front=%d"), PosX, PosY, PosZ, bFront ? 1 : 0);
}

void UMCConnection::SendSeenAdvancements(const FString& Tab, bool bClosed)
{
	// m264 ServerboundSeenAdvancementsPacket.java:40-45: writeEnum(Action) = ordinal byte
	// (OPENED_TAB=0, CLOSED_SCREEN=1) + writeIdentifier (writeUtf of id.toString(),
	// FriendlyByteBuf.java:494-497) ONLY when OPENED_TAB. Tab carries "namespace:path".
	FMCWriter W;
	W.WriteVarInt(0x33); // SB wire id: GameProtocols.java:120 SERVERBOUND_SEEN_ADVANCEMENTS (120-69=51)
	W.WriteByte(bClosed ? 1 : 0);
	if (!bClosed)
		W.WriteUtf(Tab, 256);
	SendFramed(MoveTemp(W.Data));
	UE_LOG(LogMCUnreal, Log, TEXT("TX SeenAdvancements 0x33 %s"), bClosed ? TEXT("CLOSED_SCREEN") : *Tab);
}