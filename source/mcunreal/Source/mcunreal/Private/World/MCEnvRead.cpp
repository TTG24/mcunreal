// Reads what a place looks like: the game's own places from mcenv.json, those of a server from its registries. Both go through the same readers.
#include "World/MCEnvironment.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCBuffer.h"
#include "Net/MCTagStore.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"
#include "World/Motes/MCMote.h"

using FObj = TSharedPtr<FJsonObject>;
using FVal = TSharedPtr<FJsonValue>;

namespace
{
FVal ToJson(const FNbtTag& T)
{
	const auto Num = [](double N) -> FVal { return MakeShared<FJsonValueNumber>(N); }; TArray<FVal> L;
	switch (T.Type)
	{
	case ENbtType::Byte: return Num(T.B); case ENbtType::Short: return Num(T.S); case ENbtType::Int: return Num(T.I); case ENbtType::Long: return Num((double)T.L); case ENbtType::Float: return Num(T.F); case ENbtType::Double: return Num(T.D); case ENbtType::String: return MakeShared<FJsonValueString>(T.Str);
	case ENbtType::IntArray: for (const int32 I : T.IntArray) L.Add(Num(I)); return MakeShared<FJsonValueArray>(L); case ENbtType::List: for (const auto& E : T.List) if (E) L.Add(ToJson(*E)); return MakeShared<FJsonValueArray>(L);
	case ENbtType::Compound: { const FObj O = MakeShared<FJsonObject>(); for (const auto& E : T.Compound) if (E.Value) O->SetField(E.Key, ToJson(*E.Value)); return MakeShared<FJsonValueObject>(O); } default: return MakeShared<FJsonValueNull>();
	}
}
FObj Sub(const FJsonObject& O, const TCHAR* K) { const FObj* S = nullptr; return O.TryGetObjectField(K, S) ? *S : nullptr; }
const TArray<FVal>& List(const FJsonObject& O, const TCHAR* K) { static const TArray<FVal> None; const TArray<FVal>* L = nullptr; return O.TryGetArrayField(K, L) ? *L : None; }
bool Yes(const FJsonObject& O, const TCHAR* K, bool bElse) { const FVal V = O.TryGetField(K); return V ? MCEnv_Number(V) != 0 : bElse; } // trees of data have no yes and no, only numbers
FObj AsObject(const FVal& V) { const FObj* O = nullptr; return V && V->TryGetObject(O) ? *O : nullptr; }
bool IsThing(const FString& Key) { return Key.EndsWith(TEXT("ambient_particles")) || Key.EndsWith(TEXT("default_dripstone_particle")) || Key.EndsWith(TEXT(":audio/background_music")) || Key.EndsWith(TEXT(":audio/ambient_sounds")); }
bool Wanted(const FString& Key) // the others say nothing to a client, or belong to the sounds, which read them themselves
{
	static const TSet<FString> More = { TEXT("minecraft:gameplay/sky_light_level"), TEXT("minecraft:gameplay/fast_lava"), TEXT("minecraft:gameplay/water_evaporates"), TEXT("minecraft:gameplay/piglins_zombify"), TEXT("minecraft:gameplay/creaking_active"), TEXT("minecraft:audio/firefly_bush_sounds") }; return More.Contains(Key) || (Key.StartsWith(TEXT("minecraft:visual/")) && !Key.Contains(TEXT("particle")));
}
}

// ---- readers ----

FMCEnvironment::FLayer FMCEnvironment::ReadLayer(const FObj& O) { FLayer L; if (const FObj All = Sub(*O, TEXT("attributes"))) for (const auto& E : All->Values) if (const FString Key(E.Key); Wanted(Key)) { const int32 Id = FMCAttr::Id(Key); L.Add(Id, FMCAttrChange::Read(FMCAttr::Of(Id), E.Value)); } return L; }

