#include "Render/MCSkyRenderer.h"
#include "MCMat.h"
#include "MCUnreal.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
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
#include "UObject/Package.h"
#include "Util/MCDice.h"   // UPackage complete type: GetTransientPackage() -> UObject* conversion for NewObject (MCChunkActor.cpp:30 precedent)
#include "World/MCEnvironment.h"
#include "Generated/MCSkySprites.generated.h"

static TAutoConsoleVariable<int32> CVarClouds(TEXT("mc.env.clouds"), 2, TEXT("0 = off, 1 = fast, 2 = fancy."));
static TAutoConsoleVariable<int32> CVarCloudRange(TEXT("mc.env.cloudrange"), 128, TEXT("cloud range in chunks, clamped 2..128."));

namespace
{
	constexpr double ShellHalf = 2.0e6; // uu; stars sit inside the shell, both far outside any render distance

	const TCHAR* SkyBody = TEXT( // the sky colour C (raw sRGB values) in the direction D; Star.x > 0.5 = a star's pixel. The terrain shader uses it too (MCSkyHlsl)
		"float4 R0 = EnvTex.Load(int3(0,16,0)), R2 = EnvTex.Load(int3(2,16,0)), R3 = EnvTex.Load(int3(3,16,0)), R4 = EnvTex.Load(int3(4,16,0)), R5 = EnvTex.Load(int3(5,16,0)), R6 = EnvTex.Load(int3(6,16,0)), R7 = EnvTex.Load(int3(7,16,0));\n"
		"float3 C = R0.rgb; int Mode = (int)(R0.a + 0.5);\n"
		"uint SkyW, SkyH; SkyTex.GetDimensions(SkyW, SkyH); float SkyK = floor(SkyW / 256.0 + 0.5);\n" // a pack with bigger pictures makes the sheet a multiple of 256 x 192 (MCPackSheets_Refill)
		"#define SKYTEX(px, sz, uv) SkyTex.Load(int3(int2(px) * (int)SkyK + int2(clamp(floor((uv) * (sz) * SkyK), 0.0, (sz) * SkyK - 1.0)), 0))\n"
		"if (Mode == 2) {\n" // renderEndSky: box of 16x16 tiles, colour 0x282828
		"  float3 A = abs(D), L;\n"
		"  if (A.y >= A.x && A.y >= A.z) L = D.y < 0 ? D : float3(D.x, -D.y, -D.z);\n"
		"  else if (A.z >= A.x) L = D.z < 0 ? float3(D.x, D.z, -D.y) : float3(D.x, -D.z, D.y);\n"
		"  else L = D.x > 0 ? float3(D.y, -D.x, D.z) : float3(-D.y, D.x, D.z);\n"
		"  float2 UV = (L.xz / -L.y + 1.0) * 8.0;\n"
		"  C = SKYTEX(int2(0,0), 128.0, frac(UV)).rgb * (40.0 / 255.0);\n"
		"  if (R7.x > 1e-5) {\n" // renderEndFlash: RY(180 - y) RX(-90 - x), scale 60
		"    float a = 3.14159265 - R7.z, b = -1.57079633 - R7.y;\n"
		"    float3 E = float3(D.x * cos(a) - D.z * sin(a), D.y, D.x * sin(a) + D.z * cos(a));\n"
		"    float3 Q = float3(E.x, E.y * cos(b) + E.z * sin(b), -E.y * sin(b) + E.z * cos(b));\n"
		"    float2 p = Q.xz / max(Q.y, 1e-5) * (100.0 / 60.0);\n"
		"    if (Q.y > 0 && all(abs(p) <= 1)) { float4 T = SKYTEX(int2(128,0), 64.0, p * 0.5 + 0.5) * R7.x; C += T.rgb * T.a; }\n"
		"  }\n"
		"} else if (Mode == 1) {\n"
		"  if (D.y > 0) {\n" // sky disc: octagon, y 16, radius 512, fog distance interpolated from the centre to the rim
		"    float2 H = D.xz * (16.0 / D.y); float Seg = 0.78539816, Ang = atan2(H.y, H.x), Mid = (floor(Ang / Seg) + 0.5) * Seg;\n"
		"    float w = length(H) * cos(Ang - Mid) / (512.0 * cos(Seg * 0.5));\n"
		"    if (w <= 1.0) C = lerp(R3.rgb, R0.rgb, saturate((16.0 + w * (512.25 - 16.0)) / max(R2.x, 1e-4)));\n"
		"  }\n"
		"  if (R4.a > 0.001) {\n"
		"    float3 q = sin(R5.x) < 0 ? float3(-D.z, D.x, -D.y) : float3(D.z, -D.x, -D.y);\n"
		"    [loop] for (int i = 0; i < 16; ++i) {\n"
		"      float a0 = i * 0.39269908, a1 = (i + 1) * 0.39269908;\n"
		"      float3 Ap = float3(0, 100, 0), e1 = float3(sin(a0) * 120, cos(a0) * 120, -cos(a0) * 40 * R4.a) - Ap, e2 = float3(sin(a1) * 120, cos(a1) * 120, -cos(a1) * 40 * R4.a) - Ap;\n"
		"      float3 h = cross(q, e2); float det = dot(e1, h); if (abs(det) < 1e-6) continue;\n"
		"      float3 s = -Ap; float u = dot(s, h) / det; float3 g = cross(s, e1); float v = dot(q, g) / det, t = dot(e2, g) / det;\n"
		"      if (t > 0 && u >= 0 && v >= 0 && u + v <= 1) { C = lerp(C, R4.rgb, R4.a * (1 - u - v)); break; }\n"
		"    }\n"
		"  }\n"
		"  float3 E = float3(D.z, D.y, -D.x);\n" // inverse RY(-90)
		"  { float3 Q = float3(E.x, E.y * cos(R5.x) + E.z * sin(R5.x), -E.y * sin(R5.x) + E.z * cos(R5.x)); float2 p = Q.xz / max(Q.y, 1e-5) * (100.0 / 30.0);\n"
		"    if (Q.y > 0 && all(abs(p) <= 1)) { float4 T = SKYTEX(int2(0,128), 32.0, p * 0.5 + 0.5); C += T.rgb * T.a * R3.a; } }\n"
		"  { float3 Q = float3(E.x, E.y * cos(R5.y) + E.z * sin(R5.y), -E.y * sin(R5.y) + E.z * cos(R5.y)); float2 p = Q.xz / max(Q.y, 1e-5) * (100.0 / 20.0);\n"
		"    int Ph = (int)(R6.x + 0.5);\n"
		"    if (Q.y > 0 && all(abs(p) <= 1)) { float4 T = SKYTEX(int2(32 + 32 * (Ph % 7), 128 + 32 * (Ph / 7)), 32.0, 0.5 - p * 0.5); C += T.rgb * T.a * R3.a; } }\n"
		"  if (Star.x > 0.5) C += R5.w * R5.w;\n"
		"  C = min(C, 1.0);\n"
		"  if (R2.z > 0.5) C = lerp(C, R0.rgb, smoothstep(0.0, 1.0, saturate((degrees(asin(clamp(D.y, -1.0, 1.0))) - R6.y) / (R6.z - R6.y))));\n"
		"}\n");
	const TCHAR* SkyHead = TEXT("float3 D = -float3(CamVec.x, CamVec.z, CamVec.y);\n" // to the pixel, Minecraft axes (UE x,y,z = MC x,z,y)
		"D = normalize(D);\n");
	const TCHAR* SkyTail = TEXT("return pow(saturate(C), 2.2);"); // the project's output curve is a plain 1/2.2

