// MCTextureUtil.cpp — TASK-TEXA4 T1/T2/T3 runtime texture helper. See header for the design.
#include "Render/MCTextureUtil.h"
#include "MCMat.h"
#include "MCMem.h"
#include "Render/MCAtlasLayout.h"
#include "MCUnreal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "ProceduralMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/GameViewportClient.h" // UGameViewportClient definition (Engine.h only forward-declares it): MCExportOffscreenShot's VPC->Viewport + the GetViewportClient() == VPC comparison
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/Material.h"
#include "MaterialShared.h"    // FMaterialResource definition (MCTexProbeMatReady's GetMaterialResource proxy check)
#include "MaterialDomain.h"    // EMaterialDomain enum with MD_Surface (Materials/Material.h only forward-declares it)
#include "GameFramework/Pawn.h" // APawn definition (MCSpawnTexQuads' camera fallback branch)
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "ImageUtils.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Containers/Ticker.h" // TEXA4 run55b: deferred GPU pin (import RHI locks must drain first)
#include "Async/Async.h"       // TEXA4 run55b: AsyncTask(RenderThread) for the RHI lock
#include "RenderingThread.h"
#include "RHI.h"
#include "RHICommandList.h" // TEXA4 run55: RHILockTexture2D / RHIUnlockTexture2D GPU readback
#include "SceneView.h"
#include "ShowFlags.h"
#include "LegacyScreenPercentageDriver.h"
#include "TextureResource.h"
#include "CanvasTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/ConsoleManager.h"
#include "EngineModule.h"        // free function GetRendererModule() (UE 5.9: UEngine has NO GetRendererModule member)
#include "RendererInterface.h"   // IRendererModule::BeginRenderingViewFamily (RenderCore, already a dep)
#include "Public/Generated/MCAtlas.generated.h" // GMCAtlas rects (Tools/build_atlas.py generated; do not edit by hand)
#include "Public/Generated/MCBlockModels.generated.h" // Q265: GMCBlockModels::GCBTextureNames — atlas tile i name ("block/stone")
#include "Net/MCPackAtlas.h"     // MCPackSheets_Created
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Net/MCServerPacks.h"   // Q265: GMCServerPackTextures / MCGMCPackTextureFind (pack block texture overrides)
#include "Async/ParallelFor.h"
#include "Player/MCOptions.h"    // Q387: GMCOptions.Get("mipmapLevels") at atlas load

// T1 winner selector (set per -game run via the cmdfile harness: `mc.tex.path N`).
// TEXA4 run55: default flipped 0->1. run53/54 ran path A (CreateTransient+BulkData+UpdateResource)
// and the GPU texels at the emitted UVs matched NEITHER CPU convention (run54 MCAtlasMipProbe proved
// CPU BulkData correct, yet every face rendered with tex≈white/gray) — path B (ImportBufferAsTexture2D
// on the FlippedPng re-encode) is the A/B alternative for run55.
static TAutoConsoleVariable<int32> CVarTexPath(
	TEXT("mc.tex.path"), 1,
	TEXT("TEXA4 T1: runtime UTexture2D creation path. 0=A manual BulkData mip fill, 1=B ImportBufferAsTexture2D, 2=C B+GC-root/RF_Standalone, 3=D FImageUtils::CreateTexture2D (Source route)."));

// ---------------------------------------------------------------- sRGB EOTF (T3 color pipeline)

float MCSrgbEotf(float C)
{
	if (C <= 0.04045f)
	{
		return C / 12.92f;
	}
	return FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
}

uint8 MCSrgbEotfByte(uint8 C)
{
	// Byte-domain EOTF: linear float *255 back to a byte. Exact in the power segment
	// (255 * OETF(EOTF(b/255)) == b for b >= 11), ~1 byte off in the linear toe (b < 11).
	return (uint8)FMath::Clamp<int32>((int32)(255.0f * MCSrgbEotf((float)C / 255.0f) + 0.5f), 0, 255);
}

// ---------------------------------------------------------------- cvar-selected winner path

const TCHAR* MCVecTexPathName(EMCVecTexPath P)
{
	switch (P)
	{
	case EMCVecTexPath::A_ManualMipFill: return TEXT("A_ManualMipFill");
	case EMCVecTexPath::B_ImportBuffer: return TEXT("B_ImportBuffer");
	case EMCVecTexPath::C_ImportBufferRoot: return TEXT("C_ImportBufferRoot");
	case EMCVecTexPath::D_SourceInit: return TEXT("D_SourceInit");
	default: return TEXT("?");
	}
}

EMCVecTexPath MCVecTexPathFromCVar()
{
	return static_cast<EMCVecTexPath>(FMath::Clamp(CVarTexPath.GetValueOnGameThread(), 0, 3));
}

// ---------------------------------------------------------------- PNG <-> BGRA codec

bool MCDecodePngToBGRA(const TArray<uint8>& Png, int32& OutW, int32& OutH, TArray<uint8>& OutBGRA)
{
	IImageWrapperModule& IWMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wr = IWMod.CreateImageWrapper(EImageFormat::PNG);
	// UE 5.9 IImageWrapper flow (IImageWrapper.h :152 SetCompressed, :292 GetRaw(format,depth,out)):
	// SetRaw() takes RAW PIXELS (width/height required), not a compressed stream, so decoding a PNG
	// file = SetCompressed(whole file incl. 8-byte signature 89 50 4E 47 0D 0A 1A 0A) then GetRaw.
	if (!Wr.IsValid() || !Wr->SetCompressed(Png.GetData(), Png.Num()))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 PNG decode: SetCompressed failed (%d bytes)"), Png.Num());
		return false;
	}
	OutW = (int32)Wr->GetWidth();
	OutH = (int32)Wr->GetHeight();
	TArray64<uint8> Raw;
	if (!Wr->GetRaw(ERGBFormat::BGRA, 8, Raw))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 PNG decode: GetRaw failed (%dx%d format=%d)"), OutW, OutH, (int32)Wr->GetFormat());
		return false;
	}
	OutBGRA.Append(Raw.GetData(), Raw.Num()); // BGRA8, top-down, W*H*4
	return OutBGRA.Num() == OutW * OutH * 4;
}

bool MCEncodeBGRAtoPNG(const uint8* BGRA, int32 W, int32 H, TArray<uint8>& OutPNG)
{
	IImageWrapperModule& IWMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wr = IWMod.CreateImageWrapper(EImageFormat::PNG);
	// Encode: SetRaw raw BGRA pixels (7-arg 5.9 signature, IImageWrapper.h :172), then GetCompressed.
	if (!Wr.IsValid() || !Wr->SetRaw(BGRA, (int64)W * H * 4, W, H, ERGBFormat::BGRA, 8, W * 4))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 PNG encode: SetRaw failed (%dx%d)"), W, H);
		return false;
	}
	TArray64<uint8> Png64 = Wr->GetCompressed(0);
	OutPNG.Append(Png64.GetData(), Png64.Num());
	return OutPNG.Num() > 0;
}

// ---------------------------------------------------------------- Q387: CPU mip chain (Java MipmapGenerator port)

// ARGB tables (S/m264/net/minecraft/util/ARGB.java:11-22), built once at static init.
// SRGB_TO_LINEAR[i] = (short)Math.round(computeSrgbToLinear(i/255.0F)*1023.0F) (:13-14);
// LINEAR_TO_SRGB[i] = (byte)Math.round(computeLinearToSrgb(i/1023.0F)*255.0F) (:19-20).
// Math.round(float) = (int)Math.floor(f + 0.5F) — float arithmetic, not double.
struct FMCArgbTables
{
	int16 S2L[256];
	uint8 L2S[1024];
	FMCArgbTables()
	{
		for (int32 i = 0; i < 256; ++i)
		{
			const float X = (float)i / 255.0f; // ARGB.java:13
			// computeSrgbToLinear :24-26: pow path promotes to double — (x + 0.055) and / 1.055
			// are double literals, Math.pow(double, 2.4 double), cast back to float. Toe is float x/12.92F.
			const float Lin = X >= 0.04045f ? (float)FMath::Pow(((double)X + 0.055) / 1.055, 2.4) : X / 12.92f;
			S2L[i] = (int16)FMath::FloorToFloat(Lin * 1023.0f + 0.5f);
		}
		for (int32 i = 0; i < 1024; ++i)
		{
			const float X = (float)i / 1023.0f; // ARGB.java:19
			// computeLinearToSrgb :28-30: Math.pow(x double, 0.4166666666666667 double),
			// 1.055 * p - 0.055 double, cast to float. Toe is float 12.92F * x.
			const float L = X >= 0.0031308f ? (float)(1.055 * FMath::Pow((double)X, 0.4166666666666667) - 0.055) : 12.92f * X;
			L2S[i] = (uint8)FMath::FloorToFloat(L * 255.0f + 0.5f);
		}
	}
};
static FMCArgbTables GMCArgbTables;

// ARGB.srgbToLinearChannel (:32-34): SRGB_TO_LINEAR[c] / 1023.0F — short/int promoted, float division.
static float MCSrgbToLinearChannel(uint8 C) { return GMCArgbTables.S2L[C] / 1023.0f; }
// ARGB.linearToSrgbChannel (:36-38): LINEAR_TO_SRGB[Mth.floor(linear * 1023.0F)] & 0xFF.
// Mth.floor(float) = (int)Math.floor — NOT truncation toward zero. Inputs here are >= 0.
static int MCLinearToSrgbChannel(float Linear) { return GMCArgbTables.L2S[(int)FMath::FloorToFloat(Linear * 1023.0f)] & 0xFF; }

// ARGB.meanLinear (:40-47) + linearChannelMean (:49-52). BGRA bytes (P[0]=B P[1]=G P[2]=R P[3]=A;
//
// the linear tables with an int division.
static void MCMeanLinearPixels(const uint8* C1, const uint8* C2, const uint8* C3, const uint8* C4, uint8* Out)
{
	Out[3] = (uint8)((C1[3] + C2[3] + C3[3] + C4[3]) / 4); // :42 int division truncates
	auto MeanChannel = [](int A, int B, int C, int D)
	{
		// :49-52 linearChannelMean: (S2L[c1]+S2L[c2]+S2L[c3]+S2L[c4]) / 4 int division, L2S[linear] & 0xFF
		const int Lin = (GMCArgbTables.S2L[A] + GMCArgbTables.S2L[B] + GMCArgbTables.S2L[C] + GMCArgbTables.S2L[D]) / 4;
		return (int)GMCArgbTables.L2S[Lin] & 0xFF;
	};
	Out[2] = (uint8)MeanChannel(C1[2], C2[2], C3[2], C4[2]);
	Out[1] = (uint8)MeanChannel(C1[1], C2[1], C3[1], C4[1]);
	Out[0] = (uint8)MeanChannel(C1[0], C2[0], C3[0], C4[0]);
}