FMCEnvironment::FMotes FMCEnvironment::ReadMotes(const FObj& O)
{
	FMotes M; const FObj All = Sub(*O, TEXT("attributes")); if (!All) return M; const auto Bare = [](const FObj& E) { const FObj In = E ? Sub(*E, TEXT("argument")) : nullptr; return In ? In : E; }; M.Drip = Bare(Sub(*All, TEXT("minecraft:visual/default_dripstone_particle"))); FVal V = All->TryGetField(TEXT("minecraft:visual/ambient_particles")); if (!V) return M; M.bList = true;
	if (const FObj Change = V->Type == EJson::Object ? AsObject(V) : nullptr) { FString How; Change->TryGetStringField(TEXT("modifier"), How); M.bMore = How == TEXT("append"); V = Change->TryGetField(TEXT("argument")); } const TArray<FVal>* L = nullptr; if (V && V->TryGetArray(L)) for (const FVal& E : *L) if (const FObj One = AsObject(E)) M.List.Add(One); return M;
}

FMCEnvironment::FDim FMCEnvironment::ReadDim(const FObj& O)
{
	FDim D; D.Motes = ReadMotes(O); D.Layer = ReadLayer(O); for (const FVal& T : List(*O, TEXT("timelines"))) D.Timelines.Add(T->AsString()); FString S; if (!D.Timelines.Num() && O->TryGetStringField(TEXT("timelines"), S)) D.Timelines.Add(S); O->TryGetNumberField(TEXT("min_y"), D.MinY); O->TryGetNumberField(TEXT("height"), D.Height); O->TryGetNumberField(TEXT("ambient_light"), D.Ambient);
	D.bSkyLight = Yes(*O, TEXT("has_skylight"), true); D.bCeiling = Yes(*O, TEXT("has_ceiling"), false); D.bNetherShade = O->TryGetStringField(TEXT("cardinal_light"), S) && S == TEXT("nether"); O->TryGetStringField(TEXT("skybox"), D.Skybox); O->TryGetStringField(TEXT("default_clock"), D.Clock); return D;
}

FMCEnvironment::FTimeline FMCEnvironment::ReadTimeline(const FObj& O)
{
	FTimeline T; T.Clock = TEXT("minecraft:overworld"); O->TryGetStringField(TEXT("clock"), T.Clock); if (!O->TryGetNumberField(TEXT("period"), T.Period)) O->TryGetNumberField(TEXT("period_ticks"), T.Period); const FObj Tracks = Sub(*O, TEXT("tracks")); if (!Tracks) return T;
	for (const auto& E : Tracks->Values)
	{
		const FObj Track = AsObject(E.Value); if (!Track) continue; const FString Key(E.Key); const int32 Id = FMCAttr::Id(Key); const FMCAttr& A = FMCAttr::Of(Id); const bool bThing = IsThing(Key); FMCTimeKeys K; FString How; if (Track->TryGetStringField(TEXT("modifier"), How)) K.How = bThing ? How == TEXT("append") : FMCAttrChange::HowOf(How, A.bColor); if (A.bStep) K.Ease.Shape = 1; else K.Ease.Read(*Track);
		for (const FVal& F : List(*Track, TEXT("keyframes"))) // { ticks, value } or [ticks, value]
		{
			FVal V; double At = 0; const TArray<FVal>* Two = nullptr; if (F->TryGetArray(Two) && Two->Num() > 1) { At = (*Two)[0]->AsNumber(); V = (*Two)[1]; } else if (const FObj One = AsObject(F)) { One->TryGetNumberField(TEXT("ticks"), At); V = One->TryGetField(TEXT("value")); } else continue; K.Ticks.Add((int32)At); if (bThing) K.Things.Add(V); else K.Values.Add(FMCAttrChange::Read(A, K.How, V));
		}
		if (K.Ticks.Num()) T.Keys.Add(Id, MoveTemp(K));
	}
	return T;
}