	const TCHAR* CloudCode = TEXT(
		"float4 R2 = EnvTex.Load(int3(2,16,0)), R8 = EnvTex.Load(int3(8,16,0));\n"
		"float A = R8.a * (1.0 - saturate(length(Rel) * 0.01 / max(R2.y, 1e-4)));\n"
		"if (Depth > Nearest + 20.0) A = 0.0;\n" // vanilla writes depth into its own cloud target: only the nearest face shows
		"return float4(pow(saturate(VC.rgb * R8.rgb), 2.2), A);");

	UTexture2D* SkyTexture()
	{
		static UTexture2D* T = nullptr;
		if (T) return T;
		TArray<uint8> Png, BGRA; int32 W = 0, H = 0;
		const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcskyenv.png");
		if (!FFileHelper::LoadFileToArray(Png, *Path) || !MCDecodePngToBGRA(Png, W, H, BGRA)) { UE_LOG(LogMCUnreal, Error, TEXT("SKY: cannot load %s (run Tools/build_sky_env.py)"), *Path); return nullptr; }
		T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, TEXT("MCSkyEnvTex"));
		T->SRGB = false; T->CompressionSettings = TC_VectorDisplacementmap; T->Filter = TF_Nearest; T->NeverStream = true;
		FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
		FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), BGRA.GetData(), BGRA.Num()); Mip.BulkData.Unlock();
		T->AddToRoot(); T->UpdateResource();
		return T;
	}

