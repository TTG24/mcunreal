#include "Render/MCTextureUtil.h"
#include "Render/MCMips.h"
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
#include "Containers/Ticker.h"
#include "Async/Async.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "RHICommandList.h"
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
#include "Public/Generated/MCBlockModels.generated.h"
#include "Net/MCPackAtlas.h"     // MCPackSheets_Created
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Net/MCServerPacks.h"
#include "Async/ParallelFor.h"
#include "Player/MCOptions.h"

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
	if (!Wr.IsValid() || !Wr->SetRaw(BGRA, (int64)W * H * 4, W, H, ERGBFormat::BGRA, 8, W * 4))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 PNG encode: SetRaw failed (%dx%d)"), W, H);
		return false;
	}
	TArray64<uint8> Png64 = Wr->GetCompressed(0);
	OutPNG.Append(Png64.GetData(), Png64.Num());
	return OutPNG.Num() > 0;
}

static TMap<int64, FMCMipLook> GMCMipLooks;
static TArray<uint8> GAtlasPixels;

// ---------------------------------------------------------------- texture creation matrix

static void MCLogTexProbe(const TCHAR* Tag, EMCVecTexPath Path, const UTexture2D* Tex,
	const uint8* CPU0, int32 W, int32 H, int32 ProbeBytes)
{
	FString Pixels = TEXT("-");
	if (CPU0 && W > 0 && H > 0)
	{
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
	Tex->AddToRoot();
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
FMCMipLook MCAtlas_LookAt(int32 X, int32 Y) { return GMCMipLooks.FindRef(((int64)Y << 32) | (uint32)X); }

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

static TArray<bool> GAtlasTileCutout;

bool GMCAtlasTileIsCutout(uint16 Tile)
{
	return GAtlasTileCutout.IsValidIndex(Tile) && GAtlasTileCutout[Tile];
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
		R.How = N == TEXT("mean") ? FMCMipLook::Mean : N == TEXT("cutout") ? FMCMipLook::Cutout : N == TEXT("strict_cutout") ? FMCMipLook::Strict : N == TEXT("dark_cutout") ? FMCMipLook::Dark : FMCMipLook::Auto;
		return R;
	}
	if (GMCServerPackTextures.Contains(Path)) return FMCMipLook();
	static const TMap<FString, FMCMipLook> Own = []
	{
		TMap<FString, FMCMipLook> M; const auto Put = [&M](const TCHAR* List, FMCMipLook::EHow S, float B) { TArray<FString> N; FString(List).ParseIntoArray(N, TEXT(" ")); for (const FString& X : N) M.Add(TEXT("block/") + X, FMCMipLook{ S, B }); };
		Put(TEXT("acacia_leaves azalea_leaves birch_leaves cherry_leaves dark_oak_leaves flowering_azalea_leaves jungle_leaves mangrove_leaves mangrove_roots_side mangrove_roots_top oak_leaves orange_poplar_leaves pale_oak_leaves red_poplar_leaves spruce_leaves yellow_poplar_leaves"), FMCMipLook::Dark, 0);
		Put(TEXT("allium amethyst_cluster azure_bluet blue_orchid brown_mushroom cactus_flower closed_eyeblossom cornflower crimson_fungus dandelion ice_crystal large_amethyst_bud lily_of_the_valley medium_amethyst_bud nether_sprouts open_eyeblossom orange_tulip oxeye_daisy pink_tulip poppy red_mushroom red_tulip small_amethyst_bud sweet_berry_bush_stage0 torchflower warped_fungus white_tulip wither_rose"), FMCMipLook::Strict, 0);
		Put(TEXT("cactus_side cactus_top kelp kelp_plant tripwire"), FMCMipLook::Auto, 0.1f); Put(TEXT("glass redstone_dust_dot redstone_dust_line0 redstone_dust_line1 redstone_dust_overlay"), FMCMipLook::Mean, 0);
		return M;
	}();
	return Own.FindRef(Name);
}

static void MCAtlasComputeCutouts()
{
	if (GAtlasPixels.Num() == 0) { return; }
	GAtlasTileCutout.SetNum(MCAtlas().Num()); GMCMipLooks.Reset();
	for (int32 T = 0; T < MCAtlas().Num(); ++T)
	{
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[T];
		if (const FMCMipLook Look = MCMipLookOf(MCAtlas().Names[T]); Look.How != FMCMipLook::Auto || Look.Bias != 0) GMCMipLooks.Add(((int64)R.Y << 32) | (uint32)R.X, Look);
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

static void MCAtlasSolidifyCutouts()
{
	for (int32 T = 0; T < MCAtlas().Num(); ++T)
	{
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[T];
		const FMCMipLook* Look = GMCMipLooks.Find(((int64)R.Y << 32) | (uint32)R.X); const FMCMipLook::EHow How = Look ? Look->How : FMCMipLook::Auto;
		if (!GAtlasTileCutout.IsValidIndex(T) || !GAtlasTileCutout[T] || How == FMCMipLook::Mean) { continue; }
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
		if (How == FMCMipLook::Dark) MCMips_Shade(Rect, SW, SH); else MCMips_Spread(Rect, SW, SH);
		for (int32 Y = 0; Y < SH; ++Y)
		{
			const int32 AY = (int32)R.Y + Y;
			if (AY < 0 || AY >= MCAtlas().H) { continue; }
			FMemory::Memcpy(GAtlasPixels.GetData() + ((int64)AY * MCAtlas().W + (int32)R.X) * 4,
				Rect.GetData() + (int64)Y * SW * 4, SW * 4);
		}
	}
}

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
		MCMips_Make(GAtlasPixels, GW, FIntRect(R.X, R.Y, R.X + R.W, R.Y + R.H), GMCAtlasTileIsCutout((uint16)T), GMCMipLooks.FindRef(((int64)R.Y << 32) | (uint32)R.X), MipLevels, Spr);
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
static int32 MCAtlasMipOption()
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
	Tex->Filter = TF_Trilinear;
	GBlockAtlasTex = Tex;
	MCAtlasFillTexture(Tex);
	UE_LOG(LogMCUnreal, Log, TEXT("BLOCK_ATLAS loaded %dx%d, %d levels"), Tex->GetSizeX(), Tex->GetSizeY(), Tex->GetPlatformData()->Mips.Num());
	return Tex;
}

// ---------------------------------------------------------------- T1 probe quads

static bool GTexQuadsSpawned = false;
static TObjectPtr<UMaterial> GTexProbeMat;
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
	FMaterialResource* Res = GTexProbeMat->GetMaterialResource(GMaxRHIShaderPlatform);
	return Res != nullptr
		&& Res->GetGameThreadShaderMap() != nullptr
		&& !GTexProbeMat->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform);
}