// MipmapGenerator.darkenedAlphaBlend (:160-198): sum srgbToLinearChannel over the colors with
// alpha != 0, each total /= 4.0F, back through linearToSrgbChannel. Used by the DARK_CUTOUT
// strategy (the leaves and mangrove roots, or a pack's .mcmeta).
static void MCDarkenedAlphaBlendPixels(const uint8* C1, const uint8* C2, const uint8* C3, const uint8* C4, uint8* Out)
{
	const uint8* Cs[4] = { C1, C2, C3, C4 };
	float ATotal = 0.0f, RTotal = 0.0f, GTotal = 0.0f, BTotal = 0.0f;
	for (int32 I = 0; I < 4; ++I)
	{
		const uint8* C = Cs[I];
		if (C[3] == 0) { continue; } // :167 skip fully transparent colors
		ATotal += MCSrgbToLinearChannel(C[3]);
		RTotal += MCSrgbToLinearChannel(C[2]);
		GTotal += MCSrgbToLinearChannel(C[1]);
		BTotal += MCSrgbToLinearChannel(C[0]);
	}
	ATotal /= 4.0f; RTotal /= 4.0f; GTotal /= 4.0f; BTotal /= 4.0f; // :174-177
	// ARGB.color(linearToSrgbChannel(a), r, g, b) :195-197 -> BGRA bytes
	Out[3] = (uint8)MCLinearToSrgbChannel(ATotal);
	Out[2] = (uint8)MCLinearToSrgbChannel(RTotal);
	Out[1] = (uint8)MCLinearToSrgbChannel(GTotal);
	Out[0] = (uint8)MCLinearToSrgbChannel(BTotal);
}

// MipmapGenerator.alphaTestCoverage (:17-48): for each 2x2 box, bilinear-interpolate the four
// corner alphas (clamped alphaFloat * alphaScale) at 4x4 subsamples fx/fy = (s + 0.5F)/4.0F,
// count samples with alpha > alphaRef, coverage += texelCoverage/16.0F; return coverage /
// ((width-1)*(height-1)) — FLOAT division (:47); width or height 1 -> 0/0 = NaN like Java divss.
static float MCAtlasAlphaCoverage(const uint8* Px, int32 W, int32 H, float AlphaRef, float AlphaScale)
{
	float Coverage = 0.0f;
	const int64 RowBytes = (int64)W * 4;
	for (int32 Y = 0; Y < H - 1; ++Y) // :19 y in [0, height-1)
	{
		for (int32 X = 0; X < W - 1; ++X) // :20 x in [0, width-1); x+1/y+1 stay in bounds
		{
			const uint8* P = Px + (int64)Y * RowBytes + (int64)X * 4;
			// :22-25 alpha00/10/01/11 = Math.clamp(ARGB.alphaFloat(getPixel(x+/y+, ...)) * alphaScale, 0, 1);
			// ARGB.alphaFloat (:345-347) = alpha byte / 255.0F
			const float A00 = FMath::Clamp(P[3] / 255.0f * AlphaScale, 0.0f, 1.0f);
			const float A10 = FMath::Clamp(P[4 + 3] / 255.0f * AlphaScale, 0.0f, 1.0f);
			const float A01 = FMath::Clamp(P[RowBytes + 3] / 255.0f * AlphaScale, 0.0f, 1.0f);
			const float A11 = FMath::Clamp(P[RowBytes + 4 + 3] / 255.0f * AlphaScale, 0.0f, 1.0f);
			float TexelCoverage = 0.0f;
			for (int32 SY = 0; SY < 4; ++SY) // :27-41 4x4 subsamples
			{
				const float FY = ((float)SY + 0.5f) / 4.0f;
				for (int32 SX = 0; SX < 4; ++SX)
				{
					const float FX = ((float)SX + 0.5f) / 4.0f;
					// :33-36 Java term order, left-to-right float adds
					const float A = A00 * (1.0f - FX) * (1.0f - FY) + A10 * FX * (1.0f - FY)
						+ A01 * (1.0f - FX) * FY + A11 * FX * FY;
					if (A > AlphaRef) { ++TexelCoverage; } // :37
				}
			}
			Coverage += TexelCoverage / 16.0f; // :43
		}
	}
	return Coverage / (float)((W - 1) * (H - 1)); // :47
}

// MipmapGenerator.scaleAlphaToCoverage (:50-89): 5 bisection steps find the alphaScale whose
// coverage best matches DesiredCoverage (bestError starts Float.MAX_VALUE, bestAlphaScale 1),
// then every pixel alpha = clamp(alphaFloat * best + bias + 0.025F, 0, 1) -> as8BitChannel byte.
// NaN coverage (W or H == 1) exits with bestAlphaScale = 1 exactly like Java: error NaN < MAX is
// false, cur < desired false, !(NaN > desired) true -> break (:61-75).
static void MCAtlasScaleAlphaToCoverage(uint8* Px, int32 W, int32 H, float DesiredCoverage, float AlphaRef, float AlphaCutoffBias)
{
	float MinAlphaScale = 0.0f, MaxAlphaScale = 4.0f, AlphaScale = 1.0f; // :51-53
	float BestAlphaScale = 1.0f; // :54
	float BestError = TNumericLimits<float>::Max(); // :55 Float.MAX_VALUE
	for (int32 Iter = 0; Iter < 5; ++Iter) // :59 for (i = 0; i < 5; ++i)
	{
		const float Cur = MCAtlasAlphaCoverage(Px, W, H, AlphaRef, AlphaScale); // :60
		const float Error = FMath::Abs(Cur - DesiredCoverage); // :61
		if (Error < BestError) { BestError = Error; BestAlphaScale = AlphaScale; } // :62-65
		if (Cur < DesiredCoverage) { MinAlphaScale = AlphaScale; } // :67-68
		else
		{
			if (!(Cur > DesiredCoverage)) { break; } // :70-72
			MaxAlphaScale = AlphaScale; // :74
		}
		AlphaScale = (MinAlphaScale + MaxAlphaScale) * 0.5f; // :77
	}
	const int64 RowBytes = (int64)W * 4;
	for (int32 Y = 0; Y < H; ++Y) // :80-88
	{
		uint8* Row = Px + (int64)Y * RowBytes;
		for (int32 X = 0; X < W; ++X)
		{
			uint8* P = Row + X * 4;
			float A = P[3] / 255.0f; // :83 ARGB.alphaFloat
			A = A * BestAlphaScale + AlphaCutoffBias + 0.025f; // :84 left-to-right
			A = FMath::Clamp(A, 0.0f, 1.0f); // :85 Math.clamp
			P[3] = (uint8)FMath::FloorToFloat(A * 255.0f); // ARGB.color(float, rgb) :288-290, as8BitChannel :341-343 Mth.floor
		}
	}
}

// TextureMetadataSection.mipmap_strategy / alpha_cutoff_bias of the block atlas sprites, by their place in GAtlasPixels (MCAtlasComputeCutouts)
enum class EMCMipStrategy : uint8 { Auto, Mean, Cutout, StrictCutout, DarkCutout };
struct FMCMipLook { EMCMipStrategy Strategy = EMCMipStrategy::Auto; float Bias = 0.0f; };
static TMap<int64, FMCMipLook> GMCMipLooks;
static TArray<uint8> GAtlasPixels;

// Java TextureUtil.solidify (S/c264/com/mojang/blaze3d/platform/TextureUtil.java:125-172) in
// place on a top-down BGRA rect: BFS over the 4 DIRECTIONS (:29 {1,0},{-1,0},{0,1},{0,-1}) from
// every alpha != 0 pixel (seed pass x-outer/y-inner :133-143), then every alpha == 0 pixel gets
// the nearest color with alpha kept 0 — ARGB.color(0, nearestColor) (:162-171, pack x + y*width :212-214).
void MCMipSolidifySprite(TArray<uint8>& Pixels, int32 W, int32 H)
{
	const int32 N = W * H;
	TArray<int32> Dist;
	Dist.SetNum(N);
	for (int32 i = 0; i < N; ++i) { Dist[i] = TNumericLimits<int32>::Max(); } // :129-130 Arrays.fill
	TArray<int32> NearCol;
	NearCol.SetNumZeroed(N);
	TArray<int32> Queue;
	Queue.Reserve(N);
	int32 Head = 0; // queue head index (TArray has no Front())
	for (int32 X = 0; X < W; ++X) // :133-143 seed pass, x OUTER y inner
	{
		for (int32 Y = 0; Y < H; ++Y)
		{
			const uint8* P = Pixels.GetData() + ((int64)Y * W + X) * 4;
			if (P[3] != 0)
			{
				const int32 Pack = X + Y * W; // :212-214
				Dist[Pack] = 0;
				NearCol[Pack] = ((int32)P[3] << 24) | ((int32)P[2] << 16) | ((int32)P[1] << 8) | (int32)P[0]; // Java int color
				Queue.Add(Pack);
			}
		}
	}
	static const int32 DirX[4] = { 1, -1, 0, 0 };  // DIRECTIONS :29
	static const int32 DirY[4] = { 0, 0, 1, -1 };
	while (Head < Queue.Num()) // :145-160 dequeue, relax the 4 neighbors
	{
		const int32 Pack = Queue[Head++];
		const int32 CX = Pack % W, CY = Pack / W; // :147-148
		for (int32 D = 0; D < 4; ++D)
		{
			const int32 NX = CX + DirX[D], NY = CY + DirY[D];
			if (NX < 0 || NX >= W || NY < 0 || NY >= H) { continue; } // :150 in-bounds test
			const int32 NP = NX + NY * W;
			if (Dist[NP] > Dist[Pack] + 1) // :151 strict > relaxation
			{
				Dist[NP] = Dist[Pack] + 1;
				NearCol[NP] = NearCol[Pack]; // :153-154
				Queue.Add(NP);
			}
		}
	}
	for (int32 X = 0; X < W; ++X) // :162-171 final pass, x outer y inner
	{
		for (int32 Y = 0; Y < H; ++Y)
		{
			uint8* P = Pixels.GetData() + ((int64)Y * W + X) * 4;
			if (P[3] == 0)
			{
				const int32 NC = NearCol[X + Y * W]; // :166 ARGB.color(0, nearestColor) — alpha stays 0
				P[2] = (uint8)((NC >> 16) & 0xFF);
				P[1] = (uint8)((NC >> 8) & 0xFF);
				P[0] = (uint8)(NC & 0xFF);
			}
		}
	}
}