#if WITH_EDITOR
	template <class T> T* Add(UMaterial* M) { T* E = NewObject<T>(M); M->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); return E; }
	void Input(UMaterialExpressionCustom* C, const TCHAR* Name, UMaterialExpression* E, int32 Out = 0) { FCustomInput I; I.InputName = Name; I.Input.Expression = E; I.Input.OutputIndex = Out; C->Inputs.Add(I); }
	UMaterialExpression* TexObject(UMaterial* M, UTexture2D* T, const TCHAR* Slot) { auto* E = Add<UMaterialExpressionTextureObjectParameter>(M); E->ParameterName = Slot; E->Texture = T; E->SamplerType = SAMPLERTYPE_LinearColor; return E; }
	void Finish(UMaterial* M) { M->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); M->PostEditChangeProperty(Ev); M->AddToRoot(); }
	void Plug(UMaterial* M, EMaterialProperty P, UMaterialExpression* E) { if (FExpressionInput* I = M->GetExpressionInputForProperty(P)) { I->Expression = E; I->OutputIndex = 0; } }

	UMaterial* MakeSkyMaterial(bool bStars = false)
	{
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), FName(bStars ? TEXT("MC_StarMat") : TEXT("MC_SkyMat")));
		M->MaterialDomain = MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = BLEND_Opaque; M->TwoSided = true; M->bIsSky = !bStars; // Unreal draws all sky materials in a pass of their own that writes no depth, in any order: in every other picture or so the sky lay over the stars and all of them went out. As ordinary opaque faces the stars come first, and the sky behind them fails the depth test
		auto* C = Add<UMaterialExpressionCustom>(M); C->Code = FString(SkyHead) + SkyBody + SkyTail; C->OutputType = CMOT_Float3; C->Inputs.Reset();
		Input(C, TEXT("CamVec"), Add<UMaterialExpressionCameraVectorWS>(M));
		Input(C, TEXT("Star"), Add<UMaterialExpressionVertexColor>(M));
		Input(C, TEXT("EnvTex"), TexObject(M, MCEnvTexture(), TEXT("EnvTex"))); Input(C, TEXT("SkyTex"), TexObject(M, SkyTexture(), TEXT("SkyTex")));
		Plug(M, MP_EmissiveColor, C); Finish(M); MCMat::Keep(M, bStars ? TEXT("MC_StarMat") : TEXT("MC_SkyMat"));
		return M;
	}

	UMaterial* MakeCloudMaterial()
	{
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_CloudMat")));
		M->MaterialDomain = MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = BLEND_Translucent; M->TwoSided = true; M->bUseTranslucencyVertexFog = false; M->AllowTranslucentCustomDepthWrites = true;
		auto* C = Add<UMaterialExpressionCustom>(M); C->Code = CloudCode; C->OutputType = CMOT_Float4; C->Inputs.Reset();
		auto* WP = Add<UMaterialExpressionWorldPosition>(M); WP->WorldPositionShaderOffset = WPT_CameraRelative;
		auto* ST = Add<UMaterialExpressionSceneTexture>(M); ST->SceneTextureId = PPI_CustomDepth;
		auto* Near = Add<UMaterialExpressionComponentMask>(M); Near->Input.Expression = ST; Near->R = 1; Near->G = Near->B = Near->A = 0;
		Input(C, TEXT("Rel"), WP); Input(C, TEXT("VC"), Add<UMaterialExpressionVertexColor>(M)); Input(C, TEXT("Depth"), Add<UMaterialExpressionPixelDepth>(M)); Input(C, TEXT("Nearest"), Near);
		Input(C, TEXT("EnvTex"), TexObject(M, MCEnvTexture(), TEXT("EnvTex")));
		auto* Rgb = Add<UMaterialExpressionComponentMask>(M); Rgb->Input.Expression = C; Rgb->R = Rgb->G = Rgb->B = 1; Rgb->A = 0;
		auto* A = Add<UMaterialExpressionComponentMask>(M); A->Input.Expression = C; A->R = A->G = A->B = 0; A->A = 1;
		Plug(M, MP_EmissiveColor, Rgb); Plug(M, MP_Opacity, A); Finish(M); MCMat::Keep(M, TEXT("MC_CloudMat"));
		return M;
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

const TCHAR* MCSkyHlsl() { return SkyBody; }
// terrain.fsh sampleBackgroundColor with CLOUDS_IN_FOG: what the far end of the land turns into is the sky with the clouds that lie behind it. Java looks into the picture of the clouds; here the way of the eye is followed on from the land (From blocks away) through the layer, cell by cell
const TCHAR* MCCloudFogHlsl() { return TEXT("{ const float4 R9 = EnvTex.Load(int3(9,16,0)), R8c = EnvTex.Load(int3(8,16,0)); const float CloudEnd = EnvTex.Load(int3(2,16,0)).y, Reach = EnvTex.Load(int3(10,16,0)).x;\n"
	"[branch] if (R9.w > 0.5 && abs(CloudDir.y) > 1e-4) { const float Top = R9.x + (R9.w > 1.5 ? 4.0 : 0.02), Ta = R9.x / CloudDir.y, Tb = Top / CloudDir.y; float t = max(min(Ta, Tb), From); const float Te = min(max(Ta, Tb), Reach);\n"
	"float Shade = R9.w < 1.5 ? 1.0 : t > min(Ta, Tb) + 1e-3 ? 0.8 : CloudDir.y > 0.0 ? 0.7 : 1.0; const float2 Way = float2(abs(CloudDir.x) < 1e-6 ? 1e-6 : CloudDir.x, abs(CloudDir.z) < 1e-6 ? 1e-6 : CloudDir.z); float2 At = R9.yz + Way * (t + 1e-3); int2 Cell = int2(floor(At / 12.0)); const int2 Step = int2(Way.x > 0 ? 1 : -1, Way.y > 0 ? 1 : -1); float2 Next = t + (float2(Cell + max(Step, 0)) * 12.0 - At) / Way; const float2 Add = 12.0 / abs(Way);\n"
	"for (int n = 0; n < 24 && t < Te; ++n) { const uint2 Cc = uint2(Cell & 255); const uint Bit = Cc.y * 256 + Cc.x, Word = Bit >> 4, Px4 = Word >> 2; const float4 Row = EnvTex.Load(int3(Px4 & 15, 20 + (Px4 >> 4), 0));\n"
	"if (((uint)Row[Word & 3] >> (Bit & 15)) & 1) { const float Ca = R8c.a * (1.0 - saturate(t / max(CloudEnd, 1e-4))); SkyC = lerp(SkyC, saturate(R8c.rgb * Shade), Ca); break; }\n"
	"if (Next.x < Next.y) { t = Next.x; Next.x += Add.x; Cell.x += Step.x; Shade = 0.9; } else { t = Next.y; Next.y += Add.y; Cell.y += Step.y; Shade = 0.8; } if (R9.w < 1.5) break; } } }\n"); }
UTexture2D* MCSkyTexture() { return SkyTexture(); }
