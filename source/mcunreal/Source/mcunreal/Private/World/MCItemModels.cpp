#include "World/MCItemModels.h"
#include "RenderingThread.h"
#include "Render/MCLook.h"
#include "Entity/MCGpuModels.h"
#include "World/MCPackItems.h"
#include "World/MCPackModels.h"
#include "Net/MCPackAtlas.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "MCUnreal.h"
#include "Entity/MCEntityActor.h"  // Q316 animal armour glint: AMCEntityActor::Eid to find the entity record in Upload
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"      // UMCConnection::EntityStore
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h"    // MCSound_Connection
#include "World/MCSpecialBlocks.h"
#include "World/MCBlockFx.h" // Q263 entry 5: MCBlockFx::PortalMaterial for the "@portal"/"@gateway" keys the EndCube item branch emits
#include "Async/ParallelFor.h"
#include "Render/MCPlainView.h"
#include "Render/MCGlint.h"       // MCGlint_Offsets, MCGlintScale: the glint scroll of TextureTransform.java:31-38
#include "Render/MCTextureUtil.h" // MCDecodePngToBGRA for the sprite and glint pictures; MCAtlasPixels for the Q388 block atlas fallback copy
#include "Net/MCServerPacks.h"    // Q388: MCGMCPackTextureFind / FMCGPackTexture, the pack item + block texture overrides
#include "Engine/Texture2D.h"     // Q388: UTexture2D / FTexture2DMipMap in MCItemModels::ReloadPackSheet's in-place refill
#include "TextureResource.h"      // Q388: FTexturePlatformData definition, as MCModelDraw.cpp:2
#include "Render/MCAtlasLayout.h"
#include "World/MCBlockRegistry.h" // GMCAtlas::GAtlasRects + GMCBlockModels::GCBTextureNames: the block atlas the chat "blocks" sprites fall back to
#include "Player/MCOptions.h"     // GMCOptions.Get("glintStrength"), as MCItemIcon.cpp:120

namespace
{
	struct FQuad { uint8 Dir; int8 Tint; uint8 Emission, bTranslucent, Shade; float P[12], U[4], V[4]; };
	struct FLayer { int32 Quads = -1; FString Special; uint8 Foil = 0; bool bTransform = false; float R[3], T[3], S[3], L[16]; TArray<uint32> Tints; };
	struct FContext { bool bBlockLight = false; TArray<FLayer, TInlineAllocator<1>> Layers; };
	struct FItem { FString Name; TArray<FContext> Ctx; };
	struct FData { TArray<TArray<FQuad>> Lists; TArray<FItem> Items; TMap<FString, int32> Ids; TSet<int32> Cases; }; // Cases: the items with entries "name@=value"

