#include "World/MCEnvironment.h"
#include "MCUnreal.h"
#include "Gui/MCHud.h" // GMCHud.Boss.DarkenScreen()/WorldFog(): boss fog + darkening ramp (GameRenderer.java:297-305)
#include "Net/MCBuffer.h"   // FNbtTag
#include "Net/MCTagStore.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"
#include "World/Particles/MCParticleCore.h"
#include "Sound/MCSoundLoops.h" // SyncEnvironment
#include "Dom/JsonValue.h"
#include "Net/MCProtocol.h" // GMC264TickRateManager.RunsNormally(): ClientLevel.java:306 / GameRenderer.java:296 freeze gates
#include "Player/MCOptions.h" // GMCOptions.Get: cloudRange, hideLightningFlashes, darknessEffectScale
#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	FVector4f Rgb24(uint32 C) { return FVector4f(((C >> 16) & 255) / 255.0f, ((C >> 8) & 255) / 255.0f, (C & 255) / 255.0f, 1.0f); }
	FVector4f ParseValue(const TSharedPtr<FJsonValue>& V)
	{
		FString S;
		if (V->Type == EJson::String && V->TryGetString(S) && S.StartsWith(TEXT("#")))
		{
			const uint32 C = (uint32)FCString::Strtoui64(*S + 1, nullptr, 16);
			FVector4f R = Rgb24(C); if (S.Len() == 9) R.W = (C >> 24) / 255.0f;
			return R;
		}
		bool B; if (V->Type == EJson::Boolean && V->TryGetBool(B)) return FVector4f(B ? 1.0f : 0.0f, 0, 0, 0);
		double D; if (V->TryGetNumber(D)) return FVector4f((float)D, 0, 0, 0);
		static const TCHAR* const Moon[8] = { TEXT("full_moon"), TEXT("waning_gibbous"), TEXT("third_quarter"), TEXT("waning_crescent"), TEXT("new_moon"), TEXT("waxing_crescent"), TEXT("first_quarter"), TEXT("waxing_gibbous") }; // MoonPhase
		for (int32 i = 0; i < 8; ++i) if (S == Moon[i]) return FVector4f((float)i, 0, 0, 0);
		return FVector4f(0, 0, 0, 0);
	}
	bool IsStep(const FString& Key) // AttributeType.ofNotInterpolated: a keyframe holds until the next one, and nothing lies between two ticks
	{
		static const TSet<FString> S = { TEXT("minecraft:gameplay/creaking_active"), TEXT("minecraft:audio/firefly_bush_sounds"), TEXT("minecraft:gameplay/water_evaporates"), TEXT("minecraft:gameplay/piglins_zombify"), TEXT("minecraft:gameplay/fast_lava"),
			TEXT("minecraft:visual/moon_phase"), TEXT("minecraft:visual/has_sky_occluder"), TEXT("minecraft:visual/default_dripstone_particle"), TEXT("minecraft:audio/background_music"), TEXT("minecraft:audio/ambient_sounds") };
		return S.Contains(Key);
	}
	bool IsJsonAttr(const FString& Key) { return Key == TEXT("minecraft:visual/ambient_particles") || Key == TEXT("minecraft:visual/default_dripstone_particle") || Key == TEXT("minecraft:audio/background_music") || Key == TEXT("minecraft:audio/ambient_sounds"); }
	// EasingType: 0 linear, 1 constant, 2 cubic_bezier, then in_*, in_out_* and out_* of these
	const TCHAR* const EaseNames[10] = { TEXT("back"), TEXT("bounce"), TEXT("circ"), TEXT("cubic"), TEXT("elastic"), TEXT("expo"), TEXT("quad"), TEXT("quart"), TEXT("quint"), TEXT("sine") };
	uint8 EaseOf(const FString& In) { FString S = In; S.RemoveFromStart(TEXT("minecraft:")); if (S == TEXT("constant")) return 1; for (int32 i = 0; i < 10; ++i) for (int32 k = 0; k < 3; ++k) if (S == FString(k == 0 ? TEXT("in_") : k == 1 ? TEXT("in_out_") : TEXT("out_")) + EaseNames[i]) return (uint8)(3 + k * 10 + i); return 0; }
	float EaseIn(int32 Kind, float x);
	float EaseOut(int32 Kind, float x) // Ease.java
	{
		switch (Kind)
		{
		case 0: { const float d = x - 1.0f; return 1.0f + 2.70158f * d * d * d + 1.70158f * d * d; }
		case 1: { const auto Q = [x](float C) { return 7.5625f * (x - C) * (x - C); }; return x < 0.36363637f ? Q(0.0f) : x < 0.72727275f ? Q(0.54545456f) + 0.75f : x < 0.9090909090909091 ? Q(0.8181818f) + 0.9375f : Q(0.95454544f) + 0.984375f; }
		case 2: return FMath::Sqrt(1.0f - (x - 1.0f) * (x - 1.0f));
		case 4: return x == 0.0f || x == 1.0f ? x : (float)(FMath::Pow(2.0, -10.0 * x) * FMath::Sin((x * 10.0 - 0.75) * (UE_DOUBLE_PI * 2.0 / 3.0)) + 1.0);
		case 5: return x == 1.0f ? 1.0f : 1.0f - (float)FMath::Pow(2.0, -10.0 * x);
		case 9: return FMath::Sin(x * UE_HALF_PI);
		default: return 1.0f - EaseIn(Kind, 1.0f - x); // cubic, quad, quart, quint
		}
	}
	float EaseIn(int32 Kind, float x)
	{
		switch (Kind)
		{
		case 0: return x * x * (2.70158f * x - 1.70158f); case 1: return 1.0f - EaseOut(1, 1.0f - x); case 2: return 1.0f - FMath::Sqrt(1.0f - x * x); case 3: return x * x * x;
		case 4: return x == 0.0f || x == 1.0f ? x : (float)(-FMath::Pow(2.0, 10.0 * x - 10.0) * FMath::Sin((x * 10.0 - 10.75) * (UE_DOUBLE_PI * 2.0 / 3.0)));
		case 5: return x == 0.0f ? 0.0f : (float)FMath::Pow(2.0, 10.0 * x - 10.0); case 6: return x * x; case 7: return x * x * x * x; case 8: return x * x * x * x * x; default: return 1.0f - FMath::Cos(x * UE_HALF_PI);
		}
	}
	float EaseInOut(int32 Kind, float x)
	{
		if (Kind == 0) { if (x < 0.5f) return 4.0f * x * x * (7.189819f * x - 2.5949094f) / 2.0f; const float d = 2.0f * x - 2.0f; return (d * d * (3.5949094f * d + 2.5949094f) + 2.0f) / 2.0f; }
		if (Kind == 4) { if (x == 0.0f || x == 1.0f) return x; const double S = FMath::Sin((20.0 * x - 11.125) * (UE_DOUBLE_PI * 4.0 / 9.0)); return x < 0.5f ? (float)(-(FMath::Pow(2.0, 20.0 * x - 10.0) * S) / 2.0) : (float)(FMath::Pow(2.0, -20.0 * x + 10.0) * S / 2.0 + 1.0); }
		if (Kind == 9) return -(FMath::Cos(UE_PI * x) - 1.0f) / 2.0f;
		return x < 0.5f ? EaseIn(Kind, 2.0f * x) / 2.0f : 1.0f - EaseIn(Kind, 2.0f - 2.0f * x) / 2.0f; // the others are the two halves of in
	}
	// AttributeModifier.OperationId; colours have their own kinds, because addition and blending treat them differently (ColorModifier.java, FloatModifier.java, BooleanModifier.java).
	enum EMod : uint8 { ModOverride, ModMultiply, ModMaximum, ModMinimum, ModAdd, ModSubtract, ModBlend, ModAddRgb, ModSubtractRgb, ModBlendRgb, ModGray, ModAnd, ModNand, ModOr, ModNor, ModXor, ModXnor };
	bool IsColorAttr(const FString& Key) { return Key.EndsWith(TEXT("_color")) || Key.EndsWith(TEXT("_tint")); }
	uint8 ParseMod(const FString& S, bool bColor)
	{
		static const TMap<FString, uint8> M = { { TEXT("multiply"), ModMultiply }, { TEXT("maximum"), ModMaximum }, { TEXT("minimum"), ModMinimum }, { TEXT("add"), ModAdd }, { TEXT("subtract"), ModSubtract }, { TEXT("alpha_blend"), ModBlend },
			{ TEXT("blend_to_gray"), ModGray }, { TEXT("and"), ModAnd }, { TEXT("nand"), ModNand }, { TEXT("or"), ModOr }, { TEXT("nor"), ModNor }, { TEXT("xor"), ModXor }, { TEXT("xnor"), ModXnor } };
		const uint8* F = M.Find(S); if (!F) return ModOverride;
		return bColor && *F >= ModAdd && *F <= ModBlend ? *F + (ModAddRgb - ModAdd) : *F;
	}
	// One value or modifier argument of an attribute: a plain value, {value, alpha} (FloatWithAlpha) or {brightness, factor} (BlendToGray).
	FVector4f ParseArg(const FString& Key, uint8 Mod, const TSharedPtr<FJsonValue>& V)
	{
		if (!V) return FVector4f(0, 0, 0, 0);
		const TSharedPtr<FJsonObject>* O = nullptr; double A = 0, B = 1;
		if (V->Type == EJson::Object && V->TryGetObject(O))
		{
			(*O)->TryGetNumberField(Mod == ModGray ? TEXT("brightness") : TEXT("value"), A); (*O)->TryGetNumberField(Mod == ModGray ? TEXT("factor") : TEXT("alpha"), B);
			return FVector4f((float)A, (float)B, 0, 0);
		}
		if (IsColorAttr(Key) && Mod != ModGray)
		{
			const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
			if (V->Type == EJson::Array && V->TryGetArray(L) && L->Num() >= 3) return FVector4f((float)(*L)[0]->AsNumber(), (float)(*L)[1]->AsNumber(), (float)(*L)[2]->AsNumber(), L->Num() > 3 ? (float)(*L)[3]->AsNumber() : 1.0f); // ExtraCodecs.java:139-150
			if (V->Type == EJson::Number) { const uint32 C = (uint32)(int64)V->AsNumber(); FVector4f R = Rgb24(C); if (C >> 24) R.W = (C >> 24) / 255.0f; return R; }
		}
		FVector4f R = ParseValue(V); if (Mod == ModBlend) R.Y = 1.0f; // FloatWithAlpha(value): alpha 1
		return R;
	}
	TSharedPtr<FJsonValue> TagToJson(const FNbtTag& T) // the registry packets carry NBT; one reader for both
	{
		switch (T.Type)
		{
		case ENbtType::Byte: return MakeShared<FJsonValueNumber>(T.B); case ENbtType::Short: return MakeShared<FJsonValueNumber>(T.S); case ENbtType::Int: return MakeShared<FJsonValueNumber>(T.I);
		case ENbtType::Long: return MakeShared<FJsonValueNumber>((double)T.L); case ENbtType::Float: return MakeShared<FJsonValueNumber>(T.F); case ENbtType::Double: return MakeShared<FJsonValueNumber>(T.D);
		case ENbtType::String: return MakeShared<FJsonValueString>(T.Str);
		case ENbtType::IntArray: { TArray<TSharedPtr<FJsonValue>> L; for (const int32 I : T.IntArray) L.Add(MakeShared<FJsonValueNumber>(I)); return MakeShared<FJsonValueArray>(L); }
		case ENbtType::List: { TArray<TSharedPtr<FJsonValue>> L; for (const TUniquePtr<FNbtTag>& E : T.List) if (E) L.Add(TagToJson(*E)); return MakeShared<FJsonValueArray>(L); }
		case ENbtType::Compound: { TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>(); for (const auto& KV : T.Compound) if (KV.Value) O->SetField(KV.Key, TagToJson(*KV.Value)); return MakeShared<FJsonValueObject>(O); }
		default: return MakeShared<FJsonValueNull>();
		}
	}
	bool ReadFlag(const TSharedPtr<FJsonObject>& O, const TCHAR* K, bool Def) { const TSharedPtr<FJsonValue> V = O->TryGetField(K); return V ? ParseValue(V).X != 0.0f : Def; } // NBT has bytes for booleans
	int32 ParseColor(const TSharedPtr<FJsonObject>& O, const TCHAR* K, int32 Def) { FString S; return O->TryGetStringField(K, S) ? (int32)FCString::Strtoui64(*S + 1, nullptr, 16) : Def; }
	FVector3f Lerp3(float A, const FVector3f& X, const FVector3f& Y) { return X + (Y - X) * A; }
	FVector3f Clamp01(const FVector3f& V) { return FVector3f(FMath::Clamp(V.X, 0.f, 1.f), FMath::Clamp(V.Y, 0.f, 1.f), FMath::Clamp(V.Z, 0.f, 1.f)); }
	// EnvironmentAttributeProbe.ValueProbe.get (:67-73): partialTickLerp(previous-tick sample, current-tick sample).
	// ANGLE_DEGREES = ofDegrees(90) (AttributeTypes.java): wrap delta, |delta| >= 90 -> to. RGB/ARGB_COLOR = ARGB.srgbLerp
	// vec3/vec4 = plain per-component lerp (ARGB.java:259-265); FLOAT = Mth.lerp (LerpFunction.java). Same result either way.
	FVector4f LerpAttrPartial(const FString& Name, const FVector4f& A, const FVector4f& B, float P)
	{
		if (Name.Contains(TEXT("angle"))) { const float D = FMath::FindDeltaAngleDegrees(A.X, B.X); return FVector4f(FMath::Abs(D) >= 90.0f ? B.X : A.X + P * D, A.Y, A.Z, A.W); }
		return A + (B - A) * P;
	}

	// EnvironmentAttributes.java defaults of the visual attributes.
	const TMap<FString, FVector4f>& Defaults()
	{
		static const TMap<FString, FVector4f> D = {
			{ TEXT("fog_color"), Rgb24(0) }, { TEXT("fog_start_distance"), FVector4f(0, 0, 0, 0) }, { TEXT("fog_end_distance"), FVector4f(1024, 0, 0, 0) },
			{ TEXT("sky_fog_end_distance"), FVector4f(512, 0, 0, 0) }, { TEXT("cloud_fog_end_distance"), FVector4f(2048, 0, 0, 0) },
			{ TEXT("has_sky_occluder"), FVector4f(0, 0, 0, 0) }, { TEXT("water_fog_color"), Rgb24((uint32)-16448205) }, { TEXT("water_fog_start_distance"), FVector4f(-8, 0, 0, 0) }, { TEXT("water_fog_end_distance"), FVector4f(96, 0, 0, 0) },
			{ TEXT("sky_color"), Rgb24(0) }, { TEXT("sunrise_sunset_color"), FVector4f(0, 0, 0, 0) }, { TEXT("cloud_color"), FVector4f(0, 0, 0, 0) }, { TEXT("cloud_height"), FVector4f(192.33f, 0, 0, 0) },
			{ TEXT("sun_angle"), FVector4f(0, 0, 0, 0) }, { TEXT("moon_angle"), FVector4f(0, 0, 0, 0) }, { TEXT("star_angle"), FVector4f(0, 0, 0, 0) }, { TEXT("star_brightness"), FVector4f(0, 0, 0, 0) },
			{ TEXT("block_light_tint"), Rgb24((uint32)-10100) }, { TEXT("sky_light_color"), Rgb24(0xffffff) }, { TEXT("sky_light_factor"), FVector4f(1, 0, 0, 0) },
			{ TEXT("minecraft:gameplay/piglins_zombify"), FVector4f(1, 0, 0, 0) }, { TEXT("minecraft:audio/music_volume"), FVector4f(1, 0, 0, 0) }, { TEXT("night_vision_color"), Rgb24((uint32)-6710887) }, { TEXT("ambient_light_color"), Rgb24(0) } };
		return D;
	}
}

