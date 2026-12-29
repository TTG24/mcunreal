#include "Gui/MCItemIcon.h"
#include "MCMat.h"
#include "Render/MCLook.h"
#include "Entity/MCSkins.h"
#include "World/MCPackItems.h"
#include "Entity/MCModelDraw.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCTextureUtil.h"
#include "Net/MCServerPacks.h"   // Q265: MCGMCPackTextureFind (pack item texture overrides)
#include "World/MCItemModels.h"
#include "Render/MCGlint.h"
#include "Player/MCOptions.h"
#include "Engine/Texture2D.h"    // complete UTexture2D: Tex->UpdateTextureRegions at MCItemIcon.cpp:106
#include "RHITypes.h"            // complete FUpdateTextureRegion2D (RHITypes.h:127; Engine/Texture2D.h only forward-declares it — MCScreenWidget.cpp:45 precedent)

namespace
{
	struct FImg { int32 W = 0, H = 0; TArray<uint8> P; };
	TMap<FString, TUniquePtr<FImg>> GItemImgCache; // Q265: namespace-scope so MCItemIcon::ReloadPackTextures can drop it
	const FImg& Image(const FString& Name)
	{
		if (const TUniquePtr<FImg>* I = GItemImgCache.Find(Name)) return **I;
		TUniquePtr<FImg> I = MakeUnique<FImg>(); TArray<uint8> Png;
		if (MCSkin_Picture(Name, I->W, I->H, I->P)) return *GItemImgCache.Add(Name, MoveTemp(I));
		if (Name.StartsWith(TEXT("pk/"))) { FString N = Name.Mid(3); const int32 S = N.Find(TEXT("/")); if (S >= 0) N[S] = TEXT(':'); MCPackItem_Picture(N, I->W, I->H, I->P); return *GItemImgCache.Add(Name, MoveTemp(I)); }
		if (const FMCGPackTexture* OT = MCGMCPackTextureFind(TEXT("textures/") + Name + TEXT(".png"))) // Q265: pack override, Name like "item/stone_sword" -> assets/<ns>/textures/item/stone_sword.png
		{
			I->W = OT->W; I->H = OT->H; I->P = OT->BGRA;
		}
		else if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Name + TEXT(".png"))) || !MCDecodePngToBGRA(Png, I->W, I->H, I->P)) { UE_LOG(LogMCUnreal, Warning, TEXT("ICON: no texture %s"), *Name); I->W = I->H = 0; }
		return *GItemImgCache.Add(Name, MoveTemp(I));
	}

	struct FPic { const uint8* P = nullptr; int32 W = 0, H = 0; }; // BGRA, top row first
	FPic Pic(const FString& Name) // the picture as it is now: animated ones show the frame of this tick (MCItemModels::TickSheet)
	{
		FPic R; if (Name == TEXT("mcitemsprites")) { R.P = MCItemModels::SheetView(R.W, R.H); return R; }
		const FImg& I = Image(Name); R.W = I.W; R.H = I.H; R.P = I.P.GetData(); if (Name.StartsWith(TEXT("pk/"))) if (const uint8* A = MCItemModels::AnimPixels(Name)) R.P = A; return R;
	}

	// GuiItemAtlas.java:75-88: an item whose model is animated (DynamicAtlasAllocator discardAfterFrame = item.isAnimated()) is drawn again when a frame changes.
	TArray<int32> MCIconAnimsLast;             // the animated pictures the last Raster used (MCItemModels::AnimAt)
	struct FMCIconAnims { TArray<int32> Use, Was; }; TMap<int32, FMCIconAnims> GIconAnim; // slot key -> them, and the state each was drawn in
	void MCIconAnimsKeep(int32 Key) { FMCIconAnims& A = GIconAnim.FindOrAdd(Key); A.Use = MCIconAnimsLast; A.Was.Reset(); for (const int32 I : A.Use) A.Was.Add(MCItemModels::AnimState(I)); }
	bool MCIconAnimsMoved(int32 Key) { const FMCIconAnims* A = GIconAnim.Find(Key); if (A) for (int32 i = 0; i < A->Use.Num(); ++i) if (MCItemModels::AnimState(A->Use[i]) != A->Was[i]) return true; return false; }

	// Lighting.java ITEMS_FLAT and ITEMS_3D: matrices are column vectors with every call multiplied on the right, as FMCPose does.
	void Lights(bool b3D, FVector Out[2])
	{
		FMCPose P;
		if (b3D) { P.Scale(1, -1, 1); P.Rot(YP, 1.0821041); P.Rot(XP, 3.2375858); P.Rot(YP, -UE_DOUBLE_PI / 8); P.Rot(XP, UE_DOUBLE_PI * 3 / 4); }
		else { P.Rot(YP, -UE_DOUBLE_PI / 8); P.Rot(XP, UE_DOUBLE_PI * 3 / 4); }
		const FVector D[2] = { FVector(0.2, 1.0, -0.7).GetSafeNormal(), FVector(-0.2, 1.0, 0.7).GetSafeNormal() };
		for (int32 i = 0; i < 2; ++i) Out[i] = P.Point(D[i].X, D[i].Y, D[i].Z).GetSafeNormal();
	}

	int32 MCIconAtlasSize = 1024; // GuiItemAtlas.java:43-54 + GuiRenderer.java:318-328: the atlas starts small and grows to the next power of two (here 1024 -> 2048 -> 4096) before anything is dropped
	UTexture2D* Tex = nullptr; int32 SlotSize = 0, Used = 0; TMap<int32, int32> Slots; // view id -> slot, -1 = nothing to draw
	struct FMCIconSlotRec { int32 ViewId = 0; bool bFoil = false; bool bHasTint = false; int32 Seed = 0; FMCItemTints Tint; }; // Q441: what a cached slot was rasterized with, so a grown atlas can redraw every slot in the same frame (GuiItemAtlas.java:82-83) without a blink
	TMap<int32, FMCIconSlotRec> SlotRecs;
}

