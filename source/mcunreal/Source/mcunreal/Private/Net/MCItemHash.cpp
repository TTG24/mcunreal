#include "Net/MCItemHash.h"
#include "MCUnreal.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCMenuRules.generated.h"
#include "HAL/IConsoleManager.h"
#include "World/MCBlockFx.h"
#include "World/MCItemModels.h"

int32 MCEntity_RegistryNum(const TCHAR* Registry); // MCConnection.cpp: how many entries the server synced, 0 = none
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp: names in the order the server synced them

uint32 MCItemHash_Crc32c(const uint8* Data, int32 Num) // Castagnoli, reflected polynomial 0x82F63B78, start and end inverted
{
	static uint32 Table[256]; static bool bInit = false;
	if (!bInit) { for (uint32 I = 0; I < 256; ++I) { uint32 C = I; for (int32 K = 0; K < 8; ++K) C = (C & 1) ? (C >> 1) ^ 0x82F63B78u : C >> 1; Table[I] = C; } bInit = true; }
	uint32 C = 0xFFFFFFFFu; for (int32 I = 0; I < Num; ++I) C = Table[(C ^ Data[I]) & 0xFF] ^ (C >> 8);
	return C ^ 0xFFFFFFFFu;
}

namespace MCItemHashImpl
{
// ---- HashOps.java: a value is a tag byte and its bytes; numbers little endian (Guava putInt, putLong, ...); nested values enter as their 4 hash bytes ----
struct FBuf
{
	TArray<uint8, TInlineAllocator<64>> D;
	FBuf(uint8 Tag) { D.Add(Tag); }
	FBuf& LE(uint64 V, int32 Bytes) { for (int32 I = 0; I < Bytes; ++I) D.Add((uint8)(V >> (I * 8))); return *this; }
	uint32 Hash() const { return MCItemHash_Crc32c(D.GetData(), D.Num()); }
};
static uint32 HByte(int8 V) { return FBuf(6).LE((uint8)V, 1).Hash(); }
static uint32 HShort(int16 V) { return FBuf(7).LE((uint16)V, 2).Hash(); }
static uint32 HInt(int32 V) { return FBuf(8).LE((uint32)V, 4).Hash(); }
static uint32 HLong(int64 V) { return FBuf(9).LE((uint64)V, 8).Hash(); }
static uint32 HFloat(float V) { uint32 B; FMemory::Memcpy(&B, &V, 4); return FBuf(10).LE(B, 4).Hash(); }
static uint32 HDouble(double V) { uint64 B; FMemory::Memcpy(&B, &V, 8); return FBuf(11).LE(B, 8).Hash(); }
static uint32 HBool(bool V) { return FBuf(13).LE(V ? 1 : 0, 1).Hash(); }
static uint32 HStr(const FString& S) { FBuf B(12); B.LE((uint32)S.Len(), 4); for (int32 I = 0; I < S.Len(); ++I) B.LE((uint16)S[I], 2); return B.Hash(); } // createString: UTF-16 units
static uint32 HList(const TArray<uint32>& E) { FBuf B(4); for (const uint32 V : E) B.LE(V, 4); B.D.Add(5); return B.Hash(); }
static uint32 HIntArray(const TArray<int32>& E) { FBuf B(16); for (const int32 V : E) B.LE((uint32)V, 4); B.D.Add(17); return B.Hash(); }

struct FMap // createMap / mapBuilder: entries sorted by key hash, then value hash, both unsigned
{
	TArray<TPair<uint32, uint32>> E;
	FMap& Add(uint32 K, uint32 V) { E.Emplace(K, V); return *this; }
	FMap& Add(const TCHAR* K, uint32 V) { E.Emplace(HStr(K), V); return *this; }
	uint32 Hash() { E.Sort([](const TPair<uint32, uint32>& A, const TPair<uint32, uint32>& B) { return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value; }); FBuf B(2); for (const TPair<uint32, uint32>& P : E) B.LE(P.Key, 4).LE(P.Value, 4); B.D.Add(3); return B.Hash(); }
};

// ---- NBT -> hash ----
static uint32 Raw(const FNbtTag& T) // NbtOps.convertTo (NbtOps.java:46-63)
{
	switch (T.Type)
	{
	case ENbtType::Byte: return HByte(T.B);
	case ENbtType::Short: return HShort(T.S);
	case ENbtType::Int: return HInt(T.I);
	case ENbtType::Long: return HLong(T.L);
	case ENbtType::Float: return HFloat(T.F);
	case ENbtType::Double: return HDouble(T.D);
	case ENbtType::String: return HStr(T.Str);
	case ENbtType::ByteArray: { FBuf B(14); B.D.Append(T.ByteArray); B.D.Add(15); return B.Hash(); }
	case ENbtType::IntArray: return HIntArray(T.IntArray);
	case ENbtType::LongArray: { FBuf B(18); for (const int64 V : T.LongArray) B.LE((uint64)V, 8); B.D.Add(19); return B.Hash(); }
	case ENbtType::List: { TArray<uint32> E; for (const TUniquePtr<FNbtTag>& P : T.List) { const FNbtTag* C = P.Get(); if (!C) continue; if (C->Type == ENbtType::Compound && C->Compound.Num() == 1) if (const FNbtTag* U = C->Find(TEXT(""))) C = U; E.Add(Raw(*C)); } return HList(E); } // ListTag.tryUnwrap :153-162
	case ENbtType::Compound: { FMap M; for (const auto& KV : T.Compound) if (KV.Value) M.Add(HStr(KV.Key), Raw(*KV.Value)); return M.Hash(); }
	default: return FBuf(1).Hash(); // EndTag: empty
	}
}
static bool SameFloat(float A, float B) { return FMemory::Memcmp(&A, &B, 4) == 0; } // Float.equals: -0.0 is not the default 0.0
static bool IsBoolTag(const FNbtTag& T) { return T.Type == ENbtType::Byte; } // Codec.BOOL through NbtOps is a byte; HashOps has its own boolean

struct FHasher
{
	FMCReader& R; bool bOk = true, bExact = true, bKnown = true; // bKnown false: an id outside its registry
	explicit FHasher(FMCReader& In) : R(In) {}

	// -- values whose wire form is NBT written by the persistent codec: the same fields, but booleans must be told from bytes by name
	template<typename F> uint32 NbtList(const FNbtTag& T, F Elem) { if (T.Type != ENbtType::List) return Raw(T); TArray<uint32> E; for (const TUniquePtr<FNbtTag>& P : T.List) { const FNbtTag* C = P.Get(); if (!C) continue; if (C->Type == ENbtType::Compound && C->Compound.Num() == 1) if (const FNbtTag* U = C->Find(TEXT(""))) C = U; E.Add(Elem(*C)); } return HList(E); }

