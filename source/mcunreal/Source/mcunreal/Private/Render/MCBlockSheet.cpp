#include "Render/MCBlockSheet.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "HAL/IConsoleManager.h"
#include "MCMat.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCMips.h"
#include "Render/MCTextureUtil.h"
#include "RenderingThread.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <atomic>

namespace
{
static_assert(PLATFORM_LITTLE_ENDIAN); using FTile = GMCAtlas::FCAtlasRect; constexpr int32 Own = GMCAtlas::GAtlasNumTextures, Rim = GMCAtlas::GAtlasBleed; // every texture has that many pixels of its own edge around it
UTexture2D* Sheet = nullptr; int32 Version = 0; TArray<uint8> Px; FVector3f Mean[MCAtlasMaxTextures]; // Mean: fixed, workers read it
struct FAbout { FMCMipLook Look; bool bHoles = false; }; TArray<FAbout> About; TArray<uint8> OwnAlpha; // OwnAlpha: of the game's own sheet, for questions that come before the new one is made
const FMCPackTexture* Packed(int32 I) { const FMCPackTexture* P = GMCServerPackTextures.Num() ? GMCServerPackTextures.Find(MCAtlas_TexturePath(MCAtlas().Names[I])) : nullptr; return P && P->BGRA.Num() >= P->W * P->H * 4 ? P : nullptr; }

// ---- how the smaller sizes of each are made ----

FMCMipLook LookOf(const FString& Name)
{
	const FString Path = MCAtlas_TexturePath(Name); if (const FString* Text = GMCServerPackMeta.Find(Path))
	{
		FMCMipLook L; TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* T = nullptr; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Text), Root) || !Root || !Root->TryGetObjectField(TEXT("texture"), T)) return L; FString Way; double Bias = 0; (*T)->TryGetStringField(TEXT("mipmap_strategy"), Way); (*T)->TryGetNumberField(TEXT("alpha_cutoff_bias"), Bias); L.Bias = (float)Bias;
		static const TPair<const TCHAR*, FMCMipLook::EHow> Ways[] = { { TEXT("mean"), FMCMipLook::Mean }, { TEXT("cutout"), FMCMipLook::Cutout }, { TEXT("strict_cutout"), FMCMipLook::Strict }, { TEXT("dark_cutout"), FMCMipLook::Dark } }; for (const auto& W : Ways) if (Way == W.Key) L.How = W.Value; return L;
	}
	if (GMCServerPackTextures.Contains(Path)) return {}; FString N = Name; if (!N.RemoveFromStart(TEXT("block/"))) return {}; // what the game's own pictures ask for
	static const TSet<FString> Thin = [] { TSet<FString> S; for (const TCHAR* P : { TEXT("allium"), TEXT("amethyst_cluster"), TEXT("azure_bluet"), TEXT("blue_orchid"), TEXT("brown_mushroom"), TEXT("cactus_flower"), TEXT("closed_eyeblossom"), TEXT("cornflower"), TEXT("crimson_fungus"), TEXT("dandelion"), TEXT("ice_crystal"), TEXT("large_amethyst_bud"), TEXT("lily_of_the_valley"), TEXT("medium_amethyst_bud"), TEXT("nether_sprouts"), TEXT("open_eyeblossom"), TEXT("oxeye_daisy"), TEXT("poppy"), TEXT("red_mushroom"), TEXT("small_amethyst_bud"), TEXT("sweet_berry_bush_stage0"), TEXT("torchflower"), TEXT("warped_fungus"), TEXT("wither_rose") }) S.Add(P); return S; }();
	if (N.EndsWith(TEXT("_leaves")) || N.StartsWith(TEXT("mangrove_roots_"))) return { FMCMipLook::Dark }; if (N.EndsWith(TEXT("_tulip")) || Thin.Contains(N)) return { FMCMipLook::Strict }; if (N == TEXT("glass") || N.StartsWith(TEXT("redstone_dust_"))) return { FMCMipLook::Mean };
	if (N == TEXT("cactus_side") || N == TEXT("cactus_top") || N == TEXT("kelp") || N == TEXT("kelp_plant") || N == TEXT("tripwire")) return { FMCMipLook::Auto, 0.1f }; return {};
}
int32 Sizes() // how many smaller ones: as many as the option says and the pictures of the packs can be halved
{
	const int32 Most = FMath::Clamp((int32)GMCOptions.Get(TEXT("mipmapLevels")), 0, 4); uint32 All = 1u << Most; if (GMCServerPackTextures.Num()) for (int32 I = 0; I < MCAtlas().Num(); ++I) if (GMCServerPackTextures.Contains(MCAtlas_TexturePath(MCAtlas().Names[I]))) { const auto& A = MCAtlas().Anims[I]; const FTile& R = MCAtlas().Rects[I]; All |= (A.FrameW ? A.FrameW : R.W) | (A.FrameH ? A.FrameH : R.H); } return (int32)FMath::CountTrailingZeros(All);
}

