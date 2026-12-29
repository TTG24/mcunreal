// MCAtlasLayout.cpp, see MCAtlasLayout.h.
#include "Render/MCAtlasLayout.h"
#include "MCUnreal.h"
#include "Dom/JsonObject.h"
#include "Generated/MCBlockModels.generated.h"
#include "Net/MCServerPacks.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <atomic>

void FMCAtlasLayout::FrameUV(int32 Tex, int32 Strip, float& U0, float& V0, float& U1, float& V1) const
{
	const GMCAtlas::FCAtlasRect& R = Rects[Tex]; const GMCAtlas::FCAtlasAnim& A = Anims[Tex]; const uint32 FW = A.FrameW ? A.FrameW : R.W, FH = A.FrameH ? A.FrameH : R.H, Cols = FMath::Max(1u, R.W / FW);
	const uint32 X = R.X + Strip % Cols * FW, Y = R.Y + Strip / Cols * FH; U0 = (float)X / W; V0 = (float)Y / H; U1 = (float)(X + FW) / W; V1 = (float)(Y + FH) / H;
}

namespace
{
	const FMCAtlasLayout& Baked()
	{
		static const FMCAtlasLayout* const L = []
		{
			FMCAtlasLayout* N = new FMCAtlasLayout(); N->W = GMCAtlas::GAtlasWidth; N->H = GMCAtlas::GAtlasHeight; const int32 K = GMCAtlas::GAtlasNumTextures;
			N->Rects.Append(GMCAtlas::GAtlasRects, K); N->Anims.Append(GMCAtlas::GAtlasAnims, K); N->Frames.Append(GMCAtlas::GAtlasAnimFrames, UE_ARRAY_COUNT(GMCAtlas::GAtlasAnimFrames));
			for (int32 i = 0; i < K; ++i) { N->Names.Add(UTF8_TO_TCHAR(GMCBlockModels::GCBTextureNames[i])); N->Index.Add(N->Names[i], i); } return N;
		}();
		return *L;
	}
	std::atomic<const FMCAtlasLayout*> GNow{ nullptr }; // old layouts are kept: a mesh job may still read one

	// AnimationMetadataSection + SpriteContents.createAnimatedTexture
	void ReadAnim(const FString& Text, int32 W, int32 H, GMCAtlas::FCAtlasAnim& Out, TArray<GMCAtlas::FCAtlasAnimFrame>& Frames)
	{
		TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* A = nullptr; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root || !Root->TryGetObjectField(TEXT("animation"), A)) return;
		int32 FW = 0, FH = 0, Time = 1; const bool bW = (*A)->TryGetNumberField(TEXT("width"), FW), bH = (*A)->TryGetNumberField(TEXT("height"), FH); if (bW && !bH) FH = H; else if (bH && !bW) FW = W; else if (!bW) FW = FH = FMath::Min(W, H);
		if (FW <= 0 || FH <= 0 || W % FW || H % FH) return; (*A)->TryGetNumberField(TEXT("frametime"), Time); bool bLerp = false; (*A)->TryGetBoolField(TEXT("interpolate"), bLerp); const int32 Total = W / FW * (H / FH); TArray<GMCAtlas::FCAtlasAnimFrame> F;
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if ((*A)->TryGetArrayField(TEXT("frames"), List)) for (const TSharedPtr<FJsonValue>& V : *List)
		{
			int32 I = -1, T = 0; const TSharedPtr<FJsonObject>* O = nullptr; if (V->TryGetObject(O)) { (*O)->TryGetNumberField(TEXT("index"), I); if ((*O)->TryGetNumberField(TEXT("time"), T) && T <= 0) continue; } else V->TryGetNumber(I);
			if (I >= 0 && I < Total) F.Add({ (uint16)I, (uint8)FMath::Min(T, 255), 0 });
		}
		else for (int32 i = 0; i < Total; ++i) F.Add({ (uint16)i, 0, 0 });
		Out.FrameW = (uint16)FW; Out.FrameH = (uint16)FH; if (F.Num() < 2) return; // one frame stands still
		Out.FrameCount = (uint16)F.Num(); Out.FrameTime = (uint16)FMath::Clamp(Time, 1, 65535); Out.bInterpolate = bLerp; Out.FramesStart = (uint32)Frames.Num(); Frames.Append(F);
	}
}

const FMCAtlasLayout& MCAtlas() { const FMCAtlasLayout* L = GNow.load(std::memory_order_acquire); return L ? *L : Baked(); }

