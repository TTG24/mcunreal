// MCPrepareShaders.cpp: see MCPrepareShaders.h. The engine has a way to prepare pipelines (PSO precaching), but it is compiled out of every build with the editor in it, and the game runs in one. So the real thing is done: behind the
// title screen, which covers the whole picture, a few faces of every material stand before the camera, on every way the game draws them (terrain, water and glass, models, ordinary meshes, passes over the whole picture),
// first with the look the player has chosen, then with the others. All passes of the engine and of the rays run as in play, so exactly their pipelines are made. The options themselves are never touched.
#include "Render/MCPrepareShaders.h"
#include "MCMat.h"
#include "MCUnreal.h"
#include "MCLit.h"
#include "MCTerrainGpu.h"
#include "MCUltra.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PostProcessComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Entity/MCGpuModels.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialShared.h"
#include "Player/MCOptions.h"
#include "Render/MCPlainView.h"
#include "Render/MCPiles.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCWorldMaterial.h"
#include "Gui/MCPanorama.h"
#include "Render/MCLook.h"
#include "Render/MCOutline.h"
#include "Render/MCPostEffects.h"
#include "Render/MCSkyRenderer.h"
#include "Render/MCTextureUtil.h"
#include "Render/MCUpscale.h"
#include "World/MCBlockFx.h"
#include "World/MCWorldManager.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif
#include "UObject/UObjectIterator.h"

namespace
{
	constexpr int64 PrepKey = 0; // the chunk at the corner of the world: on the title screen the camera stands there and looks along x
	int32 GPrepAt = 0, GPrepOrder[3] = { 0, 1, 2 }, GPrepFrames = 0, GPrepMost = 0; bool GPrepShown = false, GPrepForced = false, GPrepReady = false, GPrepAsked = false; double GPrepSince = 0.0, GPrepBegan = 0.0, GPrepLast = 0.0; float GPrepWorst = 0.0f; // GPrepAt: how many looks are done
	TArray<UMaterialInterface*> GPrepMats; TWeakObjectPtr<AActor> GPrepActor; TSet<TWeakObjectPtr<UMaterial>> GPrepKnown;

	int32 PrepLeft()
	{
#if WITH_EDITOR
		if (GShaderCompilingManager) return GShaderCompilingManager->GetNumRemainingJobs();
#endif
		return 0;
	}

	void PrepLook(int32 Which) // 0 Java's presets, 1 the realistic look, 2 the rays, -1 what the options say
	{
		FMCOption *A = GMCOptions.Find(TEXT("fabulousLook")), *B = GMCOptions.Find(TEXT("ultraLook")); if (!A || !B) return; const double Wa = A->Value, Wb = B->Value;
		if (Which >= 0) { A->Value = Which ? FMath::Max(Wa, 2.0) : 0.0; B->Value = Which == 2 ? FMath::Max(Wb, 2.0) : 0.0; } MCLook_Options(); MCUpscale_Options(); A->Value = Wa; B->Value = Wb; GPrepForced = Which >= 0; // read at once, and back again before anything could save them
	}

	void PrepColumn(UMCWorldManager& WM, bool bOn) // ground, water and glass, in the memory of the graphics card like a chunk of the world
	{
		if (!bOn) { WM.SetColumns(PrepKey, nullptr, nullptr); return; } const FMCAtlasLayout& A = MCAtlas(); if (A.Num() < 1) return; TArray<FMCGpuSourceVertex> G, W; int32 Stone = FMath::Max(0, A.Names.IndexOfByKey(FString(TEXT("block/stone"))));
		const auto Face = [&A, Stone](TArray<FMCGpuSourceVertex>& To, FVector3f P0, FVector3f P1, FVector3f P2, FVector3f P3) { const auto& R = A.Rects[Stone]; const FVector2f Lo((float)R.X / A.W, (float)R.Y / A.H), Sz((float)FMath::Min<int32>(R.W, 16) / A.W, (float)FMath::Min<int32>(R.H, 16) / A.H); const FVector2f Uv[4] = { Lo, Lo + FVector2f(0, Sz.Y), Lo + Sz, Lo + FVector2f(Sz.X, 0) }; const FVector3f P[4] = { P0, P1, P2, P3 }; for (int32 k = 0; k < 4; ++k) { FMCGpuSourceVertex V{}; V.Pos = P[k] * 16.0f; V.UV = Uv[k]; V.Color = FColor::White; V.BlockLight = 160; V.SkyLight = 240; To.Add(V); } };
		const auto Floor = [&Face](TArray<FMCGpuSourceVertex>& To, float Y) { Face(To, { 3, Y, 0 }, { 3, Y, 9 }, { 15, Y, 9 }, { 15, Y, 0 }); }; const auto Wall = [&Face](TArray<FMCGpuSourceVertex>& To, float X) { Face(To, { X, 3, 0 }, { X, -4, 0 }, { X, -4, 9 }, { X, 3, 9 }); };
		Floor(G, -4); Wall(G, 15); Floor(W, -2.5f); Wall(W, 11); // the last face is glass
		const auto Give = [](const TArray<FMCGpuSourceVertex>& V) { return [&V](int32 i) { return V[i]; }; }; WM.SetColumns(PrepKey, MCTerrainGpu_Pack(0, 0, G.Num(), Give(G), A.W, A.H), MCTerrainGpu_PackClear(0, 0, W.Num(), 4, Give(W), A.W, A.H));
	}

