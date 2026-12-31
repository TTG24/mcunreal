#include "Render/MCSkyRenderer.h"
#include "Render/MCGraph.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MCMat.h"
#include "MCUnreal.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "MaterialDomain.h"    // UE 5.9: EMaterialDomain (MD_Surface) lives here; Materials/Material.h only forward-declares it (MCChunkActor.cpp:32 precedent)
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCLook.h"
#include "Render/MCEnvTexture.h"
#include "Render/MCPlainView.h"
#include "Render/MCTextureUtil.h"
#include "Net/MCPackAtlas.h" // MCPackRes_Clouds
#include "TextureResource.h"   // FTexture2DMipMap definition (Engine/Texture2D.h only forward-declares it) for the Mips[0].BulkData upload
#include "Util/MCDice.h"   // UPackage complete type: GetTransientPackage() -> UObject* conversion for NewObject (MCChunkActor.cpp:30 precedent)
#include "World/MCEnvironment.h"
#include "Generated/MCSkySprites.generated.h"

static TAutoConsoleVariable<int32> CVarClouds(TEXT("mc.env.clouds"), 2, TEXT("0 = off, 1 = fast, 2 = fancy."));
static TAutoConsoleVariable<int32> CVarCloudRange(TEXT("mc.env.cloudrange"), 128, TEXT("cloud range in chunks, clamped 2..128."));

namespace
{
	constexpr double ShellHalf = 2.0e6; // uu; stars sit inside the shell, both far outside any render distance