FString MCAtlas_TexturePath(const FString& Name) { FString Ns, Path; if (!Name.Split(TEXT(":"), &Ns, &Path)) { Ns = TEXT("minecraft"); Path = Name; } return TEXT("assets/") + Ns + TEXT("/textures/") + Path + TEXT(".png"); }

bool MCAtlas_Restitch(const TArray<FString>& Extra)
{
	const FMCAtlasLayout& B = Baked(); const FMCAtlasLayout* const Old = &MCAtlas(); FMCAtlasLayout* N = nullptr; bool bMove = Extra.Num() > 0;
	const auto Want = [&]() -> FMCAtlasLayout& { if (!N) N = new FMCAtlasLayout(B); return *N; };
	const auto Meta = [](const FString& Path, int32 W, int32 H, GMCAtlas::FCAtlasAnim& A, TArray<GMCAtlas::FCAtlasAnimFrame>& F) { A = GMCAtlas::FCAtlasAnim(); if (const FString* T = GMCServerPackMeta.Find(Path)) ReadAnim(*T, W, H, A, F); };
	for (int32 i = 0; i < B.Num(); ++i)
	{
		const FString Path = MCAtlas_TexturePath(B.Names[i]); const FMCGPackTexture* T = GMCServerPackTextures.Find(Path); if (!T) { if (GMCServerPackMeta.Contains(Path)) { FMCAtlasLayout& L = Want(); Meta(Path, B.Rects[i].W, B.Rects[i].H, L.Anims[i], L.Frames); } continue; }
		FMCAtlasLayout& L = Want(); bMove |= T->W != (int32)B.Rects[i].W || T->H != (int32)B.Rects[i].H; L.Rects[i].W = T->W; L.Rects[i].H = T->H; Meta(Path, T->W, T->H, L.Anims[i], L.Frames);
	}
	for (const FString& Name : Extra)
	{
		if (B.Index.Contains(Name)) continue; FMCAtlasLayout& L = Want(); if (L.Num() >= MCAtlasMaxTextures) break; const FString Path = MCAtlas_TexturePath(Name); const FMCGPackTexture* T = GMCServerPackTextures.Find(Path);
		const int32 I = L.Rects.Add({ 0, 0, T ? (uint32)T->W : 16u, T ? (uint32)T->H : 16u }); L.Names.Add(Name); L.Index.Add(Name, I); L.Anims.Add(GMCAtlas::FCAtlasAnim()); if (T) Meta(Path, T->W, T->H, L.Anims[I], L.Frames);
	}
	if (bMove) // Stitcher: highest first, in rows; every picture keeps 16 pixels of its own edge around it
	{
		const int32 Pad = (int32)GMCAtlas::GAtlasBleed; TArray<int32> Order; for (int32 i = 0; i < N->Num(); ++i) Order.Add(i); Order.StableSort([N](int32 A, int32 C) { return N->Rects[A].H != N->Rects[C].H ? N->Rects[A].H > N->Rects[C].H : N->Rects[A].W > N->Rects[C].W; });
		int32 Widest = 0; for (const auto& R : N->Rects) Widest = FMath::Max(Widest, (int32)R.W + 2 * Pad); const auto Up = [](int32 V) { return (V + 15) / 16 * 16; }; bool bFits = false;
		for (int32 W = 1024; W <= 16384 && !bFits; W *= 2)
		{
			if (W < Widest) continue; int32 X = 0, Y = 0, Row = 0;
			for (const int32 i : Order) { auto& R = N->Rects[i]; const int32 RW = Up(R.W + 2 * Pad), RH = Up(R.H + 2 * Pad); if (X + RW > W) { X = 0; Y += Row; Row = 0; } R.X = X + Pad; R.Y = Y + Pad; X += RW; Row = FMath::Max(Row, RH); }
			Y += Row; bFits = Y <= FMath::Min(16384, W * 4); if (bFits) { N->W = W; N->H = (int32)FMath::RoundUpToPowerOfTwo((uint32)Y); }
		}
		if (!bFits) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: the block textures of this pack do not fit in one 16384 atlas; keeping the plain ones")); delete N; N = nullptr; }
		else UE_LOG(LogMCUnreal, Log, TEXT("PACK: block atlas stitched again, %dx%d, %d textures (%d new)"), N->W, N->H, N->Num(), N->Num() - B.Num());
	}
	GNow.store(N, std::memory_order_release); return &MCAtlas() != Old;
}
