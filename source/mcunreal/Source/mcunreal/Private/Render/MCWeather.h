// MCWeather.h — TASK-WEA: rain/snow columns (JOB A), splash particles + rain sound (JOB B),
// lightning bolt entity + sky flash (JOB C).
//
// Vanilla ports, all cited inline in MCWeather.cpp:
//   * WeatherEffectRenderer.java (c264/net/minecraft/client/renderer/) — column size tables,
//     extractRenderState, createRainColumnInstance / createSnowColumnInstance, prepareInstances
//     (alpha = lerp(min(d^2/r^2, 1), maxAlpha, 0.5) * intensity; rain maxAlpha 1.0, snow 0.8).
//   * ClientLevel.tickWeatherEffects (:362-413) — splash spawn loop + WEATHER_RAIN /
//     WEATHER_RAIN_ABOVE sound gate.
//   * Particle.java / WaterDropParticle / SplashParticle / BaseAshSmokeParticle / SmokeParticle —
//     exact sim (gravity, drag, collideBoundingBox per-axis clamp port, onGround rules).
//   * LightningBolt.java / LightningBoltRenderer.java — life/flashes/seed, 4 layers x (trunk 8 +
//     2 branches x 3) segments, 4 quads per segment, BOLT color (0.45, 0.45, 0.5, 0.3).
//   * Biome.java precipitation (TEMPERATURE_NOISE seed 1234, FROZEN NoiseStack seed 3456 shared
//     across 3 SimplexNoise ctors, BIOME_INFO_NOISE seed 2345), LegacyRandomSource LCG exact,
//     MarsagliaPolarGaussian exact, SimplexNoise/GradientNoise/NoiseStack exact.
//
// Rendering: one AMCWeatherActor (spawned by UMCWeatherSubsystem) at the camera eye every frame;
// rain/snow/particles/bolt/flash are ProceduralMeshComponents rebuilt per frame. Materials are
// MCMakeWorldMaterial(Name, mcwea_*.png runtime texture, bTranslucent=true, bTwoSided=true) with
// an opacity patch: MCMakeWorldMaterial wires MP_Opacity to the texture-alpha ComponentMask only
// (MCChunkActor.cpp), so VC.a (column fade alpha, bolt 0.3) is multiplied in via a CMOT_Float1
// custom node `
// sampled by the material's Lightmap node (MCEnvTexture rows 0-15, texel[S*W+B]).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
// CONT3 unblock: UE 5.9 renamed ARRAY_COUNT to UE_ARRAY_COUNT, but UHT still emits the old
// name into MCWea.generated.h (MCWeaMotionOpaqueIs). Shim it back before any generated header.
#ifndef ARRAY_COUNT
#define ARRAY_COUNT(A) UE_ARRAY_COUNT(A)
#endif
#include "MCWeather.generated.h"


class UProceduralMeshComponent;
class UMaterialInterface;
class UMCConnection;
class UMCWorldManager;
struct FMCEntityRecord;

// ---------------------------------------------------------------------------
// Exact LegacyRandomSource LCG (m264/net/minecraft/util/random/LegacyRandomSource.java):
// MODULUS_MASK = 2^48-1, MULTIPLIER = 25214903917, INCREMENT = 11. SetSeed(s) = ((s ^ 25214903917)
// & mask); Next(bits): Seed = (Seed*25214903917+11) & mask, return
// (int32)(Seed >> (48 - bits)). NextGaussian = MarsagliaPolarGaussian with one cached value.
// ---------------------------------------------------------------------------
struct FMCWeaRandom
{
	uint64 Seed = 0x5DEECE66DULL; // vanilla default seed state
	bool bHasGaussian = false;
	double CachedGaussian = 0.0;

	void SetSeed(int32 S)
	{
		Seed = ((uint64)(uint32)S ^ 25214903917ULL) & 281474976710655ULL;
		bHasGaussian = false;
		CachedGaussian = 0.0;
	}
	int32 Next(int32 Bits)
	{
		Seed = (Seed * 25214903917ULL + 11ULL) & 281474976710655ULL; // the result comes from the masked seed: with the raw product Next(31) can be negative
		return (int32)(uint32)(Seed >> (48 - Bits));
	}
	int32 NextInt() { return Next(32); }
	// LegacyRandomSource.nextInt(bound): power-of-2 fast path, else rejection (exact port).
	int32 NextIntBound(int32 Bound)
	{
		if ((Bound & -Bound) == Bound)
			return (int32)(((int64)Bound * (int64)Next(31)) >> 31);
		int32 Sample;
		int32 Modulo;
		do
		{
			Sample = Next(31);
			Modulo = Sample % Bound;
		} while (Sample - Modulo + (Bound - 1) < 0);
		return Modulo;
	}
	int64 NextLong()
	{
		return ((int64)(uint32)Next(32) << 32) | (int64)(uint32)Next(32);
	}
	float NextFloat() { return (float)Next(24) * 5.9604645E-8F; }
	double NextDouble()
	{
		const int32 Upper = Next(26);
		const int32 Lower = Next(27);
		return (((uint64)(uint32)Upper << 27) + (uint64)(uint32)Lower) * 1.1102230246251565E-16;
	}
	// MarsagliaPolarGaussian.nextGaussian (cached pair).
	double NextGaussian();
};

