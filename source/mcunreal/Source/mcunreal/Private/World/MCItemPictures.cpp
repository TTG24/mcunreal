// MCItemPictures.cpp: the pictures of items: the sheet that the game brings, those of resource packs, and the ones that move.
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCTextureUtil.h"
#include "RenderingThread.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TextureResource.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemForms.h"
#include "World/MCPackItems.h"

namespace MCItemForms
{
static const TCHAR* const SheetName = TEXT("mcitemsprites");
static bool FromFile(const FString& Below, FMCFlatPicture& P) { TArray<uint8> Png; return FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Below + TEXT(".png"))) && MCDecodePngToBGRA(Png, P.W, P.H, P.P); }
static const FMCFlatPicture& Plain() { static const FMCFlatPicture P = [] { FMCFlatPicture I; FromFile(SheetName, I); return I; }(); return P; } static FMCFlatPicture& Live() { static FMCFlatPicture P = Plain(); return P; } const FMCFlatPicture& Sheet() { return Live(); } // as it came; and with what packs and time change
static FMCFlatPicture& Blocks() { static FMCFlatPicture P = [] { FMCFlatPicture I; FromFile(TEXT("mcblocks"), I); return I; }(); return P; }
static void Copy(const FMCFlatPicture& From, FIntPoint At, FMCFlatPicture& To, FIntPoint Where, FIntPoint Size) { for (int32 Y = 0; Y < Size.Y; ++Y) FMemory::Memcpy(&To.P[((int64)(Where.Y + Y) * To.W + Where.X) * 4], From.At(At.X, At.Y + Y), Size.X * 4); }
static FMCFlatPicture Cut(const FMCFlatPicture& From, const FIntRect& R) { FMCFlatPicture P; if (R.Min.X < 0 || R.Min.Y < 0 || R.Width() < 1 || R.Height() < 1 || R.Max.X > From.W || R.Max.Y > From.H) return P; P.W = R.Width(); P.H = R.Height(); P.P.SetNumUninitialized(P.W * P.H * 4); Copy(From, R.Min, P, FIntPoint(0, 0), FIntPoint(P.W, P.H)); return P; }

static TMap<FString, TUniquePtr<FMCFlatPicture>> Known; // each stays where it is when more come in: the shine keeps pointers to them
const FMCFlatPicture& Picture(const FString& Texture)
{
	if (const auto* P = Known.Find(Texture)) return **P; FString Ns, Path = Texture; const bool bMob = Path.RemoveFromStart(TEXT("mob/")) && !Path.RemoveFromStart(TEXT("@")); if (FString L, R; Path.Split(TEXT(":"), &L, &R)) { Ns = L + TEXT(":"); Path = R; } if (Path.RemoveFromStart(TEXT("gui/enchanted_"))) Path = TEXT("misc/enchanted_") + Path; // "@": it lies elsewhere than the others of creatures
	FMCFlatPicture& P = *Known.Add(Texture, MakeUnique<FMCFlatPicture>()); if (const FMCPackTexture* T = MCPack_Texture(Ns + TEXT("textures/") + (bMob ? TEXT("entity/") : TEXT("")) + Path + TEXT(".png"))) { P.W = T->W; P.H = T->H; P.P = T->BGRA; } else FromFile(Texture, P); return P;
}
FString PackKey(const FString& Texture) { return TEXT("pk/") + (Texture.Contains(TEXT(":")) ? Texture : TEXT("minecraft:") + Texture).Replace(TEXT(":"), TEXT("/")); }
FMCFlatPicture& PackPicture(const FString& Key) { TUniquePtr<FMCFlatPicture>& P = Known.FindOrAdd(Key); if (!P) P = MakeUnique<FMCFlatPicture>(); if (!P->W) { FString Name = Key.Mid(3); const int32 Cut_ = Name.Find(TEXT("/")); if (Cut_ > 0) Name[Cut_] = TEXT(':'); MCPackItem_Picture(Name, P->W, P->H, P->P); } return *P; }

// ---- pictures that move: their frames lie side by side and below each other in one ----
struct FMoving
{
	FString Texture; FIntRect To; FMCFlatPicture Strip; FIntPoint Frame; TArray<FIntPoint> Shown; int32 Round = 0, Stamp = -1; bool bMelts = false; FMCFlatPicture Now; // To: its place on that texture; Shown: which frame for how many ticks; Round: until it begins again; Stamp: another one with every change; bMelts: one frame goes over into the next