	uint32 Text(const FNbtTag& T) // ComponentSerialization.CODEC: plain text = a string, else a record of contents, "extra" and the style (Style.java Serializer)
	{
		if (T.Type != ENbtType::Compound) { if (T.Type == ENbtType::List) bExact = false; return Raw(T); } // a number: an argument of "with" (TranslatableContents primitive); a list form is never written by the game
		static const TSet<FString> Bools = { TEXT("bold"), TEXT("italic"), TEXT("underlined"), TEXT("strikethrough"), TEXT("obfuscated"), TEXT("interpret"), TEXT("plain"), TEXT("hat") };
		FMap M;
		for (const auto& KV : T.Compound)
		{
			if (!KV.Value) continue; const FString& K = KV.Key; const FNbtTag& V = *KV.Value; uint32 H;
			if (Bools.Contains(K) && IsBoolTag(V)) H = HBool(V.B != 0);
			else if (K == TEXT("extra") || K == TEXT("with")) H = NbtList(V, [this](const FNbtTag& E) { return Text(E); });
			else if (K == TEXT("separator") || K == TEXT("fallback")) H = Text(V);
			else if (K == TEXT("click_event")) { const FNbtTag* Dlg = V.Find(TEXT("dialog")); if (Dlg && Dlg->Type != ENbtType::String) bExact = false; H = Raw(V); }
			else if (K == TEXT("hover_event") && V.Type == ENbtType::Compound)
			{
				FMap E; for (const auto& C : V.Compound) if (C.Value) E.Add(HStr(C.Key), C.Key == TEXT("components") ? PatchNbt(*C.Value) : C.Key == TEXT("value") || C.Key == TEXT("name") ? Text(*C.Value) : Raw(*C.Value)); // HoverEvent.java: show_text value, show_item id/count/components, show_entity id/uuid/name
				H = E.Hash();
			}
			else H = Raw(V);
			M.Add(HStr(K), H);
		}
		return M.Hash();
	}
	uint32 PatchNbt(const FNbtTag& T) // DataComponentPatch.CODEC as NBT; also the exact components of a predicate
	{
		if (T.Type != ENbtType::Compound) return Raw(T);
		FMap M; for (const auto& KV : T.Compound) if (KV.Value) { FString N = KV.Key; const bool bGone = N.RemoveFromStart(TEXT("!")); N.RemoveFromStart(TEXT("minecraft:")); M.Add(HStr(KV.Key), bGone ? Raw(*KV.Value) : Persistent(N, *KV.Value)); }
		return M.Hash();
	}
	uint32 Persistent(const FString& Name, const FNbtTag& T) // the value of one component in its persistent form
	{
		if (Name == TEXT("custom_name") || Name == TEXT("item_name")) return Text(T);
		if (Name == TEXT("lore")) return NbtList(T, [this](const FNbtTag& E) { return Text(E); });
		if (Name == TEXT("custom_data") || Name == TEXT("bucket_entity_data") || Name == TEXT("entity_data") || Name == TEXT("block_entity_data")) return Raw(T);
		if (Name == TEXT("enchantment_glint_override") && IsBoolTag(T)) return HBool(T.B != 0);
		if (Name == TEXT("lock") && T.Find(TEXT("predicates"))) bExact = false;
		return Generic(T);
	}
	uint32 Generic(const FNbtTag& T)
	{
		static const TSet<FString> Bools = { TEXT("can_sprint"), TEXT("interact_vibrations"), TEXT("can_always_eat"), TEXT("has_consume_particles"), TEXT("directional_particles"), TEXT("correct_for_drops"), TEXT("can_destroy_blocks_in_creative"),
			TEXT("dispensable"), TEXT("swappable"), TEXT("damage_on_hurt"), TEXT("equip_on_interact"), TEXT("can_be_sheared"), TEXT("deals_knockback"), TEXT("dismounts"), TEXT("split_lines"), TEXT("hide_tooltip"), TEXT("ambient"), TEXT("show_particles"),
			TEXT("show_icon"), TEXT("resolved"), TEXT("tracked"), TEXT("has_trail"), TEXT("has_twinkle"), TEXT("has_glowing_text"), TEXT("decal") };
		if (T.Type == ENbtType::List) return NbtList(T, [this](const FNbtTag& E) { return Generic(E); });
		if (T.Type != ENbtType::Compound) return Raw(T);
		FMap M;
		for (const auto& KV : T.Compound)
		{
			if (!KV.Value) continue; const FString& K = KV.Key; const FNbtTag& V = *KV.Value; uint32 H;
			if (Bools.Contains(K) && IsBoolTag(V)) H = HBool(V.B != 0);
			else if (K == TEXT("flags")) H = NbtList(V, [](const FNbtTag& E) { return IsBoolTag(E) ? HBool(E.B != 0) : Raw(E); }); // custom_model_data
			else if (K == TEXT("components")) H = PatchNbt(V);
			else if (K == TEXT("entity_data")) H = Raw(V); // bees
			else if (K == TEXT("raw") || K == TEXT("filtered") || K == TEXT("description") || K == TEXT("value")) H = Text(V); // book pages, trim and instrument descriptions, attribute display text (strings and numbers come out the same)
			else if (K == TEXT("messages") || K == TEXT("filtered_messages")) H = NbtList(V, [this](const FNbtTag& E) { return Text(E); });
			else H = Generic(V);
			M.Add(HStr(K), H);
		}
		return M.Hash();
	}

	// -- wire readers
	FNbtTag Nbt() { FNbtTag T; if (R.Remaining() <= 0 || !FMCNbt_ReadTag(R, T, true)) bOk = false; return T; }
	uint32 WireText() { return Text(Nbt()); }
	int32 Count() { const int32 N = R.ReadVarInt(); if (N < 0 || N > R.Remaining()) { bOk = false; return 0; } return N; }
	template<typename F> uint32 List(F Elem) { const int32 N = Count(); TArray<uint32> E; for (int32 I = 0; I < N && bOk; ++I) E.Add(Elem()); return HList(E); }
	template<typename F> void Opt(FMap& M, const TCHAR* K, F Value) { if (R.ReadBool()) { const uint32 H = Value(); M.Add(K, H); } } // ByteBufCodecs.optional / optionalFieldOf(name)
	template<typename F> void ListDef(FMap& M, const TCHAR* K, F Elem) { const int32 N = Count(); TArray<uint32> E; for (int32 I = 0; I < N && bOk; ++I) E.Add(Elem()); if (N) M.Add(K, HList(E)); } // optionalFieldOf(name, List.of())
	void BoolDef(FMap& M, const TCHAR* K, bool Def) { const bool V = R.ReadBool(); if (V != Def) M.Add(K, HBool(V)); }
	void FloatDef(FMap& M, const TCHAR* K, float Def) { const float V = R.ReadFloat(); if (!SameFloat(V, Def)) M.Add(K, HFloat(V)); }
	void IntDef(FMap& M, const TCHAR* K, int32 Def) { const int32 V = R.ReadVarInt(); if (V != Def) M.Add(K, HInt(V)); }