void MCItemIcon::Raster(int32 ViewId, int32 Size, TArray<FColor>& Out, const FMCItemTints* Tint, TArray<FVector2f>* GlintUV, int32 Seed, FIntRect Box)
{
	if (Box.IsEmpty()) Box = FIntRect(0, 0, Size, Size); const int32 PW = Box.Width(), PH = Box.Height();
	Out.Init(FColor(0, 0, 0, 0), PW * PH); TArray<float> Depth; Depth.Init(-MAX_flt, PW * PH); if (GlintUV) GlintUV->Init(FVector2f::ZeroVector, PW * PH); TArray<FVector4f> Acc; Acc.Init(FVector4f(0, 0, 0, 0), PW * PH); // premultiplied
	const FVector Save[2] = { GMCModelLight[0], GMCModelLight[1] }; Lights(MCItemModels::UsesBlockLight(ViewId, EMCItemContext::Gui, Tint), GMCModelLight);
	FMCPose P; P.Translate(Size * 0.5 - Box.Min.X, Size * 0.5 - Box.Min.Y, 0); P.Scale(Size, -Size, Size); FMCItemMeshes M; TMap<FString, TArray<FVector2D>> Decal; TGuardValue<TMap<FString, TArray<FVector2D>>*> Want(MCItemModels::DecalUV, GlintUV && MCItemModels::IsSpecialGlint(ViewId) ? &Decal : nullptr); MCItemModels::Emit(ViewId, EMCItemContext::Gui, P, FVector2D(240, 240), M, FVector::ZeroVector, 255, Tint, Seed); // Seed = GuiGraphicsExtractor.java:893 updateForTopItem(..., seed)
	GMCModelLight[0] = Save[0]; GMCModelLight[1] = Save[1];
	MCIconAnimsLast.Reset();
	struct FTri { const FMCModelMesh* M; FPic I; int32 V[3]; bool bT; double Z; bool bSprites = false; const TArray<FVector2D>* D = nullptr; }; TArray<FTri> Tris;
	for (const auto& KV : M)
	{
		FString Name = KV.Key; if (Name.StartsWith(TEXT("glint/"))) continue; // the world glint pass of MCItemModels::Emit; the icon glints via DrawFoil below
		const bool bT = Name.RemoveFromEnd(TEXT("|t")), bSheet = Name == TEXT("mcitemsprites"), bSprites = bSheet || Name.StartsWith(TEXT("pk/")); const FPic I = Pic(Name); if (!I.W || !I.P) continue; const FMCModelMesh& Q = KV.Value;
		for (int32 t = 0; t + 2 < Q.T.Num(); t += 3)
		{
			if (bSprites) { const FVector2D& UA = Q.UV[Q.T[t]], & UB = Q.UV[Q.T[t + 1]], & UC = Q.UV[Q.T[t + 2]]; const int32 An = MCItemModels::AnimAt(Name, (UA.X + UB.X + UC.X) / 3.0, 1.0 - (UA.Y + UB.Y + UC.Y) / 3.0); if (An >= 0) MCIconAnimsLast.AddUnique(An); } // the middle of the triangle lies inside its sprite
			FTri F{ &Q, I, { Q.T[t], Q.T[t + 1], Q.T[t + 2] }, bT, 0 }; if (bSprites && Q.N[F.V[0]].Y <= 0) continue; // the item pipeline culls faces that look away
			F.Z = Q.P[F.V[0]].Y + Q.P[F.V[1]].Y + Q.P[F.V[2]].Y; F.bSprites = bSprites; if (const TArray<FVector2D>* D = Decal.Find(KV.Key); D && D->Num() == Q.P.Num()) F.D = D; Tris.Add(F);
		}
	}
	Tris.StableSort([](const FTri& A, const FTri& B) { return A.bT != B.bT ? !A.bT : A.bT && A.Z < B.Z; }); // solid first, then translucent from far to near
	for (const FTri& T : Tris)
	{
		double X[3], Y[3], Z[3]; FVector2D UV[3]; FVector4 C[3];
		for (int32 i = 0; i < 3; ++i) { const int32 v = T.V[i]; const FVector& Q = T.M->P[v]; X[i] = Q.X / 100; Y[i] = Q.Z / 100; Z[i] = Q.Y / 100; UV[i] = FVector2D(T.M->UV[v].X, 1.0 - T.M->UV[v].Y); const FColor& K = T.M->C[v]; C[i] = FVector4(K.R, K.G, K.B, 255) / 255.0; }
		double Area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]); if (FMath::Abs(Area) < 1e-9) continue;
		const double Sg = Area < 0 ? -1 : 1; Area = FMath::Abs(Area);
		const int32 X0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min3(X[0], X[1], X[2]))), X1 = FMath::Min(PW - 1, FMath::CeilToInt32(FMath::Max3(X[0], X[1], X[2]))), Y0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min3(Y[0], Y[1], Y[2]))), Y1 = FMath::Min(PH - 1, FMath::CeilToInt32(FMath::Max3(Y[0], Y[1], Y[2])));
		bool TL[3]; for (int32 e = 0; e < 3; ++e) { const int32 a = (e + 1) % 3, b = (e + 2) % 3; const double DX = (X[b] - X[a]) * Sg, DY = (Y[b] - Y[a]) * Sg; TL[e] = DY < 0 || (DY == 0 && DX > 0); } // top-left rule: a shared edge belongs to one triangle
		for (int32 y = Y0; y <= Y1; ++y) for (int32 x = X0; x <= X1; ++x)
		{
			const double PX = x + 0.5, PY = y + 0.5; double W[3]; bool bIn = true;
			for (int32 e = 0; e < 3 && bIn; ++e) { const int32 a = (e + 1) % 3, b = (e + 2) % 3; W[e] = ((X[b] - X[a]) * (PY - Y[a]) - (Y[b] - Y[a]) * (PX - X[a])) * Sg; bIn = W[e] > 1e-9 || (W[e] > -1e-9 && TL[e]); }
			if (!bIn) continue; for (double& w : W) w /= Area;
			const float D = (float)(W[0] * Z[0] + W[1] * Z[1] + W[2] * Z[2]); const int32 O = y * PW + x; if (D < Depth[O]) continue;
			const FVector2D T2 = UV[0] * W[0] + UV[1] * W[1] + UV[2] * W[2]; const int32 U = FMath::Clamp(FMath::FloorToInt32((T2.X - FMath::FloorToDouble(T2.X)) * T.I.W), 0, T.I.W - 1), V = FMath::Clamp(FMath::FloorToInt32((T2.Y - FMath::FloorToDouble(T2.Y)) * T.I.H), 0, T.I.H - 1);
			const uint8* S = &T.I.P[(V * T.I.W + U) * 4]; const float A = T.bT ? S[3] / 255.0f : 1.0f; if (S[3] < 26) continue; // ALPHA_CUTOUT 0.1
			const FVector4 K = C[0] * W[0] + C[1] * W[1] + C[2] * W[2]; Depth[O] = D; FVector4f& B = Acc[O];
			if (GlintUV && T.D) { const FVector2D G = ((*T.D)[T.V[0]] * W[0] + (*T.D)[T.V[1]] * W[1] + (*T.D)[T.V[2]] * W[2]) * 8.0; (*GlintUV)[O] = FVector2f((float)G.X, (float)G.Y); } // FoilType.SPECIAL: putBakedQuadWithGlint
			else if (GlintUV) { const double Gs = T.bSprites ? 8.0 : 0.5; (*GlintUV)[O] = FVector2f((float)(T2.X * Gs), (float)(T2.Y * Gs)); } // GLINT_TEXTURING 8, ENTITY_GLINT_TEXTURING 0.5 (TextureTransform.java:13-14)
			B = FVector4f((float)(S[2] / 255.0 * K.X) * A + B.X * (1 - A), (float)(S[1] / 255.0 * K.Y) * A + B.Y * (1 - A), (float)(S[0] / 255.0 * K.Z) * A + B.Z * (1 - A), A + B.W * (1 - A));
		}
	}
	for (int32 i = 0; i < Out.Num(); ++i) { const FVector4f& A = Acc[i]; if (A.W <= 0) continue; auto Q = [&](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(V / A.W * 255), 0, 255); }; Out[i] = FColor(Q(A.X), Q(A.Y), Q(A.Z), (uint8)FMath::RoundToInt32(A.W * 255)); }
}

