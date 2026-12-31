#include "Gui/MCItemIcon.h"
#include "Engine/Texture2D.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCSkins.h"
#include "MCMat.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "RHITypes.h"
#include "Render/MCGlint.h"
#include "Render/MCLook.h"
#include "Render/MCTextureUtil.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

namespace
{
// ---- the pictures the models show ----

struct FPicture { int32 W = 0, H = 0; TArray<uint8> Own; const uint8* Px = nullptr; const uint8* At(double U, double V) const { const int32 X = FMath::Min((int32)(FMath::Frac(U) * W), W - 1), Y = FMath::Min((int32)(FMath::Frac(V) * H), H - 1); return Px + ((int64)Y * W + X) * 4; } }; // blue, green, red, alpha, the top row first
TMap<FString, TUniquePtr<FPicture>> Pictures; bool OnSheet(const FString& Name) { return Name == TEXT("mcitemsprites"); } bool OfPack(const FString& Name) { return Name.StartsWith(TEXT("pk/")); }
const FPicture& Picture(const FString& Name) // as it is now: what moves shows the frame of this tick
{
	TUniquePtr<FPicture>& P = Pictures.FindOrAdd(Name); if (!P) P = MakeUnique<FPicture>(); if (OnSheet(Name)) { P->Px = MCItemModels::SheetView(P->W, P->H); return *P; }
	if (!P->Px) // once
	{
		if (OfPack(Name)) { FString N = Name.Mid(3); if (const int32 I = N.Find(TEXT("/")); I >= 0) N[I] = TEXT(':'); MCPackItem_Picture(N, P->W, P->H, P->Own); } else if (!MCSkin_Picture(Name, P->W, P->H, P->Own))
		{
			TArray<uint8> File; if (const FMCPackTexture* T = MCPack_Texture(TEXT("textures/") + Name + TEXT(".png"))) { P->W = T->W; P->H = T->H; P->Own = T->BGRA; } else if (!FFileHelper::LoadFileToArray(File, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Name + TEXT(".png"))) || !MCDecodePngToBGRA(File, P->W, P->H, P->Own)) { UE_LOG(LogMCUnreal, Warning, TEXT("ICON: no texture %s"), *Name); P->W = P->H = 0; }
		}
	}
	const uint8* Moves = OfPack(Name) ? MCItemModels::AnimPixels(Name) : nullptr; static const uint8 Nothing[4] = {}; P->Px = Moves ? Moves : P->Own.Num() ? P->Own.GetData() : Nothing; return *P;
}

// ---- drawing a model into a picture ----

