#include "Entity/MCModelDraw.h"
#include "RenderingThread.h"
#include "Entity/MCSkins.h"
#include "TextureResource.h"
#include "MCUnreal.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCChunkActor.h"
#include "Render/MCTextureUtil.h"
#include "Net/MCServerPacks.h"

extern const FColor GMCDye[16] = { FColor(0xF9,0xFF,0xFE), FColor(0xF9,0x80,0x1D), FColor(0xC7,0x4E,0xBD), FColor(0x3A,0xB3,0xDA), FColor(0xFE,0xD8,0x3D), FColor(0x80,0xC7,0x1F), FColor(0xF3,0x8B,0xAA), FColor(0x47,0x4F,0x52), FColor(0x9D,0x9D,0x97), FColor(0x16,0x9C,0x9C), FColor(0x89,0x32,0xB8), FColor(0x3C,0x44,0xAA), FColor(0x83,0x54,0x32), FColor(0x5E,0x7C,0x16), FColor(0xB0,0x2E,0x26), FColor(0x1D,0x1D,0x21) }; // DyeColor.textureDiffuseColor

bool MCModels_Load()
{
	static const bool bOk = []
	{
		TArray<uint8> B; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcentities.bin");
		const bool b = FFileHelper::LoadFileToArray(B, *Path) && mcm::LoadEntityData(std::vector<std::uint8_t>(B.GetData(), B.GetData() + B.Num()));
		if (b) UE_LOG(LogMCUnreal, Log, TEXT("MOBS: %d model layers, %d animations"), (int32)mcm::Layers().size(), (int32)mcm::Animations().size())
		else UE_LOG(LogMCUnreal, Error, TEXT("MOBS: cannot load %s (run Tools/java/run_dump_entities.sh)"), *Path);
		return b;
	}();
	return bOk;
}

bool MCMob_TextureExists(const FString& Name) { static TMap<FString, bool> M; if (const bool* b = M.Find(Name)) return *b; return M.Add(Name, FPaths::FileExists(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob") / Name + TEXT(".png"))); }

// textures/entity/<Name>.png as a world material.
UMaterialInterface* MCMob_Material(const FString& Name, bool bTranslucent) { return MCWorldTextureMaterial(TEXT("mob/") + Name, bTranslucent); }

static TMap<FString, UTexture2D*> Texs; // world textures by name
static TSet<FString> TexFiles, TexPacked, TexBad; // names read from a picture file; those that show a server pack's picture now; those without a picture
static TMap<FString, UMaterialInterface*> TexMats;

// A world texture's pixels, top row first: the server pack's picture, else the game's own.
bool MCPackItem_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // World/MCPackItems.cpp
static bool ReadWorldTexture(const FString& Name, int32& W, int32& H, TArray<uint8>& Px, bool& bPack)
{
	if (Name.StartsWith(TEXT("pk/"))) { bPack = true; FString N = Name.Mid(3); const int32 S = N.Find(TEXT("/")); if (S >= 0) N[S] = TEXT(':'); return MCPackItem_Picture(N, W, H, Px); } // "pk/<namespace>/<path>": the picture of a pack model
	if (MCSkin_Picture(Name, W, H, Px)) { bPack = false; return true; }
	const FMCGPackTexture* O = GMCServerPackTextures.Num() ? MCPackWorldTexture(Name) : nullptr;
	bPack = O != nullptr; if (O) { W = O->W; H = O->H; Px = O->BGRA; return true; }
	if (Name.Contains(TEXT(":")) || Name.StartsWith(TEXT("mob/@"))) return MCPackItem_Picture(TEXT("mcunreal:missing"), W, H, Px); // another namespace has no files here: the missing picture (black and purple) until a pack brings it
	TArray<uint8> Png; return FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Name + TEXT(".png"))) && MCDecodePngToBGRA(Png, W, H, Px);
}

bool MCWorldTexture_Pixels(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA) { bool bPack = false; return ReadWorldTexture(Name, W, H, BGRA, bPack); }

// The packs changed: refill the textures in place, so every material that uses them stays valid.
void MCWorldTexture_ReloadPacks()
{
	for (const FString& Name : TexFiles)
	{
		UTexture2D* T = Texs.FindRef(Name); if (!T) continue;
		TArray<uint8> Px; int32 W = 0, H = 0; bool bPack = false; const bool bWas = TexPacked.Contains(Name);
		if (!bWas && !GMCServerPackTextures.Num()) continue;
		if (!bWas && !MCPackWorldTexture(Name)) continue;
		if (!ReadWorldTexture(Name, W, H, Px, bPack) || Px.Num() < W * H * 4) continue;
		if (bPack) TexPacked.Add(Name); else TexPacked.Remove(Name);
		FlushRenderingCommands(); FTexturePlatformData* D = T->GetPlatformData(); D->SizeX = W; D->SizeY = H; FTexture2DMipMap& M = D->Mips[0]; M.SizeX = W; M.SizeY = H;
		M.BulkData.Lock(LOCK_READ_WRITE); uint8* B = (uint8*)M.BulkData.Realloc((int64)W * H * 4);
		for (int32 y = 0; y < H; ++y) FMemory::Memcpy(B + (SIZE_T)(H - 1 - y) * W * 4, Px.GetData() + (SIZE_T)y * W * 4, W * 4);
		M.BulkData.Unlock(); T->UpdateResource();
	}
	TexBad.Empty(); for (auto It = TexMats.CreateIterator(); It; ++It) if (!It.Value()) It.RemoveCurrent(); // a pack may bring a picture that was missing
}

void MCWorldTexture_Set(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px)
{
	if (Px.Num() < W * H) return;
	UTexture2D*& T = Texs.FindOrAdd(Name);
	if (!T)
	{
		T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8); T->SRGB = false; T->CompressionSettings = TC_VectorDisplacementmap; T->Filter = TF_Nearest; T->NeverStream = true;
		uint8* D = (uint8*)T->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE); for (int32 y = 0; y < H; ++y) FMemory::Memcpy(D + (SIZE_T)(H - 1 - y) * W * 4, Px.GetData() + y * W, W * 4); // bottom row first
		T->GetPlatformData()->Mips[0].BulkData.Unlock(); T->AddToRoot(); T->UpdateResource(); return;
	}
	uint8* Buf = (uint8*)FMemory::Malloc((SIZE_T)W * H * 4); for (int32 y = 0; y < H; ++y) FMemory::Memcpy(Buf + (SIZE_T)(H - 1 - y) * W * 4, Px.GetData() + y * W, W * 4);
	FUpdateTextureRegion2D* Reg = new FUpdateTextureRegion2D(0, 0, 0, 0, W, H);
	T->UpdateTextureRegions(0, 1, Reg, W * 4, 4, Buf, [](uint8* B, const FUpdateTextureRegion2D* Rg) { FMemory::Free(B); delete Rg; });
}