	UTexture2D* SkyTexture()
	{
		static UTexture2D* T = nullptr; if (T) return T; TArray<uint8> File, Px; int32 W = 0, H = 0; if (!FFileHelper::LoadFileToArray(File, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcskyenv.png"))) || !MCDecodePngToBGRA(File, W, H, Px)) { UE_LOG(LogMCUnreal, Error, TEXT("SKY: cannot use mcskyenv.png")); return nullptr; }
		return T = MCCreateTextureFromBGRA(TEXT("MCSkyEnvTex"), Px.GetData(), W, H, true); // the top row first
	}

#if WITH_EDITOR
	UMaterial* MakeSkyMaterial(bool bStars = false)
	{
		FMCGraph G(bStars ? TEXT("MC_StarMat") : TEXT("MC_SkyMat"), BLEND_Opaque, true, FString::Printf(TEXT("return MCScreen(saturate(MCHeaven(EnvTex, SkyTex, normalize(Rel.xzy), %s)), 1).rgb;"), bStars ? TEXT("true") : TEXT("false")), CMOT_Float3); G.M->bIsSky = !bStars; // Unreal draws all sky materials in a pass of their own that writes no depth, in any order: in every other picture or so the sky lay over the stars and all of them went out. As ordinary opaque faces the stars come first, and the sky behind them fails the depth test
		G.Place(); G.Picture(TEXT("EnvTex"), MCEnvTexture()); G.Picture(TEXT("SkyTex"), SkyTexture()); return G.Done();
	}
	UMaterial* MakeCloudMaterial() // only their nearest face shows
	{
		FMCGraph G(TEXT("MC_CloudMat"), BLEND_Translucent, true, TEXT("const float4 Tint = MCCloudTint(EnvTex, length(Rel) * 0.01); return MCScreen(saturate(VC.rgb * Tint.rgb), Depth > Front + 20.0 ? 0.0 : Tint.a);")); G.M->AllowTranslucentCustomDepthWrites = true; G.Place(); G.Ink(); G.Depth(); G.Scene(TEXT("Front"), PPI_CustomDepth); G.Picture(TEXT("EnvTex"), MCEnvTexture()); return G.Done();
	}
#else
	UMaterial* MakeSkyMaterial(bool bStars = false) { return MCMat::Baked(bStars ? TEXT("MC_StarMat") : TEXT("MC_SkyMat")); }
	UMaterial* MakeCloudMaterial() { return MCMat::Baked(TEXT("MC_CloudMat")); }
#endif
	UMaterialInterface* SkyKept(UMaterial* Base) { UMaterialInterface* M = MCMat::Use(Base); if (M) M->AddToRoot(); return M; }
	UMaterialInterface* SkyMaterialOnce() { static UMaterialInterface* M = nullptr; if (!M) M = SkyKept(MakeSkyMaterial()); return M; } // once for the whole program: every world compiled them anew
	UMaterialInterface* StarMaterialOnce() { static UMaterialInterface* M = nullptr; if (!M) M = SkyKept(MakeSkyMaterial(true)); return M; }
	UMaterialInterface* CloudMaterialOnce() { static UMaterialInterface* M = nullptr; if (!M) M = SkyKept(MakeCloudMaterial()); return M; }

	struct FSheet // four-cornered pieces with one shade each
	{
		TArray<FVector> P; TArray<int32> T; TArray<FColor> C;
		void Add(const FVector (&Corner)[4], uint8 Shade) { const int32 V = P.Num(); P.Append(Corner, 4); C.Append({ FColor(Shade, Shade, Shade), FColor(Shade, Shade, Shade), FColor(Shade, Shade, Shade), FColor(Shade, Shade, Shade) }); T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 }); }
		void Show(UProceduralMeshComponent* M, UMaterialInterface* Mat) const { TArray<FVector> N; N.Init(FVector::UpVector, P.Num()); TArray<FVector2D> UV; UV.SetNumZeroed(P.Num()); M->CreateMeshSection(0, P, T, N, UV, C, TArray<FProcMeshTangent>(), false); M->SetMaterial(0, Mat); }
	};
	FSheet Stars() // 1500 throws; what falls into the ball between 0.1 and 1 becomes a small square that looks at the middle
	{
		constexpr double Far = 100, Grow = 1.6e4; FSheet S; FMCDice Dice(10842); for (int32 I = 0; I < 1500; ++I)
		{
			FVector At; for (double* V : { &At.X, &At.Y, &At.Z }) *V = Dice.Unit() * 2 - 1; const double Size = 0.15 + Dice.Unit() * 0.1, R = At.SizeSquared(); if (R <= 0.01 || R >= 1) continue; const double Turn = Dice.Fine() * UE_DOUBLE_TWO_PI; At /= FMath::Sqrt(R); const FVector In = -At, Side = FVector(In.Z, 0, -In.X).GetSafeNormal(), Up = In ^ Side; FVector Corner[4];
			for (int32 K = 0; K < 4; ++K) { const double A = Turn + UE_DOUBLE_HALF_PI * K, X = Size * (FMath::Cos(A) - FMath::Sin(A)), Y = -Size * (FMath::Cos(A) + FMath::Sin(A)); const FVector Q = At * Far + Side * X + Up * Y; Corner[K] = FVector(-Q.Z, Q.X, Q.Y) * Grow; } S.Add(Corner, 255); // from Minecraft's axes to those of this actor, which turns with the time
		}
		return S;
	}

