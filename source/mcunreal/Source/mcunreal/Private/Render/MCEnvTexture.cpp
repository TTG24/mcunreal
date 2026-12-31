#include "Render/MCEnvTexture.h"
#include "Player/MCOptions.h"
#include "MCUnreal.h"
#include "Render/MCLook.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "RHITypes.h" // FUpdateTextureRegion2D
#include "Player/MCPhysics.h"
#include "World/MCEnvironment.h"

namespace
{
	constexpr int32 W = 16, CloudRow = 20, H = CloudRow + 64; // the last 64 rows: the pattern of the clouds, 16 cells a channel
	UTexture2D* GEnvTex = nullptr;
	FLinearColor GTexels[W * H];
	FLinearColor V4(const FVector3f& V, float A = 1.0f) { return FLinearColor(V.X, V.Y, V.Z, A); }
	FLinearColor V4(const FVector4f& V) { return FLinearColor(V.X, V.Y, V.Z, V.W); }
}

FMCCloudFog GMCCloudFog;
UTexture2D* MCEnvTexture()
{
	if (GEnvTex) return GEnvTex;
	GEnvTex = UTexture2D::CreateTransient(W, H, PF_A32B32G32R32F, TEXT("MCEnvTex"));
	GEnvTex->SRGB = false; GEnvTex->CompressionSettings = TC_HDR; GEnvTex->Filter = TF_Nearest; GEnvTex->NeverStream = true;
#if WITH_EDITORONLY_DATA
	GEnvTex->MipGenSettings = TMGS_NoMipmaps;
#endif
	GEnvTex->AddToRoot();
	GEnvTex->UpdateResource();
	return GEnvTex;
}

void MCEnvTexture_Update(const FVector3f& Look, const FVector& Eye, bool bWater, bool bLava, bool bSnow, int32 EyeSkyLight, float DeltaTicks)
{
	FMCEnvironment& E = FMCEnvironment::Get();
	const float NV = E.NightVisionScale();
	E.Lightmap([](int32 B, int32 S, const FVector3f& C) { GTexels[S * W + B] = V4(C); }, NV);

	const FMCEnvironment::FFog F = E.ComputeFog(Look, Eye, bLava ? 2 : bSnow ? 3 : bWater ? 1 : 0, EyeSkyLight, DeltaTicks);
	FLinearColor* R = &GTexels[16 * W];
	const bool bSkyVisible = !bLava && !bSnow && !E.EffectBlocksSky();
	const int32 Mode = !bSkyVisible || E.Skybox() == TEXT("none") ? 0 : E.Skybox() == TEXT("end") ? 2 : 1;
	const bool bOccluder = E.Float(TEXT("has_sky_occluder")) > 0.5f, bBelow = Eye.Y < E.MinY();
	R[0] = V4(F.Color, (float)Mode);
	R[1] = FLinearColor(F.EnvStart, F.EnvEnd, F.RenderStart, F.RenderEnd); // for the realistic look; the shaders get factors, see below
	const auto One = [](float V) { return 1 / FMath::Max(V, 1e-4f); }; R[2] = FLinearColor(One(F.SkyEnd), One(F.CloudEnd), bOccluder ? 1.0f : 0.0f, GMCOptions.Get(TEXT("improvedFog")) > 0.0 ? 1.0f : 0.0f);
	R[3] = V4(E.Rgb(TEXT("sky_color")), 1.0f - E.RainLevel());
	R[4] = V4(E.Argb(TEXT("sunrise_sunset_color")));
	const auto Turn = [](float A, float B) { float Sa, Ca, Sb, Cb; FMath::SinCos(&Sa, &Ca, FMath::DegreesToRadians(A)); FMath::SinCos(&Sb, &Cb, FMath::DegreesToRadians(B)); return FLinearColor(Ca, Sa, Cb, Sb); }; R[5] = Turn(E.Float(TEXT("sun_angle")), E.Float(TEXT("moon_angle")));
	R[6] = FLinearColor((float)E.MoonPhase(), bBelow ? 15.0f : bWater ? 40.0f : -1.0f, bBelow ? 10.0f : bWater ? 20.0f : -8.0f, FMath::Square(E.Float(TEXT("star_brightness"))));
	const FVector3f Flash = E.EndFlash();
	R[7] = Turn(Flash.Y, Flash.Z);
	R[8] = V4(E.Argb(TEXT("cloud_color")));
	{
		const FMCCloudFog& C = GMCCloudFog; const bool bIn = C.Kind > 0 && C.Bits.Num() == 2048 && GMCOptions.Get(TEXT("improvedTransparency")) > 0.0 && GMCOptions.Get(TEXT("improvedFog")) > 0.0;
		R[9] = FLinearColor(C.Bottom, C.X, C.Z, bIn ? (float)C.Kind : 0.0f); R[10] = FLinearColor(C.Reach, Flash.X, 0, 0);
		if (bIn) for (int32 i = 0; i < 1024; ++i) { const uint32 A = C.Bits[i * 2], B = C.Bits[i * 2 + 1]; GTexels[CloudRow * W + i] = FLinearColor((float)(A & 0xffff), (float)(A >> 16), (float)(B & 0xffff), (float)(B >> 16)); }
	}

	MCLook_Env(GTexels, R); R[1] = FLinearColor(One(R[1].G - R[1].R), R[1].R, One(R[1].A - R[1].B), R[1].B);
	UTexture2D* T = MCEnvTexture();
	static FUpdateTextureRegion2D Region(0, 0, 0, 0, W, H);
	uint8* Copy = (uint8*)FMemory::Malloc(sizeof(GTexels)); FMemory::Memcpy(Copy, GTexels, sizeof(GTexels));
	T->UpdateTextureRegions(0, 1, &Region, W * sizeof(FLinearColor), sizeof(FLinearColor), Copy, [](uint8* Data, const FUpdateTextureRegion2D*) { FMemory::Free(Data); });
}