FMCEnvironment& FMCEnvironment::Get()
{
	static FMCEnvironment E = [] { FMCEnvironment N; N.Load(); return N; }();
	return E;
}

void FMCEnvironment::Load()
{
	FString Text; TSharedPtr<FJsonObject> Root;
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcenv.json");
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		UE_LOG(LogMCUnreal, Error, TEXT("ENV: cannot load %s (run Tools/build_environment.py)"), *Path);
		return;
	}
	for (const auto& KV : Root->GetObjectField(TEXT("dimension_types"))->Values) CoreDims.Add(FString(KV.Key), ReadDim(KV.Value->AsObject()));
	for (const auto& KV : Root->GetObjectField(TEXT("timelines"))->Values) CoreTimelines.Add(FString(KV.Key), ReadTimeline(KV.Value->AsObject()));
	for (const auto& KV : Root->GetObjectField(TEXT("biomes"))->Values) { const TSharedPtr<FJsonObject>& O = KV.Value->AsObject(); CoreBiomes.Add(FString(KV.Key), ReadBiome(O)); ReadAttributes(O, CoreBiomeAttr.Add(FString(KV.Key))); CoreBiomeParticles.Add(FString(KV.Key), ReadParticles(O)); }
	Dims = CoreDims; Timelines = CoreTimelines; Biomes = CoreBiomes; BiomeAttr = CoreBiomeAttr; BiomeParticles = CoreBiomeParticles;
	UE_LOG(LogMCUnreal, Log, TEXT("ENV: %d dimension types, %d timelines, %d biomes"), Dims.Num(), Timelines.Num(), Biomes.Num());
}

void FMCEnvironment::ReadAttributes(const TSharedPtr<FJsonObject>& O, TMap<FString, FEntry>& Out) // EnvironmentAttributeMap.CODEC: a plain value overrides, else {modifier, argument}
{
	const TSharedPtr<FJsonObject>* A = nullptr; if (!O->TryGetObjectField(TEXT("attributes"), A)) return;
	for (const auto& KV : (*A)->Values)
	{
		const FString Key(KV.Key); if (Key.Contains(TEXT("particle")) || !(Key.StartsWith(TEXT("minecraft:visual/")) || Key == TEXT("minecraft:gameplay/sky_light_level") || Key == TEXT("minecraft:gameplay/fast_lava")
			|| Key == TEXT("minecraft:gameplay/water_evaporates") || Key == TEXT("minecraft:gameplay/piglins_zombify") || Key == TEXT("minecraft:gameplay/creaking_active") || Key == TEXT("minecraft:audio/firefly_bush_sounds"))) continue; // KEEP of build_environment.py; the sounds are read in MCSoundLoops.cpp
		const TSharedPtr<FJsonObject>* E = nullptr; FEntry N;
		if (KV.Value->Type == EJson::Object && KV.Value->TryGetObject(E) && (*E)->HasField(TEXT("modifier"))) { N.Mod = ParseMod((*E)->GetStringField(TEXT("modifier")), IsColorAttr(Key)); N.Arg = ParseArg(Key, N.Mod, (*E)->TryGetField(TEXT("argument"))); }
		else N.Arg = ParseArg(Key, ModOverride, KV.Value);
		Out.Add(Key, N);
	}
}

