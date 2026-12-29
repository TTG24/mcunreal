// Vanilla 26.4 environment attributes for the local player: dimension type -> biome -> timelines (time of day) -> weather,
// as EnvironmentAttributeSystem layers them. Data: Content/MCUnreal/Data/mcenv.json (Tools/build_environment.py).
#pragma once

#include "CoreMinimal.h"

struct FMCBiomeInfo
{
	float Temperature = 0.8f, Downfall = 0.4f;
	bool bPrecipitation = true, bFrozenModifier = false;
	int32 WaterColor = 0x3f76e4, GrassOverride = -1, FoliageOverride = -1, DryFoliageOverride = -1; // 0xRRGGBB, -1 = colour map
	uint8 GrassModifier = 0; // 0 none, 1 dark_forest, 2 swamp
};

namespace mcp { struct ParticleOptions; }

class FMCEnvironment
{
public:
	static FMCEnvironment& Get();

	// --- fed by the connection ---
	void SetDimensionType(const FString& Id, const FString& Level = TEXT("minecraft:overworld")); // the dimension type, and the dimension that has it
	// RegistryDataLoader on the synced registries dimension_type, timeline and worldgen/biome: entries that came with data replace or join the
	// built-in ones, those without are the ones of the core pack. Id order as synced.
	void SyncRegistries(const TMap<FString, TArray<TPair<FString, struct FNbtTag>>>& Registries);
	// AMBIENT_PARTICLES and DEFAULT_DRIPSTONE_PARTICLE at a place: the dimension's value, then the biome's (id as synced; -1 = the dimension alone).
	struct FAmbientParticle { TSharedPtr<mcp::ParticleOptions> Type; float Chance = 0.0f; };
	const TArray<FAmbientParticle>& AmbientParticles(int32 BiomeId);
	const mcp::ParticleOptions& DripstoneParticle(int32 BiomeId);
	bool FlagAt(const TCHAR* Attribute, int32 BiomeId) const; // a yes/no attribute at a place
	// What the dimension's timelines make of an attribute that Sound/MCSoundLoops.cpp keeps itself: a number after its other layers, or a value that only knows "override" (null: no timeline sets it).
	FVector4f AfterTimelines(const FString& Attribute, const FVector4f& V) const; TSharedPtr<class FJsonValue> TimelineValue(const FString& Attribute) const;
	static FVector4f ApplyRaw(const TSharedPtr<class FJsonValue>& Entry, const FString& Attribute, const FVector4f& V); // one entry of an attribute map: a plain value, or {modifier, argument}
	void SetTimeFromServer(int64 InGameTime);
	void SetClock(const FString& Id, int64 Total, float Partial, float Rate);
	void SetRain(float Level) { Rain = PrevRain = FMath::Clamp(Level, 0.0f, 1.0f); }
	void SetThunder(float Level) { Thunder = PrevThunder = FMath::Clamp(Level, 0.0f, 1.0f); }
	int32 SkyFlashTime = 0; // ClientLevel.skyFlashTime (ClientLevel.java:987-989), set by AMCWeatherActor each tick
	void SetBiome(const FString& Id) { BiomeId = Id; }     // biome at the camera
	// SpatialAttributeInterpolator: the biomes around a place with their shares (sum 1). The camera's are taken once a tick and drawn between two ticks (EnvironmentAttributeProbe).
	using FBiomeMix = TArray<TPair<FString, float>, TInlineAllocator<4>>;
	static void SampleBiomes(const FVector& Pos, TFunctionRef<const FString*(int32, int32, int32)> BiomeAt, FBiomeMix& Out);
	void SetBiomeMix(const FBiomeMix& M) { PrevMix = CamMix.Num() ? CamMix : M; CamMix = M; }
	void ViewMix(FBiomeMix& Out) const { for (const auto& B : CamMix) Out.Emplace(B.Key, B.Value * PartialTick); for (const auto& B : PrevMix) Out.Emplace(B.Key, B.Value * (1.0f - PartialTick)); if (!Out.Num()) Out.Emplace(BiomeId, 1.0f); } // the biomes round the camera right now; one may come twice
	float DarknessPulse() const; // what the darkness effect takes from the light, 0..0.45
	struct FLayerValue { int32 Kind = 0; uint8 Mod = 0; bool bOff = false; FVector4f After = FVector4f(0, 0, 0, 0), Arg = FVector4f(0, 0, 0, 0); }; // one layer of an attribute, for the F3 screen; Kind as FMCMCEnvLayerDef
	FVector4f ValueAt(const FString& Attribute, const FBiomeMix* At, TArray<FLayerValue>* Trace = nullptr) const { return Compute(Attribute, At, Trace); }
	void Tick();                                           // 20 Hz