void MCWorldTexture_Patch(const FString& Name, int32 X, int32 Y, int32 W, int32 H, const uint8* BgraTopFirst) // Q485c: the unifont pages grow one glyph at a time (MCGuiDraw.cpp UniFind)
{
	UTexture2D* T = Texs.FindRef(Name); if (!T || !BgraTopFirst || W <= 0 || H <= 0) return;
	FTexturePlatformData* D = T->GetPlatformData(); if (!D || X + W > D->SizeX || Y + H > D->SizeY) return;
	TArray<uint8> Buf; Buf.SetNumUninitialized(W * H * 4); // rows bottom-up like MCWorldTexture_Set :70
	for (int32 y = 0; y < H; ++y) FMemory::Memcpy(&Buf[(SIZE_T)(H - 1 - y) * W * 4], BgraTopFirst + (SIZE_T)y * W * 4, W * 4);
	const int32 TY = D->SizeY - Y - H; // the texture stores the bottom row first, so picture row Y sits at TY from the top
	FUpdateTextureRegion2D* Reg = new FUpdateTextureRegion2D(X, TY, 0, 0, W, H);
	uint8* B = (uint8*)FMemory::Malloc((SIZE_T)W * H * 4); FMemory::Memcpy(B, Buf.GetData(), Buf.Num());
	T->UpdateTextureRegions(0, 1, Reg, W * 4, 4, B, [](uint8* Q, const FUpdateTextureRegion2D* R) { FMemory::Free(Q); delete R; });
}

UTexture2D* MCWorldTexture(const FString& Name)
{
	if (TexBad.Contains(Name)) return nullptr;
	UTexture2D*& T = Texs.FindOrAdd(Name);
	if (!T)
	{
		TArray<uint8> Px; int32 W = 0, H = 0; bool bPack = false;
		if (!ReadWorldTexture(Name, W, H, Px, bPack) || Px.Num() < W * H * 4) { UE_LOG(LogMCUnreal, Warning, TEXT("MOBS: no texture %s"), *Name); TexBad.Add(Name); return nullptr; }
		TexFiles.Add(Name); if (bPack) TexPacked.Add(Name);
		T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		T->SRGB = false; T->CompressionSettings = TC_VectorDisplacementmap; T->Filter = TF_Nearest; T->NeverStream = true;
		uint8* D = (uint8*)T->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		for (int32 y = 0; y < H; ++y) FMemory::Memcpy(D + (SIZE_T)(H - 1 - y) * W * 4, Px.GetData() + (SIZE_T)y * W * 4, W * 4); // world materials expect the bottom row first
		T->GetPlatformData()->Mips[0].BulkData.Unlock(); T->AddToRoot(); T->UpdateResource();
	}
	return T;
}

