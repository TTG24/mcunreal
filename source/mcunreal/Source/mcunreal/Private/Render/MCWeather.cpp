// ORCHESTRATOR 2026-12-21 18:51: axes and materials changed under this file, read WORKER-RULES.md rules 19 and 20 before editing it (Unreal = x, z, y; no graph edits).
// MCWeather.cpp — TASK-WEA implementation. Every formula cites its 26.4 Java source
// (<java-source>/{c264,m264}); nothing invented.
//
// Coordinate contract (WORKER-RULES rule 19, 2026-12-21 18:51): MC (x, y-up, z) -> UE (x, z, y)
// * 100 (MCAxes.h MCToUE). The actor root rides the camera eye every frame, so all mesh vertices
// are camera-relative (WeatherEffectRenderer / Particle extract both subtract the camera pos).
#include "Render/MCWeather.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Render/MCUltraFx.h"
#include "MCUltra.h"
#include "Entity/MCGpuModels.h"
#include "MCUnreal.h"
#include "Render/MCChunkActor.h" // MCMakeWorldMaterial
#include "Render/MCTextureUtil.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"
#include "Net/MCConnection.h"
#include "Net/MCBuffer.h" // FNbtTag
#include "Entity/MCEntityStore.h" // FMCEntityRecord
#include "Player/MCUnrealPlayerController.h"
#include "Render/MCLook.h"
#include "Player/MCOptions.h" // Q280: GMCOptions weatherRadius / hideLightningFlashes
#include "Sound/MCSoundManager.h"
#include "Generated/MCWea.generated.h"
#include "ProceduralMeshComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Engine/World.h" // UWorld (Cast<UWorld>, IsGameWorld, SpawnActor, GetSubsystem)
#include "Engine/Texture2D.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

// TASK-WEA diagnostics: mc.weather.debug 1 logs actor state once per second (Tick), every
// entity spawn (HandleEntitySpawn), resource pointers (EnsureResources) and bind status.
static TAutoConsoleVariable<int32> CVarWeaDebug(TEXT("mc.weather.debug"), 0,
	TEXT("1 = weather actor logs rain level, column counts, entity spawns and bind state."));

// ---------------------------------------------------------------------------
// Column size table (WeatherEffectRenderer ctor): for z,x in 0..31,
//   deltaX = x - 16, deltaZ = z - 16, distance = Mth.length(deltaX, deltaZ);
//   columnSizeX[z*32+x] = -deltaZ / distance; columnSizeZ[z*32+x] = deltaX / distance.
// Vanilla divides by zero at the center (index 528) producing NaN; guarded here (both 0).
// ---------------------------------------------------------------------------
static float GWeaColumnSizeX[1024];
static float GWeaColumnSizeZ[1024];
static bool GWeaColumnTableReady = false;

static void WeaInitColumnTable()
{
	if (GWeaColumnTableReady) return;
	GWeaColumnTableReady = true;
	for (int32 Z = 0; Z < 32; ++Z)
	{
		for (int32 X = 0; X < 32; ++X)
		{
			const float DeltaX = (float)X - 16.0F;
			const float DeltaZ = (float)Z - 16.0F;
			const float Distance = FMath::Sqrt(DeltaX * DeltaX + DeltaZ * DeltaZ);
			if (Distance < 1e-6F)
			{
				GWeaColumnSizeX[Z * 32 + X] = 0.0F;
				GWeaColumnSizeZ[Z * 32 + X] = 0.0F;
			}
			else
			{
				GWeaColumnSizeX[Z * 32 + X] = -DeltaZ / Distance;
				GWeaColumnSizeZ[Z * 32 + X] = DeltaX / Distance;
			}
		}
	}
}

// Climate noise RNG scratch (Biome.java statics seed WorldgenRandom once each; sequential
// re-seeding of one scratch reproduces the streams exactly).
static FMCWeaRandom GWeaClimateRandom;
static FMCWeaRandom& WeaSeed(int32 S)
{
	GWeaClimateRandom.SetSeed(S);
	return GWeaClimateRandom;
}

#if WITH_EDITOR
// Material helpers replicated from MCChunkActor.cpp:94-96 (file-local there).
template <class T>
static T* WeaAddNode(UMaterial* M)
{
	T* E = NewObject<T>(M);
	M->GetEditorOnlyData()->ExpressionCollection.AddExpression(E);
	return E;
}

static void WeaAddInput(UMaterialExpressionCustom* C, const TCHAR* Name, UMaterialExpression* E, int32 Out = 0)
{
	FCustomInput I;
	I.InputName = Name;
	I.Input.Expression = E;
	I.Input.OutputIndex = Out;
	C->Inputs.Add(I);
}
#endif

// Runtime PNG load, exact mcdestroy pattern (MCChunkActor.cpp GetDestroyTexture): path A
// (ManualMipFill via MCVecTexPathFromCVar default), row-flipped, bEotf=false.
static UTexture2D* WeaMakeTexture(const TCHAR* Tag, const TCHAR* FileName, bool bPale = false)
{
	const FString Path = FPaths::Combine(FPaths::ProjectContentDir(),
		FString::Printf(TEXT("MCUnreal/Textures/%s"), FileName));
	TArray<uint8> Png;
	if (!FFileHelper::LoadFileToArray(Png, *Path))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("WEA texture missing: %s"), *Path);
		return nullptr;
	}
	int32 W = 0, H = 0;
	TArray<uint8> BGRA;
	const bool bRead = MCDecodePngToBGRA(Png, W, H, BGRA); if (bRead && bPale) for (int32 i = 0; i + 3 < BGRA.Num(); i += 4) { const uint8 To[3] = { 226, 214, 204 }; for (int32 k = 0; k < 3; ++k) BGRA[i + k] = (uint8)(BGRA[i + k] * 0.2f + To[k] * 0.8f); BGRA[i + 3] = (uint8)(BGRA[i + 3] * 0.55f); } // the realistic look: real drops are not blue, they show the sky
	if (!bRead)
		return nullptr;
	TArray<uint8> Flipped;
	Flipped.SetNumUninitialized(W * H * 4);
	const int64 RowBytes = (int64)W * 4;
	for (int32 R = 0; R < H; ++R)
		FMemory::Memcpy(Flipped.GetData() + R * RowBytes, BGRA.GetData() + (H - 1 - R) * RowBytes, RowBytes);
	return MCCreateTextureFromBGRA(Tag, MCVecTexPathFromCVar(), Flipped.GetData(), W, H, false, bPale ? nullptr : &Png); // with the file at hand the pixels would be ignored
}

#if WITH_EDITOR
// MCMakeWorldMaterial wires MP_Opacity to the texture-alpha ComponentMask only (its main custom
// node C does C.rgb *= VC.rgb * Light but never touches C.a), so vertex alpha (column fade,
// bolt 0.3) would be ignored. Patch: multiply Input0.a * VC.a into MP_Opacity.
static void WeaPatchOpacity(UMaterial* M)
{
	if (!M) return;
	UMaterialExpressionCustom* AtlasNode = nullptr;
	for (UMaterialExpression* E : M->GetEditorOnlyData()->ExpressionCollection.Expressions)
	{
		if (UMaterialExpressionCustom* C = Cast<UMaterialExpressionCustom>(E))
		{
			if (C->Code.Contains(TEXT("Atlas.Load")))
			{
				AtlasNode = C;
				break;
			}
		}
	}
	if (!AtlasNode) return;
	UMaterialExpressionCustom* Mul = WeaAddNode<UMaterialExpressionCustom>(M);
	Mul->OutputType = CMOT_Float1;
	Mul->Description = TEXT("WeaOpacity");
	Mul->Code = TEXT("return Input0.a * VC.a;");
	WeaAddInput(Mul, TEXT("Input0"), AtlasNode, 0);
	UMaterialExpressionVertexColor* VC = WeaAddNode<UMaterialExpressionVertexColor>(M);
	WeaAddInput(Mul, TEXT("VC"), VC, 0);
	if (FExpressionInput* Op = M->GetExpressionInputForProperty(MP_Opacity))
	{
		Op->Expression = Mul;
		Op->OutputIndex = 0;
	}
}
#endif

// ---------------------------------------------------------------------------
// FMCWeaRandom::NextGaussian — LegacyRandomSource.nextGaussian = MarsagliaPolarGaussian with
// one cached value (m264 .../random/LegacyRandomSource.java):
//   loop { x = 2*nextDouble()-1; y = 2*nextDouble()-1; r2 = x*x+y*y } while (r2 >= 1 || r2 == 0);
//   multiplier = sqrt(-2 * ln(r2) / r2); nextNext = y * multiplier (cached); return x * multiplier.
// ---------------------------------------------------------------------------
double FMCWeaRandom::NextGaussian()
{
	if (bHasGaussian)
	{
		bHasGaussian = false;
		return CachedGaussian;
	}
	double X = 0, Y = 0, R2 = 0;
	do
	{
		X = 2.0 * NextDouble() - 1.0;
		Y = 2.0 * NextDouble() - 1.0;
		R2 = X * X + Y * Y;
	} while (R2 >= 1.0 || R2 == 0.0);
	// CONT3 unblock: FMath::Log does not exist in UE 5.9; FMath::Loge is the natural log (vanilla Math.log).
	const double Multiplier = FMath::Sqrt(-2.0 * FMath::Loge(static_cast<double>(R2)) / R2);
	CachedGaussian = Y * Multiplier;
	bHasGaussian = true;
	return X * Multiplier;
}

// ---------------------------------------------------------------------------
// FMCWeaSimplex — GradientNoise.java verbatim. Ctor: 3 discarded nextDouble (offsets, zero since
// discardNoiseOffset), identity perms, then i in 0..255 {
// swap perms[i], perms[offset + i] }.
// ---------------------------------------------------------------------------
FMCWeaSimplex::FMCWeaSimplex(FMCWeaRandom& R)
{
	// GradientNoise ctor with noiseOffsetScale = 0 still consumes 3 nextDouble.
	(void)R.NextDouble();
	(void)R.NextDouble();
	(void)R.NextDouble();
	for (int32 I = 0; I < 256; ++I)
		Perms[I] = (uint8)I;
	for (int32 I = 0; I < 256; ++I)
	{
		const int32 Offset = R.NextIntBound(256 - I); checkf(Offset >= 0 && Offset + I < 256, TEXT("noise table offset %d at %d"), Offset, I);
		const uint8 T = Perms[I];
		Perms[I] = Perms[Offset + I];
		Perms[Offset + I] = T;
	}
}

// GradientNoise.GRADIENT, entries 0..11 used (gi % 12); entries 12..15 are duplicates in vanilla.
static const double GWeaGradient[16][3] = {
	{ 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 },
	{ 1, 0, 1 }, { -1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 },
	{ 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 },
	{ 1, 1, 0 }, { 0, -1, 1 }, { -1, 1, 0 }, { 0, -1, -1 }
};