	// --- queries ---
	int64 GetGameTime() const { return GameTime; }
	float PartialTick = 0.0f;                              // 0..1 within the current tick, set per frame
	int64 DayTicks() const;                                // total ticks of the dimension's clock
	float RainLevel(float A = 1.0f) const { return FMath::Lerp(PrevRain, Rain, A); }
	float ThunderLevel(float A = 1.0f) const { return FMath::Lerp(PrevThunder, Thunder, A) * RainLevel(A); }
	float Float(const TCHAR* Attribute) const { return Eval(Attribute).X; }
	FVector3f Rgb(const TCHAR* Attribute) const { const FVector4f V = Eval(Attribute); return FVector3f(V.X, V.Y, V.Z); }
	FVector4f Argb(const TCHAR* Attribute) const { return Eval(Attribute); } // xyz = rgb, w = alpha
	const FMCBiomeInfo& Biome(const FString& Id) const { const FMCBiomeInfo* B = Biomes.Find(Id); return B ? *B : DefaultBiome; }
	const FString& DimensionType() const { return DimId; }
	const FString& LevelId() const { return LevelName; }   // Level.dimension()
	float AmbientLight() const { return DimAmbient; }      // DimensionType.ambientLight
	bool NetherShade() const { return bNetherShade; }      // DimensionType.cardinalLightType == NETHER
	const FString& BiomeName() const { return BiomeId; }
	int32 MinY() const { return DimMinY; }
	int32 Height() const { return DimHeight; }
	bool HasSkyLight() const { return bSkyLight; }
	const FString& Skybox() const { return SkyboxId; }     // "overworld", "none", "end"

	// core/lightmap.fsh for one (block, sky) pair, bytes / 255. Brightness = options.gamma (default 0.5).
	void Lightmap(TFunctionRef<void(int32 Block, int32 Sky, const FVector3f& Color)> Put, float NightVision, int32 OnlyBlock = -1, int32 OnlySky = -1) const; // all 256 cells
	FVector3f Lightmap(int32 Block, int32 Sky, float NightVision = 0.0f) const;
	struct FFog { FVector3f Color; float EnvStart, EnvEnd, RenderStart, RenderEnd, SkyEnd, CloudEnd; };
	// FogRenderer.setupFog. Look and Eye in Minecraft axes; Medium: 0 air, 1 water, 2 lava, 3 powder snow.
	FFog ComputeFog(const FVector3f& Look, const FVector& Eye, int32 Medium, int32 EyeSkyLight, float DeltaTicks);
	int32 RenderDistance = 12;   // chunks: min(option, server view distance)
	int32 MoonPhase() const;     // 0 full .. 7
	FVector3f EndFlash() const { return FVector3f(FlashIntensity, FlashX, FlashY); } // intensity, x angle, y angle
	bool FlashStartedThisTick() const { return FlashStarted; } // EndFlashState.flashStartedThisTick (EndFlashState.java:58-60)

	// Status effects that change what is seen (durations in ticks, -1 = infinite, 0 = none).
	struct FVisionEffects { int32 NightVision = 0, Blindness = 0, Darkness = 0, FireResistance = 0; } Effects;
	float NightVisionScale(bool bForLightmap = true) const; // bForLightmap: LightmapRenderStateExtractor.java:72-79 adds the conduit-power water branch
	float GetWaterVision() const;   // LocalPlayer.java:1159-1173
	bool EffectBlocksSky() const { return Effects.Blindness != 0 || Effects.Darkness != 0; }
	void TickPlayer(bool bInWater, int32 Conduit); // LocalPlayer.waterVisionTime, 20 Hz; Conduit = 1 when CONDUIT_POWER is active
	bool bFlatWorld = false, bSpectator = false, bEyeInWater = false; int32 ConduitPower = 0;
	float Brightness = 0.5f;

private:
	struct FEntry { uint8 Mod = 0; FVector4f Arg = FVector4f(0, 0, 0, 0); };            // EMod in MCEnvironment.cpp
	struct FParticleSet { TArray<TSharedPtr<class FJsonObject>> List; bool bList = false, bAppend = false; TSharedPtr<class FJsonObject> Drip; };
	mutable TMap<const class FJsonObject*, TSharedPtr<mcp::ParticleOptions>> ParsedParticles; const mcp::ParticleOptions* Parsed(const TSharedPtr<class FJsonObject>& O) const; // the objects live as long as the registries
	bool bTimedParticles = false; // a timeline of this dimension sets particles: they are worked out again every tick
	struct FParticlesHere { TArray<FAmbientParticle> List; TSharedPtr<mcp::ParticleOptions> Drip; };
	static FParticleSet ReadParticles(const TSharedPtr<class FJsonObject>& O); const FParticlesHere& ParticlesHere(int32 BiomeId);
	TMap<FString, FParticleSet> BiomeParticles, CoreBiomeParticles; TArray<FString> BiomeOrder; TMap<int32, FParticlesHere> HereCache;
	struct FKeys { uint8 Mod = 0, Ease = 0; float Bez[4] = {}; TArray<int32> Ticks; }; // Ease: MCEnv_Ease
	struct FTrack : FKeys { TArray<FVector4f> Values; };
	struct FJsonTrack : FKeys { TArray<TSharedPtr<class FJsonValue>> Values; }; // attributes that are no numbers: particles, music, ambient sounds; Mod 1 = append
	struct FTimeline { FString Clock; int32 Period = 0; TMap<FString, FTrack> Tracks; TMap<FString, FJsonTrack> Json; };
	struct FDim { FParticleSet Particles; TMap<FString, FEntry> Attr; TArray<FString> Timelines; int32 MinY = -64, Height = 384; bool bSkyLight = true, bCeiling = false, bNetherShade = false; float Ambient = 0.0f; FString Skybox, Clock; };
	struct FClock { int64 Total = 0, Prev = 0; float Partial = 0.0f, Rate = 1.0f; };

