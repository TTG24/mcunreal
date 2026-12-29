// MCAtlasLayout.h: where every block texture sits in the block atlas. Without a resource pack this is the baked layout (MCAtlas.generated.h);
// a pack with bigger, new or animated block textures gets its own one (Stitcher). A layout never changes once published, so mesh workers read it freely.
#pragma once

#include "CoreMinimal.h"
#include "Generated/MCAtlas.generated.h"

struct FMCAtlasLayout
{
	int32 W = 0, H = 0;
	TArray<FString> Names;                       // "block/stone", other namespaces "ns:block/x"
	TArray<GMCAtlas::FCAtlasRect> Rects;         // the whole picture, with all frames of an animated one
	TArray<GMCAtlas::FCAtlasAnim> Anims; TArray<GMCAtlas::FCAtlasAnimFrame> Frames;
	TMap<FString, int32> Index;
	int32 Num() const { return Rects.Num(); }
	int32 Find(const FString& Name) const { const int32* I = Index.Find(Name); return I ? *I : INDEX_NONE; }
	void FrameUV(int32 Tex, int32 Strip, float& U0, float& V0, float& U1, float& V1) const; // GAtlasFrameUV
};
const FMCAtlasLayout& MCAtlas();                             // the current one
bool MCAtlas_Restitch(const TArray<FString>& Extra);         // from the pack textures of now; Extra = names only packs have. True = something moved
FString MCAtlas_TexturePath(const FString& Name);            // the key of GMCServerPackTextures
constexpr int32 MCAtlasMaxTextures = 16000;