// Java MipmapGenerator.generateMipLevels per sprite (S/c264/net/minecraft/client/renderer/
// texture/MipmapGenerator.java:91-158). Src = top-down BGRA atlas, rect (X,Y,W,H); SrcW = its
// row stride in pixels. Out[L] = TOP-DOWN level-L image, (W>>L)*(H>>L)*4 bytes, L = 0..MipLevels.
// bCutout = tile had any alpha == 0 pixel BEFORE solidify (the solidified source has none left).
void MCMipSpriteFromTopDown(const TArray<uint8>& Src, int32 X, int32 Y, int32 W, int32 H,
	bool bCutout, int32 MipLevels, int32 SrcW, TArray<TArray<uint8>>& Out)
{
	Out.SetNum(MipLevels + 1);
	// Level 0 = the sprite rect itself (:114 result[0] = currentMips[0]; cutout sources are
	// already solidified by the caller per :103-109).
	TArray<uint8> Cur;
	Cur.SetNumUninitialized(W * H * 4);
	for (int32 Y2 = 0; Y2 < H; ++Y2)
	{
		FMemory::Memcpy(Cur.GetData() + (int64)Y2 * W * 4,
			Src.GetData() + ((int64)(Y + Y2) * SrcW + X) * 4, W * 4);
	}
	Out[0] = Cur;
	// :99-101 AUTO: CUTOUT with holes, else MEAN; the "texture" section of the picture's .mcmeta can name another one (SpriteContents.java:81-82).
	const FMCMipLook* Look = &Src == &GAtlasPixels ? GMCMipLooks.Find(((int64)Y << 32) | (uint32)X) : nullptr;
	if (Look && Look->Strategy != EMCMipStrategy::Auto) bCutout = Look->Strategy != EMCMipStrategy::Mean;
	const float CutoutRef = Look && Look->Strategy == EMCMipStrategy::StrictCutout ? 0.3f : 0.5f; // :120
	// originalCoverage measured on the SOLIDIFIED mip0 with alphaScale 1.0, AFTER solidify (:121).
	const float OriginalCoverage = bCutout ? MCAtlasAlphaCoverage(Cur.GetData(), W, H, CutoutRef, 1.0f) : 0.0f;
	const bool bDarkCutout = Look && Look->Strategy == EMCMipStrategy::DarkCutout; // :139-140 darkenedAlphaBlend
	for (int32 L = 1; L <= MipLevels; ++L)
	{
		const int32 PW = W >> (L - 1), PH = H >> (L - 1), NW = W >> L, NH = H >> L; // :124-126 >> 1 each step
		if (NW <= 0 || NH <= 0) { break; } // further halvings stay empty
		const int32 Shift = 1 << L;
		// Card rule: sprite place or size not divisible by 2^L -> copy the nearest pixel instead
		// of the 2x2 box (Java crops per sprite texture so this never arises there).
		const bool bDiv = (X % Shift) == 0 && (Y % Shift) == 0 && (W % Shift) == 0 && (H % Shift) == 0;
		TArray<uint8> Next;
		Next.SetNumUninitialized(NW * NH * 4);
		for (int32 Y2 = 0; Y2 < NH; ++Y2)
		{
			uint8* DRow = Next.GetData() + (int64)Y2 * NW * 4;
			for (int32 X2 = 0; X2 < NW; ++X2)
			{
				uint8* D = DRow + X2 * 4;
				if (!bDiv)
				{
					const int32 SX = FMath::Min(2 * X2, PW - 1), SY = FMath::Min(2 * Y2, PH - 1);
					FMemory::Memcpy(D, Cur.GetData() + ((int64)SY * PW + SX) * 4, 4);
					continue;
				}
				// :132-147 box color1..4 at (2x,2y),(2x+1,2y),(2x,2y+1),(2x+1,2y+1)
				const uint8* C1 = Cur.GetData() + ((int64)(2 * Y2) * PW + 2 * X2) * 4;
				const uint8* C2 = C1 + 4;
				const uint8* C3 = C1 + (int64)PW * 4;
				const uint8* C4 = C3 + 4;
				if (bDarkCutout) { MCDarkenedAlphaBlendPixels(C1, C2, C3, C4, D); }
				else { MCMeanLinearPixels(C1, C2, C3, C4, D); } // :142 ARGB.meanLinear
			}
		}
		if (bCutout)
		{
			MCAtlasScaleAlphaToCoverage(Next.GetData(), NW, NH, OriginalCoverage, CutoutRef, Look ? Look->Bias : 0.0f); // :152-154
		}
		Cur = MoveTemp(Next);
		Out[L] = Cur;
	}
}

// ---------------------------------------------------------------- texture creation matrix

static void MCLogTexProbe(const TCHAR* Tag, EMCVecTexPath Path, const UTexture2D* Tex,
	const uint8* CPU0, int32 W, int32 H, int32 ProbeBytes)
{
	FString Pixels = TEXT("-");
	if (CPU0 && W > 0 && H > 0)
	{
		// Sample (2,2), (32,32) [checker region], (W-2,H-2).
		// PERF PENDING MERGE 1: path D (FImageUtils::CreateTexture2D) can return a SHORT mip-0
		// BulkData (async platform-data compile); sampling past the captured bytes was the
		// 14:21:45 stompmalloc AV. ProbeBytes = captured byte count; reads past it print (oob).
		auto Px = [&](int32 X, int32 Y)
		{
			const int32 Off = (Y * W + X) * 4;
			if (Off + 4 > ProbeBytes) return FString(TEXT("(oob)"));
			const uint8* P = CPU0 + Off;
			return FString::Printf(TEXT("(%d,%d,%d,%d)"), P[0], P[1], P[2], P[3]);
		};
		Pixels = FString::Printf(TEXT("%s @2,2 %s @32,32 %s @%d,%d"),
			*Px(FMath::Min(2, W - 1), FMath::Min(2, H - 1)),
			*Px(FMath::Min(32, W - 1), FMath::Min(32, H - 1)),
			*Px(W - 1, H - 1), W - 1, H - 1);
	}
	UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 texprobe %s path=%s size=%dx%d SRGB=%d Comp=%d MipGen=%d Filter=%s AddrX=%s AddrY=%s NeverStream=%d CPUmip0 %s"),
		Tag, MCVecTexPathName(Path), Tex ? Tex->GetSizeX() : -1, Tex ? Tex->GetSizeY() : -1,
		Tex ? (int32)Tex->SRGB : -1, Tex ? (int32)Tex->CompressionSettings : -1,
		(int32)TMGS_NoMipmaps, // set just below
		Tex ? (Tex->Filter == TF_Nearest ? TEXT("Nearest") : Tex->Filter == TF_Trilinear ? TEXT("Trilinear") : TEXT("Other")) : TEXT("?"),
		Tex ? (Tex->AddressX == TA_Wrap ? TEXT("Wrap") : TEXT("Clamp")) : TEXT("?"),
		Tex ? (Tex->AddressY == TA_Wrap ? TEXT("Wrap") : TEXT("Clamp")) : TEXT("?"),
		Tex ? Tex->NeverStream ? 1 : 0 : -1, *Pixels);
}

static void MCApplyTexProps(UTexture2D* Tex, bool bEotf)
{
	Tex->NeverStream = true;
#if WITH_EDITORONLY_DATA
	Tex->MipGenSettings = TMGS_NoMipmaps; // the block atlas brings its own levels (MCAtlasFillTexture)
#endif
	Tex->Filter = TF_Nearest;
	Tex->AddressX = TA_Wrap;
	Tex->AddressY = TA_Wrap;
	// TC_Default (not TC_EditorIcon): uncompressed RGBA8 like the old import, but the standard
	// runtime setting — TC_EditorIcon is an editor-flavored LOCIOT variant.
	Tex->CompressionSettings = TC_Default;
	// bEotf=false: keep raw sRGB bytes, SRGB=1 -> RHI format variant gets hardware sRGB decode.
	// bEotf=true: CPU pre-decoded RGB to linear, SRGB=0.
	Tex->SRGB = bEotf ? 0 : 1;
	Tex->AddToRoot(); // GC-root: runtime-created textures have no package to anchor them (run-20 RT GC lesson).
}

UTexture2D* MCCreateTextureFromBGRA(const TCHAR* Tag, EMCVecTexPath Path, const uint8* BGRA,
	int32 W, int32 H, bool bEotf, const TArray<uint8>* PngSource)
{
	if (W <= 0 || H <= 0 || !BGRA)
	{
		return nullptr;
	}
	const int32 Mip0Bytes = W * H * 4;
	UTexture2D* Tex = nullptr;

	switch (Path)
	{
	case EMCVecTexPath::A_ManualMipFill:
	{
		// CreateTransient + manual BulkData mip0 fill + FULL props BEFORE UpdateResource.
		// Differs from the broken run-28 path (ImportBuffer + props AFTER, no second UpdateResource).
		Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		MCApplyTexProps(Tex, bEotf);
		FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, BGRA, Mip0Bytes);
		Mip.BulkData.Unlock();
		Tex->UpdateResource();
		break;
	}
	case EMCVecTexPath::B_ImportBuffer:
	case EMCVecTexPath::C_ImportBufferRoot:
	{
		// The exact call that sampled black in -game (run-28/P4 E1 #4), then full props +
		// explicit second UpdateResource. ImportBuffer internals (ImageUtils.cpp
		// CreateTexture2DFromImage) do CreateTransient + manual BulkData fill + UpdateResource
		// with NO props and NO PostEditChange; MCChunkActor run-28 set props AFTER the import
		// with PostEditChange only — the prime suspect.
		TArray<uint8> Png;
		if (PngSource && PngSource->Num() > 0)
		{
			Png = *PngSource;
		}
		else if (!MCEncodeBGRAtoPNG(BGRA, W, H, Png))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 %s: PNG re-encode failed, B falls back to A-style manual fill"), Tag);
			Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
			MCApplyTexProps(Tex, bEotf);
			void* Data = Tex->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Data, BGRA, Mip0Bytes);
			Tex->GetPlatformData()->Mips[0].BulkData.Unlock();
			Tex->UpdateResource();
			break;
		}
		Tex = FImageUtils::ImportBufferAsTexture2D(Png);
		if (!Tex)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 %s: ImportBufferAsTexture2D returned null"), Tag);
			return nullptr;
		}
		MCApplyTexProps(Tex, bEotf);
		Tex->UpdateResource(); // force a second RHI resource build with the props in place
#if WITH_EDITOR
		Tex->PreEditChange(nullptr);
		FPropertyChangedEvent Ev(nullptr);
		Tex->PostEditChangeProperty(Ev);
#endif
		if (Path == EMCVecTexPath::C_ImportBufferRoot)
		{
			// C differs from B only by the explicit standalone marker (AddToRoot already applied
			// by MCApplyTexProps). UE 5.9 has NO UTexture::bGPUOnly (verified by grep of
			// Engine/Source/Runtime/Engine/Classes/Engine/Texture.h).
			Tex->SetFlags(RF_Standalone);
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 texprobe %s note: bGPUOnly does NOT exist on UTexture in UE 5.9; C = B + AddToRoot + RF_Standalone"), Tag);
		}
		break;
	}
	case EMCVecTexPath::D_SourceInit:
	{
#if WITH_EDITOR
		// Exact engine editor route: FImageUtils::CreateTexture2D (ImageUtils.h:269,
		// "fills a TextureSource, and will then Build a Platform texture from that") with full
		// params + internal PostEditChange. Then our props + explicit UpdateResource.
		TArray<FColor> Src;
		Src.SetNumUninitialized(W * H);
		for (int32 i = 0; i < W * H; ++i)
		{
			// TEXA4 run52: FColor ctor is (R,G,B,A) but the input buffer is BGRA — run51's
			// probeTex D log exposed the swap: base pixel logged (B,G,R,A)=(170,170,170,170)
			// gray-alpha instead of the baked orange, i.e. Src got R=byte0(B), G=byte1, B=byte2(R).
			Src[i] = FColor(BGRA[i * 4 + 2], BGRA[i * 4 + 1], BGRA[i * 4 + 0], BGRA[i * 4 + 3]);
		}
		FCreateTexture2DParameters Params;
		Params.bUseAlpha = true;
		Params.CompressionSettings = TC_Default;
		Params.bSRGB = !bEotf;
		Params.MipGenSettings = TMGS_NoMipmaps;
		Tex = FImageUtils::CreateTexture2D(W, H, Src, GetTransientPackage(), FString(Tag), RF_Standalone, Params);
		if (Tex)
		{
			MCApplyTexProps(Tex, bEotf);
			Tex->UpdateResource();
		}
		break;
#else
		// Non-editor build: D degrades to A.
		Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		MCApplyTexProps(Tex, bEotf);
		void* Data = Tex->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, BGRA, Mip0Bytes);
		Tex->GetPlatformData()->Mips[0].BulkData.Unlock();
		Tex->UpdateResource();
		break;