	void PrepMake()
	{
		if (GPrepMats.Num()) return; UTexture2D* Atlas = MCLoadBlockAtlas(); const auto Add = [Atlas](bool bT, bool bTwo, bool bFade, bool bThrough = false, bool bGlow = false) { if (UMaterialInterface* M = MCMakeWorldMaterial(TEXT("MC_Prepare"), Atlas, bT, bTwo, bFade, false, bThrough, bGlow)) GPrepMats.Add(M); };
		Add(false, true, false); Add(false, false, true); for (const bool bFade : { false, true }) for (const bool bTwo : { false, true }) Add(true, bTwo, bFade); // mobs, items, chests; see-through and fading ones, particles, rain
		Add(true, true, true, true); Add(true, true, true, false, true); Add(false, true, false, true); Add(true, true, false, false, true); // names through walls, glowing eyes, bolts
		MCSky_Prepare(); for (UMaterialInterface* M : { MCBlockFx::PortalMaterial(false), MCBlockFx::PortalMaterial(true), MCBlockCracks() }) if (M) GPrepMats.Add(M);
	}
	FMCModelMesh PrepQuad(int32 i) // small ones beside each other
	{
		FMCModelMesh M; const double Y = (i % 6 - 3) * 60.0, Z = (i / 6 - 1) * 60.0; M.P = { { 0, Y, Z + 50 }, { 0, Y, Z }, { 0, Y + 50, Z }, { 0, Y + 50, Z + 50 } }; M.N.Init(FVector(-1, 0, 0), 4); M.UV = { { 0.5, 0.5 }, { 0.5, 0.49 }, { 0.51, 0.49 }, { 0.51, 0.5 } }; M.L.Init(FVector2D(160, 240), 4); M.C.Init(FColor(255, 255, 255, 200), 4); M.T = { 0, 1, 2, 0, 2, 3 }; return M;
	}
	void PrepActor(UWorld* W)
	{
		if (GPrepActor.IsValid()) return; AActor* A = W->SpawnActor<AActor>(); if (!A) return; GPrepActor = A; auto* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
		auto* C = NewObject<UProceduralMeshComponent>(A); C->SetupAttachment(Root); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->RegisterComponent(); C->SetWorldLocation(FVector(500, 0, 0));
		for (int32 i = 0; i < GPrepMats.Num(); ++i) { const FMCModelMesh M = PrepQuad(i); C->CreateMeshSection(i, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); C->SetMaterial(i, MCLook_For(GPrepMats[i], true)); }
		AMCLitLook* Look = nullptr; for (TActorIterator<AMCLitLook> It(W); It; ++It) Look = *It; if (UMaterialInterface* Lens = Look ? Look->Material(EMCLitMaterial::Num) : nullptr) // the drops on the lens: a pass over the finished picture that otherwise comes with the first dive or rain
		{
			auto* P = NewObject<UPostProcessComponent>(A); P->SetupAttachment(Root); P->bUnbound = true; P->Settings.AddBlendable(Lens, 1.0f); P->RegisterComponent();
		}
	}

	void PrepShow(APlayerController* PC, bool bOn) // every frame while it is on
	{
		UWorld* W = PC->GetWorld(); UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM) return;
		if (bOn != GPrepShown) { GPrepShown = bOn; PrepColumn(*WM, bOn); if (!bOn && GPrepActor.IsValid()) { GPrepActor->Destroy(); GPrepActor.Reset(); } } if (!bOn) return;
		PrepActor(W); if (AActor* A = GPrepActor.Get()) if (auto* C = A->FindComponentByClass<UProceduralMeshComponent>()) { MCOutline_Set(C, true, 0xFFFFFF); MCOutline_Frame(PC); }
		if (MCGpuModels::On()) { for (int32 i = 0; i < GPrepMats.Num(); ++i) { const FMCModelMesh M = PrepQuad(i); MCGpuModels::Mesh(M, GPrepMats[i], FVector(700, 0, 0), i & 1, true); } MCGpuModels::Submit(W); }
	}
	void PrepEnd(APlayerController* PC) { if (GPrepShown) { PrepShow(PC, false); if (MCGpuModels::On() && PC->GetWorld()) MCGpuModels::Submit(PC->GetWorld()); } if (GPrepForced) PrepLook(-1); } // only what it has shown itself: rain, which is handed over before, went out of sight with it (until 2026-12-29)
}