// ---- particles of a place
static bool MCEnv_Particle(const TSharedPtr<FJsonObject>& O, mcp::ParticleOptions& Out) // ParticleTypes.CODEC: "type" and the options of that type
{
	FString T; if (!O || !O->TryGetStringField(TEXT("type"), T)) return false; Out = mcp::ParticleOptions(*T); if (Out.Type < 0) return false;
	const auto Color = [&O](const TCHAR* K, int32& C) // an int, or three or four floats
	{
		const TArray<TSharedPtr<FJsonValue>>* L = nullptr; double N = 0; if (O->TryGetNumberField(K, N)) { C = (int32)(uint32)(int64)N; return; }
		if (!O->TryGetArrayField(K, L) || L->Num() < 3) return; const auto B = [L](int32 I) { return (uint32)FMath::Clamp(FMath::FloorToInt32((*L)[I]->AsNumber() * 255.0), 0, 255); };
		C = (int32)((L->Num() > 3 ? B(3) : 255u) << 24 | B(0) << 16 | B(1) << 8 | B(2));
	};
	const auto Num = [&O](const TCHAR* K, float& F) { double N = 0; if (O->TryGetNumberField(K, N)) F = (float)N; };
	Color(TEXT("color"), Out.Color); Color(TEXT("from_color"), Out.Color); Color(TEXT("to_color"), Out.ToColor); Num(TEXT("scale"), Out.Scale); Num(TEXT("power"), Out.Power); Num(TEXT("roll"), Out.Roll);
	Num(TEXT("radius"), Out.Radius); Num(TEXT("pop_chance"), Out.PopChance); Num(TEXT("burst_impulse_base"), Out.BaseScale); // current_down, bubble_column_up, geyser_base and geyser_poof
	const auto Int = [&O](const TCHAR* K, int32& I) { double N = 0; if (O->TryGetNumberField(K, N)) I = (int32)N; }; Int(TEXT("delay"), Out.Delay); Int(TEXT("water_blocks"), Out.WaterBlocks); Int(TEXT("duration"), Out.Duration); Int(TEXT("arrival_in_ticks"), Out.Duration); // shriek, geysers, trail, vibration
	const auto Vec = [&Out](const FJsonObject& From, const TCHAR* K, double Add) { const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (From.TryGetArrayField(K, L) && L->Num() == 3) Out.Target = FVector((*L)[0]->AsNumber(), (*L)[1]->AsNumber(), (*L)[2]->AsNumber()) + FVector(Add); };
	Vec(*O, TEXT("target"), 0.0); if (const TSharedPtr<FJsonObject>* Dest = nullptr; O->TryGetObjectField(TEXT("destination"), Dest)) Vec(**Dest, TEXT("pos"), 0.5); // Vec3; BlockPositionSource gives the middle of its block, an entity is not allowed there (VibrationParticleOption.java:14)
	const TSharedPtr<FJsonObject>* Sub = nullptr; FString Name;
	if (O->TryGetObjectField(TEXT("item"), Sub)) (*Sub)->TryGetStringField(TEXT("id"), Name); else O->TryGetStringField(TEXT("item"), Name);
	if (!Name.IsEmpty()) Out.ItemId = FMath::Max(0, MCItemModels::IdOf(Name));
	Name.Reset(); const TSharedPtr<FJsonObject>* Props = nullptr;
	if (O->TryGetObjectField(TEXT("block_state"), Sub)) { (*Sub)->TryGetStringField(TEXT("Name"), Name); (*Sub)->TryGetObjectField(TEXT("Properties"), Props); } else O->TryGetStringField(TEXT("block_state"), Name);
	if (!Name.IsEmpty())
	{
		Name.RemoveFromStart(TEXT("minecraft:"));
		for (uint32 I = 0; const FMCBlockState* S = GMCBlockRegistry.GetState(I); ++I) // the first state of the block with the named properties
		{
			FString N = S->Name; N.RemoveFromStart(TEXT("minecraft:")); if (N != Name) continue;
			bool bSame = true; if (Props) for (const auto& KV : (*Props)->Values) { const FString* V = S->Props.Find(FString(KV.Key)); bSame &= V && *V == KV.Value->AsString(); }
			if (bSame) { Out.State = I; break; }
		}
	}
	return true;
}

FMCEnvironment::FParticleSet FMCEnvironment::ReadParticles(const TSharedPtr<FJsonObject>& O)
{
	FParticleSet P; const TSharedPtr<FJsonObject> *A = nullptr, *E = nullptr; if (!O->TryGetObjectField(TEXT("attributes"), A)) return P;
	if (TSharedPtr<FJsonValue> V = (*A)->TryGetField(TEXT("minecraft:visual/ambient_particles")))
	{
		FString Mod; if (V->Type == EJson::Object && V->TryGetObject(E)) { (*E)->TryGetStringField(TEXT("modifier"), Mod); V = (*E)->TryGetField(TEXT("argument")); }
		P.bList = true; P.bAppend = Mod == TEXT("append"); const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
		if (V && V->TryGetArray(L)) for (const auto& X : *L) if (const TSharedPtr<FJsonObject>* One = nullptr; X->TryGetObject(One)) P.List.Add(*One);
	}
	if ((*A)->TryGetObjectField(TEXT("minecraft:visual/default_dripstone_particle"), E)) { const TSharedPtr<FJsonObject>* Arg = nullptr; P.Drip = (*E)->TryGetObjectField(TEXT("argument"), Arg) ? *Arg : *E; }
	return P;
}

const FMCEnvironment::FParticlesHere& FMCEnvironment::ParticlesHere(int32 BiomeIdIn)
{
	const int32 Key = BiomeOrder.IsValidIndex(BiomeIdIn) ? BiomeIdIn : -1; if (const FParticlesHere* H = HereCache.Find(Key)) return *H;
	const auto Put = [this](const FJsonObject& O, float Share, TArray<FAmbientParticle>& To) // AmbientParticle.CODEC
	{
		const TSharedPtr<FJsonObject>* Pt = nullptr; double Chance = 0; if (!O.TryGetObjectField(TEXT("particle"), Pt) || !Parsed(*Pt)) return; O.TryGetNumberField(TEXT("probability"), Chance);
		FAmbientParticle& N = To.AddDefaulted_GetRef(); N.Type = ParsedParticles[Pt->Get()]; N.Chance = (float)Chance * Share;
	};
	FParticlesHere R; const auto Add = [&](const FParticleSet& S)
	{
		if (S.bList && !S.bAppend) R.List.Reset();
		for (const auto& O : S.List)
		{
			Put(*O, 1.0f, R.List);
		}
		if (S.Drip && Parsed(S.Drip)) R.Drip = ParsedParticles[S.Drip.Get()];
	};
	if (const FDim* D = Dims.Find(DimId)) Add(D->Particles);
	if (Key >= 0) if (const FParticleSet* B = BiomeParticles.Find(BiomeOrder[Key])) Add(*B);
	if (const FDim* D = bTimedParticles ? Dims.Find(DimId) : nullptr) for (const FString& TId : D->Timelines)
	{
		const FTimeline* T = Timelines.Find(TId); const FJsonTrack* K = T ? T->Json.Find(TEXT("minecraft:visual/ambient_particles")) : nullptr; if (!K) continue; const FClock* C = Clocks.Find(T->Clock);
		int32 A = 0, B = 0; const float X = Segment(*K, T->Period, C ? C->Total : 6000, A, B); TArray<FAmbientParticle> Arg; // LerpFunction.ofListCrossFade: both lists with their share, one alone at 0 and 1
		const auto From = [&](int32 I, float Share) { const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (K->Values[I] && K->Values[I]->TryGetArray(L)) for (const auto& V : *L) if (const TSharedPtr<FJsonObject>* One = nullptr; V && V->TryGetObject(One)) Put(**One, Share, Arg); };
		if (X != 1.0f) From(A, 1.0f - X); if (X != 0.0f) From(B, X); if (K->Mod == 0) R.List.Reset(); R.List.Append(MoveTemp(Arg));
	}
	if (const TSharedPtr<FJsonValue> V = bTimedParticles ? TimelineValue(TEXT("minecraft:visual/default_dripstone_particle")) : nullptr) if (const TSharedPtr<FJsonObject>* O = nullptr; V->TryGetObject(O) && Parsed(*O)) R.Drip = ParsedParticles[O->Get()];
	if (!R.Drip) R.Drip = MakeShared<mcp::ParticleOptions>(TEXT("dripping_dripstone_water"));
	return HereCache.Add(Key, MoveTemp(R));
}
const mcp::ParticleOptions* FMCEnvironment::Parsed(const TSharedPtr<FJsonObject>& O) const // null: not a particle
{
	if (const TSharedPtr<mcp::ParticleOptions>* K = ParsedParticles.Find(O.Get())) return K->Get(); mcp::ParticleOptions Opt; const bool bOk = MCEnv_Particle(O, Opt);
	return ParsedParticles.Add(O.Get(), bOk ? MakeShared<mcp::ParticleOptions>(Opt) : TSharedPtr<mcp::ParticleOptions>()).Get();
}
TSharedPtr<FJsonValue> FMCEnvironment::TimelineValue(const FString& Attribute) const // the last timeline that has it wins: they all override
{
	TSharedPtr<FJsonValue> Out; if (const FDim* D = Dims.Find(DimId)) for (const FString& TId : D->Timelines)
	{
		const FTimeline* T = Timelines.Find(TId); const FJsonTrack* K = T ? T->Json.Find(Attribute) : nullptr; if (!K) continue; const FClock* C = Clocks.Find(T->Clock);
		int32 A = 0, B = 0; const float X = Segment(*K, T->Period, C ? C->Total : 6000, A, B); Out = K->Values[X >= 1.0f ? B : A];
	}
	return Out;
}
FVector4f FMCEnvironment::AfterTimelines(const FString& Attribute, const FVector4f& In) const
{
	FVector4f V = In; if (const FDim* D = Dims.Find(DimId)) for (const FString& TId : D->Timelines) if (const FTimeline* T = Timelines.Find(TId)) if (const FTrack* K = T->Tracks.Find(Attribute)) { const FClock* C = Clocks.Find(T->Clock); V = Apply(K->Mod, V, Sample(*K, T->Period, C ? C->Total : 6000)); }
	return V;
}
FVector4f FMCEnvironment::ApplyRaw(const TSharedPtr<FJsonValue>& Entry, const FString& Key, const FVector4f& V)
{
	const TSharedPtr<FJsonObject>* E = nullptr; if (!Entry) return V; if (Entry->Type == EJson::Object && Entry->TryGetObject(E) && (*E)->HasField(TEXT("modifier"))) { const uint8 Mod = ParseMod((*E)->GetStringField(TEXT("modifier")), IsColorAttr(Key)); return Apply(Mod, V, ParseArg(Key, Mod, (*E)->TryGetField(TEXT("argument")))); }
	return ParseArg(Key, ModOverride, Entry);
}
const TArray<FMCEnvironment::FAmbientParticle>& FMCEnvironment::AmbientParticles(int32 Id) { return ParticlesHere(Id).List; }
const mcp::ParticleOptions& FMCEnvironment::DripstoneParticle(int32 Id) { return *ParticlesHere(Id).Drip; }
bool FMCEnvironment::FlagAt(const TCHAR* Attribute, int32 Id) const
{
	FBiomeMix M; if (BiomeOrder.IsValidIndex(Id)) M.Emplace(BiomeOrder[Id], 1.0f); return ValueAt(Attribute, M.Num() ? &M : nullptr).X != 0.0f;
}