#endif
	}
	}

	if (!Tex)
	{
		return nullptr;
	}

	// CPU mip0 probe: read back what the CPU side holds so a black render can be split into
	// "CPU data wrong" vs "RHI resource stale" (the run-28 ambiguity).
	const uint8* CPU0 = nullptr;
	bool bLocked = false;
	int32 ProbeBytes = 0;
	if (Tex->GetPlatformData() && Tex->GetPlatformData()->Mips.Num() > 0)
	{
		const void* RD = Tex->GetPlatformData()->Mips[0].BulkData.LockReadOnly();
		if (RD)
		{
			CPU0 = (const uint8*)RD;
			bLocked = true;
			// PERF PENDING MERGE 1: bound the probe to the actually-captured mip-0 bytes.
			ProbeBytes = (int32)Tex->GetPlatformData()->Mips[0].BulkData.GetBulkDataSize();
		}
	}
	MCLogTexProbe(Tag, Path, Tex, CPU0, W, H, ProbeBytes);
	if (bLocked)
	{
		Tex->GetPlatformData()->Mips[0].BulkData.Unlock();
	}
	MCPackSheets_Created(Tag, Tex); // the crack and weather sheets show the packs' pictures from the start
	return Tex;
}

// ---------------------------------------------------------------- block atlas (T2)

static UTexture2D* GBlockAtlasTex = nullptr;

// Per-tile mean color, LINEAR (byte mean / 255 — the SRGB=0 shader tex value for the tile body).
// Filled by MCLoadBlockAtlas from the decoded atlas over GMCAtlas::GAtlasRects.
static float GAtlasTileMeanLin[MCAtlasMaxTextures][3]; // fixed: mesh workers read it

void GMCAtlasGetTileMeanLin(uint16 Tile, float Out[3])
{
	if (Tile < MCAtlas().Num())
	{
		Out[0] = GAtlasTileMeanLin[Tile][0];
		Out[1] = GAtlasTileMeanLin[Tile][1];
		Out[2] = GAtlasTileMeanLin[Tile][2];
	}
	else
	{
		Out[0] = Out[1] = Out[2] = 0.5f;
	}
}

const TArray<uint8>& MCAtlasPixels() { return GAtlasPixels; }

// Q265: pristine decoded atlas (set by MCLoadBlockAtlas) — pack overrides rebuild from this, so a
// pop (empty override map) restores the vanilla pixels exactly.
static TArray<uint8> GAtlasOriginalPixels; // only while the atlas is put together
static bool MCAtlasOriginal() // reads the file again: 16 MB that would lie there for a change of packs
{
	if (GAtlasOriginalPixels.Num()) return true; TArray<uint8> Png, BGRA; int32 W = 0, H = 0; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcblocks.png");
	if (!FFileHelper::LoadFileToArray(Png, *Path) || !MCDecodePngToBGRA(Png, W, H, BGRA) || W != (int32)GMCAtlas::GAtlasWidth || H != (int32)GMCAtlas::GAtlasHeight) { UE_LOG(LogMCUnreal, Error, TEXT("BLOCK_ATLAS cannot use %s (%dx%d)"), *Path, W, H); return false; }
	GAtlasOriginalPixels = MoveTemp(BGRA); return true;
}
static TArray<uint8> GAtlasOriginalAlpha; // of all of it only this is asked for later (MCAtlas_Transparency)
static void MCAtlasOriginalDone() { if (!GAtlasOriginalAlpha.Num()) { GAtlasOriginalAlpha.SetNumUninitialized(GAtlasOriginalPixels.Num() / 4); for (int32 i = 0; i < GAtlasOriginalAlpha.Num(); ++i) GAtlasOriginalAlpha[i] = GAtlasOriginalPixels[i * 4 + 3]; } GAtlasOriginalPixels.Empty(); }

// Per-tile linear means over the atlas rects (image-space, top-down BGRA: P[2]=R P[1]=G P[0]=B).
static void MCAtlasRecomputeMeans()
{
	for (int32 T = 0; T < MCAtlas().Num(); ++T)
	{
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[T];
		const int32 X0 = (int32)R.X, Y0 = (int32)R.Y, X1 = X0 + (int32)R.W, Y1 = Y0 + (int32)R.H;
		double SumR = 0, SumG = 0, SumB = 0;
		int32 N = 0;
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			if (Y < 0 || Y >= MCAtlas().H) { continue; }
			const uint8* Row = GAtlasPixels.GetData() + (int64)Y * MCAtlas().W * 4;
			for (int32 X = X0; X < X1; ++X)
			{
				if (X < 0 || X >= MCAtlas().W) { continue; }
				const uint8* P = Row + X * 4;
				SumB += P[0]; SumG += P[1]; SumR += P[2];
				++N;
			}
		}
		const float InvN = N > 0 ? 1.0f / (float)N : 0.0f;
		GAtlasTileMeanLin[T][0] = N > 0 ? (float)(SumR * InvN / 255.0) : 0.5f;
		GAtlasTileMeanLin[T][1] = N > 0 ? (float)(SumG * InvN / 255.0) : 0.5f;
		GAtlasTileMeanLin[T][2] = N > 0 ? (float)(SumB * InvN / 255.0) : 0.5f;
	}
}

// Q387: per-tile cutout mask — filled by MCAtlasComputeCutouts BEFORE solidify wipes the
// alpha == 0 pixels, so the mask survives for the chain + the animation tick.
static TArray<bool> GAtlasTileCutout;

bool GMCAtlasTileIsCutout(uint16 Tile)
{
	return GAtlasTileCutout.IsValidIndex(Tile) && GAtlasTileCutout[Tile];
}

// TextureUtil.fillEmptyAreasWithDarkColor: the empty pixels take 3/4 of the darkest colour of the picture, alpha 0.
static void MCMipFillDark(TArray<uint8>& Px, int32 W, int32 H)
{
	int32 Darkest[3] = { 255, 255, 255 }, Min = MAX_int32;
	for (int32 X = 0; X < W; ++X) for (int32 Y = 0; Y < H; ++Y) { const uint8* P = &Px[(Y * W + X) * 4]; if (P[3] && P[0] + P[1] + P[2] < Min) { Min = P[0] + P[1] + P[2]; for (int32 c = 0; c < 3; ++c) Darkest[c] = P[c]; } }
	for (int32 i = 0; i < W * H; ++i) { uint8* P = &Px[i * 4]; if (!P[3]) for (int32 c = 0; c < 3; ++c) P[c] = (uint8)(3 * Darkest[c] / 4); }
}

// The game's own "texture" sections (textures/block/*.png.mcmeta of the 26.4 jar); a pack's picture brings its own or none.
static FMCMipLook MCMipLookOf(const FString& Name)
{
	const FString Path = MCAtlas_TexturePath(Name);
	if (const FString* T = GMCServerPackMeta.Find(Path))
	{
		FMCMipLook R; TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* S = nullptr;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*T), Root) || !Root || !Root->TryGetObjectField(TEXT("texture"), S)) return R;
		FString N; (*S)->TryGetStringField(TEXT("mipmap_strategy"), N); double B = 0; if ((*S)->TryGetNumberField(TEXT("alpha_cutoff_bias"), B)) R.Bias = (float)B;
		R.Strategy = N == TEXT("mean") ? EMCMipStrategy::Mean : N == TEXT("cutout") ? EMCMipStrategy::Cutout : N == TEXT("strict_cutout") ? EMCMipStrategy::StrictCutout : N == TEXT("dark_cutout") ? EMCMipStrategy::DarkCutout : EMCMipStrategy::Auto;
		return R;
	}
	if (GMCServerPackTextures.Contains(Path)) return FMCMipLook();
	static const TMap<FString, FMCMipLook> Own = []
	{
		TMap<FString, FMCMipLook> M; const auto Put = [&M](const TCHAR* List, EMCMipStrategy S, float B) { TArray<FString> N; FString(List).ParseIntoArray(N, TEXT(" ")); for (const FString& X : N) M.Add(TEXT("block/") + X, FMCMipLook{ S, B }); };
		Put(TEXT("acacia_leaves azalea_leaves birch_leaves cherry_leaves dark_oak_leaves flowering_azalea_leaves jungle_leaves mangrove_leaves mangrove_roots_side mangrove_roots_top oak_leaves orange_poplar_leaves pale_oak_leaves red_poplar_leaves spruce_leaves yellow_poplar_leaves"), EMCMipStrategy::DarkCutout, 0);
		Put(TEXT("allium amethyst_cluster azure_bluet blue_orchid brown_mushroom cactus_flower closed_eyeblossom cornflower crimson_fungus dandelion ice_crystal large_amethyst_bud lily_of_the_valley medium_amethyst_bud nether_sprouts open_eyeblossom orange_tulip oxeye_daisy pink_tulip poppy red_mushroom red_tulip small_amethyst_bud sweet_berry_bush_stage0 torchflower warped_fungus white_tulip wither_rose"), EMCMipStrategy::StrictCutout, 0);
		Put(TEXT("cactus_side cactus_top kelp kelp_plant tripwire"), EMCMipStrategy::Auto, 0.1f); Put(TEXT("glass redstone_dust_dot redstone_dust_line0 redstone_dust_line1 redstone_dust_overlay"), EMCMipStrategy::Mean, 0);
		return M;
	}();
	return Own.FindRef(Name);
}

// NativeImage.computeTransparency (S/m264/net/minecraft/client/image/NativeImage.java:490-505):
// hasTransparent = ANY pixel with alpha == 0 -> SpriteContents strategy AUTO resolves to CUTOUT
// (MipmapGenerator.java:99-101). Read from the PRE-solidify GAtlasPixels.
static void MCAtlasComputeCutouts()
{
	if (GAtlasPixels.Num() == 0) { return; }
	GAtlasTileCutout.SetNum(MCAtlas().Num()); GMCMipLooks.Reset();
	for (int32 T = 0; T < MCAtlas().Num(); ++T)
	{
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[T];
		if (const FMCMipLook Look = MCMipLookOf(MCAtlas().Names[T]); Look.Strategy != EMCMipStrategy::Auto || Look.Bias != 0) GMCMipLooks.Add(((int64)R.Y << 32) | (uint32)R.X, Look);
		bool bCut = false;
		for (int32 Y = (int32)R.Y; Y < (int32)R.Y + (int32)R.H && !bCut; ++Y)
		{
			if (Y < 0 || Y >= MCAtlas().H) { continue; }
			const uint8* Row = GAtlasPixels.GetData() + (int64)Y * MCAtlas().W * 4;
			for (int32 X = (int32)R.X; X < (int32)R.X + (int32)R.W; ++X)
			{
				if (X < 0 || X >= MCAtlas().W) { continue; }
				if (Row[X * 4 + 3] == 0) { bCut = true; break; }
			}
		}
		GAtlasTileCutout[T] = bCut;
	}
}