UTexture2D* MCItemIcon::Texture() { return Tex; }

// The glint (item.fsh): color.rgb += (GlintAlpha * glint texture)^2 on the pixels of the item only. The icon keeps its plain picture and the glint
// coordinate of every pixel; each frame the scrolled glint is added and the slot of the atlas is written again.
namespace
{
	constexpr int32 GlintN = 512; // enchanted_glint_item.png (128, "blur": true) smoothed up once, so that a nearest read is enough per pixel
	struct FFoilIcon { TArray<FColor> Base; TArray<FIntPoint> G; uint64 Frame = 0; };
	TMap<int32, FFoilIcon> Foils; TArray<FColor> GlintAdd; double GlintAddStrength = -1;

	void BuildGlint(double Strength)
	{
		if (GlintAddStrength == Strength && GlintAdd.Num()) return;
		GlintAddStrength = Strength; GlintAdd.Init(FColor(0, 0, 0, 0), GlintN * GlintN); const FImg& I = Image(TEXT("gui/enchanted_glint_item")); if (!I.W || !I.H) return;
		for (int32 y = 0; y < GlintN; ++y) for (int32 x = 0; x < GlintN; ++x)
		{
			const double U = (x + 0.5) / GlintN * I.W - 0.5, V = (y + 0.5) / GlintN * I.H - 0.5; const int32 X0 = FMath::FloorToInt32(U), Y0 = FMath::FloorToInt32(V); const double FX = U - X0, FY = V - Y0; double S[3] = { 0, 0, 0 };
			for (int32 k = 0; k < 4; ++k)
			{
				const int32 PX = (X0 + (k & 1) + I.W) % I.W, PY = (Y0 + (k >> 1) + I.H) % I.H; const uint8* P = &I.P[(PY * I.W + PX) * 4]; const double W = ((k & 1) ? FX : 1 - FX) * ((k >> 1) ? FY : 1 - FY);
				for (int32 c = 0; c < 3; ++c) S[c] += P[2 - c] / 255.0 * W; // BGRA
			}
			auto Q = [&](double C) { return (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(C * Strength) * 255.0), 0, 255); }; GlintAdd[y * GlintN + x] = FColor(Q(S[0]), Q(S[1]), Q(S[2]), 0);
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

	void Upload(int32 Slot, int32 Size, const TArray<FColor>& Px)
	{
		const int32 Per = MCIconAtlasSize / Size; FUpdateTextureRegion2D* R = new FUpdateTextureRegion2D(Slot % Per * Size, Slot / Per * Size, 0, 0, Size, Size); FColor* Data = new FColor[Px.Num()]; FMemory::Memcpy(Data, Px.GetData(), Px.Num() * 4);
		Tex->UpdateTextureRegions(0, 1, R, Size * 4, 4, (uint8*)Data, [](uint8* D, const FUpdateTextureRegion2D* Rg) { delete[] (FColor*)D; delete Rg; });
	}

	void MCIconSetFoil(int32 Key, TArray<FColor>&& Base, const TArray<FVector2f>& GUv) // Q424: the slot's foil picture + rotated glint uv, add or replace (as MCItemIcon.cpp:174-175 did inline)
	{
		FFoilIcon& F = Foils.FindOrAdd(Key); F.Base = MoveTemp(Base); F.G.SetNum(GUv.Num()); const double Cs = FMath::Cos(UE_DOUBLE_PI / 18), Sn = FMath::Sin(UE_DOUBLE_PI / 18); // rotateZ(pi / 18)
		for (int32 i = 0; i < GUv.Num(); ++i) F.G[i] = FIntPoint(FMath::FloorToInt32((GUv[i].X * Cs - GUv[i].Y * Sn) * GlintN), FMath::FloorToInt32((GUv[i].X * Sn + GUv[i].Y * Cs) * GlintN));
	}

	TArray<FColor> FoilPixels(const FFoilIcon& F) // the picture with the glint of this frame
	{
		const double Strength = GMCOptions.Get(TEXT("glintStrength")); if (MCLook_On()) { TArray<FColor> Lk = F.Base; LookFoil(Lk, Strength); return Lk; } BuildGlint(Strength);
		FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000.0), O); const int32 DU = FMath::RoundToInt32(-O.O0 * GlintN), DV = FMath::RoundToInt32(O.O1 * GlintN); // translation(-layerOffset0, layerOffset1)
		TArray<FColor> Px = F.Base;
		for (int32 i = 0; i < Px.Num(); ++i) if (Px[i].A)
		{
			const FColor& A = GlintAdd[((F.G[i].Y + DV) & (GlintN - 1)) * GlintN + ((F.G[i].X + DU) & (GlintN - 1))]; FColor& C = Px[i];
			C.R = (uint8)FMath::Min(255, C.R + A.R); C.G = (uint8)FMath::Min(255, C.G + A.G); C.B = (uint8)FMath::Min(255, C.B + A.B);
		}
		return Px;
	}
	void DrawFoil(FFoilIcon& F, int32 Slot, int32 Size) { if (F.Frame == GFrameCounter) return; F.Frame = GFrameCounter; Upload(Slot, Size, FoilPixels(F)); }

	// The key of a picture: the view id mixed with the stack's tints, so a dyed/potioned/firework stack gets its own slot (FNV-1a over the tint fields)
	int32 MCIconKey(int32 ViewId, const FMCItemTints* Tint, bool bFoil)
	{
		int32 Key = ViewId;
		if (Tint)
		{
			uint32 H = 2166136261u; auto Mix = [&H](int32 V) { H = (H ^ (uint32)V) * 16777619u; };
			Mix(Tint->Dye); Mix(Tint->bHasPotion ? 1 : 0); Mix(Tint->PotionColor); Mix(Tint->FireworkColors.Num()); for (int32 V : Tint->FireworkColors) Mix(V);
			Mix(Tint->BaseColor); Mix(Tint->BannerPatterns.Num()); for (const auto& P : Tint->BannerPatterns) { Mix((int32)GetTypeHash(P.Key)); Mix(P.Value); } // Q337: shield/banner patterns + base colour in the key, or two patterned shields share one picture (BannerPatternLayers.java:88-89)
			if (Tint->Pack) { TArray<FMCPackItemLayer> Ls; uint32 PH = 0; if (MCPackItem_Resolve(*Tint->Pack, Tint, EMCItemContext::Gui, Ls, &PH)) Mix((int32)PH); }
			Key = ViewId ^ (int32)H;
		}
		if (bFoil) Key ^= 0x3A5F0117; return Key;
	}

	TMap<int32, FMCBigIcon> GBigIcons; int32 GBigScale = 0; // OversizedItemRenderer: one picture per model identity, gone when a frame does not use it
}