void FMCEnvironment::FPlaces::Biome(const FString& Id, const FObj& O)
{
	FMCBiomeInfo B; FString S; O->TryGetNumberField(TEXT("temperature"), B.Temperature); O->TryGetNumberField(TEXT("downfall"), B.Downfall); B.bPrecipitation = Yes(*O, O->HasField(TEXT("precipitation")) ? TEXT("precipitation") : TEXT("has_precipitation"), true); B.bFrozenModifier = O->TryGetStringField(TEXT("temperature_modifier"), S) ? S == TEXT("frozen") : Yes(*O, TEXT("frozen"), false);
	if (const FObj Look = Sub(*O, TEXT("effects")))
	{
		const auto Color = [&Look](const TCHAR* K, int32& To) { FString Hex; double N; if (const FVal V = Look->TryGetField(K)) { if (V->Type == EJson::Number && V->TryGetNumber(N)) To = (int32)N & 0xFFFFFF; else if (V->TryGetString(Hex)) To = (int32)FCString::Strtoui64(*Hex + 1, nullptr, 16); } };
		Color(TEXT("water_color"), B.WaterColor); Color(TEXT("grass_color"), B.GrassOverride); Color(TEXT("foliage_color"), B.FoliageOverride); Color(TEXT("dry_foliage_color"), B.DryFoliageOverride); if (Look->TryGetStringField(TEXT("grass_color_modifier"), S)) B.GrassModifier = S == TEXT("dark_forest") ? 1 : S == TEXT("swamp") ? 2 : 0;
	}
	Biomes.Add(Id, B); BiomeLayers.Add(Id, ReadLayer(O)); BiomeMotes.Add(Id, ReadMotes(O));
}

// ---- from where ----

void FMCEnvironment::Load()
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcenv.json"); FString Text; FObj Root; if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) { UE_LOG(LogMCUnreal, Error, TEXT("ENV: cannot load %s (run Tools/build_environment.py)"), *Path); return; }
	const auto Each = [&Root](const TCHAR* Kind, auto Do) { if (const FObj All = Sub(*Root, Kind)) for (const auto& E : All->Values) if (const FObj O = AsObject(E.Value)) Do(FString(E.Key), O); };
	Each(TEXT("dimension_types"), [this](const FString& Id, const FObj& O) { Own.Dims.Add(Id, ReadDim(O)); }); Each(TEXT("timelines"), [this](const FString& Id, const FObj& O) { Own.Timelines.Add(Id, ReadTimeline(O)); }); Each(TEXT("biomes"), [this](const FString& Id, const FObj& O) { Own.Biome(Id, O); });
	Now = Own; if (const FDim* D = Now.Dims.Find(DimId)) Dim = *D; UE_LOG(LogMCUnreal, Log, TEXT("ENV: %d dimension types, %d timelines, %d biomes"), Own.Dims.Num(), Own.Timelines.Num(), Own.Biomes.Num());
}

void FMCEnvironment::SyncRegistries(const TMap<FString, TArray<TPair<FString, FNbtTag>>>& All)
{
	Now = Own; Here.Reset(); Motes.Reset(); BiomeOrder.Reset(); Again(); const FObj Heard = MakeShared<FJsonObject>(), HeardDims = MakeShared<FJsonObject>(), HeardBiomes = MakeShared<FJsonObject>(); int32 Num[3] = {}; // nothing of the last server stays
	const auto Each = [&All](const TCHAR* Name, int32& Count, auto Do) { if (const auto* L = All.Find(Name)) for (const auto& E : *L) if (E.Value.Type == ENbtType::Compound) { ++Count; Do(E.Key, ToJson(E.Value)->AsObject()); } };
	Each(TEXT("minecraft:timeline"), Num[1], [this](const FString& Id, const FObj& O) { Now.Timelines.Add(Id, ReadTimeline(O)); }); Each(TEXT("minecraft:worldgen/biome"), Num[2], [&](const FString& Id, const FObj& O) { Now.Biome(Id, O); HeardBiomes->SetObjectField(Id, O); });
	const auto* Lines = All.Find(TEXT("minecraft:timeline")); Each(TEXT("minecraft:dimension_type"), Num[0], [&](const FString& Id, const FObj& O)
	{
		FDim D = ReadDim(O); TArray<FString> Named; for (const FString& T : D.Timelines) if (!T.StartsWith(TEXT("#"))) Named.Add(T); else if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:timeline"), T.Mid(1))) for (const int32 I : *Ids) if (Lines && Lines->IsValidIndex(I)) Named.Add((*Lines)[I].Key); // a tag stands for several
		D.Timelines = MoveTemp(Named); Now.Dims.Add(Id, MoveTemp(D)); HeardDims->SetObjectField(Id, O);
	});
	if (const auto* L = All.Find(TEXT("minecraft:worldgen/biome"))) for (const auto& E : *L) BiomeOrder.Add(E.Key); Heard->SetObjectField(TEXT("dimension_types"), HeardDims); Heard->SetObjectField(TEXT("biomes"), HeardBiomes); MCSoundLoops::SyncEnvironment(Heard);
	UE_LOG(LogMCUnreal, Log, TEXT("ENV: from the server: %d dimension types, %d timelines, %d biomes"), Num[0], Num[1], Num[2]);
}

