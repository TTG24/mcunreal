// MCTextureUtil.h — TASK-TEXA4 T1: ONE working runtime UTexture2D creation path for -game.
//
// Root cause history: FImageUtils::ImportBufferAsTexture2D textures sampled BLACK in -game
// (P4 E1 bisect #4: pig rendered as a black silhouette point-blank despite CPU-side mip0
// verification; MCChunkActor.cpp run-28 MCAtlasMipProbe). The import internals
// (Engine/Source/Runtime/Engine/Private/ImageUtils.cpp CreateTexture2DFromImage) do
// CreateTransient + manual BulkData mip0 fill + UpdateResource with NO property setup and NO
// PostEditChange; MCChunkActor then set TC_EditorIcon/TMGS_SimpleAverage/NeverStream/TF_Trilinear
// AFTER the resource was already built, with PostEditChange only under WITH_EDITOR — the prime
// suspect for the black sampler (stale/empty RHI resource under the -game editor binary).
//
// This file wraps four candidate creation paths (enum EMCVecTexPath) so the test matrix can run
// in ONE -game session: each candidate gets a synthetic 64x64 probe quad in front of the spawn
// camera (MCSpawnTexQuads) and the offscreen RT export (MCExportOffscreenShot) records which
// candidates render their base color + checker. The winner is selected by cvar mc.tex.path
// (default A) and used by MCLoadBlockAtlas (T2) and the entity bake (T3).
//
// Color pipeline (T3, TEXA4 run41): the atlas texture is stored with SRGB=0 (bEotf=true) after a
// row flip, so the shader's tex value is exactly byte/255 (no hardware EOTF). Vertex colors are
// baked per-tile in the mesher: vcLin_c = clamp(EOTF(Tint_c) * Light_c * Shade * AO / TileMean_c,
// 0, 1) with TileMean_c = mean(byte_c)/255 of that tile (GMCAtlasGetTileMeanLin). Unlit emissive
// final = TexLin * VCLin = TileMean_c * vcLin_c; for a full-lit tinted face this lands the screen
// byte at OETF(EOTF(Tint)*Light*AO) = vanilla gamma-space byte product, normalized per tile so
// grass top (tinted) hits the authored (145,189,89) exactly and untinted faces reproduce their
// tile color (clipped at 1 where tint*light > tile mean).
// Row flip: the atlas PNG is stored top-down (row 0 = image top), but UE texture buffer row 0 is
// sampled at V=0 and GAtlasFrameUV bakes V from the TOP row index, so the BGRA rows are reversed
// before upload (buffer row r = image row H-1-r) to make V=0 land on the image's bottom row.
#pragma once

#include "CoreMinimal.h"

class UTexture2D; // complete definition comes from Engine/Texture2D.h in the .cpp files; CoreMinimal only forward-declares nothing here

// sRGB -> linear EOTF (IEC 61966-2-1 piecewise). c in 0..1.
float MCSrgbEotf(float C);
// Byte-domain EOTF: sRGB byte -> linear float * 255 (stored back to a byte by the caller).
uint8 MCSrgbEotfByte(uint8 C);

enum class EMCVecTexPath : uint8
{
	A_ManualMipFill,    // CreateTransient + manual BulkData mip0 fill + props BEFORE UpdateResource
	B_ImportBuffer,     // FImageUtils::ImportBufferAsTexture2D(PNG) + full props + 2nd UpdateResource + PostEditChange
	C_ImportBufferRoot, // B + AddToRoot + RF_Standalone (GC-pin hypothesis; bGPUOnly does NOT exist in UE 5.9)
	D_SourceInit,       // CreateTransient + Source.Init(TSF_BGRA8) + LockMip fill + props + UpdateResource + PostEditChange
	Count
};

const TCHAR* MCVecTexPathName(EMCVecTexPath P);
EMCVecTexPath MCVecTexPathFromCVar(); // reads mc.tex.path (0=A 1=B 2=C 3=D)

// Decode PNG bytes (top-down) to BGRA8 via IImageWrapper. OutW/OutH set on success.
bool MCDecodePngToBGRA(const TArray<uint8>& Png, int32& OutW, int32& OutH, TArray<uint8>& OutBGRA);

// Encode BGRA8 (top-down) to PNG bytes via IImageWrapper.
bool MCEncodeBGRAtoPNG(const uint8* BGRA, int32 W, int32 H, TArray<uint8>& OutPNG);

// Create a UTexture2D (W x H, top-down BGRA8 input) via the given candidate path.
// bEotf=true pre-decodes RGB sRGB bytes to linear on the CPU and stores SRGB=0/TC_Default;
// bEotf=false keeps raw sRGB bytes with SRGB=1 (hardware EOTF on sample).
// Logs a TEXA4 texprobe line per texture (props + CPU mip0 pixels + resource state).
UTexture2D* MCCreateTextureFromBGRA(const TCHAR* Tag, EMCVecTexPath Path, const uint8* BGRA,
	int32 W, int32 H, bool bEotf, const TArray<uint8>* PngSource = nullptr);

// The block atlas (Content/MCUnreal/Textures/mcblocks.png, tools/build_atlas.py)
// created via the cvar-selected path with BGRA rows flipped (see pipeline note above), SRGB=0
// (bEotf=true: shader tex value = byte/255), TC_Default, TMGS_NoMipmaps, TF_Nearest (vanilla
// GL_NEAREST block atlas), NeverStream. Cached per process. Also fills the per-tile linear means
// used by GMCAtlasGetTileMeanLin.
UTexture2D* MCLoadBlockAtlas();
const TArray<uint8>& MCAtlasPixels(); // the block atlas as decoded: BGRA, top row first