	const FData& Data()
	{
		static const FData D = []
		{
			FData R; TArray<uint8> B, S; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/");
			if (!FFileHelper::LoadFileToArray(B, *(Dir + TEXT("mcitemmodels.bin"))) || !FFileHelper::LoadFileToArray(S, *(Dir + TEXT("mcitemsprites.bin"))) || B.Num() < 8 || S.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCI1", 4) != 0)
			{ UE_LOG(LogMCUnreal, Error, TEXT("ITEMS: cannot load the item models (run Tools/java/run_dump_items.sh, then Tools/build_item_sprites.py)")); return R; }
			int32 O = 4; auto Rd = [&](auto& V) { FMemory::Memcpy(&V, &B[O], sizeof(V)); O += sizeof(V); }; auto Int = [&] { int32 V; Rd(V); return V; }; auto Str = [&] { const int32 N = B[O++]; const FString V(FUTF8ToTCHAR((const ANSICHAR*)&B[O], N)); O += N; return V; };
			int32 Head[3]; FMemory::Memcpy(Head, S.GetData(), 12); const uint16* Rect = reinterpret_cast<const uint16*>(S.GetData() + 12); const int32 NS = Int(); for (int32 i = 0; i < NS; ++i) Str(); check(NS == Head[2]);
			R.Lists.SetNum(Int());
			for (auto& L : R.Lists)
			{
				uint16 N; Rd(N); L.SetNum(N);
				for (FQuad& Q : L) { Rd(Q.Dir); Rd(Q.Tint); Rd(Q.Emission); Rd(Q.bTranslucent); Rd(Q.Shade); uint16 Sp; Rd(Sp); Rd(Q.P); for (int32 k = 0; k < 4; ++k) { float U, V; Rd(U); Rd(V); Q.U[k] = (Rect[Sp * 4] + U * Rect[Sp * 4 + 2]) / Head[0]; Q.V[k] = (Rect[Sp * 4 + 1] + V * Rect[Sp * 4 + 3]) / Head[1]; } }
			}
			// Layers on the same face (grass sides, potion contents, dyed leather) must not share a depth: see MCModels.cpp. Each later one moves out by 1/500 block.
			for (auto& L : R.Lists) for (int32 i = 1; i < L.Num(); ++i)
			{
				const int32 Ax = L[i].Dir < 2 ? 1 : L[i].Dir < 4 ? 2 : 0, Up = (Ax + 1) % 3, Vp = (Ax + 2) % 3; int32 Below = 0;
				auto Range = [](const FQuad& Q, int32 c) { return FVector2f(FMath::Min(FMath::Min(Q.P[c], Q.P[3 + c]), FMath::Min(Q.P[6 + c], Q.P[9 + c])), FMath::Max(FMath::Max(Q.P[c], Q.P[3 + c]), FMath::Max(Q.P[6 + c], Q.P[9 + c]))); };
				const FVector2f A = Range(L[i], Ax), U = Range(L[i], Up), V = Range(L[i], Vp); if (A.Y - A.X > 1e-4f) continue;
				for (int32 j = 0; j < i; ++j) if (L[j].Dir == L[i].Dir)
				{
					const FVector2f A2 = Range(L[j], Ax), U2 = Range(L[j], Up), V2 = Range(L[j], Vp);
					if (A2.Y - A2.X < 1e-4f && FMath::Abs(A2.X - A.X - (L[i].Dir & 1 ? 1 : -1) * 0.002f * Below) < 1e-4f && FMath::Min(U.Y, U2.Y) - FMath::Max(U.X, U2.X) > 1e-4f && FMath::Min(V.Y, V2.Y) - FMath::Max(V.X, V2.X) > 1e-4f) ++Below;
				}
				if (Below) for (int32 k = 0; k < 4; ++k) L[i].P[k * 3 + Ax] += (L[i].Dir & 1 ? 1 : -1) * 0.002f * Below;
			}
			R.Items.SetNum(Int());
			for (int32 i = 0; i < R.Items.Num(); ++i)
			{
				FItem& I = R.Items[i]; I.Name = Str(); R.Ids.Add(I.Name, i); I.Ctx.SetNum(B[O++]);
				for (FContext& C : I.Ctx)
				{
					C.bBlockLight = B[O++] != 0; C.Layers.SetNum(B[O++]);
					for (FLayer& L : C.Layers) { L.Quads = Int(); L.Special = Str(); L.Foil = B[O++]; L.bTransform = B[O++] != 0; Rd(L.R); Rd(L.T); Rd(L.S); Rd(L.L); L.Tints.SetNum(B[O++]); for (uint32& T : L.Tints) Rd(T); }
				}
			}
			for (const FItem& I : R.Items) if (const int32 At = I.Name.Find(TEXT("@=")); At > 0) if (const int32* Base = R.Ids.Find(I.Name.Left(At))) R.Cases.Add(*Base);
			UE_LOG(LogMCUnreal, Log, TEXT("ITEMS: %d items, %d quad lists"), R.Items.Num(), R.Lists.Num()); return R;
		}();
		return D;
	}
	const FContext* Find(int32 Id, EMCItemContext C) { const FData& D = Data(); return D.Items.IsValidIndex(Id) && D.Items[Id].Ctx.IsValidIndex((int32)C) ? &D.Items[Id].Ctx[(int32)C] : nullptr; }

	enum EMCItemTintKind : uint8 { TckBaked, TckDye, TckPotion, TckFirework, TckGrass, TckDyeOver }; // which ItemTintSource the item model's tint layers use
	// potion/splash/lingering/tipped_arrow -> Potion (ItemModelGenerators.java:503 via :511-519); leather armor set + leather horse armor -> Dye (:169, :298/:310, :845);
	// firework_star -> [BLANK_LAYER constant, Firework] (:872 via generateItemWithTintedOverlay :158, BLANK_LAYER :55); grass block/fern/short grass/bush -> Grass (BlockModelGenerators.java:1097, :2695, :4289-4322).
	EMCItemTintKind TintKindOf(const FString& NameIn)
	{
		FString Name = NameIn; Name.RemoveFromStart(TEXT("minecraft:")); const bool bCase = Name.Contains(TEXT("@=")); if (const int32 At = Name.Find(TEXT("@=")); At > 0) Name.LeftInline(At);
		if (bCase && Name == TEXT("wolf_armor")) return TckDyeOver; // wolf_armor.json: tints [constant -1, dye]
		static TMap<FString, uint8> K;
		if (const uint8* V = K.Find(Name)) return (EMCItemTintKind)*V;
		uint8 R = (uint8)TckBaked;
		if (Name == TEXT("potion") || Name == TEXT("splash_potion") || Name == TEXT("lingering_potion") || Name == TEXT("tipped_arrow")) R = (uint8)TckPotion;
		else if (Name == TEXT("leather_helmet") || Name == TEXT("leather_chestplate") || Name == TEXT("leather_leggings") || Name == TEXT("leather_boots") || Name == TEXT("leather_horse_armor")) R = (uint8)TckDye;
		else if (Name == TEXT("firework_star")) R = (uint8)TckFirework;
		else if (Name == TEXT("grass_block") || Name == TEXT("fern") || Name == TEXT("short_grass") || Name == TEXT("bush")) R = (uint8)TckGrass;
		return (EMCItemTintKind)K.Add(Name, R);
	}

	void Apply(const FLayer& L, EMCItemContext C, FMCPose& P) // ItemTransform.apply, then the layer's own transform
	{
		if (L.bTransform)
		{
			const double F = C == EMCItemContext::ThirdPersonLeft || C == EMCItemContext::FirstPersonLeft ? -1.0 : 1.0;
			P.Translate(F * L.T[0], L.T[1], L.T[2]); P.Deg(XP, L.R[0]); P.Deg(YP, F * L.R[1]); P.Deg(ZP, F * L.R[2]); P.Scale(L.S[0], L.S[1], L.S[2]);
		}
		P.Translate(-0.5, -0.5, -0.5);
		for (auto& R : P.M) { const double A = R[0], B = R[1], D = R[2], E = R[3]; for (int32 c = 0; c < 4; ++c) R[c] = A * L.L[c * 4] + B * L.L[c * 4 + 1] + D * L.L[c * 4 + 2] + E * L.L[c * 4 + 3]; }
	}

	const double GN[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; // the six face normals, as the local N table of Emit

	struct FGImg { int32 W = 0, H = 0; TArray<uint8> P; }; // a BGRA picture read once
	FGImg& GSpriteOriginal() // Textures/mcitemsprites.png as shipped, never mutated — ReloadPackSheet starts from it, so a pack that goes restores the plain picture
	{
		static FGImg I; static bool bLoaded = false;
		if (!bLoaded) { bLoaded = true; TArray<uint8> Png; if (FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcitemsprites.png")))) MCDecodePngToBGRA(Png, I.W, I.H, I.P); }
		return I;
	}
	FGImg& GSpriteImg() // the live sheet the baked quads sample: ReloadPackSheet draws the packs' pictures into it, TickSheet the frames of animated ones
	{
		static FGImg I; static bool bInited = false;
		if (!bInited) { bInited = true; I = GSpriteOriginal(); }
		return I;
	}
	FGImg& GBlockAtlasImg() // Textures/mcatlas.png, the block atlas GMCAtlas samples (MCAtlas.generated.h:6); Q388: ReloadPackSheet keeps it in sync with MCAtlasPixels (pack block overrides)
	{
		static FGImg I; static bool bLoaded = false;
		if (!bLoaded) { bLoaded = true; TArray<uint8> Png; if (FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcblocks.png")))) MCDecodePngToBGRA(Png, I.W, I.H, I.P); }
		return I;
	}
	// name -> rectangle in mcitemsprites.png, from the mcitemmodels.bin string list + the mcitemsprites.bin rects (the SpritePicture parse)
	const TMap<FString, FIntRect>& GMCItemSpriteRects()
	{
		static const TMap<FString, FIntRect> R = []
		{
			TMap<FString, FIntRect> M; TArray<uint8> B, S; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/");
			if (!FFileHelper::LoadFileToArray(B, *(Dir + TEXT("mcitemmodels.bin"))) || !FFileHelper::LoadFileToArray(S, *(Dir + TEXT("mcitemsprites.bin"))) || B.Num() < 8 || S.Num() < 12) return M;
			int32 N; FMemory::Memcpy(&N, &B[4], 4); int32 O = 8;
			for (int32 i = 0; i < N && 12 + i * 8 + 8 <= S.Num(); ++i)
			{
				const int32 Len = B[O++]; const FString V(FUTF8ToTCHAR((const ANSICHAR*)&B[O], Len)); O += Len;
				uint16 Q[4]; FMemory::Memcpy(Q, &S[12 + i * 8], 8); M.Add(V, FIntRect(Q[0], Q[1], Q[0] + Q[2], Q[1] + Q[3]));
			}
			return M;
		}();
		return R;
	}
	// Pictures read once, dropped by ReloadPackSheet: the packs' picture, else the game's own.
	TMap<FString, FGImg> GItemPics; TMap<FString, FIntPoint> GItemGlintSize; TMap<int32, FBox> GItemBounds;
	const FGImg& GItemPic(const FString& Own, const FString& Pack)
	{
		if (const FGImg* I = GItemPics.Find(Own)) return *I; FGImg R; TArray<uint8> Png;
		if (const FMCGPackTexture* T = MCGMCPackTextureFind(Pack)) { R.W = T->W; R.H = T->H; R.P = T->BGRA; }
		else if (FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/") + Own + TEXT(".png")))) MCDecodePngToBGRA(Png, R.W, R.H, R.P);
		return GItemPics.Add(Own, MoveTemp(R));
	}
	const FGImg& GGlintImg() { return GItemPic(TEXT("gui/enchanted_glint_item"), TEXT("textures/misc/enchanted_glint_item.png")); } // ItemFeatureRenderer.java:17
	const FGImg& GArmorGlintImg() { return GItemPic(TEXT("gui/enchanted_glint_armor"), TEXT("textures/misc/enchanted_glint_armor.png")); } // ItemFeatureRenderer.java:16, the worn armour glint picture's sampler
	const FGImg& GModelTexImg(const FString& Tex) { FString Ns, P = Tex; bool bMob = P.RemoveFromStart(TEXT("mob/")); if (bMob && P.RemoveFromStart(TEXT("@"))) bMob = false; const FString Rest = P; if (Rest.Split(TEXT(":"), &Ns, &P)) Ns += TEXT(":"); else Ns.Reset(); return GItemPic(Tex, Ns + TEXT("textures/") + (bMob ? TEXT("entity/") : TEXT("")) + P + TEXT(".png")); } // "mob/equipment/horse_body/leather": the glint picture's opaque mask
	FIntPoint GGlintSize(const FString& Key, const FGImg& T) // the model texture times 2, at most 128 wide; kept when a pack brings other sizes, because the texture is refilled in place
	{
		if (const FIntPoint* P = GItemGlintSize.Find(Key)) return *P; const float S = FMath::Min(2.0f, 128.0f / (float)T.W); return GItemGlintSize.Add(Key, FIntPoint(FMath::Max(1, (int32)(T.W * S)), FMath::Max(1, (int32)(T.H * S))));
	}

	// SpriteContents.AnimatedTexture of the item pictures: places in mcitemsprites and the pictures of pack models ("pk/<namespace>/<path>").
	struct FItemAnim { FString Tex; FIntRect Dst; int32 W = 0, FW = 0, FH = 0; TArray<uint8> Strip; TArray<FIntPoint> Frames; int32 Ticks = 0, Stamp = -1; bool bLerp = false; TArray<uint8> Now; }; // Frames: (place in the strip, ticks)
	TArray<FItemAnim> GItemAnims; TMap<FString, int32> GItemAnimPk; int64 GItemAnimTick = 0;

	bool GItemStrip(const FString& Name, FItemAnim& A, int32& FirstFrame) // "item/apple", "ns:block/x": the picture with its frames; false = no such picture of a pack and no animated one of the game
	{
		const FString Key = MCAtlas_TexturePath(Name); FirstFrame = 0;
		if (const FMCGPackTexture* T = GMCServerPackTextures.Find(Key); T && T->W > 0 && T->H > 0 && T->BGRA.Num() >= T->W * T->H * 4)
		{
			A.W = A.FW = T->W; A.FH = T->H; A.Strip = T->BGRA; TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* An = nullptr; const FString* M = GMCServerPackMeta.Find(Key);
			if (!M || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*M), Root) || !Root || !Root->TryGetObjectField(TEXT("animation"), An)) return true;
			int32 W = 0, H = 0, Time = 1; const bool bW = (*An)->TryGetNumberField(TEXT("width"), W), bH = (*An)->TryGetNumberField(TEXT("height"), H); if (bW && !bH) H = T->H; else if (bH && !bW) W = T->W; else if (!bW) W = H = FMath::Min(T->W, T->H); // AnimationMetadataSection.calculateFrameSize
			if (W <= 0 || H <= 0 || T->W % W || T->H % H) return true; A.FW = W; A.FH = H; (*An)->TryGetNumberField(TEXT("frametime"), Time); (*An)->TryGetBoolField(TEXT("interpolate"), A.bLerp); const int32 N = T->W / W * (T->H / H); const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
			if ((*An)->TryGetArrayField(TEXT("frames"), L)) for (const auto& V : *L) { int32 I = -1, Ti = Time; const TSharedPtr<FJsonObject>* O = nullptr; if (V->TryGetObject(O)) { (*O)->TryGetNumberField(TEXT("index"), I); (*O)->TryGetNumberField(TEXT("time"), Ti); } else V->TryGetNumber(I); if (I >= 0 && I < N && Ti > 0) A.Frames.Add(FIntPoint(I, Ti)); }
			else for (int32 i = 0; i < N; ++i) A.Frames.Add(FIntPoint(i, FMath::Max(1, Time)));
			if (A.Frames.Num()) FirstFrame = A.Frames[0].X; if (A.Frames.Num() < 2) A.Frames.Reset(); // SpriteContents.createAnimatedTexture: one frame stands still
		}
		else
		{
			const int32 I = MCAtlas().Find(Name); const TArray<uint8>& AP = MCAtlasPixels(); if (I < 0 || MCAtlas().Anims[I].FrameCount <= 1 || AP.Num() < (int64)MCAtlas().W * MCAtlas().H * 4) return false;
			const GMCAtlas::FCAtlasAnim& An = MCAtlas().Anims[I]; const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[I]; A.W = R.W; A.FW = An.FrameW ? An.FrameW : R.W; A.FH = An.FrameH ? An.FrameH : R.H; A.bLerp = An.bInterpolate != 0;
			A.Strip.SetNumUninitialized((int64)R.W * R.H * 4); for (int32 y = 0; y < (int32)R.H; ++y) FMemory::Memcpy(&A.Strip[(int64)y * R.W * 4], &AP[((int64)(R.Y + y) * MCAtlas().W + R.X) * 4], R.W * 4);
			for (int32 f = 0; f < An.FrameCount; ++f) { const auto& Fr = MCAtlas().Frames[An.FramesStart + f]; A.Frames.Add(FIntPoint(Fr.StripIndex, FMath::Max<int32>(1, Fr.TimeOverride ? Fr.TimeOverride : An.FrameTime))); } FirstFrame = A.Frames[0].X;
		}
		for (const FIntPoint& P : A.Frames) A.Ticks += P.Y; return true;
	}
	void GItemFrame(const FItemAnim& A, int32 F0, int32 F1, float Mix, int32 W, int32 H, TArray<uint8>& Out) // one frame, or two of them mixed, at W x H (nearest)
	{
		Out.SetNumUninitialized(W * H * 4); const int32 Cols = FMath::Max(1, A.W / A.FW), X0 = F0 % Cols * A.FW, Y0 = F0 / Cols * A.FH, X1 = F1 % Cols * A.FW, Y1 = F1 / Cols * A.FH;
		for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x)
		{
			const int32 SX = x * A.FW / W, SY = y * A.FH / H; uint8* D = &Out[(y * W + x) * 4]; const uint8* P = &A.Strip[((int64)(Y0 + SY) * A.W + X0 + SX) * 4]; FMemory::Memcpy(D, P, 4); if (Mix <= 0) continue;
			const uint8* Q = &A.Strip[((int64)(Y1 + SY) * A.W + X1 + SX) * 4]; for (int32 c = 0; c < 3; ++c) D[c] = (uint8)FMath::Lerp((float)P[c], (float)Q[c], Mix);
		}
	}
	bool GItemAnimStep(FItemAnim& A) // the frame at the tick now; true = its pixels changed
	{
		int32 At = (int32)(GItemAnimTick % A.Ticks), f = 0; while (At >= A.Frames[f].Y) At -= A.Frames[f++].Y; const int32 St = f * 4096 + (A.bLerp ? At : 0); if (St == A.Stamp) return false; A.Stamp = St;
		GItemFrame(A, A.Frames[f].X, A.Frames[(f + 1) % A.Frames.Num()].X, A.bLerp ? (float)At / A.Frames[f].Y : 0.0f, A.Dst.Width(), A.Dst.Height(), A.Now); return true;
	}

	// The glint texture of one sprite rectangle or one whole model texture: the glint colour where the source is opaque, black
	// elsewhere. The colour is the DrawFoil maths (MCItemIcon.cpp:96-110): (strength * glint)^2 with the glint uv scaled by Scale
	// (TextureTransform.java:13-15: item 8, entity 0.5, armor entity 0.16), turned by pi/18 (:36) and scrolled by
	// translation(-layerOffset0, layerOffset1) (:35), MCGlint_Offsets as MCItemIcon.cpp:121. Shared by the flat items (GItemGlintPass)
	// and the models (MCItemModels::GlintModel, GAnimalGlintPass), as the card asks.
	void GBuildGlintTex(const FGImg& Spr, float U0, float V0, float U1, float V1, int32 W, int32 H, float Scale, const FGImg& G, TArray<FColor>& Px)
	{
		Px.SetNum(W * H);
		if (!G.W || !G.H) { for (FColor& C : Px) C = FColor(0, 0, 0, 255); return; }
		const double Strength = GMCOptions.Get(TEXT("glintStrength"));
		FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000.0), O);
		const double Cs = FMath::Cos(UE_DOUBLE_PI / 18.0), Sn = FMath::Sin(UE_DOUBLE_PI / 18.0);
		for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x)
		{
			const double U = U0 + (x + 0.5) / (double)W * (U1 - U0), V = V0 + (y + 0.5) / (double)H * (V1 - V0); // the pixel inside the source rectangle
			FColor& C = Px[y * W + x];
			const int32 SX = FMath::Clamp((int32)(U * Spr.W), 0, FMath::Max(0, Spr.W - 1)), SY = FMath::Clamp((int32)(V * Spr.H), 0, FMath::Max(0, Spr.H - 1));
			if (!Spr.W || !Spr.H || Spr.P[(SY * Spr.W + SX) * 4 + 3] < 26) { C = FColor(0, 0, 0, 255); continue; } // ALPHA_CUTOUT 0.1, MCItemIcon.cpp:77
			const double GU = U * Scale * Cs - V * Scale * Sn - O.O0, GV = U * Scale * Sn + V * Scale * Cs + O.O1; // scale, rotateZ(pi/18), translation(-o0, o1)
			const double FX = GU * G.W - 0.5, FY = GV * G.H - 0.5; const int32 IX = FMath::FloorToInt32(FX), IY = FMath::FloorToInt32(FY); const double AX = FX - IX, AY = FY - IY; // "blur": true in both .mcmeta: linear between the texels, the picture wraps
			auto At = [&G](int32 X, int32 Y) { return &G.P[((((Y % G.H) + G.H) % G.H) * G.W + ((X % G.W) + G.W) % G.W) * 4]; }; const uint8* P00 = At(IX, IY), * P10 = At(IX + 1, IY), * P01 = At(IX, IY + 1), * P11 = At(IX + 1, IY + 1); uint8 Rgb[3] = { 0, 0, 0 };
			for (int32 c = 0; c < 3; ++c) { const int32 k = 2 - c; const double S = ((P00[k] * (1 - AX) + P10[k] * AX) * (1 - AY) + (P01[k] * (1 - AX) + P11[k] * AX) * AY) / 255.0; Rgb[c] = (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(S * Strength) * 255.0), 0, 255); } // (strength * glint)^2
			C = FColor(Rgb[0], Rgb[1], Rgb[2], 255);
		}
	}