	void Show(int32 A, int32 B, float Mix, FMCFlatPicture& Out, FIntPoint Size) const // at that size, hard edged
	{
		const int32 Across = FMath::Max(Strip.W / Frame.X, 1); const auto Corner = [&](int32 I) { return FIntPoint(I % Across * Frame.X, I / Across * Frame.Y); }; const FIntPoint Ca = Corner(A), Cb = Corner(B); Out.W = Size.X; Out.H = Size.Y; Out.P.SetNumUninitialized(Size.X * Size.Y * 4); uint8* To_ = Out.P.GetData();
		for (int32 Y = 0; Y < Size.Y; ++Y) for (int32 X = 0; X < Size.X; ++X, To_ += 4) { const FIntPoint At(X * Frame.X / Size.X, Y * Frame.Y / Size.Y); const uint8* P = Strip.At(Ca.X + At.X, Ca.Y + At.Y); FMemory::Memcpy(To_, P, 4); if (Mix > 0) { const uint8* Q = Strip.At(Cb.X + At.X, Cb.Y + At.Y); for (int32 C = 0; C < 3; ++C) To_[C] = (uint8)FMath::Lerp((float)P[C], (float)Q[C], Mix); } }
	}
	int32 First() const { return Shown.Num() ? Shown[0].X : 0; }
	bool Go(int64 Tick) // true: it looks different now
	{
		int32 Left = (int32)(Tick % Round), I = 0; while (Left >= Shown[I].Y) Left -= Shown[I++].Y; const int32 New = I * 4096 + (bMelts ? Left : 0); if (New == Stamp) return false; Stamp = New; Show(Shown[I].X, Shown[(I + 1) % Shown.Num()].X, bMelts ? (float)Left / Shown[I].Y : 0, Now, To.Size()); return true;
	}
};
static TArray<FMoving> Moving; static TMap<FString, int32> MovingPack; static int64 Time = 0;
bool Moves(const FString& Texture, FIntPoint At) { return Moving.ContainsByPredicate([&](const FMoving& M) { return M.Texture == Texture && M.To.Contains(At); }); }

static bool Frames(const FString& Name, FMoving& M) // "item/apple", "ns:block/x". False: no pack has it, and the game has none that moves
{
	const FString Key = MCAtlas_TexturePath(Name); const FMCPackTexture* T = GMCServerPackTextures.Find(Key); if (T && T->W > 0 && T->H > 0 && T->BGRA.Num() >= T->W * T->H * 4)
	{
		M.Strip = { T->W, T->H, T->BGRA }; M.Frame = FIntPoint(T->W, T->H); const FString* Text = GMCServerPackMeta.Find(Key); TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* Says = nullptr; if (!Text || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Text), Root) || !Root || !Root->TryGetObjectField(TEXT("animation"), Says)) return true;
		const FJsonObject& O = **Says; int32 W = 0, H = 0, Each = 1; const bool bW = O.TryGetNumberField(TEXT("width"), W), bH = O.TryGetNumberField(TEXT("height"), H); if (!bW && !bH) W = H = FMath::Min(T->W, T->H); else if (!bW) W = T->W; else if (!bH) H = T->H; if (W < 1 || H < 1 || T->W % W || T->H % H) return true; // without a size the frames are square
		M.Frame = FIntPoint(W, H); O.TryGetNumberField(TEXT("frametime"), Each); O.TryGetBoolField(TEXT("interpolate"), M.bMelts); const int32 Num = T->W / W * (T->H / H); const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (!O.TryGetArrayField(TEXT("frames"), L)) for (int32 I = 0; I < Num; ++I) M.Shown.Add(FIntPoint(I, FMath::Max(Each, 1)));
		else for (const auto& V : *L) { FIntPoint F(-1, Each); if (const TSharedPtr<FJsonObject>* One = nullptr; V->TryGetObject(One)) { (*One)->TryGetNumberField(TEXT("index"), F.X); (*One)->TryGetNumberField(TEXT("time"), F.Y); } else V->TryGetNumber(F.X); if (F.X >= 0 && F.X < Num && F.Y > 0) M.Shown.Add(F); }
	}
	else
	{
		const FMCAtlasLayout& A = MCAtlas(); const TArray<uint8>& Px = MCAtlasPixels(); const int32 I = A.Find(Name); if (I < 0 || A.Anims[I].FrameCount < 2 || Px.Num() < (int64)A.W * A.H * 4) return false; const auto& An = A.Anims[I]; const auto& R = A.Rects[I]; M.Frame = FIntPoint(An.FrameW ? An.FrameW : R.W, An.FrameH ? An.FrameH : R.H); M.bMelts = An.bInterpolate != 0;
		M.Strip.W = R.W; M.Strip.H = R.H; M.Strip.P.SetNumUninitialized((int64)R.W * R.H * 4); for (int32 Y = 0; Y < (int32)R.H; ++Y) FMemory::Memcpy(&M.Strip.P[(int64)Y * R.W * 4], &Px[((int64)(R.Y + Y) * A.W + R.X) * 4], R.W * 4); for (int32 F = 0; F < An.FrameCount; ++F) { const auto& Fr = A.Frames[An.FramesStart + F]; M.Shown.Add(FIntPoint(Fr.StripIndex, FMath::Max<int32>(Fr.TimeOverride ? Fr.TimeOverride : An.FrameTime, 1))); }
	}
	for (const FIntPoint& F : M.Shown) M.Round += F.Y; return true;
}