// Q265: fill GAtlasPixels again from the pristine atlas plus the GMCServerPackTextures pictures, at the places of the current layout
// (MCAtlasLayout.h), then the means and every level of the texture. Taking the packs out restores the originals.
void MCApplyPackAtlasOverrides();

// Refills the atlas texture in place (same texture object) after the mipmapLevels option or the pack overrides changed; no-op before it is loaded.
void MCRebuildBlockAtlas();

// Q394: options.textureFiltering (0 none, 1 RGSS, 2 anisotropic) + maxAnisotropyBit (1 << bit) onto the living
// block materials (TexFilter scalar) and r.MaxAnisotropy; defined in MCChunkActor.cpp, called from MCApplyMcOptions.
void MCApplyTextureFiltering();
int32 MCAtlasVersion(); // changes with every refill

// Q387: Java MipmapGenerator.generateMipLevels per sprite (S/c264/net/minecraft/client/renderer/
// texture/MipmapGenerator.java:93-155). Src = top-down BGRA atlas pixels, X/Y/W/H = sprite rect in
// the mip0 image. Builds MipLevels+1 images for the sprite (level L = W>>L x H>>L): cutout sprites
// (any alpha==0 pixel, NativeImage.computeTransparency :479-515 -> CUTOUT strategy) get
// TextureUtil.solidify on the source first (MipmapGenerator.java:103-109, atlas names never start
// with "item/") and scaleAlphaToCoverage after every level step (:152-154); others meanLinear (:123-150,
// ARGB.meanLinear). For the block atlas the "texture" section of the .mcmeta files (mipmap_strategy,
// alpha_cutoff_bias) decides instead, the game's own or the pack's.
// bCutout = the tile has any alpha==0 pixel (gates solidify source coverage + scaleAlphaToCoverage);
// after solidify the source has no alpha==0 left, so the caller must pass the pre-solidify mask.
// SrcW = row stride of Src in bytes/4. Sprite rect not divisible by 2^L (X, Y, W or H) copies the
// nearest pixel instead of the 2x2 box. Out[L] = TOP-DOWN BGRA bytes of level L, each
// (W>>L)*(H>>L)*4; callers flip rows when uploading.
void MCMipSpriteFromTopDown(const TArray<uint8>& Src, int32 X, int32 Y, int32 W, int32 H,
	bool bCutout, int32 MipLevels, int32 SrcW, TArray<TArray<uint8>>& Out);

// Q387: cutout mask lookup for the block atlas (filled by MCAtlasComputeCutouts before solidify).
bool GMCAtlasTileIsCutout(uint16 Tile);

// Q387: Java TextureUtil.solidify (S/c264/com/mojang/blaze3d/platform/TextureUtil.java:125-172)
// in place on a top-down BGRA rect: every alpha==0 pixel becomes opaque with the color of the
// nearest non-transparent pixel (BFS over the 4 directions, :29 DIRECTIONS order).
void MCMipSolidifySprite(TArray<uint8>& Pixels, int32 W, int32 H);

// Per-tile mean color of the block atlas, LINEAR (byte mean / 255, no EOTF — matches the SRGB=0
// shader tex value for the tile body). Out[0]=R Out[1]=G Out[2]=B, each ~0..1. Tile must be <
// GMCAtlas::GAtlasNumTextures; otherwise Out is filled with 0.5.
void GMCAtlasGetTileMeanLin(uint16 Tile, float Out[3]);

// T1 probe: spawn 4 StaticMeshActor plane quads (300x300uu) in a row 800uu in front of the
// player camera, each carrying one candidate-path texture (synthetic 64x64: base color +
// 8px B/W checker center). A=magenta B=yellow C=cyan D=orange. Logs projected screen coords.
// Returns the number spawned. Idempotent (second call is a no-op).
int32 MCSpawnTexQuads(UWorld* World, class APlayerController* PC);

// TEXA4 run45: true once the probe-quad base material finished async shader compile. The shot
// scheduler logs this at MC_TEXQUADS capture time to pin down run43/44's invisible quads.
bool MCTexProbeMatReady();

// TEXA4 run46: bake MCTexProbeMat + the 4 probe textures NOW (idempotent). MCWorldManager calls
// this at t>=2 so the cold async shader permutation compile finishes long before the t=109 quad
// spawn / t=113 MC_TEXQUADS shot (run45: IsComplete=0 at spawn, MCTexProbeMatReady=0 at shot).
void MCPrewarmTexProbeMat();

// Offscreen 1280x720 RT render of the current scene exported to
// Saved/Screenshots/WindowsEditor/<ShotName>.png (replicates the proven MCWorldManager shot
// pattern: rooted RT2D, EyeAdaptation showflag off = exposure 1.0, CalcSceneView via the
// bound LocalPlayer, PNGCompressImageArray). Returns true when the PNG was written.
bool MCExportOffscreenShot(UWorld* World, const TCHAR* ShotName);
int32 MCAtlas_Transparency(int32 Tile, float U0, float V0, float U1, float V1); // SpriteContents.computeTransparency: 0 none, 1 holes, 2 half see-through