	// Q502: FoilType.SPECIAL (CuboidItemModelWrapper.java:79-84 hasSpecialAnimatedTexture = ItemTags.COMPASSES || Items.CLOCK,
	// :124-126 the names): compass, recovery compass, lodestone compass and clock glint as a sheeted decal, not the sprite uv.
	bool GIsSpecialGlint(const FString& NameIn)
	{
		FString N = NameIn; N.RemoveFromStart(TEXT("minecraft:"));
		return N == TEXT("compass") || N == TEXT("recovery_compass") || N == TEXT("lodestone_compass") || N == TEXT("clock"); // CuboidItemModelWrapper.java:124-126
	}

	// The SPECIAL glint picture (Q502): each texel's sheeted uv3 (ItemFeatureRenderer.java:20 SPECIAL_FOIL_TEXTURE_SCALE =
	// 1/128) is the mask source -- the sprite rectangle the uv3 range maps onto, alpha < 26 -> black as GBuildGlintTex :170 --
	// and the glint colour samples enchanted_glint_item.png with GLINT_TEXTURING (scale 8, rotateZ(pi/18), translation(-o0, o1),
	// TextureTransform.java:13,:35-36) at uv3 * 8, the GBuildGlintTex :171-174 maths on uv3 instead of the sprite uv.
	void GBuildSpecialGlintTex(const FGImg& Spr, float SU0, float SV0, float SU1, float SV1, double TX0, double TY0, double TX1, double TY1, const FGImg& G, TArray<FColor>& Px)
	{
		const int32 W = 64, H = 64; Px.SetNum(W * H);
		if (!G.W || !G.H) { for (FColor& C : Px) C = FColor(0, 0, 0, 255); return; }
		const double Strength = GMCOptions.Get(TEXT("glintStrength"));
		FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000.0), O);
		const double Cs = FMath::Cos(UE_DOUBLE_PI / 18.0), Sn = FMath::Sin(UE_DOUBLE_PI / 18.0);
		const double RX = TX1 > TX0 ? (double)(SU1 - SU0) / (TX1 - TX0) : 0.0, RY = TY1 > TY0 ? (double)(SV1 - SV0) / (TY1 - TY0) : 0.0; // the uv3 range mapped onto the sprite rectangle
		for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x)
		{
			const double U = TX0 + (x + 0.5) / (double)W * (TX1 - TX0), V = TY0 + (y + 0.5) / (double)H * (TY1 - TY0); // the texel's uv3, row y at V as GBuildGlintTex :167
			FColor& C = Px[y * W + x];
			const int32 SX = FMath::Clamp((int32)((SU0 + (U - TX0) * RX) * Spr.W), 0, FMath::Max(0, Spr.W - 1)), SY = FMath::Clamp((int32)((SV0 + (V - TY0) * RY) * Spr.H), 0, FMath::Max(0, Spr.H - 1));
			if (!Spr.W || !Spr.H || Spr.P[(SY * Spr.W + SX) * 4 + 3] < 26) { C = FColor(0, 0, 0, 255); continue; } // ALPHA_CUTOUT 0.1, as GBuildGlintTex :170
			const double GU = U * MCGlintScale::Item * Cs - V * MCGlintScale::Item * Sn - O.O0, GV = U * MCGlintScale::Item * Sn + V * MCGlintScale::Item * Cs + O.O1; // GLINT_TEXTURING scale 8 (TextureTransform.java:13)
			const double FX = GU * G.W - 0.5, FY = GV * G.H - 0.5; const int32 IX = FMath::FloorToInt32(FX), IY = FMath::FloorToInt32(FY); const double AX = FX - IX, AY = FY - IY; // "blur": linear between texels, the picture wraps
			auto At = [&G](int32 X, int32 Y) { return &G.P[((((Y % G.H) + G.H) % G.H) * G.W + ((X % G.W) + G.W) % G.W) * 4]; }; const uint8* P00 = At(IX, IY), * P10 = At(IX + 1, IY), * P01 = At(IX, IY + 1), * P11 = At(IX + 1, IY + 1); uint8 Rgb[3] = { 0, 0, 0 };
			for (int32 c = 0; c < 3; ++c) { const int32 k = 2 - c; const double S = ((P00[k] * (1 - AX) + P10[k] * AX) * (1 - AY) + (P01[k] * (1 - AX) + P11[k] * AX) * AY) / 255.0; Rgb[c] = (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(S * Strength) * 255.0), 0, 255); } // (strength * glint)^2
			C = FColor(Rgb[0], Rgb[1], Rgb[2], 255);
		}
	}

	// The pictures of the glint, one a texture: which pixels shine and where in the glint picture each of them lies stands still, only the offset moves. So that is kept, and a new
	// picture is one shift and one read of four texels a pixel, on all cores at once (MCItemModels::TickGlint). Working all of it out anew took 13 of 16 ms with 300 enchanted things in frames (2026-12-28).
	struct FShine { int32 W = 0, H = 0; TArray<int32> At; TArray<FIntPoint> Uv; const FGImg* G = nullptr; uint64 Asked = 0; double Next = 0, MaskUntil = 0; TArray<FColor> Px; }; TMap<FString, TUniquePtr<FShine>> GShines; TArray<FShine*> GShineNow; TArray<FString> GShineNames;
	void GShinePaint(FShine& S, const FMCGlintState& O, const TArray<uint8>& Bright)
	{
		const FGImg& G = *S.G; const int32 MW = G.W << 12, MH = G.H << 12, OX = FMath::RoundToInt32(O.O0 * MW), OY = FMath::RoundToInt32(O.O1 * MH); const uint32* Tx = (const uint32*)G.P.GetData();
		for (int32 i = 0; i < S.At.Num(); ++i)
		{
			int32 X = S.Uv[i].X - OX, Y = S.Uv[i].Y + OY; if (X < 0) X += MW; if (Y >= MH) Y -= MH; const int32 X0 = X >> 12, Y0 = Y >> 12, X1 = X0 + 1 == G.W ? 0 : X0 + 1, Y1 = Y0 + 1 == G.H ? 0 : Y0 + 1; const uint32 Ax = X & 4095, Ay = Y & 4095, Bx = 4096 - Ax, By = 4096 - Ay;
			const uint32 P00 = Tx[Y0 * G.W + X0], P10 = Tx[Y0 * G.W + X1], P01 = Tx[Y1 * G.W + X0], P11 = Tx[Y1 * G.W + X1]; const auto Ch = [&](int32 Sh) { const uint32 A = (P00 >> Sh & 255) * Bx + (P10 >> Sh & 255) * Ax, B = (P01 >> Sh & 255) * Bx + (P11 >> Sh & 255) * Ax; return Bright[(A * By + B * Ay) >> 20]; };
			S.Px[S.At[i]] = FColor(Ch(16), Ch(8), Ch(0), 255); // BGRA in memory
		}
	}
	const TArray<uint8>& GShineBright() // (strength * glint)^2, the glint in 1/16 steps
	{
		static TArray<uint8> T; static double Was = -1.0; if (const double St = GMCOptions.Get(TEXT("glintStrength")); St != Was) { Was = St; T.SetNum(4096); for (int32 i = 0; i < 4096; ++i) T[i] = (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(i / 16.0 / 255.0 * St) * 255.0), 0, 255); } return T;
	}
	bool GShineAsk(const FString& Name) // it is seen in this picture. false: not known (any more), it has to be made
	{
		TUniquePtr<FShine>* P = GShines.Find(Name); if (!P) return false; FShine& S = **P; if (S.Asked == GFrameCounter) return true; if (FPlatformTime::Seconds() > S.MaskUntil) return false; S.Asked = GFrameCounter; GShineNow.Add(&S); GShineNames.Add(Name); return true;
	}
	void GShineMake(const FString& Name, const FGImg& Spr, float U0, float V0, float U1, float V1, int32 W, int32 H, float Scale, const FGImg& G, bool bMoves) // the maths of GBuildGlintTex without the offset. bMoves: the picture below is an animated one, its holes are looked at again
	{
		TUniquePtr<FShine>& P = GShines.FindOrAdd(Name); if (!P) P = MakeUnique<FShine>(); FShine& S = *P; S.W = W; S.H = H; S.G = &G; S.At.Reset(); S.Uv.Reset(); S.Px.Init(FColor(0, 0, 0, 255), W * H); S.MaskUntil = bMoves ? FPlatformTime::Seconds() + 0.05 : 1e30;
		const double Cs = FMath::Cos(UE_DOUBLE_PI / 18.0), Sn = FMath::Sin(UE_DOUBLE_PI / 18.0);
		if (G.W && G.H && Spr.W && Spr.H) for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x)
		{
			const double U = U0 + (x + 0.5) / (double)W * (U1 - U0), V = V0 + (y + 0.5) / (double)H * (V1 - V0); const int32 SX = FMath::Clamp((int32)(U * Spr.W), 0, Spr.W - 1), SY = FMath::Clamp((int32)(V * Spr.H), 0, Spr.H - 1); if (Spr.P[(SY * Spr.W + SX) * 4 + 3] < 26) continue;
			const auto In = [](double A, int32 N) { const int32 M = N << 12; int32 R = (int32)((int64)FMath::RoundToDouble(A * N * 4096.0 - 2048.0) % M); return R < 0 ? R + M : R; }; S.At.Add(y * W + x); S.Uv.Add(FIntPoint(In(U * Scale * Cs - V * Scale * Sn, G.W), In(U * Scale * Sn + V * Scale * Cs, G.H)));
		}
		FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000.0), O); if (S.At.Num()) GShinePaint(S, O, GShineBright()); MCWorldTexture_Set(Name, W, H, S.Px);
	}

	// The glint pass of MCItemModels::Emit (ItemFeatureRenderer.java:48-52 foilType STANDARD -> itemGlintRenderType, :43-55
	// SPECIAL -> putBakedQuadWithGlint): every sprite quad a second time into "glint/<item>|g" (additive, both sides), vertex
	// colour white, full light (240 = 15 * 16, LightCoordsUtil.java:9). STANDARD items use the sprite rectangle uv mapped to
	// 0..1; SPECIAL items (Q502) use the sheeted decal uv3. The texture refreshes at most once per frame.
	void GItemGlintPass(int32 Id, const FData& D, const FContext& C, EMCItemContext Ctx, const FMCPose& Pose, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay)
	{
		const bool bSpecial = GIsSpecialGlint(D.Items[Id].Name); // CuboidItemModelWrapper.java:79-84, :124-126
		const double FS = (Ctx == EMCItemContext::FirstPersonLeft || Ctx == EMCItemContext::FirstPersonRight) ? 0.75 : 1.0; // computeFoilDecalPose (ItemFeatureRenderer.java:73-82): first person 0.75, else 1.0; the GUI 0.5 never reaches here, Emit :289 skips Gui
		auto Sheet = [&](const FQuad& Q, const FVector& Nm, int32 Vk, double& OU, double& OV) // Q502: setSheetedDecalUv (VertexConsumer.java:86-107): world = q / F (inverse(pose) * pose * q, the pose cancels), uv3 = -world.xy * 1/128
		{
			const double X = Q.P[Vk * 3] / FS, Y = Q.P[Vk * 3 + 1] / FS, Z = Q.P[Vk * 3 + 2] / FS; // rotateY(pi), rotateX(-pi/2), rotate(direction.getRotation()) (SheetedDecalTextureGenerator.java:96-98) reduce to the six face maps below, as MCModel_CrackUV (MCModelDraw.cpp:131)
			const double Dm[6] = { -Nm.Y, Nm.Y, -Nm.Z, Nm.Z, -Nm.X, Nm.X }; int32 Fc = 0; for (int32 i = 1; i < 6; ++i) if (Dm[i] > Dm[Fc] + 1e-6) Fc = i; // Direction.getApproximateNearest (Direction.java:319-336): max dot, strict >, ties -> first (DOWN)
			OU = (Fc <= 1 ? X : Fc == 2 ? -X : Fc == 3 ? X : Fc == 4 ? -Z : Z) * 0.0078125; OV = (Fc == 0 ? -Z : Fc == 1 ? Z : -Y) * 0.0078125; // DOWN (x,-z), UP (x,z), NORTH (-x,-y), SOUTH (x,-y), WEST (-z,-y), EAST (z,-y); SPECIAL_FOIL_TEXTURE_SCALE 1/128 (ItemFeatureRenderer.java:20)
		};
		float U0 = 1.0f, V0 = 1.0f, U1 = 0.0f, V1 = 0.0f; double TX0 = 1e9, TY0 = 1e9, TX1 = -1e9, TY1 = -1e9;
		for (const FLayer& L : C.Layers)
		{
			if (!L.Special.IsEmpty()) continue;
			FMCPose P = Pose; if (bSpecial) Apply(L, Ctx, P); // the posed normal picks the face; the standard pass needs no pose here
			for (const FQuad& Q : D.Lists[L.Quads]) for (int32 k = 0; k < 4; ++k)
			{
				U0 = FMath::Min(U0, Q.U[k]); V0 = FMath::Min(V0, Q.V[k]); U1 = FMath::Max(U1, Q.U[k]); V1 = FMath::Max(V1, Q.V[k]);
				if (bSpecial) { const int32 Dr = FMath::Min<int32>(Q.Dir, 5); double SU, SV; Sheet(Q, P.Normal(GN[Dr][0], GN[Dr][1], GN[Dr][2]), k, SU, SV); TX0 = FMath::Min(TX0, SU); TX1 = FMath::Max(TX1, SU); TY0 = FMath::Min(TY0, SV); TY1 = FMath::Max(TY1, SV); }
			}
		}
		if (!(U1 > U0)) U1 = U0 + 1e-4f; if (!(V1 > V0)) V1 = V0 + 1e-4f; // a degenerate rectangle still maps to 0..1
		if (!(TX1 > TX0)) TX1 = TX0 + 1e-6; if (!(TY1 > TY0)) TY1 = TY0 + 1e-6; // the same for the uv3 range (Q502)
		const FString Key = TEXT("glint/") + D.Items[Id].Name + TEXT("|g");
		static TMap<FString, uint64> Frames; const uint64 Now = GFrameCounter;
		if (!bSpecial) { if (const FString Tn = Key.Left(Key.Len() - 2); !GShineAsk(Tn)) { bool bMoves = false; const FGImg& Sh = GSpriteImg(); const FIntPoint Mid(FMath::FloorToInt32((U0 + U1) * 0.5 * Sh.W), FMath::FloorToInt32((V0 + V1) * 0.5 * Sh.H)); for (const FItemAnim& A : GItemAnims) bMoves |= A.Tex == TEXT("mcitemsprites") && A.Dst.Contains(Mid); GShineMake(Tn, Sh, U0, V0, U1, V1, 64, 64, MCGlintScale::Item, GGlintImg(), bMoves); } }
		else if (Frames.FindRef(Key) != Now)
		{
			Frames.Add(Key, Now); TArray<FColor> Px; GBuildSpecialGlintTex(GSpriteImg(), U0, V0, U1, V1, TX0, TY0, TX1, TY1, GGlintImg(), Px); // Q502: the SPECIAL sheeted picture
			MCWorldTexture_Set(Key.Left(Key.Len() - 2), 64, 64, Px);
		}
		FMCModelMesh& M = Out.FindOrAdd(Key);
		for (const FLayer& L : C.Layers)
		{
			if (!L.Special.IsEmpty()) continue;
			FMCPose P = Pose; Apply(L, Ctx, P);
			for (const FQuad& Q : D.Lists[L.Quads])
			{
				const int32 Dr = FMath::Min<int32>(Q.Dir, 5); const FVector Nm = P.Normal(GN[Dr][0], GN[Dr][1], GN[Dr][2]);
				const FColor Col(255, 255, 255, Overlay); const FVector2D Lt(240.0, 240.0); const int32 V = M.P.Num();
				for (int32 k = 0; k < 4; ++k) { const FVector W = P.Point(Q.P[k * 3], Q.P[k * 3 + 1], Q.P[k * 3 + 2]); double SU = 0, SV = 0; if (bSpecial) Sheet(Q, Nm, k, SU, SV); M.P.Add(FVector(W.X, W.Z, W.Y) * 100.0 + Origin); M.N.Add(FVector(Nm.X, Nm.Z, Nm.Y)); M.UV.Add(bSpecial ? FVector2D((SU - TX0) / (TX1 - TX0), 1.0 - (SV - TY0) / (TY1 - TY0)) : FVector2D((Q.U[k] - U0) / (U1 - U0), 1.0 - (Q.V[k] - V0) / (V1 - V0))); M.C.Add(Col); M.L.Add(Lt); }
				M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
			}
		}
	}

	// Q316: the worn ANIMAL armour glint. MCAnimalGear.cpp's MCGearLayers (:36-47) is not edited by this card, so the glint is a
	// post-pass on the meshes MCItemModels::Upload receives: every "mob/equipment/<body>" mesh (horse, wolf, llama, harness and
	// nautilus armour plus the saddles; the humanoid sets and the elytra go through MCHumanoidGear.cpp's GlintModel calls) of an
	// entity whose body (slot 6) or saddle (slot 7) stack has foil (SimpleEquipmentLayer.java:58-76 passes its own slot's stack to
	// EquipmentLayerRenderer.renderLayers) is submitted a second time, white, full light, uv unchanged, into
	// "glint/mob_equipment_...|g". EquipmentLayerRenderer.java:80-88: only the FIRST drawn layer glints; in the row table
	// (MCArmorLooks.cpp:32-116) every "_overlay" row follows its base row of the same set, so skipping the overlays keeps that rule.
	// Scale 0.16 and enchanted_glint_armor as the armor glint render type (RenderTypes.java:87-103, TextureTransform.java:38).
	void GAnimalGlintPass(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Meshes, FMCItemMeshes& Out)
	{
		const AMCEntityActor* Actor = Mesh ? Cast<AMCEntityActor>(Mesh->GetOwner()) : nullptr;
		const UMCConnection* Conn = MCSound_Connection();
		const FMCEntityRecord* R = Actor && Conn ? Conn->EntityStore.Find(Actor->Eid) : nullptr;
		if (!R) return;
		for (const auto& KV : Meshes)
		{
			const FString& Key = KV.Key;
			if (!Key.StartsWith(TEXT("mob/equipment/")) || Key.Contains(TEXT("humanoid")) || Key.Contains(TEXT("wings"))) continue;
			if (Key.EndsWith(TEXT("_overlay"))) continue; // :86-88 the first drawn layer only
			const FMCEquipItem& E = R->Equip[Key.Contains(TEXT("_saddle")) ? 7 : 6]; // SimpleEquipmentLayer.java:58-60 its own slot's stack
			if (E.IsEmpty() || !E.bFoil) continue; // EquipmentLayerRenderer.java:74,77 hasFoil
			const FString GKey = TEXT("glint/") + Key.Replace(TEXT("/"), TEXT("_")) + TEXT("|g");
			if (const FString Tn = GKey.Left(GKey.Len() - 2); !GShineAsk(Tn)) if (const FGImg& T = GModelTexImg(Key); T.W && T.H) { const FIntPoint Sz = GGlintSize(GKey, T); GShineMake(Tn, T, 0.0f, 0.0f, 1.0f, 1.0f, Sz.X, Sz.Y, MCGlintScale::Armor, GArmorGlintImg(), false); } // Content/MCUnreal/Textures/mob/equipment/... .png
			FMCModelMesh& G = Out.FindOrAdd(GKey); const int32 V = G.P.Num(); // the same triangles, posed already by MCGearLayers
			G.P.Append(KV.Value.P); G.N.Append(KV.Value.N); G.UV.Append(KV.Value.UV);
			for (int32 I : KV.Value.T) G.T.Add(I + V);
			for (const FColor& C : KV.Value.C) G.C.Add(FColor(255, 255, 255, C.A)); // white, the hurt overlay's alpha kept
			for (int32 i = 0; i < KV.Value.P.Num(); ++i) G.L.Add(FVector2D(240.0, 240.0)); // full light as GItemGlintPass (:149)
		}
	}
}