// GuiItemRenderState.calculateOversizedItemBounds + OversizedItemRenderer: an "oversized_in_gui" item bigger than its slot is drawn in full, with a picture of its own.
const FMCBigIcon* MCItemIcon::Big(int32 ViewId, int32 GuiScale, const FMCItemTints* Tint, bool bFoil, int32 Seed)
{
	if (!MCPackItem_Oversized(ViewId, Tint)) return nullptr;
	if (GBigScale != GuiScale) { GBigScale = GuiScale; GBigIcons.Reset(); }
	for (auto It = GBigIcons.CreateIterator(); It; ++It) if (It.Value().Frame + 2 < GFrameCounter) { GIconAnim.Remove(It.Key() ^ 0x5B1D); Foils.Remove(It.Key() ^ 0x5B1D); It.RemoveCurrent(); }
	const int32 Key = MCIconKey(ViewId, Tint, bFoil), Own = Key ^ 0x5B1D; FMCBigIcon* B = GBigIcons.Find(Key); const bool bNew = !B; static int32 Version = 0;
	if (bNew)
	{
		B = &GBigIcons.Add(Key); B->Key = Key; const FBox M = MCItemModels::GuiBounds(ViewId, Tint); const int32 W = FMath::CeilToInt32(((double)(float)M.Max.X - (float)M.Min.X) * 16.0), H = FMath::CeilToInt32(((double)(float)M.Max.Y - (float)M.Min.Y) * 16.0); // the corners are floats in Java
		if (W > 16 || H > 16) { const int32 X = FMath::FloorToInt32((float)(M.Min.X * 16.0)) + 8, Y = 8 - FMath::FloorToInt32((float)(M.Max.Y * 16.0)); B->Rect = FIntRect(X, Y, X + W, Y + H); B->Scale = FMath::Max(1, FMath::Min(GuiScale, 4096 / FMath::Max(W, H))); if (FMath::Max(W, H) > 4096) B->Rect = FIntRect(); }
	}
	B->Frame = GFrameCounter; if (B->Rect.IsEmpty()) return nullptr; // it fits: an ordinary icon
	if (bNew || MCIconAnimsMoved(Own) || (bFoil && !Foils.Contains(Own)))
	{
		TArray<FVector2f> GUv; const int32 S = B->Scale; Raster(ViewId, 16 * S, B->Px, Tint, bFoil ? &GUv : nullptr, Seed, FIntRect(B->Rect.Min * S, B->Rect.Max * S)); MCIconAnimsKeep(Own); B->Version = ++Version;
		if (bFoil) { TArray<FColor> Base = B->Px; MCIconSetFoil(Own, MoveTemp(Base), GUv); Foils[Own].Frame = 0; }
	}
	if (bFoil) if (FFoilIcon* F = Foils.Find(Own); F && F->Frame != GFrameCounter) { F->Frame = GFrameCounter; B->Px = FoilPixels(*F); B->Version = ++Version; }
	return B;
}

