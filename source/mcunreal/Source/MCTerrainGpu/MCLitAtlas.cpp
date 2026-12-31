// MCLitAtlas.cpp: what the realistic look knows about the block textures (MCLit.h): the material of each sprite by its name, and a relief made from its picture.
#include "MCLit.h"
#include "MCMat.h"
#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

FMCLitSprite MCLit_Sprite(const FString& N)
{
	FMCLitSprite P; const auto Has = [&N](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (N.Contains(X)) return true; return false; }; const auto Is = [&N](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (N == X) return true; return false; };
	const auto Of = [&P](float Rough, float Spec, float Relief, float Metal = 0.0f, float Glow = 0.0f, EMCLitKind K = EMCLitKind::Plain) { P.Rough = Rough; P.Specular = Spec; P.Relief = Relief; P.Metal = Metal; P.Glow = Glow; P.Kind = K; return P; };
	// the first line that fits counts
	if (Has({ TEXT("leaves"), TEXT("vine"), TEXT("azalea") }) && !N.EndsWith(TEXT("_lit"))) return Of(0.70f, 0.35f, 0.0f, 0, 0, EMCLitKind::Leaves);
	if (Has({ TEXT("sapling"), TEXT("roots"), TEXT("tulip"), TEXT("bush"), TEXT("wheat"), TEXT("sugar_cane"), TEXT("seagrass"), TEXT("fungus"), TEXT("sprouts"), TEXT("petals"), TEXT("tall_grass") }) || Is({ TEXT("short_grass"), TEXT("fern"), TEXT("poppy"), TEXT("dandelion"), TEXT("cornflower"), TEXT("allium"), TEXT("azure_bluet"), TEXT("oxeye_daisy"), TEXT("lily_of_the_valley"), TEXT("blue_orchid"), TEXT("wither_rose") })) return Of(0.80f, 0.3f, 0.0f, 0, 0, EMCLitKind::Plant);
	if (Has({ TEXT("lava") })) return Of(0.60f, 0.3f, 0.0f, 0, 1.0f, EMCLitKind::Lava); if (Is({ TEXT("magma") })) return Of(0.70f, 0.3f, 0.8f, 0, 0.5f);
	if (Has({ TEXT("glowstone"), TEXT("sea_lantern"), TEXT("lamp_on"), TEXT("shroomlight"), TEXT("froglight") })) return Of(0.40f, 0.4f, 0.4f, 0, 0.65f, EMCLitKind::Glow);
	if (Has({ TEXT("candle_lit"), TEXT("furnace_front_on"), TEXT("smoker_front_on"), TEXT("beacon") })) return Of(0.70f, 0.3f, N.Contains(TEXT("front_on")) ? 0.8f : 0.0f, 0, 1.0f); if (Has({ TEXT("bulb_lit") })) return Of(0.40f, 0.5f, 0.4f, 0, 0.65f, EMCLitKind::Glow); if (Has({ TEXT("cave_vines_lit"), TEXT("cave_vines_plant_lit") })) return Of(0.70f, 0.35f, 0.0f, 0, 0.8f, EMCLitKind::Leaves);
	if (Has({ TEXT("glow_lichen") })) return Of(0.70f, 0.35f, 0.0f, 0, 0.35f, EMCLitKind::Leaves); if (Has({ TEXT("sea_pickle"), TEXT("bush_emissive"), TEXT("eyeblossom_emissive"), TEXT("vault_front_on"), TEXT("heart_awake"), TEXT("catalyst_top_bloom") })) return Of(0.60f, 0.35f, 0.0f, 0, 0.35f); if (Has({ TEXT("respawn_anchor_top"), TEXT("respawn_anchor_side1"), TEXT("respawn_anchor_side2"), TEXT("respawn_anchor_side3"), TEXT("respawn_anchor_side4") }) && !N.Contains(TEXT("_off"))) return Of(0.25f, 0.55f, 0.3f, 0, 0.5f); /* everything that gives light in Java has to be here: ULTRA lets the rays bring the light and looks for its lamps by their pictures */
	if (Has({ TEXT("torch"), TEXT("end_rod"), TEXT("fire"), TEXT("lantern") }) && !Has({ TEXT("coral"), TEXT("firefly"), TEXT("_off") }) && !Is({ TEXT("campfire_log") })) return Of(0.80f, 0.2f, 0.0f, 0, 1.0f); if (Is({ TEXT("nether_portal") })) return Of(0.30f, 0.4f, 0.0f, 0, 0.35f, EMCLitKind::Glow);
	if (Is({ TEXT("crying_obsidian") })) return Of(0.20f, 0.55f, 0.3f, 0, 0.5f); if (Has({ TEXT("obsidian") })) return Of(0.18f, 0.55f, 0.3f); if (Has({ TEXT("amethyst_block"), TEXT("budding_amethyst") })) return Of(0.28f, 0.6f, 0.5f); if (Has({ TEXT("amethyst") })) return Of(0.24f, 0.6f, 0.3f, 0, 0.05f, EMCLitKind::Glow); /* only the crystals shine, and hardly, as in Java */
	if (Has({ TEXT("ice") })) return Of(0.12f, 0.45f, 0.15f, 0, 0, EMCLitKind::Ice); if (Has({ TEXT("slime"), TEXT("honey_block") })) return Of(0.20f, 0.4f, 0.1f, 0, 0, EMCLitKind::Ice); if (Has({ TEXT("glass") })) return Of(0.05f, 0.5f, 0.0f, 0, 0, EMCLitKind::Flat);
	if (Is({ TEXT("iron_block"), TEXT("gold_block"), TEXT("netherite_block"), TEXT("iron_door"), TEXT("iron_trapdoor"), TEXT("anvil"), TEXT("chain"), TEXT("hopper_outside"), TEXT("cauldron_side"), TEXT("iron_bars"), TEXT("rail") }) || (Has({ TEXT("copper") }) && !Has({ TEXT("ore"), TEXT("raw") }))) return Of(0.32f, 0.5f, 0.25f, 1.0f);
	if (Is({ TEXT("diamond_block"), TEXT("emerald_block"), TEXT("lapis_block"), TEXT("quartz_block_side"), TEXT("quartz_block_top") }) || Has({ TEXT("glazed_terracotta") })) return Of(0.18f, 0.55f, 0.3f); if (Has({ TEXT("_ore"), TEXT("raw_") })) return Of(0.62f, 0.45f, 0.9f, 0.25f);
	if (Has({ TEXT("wool"), TEXT("carpet"), TEXT("moss") })) return Of(0.98f, 0.08f, 0.5f); if (Is({ TEXT("snow"), TEXT("powder_snow") })) return Of(0.75f, 0.35f, 0.3f, 0.67f, 0, EMCLitKind::Soft); if (Is({ TEXT("sand"), TEXT("red_sand") })) return Of(0.95f, 0.15f, 0.5f, 0.27f, 0, EMCLitKind::Soft); /* Soft: keeps tracks; Metal says how deep */ if (Has({ TEXT("snow"), TEXT("powder") })) return Of(0.75f, 0.35f, 0.3f); if (Has({ TEXT("sand"), TEXT("dirt"), TEXT("podzol"), TEXT("farmland"), TEXT("mud"), TEXT("soul_soil"), TEXT("gravel"), TEXT("clay") }) && !Has({ TEXT("sandstone"), TEXT("bricks") })) return Of(0.95f, 0.15f, N.Contains(TEXT("gravel")) ? 1.0f : 0.5f);
	if (Has({ TEXT("grass_block"), TEXT("nylium"), TEXT("wart_block") })) return Of(0.92f, 0.2f, 0.6f); if (Has({ TEXT("planks"), TEXT("door"), TEXT("bookshelf"), TEXT("barrel"), TEXT("crafting") })) return Of(0.62f, 0.35f, 0.7f); if (Has({ TEXT("_log"), TEXT("_stem"), TEXT("bark"), TEXT("hyphae") })) return Of(0.85f, 0.2f, 1.0f);
	if (Has({ TEXT("polished"), TEXT("smooth_"), TEXT("purpur"), TEXT("deepslate_tiles") })) return Of(0.38f, 0.4f, 0.5f); if (Has({ TEXT("bricks"), TEXT("cobble"), TEXT("tiles") })) return Of(0.72f, 0.35f, 1.0f); if (Has({ TEXT("concrete"), TEXT("terracotta") })) return Of(0.60f, 0.35f, 0.2f);
	if (Has({ TEXT("water") })) return Of(0.05f, 0.25f, 0.0f, 0, 0, EMCLitKind::Flat); return Of(0.82f, 0.32f, 0.8f); // stone and everything else
}