// Exact GradientNoise.SimplexNoise (m264/net/minecraft/util/math/noise/GradientNoise.java) with
// discardNoiseOffset=true (offsets 0) — the weather climate noises.
struct FMCWeaSimplex
{
	uint8 Perms[256];

	// CONT3 unblock: AMCWeatherActor is reflected; the UHT vtable-ctor helper default-
	// constructs every member, so this needs a default ctor (Perms filled by the seeded one).
	FMCWeaSimplex() = default;
	explicit FMCWeaSimplex(FMCWeaRandom& R);
	// 2D simplex, 70 * (n0 + n1 + n2), F2/G2 constants exact. Vanilla GradientNoise.SimplexNoise.get
	// returns float — the float return matters for the NoiseStack accumulation below.
	float Get(double Xin, double Yin) const;
};

// NoiseStack (amplitude * noise.get(x * frequency, y * frequency), summed).
struct FMCWeaNoiseStack
{
	struct FLayer { const FMCWeaSimplex* Noise; float Amplitude; float Frequency; };
	TArray<FLayer> Layers;
	// NoiseStack.get exact: `
	// each term accumulated in float (vanilla Noise.get returns float).
	float Get(double X, double Y) const
	{
		float Sum = 0.0F;
		for (const FLayer& L : Layers)
			Sum += L.Amplitude * L.Noise->Get(X * L.Frequency, Y * L.Frequency);
		return Sum;
	}
};

// Biome precipitation type (Biome.Precipitation).
enum class EMCWeaPrecip : uint8 { None = 0, Rain, Snow };

// One WeatherEffectRenderer.ColumnInstance (rain: uOffset 0, vOffset wrapped; snow: u/v offsets
// + brightened light coords).
struct FMCWeaColumn
{
	float X = 0, Z = 0;
	int32 BottomY = 0, TopY = 0;
	float UOffset = 0, VOffset = 0;
	uint32 LightCoords = 0; // pack(block, sky) = block<<4 | sky<<20
};

// One simulated splash/smoke particle (Particle.java + WaterDropParticle/SplashParticle/
// BaseAshSmokeParticle exact fields).
struct FMCWeaParticle
{
	enum class EKind : uint8 { WaterDrop, Smoke };
	EKind Kind = EKind::WaterDrop;
	double X = 0, Y = 0, Z = 0;       // position (MC blocks)
	double XO = 0, YO = 0, ZO = 0;    // previous tick position (lerp for render)
	double XD = 0, YD = 0, ZD = 0;    // speed
	int32 Age = 0, Lifetime = 0;
	float Gravity = 0.06F;            // rain 0.06, smoke -0.1
	float Friction = 0.98F;           // rain 0.98, smoke 0.96
	bool bSpeedUpWhenYMotionIsBlocked = false; // smoke true
	bool bOnGround = false;
	bool bStoppedByCollision = false;
	bool bRemoved = false;
	bool bHasPhysics = true;
	float BbWidth = 0.2F;             // setSize(0.2, 0.2) base; water drop 0.01
	float BbHeight = 0.2F;
	float MinX = 0, MinY = 0, MinZ = 0; // bbox min (setPos/setSize exact)
	float MaxX = 0, MaxY = 0, MaxZ = 0;
	float QuadSize = 0.15F;           // SingleQuadParticle: 0.1*(r*0.5+0.5)*2 in [0.1, 0.2]
	float RCol = 1, GCol = 1, BCol = 1, Alpha = 1;
	int32 SpriteIndex = 0;            // splash tile 0..3; smoke sprite = 7 - floor(age*8/lifetime)
};

// One client-side LightningBolt entity (LightningBolt.java).
struct FMCWeaBolt
{
	int32 Eid = 0;
	double X = 0, Y = 0, Z = 0; // MC position (authoritative spawn pos; vanilla bolts don't move)
	int32 Life = 2;
	int32 Flashes = 1;
	int64 Seed = 0;
	bool bDead = false;
	FMCWeaRandom Rnd; // per-bolt random (vanilla: random field, seeded from entity random)
};

UCLASS()
class AMCWeatherActor : public AActor
{
	GENERATED_BODY()

public:
	AMCWeatherActor();

	virtual void Tick(float DeltaSeconds) override;