void LightFrom(bool bBlock) // two lamps; what looks like a block stands turned under them
{
	FMCPose P; if (bBlock) { P.Scale(1, -1, 1); P.Rot(YP, 1.0821041); P.Rot(XP, 3.2375858); } P.Rot(YP, -UE_DOUBLE_PI / 8); P.Rot(XP, UE_DOUBLE_PI * 3 / 4); for (const int32 I : { 0, 1 }) { const FVector D = (I ? FVector(-0.2, 1, 0.7) : FVector(0.2, 1, -0.7)).GetSafeNormal(); GMCModelLight[I] = P.Point(D.X, D.Y, D.Z).GetSafeNormal(); }
}
struct FCorner { double X, Y, Near; FVector2D Uv, Shine; FVector3d Ink; };
struct FFace { FCorner C[3]; const FPicture* Of; bool bClear; double Far; };
struct FCanvas // the nearest pixel of the picture, sharp edges, nearer things over farther ones
{
	int32 W, H; TArray<FVector4f> Ink; TArray<float> Near; TArray<FVector2f>* Shine; // Ink times how much of it is there; Shine: where each pixel lies on the pattern of the shine
	FCanvas(FIntPoint Size, TArray<FVector2f>* InShine) : W(Size.X), H(Size.Y), Shine(InShine) { Ink.SetNumZeroed(W * H); Near.Init(-MAX_flt, W * H); if (Shine) Shine->Init(FVector2f::ZeroVector, W * H); }
	void Draw(const FFace& F)
	{
		const FCorner *A = &F.C[0], *B = &F.C[1], *C = &F.C[2]; double Area = (B->X - A->X) * (C->Y - A->Y) - (C->X - A->X) * (B->Y - A->Y); if (FMath::Abs(Area) < 1e-9) return; if (Area < 0) { Swap(B, C); Area = -Area; }
		struct FSide { double Dx, Dy, At; bool bMine; }; FSide S[3]; const FCorner* Of[3] = { A, B, C }; for (int32 I = 0; I < 3; ++I) { const FCorner &P = *Of[(I + 1) % 3], &Q = *Of[(I + 2) % 3]; const double X = Q.X - P.X, Y = Q.Y - P.Y; S[I] = { -Y / Area, X / Area, (Y * P.X - X * P.Y) / Area, Y < 0 || (Y == 0 && X > 0) }; } // how much of a corner is in a pixel; an edge that two faces share belongs to one of them
		const int32 X0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min3(A->X, B->X, C->X))), X1 = FMath::Min(W, FMath::CeilToInt32(FMath::Max3(A->X, B->X, C->X)) + 1), Y0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min3(A->Y, B->Y, C->Y))), Y1 = FMath::Min(H, FMath::CeilToInt32(FMath::Max3(A->Y, B->Y, C->Y)) + 1); const double Edge = 1e-9 / Area;
		for (int32 Y = Y0; Y < Y1; ++Y) for (int32 X = X0; X < X1; ++X)
		{
			double Part[3]; bool bIn = true; for (int32 I = 0; I < 3 && bIn; ++I) { Part[I] = S[I].At + S[I].Dx * (X + 0.5) + S[I].Dy * (Y + 0.5); bIn = Part[I] > (S[I].bMine ? -Edge : Edge); } if (!bIn) continue; const auto Mix = [&](auto FCorner::* V) { return A->*V * Part[0] + B->*V * Part[1] + C->*V * Part[2]; };
			const int32 I = Y * W + X; const float Z = (float)Mix(&FCorner::Near); if (Z < Near[I]) continue; const FVector2D Uv = Mix(&FCorner::Uv); const uint8* P = F.Of->At(Uv.X, Uv.Y); if (P[3] < 26) continue; Near[I] = Z; const FVector3d K = Mix(&FCorner::Ink); const float There = F.bClear ? P[3] / 255.0f : 1;
			Ink[I] = Ink[I] * (1 - There) + FVector4f((float)(P[2] * K.X), (float)(P[1] * K.Y), (float)(P[0] * K.Z), 1) * There; if (Shine) (*Shine)[I] = FVector2f(Mix(&FCorner::Shine));
		}
	}
	void Take(TArray<FColor>& Out) const { Out.SetNumUninitialized(W * H); const auto Byte = [](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(V), 0, 255); }; for (int32 I = 0; I < W * H; ++I) { const FVector4f& K = Ink[I]; Out[I] = K.W > 0 ? FColor(Byte(K.X / K.W), Byte(K.Y / K.W), Byte(K.Z / K.W), Byte(K.W * 255)) : FColor(0, 0, 0, 0); } }
};
struct FMoves { TArray<int32> Which, Stood; void Note() { Stood.Reset(); for (const int32 I : Which) Stood.Add(MCItemModels::AnimState(I)); } bool Stale() const { for (int32 I = 0; I < Which.Num(); ++I) if (MCItemModels::AnimState(Which[I]) != Stood[I]) return true; return false; } }; // the moving pictures in an icon, and how they were when it was drawn
void Paint(int32 ViewId, int32 Size, const FMCItemTints* Tint, int32 Seed, FIntRect Box, TArray<FColor>& Out, TArray<FVector2f>* Shine, FMoves* Moves)
{
	FMCItemMeshes All; TMap<FString, TArray<FVector2D>> Paper; { TGuardValue<FVector> L0(GMCModelLight[0], GMCModelLight[0]), L1(GMCModelLight[1], GMCModelLight[1]); LightFrom(MCItemModels::UsesBlockLight(ViewId, EMCItemContext::Gui, Tint)); TGuardValue<TMap<FString, TArray<FVector2D>>*> Give(MCItemModels::DecalUV, Shine && MCItemModels::IsSpecialGlint(ViewId) ? &Paper : nullptr);
		FMCPose P; P.Translate(Size / 2.0 - Box.Min.X, Size / 2.0 - Box.Min.Y, 0); P.Scale(Size, -Size, Size); MCItemModels::Emit(ViewId, EMCItemContext::Gui, P, FVector2D(240, 240), All, FVector::ZeroVector, 255, Tint, Seed); }
	TArray<FFace> Faces; for (const auto& Pair : All)
	{
		FString Name = Pair.Key; if (Name.StartsWith(TEXT("glint/"))) continue; const bool bClear = Name.RemoveFromEnd(TEXT("|t")), bFlat = OnSheet(Name) || OfPack(Name); const FPicture& P = Picture(Name); if (!P.W || !P.H) continue; const FMCModelMesh& M = Pair.Value; const TArray<FVector2D>* On = Paper.Find(Pair.Key); if (On && On->Num() != M.P.Num()) On = nullptr;
		for (int32 T = 0; T + 2 < M.T.Num(); T += 3)
		{
			FFace F; F.Of = &P; F.bClear = bClear; F.Far = 0; FVector2D Mid(0, 0); for (int32 K = 0; K < 3; ++K) { const int32 V = M.T[T + K]; const FVector2D Uv(M.UV[V].X, 1 - M.UV[V].Y); const FColor& C = M.C[V]; F.C[K] = { M.P[V].X / 100, M.P[V].Z / 100, M.P[V].Y / 100, Uv, On ? (*On)[V] * 8 : Uv * (bFlat ? 8 : 0.5), FVector3d(C.R, C.G, C.B) / 255 }; F.Far += F.C[K].Near; Mid += Uv / 3; }
			if (bFlat) { if (Moves) if (const int32 A = MCItemModels::AnimAt(Name, Mid.X, Mid.Y); A >= 0) Moves->Which.AddUnique(A); if (M.N[M.T[T]].Y <= 0) continue; } Faces.Add(F); // flat ones have a back of their own
		}
	}
	Faces.StableSort([](const FFace& A, const FFace& B) { return A.bClear != B.bClear ? B.bClear : A.bClear && A.Far < B.Far; }); FCanvas To(Box.Size(), Shine); for (const FFace& F : Faces) To.Draw(F); To.Take(Out); if (Moves) Moves->Note(); // what one sees through comes last, from far to near
}