static UTexture2D* MCLit_Texture(const TCHAR* Name, TArray<TArray<FColor>>& Levels, int32 W, int32 H, TextureFilter Filter)
{
	UTexture2D* T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, Name); T->SRGB = false; T->Filter = Filter; T->NeverStream = true;
#if WITH_EDITORONLY_DATA
	T->MipGenSettings = TMGS_LeaveExistingMips;
#endif
	T->AddToRoot();
	for (int32 L = 0; L < Levels.Num(); ++L)
	{
		const int32 w = W >> L, h = H >> L, Bytes = w * h * 4;
		if (!L) { FTexture2DMipMap& M = T->GetPlatformData()->Mips[0]; FMemory::Memcpy(M.BulkData.Lock(LOCK_READ_WRITE), Levels[0].GetData(), Bytes); M.BulkData.Unlock(); }
		else { FTexture2DMipMap* M = new FTexture2DMipMap(w, h, 1); T->GetPlatformData()->Mips.Add(M); M->BulkData.Lock(LOCK_READ_WRITE); FMemory::Memcpy(M->BulkData.Realloc(Bytes), Levels[L].GetData(), Bytes); M->BulkData.Unlock(); }
	}
	T->UpdateResource(); MCMat::Drop(T); return T;
}

UTexture2D* MCLit_MakeClasses(const TArray<FMCLitRect>& Sprites, const TArray<FColor>& Pixels, int32 AW, int32 AH)
{
	const int32 w = AW / 16, h = AH / 16; TArray<TArray<FColor>> L; L.AddDefaulted(); L[0].Init(FMCLitSprite().Pack(), w * h);
	for (const FMCLitRect& S : Sprites) { FMCLitSprite M = MCLit_Sprite(S.Name); M.bBig = S.W != 16; for (int32 y = S.Y; y < S.Y + S.H && !M.bBig; ++y) for (int32 x = S.X; x < S.X + S.W; ++x) if (Pixels[y * AW + x].A < 250) { M.bBig = true; break; } const FColor C = M.Pack(); for (int32 y = S.Y / 16; y < FMath::DivideAndRoundUp(S.Y + S.H, 16); ++y) for (int32 x = S.X / 16; x < FMath::DivideAndRoundUp(S.X + S.W, 16); ++x) if (x < w && y < h) L[0][(h - 1 - y) * w + x] = C; }
	return MCLit_Texture(TEXT("MCLitClasses"), L, w, h, TF_Nearest);
}