float FMCWeaSimplex::Get(double Xin, double Yin) const
{
	// SimplexNoise.get exact (discardNoiseOffset: offsets 0).
	static const double F2 = 0.5 * (FMath::Sqrt(3.0) - 1.0);
	static const double G2 = (3.0 - FMath::Sqrt(3.0)) / 6.0;
	const double S = (Xin + Yin) * F2;
	const int32 I = FMath::FloorToInt64(Xin + S);
	const int32 J = FMath::FloorToInt64(Yin + S);
	const double T = (double)(I + J) * G2;
	const double X0 = (double)I - T;
	const double Y0 = (double)J - T;
	const double XOut = Xin - X0;
	const double YOut = Yin - Y0;
	int32 I1, J1;
	if (XOut > YOut) { I1 = 1; J1 = 0; } else { I1 = 0; J1 = 1; }
	const double X1 = XOut - I1 + G2;
	const double Y1 = YOut - J1 + G2;
	const double X2 = XOut - 1.0 + 2.0 * G2;
	const double Y2 = YOut - 1.0 + 2.0 * G2;
	const int32 II = I & 0xFF;
	const int32 JJ = J & 0xFF;
	const auto Perm = [this](int32 V) { return (int32)Perms[V & 0xFF]; };
	const int32 GI0 = (II + Perm(JJ)) % 12;
	const int32 GI1 = (II + I1 + Perm(JJ + J1)) % 12;
	const int32 GI2 = (II + 1 + Perm(JJ + 1)) % 12;
	// getCornerNoise3D(gx, gy, 0.0, base 0.5): t = 0.5 - x^2 - y^2; if t < 0 -> 0; else t *= t,
	// n = t * t * gradient.dot(x, y, 0).
	auto Corner = [](const double* G, double X, double Y) -> double
	{
		double T0 = 0.5 - X * X - Y * Y;
		if (T0 < 0.0) return 0.0;
		T0 *= T0;
		return T0 * T0 * (G[0] * X + G[1] * Y + G[2] * 0.0);
	};
	const double N0 = Corner(GWeaGradient[GI0], XOut, YOut);
	const double N1 = Corner(GWeaGradient[GI1], X1, Y1);
	const double N2 = Corner(GWeaGradient[GI2], X2, Y2);
	return (float)(70.0 * (N0 + N1 + N2));
}

// ---------------------------------------------------------------------------
// AMCWeatherActor
// ---------------------------------------------------------------------------
AMCWeatherActor::AMCWeatherActor()
	: TemperatureNoise(WeaSeed(1234))
	, BiomeInfoNoise(WeaSeed(2345))    // Biome.BIOME_INFO_NOISE, seed 2345
{
	// Declaration order forces the frozen stack into the ctor body: FrozenRandom (seed 3456) is
	// declared after FrozenNoise, and Biome.FROZEN_TEMPERATURE_NOISE shares ONE WorldgenRandom
	// across 3 sequential SimplexNoise ctors. NoiseStack.builder().add(noise, frequency, amplitude):
	// layer0 freq 1.0 amp 0.14285715, layer1 freq 0.5 amp 0.2857143, layer2 freq 0.25 amp 0.5714286.
	FrozenRandom.SetSeed(3456);
	FMCWeaSimplex* S0 = new FMCWeaSimplex(FrozenRandom);
	FMCWeaSimplex* S1 = new FMCWeaSimplex(FrozenRandom);
	FMCWeaSimplex* S2 = new FMCWeaSimplex(FrozenRandom);
	FrozenNoise.Layers = { { S0, 0.14285715F, 1.0F }, { S1, 0.2857143F, 0.5F }, { S2, 0.5714286F, 0.25F } };

	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.0F; // every frame; 20 Hz logic runs off an internal accumulator

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("WeaRoot"));
	SetRootComponent(Root);
	RainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RainMesh"));
	SnowMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SnowMesh"));
	SplashMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SplashMesh"));
	SmokeMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SmokeMesh"));
	BoltMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BoltMesh"));
	RainMesh->SetupAttachment(Root);
	SnowMesh->SetupAttachment(Root);
	SplashMesh->SetupAttachment(Root);
	SmokeMesh->SetupAttachment(Root);
	BoltMesh->SetupAttachment(Root);
	for (UProceduralMeshComponent* M : { RainMesh, SnowMesh, SplashMesh, SmokeMesh, BoltMesh })
	{
		M->SetCastShadow(false);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	WeaInitColumnTable();
}

void AMCWeatherActor::EnsureResources()
{
	if (bResourcesReady) return;
	bResourcesReady = true; // set first: partial failure must not retry every frame

	UTexture2D* RainTex = WeaMakeTexture(TEXT("mcwea_rain"), TEXT("mcwea_rain.png"));
	UTexture2D* SnowTex = WeaMakeTexture(TEXT("mcwea_snow"), TEXT("mcwea_snow.png"));
	UTexture2D* SplashTex = WeaMakeTexture(TEXT("mcwea_splash"), TEXT("mcwea_splash.png"));
	UTexture2D* GenericTex = WeaMakeTexture(TEXT("mcwea_generic"), TEXT("mcwea_generic.png"));
	UTexture2D* WhiteTex = WeaMakeTexture(TEXT("mcwea_white"), TEXT("mcwea_white.png"));

	auto MakeMat = [](const TCHAR* Name, UTexture2D* Tex) -> UMaterialInterface*
	{
		if (!Tex) return nullptr;
		UMaterialInterface* M = MCMakeWorldMaterial(Name, Tex, true, true, /*bVertexAlpha=*/true);
		if (auto* D = Cast<UMaterialInstanceDynamic>(M)) D->SetScalarParameterValue(TEXT("Veil"), 1.0f); // not seen behind water and glass, as in Java
		// opacity = texture alpha x vertex alpha comes from bVertexAlpha
		return M;
	};
	RainMat = MakeMat(TEXT("MC_WeatherRainMat"), RainTex);
	RainMatLook = MakeMat(TEXT("MC_WeatherRainLookMat"), WeaMakeTexture(TEXT("mcwea_rain_look"), TEXT("mcwea_rain.png"), true));
	SnowMat = MakeMat(TEXT("MC_WeatherSnowMat"), SnowTex);
	ParticleMat = MakeMat(TEXT("MC_WeatherParticleMat"), SplashTex); SplashPaleMat = MakeMat(TEXT("MC_WeatherParticlePaleMat"), WeaMakeTexture(TEXT("mcwea_splash_pale"), TEXT("mcwea_splash.png"), true)); // Fabulous and Ultra: Java's drops are dark blue
	SmokeMat = MakeMat(TEXT("MC_WeatherSmokeMat"), GenericTex);
	BoltMat = MakeMat(TEXT("MC_WeatherBoltMat"), WhiteTex);

	UE_LOG(LogMCUnreal, Log, TEXT("WEA resources: tex rain=%d snow=%d splash=%d generic=%d white=%d | mat rain=%d snow=%d particle=%d smoke=%d bolt=%d"),
		RainTex != nullptr, SnowTex != nullptr, SplashTex != nullptr, GenericTex != nullptr, WhiteTex != nullptr,
		RainMat != nullptr, SnowMat != nullptr, ParticleMat != nullptr, SmokeMat != nullptr, BoltMat != nullptr);
}

void AMCWeatherActor::BindConnection(UMCConnection* C)
{
	if (!C) return;
	// Called every frame. The names come with the server's registries, after the connection itself, and may differ on the next server: taken over once and too early they stayed empty,
	// no place had a biome, and it never rained or snowed (found on 2026-12-27).
	if (const TArray<TPair<FString, FNbtTag>>* Reg = C->Registries.Find(TEXT("minecraft:worldgen/biome")); Reg && Reg->Num() && (BiomeNames.Num() != Reg->Num() || BiomeNames.FindRef(Reg->Num() - 1) != Reg->Last().Key || BiomeNames.FindRef(0) != (*Reg)[0].Key))
	{
		BiomeNames.Empty(Reg->Num()); for (int32 I = 0; I < Reg->Num(); ++I) BiomeNames.Add(I, (*Reg)[I].Key); // the index is the biome id of the chunk packets
		UE_LOG(LogMCUnreal, Log, TEXT("WEA biomes: %d"), BiomeNames.Num());
	}
	if (bDelegateBound && BoundTo == C) return;
	bDelegateBound = true; BoundTo = C;
	// OnEntitySpawn is multicast (rule 22d): several systems listen.
	C->OnEntitySpawn.AddUObject(this, &AMCWeatherActor::HandleEntitySpawn);
	UE_LOG(LogMCUnreal, Log, TEXT("WEA bind: conn=%p biomes=%d"), static_cast<void*>(C), BiomeNames.Num());
}

void AMCWeatherActor::HandleEntitySpawn(const FMCEntityRecord& Record)
{
	if (CVarWeaDebug.GetValueOnGameThread() != 0)
		UE_LOG(LogMCUnreal, Log, TEXT("WEA ent spawn eid=%d type='%s' pos=(%.1f,%.1f,%.1f)"),
			Record.Eid, *Record.TypeName, Record.Pos.X, Record.Pos.Y, Record.Pos.Z);
	if (!Record.TypeName.Contains(TEXT("lightning_bolt"))) return;
	FMCWeaBolt B;
	B.Eid = Record.Eid;
	B.X = Record.Pos.X;
	B.Y = Record.Pos.Y;
	B.Z = Record.Pos.Z;
	B.Life = 2; // LightningBolt.START_LIFE
	// LightningBolt ctor
	B.Seed = BoltRandom.NextLong();
	B.Flashes = BoltRandom.NextIntBound(3) + 1;
	B.bDead = false;
	Bolts.Add(B); MCUltraFx_Bolt(FVector(B.X, B.Y, B.Z), B.Seed);
	UE_LOG(LogMCUnreal, Log, TEXT("WEA lightning spawn eid=%d"), Record.Eid);
}

// ---------------------------------------------------------------------------
// UMCWeatherSubsystem
// ---------------------------------------------------------------------------
UMCWeatherSubsystem::UMCWeatherSubsystem()
{
}

void UMCWeatherSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

// Never spawn from Initialize: it also runs for the editor's own worlds, and the world is not set up yet.
bool UMCWeatherSubsystem::ShouldCreateSubsystem(UObject* Outer) const { const UWorld* W = Cast<UWorld>(Outer); return W && W->IsGameWorld() && Super::ShouldCreateSubsystem(Outer); }
void UMCWeatherSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!WeatherActor) WeatherActor = InWorld.SpawnActor<AMCWeatherActor>(AMCWeatherActor::StaticClass());
}

void UMCWeatherSubsystem::Deinitialize()
{
	WeatherActor = nullptr; // the world destroys its actors itself
	Super::Deinitialize();
}