int32 MCItemModels::IdOf(const FString& Name) { FString N = Name; N.RemoveFromStart(TEXT("minecraft:")); const int32* I = Data().Ids.Find(N); return I ? *I : -1; }
const TMap<FString, FIntRect>& MCItemModels::SpriteRects() { return GMCItemSpriteRects(); }
const FString& MCItemModels::NameOf(int32 Id) { static const FString E; const FData& D = Data(); return D.Items.IsValidIndex(Id) ? D.Items[Id].Name : E; }
int32 MCItemModels::ViewOf(int32 Id, const FString& Trim, int32 Dye, const TSharedPtr<FMCPackComps>& Comps)
{
	const FData& D = Data(); if (!D.Cases.Contains(Id)) return Id; const FString& N = D.Items[Id].Name;
	const auto Case = [&](const FString& V) { const int32* I = D.Ids.Find(N + TEXT("@=") + V); return I ? *I : -1; };
	if (!Trim.IsEmpty()) { FString T = Trim; T.RemoveFromStart(TEXT("minecraft:")); if (const int32 I = Case(T); I >= 0) return I; }
	if (Dye >= 0) if (const int32 I = Case(TEXT("dyed")); I >= 0) return I;
	if (Comps) for (const auto& KV : Comps->BlockState) if (KV.Key == TEXT("honey_level") || KV.Key == TEXT("level") || KV.Key == TEXT("copper_golem_pose") || KV.Key == TEXT("mode")) if (const int32 I = Case(KV.Value); I >= 0) return I; // ItemBlockState.java:24-25
	return Id;
}
static bool GMCPackPlain = false; // Emit is drawing the plain item for a definition of a pack
static bool MCPackLayers(int32 Id, const FMCItemTints* Tint, EMCItemContext Ctx, TArray<FMCPackItemLayer>& Ls) // the layers a pack or the item_model component gives this item
{
	if (GMCPackPlain || (!GMCServerPackModelJson.Num() && !(Tint && Tint->Pack))) return false;
	return MCPackItem_Resolve(Tint && Tint->Pack ? *Tint->Pack : MCPackItem_Default(Id), Tint, Ctx, Ls);
}