	// ClientboundEntitySpawn hook (UMCConnection::OnEntitySpawn). Lightning bolts only.
	void HandleEntitySpawn(const FMCEntityRecord& Record);

private:
	void EnsureResources();
	void BindConnection(UMCConnection* Conn);
	void TickWeather(float PartialTicks);          // 20 Hz: tickWeatherEffects + bolt life + sound
	void RebuildColumns(float PartialTicks, float Intensity); // per frame: extractRenderState port
	void RebuildParticles(float PartialTicks);     // per frame: billboard quads
	void RebuildBolts();                           // per frame: LightningBoltRenderer port

	// Column mesh builders (UV sub-quad splitting documented at the call sites).
	// CONT3 unblock: last parameter renamed Col -> ColOut; 'Col' was already used by the
	// FMCWeaColumn& parameter (C2373 redefinition broke both declarations).
	void EmitRainColumn(const FMCWeaColumn& Col, float CamX, float CamY, float CamZ,
		float Alpha, TArray<FVector>& Pos, TArray<FVector2D>& UV0, TArray<FVector2D>& UV1,
		TArray<FLinearColor>& ColOut, TArray<int32>& Tris);
	void EmitSnowColumn(const FMCWeaColumn& Col, float CamX, float CamY, float CamZ,
		float Alpha, TArray<FVector>& Pos, TArray<FVector2D>& UV0, TArray<FVector2D>& UV1,
		TArray<FLinearColor>& ColOut, TArray<int32>& Tris);
	void FinishMesh(UProceduralMeshComponent* PMC, const TArray<FVector>& Pos,
		const TArray<FVector2D>& UV0, const TArray<FVector2D>& UV1,
		const TArray<FLinearColor>& Col, const TArray<int32>& Tris, UMaterialInterface* Mat);

public:
	static bool RainsAt(int32 X, int32 Y, int32 Z); // Level.isRainingAt
	static FColor Land(int32 X, int32 Z); // the same for ULTRA: R rain, G snow, B open sea, A swamp
	static int32 RainKind(int32 X, int32 Z); // does rain fall as rain on the ground here, whatever the weather: 1 yes, 0 no (desert, snow), -1 not known yet
private:
	// Biome climate (Biome.java exact).
	EMCWeaPrecip GetPrecipitation(int32 X, int32 Y, int32 Z, const struct FMCBiomeInfo& Info) const;
	float GetHeightAdjustedTemperature(int32 X, int32 Y, int32 Z, const struct FMCBiomeInfo& Info) const;

	UMCConnection* Conn = nullptr;
	bool bDelegateBound = false;
	// OnEntitySpawn is SINGLE-cast: the PC assigns its SpawnEntityActor lambda at connect
	// (MCUnrealPlayerController.cpp) and any later BindUObject replaces it. BindConnection
	// captures the incumbent here and HandleEntitySpawn forwards to it, so neither owner loses.
	UMCWorldManager* WorldMgr = nullptr;

	FMCWeaRandom ColumnRandom;   // extractRenderState per-column seeded RandomSource
	FMCWeaRandom TickRandom;     // ClientLevel tickWeatherEffects random (seeded per tick)
	FMCWeaRandom SpriteRandom;   // ParticleEngine random analog (persistent, unseeded) for sprite choice
	FMCWeaRandom BoltRandom;     // lightning seed/flashes

	// Climate noises (Biome.java statics, seeds 1234 / 3456-shared / 2345).
	FMCWeaSimplex TemperatureNoise;
	FMCWeaNoiseStack FrozenNoise;
	FMCWeaSimplex BiomeInfoNoise;
	FMCWeaRandom FrozenRandom; // shared RNG across the 3 FROZEN SimplexNoise ctors

	TArray<FMCWeaParticle> Particles;
	TArray<FMCWeaBolt> Bolts;
	int32 RainSoundTime = 0; // ClientLevel.rainSoundTime
	int32 SkyFlashTime = 0;  // ClientLevel.skyFlashTime (set to 2 by bolts, decremented per tick)
	bool bResourcesReady = false;

	// Biome name cache: registry id -> name (Registries "minecraft:worldgen/biome" wire order).
	TMap<int32, FString> BiomeNames; TWeakObjectPtr<class UMCConnection> BoundTo;

public: // CONT3 unblock: UPROPERTY members were under private:, breaking UHT gen STRUCT_OFFSET (C2248)
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> RainMesh;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> SnowMesh;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> SplashMesh;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> SmokeMesh;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> BoltMesh;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> RainMat;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> RainMatLook;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SnowMat;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> ParticleMat; // splash quads, mcwea_splash.png (32x8, 4 tiles)
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SplashPaleMat; // the same for the realistic look, paler
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SmokeMat;    // smoke quads, mcwea_generic.png (64x8, 8 tiles)
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BoltMat;
};

UCLASS()
class UMCWeatherSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UMCWeatherSubsystem();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

public: // CONT3 unblock: UHT gen.cpp STRUCT_OFFSET const-inits need public UPROPERTYs (C2248)
	UPROPERTY()
	TObjectPtr<AMCWeatherActor> WeatherActor;
};