// ---------------------------------------------------------------------------
// Particle spawn — exact RNG consumption order (verified against Particle.java,
// WaterDropParticle.java, BaseAshSmokeParticle.java, SingleQuadParticle.java).
//   3-arg Particle ctor:  lifetime3 = rf; lifetime = (int)(4.0F / (lifetime3*0.9F + 0.1F)).
//   6-arg ctor (xa=ya=za=0 for rain): xd/yd/zd = (rf*2-1)*0.4 each; speed = (rf+rf+1.0F)*0.15F
//   (float expr widened); normalize xd/yd/zd by length * speed * 0.4F, yd += 0.1F.
//   SingleQuadParticle: quadSize = (rf*0.5F + 0.5F) * 0.1F * 2.0F.
//   WaterDropParticle: xd *= 0.3; yd = rf*0.2F + 0.1F; zd *= 0.3; setSize(0.01,0.01);
//     gravity 0.06; lifetime = (int)(8.0 / (rf*0.8F + 0.2F)); RAIN particle type uses the
//     splash_0..3 sprite set directly (splash.json), chosen per particle.
//   SmokeParticle -> BaseAshSmokeParticle(..., dir 0.1,0.1,0.1, 0,0,0, scale 1.0, colorRandom
//     0.3, maxLifetime 8, gravity -0.1, physics): col = rf*0.3; quadSize *= 0.75;
//     lifetime = max((int)((float)8 / (rf*0.8F + 0.2F) * 1.0F), 1); friction 0.96.
// ---------------------------------------------------------------------------
static void WeaSpawnParticle(TArray<FMCWeaParticle>& Out, FMCWeaRandom& SpriteRandom,
	bool bSmoke, double X, double Y, double Z)
{
	FMCWeaParticle P;
	FMCWeaRandom PR; // Particle.random = RandomSource.create() per particle (default unseeded state).
	P.Lifetime = (int32)(4.0F / (PR.NextFloat() * 0.9F + 0.1F));
	P.BbWidth = 0.2F;
	P.BbHeight = 0.2F;
	P.X = X; P.Y = Y; P.Z = Z;
	P.XO = X; P.YO = Y; P.ZO = Z;
	P.MinX = (float)X - 0.1F; P.MinY = (float)Y; P.MinZ = (float)Z - 0.1F;
	P.MaxX = (float)X + 0.1F; P.MaxY = (float)Y + 0.2F; P.MaxZ = (float)Z + 0.1F;

	double XD = (PR.NextFloat() * 2.0F - 1.0F) * 0.4;
	double YD = (PR.NextFloat() * 2.0F - 1.0F) * 0.4;
	double ZD = (PR.NextFloat() * 2.0F - 1.0F) * 0.4;
	const float FSpeed = (PR.NextFloat() + PR.NextFloat() + 1.0F) * 0.15F;
	const double DD = FMath::Sqrt(XD * XD + YD * YD + ZD * ZD);
	XD = XD / DD * FSpeed * 0.4;
	YD = YD / DD * FSpeed * 0.4 + 0.1;
	ZD = ZD / DD * FSpeed * 0.4;

	P.QuadSize = (PR.NextFloat() * 0.5F + 0.5F) * 0.1F * 2.0F;
	P.Alpha = 1.0F;

	if (bSmoke)
	{
		P.Kind = FMCWeaParticle::EKind::Smoke;
		P.Gravity = -0.1F;
		P.Friction = 0.96F;
		P.bSpeedUpWhenYMotionIsBlocked = true;
		XD *= 0.1; YD *= 0.1; ZD *= 0.1; // *= dirX/Y/Z (0.1); += xa/ya/za (0).
		const float Col = PR.NextFloat() * 0.3F;
		P.RCol = Col; P.GCol = Col; P.BCol = Col;
		P.QuadSize *= 0.75F * 1.0F;
		P.Lifetime = FMath::Max((int32)((float)8 / (PR.NextFloat() * 0.8F + 0.2F) * 1.0F), 1);
		P.SpriteIndex = 7; // setSpriteFromAge(age 0) -> sprites[0]; smoke.json order = generic_7 first.
	}
	else
	{
		P.Kind = FMCWeaParticle::EKind::WaterDrop;
		P.Gravity = 0.06F;
		P.Friction = 0.98F;
		XD *= 0.3F;
		YD = PR.NextFloat() * 0.2F + 0.1F; // overrides the 6-arg yd.
		ZD *= 0.3F;
		// setSize(0.01, 0.01): bbox (X-0.005, Y, Z-0.005, X+0.005, Y+0.01, Z+0.005).
		P.BbWidth = 0.01F;
		P.BbHeight = 0.01F;
		P.MinX = (float)X - 0.005F; P.MaxX = (float)X + 0.005F;
		P.MinZ = (float)Z - 0.005F; P.MaxZ = (float)Z + 0.005F;
		P.Lifetime = (int32)(8.0 / (PR.NextFloat() * 0.8F + 0.2F));
		P.SpriteIndex = SpriteRandom.NextIntBound(4); // splash_0..3.
	}
	P.XD = XD; P.YD = YD; P.ZD = ZD;
	Out.Add(P);
}

// Particle.move + Entity.collideBoundingBox exact port. Per-axis clamp rule derived from
// VoxelShape.collideX for unit-cube/box colliders (see MCWeather.h comments):
//   d > 0: clamp only if movingMax < colliderMin: nd = colliderMin - movingMax; if nd >= -1e-7: d = min(d, nd).
//   d < 0: clamp only if movingMin >= colliderMax: nd = colliderMax - movingMin; if nd <= 1e-7: d = max(d, nd).
// Colliders: non-air/non-fluid blocks
// (BX, BY, BZ, BX+1, BY + GMCWeaCollisionTop16[state]/16, BZ+1). Water/lava and air have empty
// collision shapes for particles (LiquidBlock.getCollisionShape -> PositionCollisionContext).
static void WeaMoveParticle(FMCWeaParticle& P, UMCWorldManager* WM)
{
	if (P.bStoppedByCollision) return;
	const double OrigXA = P.XD, OrigYA = P.YD, OrigZA = P.ZD;

	if (P.bHasPhysics && (P.XD != 0.0 || P.YD != 0.0 || P.ZD != 0.0)
		&& P.XD * P.XD + P.YD * P.YD + P.ZD * P.ZD < 10000.0)
	{
		// Candidate blocks: BlockCollisions cursor over bbox expanded by the full movement.
		const double BMinX = P.MinX, BMaxX = P.MaxX;
		const double BMinY = P.MinY, BMaxY = P.MaxY;
		const double BMinZ = P.MinZ, BMaxZ = P.MaxZ;
		const double EMinX = FMath::Min(BMinX, BMinX + P.XD), EMaxX = FMath::Max(BMaxX, BMaxX + P.XD);
		const double EMinY = FMath::Min(BMinY, BMinY + P.YD), EMaxY = FMath::Max(BMaxY, BMaxY + P.YD);
		const double EMinZ = FMath::Min(BMinZ, BMinZ + P.ZD), EMaxZ = FMath::Max(BMaxZ, BMaxZ + P.ZD);
		const int32 CX0 = (int32)FMath::FloorToDouble(EMinX - 1e-7) - 1;
		const int32 CX1 = (int32)FMath::FloorToDouble(EMaxX + 1e-7) + 1;
		const int32 CY0 = (int32)FMath::FloorToDouble(EMinY - 1e-7) - 1;
		const int32 CY1 = (int32)FMath::FloorToDouble(EMaxY + 1e-7) + 1;
		const int32 CZ0 = (int32)FMath::FloorToDouble(EMinZ - 1e-7) - 1;
		const int32 CZ1 = (int32)FMath::FloorToDouble(EMaxZ + 1e-7) + 1;

		// Collider list (world-space boxes).
		TArray<FBox> Boxes;
		for (int32 BY = CY0; BY <= CY1; ++BY)
			for (int32 BZ = CZ0; BZ <= CZ1; ++BZ)
				for (int32 BX = CX0; BX <= CX1; ++BX)
				{
					const uint32 State = WM->GetStateId(BX, BY, BZ);
					if (State == 0 || State == 19478 || State == 19479) continue; // air family
					if (State >= 89 && State <= 120) continue; // water 89-104, lava 105-120: empty
					FBox B;
					B.Min = FVector(BX, BY, BZ);
					B.Max = FVector(BX + 1, BY + (double)GMCWeaCollisionTop16[State] / 16.0, BZ + 1);
					Boxes.Add(B);
				}

		// Direction.axisStepOrder(movement): axes by descending |component|.
		int32 Order[3] = { 0, 1, 2 };
		const double AbsV[3] = { FMath::Abs(P.XD), FMath::Abs(P.YD), FMath::Abs(P.ZD) };
		if (AbsV[Order[1]] > AbsV[Order[0]]) Swap(Order[0], Order[1]);
		if (AbsV[Order[2]] > AbsV[Order[1]]) { Swap(Order[1], Order[2]); if (AbsV[Order[1]] > AbsV[Order[0]]) Swap(Order[0], Order[1]); }

		double Res[3] = { 0.0, 0.0, 0.0 };
		const double Mov[3] = { P.XD, P.YD, P.ZD };
		for (int32 Step = 0; Step < 3; ++Step)
		{
			const int32 Axis = Order[Step];
			const double AxisMovement = Mov[Axis];
			if (AxisMovement == 0.0) continue;
			double D = AxisMovement;
			// Moving box = bbox.move(resolvedMovement so far).
			const double MMin[3] = { BMinX + Res[0], BMinY + Res[1], BMinZ + Res[2] };
			const double MMax[3] = { BMaxX + Res[0], BMaxY + Res[1], BMaxZ + Res[2] };
			for (const FBox& C : Boxes)
			{
				// Overlap on the other two axes (vanilla isFullWide b/c range check; equivalent
				// for unit cubes).
				bool bOverlap = true;
				for (int32 A = 0; A < 3; ++A)
				{
					if (A == Axis) continue;
					const double C0 = A == 0 ? C.Min.X : A == 1 ? C.Min.Y : C.Min.Z;
					const double C1 = A == 0 ? C.Max.X : A == 1 ? C.Max.Y : C.Max.Z;
					if (MMax[A] <= C0 || MMin[A] >= C1) { bOverlap = false; break; }
				}
				if (!bOverlap) continue;
				const double CA0 = Axis == 0 ? C.Min.X : Axis == 1 ? C.Min.Y : C.Min.Z;
				const double CA1 = Axis == 0 ? C.Max.X : Axis == 1 ? C.Max.Y : C.Max.Z;
				const double MMinA = MMin[Axis];
				const double MMaxA = MMax[Axis];
				if (D > 0.0)
				{
					if (MMaxA < CA0)
					{
						const double ND = CA0 - MMaxA;
						if (ND >= -1e-7) D = FMath::Min(D, ND);
					}
				}
				else if (D < 0.0)
				{
					if (MMinA >= CA1)
					{
						const double ND = CA1 - MMinA;
						if (ND <= 1e-7) D = FMath::Max(D, ND);
					}
				}
			}
			Res[Axis] = D;
		}
		P.XD = Res[0];
		P.YD = Res[1];
		P.ZD = Res[2];
	}

	if (P.XD != 0.0 || P.YD != 0.0 || P.ZD != 0.0)
	{
		P.MinX += (float)P.XD; P.MaxX += (float)P.XD;
		P.MinY += (float)P.YD; P.MaxY += (float)P.YD;
		P.MinZ += (float)P.ZD; P.MaxZ += (float)P.ZD;
		// setLocationFromBoundingbox: x = (minX+maxX)/2, y = minY, z = (minZ+maxZ)/2.
		P.X = ((double)P.MinX + (double)P.MaxX) / 2.0;
		P.Y = P.MinY;
		P.Z = ((double)P.MinZ + (double)P.MaxZ) / 2.0;
	}
	if (FMath::Abs(OrigYA) >= 1e-5 && FMath::Abs(P.YD) < 1e-5)
		P.bStoppedByCollision = true;
	P.bOnGround = (OrigYA != P.YD) && OrigYA < 0.0;
	if (OrigXA != P.XD) P.XD = 0.0;
	if (OrigZA != P.ZD) P.ZD = 0.0;
}