	void Load();
	static void ReadAttributes(const TSharedPtr<class FJsonObject>& O, TMap<FString, FEntry>& Out);
	static FDim ReadDim(const TSharedPtr<class FJsonObject>& O); static FTimeline ReadTimeline(const TSharedPtr<class FJsonObject>& O);
	static FMCBiomeInfo ReadBiome(const TSharedPtr<class FJsonObject>& O);
	FVector4f Eval(const FString& Attribute) const;
	FVector4f Compute(const FString& Attribute, const FBiomeMix* At, TArray<FLayerValue>* Trace) const;
	FBiomeMix CamMix, PrevMix;
	static FVector4f Apply(uint8 Mod, const FVector4f& A, const FVector4f& B);
	static FVector4f Sample(const FTrack& T, int32 Period, int64 Ticks); static float Segment(const FKeys& T, int32 Period, int64 Ticks, int32& A, int32& B); // KeyframeTrackSampler.sample: the two keyframes and the eased part between them

	TMap<FString, FDim> Dims; TMap<FString, FTimeline> Timelines; TMap<FString, FMCBiomeInfo> Biomes; TMap<FString, TMap<FString, FEntry>> BiomeAttr;
	TMap<FString, FDim> CoreDims; TMap<FString, FTimeline> CoreTimelines; TMap<FString, FMCBiomeInfo> CoreBiomes; TMap<FString, TMap<FString, FEntry>> CoreBiomeAttr; // mcenv.json
	TMap<FString, FClock> Clocks;
	FMCBiomeInfo DefaultBiome;
	FString DimId = TEXT("minecraft:overworld"), BiomeId = TEXT("minecraft:plains"), SkyboxId = TEXT("overworld"), LevelName = TEXT("minecraft:overworld"); float DimAmbient = 0.0f; bool bNetherShade = false;
	int32 DimMinY = -64, DimHeight = 384; bool bSkyLight = true;
	int64 GameTime = 0;
	float Rain = 0, PrevRain = 0, Thunder = 0, PrevThunder = 0, RainFog = 0;
	int32 WaterVisionTime = 0; float DarknessBlend = 0;
	float BossDarken = 0, BossDarkenO = 0, BlockLightFlicker = 0; // GameRenderer.java:112-113 bossOverlayWorldDarkening/O, LightmapRenderStateExtractor.java:24 blockLightFlicker
	float BossDarkening(float A) const { return FMath::Lerp(BossDarkenO, BossDarken, A); } // GameRenderer.java:760-762 Mth.lerp(a, bossOverlayWorldDarkeningO, bossOverlayWorldDarkening)
	int64 FlashSeed = 0; int32 FlashOffset = 0, FlashDuration = 0; float FlashIntensity = 0, FlashX = 0, FlashY = 0;
	float OldFlashIntensity = 0.0f; bool FlashStarted = false; // EndFlashState.oldIntensity / flashStartedThisTick (EndFlashState.java:22,58-60)
	void TickEndFlash();
	FVector3f AtmosphericColor(const FVector3f& Look) const;
	mutable TMap<FString, FVector4f> Cache; // cleared every tick, every frame (partial tick) and on every change
	mutable float CachePartial = -1.0f;
};
