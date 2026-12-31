// MCEnvironment.h: the look of the place where the player is: colours of sky, fog and light, how far one sees, sun and moon, weather. It comes about in layers: the kind of dimension, the biome, the time of day, the weather.
#pragma once

#include "CoreMinimal.h"
#include "World/MCEnvValues.h"

struct FNbtTag;
struct FMCMoteSpec;

struct FMCBiomeInfo
{
	float Temperature = 0.8f, Downfall = 0.4f; bool bPrecipitation = true, bFrozenModifier = false; int32 WaterColor = 0x3f76e4, GrassOverride = -1, FoliageOverride = -1, DryFoliageOverride = -1; uint8 GrassModifier = 0; // 0xRRGGBB, -1: from the colour map; GrassModifier: 1 dark forest, 2 swamp
};

class FMCEnvironment
{
public:
	static FMCEnvironment& Get();

	// ---- what the server says ----
	void SetDimensionType(const FString& Id, const FString& Level = TEXT("minecraft:overworld"));                 // Level: the dimension that is of this kind
	void SyncRegistries(const TMap<FString, TArray<TPair<FString, FNbtTag>>>& All);                                // its own dimensions, timelines and biomes; without data the game's own count
	void SetTimeFromServer(int64 Ticks) { GameTime = Ticks; Again(); }
	void SetClock(const FString& Id, int64 Total, float Partial, float Rate) { FClock& C = Clocks.FindOrAdd(Id); C.Total = Total; C.Partial = Partial; C.Rate = Rate; Again(); }
	void SetRain(float V) { Rain = PrevRain = FMath::Clamp(V, 0.0f, 1.0f); }
	void SetThunder(float V) { Thunder = PrevThunder = FMath::Clamp(V, 0.0f, 1.0f); }
	int32 SkyFlashTime = 0;

	// ---- where the camera is ----
	using FBiomeMix = TArray<TPair<FString, float>, TInlineAllocator<4>>;                                          // biomes and their shares, together 1
	static void SampleBiomes(const FVector& Pos, TFunctionRef<const FString*(int32, int32, int32)> BiomeAt, FBiomeMix& Out);
	void SetBiome(const FString& Id) { BiomeId = Id; }
	void SetBiomeMix(const FBiomeMix& M) { PrevMix = CamMix.Num() ? CamMix : M; CamMix = M; }                       // once a tick; in between it goes over
	void ViewMix(FBiomeMix& Out) const { for (const auto& B : CamMix) Out.Emplace(B.Key, B.Value * PartialTick); for (const auto& B : PrevMix) Out.Emplace(B.Key, B.Value * (1 - PartialTick)); if (!Out.Num()) Out.Emplace(BiomeId, 1.0f); }
	void Tick(); void TickPlayer(bool bInWater, int32 Conduit);                                                     // 20 times a second
	float PartialTick = 0;                                                                                         // how far the picture is between two ticks

	// ---- values ----
	float Float(const TCHAR* Literal) const { return Eval(FMCAttr::Id(Literal)).X; }                               // only with texts that stand in the code
	FVector4f Argb(const TCHAR* Literal) const { return Eval(FMCAttr::Id(Literal)); }
	FVector3f Rgb(const TCHAR* Literal) const { const FVector4f& V = Eval(FMCAttr::Id(Literal)); return FVector3f(V.X, V.Y, V.Z); }
	struct FLayerValue { int32 Kind = 0; uint8 Mod = 0; bool bOff = false; FVector4f After = FVector4f(0, 0, 0, 0), Arg = FVector4f(0, 0, 0, 0); };           // for the page about them: -1 usual, 0 dimension, 1 biome, 2 time, 3 weather; Mod 255: nothing there
	FVector4f ValueAt(const FString& Name, const FBiomeMix* At, TArray<FLayerValue>* Trace = nullptr) const { return Compute(FMCAttr::Id(Name), At, Trace); }  // somewhere else than at the camera
	bool FlagAt(const TCHAR* Name, int32 BiomeNr) const { FBiomeMix M; if (BiomeOrder.IsValidIndex(BiomeNr)) M.Emplace(BiomeOrder[BiomeNr], 1.0f); return Compute(FMCAttr::Id(Name), M.Num() ? &M : nullptr, nullptr).X != 0; }
	FVector4f AfterTimelines(const FString& Name, const FVector4f& V) const; TSharedPtr<FJsonValue> TimelineValue(const FString& Name) const;                 // for the sounds, which keep their other layers themselves
	static FVector4f ApplyRaw(const TSharedPtr<FJsonValue>& Entry, const FString& Name, const FVector4f& V) { return Entry ? FMCAttrChange::Read(FMCAttr::Of(FMCAttr::Id(Name)), Entry).On(V) : V; }

	int64 GetGameTime() const { return GameTime; } int64 DayTicks() const;
	float RainLevel(float A = 1) const { return FMath::Lerp(PrevRain, Rain, A); } float ThunderLevel(float A = 1) const { return FMath::Lerp(PrevThunder, Thunder, A) * RainLevel(A); }
	const FMCBiomeInfo& Biome(const FString& Id) const { static const FMCBiomeInfo Plain; const FMCBiomeInfo* B = Now.Biomes.Find(Id); return B ? *B : Plain; }
	const FString& BiomeName() const { return BiomeId; } const FString& DimensionType() const { return DimId; } const FString& LevelId() const { return LevelName; } const FString& Skybox() const { return Dim.Skybox; }
	float AmbientLight() const { return Dim.Ambient; } bool NetherShade() const { return Dim.bNetherShade; } bool HasSkyLight() const { return Dim.bSkyLight; } int32 MinY() const { return Dim.MinY; } int32 Height() const { return Dim.Height; } int32 MoonPhase() const { return (int32)Float(TEXT("moon_phase")) & 7; }

