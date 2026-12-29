// Vanilla 26.4 sky (SkyRenderer.java, CloudRenderer.java, core/sky*.fsh, stars.fsh, clouds.*) for the local player.
// One camera-centred shell far outside the world computes the finished sky colour per pixel, in vanilla's order and in raw sRGB values:
// fog clear colour -> sky disc -> sunrise fan (alpha) -> sun, moon, stars (additive) -> horizon occluder; or the End sky; or plain fog colour.
// All inputs come from MCEnvTexture, so nothing is rebuilt when time, weather or dimension change.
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
#include "UObject/Package.h"   // UPackage complete type: GetTransientPackage() -> UObject* conversion for NewObject (MCChunkActor.cpp:30 precedent)
#include "World/MCEnvironment.h"
#include "Generated/MCSkySprites.generated.h"

static TAutoConsoleVariable<int32> CVarClouds(TEXT("mc.env.clouds"), 2, TEXT("0 = off, 1 = fast, 2 = fancy (vanilla default; Options.java:190-197)."));
static TAutoConsoleVariable<int32> CVarCloudRange(TEXT("mc.env.cloudrange"), 128, TEXT("cloud range in chunks, clamped 2..128 (Options.java:200-205)."));

namespace SkyMath
{
	struct FJavaRandom
	{
		uint64 Seed;
		FJavaRandom(uint64 S) { Seed = (S ^ 25214903917ULL) & 0xFFFFFFFFFFFFULL; }
		uint32 Next(int32 Bits)
		{
			Seed = (Seed * 25214903917ULL + 11ULL) & 0xFFFFFFFFFFFFULL;
			return (uint32)(Seed >> (48 - Bits));
		}
		float NextFloat() { return (float)((float)Next(24) * 5.9604645e-8f); }
		float NextDouble()
		{
			const uint64 hi = Next(26), lo = Next(27);
			const double combined = (double)(hi << 27) + (double)lo;
			return (float)(combined * (double)(float)1.1102230246251565e-16);
		}
	};

	// ---- 3x3 matrix helpers (joml Matrix3f semantics: row-major, column vectors).
	struct FMat3 { float M[3][3]; };
	static FMat3 MatIdentity() { FMat3 R = { { 1, 0, 0, 0, 1, 0, 0, 0, 1 } }; return R; }
	static FMat3 MatMul(const FMat3& A, const FMat3& B) // (A*B)v = A*(B*v)
	{
		FMat3 R;
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				R.M[r][c] = A.M[r][0] * B.M[0][c] + A.M[r][1] * B.M[1][c] + A.M[r][2] * B.M[2][c];
		return R;
	}
	static FMat3 RotZ(float phi)
	{
		FMat3 R = MatIdentity();
		const float cp = cosf(phi), sp = sinf(phi);
		R.M[0][0] = cp; R.M[0][1] = -sp;
		R.M[1][0] = sp; R.M[1][1] = cp;
		return R;
	}
	// Matrix3f.rotateTowards(dir, +Y) of JOML: a turn that takes +Z onto dir and keeps +Y up; its columns are left = up x dir, dir x left and dir. (Until 2026-12-27 this turned dir onto +Y instead: the stars did not face
	// the eye, many were seen from the edge, a pixel wide, and flickered with every turn.)
	static FMat3 RotateTowards(const float To[3])
	{
		const float Dl = 1.0f / sqrtf(To[0] * To[0] + To[1] * To[1] + To[2] * To[2]), D[3] = { To[0] * Dl, To[1] * Dl, To[2] * Dl }; float L[3] = { D[2], 0.0f, -D[0] }; const float Ll = 1.0f / FMath::Max(sqrtf(L[0] * L[0] + L[2] * L[2]), 1e-12f); L[0] *= Ll; L[2] *= Ll;
		const float U[3] = { D[1] * L[2] - D[2] * L[1], D[2] * L[0] - D[0] * L[2], D[0] * L[1] - D[1] * L[0] }; FMat3 R; for (int r = 0; r < 3; ++r) { R.M[r][0] = L[r]; R.M[r][1] = U[r]; R.M[r][2] = D[r]; } return R;
	}