static const TMap<FString, FIntRect>& Places() // where each picture lies on the sheet that the game brings
{
	static const TMap<FString, FIntRect> R = [] { TMap<FString, FIntRect> M; TArray<uint8> B, S; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/"); if (!FFileHelper::LoadFileToArray(B, *(Dir + TEXT("mcitemmodels.bin"))) || !FFileHelper::LoadFileToArray(S, *(Dir + TEXT("mcitemsprites.bin"))) || B.Num() < 8 || S.Num() < 12) return M;
		int32 Num; FMemory::Memcpy(&Num, &B[4], 4); for (int32 I = 0, At = 8; I < Num && 20 + I * 8 <= S.Num(); ++I) { const int32 Len = B[At++]; uint16 Q[4]; FMemory::Memcpy(Q, &S[12 + I * 8], 8); M.Add(FString(FUTF8ToTCHAR((const ANSICHAR*)&B[At], Len)), FIntRect(Q[0], Q[1], Q[0] + Q[2], Q[1] + Q[3])); At += Len; } return M; }(); return R;
}
static void Give(FMCFlatPicture&& P, int32& W, int32& H, TArray<uint8>& BGRA) { W = P.W; H = P.H; BGRA = MoveTemp(P.P); }
static FMCFlatPicture FirstFrame(const FMoving& M) { FMCFlatPicture P; M.Show(M.First(), M.First(), 0, P, M.Frame); return P; }

static void ToCard() // the texture keeps its name and its materials, only its size and its pixels are new; the lowest row comes first
{
	UTexture2D* T = MCWorldTexture(SheetName); FTexturePlatformData* D = T ? T->GetPlatformData() : nullptr; if (!D || !D->Mips.Num()) return; const FMCFlatPicture& S = Live(); FlushRenderingCommands(); // the drawing thread may still be loading the size before (a build without the editor stops at that; the others read past the end)
	FTexture2DMipMap& M = D->Mips[0]; D->SizeX = M.SizeX = S.W; D->SizeY = M.SizeY = S.H; const SIZE_T Row = (SIZE_T)S.W * 4; M.BulkData.Lock(LOCK_READ_WRITE); if (uint8* To = (uint8*)M.BulkData.Realloc((int64)Row * S.H)) for (int32 Y = 0; Y < S.H; ++Y) FMemory::Memcpy(To + (S.H - 1 - Y) * Row, S.At(0, Y), Row); M.BulkData.Unlock(); T->UpdateResource();
}
}

using namespace MCItemForms;

const TMap<FString, FIntRect>& MCItemModels::SpriteRects() { return Places(); }
const uint8* MCItemModels::SheetView(int32& W, int32& H) { const FMCFlatPicture& S = Sheet(); W = S.W; H = S.H; return S ? S.P.GetData() : nullptr; }
void MCItemModels::SetPicture(const FString& Tex, int32 W, int32 H, const TArray<uint8>& BGRA) { TUniquePtr<FMCFlatPicture>& P = Known.FindOrAdd(Tex); if (!P) P = MakeUnique<FMCFlatPicture>(); *P = { W, H, BGRA }; ShineRefresh(); }

bool MCItemModels::SpritePicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA)
{
	FMCFlatPicture P; if (FMoving M; Frames(Name, M)) P = FirstFrame(M); else if (const FIntRect* R = Places().Find(Name)) P = Cut(Plain(), *R);
	else // a block that no item shows
	{
		static const TMap<FString, int32> Tiles = [] { TMap<FString, int32> T; for (int32 I = 0; I < (int32)GMCBlockModels::GCBNumTextures; ++I) T.Add(FString(ANSI_TO_TCHAR(GMCBlockModels::GCBTextureNames[I])), I); return T; }(); const int32* I = Tiles.Find(Name); if (!I) return false; const FMCFlatPicture& B = Blocks(); const bool bNew = B.W == MCAtlas().W && B.H == MCAtlas().H; const auto& At = bNew ? MCAtlas().Rects[*I] : GMCAtlas::GAtlasRects[*I]; P = Cut(B, FIntRect(At.X, At.Y, At.X + At.W, At.Y + At.H));
	}
	if (!P) return false; Give(MoveTemp(P), W, H, BGRA); return true;
}
bool MCItemModels::PackPicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA)
{
	FString Short = Name; Short.RemoveFromStart(TEXT("minecraft:")); FMoving M; if (!Frames(Short, M)) return false; Give(FirstFrame(M), W, H, BGRA); if (const FString Key = PackKey(Name); M.Shown.Num() > 1 && !MovingPack.Contains(Key)) { M.Texture = Key; M.To = FIntRect(0, 0, W, H); MovingPack.Add(Key, Moving.Add(MoveTemp(M))); } return true;
}