FMCEnvironment::FDim FMCEnvironment::ReadDim(const TSharedPtr<FJsonObject>& O) // DimensionType.java:81-105
{
	FDim D; D.Particles = ReadParticles(O); ReadAttributes(O, D.Attr); FString S;
	const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (O->TryGetArrayField(TEXT("timelines"), L)) { for (const auto& T : *L) D.Timelines.Add(T->AsString()); } else if (O->TryGetStringField(TEXT("timelines"), S)) D.Timelines.Add(S); // a "#tag" is resolved by SyncRegistries
	O->TryGetNumberField(TEXT("min_y"), D.MinY); O->TryGetNumberField(TEXT("height"), D.Height); D.bSkyLight = ReadFlag(O, TEXT("has_skylight"), true); D.bCeiling = ReadFlag(O, TEXT("has_ceiling"), false);
	double Amb = 0; if (O->TryGetNumberField(TEXT("ambient_light"), Amb)) D.Ambient = (float)Amb;
	D.bNetherShade = O->TryGetStringField(TEXT("cardinal_light"), S) && S == TEXT("nether");
	if (!O->TryGetStringField(TEXT("skybox"), D.Skybox)) D.Skybox = TEXT("overworld");
	O->TryGetStringField(TEXT("default_clock"), D.Clock); return D;
}

FMCEnvironment::FTimeline FMCEnvironment::ReadTimeline(const TSharedPtr<FJsonObject>& O) // Timeline.java:37-45
{
	FTimeline T; if (!O->TryGetStringField(TEXT("clock"), T.Clock)) T.Clock = TEXT("minecraft:overworld");
	if (!O->TryGetNumberField(TEXT("period"), T.Period)) O->TryGetNumberField(TEXT("period_ticks"), T.Period);
	const TSharedPtr<FJsonObject>* Tracks = nullptr; if (!O->TryGetObjectField(TEXT("tracks"), Tracks)) return T;
	for (const auto& TK : (*Tracks)->Values)
	{
		const FString Key(TK.Key); const TSharedPtr<FJsonObject>* JP = nullptr; const TArray<TSharedPtr<FJsonValue>>* Frames = nullptr;
		if (!TK.Value->TryGetObject(JP) || !(*JP)->TryGetArrayField(TEXT("keyframes"), Frames) || !Frames->Num()) continue; const TSharedPtr<FJsonObject>& J = *JP;
		const bool bJson = IsJsonAttr(Key); FTrack R; FJsonTrack JR; const TSharedPtr<FJsonObject>* Bez = nullptr; FString Text;
		if (J->TryGetStringField(TEXT("modifier"), Text)) { R.Mod = ParseMod(Text, IsColorAttr(Key)); JR.Mod = Text == TEXT("append") ? 1 : 0; }
		if (IsStep(Key)) R.Ease = 1; else if (J->TryGetObjectField(TEXT("ease"), Bez)) { R.Ease = 2; int32 i = 0; const TArray<TSharedPtr<FJsonValue>>* Pts = nullptr; if ((*Bez)->TryGetArrayField(TEXT("cubic_bezier"), Pts)) for (const auto& B : *Pts) if (i < 4) R.Bez[i++] = (float)B->AsNumber(); }
		else if (J->TryGetStringField(TEXT("ease"), Text)) R.Ease = EaseOf(Text);
		for (const auto& K : *Frames)
		{
			const TSharedPtr<FJsonObject>* KO = nullptr; const TArray<TSharedPtr<FJsonValue>>* KA = nullptr;
			if (K->Type == EJson::Object && K->TryGetObject(KO)) { R.Ticks.Add((int32)(*KO)->GetNumberField(TEXT("ticks"))); if (bJson) JR.Values.Add((*KO)->TryGetField(TEXT("value"))); else R.Values.Add(ParseArg(Key, R.Mod, (*KO)->TryGetField(TEXT("value")))); }
			else if (K->TryGetArray(KA) && KA->Num() > 1) { R.Ticks.Add((int32)(*KA)[0]->AsNumber()); if (bJson) JR.Values.Add((*KA)[1]); else R.Values.Add(ParseArg(Key, R.Mod, (*KA)[1])); }
		}
		if (!R.Ticks.Num()) continue; if (bJson) { JR.Ease = R.Ease; FMemory::Memcpy(JR.Bez, R.Bez, sizeof(R.Bez)); JR.Ticks = MoveTemp(R.Ticks); T.Json.Add(Key, MoveTemp(JR)); } else T.Tracks.Add(Key, MoveTemp(R));
	}
	return T;
}

FMCBiomeInfo FMCEnvironment::ReadBiome(const TSharedPtr<FJsonObject>& O) // Biome.NETWORK_CODEC (Biome.java:59-66), BiomeSpecialEffects.CODEC
{
	FMCBiomeInfo B; double V = 0; FString M;
	if (O->TryGetNumberField(TEXT("temperature"), V)) B.Temperature = (float)V; if (O->TryGetNumberField(TEXT("downfall"), V)) B.Downfall = (float)V;
	B.bPrecipitation = ReadFlag(O, O->HasField(TEXT("precipitation")) ? TEXT("precipitation") : TEXT("has_precipitation"), true);
	B.bFrozenModifier = O->TryGetStringField(TEXT("temperature_modifier"), M) ? M == TEXT("frozen") : ReadFlag(O, TEXT("frozen"), false);
	const TSharedPtr<FJsonObject>* F = nullptr; if (!O->TryGetObjectField(TEXT("effects"), F)) return B;
	const auto Color = [F](const TCHAR* K, int32 Def) { const TSharedPtr<FJsonValue> C = (*F)->TryGetField(K); return !C ? Def : C->Type == EJson::Number ? (int32)C->AsNumber() & 0xFFFFFF : ParseColor(*F, K, Def); };
	B.WaterColor = Color(TEXT("water_color"), 0x3f76e4); B.GrassOverride = Color(TEXT("grass_color"), -1); B.FoliageOverride = Color(TEXT("foliage_color"), -1); B.DryFoliageOverride = Color(TEXT("dry_foliage_color"), -1);
	if ((*F)->TryGetStringField(TEXT("grass_color_modifier"), M)) B.GrassModifier = M == TEXT("dark_forest") ? 1 : M == TEXT("swamp") ? 2 : 0;
	return B;
}