	constexpr int32 CloudCell = 12, CloudHigh = 4; int32 CloudW = 256, CloudH = 256; TArray<bool> CloudCells; // a cell is so many blocks wide; clouds.png of the packs, empty: the game's own
	bool CloudReload() { static int32 Of = -1; if (Of == MCPacks_Version()) return false; Of = MCPacks_Version(); const bool bHad = CloudCells.Num() > 0; if (!MCPackRes_Clouds(CloudW, CloudH, CloudCells)) { CloudW = CloudH = 256; CloudCells.Reset(); } return bHad || CloudCells.Num() > 0; }
	bool CloudAt(int32 X, int32 Z) { auto Wrap = [](int32 V, int32 N) { return (V % N + N) % N; }; const int32 I = Wrap(Z, CloudH) * CloudW + Wrap(X, CloudW); return CloudCells.Num() ? CloudCells[I] : (GMCAtlasSky::GCloudBits[I >> 5] >> (I & 31) & 1) != 0; }
	FSheet Clouds(FIntPoint Mid, int32 Height, bool bThick, int32 Reach) // around the cell over the player; Height: 1 the clouds are above, -1 below, 0 one is in them
	{
		struct FFace { int32 Axis, Way; uint8 Shade; }; static const FFace Faces[] = { { 1, 1, 255 }, { 1, -1, 179 }, { 2, -1, 204 }, { 2, 1, 204 }, { 0, -1, 230 }, { 0, 1, 230 } }; FSheet S; for (int32 Z = -Reach; Z <= Reach; ++Z) for (int32 X = -Reach; X <= Reach; ++X)
		{
			if (X * X + Z * Z > Reach * Reach || !CloudAt(Mid.X + X, Mid.Y + Z)) continue; const bool bNear = FMath::Max(FMath::Abs(X), FMath::Abs(Z)) <= 1; for (const FFace& F : Faces)
			{
				if (!bThick && (F.Axis != 1 || F.Way < 0)) continue; const int32 Here = F.Axis == 0 ? X : Z; if (bThick && !bNear && (F.Axis == 1 ? F.Way == Height : CloudAt(Mid.X + X + (F.Axis == 0) * F.Way, Mid.Y + Z + (F.Axis == 2) * F.Way) || Here * F.Way >= 0)) continue; // only what can be seen from here; close by all of it, one may be inside
				const int32 U = (F.Axis + 1) % 3, V = (F.Axis + 2) % 3; FVector Corner[4]; for (int32 K = 0; K < 4; ++K) { FVector C(0); C[F.Axis] = bThick && F.Way > 0; C[U] = K == 1 || K == 2; C[V] = K > 1; Corner[K] = FVector((X + C.X) * CloudCell, (Z + C.Z) * CloudCell, C.Y * CloudHigh) * 100; } S.Add(Corner, F.Shade);
			}
		}
		return S;
	}
}

AMCSkyActor::AMCSkyActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera moved
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	auto Make = [this](const FName& N) { UProceduralMeshComponent* C = CreateDefaultSubobject<UProceduralMeshComponent>(N); C->SetupAttachment(RootComponent); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->SetCastShadow(false); C->SetUsingAbsoluteLocation(true); C->SetUsingAbsoluteRotation(true); return C; };
	SkyPMC = Make(TEXT("Sky")); StarPMC = Make(TEXT("Stars")); CloudPMC = Make(TEXT("Clouds"));
}