// ---- the shine ----

constexpr int32 Wide = 512; TArray<FColor> Pattern; double PatternFor = -1; // the pattern of the shine, smooth, as strong as the option says, already as it is added to a pixel
void MakePattern(double Strength)
{
	if (PatternFor == Strength && Pattern.Num()) return; PatternFor = Strength; Pattern.Init(FColor(0, 0, 0, 0), Wide * Wide); const FPicture& P = Picture(TEXT("gui/enchanted_glint_item")); if (!P.W || !P.H) return;
	for (int32 Y = 0; Y < Wide; ++Y) for (int32 X = 0; X < Wide; ++X)
	{
		const FVector2D At((X + 0.5) / Wide - 0.5 / P.W, (Y + 0.5) / Wide - 0.5 / P.H); const double Fx = FMath::Frac(At.X * P.W), Fy = FMath::Frac(At.Y * P.H); FVector3d Sum(0); for (int32 K = 0; K < 4; ++K) { const uint8* C = P.At(At.X + (K & 1) / (double)P.W, At.Y + (K >> 1) / (double)P.H); Sum += FVector3d(C[2], C[1], C[0]) / 255 * ((K & 1 ? Fx : 1 - Fx) * (K >> 1 ? Fy : 1 - Fy)); }
		const auto Byte = [Strength](double V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(V * Strength) * 255), 0, 255); }; Pattern[Y * Wide + X] = FColor(Byte(Sum.X), Byte(Sum.Y), Byte(Sum.Z), 0);
	}
}