bool MCItemModels::UsesBlockLight(int32 Id, EMCItemContext C, const FMCItemTints* Tint) { TArray<FMCPackItemLayer> Ls; if (MCPackLayers(Id, Tint, C, Ls) && Ls.Num()) { if (Ls[0].Model) return Ls[0].Model->bBlockLight; Id = Ls[0].VanillaId; } if (Tint) Id = ViewOf(Id, Tint->Trim, Tint->Dye, Tint->Comps); const FContext* X = Find(Id, C); return X && X->bBlockLight; }

FMCItemTints MCItemModels::TintsOf(int32 Dye, bool bHasPotion, int32 PotionColor, const TArray<int32>& FireworkExplosion, bool bFoil, const TArray<TPair<FString, int32>>& BannerPatterns, int32 BaseColor)
{
	FMCItemTints T; T.bFoil = bFoil; T.Dye = Dye; T.bHasPotion = bHasPotion; T.PotionColor = PotionColor; T.FireworkColors = FireworkExplosion; T.BannerPatterns = BannerPatterns; T.BaseColor = BaseColor; return T; // Q337: the stack's own banner layers + base colour (BannerPatternLayers.java:88-89, DataComponents.java:326-328)
}

// FoilType.SPECIAL on the model of a pack: every quad gets its own piece of one picture, which holds the shine at the sheeted decal place of each point and is black where the quad's texture is see-through.
static void MCItem_PackSpecialGlint(int32 Id, const FMCPackModel& Mo, EMCItemContext Ctx, const FMCPose& P, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay)
{
	const double FS = Ctx == EMCItemContext::FirstPersonLeft || Ctx == EMCItemContext::FirstPersonRight ? 0.75 : 1.0; // computeFoilDecalPose
	struct FPiece { const FMCPackModel::FQuad* Q; const FGImg* Pic; FVector Nm; double S[4], T[4]; int32 X, Y, W, H; }; TArray<FPiece> Pieces; int32 X = 0, Y = 0, Row = 0; const int32 Wide = 256;
	for (const FMCPackModel::FQuad& Q : Mo.Quads)
	{
		const FString Tx = TEXT("pk/") + (Q.Texture.Contains(TEXT(":")) ? Q.Texture : TEXT("minecraft:") + Q.Texture).Replace(TEXT(":"), TEXT("/")); FGImg& Pic = GItemPics.FindOrAdd(Tx);
		if (!Pic.W) { FString N = Tx.Mid(3); N[N.Find(TEXT("/"))] = TEXT(':'); MCPackItem_Picture(N, Pic.W, Pic.H, Pic.P); }
		FPiece& K = Pieces.AddDefaulted_GetRef(); K.Q = &Q; K.Pic = nullptr; const int32 Dr = FMath::Min<int32>(Q.Dir, 5); K.Nm = P.Normal(GN[Dr][0], GN[Dr][1], GN[Dr][2]);
		const double Dm[6] = { -K.Nm.Y, K.Nm.Y, -K.Nm.Z, K.Nm.Z, -K.Nm.X, K.Nm.X }; int32 Fc = 0; for (int32 i = 1; i < 6; ++i) if (Dm[i] > Dm[Fc] + 1e-6) Fc = i; // as in GItemGlintPass
		for (int32 k = 0; k < 4; ++k) { const double A = Q.P[k * 3] / FS, B = Q.P[k * 3 + 1] / FS, C = Q.P[k * 3 + 2] / FS; K.S[k] = (Fc <= 1 ? A : Fc == 2 ? -A : Fc == 3 ? A : Fc == 4 ? -C : C) * 0.0078125; K.T[k] = (Fc == 0 ? -C : Fc == 1 ? C : -B) * 0.0078125; }
		const auto Texels = [&](int32 A, int32 B) { return FMath::Max(FMath::Abs(Q.U[B] - Q.U[A]) * Pic.W, FMath::Abs(Q.V[B] - Q.V[A]) * Pic.H); }; K.W = FMath::Clamp(FMath::CeilToInt32(Texels(0, 1) * 4.0), 2, 64); K.H = FMath::Clamp(FMath::CeilToInt32(Texels(1, 2) * 4.0), 2, 64);
		if (X + K.W > Wide) { X = 0; Y += Row; Row = 0; } K.X = X; K.Y = Y; X += K.W; Row = FMath::Max(Row, K.H);
	}
	const int32 High = Y + Row; if (High <= 0) return; for (int32 i = 0; i < Pieces.Num(); ++i) { const FString Tx = TEXT("pk/") + (Pieces[i].Q->Texture.Contains(TEXT(":")) ? Pieces[i].Q->Texture : TEXT("minecraft:") + Pieces[i].Q->Texture).Replace(TEXT(":"), TEXT("/")); Pieces[i].Pic = GItemPics.Find(Tx); } // the map has stopped growing
	const FString Key = FString::Printf(TEXT("glint/pkspecial_%d_%llx_%d|g"), Id, (uint64)(UPTRINT)&Mo, High); static TMap<FString, uint64> Frames;
	if (Frames.FindRef(Key) != GFrameCounter)
	{
		Frames.Add(Key, GFrameCounter); TArray<FColor> Px; Px.Init(FColor(0, 0, 0, 255), Wide * High); const FGImg& G = GGlintImg(); const double Strength = GMCOptions.Get(TEXT("glintStrength")), Cs = FMath::Cos(UE_DOUBLE_PI / 18.0), Sn = FMath::Sin(UE_DOUBLE_PI / 18.0); FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000.0), O);
		if (G.W && G.H) for (const FPiece& K : Pieces) for (int32 y = 0; y < K.H; ++y) for (int32 x = 0; x < K.W; ++x)
		{
			const double a = (x + 0.5) / K.W, b = (y + 0.5) / K.H, W0 = (1 - a) * (1 - b), W1 = a * (1 - b), W2 = a * b, W3 = (1 - a) * b; const FMCPackModel::FQuad& Q = *K.Q; const FGImg& T = *K.Pic; if (!T.W || !T.H) continue;
			const double U = Q.U[0] * W0 + Q.U[1] * W1 + Q.U[2] * W2 + Q.U[3] * W3, V = Q.V[0] * W0 + Q.V[1] * W1 + Q.V[2] * W2 + Q.V[3] * W3; const int32 TX = FMath::Clamp((int32)(U * T.W), 0, T.W - 1), TY = FMath::Clamp((int32)(V * T.H), 0, T.H - 1); if (T.P[(TY * T.W + TX) * 4 + 3] < 26) continue;
			const double S = (K.S[0] * W0 + K.S[1] * W1 + K.S[2] * W2 + K.S[3] * W3) * MCGlintScale::Item, R = (K.T[0] * W0 + K.T[1] * W1 + K.T[2] * W2 + K.T[3] * W3) * MCGlintScale::Item;
			const double FX = (S * Cs - R * Sn - O.O0) * G.W - 0.5, FY = (S * Sn + R * Cs + O.O1) * G.H - 0.5; const int32 IX = FMath::FloorToInt32(FX), IY = FMath::FloorToInt32(FY); const double AX = FX - IX, AY = FY - IY; // GBuildSpecialGlintTex
			const auto At = [&G](int32 I, int32 J) { return &G.P[((((J % G.H) + G.H) % G.H) * G.W + ((I % G.W) + G.W) % G.W) * 4]; }; const uint8 *P00 = At(IX, IY), *P10 = At(IX + 1, IY), *P01 = At(IX, IY + 1), *P11 = At(IX + 1, IY + 1); uint8 Rgb[3];
			for (int32 c = 0; c < 3; ++c) { const int32 k = 2 - c; const double L = ((P00[k] * (1 - AX) + P10[k] * AX) * (1 - AY) + (P01[k] * (1 - AX) + P11[k] * AX) * AY) / 255.0; Rgb[c] = (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(L * Strength) * 255.0), 0, 255); }
			Px[(K.Y + y) * Wide + K.X + x] = FColor(Rgb[0], Rgb[1], Rgb[2], 255);
		}
		MCWorldTexture_Set(Key.Left(Key.Len() - 2), Wide, High, Px);
	}
	FMCModelMesh& M = Out.FindOrAdd(Key);
	for (const FPiece& K : Pieces)
	{
		const int32 V = M.P.Num(); static const int32 CX[4] = { 0, 1, 1, 0 }, CY[4] = { 0, 0, 1, 1 };
		for (int32 k = 0; k < 4; ++k) { const FVector W = P.Point(K.Q->P[k * 3], K.Q->P[k * 3 + 1], K.Q->P[k * 3 + 2]); M.P.Add(FVector(W.X, W.Z, W.Y) * 100.0 + Origin); M.N.Add(FVector(K.Nm.X, K.Nm.Z, K.Nm.Y)); M.UV.Add(FVector2D((K.X + CX[k] * K.W) / (double)Wide, 1.0 - (K.Y + CY[k] * K.H) / (double)High)); M.C.Add(FColor(255, 255, 255, Overlay)); M.L.Add(FVector2D(240.0, 240.0)); }
		M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
	}
}