void FMCEnvironment::SyncRegistries(const TMap<FString, TArray<TPair<FString, FNbtTag>>>& Registries)
{
	Dims = CoreDims; Timelines = CoreTimelines; Biomes = CoreBiomes; BiomeAttr = CoreBiomeAttr; BiomeParticles = CoreBiomeParticles; HereCache.Reset(); ParsedParticles.Reset(); BiomeOrder.Reset(); int32 Num[3] = {}; // nothing of the last server stays
	const TSharedPtr<FJsonObject> Sounds = MakeShared<FJsonObject>(), SoundDims = MakeShared<FJsonObject>(), SoundBiomes = MakeShared<FJsonObject>();
	const auto Each = [&Registries](const TCHAR* Name, TFunctionRef<void(const FString&, const TSharedPtr<FJsonObject>&)> Do)
	{
		if (const TArray<TPair<FString, FNbtTag>>* All = Registries.Find(Name)) for (const auto& E : *All) if (E.Value.Type == ENbtType::Compound) Do(E.Key, TagToJson(E.Value)->AsObject());
	};
	Each(TEXT("minecraft:timeline"), [&](const FString& Id, const TSharedPtr<FJsonObject>& O) { Timelines.Add(Id, ReadTimeline(O)); ++Num[1]; });
	Each(TEXT("minecraft:worldgen/biome"), [&](const FString& Id, const TSharedPtr<FJsonObject>& O) { Biomes.Add(Id, ReadBiome(O)); BiomeAttr.Remove(Id); ReadAttributes(O, BiomeAttr.Add(Id)); BiomeParticles.Add(Id, ReadParticles(O)); SoundBiomes->SetObjectField(Id, O); ++Num[2]; });
	Each(TEXT("minecraft:dimension_type"), [&](const FString& Id, const TSharedPtr<FJsonObject>& O)
	{
		FDim D = ReadDim(O); TArray<FString> Flat; const TArray<TPair<FString, FNbtTag>>* Order = Registries.Find(TEXT("minecraft:timeline"));
		for (const FString& T : D.Timelines)
		{
			if (!T.StartsWith(TEXT("#"))) { Flat.Add(T); continue; }
			if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:timeline"), T.Mid(1))) for (const int32 I : *Ids) if (Order && Order->IsValidIndex(I)) Flat.Add((*Order)[I].Key); // HolderSet of a tag, in the tag's order
		}
		D.Timelines = MoveTemp(Flat); Dims.Add(Id, MoveTemp(D)); SoundDims->SetObjectField(Id, O); ++Num[0];
	});
	if (const TArray<TPair<FString, FNbtTag>>* All = Registries.Find(TEXT("minecraft:worldgen/biome"))) for (const auto& E : *All) BiomeOrder.Add(E.Key);
	Sounds->SetObjectField(TEXT("dimension_types"), SoundDims); Sounds->SetObjectField(TEXT("biomes"), SoundBiomes); MCSoundLoops::SyncEnvironment(Sounds);
	Cache.Reset();
	UE_LOG(LogMCUnreal, Log, TEXT("ENV: from the server: %d dimension types, %d timelines, %d biomes"), Num[0], Num[1], Num[2]);
}

void FMCEnvironment::SetDimensionType(const FString& Id, const FString& Level)
{
	LevelName = Level;
	const FDim* D = Dims.Find(Id);
	if (!D) { UE_LOG(LogMCUnreal, Warning, TEXT("ENV: unknown dimension type %s"), *Id); return; }
	HereCache.Reset(); DimId = Id; DimMinY = D->MinY; DimHeight = D->Height; bSkyLight = D->bSkyLight; SkyboxId = D->Skybox; DimAmbient = D->Ambient; bNetherShade = D->bNetherShade; CamMix.Reset(); PrevMix.Reset();
	bTimedParticles = false; for (const FString& T : D->Timelines) if (const FTimeline* L = Timelines.Find(T)) bTimedParticles |= L->Json.Contains(TEXT("minecraft:visual/ambient_particles")) || L->Json.Contains(TEXT("minecraft:visual/default_dripstone_particle"));
	Cache.Reset();
	UE_LOG(LogMCUnreal, Log, TEXT("ENV: dimension type %s y=%d..%d skylight=%d skybox=%s"), *Id, DimMinY, DimMinY + DimHeight, bSkyLight, *SkyboxId);
}

void FMCEnvironment::SetTimeFromServer(int64 T) { GameTime = T; Cache.Reset(); }
void FMCEnvironment::SetClock(const FString& Id, int64 Total, float Partial, float Rate) { FClock& C = Clocks.FindOrAdd(Id); C.Total = Total; C.Partial = Partial; C.Rate = Rate; Cache.Reset(); }

void FMCEnvironment::Tick()
{
	if (GMC264TickRateManager.RunsNormally()) // ClientLevel.java:306-311: tickTime skipped while the server is frozen
	{
		++GameTime; // tickTime :453-457: setGameTime(gameTime + 1), the clocks advance with it
		for (auto& KV : Clocks) { FClock& C = KV.Value; C.Prev = C.Total; C.Partial += C.Rate; const int64 W = (int64)FMath::FloorToFloat(C.Partial); C.Total += W; C.Partial -= (float)W; }
	}
	if (bTimedParticles) HereCache.Reset(); // the timelines have moved on
	PrevRain = Rain; PrevThunder = Thunder; // the server sends every step of a weather change
	BlockLightFlicker = (BlockLightFlicker + (FMath::FRand() - FMath::FRand()) * FMath::FRand() * FMath::FRand() * 0.1f) * 0.9f; // LightmapRenderStateExtractor.java:31-36 tick(), GameRenderer.java:289 NOT gated
	if (GMC264TickRateManager.RunsNormally()) // GameRenderer.java:296-305: boss overlay world darkening ramp inside the runsNormally gate
	{
		BossDarkenO = BossDarken; // :297 previous value kept for the render lerp
		if (GMCHud.Boss.DarkenScreen()) BossDarken = FMath::Min(1.0f, BossDarken + 0.05f);
		else if (BossDarken > 0.0f) BossDarken -= 0.0125f; // :303-304 decay, no clamp below 0
	}
	TickEndFlash();
	Cache.Reset();
}

int64 FMCEnvironment::DayTicks() const
{
	const FDim* D = Dims.Find(DimId); const FClock* C = Clocks.Find(D && !D->Clock.IsEmpty() ? D->Clock : TEXT("minecraft:overworld"));
	return C ? C->Total : 6000;
}

FVector4f FMCEnvironment::Apply(uint8 Mod, const FVector4f& A, const FVector4f& B)
{
	switch (Mod)
	{
	case ModMultiply: return FVector4f(A.X * B.X, A.Y * B.Y, A.Z * B.Z, A.W * B.W);
	case ModMaximum: return FVector4f(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y), FMath::Max(A.Z, B.Z), FMath::Max(A.W, B.W));
	case ModMinimum: return FVector4f(FMath::Min(A.X, B.X), 0, 0, 0);
	case ModAdd: return FVector4f(A.X + B.X, 0, 0, 0);
	case ModSubtract: return FVector4f(A.X - B.X, 0, 0, 0);
	case ModBlend: return FVector4f(FMath::Lerp(A.X, B.X, B.Y), 0, 0, 0);
	case ModAddRgb: return FVector4f(FMath::Min(A.X + B.X, 1.0f), FMath::Min(A.Y + B.Y, 1.0f), FMath::Min(A.Z + B.Z, 1.0f), A.W); // ARGB.java:110-128
	case ModSubtractRgb: return FVector4f(FMath::Max(A.X - B.X, 0.0f), FMath::Max(A.Y - B.Y, 0.0f), FMath::Max(A.Z - B.Z, 0.0f), A.W);
	case ModBlendRgb: // ARGB.alphaBlend (:213-250); an opaque destination gives the RGB version
	{
		if (B.W <= 0.0f) return A; const float Al = B.W + A.W * (1.0f - B.W); const auto Ch = [&](float X, float Y) { return (Y * B.W + X * (Al - B.W)) / Al; };
		return FVector4f(Ch(A.X, B.X), Ch(A.Y, B.Y), Ch(A.Z, B.Z), Al);
	}
	case ModGray: { const float G = FMath::Clamp((A.X * 0.3f + A.Y * 0.59f + A.Z * 0.11f) * B.X, 0.0f, 1.0f); return FVector4f(FMath::Lerp(A.X, G, B.Y), FMath::Lerp(A.Y, G, B.Y), FMath::Lerp(A.Z, G, B.Y), A.W); } // ColorModifier.java BLEND_TO_GRAY
	case ModAnd: case ModNand: case ModOr: case ModNor: case ModXor: case ModXnor:
	{
		const bool X = A.X != 0.0f, Y = B.X != 0.0f, R = Mod <= ModNand ? X && Y : Mod <= ModNor ? X || Y : X != Y;
		return FVector4f((Mod == ModNand || Mod == ModNor || Mod == ModXnor) ? !R : R, 0, 0, 0);
	}
	default: return B;
	}
}

FVector4f FMCEnvironment::Sample(const FTrack& T, int32 Period, int64 Ticks) { int32 A = 0, B = 0; const float X = Segment(T, Period, Ticks, A, B); return X == 0.0f ? T.Values[A] : X == 1.0f ? T.Values[B] : T.Values[A] + (T.Values[B] - T.Values[A]) * X; }