	// ---- buildStars (skyrenderer.javap.txt:1523-1702; skyref.py:264-277). 1500 iterations,
	// keep 0.010000001 < lsq < 1.0 -> 764 quads. Per KEPT star: zRot = f32((nextDouble*PI)*2)
	// consumed AFTER the keep check (bytecode :158-171; skyref omits zRot — vanilla order used).
	// SkyRenderer.java:453: M3 = rotateTowards(-dir, +Y) * Rz(-zRot).
	// Quad verts (s,-s,0),(s,s,0),(-s,s,0),(-s,-s,0) (:220-312); L_j = M3*vq_j + dir.
	struct FStarQuad { float L[4][3]; };
	static TArray<FStarQuad> GStarQuads;
	static bool bStarsBuilt = false;

	void BuildStars()
	{
		GStarQuads.Reset();
		FJavaRandom R(10842ULL);
		for (int32 Iter = 0; Iter < 1500; ++Iter)
		{
			const float x = R.NextFloat() * 2.0f - 1.0f;
			const float y = R.NextFloat() * 2.0f - 1.0f;
			const float z = R.NextFloat() * 2.0f - 1.0f;
			const float size = 0.15f + (float)((double)R.NextFloat() * 0.1); // skyref double path
			const float lsq = (x * x + y * y) + z * z; // Mth.lengthSquared, float
			if (lsq > 0.010000001f && lsq < 1.0f)
			{
				const float L = (float)sqrt((double)lsq);
				const float dir[3] = {
					(float)((double)x / (double)L * 100.0),
					(float)((double)y / (double)L * 100.0),
					(float)((double)z / (double)L * 100.0)
				};
				const double nd = R.NextDouble();
				const float zRot = (float)((double)nd * 3.1415927410125732 * 2.0);
				const float negDir[3] = { -dir[0], -dir[1], -dir[2] };
				const FMat3 M3 = MatMul(RotateTowards(negDir), RotZ(-zRot));
				const float vq[4][3] = {
					{ size, -size, 0.0f }, { size, size, 0.0f },
					{ -size, size, 0.0f }, { -size, -size, 0.0f }
				};
				FStarQuad Q;
				for (int j = 0; j < 4; ++j)
					for (int r = 0; r < 3; ++r)
						Q.L[j][r] = (M3.M[r][0] * vq[j][0] + M3.M[r][1] * vq[j][1])
							+ M3.M[r][2] * vq[j][2] + dir[r];
				GStarQuads.Add(Q);
			}
		}
		UE_LOG(LogMCUnreal, Log, TEXT("SKY: baked %d star quads (buildStars seed 10842; skyref expects 764)"),
			GStarQuads.Num());
	}
}

namespace
{
	constexpr double ShellHalf = 2.0e6, StarScale = 1.6e4; // uu; stars sit inside the shell, both far outside any render distance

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
		"  if (R4.a > 0.001) {\n" // sunrise fan: apex (0,100,0), 16 rim points, RX(90) RZ(90 or 270), z scaled by alpha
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
		M->MaterialDomain = MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = BLEND_Translucent; M->TwoSided = true; M->bUseTranslucencyVertexFog = false; M->AllowTranslucentCustomDepthWrites = true; // two-sided: fast flat quads show from both sides, interior faces from inside a cloud (CloudRenderer.java:306-311)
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

	struct FMeshData
	{
		TArray<FVector> P; TArray<int32> T; TArray<FColor> C;
		// Corners counter-clockwise seen from the visible side in Minecraft axes; blocks -> uu.
		void Quad(const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, uint8 Shade)
		{
			const int32 V = P.Num();
			for (const FVector& X : { A, B, Cc, D }) { P.Add(FVector(X.X, X.Z, X.Y) * 100.0); C.Add(FColor(Shade, Shade, Shade, 255)); }
			T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		}
		void Commit(UProceduralMeshComponent* M, int32 Section, UMaterialInterface* Mat) const
		{
			TArray<FVector> N; N.Init(FVector::UpVector, P.Num()); TArray<FVector2D> UV; UV.SetNumZeroed(P.Num()); TArray<FProcMeshTangent> Tan;
			M->CreateMeshSection(Section, P, T, N, UV, C, Tan, false); M->SetMaterial(Section, Mat);
		}
	};
	int32 CloudW = 256, CloudH = 256; TArray<bool> CloudCells; // clouds.png is 256 x 256 cells of 12 x 4 x 12 blocks; CloudCells: the picture of a pack
	bool CloudReload() { static int32 Of = -1; if (Of == MCPacks_Version()) return false; Of = MCPacks_Version(); const bool bHad = CloudCells.Num() > 0; if (!MCPackRes_Clouds(CloudW, CloudH, CloudCells)) { CloudW = CloudH = 256; CloudCells.Reset(); } return bHad || CloudCells.Num() > 0; }
	bool CloudAt(int32 X, int32 Z) { if (CloudCells.Num()) return CloudCells[((Z % CloudH + CloudH) % CloudH) * CloudW + (X % CloudW + CloudW) % CloudW]; const int32 B = (Z & 255) * CloudW + (X & 255); return (GMCAtlasSky::GCloudBits[B >> 5] >> (B & 31)) & 1u; }