void AMCSkyActor::BuildMeshes()
{
	SkyMatRefs = { SkyMaterialOnce(), CloudMaterialOnce(), StarMaterialOnce() }; FSheet Shell; for (int32 Axis = 0; Axis < 3; ++Axis) for (const double Way : { -ShellHalf, ShellHalf }) { FVector Corner[4]; for (int32 K = 0; K < 4; ++K) { Corner[K][Axis] = Way; Corner[K][(Axis + 1) % 3] = K == 1 || K == 2 ? ShellHalf : -ShellHalf; Corner[K][(Axis + 2) % 3] = K > 1 ? ShellHalf : -ShellHalf; } Shell.Add(Corner, 0); }
	Shell.Show(SkyPMC, SkyMatRefs[0]); const FSheet S = Stars(); S.Show(StarPMC, SkyMatRefs[2]); UE_LOG(LogMCUnreal, Log, TEXT("SKY: %d stars"), S.P.Num() / 4); bBuilt = true;
}
extern int32 GMCCameraFog;
void AMCSkyActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds); const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr; const APlayerCameraManager* View = PC ? PC->PlayerCameraManager.Get() : nullptr; if (!View) return; if (!bBuilt) BuildMeshes();
	const FVector Cam = View->GetCameraLocation(), Ahead = View->GetCameraRotation().Vector(), Eye(Cam.X / 100, Cam.Z / 100, Cam.Y / 100); const FMCEnvironment& Env = FMCEnvironment::Get(); const float Ticks = DeltaSeconds * 20; const bool bByCamera = GMCCameraFog >= 0;
	MCEnvTexture_Update(FVector3f(Ahead.X, Ahead.Z, Ahead.Y), Eye, bByCamera ? GMCCameraFog == 1 : GMCPlayer.bEyeInWater, bByCamera ? GMCCameraFog == 0 : GMCPlayer.bEyeInLava, bEyeInPowderSnow, EyeSkyLight, Ticks); MCLook_Tick(GetWorld(), Cam, bEyeInPowderSnow, Ticks);
	const bool bOwn = !MCLook_On(); if (SkyPMC->GetVisibleFlag() != bOwn) SkyPMC->SetVisibility(bOwn); SkyPMC->SetWorldLocation(Cam); StarPMC->SetWorldLocationAndRotation(Cam, FRotator(Env.Float(TEXT("star_angle")), 0, 0)); StarPMC->SetVisibility(bOwn && Env.Skybox() == TEXT("overworld") && Env.Float(TEXT("star_brightness")) > 0);
	const int32 Kind = CVarClouds.GetValueOnGameThread(); const bool bClouds = bOwn && !MCPlain_On() && Kind && Env.Argb(TEXT("cloud_color")).W > 0; CloudPMC->SetVisibility(bClouds); if (bClouds) MoveClouds(Eye, Kind == 2); else GMCCloudFog.Kind = 0;
}
void AMCSkyActor::MoveClouds(const FVector& Eye, bool bThick) // they drift three hundredths of a block in a tick; the mesh is made anew when another cell is overhead
{
	const FMCEnvironment& Env = FMCEnvironment::Get(); const bool bNew = CloudReload(); const int32 Range = FMath::Clamp(CVarCloudRange.GetValueOnGameThread(), 2, 128) * 16; const double W = CloudW * CloudCell, H = CloudH * CloudCell, Drift = (Env.GetGameTime() % (CloudW * 400ll) + Env.PartialTick) * 0.03, Up = Env.Float(TEXT("cloud_height")); auto Wrap = [](double V, double N) { return V - FMath::FloorToDouble(V / N) * N; };
	const FVector2D At(Wrap(Eye.X + Drift, W), Wrap(Eye.Z + 3.96, H)); const FIntPoint Over(FMath::FloorToInt32(At.X / CloudCell), FMath::FloorToInt32(At.Y / CloudCell)); const FVector2D In = At - FVector2D(Over) * CloudCell; const int32 Side = Up > Eye.Y ? 1 : Up + CloudHigh < Eye.Y ? -1 : 0, Reach = FMath::DivideAndRoundUp(Range, CloudCell);
	FMCCloudFog& Fog = GMCCloudFog; Fog.Kind = CloudW == 256 && CloudH == 256 ? 1 + bThick : 0; Fog.Bottom = (float)(Up - Eye.Y); Fog.X = (float)At.X; Fog.Z = (float)At.Y; Fog.Reach = (float)Range; if (bNew || Fog.Bits.Num() != 2048) { Fog.Bits.Reset(); Fog.Bits.SetNumZeroed(2048); if (Fog.Kind) for (int32 I = 0; I < 256 * 256; ++I) if (CloudAt(I & 255, I >> 8)) Fog.Bits[I >> 5] |= 1u << (I & 31); } // the same clouds for the pictures in water
	if (const FCloudsAre Now(Over.X, Over.Y, Side, bThick, Reach); bNew || Now != CloudsAre) { CloudsAre = Now; Clouds(Over, Side, bThick, Reach).Show(CloudPMC, SkyMatRefs[1]); CloudPMC->SetRenderCustomDepth(true); } CloudPMC->SetWorldLocation(FVector(Eye.X - In.X, Eye.Z - In.Y, Up) * 100);
}

void MCSky_Prepare() { SkyMaterialOnce(); StarMaterialOnce(); CloudMaterialOnce(); }
static MCMat::FSlot GSlotEnv(TEXT("EnvTex"), []() -> UTexture* { return MCEnvTexture(); }), GSlotSky(TEXT("SkyTex"), []() -> UTexture* { return MCSkyTexture(); });

namespace MCSkyRenderer
{
	void SpawnForWorld(UWorld* World)
	{
		if (!World) return;
		FActorSpawnParameters SP; SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World->SpawnActor<AMCSkyActor>(AMCSkyActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SP);
	}
}

UTexture2D* MCSkyTexture() { return SkyTexture(); }