float FMCEnvironment::Segment(const FKeys& T, int32 Period, int64 Ticks, int32& OutA, int32& OutB) // KeyframeTrackSampler
{
	const int32 N = T.Ticks.Num(); OutA = OutB = 0;
	if (N == 1) return 0.0f;
	const int64 S = Period > 0 ? ((Ticks % Period) + Period) % Period : Ticks;
	auto Seg = [&](int32 A, int64 FromT, int32 B, int64 ToT) -> float
	{
		OutA = A; OutB = B; if (S <= FromT) return 0.0f;
		if (S >= ToT) return 1.0f;
		float X = (float)(S - FromT) / (float)(ToT - FromT);
		if (T.Ease == 1) X = 0.0f;
		else if (T.Ease == 2) // EasingType.CubicBezier
		{
			auto Curve = [](float V1, float V2, float t) { return (((3 * V1 - 3 * V2 + 1) * t + (-6 * V1 + 3 * V2)) * t + 3 * V1) * t; };
			auto Grad = [](float V1, float V2, float t) { return (3 * (3 * V1 - 3 * V2 + 1) * t + 2 * (-6 * V1 + 3 * V2)) * t + 3 * V1; };
			float t = X;
			for (int32 i = 0; i < 4; ++i) { const float E = Curve(T.Bez[0], T.Bez[2], t) - X, G = Grad(T.Bez[0], T.Bez[2], t); if (FMath::Abs(E) < 1.0e-5f || G < 1.0e-5f) break; t -= FMath::Clamp(E / G, -0.25f, 0.25f); }
			float Lo = 0.0f, Hi = 1.0f; for (int32 i = 0; i < 64 && Lo < Hi; ++i) { const float E = Curve(T.Bez[0], T.Bez[2], t) - X; if (FMath::Abs(E) < 1.0e-5f) break; (E < 0.0f ? Lo : Hi) = t; t = (Hi + Lo) / 2.0f; } // solveTBisect
			X = Curve(T.Bez[1], T.Bez[3], t);
		}
		else if (T.Ease > 2) { const int32 K = (T.Ease - 3) % 10; X = T.Ease < 13 ? EaseIn(K, X) : T.Ease < 23 ? EaseInOut(K, X) : EaseOut(K, X); }
		return X;
	};
	if (Period > 0 && S < T.Ticks[0]) return Seg(N - 1, T.Ticks[N - 1] - Period, 0, T.Ticks[0]);
	for (int32 i = 0; i + 1 < N; ++i) if (S < T.Ticks[i + 1]) return Seg(i, T.Ticks[i], i + 1, T.Ticks[i + 1]);
	if (Period > 0) return Seg(N - 1, T.Ticks[N - 1], 0, T.Ticks[0] + Period); OutA = OutB = N - 1; return 0.0f;
}

bool MCEnvLayerIsDisabled(const FString& AttrId, int32 LayerIndex); bool MCEnvAnyLayerDisabled(const FString& AttrId); bool MCEnvIsWeatherAttr(const FString& AttrId); // the F3+5 screen (Gui/MCEnvAttributeScreen.cpp)

void FMCEnvironment::SampleBiomes(const FVector& Pos, TFunctionRef<const FString*(int32, int32, int32)> BiomeAt, FBiomeMix& Out) // GaussianSampler.sample over quart cells
{
	static const double K[7] = { 0, 1, 4, 6, 4, 1, 0 }; Out.Reset(); const FVector P = Pos * 0.25 - FVector(0.5);
	const int32 IX = FMath::FloorToInt32(P.X), IY = FMath::FloorToInt32(P.Y), IZ = FMath::FloorToInt32(P.Z); const double RX = P.X - IX, RY = P.Y - IY, RZ = P.Z - IZ; double Sum = 0;
	for (int32 z = 0; z < 6; ++z) for (int32 x = 0; x < 6; ++x) for (int32 y = 0; y < 6; ++y)
	{
		const double W = FMath::Lerp(K[x + 1], K[x], RX) * FMath::Lerp(K[y + 1], K[y], RY) * FMath::Lerp(K[z + 1], K[z], RZ); if (W <= 0) continue;
		const FString* B = BiomeAt((IX - 2 + x) * 4 + 2, (IY - 2 + y) * 4 + 2, (IZ - 2 + z) * 4 + 2); if (!B) continue; Sum += W;
		TPair<FString, float>* E = Out.FindByPredicate([B](const TPair<FString, float>& T) { return T.Key == *B; }); if (E) E->Value += (float)W; else Out.Emplace(*B, (float)W);
	}
	if (Sum > 0) for (auto& E : Out) E.Value /= (float)Sum;
}

FVector4f FMCEnvironment::Eval(const FString& Name) const
{
	if (CachePartial != PartialTick) { Cache.Reset(); CachePartial = PartialTick; }
	if (const FVector4f* C = Cache.Find(Name)) return *C;
	const FVector4f V = Compute(Name, nullptr, nullptr); Cache.Add(Name, V); return V;
}

FVector4f FMCEnvironment::Compute(const FString& Name, const FBiomeMix* At, TArray<FLayerValue>* Trace) const
{
	const FString Key = Name.Contains(TEXT(":")) ? Name : TEXT("minecraft:visual/") + Name;
	const FVector4f* Def = Defaults().Find(Name);
	FVector4f V = Def ? *Def : Name == TEXT("minecraft:gameplay/sky_light_level") ? FVector4f(15, 0, 0, 0) : FVector4f(0, 0, 0, 0);
	const FDim* D = Dims.Find(DimId);
	// Layers are counted in the order they are added (EnvironmentAttributeSystem.java:372-391), a switched-off one is passed over (:333-335).
	const bool bAnyOff = MCEnvAnyLayerDisabled(Key); int32 Layer = 0;
	auto On = [&]() { return !bAnyOff || !MCEnvLayerIsDisabled(Key, Layer++); };
	const auto Note = [&](int32 Kind, uint8 Mod, bool bOn, const FVector4f& Arg = FVector4f(0, 0, 0, 0)) { if (Trace) { FLayerValue& L = Trace->AddDefaulted_GetRef(); L.Kind = Kind; L.Mod = Mod; L.bOff = !bOn; L.After = V; L.Arg = Arg; } };
	Note(-1, 0, true);
	if (D) if (const FEntry* E = D->Attr.Find(Key)) { const bool bOn = On(); if (bOn) V = Apply(E->Mod, V, E->Arg); Note(0, E->Mod, bOn, E->Arg); }
	bool bBiomeOn = true;
	if (bAnyOff) for (const auto& KV : BiomeAttr) if (KV.Value.Contains(Key)) { bBiomeOn = On(); break; } // one layer for all biomes
	const bool bSpatial = Name != TEXT("has_sky_occluder") && !Key.EndsWith(TEXT("moon_phase")) && !Key.Contains(TEXT(":audio/")) && (!Key.Contains(TEXT("gameplay/")) || Key.EndsWith(TEXT("/sky_light_level")));
	const auto OfBiome = [&](const FString& Id) { const TMap<FString, FEntry>* B = BiomeAttr.Find(Id); const FEntry* E = B ? B->Find(Key) : nullptr; return E ? Apply(E->Mod, V, E->Arg) : V; };
	const auto OfMix = [&](const FBiomeMix& M) { if (M.Num() == 1) return OfBiome(M[0].Key); FVector4f S(0, 0, 0, 0); for (const auto& T : M) S = S + OfBiome(T.Key) * T.Value; return S; };
	if (bBiomeOn)
	{
		if (bSpatial && At && At->Num()) V = OfMix(*At);
		else if (bSpatial && !At && CamMix.Num()) { const FVector4f A = OfMix(PrevMix), B = OfMix(CamMix); V = A + (B - A) * PartialTick; }
		else V = OfBiome(At && At->Num() ? (*At)[0].Key : BiomeId);
	}
	if (Trace) for (const auto& KV : BiomeAttr) if (KV.Value.Contains(Key)) { const TMap<FString, FEntry>* B = BiomeAttr.Find(BiomeId); const FEntry* E = B ? B->Find(Key) : nullptr; Note(1, E ? E->Mod : 255, bBiomeOn, E ? E->Arg : FVector4f(0, 0, 0, 0)); break; }
	if (D) for (const FString& TId : D->Timelines)
	{
		const FTimeline* T = Timelines.Find(TId); const FTrack* K = T ? T->Tracks.Find(Key) : nullptr;
		if (!K) continue; if (!On()) { Note(2, K->Mod, false, Sample(*K, T->Period, Clocks.Find(T->Clock) ? Clocks.Find(T->Clock)->Total : 6000)); continue; }
		const FClock* C = Clocks.Find(T->Clock);
		const int64 Now = C ? C->Total : 6000, Before = C ? C->Prev : 6000; // a stopped clock has the same value in both ticks
		// EnvironmentAttributeProbe.ValueProbe.get (:67-73): lerp(previous-tick sample, current-tick sample, partialTicks).
		V = Apply(K->Mod, V, Before != Now && !IsStep(Key) ? LerpAttrPartial(Name, Sample(*K, T->Period, Before), Sample(*K, T->Period, Now), PartialTick) : Sample(*K, T->Period, Now)); Note(2, K->Mod, true, Sample(*K, T->Period, Now));
	}
	// WeatherAttributes: rain and thunder each transform the clear value, blended by their levels. Level.canHaveWeather (Level.java:934-936): sky light, no ceiling, not the End.
	const float Th = ThunderLevel(), Ra = RainLevel() - Th;
	const bool bWeatherLayer = D && D->bSkyLight && !D->bCeiling && LevelName != TEXT("minecraft:the_end") && MCEnvIsWeatherAttr(Key), bWeatherOn = !bWeatherLayer || On();
	if (bWeatherOn && D && D->bSkyLight && !D->bCeiling && LevelName != TEXT("minecraft:the_end") && (Ra > 0.0f || Th > 0.0f))
	{
		auto Weather = [&Name](const FVector4f& X, bool bThunder, FVector4f& Out) -> bool
		{
			auto Gray = [&X](float Bright, float Factor) { const float G = FMath::Clamp((X.X * 0.3f + X.Y * 0.59f + X.Z * 0.11f) * Bright, 0.0f, 1.0f); return FVector4f(FMath::Lerp(X.X, G, Factor), FMath::Lerp(X.Y, G, Factor), FMath::Lerp(X.Z, G, Factor), X.W); };
			auto Byte = [](float F) { return (float)FMath::FloorToInt(F * 255.0f) / 255.0f; };
			const float M = bThunder ? 0.25f : 0.5f, MB = bThunder ? 0.3f : 0.6f, A = bThunder ? 0.52734375f : 0.3125f;
			if (Name == TEXT("sky_color")) Out = bThunder ? Gray(0.24f, 0.94f) : Gray(0.6f, 0.75f);
			else if (Name == TEXT("cloud_color")) Out = bThunder ? Gray(0.095f, 0.94f) : Gray(0.24f, 0.5f);
			else if (Name == TEXT("fog_color") || Name == TEXT("sunrise_sunset_color")) Out = FVector4f(X.X * Byte(M), X.Y * Byte(M), X.Z * Byte(MB), X.W);
			else if (Name == TEXT("sky_light_color")) { const FVector4f N = Rgb24(0x7a7aff); Out = FVector4f(FMath::Lerp(X.X, N.X, A), FMath::Lerp(X.Y, N.Y, A), FMath::Lerp(X.Z, N.Z, A), X.W); }
			else if (Name == TEXT("sky_light_factor")) Out = FVector4f(FMath::Lerp(X.X, 0.24f, A), 0, 0, 0);
			else if (Name == TEXT("minecraft:gameplay/sky_light_level")) Out = FVector4f(FMath::Lerp(X.X, 4.0f, A), 0, 0, 0);
			else if (Name == TEXT("star_brightness")) Out = FVector4f(0, 0, 0, 0);
			else return false;
			return true;
		};
		FVector4f O;
		if (Ra > 0.0f && Weather(V, false, O)) V = V + (O - V) * Ra;
		if (Th > 0.0f && Weather(V, true, O)) V = V + (O - V) * Th;
	}
	if (bWeatherLayer) Note(3, 255, bWeatherOn);
	// ClientLevel.addEnvironmentAttributeLayers (:275-278): time-based flash layers, after the weather layers.
	// flashColor = (0.8, 0.8, 1.0) (:274); srgbLerp(0.22, p0, p1) = p0.lerp(p1, alpha) (ARGB.java:259-261),
	// values are plain 0..1 floats. The hideLightningFlashes option (ClientLevel.java:984) is applied where SkyFlashTime is set, MCWeather.cpp.
	if (SkyFlashTime > 0 && (Name == TEXT("sky_color") || Name == TEXT("sky_light_factor")) && On())
	{
		if (Name == TEXT("sky_color")) V = FVector4f(FMath::Lerp(V.X, 0.8f, 0.22f), FMath::Lerp(V.Y, 0.8f, 0.22f), FMath::Lerp(V.Z, 1.0f, 0.22f), V.W);
		else if (Name == TEXT("sky_light_factor")) V = FVector4f(1.0f, 0, 0, 0);
	}
	return V;
}