UMaterialInterface* MCWorldTextureMaterial(const FString& Name, bool bTranslucent, bool bFade, bool bThrough, bool bGlow)
{
	TMap<FString, UMaterialInterface*>& Mats = TexMats; const FString Key = Name + (bTranslucent ? TEXT("|t") : TEXT("")) + (bFade ? TEXT("|a") : TEXT("")) + (bThrough ? TEXT("|s") : TEXT("")) + (bGlow ? TEXT("|g") : TEXT("")); if (UMaterialInterface** M = Mats.Find(Key)) return *M;
	UTexture2D* T = MCWorldTexture(Name); if (!T) return Mats.Add(Key, nullptr);
	UMaterialInterface* Mat = MCMakeWorldMaterial(*(TEXT("MC_Mob_") + Key.Replace(TEXT("/"), TEXT("_")).Replace(TEXT("|"), TEXT("_"))), T, bTranslucent, !bFade || bThrough || bGlow, bFade, false, bThrough, bGlow);
	if (UMaterialInstanceDynamic* D = bTranslucent ? nullptr : Cast<UMaterialInstanceDynamic>(Mat)) D->SetScalarParameterValue(TEXT("Cutout"), 0.1f);
	return Mats.Add(Key, Mat);
}


FVector GMCModelLight[2] = { FVector(0.2, 1.0, -0.7).GetSafeNormal(), FVector(-0.2, 1.0, 0.7).GetSafeNormal() };

// ModelPart.render + entity.vsh: minecraft_mix_light with Lighting's level lights.
// SheetedDecalTextureGenerator.setNormal (:75-84): the texture follows the block, not the model: one tile per block, by the nearest direction of the face.
// The ten stages lie side by side in one strip, so the picture can not repeat by itself: a face that reaches over the edge of a block (a sign that is turned, a banner) is cut there. Until 1.0.3 the rest was stretched.
void MCModel_CrackUV(FMCModelMesh& O, int32 First, int32 Stage)
{
	struct FPt { FVector P; double U, V; }; const int32 Num = (O.P.Num() - First) / 4; if (Num <= 0) return; const TArray<FVector> P(O.P.GetData() + First, Num * 4), Ns(O.N.GetData() + First, Num * 4); const TArray<FColor> Cs(O.C.GetData() + First, Num * 4); const bool bLight = O.L.Num() >= O.P.Num(); TArray<FVector2D> Ls; if (bLight) Ls.Append(O.L.GetData() + First, Num * 4);
	while (O.T.Num() && O.T.Last() >= First) O.T.Pop(EAllowShrinking::No); O.P.SetNum(First); O.N.SetNum(First); O.C.SetNum(First); O.UV.SetNum(First); if (bLight) O.L.SetNum(First);
	for (int32 Q = 0; Q < Num; ++Q)
	{
		const int32 B = Q * 4; const FVector N(Ns[B].X, Ns[B].Z, Ns[B].Y); const double D[6] = { -N.Y, N.Y, -N.Z, N.Z, -N.X, N.X }; int32 F = 0; for (int32 i = 1; i < 6; ++i) if (D[i] > D[F] + 1e-6) F = i;
		FPt K[4]; double U0 = 1e9, V0 = 1e9, U1 = -1e9, V1 = -1e9;
		for (int32 k = 0; k < 4; ++k)
		{
			const double X = P[B + k].X / 100.0, Y = P[B + k].Z / 100.0, Z = P[B + k].Y / 100.0; K[k] = { P[B + k], F <= 1 ? X : F == 2 ? -X : F == 3 ? X : F == 4 ? -Z : Z, F == 0 ? -Z : F == 1 ? Z : -Y };
			U0 = FMath::Min(U0, K[k].U); V0 = FMath::Min(V0, K[k].V); U1 = FMath::Max(U1, K[k].U); V1 = FMath::Max(V1, K[k].V);
		}
		const int32 Ua = FMath::FloorToInt32(U0 + 0.02), Va = FMath::FloorToInt32(V0 + 0.02), Ub = FMath::Max(Ua, FMath::CeilToInt32(U1 - 0.02) - 1), Vb = FMath::Max(Va, FMath::CeilToInt32(V1 - 0.02) - 1); // a face that is a hair wider than the block still is one piece
		for (int32 v = Va; v <= FMath::Min(Vb, Va + 7); ++v) for (int32 u = Ua; u <= FMath::Min(Ub, Ua + 7); ++u)
		{
			TArray<FPt, TInlineAllocator<12>> Poly(K, 4), Next; const auto Cut = [&](auto Side) // keeps what lies where Side >= 0
			{
				Next.Reset(); for (int32 i = 0; i < Poly.Num(); ++i) { const FPt &A = Poly[i], &C = Poly[(i + 1) % Poly.Num()]; const double a = Side(A), c = Side(C); if (a >= 0) Next.Add(A); if ((a >= 0) != (c >= 0)) { const double t = a / (a - c); Next.Add({ A.P + (C.P - A.P) * t, A.U + (C.U - A.U) * t, A.V + (C.V - A.V) * t }); } } Poly = Next;
			};
			if (u > Ua) Cut([&](const FPt& A) { return A.U - u; }); if (u < Ub) Cut([&](const FPt& A) { return u + 1 - A.U; }); if (v > Va) Cut([&](const FPt& A) { return A.V - v; }); if (v < Vb) Cut([&](const FPt& A) { return v + 1 - A.V; }); if (Poly.Num() < 3) continue;
			const int32 V = O.P.Num(); for (const FPt& A : Poly) { O.P.Add(A.P); O.N.Add(Ns[B]); O.C.Add(Cs[B]); if (bLight) O.L.Add(Ls[B]); O.UV.Add(FVector2D((Stage + FMath::Clamp(A.U - u, 0.0, 1.0)) * 0.1, 1.0 - FMath::Clamp(A.V - v, 0.0, 1.0))); } for (int32 i = 2; i < Poly.Num(); ++i) O.T.Append({ V, V + i - 1, V + i });
		}
	}
}