// ---- putting it together ----

bool Gather(bool bSmaller) // false: the game's own picture is not there
{
	TArray<uint8> File, Mine; int32 W = 0, H = 0; if (!FFileHelper::LoadFileToArray(File, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcblocks.png"))) || !MCDecodePngToBGRA(File, W, H, Mine) || W != (int32)GMCAtlas::GAtlasWidth || H != (int32)GMCAtlas::GAtlasHeight) { UE_LOG(LogMCUnreal, Error, TEXT("BLOCK_ATLAS: cannot use mcblocks.png (%d x %d)"), W, H); return false; }
	if (!OwnAlpha.Num()) { OwnAlpha.SetNumUninitialized(W * H); for (int32 I = 0; I < W * H; ++I) OwnAlpha[I] = Mine[I * 4 + 3]; } const FMCAtlasLayout& L = MCAtlas(); Px.Reset(); Px.SetNumZeroed((int64)L.W * L.H * 4); About.Reset(); About.SetNum(L.Num());
	ParallelFor(L.Num(), [&](int32 I) // each stays within its own place
	{
		const FTile& To = L.Rects[I]; const int32 Tw = To.W, Th = To.H; if (!Tw || !Th) return; const FMCPackTexture* P = Packed(I); static const uint32 Lost[2] = { 0xFF000000, 0xFFF800F8 }; const uint32* From = nullptr; int32 Row = 0, Fw = 16, Fh = 16; // Lost: black and pink squares
		if (P) { From = (const uint32*)P->BGRA.GetData(); Row = Fw = P->W; Fh = P->H; } else if (I < Own) { const FTile& R = GMCAtlas::GAtlasRects[I]; From = (const uint32*)Mine.GetData() + (int64)R.Y * W + R.X; Row = W; Fw = R.W; Fh = R.H; }
		FAbout& A = About[I]; A.Look = LookOf(L.Names[I]); TArray<uint8> Its; Its.SetNumUninitialized(Tw * Th * 4); uint64 Sum[3] = {}; bool bThere = true; uint32* Out = (uint32*)Its.GetData(); for (int32 Y = 0; Y < Th; ++Y) for (int32 X = 0; X < Tw; ++X) { const int32 Fx = X * Fw / Tw, Fy = Y * Fh / Th; const uint32 C = From ? From[(int64)Fy * Row + Fx] : Lost[(Fx ^ Fy) >> 3 & 1]; *Out++ = C; Sum[0] += C >> 16 & 255; Sum[1] += C >> 8 & 255; Sum[2] += C & 255; bThere &= C >> 24 != 0; }
		const float Part = 1 / (255.0f * Tw * Th); Mean[I] = FVector3f(Sum[0] * Part, Sum[1] * Part, Sum[2] * Part); A.bHoles = !bThere; if (bSmaller && A.bHoles && A.Look.How != FMCMipLook::Mean) { if (A.Look.How == FMCMipLook::Dark) MCMips_Shade(Its, Tw, Th); else MCMips_Spread(Its, Tw, Th); } // so that nothing foreign shows at the edges of the smaller sizes
		for (int32 Y = 0; Y < Th; ++Y) FMemory::Memcpy(&Px[((int64)(To.Y + Y) * L.W + To.X) * 4], &Its[Y * Tw * 4], Tw * 4);
	}); return true;
}
void Fill()
{
	const FMCAtlasLayout& L = MCAtlas(); const int32 Smaller = Sizes(); if (!Gather(Smaller > 0)) return; ++Version; FlushRenderingCommands(); Sheet->ReleaseResource(); FTexturePlatformData* D = Sheet->GetPlatformData(); D->Mips.Empty(); D->SizeX = L.W; D->SizeY = L.H; TArray<uint32*> Size;
	for (int32 S = 0; S <= Smaller; ++S) { const int64 Bytes = (int64)(L.W >> S) * (L.H >> S) * 4; auto* M = new FTexture2DMipMap(L.W >> S, L.H >> S, 1); D->Mips.Add(M); M->BulkData.Lock(LOCK_READ_WRITE); Size.Add((uint32*)M->BulkData.Realloc(Bytes)); FMemory::Memzero(Size[S], Bytes); }
	ParallelFor(L.Num(), [&](int32 I)
	{
		const FTile& R = L.Rects[I]; TArray<TArray<uint8>> Made; MCMips_Make(Px, L.W, FIntRect(R.X, R.Y, R.X + R.W, R.Y + R.H), About[I].bHoles, About[I].Look, Smaller, Made); for (int32 S = 0; S <= Smaller; ++S)
		{
			const int32 W = L.W >> S, H = L.H >> S, Tw = R.W >> S, Th = R.H >> S, Pad = Rim >> S, X0 = (int32)(R.X >> S), Y0 = (int32)(R.Y >> S); if (!Tw || !Th || Made[S].Num() < Tw * Th * 4) continue; const uint32* From = (const uint32*)Made[S].GetData();
			for (int32 Y = FMath::Max(-Pad, -Y0); Y < FMath::Min(Th + Pad, H - Y0); ++Y) { const uint32* Row = From + FMath::Clamp(Y, 0, Th - 1) * Tw; uint32* To = Size[S] + (int64)(H - 1 - Y0 - Y) * W + X0; for (int32 X = FMath::Max(-Pad, -X0); X < FMath::Min(Tw + Pad, W - X0); ++X) To[X] = Row[FMath::Clamp(X, 0, Tw - 1)]; }
		}
	});
	for (FTexture2DMipMap& M : D->Mips) M.BulkData.Unlock(); Sheet->UpdateResource(); MCMat::Drop(Sheet); UE_LOG(LogMCUnreal, Log, TEXT("BLOCK_ATLAS loaded %dx%d, %d levels, %d pack textures"), L.W, L.H, Smaller + 1, GMCServerPackTextures.Num());
}

// ---- what moves ----

struct FMovie // one texture with several frames
{
	int32 Tile, W, H, Long = 0, Shows = -1; bool bMelts; TArray<int32> Ends; TArray<FIntPoint> At; TArray<TArray<uint8>> Sizes; // Ends: the tick after which each frame is over; At: where it lies in the picture; Sizes: the whole picture, once per size
	FMovie(int32 I, int32 Smaller) : Tile(I) { const FMCAtlasLayout& L = MCAtlas(); const auto& A = L.Anims[I]; const FTile& R = L.Rects[I]; W = A.FrameW; H = A.FrameH; bMelts = A.bInterpolate != 0; const int32 Across = FMath::Max(1, (int32)R.W / W); for (int32 F = 0; F < A.FrameCount; ++F) { const auto& One = L.Frames[A.FramesStart + F]; Ends.Add(Long += FMath::Max<int32>(1, One.TimeOverride ? One.TimeOverride : A.FrameTime)); At.Add(FIntPoint(One.StripIndex % Across * W, One.StripIndex / Across * H)); } MCMips_Make(Px, L.W, FIntRect(R.X, R.Y, R.X + R.W, R.Y + R.H), About[I].bHoles, About[I].Look, Smaller, Sizes); }
};
struct FShown { TSharedPtr<const FMovie> Of; FTile R; int32 A, B, Melt; }; // Melt: how much of the next frame, 0 to 256
struct FPatch { TArray<FUpdateTextureRegion2D> Where; TArray<uint32> Px; int32 W = 0; }; using FPatches = TArray<TSharedPtr<FPatch>>;
FPatches Draw(const TArray<FShown>& All, int32 Num, int32 SheetH) // a worker: for each size one long strip with all frames under each other, the bottom row first
{
	FPatches Out; for (int32 S = 0; S < Num; ++S)
	{
		const int32 Pad = Rim >> S; TSharedPtr<FPatch> P = MakeShared<FPatch>(); int32 High = 0, Row = 0; for (const FShown& T : All) { P->W = FMath::Max(P->W, (T.Of->W >> S) + 2 * Pad); High += (T.Of->H >> S) + 2 * Pad; } P->Px.SetNumUninitialized(P->W * High); for (const FShown& T : All)
		{
			const int32 W = T.Of->W >> S, H = T.Of->H >> S, Wide = T.R.W >> S; const TArray<uint8>& From = T.Of->Sizes[S]; if (!W || !H || From.Num() < Wide * (int32)(T.R.H >> S) * 4) continue; const auto Start = [&](int32 F) { const FIntPoint At = T.Of->At[F]; return (const uint32*)From.GetData() + (At.Y >> S) * Wide + (At.X >> S); }; const uint32 *A = Start(T.A), *B = Start(T.B); const uint32 Mb = T.Melt, Ma = 256 - Mb;
			const int32 Rows = H + 2 * Pad, Cols = W + 2 * Pad; for (int32 Y = 0; Y < Rows; ++Y)
			{
				const int32 Y0 = FMath::Clamp(H - 1 + Pad - Y, 0, H - 1) * Wide; uint32* To = &P->Px[(Row + Y) * P->W]; for (int32 X = 0; X < W; ++X) { uint32 C = A[Y0 + X]; if (Mb) { const uint32 D = B[Y0 + X]; C = (((C & 0xff00ff) * Ma + (D & 0xff00ff) * Mb) >> 8 & 0xff00ff) | (((C & 0xff00) * Ma + (D & 0xff00) * Mb) >> 8 & 0xff00) | (C & 0xff000000); } To[Pad + X] = C; }
				for (int32 X = 0; X < Pad; ++X) { To[X] = To[Pad]; To[Pad + W + X] = To[Pad + W - 1]; }
			}
			P->Where.Add(FUpdateTextureRegion2D((T.R.X >> S) - Pad, (SheetH >> S) - (T.R.Y >> S) - H - Pad, 0, Row, Cols, Rows)); Row += Rows;
		}
		Out.Add(P);
	}
	return Out;
}
}

UTexture2D* MCLoadBlockAtlas()
{
	MC_MEM("Textures"); if (Sheet) return Sheet; Sheet = UTexture2D::CreateTransient(4, 4, PF_B8G8R8A8, TEXT("MCBlockAtlas")); Sheet->SRGB = false; Sheet->Filter = TF_Trilinear; Sheet->AddressX = Sheet->AddressY = TA_Wrap; Sheet->NeverStream = true;
#if WITH_EDITORONLY_DATA
	Sheet->MipGenSettings = TMGS_LeaveExistingMips;
#endif
	Sheet->AddToRoot(); Fill(); return Sheet;
}
void MCRebuildBlockAtlas() { if (Sheet) Fill(); }
int32 MCAtlasVersion() { return Version; }
const TArray<uint8>& MCAtlasPixels() { return Px; }
void GMCAtlasGetTileMeanLin(uint16 I, float M[3]) { const FVector3f V = I < MCAtlas().Num() ? Mean[I] : FVector3f(0.5f); for (int32 K = 0; K < 3; ++K) M[K] = V[K]; }
int32 MCAtlas_Transparency(int32 I, float U0, float V0, float U1, float V1)
{
	const FMCAtlasLayout& L = MCAtlas(); if (I < 0 || I >= L.Num()) return 0; const FMCPackTexture* P = Packed(I); if (!P && (I >= Own || !OwnAlpha.Num())) return 0; const FTile R = P ? FTile{ 0, 0, (uint32)P->W, (uint32)P->H } : GMCAtlas::GAtlasRects[I]; const auto& A = L.Anims[I]; const int32 W = A.FrameW ? A.FrameW : R.W, H = A.FrameH ? A.FrameH : R.H, Across = FMath::Max(1, (int32)R.W / W);
	const auto From = [](float A, float B, int32 N) { return FMath::Clamp(FMath::FloorToInt32(FMath::Min(A, B) * N), 0, N); }; const auto To = [](float A, float B, int32 N) { return FMath::Clamp(FMath::CeilToInt32(FMath::Max(A, B) * N), 0, N); }; const FIntRect Part(From(U0, U1, W), From(V0, V1, H), To(U0, U1, W), To(V0, V1, H)); bool bHole = false;
	for (int32 F = 0; F < FMath::Max<int32>(1, A.FrameCount); ++F) { const int32 K = A.FrameCount ? L.Frames[A.FramesStart + F].StripIndex : 0, X0 = R.X + K % Across * W, Y0 = R.Y + K / Across * H; for (int32 Y = Part.Min.Y; Y < Part.Max.Y; ++Y) for (int32 X = Part.Min.X; X < Part.Max.X; ++X) { const uint8 V = P ? P->BGRA[((int64)(Y0 + Y) * P->W + X0 + X) * 4 + 3] : OwnAlpha[(Y0 + Y) * (int32)GMCAtlas::GAtlasWidth + X0 + X]; if (V && V != 255) return 2; bHole |= !V; } } return bHole;
}
void MCAtlas_TickAnimations(int64 Tick)
{
	static TArray<TSharedPtr<FMovie>> All; static int32 Of = -1; static const TSharedRef<std::atomic<bool>> Busy = MakeShared<std::atomic<bool>>(false); if (!Sheet || !Px.Num() || *Busy) return; const int32 Num = Sheet->GetPlatformData()->Mips.Num(); // while the last one is on its way: what is new comes with the next tick
	if (Of != Version) { Of = Version; All.Reset(); for (int32 I = 0; I < MCAtlas().Num(); ++I) if (MCAtlas().Anims[I].FrameCount > 1) All.Add(MakeShared<FMovie>(I, Num - 1)); }
	TArray<FShown> Now; for (const auto& M : All)
	{
		const int32 T = (int32)(Tick % M->Long), F = Algo::UpperBound(M->Ends, T), Start = F ? M->Ends[F - 1] : 0, Melt = M->bMelts ? (T - Start) * 256 / (M->Ends[F] - Start) : 0; if (const int32 Is = F << 9 | Melt; M->Shows != Is) { M->Shows = Is; Now.Add({ M, MCAtlas().Rects[M->Tile], F, (F + 1) % M->Ends.Num(), Melt }); }
	}
	if (!Now.Num()) return; *Busy = true; Async(EAsyncExecution::ThreadPool, [Now = MoveTemp(Now), Num, H = MCAtlas().H, Made = Version, Done = Busy]
	{
		AsyncTask(ENamedThreads::GameThread, [Made, Done, New = Draw(Now, Num, H)] // the sheet may be another one by now: the places of the old one do not exist in it, and the card stops at a copy outside of a texture
		{
			if (Made == Version && Sheet->GetPlatformData()->Mips.Num() == New.Num()) for (int32 S = 0; S < New.Num(); ++S) if (const TSharedPtr<FPatch> P = New[S]; P->Where.Num()) Sheet->UpdateTextureRegions(S, P->Where.Num(), P->Where.GetData(), P->W * 4, 4, (uint8*)P->Px.GetData(), [P](uint8*, const FUpdateTextureRegion2D*) {}); *Done = false;
		});
	});
}