// MipmapGenerator.java:103-109: CUTOUT sprites solidify their mip0 before chaining (atlas names
// never start with "item/" — grep of MCBlockModels.generated.h GCBTextureNames found none — so
// :103's !startsWith("item/") gate passes for every cutout sprite; DARK_CUTOUT :107 unreachable).
// Applied persistently in GAtlasPixels so every level and the animation tick see the solidified source.
static void MCAtlasSolidifyCutouts()
{
	for (int32 T = 0; T < MCAtlas().Num(); ++T)
	{
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[T];
		const FMCMipLook* Look = GMCMipLooks.Find(((int64)R.Y << 32) | (uint32)R.X); const EMCMipStrategy How = Look ? Look->Strategy : EMCMipStrategy::Auto;
		if (!GAtlasTileCutout.IsValidIndex(T) || !GAtlasTileCutout[T] || How == EMCMipStrategy::Mean) { continue; }
		const int32 SW = (int32)R.W, SH = (int32)R.H;
		if (SW <= 0 || SH <= 0) { continue; }
		TArray<uint8> Rect;
		Rect.SetNumUninitialized(SW * SH * 4);
		for (int32 Y = 0; Y < SH; ++Y)
		{
			const int32 AY = (int32)R.Y + Y;
			if (AY < 0 || AY >= MCAtlas().H) { continue; }
			FMemory::Memcpy(Rect.GetData() + (int64)Y * SW * 4,
				GAtlasPixels.GetData() + ((int64)AY * MCAtlas().W + (int32)R.X) * 4, SW * 4);
		}
		if (How == EMCMipStrategy::DarkCutout) MCMipFillDark(Rect, SW, SH); else MCMipSolidifySprite(Rect, SW, SH);
		for (int32 Y = 0; Y < SH; ++Y)
		{
			const int32 AY = (int32)R.Y + Y;
			if (AY < 0 || AY >= MCAtlas().H) { continue; }
			FMemory::Memcpy(GAtlasPixels.GetData() + ((int64)AY * MCAtlas().W + (int32)R.X) * 4,
				Rect.GetData() + (int64)Y * SW * 4, SW * 4);
		}
	}
}

// The atlas as Java stitches it: level L = every sprite's own chain at (X>>L, Y>>L) with (16>>L) texels of edge-replicated padding
// (Stitcher.padding = 1 << mipLevel, TextureAtlasSprite), so filtering never reaches the neighbouring sprite. Top row first.
static void MCAtlasComputeLevelImages(int32 MipLevels, TArray<TArray<uint8>>& OutLevels)
{
	const int32 GW = MCAtlas().W, GH = MCAtlas().H;
	OutLevels.SetNum(MipLevels + 1);
	for (int32 L = 0; L <= MipLevels; ++L) OutLevels[L].SetNumZeroed((GW >> L) * (GH >> L) * 4);
	if (GAtlasPixels.Num() < GW * GH * 4) return;
	ParallelFor(MCAtlas().Num(), [&](int32 T) // sprites never share a texel
	{
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[T];
		TArray<TArray<uint8>> Spr;
		MCMipSpriteFromTopDown(GAtlasPixels, (int32)R.X, (int32)R.Y, (int32)R.W, (int32)R.H, GMCAtlasTileIsCutout((uint16)T), MipLevels, GW, Spr);
		for (int32 L = 0; L <= MipLevels; ++L)
		{
			const int32 LW = GW >> L, LH = GH >> L, NW = (int32)R.W >> L, NH = (int32)R.H >> L, Pad = (int32)GMCAtlas::GAtlasBleed >> L;
			if (NW <= 0 || NH <= 0 || Spr[L].Num() < NW * NH * 4) continue;
			for (int32 Y = -Pad; Y < NH + Pad; ++Y) for (int32 X = -Pad; X < NW + Pad; ++X)
			{
				const int32 DX = ((int32)R.X >> L) + X, DY = ((int32)R.Y >> L) + Y;
				if (DX < 0 || DY < 0 || DX >= LW || DY >= LH) continue;
				FMemory::Memcpy(&OutLevels[L][(DY * LW + DX) * 4], &Spr[L][(FMath::Clamp(Y, 0, NH - 1) * NW + FMath::Clamp(X, 0, NW - 1)) * 4], 4);
			}
		}
	});
}

static int32 GAtlasVersion = 0; // counts every change of the atlas pixels or levels
int32 MCAtlasVersion() { return GAtlasVersion; }
static int32 MCAtlasMipOption() // Options.java:426-427, lowered by the smallest or oddest sprite (SpriteLoader.stitch: Integer.lowestOneBit of the frame's width and height)
{
	int32 Max = FMath::Clamp((int32)GMCOptions.Get(TEXT("mipmapLevels")), 0, 4); if (!GMCServerPackTextures.Num()) return Max; // the game's own sprites allow all four
	const FMCAtlasLayout& L = MCAtlas(); uint32 Low = 1u << Max;
	for (int32 i = 0; i < L.Num(); ++i) if (GMCServerPackTextures.Contains(MCAtlas_TexturePath(L.Names[i]))) { const uint32 W = L.Anims[i].FrameW ? L.Anims[i].FrameW : L.Rects[i].W, H = L.Anims[i].FrameH ? L.Anims[i].FrameH : L.Rects[i].H; if (W && H) Low = FMath::Min3(Low, W & (0u - W), H & (0u - H)); }
	return FMath::Min(Max, (int32)FMath::FloorLog2(FMath::Max(1u, Low)));
}

// Puts the current pixels with levels 0..mipmapLevels into the texture. The same texture object is kept, so every material that shows
// it follows (materials read it through its texture reference).
static void MCAtlasFillTexture(UTexture2D* Tex)
{
	++GAtlasVersion;
	TArray<TArray<uint8>> Levels; MCAtlasComputeLevelImages(MCAtlasMipOption(), Levels);
	FlushRenderingCommands(); Tex->ReleaseResource();
	FTexturePlatformData* PD = Tex->GetPlatformData(); PD->Mips.Empty(); PD->SizeX = MCAtlas().W; PD->SizeY = MCAtlas().H;
	for (int32 L = 0; L < Levels.Num(); ++L)
	{
		const int32 LW = (int32)MCAtlas().W >> L, LH = (int32)MCAtlas().H >> L, RowBytes = LW * 4;
		FTexture2DMipMap* M = new FTexture2DMipMap(LW, LH, 1); PD->Mips.Add(M);
		M->BulkData.Lock(LOCK_READ_WRITE); uint8* D = (uint8*)M->BulkData.Realloc((int64)LH * RowBytes);
		for (int32 Y = 0; Y < LH; ++Y) FMemory::Memcpy(D + (int64)(LH - 1 - Y) * RowBytes, &Levels[L][Y * RowBytes], RowBytes); // stored bottom row first: V = 0 is the image's last row
		M->BulkData.Unlock();
	}
	Tex->UpdateResource(); MCMat::Drop(Tex); // 21 MB
}

// Q265: GAtlasPixels = pristine atlas + every pack block texture at its place in the current layout (MCAtlas_Restitch gives it its own size).
static void MCAtlasApplyOverrides()
{
	if (GAtlasOriginalPixels.Num() == 0) return;
	const FMCAtlasLayout& L = MCAtlas(); GAtlasPixels.Reset(); GAtlasPixels.SetNumZeroed((int64)L.W * L.H * 4);
	ParallelFor(L.Num(), [&L](int32 T)
	{
		const GMCAtlas::FCAtlasRect& R = L.Rects[T]; const FMCGPackTexture* P = GMCServerPackTextures.Find(MCAtlas_TexturePath(L.Names[T])); if (P && P->BGRA.Num() < P->W * P->H * 4) P = nullptr;
		const bool bOwn = T < (int32)GMCAtlas::GAtlasNumTextures; const GMCAtlas::FCAtlasRect Q = bOwn ? GMCAtlas::GAtlasRects[T] : GMCAtlas::FCAtlasRect{ 0, 0, 16, 16 }; const int32 SW = P ? P->W : (int32)Q.W, SH = P ? P->H : (int32)Q.H;
		for (int32 Y = 0; Y < (int32)R.H; ++Y)
		{
			uint8* D = &GAtlasPixels[((int64)(R.Y + Y) * L.W + R.X) * 4]; const int32 SY = Y * SH / (int32)R.H;
			for (int32 X = 0; X < (int32)R.W; ++X, D += 4)
			{
				const int32 SX = X * SW / (int32)R.W;
				if (P) FMemory::Memcpy(D, &P->BGRA[((int64)SY * SW + SX) * 4], 4); else if (bOwn) FMemory::Memcpy(D, &GAtlasOriginalPixels[((int64)(Q.Y + SY) * GMCAtlas::GAtlasWidth + Q.X + SX) * 4], 4);
				else { const bool bPink = (SX < 8) != (SY < 8); D[0] = bPink ? 248 : 0; D[1] = 0; D[2] = bPink ? 248 : 0; D[3] = 255; } // MissingTextureAtlasSprite
			}
		}
	});
}

// SpriteContents.computeTransparency over a part (0..1) of the picture, all frames of an animated one: 0 none, 1 holes, 2 half see-through. From the pictures themselves, before any preparation.
int32 MCAtlas_Transparency(int32 T, float U0, float V0, float U1, float V1)
{
	const FMCAtlasLayout& L = MCAtlas(); if (T < 0 || T >= L.Num()) return 0; const FMCGPackTexture* P = GMCServerPackTextures.Find(MCAtlas_TexturePath(L.Names[T])); if (!P && T >= (int32)GMCAtlas::GAtlasNumTextures) return 0;
	const GMCAtlas::FCAtlasAnim& A = L.Anims[T]; const GMCAtlas::FCAtlasRect Q = P ? GMCAtlas::FCAtlasRect{ 0, 0, (uint32)P->W, (uint32)P->H } : GMCAtlas::GAtlasRects[T]; const TArray<uint8>& Px = P ? P->BGRA : GAtlasOriginalAlpha; const int32 Step = P ? 4 : 1, First = P ? 3 : 0, Stride = P ? P->W : (int32)GMCAtlas::GAtlasWidth;
	if (Px.Num() < 4) return 0; const int32 FW = A.FrameW ? A.FrameW : Q.W, FH = A.FrameH ? A.FrameH : Q.H, Cols = FMath::Max(1, (int32)Q.W / FW); bool bHole = false; if (U0 > U1) Swap(U0, U1); if (V0 > V1) Swap(V0, V1);
	const int32 X0 = FMath::Clamp(FMath::FloorToInt32(U0 * FW), 0, FW), X1 = FMath::Clamp(FMath::CeilToInt32(U1 * FW), 0, FW), Y0 = FMath::Clamp(FMath::FloorToInt32(V0 * FH), 0, FH), Y1 = FMath::Clamp(FMath::CeilToInt32(V1 * FH), 0, FH);
	for (int32 f = 0; f < FMath::Max<int32>(1, A.FrameCount); ++f)
	{
		const int32 S = A.FrameCount ? L.Frames[A.FramesStart + f].StripIndex : 0, OX = Q.X + S % Cols * FW, OY = Q.Y + S / Cols * FH;
		for (int32 Y = Y0; Y < Y1; ++Y) for (int32 X = X0; X < X1; ++X) { const uint8 C = Px[((int64)(OY + Y) * Stride + OX + X) * Step + First]; if (C == 0) bHole = true; else if (C != 255) return 2; }
	}
	return bHole ? 1 : 0;
}

