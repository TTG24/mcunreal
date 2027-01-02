// MCLook.cpp: see MCLook.h.
#include "Render/MCLook.h"
#include "Net/MCServerPacks.h"
#include "TextureResource.h"
#include "Render/MCLookLamps.h"
#include "Render/MCUltraFx.h"
#include "Render/MCUpscale.h"
#include "MCUnreal.h"
#include "MCLit.h"
#include "MCLitVoxel.h"
#include "MCUltra.h"
#include "Render/MCChunkActor.h"
#include "Render/MCWorldMaterial.h"
#include "World/MCClimate.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectIterator.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Entity/MCBabyDims.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundLoops.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCSkyRenderer.h"
#include "Render/MCTextureUtil.h"
#include "World/MCEnvironment.h"
#include "World/MCBlockRegistry.h"
#include "World/MCModels.h"
#include "World/MCParticles.h"
#include "Net/MCChunk.h"
#include "MCTerrainGpu.h"
#include "World/MCWorldManager.h"

static std::atomic<int32> GStep{ 0 }; static int32 GVersion = 1; static TWeakObjectPtr<AMCLitLook> GLook;
struct FTwins { TWeakObjectPtr<UTexture2D> Of; UMaterialInterface* Lit[2] = {}; }; static TMap<UMaterialInterface*, FTwins> GTwins; static TMap<UMaterialInterface*, UMaterialInterface*> GBack; // unlit -> lit, lit -> unlit; both are rooted
bool MCLook_On() { return GStep > 0; }
int32 MCLook_Version() { return GVersion; }
FVector MCLook_LightDirection() { return GLook.IsValid() ? GLook->LightDirection() : FVector(0, 0, -1); }

// What the look needs of the engine and Java's picture must not have. The value from before comes back when it is switched off.
static void Flags(bool bOn) { if (GEngine && GEngine->GameViewport) { FEngineShowFlags& F = GEngine->GameViewport->EngineShowFlags; if (F.Tonemapper != bOn) F.SetTonemapper(bOn); if (F.EyeAdaptation != bOn) F.SetEyeAdaptation(bOn); } if (bOn) { static IConsoleVariable* A = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod")); if (A && A->GetInt() != 4) { A->Set(4, ECVF_SetByCode); UE_LOG(LogMCUnreal, Log, TEXT("LOOK: something had switched the smoothing off, it is on again")); } } }
static void Engine(bool bOn)
{
	struct FNeed { const TCHAR* Name; float On; }; static const FNeed Need[] = { { TEXT("r.ShadowQuality"), 5 }, { TEXT("r.AmbientOcclusionLevels"), -1 }, { TEXT("r.CustomDepth.Order"), 1 }, /* also decides when the engine copies the depth for its water: before the base pass it threw away the depth that ULTRA writes for the sea and portals, and fog lay by the depth of the ground */ { TEXT("r.VolumetricFog"), 1 }, { TEXT("r.SkyAtmosphere"), 1 }, { TEXT("r.BloomQuality"), 5 }, { TEXT("r.SSR.Quality"), 3 }, { TEXT("r.DepthOfFieldQuality"), 2 }, { TEXT("r.MotionBlurQuality"), 3 },
		{ TEXT("r.DynamicGlobalIlluminationMethod"), 1 }, { TEXT("r.ReflectionMethod"), 1 }, { TEXT("r.AntiAliasingMethod"), 4 }, { TEXT("r.ScreenPercentage"), 100 }, { TEXT("r.Shadow.MaxCSMResolution"), 2048 }, { TEXT("r.Shadow.FilterMethod"), 0 } };
	static float Was[UE_ARRAY_COUNT(Need)]; static bool bHave = false; if (bOn == bHave) return; bHave = bOn;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Need); ++i) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Need[i].Name)) { if (bOn) Was[i] = V->GetFloat(); const float To = bOn ? Need[i].On : Was[i]; if (FMath::IsNearlyEqual(To, FMath::RoundToFloat(To))) V->Set((int32)To, ECVF_SetByCode); else V->Set(To, ECVF_SetByCode); }
	Flags(bOn); if (!bOn) if (IConsoleVariable* A = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"))) A->Set(0, ECVF_SetByCode); // Java has none
}
static void Set(const TCHAR* Name, float V) { if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) if (C->GetFloat() != V) C->Set(V, ECVF_SetByCode); }

static void SwapMeshes(bool bOn) // what is drawn already and is not made anew every frame
{
	for (TObjectIterator<UProceduralMeshComponent> It; It; ++It) if (IsValid(*It) && !It->IsTemplate()) for (int32 i = 0; i < It->GetNumMaterials(); ++i)
	{
		UMaterialInterface* M = It->OverrideMaterials.IsValidIndex(i) ? It->OverrideMaterials[i].Get() : nullptr; if (!M) continue;
		if (bOn) { if (UMaterialInterface* L = MCLook_For(M, true); L != M) It->SetMaterial(i, L); } else if (UMaterialInterface** U = GBack.Find(M)) It->SetMaterial(i, *U);
	}
}