void FMCEnvironment::SetDimensionType(const FString& Id, const FString& Level)
{
	LevelName = Level; const FDim* D = Now.Dims.Find(Id); if (!D) { UE_LOG(LogMCUnreal, Warning, TEXT("ENV: unknown dimension type %s"), *Id); return; } DimId = Id; Dim = *D; Here.Reset(); CamMix.Reset(); PrevMix.Reset(); Again();
	static const int32 Air = FMCAttr::Id(FString(TEXT("ambient_particles"))), Drip = FMCAttr::Id(FString(TEXT("default_dripstone_particle"))); bTimedMotes = false; for (const FTimed& T : Timed()) bTimedMotes |= T.Line->Keys.Contains(Air) || T.Line->Keys.Contains(Drip);
	UE_LOG(LogMCUnreal, Log, TEXT("ENV: dimension type %s y=%d..%d skylight=%d skybox=%s"), *Id, Dim.MinY, Dim.MinY + Dim.Height, Dim.bSkyLight, *Dim.Skybox);
}

// ---- what floats in the air of a place ----

static bool ReadMote(const FJsonObject& O, FMCMoteSpec& M)
{
	FString S; if (!O.TryGetStringField(TEXT("type"), S)) return false; M = FMCMoteSpec(*S); if (M.Type < 0) return false;
	const auto Color = [&O](const TCHAR* K, int32& To) { double N; if (O.TryGetNumberField(K, N)) { To = (int32)(uint32)(int64)N; return; } const TArray<FVal>& L = List(O, K); if (L.Num() < 3) return; uint32 C = 255; for (int32 I = 0; I < 4; ++I) { const int32 From = I ? I - 1 : 3; const uint32 B = L.IsValidIndex(From) ? (uint32)FMath::Clamp(FMath::FloorToInt32(L[From]->AsNumber() * 255), 0, 255) : 255; C = I ? C << 8 | B : B; } To = (int32)C; };
	Color(TEXT("color"), M.Color); Color(TEXT("from_color"), M.Color); Color(TEXT("to_color"), M.ToColor); for (const auto& N : { MakeTuple(TEXT("scale"), &M.Scale), MakeTuple(TEXT("power"), &M.Power), MakeTuple(TEXT("roll"), &M.Roll), MakeTuple(TEXT("radius"), &M.Radius), MakeTuple(TEXT("pop_chance"), &M.PopChance), MakeTuple(TEXT("burst_impulse_base"), &M.BaseScale) }) O.TryGetNumberField(N.Get<0>(), *N.Get<1>());
	for (const auto& N : { MakeTuple(TEXT("delay"), &M.Delay), MakeTuple(TEXT("water_blocks"), &M.WaterBlocks), MakeTuple(TEXT("duration"), &M.Duration), MakeTuple(TEXT("arrival_in_ticks"), &M.Duration) }) O.TryGetNumberField(N.Get<0>(), *N.Get<1>());
	const auto Place = [&M](const FJsonObject& From, const TCHAR* K, double Middle) { const TArray<FVal>& L = List(From, K); if (L.Num() == 3) for (int32 I = 0; I < 3; ++I) M.Target[I] = L[I]->AsNumber() + Middle; }; Place(O, TEXT("target"), 0); if (const FObj To = Sub(O, TEXT("destination"))) Place(*To, TEXT("pos"), 0.5);
	S.Reset(); if (const FObj Item = Sub(O, TEXT("item"))) Item->TryGetStringField(TEXT("id"), S); else O.TryGetStringField(TEXT("item"), S); if (!S.IsEmpty()) M.ItemId = FMath::Max(MCItemModels::IdOf(S), 0);
	S.Reset(); const FObj Block = Sub(O, TEXT("block_state")), Props = Block ? Sub(*Block, TEXT("Properties")) : nullptr; if (Block) Block->TryGetStringField(TEXT("Name"), S); else O.TryGetStringField(TEXT("block_state"), S); if (S.IsEmpty()) return true; S.RemoveFromStart(TEXT("minecraft:"));
	const int32 At = GMCBlockRegistry.States.IndexOfByPredicate([&](const FMCBlockState& B) { if (B.Name != S) return false; if (Props) for (const auto& P : Props->Values) if (const FString* V = B.Props.Find(FString(P.Key)); !V || *V != P.Value->AsString()) return false; return true; }); if (At >= 0) M.State = At; return true;
}
TSharedPtr<FMCMoteSpec> FMCEnvironment::Mote(const FObj& O) { if (!O) return nullptr; if (const auto* M = Motes.Find(O.Get())) return *M; FMCMoteSpec M; return Motes.Add(O.Get(), ReadMote(*O, M) ? MakeShared<FMCMoteSpec>(M) : TSharedPtr<FMCMoteSpec>()); } // the objects live as long as the registries