	// CloudRenderer.java:330-333 RelativeCameraPos; cell box is 12 x 4 x 12 blocks (:33, :189).
	enum { CloudAbove = 0, CloudInside = 1, CloudBelow = 2 };

	// buildMesh (:218-244) + tryBuildCell (:246-268) + buildExtrudedCell (:281-312) + buildFlatCell (:270-272),
	// in camera-cell-relative coordinates; (0,0) is the cell the camera is in, texture wraps via CloudAt's &255.
	FMeshData BuildCloudMesh(int32 CenterX, int32 CenterZ, int32 RelPos, bool bExtrude, int32 RadiusCells)
	{
		FMeshData M; constexpr double S = 12.0, H = 4.0;
		const uint8 Bottom = 179, Top = 255, NS = 204, WE = 230; // clouds.vsh faceColors .7 1 .8 .9
		auto Cell = [&](int32 rx, int32 rz) { return CloudAt(CenterX + rx, CenterZ + rz); };
		auto BuildCell = [&](int32 rx, int32 rz) {
			const double X = rx * S, Z = rz * S, X1 = X + S, Z1 = Z + S;
			if (!bExtrude) { M.Quad(FVector(X, 0, Z), FVector(X1, 0, Z), FVector(X1, 0, Z1), FVector(X, 0, Z1), Top); return; } // :270-272 flat DOWN quad, flag 32 = top colour
			if (RelPos != CloudBelow) M.Quad(FVector(X, H, Z), FVector(X, H, Z1), FVector(X1, H, Z1), FVector(X1, H, Z), Top); // :282-284 UP unless below
			if (RelPos != CloudAbove) M.Quad(FVector(X, 0, Z), FVector(X1, 0, Z), FVector(X1, 0, Z1), FVector(X, 0, Z1), Bottom); // :286-288 DOWN unless above
			const bool bNorth = !Cell(rx, rz - 1), bSouth = !Cell(rx, rz + 1), bWest = !Cell(rx - 1, rz), bEast = !Cell(rx + 1, rz); // :290-304 neighbour emptiness from the packed cell
			if (bNorth && rz > 0) M.Quad(FVector(X, 0, Z), FVector(X, H, Z), FVector(X1, H, Z), FVector(X1, 0, Z), NS);
			if (bSouth && rz < 0) M.Quad(FVector(X, 0, Z1), FVector(X1, 0, Z1), FVector(X1, H, Z1), FVector(X, H, Z1), NS);
			if (bWest && rx > 0) M.Quad(FVector(X, 0, Z), FVector(X, 0, Z1), FVector(X, H, Z1), FVector(X, H, Z), WE);
			if (bEast && rx < 0) M.Quad(FVector(X1, 0, Z), FVector(X1, H, Z), FVector(X1, H, Z1), FVector(X1, 0, Z1), WE);
			if (FMath::Abs(rx) <= 1 && FMath::Abs(rz) <= 1) { // :306-311 flag 16: all six faces of the 3x3 cells around the camera cell
				M.Quad(FVector(X, H, Z), FVector(X, H, Z1), FVector(X1, H, Z1), FVector(X1, H, Z), Top);
				M.Quad(FVector(X, 0, Z), FVector(X1, 0, Z), FVector(X1, 0, Z1), FVector(X, 0, Z1), Bottom);
				M.Quad(FVector(X, 0, Z), FVector(X, H, Z), FVector(X1, H, Z), FVector(X1, 0, Z), NS);
				M.Quad(FVector(X, 0, Z1), FVector(X1, 0, Z1), FVector(X1, H, Z1), FVector(X, H, Z1), NS);
				M.Quad(FVector(X, 0, Z), FVector(X, 0, Z1), FVector(X, H, Z1), FVector(X, H, Z), WE);
				M.Quad(FVector(X1, 0, Z), FVector(X1, H, Z), FVector(X1, H, Z1), FVector(X1, 0, Z1), WE);
			}
		};
		for (int32 Ring = 0; Ring <= 2 * RadiusCells; ++Ring) // :231-242, disc of radiusCells around the camera cell
			for (int32 RX = -Ring; RX <= Ring; ++RX) {
				const int32 RZ = Ring - FMath::Abs(RX);
				if (RZ >= 0 && RZ <= RadiusCells && RX * RX + RZ * RZ <= RadiusCells * RadiusCells) {
					if (RZ != 0 && Cell(RX, -RZ)) BuildCell(RX, -RZ); // :235-239, -z half first
					if (Cell(RX, RZ)) BuildCell(RX, RZ);
				}
			}
		return M;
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
	SkyMatRefs = { SkyMaterialOnce(), CloudMaterialOnce(), StarMaterialOnce() };
	const double H = ShellHalf; TArray<FVector> P, N; TArray<FColor> C; TArray<FVector2D> UV; TArray<FProcMeshTangent> Tan;
	for (int32 i = 0; i < 8; ++i) { P.Add(FVector(i & 1 ? H : -H, i & 2 ? H : -H, i & 4 ? H : -H)); C.Add(FColor::Black); }
	N.Init(FVector::UpVector, 8); UV.SetNumZeroed(8);
	SkyPMC->CreateMeshSection(0, P, { 0,1,3, 0,3,2, 4,6,7, 4,7,5, 0,4,5, 0,5,1, 2,3,7, 2,7,6, 0,2,6, 0,6,4, 1,5,7, 1,7,3 }, N, UV, C, Tan, false);
	SkyPMC->SetMaterial(0, SkyMatRefs[0]);

	SkyMath::BuildStars();
	P.Reset(); C.Reset(); TArray<int32> T;
	for (const SkyMath::FStarQuad& Q : SkyMath::GStarQuads)
	{
		const int32 V = P.Num(); T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		for (int32 j = 0; j < 4; ++j) { P.Add(FVector(-Q.L[j][2], Q.L[j][0], Q.L[j][1]) * (StarScale / 1.0)); C.Add(FColor::White); } // RY(-90) at angle 0, then UE axes
	}
	N.Init(FVector::UpVector, P.Num()); UV.SetNumZeroed(P.Num());
	StarPMC->CreateMeshSection(0, P, T, N, UV, C, Tan, false); StarPMC->SetMaterial(0, SkyMatRefs[2]);

	// The cloud mesh is built in Tick on the first frame clouds are on (CloudRenderer.java:166-181 rebuild triggers).
	UE_LOG(LogMCUnreal, Log, TEXT("SKY: shell, %d stars"), SkyMath::GStarQuads.Num());
	bBuilt = true;
}

extern int32 GMCCameraFog; // MCUnrealPlayerController.cpp: the fog goes by the camera (Camera.java getFluidInCamera), not by the eye of the player
void AMCSkyActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager) return;
	if (!bBuilt) BuildMeshes();
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
	const FVector Eye(Cam.X / 100.0, Cam.Z / 100.0, Cam.Y / 100.0);
	FMCEnvironment& Env = FMCEnvironment::Get();
	MCEnvTexture_Update(FVector3f(Fwd.X, Fwd.Z, Fwd.Y), Eye, GMCCameraFog >= 0 ? GMCCameraFog == 1 : GMCPlayer.bEyeInWater, GMCCameraFog >= 0 ? GMCCameraFog == 0 : GMCPlayer.bEyeInLava, bEyeInPowderSnow, EyeSkyLight, DeltaSeconds * 20.0f);
	MCLook_Tick(GetWorld(), Cam, bEyeInPowderSnow, DeltaSeconds * 20.0f); if (SkyPMC->GetVisibleFlag() == MCLook_On()) SkyPMC->SetVisibility(!MCLook_On()); // the realistic look has a sky of its own

	SkyPMC->SetWorldLocation(Cam); StarPMC->SetWorldLocationAndRotation(Cam, FRotator(Env.Float(TEXT("star_angle")), 0.0, 0.0));
	StarPMC->SetVisibility(!MCLook_On() && Env.Skybox() == TEXT("overworld") && Env.Float(TEXT("star_brightness")) > 0.0f);

	// CloudRenderer.prepare (:143-175): classify the camera against the cloud layer, pick the centre cell, rebuild on the triggers.
	const FVector4f CloudColor = Env.Argb(TEXT("cloud_color"));
	const int32 CloudStatus = CVarClouds.GetValueOnGameThread(); // 0 off, 1 fast, 2 fancy
	const int32 CloudRange = FMath::Clamp(CVarCloudRange.GetValueOnGameThread(), 2, 128); // Options.java:204 IntRange(2, 128)
	const bool bClouds = !MCLook_On() && !MCPlain_On() && CloudStatus != 0 && CloudColor.W > 0.0f; // LevelRenderer.java:395-397 shouldRenderClouds
	CloudPMC->SetVisibility(bClouds); if (!bClouds) GMCCloudFog.Kind = 0;
	if (bClouds)
	{
		const bool bNewClouds = CloudReload(); const double Drift = ((double)(Env.GetGameTime() % (CloudW * 400LL)) + Env.PartialTick) * (double)0.030000001f; // :154-155 drift 0.03 per tick
		const double CloudX = Eye.X + Drift, CloudZ = Eye.Z + (double)3.96f; // :155-156 (Eye.X = MC x, Eye.Y = MC height, Eye.Z = MC z)
		const double TexW = CloudW * 12.0, TexH = CloudH * 12.0; // :157 textureWidthBlocks
		const double WX = CloudX - FMath::FloorToDouble(CloudX / TexW) * TexW, WZ = CloudZ - FMath::FloorToDouble(CloudZ / TexH) * TexH; // :159-160 wrap into the texture
		const int32 CellX = FMath::FloorToInt(WX / 12.0), CellZ = FMath::FloorToInt(WZ / 12.0); // :161-162 camera cell in texture space
		const double XInCell = WX - CellX * 12.0, ZInCell = WZ - CellZ * 12.0; // :163-164
		const double CloudY = Env.Float(TEXT("cloud_height"));
		const double RelBottomY = CloudY - Eye.Y, RelTopY = RelBottomY + 4.0; // :143-144
		const int32 RelPos = RelTopY < 0.0 ? CloudAbove : (RelBottomY > 0.0 ? CloudBelow : CloudInside); // :145-152
		const int32 RadiusCells = (int32)FMath::CeilToFloat((float)(CloudRange * 16) / 12.0f); // :132-133 radiusBlocks = range * 16, Mth.ceil(/12)
		const bool bExtrude = CloudStatus == 2; // :165 fancyClouds
		GMCCloudFog.Kind = CloudW == 256 && CloudH == 256 ? CloudStatus : 0; GMCCloudFog.Bottom = (float)RelBottomY; GMCCloudFog.X = (float)WX; GMCCloudFog.Z = (float)WZ; GMCCloudFog.Reach = CloudRange * 16.0f;
		if (bNewClouds || GMCCloudFog.Bits.Num() != 2048) { GMCCloudFog.Bits.SetNumZeroed(2048); if (GMCCloudFog.Kind) for (int32 z = 0; z < 256; ++z) for (int32 x = 0; x < 256; ++x) { const int32 B = z * 256 + x; if (CloudAt(x, z)) GMCCloudFog.Bits[B >> 5] |= 1u << (B & 31); else GMCCloudFog.Bits[B >> 5] &= ~(1u << (B & 31)); } }
		if (bNewClouds || CellX != PrevCloudCellX || CellZ != PrevCloudCellZ || RelPos != PrevCloudRelPos || bExtrude != bPrevCloudExtrude || RadiusCells != PrevCloudRadiusCells) // :166-170, plus the range resize :134-141
		{
			PrevCloudCellX = CellX; PrevCloudCellZ = CellZ; PrevCloudRelPos = RelPos; bPrevCloudExtrude = bExtrude; PrevCloudRadiusCells = RadiusCells;
			const FMeshData CloudMesh = BuildCloudMesh(CellX, CellZ, RelPos, bExtrude, RadiusCells);
			CloudMesh.Commit(CloudPMC, 0, SkyMatRefs[1]); CloudPMC->SetRenderCustomDepth(true);
		}
		CloudPMC->SetWorldLocation(FVector((Eye.X - XInCell) * 100.0, (Eye.Z - ZInCell) * 100.0, CloudY * 100.0)); // mesh origin = camera cell (:189 cloudOffset -xInCell, -zInCell)
	}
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