// With Fabulous and Ultra the world draws the glint itself (MCLit.ush MCEnchant); the icons get a calm one of the same kind: two veils of violet and blue light that drift over each other, and a fine bright rim
const TArray<FColor>& LookVeil() // 256 x 256, repeats
{
	static TArray<FColor> V; if (V.Num()) return V; V.SetNumUninitialized(65536); for (int32 y = 0; y < 256; ++y) for (int32 x = 0; x < 256; ++x)
	{
		const double A = x * UE_DOUBLE_TWO_PI / 256, B = y * UE_DOUBLE_TWO_PI / 256, W = 0.9 * FMath::Sin(A + 0.7 * FMath::Sin(B)) + 0.6 * FMath::Sin(2 * B + A), Band = FMath::Pow(0.5 + 0.5 * FMath::Sin(2 * A + B + 1.4 * W), 6.0), Blue = 0.5 + 0.5 * FMath::Sin(B * 2 - A + W); const auto Q = [](double F) { return (uint8)FMath::Clamp(FMath::RoundToInt32(F * 255), 0, 255); };
		V[y * 256 + x] = FColor(Q((0.05 + 0.42 * Band) * FMath::Lerp(1.0, 0.25, Blue)), Q((0.02 + 0.24 * Band) * FMath::Lerp(0.35, 1.0, Blue)), Q(0.10 + 0.58 * Band), 0);
	}
	return V;
}
void LookFoil(TArray<FColor>& Px, double Strength)
{
	const int32 S = FMath::RoundToInt32(FMath::Sqrt((double)Px.Num())); if (S * S != Px.Num() || Strength <= 0.0) return; const TArray<FColor>& V = LookVeil(); const double T = FPlatformTime::Seconds() * GMCOptions.Get(TEXT("glintSpeed")) * 2.0; const int32 Ax = (int32)FMath::Fmod(T * 23.0, 256.0), Ay = (int32)FMath::Fmod(T * 9.0, 256.0), Bx = (int32)FMath::Fmod(T * 14.0, 256.0), By = (int32)FMath::Fmod(T * 19.0, 256.0), K = FMath::RoundToInt32(Strength * 280.0), Step = FMath::Max(1, 190 / S); const TArray<FColor> Was = Px; const int32 Rim = (int32)(26.0 * Strength * (1.0 + 0.35 * FMath::Sin(T * 2.1)));
	for (int32 y = 0; y < S; ++y) for (int32 x = 0; x < S; ++x)
	{
		FColor& C = Px[y * S + x]; if (!C.A) continue; const FColor &A = V[((y * Step + Ay) & 255) * 256 + ((x * Step + Ax) & 255)], &B = V[((x * Step + By) & 255) * 256 + ((y * Step + Bx) & 255)]; const bool bRim = x == 0 || y == 0 || x == S - 1 || y == S - 1 || !Was[y * S + x - 1].A || !Was[y * S + x + 1].A || !Was[(y - 1) * S + x].A || !Was[(y + 1) * S + x].A;
		const auto Add = [K](uint8 V0, int32 L, int32 R) { return (uint8)FMath::Min(255, V0 + (L * K >> 8) * (300 - V0) / 300 + R); }; C.R = Add(C.R, FMath::Max(A.R, B.R), bRim ? Rim : 0); C.G = Add(C.G, FMath::Max(A.G, B.G), bRim ? Rim / 2 : 0); C.B = Add(C.B, FMath::Max(A.B, B.B), bRim ? Rim * 2 : 0);
	}
}

struct FShine // a picture without it, and where each of its pixels lies on the pattern, turned by ten degrees
{
	TArray<FColor> Bare; TArray<FIntPoint> At; uint64 Frame = 0;
	void Set(const TArray<FColor>& Px, const TArray<FVector2f>& Uv) { Bare = Px; At.SetNumUninitialized(Uv.Num()); const FVector2D X = FVector2D(FMath::Cos(UE_DOUBLE_PI / 18), FMath::Sin(UE_DOUBLE_PI / 18)) * Wide; for (int32 I = 0; I < Uv.Num(); ++I) At[I] = FIntPoint(FMath::FloorToInt32(Uv[I].X * X.X - Uv[I].Y * X.Y), FMath::FloorToInt32(Uv[I].X * X.Y + Uv[I].Y * X.X)); }
	bool Next(TArray<FColor>& Px) // false: this picture has it already
	{
		if (Frame == GFrameCounter) return false; Frame = GFrameCounter; Px = Bare; const double Strength = GMCOptions.Get(TEXT("glintStrength")); if (MCLook_On()) { LookFoil(Px, Strength); return true; } MakePattern(Strength); FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000), O); const FIntPoint By(FMath::RoundToInt32(-O.O0 * Wide), FMath::RoundToInt32(O.O1 * Wide));
		for (int32 I = 0; I < Px.Num(); ++I) if (FColor& C = Px[I]; C.A) { const FColor& Add = Pattern[((At[I].Y + By.Y) & (Wide - 1)) * Wide + ((At[I].X + By.X) & (Wide - 1))]; C.R = (uint8)FMath::Min(255, C.R + Add.R); C.G = (uint8)FMath::Min(255, C.G + Add.G); C.B = (uint8)FMath::Min(255, C.B + Add.B); } return true;
	}
};