// core/lightmap.fsh. What is the same for all cells is asked for once: every value is found by its name, and 256 cells times six names took 0.2 ms of every picture until 2026-12-28
void FMCEnvironment::Lightmap(TFunctionRef<void(int32, int32, const FVector3f&)> Put, float NightVision, int32 OnlyBlock, int32 OnlySky) const
{
	const auto Bright = [](float L) { return L / (4.0f - 3.0f * L); };
	const FVector3f Amb = Rgb(TEXT("ambient_light_color")), NV = Rgb(TEXT("night_vision_color")) * NightVision, Tint = Rgb(TEXT("block_light_tint")), SkyColor = Rgb(TEXT("sky_light_color")), Base(FMath::Max(Amb.X, NV.X), FMath::Max(Amb.Y, NV.Y), FMath::Max(Amb.Z, NV.Z));
	float SkyFactor = Float(TEXT("sky_light_factor"));
	const float FI = FMath::Lerp(OldFlashIntensity, FlashIntensity, PartialTick); // EndFlashState.getIntensity (EndFlashState.java:54-56); 0 outside the end
	if (GMCOptions.Get(TEXT("hideLightningFlashes")) == 0.0) SkyFactor += GMCHud.Boss.WorldFog() ? FI / 3.0f : FI; // LightmapRenderStateExtractor.java:56-64
	const float Boss = BossDarkening(PartialTick), Pulse = DarknessPulse();
	for (int32 Sky = 0; Sky < 16; ++Sky) for (int32 Block = 0; Block < 16; ++Block)
	{
		if ((OnlyBlock >= 0 && Block != OnlyBlock) || (OnlySky >= 0 && Sky != OnlySky)) continue; const float BL = Block / 15.0f, SL = Sky / 15.0f; FVector3f C = Base;
		C += SkyColor * (Bright(SL) * SkyFactor);
		const float Mix = 0.9f * (2.0f * BL - 1.0f) * (2.0f * BL - 1.0f);
		C += Lerp3(Mix, Tint, FVector3f(1, 1, 1)) * (Bright(BL) * (BlockLightFlicker + 1.4f)); // LightmapRenderStateExtractor.java:52: blockFactor = flicker + 1.4
		C = Lerp3(Boss, C, C * FVector3f(0.7f, 0.6f, 0.6f)); // lightmap.fsh: boss overlay, then the darkness pulse, then the brightness
		C = Clamp01(C - FVector3f(Pulse, Pulse, Pulse));
		const float Max = C.GetMax();
		if (Max > 0.0f) { const float I = 1.0f - Max; C = Lerp3(Brightness, C, C * ((1.0f - I * I * I * I) / Max)); }
		Put(Block, Sky, C);
	}
}
FVector3f FMCEnvironment::Lightmap(int32 Block, int32 Sky, float NightVision) const { FVector3f R(0, 0, 0); Block = FMath::Clamp(Block, 0, 15); Sky = FMath::Clamp(Sky, 0, 15); Lightmap([&R](int32, int32, const FVector3f& C) { R = C; }, NightVision, Block, Sky); return R; }

float FMCEnvironment::DarknessPulse() const
{
	const float DarkOption = (float)GMCOptions.Get(TEXT("darknessEffectScale")); // LightmapRenderStateExtractor.java:38-41, :68-71; GameTime stands in for the player's tickCount
	return FMath::Max(0.0f, FMath::Cos(((float)(GameTime % 80) - PartialTick) * UE_PI * 0.025f) * 0.45f * DarknessBlend * DarkOption) * DarkOption;
}

FVector3f FMCEnvironment::AtmosphericColor(const FVector3f& Look) const // AtmosphericFogEnvironment.getBaseColor
{
	FVector3f Fog = Rgb(TEXT("fog_color"));
	if (RenderDistance >= 4)
	{
		const float SunX = FMath::Sin(FMath::DegreesToRadians(Float(TEXT("sun_angle")))) > 0.0f ? -1.0f : 1.0f, L = Look.X * SunX;
		const FVector4f S = Argb(TEXT("sunrise_sunset_color"));
		if (L > 0.0f && S.W > 0.0f) Fog = Lerp3(L * S.W, Fog, FVector3f(S.X, S.Y, S.Z));
	}
	FVector3f Sky = Rgb(TEXT("sky_color"));
	const float R = RainLevel(), T = ThunderLevel();
	if (R > 0.0f) Sky = FVector3f(Sky.X * (1 - R * 0.5f), Sky.Y * (1 - R * 0.5f), Sky.Z * (1 - R * 0.4f));
	if (T > 0.0f) Sky *= 1.0f - T * 0.5f;
	const float SkyEnd = FMath::Min(Float(TEXT("sky_fog_end_distance")) / 16.0f, (float)RenderDistance);
	return Lerp3(1.0f - FMath::Pow(FMath::Lerp(0.25f, 1.0f, FMath::Clamp(SkyEnd / 32.0f, 0.0f, 1.0f)), 0.25f), Fog, Sky);
}