// Pristine pixels + pack overrides, then the preparation MipmapGenerator does for sprites with holes when there are levels.
static void MCAtlasPreparePixels()
{
	MCAtlasApplyOverrides();
	MCAtlasRecomputeMeans(); // before solidify: the mesher's vertex colours divide by these, whatever the option says
	MCAtlasComputeCutouts();
	if (MCAtlasMipOption() > 0) MCAtlasSolidifyCutouts();
}

void MCRebuildBlockAtlas()
{
	if (!GBlockAtlasTex || !MCAtlasOriginal()) return; // not loaded yet: MCLoadBlockAtlas reads the option and the overrides itself
	MCAtlasPreparePixels(); MCAtlasOriginalDone();
	MCAtlasFillTexture(GBlockAtlasTex);
	UE_LOG(LogMCUnreal, Log, TEXT("BLOCK_ATLAS rebuilt: %d levels, %d pack textures"), GBlockAtlasTex->GetPlatformData()->Mips.Num(), GMCServerPackTextures.Num());
}

void MCApplyPackAtlasOverrides() { MCRebuildBlockAtlas(); }

UTexture2D* MCLoadBlockAtlas()
{ MC_MEM("Textures");
	if (GBlockAtlasTex) return GBlockAtlasTex;
	if (!MCAtlasOriginal()) return nullptr;
	MCAtlasPreparePixels(); MCAtlasOriginalDone();
	UTexture2D* Tex = UTexture2D::CreateTransient(MCAtlas().W, MCAtlas().H, PF_B8G8R8A8, TEXT("MCBlockAtlas"));
	MCApplyTexProps(Tex, /*bEotf=*/true); // raw bytes: the shader works on byte / 255
#if WITH_EDITORONLY_DATA
	Tex->MipGenSettings = TMGS_LeaveExistingMips;
#endif
	Tex->Filter = TF_Trilinear; // LevelRenderer.java:488: min, mag and level filter LINEAR; sampleNearest() in the shader keeps the pixels sharp
	GBlockAtlasTex = Tex;
	MCAtlasFillTexture(Tex);
	UE_LOG(LogMCUnreal, Log, TEXT("BLOCK_ATLAS loaded %dx%d, %d levels"), Tex->GetSizeX(), Tex->GetSizeY(), Tex->GetPlatformData()->Mips.Num());
	return Tex;
}

// ---------------------------------------------------------------- T1 probe quads

static bool GTexQuadsSpawned = false;
// TEXA4 run45: keep the probe material rooted + queryable so the shot scheduler can log its
// compile state at capture time (run43/44 quads were absent from MC_TEXQUADS; async shader
// compile / static-mesh render-data readiness are the two suspects).
static TObjectPtr<UMaterial> GTexProbeMat;
// TEXA4 run46: the 4 baked probe textures live alongside the material so the prewarm (t>=2) and
// the quad spawn (t=109) share one bake. Empty until MCBakeTexProbeMat runs.
static TArray<TObjectPtr<UTexture2D>> GTexProbeTexs;

bool MCTexProbeMatReady()
{
	if (!GTexProbeMat)
	{
		return false;
	}
	if (GTexProbeMat->IsComplete())
	{
		return true;
	}
	// TEXA4 Step 0 ready-wait: UMaterial::IsComplete() (Material.cpp:2862-2885) gates on
	// FMaterialResource::IsGameThreadShaderMapComplete() (MaterialShared.h:2854, set from
	// FMaterialShaderMap::IsComplete MaterialShader.cpp:3553) per compiled feature level, and
	// for transient runtime materials in -game it stays 0 even when the material RENDERS
	// correctly (run51: MC_SolidMat IsComplete=0 yet chunks render correct emissive colors;
	// MCTexProbeMat IsComplete=0 a full 145s after prewarm, CompilingOrHadError=0). Task-card
	// sanctioned proxy signal: the GMax render resource + its game-thread shader map exist and
	// no compile is in flight or errored — i.e. the same state MC_SolidMat renders in.
	FMaterialResource* Res = GTexProbeMat->GetMaterialResource(GMaxRHIShaderPlatform);
	return Res != nullptr
		&& Res->GetGameThreadShaderMap() != nullptr
		&& !GTexProbeMat->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform);
}

// Defined below MCSpawnTexQuads' old home; forward-declared so MCBakeTexProbeMat (prewarm,
// defined first) can call it.
static void MCBakeProbeTex(uint8* Out, int32 W, int32 H, uint8 R, uint8 G, uint8 B);

// TEXA4 run46: bake MCTexProbeMat + the 4 probe textures on demand (idempotent). MCWorldManager
// calls this at t>=2 via MCPrewarmTexProbeMat so the cold async shader permutation compile
// (run45 log: "TEXA4 matcompile MCTexProbeMat: IsComplete=0 ... Tex=Texture2D_7" at spawn,
// MCTexProbeMatReady=0 at the t=113 shot) finishes ~107s before the quad spawn instead of 4s.
static UMaterial* MCBakeTexProbeMat()
{
#if WITH_EDITOR
	if (GTexProbeMat)
	{
		return GTexProbeMat;
	}
	// One base material: unlit, Emissive = Mul(Tex RGB, VertexColor RGB). Same runtime-compile
	// pattern as MCChunkActor::MakeBlockMaterial (PreEditChange + PostEditChangeProperty).
	// TEXA4 run51 rewire: the old wiring (BLEND_Opaque, Emissive<-TexParam direct, no BaseColor,
	// no OpacityMask) was the ONLY runtime material outside the proven combo and rendered the
	// uncompiled smooth-dark-red fallback in -game: run50 log "TEXA4 matcompile MCTexProbeMat:
	// IsComplete=0 ... prewarm=1" then "MCTexProbeMatReady=0 at t=147" and the one visible probe
	// quad pixel mean (5,2,2) = the run-41 fallback signature. Every material that DOES render in
	// -game (MC_SolidMat chunks, P2MatCube, pig entity mat) is BLEND_Masked with Mul(Tex[0],VC[0])
	// into Emissive (MCChunkActor.cpp:82-163). Mirror it exactly; quads carry FColor::White vertex
	// colors so Mul(Tex,VC) == Tex RGB.
	UMaterial* BaseMat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MCTexProbeMat")));
	BaseMat->MaterialDomain = MD_Surface;
	BaseMat->SetShadingModel(MSM_Unlit);
	BaseMat->TwoSided = true;
	BaseMat->BlendMode = BLEND_Masked;
	BaseMat->OpacityMaskClipValue = 0.5f;
	UMaterialExpressionTextureSampleParameter2D* TexParam = NewObject<UMaterialExpressionTextureSampleParameter2D>(BaseMat);
	TexParam->ParameterName = TEXT("Tex");
	// TEXA4 run42: the parameter node's Texture must be non-null AND sampler-type-consistent at
	// compile time (MaterialExpressions.cpp:4044-4055: TextureIsValid + VerifySamplerType run in
	// Compile). Run-41 compiled with Texture==null -> compile failed -> dark-red fallback quads.
	// Bake the 4 probe textures FIRST and bind one so the node has a valid SRGB=1 texture; the
	// probe textures are bEotf=false (SRGB=1) so the default SAMPLERTYPE_Color sampler matches.
	GTexProbeTexs.SetNum(4);
	{
		// Probe colors: A=magenta B=yellow C=cyan D=orange.
		static const struct { uint8 R, G, B; } ProbeColors[4] = { {255,0,255}, {255,255,0}, {0,255,255}, {255,128,0} };
		for (int32 i = 0; i < 4; ++i)
		{
			const EMCVecTexPath Path = static_cast<EMCVecTexPath>(i);
			TArray<uint8> Raw;
			Raw.SetNumZeroed(64 * 64 * 4);
			MCBakeProbeTex(Raw.GetData(), 64, 64, ProbeColors[i].R, ProbeColors[i].G, ProbeColors[i].B);
			TArray<uint8> Png;
			const bool bHasPng = MCEncodeBGRAtoPNG(Raw.GetData(), 64, 64, Png);
			// TEXA4 run52: bEotf=true (SRGB=0, bytes stored as linear) = the EXACT proven atlas
			// combo (MCChunkActor.cpp:94 dynamic sampler -> SAMPLERTYPE_LinearColor). run51 showed
			// SRGB=1 + SAMPLERTYPE_Color samples BLACK in the -game runtime compile: the masked
			// Mul(Tex,VC) quads rendered black-on-black (invisible vs the black void) while every
			// working runtime texture (atlas SRGB=0 + LinearColor) samples fine. Probe bytes are
			// raw sRGB-valued (magenta 255,0,255 etc.) and now interpreted as linear directly, so
			// Emissive=Mul(Tex,whiteVC) outputs them 1:1 (SLATE) / gamma-round-trips (RT).
			GTexProbeTexs[i] = MCCreateTextureFromBGRA(*FString::Printf(TEXT("Probe%c"), TEXT('A') + i), Path,
				Raw.GetData(), 64, 64, /*bEotf=*/true, bHasPng ? &Png : nullptr);
		}
	}
	TexParam->Texture = GTexProbeTexs[0];
	// TEXA4 run51: dynamic sampler type, the MCChunkActor.cpp:94 proven pattern (run-42 root cause:
	// hardcoded sampler vs texture SRGB mismatch fails SM6 validation -> dark-red fallback).
	TexParam->SamplerType = (GTexProbeTexs[0] && GTexProbeTexs[0]->SRGB) ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor;
	// run51: full MakeBlockMaterial node set (VC, Mul(Tex[0],VC[0]), ComponentMask(Tex[4]), Constant
	// 1.0 mask) so the probe material is permutation-identical to the proven MC_SolidMat combo.
	UMaterialExpressionVertexColor* VC = NewObject<UMaterialExpressionVertexColor>(BaseMat);
	UMaterialExpressionMultiply* Mul = NewObject<UMaterialExpressionMultiply>(BaseMat);
	Mul->A.Expression = TexParam; Mul->A.OutputIndex = 0; // RGB float3
	Mul->B.Expression = VC; Mul->B.OutputIndex = 0; // RGB float3
	UMaterialExpressionComponentMask* Alpha = NewObject<UMaterialExpressionComponentMask>(BaseMat);
	Alpha->Input.Expression = TexParam; Alpha->Input.OutputIndex = 4; // A
	Alpha->R = 0; Alpha->G = 0; Alpha->B = 0; Alpha->A = 1;
	UMaterialExpressionConstant* Opq = NewObject<UMaterialExpressionConstant>(BaseMat);
	Opq->R = 1.0f;
	UMaterialEditorOnlyData* EditorOnly = BaseMat->GetEditorOnlyData();
	EditorOnly->ExpressionCollection.AddExpression(TexParam);
	EditorOnly->ExpressionCollection.AddExpression(VC);
	EditorOnly->ExpressionCollection.AddExpression(Mul);
	EditorOnly->ExpressionCollection.AddExpression(Alpha);
	EditorOnly->ExpressionCollection.AddExpression(Opq);
	if (FExpressionInput* Base = BaseMat->GetExpressionInputForProperty(MP_BaseColor))
	{
		Base->Expression = static_cast<UMaterialExpression*>(Mul);
		Base->OutputIndex = 0;
	}
	if (FExpressionInput* Op = BaseMat->GetExpressionInputForProperty(MP_OpacityMask))
	{
		Op->Expression = static_cast<UMaterialExpression*>(Opq);
		Op->OutputIndex = 0;
	}
	if (FExpressionInput* Em = BaseMat->GetExpressionInputForProperty(MP_EmissiveColor))
	{
		Em->Expression = static_cast<UMaterialExpression*>(Mul);
		Em->OutputIndex = 0; // Mul: product (run-40 lesson: MSM_Unlit final color == Emissive ONLY)
	}
	// run51: CPU-side proof the baked bytes are on the texture (not just "tex=ok"): lock mip0 and
	// dump the base-field pixel (5,5) and the checker pixel (32,32) per probe, plus SRGB.
	for (int32 i = 0; i < GTexProbeTexs.Num(); ++i)
	{
		UTexture2D* T = GTexProbeTexs[i];
		if (!T) { UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 probeTex %c: NULL"), TEXT('A') + i); continue; }
		uint8 B55[4] = {255,255,255,255}, B32[4] = {255,255,255,255};
		if (T->GetPlatformData() && T->GetPlatformData()->Mips.Num() > 0)
		{
			FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
			const void* D = Mip.BulkData.Lock(LOCK_READ_ONLY);
			if (D)
			{
				const uint8* Base8 = static_cast<const uint8*>(D);
				// PERF PENDING MERGE 1c: clamp both reads to the locked mip-0 size — a short
				// BulkData (path D async compile) made (32,32) read past the end (stompmalloc).
				const int32 Sz = (int32)Mip.BulkData.GetBulkDataSize();
				if (Sz >= (5 * 64 + 5 + 1) * 4)
				{
					FMemory::Memcpy(B55, Base8 + (5 * 64 + 5) * 4, 4);
				}
				if (Sz >= (32 * 64 + 32 + 1) * 4)
				{
					FMemory::Memcpy(B32, Base8 + (32 * 64 + 32) * 4, 4);
				}
				Mip.BulkData.Unlock();
			}
		}
		UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 probeTex %c path=%d SRGB=%d bytes(5,5)=(B,G,R,A)=(%d,%d,%d,%d) bytes(32,32)=(%d,%d,%d,%d)"),
			TEXT('A') + i, i, T->SRGB, B55[0], B55[1], B55[2], B55[3], B32[0], B32[1], B32[2], B32[3]);
	}
	BaseMat->PreEditChange(nullptr);
	FPropertyChangedEvent MatEv(nullptr);
	BaseMat->PostEditChangeProperty(MatEv); // compiles shaders (editor build has the shader compiler)
	GTexProbeMat = BaseMat;
	// TEXA4 run46 crash fix (run46 15:01:22 AV in UMaterialInstanceDynamic::Create at
	// MCTextureUtil.cpp:595, called from MCSpawnTexQuads): a static TObjectPtr/UObject* is INVISIBLE
	// to GC — same class of bug as the run39 material-cache AV documented in
	// MCUnrealPlayerController.cpp:761-769. The prewarm bakes at t=2 but the quads spawn at t=109;
	// a GC pass in between collected the transient-package material and left GTexProbeMat dangling.
	// AddToRoot keeps the material + the 4 probe textures alive for the process lifetime.
	BaseMat->AddToRoot();
	for (UTexture2D* T46 : GTexProbeTexs)
	{
		if (T46) { T46->AddToRoot(); }
	}
	UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 matcompile MCTexProbeMat: IsComplete=%d CompilingOrHadError(GMax)=%d Tex=%s SamplerType=%d prewarm=%d"),
		BaseMat->IsComplete() ? 1 : 0,
		BaseMat->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform) ? 1 : 0,
		TexParam->Texture ? *TexParam->Texture->GetName() : TEXT("null"),
		(int32)TexParam->SamplerType,
		GTexProbeTexs.Num() > 0 && GTexProbeTexs[0] != nullptr ? 1 : 0);
	return BaseMat;