// WaterDrop onGround removal uses the particle's own RandomSource (rf < 0.5F -> remove).
// FMCWeaParticle has no RNG field; derive a deterministic per-(pos, age) float instead —
// visually identical 50% cull, documented approximation.
static float WeaGroundRoll(const FMCWeaParticle& P)
{
	uint32 H = 2166136261u;
	auto Mix = [&H](uint32 V) { H = (H ^ V) * 16777619u; };
	Mix((uint32)FMath::RoundToInt(P.X * 4096.0));
	Mix((uint32)FMath::RoundToInt(P.Y * 4096.0));
	Mix((uint32)FMath::RoundToInt(P.Z * 4096.0));
	Mix((uint32)P.Age);
	return (float)(H & 0xFFFFFF) * 5.9604645E-8F;
}

// One 20 Hz particle tick. WaterDropParticle.tick is fully overridden (no age++, lifetime
// post-decrement, onGround 50% cull, fluid/collision offset removal); SmokeParticle uses
// Particle.tick (age++ vs lifetime) + setSpriteFromAge.
static void WeaTickParticles(TArray<FMCWeaParticle>& Particles, UMCWorldManager* WM)
{
	for (FMCWeaParticle& P : Particles)
	{
		P.XO = P.X; P.YO = P.Y; P.ZO = P.Z;
		if (P.Kind == FMCWeaParticle::EKind::WaterDrop)
		{
			// if (this.lifetime-- <= 0) remove();  (post-decrement)
			if (P.Lifetime-- <= 0)
			{
				P.bRemoved = true;
				continue;
			}
			P.YD = P.YD - (double)P.Gravity;
			WeaMoveParticle(P, WM);
			// xd *= friction (double * float -> double in Java).
			P.XD = P.XD * (double)P.Friction;
			P.YD = P.YD * (double)P.Friction;
			P.ZD = P.ZD * (double)P.Friction;
			if (P.bOnGround)
			{
				if (WeaGroundRoll(P) < 0.5F)
				{
					P.bRemoved = true;
					continue;
				}
				P.XD = P.XD * (double)0.7F;
				P.ZD = P.ZD * (double)0.7F;
			}
			// offset = max(block collision top at containing pos, fluid height);
			// if (offset > 0 && y < pos.getY() + offset) remove().
			const int32 BX = FMath::FloorToInt64(P.X);
			const int32 BY = FMath::FloorToInt64(P.Y);
			const int32 BZ = FMath::FloorToInt64(P.Z);
			const uint32 State = WM->GetStateId(BX, BY, BZ);
			double Offset = -1e30;
			if (State == 0 || State == 19478 || State == 19479)
				Offset = -1.0; // air family: GMCWeaCollisionTop16[air]=16 is wrong here; vanilla blockTop = -1.0F special case.
			else if (State >= 89 && State <= 104)
			{
				const int32 L = (int32)State - 89;
				const int32 Amount = (L == 0 || L >= 8) ? 8 : 8 - L;
				const uint32 Above = WM->GetStateId(BX, BY + 1, BZ);
				Offset = (Above >= 89 && Above <= 104) ? 1.0 : (double)Amount / 9.0;
			}
			else if (State >= 105 && State <= 120)
			{
				const int32 L = (int32)State - 105;
				const int32 Amount = (L == 0 || L >= 8) ? 8 : 8 - L;
				const uint32 Above = WM->GetStateId(BX, BY + 1, BZ);
				Offset = (Above >= 105 && Above <= 120) ? 1.0 : (double)Amount / 9.0;
			}
			else
				Offset = (double)GMCWeaCollisionTop16[State] / 16.0;
			if (Offset > 0.0 && P.Y < (double)BY + Offset)
				P.bRemoved = true;
		}
		else
		{
			// Particle.tick: if (age++ >= lifetime) remove.
			if (P.Age++ >= P.Lifetime)
			{
				P.bRemoved = true;
				continue;
			}
			P.YD = P.YD - 0.04 * (double)P.Gravity; // gravity -0.1 => rises.
			WeaMoveParticle(P, WM);
			if (P.bSpeedUpWhenYMotionIsBlocked && P.Y == P.YO)
			{
				P.XD = P.XD * (double)1.1F;
				P.ZD = P.ZD * (double)1.1F;
			}
			P.XD = P.XD * (double)P.Friction;
			P.YD = P.YD * (double)P.Friction;
			P.ZD = P.ZD * (double)P.Friction;
			if (P.bOnGround)
			{
				P.XD = P.XD * (double)0.7F;
				P.ZD = P.ZD * (double)0.7F;
			}
		}
	}
	Particles.RemoveAllSwap([](const FMCWeaParticle& P) { return P.bRemoved; });
}

static TWeakObjectPtr<const AMCWeatherActor> GWeatherLive;
void AMCWeatherActor::Tick(float DeltaSeconds)
{
	GWeatherLive = this;
	Super::Tick(DeltaSeconds);
	UWorld* W = GetWorld();
	if (!W) return;
	AMCUnrealPlayerController* PC = Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController());
	if (!PC)
	{
		for (UProceduralMeshComponent* M : { RainMesh, SnowMesh, SplashMesh, SmokeMesh, BoltMesh })
			if (M) M->ClearMeshSection(0);
		return;
	}
	Conn = PC->Connection; // another one after leaving and joining again
	if (Conn)
		BindConnection(Conn);
	if (!WorldMgr)
		WorldMgr = W->GetSubsystem<UMCWorldManager>();
	EnsureResources();
	if (!bResourcesReady || !WorldMgr) return;

	// Actor root rides the camera eye: MC (McX, McY+1.62, McZ) -> UE (x, z, y) * 100 (MCAxes.h).
	const double EyeX = PC->McX;
	const double EyeY = PC->McY + 1.62;
	const double EyeZ = PC->McZ;
	SetActorLocation(FVector(EyeX * 100.0, EyeZ * 100.0, EyeY * 100.0));

	// 20 Hz logic accumulator (vanilla ticks weather/particles once per 50 ms server tick).
	static float WeaTickAccum = 0.0F;
	WeaTickAccum += DeltaSeconds;
	int32 Guard = 0;
	while (WeaTickAccum >= 0.05F && Guard++ < 4)
	{
		WeaTickAccum -= 0.05F;
		TickWeather(0.0F);
	}
	const float Partial = FMath::Clamp(WeaTickAccum / 0.05F, 0.0F, 1.0F);

	FMCEnvironment& Env = FMCEnvironment::Get();
	const float Intensity = Env.RainLevel(Partial);
	if (CVarWeaDebug.GetValueOnGameThread() != 0)
	{
		static int32 WeaDbgFrame = 0;
		if (++WeaDbgFrame % 60 == 1)
			UE_LOG(LogMCUnreal, Log, TEXT("WEA tick: rainLevel=%.3f intensity=%.3f cam=(%d,%d,%d) conn=%d bound=%d bolts=%d particles=%d skyFlash=%d"),
				Env.RainLevel(0.0F), Intensity,
				(int32)FMath::FloorToInt64(PC->McX), (int32)FMath::FloorToInt64(PC->McY), (int32)FMath::FloorToInt64(PC->McZ),
				Conn != nullptr, bDelegateBound, Bolts.Num(), Particles.Num(), SkyFlashTime);
	}
	RebuildColumns(Partial, Intensity);
	RebuildParticles(Partial);
	RebuildBolts();
	// ClientLevel.getSkyFlashTime (:983-985): hideLightningFlash ? 0 : skyFlashTime. Q280 GMCOptions
	// key "hideLightningFlashes" (MCOptions.cpp:160; Java option is singular hideLightningFlash).
	Env.SkyFlashTime = GMCOptions.Get(TEXT("hideLightningFlashes")) != 0.0 ? 0 : SkyFlashTime;
}