	struct FAmbientParticle { TSharedPtr<FMCMoteSpec> Type; float Chance = 0; };
	const TArray<FAmbientParticle>& AmbientParticles(int32 BiomeNr) { return ParticlesHere(BiomeNr).List; } const FMCMoteSpec& DripstoneParticle(int32 BiomeNr) { return *ParticlesHere(BiomeNr).Drip; }

	// ---- light and fog ----
	void Lightmap(TFunctionRef<void(int32 Block, int32 Sky, const FVector3f& Color)> Put, float NightVision, int32 OnlyBlock = -1, int32 OnlySky = -1) const; // the colour of every pair of light levels
	FVector3f Lightmap(int32 Block, int32 Sky, float NightVision = 0) const;
	struct FFog { FVector3f Color; float EnvStart, EnvEnd, RenderStart, RenderEnd, SkyEnd, CloudEnd; };             // Env: the haze of the place; Render: where the drawn world ends
	FFog ComputeFog(const FVector3f& Look, const FVector& Eye, int32 Medium, int32 EyeSkyLight, float DeltaTicks);  // Medium: 0 air, 1 water, 2 lava, 3 powder snow
	FVector3f EndFlash() const { return FVector3f(Flash.Now, Flash.X, Flash.Y); } bool FlashStartedThisTick() const { return Flash.Now > 0 && Flash.Was <= 0; }
	float DarknessPulse() const; float GetWaterVision() const; float NightVisionScale(bool bForLightmap = true) const;
	int32 RenderDistance = 12; float Brightness = 0.5f; bool bFlatWorld = false, bSpectator = false, bEyeInWater = false; int32 ConduitPower = 0;
	struct FVisionEffects { int32 NightVision = 0, Blindness = 0, Darkness = 0, FireResistance = 0; } Effects;       // ticks left, -1 for ever
	bool EffectBlocksSky() const { return Effects.Blindness != 0 || Effects.Darkness != 0; }

private:
	using FLayer = TMap<int32, FMCAttrChange>;                                                                      // by the number of the value
	struct FMotes { TArray<TSharedPtr<FJsonObject>> List; bool bList = false, bMore = false; TSharedPtr<FJsonObject> Drip; };
	struct FTimeline { FString Clock; int32 Period = 0; TMap<int32, FMCTimeKeys> Keys; };
	struct FDim { FMotes Motes; FLayer Layer; TArray<FString> Timelines; int32 MinY = -64, Height = 384; bool bSkyLight = true, bCeiling = false, bNetherShade = false; float Ambient = 0; FString Skybox = TEXT("overworld"), Clock; };
	struct FPlaces { TMap<FString, FDim> Dims; TMap<FString, FTimeline> Timelines; TMap<FString, FMCBiomeInfo> Biomes; TMap<FString, FLayer> BiomeLayers; TMap<FString, FMotes> BiomeMotes; void Biome(const FString& Id, const TSharedPtr<FJsonObject>& O); } Now, Own; // Own: the game's
	struct FClock { int64 Total = 0, Prev = 0; float Partial = 0, Rate = 1; }; TMap<FString, FClock> Clocks;
	struct FTimed { const FTimeline* Line; const FClock* Clock; }; TArray<FTimed, TInlineAllocator<8>> Timed() const; // the timelines of this dimension

	void Load(); static FLayer ReadLayer(const TSharedPtr<FJsonObject>& O); static FMotes ReadMotes(const TSharedPtr<FJsonObject>& O); static FDim ReadDim(const TSharedPtr<FJsonObject>& O); static FTimeline ReadTimeline(const TSharedPtr<FJsonObject>& O);
	struct FHere { TArray<FAmbientParticle> List; TSharedPtr<FMCMoteSpec> Drip; }; TMap<int32, FHere> Here; TMap<const FJsonObject*, TSharedPtr<FMCMoteSpec>> Motes; const FHere& ParticlesHere(int32 BiomeNr); TSharedPtr<FMCMoteSpec> Mote(const TSharedPtr<FJsonObject>& O);

	void Again() { ++Stamp; } mutable uint32 Stamp = 1; mutable float StampPartial = -1; mutable TArray<TPair<uint32, FVector4f>> Known;                       // values that are worked out already, until something changes
	const FVector4f& Eval(int32 Id) const; FVector4f Compute(int32 Id, const FBiomeMix* At, TArray<FLayerValue>* Trace) const;
	FVector3f Air(const FVector3f& Look) const; float BossShare() const { return FMath::Lerp(BossWas, Boss, PartialTick); }

	FString DimId = TEXT("minecraft:overworld"), LevelName = TEXT("minecraft:overworld"), BiomeId = TEXT("minecraft:plains"); FDim Dim; TArray<FString> BiomeOrder; FBiomeMix CamMix, PrevMix; bool bTimedMotes = false;
	int64 GameTime = 0; float Rain = 0, PrevRain = 0, Thunder = 0, PrevThunder = 0, RainFog = 0, Darkness = 0, Boss = 0, BossWas = 0, Flicker = 0; int32 InWater = 0;
	struct { int64 Round = 0; int32 From = 0, Long = 0; float Now = 0, Was = 0, X = 0, Y = 0; } Flash; void TickFlash();                                         // the light in the sky of the end
};