#else
	return nullptr; // a test of long ago
#endif
}

void MCPrewarmTexProbeMat()
{
	MCBakeTexProbeMat();
}

// Synthetic 64x64 probe: base color field + 32x32 B/W checker (8px cells) centered at 16..47.
static void MCBakeProbeTex(uint8* Out, int32 W, int32 H, uint8 R, uint8 G, uint8 B)
{
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			uint8 oR = R, oG = G, oB = B;
			if (X >= 16 && X < 48 && Y >= 16 && Y < 48)
			{
				const bool bBlack = (((X - 16) / 8) + ((Y - 16) / 8)) % 2 == 0;
				oR = oG = oB = bBlack ? 0 : 255;
			}
			uint8* P = Out + (Y * W + X) * 4;
			P[0] = oB; P[1] = oG; P[2] = oR; P[3] = 255; // BGRA
		}
	}
}

int32 MCSpawnTexQuads(UWorld* World, APlayerController* PC)
{
	if (GTexQuadsSpawned || !World || !PC)
	{
		return 0;
	}
	GTexQuadsSpawned = true;

	// Anchor to the PLAYER CAMERA (run40 lesson: pawn+control-rotation anchoring mis-framed the
	// quads because the camera cache lags a pawn slam; the offscreen export's CalcSceneView uses
	// the camera-cache pose, and MCWorldManager's spot shots read the same camera manager).
	FVector Eye = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	if (const APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
	{
		Eye = CamMgr->GetCameraLocation();
		CamRot = CamMgr->GetCameraRotation();
	}
	else if (const APawn* Pawn = PC->GetPawn())
	{
		Eye = Pawn->GetActorLocation() + FVector(0, 0, 162); // MC camera offset (Eye=McY+1.62)
		CamRot = PC->GetControlRotation();
	}
	else
	{
		GTexQuadsSpawned = false;
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 quads: no camera manager or pawn at spawn time"));
		return 0;
	}
	const FVector F = CamRot.Vector();
	const FVector Right = F.Cross(FVector::UpVector).GetSafeNormal();
	UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 quads: anchored to camera Eye=(%.0f, %.0f, %.0f) Rot=(p=%.1f y=%.1f r=%.1f)"),
		Eye.X, Eye.Y, Eye.Z, CamRot.Pitch, CamRot.Yaw, CamRot.Roll);

	// TEXA4 run46: the material + 4 probe textures are baked by MCBakeTexProbeMat, which MCWorldManager
	// prewarms at t>=2 (MCPrewarmTexProbeMat) so the cold async shader compile finishes ~107s before
	// this t=109 spawn. Idempotent: reuses GTexProbeMat/GTexProbeTexs when the prewarm already ran.
	UMaterial* BaseMat = MCBakeTexProbeMat();

	// TEXA4 run48: quads are UProceduralMeshComponent now, not AStaticMeshActor+Plane. Run47
	// evidence: the static-mesh quads appeared in NEITHER shot path (offscreen RT MC_TEXQUADS nor
	// viewport): bounds=(0,0,0)/(0,0,0) at spawn, /Engine/BasicShapes/Plane render-data readiness
	// is suspect in -game (the debug cubes at Z 6064 are buried 6 blocks under the y67 plain, so
	// they are not a counter-example). Chunks prove UProceduralMeshComponent + a runtime-compiled
	// material (MC_SolidMat, also IsComplete=0) renders reliably, so replicate that exact path:
	// 300uu quad (the old 3x-baked 100uu plane), local XY plane, +Z normal, white VC, UV0 0..1.

	for (int32 i = 0; i < 4; ++i)
	{
		// run42/run46: textures baked by MCBakeTexProbeMat (prewarmed at t>=2, before the compile).
		const EMCVecTexPath Path = static_cast<EMCVecTexPath>(i);
		UTexture2D* Tex = GTexProbeTexs.IsValidIndex(i) ? GTexProbeTexs[i] : nullptr;

		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, nullptr);
		if (Tex && MID)
		{
			MID->SetTextureParameterValue(TEXT("Tex"), Tex);
		}

		const FVector QuadCenter = Eye + F * 800.0 + Right * (-525.0 + i * 350.0);
		// Orient: Z=normalize(Eye-Center), X=normalize(cross(WorldUp,Z)), Y=cross(Z,X).
		// TEXA4 run49 ROOT CAUSE #1 of the invisible quads (runs 43-48, every shot path): UE uses
		// the ROW-vector convention P_world = P_local * M, so the basis axes must be the matrix
		// ROWS. Run48 had them as columns — rows (X.X,Y.X,Z.X)/(X.Y,Y.Y,Z.Y)/(X.Z,Y.Z,Z.Z) — which
		// maps local (0,0,1) (the quad normal) to (X.Z,Y.Z,Z.Z). At the anchor camera (yaw 180
		// looking WEST, F=(-0.985,0,-0.174) at pitch -10): Z=(0.985,0,0.174), X=Up×Z=(0,1,0),
		// Y=Z×X=(-0.174,0,0.985). The column-row matrix sent the normal to (X.Z,Y.Z,Z.Z)
		// =(0.174,0,0.985) ≈ +Z (UP) -> the 300uu quad lay FLAT like a floor tile while the camera
		// looked west along it: edge-on, zero projected area, invisible in RT and SLATE alike
		// despite pmd=1/vis=1. ProjectWorldLocationToScreen(QuadCenter) was unaffected
		// (orientation-independent), which is why the log always showed sane screen coords.
		// Fix: axes as rows. ROOT CAUSE #2 (run49 log): the t=113 shot fired AFTER the t=112
		// teleport to the GRASSPROBE spot — viewPose=(-47800,-26900,7164) p=-89 y=0, i.e. the
		// camera was 2200uu west of the anchor and looking straight down. MCWorldManager now
		// spawns at t>=145 / shoots at t>=147, inside the race-free post-PIG stable window.
		const FVector Z = (Eye - QuadCenter).GetSafeNormal();
		const FVector X = FVector::UpVector.Cross(Z).GetSafeNormal();
		const FVector Y = Z.Cross(X);
		const FMatrix M(
			FPlane(X.X, X.Y, X.Z, 0),
			FPlane(Y.X, Y.Y, Y.Z, 0),
			FPlane(Z.X, Z.Y, Z.Z, 0),
			FPlane(QuadCenter.X, QuadCenter.Y, QuadCenter.Z, 1));
		// Spawn directly at the final transform (run49: SetActorTransform after spawn still left
		// QComp->Bounds.Origin=(0,0,0) at the log read — registering the PMC with the root already
		// at QuadCenter makes CreateMeshSection's UpdateBounds world-correct immediately).
		// The templated UWorld::SpawnActor<T> overload takes (FVector, FRotator); FTransform::
		// Rotator() extracts the rotation from the basis matrix.
		const FTransform QuadTF(M);
		AActor* Actor = World->SpawnActor<AActor>(QuadCenter, QuadTF.Rotator());
		UProceduralMeshComponent* QComp = Actor
			? NewObject<UProceduralMeshComponent>(Actor, *FString::Printf(TEXT("QuadMesh%d49"), i))
			: nullptr;
		if (Actor && QComp && MID)
		{
			QComp->RegisterComponent();
			// 300uu quad in local XY, +Z normal (matches the old run45/46 basis: local +Z faces
			// the camera; TwoSided=true on MCTexProbeMat makes winding moot).
			const TArray<FVector> Positions = {
				FVector(-150.0, -150.0, 0.0), FVector(150.0, -150.0, 0.0),
				FVector(150.0, 150.0, 0.0), FVector(-150.0, 150.0, 0.0) };
			const TArray<int32> Tris = { 0, 1, 2, 0, 2, 3 };
			const TArray<FVector> Normals = { FVector::UpVector, FVector::UpVector, FVector::UpVector, FVector::UpVector };
			const TArray<FVector2D> UV0 = { FVector2D(0.0, 0.0), FVector2D(1.0, 0.0), FVector2D(1.0, 1.0), FVector2D(0.0, 1.0) };
			const TArray<FColor> Colors = { FColor::White, FColor::White, FColor::White, FColor::White };
			QComp->CreateMeshSection(0, Positions, Tris, Normals, UV0, Colors, TArray<FProcMeshTangent>(), false);
			QComp->SetMaterial(0, MID);
			FVector2D Scr;
			PC->ProjectWorldLocationToScreen(QuadCenter, Scr, true);
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 quads: %c path=%s center=(%.0f,%.0f,%.0f) screen=(%.0f,%.0f) tex=%s vis=%d mat=%s bounds=(%.0f,%.0f,%.0f)/(%.0f,%.0f,%.0f) matcomplete=%d pmd=%d"),
				TEXT('A') + i, MCVecTexPathName(Path), QuadCenter.X, QuadCenter.Y, QuadCenter.Z,
				Scr.X, Scr.Y, Tex ? TEXT("ok") : TEXT("NULL"),
				QComp->IsVisible() ? 1 : 0,
				(QComp->GetMaterial(0) ? *QComp->GetMaterial(0)->GetName() : TEXT("null")),
				QComp->Bounds.Origin.X, QComp->Bounds.Origin.Y, QComp->Bounds.Origin.Z,
				QComp->Bounds.BoxExtent.X, QComp->Bounds.BoxExtent.Y, QComp->Bounds.BoxExtent.Z,
				GTexProbeMat != nullptr && GTexProbeMat->IsComplete() ? 1 : 0,
				QComp->GetMaterials().Num() > 0 ? 1 : 0);
		}
	}
	UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 quads: spawned 4 probe quads; MC_TEXQUADS shot follows"));
	return 4;
}