#if WITH_EDITOR
// -mcbake: when the title screen has shown all three looks, whatever else the game can ask for is made too, and the program ends. Every maker hands its material to MCMat::Keep, which saves it.
static void PrepBake()
{
	static bool bDone = false; if (bDone) return; bDone = true; UTexture2D* Atlas = MCLoadBlockAtlas(); int32 Wrong = 0;
	for (int32 i = 0; i < 32; ++i) if ((i & 24) != 24) MCMakeWorldMaterial(TEXT("MC_Bake"), Atlas, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0, false, (i & 8) != 0, (i & 16) != 0); // through walls and glowing at once does not exist
	for (const int32 K : { 0, 1 }) MCTerrainMaterial(K); MCBlockFx::GuiPortalMaterial(); MCPanorama_Material(); MCPiles::Prepare(); MCPostEffects::GetSpectatorMaterial(); MCBlockCracks();
	const int32 n = MCMat::Kept(&Wrong); UE_LOG(LogMCUnreal, Display, TEXT("BAKED: %d materials saved, %d wrong"), n, Wrong); FPlatformMisc::RequestExit(false);
}
#endif

void MCPrepareShaders_Tick(APlayerController* PC, bool bInPlay)
{
	if (!PC || !PC->GetWorld() || GUsingNullRHI || (GPrepAt >= 3 && !GPrepShown && !GPrepForced && !MCMat::Baking())) return; const double Now = FPlatformTime::Seconds();
	if (bInPlay || GPrepAt >= 3 || (MCOptions_Potato() || MCPlain_On() ? 0.0 : GMCOptions.Get(TEXT("precompileShaders"))) == 0.0) {
#if WITH_EDITOR
		if (GPrepAt >= 3 && MCMat::Baking()) PrepBake();
#endif
		PrepEnd(PC); GPrepFrames = 0; GPrepAsked = false; return;
	} // joined before the end: the rest follows with the next title screen
	if (GPrepSince == 0.0) { GPrepSince = Now; return; } if (Now - GPrepSince < 1.0 || !MCLoadBlockAtlas()) return; // the first picture of the title comes first
	if (!GPrepReady) { GPrepReady = true; GPrepBegan = GPrepLast = Now; const int32 Mine = !MCLook_On() ? 0 : MCUltra_On() ? 2 : 1; int32 n = 0; GPrepOrder[n++] = Mine; for (int32 i = 0; i < 3; ++i) if (i != Mine) GPrepOrder[n++] = i; }
	const int32 Which = GPrepOrder[GPrepAt]; if (Which == 2 && !MCUltra_Supported()) { ++GPrepAt; return; }
	if (GPrepFrames++ == 0) { PrepEnd(PC); PrepLook(Which); PrepMake(); GPrepMost = 0; GPrepWorst = 0.0f; GPrepLast = Now; return; }
	GPrepWorst = FMath::Max(GPrepWorst, (float)((Now - GPrepLast) * 1000.0)); GPrepLast = Now;
	if (GPrepFrames < 5) return; PrepShow(PC, true); if (GPrepFrames < 10) return; // the look makes its materials in its first frame
#if WITH_EDITOR
	if (!GPrepAsked) // everything the materials can need, not only what has been drawn already
	{
		GPrepAsked = true; for (TObjectIterator<UMaterial> It; It; ++It) if (IsValid(*It) && !It->IsTemplate() && It->GetOutermost() == GetTransientPackage() && It->GetName().StartsWith(TEXT("MC"), ESearchCase::CaseSensitive) && !GPrepKnown.Contains(*It)) { GPrepKnown.Add(*It); if (FMaterialResource* R = It->GetMaterialResource(GMaxRHIShaderPlatform)) R->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal); }
	}
#endif
	static int32 Quiet = 0; const int32 Left = PrepLeft(); GPrepMost = FMath::Max(GPrepMost, Left); Quiet = Left ? 0 : Quiet + 1; if (Quiet < 30) return; // thirty pictures with every shader there: all of it has been drawn
	UE_LOG(LogMCUnreal, Log, TEXT("PREPARE: %s ready after %.1f s, at most %d shaders were compiled at a time, longest picture %.0f ms"), Which == 0 ? TEXT("Java's presets") : Which == 1 ? TEXT("realistic look") : TEXT("ray traced look"), Now - GPrepBegan, GPrepMost, GPrepWorst);
	Quiet = 0; GPrepFrames = 0; GPrepAsked = false; if (++GPrepAt >= 3) PrepEnd(PC); else PrepShow(PC, false);
}

FString MCPrepareShaders_Text()
{
	if (!GPrepReady || GPrepAt >= 3 || (MCOptions_Potato() || MCPlain_On() ? 0.0 : GMCOptions.Get(TEXT("precompileShaders"))) == 0.0) return FString(); const float Part = GPrepMost > 0 ? 1.0f - (float)PrepLeft() / GPrepMost : 0.0f; return FString::Printf(TEXT("Preparing shaders: %d%%"), FMath::Clamp(FMath::FloorToInt32((GPrepAt + Part) / 3.0f * 100.0f), 0, 99));
}