// ---- the sheet with all icons ----

struct FIcon { int32 ViewId, Seed; bool bShines; TOptional<FMCItemTints> Tint; int32 Place = -1; FMoves Moves; TUniquePtr<FShine> Shine; }; // Place -1: there is nothing to see
UTexture2D* Sheet = nullptr; int32 SheetSize = 1024, IconSize = 0, Used = 0; constexpr int32 Largest = 4096; TMap<int32, FIcon> Icons; struct FBig { FMCBigIcon Is; FMoves Moves; FShine Shine; }; TMap<int32, FBig> Bigs; int32 BigScale = 0;
int32 KeyOf(int32 ViewId, const FMCItemTints* T, bool bShines) // one number for everything that changes the picture; not the seed, or every slot had one of its own
{
	uint32 H = HashCombineFast(ViewId, bShines); if (!T) return (int32)H; for (const int32 V : { T->Dye, (int32)T->bHasPotion, T->PotionColor, T->BaseColor, T->FireworkColors.Num() }) H = HashCombineFast(H, V); for (const int32 V : T->FireworkColors) H = HashCombineFast(H, V); for (const auto& P : T->BannerPatterns) H = HashCombineFast(H, HashCombineFast(GetTypeHash(P.Key), P.Value));
	if (T->Pack) { TArray<FMCPackItemLayer> Layers; uint32 Of = 0; if (MCPackItem_Resolve(*T->Pack, T, EMCItemContext::Gui, Layers, &Of)) H = HashCombineFast(H, Of); } return (int32)H;
}
bool NewSheet(int32 Size) { TArray<uint8> Empty; Empty.SetNumZeroed(Size * Size * 4); UTexture2D* T = MCCreateTextureFromBGRA(TEXT("mcicons"), Empty.GetData(), Size, Size); if (!T) return false; MCMat::Drop(T); if (Sheet) Sheet->RemoveFromRoot(); Sheet = T; SheetSize = Size; return true; }
void Send(int32 Place, const TArray<FColor>& Px)
{
	struct FTask { FUpdateTextureRegion2D To; TArray<FColor> Px; }; const int32 Row = SheetSize / IconSize; const TSharedRef<FTask> T = MakeShared<FTask>(FTask{ FUpdateTextureRegion2D(Place % Row * IconSize, Place / Row * IconSize, 0, 0, IconSize, IconSize), Px }); Sheet->UpdateTextureRegions(0, 1, &T->To, IconSize * 4, 4, (uint8*)T->Px.GetData(), [T](uint8*, const FUpdateTextureRegion2D*) {});
}
void Draw(FIcon& I) // anew, and into its place on the sheet
{
	TArray<FColor> Px; TArray<FVector2f> Uv; I.Moves.Which.Reset(); Paint(I.ViewId, IconSize, I.Tint.GetPtrOrNull(), I.Seed, FIntRect(0, 0, IconSize, IconSize), Px, I.bShines ? &Uv : nullptr, &I.Moves); if (I.Place < 0 && Px.ContainsByPredicate([](const FColor& C) { return C.A > 0; })) I.Place = Used++; if (I.Place < 0) return; Send(I.Place, Px); if (I.bShines) { if (!I.Shine) I.Shine = MakeUnique<FShine>(); I.Shine->Set(Px, Uv); I.Shine->Frame = 0; }
}
}