// ClientLevel.tickWeatherEffects (:362-413) + LightningBolt.tick + ParticleEngine.tick, once
// per 50 ms. PartialTicks is unused by the sim (vanilla particles tick on integer ticks only).
void AMCWeatherActor::TickWeather(float PartialTicks)
{
	FMCEnvironment& Env = FMCEnvironment::Get();
	const int64 GameTime = Env.GetGameTime();
	// ClientLevel.tick:306-311 gates tickWeatherEffects; the bolts are entities, frozen the same way
	// through tickEntities :467-473 (TickRateManager.isEntityFrozen :63-65); particleEngine.tick is
	// gated at Minecraft.java:1986-1988. skyFlashTime (:313-315) stays outside the gate.
	const bool bRuns = GMC264TickRateManager.RunsNormally();
	// tickWeatherEffects (:366): random = createThreadLocalInstance(getGameTime() * 312987231L), created
	// inside the gated method. SetSeed truncates to 32 bits, so set the 48-bit state directly: the low
	// 48 bits of the product are what vanilla keeps.
	if (bRuns)
	{
		TickRandom.Seed = ((uint64)(GameTime * 312987231LL) ^ 25214903917ULL) & 281474976710655ULL;
		TickRandom.bHasGaussian = false;
	}

	// ClientLevel.tick: if (skyFlashTime > 0) setSkyFlashTime(skyFlashTime - 1).
	if (SkyFlashTime > 0)
		--SkyFlashTime;

	// LightningBolt.tick per bolt.
	if (bRuns) for (FMCWeaBolt& B : Bolts)
	{
		if (B.bDead) continue;
		if (B.Life == 2)
		{
			// Client-side spawn tick: thunder (volume 10000, pitch 0.8 + rf*0.2) then impact
			// (volume 2, pitch 0.5 + rf*0.2), RAW entity coords, WEATHER source.
			MCSoundManager::OnServerSound(TEXT("minecraft:entity.lightning_bolt.thunder"), 3,
				B.X, B.Y, B.Z, 10000.0F, 0.8F + B.Rnd.NextFloat() * 0.2F, B.Rnd.NextLong());
			MCSoundManager::OnServerSound(TEXT("minecraft:entity.lightning_bolt.impact"), 3,
				B.X, B.Y, B.Z, 2.0F, 0.5F + B.Rnd.NextFloat() * 0.2F, B.Rnd.NextLong());
		}
		--B.Life;
		if (B.Life < 0)
		{
			if (B.Flashes == 0)
				B.bDead = true;
			else if (B.Life < -B.Rnd.NextIntBound(10)) // nextInt(10) consumed EVERY life<0 tick with flashes>0
			{
				--B.Flashes;
				B.Life = 1;
				B.Seed = B.Rnd.NextLong();
			}
		}
		if (B.Life >= 0)
			SkyFlashTime = 2; // setSkyFlashTime(2) client-side while life >= 0
	}
	if (bRuns) Bolts.RemoveAllSwap([](const FMCWeaBolt& B) { return B.bDead; });

	// ParticleEngine.tick, Minecraft.java:1986-1988: gated by isLevelRunningNormally, frozen splashes
	// simply pause where they are.
	if (bRuns) WeaTickParticles(Particles, WorldMgr);

	// tickWeatherEffects (ClientLevel.java:309) is inside the :306 gate: no rain spawns and no rain
	// sound while frozen, so RainLevel reads as 0 and the section below returns like Java's skip.
	const float RainLevel = bRuns ? Env.RainLevel(1.0F) : 0.0F;
	if (RainLevel <= 0.0F)
		return;

	AMCUnrealPlayerController* PC = Cast<AMCUnrealPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!PC) return;
	const double EyeX = PC->McX;
	const double EyeY = PC->McY + 1.62;
	const double EyeZ = PC->McZ;
	const int32 CamBlockX = FMath::FloorToInt64(EyeX);
	const int32 CamBlockY = FMath::FloorToInt64(EyeY);
	const int32 CamBlockZ = FMath::FloorToInt64(EyeZ);
	const int32 MinY = Env.MinY();
	const int32 SeaLevel = (Conn && Conn->JoinGameSeaLevel != 0) ? Conn->JoinGameSeaLevel : 63;
	// Q280 weatherRadius (Options.java:212-219 IntRange(3,10) default 10; GMCOptions "weatherRadius").
	// ClientLevel.tickWeatherEffects: weatherDiameter = 2*r+1 (:369), weatherArea = d*d (:370),
	// rainParticles = (int)(0.225F * weatherArea * rainLevel * rainLevel) (:371). Default r 10 ->
	// d 21, area 441 = the previous literals.
	const int32 WeaRadius = (int32)GMCOptions.Get(TEXT("weatherRadius"));
	const int32 WeaDiameter = 2 * WeaRadius + 1;
	const int32 WeaArea = WeaDiameter * WeaDiameter;
	const int32 PartOpt = (int32)GMCOptions.Get(TEXT("particles")); // 0 ALL, 1 DECREASED, 2 MINIMAL (MCOptions.cpp:107-109)
	const int32 RainParticles = (int32)(0.225F * (float)WeaArea * RainLevel * RainLevel) / (PartOpt == 1 ? 2 : 1); // ClientLevel.java:371, DECREASED halves the count

	bool bAnyParticle = false;
	int32 SoundHX = 0, SoundHY = 0, SoundHZ = 0;

	for (int32 II = 0; II < RainParticles; ++II)
	{
		const int32 RX = TickRandom.NextIntBound(WeaDiameter) - WeaRadius; // ClientLevel.java:374
		const int32 RZ = TickRandom.NextIntBound(WeaDiameter) - WeaRadius; // ClientLevel.java:375
		const int32 HX = CamBlockX + RX;
		const int32 HZ = CamBlockZ + RZ;
		const int32 HY = WorldMgr->GetMotionHeight(HX, HZ); // MOTION_BLOCKING heightmap
		if (HY <= MinY || HY > CamBlockY + 10 || HY < CamBlockY - 10)
			continue;
		EMCWeaPrecip Precip = EMCWeaPrecip::None;
		const int32 Bid = WorldMgr->GetBiomeId(HX, HY, HZ);
		if (Bid >= 0)
		{
			if (const FString* Name = BiomeNames.Find(Bid))
				Precip = GetPrecipitation(HX, HY, HZ, Env.Biome(*Name));
		}
		if (Precip != EMCWeaPrecip::Rain)
			continue;
		bAnyParticle = true;
		SoundHX = HX; SoundHY = HY; SoundHZ = HZ;
		if (PartOpt == 2) break; // MINIMAL: rainParticlePosition still feeds the sound gate below, but no particles spawn (ClientLevel.java:382-384)
		//
		const int32 PY = HY - 1;
		const double BlockX = TickRandom.NextDouble();
		const double BlockZ = TickRandom.NextDouble();
		const uint32 State = WorldMgr->GetStateId(HX, PY, HZ);
		double BlockTop = -1.0; // GMCWeaCollisionTop16[air] = 16 is wrong for particles; vanilla air -> -1.0F.
		double FluidTop = 0.0;
		if (State >= 89 && State <= 104)
		{
			const int32 L = (int32)State - 89; // water block level property
			const int32 Amount = (L == 0 || L >= 8) ? 8 : 8 - L; // LiquidBlock.getOwnHeight * 9
			const uint32 Above = WorldMgr->GetStateId(HX, PY + 1, HZ);
			FluidTop = (Above >= 89 && Above <= 104) ? 1.0 : (double)Amount / 9.0;
		}
		else if (State >= 105 && State <= 120)
		{
			const int32 L = (int32)State - 105;
			const int32 Amount = (L == 0 || L >= 8) ? 8 : 8 - L;
			const uint32 Above = WorldMgr->GetStateId(HX, PY + 1, HZ);
			FluidTop = (Above >= 105 && Above <= 120) ? 1.0 : (double)Amount / 9.0;
		}
		else if (State != 0 && State != 19478 && State != 19479)
		{
			BlockTop = (double)GMCWeaCollisionTop16[State] / 16.0;
		}
		const double ParticleY = FMath::Max(BlockTop, FluidTop);
		const bool bSmoke = MCWeaIsLava(State) || MCWeaIsMagma(State) || MCWeaIsLitCampfire(State);
		const double SpawnX = HX + BlockX;
		const double SpawnY = (double)PY + ParticleY;
		const double SpawnZ = HZ + BlockZ;
		// doAddParticle camera check: !(distanceSquared > 1024.0) from the EYE.
		const double DX = SpawnX - EyeX, DY = SpawnY - EyeY, DZ = SpawnZ - EyeZ;
		if (DX * DX + DY * DY + DZ * DZ <= 1024.0)
			WeaSpawnParticle(Particles, SpriteRandom, bSmoke, SpawnX, SpawnY, SpawnZ);
	}

	// Sound gate: if (rainParticlePosition != null && random.nextInt(3) < this.rainSoundTime++).
	if (bAnyParticle)
	{
		const int32 Draw = TickRandom.NextIntBound(3);
		const int32 Old = RainSoundTime;
		RainSoundTime = Old + 1;
		if (Draw < Old)
		{
			RainSoundTime = 0;
			const int64 Seed = TickRandom.NextLong();
			// playLocalSound(BlockPos) -> pos + 0.5 each axis; rainParticlePosition = (HX, HY-1, HZ).
			const double SX = SoundHX + 0.5;
			const double SY = (double)(SoundHY - 1) + 0.5;
			const double SZ = SoundHZ + 0.5;
			if (SoundHY - 1 > CamBlockY + 1 && WorldMgr->GetMotionHeight(CamBlockX, CamBlockZ) > CamBlockY)
				MCSoundManager::OnServerSound(TEXT("minecraft:weather.rain.above"), 3, SX, SY, SZ, 0.1F, 0.5F, Seed);
			else
				MCSoundManager::OnServerSound(TEXT("minecraft:weather.rain"), 3, SX, SY, SZ, 0.2F, 1.0F, Seed);
		}
	}
}