FMCEnvironment::FFog FMCEnvironment::ComputeFog(const FVector3f& Look, const FVector& Eye, int32 Medium, int32 EyeSkyLight, float DeltaTicks)
{
	FFog F; const float D = RenderDistance * 16.0f, WaterVision = Medium != 1 ? 0.0f : GetWaterVision(); // WaterFogEnvironment.java:20-22 uses player.getWaterVision()

	// --- distances: the first applicable of lava, powder snow, blindness, darkness, water, atmosphere ---
	auto Set = [&F](float S, float E, float Sky) { F.EnvStart = S; F.EnvEnd = E; F.SkyEnd = Sky; F.CloudEnd = Sky; };
	const float RainTarget = RainLevel() * FMath::Clamp((EyeSkyLight - 8.0f) / 7.0f, 0.0f, 1.0f) * (Biome(BiomeId).bPrecipitation ? 1.0f : 0.5f);
	if (Medium == 2) { if (bSpectator) Set(-8.0f, D * 0.5f, D * 0.5f); else if (Effects.FireResistance != 0) Set(0.0f, 5.0f, 5.0f); else Set(0.25f, 1.0f, 1.0f); }
	else if (Medium == 3) { if (bSpectator) Set(-8.0f, D * 0.5f, D * 0.5f); else Set(0.0f, 2.0f, 2.0f); }
	else if (Effects.Blindness != 0) { const float B = Effects.Blindness < 0 ? 5.0f : FMath::Lerp(D, 5.0f, FMath::Min(1.0f, Effects.Blindness / 20.0f)); Set(B * 0.25f, B, B * 0.8f); }
	else if (Effects.Darkness != 0) { const float B = FMath::Lerp(D, 15.0f, DarknessBlend); Set(B * 0.75f, B, B); }
	else if (Medium == 1) { const float B = Float(TEXT("water_fog_end_distance")) * FMath::Max(0.25f, WaterVision); Set(Float(TEXT("water_fog_start_distance")), B, B); }
	else
	{
		RainFog += (RainTarget - RainFog) * DeltaTicks * 0.2f; // AtmosphericFogEnvironment.java:95, no limit there either
		F.EnvStart = Float(TEXT("fog_start_distance")) - 160.0f * RainFog;
		const float End = Float(TEXT("fog_end_distance"));
		F.EnvEnd = FMath::Max(FMath::Min(96.0f, End), End - 256.0f * RainFog);
		if (RenderDistance > 32) { const float Wider = RenderDistance / 32.0f; F.EnvStart *= Wider; F.EnvEnd *= Wider; } // more than Java can show: the haze keeps its look at 32 chunks, else nothing beyond 64 could be seen
		F.SkyEnd = FMath::Min(D, Float(TEXT("sky_fog_end_distance"))); F.CloudEnd = FMath::Min((float)GMCOptions.Get(TEXT("cloudRange")) * 16.0f, Float(TEXT("cloud_fog_end_distance"))); // AtmosphericFogEnvironment.java:75-78: cloudRange option * 16
		if (GMCHud.Boss.WorldFog()) { F.EnvStart = FMath::Min(F.EnvStart, 10.0f); F.EnvEnd = FMath::Min(F.EnvEnd, 96.0f); F.SkyEnd = F.EnvEnd; F.CloudEnd = F.EnvEnd; } // AtmosphericFogEnvironment.java:79-84 boss fog
	}
	const float Span = FMath::Clamp(D / 10.0f, 4.0f, 64.0f);
	F.RenderStart = D - Span; F.RenderEnd = D;

	// --- colour ---
	FVector3f C = Medium == 2 ? FVector3f(0x99 / 255.0f, 0x19 / 255.0f, 0.0f) : Medium == 3 ? FVector3f(0x9f / 255.0f, 0xbb / 255.0f, 0xcc / 255.0f)
		: Medium == 1 ? Rgb(TEXT("water_fog_color")) : AtmosphericColor(Look);
	const float Onset = bFlatWorld ? 1.0f : 32.0f;
	float Dark = FMath::Clamp((Onset + DimMinY - (float)Eye.Y) / Onset, 0.0f, 1.0f);
	if (Effects.Blindness != 0) Dark = Effects.Blindness > 0 && Effects.Blindness <= 19 ? FMath::Max(Effects.Blindness / 20.0f, Dark) : 1.0f;
	else if (Effects.Darkness != 0) Dark = FMath::Max(DarknessBlend, Dark);
	if (Dark > 0.0f && Medium < 2) C *= FMath::Square(1.0f - Dark);
	const float BossDark = BossDarkening(PartialTick); // darkenWorldAmount (GameRenderer.java:744 -> FogRenderer.java:123-127), all fog types
	if (BossDark > 0.0f) C = Lerp3(BossDark, C, C * FVector3f(0.7f, 0.6f, 0.6f));
	const float Brighten = Medium == 1 ? WaterVision : Effects.Darkness == 0 ? NightVisionScale(false) : 0.0f; // FogRenderer.java:129-140: water -> getWaterVision, else pure nightVisionScale
	if (C.X != 0.0f && C.Y != 0.0f && C.Z != 0.0f) C = Lerp3(Brighten, C, C * (1.0f / C.GetMax()));
	F.Color = C;
	return F;
}

float FMCEnvironment::GetWaterVision() const // LocalPlayer.java:1159-1173
{
	if (!bEyeInWater) return 0.0f;
	const float T = (float)WaterVisionTime;
	if (T >= 600.0f) return 1.0f;
	const float A = FMath::Clamp(T / 100.0f, 0.0f, 1.0f), B = T < 100.0f ? 0.0f : FMath::Clamp((T - 100.0f) / 500.0f, 0.0f, 1.0f);
	return A * 0.6f + B * 0.39999998f;
}

float FMCEnvironment::NightVisionScale(bool bForLightmap) const
{
	const int32 D = Effects.NightVision;
	if (D != 0) return D < 0 || D > 200 ? 1.0f : 0.7f + FMath::Sin((D - PartialTick) * UE_PI * 0.2f) * 0.3f; // GameRenderer.java:413-415: sin((getDuration() - partialTick) * PI * 0.2)
	if (!bForLightmap) return 0.0f;
	const float W = GetWaterVision();
	return W > 0.0f && ConduitPower != 0 ? W : 0.0f; // LightmapRenderStateExtractor.java:75-78: conduit power while eye in water
}

void FMCEnvironment::TickPlayer(bool bInWater, int32 Conduit)
{
	bEyeInWater = bInWater; ConduitPower = Conduit;
	WaterVisionTime = FMath::Clamp(WaterVisionTime + (bInWater ? (bSpectator ? 10 : 1) : -10), 0, 600); // LocalPlayer.java:860-865
	DarknessBlend = FMath::Clamp(DarknessBlend + (Effects.Darkness != 0 ? 1.0f : -1.0f) / 22.0f, 0.0f, 1.0f); // MobEffects.DARKNESS setBlendDuration(22)
	for (int32* D : { &Effects.NightVision, &Effects.Blindness, &Effects.Darkness, &Effects.FireResistance }) if (*D > 0) --*D;
}

int32 FMCEnvironment::MoonPhase() const
{
	return (int32)Eval(TEXT("moon_phase")).X & 7; // EnvironmentAttributes.MOON_PHASE: the timeline "moon" of the dimension, or what a data pack puts there
}

void FMCEnvironment::TickEndFlash() // EndFlashState
{
	const FClock* C = Clocks.Find(TEXT("minecraft:the_end"));
	if (SkyboxId != TEXT("end") || !C) { OldFlashIntensity = FlashIntensity; FlashIntensity = 0.0f; FlashStarted = false; return; } // not in the end: no flash, no start (EndFlashState.java:20-24)
	const int64 Seed = C->Total / 600;
	if (Seed != FlashSeed)
	{
		uint64 S = ((uint64)Seed ^ 0x5DEECE66DULL) & ((1ULL << 48) - 1); // java.util.Random
		auto Next = [&S](int32 Bits) { S = (S * 0x5DEECE66DULL + 0xBULL) & ((1ULL << 48) - 1); return (int32)(S >> (48 - Bits)); };
		auto NextInt = [&Next](int32 Bound) { if ((Bound & (Bound - 1)) == 0) return (int32)(((int64)Bound * Next(31)) >> 31); int32 B, V; do { B = Next(31); V = B % Bound; } while ((int32)((uint32)B - (uint32)V + (uint32)(Bound - 1)) < 0); return V; };
		auto NextFloat = [&Next] { return Next(24) * 5.9604645e-8f; };
		NextFloat();
		FlashOffset = NextInt(201);
		FlashDuration = 100 + NextInt(FMath::Min(380, 600 - FlashOffset) - 100 + 1);
		FlashX = -60.0f + NextFloat() * 70.0f; FlashY = -180.0f + NextFloat() * 360.0f;
		FlashSeed = Seed;
	}
	const int32 T = (int32)(C->Total % 600);
	OldFlashIntensity = FlashIntensity; FlashIntensity = FlashDuration > 0 && T >= FlashOffset && T <= FlashOffset + FlashDuration ? FMath::Sin((T - FlashOffset) * UE_PI / FlashDuration) : 0.0f; // EndFlashState.tick: oldIntensity = intensity, then intensity = calculateIntensity (EndFlashState.java:20-24)
	FlashStarted = FlashIntensity > 0.0f && OldFlashIntensity <= 0.0f; // flashStartedThisTick (EndFlashState.java:58-60)
}

static FAutoConsoleCommand CmdEnvDump(TEXT("mc.env.dump"), TEXT("Log the current environment: time, weather, light, fog."), FConsoleCommandDelegate::CreateLambda([]
{
	const FMCEnvironment& E = FMCEnvironment::Get();
	const FVector3f S = E.Rgb(TEXT("sky_color")) * 255.0f, L0 = E.Lightmap(0, 15) * 255.0f, L1 = E.Lightmap(0, 0) * 255.0f, L2 = E.Lightmap(15, 0) * 255.0f, L3 = E.Lightmap(7, 0) * 255.0f;
	const FMCEnvironment::FFog F = FMCEnvironment::Get().ComputeFog(FVector3f(0, 0, 1), FVector(0, 100, 0), 0, 15, 0.0f); const FVector3f C = F.Color * 255.0f;
	UE_LOG(LogMCUnreal, Log, TEXT("ENVDUMP dim=%s biome=%s day=%lld rain=%.3f thunder=%.3f sun=%.3f stars=%.3f skyfactor=%.4f sky=(%.1f,%.1f,%.1f) fog=(%.1f,%.1f,%.1f) light(b0,s15)=(%.1f,%.1f,%.1f) (0,0)=(%.1f,%.1f,%.1f) (15,0)=(%.1f,%.1f,%.1f) (7,0)=(%.1f,%.1f,%.1f)"),
		*E.DimensionType(), *E.BiomeName(), E.DayTicks(), E.RainLevel(), E.ThunderLevel(), E.Float(TEXT("sun_angle")), E.Float(TEXT("star_brightness")), E.Float(TEXT("sky_light_factor")), S.X, S.Y, S.Z, C.X, C.Y, C.Z, L0.X, L0.Y, L0.Z, L1.X, L1.Y, L1.Z, L2.X, L2.Y, L2.Z, L3.X, L3.Y, L3.Z);
}));