int32 MCItemModels::AnimAt(const FString& Tex, double U, double V)
{
	if (Tex != SheetName) { const int32* I = MovingPack.Find(Tex); return I ? *I : -1; } const FIntPoint At(FMath::FloorToInt32(U * Sheet().W), FMath::FloorToInt32(V * Sheet().H)); return Moving.IndexOfByPredicate([&](const FMoving& M) { return M.Texture == Tex && M.To.Contains(At); });
}
int32 MCItemModels::AnimState(int32 I) { return Moving.IsValidIndex(I) ? Moving[I].Stamp : -1; }
const uint8* MCItemModels::AnimPixels(const FString& Tex) { const int32* I = MovingPack.Find(Tex); return I && Moving[*I].Now ? Moving[*I].Now.P.GetData() : nullptr; }
void MCItemModels::TickSheet(int64 Tick) { Time = Tick; for (FMoving& M : Moving) if (M.Go(Time)) { if (M.Texture == SheetName) Copy(M.Now, FIntPoint(0, 0), Live(), M.To.Min, M.To.Size()); MCWorldTexture_Patch(M.Texture, M.To.Min.X, M.To.Min.Y, M.To.Width(), M.To.Height(), M.Now.P.GetData()); } }

void MCItemForms_ForgetBounds();
void MCItemModels::ReloadPackSheet() // the pictures of the packs of now into the sheet; it grows as a whole when they are finer, so every place on it stays right
{
	Known.Reset(); MCItemForms_ForgetBounds(); Moving.Reset(); MovingPack.Reset(); ShineForget(); FMCFlatPicture& S = Live(); const FMCFlatPicture& Base = Plain(); if (!Base) return; int32 Theirs = 0, Finer = 1; TArray<FMoving> New;
	for (const auto& P : Places()) { FMoving M; if (P.Value.Width() < 1 || P.Value.Height() < 1 || !Frames(P.Key, M)) continue; M.Texture = SheetName; M.To = P.Value; Finer = FMath::Max(Finer, FMath::DivideAndRoundUp(M.Frame.X, P.Value.Width())); Theirs += GMCServerPackTextures.Contains(MCAtlas_TexturePath(P.Key)); New.Add(MoveTemp(M)); }
	Finer = FMath::Clamp(Finer, 1, FMath::Max(8192 / FMath::Max(Base.W, Base.H), 1)); const bool bGrew = S.W != Base.W * Finer; if (Finer == 1) S = Base; else { S.W = Base.W * Finer; S.H = Base.H * Finer; S.P.SetNumUninitialized((int64)S.W * S.H * 4); uint32* To = (uint32*)S.P.GetData(); for (int32 Y = 0; Y < S.H; ++Y) for (int32 X = 0; X < S.W; ++X) FMemory::Memcpy(To++, Base.At(X / Finer, Y / Finer), 4); }
	for (FMoving& M : New) { M.To = FIntRect(M.To.Min * Finer, M.To.Max * Finer); const bool bMoves = M.Shown.Num() > 1; if (bMoves) M.Go(Time); else M.Show(M.First(), M.First(), 0, M.Now, M.To.Size()); Copy(M.Now, FIntPoint(0, 0), S, M.To.Min, M.To.Size()); if (bMoves) Moving.Add(MoveTemp(M)); }
	FMCFlatPicture& B = Blocks(); const TArray<uint8>& Px = MCAtlasPixels(); if (B && Px.Num() >= (int64)MCAtlas().W * MCAtlas().H * 4) B = { MCAtlas().W, MCAtlas().H, Px }; static bool bHad = false; const bool bWas = bHad; bHad = Theirs > 0; if (!Theirs && !bWas && !bGrew && !Moving.Num()) return; ToCard(); // nothing of a pack, now or before: the card has it already
	UE_LOG(LogMCUnreal, Log, TEXT("ITEMS: %d sheet rectangles redrawn from the pack pictures (x%d), %d animated"), Theirs, Finer, Moving.Num());
}