// ---------------------------------------------------------------------------
// Rain/snow columns — WeatherEffectRenderer.extractRenderState + createRainColumnInstance /
// createSnowColumnInstance + prepareInstances ports.
// ---------------------------------------------------------------------------
void AMCWeatherActor::RebuildColumns(float PartialTicks, float Intensity)
{
	AMCUnrealPlayerController* PC = GetWorld() ? Cast<AMCUnrealPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
	if (!PC || !WorldMgr || Intensity <= 0.0F)
	{
		RainMesh->ClearMeshSection(0);
		SnowMesh->ClearMeshSection(0);
		return;
	}
	FMCEnvironment& Env = FMCEnvironment::Get();
	const float CamX = (float)PC->McX;
	const float CamY = (float)(PC->McY + 1.62);
	const float CamZ = (float)PC->McZ;
	const int32 CamBlockX = FMath::FloorToInt64(PC->McX);
	const int32 CamBlockY = FMath::FloorToInt64(PC->McY + 1.62);
	const int32 CamBlockZ = FMath::FloorToInt64(PC->McZ);
	const int64 GameTime = Env.GetGameTime();

	TArray<FMCWeaColumn> RainCols;
	TArray<FMCWeaColumn> SnowCols;
	int32 WeaSkipNoHeight = 0, WeaSkipNoBiome = 0, WeaSkipPrecipNone = 0;

	// extractRenderState (WeatherEffectRenderer.java:69-101): loop z outer (camBlockZ +- radius),
	// x inner (:79-80); radius = weatherRadius option (:72; Options.java:212-219 IntRange(3,10)
	// default 10). y0/y1 = max(camBlockY -/+ radius, terrainHeight) (:82-83). Q280 GMCOptions key.
	const int32 ColRadius = (int32)GMCOptions.Get(TEXT("weatherRadius"));
	for (int32 Z = CamBlockZ - ColRadius; Z <= CamBlockZ + ColRadius; ++Z)
	{
		for (int32 X = CamBlockX - ColRadius; X <= CamBlockX + ColRadius; ++X)
		{
			const int32 TerrainHeight = WorldMgr->GetMotionHeight(X, Z);
			if (TerrainHeight < 0) { ++WeaSkipNoHeight; continue; } // chunk absent / no heightmap
			const int32 Y0 = FMath::Max(CamBlockY - ColRadius, TerrainHeight);
			const int32 Y1 = FMath::Max(CamBlockY + ColRadius, TerrainHeight);
			if (Y1 - Y0 == 0) continue;
			// Precipitation sampled at (x, cameraBlockY, z) — NOT terrainHeight.
			EMCWeaPrecip Precip = EMCWeaPrecip::None;
			const int32 Bid = WorldMgr->GetBiomeId(X, CamBlockY, Z);
			if (Bid >= 0)
			{
				if (const FString* Name = BiomeNames.Find(Bid))
					Precip = GetPrecipitation(X, CamBlockY, Z, Env.Biome(*Name));
				else
					++WeaSkipNoBiome;
			}
			else
				++WeaSkipNoBiome;
			if (Precip == EMCWeaPrecip::None) { ++WeaSkipPrecipNone; continue; }
			//
			// precedence: ((x^2*3121) + (x*45238971)) ^ ((z^2*418711) + (z*13761)), int32 wrap).
			const uint32 SA = (uint32)X * (uint32)X * 3121u + (uint32)X * 45238971u;
			const uint32 SB = (uint32)Z * (uint32)Z * 418711u + (uint32)Z * 13761u;
			const int32 Seed = (int32)(SA ^ SB);
			ColumnRandom.SetSeed(Seed);
			const int32 LightSampleY = FMath::Max(CamBlockY, TerrainHeight);
			const uint32 LightCoords = MCWeaPackLightCoords(
				WorldMgr->GetStateId(X, LightSampleY, Z),
				WorldMgr->GetBlockLight(X, LightSampleY, Z),
				WorldMgr->GetSkyLight(X, LightSampleY, Z));

			if (Precip == EMCWeaPrecip::Rain)
			{
				// createRainColumnInstance.
				const int32 WrappedTicks = (int32)(GameTime & 131071LL);
				const int32 TickOffset = (int32)((SA + SB) & 0xFFu); // same sum as the seed, & 0xFF
				const float BlockPosRainSpeed = 3.0F + ColumnRandom.NextFloat();
				const float Sum = (float)(WrappedTicks + TickOffset) + PartialTicks;
				const float TextureOffset = -(Sum / 32.0F * BlockPosRainSpeed);
				// Java float % = fmod (sign of dividend); textureOffset <= 0 -> result in (-32, 0].
				const float Wrapped = FMath::Fmod(TextureOffset, 32.0F);
				FMCWeaColumn C;
				C.X = (float)X; C.Z = (float)Z;
				C.BottomY = Y0; C.TopY = Y1;
				C.UOffset = 0.0F;
				C.VOffset = Wrapped;
				C.LightCoords = LightCoords;
				RainCols.Add(C);
			}
			else
			{
				// createSnowColumnInstance. Explicit temporaries pin the RNG consumption order
				// (nextDouble, then nextGaussian) — C++ does not sequence `a + b` operands.
				const int32 WrappedTicks = (int32)(GameTime & 131071LL);
				const float Time = (float)WrappedTicks + PartialTicks;
				const double SD1 = ColumnRandom.NextDouble();
				const float G1 = (float)ColumnRandom.NextGaussian();
				const float U = (float)(SD1 + Time * 0.01F * G1);
				const double SD2 = ColumnRandom.NextDouble();
				const float G2 = (float)ColumnRandom.NextGaussian();
				const float V = (float)(SD2 + Time * G2 * 0.001F);
				// RAW ticks (not wrapped) for the v offset.
				const float VOffset = -((float)(GameTime & 511LL) + PartialTicks) / 512.0F;
				// Brightened light: pack((block*3 + 15) / 4, (sky*3 + 15) / 4), integer division.
				const int32 LB = (int32)((LightCoords >> 4) & 15);
				const int32 LS = (int32)((LightCoords >> 20) & 15);
				const uint32 Brightened = (uint32)(((LB * 3 + 15) / 4) << 4) | (uint32)(((LS * 3 + 15) / 4) << 20);
				FMCWeaColumn C;
				C.X = (float)X; C.Z = (float)Z;
				C.BottomY = Y0; C.TopY = Y1;
				C.UOffset = U;
				C.VOffset = VOffset + V;
				C.LightCoords = Brightened;
				SnowCols.Add(C);
			}
		}
	}

	// prepareInstances: alpha = (maxAlpha + (0.5 - maxAlpha) * min(dSq / radiusSq, 1)) * intensity;
	// rain maxAlpha 1.0, snow 0.8; distance from column center to the camera (floats).
	const double RadiusSq = (double)ColRadius * (double)ColRadius; // radiusSq = radius * radius (WeatherEffectRenderer.java:199, radius = options.weatherRadius :72); ColRadius read fresh each rebuild (:918), so an option change applies on the next frame.
	TArray<FVector> PosR; TArray<FVector2D> UV0R, UV1R; TArray<FLinearColor> ColR; TArray<int32> TrisR;
	for (const FMCWeaColumn& C : RainCols)
	{
		const float RelX = (float)(C.X + 0.5 - CamX);
		const float RelZ = (float)(C.Z + 0.5 - CamZ);
		const double DSq = (double)RelX * RelX + (double)RelZ * RelZ;
		const double T = FMath::Min(DSq / RadiusSq, 1.0);
		const float Alpha = (float)((1.0 + (0.5 - 1.0) * T) * (double)Intensity);
		EmitRainColumn(C, CamX, CamY, CamZ, Alpha, PosR, UV0R, UV1R, ColR, TrisR);
	}
	FinishMesh(RainMesh, PosR, UV0R, UV1R, ColR, TrisR, MCLook_On() && RainMatLook ? RainMatLook : RainMat);

	TArray<FVector> PosS; TArray<FVector2D> UV0S, UV1S; TArray<FLinearColor> ColS; TArray<int32> TrisS;
	for (const FMCWeaColumn& C : SnowCols)
	{
		const float RelX = (float)(C.X + 0.5 - CamX);
		const float RelZ = (float)(C.Z + 0.5 - CamZ);
		const double DSq = (double)RelX * RelX + (double)RelZ * RelZ;
		const double T = FMath::Min(DSq / RadiusSq, 1.0);
		const float Alpha = (float)((0.8 + (0.5 - 0.8) * T) * (double)Intensity);
		EmitSnowColumn(C, CamX, CamY, CamZ, Alpha, PosS, UV0S, UV1S, ColS, TrisS);
	}
	FinishMesh(SnowMesh, PosS, UV0S, UV1S, ColS, TrisS, SnowMat);

	if (CVarWeaDebug.GetValueOnGameThread() != 0)
	{
		static int32 WeaColDbgFrame = 0;
		if (++WeaColDbgFrame % 60 == 1)
		{
			const int32 CamTerrain = WorldMgr->GetMotionHeight(CamBlockX, CamBlockZ);
			const int32 CamBid = WorldMgr->GetBiomeId(CamBlockX, CamBlockY, CamBlockZ);
			const FString* CamName = BiomeNames.Find(CamBid);
			UE_LOG(LogMCUnreal, Log, TEXT("WEA cols: rain=%d snow=%d intensity=%.3f cam=(%d,%d,%d) terrainH=%d biome=%d('%s') skip noHeight=%d noBiome=%d precipNone=%d"),
				RainCols.Num(), SnowCols.Num(), Intensity, CamBlockX, CamBlockY, CamBlockZ,
				CamTerrain, CamBid, CamName ? **CamName : TEXT("?"),
				WeaSkipNoHeight, WeaSkipNoBiome, WeaSkipPrecipNone);
		}
	}
}

// emitRainColumn: 4 corners per sub-quad, v split at integer texture rows (Atlas.Load is an
// integer texel fetch with no wrap). Vertex order: top z0, top z1, bottom z1, bottom z0; v0
// (top vertices) = bottomY*0.25 + vOffset per vanilla.
void AMCWeatherActor::EmitRainColumn(const FMCWeaColumn& Col, float CamX, float CamY, float CamZ,
	float Alpha, TArray<FVector>& Pos, TArray<FVector2D>& UV0, TArray<FVector2D>& UV1,
	TArray<FLinearColor>& ColOut, TArray<int32>& Tris)
{
	const int32 Index = ((int32)Col.Z - FMath::FloorToInt(CamZ) + 16) * 32
		+ ((int32)Col.X - FMath::FloorToInt(CamX) + 16);
	if (Index < 0 || Index >= 1024) return;
	const float HalfX = GWeaColumnSizeX[Index] * 0.5F;
	const float HalfZ = GWeaColumnSizeZ[Index] * 0.5F;
	const float RelX = (float)(Col.X + 0.5 - CamX);
	const float RelZ = (float)(Col.Z + 0.5 - CamZ);
	const float X0 = RelX - HalfX;
	const float X1 = RelX + HalfX;
	const float Y1 = (float)(Col.TopY - CamY);    // top, camera-relative
	const float Y0 = (float)(Col.BottomY - CamY); // bottom, camera-relative
	const float Z0 = RelZ - HalfZ;
	const float Z1 = RelZ + HalfZ;
	const float U0 = Col.UOffset;
	const float U1 = Col.UOffset + 1.0F;
	const float V0 = (float)Col.BottomY * 0.25F + Col.VOffset; // v on the TOP vertices
	const float V1 = (float)Col.TopY * 0.25F + Col.VOffset;
	const uint32 LC = Col.LightCoords;
	const FVector2D LightUV((float)(((LC >> 4) & 15) * 16), (float)(((LC >> 20) & 15) * 16));
	const FLinearColor VCol(1.0F, 1.0F, 1.0F, FMath::Clamp(Alpha, 0.0F, 1.0F));

	const int32 KStart = FMath::FloorToInt(V0);
	const int32 KEnd = FMath::FloorToInt(V1 - 1e-6F);
	for (int32 K = KStart; K <= KEnd; ++K)
	{
		const float VTop = FMath::Max(V0, (float)K);
		const float VBot = FMath::Min(V1, (float)K + 1.0F);
		const float TvTop = VTop - (float)K;
		const float TvBot = VBot - (float)K;
		// World y from v: v(y) = V0 + (Y1 - y) * 0.25  =>  y = Y1 - (v - V0) * 4.
		const float YTop = Y1 - (VTop - V0) * 4.0F;
		const float YBot = Y1 - (VBot - V0) * 4.0F;
		const int32 B = Pos.Num();
		Pos.Add(FVector(X0 * 100.0F, Z0 * 100.0F, YTop * 100.0F));
		Pos.Add(FVector(X1 * 100.0F, Z1 * 100.0F, YTop * 100.0F));
		Pos.Add(FVector(X1 * 100.0F, Z1 * 100.0F, YBot * 100.0F));
		Pos.Add(FVector(X0 * 100.0F, Z0 * 100.0F, YBot * 100.0F));
		UV0.Add(FVector2D(U0, TvTop));
		UV0.Add(FVector2D(U1, TvTop));
		UV0.Add(FVector2D(U1, TvBot));
		UV0.Add(FVector2D(U0, TvBot));
		for (int32 V = 0; V < 4; ++V)
		{
			UV1.Add(LightUV);
			ColOut.Add(VCol);
		}
		Tris.Add(B); Tris.Add(B + 1); Tris.Add(B + 2);
		Tris.Add(B + 2); Tris.Add(B + 3); Tris.Add(B);
	}
}