void MCItemModels::SetPicture(const FString& Tex, int32 W, int32 H, const TArray<uint8>& BGRA) { FGImg& I = GItemPics.FindOrAdd(Tex); I.W = W; I.H = H; I.P = BGRA; for (auto& S : GShines) S.Value->MaskUntil = 0; }
bool MCItemModels::IsSpecialGlint(int32 ViewId) { FString N = NameOf(ViewId); if (const int32 At = N.Find(TEXT("@")); At >= 0) N.LeftInline(At); return GIsSpecialGlint(N); }
TMap<FString, TArray<FVector2D>>* MCItemModels::DecalUV = nullptr;

// SheetedDecalTextureGenerator.setSheetedDecalUv with the GUI's decal pose (computeFoilDecalPose: the matrix times 0.5, so its inverse gives twice the place in the model), scale 1 / 128
static FVector2D MCItemDecalAt(int32 Dir, const float* Q)
{
	const double X = Q[0] / 64.0, Y = Q[1] / 64.0, Z = Q[2] / 64.0;
	switch (Dir) { case 0: return FVector2D(X, -Z); case 1: return FVector2D(X, Z); case 2: return FVector2D(-X, -Y); case 3: return FVector2D(X, -Y); case 4: return FVector2D(-Z, -Y); default: return FVector2D(Z, -Y); }
}

void MCItemModels::Emit(int32 Id, EMCItemContext Ctx, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay, const FMCItemTints* Tint, int32 Seed)
{
	(void)Seed; // the baked dump has one resolved layer set per item + context (ItemModelResolver.java:64 ItemModel.update variant resolution already applied)
	if (TArray<FMCPackItemLayer> Ls; MCPackLayers(Id, Tint, Ctx, Ls))
	{
		for (const FMCPackItemLayer& L : Ls)
		{
			if (!L.Model) { TGuardValue<bool> Plain(GMCPackPlain, true); Emit(MCPackItem_Default(Id).ItemId == L.VanillaId ? Id : L.VanillaId, Ctx, Pose, Light, Out, Origin, Overlay, Tint, Seed); continue; }
			const FMCPackModel& Mo = *L.Model; const int32 X = FMath::Min((int32)Ctx, MCPackMCtxCount - 1); FLayer F; F.bTransform = true;
			for (int32 i = 0; i < 3; ++i) { F.R[i] = Mo.R[X][i]; F.T[i] = Mo.T[X][i]; F.S[i] = Mo.S[X][i]; }
			for (int32 c = 0; c < 4; ++c) for (int32 r = 0; r < 4; ++r) F.L[c * 4 + r] = L.Local.M[r][c];
			FMCPose P = Pose; Apply(F, Ctx, P); const bool bSpecialGlint = Tint && Tint->bFoil && Ctx != EMCItemContext::Gui && IsSpecialGlint(Id); if (bSpecialGlint) MCItem_PackSpecialGlint(Id, Mo, Ctx, P, Out, Origin, Overlay);
			for (const FMCPackModel::FQuad& Q : Mo.Quads)
			{
				const FString Tx = TEXT("pk/") + (Q.Texture.Contains(TEXT(":")) ? Q.Texture : TEXT("minecraft:") + Q.Texture).Replace(TEXT(":"), TEXT("/"));
				const int32 Dr = FMath::Min<int32>(Q.Dir, 5); const FVector Nm = P.Normal(GN[Dr][0], GN[Dr][1], GN[Dr][2]); const double Li = FMath::Min(1.0, (FMath::Max(0.0, GMCModelLight[0] | Nm) + FMath::Max(0.0, GMCModelLight[1] | Nm)) * 0.6 + 0.4);
				const uint32 T = L.Tints.IsValidIndex(Q.Tint) ? L.Tints[Q.Tint] : 0xFFFFFFFFu; const double Em = Q.Emission * 16;
				const auto Put = [&](const FString& Key, const FColor& Col, const FVector2D& Lt)
				{
					FMCModelMesh& M = Out.FindOrAdd(Key); const int32 V = M.P.Num();
					for (int32 k = 0; k < 4; ++k) { const FVector W = P.Point(Q.P[k * 3], Q.P[k * 3 + 1], Q.P[k * 3 + 2]); M.P.Add(FVector(W.X, W.Z, W.Y) * 100.0 + Origin); M.N.Add(FVector(Nm.X, Nm.Z, Nm.Y)); M.UV.Add(FVector2D(Q.U[k], 1.0 - Q.V[k])); M.C.Add(Col); M.L.Add(Lt); if (DecalUV) DecalUV->FindOrAdd(Key).Add(MCItemDecalAt(Dr, &Q.P[k * 3])); }
					M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
				};
				Put(Q.bTranslucent ? Tx + TEXT("|t") : Tx, FColor((uint8)((T >> 16 & 255) * Li + 0.5), (uint8)((T >> 8 & 255) * Li + 0.5), (uint8)((T & 255) * Li + 0.5), Overlay), FVector2D(FMath::Max(Light.X, Em), FMath::Max(Light.Y, Em)));
				if (!Tint || !Tint->bFoil || Ctx == EMCItemContext::Gui || bSpecialGlint) continue;
				const FString Gn = TEXT("glint/") + Tx.Replace(TEXT("/"), TEXT("_")), GKey = Gn + TEXT("|g"); // the moving shine over this picture
				if (!GShineAsk(Gn)) { FGImg& Pic = GItemPics.FindOrAdd(Tx); FString N = Tx.Mid(3); N[N.Find(TEXT("/"))] = TEXT(':'); if (!Pic.W) MCPackItem_Picture(N, Pic.W, Pic.H, Pic.P); const FGImg Own = Pic; GShineMake(Gn, Own, 0.0f, 0.0f, 1.0f, 1.0f, 64, 64, MCGlintScale::Item, GGlintImg(), false); }
				Put(GKey, FColor(255, 255, 255, Overlay), FVector2D(240.0, 240.0));
			}
		}
		return;
	}
	if (Tint) Id = ViewOf(Id, Tint->Trim, Tint->Dye, Tint->Comps);
	const FContext* C = Find(Id, Ctx); if (!C) return; const FData& D = Data(); const FVector L0 = GMCModelLight[0], L1 = GMCModelLight[1];
	const EMCItemTintKind TK = Tint ? TintKindOf(D.Items[Id].Name) : TckBaked; // the stack's tint sources, CuboidItemModelWrapper.java:87-91
	for (const FLayer& L : C->Layers)
	{
		FMCPose P = Pose; Apply(L, Ctx, P);
		if (!L.Special.IsEmpty()) { MCSpecial::SetItemBannerData(Id, Tint ? Tint->BannerPatterns : TArray<TPair<FString, int32>>(), Tint ? Tint->BaseColor : -1); MCSpecial::EmitItem(L.Special, D.Items[Id].Name, P, Light, Out, Origin); if (Tint && Tint->bFoil && Ctx != EMCItemContext::Gui) MCSpecial::GlintItem(L.Special, P, Out, Origin, Tint->BannerPatterns.Num() || Tint->BaseColor >= 0 ? Tint->BannerPatterns.Num() : -1); continue; } // Q316: TridentSpecialRenderer.java:32-37 / ShieldSpecialRenderer.java:54-66 submit hasFoil to the glint render type; the Gui icon draws its own glint as :196. Q337: the emitting stack's BANNER_PATTERNS / BASE_COLOR fed to EmitItem right before the call (ShieldSpecialRenderer.java:49-53)
		for (const FQuad& Q : D.Lists[L.Quads])
		{
			FMCModelMesh& M = Out.FindOrAdd(Q.bTranslucent ? TEXT("mcitemsprites|t") : TEXT("mcitemsprites"));
			const int32 Dr = FMath::Min<int32>(Q.Dir, 5); const FVector Nm = P.Normal(GN[Dr][0], GN[Dr][1], GN[Dr][2]); const double Li = FMath::Min(1.0, (FMath::Max(0.0, L0 | Nm) + FMath::Max(0.0, L1 | Nm)) * 0.6 + 0.4);
			uint32 T = L.Tints.IsValidIndex(Q.Tint) ? L.Tints[Q.Tint] : 0xFFFFFFFFu;
			if (Tint && Q.Tint >= 0) switch (TK) // Q.Tint -1 = untinted quad, BakedQuad.MaterialInfo.isTinted (ItemFeatureRenderer.java:88-89)
			{
			case TckDye: if (Tint->Dye >= 0) T = (uint32)(Tint->Dye | (int32)0xFF000000); break; // Dye.java:19 DyedItemColor.getOrDefault(stack, default)
			case TckDyeOver: if (Tint->Dye >= 0 && Q.Tint == 1) T = (uint32)(Tint->Dye | (int32)0xFF000000); break;
			case TckPotion: T = (uint32)((Tint->PotionColor >= 0 ? Tint->PotionColor : -13083194) | (int32)0xFF000000); break; // Potion.java:19-26 default -13083194 (0xFF385DC6); empty/water bottles fall back to it (PotionContents.java:125-127, :151 totalWeight==0 -> getColorOptional empty)
			case TckFirework: // Firework.java:29-48 on the FIREWORK_EXPLOSION colors; tint index 0 is the BLANK_LAYER constant (ItemModelGenerators.java:55,158), index 1 the Firework source (:872)
				if (Q.Tint == 1 && Tint->FireworkColors.Num() == 1) T = (uint32)(Tint->FireworkColors[0] | (int32)0xFF000000); // :33-34 ARGB.opaque
				else if (Q.Tint == 1 && Tint->FireworkColors.Num() > 1) { int32 Sr = 0, Sg = 0, Sb = 0; for (int32 V : Tint->FireworkColors) { Sr += (V >> 16 & 255); Sg += (V >> 8 & 255); Sb += (V & 255); } T = (uint32)(0xFF000000 | ((Sr / Tint->FireworkColors.Num()) << 16) | ((Sg / Tint->FireworkColors.Num()) << 8) | (Sb / Tint->FireworkColors.Num())); } // :37-48 mean of the channels, int division truncates
				break;
			case TckGrass: if (Tint->Grass >= 0) T = (uint32)Tint->Grass; break; // GrassColorSource.java:27 GrassColor.get(temperature, downfall); vanilla models pass no level, so the baked default stands
			default: if (Tint->Cmd >= 0) T = (uint32)(Tint->Cmd | (int32)0xFF000000); else if (Tint->Team >= 0) T = (uint32)Tint->Team; break; // CustomModelDataSource.java:25-30, TeamColor.java:21-31; no vanilla item model uses these sources
			}
			const FColor Col((uint8)((T >> 16 & 255) * Li + 0.5), (uint8)((T >> 8 & 255) * Li + 0.5), (uint8)((T & 255) * Li + 0.5), Overlay);
			const FVector2D Lt(FMath::Max<double>(Light.X, Q.Emission * 16), FMath::Max<double>(Light.Y, Q.Emission * 16)); const int32 V = M.P.Num();
			for (int32 k = 0; k < 4; ++k) { const FVector W = P.Point(Q.P[k * 3], Q.P[k * 3 + 1], Q.P[k * 3 + 2]); M.P.Add(FVector(W.X, W.Z, W.Y) * 100.0 + Origin); M.N.Add(FVector(Nm.X, Nm.Z, Nm.Y)); M.UV.Add(FVector2D(Q.U[k], 1.0 - Q.V[k])); M.C.Add(Col); M.L.Add(Lt); if (DecalUV) DecalUV->FindOrAdd(Q.bTranslucent ? TEXT("mcitemsprites|t") : TEXT("mcitemsprites")).Add(MCItemDecalAt(Dr, &Q.P[k * 3])); }
			M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		}
	}
	if (Tint && Tint->bFoil && Ctx != EMCItemContext::Gui) GItemGlintPass(Id, D, *C, Ctx, Pose, Out, Origin, Overlay); // the icon (Gui) draws its own glint, MCItemIcon.cpp:118-129 DrawFoil
}