UTexture2D* MCItemIcon::Texture() { return Sheet; }
void MCItemIcon::Raster(int32 ViewId, int32 Size, TArray<FColor>& Out, const FMCItemTints* Tint) { Paint(ViewId, Size, Tint, 0, FIntRect(0, 0, Size, Size), Out, nullptr, nullptr); }
void MCItemIcon::ReloadPackTextures() { MCItemModels::ReloadPackSheet(); Pictures.Reset(); Pattern.Reset(); Icons.Reset(); Bigs.Reset(); Used = 0; }
bool MCItemIcon::Get(int32 ViewId, int32 Size, FVector4f& UV, const FMCItemTints* Tint, bool bShines, int32 Seed)
{
	if (!Sheet && !NewSheet(SheetSize)) return false; if (Size != IconSize) { IconSize = Size; Icons.Reset(); Used = 0; } const int32 Key = KeyOf(ViewId, Tint, bShines); FIcon* I = Icons.Find(Key); if (!I)
	{
		if (Used >= FMath::Square(SheetSize / Size)) { Used = 0; if (SheetSize < Largest && NewSheet(SheetSize * 2)) for (auto& Old : Icons) { Old.Value.Place = -1; Draw(Old.Value); } else Icons.Reset(); } // full: a larger one, or all from the beginning
		I = &Icons.Add(Key); I->ViewId = ViewId; I->Seed = Seed; I->bShines = bShines; if (Tint) I->Tint = *Tint; Draw(*I);
	}
	else if (I->Place >= 0 && I->Moves.Stale()) Draw(*I); if (I->Place < 0) return false; if (TArray<FColor> Px; I->Shine && I->Shine->Next(Px)) Send(I->Place, Px); const int32 Row = SheetSize / Size; const FVector2f At = FVector2f(I->Place % Row, I->Place / Row) * Size / SheetSize; UV = FVector4f(At.X, At.Y, At.X + (float)Size / SheetSize, At.Y + (float)Size / SheetSize); return true;
}
const FMCBigIcon* MCItemIcon::Big(int32 ViewId, int32 GuiScale, const FMCItemTints* Tint, bool bShines, int32 Seed)
{
	if (!MCPackItem_Oversized(ViewId, Tint)) return nullptr; if (BigScale != GuiScale) { BigScale = GuiScale; Bigs.Reset(); } for (auto It = Bigs.CreateIterator(); It; ++It) if (It->Value.Is.Frame + 2 < GFrameCounter) It.RemoveCurrent(); // gone when nobody shows it any more
	const int32 Key = KeyOf(ViewId, Tint, bShines); FBig* Had = Bigs.Find(Key); FBig& B = Had ? *Had : Bigs.Add(Key); FMCBigIcon& I = B.Is; I.Frame = GFrameCounter; if (!Had)
	{
		I.Key = Key; const FBox Of = MCItemModels::GuiBounds(ViewId, Tint); const FBox2f Edge(FVector2f((float)Of.Min.X, -(float)Of.Max.Y) * 16, FVector2f((float)Of.Max.X, -(float)Of.Min.Y) * 16); const FIntPoint Size(FMath::CeilToInt32(Edge.Max.X - Edge.Min.X), FMath::CeilToInt32(Edge.Max.Y - Edge.Min.Y)); if (Size.GetMax() > 16 && Size.GetMax() <= Largest) { const FIntPoint From(8 + FMath::FloorToInt32(Edge.Min.X), 8 - FMath::FloorToInt32(-Edge.Min.Y)); I.Rect = FIntRect(From, From + Size); I.Scale = FMath::Clamp(Largest / Size.GetMax(), 1, GuiScale); }
	}
	if (I.Rect.IsEmpty()) return nullptr; static int32 Version = 0; if (!Had || B.Moves.Stale()) { TArray<FVector2f> Uv; B.Moves.Which.Reset(); Paint(ViewId, 16 * I.Scale, Tint, Seed, FIntRect(I.Rect.Min * I.Scale, I.Rect.Max * I.Scale), I.Px, bShines ? &Uv : nullptr, &B.Moves); I.Version = ++Version; if (bShines) { B.Shine.Set(I.Px, Uv); B.Shine.Frame = 0; } } if (bShines && B.Shine.Next(I.Px)) I.Version = ++Version; return &I; // empty: it fits into its slot, an ordinary icon does
}