// emitSnowColumn: u split at the fractional offset (f = uOffset - floor(uOffset)); quad A spans
// x in [x0, xSplit] with u in [f, 1], quad B x in [xSplit, x1] with u in [0, f]; each v-split at
// integer rows like rain (<= 12 quads/column).
void AMCWeatherActor::EmitSnowColumn(const FMCWeaColumn& Col, float CamX, float CamY, float CamZ,
	float Alpha, TArray<FVector>& Pos, TArray<FVector2D>& UV0, TArray<FVector2D>& UV1,
	TArray<FLinearColor>& ColOut, TArray<int32>& Tris)
{
	const int32 Index = ((int32)Col.Z - FMath::FloorToInt(CamZ) + 16) * 32
		+ ((int32)Col.X - FMath::FloorToInt(CamX) + 16);
	if (Index < 0 || Index >= 1024) return;
	const float HalfX = GWeaColumnSizeX[Index] * 0.5F;
	const float HalfZ = GWeaColumnSizeZ[Index] * 0.5F;
	const float RelX = (float)(Col.X + 0.5 - CamX);
	const float RelZ = (float)(Col.Z + 0.5 - CamZ);
	const float X0 = RelX - HalfX;
	const float X1 = RelX + HalfX;
	const float Y1 = (float)(Col.TopY - CamY);
	const float Y0 = (float)(Col.BottomY - CamY);
	const float Z0 = RelZ - HalfZ;
	const float Z1 = RelZ + HalfZ;
	const float U0 = Col.UOffset;
	const float U1 = Col.UOffset + 1.0F;
	const float V0 = (float)Col.BottomY * 0.25F + Col.VOffset;
	const float V1 = (float)Col.TopY * 0.25F + Col.VOffset;
	const uint32 LC = Col.LightCoords;
	const FVector2D LightUV((float)(((LC >> 4) & 15) * 16), (float)(((LC >> 20) & 15) * 16));
	const FLinearColor VCol(1.0F, 1.0F, 1.0F, FMath::Clamp(Alpha, 0.0F, 1.0F));
	(void)Y0; // only Y1 + v mapping used.

	const float F = U0 - FMath::FloorToFloat(U0); // in [0, 1)
	const float XSplit = X0 + (1.0F - F) * (X1 - X0);
	const float KStart = FMath::FloorToFloat(V0);
	const float KEndF = FMath::FloorToFloat(V1 - 1e-6F);
	for (int32 Part = 0; Part < 2; ++Part)
	{
		const float XA = (Part == 0) ? X0 : XSplit;
		const float XB = (Part == 0) ? XSplit : X1;
		const float ULeft = (Part == 0) ? F : 0.0F;
		const float URight = (Part == 0) ? 1.0F : F;
		for (int32 K = (int32)KStart; K <= (int32)KEndF; ++K)
		{
			const float VTop = FMath::Max(V0, (float)K);
			const float VBot = FMath::Min(V1, (float)K + 1.0F);
			const float TvTop = VTop - (float)K;
			const float TvBot = VBot - (float)K;
			const float YTop = Y1 - (VTop - V0) * 4.0F;
			const float YBot = Y1 - (VBot - V0) * 4.0F;
			const int32 B = Pos.Num();
			Pos.Add(FVector(XA * 100.0F, Z0 * 100.0F, YTop * 100.0F));
			Pos.Add(FVector(XB * 100.0F, Z1 * 100.0F, YTop * 100.0F));
			Pos.Add(FVector(XB * 100.0F, Z1 * 100.0F, YBot * 100.0F));
			Pos.Add(FVector(XA * 100.0F, Z0 * 100.0F, YBot * 100.0F));
			UV0.Add(FVector2D(ULeft, TvTop));
			UV0.Add(FVector2D(URight, TvTop));
			UV0.Add(FVector2D(URight, TvBot));
			UV0.Add(FVector2D(ULeft, TvBot));
			for (int32 V = 0; V < 4; ++V)
			{
				UV1.Add(LightUV);
				ColOut.Add(VCol);
			}
			Tris.Add(B); Tris.Add(B + 1); Tris.Add(B + 2);
			Tris.Add(B + 2); Tris.Add(B + 3); Tris.Add(B);
		}
	}
}

void AMCWeatherActor::FinishMesh(UProceduralMeshComponent* PMC, const TArray<FVector>& Pos,
	const TArray<FVector2D>& UV0, const TArray<FVector2D>& UV1,
	const TArray<FLinearColor>& Col, const TArray<int32>& Tris, UMaterialInterface* Mat)
{
	if (!PMC) return;
	if (Pos.Num() == 0)
	{
		PMC->ClearMeshSection(0);
		return;
	}
	const int32 N = Pos.Num();
	if (MCGpuModels::On() && Mat)
	{
		FMCModelMesh O; O.P = Pos; O.T = Tris; O.UV = UV0; O.L = UV1; O.C.Reserve(N); for (const FLinearColor& C : Col) O.C.Add(FColor((uint8)FMath::Clamp((int32)FMath::RoundFromZero(C.R * 255.0F), 0, 255), (uint8)FMath::Clamp((int32)FMath::RoundFromZero(C.G * 255.0F), 0, 255), (uint8)FMath::Clamp((int32)FMath::RoundFromZero(C.B * 255.0F), 0, 255), (uint8)FMath::Clamp((int32)FMath::RoundFromZero(C.A * 255.0F), 0, 255)));
		MCGpuModels::Mesh(O, Mat, PMC->GetComponentLocation(), 1); return;
	}
	TArray<FVector> Normals;
	Normals.SetNumUninitialized(N);
	for (int32 I = 0; I < N; ++I) Normals[I] = FVector::UpVector;
	TArray<FProcMeshTangent> Tangents;
	Tangents.SetNumUninitialized(N);
	// CONT3 unblock: FProcMeshTangent has no single-FVector ctor (float X,Y,Z or FVector+bool).
	for (int32 I = 0; I < N; ++I) Tangents[I] = FProcMeshTangent(1.0f, 0.0f, 0.0f);
	TArray<FColor> Colors;
	Colors.SetNumUninitialized(N);
	for (int32 I = 0; I < N; ++I)
	{
		const FLinearColor& C = Col[I];
		Colors[I] = FColor(
			FMath::Clamp((int32)FMath::RoundFromZero(C.R * 255.0F), 0, 255),
			FMath::Clamp((int32)FMath::RoundFromZero(C.G * 255.0F), 0, 255),
			FMath::Clamp((int32)FMath::RoundFromZero(C.B * 255.0F), 0, 255),
			FMath::Clamp((int32)FMath::RoundFromZero(C.A * 255.0F), 0, 255));
	}
	TArray<FVector2D> Empty;
	// Exact MCChunkActor.cpp:379 form.
	PMC->CreateMeshSection(0, Pos, Tris, Normals, UV0, UV1, Empty, Empty, Colors, Tangents, false);
	if (Mat) PMC->SetMaterial(0, Mat);
}

// ---------------------------------------------------------------------------
// Splash/smoke billboards — SingleQuadParticle extract port: camera-facing quads at
// lerp(xo, x, partial) - cameraPos, size quadSize (smoke: * clamp((age+partial)/lifetime*32, 0,
// 1)), sprite UVs, ARGB color, light coords at the containing block (fallback pack(0, 15)).
// ---------------------------------------------------------------------------
void AMCWeatherActor::RebuildParticles(float Partial)
{
	AMCUnrealPlayerController* PC = GetWorld() ? Cast<AMCUnrealPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
	if (!PC || Particles.Num() == 0)
	{
		SplashMesh->ClearMeshSection(0);
		SmokeMesh->ClearMeshSection(0);
		return;
	}
	const double EyeX = PC->McX;
	const double EyeY = PC->McY + 1.62;
	const double EyeZ = PC->McZ;
	const float Yaw = FMath::DegreesToRadians(PC->McYaw);
	const float Pitch = FMath::DegreesToRadians(PC->McPitch);
	const float SY = FMath::Sin(Yaw), CY = FMath::Cos(Yaw);
	const float SP = FMath::Sin(Pitch), CP = FMath::Cos(Pitch);
	// MC basis (yaw 0 = +Z, 90 = -X): right = (-cos y, 0, -sin y);
	// up = right x forward = (-sin y sin p, cos p, cos y sin p).
	const FVector Right(-CY, 0.0, -SY);
	const FVector Up(-SY * SP, CP, CY * SP);

	TArray<FVector> PosSplash, PosSmoke;
	TArray<FVector2D> UV0Splash, UV1Splash, UV0Smoke, UV1Smoke;
	TArray<FLinearColor> ColSplash, ColSmoke;
	TArray<int32> TrisSplash, TrisSmoke;

	for (const FMCWeaParticle& P : Particles)
	{
		const FVector Rel(
			(float)(P.XO + (P.X - P.XO) * Partial - EyeX),
			(float)(P.YO + (P.Y - P.YO) * Partial - EyeY),
			(float)(P.ZO + (P.Z - P.ZO) * Partial - EyeZ));
		float Size = P.QuadSize;
		if (P.Kind == FMCWeaParticle::EKind::Smoke)
			Size = P.QuadSize * FMath::Clamp((float)((double)(P.Age + Partial) / (double)FMath::Max(P.Lifetime, 1)) * 32.0F, 0.0F, 1.0F);
		const float HS = Size * 0.5F;
		const FVector C0 = Rel + Right * HS - Up * HS;
		const FVector C1 = Rel + Right * HS + Up * HS;
		const FVector C2 = Rel - Right * HS + Up * HS;
		const FVector C3 = Rel - Right * HS - Up * HS;

		float ULeft, URight;
		if (P.Kind == FMCWeaParticle::EKind::WaterDrop)
		{
			// splash_0..3 strip: tile n at u in [n/4, (n+1)/4].
			ULeft = (float)P.SpriteIndex / 4.0F;
			URight = (float)(P.SpriteIndex + 1) / 4.0F;
		}
		else
		{
			// smoke.json order generic_7..generic_0: sprite index k = age*7/lifetime (int div)
			// -> tile (7 - k) of mcwea_generic.png at u in [(7-k)/8, (8-k)/8].
			const int32 K = P.Age * 7 / FMath::Max(P.Lifetime, 1);
			const int32 T = 7 - K;
			ULeft = (float)T / 8.0F;
			URight = (float)(T + 1) / 8.0F;
		}

		// getLightCoords(partialTick): containing block of the CURRENT pos; no chunk -> pack(0, 15).
		FVector2D LightUV(0.0F, 240.0F);
		const int32 LX = FMath::FloorToInt64(P.X);
		const int32 LY = FMath::FloorToInt64(P.Y);
		const int32 LZ = FMath::FloorToInt64(P.Z);
		if (WorldMgr && WorldMgr->GetBiomeId(LX, LY, LZ) >= 0)
		{
			const uint32 LC = MCWeaPackLightCoords(
				WorldMgr->GetStateId(LX, LY, LZ),
				WorldMgr->GetBlockLight(LX, LY, LZ),
				WorldMgr->GetSkyLight(LX, LY, LZ));
			LightUV = FVector2D((float)(((LC >> 4) & 15) * 16), (float)(((LC >> 20) & 15) * 16));
		}
		const FLinearColor VC(P.RCol, P.GCol, P.BCol, P.Alpha);

		// Vertex order: V0=(+r-up) uv(uRight, 0), V1=(+r+up) uv(uRight, 1),
		// V2=(-r+up) uv(uLeft, 1), V3=(-r-up) uv(uLeft, 0). MC rel -> UE (x, z, y) * 100 (rule 19).
		auto Emit = [&](TArray<FVector>& Pos, TArray<FVector2D>& UV0, TArray<FVector2D>& UV1,
			TArray<FLinearColor>& Col, TArray<int32>& Tris)
		{
			const int32 B = Pos.Num();
			const FVector CS[4] = { C0, C1, C2, C3 };
			const float UVV[4] = { 0.0F, 1.0F, 1.0F, 0.0F };
			const float UVU[4] = { URight, URight, ULeft, ULeft };
			for (int32 V = 0; V < 4; ++V)
			{
				Pos.Add(FVector(CS[V].X * 100.0F, CS[V].Z * 100.0F, CS[V].Y * 100.0F));
				UV0.Add(FVector2D(UVU[V], UVV[V]));
				UV1.Add(LightUV);
				Col.Add(VC);
			}
			Tris.Add(B); Tris.Add(B + 1); Tris.Add(B + 2);
			Tris.Add(B + 2); Tris.Add(B + 3); Tris.Add(B);
		};

		if (P.Kind == FMCWeaParticle::EKind::WaterDrop)
			Emit(PosSplash, UV0Splash, UV1Splash, ColSplash, TrisSplash);
		else
			Emit(PosSmoke, UV0Smoke, UV1Smoke, ColSmoke, TrisSmoke);
	}
	FinishMesh(SplashMesh, PosSplash, UV0Splash, UV1Splash, ColSplash, TrisSplash, MCLook_On() && SplashPaleMat ? SplashPaleMat : ParticleMat);
	FinishMesh(SmokeMesh, PosSmoke, UV0Smoke, UV1Smoke, ColSmoke, TrisSmoke, SmokeMat);
}

