// Pictures for the graphics card: loads, joins and changes them.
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

UTexture2D* MCCreateTextureFromBGRA(const TCHAR* Tag, EMCVecTexPath Path, const uint8* BGRA,
	int32 W, int32 H, bool bEotf, const TArray<uint8>* PngSource = nullptr);

// The block atlas (Content/MCUnreal/Textures/mcblocks.png, tools/build_atlas.py)
// created via the cvar-selected path with BGRA rows flipped (see pipeline note above), SRGB=0
// (bEotf=true: shader tex value = byte/255), TC_Default, TMGS_NoMipmaps, TF_Nearest (vanilla
// GL_NEAREST block atlas), NeverStream. Cached per process. Also fills the per-tile linear means
// used by GMCAtlasGetTileMeanLin.
UTexture2D* MCLoadBlockAtlas();
const TArray<uint8>& MCAtlasPixels(); // the block atlas as decoded: BGRA, top row first

void MCApplyPackAtlasOverrides();

// Refills the atlas texture in place (same texture object) after the mipmapLevels option or the pack overrides changed; no-op before it is loaded.
void MCRebuildBlockAtlas();

void MCApplyTextureFiltering();
int32 MCAtlasVersion(); // changes with every refill

struct FMCMipLook; FMCMipLook MCAtlas_LookAt(int32 X, int32 Y); // how the picture at this place wants its smaller sizes made

bool GMCAtlasTileIsCutout(uint16 Tile);

// Per-tile mean color of the block atlas, LINEAR (byte mean / 255, no EOTF — matches the SRGB=0
// shader tex value for the tile body). Out[0]=R Out[1]=G Out[2]=B, each ~0..1. Tile must be <
// GMCAtlas::GAtlasNumTextures; otherwise Out is filled with 0.5.
void GMCAtlasGetTileMeanLin(uint16 Tile, float Out[3]);

// T1 probe: spawn 4 StaticMeshActor plane quads (300x300uu) in a row 800uu in front of the
// player camera, each carrying one candidate-path texture (synthetic 64x64: base color +
// 8px B/W checker center). A=magenta B=yellow C=cyan D=orange. Logs projected screen coords.
// Returns the number spawned. Idempotent (second call is a no-op).
int32 MCSpawnTexQuads(UWorld* World, class APlayerController* PC);

bool MCTexProbeMatReady();

void MCPrewarmTexProbeMat();

// Offscreen 1280x720 RT render of the current scene exported to
// Saved/Screenshots/WindowsEditor/<ShotName>.png (replicates the proven MCWorldManager shot
// pattern: rooted RT2D, EyeAdaptation showflag off = exposure 1.0, CalcSceneView via the
// bound LocalPlayer, PNGCompressImageArray). Returns true when the PNG was written.
bool MCExportOffscreenShot(UWorld* World, const TCHAR* ShotName);
int32 MCAtlas_Transparency(int32 Tile, float U0, float V0, float U1, float V1);