void MCItemModels::GlintModel(const mcm::ModelPart& Root, const FMCPose& P, const FString& Texture, uint8 Overlay, double Lift, FMCItemMeshes& Out, float Scale, bool bArmorGlint, const FVector& Origin)
{
	// Q316: the model's triangles a second time into "glint/<Texture with / -> _>|g" (EquipmentLayerRenderer.java:86
	// armorCutoutNoCullGlint, RenderTypes.java:87-103; TridentSpecialRenderer.java:32-37 entitySolidGlint). The picture is the
	// model texture times 2 (at most 128 wide) holding the glint colour where the model texture is opaque, black elsewhere;
	// the model's own uv samples it because MCModel_Emit stores (u, 1 - v) (MCModelDraw.cpp:129) and GBuildGlintTex builds
	// row y at v = y / H, the Java v. Rebuilt at most once per frame, only for keys drawn in that frame.
	const FString Key = TEXT("glint/") + Texture.Replace(TEXT("/"), TEXT("_")) + TEXT("|g");
	if (const FString Tn = Key.Left(Key.Len() - 2); !GShineAsk(Tn)) if (const FGImg& T = GModelTexImg(Texture); T.W && T.H) { const FIntPoint Sz = GGlintSize(Key, T); GShineMake(Tn, T, 0.0f, 0.0f, 1.0f, 1.0f, Sz.X, Sz.Y, Scale, bArmorGlint ? GArmorGlintImg() : GGlintImg(), false); } // Content/MCUnreal/Textures/<Texture>.png
	FMCModelMesh& M = Out.FindOrAdd(Key);
	MCModel_Emit(Root, P, FColor::White, Overlay, Lift, M, Origin);
	while (M.L.Num() < M.P.Num()) M.L.Add(FVector2D(240.0, 240.0)); // full light as GItemGlintPass (:149), LightCoordsUtil.java:9
}

bool MCItemModels::AskGlint(const FString& Key) { return GShineAsk(Key.EndsWith(TEXT("|g")) ? Key.Left(Key.Len() - 2) : Key); }
void MCItemModels::TickGlint() // the pictures of all that shines in this picture of the world, 60 times a second: the pattern moves by a third of a texel meanwhile
{
	if (!GShineNow.Num()) return; const double Time = FPlatformTime::Seconds(); const TArray<uint8>& Bright = GShineBright(); FMCGlintState O; MCGlint_Offsets((int64)(Time * 1000.0), O); TArray<int32> Due; for (int32 i = 0; i < GShineNow.Num(); ++i) if (FShine& S = *GShineNow[i]; Time >= S.Next && S.At.Num()) { S.Next = Time + 0.0155; Due.Add(i); }
	ParallelFor(Due.Num(), [&](int32 i) { GShinePaint(*GShineNow[Due[i]], O, Bright); }, Due.Num() < 3 ? EParallelForFlags::ForceSingleThread : EParallelForFlags::None); for (const int32 i : Due) MCWorldTexture_Set(GShineNames[i], GShineNow[i]->W, GShineNow[i]->H, GShineNow[i]->Px); GShineNow.Reset(); GShineNames.Reset();
}

bool MCItemModels::HasFoil(int32 Id) { const FContext* X = Find(Id, EMCItemContext::Gui); if (X) for (const FLayer& L : X->Layers) if (L.Foil) return true; return false; }

// Q424: sprite name -> block atlas texture index (GCBTextureNames == GAtlasRects order), for SpritePicture.
const TMap<FString, int32>& GItemAtlasTiles()
{
	static const TMap<FString, int32> M = []
	{
		TMap<FString, int32> R; for (int32 i = 0; i < (int32)GMCBlockModels::GCBNumTextures; ++i) R.Add(FString(ANSI_TO_TCHAR(GMCBlockModels::GCBTextureNames[i])), i); return R;
	}();
	return M;
}

bool MCItemModels::SpritePicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA)
{
	FItemAnim St; if (int32 F0; GItemStrip(Name, St, F0)) { W = St.FW; H = St.FH; GItemFrame(St, F0, F0, 0, W, H, BGRA); return true; } // a pack's picture in its own size, its first frame
	const TMap<FString, FIntRect>& Rects = GMCItemSpriteRects();
	FIntRect R(0, 0, 0, 0); const FIntRect* Q = Rects.Find(Name);
	if (Q) R = *Q;
	else // a block atlas sprite no item model uses: GCBTextureNames[i] <-> GAtlasRects[i], frame 0 of animations (MCAtlas.generated.h:6,26)
	{
		const int32* T = GItemAtlasTiles().Find(Name); if (!T) return false;
		const GMCAtlas::FCAtlasRect& A = GBlockAtlasImg().H == MCAtlas().H && GBlockAtlasImg().W == MCAtlas().W ? MCAtlas().Rects[*T] : GMCAtlas::GAtlasRects[*T];
		R = FIntRect((int32)A.X, (int32)A.Y, (int32)(A.X + A.W), (int32)(A.Y + A.H));
		const FGImg& B = GBlockAtlasImg(); if (!B.W || !B.H || R.Width() < 1 || R.Height() < 1 || R.Max.X > B.W || R.Max.Y > B.H) return false;
		W = R.Width(); H = R.Height(); BGRA.SetNum(W * H * 4);
		for (int32 y = 0; y < H; ++y) FMemory::Memcpy(&BGRA[y * W * 4], &B.P[((R.Min.Y + y) * B.W + R.Min.X) * 4], W * 4);
		return true;
	}
	const FGImg& I = GSpriteOriginal(); if (R.Max.X > I.W || R.Max.Y > I.H) return false;
	W = R.Width(); H = R.Height(); BGRA.SetNum(W * H * 4);
	for (int32 y = 0; y < H; ++y) FMemory::Memcpy(&BGRA[y * W * 4], &I.P[((R.Min.Y + y) * I.W + R.Min.X) * 4], W * 4);
	return true;
}

const uint8* MCItemModels::SheetView(int32& W, int32& H) { const FGImg& I = GSpriteImg(); W = I.W; H = I.H; return I.W && I.H ? I.P.GetData() : nullptr; }

int32 MCItemModels::AnimAt(const FString& Tex, double U, double V)
{
	if (Tex != TEXT("mcitemsprites")) { const int32* A = GItemAnimPk.Find(Tex); return A ? *A : -1; }
	const FGImg& I = GSpriteImg(); const int32 PX = FMath::FloorToInt32(U * I.W), PY = FMath::FloorToInt32(V * I.H);
	for (int32 i = 0; i < GItemAnims.Num(); ++i) if (GItemAnims[i].Tex == Tex && GItemAnims[i].Dst.Contains(FIntPoint(PX, PY))) return i; return -1;
}
int32 MCItemModels::AnimState(int32 Index) { return GItemAnims.IsValidIndex(Index) ? GItemAnims[Index].Stamp : -1; }
const uint8* MCItemModels::AnimPixels(const FString& Tex) { const int32* A = GItemAnimPk.Find(Tex); return A && GItemAnims[*A].Now.Num() ? GItemAnims[*A].Now.GetData() : nullptr; }