void MCLook_Options()
{
	if (auto* Small = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.terrain.small"))) Small->Set(MCOptions_Potato() || GMCOptions.Get(TEXT("performanceMode")) > 0.5 ? 1 : 0, ECVF_SetByCode); // smaller blocks of graphics memory
	const int32 Step = GMCOptions.Get(TEXT("performanceMode")) > 0.5 ? 0 : FMath::Clamp((int32)GMCOptions.Get(TEXT("fabulousLook")), 0, 3), Before = GStep; if (!Step && !Before) return;
	const bool bSwitch = (Step > 0) != (Before > 0); if (bSwitch) Engine(Step > 0); GStep = Step;
	if (Step)
	{
		MCLit_Quality(Step); static const float Scale[] = { 100, 77, 67, 50 }; Set(TEXT("r.ScreenPercentage"), Scale[FMath::Clamp((int32)GMCOptions.Get(TEXT("fabulousScale")), 0, 3)]);
		if (GMCOptions.Get(TEXT("fabulousClouds")) > 0.0) Set(TEXT("mc.lit.clouds"), GMCOptions.Get(TEXT("fabulousClouds")) > 1.5 ? 3 : 1); else Set(TEXT("mc.lit.clouds"), 2); if (GMCOptions.Get(TEXT("renderClouds")) == 0.0) Set(TEXT("mc.lit.clouds"), 0);
		Set(TEXT("r.Shadow.FilterMethod"), GMCOptions.Get(TEXT("fabulousSoftShadows")) > 0.0 ? 1 : 0); Set(TEXT("mc.lit.parallax"), GMCOptions.Get(TEXT("fabulousParallax")) > 0.0 ? 0.035f : 0.0f); // the quality step touches none of these: every option decides alone
	}
	const int32 Ultra = Step ? FMath::Clamp((int32)GMCOptions.Get(TEXT("ultraLook")), 0, 3) : 0; static int32 WasUltra = 0; // every option decides alone; without ray tracing nothing of it counts (MCUltra_On)
	if (Ultra) { MCUltra_Quality(Ultra); if (const FMCOption* Ry = GMCOptions.Find(TEXT("ultraRays"))) { Set(TEXT("mc.ultra.rays"), Ry->Value); static const double Fps[] = { 0, 60, 90, 120, 144 }; Set(TEXT("mc.ultra.pace"), Fps[FMath::Clamp((int32)GMCOptions.Get(TEXT("ultraPace")), 0, 4)]); } Set(TEXT("mc.ultra.rtdistance"), GMCOptions.Get(TEXT("ultraRange"))); Set(TEXT("mc.ultra.colour"), GMCOptions.Get(TEXT("ultraColor"))); Set(TEXT("mc.ultra.lens"), GMCOptions.Get(TEXT("ultraLens"))); Set(TEXT("mc.ultra.snow"), GMCOptions.Get(TEXT("ultraWet"))); Set(TEXT("mc.ultra.fog"), GMCOptions.Get(TEXT("ultraFog"))); Set(TEXT("mc.ultra.swell"), GMCOptions.Get(TEXT("ultraWaves"))); Set(TEXT("mc.ultra.motes"), GMCOptions.Get(TEXT("ultraParticles"))); Set(TEXT("mc.ultra.weather"), GMCOptions.Get(TEXT("ultraRain"))); Set(TEXT("mc.ultra.glare"), GMCOptions.Get(TEXT("ultraGlare"))); Set(TEXT("mc.ultra.fine"), GMCOptions.Get(TEXT("ultraFine"))); Set(TEXT("mc.ultra.focus"), GMCOptions.Get(TEXT("ultraFocus"))); Set(TEXT("mc.ultra.motionblur"), GMCOptions.Get(TEXT("ultraBlur"))); Set(TEXT("mc.ultra.bouncewish"), GMCOptions.Get(TEXT("ultraBounces"))); Set(TEXT("mc.ultra.aurora"), GMCOptions.Get(TEXT("ultraAurora"))); Set(TEXT("mc.ultra.path"), GMCOptions.Get(TEXT("ultraPath"))); Set(TEXT("mc.ultra.wind"), GMCOptions.Get(TEXT("ultraWind"))); Set(TEXT("mc.ultra.wet"), GMCOptions.Get(TEXT("ultraWet"))); Set(TEXT("mc.ultra.sunsize"), GMCOptions.Get(TEXT("fabulousSoftShadows")) > 0.0 ? 1.3f : 0.35f); Set(TEXT("mc.ultra.relief"), GMCOptions.Get(TEXT("fabulousParallax")) > 0.0 ? 0.06f : 0.0f); }
	if (Step) { Set(TEXT("r.DynamicGlobalIlluminationMethod"), Ultra ? 0 : 1); Set(TEXT("r.ReflectionMethod"), Ultra ? 0 : 1); } // the rays of ULTRA replace Lumen; as long as it is on for the project, 400 MB of its tables stay on the card
	Set(TEXT("mc.ultra"), Ultra ? 1 : 0); if (Ultra != WasUltra) { if (!Ultra != !WasUltra) ++GVersion; WasUltra = Ultra; UE_LOG(LogMCUnreal, Log, TEXT("ULTRA: step %d, %s"), Ultra, MCUltra_On() ? TEXT("on") : Ultra ? TEXT("not available here") : TEXT("off")); }
	if (!Step) Set(TEXT("r.Lumen.DiffuseIndirect.Allow"), 0); if (!bSwitch) return; ++GVersion; if (!Step && GLook.IsValid()) { GLook->Destroy(); GLook.Reset(); MCLook_Voxels(nullptr, FVector::ZeroVector, FString(), false); } SwapMeshes(Step > 0);
	UE_LOG(LogMCUnreal, Log, TEXT("LOOK: %s, step %d"), Step ? TEXT("on") : TEXT("off"), Step);
	for (TObjectIterator<UMCWorldManager> It; It; ++It) if (IsValid(*It) && It->GetWorld() && It->GetWorld()->IsGameWorld()) It->LookChanged(); // water lies elsewhere, and the light gets its colour
}

UMaterialInterface* MCLook_Terrain(int32 Kind)
{
	static const EMCLitMaterial Of[3] = { EMCLitMaterial::Solid, EMCLitMaterial::Water, EMCLitMaterial::Glass }; return MCLook_On() && GLook.IsValid() ? GLook->Material(Of[Kind]) : nullptr;
}

UMaterialInterface* MCLook_For(UMaterialInterface* M, bool bMesh)
{
	if (!M || !MCLook_On()) return M; FTwins* T = GTwins.Find(M);
	if (!T)
	{
		T = &GTwins.Add(M); const auto* D = Cast<UMaterialInstanceDynamic>(M); const UMaterial* Base = D ? D->GetMaterial() : nullptr; UTexture* Tex = nullptr; float Terrain = 0.0f;
		if (Base && Base->GetName().StartsWith(TEXT("MC_WorldCutout")) && D->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("Atlas")), Tex) && !(D->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Terrain")), Terrain) && Terrain > 0.5f)) T->Of = Cast<UTexture2D>(Tex); // only the plain cut-out ones; fading, glowing, see-through ones stay unlit
	}
	UTexture2D* Tex = T->Of.Get(); if (!Tex) return M; UMaterialInterface*& L = T->Lit[bMesh ? 1 : 0];
	if (!L) { float Cut = 0.5f; M->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Cutout")), Cut); const FString Nm = M->GetName(); L = AMCLitLook::Skin(Tex, bMesh, Cut, (Nm.Contains(TEXT("MC_Mob_mob_")) || Nm.Contains(TEXT("skin")) || Nm.Contains(TEXT("cape")) || Nm.Contains(TEXT("player"))) && !Nm.Contains(TEXT("boat")) && !Nm.Contains(TEXT("minecart")) && !Nm.Contains(TEXT("chest")) && !Nm.Contains(TEXT("sign")) && !Nm.Contains(TEXT("bed")) && !Nm.Contains(TEXT("banner")) && !Nm.Contains(TEXT("shulker_box")) && !Nm.Contains(TEXT("bell")) && !Nm.Contains(TEXT("conduit")) && !Nm.Contains(TEXT("enchant")) && !Nm.Contains(TEXT("decorated_pot"))); if (!L) return M; L->AddToRoot(); GBack.Add(L, M); }
	return L;
}

static void Textures(AMCLitLook& L, bool bStart) // the block atlas of now, and what is made of it
{
	static int32 Ver = -1; static UTexture2D *Classes = nullptr, *Relief = nullptr; const FMCAtlasLayout& Lay = MCAtlas();
	const auto Rects = [&Lay] { TArray<FMCLitRect> R; R.Reserve(Lay.Num()); for (int32 i = 0; i < Lay.Num(); ++i) { FString N = Lay.Names[i]; int32 At; if (N.FindLastChar(TEXT('/'), At)) N.RightChopInline(At + 1); R.Add({ N, (int32)Lay.Rects[i].X, (int32)Lay.Rects[i].Y, (int32)Lay.Rects[i].W, (int32)Lay.Rects[i].H }); } return R; };
	const auto Ultra = [&] // the table of ULTRA, only once it is switched on
	{
		static int32 For = -1; static UTexture2D* Table = nullptr; static TWeakObjectPtr<AMCLitLook> Of; if (!MCUltra_On() || Ver < 0 || (For == Ver && Of.Get() == &L)) return; Of = &L;
		if (For != Ver) { const TArray<uint8>& Raw = MCAtlasPixels(); if (Raw.Num() < Lay.W * Lay.H * 4) return; For = Ver; if (Table) Table->RemoveFromRoot(); Table = MCUltra_Tables(Rects(), TArray<FColor>((const FColor*)Raw.GetData(), Lay.W * Lay.H), Lay.W, Lay.H); } L.SetUltra(Table); ++GVersion;
	};
	if (Ver != MCAtlasVersion())
	{
		Ver = MCAtlasVersion(); const FMCAtlasLayout& A = MCAtlas(); const TArray<uint8>& Raw = MCAtlasPixels(); for (UTexture2D* T : { Classes, Relief }) if (T) T->RemoveFromRoot(); if (Raw.Num() < A.W * A.H * 4) { Ver = -1; return; } const double T0 = FPlatformTime::Seconds();
		TArray<FMCLitRect> R; R.Reserve(A.Num()); for (int32 i = 0; i < A.Num(); ++i) { FString N = A.Names[i]; int32 At; if (N.FindLastChar(TEXT('/'), At)) N.RightChopInline(At + 1); R.Add({ N, (int32)A.Rects[i].X, (int32)A.Rects[i].Y, (int32)A.Rects[i].W, (int32)A.Rects[i].H }); }
		for (int32 i = 0; i < A.Num(); ++i) { FString P = MCAtlas_TexturePath(A.Names[i]); P.LeftChopInline(4); const auto Pic = [&P](const TCHAR* End) { const FMCPackTexture* T = GMCServerPackTextures.Num() ? GMCServerPackTextures.Find(P + End) : nullptr; return T && T->BGRA.Num() >= T->W * T->H * 4 ? FMCLitPic{ T->W, T->H, T->BGRA.GetData() } : FMCLitPic(); }; R[i].Normal = Pic(TEXT("_n.png")); R[i].Spec = Pic(TEXT("_s.png")); } MCLit_MakeMade(R, A.W, A.H, (int32)GMCAtlas::GAtlasBleed, 5); // packs in the LabPBR format
		const TArray<FColor> Px((const FColor*)Raw.GetData(), A.W * A.H); Classes = MCLit_MakeClasses(R, Px, A.W, A.H); Relief = MCLit_MakeRelief(R, Px, A.W, A.H, (int32)GMCAtlas::GAtlasBleed, 5); bStart |= false; UE_LOG(LogMCUnreal, Log, TEXT("LOOK: materials and relief of %d textures, %.0f ms"), R.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
		if (!bStart) { L.Atlas(MCLoadBlockAtlas(), Classes, Relief); ++GVersion; Ultra(); return; }
	}
	if (bStart) L.Start(MCLoadBlockAtlas(), Classes, Relief); Ultra();
}

// The air of a biome. Java has two colours for it, fog and sky, and in the Overworld they hardly differ; their difference from the plains is taken as it is, and to it comes a mood of our own. Nether and End:
// Haze is the colour of the air itself; a biome that is not in the list (a data pack) gets it from Java's fog.
struct FAirOf { const TCHAR* Name; FLinearColor Haze, Ambient; float Dense; };
static const FAirOf GAirs[] = { // the first name that is part of the biome's counts
	{ TEXT("nether_wastes"), { 0.42f, 0.075f, 0.018f }, { 1.45f, 0.76f, 0.55f }, 1.0f }, { TEXT("crimson_forest"), { 0.40f, 0.022f, 0.022f }, { 1.55f, 0.55f, 0.58f }, 1.15f }, { TEXT("warped_forest"), { 0.022f, 0.115f, 0.210f }, { 0.50f, 0.95f, 1.45f }, 1.15f },
	{ TEXT("soul_sand_valley"), { 0.028f, 0.165f, 0.160f }, { 0.55f, 1.08f, 1.12f }, 1.6f }, { TEXT("basalt_deltas"), { 0.170f, 0.155f, 0.172f }, { 0.98f, 0.94f, 1.04f }, 1.9f },
	{ TEXT("end_highlands"), { 1.10f, 0.85f, 1.15f }, { 1.08f, 0.94f, 1.08f }, 1.1f }, { TEXT("end_midlands"), { 1.0f, 0.95f, 1.05f }, { 1, 1, 1 }, 1.0f }, { TEXT("end_barrens"), { 0.75f, 0.90f, 1.0f }, { 0.94f, 1.0f, 1.0f }, 1.1f }, { TEXT("small_end_islands"), { 0.62f, 0.92f, 1.25f }, { 0.88f, 1.0f, 1.12f }, 0.8f },
	{ TEXT("mangrove_swamp"), { 0.84f, 1.02f, 0.72f }, { 0.92f, 1.06f, 0.86f }, 1.9f }, { TEXT("swamp"), { 0.76f, 0.94f, 0.60f }, { 0.90f, 1.04f, 0.80f }, 2.3f }, { TEXT("pale_garden"), { 1.0f, 1.0f, 1.0f }, { 1.05f, 1.05f, 1.05f }, 2.4f }, { TEXT("dark_forest"), { 0.88f, 0.95f, 0.84f }, { 0.92f, 1.0f, 0.90f }, 1.4f },
	{ TEXT("badlands"), { 1.20f, 0.98f, 0.76f }, { 1.10f, 0.98f, 0.88f }, 1.1f }, { TEXT("desert"), { 1.18f, 1.04f, 0.80f }, { 1.08f, 1.0f, 0.90f }, 1.2f }, { TEXT("savanna"), { 1.10f, 1.02f, 0.86f }, { 1.04f, 1.0f, 0.94f }, 1.0f }, { TEXT("cherry"), { 1.12f, 0.92f, 1.04f }, { 1.05f, 0.97f, 1.02f }, 1.0f },
	{ TEXT("jungle"), { 0.90f, 1.06f, 0.84f }, { 0.96f, 1.05f, 0.92f }, 1.6f }, { TEXT("mushroom"), { 1.02f, 0.94f, 1.12f }, { 1.02f, 0.97f, 1.06f }, 1.3f }, { TEXT("ice"), { 0.84f, 0.97f, 1.16f }, { 0.92f, 1.0f, 1.12f }, 1.4f }, { TEXT("frozen"), { 0.86f, 0.98f, 1.14f }, { 0.93f, 1.0f, 1.10f }, 1.4f }, { TEXT("snowy"), { 0.88f, 0.98f, 1.12f }, { 0.94f, 1.0f, 1.09f }, 1.3f }, { TEXT("grove"), { 0.90f, 0.99f, 1.10f }, { 0.95f, 1.0f, 1.07f }, 1.2f },
	{ TEXT("deep_dark"), { 1, 1, 1 }, { 0.45f, 0.98f, 1.15f }, 1.0f }, { TEXT("lush_caves"), { 1, 1, 1 }, { 0.92f, 1.14f, 0.82f }, 1.0f }, { TEXT("dripstone"), { 1, 1, 1 }, { 1.12f, 0.98f, 0.86f }, 1.0f }, { TEXT("sulfur"), { 1, 1, 1 }, { 1.05f, 1.15f, 0.70f }, 1.0f }, { TEXT("birch"), { 1.0f, 1.03f, 0.95f }, { 1, 1, 1 }, 1.0f }, { TEXT("taiga"), { 0.92f, 1.0f, 1.04f }, { 0.97f, 1.0f, 1.03f }, 1.3f }, { TEXT("ocean"), { 0.93f, 1.0f, 1.06f }, { 1, 1, 1 }, 1.3f } };
static void Biomes(const FMCEnvironment& E, FMCLitState& S)
{
	FMCEnvironment::FBiomeMix Mix; E.ViewMix(Mix); const auto Lin = [](const FVector4f& V) { return FLinearColor(FMath::Pow(FMath::Max(V.X, 0.0f), 2.2f), FMath::Pow(FMath::Max(V.Y, 0.0f), 2.2f), FMath::Pow(FMath::Max(V.Z, 0.0f), 2.2f)); };
	FLinearColor Haze(0, 0, 0), Ambient(0, 0, 0); float Dense = 0, Sum = 0; S.Cold = 0.0f; { float All = 0; for (const auto& B : Mix) { All += B.Value; for (const TCHAR* N : { TEXT("snowy"), TEXT("frozen"), TEXT("ice_spikes"), TEXT("grove"), TEXT("jagged"), TEXT("cold_ocean"), TEXT("taiga") }) if (B.Key.Contains(N)) { S.Cold += B.Value; break; } } if (All > 0) S.Cold /= All; }
	for (const auto& B : Mix)
	{
		if (B.Value <= 0.0f) continue; const FAirOf* A = nullptr; for (const FAirOf& T : GAirs) if (B.Key.Contains(T.Name)) { A = &T; break; } FLinearColor H = A ? A->Haze : FLinearColor::White, L = A ? A->Ambient : FLinearColor::White;
		if (!A && S.Dimension == 1) { FMCEnvironment::FBiomeMix One; One.Emplace(B.Key, 1.0f); H = Lin(E.ValueAt(TEXT("fog_color"), &One)); const float M = FMath::Max(H.GetMax(), 1e-4f); H = H * (0.3f / M); L = FLinearColor(0.55f, 0.55f, 0.55f) + H * 2.5f; }
		Haze += H * B.Value; Ambient += L * B.Value; Dense += (A ? A->Dense : 1.0f) * B.Value; Sum += B.Value;
	}
	if (Sum <= 0.0f) { S.Haze = S.Dimension == 1 ? FLinearColor(0.42f, 0.075f, 0.018f) : FLinearColor::White; S.Ambient = S.SkyTint = FLinearColor::White; S.Dense = 1.0f; return; }
	S.Haze = Haze * (1.0f / Sum); S.Ambient = Ambient * (1.0f / Sum); S.Dense = Dense / Sum; S.SkyTint = FLinearColor::White; if (S.Dimension != 0) return;
	FMCEnvironment::FBiomeMix Plains; Plains.Emplace(TEXT("minecraft:plains"), 1.0f); const auto Against = [&](const TCHAR* What) // how Java's colour here differs from the one of the plains at the same hour
	{
		const FLinearColor A = Lin(E.ValueAt(What, &Mix)), B = Lin(E.ValueAt(What, &Plains)); if (B.GetMin() < 1e-6f) return FLinearColor::White; return FLinearColor(FMath::Clamp(A.R / B.R, 0.2f, 2.5f), FMath::Clamp(A.G / B.G, 0.2f, 2.5f), FMath::Clamp(A.B / B.B, 0.2f, 2.5f));
	};
	S.SkyTint = Against(TEXT("sky_color")); S.Haze *= Against(TEXT("fog_color"));
}

// ---- ULTRA: what the rays have to know of the game (MCUltra.h) ----
static FColor Mean(UTexture2D* T) // what a texture looks like from afar
{
	static TMap<TWeakObjectPtr<UTexture2D>, FColor> Known; if (const FColor* C = Known.Find(T)) return *C; FColor Out(140, 125, 110); FTexturePlatformData* D = T ? T->GetPlatformData() : nullptr;
	if (D && D->Mips.Num() && D->PixelFormat == PF_B8G8R8A8) { FTexture2DMipMap& M = D->Mips[0]; const int32 N = M.SizeX * M.SizeY; if (M.BulkData.GetBulkDataSize() >= N * 4) { if (const FColor* P = (const FColor*)M.BulkData.LockReadOnly()) { int64 R = 0, G = 0, B = 0, A = 0; for (int32 i = 0; i < N; ++i) if (P[i].A > 100) { R += P[i].R; G += P[i].G; B += P[i].B; ++A; } if (A) Out = FColor((uint8)(R / A), (uint8)(G / A), (uint8)(B / A)); } M.BulkData.Unlock(); } }
	return Known.Add(T, Out);
}

const FMCSkinMask* MCLook_Mask(UMaterialInterface* M)
{
	if (!M || !MCLook_On()) return nullptr; if (MCLook_For(M, false) == M) return nullptr; const FTwins* T = GTwins.Find(M); UTexture2D* Tex = T ? T->Of.Get() : nullptr; if (!Tex) return nullptr;
	static TMap<TWeakObjectPtr<UTexture2D>, TUniquePtr<FMCSkinMask>> Known; if (const TUniquePtr<FMCSkinMask>* K = Known.Find(Tex)) return K->Get(); TUniquePtr<FMCSkinMask>& Out = Known.Add(Tex); FTexturePlatformData* D = Tex->GetPlatformData(); if (!D || !D->Mips.Num() || D->PixelFormat != PF_B8G8R8A8) return nullptr;
	FTexture2DMipMap& Mip = D->Mips[0]; const int32 N = Mip.SizeX * Mip.SizeY; if (Mip.BulkData.GetBulkDataSize() < N * 4) return nullptr; if (const FColor* C = (const FColor*)Mip.BulkData.LockReadOnly()) { Out = MakeUnique<FMCSkinMask>(); Out->W = Mip.SizeX; Out->H = Mip.SizeY; Out->Bits.Init(false, N); int32 Holes = 0; for (int32 i = 0; i < N; ++i) { const bool b = C[i].A > 25; Out->Bits[i] = b; Holes += b ? 0 : 1; } if (!Holes) Out.Reset(); } Mip.BulkData.Unlock(); if (Out) Out->Mean = Mean(Tex); return Out.Get();
}

// The sheet of the skins. Whoever has not been asked for longest gives its place away; larger pictures are made smaller, every second or fourth pixel
struct FSheetSeat { int32 Cell = 0; uint64 Asked = 0; FVector4f Rect; }; static TMap<TWeakObjectPtr<UTexture2D>, FSheetSeat> GSeats; static TArray<TWeakObjectPtr<UTexture2D>> GSheetNear; void MCLook_SheetForget() { GSeats.Reset(); }
static FVector4f SheetOf(UTexture2D* Tex)
{
	if (!Tex) return FVector4f(0, 0, 0, 0); if (FSheetSeat* S = GSeats.Find(Tex)) { S->Asked = GFrameCounter; return S->Rect; } constexpr int32 Across = GMCSheetW / GMCSheetCell, Cells = Across * (GMCSheetH / GMCSheetCell); FSheetSeat New; New.Asked = GFrameCounter; New.Rect = FVector4f(0, 0, 0, 0); New.Cell = -1;
	FTexturePlatformData* D = Tex->GetPlatformData(); FTexture2DMipMap* Mip = D && D->Mips.Num() && D->PixelFormat == PF_B8G8R8A8 ? &D->Mips[0] : nullptr; const int32 W = Mip ? Mip->SizeX : 0, H = Mip ? Mip->SizeY : 0; if (!W || !H || W > 1024 || H > 1024 || Mip->BulkData.GetBulkDataSize() < (int64)W * H * 4) return GSeats.Add(Tex, New).Rect;
	TBitArray<> Used(false, Cells); int32 Num = 0; TWeakObjectPtr<UTexture2D> Old; uint64 Since = MAX_uint64; for (const auto& K : GSeats) if (K.Value.Cell >= 0) { Used[K.Value.Cell] = true; ++Num; if (K.Value.Asked < Since) { Since = K.Value.Asked; Old = K.Key; } } if (Num < Cells) New.Cell = Used.Find(false); else { if (Since + 2 >= GFrameCounter) return FVector4f(0, 0, 0, 0); New.Cell = GSeats[Old].Cell; GSeats.Remove(Old); }
	int32 By = 1; while (W / By > GMCSheetCell || H / By > GMCSheetCell) By *= 2; const int32 Sw = FMath::Max(1, W / By), Sh = FMath::Max(1, H / By), X = New.Cell % Across * GMCSheetCell, Y = New.Cell / Across * GMCSheetCell; FColor* Px = (FColor*)FMemory::Malloc((SIZE_T)Sw * Sh * 4);
	if (const FColor* From = (const FColor*)Mip->BulkData.LockReadOnly()) for (int32 y = 0; y < Sh; ++y) for (int32 x = 0; x < Sw; ++x) Px[y * Sw + x] = From[y * By * W + x * By]; Mip->BulkData.Unlock();
	MCUltra_Sheet()->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(X, Y, 0, 0, Sw, Sh), Sw * 4, 4, (uint8*)Px, [](uint8* B, const FUpdateTextureRegion2D* R) { FMemory::Free(B); delete R; }); New.Rect = FVector4f((float)X, (float)Y, (float)Sw, (float)Sh); return GSeats.Add(Tex, New).Rect;
}
FVector4f MCLook_Sheet(UMaterialInterface* M)
{
	if (!M || !MCUltra_On()) return FVector4f(0, 0, 0, 0); UMaterialInterface* const* Back = GBack.Find(M); const FTwins* T = GTwins.Find(Back ? *Back : M); return SheetOf(T ? T->Of.Get() : nullptr);
}

static void NearMeshes(UMCWorldManager& WM, const FVector& Eye, bool bAnew) // chests, beds, signs, banners: they have meshes of their own. Looked at ten times a second, handed over when something has changed
{
	static double Next = 0.0; static uint32 Was = 0; const double Now = FPlatformTime::Seconds(); if (bAnew) Was = 0; else if (Now < Next) return; Next = Now + 0.1;
	for (const auto& N : GSheetNear) if (UTexture2D* X = N.Get()) SheetOf(X); /* they keep their places */ const int32 CX = FMath::FloorToInt32(Eye.X / 1600.0), CZ = FMath::FloorToInt32(Eye.Y / 1600.0); TArray<UProceduralMeshComponent*> All; uint32 Sum = 1; const auto& Actors = WM.GetChunkActors();
	for (int32 z = -3; z <= 3; ++z) for (int32 x = -3; x <= 3; ++x) if (const TObjectPtr<AMCChunkActor>* A = Actors.Find(((int64)(CX + x) << 32) | (uint32)(CZ + z)); A && IsValid(A->Get())) for (UProceduralMeshComponent* C : { (*A)->SpecialMesh.Get(), (*A)->SpecialMoving.Get() })
	{
		if (!C || !C->GetNumSections()) continue; bool bAny = false;
		for (int32 s = 0; s < C->GetNumSections(); ++s) if (const FProcMeshSection* S = C->GetProcMeshSection(s); S && S->ProcVertexBuffer.Num() && S->ProcIndexBuffer.Num() >= 3) // 40 of the places say whether it is another shape
		{
			bAny = true; const int32 N = S->ProcVertexBuffer.Num(), Step = FMath::Max(1, N / 40); Sum = HashCombineFast(Sum, HashCombineFast(N, ::GetTypeHash(CX + x) * 31 + ::GetTypeHash(CZ + z))); for (int32 i = 0; i < N; i += Step) { const FVector3f P(S->ProcVertexBuffer[i].Position); Sum = FCrc::MemCrc32(&P, 12, Sum); }
		}
		if (bAny) All.Add(C);
	}
	MCUltra_SeesGlass(WM.HasFarGlass());
	if (Sum == Was) return; Was = Sum; const FIntVector Base(FMath::FloorToInt32(Eye.X / 100.0), FMath::FloorToInt32(Eye.Y / 100.0), FMath::FloorToInt32(Eye.Z / 100.0)); GSheetNear.Reset(); TArray<FMCUltraCorner> Solid;
	for (const UProceduralMeshComponent* C : All) for (int32 s = 0; s < C->GetNumSections(); ++s)
	{
		const FProcMeshSection* S = const_cast<UProceduralMeshComponent*>(C)->GetProcMeshSection(s); if (!S || !S->bSectionVisible) continue; FColor Look = FColor::White; FVector4f Sheet(0, 0, 0, 0);
		{ UMaterialInterface* const* U = GBack.Find(C->GetMaterial(s)); const FTwins* T = U ? GTwins.Find(*U) : nullptr; if (!T) continue; Sheet = SheetOf(T->Of.Get()); if (Sheet.Z > 0) GSheetNear.AddUnique(T->Of); else Look = Mean(T->Of.Get()); } // only what is drawn with light: no beams, portals, cracks
		TArray<FMCUltraCorner>& Out = Solid; if (Out.Num() > 4 * 60000) break; const FTransform& At = C->GetComponentTransform(); const FVector Off(Base.X, Base.Y, Base.Z); const auto Put = [&](uint32 i)
		{
			const FProcMeshVertex& V = S->ProcVertexBuffer[i]; FMCUltraCorner& New = Out.AddDefaulted_GetRef(); New.P = FVector3f(At.TransformPosition(V.Position) / 100.0 - Off); New.UV = Sheet.Z > 0 ? FVector2f(Sheet.X + (float)FMath::Clamp(V.UV0.X + V.UV2.X, 0.0, 1.0) * Sheet.Z, Sheet.Y + (float)FMath::Clamp(V.UV0.Y + V.UV2.Y, 0.0, 1.0) * Sheet.W) : FVector2f(-1, -1);
			New.Tint = FColor((uint8)(Look.R * V.Color.R / 255), (uint8)(Look.G * V.Color.G / 255), (uint8)(Look.B * V.Color.B / 255)); New.Block = (uint8)FMath::Clamp(V.UV1.X, 0.0, 240.0); New.Sky = (uint8)FMath::Clamp(V.UV1.Y, 0.0, 240.0);
		};
		const TArray<uint32>& T = S->ProcIndexBuffer; for (int32 i = 0; i + 2 < T.Num(); i += 3)
		{
			if (!S->ProcVertexBuffer.IsValidIndex(FMath::Max3(T[i], T[i + 1], T[i + 2]))) continue; Put(T[i]); Put(T[i + 1]); Put(T[i + 2]); if (i + 5 < T.Num() && T[i + 3] == T[i] && T[i + 4] == T[i + 2] && S->ProcVertexBuffer.IsValidIndex(T[i + 5])) { Put(T[i + 5]); i += 3; } else Put(T[i + 2]); // two triangles that make a quad, or one with a corner twice
		}
	}
	const int32 Num = Solid.Num() / 4; UE_LOG(LogMCUnreal, Verbose, TEXT("ULTRA: near meshes %d quads"), Num); MCUltra_Near(Base, MoveTemp(Solid), Num);
}

// Lamps the rays cannot find by a picture of the block atlas: things with a mesh of their own, portals, invisible light. Chunks within 5 round the camera, each looked through again only when it has changed
static void Shines(UMCWorldManager& WM, const FVector& Eye, bool bAnew)
{
	struct FOne { int8 X, Z; int16 Y; uint32 State; }; struct FPart { int32 Version = -1; TArray<FOne> Lamps; }; static TMap<int64, FPart> Have; static double Next = 0.0; static bool bChanged = false; static FIntVector Sent(MAX_int32); const double Now = FPlatformTime::Seconds(); if (bAnew) { Have.Reset(); bChanged = true; } else if (Now < Next) return; Next = Now + 0.15;
	struct FSort { const TCHAR* Name; FVector3f Half; float Up; uint8 Alive; }; static const FSort Sorts[] = { { TEXT("ender_chest"), { 0.45f, 0.45f, 0.45f }, 0.44f, 4 }, { TEXT("conduit"), { 0.22f, 0.22f, 0.22f }, 0.5f, 4 }, { TEXT("enchanting_table"), { 0.505f, 0.505f, 0.40f }, 0.38f, 4 }, { TEXT("nether_portal"), { 0.45f, 0.45f, 0.45f }, 0.5f, 4 }, { TEXT("end_portal"), { 0.5f, 0.5f, 0.1f }, 0.7f, 4 }, { TEXT("end_gateway"), { 0.5f, 0.5f, 0.5f }, 0.5f, 4 }, { TEXT("trial_spawner"), { 0.5f, 0.5f, 0.5f }, 0.5f, 2 }, { TEXT("amethyst_cluster"), { 0.2f, 0.2f, 0.2f }, 0.4f, 4 }, { TEXT("light"), { 0.1f, 0.1f, 0.1f }, 0.5f, 0 } };
	const auto SortOf = [](uint32 State) -> int32 { static TMap<uint32, int8> Known; if (const int8* K = Known.Find(State)) return *K; int8 Out = -1; if (FMCModelStore::Get().State(State).LightEmission >= 3) if (const FMCBlockState* B = GMCBlockRegistry.GetState(State)) { FString N = B->Name; N.RemoveFromStart(TEXT("minecraft:")); for (int32 i = 0; i < UE_ARRAY_COUNT(Sorts); ++i) if (N == Sorts[i].Name) { Out = (int8)i; break; } } return Known.Add(State, Out); };
	const int32 CX = FMath::FloorToInt32(Eye.X / 1600.0), CZ = FMath::FloorToInt32(Eye.Y / 1600.0); int32 Left = 6; const TMap<int64, int32>& Ver = WM.GetChunkVersions();
	for (int32 r = 0; r <= 5 && Left > 0; ++r) for (int32 z = -r; z <= r && Left > 0; ++z) for (int32 x = -r; x <= r && Left > 0; ++x)
	{
		if (FMath::Max(FMath::Abs(x), FMath::Abs(z)) != r) continue; const int64 Key = ((int64)(CX + x) << 32) | (uint32)(CZ + z); const FMCChunk* C = WM.LookChunk(CX + x, CZ + z); if (!C) continue; const int32 V = Ver.FindRef(Key); FPart& P = Have.FindOrAdd(Key); if (P.Version == V) continue; P.Version = V; --Left; const int32 Was = P.Lamps.Num(); P.Lamps.Reset();
		for (int32 s = 0; s < C->Sections.Num(); ++s) { const FMCSection& S = C->Sections[s]; if (!S.NonEmptyCount) continue; bool bAny = S.bGlobal; if (S.bSingle) bAny = SortOf(S.SingleStateId) >= 0; else for (const uint32 I : S.Palette) if (SortOf(I) >= 0) { bAny = true; break; } if (!bAny) continue; for (int32 y = 0; y < 16; ++y) for (int32 b = 0; b < 16; ++b) for (int32 a = 0; a < 16 && P.Lamps.Num() < 64; ++a) { const uint32 I = S.GetStateId(a, y, b); if (SortOf(I) >= 0) P.Lamps.Add({ (int8)a, (int8)b, (int16)((C->MinSectionY + s) * 16 + y), I }); } }
		if (Was || P.Lamps.Num()) bChanged = true;
	}
	for (auto It = Have.CreateIterator(); It; ++It) if (FMath::Abs((int32)(It.Key() >> 32) - CX) > 6 || FMath::Abs((int32)(It.Key() & 0xFFFFFFFF) - CZ) > 6) { bChanged |= It.Value().Lamps.Num() > 0; It.RemoveCurrent(); }
	const FIntVector Base(CX * 16, CZ * 16, 0); if (!bChanged && Sent == Base) return; bChanged = false; Sent = Base; TArray<FMCUltraShine> Out; const FMCModelStore& Store = FMCModelStore::Get();
	for (const auto& K : Have) for (const FOne& L : K.Value.Lamps) { if (Out.Num() >= 192) break; const FSort& S = Sorts[SortOf(L.State)]; FMCUltraShine& O = Out.AddDefaulted_GetRef(); O.At = FVector3f((float)((int32)(K.Key >> 32) * 16 + L.X - Base.X) + 0.5f, (float)((int32)(K.Key & 0xFFFFFFFF) * 16 + L.Z - Base.Y) + 0.5f, (float)L.Y + S.Up); O.Half = S.Half; O.Level = Store.State(L.State).LightEmission / 15.0f; O.Hue = MCTerrainGpu_LightHue(MCLook_HueOf(L.State)); O.Alive = S.Alive; }
	MCUltra_Shines(Base, MoveTemp(Out));
}

static void RainMap(const FVector& Eye, bool bAnew) // where rain falls as rain, 512 x 512 blocks round the camera in cells of 4: a piece every frame
{
	static TArray<FColor> Map; static int32 At = 0; static bool bChanged = false; if (bAnew || Map.Num() != 128 * 128) { Map.Init(FColor(0, 0, 0, 0), 128 * 128); At = 0; bChanged = true; } const int32 CX = FMath::FloorToInt32(Eye.X / 400.0), CZ = FMath::FloorToInt32(Eye.Y / 400.0);
	for (int32 n = 0; n < 256; ++n) // from the middle outwards would need a list: rows from the middle do as well
	{
		const int32 Row = At >> 7, x = CX - 64 + (At & 127), z = CZ + (Row & 1 ? -(Row + 1) / 2 : Row / 2); FColor& V = Map[(z & 127) * 128 + (x & 127)]; const FColor To = MCClimate::Land(x * 4 + 2, z * 4 + 2); if (V != To) { V = To; bChanged = true; }
		if (++At == 128 * 128) { At = 0; if (bChanged) { bChanged = false; MCUltra_RainMap(TArray<FColor>(Map)); } break; }
	}
}

// Since when every block lies open to the sky (MCUltra.ush MCOpenSky): a new block is bare, and snow and wetness come to it slowly; what gets a roof loses them slowly. Some rows a frame
static void OpenMap(const FVector& Eye, bool bAnew, const UMCWorldManager& WM, bool bFalls)
{
	constexpr int32 N = 128; struct FCell { int32 X = MAX_int32, Z = 0, High = 0, HighWas = 0; float Now = 1, Was = 0; }; static TArray<FCell> Cells; static TArray<FColor> Map; static int32 Row = 0; static double Seen[N] = {}; if (Cells.Num() != N * N || bAnew) { Cells.Reset(); Cells.SetNum(N * N); Map.Reset(); Map.SetNumZeroed(N * N); for (double& S : Seen) S = 0; }
	const double T = FPlatformTime::Seconds(); const int32 CX = FMath::FloorToInt32(Eye.X / 100.0), CZ = FMath::FloorToInt32(Eye.Y / 100.0); const bool bBare = MCUltra_Lying() < 0.012f && !bFalls; bool bChanged = false; const int32 First = Row;
	for (int32 r = 0; r < 8; ++r, ++Row)
	{
		const int32 z0 = Row & (N - 1), Z = CZ - 64 + ((z0 - (CZ - 64)) & (N - 1)); const float Dt = Seen[z0] > 0 ? (float)FMath::Min(T - Seen[z0], 1.0) : 0.0f; Seen[z0] = T;
		for (int32 i = 0; i < N; ++i)
		{
			const int32 X = CX - 64 + ((i - (CX - 64)) & (N - 1)); FCell& C = Cells[z0 * N + i]; const int32 High = WM.GetMotionHeight(X, Z); if (High < -64) { C.X = MAX_int32; continue; }
			if (C.X != X || C.Z != Z || bBare) { C.X = X; C.Z = Z; C.High = High; C.HighWas = High; C.Now = 1.0f; C.Was = 0.0f; }
			else if (C.High != High) { if (High == C.HighWas) { Swap(C.High, C.HighWas); Swap(C.Now, C.Was); } else { C.HighWas = C.High; C.Was = C.Now; C.High = High; C.Now = 0.0f; } }
			if (bFalls) C.Now = FMath::Min(1.0f, C.Now + Dt / 45.0f); C.Was = FMath::Max(0.0f, C.Was - Dt / 25.0f);
			const FColor V((uint8)FMath::RoundToInt32(C.Now * 255.0f), (uint8)(C.High & 255), (uint8)FMath::RoundToInt32(C.Was * 255.0f), (uint8)((C.HighWas) & 255)); FColor& M = Map[z0 * N + i]; if (M != V) { M = V; bChanged = true; }
		}
	}
	Row &= N - 1; if (bChanged) MCUltra_OpenRows(Map.GetData(), First, 8);
}

// Leaves that have fallen: where a crown stands over open ground. Two rows a frame
static void Litter(const FVector& Eye, bool bAnew, const UMCWorldManager& WM)
{
	constexpr int32 N = 128; static TArray<FColor> Map; static int32 Row = 0; const FMCOption* Op = GMCOptions.Find(TEXT("ultraPiles")); const bool bOn = !Op || Op->Value > 0.0; if (Map.Num() != N * N || bAnew) { Map.Reset(); Map.SetNumZeroed(N * N); } const int32 CX = FMath::FloorToInt32(Eye.X / 100.0), CZ = FMath::FloorToInt32(Eye.Y / 100.0); const int32 First = Row; bool bChanged = false;
	const auto SortOf = [](uint32 State) -> uint8 { static TMap<uint32, uint8> Known; if (const uint8* K = Known.Find(State)) return *K; uint8 Out = 0; if (const FMCBlockState* B = GMCBlockRegistry.GetState(State)) if (B->Name.Contains(TEXT("leaves"))) { const FString& M = B->Name; Out = M.Contains(TEXT("cherry")) ? 2 : M.Contains(TEXT("pale")) ? 3 : M.Contains(TEXT("spruce")) ? 4 : M.Contains(TEXT("red_")) ? 5 : M.Contains(TEXT("orange_")) ? 6 : M.Contains(TEXT("yellow_")) ? 7 : M.Contains(TEXT("jungle")) || M.Contains(TEXT("mangrove")) || M.Contains(TEXT("azalea")) ? 8 : M.Contains(TEXT("birch")) ? 7 : 1; } return Known.Add(State, Out); };
	for (int32 r = 0; r < 2; ++r, ++Row)
	{
		const int32 z0 = Row & (N - 1), Z = CZ - 64 + ((z0 - (CZ - 64)) & (N - 1));
		for (int32 i = 0; i < N; ++i)
		{
			const int32 X = CX - 64 + ((i - (CX - 64)) & (N - 1)); FColor V(0, 0, 0, 0);
			if (bOn) if (const int32 High = WM.GetMotionHeight(X, Z); High > -60) if (const uint8 S = SortOf(WM.GetStateId(X, High - 1, Z)))
			{
				int32 y = High - 2, Leaves = 1; for (; y > High - 34; --y) { const uint32 St = WM.GetStateId(X, y, Z); if (St == 0) continue; if (SortOf(St)) { ++Leaves; continue; } const FMCRenderState& R = FMCModelStore::Get().State(St); if (R.Fluid) { y = -999; break; } if (R.Flags & FMCRenderState::SolidRender) break; }
				if (y > High - 34 && y > -60) V = FColor((uint8)FMath::Min(255, 120 + Leaves * 35), (uint8)((y + 1) & 255), S, 255);
			}
			FColor& M = Map[z0 * N + i]; if (M != V) { M = V; bChanged = true; }
		}
	}
	Row &= N - 1; if (bChanged) MCUltra_LitterRows(Map.GetData(), First, 2);
}

// Tracks in snow and sand: whoever walks leaves the prints of the feet, left and right in turn. The material shows them only on snow and sand and only at the height they were made at. They fill up again: slowly by themselves, fast while it snows
static void Tracks(const FVector& Eye, bool bAnew)
{
	constexpr int32 N = 1024; static TArray<uint16> Map; static int32 Row = 0, Left = 0; static double Fill = 0.0, Was = 0.0; struct FWalk { FVector At = FVector::ZeroVector; bool bLeft = false; double Seen = 0; }; static TMap<int32, FWalk> Walks; const double Now = FPlatformTime::Seconds(), Dt = FMath::Min(Now - Was, 0.1); Was = Now;
	if (GMCOptions.Get(TEXT("ultraTracks")) <= 0.0) bAnew = Map.Num() > 0; if (bAnew) { if (Map.Num()) { Map.Reset(); Map.SetNumZeroed(N * N); MCUltra_TrackRows(Map.GetData(), 0, N); } Walks.Reset(); Left = 0; } if (GMCOptions.Get(TEXT("ultraTracks")) <= 0.0) { Map.Reset(); return; }
	if (Map.Num() != N * N) Map.SetNumZeroed(N * N); int32 Lo = N, Hi = -1; const FVector Me(Eye.X / 100.0, Eye.Z / 100.0, Eye.Y / 100.0);
	const auto Print = [&](const FVector& At, const FVector2D& Way, double Side, double Wide, double Long) // an oval, pixel by pixel
	{
		const FVector2D C(At.X - Way.Y * Side, At.Z + Way.X * Side); const int32 R = FMath::CeilToInt32(FMath::Max(Wide, Long) * 16.0) + 1, X0 = FMath::FloorToInt32(C.X * 16.0), Z0 = FMath::FloorToInt32(C.Y * 16.0); const uint16 High = (uint16)((FMath::FloorToInt32(At.Y + 0.05) & 255) << 8);
		for (int32 z = Z0 - R; z <= Z0 + R; ++z) for (int32 x = X0 - R; x <= X0 + R; ++x)
		{
			const FVector2D D((x + 0.5) / 16.0 - C.X, (z + 0.5) / 16.0 - C.Y); const double A = (D.X * Way.X + D.Y * Way.Y) / Long, B = (D.X * -Way.Y + D.Y * Way.X) / Wide, E = A * A + B * B; if (E > 1.0) continue;
			uint16& M = Map[(z & (N - 1)) * N + (x & (N - 1))]; const uint16 Deep = (uint16)(255.0 * (1.0 - FMath::SmoothStep(0.45, 1.05, E))); M = High | ((M & 0xff00) == High ? FMath::Max<uint16>(M & 0xff, Deep) : Deep); Lo = FMath::Min(Lo, z & (N - 1)); Hi = FMath::Max(Hi, z & (N - 1)); Left = N * 2;
		}
	};
	const auto Walk = [&](int32 Id, const FVector& At, double Width, bool bGround) // a print every step
	{
		FWalk& K = Walks.FindOrAdd(Id); const bool bFirst = K.Seen == 0; K.Seen = Now; if (bFirst) { K.At = At; return; } const FVector2D Way(At.X - K.At.X, At.Z - K.At.Z); const double L = Way.Size(), Step = FMath::Clamp(Width * 0.95, 0.3, 1.1); if (L > 4.0) { K.At = At; return; } if (L < Step) return; K.At = At; if (!bGround) return; K.bLeft = !K.bLeft; Print(At, Way / L, (K.bLeft ? 1 : -1) * Width * 0.20, FMath::Clamp(Width * 0.21, 0.08, 0.35), FMath::Clamp(Width * 0.31, 0.10, 0.5));
	};
	if (!GMCPlayer.bFlying) Walk(-1, GMCPlayer.Pos, 0.6, GMCPlayer.bOnGround);
	if (const UMCConnection* C = MCSound_Connection()) for (const auto& KV : C->EntityStore.Entities) { const FMCEntityRecord& E = KV.Value; if (!E.IsLiving()) continue; const FVector At = E.GetRenderPos(); if (FMath::Abs(At.X - Me.X) < 28 && FMath::Abs(At.Z - Me.Z) < 28 && FMath::Abs(At.Y - Me.Y) < 24) Walk(KV.Key, At, MCEntity_Box(E).X, E.bOnGround); }
	if (Walks.Num() > 64) for (auto It = Walks.CreateIterator(); It; ++It) if (Now - It->Value.Seen > 5.0) It.RemoveCurrent();
	if (Left > 0) // some rows a frame lose a little; Left: rows until everything is surely looked through once more
	{
		const FMCEnvironment& E = FMCEnvironment::Get(); Fill += Dt * (E.RainLevel(E.PartialTick) > 0.2f ? 14.0 : 2.2); static int32 Take = 0; if (Row == 0) { Take = (int32)Fill; Fill -= Take; } bool bAny = false;
		if (Take > 0) { for (int32 i = Row * N; i < (Row + 16) * N; ++i) if (const uint16 D = Map[i] & 0xff) { Map[i] = D > Take ? Map[i] - (uint16)Take : 0; bAny = true; } if (bAny) { Left = N * 2; MCUltra_TrackRows(Map.GetData(), Row, 16); } else Left -= 16; }
		Row = (Row + 16) & (N - 1);
	}
	if (Hi >= Lo) MCUltra_TrackRows(Map.GetData(), Lo, Hi - Lo + 1);
}

// Whoever walks on open ground in the rain throws up water with every step, and more of it when landing from a jump. Drops of the game's own kind (minecraft:splash)
static void RainSteps(const FVector& Eye, const UMCWorldManager& WM, bool bRains)
{
	struct FStep { FVector At = FVector::ZeroVector; double Seen = 0, High = -1e9; bool bLeft = false, bGround = true; }; static TMap<int32, FStep> All; if (!bRains || GMCOptions.Get(TEXT("ultraSteps")) <= 0.0) { if (All.Num()) All.Reset(); return; }
	const double Now = FPlatformTime::Seconds(); const FVector Me(Eye.X / 100.0, Eye.Z / 100.0, Eye.Y / 100.0); const int32 Less = (int32)GMCOptions.Get(TEXT("particles")); if (Less >= 2) return;
	const auto Splash = [&](const FVector& At, int32 N, double Out, double Ring) { for (int32 i = 0; i < (Less ? N / 2 : N); ++i) { const double A = FMath::FRand() * UE_DOUBLE_TWO_PI, R = Ring * (0.6 + 0.4 * FMath::FRand()), S = Out * (0.5 + 0.7 * FMath::FRand()); MCParticles::Add(TEXT("splash"), At + FVector(FMath::Cos(A) * R, 0.06, FMath::Sin(A) * R), FVector(FMath::Cos(A) * S, 0.0, FMath::Sin(A) * S)); } };
	const auto Go = [&](int32 Id, const FVector& At, double Width, bool bGround)
	{
		FStep& K = All.FindOrAdd(Id); if (K.Seen == 0) { K.At = At; K.bGround = bGround; } K.Seen = Now; K.High = bGround ? K.High : FMath::Max(K.High, At.Y); const bool bLands = bGround && !K.bGround; K.bGround = bGround; const FVector2D Way(At.X - K.At.X, At.Z - K.At.Z); const double L = Way.Size(); if (L > 4.0) { K.At = At; return; }
		const double Fell = bLands ? K.High - At.Y : 0.0; if (bGround) K.High = -1e9; const bool bStep = bGround && L >= FMath::Clamp(Width * 1.15, 0.35, 1.4); if (!bStep && Fell < 0.3) return;
		const int32 X = FMath::FloorToInt32(At.X), Y = FMath::FloorToInt32(At.Y + 0.05), Z = FMath::FloorToInt32(At.Z); if (bStep) { K.At = At; K.bLeft = !K.bLeft; } if (WM.GetMotionHeight(X, Z) > Y + 1) return; // a roof, a tree
		if (const FMCBlockState* B = GMCBlockRegistry.GetState(WM.GetStateId(X, Y, Z)); B && (B->Name.EndsWith(TEXT("water")) || B->Name.EndsWith(TEXT("lava")) || B->Name.EndsWith(TEXT("snow")))) return; // in water the game splashes itself
		if (Fell >= 0.3) Splash(At, FMath::Clamp((int32)(10 + Fell * 8.0), 10, 40), 0.10 + 0.02 * FMath::Min(Fell, 5.0), Width * 0.55);
		else { const FVector2D D = Way / FMath::Max(L, 1e-6); const double S = (K.bLeft ? 1 : -1) * Width * 0.2; Splash(At + FVector(-D.Y * S, 0, D.X * S), 9, 0.060 + 0.03 * FMath::Min(Width, 2.0), 0.08 + Width * 0.12); }
	};
	if (!GMCPlayer.bFlying && !GMCPlayer.bSpectator) Go(-1, GMCPlayer.Pos, 0.6, GMCPlayer.bOnGround);
	if (const UMCConnection* C = MCSound_Connection()) for (const auto& KV : C->EntityStore.Entities) { const FMCEntityRecord& E = KV.Value; if (!E.IsLiving()) continue; const FVector At = E.GetRenderPos(); if (FVector::DistSquared(At, Me) < 24.0 * 24.0) Go(KV.Key, At, MCEntity_Box(E).X, E.bOnGround); }
	if (All.Num() > 64) for (auto It = All.CreateIterator(); It; ++It) if (Now - It->Value.Seen > 5.0) It.RemoveCurrent();
}

extern int32 GMCCameraFog; static FMCLitState GState;
static void Rays(UWorld* W, const FVector& Eye)
{
	static bool bWas = false; static TWeakObjectPtr<UWorld> Of; const bool bOn = MCUltra_On(), bAnew = bOn && (!bWas || Of != W); bWas = bOn; Of = W; UMCWorldManager* WM = bOn ? W->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM) return; NearMeshes(*WM, Eye, bAnew); Shines(*WM, Eye, bAnew); RainMap(Eye, bAnew); OpenMap(Eye, bAnew, *WM, FMCEnvironment::Get().RainLevel(FMCEnvironment::Get().PartialTick) > 0.2f); Tracks(Eye, bAnew); Litter(Eye, bAnew, *WM); RainSteps(Eye, *WM, GState.bRainHere && GState.Rain > 0.2f);
	static double Next = 0.0; if (const double Now = FPlatformTime::Seconds(); Now >= Next) { Next = Now + 5.0; const FMCUltraStats S = MCUltra_Stats(); UE_LOG(LogMCUnreal, Log, TEXT("ULTRA: %d columns for the rays, %d waiting, %lld quads, %d lamps, %.0f MB before they are made smaller, %d left out, render thread %.2f ms, worst %.2f (taking %.2f, building %.2f)"), S.Columns, S.Waiting, S.Quads, S.Lights, (S.BlasBytes + S.TlasBytes + S.OtherBytes) / 1048576.0, S.Dropped, S.FrameMs, S.WorstMs, S.WorstTake, S.WorstBuild); float Rate = 0; if (const int32 Shown = MCUpscale_Shown(Rate)) UE_LOG(LogMCUnreal, Log, TEXT("FRAMES: %d pictures on the screen for each real one, %.0f a second"), Shown, Rate); }
}

void MCLook_Tick(UWorld* W, const FVector& Eye, bool bSnow, float DeltaTicks)
{
	if (!MCLook_On() || !W) return; Flags(true); /* UMCWorldManager switches them off when a world starts: until 2026-12-27 the look had no exposure then, and Brightness did nothing */ const bool bNew = !GLook.IsValid() || GLook->GetWorld() != W; if (bNew) { GLook = W->SpawnActor<AMCLitLook>(); if (!GLook.IsValid()) return; ++GVersion; } Textures(*GLook, bNew);
	FMCEnvironment& E = FMCEnvironment::Get(); FMCLitState& S = GState; S.Eye = Eye; const FVector M(Eye.X / 100.0, Eye.Z / 100.0, Eye.Y / 100.0); const auto* WM = W->GetSubsystem<UMCWorldManager>();
	S.Dimension = E.Skybox() == TEXT("end") ? 2 : E.Skybox() == TEXT("none") || !E.HasSkyLight() ? 1 : 0; S.SunAngle = FMath::Frac(E.Float(TEXT("sun_angle")) / 360.0f + 0.25f); S.MoonPhase = E.MoonPhase(); S.Rain = E.RainLevel(E.PartialTick); S.Thunder = E.ThunderLevel(E.PartialTick);
	S.Flash = E.SkyFlashTime > 0 && GMCOptions.Get(TEXT("hideLightningFlashes")) == 0.0 ? 1.0f : 0.0f; S.DrawDistance = E.RenderDistance * 16.0f; S.Brightness = E.Brightness; S.NightVision = E.NightVisionScale();
	const FIntVector P(FMath::FloorToInt32(M.X), FMath::FloorToInt32(M.Y), FMath::FloorToInt32(M.Z)); S.EyeSky = S.Dimension == 1 ? 1.0f : AMCSkyActor::EyeSkyLight / 15.0f; S.EyeBlock = WM ? WM->GetBlockLight(P.X, P.Y, P.Z) / 15.0f : 0.0f;
	S.Medium = GMCCameraFog >= 0 ? (GMCCameraFog == 0 ? 2 : GMCCameraFog == 2 ? 3 : GMCCameraFog == 1 ? 1 : 0) : GMCPlayer.bEyeInLava ? 2 : bSnow ? 3 : GMCPlayer.bEyeInWater ? 1 : 0; /* in third person the camera can be under water while the player is not: the water was drawn as if from above then, and the player stood there twice */ S.bBlind = E.EffectBlocksSky(); S.Dark = E.DarknessPulse(); Biomes(E, S);
	S.CloudHeight = E.Float(TEXT("cloud_height")); S.CloudThick = GMCOptions.Get(TEXT("renderClouds")) > 1.5 ? 6.0f : 0.6f; S.CloudFar = (float)GMCOptions.Get(TEXT("cloudRange")) * 16.0f; S.Filter = MCTexFilterValue(); S.bVignette = GMCOptions.Get(TEXT("vignette")) > 0.0; { const FColor L = MCClimate::Land(P.X, P.Z); S.bRainHere = L.R > 0; S.bSnowFalls = L.G > 0; S.bDry = false; { FMCEnvironment::FBiomeMix Mx; E.ViewMix(Mx); float D = 0, A = 0; for (const auto& B : Mx) { A += B.Value; if (B.Key.Contains(TEXT("desert")) || B.Key.Contains(TEXT("badlands"))) D += B.Value; } S.bDry = D > A * 0.5f && A > 0; } S.bSpectator = GMCPlayer.bSpectator; const auto Opt = [](const TCHAR* N, bool bNot) { const FMCOption* O = GMCOptions.Find(N); return O ? O->Value > 0.0 : bNot; }; S.bOres = Opt(TEXT("ultraOres"), false); S.bHang = Opt(TEXT("ultraHang"), true); S.bSand = Opt(TEXT("ultraSand"), true); S.bPiles = Opt(TEXT("ultraPiles"), true); S.bMoonNights = Opt(TEXT("ultraMoon"), true); S.bSkinDetail = Opt(TEXT("ultraSkins"), false); S.bSkinWeather = Opt(TEXT("ultraWeather"), true); }
	MCLook_Voxels(W->GetSubsystem<UMCWorldManager>(), Eye, E.LevelId(), true); { static TWeakObjectPtr<UWorld> Of; MCUltraFx_Tick(W, Eye, S, Of != W); Of = W; S.Focus = MCUltraFx_Focus(); } GLook->Frame(S); Rays(W, Eye);
}

void MCLook_Env(FLinearColor* Lightmap, FLinearColor* R)
{
	if (!MCLook_On() || !GLook.IsValid()) return; // R[0] fog colour, R[1] distances as MCEnvTexture_Update has just worked them out
	GState.FogColor = R[0]; GState.FogEnd = R[1].G; GState.EdgeStart = R[1].B; GState.EdgeEnd = GMCOptions.Get(TEXT("improvedFog")) > 0.0 ? R[1].A : 0.0f; /* Improved Fog off: the end of the world is not dissolved into the sky, only the haze lies over it */
	for (int32 S = 0; S < 16; ++S) for (int32 B = 0; B < 16; ++B) { const FLinearColor L = GLook->UnlitLight(B / 15.0f, S / 15.0f); Lightmap[S * 16 + B] = FLinearColor(FMath::Pow(L.R, 1 / 2.2f), FMath::Pow(L.G, 1 / 2.2f), FMath::Pow(L.B, 1 / 2.2f), 1.0f); } // the materials take the whole product to the power of 2.2
	R[1] = FLinearColor(1e8f, 2e8f, 1e8f, 2e8f);
}

// For tests: pictures one frame apart, 1/60 s of the game each, however long they take; flicker and ghosts cannot be judged from single pictures. Without the HUD.
static struct { FString Name; int32 Left = 0, At = 0; bool bTurn = false; float Yaw = 0, Pitch = 0, Step = 0; bool bWasFixed = false; double WasDelta = 0; } GFilm;
static FAutoConsoleCommand GFilmCommand(TEXT("mc.look.film"), TEXT("mc.look.film NAME FRAMES [YAW PITCH DEGREES-A-FRAME]: Saved/Screenshots/WindowsEditor/NAME_000.png ..."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	if (A.Num() < 2 || GFilm.Left) return; GFilm.Name = A[0]; GFilm.Left = FMath::Clamp(FCString::Atoi(*A[1]), 1, 600); GFilm.At = 0; GFilm.bTurn = A.Num() > 4; if (GFilm.bTurn) { GFilm.Yaw = FCString::Atof(*A[2]); GFilm.Pitch = FCString::Atof(*A[3]); GFilm.Step = FCString::Atof(*A[4]); }
	GFilm.bWasFixed = FApp::UseFixedTimeStep(); GFilm.WasDelta = FApp::GetFixedDeltaTime(); FApp::SetFixedDeltaTime(1.0 / 60.0); FApp::SetUseFixedTimeStep(true);
	static bool bHooked = false; if (!bHooked) { bHooked = true; FCoreDelegates::OnBeginFrame.AddLambda([]
	{
		if (!GFilm.Left) return; if (GFilm.bTurn) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.look"))) V->Set(*FString::Printf(TEXT("%f %f"), GFilm.Yaw + GFilm.Step * GFilm.At, GFilm.Pitch), ECVF_SetByConsole);
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("%s_%03d"), *GFilm.Name, GFilm.At++), false, false); if (--GFilm.Left == 0) { FApp::SetUseFixedTimeStep(GFilm.bWasFixed); FApp::SetFixedDeltaTime(GFilm.WasDelta); UE_LOG(LogMCUnreal, Log, TEXT("FILM %s: %d pictures"), *GFilm.Name, GFilm.At); }
	}); }
}));