void MCModel_Emit(const mcm::ModelPart& P, FMCPose Ps, const FColor& Tint, uint8 Overlay, double Lift, FMCModelMesh& O, const FVector& Origin)
{
	if (!P.visible) return;
	Ps.Translate(P.x / 16.0, P.y / 16.0, P.z / 16.0);
	if (P.zRot != 0) Ps.Rot(ZP, P.zRot); if (P.yRot != 0) Ps.Rot(YP, P.yRot); if (P.xRot != 0) Ps.Rot(XP, P.xRot);
	if (P.xScale != 1 || P.yScale != 1 || P.zScale != 1) Ps.Scale(P.xScale, P.yScale, P.zScale);
	const FVector L0 = GMCModelLight[0], L1 = GMCModelLight[1];
	if (!P.skipDraw) for (const mcm::Polygon& G : P.Def->Faces)
	{
		const FVector N = Ps.Normal(G.Normal[0], G.Normal[1], G.Normal[2]); const double Li = FMath::Min(1.0, (FMath::Max(0.0, L0 | N) + FMath::Max(0.0, L1 | N)) * 0.6 + 0.4);
		const FColor C((uint8)(Tint.R * Li + 0.5), (uint8)(Tint.G * Li + 0.5), (uint8)(Tint.B * Li + 0.5), Overlay); const int32 B = O.P.Num();
		// A lifted layer grows the whole box: with the faces only pushed outwards, gaps open along the box edges and the body below shows as pale lines.
		FVector Grow[4] = { N * Lift, N * Lift, N * Lift, N * Lift };
		if (Lift != 0)
		{
			auto At = [&](int32 i) { return Ps.Point(G.V[i].x / 16.0, G.V[i].y / 16.0, G.V[i].z / 16.0); };
			const FVector E1 = (At(1) - At(0)).GetSafeNormal() * Lift, E2 = (At(3) - At(0)).GetSafeNormal() * Lift;
			Grow[0] += -E1 - E2; Grow[1] += E1 - E2; Grow[2] += E1 + E2; Grow[3] += E2 - E1;
		}
		int32 VI = 0;
		for (const mcm::Vertex& V : G.V) { const FVector W = Ps.Point(V.x / 16.0, V.y / 16.0, V.z / 16.0) + Grow[VI++ & 3]; O.P.Add(FVector(W.X, W.Z, W.Y) * 100.0 + Origin); O.N.Add(FVector(N.X, N.Z, N.Y)); O.UV.Add(FVector2D(V.u, 1.0 - V.v)); O.C.Add(C); }
		O.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
	}
	for (auto& C : P.Children) MCModel_Emit(*C, Ps, Tint, Overlay, Lift, O, Origin);
}