	FString Named(const TCHAR* Reg, int32 Id)
	{
		auto Tab = [Id](const char* const* T, int32 N) { return Id >= 0 && Id < N ? FString(TEXT("minecraft:")) + UTF8_TO_TCHAR(T[Id]) : FString(); };
		FString S;
		if (!FCString::Strcmp(Reg, TEXT("item"))) { const FString& N = MCItemModels::NameOf(Id); if (!N.IsEmpty()) S = N.Contains(TEXT(":")) ? N : TEXT("minecraft:") + N; }
		else if (!FCString::Strcmp(Reg, TEXT("sound_event"))) { const FString& N = MCBlockFx::SoundName(Id); if (!N.IsEmpty()) S = N.Contains(TEXT(":")) ? N : TEXT("minecraft:") + N; }
		else if (!FCString::Strcmp(Reg, TEXT("entity_type"))) S = Tab(MCEntityTypes::GEntityTypeIds, UE_ARRAY_COUNT(MCEntityTypes::GEntityTypeIds));
		else if (!FCString::Strcmp(Reg, TEXT("block"))) S = Tab(MCMenuRulesGen::GBlocks, UE_ARRAY_COUNT(MCMenuRulesGen::GBlocks));
		else if (!FCString::Strcmp(Reg, TEXT("mob_effect"))) S = Tab(MCMenuRulesGen::GMobEffects, UE_ARRAY_COUNT(MCMenuRulesGen::GMobEffects));
		else if (!FCString::Strcmp(Reg, TEXT("potion"))) S = Tab(MCMenuRulesGen::GPotions, UE_ARRAY_COUNT(MCMenuRulesGen::GPotions));
		else if (!FCString::Strcmp(Reg, TEXT("attribute"))) S = Tab(MCMenuRulesGen::GAttributes, UE_ARRAY_COUNT(MCMenuRulesGen::GAttributes));
		else if (!FCString::Strcmp(Reg, TEXT("block_entity_type"))) S = Tab(MCMenuRulesGen::GBlockEntityTypes, UE_ARRAY_COUNT(MCMenuRulesGen::GBlockEntityTypes));
		else if (!FCString::Strcmp(Reg, TEXT("villager_type"))) S = Tab(MCMenuRulesGen::GVillagerTypes, UE_ARRAY_COUNT(MCMenuRulesGen::GVillagerTypes));
		else { S = MCEntity_RegistryName(*(FString(TEXT("minecraft:")) + Reg), Id); if (!S.IsEmpty() && !S.Contains(TEXT(":"))) S = TEXT("minecraft:") + S; }
		if (S.IsEmpty()) { bExact = false; bKnown &= !(Id < 0 || !FCString::Strcmp(Reg, TEXT("item")) || MCEntity_RegistryNum(*(FString(TEXT("minecraft:")) + Reg)) > 0); } // a registry the server never sends says nothing about the id
		return S;
	}
	uint32 Holder(const TCHAR* Reg) { return HStr(Named(Reg, R.ReadVarInt())); } // ByteBufCodecs.holderRegistry -> the name
	template<typename F> uint32 HolderOr(const TCHAR* Reg, F Direct) { const int32 Id = R.ReadVarInt(); return Id == 0 ? Direct() : HStr(Named(Reg, Id - 1)); } // ByteBufCodecs.holder: 0 = the value itself
	uint32 HolderSet(const TCHAR* Reg) // ByteBufCodecs.holderSet; HolderSetCodec: "#tag", one name, or a list of names
	{
		const int32 N = R.ReadVarInt() - 1; if (N < 0) return HStr(TEXT("#") + R.ReadUtf());
		if (N > R.Remaining()) { bOk = false; return 0; }
		TArray<uint32> E; for (int32 I = 0; I < N; ++I) E.Add(Holder(Reg));
		return N == 1 ? E[0] : HList(E);
	}
	uint32 Ident() { return HStr(R.ReadUtf()); }
	uint32 Sound() { return HolderOr(TEXT("sound_event"), [this] { FMap M; M.Add(TEXT("sound_id"), Ident()); Opt(M, TEXT("range"), [this] { return HFloat(R.ReadFloat()); }); return M.Hash(); }); } // SoundEvent.java DIRECT_CODEC
	uint32 Enum(std::initializer_list<const TCHAR*> Names) { const int32 Id = R.ReadVarInt(); return HStr(Id >= 0 && Id < (int32)Names.size() ? Names.begin()[Id] : Names.begin()[0]); } // enumCodec: out of range = the first value
	uint32 Color() { return Enum({ TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") }); }

	uint32 Template() // ItemStackTemplate.java: id, count (left out when 1), components (left out when empty)
	{
		FMap M; M.Add(TEXT("id"), Holder(TEXT("item"))); IntDef(M, TEXT("count"), 1); bool bEmpty = true; const uint32 P = PatchWire(bEmpty); if (!bEmpty) M.Add(TEXT("components"), P); return M.Hash();
	}
	uint32 PatchWire(bool& bEmpty) // DataComponentPatch.CODEC: "minecraft:name" -> value, "!minecraft:name" -> Unit; transient types are left out
	{
		const int32 Pos = R.ReadVarInt(); const int32 Neg = R.ReadVarInt(); bEmpty = Pos == 0 && Neg == 0; FMap M;
		if (Pos < 0 || Neg < 0 || Pos + Neg > R.Remaining() + 1) { bOk = false; return 0; }
		for (int32 I = 0; I < Pos && bOk; ++I) { const FString N = CompName(R.ReadVarInt()); if (!bOk) break; const bool bWas = bExact; const uint32 H = Component(N); if (IsTransient(N)) bExact = bWas; else M.Add(HStr(TEXT("minecraft:") + N), H); }
		for (int32 I = 0; I < Neg && bOk; ++I) { const FString N = CompName(R.ReadVarInt()); if (bOk && !IsTransient(N)) M.Add(HStr(TEXT("!minecraft:") + N), FMap().Hash()); }
		return M.Hash();
	}
	FString CompName(int32 Id) { if (Id < 0 || Id >= (int32)MCItemIcons::GCompTypeCount) { bOk = false; return FString(); } return UTF8_TO_TCHAR(MCItemIcons::GCompTypes[Id].Name); }
	static bool IsTransient(const FString& N) { return N == TEXT("creative_slot_lock") || N == TEXT("map_post_processing") || N == TEXT("additional_trade_cost"); }

	void EffectDetails(FMap& M) // MobEffectInstance.Details.MAP_CODEC: the amplifier is an unsigned byte, show_icon always written
	{
		const int32 Amp = R.ReadVarInt(); if (Amp != 0) M.Add(TEXT("amplifier"), HByte((int8)Amp)); IntDef(M, TEXT("duration"), 0); BoolDef(M, TEXT("ambient"), false); BoolDef(M, TEXT("show_particles"), true); M.Add(TEXT("show_icon"), HBool(R.ReadBool()));
		Opt(M, TEXT("hidden_effect"), [this] { FMap H; if (R.Remaining() > 0) EffectDetails(H); else bOk = false; return H.Hash(); });
	}
	uint32 Effect() { FMap M; M.Add(TEXT("id"), Holder(TEXT("mob_effect"))); EffectDetails(M); return M.Hash(); }
	uint32 ConsumeEffect() // ConsumeEffect.java: dispatched on "type" (registry order :50-64)
	{
		FMap M; const int32 T = R.ReadVarInt(); static const TCHAR* N[5] = { TEXT("minecraft:apply_effects"), TEXT("minecraft:remove_effects"), TEXT("minecraft:clear_all_effects"), TEXT("minecraft:teleport_randomly"), TEXT("minecraft:play_sound") };
		if (T < 0 || T > 4) { bOk = false; return 0; }
		M.Add(TEXT("type"), HStr(N[T]));
		if (T == 0) { M.Add(TEXT("effects"), List([this] { return Effect(); })); FloatDef(M, TEXT("probability"), 1.0f); }
		else if (T == 1) M.Add(TEXT("effects"), HolderSet(TEXT("mob_effect")));
		else if (T == 3) { FloatDef(M, TEXT("diameter"), 16.0f); BoolDef(M, TEXT("directional_particles"), true); }
		else if (T == 4) M.Add(TEXT("sound"), Sound());
		return M.Hash();
	}
	uint32 Explosion() // FireworkExplosion.java
	{
		FMap M; M.Add(TEXT("shape"), Enum({ TEXT("small_ball"), TEXT("large_ball"), TEXT("star"), TEXT("creeper"), TEXT("burst") }));
		ListDef(M, TEXT("colors"), [this] { return HInt(R.ReadInt()); }); ListDef(M, TEXT("fade_colors"), [this] { return HInt(R.ReadInt()); }); BoolDef(M, TEXT("has_trail"), false); BoolDef(M, TEXT("has_twinkle"), false); return M.Hash();
	}
	uint32 TypedData(const TCHAR* Reg) { const FString Id = Named(Reg, R.ReadVarInt()); const FNbtTag T = Nbt(); FMap M; for (const auto& KV : T.Compound) if (KV.Value && KV.Key != TEXT("id")) M.Add(HStr(KV.Key), Raw(*KV.Value)); M.Add(TEXT("id"), HStr(Id)); return M.Hash(); } // TypedEntityData.codec: the tag with "id" set
	uint32 ResolvableInt() { return R.ReadBool() ? HInt(R.ReadInt()) : Ident(); }
	uint32 ResolvableFloat() { return R.ReadBool() ? HFloat(R.ReadFloat()) : Ident(); }
	uint32 Uuid() { TArray<int32> A; for (int32 I = 0; I < 4; ++I) A.Add(R.ReadInt()); return HIntArray(A); } // UUIDUtil.CODEC
	void Properties(FMap& M) { ListDef(M, TEXT("properties"), [this] { FMap P; P.Add(TEXT("name"), Ident()); P.Add(TEXT("value"), Ident()); Opt(P, TEXT("signature"), [this] { return Ident(); }); return P.Hash(); }); } // ExtraCodecs.PROPERTY
	template<typename F> uint32 Page(F Value) { FMap M; M.Add(TEXT("raw"), Value()); Opt(M, TEXT("filtered"), Value); return M.Hash(); } // Filterable.java
	uint32 Swing() { FMap M; const int32 T = R.ReadVarInt(); static const TCHAR* N[3] = { TEXT("none"), TEXT("whack"), TEXT("stab") }; const int32 I = T >= 0 && T < 3 ? T : 0; if (I != 1) M.Add(TEXT("type"), HStr(N[I])); IntDef(M, TEXT("duration"), 6); return M.Hash(); } // SwingAnimation.DEFAULT = (WHACK, 6)
	uint32 SignText()
	{
		auto Four = [this] { TArray<uint32> E; for (int32 I = 0; I < 4; ++I) E.Add(WireText()); return HList(E); };
		FMap M; M.Add(TEXT("messages"), Four()); Opt(M, TEXT("filtered_messages"), Four); M.Add(TEXT("color"), Color()); M.Add(TEXT("has_glowing_text"), HBool(R.ReadBool())); return M.Hash();
	}
	uint32 BlockPredicate() // advancements/predicates/BlockPredicate.java
	{
		FMap M; Opt(M, TEXT("blocks"), [this] { return HolderSet(TEXT("block")); });
		Opt(M, TEXT("state"), [this] { const int32 N = Count(); FMap S; for (int32 I = 0; I < N && bOk; ++I) { const uint32 K = Ident(); if (R.ReadBool()) S.Add(K, Ident()); else { FMap Range; Opt(Range, TEXT("min"), [this] { return Ident(); }); Opt(Range, TEXT("max"), [this] { return Ident(); }); S.Add(K, Range.Hash()); } } return S.Hash(); });
		Opt(M, TEXT("nbt"), [this] { bExact = false; return Raw(Nbt()); }); // Java writes the tag as text (TagParser.LENIENT_CODEC)
		{ const int32 N = Count(); FMap C; int32 Kept = 0; for (int32 I = 0; I < N && bOk; ++I) { const FString Name = CompName(R.ReadVarInt()); if (!bOk) break; const uint32 H = Component(Name); if (!IsTransient(Name)) { C.Add(HStr(TEXT("minecraft:") + Name), H); ++Kept; } } if (N) M.Add(TEXT("components"), C.Hash()); }
		if (const int32 N = Count()) { bExact = false; for (int32 I = 0; I < N && bOk; ++I) { R.ReadVarInt(); Nbt(); } } // DataComponentPredicate.STREAM_CODEC: predicate type + NBT
		return M.Hash();
	}

	uint32 Component(const FString& N) // DataComponents.java registration order; the field names are those of the persistent codecs
	{
		if (!bOk) return 0;
		if (N == TEXT("damage") || N == TEXT("max_damage") || N == TEXT("max_stack_size") || N == TEXT("repair_cost") || N == TEXT("map_id") || N == TEXT("ominous_bottle_amplifier")) return HInt(R.ReadVarInt());
		if (N == TEXT("enchantments") || N == TEXT("stored_enchantments")) { const int32 C = Count(); FMap M; for (int32 I = 0; I < C && bOk; ++I) { const uint32 K = Holder(TEXT("enchantment")); M.Add(K, HInt(R.ReadVarInt())); } return M.Hash(); }
		if (N == TEXT("custom_name") || N == TEXT("item_name")) return WireText();
		if (N == TEXT("lore")) return List([this] { return WireText(); });
		if (N == TEXT("unbreakable") || N == TEXT("glider") || N == TEXT("waxed")) return FMap().Hash(); // Unit: an empty record
		if (N == TEXT("creative_slot_lock")) { bExact = false; return 0; }
		if (N == TEXT("additional_trade_cost") || N == TEXT("map_post_processing")) { R.ReadVarInt(); bExact = false; return 0; }
		// no network codec of their own: the persistent codec as one NBT tag (ByteBufCodecs.fromCodecWithRegistries)
		if (N == TEXT("custom_data") || N == TEXT("bucket_entity_data") || N == TEXT("intangible_projectile") || N == TEXT("dispense_behavior") || N == TEXT("map_decorations") || N == TEXT("debug_stick_state") || N == TEXT("recipes") || N == TEXT("lock") || N == TEXT("container_loot")) return Persistent(N, Nbt());
		if (N == TEXT("item_model") || N == TEXT("tooltip_style") || N == TEXT("note_block_sound")) return Ident();
		if (N == TEXT("enchantment_glint_override")) return HBool(R.ReadBool());
		if (N == TEXT("minimum_attack_charge") || N == TEXT("potion_duration_scale")) return HFloat(R.ReadFloat());
		if (N == TEXT("dyed_color")) return HInt(R.ReadInt());
		if (N == TEXT("rarity")) return Enum({ TEXT("common"), TEXT("uncommon"), TEXT("rare"), TEXT("epic") });
		if (N == TEXT("damage_type") || N == TEXT("block_transformer")) return Holder(*N);
		if (N == TEXT("use_effects")) { FMap M; BoolDef(M, TEXT("can_sprint"), false); BoolDef(M, TEXT("interact_vibrations"), true); FloatDef(M, TEXT("speed_multiplier"), 0.2f); return M.Hash(); }
		if (N == TEXT("can_place_on") || N == TEXT("can_break")) { const int32 C = Count(); TArray<uint32> E; for (int32 I = 0; I < C && bOk; ++I) E.Add(BlockPredicate()); return E.Num() == 1 ? E[0] : HList(E); } // compactListCodec
		if (N == TEXT("attribute_modifiers")) return List([this] // ItemAttributeModifiers.java Entry
		{
			FMap M; M.Add(TEXT("type"), Holder(TEXT("attribute"))); M.Add(TEXT("id"), Ident()); M.Add(TEXT("amount"), HDouble(R.ReadDouble())); M.Add(TEXT("operation"), Enum({ TEXT("add_value"), TEXT("add_multiplied_base"), TEXT("add_multiplied_total") }));
			static const TCHAR* G[11] = { TEXT("any"), TEXT("mainhand"), TEXT("offhand"), TEXT("hand"), TEXT("feet"), TEXT("legs"), TEXT("chest"), TEXT("head"), TEXT("armor"), TEXT("body"), TEXT("saddle") };
			const int32 S = R.ReadVarInt(); if (S > 0 && S < 11) M.Add(TEXT("slot"), HStr(G[S]));
			const int32 D = R.ReadVarInt(); if (D == 1) M.Add(TEXT("display"), FMap().Add(TEXT("type"), HStr(TEXT("hidden"))).Hash()); else if (D == 2) { const uint32 V = WireText(); M.Add(TEXT("display"), FMap().Add(TEXT("type"), HStr(TEXT("override"))).Add(TEXT("value"), V).Hash()); }
			return M.Hash();
		});
		if (N == TEXT("custom_model_data")) { FMap M; ListDef(M, TEXT("floats"), [this] { return HFloat(R.ReadFloat()); }); ListDef(M, TEXT("flags"), [this] { return HBool(R.ReadBool()); }); ListDef(M, TEXT("strings"), [this] { return Ident(); }); ListDef(M, TEXT("colors"), [this] { return HInt(R.ReadInt()); }); return M.Hash(); }
		if (N == TEXT("tooltip_display")) { FMap M; BoolDef(M, TEXT("split_lines"), true); BoolDef(M, TEXT("hide_tooltip"), false); ListDef(M, TEXT("hidden_components"), [this] { return HStr(TEXT("minecraft:") + CompName(R.ReadVarInt())); }); return M.Hash(); }
		if (N == TEXT("food")) { FMap M; M.Add(TEXT("nutrition"), HInt(R.ReadVarInt())); M.Add(TEXT("saturation"), HFloat(R.ReadFloat())); BoolDef(M, TEXT("can_always_eat"), false); return M.Hash(); }
		if (N == TEXT("consumable"))
		{
			FMap M; FloatDef(M, TEXT("consume_seconds"), 1.6f); static const TCHAR* A[12] = { TEXT("none"), TEXT("eat"), TEXT("drink"), TEXT("block"), TEXT("bow"), TEXT("trident"), TEXT("crossbow"), TEXT("spyglass"), TEXT("toot_horn"), TEXT("brush"), TEXT("bundle"), TEXT("spear") };
			int32 I = R.ReadVarInt(); if (I < 0 || I > 11) I = 0; if (I != 1) M.Add(TEXT("animation"), HStr(A[I]));
			Opt(M, TEXT("sound"), [this] { return Sound(); }); BoolDef(M, TEXT("has_consume_particles"), true); ListDef(M, TEXT("on_consume_effects"), [this] { return ConsumeEffect(); }); return M.Hash();
		}
		if (N == TEXT("use_remainder") || N == TEXT("sulfur_cube_content")) return Template();
		if (N == TEXT("use_cooldown")) { FMap M; M.Add(TEXT("seconds"), HFloat(R.ReadFloat())); Opt(M, TEXT("cooldown_group"), [this] { return Ident(); }); return M.Hash(); }
		if (N == TEXT("damage_resistant")) { FMap M; M.Add(TEXT("types"), HolderSet(TEXT("damage_type"))); return M.Hash(); }
		if (N == TEXT("tool"))
		{
			FMap M; M.Add(TEXT("rules"), List([this] { FMap E; E.Add(TEXT("blocks"), HolderSet(TEXT("block"))); Opt(E, TEXT("speed"), [this] { return HFloat(R.ReadFloat()); }); Opt(E, TEXT("correct_for_drops"), [this] { return HBool(R.ReadBool()); }); return E.Hash(); }));
			FloatDef(M, TEXT("default_mining_speed"), 1.0f); IntDef(M, TEXT("damage_per_block"), 1); BoolDef(M, TEXT("can_destroy_blocks_in_creative"), true); return M.Hash();
		}
		if (N == TEXT("weapon")) { FMap M; IntDef(M, TEXT("item_damage_per_attack"), 1); FloatDef(M, TEXT("disable_blocking_for_seconds"), 0.0f); return M.Hash(); }
		if (N == TEXT("attack_range")) { FMap M; FloatDef(M, TEXT("min_reach"), 0.0f); FloatDef(M, TEXT("max_reach"), 3.0f); FloatDef(M, TEXT("min_creative_reach"), 0.0f); FloatDef(M, TEXT("max_creative_reach"), 5.0f); FloatDef(M, TEXT("hitbox_margin"), 0.3f); FloatDef(M, TEXT("mob_factor"), 1.0f); return M.Hash(); }
		if (N == TEXT("enchantable")) { FMap M; M.Add(TEXT("value"), HInt(R.ReadVarInt())); return M.Hash(); }
		if (N == TEXT("equippable")) // Equippable.java:39-54, 63-87; EquipmentSlot by id
		{
			FMap M; M.Add(TEXT("slot"), Enum({ TEXT("mainhand"), TEXT("feet"), TEXT("legs"), TEXT("chest"), TEXT("head"), TEXT("offhand"), TEXT("body"), TEXT("saddle") })); Opt(M, TEXT("equip_sound"), [this] { return Sound(); }); Opt(M, TEXT("asset_id"), [this] { return Ident(); });
			Opt(M, TEXT("camera_overlay"), [this] { return Ident(); }); Opt(M, TEXT("allowed_entities"), [this] { return HolderSet(TEXT("entity_type")); }); BoolDef(M, TEXT("dispensable"), true); BoolDef(M, TEXT("swappable"), true); BoolDef(M, TEXT("damage_on_hurt"), true);
			BoolDef(M, TEXT("equip_on_interact"), false); BoolDef(M, TEXT("can_be_sheared"), false); Opt(M, TEXT("shearing_sound"), [this] { return Sound(); }); return M.Hash();
		}
		if (N == TEXT("repairable")) { FMap M; M.Add(TEXT("items"), HolderSet(TEXT("item"))); return M.Hash(); }
		if (N == TEXT("death_protection")) { FMap M; ListDef(M, TEXT("death_effects"), [this] { return ConsumeEffect(); }); return M.Hash(); }
		if (N == TEXT("blocks_attacks")) // BlocksAttacks.java
		{
			FMap M; FloatDef(M, TEXT("block_delay_seconds"), 0.0f); FloatDef(M, TEXT("disable_cooldown_scale"), 1.0f);
			const int32 C = Count(); TArray<uint32> E; bool bDefault = C == 1;
			for (int32 I = 0; I < C && bOk; ++I)
			{
				FMap D; const float Angle = R.ReadFloat(); if (!SameFloat(Angle, 90.0f)) D.Add(TEXT("horizontal_blocking_angle"), HFloat(Angle)); const bool bType = R.ReadBool(); if (bType) D.Add(TEXT("type"), HolderSet(TEXT("damage_type")));
				const float Base = R.ReadFloat(); const float Factor = R.ReadFloat(); D.Add(TEXT("base"), HFloat(Base)); D.Add(TEXT("factor"), HFloat(Factor)); E.Add(D.Hash()); bDefault &= SameFloat(Angle, 90.0f) && !bType && SameFloat(Base, 0.0f) && SameFloat(Factor, 1.0f);
			}
			if (!bDefault) M.Add(TEXT("damage_reductions"), HList(E));
			const float Th = R.ReadFloat(); const float Ba = R.ReadFloat(); const float Fa = R.ReadFloat(); if (!SameFloat(Th, 1.0f) || !SameFloat(Ba, 0.0f) || !SameFloat(Fa, 1.0f)) M.Add(TEXT("item_damage"), FMap().Add(TEXT("threshold"), HFloat(Th)).Add(TEXT("base"), HFloat(Ba)).Add(TEXT("factor"), HFloat(Fa)).Hash());
			Opt(M, TEXT("bypassed_by"), [this] { return HolderSet(TEXT("damage_type")); }); Opt(M, TEXT("block_sound"), [this] { return Sound(); }); Opt(M, TEXT("disabled_sound"), [this] { return Sound(); }); return M.Hash();
		}
		if (N == TEXT("piercing_weapon")) { FMap M; BoolDef(M, TEXT("deals_knockback"), true); BoolDef(M, TEXT("dismounts"), false); Opt(M, TEXT("sound"), [this] { return Sound(); }); Opt(M, TEXT("hit_sound"), [this] { return Sound(); }); return M.Hash(); }
		if (N == TEXT("kinetic_weapon"))
		{
			auto Cond = [this] { FMap C; C.Add(TEXT("max_duration_ticks"), HInt(R.ReadVarInt())); FloatDef(C, TEXT("min_speed"), 0.0f); FloatDef(C, TEXT("min_relative_speed"), 0.0f); return C.Hash(); };
			FMap M; IntDef(M, TEXT("contact_cooldown_ticks"), 10); IntDef(M, TEXT("delay_ticks"), 0); Opt(M, TEXT("dismount_conditions"), Cond); Opt(M, TEXT("knockback_conditions"), Cond); Opt(M, TEXT("damage_conditions"), Cond);
			FloatDef(M, TEXT("forward_movement"), 0.0f); FloatDef(M, TEXT("damage_multiplier"), 1.0f); Opt(M, TEXT("sound"), [this] { return Sound(); }); Opt(M, TEXT("hit_sound"), [this] { return Sound(); }); return M.Hash();
		}
		if (N == TEXT("attack_animation") || N == TEXT("interact_animation")) return Swing();
		if (N == TEXT("villager_food")) { FMap M; M.Add(TEXT("nutrition"), HInt(R.ReadVarInt())); return M.Hash(); }
		if (N == TEXT("charged_projectiles") || N == TEXT("bundle_contents")) return List([this] { return Template(); });
		if (N == TEXT("potion_contents")) { FMap M; Opt(M, TEXT("potion"), [this] { return Holder(TEXT("potion")); }); Opt(M, TEXT("custom_color"), [this] { return HInt(R.ReadInt()); }); ListDef(M, TEXT("custom_effects"), [this] { return Effect(); }); Opt(M, TEXT("custom_name"), [this] { return Ident(); }); return M.Hash(); }
		if (N == TEXT("suspicious_stew_effects")) return List([this] { FMap M; M.Add(TEXT("id"), Holder(TEXT("mob_effect"))); IntDef(M, TEXT("duration"), 160); return M.Hash(); });
		if (N == TEXT("writable_book_content")) { FMap M; ListDef(M, TEXT("pages"), [this] { return Page([this] { return Ident(); }); }); return M.Hash(); }
		if (N == TEXT("written_book_content")) { FMap M; M.Add(TEXT("title"), Page([this] { return Ident(); })); M.Add(TEXT("author"), Ident()); IntDef(M, TEXT("generation"), 0); ListDef(M, TEXT("pages"), [this] { return Page([this] { return WireText(); }); }); BoolDef(M, TEXT("resolved"), false); return M.Hash(); }
		if (N == TEXT("trim") || N == TEXT("provides_trim_material"))
		{
			auto Material = [this] { return HolderOr(TEXT("trim_material"), [this] { FMap M; M.Add(TEXT("palette_id"), Ident()); M.Add(TEXT("description"), WireText()); return M.Hash(); }); };
			if (N != TEXT("trim")) return Material();
			FMap M; M.Add(TEXT("material"), Material());
			M.Add(TEXT("pattern"), HolderOr(TEXT("trim_pattern"), [this] { FMap P; P.Add(TEXT("asset_id"), Ident()); P.Add(TEXT("description"), WireText()); P.Add(TEXT("decal"), HBool(R.ReadBool())); return P.Hash(); })); return M.Hash();
		}
		if (N == TEXT("entity_data")) return TypedData(TEXT("entity_type"));
		if (N == TEXT("block_entity_data")) return TypedData(TEXT("block_entity_type"));
		if (N == TEXT("instrument")) return HolderOr(TEXT("instrument"), [this] { FMap M; M.Add(TEXT("sound_event"), Sound()); M.Add(TEXT("use_duration"), HFloat(R.ReadFloat())); M.Add(TEXT("range"), HFloat(R.ReadFloat())); IntDef(M, TEXT("durability_damage"), 0); M.Add(TEXT("description"), WireText()); return M.Hash(); });
		if (N == TEXT("jukebox_playable")) return HolderOr(TEXT("jukebox_song"), [this] { bExact = false; Sound(); WireText(); R.ReadFloat(); R.ReadVarInt(); return 0u; }); // JukeboxSong.java DIRECT_STREAM_CODEC
		if (N == TEXT("painting/variant")) return HolderOr(TEXT("painting_variant"), [this] { bExact = false; R.ReadVarInt(); R.ReadVarInt(); R.ReadUtf(); if (R.ReadBool()) Nbt(); if (R.ReadBool()) Nbt(); return 0u; }); // PaintingVariant.java DIRECT_STREAM_CODEC
		if (N == TEXT("provides_banner_patterns")) return HolderSet(TEXT("banner_pattern"));
		if (N == TEXT("lodestone_tracker")) { FMap M; Opt(M, TEXT("target"), [this] { FMap P; P.Add(TEXT("dimension"), Ident()); TArray<int32> A; A.SetNum(3); FMCReader::UnpackBlockPos(R.ReadLong(), A[0], A[1], A[2]); P.Add(TEXT("pos"), HIntArray(A)); return P.Hash(); }); BoolDef(M, TEXT("tracked"), true); return M.Hash(); }
		if (N == TEXT("firework_explosion")) return Explosion();
		if (N == TEXT("fireworks")) { FMap M; const int32 F = R.ReadVarInt(); if (F) M.Add(TEXT("flight_duration"), HByte((int8)F)); ListDef(M, TEXT("explosions"), [this] { return Explosion(); }); return M.Hash(); }
		if (N == TEXT("profile")) // ResolvableProfile.java FULL_CODEC: the profile fields and the skin patch in one record
		{
			FMap M;
			if (R.ReadBool()) { M.Add(TEXT("id"), Uuid()); M.Add(TEXT("name"), Ident()); } else { Opt(M, TEXT("name"), [this] { return Ident(); }); Opt(M, TEXT("id"), [this] { return Uuid(); }); }
			Properties(M); Opt(M, TEXT("texture"), [this] { return Ident(); }); Opt(M, TEXT("cape"), [this] { return Ident(); }); Opt(M, TEXT("elytra"), [this] { return Ident(); }); Opt(M, TEXT("model"), [this] { return HStr(R.ReadBool() ? TEXT("slim") : TEXT("wide")); }); return M.Hash();
		}
		if (N == TEXT("banner_patterns")) return List([this] { FMap M; M.Add(TEXT("pattern"), HolderOr(TEXT("banner_pattern"), [this] { FMap P; P.Add(TEXT("asset_id"), Ident()); P.Add(TEXT("translation_key"), Ident()); return P.Hash(); })); M.Add(TEXT("color"), Color()); return M.Hash(); });
		if (N == TEXT("pot_decorations")) { FMap M; for (const TCHAR* S : { TEXT("back"), TEXT("left"), TEXT("right"), TEXT("front") }) Opt(M, S, [this] { return Template(); }); return M.Hash(); }
		if (N == TEXT("container")) { const int32 C = Count(); TArray<uint32> E; for (int32 I = 0; I < C && bOk; ++I) if (R.ReadBool()) { FMap M; M.Add(TEXT("slot"), HInt(I)); M.Add(TEXT("item"), Template()); E.Add(M.Hash()); } return HList(E); } // ItemContainerContents.asSlots: only filled places
		if (N == TEXT("block_state")) { const int32 C = Count(); FMap M; for (int32 I = 0; I < C && bOk; ++I) { const uint32 K = Ident(); M.Add(K, Ident()); } return M.Hash(); }
		if (N == TEXT("bees")) return List([this] { FMap M; M.Add(TEXT("entity_data"), TypedData(TEXT("entity_type"))); M.Add(TEXT("ticks_in_hive"), HInt(R.ReadVarInt())); M.Add(TEXT("min_ticks_in_hive"), HInt(R.ReadVarInt())); return M.Hash(); });
		if (N == TEXT("break_sound")) return Sound();
		if (N == TEXT("compostable")) { FMap M; M.Add(TEXT("layers"), ResolvableInt()); return M.Hash(); }
		if (N == TEXT("cooking_fuel")) { FMap M; M.Add(TEXT("burn_time"), ResolvableInt()); M.Add(TEXT("speed_multiplier"), ResolvableFloat()); return M.Hash(); }
		if (N == TEXT("brewing_fuel")) { FMap M; M.Add(TEXT("uses"), ResolvableInt()); M.Add(TEXT("speed_multiplier"), ResolvableFloat()); return M.Hash(); }
		if (N == TEXT("mob_visibility")) { FMap M; M.Add(TEXT("targeting_entity_types"), HolderSet(TEXT("entity_type"))); M.Add(TEXT("visibility"), HFloat(R.ReadFloat())); return M.Hash(); }
		if (N == TEXT("sign_text_front") || N == TEXT("sign_text_back")) return SignText();
		if (N == TEXT("provides_pottery_pattern")) return Holder(TEXT("decorated_pot_pattern"));
		if (N == TEXT("dye") || N == TEXT("base_color") || N.EndsWith(TEXT("/collar")) || N.EndsWith(TEXT("/color")) || N == TEXT("tropical_fish/base_color") || N == TEXT("tropical_fish/pattern_color")) return Color();
		if (N == TEXT("villager/variant")) return Holder(TEXT("villager_type"));
		if (N == TEXT("wolf/variant") || N == TEXT("wolf/sound_variant") || N == TEXT("pig/variant") || N == TEXT("pig/sound_variant") || N == TEXT("cow/variant") || N == TEXT("cow/sound_variant") || N == TEXT("chicken/variant") || N == TEXT("chicken/sound_variant")
			|| N == TEXT("zombie_nautilus/variant") || N == TEXT("frog/variant") || N == TEXT("cat/variant") || N == TEXT("cat/sound_variant")) return Holder(*N.Replace(TEXT("/"), TEXT("_"))); // the registry is called like the component
		if (N == TEXT("fox/variant")) return Enum({ TEXT("red"), TEXT("snow") });
		if (N == TEXT("salmon/size")) return Enum({ TEXT("small"), TEXT("medium"), TEXT("large") });
		if (N == TEXT("parrot/variant")) return Enum({ TEXT("red_blue"), TEXT("blue"), TEXT("green"), TEXT("yellow_blue"), TEXT("gray") });
		if (N == TEXT("mooshroom/variant")) return Enum({ TEXT("red"), TEXT("brown") });
		if (N == TEXT("horse/variant")) return Enum({ TEXT("white"), TEXT("creamy"), TEXT("chestnut"), TEXT("brown"), TEXT("black"), TEXT("gray"), TEXT("dark_brown") });
		if (N == TEXT("llama/variant")) return Enum({ TEXT("creamy"), TEXT("white"), TEXT("brown"), TEXT("gray") });
		if (N == TEXT("axolotl/variant")) return Enum({ TEXT("lucy"), TEXT("wild"), TEXT("gold"), TEXT("cyan"), TEXT("blue") });
		if (N == TEXT("rabbit/variant")) { const int32 V = R.ReadVarInt(); static const TCHAR* K[7] = { TEXT("brown"), TEXT("white"), TEXT("black"), TEXT("white_splotched"), TEXT("gold"), TEXT("salt"), TEXT("evil") }; return HStr(K[V == 99 ? 6 : V >= 0 && V < 6 ? V : 0]); }
		if (N == TEXT("tropical_fish/pattern")) // packed id = base | index << 8 (TropicalFish.java:279-306)
		{
			const int32 V = R.ReadVarInt(); const int32 Base = V & 0xFF, Index = V >> 8; static const TCHAR* K[2][6] = { { TEXT("kob"), TEXT("sunstreak"), TEXT("snooper"), TEXT("dasher"), TEXT("brinely"), TEXT("spotty") }, { TEXT("flopper"), TEXT("stripey"), TEXT("glitter"), TEXT("blockfish"), TEXT("betty"), TEXT("clayfish") } };
			return HStr(Base >= 0 && Base < 2 && Index >= 0 && Index < 6 ? K[Base][Index] : K[0][0]);
		}
		bOk = false; return 0;
	}
};
} // namespace MCItemHashImpl

bool MCItemHash_Component(FMCReader& R, const FString& ShortName, int32& OutHash, bool& bExact)
{
	MCItemHashImpl::FHasher H(R); OutHash = (int32)H.Component(ShortName); bExact = H.bExact; return H.bOk;
}

bool MCItemHash_PredicateNbt(FMCReader& R, FNbtTag& Out)
{
	auto Str = [](const FString& S) { TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); T->Type = ENbtType::String; T->Str = S; return T; };
	auto Of = [](ENbtType K) { TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); T->Type = K; return T; };
	Out = FNbtTag(); Out.Type = ENbtType::List; MCItemHashImpl::FHasher H(R); const int32 N = H.Count();
	for (int32 I = 0; I < N && H.bOk; ++I)
	{
		FMCReader P = R; MCItemHashImpl::FHasher B(P); TUniquePtr<FNbtTag> E = Of(ENbtType::Compound); // P reads the parts wanted here, R the whole predicate
		if (P.ReadBool())
		{
			const int32 C = P.ReadVarInt() - 1;
			if (C < 0) E->Compound.Add(TEXT("blocks"), Str(TEXT("#") + P.ReadUtf()));
			else { TUniquePtr<FNbtTag> L = Of(ENbtType::List); for (int32 K = 0; K < C && P.Remaining() > 0; ++K) L->List.Add(Str(B.Named(TEXT("block"), P.ReadVarInt()))); E->Compound.Add(TEXT("blocks"), MoveTemp(L)); }
		}
		if (P.ReadBool())
		{
			TUniquePtr<FNbtTag> S = Of(ENbtType::Compound);
			for (int32 C = B.Count(); C > 0; --C)
			{
				const FString K = P.ReadUtf(); if (P.ReadBool()) { S->Compound.Add(K, Str(P.ReadUtf())); continue; }
				TUniquePtr<FNbtTag> Range = Of(ENbtType::Compound); if (P.ReadBool()) Range->Compound.Add(TEXT("min"), Str(P.ReadUtf())); if (P.ReadBool()) Range->Compound.Add(TEXT("max"), Str(P.ReadUtf())); S->Compound.Add(K, MoveTemp(Range));
			}
			E->Compound.Add(TEXT("state"), MoveTemp(S));
		}
		if (P.ReadBool()) { TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(P, *T, true); E->Compound.Add(TEXT("nbt"), MoveTemp(T)); }
		H.BlockPredicate(); Out.List.Add(MoveTemp(E));
	}
	return H.bOk;
}

bool MCItemHash_Patch(const TArray<uint8>& Patch, FMCHashedPatch& Out)
{
	Out = FMCHashedPatch(); if (Patch.Num() == 0) return true;
	FMCReader R(Patch.GetData(), Patch.Num()); const int32 Pos = R.ReadVarInt(); const int32 Neg = R.ReadVarInt();
	if (Pos < 0 || Neg < 0 || Pos + Neg > Patch.Num()) return false;
	for (int32 I = 0; I < Pos; ++I)
	{
		const int32 Id = R.ReadVarInt(); if (Id < 0 || Id >= (int32)MCItemIcons::GCompTypeCount) return false;
		int32 Hash = 0; bool bExact = true; const FString Name = UTF8_TO_TCHAR(MCItemIcons::GCompTypes[Id].Name);
		if (!MCItemHash_Component(R, Name, Hash, bExact)) { UE_LOG(LogMCUnreal, Warning, TEXT("item hash: component %s could not be read"), *Name); return false; }
		if (bExact) Out.Added.Emplace(Id, Hash); else { Out.bExact = false; UE_LOG(LogMCUnreal, Verbose, TEXT("item hash: no exact hash for %s"), *Name); } // left out: the server sees that it is missing and sends the slot again
	}
	for (int32 I = 0; I < Neg; ++I) Out.Removed.Add(R.ReadVarInt());
	return true;
}

// HashedStack.java:23-47: optional(item id, count, HashedPatchMap); HashedPatchMap.java:16-23: map(type id, INT hash), set(type id).
void MCItemHash_WriteStack(FMCWriter& W, const FMCHudState::FSlot& S)
{
	if (S.Count <= 0 || S.ItemId < 0) { W.WriteBool(false); return; }
	W.WriteBool(true); W.WriteVarInt(S.ItemId); W.WriteVarInt(S.Count);
	FMCHashedPatch P; if (!MCItemHash_Patch(S.Ext.Patch, P)) P = FMCHashedPatch(); // unreadable: no components, the server then sends the slot again
	W.WriteVarInt(P.Added.Num()); for (const TPair<int32, int32>& A : P.Added) { W.WriteVarInt(A.Key); W.WriteInt(A.Value); }
	W.WriteVarInt(P.Removed.Num()); for (const int32 Id : P.Removed) W.WriteVarInt(Id);
}

bool MCItemHash_WriteUntrusted(FMCWriter& W, const FMCHudState::FSlot& S, FString& Why)
{
	if (S.Count <= 0 || S.ItemId <= 0) { W.WriteVarInt(0); return true; } // ItemStack.EMPTY; item 0 is air
	if (S.Count > 99 || MCItemModels::NameOf(S.ItemId).IsEmpty()) { Why = FString::Printf(TEXT("item %d with count %d"), S.ItemId, S.Count); return false; } // ItemStack.validatedStreamCodec: the count of ItemStack.CODEC is 1 to 99
	FMCWriter Out; Out.WriteVarInt(S.Count); Out.WriteVarInt(S.ItemId); const TArray<uint8>& Patch = S.Ext.Patch;
	if (Patch.Num() == 0) { Out.WriteVarInt(0); Out.WriteVarInt(0); W.WriteBytes(Out.Data); return true; }
	TArray<uint8> Padded = Patch; Padded.AddZeroed(64); FMCReader R(Padded.GetData(), Padded.Num()); // the zeros let a value that wants more than there is run over the end, where it is noticed
	const int32 Pos = R.ReadVarInt(); const int32 Neg = R.ReadVarInt();
	if (Pos < 0 || Neg < 0 || (int64)Pos + Neg > Patch.Num()) { Why = TEXT("the numbers of components"); return false; }
	Out.WriteVarInt(Pos); Out.WriteVarInt(Neg);
	for (int32 I = 0; I < Pos; ++I)
	{
		const int32 Id = R.ReadVarInt(); if (Id < 0 || Id >= (int32)MCItemIcons::GCompTypeCount) { Why = FString::Printf(TEXT("component type %d"), Id); return false; }
		const FString Name = UTF8_TO_TCHAR(MCItemIcons::GCompTypes[Id].Name); const int32 From = R.Tell(); MCItemHashImpl::FHasher H(R); H.Component(Name); const int32 To = R.Tell();
		if (!H.bOk || !H.bKnown || To > Patch.Num()) { Why = FString::Printf(TEXT("component %s (%s)"), *Name, !H.bOk ? TEXT("not readable") : !H.bKnown ? TEXT("id outside its registry") : TEXT("longer than the stack")); return false; }
		Out.WriteVarInt(Id); Out.WriteVarInt(To - From); Out.WriteBytes(Patch.GetData() + From, To - From);
	}
	for (int32 I = 0; I < Neg; ++I) { const int32 Id = R.ReadVarInt(); if (Id < 0 || Id >= (int32)MCItemIcons::GCompTypeCount) { Why = FString::Printf(TEXT("removed component type %d"), Id); return false; } Out.WriteVarInt(Id); }
	if (R.Tell() != Patch.Num()) { Why = FString::Printf(TEXT("components end at %d of %d bytes"), R.Tell(), Patch.Num()); return false; }
	W.WriteBytes(Out.Data); return true;
}

// Wire bytes and the expected hash of some components. The expected values come from a second, separate implementation of the rules of HashOps.java (Python), not from this file.
bool MCItemHash_SelfTest(FString& OutReport)
{
	struct FCase { const TCHAR* Name; const TCHAR* Wire; uint32 Hash; };
	static const FCase Cases[] =
	{
		{ TEXT("damage"), TEXT("05"), 0x2672E6EFu },
		{ TEXT("unbreakable"), TEXT(""), 0xC574B4C8u },
		{ TEXT("custom_name"), TEXT("08000454657374"), 0x56E136B9u },
		{ TEXT("custom_name"), TEXT("0a08000474657874000141010004626f6c640100"), 0xAD23FD73u },
		{ TEXT("custom_name"), TEXT("0a08000474657874000009000565787472610a000000020800000001610008000474657874000162080005636f6c6f7200037265640000"), 0x4F1EC3CCu },
		{ TEXT("food"), TEXT("043e99999a00"), 0xE046B2D1u },
		{ TEXT("block_state"), TEXT("02036c6974047472756506666163696e67056e6f727468"), 0x3FB98894u },
		{ TEXT("fireworks"), TEXT("0201010100ff0000000100"), 0xC484FC78u },
		{ TEXT("lodestone_tracker"), TEXT("01136d696e6563726166743a6f766572776f726c64fffffec00000704000"), 0xC7E8684Du },
		{ TEXT("potion_contents"), TEXT("0001ffffffff010001c8010001010000"), 0xE91F4F16u },
		{ TEXT("container"), TEXT("0300010103000001010101000307"), 0xE2818653u },
		{ TEXT("damage_resistant"), TEXT("00116d696e6563726166743a69735f66697265"), 0x61FFE01Cu },
		{ TEXT("attribute_modifiers"), TEXT("01010b6d696e6563726166743a784004000000000000000800"), 0xD53A65BAu },
		{ TEXT("custom_data"), TEXT("0a01000162010400016c00000000000000090b00016900000002000000010000000200"), 0xBBC794A2u },
		{ TEXT("written_book_content"), TEXT("015400024d650101080001700001"), 0x430DD6F7u },
	};
	bool bAll = MCItemHash_Crc32c((const uint8*)"123456789", 9) == 0xE3069283u; OutReport = FString::Printf(TEXT("crc32c %s"), bAll ? TEXT("ok") : TEXT("WRONG")); // the published check value of CRC-32C
	for (const FCase& C : Cases)
	{
		TArray<uint8> B; B.SetNumUninitialized(FCString::Strlen(C.Wire) / 2); HexToBytes(FString(C.Wire), B.GetData()); const int32 Num = B.Num(); B.Add(0); // one byte more: FMCReader needs a valid pointer for empty values
		FMCReader R(B.GetData(), Num + 1); int32 H = 0; bool bExact = true; const bool bOk = MCItemHash_Component(R, C.Name, H, bExact) && bExact && R.Tell() == Num && (uint32)H == C.Hash;
		bAll &= bOk; OutReport += FString::Printf(TEXT("; %s %s"), C.Name, bOk ? TEXT("ok") : *FString::Printf(TEXT("WRONG 0x%08X instead of 0x%08X, read %d of %d"), (uint32)H, C.Hash, R.Tell(), Num));
	}
	return bAll;
}
static FAutoConsoleCommand GMCItemHashTestCmd(TEXT("mc.itemhash.test"), TEXT("Checks the item component hashes of container clicks against known values."), FConsoleCommandDelegate::CreateLambda([] { FString S; const bool b = MCItemHash_SelfTest(S); UE_LOG(LogMCUnreal, Display, TEXT("item hash test %s: %s"), b ? TEXT("PASSED") : TEXT("FAILED"), *S); }));
