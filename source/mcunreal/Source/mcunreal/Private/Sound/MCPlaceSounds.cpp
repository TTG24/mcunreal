#include "Sound/MCPlaceSounds.h"
#include "Dom/JsonObject.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCEnvironment.h"

namespace
{
using FJson = TSharedPtr<FJsonObject>; using FValue = TSharedPtr<FJsonValue>; struct FPlace { TOptional<FMCSongs> Songs; TOptional<FMCAir> Air; FValue Volume; }; using FPlaces = TMap<FString, FPlace>; const TCHAR* const Kinds[] = { TEXT("biomes"), TEXT("dimension_types") }; const TCHAR* const Front = TEXT("minecraft:audio/");
const FJsonObject* In(const FValue& V) { const FJson* O = nullptr; return V && V->TryGetObject(O) ? O->Get() : nullptr; } const FJsonObject* In(const FJsonObject* O, const TCHAR* Key) { return O ? In(O->TryGetField(Key)) : nullptr; }
FString SoundOf(const FJsonObject& O, const TCHAR* Key) { FString S; if (!O.TryGetStringField(Key, S)) if (const FJsonObject* D = In(&O, Key)) D->TryGetStringField(TEXT("sound_id"), S); return S; } // a name, or a sound that is described there
FMCSongs ReadSongs(const FJsonObject& O)
{
	FMCSongs R; const TPair<const TCHAR*, TOptional<FMCSong>*> All[] = { { TEXT("default"), &R.Usual }, { TEXT("creative"), &R.Creative }, { TEXT("underwater"), &R.Underwater } }; for (const auto& K : All) if (const FJsonObject* S = In(&O, K.Key)) { FMCSong& N = K.Value->Emplace(); N.Sound = SoundOf(*S, TEXT("sound")); S->TryGetNumberField(TEXT("min_delay"), N.Min); S->TryGetNumberField(TEXT("max_delay"), N.Max); S->TryGetBoolField(TEXT("replace_current_music"), N.bAtOnce); } return R;
}
FMCAir ReadAir(const FJsonObject& O)
{
	FMCAir R; R.Loop = SoundOf(O, TEXT("loop")); if (const FJsonObject* M = In(&O, TEXT("mood"))) { R.Mood = SoundOf(*M, TEXT("sound")); M->TryGetNumberField(TEXT("tick_delay"), R.MoodTicks); M->TryGetNumberField(TEXT("block_search_extent"), R.MoodReach); M->TryGetNumberField(TEXT("offset"), R.MoodAway); }
	TArray<FValue> All; if (const FValue V = O.TryGetField(TEXT("additions"))) All = V->Type == EJson::Array ? V->AsArray() : TArray<FValue>{ V }; for (const FValue& V : All) if (const FJsonObject* A = In(V)) { FMCAir::FNow& N = R.Now.AddDefaulted_GetRef(); N.Sound = SoundOf(*A, TEXT("sound")); A->TryGetNumberField(TEXT("tick_chance"), N.Chance); } return R;
}
void Read(const FJsonObject* All, bool bServer, FPlaces& Out)
{
	if (All) for (const auto& One : All->Values)
	{
		const FJsonObject* O = In(One.Value); if (bServer) O = In(O, TEXT("attributes")); FPlace& P = Out.Add(FString(One.Key)); if (!O) continue; auto Get = [&](const TCHAR* Key) { return O->TryGetField(bServer ? FString(Front) + Key : FString(Key)); }; auto Plain = [&](const TCHAR* Key) { const FJsonObject* V = In(Get(Key)); return V && V->HasField(TEXT("modifier")) ? In(V, TEXT("argument")) : V; };
		if (const FJsonObject* V = Plain(TEXT("ambient_sounds"))) P.Air = ReadAir(*V); if (const FJsonObject* V = Plain(TEXT("background_music"))) P.Songs = ReadSongs(*V); P.Volume = Get(TEXT("music_volume"));
	}
}
struct FKnown
{
	FPlaces Own[2], Now[2]; FKnown() { FString Text; FJson Root; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcaudioenv.json"); if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot read %s"), *Path); for (int32 I = 0; I < 2; ++I) { Read(In(Root.Get(), Kinds[I]), false, Own[I]); Now[I] = Own[I]; } }
	const FPlace* Biome() const { return Now[0].Find(FMCEnvironment::Get().BiomeName()); } const FPlace* World() const { return Now[1].Find(FMCEnvironment::Get().DimensionType()); }
}; FKnown& Known() { static FKnown K; return K; }
template <typename T, typename F> const T& Pick(TOptional<T> FPlace::* What, const TCHAR* Key, F&& Reader) // what changes with the time of day goes first
{
	static const T Nothing; static FValue Last; static T Timed; if (const FValue V = FMCEnvironment::Get().TimelineValue(FString(Front) + Key)) { if (V != Last) { Last = V; const FJsonObject* O = In(V); Timed = O ? Reader(*O) : T(); } return Timed; } for (const FPlace* P : { Known().Biome(), Known().World() }) if (P && P->*What) return *(P->*What); return Nothing;
}
}
const FMCSongs& MCPlaceSounds::Songs() { return Pick(&FPlace::Songs, TEXT("background_music"), ReadSongs); }
const FMCAir& MCPlaceSounds::Air() { return Pick(&FPlace::Air, TEXT("ambient_sounds"), ReadAir); }
float MCPlaceSounds::Volume() { const FString Key = FString(Front) + TEXT("music_volume"); FVector4f V(1, 0, 0, 0); for (const FPlace* P : { Known().World(), Known().Biome() }) if (P && P->Volume) V = FMCEnvironment::ApplyRaw(P->Volume, Key, V); return FMath::Clamp(FMCEnvironment::Get().AfterTimelines(Key, V).X, 0.0f, 1.0f); }
void MCPlaceSounds::FromServer(const FJsonObject& Raw) { for (int32 I = 0; I < 2; ++I) { FPlaces& P = Known().Now[I]; P = Known().Own[I]; Read(In(&Raw, Kinds[I]), true, P); } }