// Defined below MCSpawnTexQuads' old home; forward-declared so MCBakeTexProbeMat (prewarm,
// defined first) can call it.
static void MCBakeProbeTex(uint8* Out, int32 W, int32 H, uint8 R, uint8 G, uint8 B);

static UMaterial* MCBakeTexProbeMat()
{
#if WITH_EDITOR
	if (GTexProbeMat)
	{
		return GTexProbeMat;
	}
	UMaterial* BaseMat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MCTexProbeMat")));
	BaseMat->MaterialDomain = MD_Surface;
	BaseMat->SetShadingModel(MSM_Unlit);
	BaseMat->TwoSided = true;
	BaseMat->BlendMode = BLEND_Masked;
	BaseMat->OpacityMaskClipValue = 0.5f;
	UMaterialExpressionTextureSampleParameter2D* TexParam = NewObject<UMaterialExpressionTextureSampleParameter2D>(BaseMat);
	TexParam->ParameterName = TEXT("Tex");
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
			GTexProbeTexs[i] = MCCreateTextureFromBGRA(*FString::Printf(TEXT("Probe%c"), TEXT('A') + i), Path,
				Raw.GetData(), 64, 64, /*bEotf=*/true, bHasPng ? &Png : nullptr);
		}
	}
	TexParam->Texture = GTexProbeTexs[0];
	TexParam->SamplerType = (GTexProbeTexs[0] && GTexProbeTexs[0]->SRGB) ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor;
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
		Em->OutputIndex = 0;
	}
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

	UMaterial* BaseMat = MCBakeTexProbeMat();

	for (int32 i = 0; i < 4; ++i)
	{
		const EMCVecTexPath Path = static_cast<EMCVecTexPath>(i);
		UTexture2D* Tex = GTexProbeTexs.IsValidIndex(i) ? GTexProbeTexs[i] : nullptr;

		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, nullptr);
		if (Tex && MID)
		{
			MID->SetTextureParameterValue(TEXT("Tex"), Tex);
		}

		const FVector QuadCenter = Eye + F * 800.0 + Right * (-525.0 + i * 350.0);
		const FVector Z = (Eye - QuadCenter).GetSafeNormal();
		const FVector X = FVector::UpVector.Cross(Z).GetSafeNormal();
		const FVector Y = Z.Cross(X);
		const FMatrix M(
			FPlane(X.X, X.Y, X.Z, 0),
			FPlane(Y.X, Y.Y, Y.Z, 0),
			FPlane(Z.X, Z.Y, Z.Z, 0),
			FPlane(QuadCenter.X, QuadCenter.Y, QuadCenter.Z, 1));
		const FTransform QuadTF(M);
		AActor* Actor = World->SpawnActor<AActor>(QuadCenter, QuadTF.Rotator());
		UProceduralMeshComponent* QComp = Actor
			? NewObject<UProceduralMeshComponent>(Actor, *FString::Printf(TEXT("QuadMesh%d49"), i))
			: nullptr;
		if (Actor && QComp && MID)
		{
			QComp->RegisterComponent();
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
	UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 shot %s: %s bytes=%d nonblack=%d center=(%d,%d,%d,%d) view=%s viewPose=(%.0f,%.0f,%.0f) rot=(p=%.1f,y=%.1f,r=%.1f)"),
		ShotName, bWrote ? TEXT("saved") : TEXT("FAILED"), (int32)PNGBytes.Num(), NonBlack,
		Center.R, Center.G, Center.B, Center.A, V2 ? TEXT("ok") : TEXT("NULL"),
		VL2.X, VL2.Y, VL2.Z, VR2.Pitch, VR2.Yaw, VR2.Roll);
	return bWrote;
}