// Q265: the pack stack changed — drop the icon image cache and the per-view slots so the next Get
// re-rasters with the current GMCServerPackTextures overrides (empty map = vanilla again).
void MCItemIcon::ReloadPackTextures()
{
	MCItemModels::ReloadPackSheet(); // Q388: rebuild the mcitemsprites sheet from the original + the pack pictures and refill its world texture first, so the next Raster samples the new sheet
	GItemImgCache.Empty(); Foils.Reset(); GlintAdd.Reset();
	Slots.Reset(); SlotRecs.Reset();
	GIconAnim.Reset(); GBigIcons.Reset(); // the numbers of the animated pictures are new
	Used = 0;
}

bool MCItemIcon::Get(int32 ViewId, int32 Size, FVector4f& UV, const FMCItemTints* Tint, bool bFoil, int32 Seed)
{
	const int32 Per = MCIconAtlasSize / Size;
	if (!Tex) { TArray<uint8> Z; Z.SetNumZeroed(MCIconAtlasSize * MCIconAtlasSize * 4); Tex = MCCreateTextureFromBGRA(TEXT("mcicons"), EMCVecTexPath::A_ManualMipFill, Z.GetData(), MCIconAtlasSize, MCIconAtlasSize, false); if (!Tex) return false; MCMat::Drop(Tex); }
	if (Size != SlotSize) { SlotSize = Size; Used = 0; Slots.Reset(); SlotRecs.Reset(); Foils.Reset(); }
	const int32 Key = MCIconKey(ViewId, Tint, bFoil);
	int32* S = Slots.Find(Key);
	if (!S)
	{
		if (Used >= Per * Per)
		{
			if (MCIconAtlasSize < 4096) // GuiRenderer.java:318-328 prepareItemAtlas: a full atlas grows to the next power of two (GuiItemAtlas.java:57-65 computeTextureSizeFor) before anything is dropped
			{
				const int32 NewSize = MCIconAtlasSize * 2; TArray<uint8> Z; Z.SetNumZeroed(NewSize * NewSize * 4);
				if (UTexture2D* NT = MCCreateTextureFromBGRA(TEXT("mcicons"), EMCVecTexPath::A_ManualMipFill, Z.GetData(), NewSize, NewSize, false)) { Tex = NT; MCMat::Drop(NT); MCIconAtlasSize = NewSize; }
				Used = 0; Slots.Reset(); Foils.Reset();
				for (const auto& Rec : SlotRecs) // GuiItemAtlas.java:82-83: every cached item is redrawn into the fresh atlas in the same frame, so the change does not blink
				{
					TArray<FColor> Px; TArray<FVector2f> GUv; Raster(Rec.Value.ViewId, Size, Px, Rec.Value.bHasTint ? &Rec.Value.Tint : nullptr, Rec.Value.bFoil ? &GUv : nullptr, Rec.Value.Seed); MCIconAnimsKeep(Rec.Key);
					bool bAny = false; for (const FColor& C : Px) if (C.A) { bAny = true; break; }
					int32* NS = &Slots.Add(Rec.Key, bAny ? Used++ : -1);
					if (bAny) { Upload(*NS, Size, Px); if (Rec.Value.bFoil) MCIconSetFoil(Rec.Key, MoveTemp(Px), GUv); }
				}
			}
			else { Used = 0; Slots.Reset(); SlotRecs.Reset(); Foils.Reset(); GIconAnim.Reset(); } // 4096 reached (GuiRenderer.java:319-321 warn + skip): start again, what is visible comes back at once
		}
		TArray<FColor> Px; TArray<FVector2f> GUv; Raster(ViewId, Size, Px, Tint, bFoil ? &GUv : nullptr, Seed); MCIconAnimsKeep(Key); bool bAny = false; for (const FColor& C : Px) if (C.A) { bAny = true; break; }
		S = &Slots.Add(Key, bAny ? Used++ : -1);
		SlotRecs.Add(Key, FMCIconSlotRec{ ViewId, bFoil, Tint != nullptr, Seed, Tint ? *Tint : FMCItemTints() }); // Q441: remember how to redraw this slot if the atlas grows
		if (bAny)
		{
			Upload(*S, Size, Px);
			if (bFoil) MCIconSetFoil(Key, MoveTemp(Px), GUv);
		}
	}
	if (*S >= 0 && MCIconAnimsMoved(Key)) // GuiItemAtlas.java:85-86: a slot whose animated sprite has advanced is STALE: drawn again into the same slot
	{
		TArray<FColor> Px; TArray<FVector2f> GUv; Raster(ViewId, Size, Px, Tint, bFoil ? &GUv : nullptr, Seed); MCIconAnimsKeep(Key); Upload(*S, Size, Px); if (bFoil) MCIconSetFoil(Key, MoveTemp(Px), GUv);
	}
	if (*S < 0) return false;
	if (bFoil) if (FFoilIcon* F = Foils.Find(Key)) DrawFoil(*F, *S, Size);
	const int32 PerNow = MCIconAtlasSize / Size; // the atlas may have grown above, so the slot grid is recomputed here
	const float X = (float)(*S % PerNow * Size), Y = (float)(*S / PerNow * Size); UV = FVector4f(X, Y, X + Size, Y + Size) / (float)MCIconAtlasSize; return true;
}