const FMCEnvironment::FHere& FMCEnvironment::ParticlesHere(int32 Nr)
{
	if (!BiomeOrder.IsValidIndex(Nr)) Nr = -1; if (const FHere* H = Here.Find(Nr)) return *H; FHere H; const auto Put = [this](const FObj& O, float Share, TArray<FAmbientParticle>& To) { double Chance = 0; const TSharedPtr<FMCMoteSpec> M = Mote(Sub(*O, TEXT("particle"))); O->TryGetNumberField(TEXT("probability"), Chance); if (M) To.Add({ M, (float)Chance * Share }); };
	const auto Add = [&](const FMotes& M) { if (M.bList && !M.bMore) H.List.Reset(); for (const FObj& O : M.List) Put(O, 1, H.List); if (const auto D = Mote(M.Drip)) H.Drip = D; }; Add(Dim.Motes); if (Nr >= 0) if (const FMotes* M = Now.BiomeMotes.Find(BiomeOrder[Nr])) Add(*M);
	static const int32 Air = FMCAttr::Id(FString(TEXT("ambient_particles"))); if (bTimedMotes) for (const FTimed& T : Timed()) if (const FMCTimeKeys* K = T.Line->Keys.Find(Air)) // between two keys some of both
	{
		int32 A, B; const float X = K->Between(T.Line->Period, T.Clock ? T.Clock->Total : 6000, A, B); TArray<FAmbientParticle> New; const auto From = [&](int32 I, float Share) { const TArray<FVal>* L = nullptr; if (Share > 0 && K->Things[I] && K->Things[I]->TryGetArray(L)) for (const FVal& V : *L) if (const FObj O = AsObject(V)) Put(O, Share, New); }; From(A, 1 - X); From(B, X); if (!K->How) H.List.Reset(); H.List.Append(MoveTemp(New));
	}
	if (bTimedMotes) if (const auto D = Mote(AsObject(TimelineValue(TEXT("minecraft:visual/default_dripstone_particle"))))) H.Drip = D; if (!H.Drip) H.Drip = MakeShared<FMCMoteSpec>(TEXT("dripping_dripstone_water")); return Here.Add(Nr, MoveTemp(H));
}