// ---------------------------------------------------------------------------
// Lightning bolts — LightningBoltRenderer.java port. 4 layers x (trunk 8 segments + 2 branches
// x 3 segments), 4 quads per segment = 56 quads/bolt. BOLT color (0.45, 0.45, 0.5, 0.3);
// fullbright (uv1 = 240,240 -> lightmap(15,15)); white texture, uv0 (0.5, 0.5).
// ---------------------------------------------------------------------------
void AMCWeatherActor::RebuildBolts()
{
	AMCUnrealPlayerController* PC = GetWorld() ? Cast<AMCUnrealPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
	if (!PC || Bolts.Num() == 0 || MCUltra_DrawsBolts()) // ULTRA has bolts of its own (MCUltraFx.cpp)
	{
		BoltMesh->ClearMeshSection(0);
		return;
	}
	const double EyeX = PC->McX;
	const double EyeY = PC->McY + 1.62;
	const double EyeZ = PC->McZ;
	const FLinearColor BoltColor(0.45F, 0.45F, 0.5F, 0.3F);
	const FVector2D FullBright(240.0F, 240.0F);
	const FVector2D CenterUV(0.5F, 0.5F);

	TArray<FVector> Pos; TArray<FVector2D> UV0, UV1; TArray<FLinearColor> Col; TArray<int32> Tris;

	for (const FMCWeaBolt& Bolt : Bolts)
	{
		if (Bolt.bDead) continue;
		// createThreadLocalInstance(state.seed): 48-bit LCG state = (seed ^ 25214903917) & mask.
		FMCWeaRandom R;
		R.Seed = ((uint64)Bolt.Seed ^ 25214903917ULL) & 281474976710655ULL;
		int32 XOffsets[8];
		int32 ZOffsets[8];
		int32 OffsetX = 0, OffsetZ = 0;
		for (int32 H = 7; H >= 0; --H)
		{
			XOffsets[H] = OffsetX;
			ZOffsets[H] = OffsetZ;
			OffsetX += R.NextIntBound(11) - 5;
			OffsetZ += R.NextIntBound(11) - 5;
		}
		const int32 FinalXOff = OffsetX;
		const int32 FinalZOff = OffsetZ;

		for (int32 Layer = 0; Layer < 4; ++Layer)
		{
			// Fresh random per layer (createThreadLocalInstance(state.seed) inside the layer loop).
			FMCWeaRandom RX;
			RX.Seed = ((uint64)Bolt.Seed ^ 25214903917ULL) & 281474976710655ULL;
			for (int32 Branch = 0; Branch < 3; ++Branch)
			{
				const bool bTrunk = (Branch == 0);
				const int32 BranchStart = 7 - Branch;
				const int32 BranchEnd = bTrunk ? 0 : BranchStart - 3 + 1;
				int32 SegStartX = XOffsets[BranchStart] - FinalXOff;
				int32 SegStartZ = ZOffsets[BranchStart] - FinalZOff;
				for (int32 Seg = BranchStart; Seg >= BranchEnd; --Seg)
				{
					int32 SegEndX = SegStartX;
					int32 SegEndZ = SegStartZ;
					if (bTrunk)
					{
						SegStartX += RX.NextIntBound(11) - 5;
						SegStartZ += RX.NextIntBound(11) - 5;
					}
					else
					{
						SegStartX += RX.NextIntBound(31) - 15;
						SegStartZ += RX.NextIntBound(31) - 15;
					}
					float TopRadius = 0.1F + Layer * 0.2F;
					float BottomRadius = TopRadius;
					if (bTrunk)
					{
						TopRadius *= (float)Seg * 0.1F + 1.0F;
						BottomRadius *= (float)(Seg - 1) * 0.1F + 1.0F;
					}
					// 4 quads per segment: (rightX+, rightZ+, leftX+, leftZ+) flag combos.
					static const bool QuadFlags[4][4] = {
						{ false, false, true,  false },
						{ true,  false, true,  true  },
						{ true,  true,  false, true  },
						{ false, true,  false, false }
					};
					for (int32 Q = 0; Q < 4; ++Q)
					{
						const bool RXPos = QuadFlags[Q][0];
						const bool RZPos = QuadFlags[Q][1];
						const bool LXPos = QuadFlags[Q][2];
						const bool LZPos = QuadFlags[Q][3];
						// Model units (1/16 block); MC vertex = (Ex + vX/16, Ey + vY/16, Ez + vZ/16).
						struct FV { double X, Y, Z; };
						const FV V0 = { (double)SegStartX + (RXPos ? (double)BottomRadius : -(double)BottomRadius), (double)(Seg * 16), (double)SegStartZ + (RZPos ? (double)BottomRadius : -(double)BottomRadius) };
						const FV V1 = { (double)SegEndX + (RXPos ? (double)TopRadius : -(double)TopRadius), (double)((Seg + 1) * 16), (double)SegEndZ + (RZPos ? (double)TopRadius : -(double)TopRadius) };
						const FV V2 = { (double)SegEndX + (LXPos ? (double)TopRadius : -(double)TopRadius), (double)((Seg + 1) * 16), (double)SegEndZ + (LZPos ? (double)TopRadius : -(double)TopRadius) };
						const FV V3 = { (double)SegStartX + (LXPos ? (double)BottomRadius : -(double)BottomRadius), (double)(Seg * 16), (double)SegStartZ + (LZPos ? (double)BottomRadius : -(double)BottomRadius) };
						const FV VS[4] = { V0, V1, V2, V3 };
						const int32 B = Pos.Num();
						for (int32 V = 0; V < 4; ++V)
						{
							// World MC -> actor-local UE (root at the eye).
							const double WX = Bolt.X + VS[V].X / 16.0;
							const double WY = Bolt.Y + VS[V].Y / 16.0;
							const double WZ = Bolt.Z + VS[V].Z / 16.0;
							Pos.Add(FVector((WX - EyeX) * 100.0, (WZ - EyeZ) * 100.0, (WY - EyeY) * 100.0));
							UV0.Add(CenterUV);
							UV1.Add(FullBright);
							Col.Add(BoltColor);
						}
						Tris.Add(B); Tris.Add(B + 1); Tris.Add(B + 2);
						Tris.Add(B + 2); Tris.Add(B + 3); Tris.Add(B);
					}
				}
			}
		}
	}
	FinishMesh(BoltMesh, Pos, UV0, UV1, Col, Tris, BoltMat);
}

// ---------------------------------------------------------------------------
// Biome climate — Biome.java getPrecipitationAt / getHeightAdjustedTemperature / FROZEN
// temperature modifier, exact.
// ---------------------------------------------------------------------------
bool AMCWeatherActor::RainsAt(int32 X, int32 Y, int32 Z)
{
	const AMCWeatherActor* A = GWeatherLive.Get(); FMCEnvironment& Env = FMCEnvironment::Get(); if (!A || !A->WorldMgr || Env.RainLevel() <= 0.2f || !Env.HasSkyLight() || A->WorldMgr->GetSkyLight(X, Y, Z) < 15 || A->WorldMgr->GetMotionHeight(X, Z) > Y) return false;
	const FString* Name = A->BiomeNames.Find(A->WorldMgr->GetBiomeId(X, Y, Z)); return Name && A->GetPrecipitation(X, Y, Z, Env.Biome(*Name)) == EMCWeaPrecip::Rain;
}

int32 AMCWeatherActor::RainKind(int32 X, int32 Z)
{
	const AMCWeatherActor* A = GWeatherLive.Get(); FMCEnvironment& Env = FMCEnvironment::Get(); if (!A || !A->WorldMgr || !Env.HasSkyLight()) return -1; const int32 Y = A->WorldMgr->GetMotionHeight(X, Z);
	const FString* Name = A->BiomeNames.Find(A->WorldMgr->GetBiomeId(X, Y, Z)); return Name ? (A->GetPrecipitation(X, Y, Z, Env.Biome(*Name)) == EMCWeaPrecip::Rain ? 1 : 0) : -1;
}

FColor AMCWeatherActor::Land(int32 X, int32 Z) // for ULTRA: R rain falls here, G snow, B open sea, A swamp
{
	const AMCWeatherActor* A = GWeatherLive.Get(); FMCEnvironment& Env = FMCEnvironment::Get(); if (!A || !A->WorldMgr || !Env.HasSkyLight()) return FColor(0, 0, 0, 0); const int32 Y = A->WorldMgr->GetMotionHeight(X, Z);
	const FString* Name = A->BiomeNames.Find(A->WorldMgr->GetBiomeId(X, Y, Z)); if (!Name) return FColor(0, 0, 0, 0); const EMCWeaPrecip P = A->GetPrecipitation(X, Y, Z, Env.Biome(*Name)); return FColor(P == EMCWeaPrecip::Rain ? 255 : 0, P == EMCWeaPrecip::Snow ? 255 : 0, Name->Contains(TEXT("ocean")) ? 255 : 0, Name->Contains(TEXT("swamp")) ? 255 : 0);
}

EMCWeaPrecip AMCWeatherActor::GetPrecipitation(int32 X, int32 Y, int32 Z, const FMCBiomeInfo& Info) const
{
	if (!Info.bPrecipitation)
		return EMCWeaPrecip::None;
	const float T = GetHeightAdjustedTemperature(X, Y, Z, Info);
	// warmEnoughToRain: getTemperature >= 0.15F; else snow (coldEnoughToSnow = !warmEnoughToRain).
	return T >= 0.15F ? EMCWeaPrecip::Rain : EMCWeaPrecip::Snow;
}

float AMCWeatherActor::GetHeightAdjustedTemperature(int32 X, int32 Y, int32 Z, const FMCBiomeInfo& Info) const
{
	float Adjusted = Info.Temperature;
	if (Info.bFrozenModifier)
	{
		// FROZEN.modifyTemperature: groundValueLargeVariation = FROZEN_TEMPERATURE_NOISE.get(x*0.05, z*0.05) * 7.0F;
		// groundValueEdgeVariation = BIOME_INFO_NOISE.get(x*0.2, z*0.2); icePatches = large + edge;
		//
		const double Large = (double)(FrozenNoise.Get((double)X * 0.05, (double)Z * 0.05) * 7.0F);
		const double Edge = (double)BiomeInfoNoise.Get((double)X * 0.2, (double)Z * 0.2);
		const double IcePatches = Large + Edge;
		if (IcePatches < 0.3)
		{
			const double Small = (double)BiomeInfoNoise.Get((double)X * 0.09, (double)Z * 0.09);
			if (Small < 0.8)
				Adjusted = 0.2F; // FROZEN.modifyTemperature returns 0.2F; it still feeds the height subtraction below (Biome.java:175-184)
		}
	}
	const int32 SeaLevel = (Conn && Conn->JoinGameSeaLevel != 0) ? Conn->JoinGameSeaLevel : 63;
	const int32 SnowLevel = SeaLevel + 17;
	if (Y > SnowLevel)
	{
		//
		//
		const float V = TemperatureNoise.Get((double)X / 8.0, (double)Z / 8.0) * 8.0F;
		Adjusted = Adjusted - (V + (float)(Y - SnowLevel)) * 0.05F / 40.0F;
	}
	return Adjusted;
}