// ---------------------------------------------------------------- offscreen RT shot (T1/T3/T4 gates)

// Replicates the proven MCWorldManager.cpp:907-1026 offscreen RT pattern exactly: rooted
// persistent RT2D (recreated if the resource goes null), EyeAdaptation showflag off (= exposure
// 1.0 regardless of PPV, run-21 evidence), CalcSceneView via the bound LocalPlayer, PNG export
// to Saved/Screenshots/WindowsEditor/<ShotName>.png.
bool MCExportOffscreenShot(UWorld* World, const TCHAR* ShotName)
{
	if (!World || !ShotName)
	{
		return false;
	}
	UGameViewportClient* VPC = World->GetGameViewport();
	if (!VPC)
	{
		return false;
	}
	static UTextureRenderTarget2D* MCTexShotRT = nullptr;
	if (!MCTexShotRT || !MCTexShotRT->GameThread_GetRenderTargetResource())
	{
		if (MCTexShotRT)
		{
			MCTexShotRT->RemoveFromRoot();
		}
		MCTexShotRT = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), UTextureRenderTarget2D::StaticClass(), TEXT("MCTexShotRT"));
		MCTexShotRT->AddToRoot();
		// TEXA4 run55e: bLinear=true — same double-gamma fix as P2OffscreenRT (MCWorldManager.cpp
		// :1293 comment): sRGB RT re-encoded the gamma-only tonemap output, washing midtones up.
		MCTexShotRT->InitCustomFormat(1280, 720, PF_B8G8R8A8, /*bLinear=*/true);
		MCTexShotRT->UpdateResourceImmediate(true);
		FlushRenderingCommands();
	}
	FTextureRenderTargetResource* RTRes = MCTexShotRT ? MCTexShotRT->GameThread_GetRenderTargetResource() : nullptr;
	if (!RTRes)
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 shot %s: offscreen RT resource NULL"), ShotName);
		return false;
	}

	FEngineShowFlags SF(ESFIM_Game);
	// TEXA4 T3: Tonemapper showflag off -> gamma-only pow(scene*exposure, 1/2.2) tonemap pass
	// (PostProcessTonemap.cpp :147-152 FTonemapperGammaOnlyDim; UE 5.9 has no r.TonemapperFilm).
	// EyeAdaptation off -> fixed exposure 1.0 (GetEyeAdaptationFixedExposure :812-824, LuminanceMax=1.0).
	SF.SetTonemapper(false);
	// VIS4 JOB B gate: SF(ESFIM_Game) is built fresh from the preset, so a console ShowFlag.Fog 0
	// never reaches this path — and MCSkyRenderer spawns an ExponentialHeightFog in the scene
	// (MCSkyRenderer.cpp:38-39). Kill fog + volumetric fog here so colour-gate pixels are the
	// pure byte product at 2-9 block gate distances (no height-fog wash).
	SF.SetFog(false);
	FSceneViewFamilyContext VF2(FSceneViewFamily::ConstructionValues(RTRes, World->Scene, SF).SetRealtimeUpdate(true));
	VF2.EngineShowFlags.VolumetricFog = false;
	VF2.SetScreenPercentageInterface(new FLegacyScreenPercentageDriver(VF2, 1.0f));
	VF2.EngineShowFlags.EyeAdaptation = false; // exposure lock 1.0

	FVector VL2 = FVector::ZeroVector;
	FRotator VR2 = FRotator::ZeroRotator;
	FSceneView* V2 = nullptr;
	TArray<ULocalPlayer*> GPs = GEngine->GetGamePlayers(VPC);
	for (ULocalPlayer* LP2 : GPs)
	{
		if (LP2 && LP2->GetViewportClient() == VPC)
		{
			V2 = LP2->CalcSceneView(&VF2, VL2, VR2, VPC->Viewport, nullptr, INDEX_NONE);
			break;
		}
	}

	FCanvas RTCanvas(RTRes, nullptr, World, World->GetFeatureLevel(), FCanvas::CDM_DeferDrawing, 1.0f);
	RTCanvas.SetRenderTargetRect(FIntRect(0, 0, 1280, 720));
	GetRendererModule().BeginRenderingViewFamily(&RTCanvas, &VF2);
	RTCanvas.Flush_GameThread();
	FlushRenderingCommands();

	TArray<FColor> RTBits;
	// TEXA4 Step 0 crash guard (run51 crash trio, identical signature
	// Ensure condition failed: InRHITexture [D3D12RenderTarget.cpp Line 600]): RHIReadSurfaceData
	// ensures + zero-fills when the game-thread SRV handed to FRenderTarget::ReadPixels
	// (UnrealClient.cpp:62-80) is null. Null-check the SRV and skip with a log instead of
	// letting the ensure fire (ensures fire once per call site per process, then the editor
	// crash dialog kills the run at the next one).
	if (!RTRes->GetShaderResourceTexture().GetReference())
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 export skipped: no RHI resource for %s offscreen shot RT"), ShotName);
		return false;
	}
	RTRes->ReadPixels(RTBits, FReadSurfaceDataFlags(RCM_UNorm, CubeFace_MAX), FIntRect(0, 0, 1280, 720));
	if (RTBits.Num() != 1280 * 720)
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 shot %s: readback %d px (expected %d)"), ShotName, RTBits.Num(), 1280 * 720);
		return false;
	}
	// TEXA4 run55e: bLinear=true RT stores raw scene-linear color (same as P2OffscreenRT —
	// MCWorldManager.cpp :1360 comment). Software 1/2.2 gamma encode so the PNG byte-matches
	// the SLATE window path's single-gamma bytes.
	for (FColor& C : RTBits)
	{
		C.R = (uint8)FMath::Clamp(FMath::RoundToInt(255.0f * FMath::Pow(C.R / 255.0f, 1.0f / 2.2f)), 0, 255);
		C.G = (uint8)FMath::Clamp(FMath::RoundToInt(255.0f * FMath::Pow(C.G / 255.0f, 1.0f / 2.2f)), 0, 255);
		C.B = (uint8)FMath::Clamp(FMath::RoundToInt(255.0f * FMath::Pow(C.B / 255.0f, 1.0f / 2.2f)), 0, 255);
	}
	TArray64<uint8> PNGBytes;
	FImageUtils::PNGCompressImageArray(1280, 720,
		TArrayView64<const FColor>(RTBits.GetData(), RTBits.Num()), PNGBytes);
	if (PNGBytes.Num() == 0)
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 shot %s: PNGCompressImageArray failed"), ShotName);
		return false;
	}
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/WindowsEditor");
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString OutPath = Dir / FString::Printf(TEXT("%s.png"), ShotName);
	const bool bWrote = FFileHelper::SaveArrayToFile(PNGBytes, *OutPath);
	// Quick pixel census for the log: nonblack count + center pixel.
	int32 NonBlack = 0;
	for (const FColor& C : RTBits)
	{
		if (C.R != 0 || C.G != 0 || C.B != 0) { ++NonBlack; }
	}
	const FColor Center = RTBits[360 * 1280 + 640];
	// TEXA4 run49: log the scene-view pose CalcSceneView actually used (VL2/VR2 out-params) so the
	// quad-anchor pose (camera manager at spawn) can be compared against the shot pose in-log.
	UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 shot %s: %s bytes=%d nonblack=%d center=(%d,%d,%d,%d) view=%s viewPose=(%.0f,%.0f,%.0f) rot=(p=%.1f,y=%.1f,r=%.1f)"),
		ShotName, bWrote ? TEXT("saved") : TEXT("FAILED"), (int32)PNGBytes.Num(), NonBlack,
		Center.R, Center.G, Center.B, Center.A, V2 ? TEXT("ok") : TEXT("NULL"),
		VL2.X, VL2.Y, VL2.Z, VR2.Pitch, VR2.Yaw, VR2.Roll);
	return bWrote;
}