static UTexture2D* GMade = nullptr; UTexture2D* MCLit_Made() { if (!GMade) MCLit_MakeMade({}, 1, 1, 0, 1); return GMade; }
void MCLit_MakeMade(const TArray<FMCLitRect>& Sprites, int32 AW, int32 AH, int32 Pad, int32 NumLevels)
{
	bool bAny = false; for (const FMCLitRect& S : Sprites) bAny |= S.Spec.BGRA && S.Spec.W > 0 && S.Spec.H > 0; if (!bAny && GMade && GMade->GetSizeX() == 1) return; if (GMade) GMade->RemoveFromRoot(); TArray<TArray<FColor>> L; L.AddDefaulted();
	if (!bAny) { L[0].Init(FColor(0, 0, 0, 0), 1); GMade = MCLit_Texture(TEXT("MCLitMade"), L, 1, 1, TF_Nearest); return; }
	int32 K = 1; while ((int64)(AW / K) * (AH / K) > 8 * 1024 * 1024 && K < 8) K *= 2; const int32 W = AW / K, H = AH / K; L[0].Init(FColor(0, 0, 0, 0), W * H); // packs with large pictures: every second or fourth pixel, at most 32 MB
	ParallelFor(Sprites.Num(), [&](int32 s)
	{
		const FMCLitRect& S = Sprites[s]; if (!S.Spec.BGRA || S.Spec.W <= 0 || S.Spec.H <= 0) return;
		for (int32 Y = FMath::Max(0, (S.Y - Pad) / K); Y < FMath::Min(H, (S.Y + S.H + Pad) / K); ++Y) for (int32 X = FMath::Max(0, (S.X - Pad) / K); X < FMath::Min(W, (S.X + S.W + Pad) / K); ++X)
		{
			const int32 cx = FMath::Clamp(X * K - S.X, 0, S.W - 1) * S.Spec.W / S.W, cy = (int32)((int64)FMath::Clamp(Y * K - S.Y, 0, S.H - 1) * S.Spec.W / S.W) % S.Spec.H; const uint8* C = S.Spec.BGRA + ((int64)cy * S.Spec.W + cx) * 4; const bool bMetal = C[1] >= 230; // LabPBR: red smooth as the eye sees it, green 0..229 reflection, above: metals, alpha glow, 255: none
			L[0][(H - 1 - Y) * W + X] = FColor((uint8)FMath::Max(255 - C[2], 8), bMetal ? 128 : (uint8)FMath::Min(255, FMath::RoundToInt32(C[1] / 0.08f)), C[3] == 255 ? 0 : C[3], bMetal ? 255 : 128);
		}
	});
	for (int32 k = 1; k < NumLevels && (W >> k) > 0 && (H >> k) > 0; ++k) { const int32 w = W >> k, h = H >> k, w2 = W >> (k - 1); const TArray<FColor> A = L[k - 1]; TArray<FColor>& O = L.AddDefaulted_GetRef(); O.SetNumUninitialized(w * h); for (int32 y = 0; y < h; ++y) for (int32 x = 0; x < w; ++x) { int32 r = 2, g = 2, b = 2, a = 2; for (int32 i = 0; i < 4; ++i) { const FColor C = A[(y * 2 + i / 2) * w2 + x * 2 + i % 2]; r += C.R; g += C.G; b += C.B; a += C.A; } O[y * w + x] = FColor(r / 4, g / 4, b / 4, a / 4); } }
	GMade = MCLit_Texture(TEXT("MCLitMade"), L, W, H, TF_Trilinear);
}