// TextureAtlas.cycleAnimationFrames for the item atlas, with the clock of MCAtlas_TickAnimations.
void MCItemModels::TickSheet(int64 Tick)
{
	GItemAnimTick = Tick; FGImg& Sheet = GSpriteImg();
	for (FItemAnim& A : GItemAnims) if (GItemAnimStep(A))
	{
		if (A.Tex == TEXT("mcitemsprites")) for (int32 y = 0; y < A.Dst.Height(); ++y) FMemory::Memcpy(&Sheet.P[((int64)(A.Dst.Min.Y + y) * Sheet.W + A.Dst.Min.X) * 4], &A.Now[y * A.Dst.Width() * 4], A.Dst.Width() * 4);
		MCWorldTexture_Patch(A.Tex, A.Dst.Min.X, A.Dst.Min.Y, A.Dst.Width(), A.Dst.Height(), A.Now.GetData());
	}
}

bool MCItemModels::PackPicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA)
{
	FString Full = Name; Full.RemoveFromStart(TEXT("minecraft:")); FItemAnim A; int32 F0; if (!GItemStrip(Full, A, F0)) return false; W = A.FW; H = A.FH; GItemFrame(A, F0, F0, 0, W, H, BGRA);
	const FString Tex = TEXT("pk/") + (Name.Contains(TEXT(":")) ? Name : TEXT("minecraft:") + Name).Replace(TEXT(":"), TEXT("/"));
	if (A.Frames.Num() && !GItemAnimPk.Contains(Tex)) { A.Tex = Tex; A.Dst = FIntRect(0, 0, W, H); GItemAnimPk.Add(Tex, GItemAnims.Add(MoveTemp(A))); }
	return true;
}

// The packs' item and block pictures in the sheet of the baked models: the sheet grows as a whole when they have more pixels (the quads' uvs are
// parts of it, so they stay right), every picture is one frame there and TickSheet writes the others. Without a pack nothing changes.
void MCItemModels::ReloadPackSheet()
{
	GItemPics.Reset(); GItemBounds.Reset(); GItemAnims.Reset(); GItemAnimPk.Reset(); GShineNow.Reset(); GShineNames.Reset(); GShines.Reset();
	FGImg& Sheet = GSpriteImg(); const FGImg& Base = GSpriteOriginal(); if (!Base.W || !Base.H) return;
	int32 Hit = 0, K = 1; TArray<TPair<FItemAnim, int32>> Pics; // with the first frame
	for (const auto& KV : GMCItemSpriteRects())
	{
		if (KV.Value.Width() < 1 || KV.Value.Height() < 1) continue; TPair<FItemAnim, int32> P; if (!GItemStrip(KV.Key, P.Key, P.Value)) continue;
		P.Key.Tex = TEXT("mcitemsprites"); P.Key.Dst = KV.Value; K = FMath::Max(K, FMath::DivideAndRoundUp(P.Key.FW, KV.Value.Width())); Hit += GMCServerPackTextures.Contains(MCAtlas_TexturePath(KV.Key)) ? 1 : 0; Pics.Add(MoveTemp(P));
	}
	K = FMath::Clamp(K, 1, FMath::Max(1, 8192 / FMath::Max(Base.W, Base.H))); const bool bGrew = Sheet.W != Base.W * K;
	if (K == 1) Sheet = Base; else { Sheet.W = Base.W * K; Sheet.H = Base.H * K; Sheet.P.SetNumUninitialized((int64)Sheet.W * Sheet.H * 4); for (int32 y = 0; y < Sheet.H; ++y) for (int32 x = 0; x < Sheet.W; ++x) FMemory::Memcpy(&Sheet.P[((int64)y * Sheet.W + x) * 4], &Base.P[((int64)(y / K) * Base.W + x / K) * 4], 4); }
	for (auto& P : Pics)
	{
		FItemAnim& A = P.Key; A.Dst = FIntRect(A.Dst.Min * K, A.Dst.Max * K); TArray<uint8> Px; if (A.Frames.Num()) { GItemAnimStep(A); Px = A.Now; } else GItemFrame(A, P.Value, P.Value, 0, A.Dst.Width(), A.Dst.Height(), Px);
		for (int32 y = 0; y < A.Dst.Height(); ++y) FMemory::Memcpy(&Sheet.P[((int64)(A.Dst.Min.Y + y) * Sheet.W + A.Dst.Min.X) * 4], &Px[y * A.Dst.Width() * 4], A.Dst.Width() * 4); if (A.Frames.Num()) GItemAnims.Add(MoveTemp(A));
	}
	// the SpritePicture block-atlas fallback follows the pack block overrides too (MCAtlasPixels carries them since MCApplyPackAtlasOverrides ran first)
	FGImg& Atlas = GBlockAtlasImg(); const TArray<uint8>& AP = MCAtlasPixels();
	if (Atlas.W > 0 && Atlas.H > 0 && AP.Num() >= (int64)MCAtlas().W * MCAtlas().H * 4) { Atlas.P = AP; Atlas.W = MCAtlas().W; Atlas.H = MCAtlas().H; }
	static bool bChanged = false; const bool bWas = bChanged; bChanged = Hit > 0;
	if (!Hit && !bWas && !bGrew && !GItemAnims.Num()) return; // the texture already shows the original sheet
	// refill the "mcitemsprites" world texture in place (as MCWorldTexture_ReloadPacks does): the material that samples it stays valid.
	UTexture2D* T = MCWorldTexture(TEXT("mcitemsprites")); if (!T) return;
	FTexturePlatformData* D = T->GetPlatformData(); if (!D || !D->Mips.Num()) return;
	FlushRenderingCommands(); // the drawing thread may still be loading the size before (a build without the editor stops at that; the others read past the end)
	D->SizeX = Sheet.W; D->SizeY = Sheet.H; FTexture2DMipMap& M = D->Mips[0]; M.SizeX = Sheet.W; M.SizeY = Sheet.H;
	M.BulkData.Lock(LOCK_READ_WRITE); uint8* Buf = (uint8*)M.BulkData.Realloc((int64)Sheet.W * Sheet.H * 4);
	if (Buf) for (int32 y = 0; y < Sheet.H; ++y) FMemory::Memcpy(Buf + (SIZE_T)(Sheet.H - 1 - y) * Sheet.W * 4, Sheet.P.GetData() + (SIZE_T)y * Sheet.W * 4, (SIZE_T)Sheet.W * 4); // bottom row first, as MCWorldTexture stores it
	M.BulkData.Unlock(); T->UpdateResource();
	UE_LOG(LogMCUnreal, Log, TEXT("ITEMS: %d sheet rectangles redrawn from the pack pictures (x%d), %d animated"), Hit, K, GItemAnims.Num());
}

FBox MCItemModels::GuiBounds(int32 Id, const FMCItemTints* Tint) // TrackingItemStackRenderState.getModelBoundingBox of the icon
{
	FMCItemMeshes M; Emit(Id, EMCItemContext::Gui, FMCPose(), FVector2D::ZeroVector, M, FVector::ZeroVector, 255, Tint); FBox B(ForceInit); for (const auto& KV : M) if (!KV.Key.StartsWith(TEXT("glint/"))) for (const FVector& P : KV.Value.P) B += FVector(P.X, P.Z, P.Y) / 100.0;
	return B.IsValid ? B : FBox(FVector::ZeroVector, FVector::ZeroVector);
}

FBox MCItemModels::Bounds(int32 Id, EMCItemContext C)
{
	TMap<int32, FBox>& Cache = GItemBounds; const int32 Key = Id * 16 + (int32)C; if (const FBox* B = Cache.Find(Key)) return *B;
	FMCItemMeshes M; Emit(Id, C, FMCPose(), FVector2D::ZeroVector, M); FBox B(ForceInit); for (const auto& KV : M) for (const FVector& P : KV.Value.P) B += FVector(P.X, P.Z, P.Y) / 100.0;
	return Cache.Add(Key, B.IsValid ? B : FBox(FVector::ZeroVector, FVector::ZeroVector));
}

int32 MCItemModels::Upload(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Meshes, int32 Sections, int32 First, const FVector* GpuAt)
{
	int32 Sec = First;
	FMCItemMeshes Glint; GAnimalGlintPass(Mesh, Meshes, Glint); const bool bInside = GpuAt && MCLook_On(); TSet<uint32> Foil; if (bInside && GMCOptions.Get(TEXT("glintStrength")) > 0.0) for (const FMCItemMeshes* Set : { &Meshes, (const FMCItemMeshes*)&Glint }) for (const auto& KV : *Set) if (KV.Key.StartsWith(TEXT("glint/"))) { const FMCModelMesh& M = KV.Value; for (int32 t = 0; t + 2 < M.T.Num(); t += 3) Foil.Add(MCGpuModels::QuadKey(M, M.T[t], M.T[t + 2])); } /* the realistic look: the glint is part of the surface; as a second skin over it, placed by the processor over what the card places, it flickered */ // Q316: the worn animal armour glint sections follow the body sections
	for (const auto& KV : Meshes)
	{
		const FMCModelMesh& M = KV.Value; if (!M.P.Num() || (bInside && KV.Key.StartsWith(TEXT("glint/")))) continue; FString Tex = KV.Key; const bool bG = Tex.RemoveFromEnd(TEXT("|g")), bS = Tex.RemoveFromEnd(TEXT("|s")), bA = Tex.RemoveFromEnd(TEXT("|a")) || bS || bG, bT = Tex.RemoveFromEnd(TEXT("|t")) || bA; UMaterialInterface* Mat = Tex[0] == TEXT('@') ? MCBlockFx::PortalMaterial(Tex == TEXT("@gateway")) : MCWorldTextureMaterial(Tex, bT, bA, bS, bG); if (!Mat) continue; if (GpuAt && Tex[0] != TEXT('@') && (!bT || Tex == TEXT("misc/shadow"))) { MCGpuModels::Mesh(M, Mat, *GpuAt, 0, true, Foil.Num() ? &Foil : nullptr); continue; } // '@' keys = the portal shader, as in MCSpecialBlocks.cpp Draw
		Mesh->CreateMeshSection(Sec, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Sec++, MCLook_For(Mat, true));
	}
	if (!bInside) for (const auto& KV : Glint)
	{
		const FMCModelMesh& M = KV.Value; if (!M.P.Num()) continue; FString Tex = KV.Key; Tex.RemoveFromEnd(TEXT("|g")); UMaterialInterface* Mat = MCWorldTextureMaterial(Tex, true, true, false, true); if (!Mat) continue; // the same additive both-sides material as the "|g" keys above
		Mesh->CreateMeshSection(Sec, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Sec++, Mat);
	}
	for (int32 i = Sec; i < Sections; ++i) Mesh->ClearMeshSection(i);
	if (Sec || Sections) MCPlain_Built(Mesh);
	return Sec;
}