UTexture2D* MCLit_MakeRelief(const TArray<FMCLitRect>& Sprites, const TArray<FColor>& Pixels, int32 AW, int32 AH, int32 Pad, int32 NumLevels)
{
	TArray<TArray<FColor>> L; L.AddDefaulted(); L[0].Init(FColor(128, 128, 255, 255), AW * AH); // flat: slope 0, height at the top
	ParallelFor(Sprites.Num(), [&](int32 s)
	{
		const FMCLitRect& S = Sprites[s]; const FMCLitSprite Of = MCLit_Sprite(S.Name); if (S.Normal.BGRA && S.Normal.W > 0 && S.Normal.H > 0) // the pack says it itself: r, g the normal (g: down the picture), b how open, a the height
		{
			for (int32 y = -Pad; y < S.H + Pad; ++y) for (int32 x = -Pad; x < S.W + Pad; ++x)
			{
				const int32 X = S.X + x, Y = S.Y + y; if (X < 0 || Y < 0 || X >= AW || Y >= AH) continue; const int32 cx = FMath::Clamp(x, 0, S.W - 1) * S.Normal.W / S.W, cy = (int32)((int64)FMath::Clamp(y, 0, S.H - 1) * S.Normal.W / S.W) % S.Normal.H; const uint8* C = S.Normal.BGRA + ((int64)cy * S.Normal.W + cx) * 4;
				const float Nx = C[2] / 127.5f - 1.0f, Ny = C[1] / 127.5f - 1.0f, Nz = FMath::Max(0.3f, FMath::Sqrt(FMath::Max(0.0f, 1.0f - Nx * Nx - Ny * Ny))); const auto B = [](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(V * 255.0f), 0, 255); };
				L[0][(AH - 1 - Y) * AW + X] = FColor(B(0.502f - Nx / Nz / 3.0f), B(0.502f + Ny / Nz / 3.0f), C[3] ? C[3] : 255, C[0]);
			}
			return;
		}
		if (S.Spec.BGRA || Of.Relief <= 0.0f || S.W < 4) return; /* a pack that says what the pixels are and nothing of a relief: flat */ const int32 F = S.W; // a strip of pictures: each one for itself
		TArray<float> Hg; Hg.SetNumUninitialized(F * F);
		for (int32 f = 0; f + 1 <= S.H / F; ++f)
		{
			float Lo = 1e9f, Hi = -1e9f, Mean = 0; const auto Px = [&](int32 x, int32 y) { return Pixels[(S.Y + f * F + y) * AW + S.X + x]; }; const auto Lum = [](FColor C) { return (0.35f * C.R + 0.5f * C.G + 0.15f * C.B) / 255.0f; };
			for (int32 i = 0; i < F * F; ++i) { Hg[i] = Lum(Px(i % F, i / F)); Lo = FMath::Min(Lo, Hg[i]); Hi = FMath::Max(Hi, Hg[i]); Mean += Hg[i] / (F * F); }
			const float Gain = 1.0f / FMath::Max(Hi - Lo, 0.42f); // a nearly plain picture stays nearly flat
			for (float& V : Hg) { V = FMath::Clamp((V - Mean) * Gain * 1.25f + 0.68f, 0.0f, 1.0f); V = FMath::SmoothStep(0.0f, 0.95f, V); } // most of the face lies at the top, only dark joints and cracks go in
			const auto At = [&](int32 x, int32 y) { return Hg[((y + F) % F) * F + (x + F) % F]; }; // blocks repeat: the neighbour of the last pixel is the first one
			for (int32 y = -Pad; y < F + Pad; ++y) for (int32 x = -Pad; x < F + Pad; ++x)
			{
				if ((y < 0 && f > 0) || (y >= F && f + 1 < S.H / F)) continue; const int32 X = S.X + x, Y = S.Y + f * F + y; if (X < 0 || Y < 0 || X >= AW || Y >= AH) continue; const int32 cx = FMath::Clamp(x, 0, F - 1), cy = FMath::Clamp(y, 0, F - 1); // the padding repeats the edge, like the atlas
				const float Dx = (At(cx + 1, cy) - At(cx - 1, cy)) * 0.5f, Dy = (At(cx, cy + 1) - At(cx, cy - 1)) * 0.5f, Hh = At(cx, cy); float Round = 0; for (int32 k = 0; k < 4; ++k) Round += At(cx + (k == 0) - (k == 1), cy + (k == 2) - (k == 3)) * 0.25f;
				const float Dark = FMath::Clamp(1.0f - (Round - Hh) * 1.3f * Of.Relief, 0.0f, 1.0f); const auto B = [](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(V * 255.0f), 0, 255); };
				L[0][(AH - 1 - Y) * AW + X] = FColor(B(0.5f + Dx * 0.5f * Of.Relief), B(0.5f - Dy * 0.5f * Of.Relief), B(1.0f - (1.0f - Hh) * Of.Relief), B(Dark)); // the rows are turned round, and so is the slope along them
			}
		}
	});
	for (int32 k = 1; k < NumLevels; ++k) { const int32 w = AW >> k, h = AH >> k; const TArray<FColor> A = L[k - 1]; TArray<FColor>& O = L.AddDefaulted_GetRef(); O.SetNumUninitialized(w * h); for (int32 y = 0; y < h; ++y) for (int32 x = 0; x < w; ++x) { int32 r = 2, g = 2, b = 2, a = 2; for (int32 i = 0; i < 4; ++i) { const FColor C = A[(y * 2 + i / 2) * w * 2 + x * 2 + i % 2]; r += C.R; g += C.G; b += C.B; a += C.A; } O[y * w + x] = FColor(r / 4, g / 4, b / 4, a / 4); } }
	return MCLit_Texture(TEXT("MCLitRelief"), L, AW, AH, TF_Trilinear);
}
