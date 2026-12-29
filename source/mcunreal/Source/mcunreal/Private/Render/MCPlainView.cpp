// MCPlainView.cpp: see MCPlainView.h.
#include "Render/MCPlainView.h"
#include "MCPlain.h"
#include "MCModelGpu.h"
#include "MCTerrainGpu.h"
#include "MCUnreal.h"
#include "Render/MCEnvTexture.h"
#include "Render/MCOutline.h"
#include "Player/MCOptions.h"

#include "ConvexVolume.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"
#include "RenderTargetPool.h"
#include "SceneView.h"
#include "TextureResource.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

UTexture2D* MCSkyTexture(); // Render/MCSkyRenderer.cpp
UTexture2D* MCPlain_Atlas(); // Render/MCChunkActor.cpp: the picture of all blocks
bool MCPlain_On() { return GMCOptions.Get(TEXT("performanceMode")) > 0.5; }

// Unreal makes a copy of every component on the graphics card whenever its mesh changes. Nobody looks at these copies here, so the components are hidden from it, and shown again afterwards.
static TArray<TWeakObjectPtr<UPrimitiveComponent>> GHid; static TSet<FObjectKey> GHidKeys;
static void Hide(UPrimitiveComponent* C) { if (!C->bHiddenInGame) { C->SetHiddenInGame(true); if (!GHidKeys.Contains(C)) { GHidKeys.Add(C); GHid.Add(C); } } }
static void ShowAll() { for (const auto& C : GHid) if (C.IsValid()) C->SetHiddenInGame(false); GHid.Reset(); GHidKeys.Reset(); }
static bool Shown(const UPrimitiveComponent* C, const UWorld* W) { return IsValid(C) && C->IsRegistered() && C->GetWorld() == W && C->GetVisibleFlag() && (!C->bHiddenInGame || GHidKeys.Contains(C)) && C->GetOwner() && !C->GetOwner()->IsHidden(); }

static bool HasTerrain(const UWorld* W) { for (TObjectIterator<UMCTerrainGpuComponent> It; It; ++It) if (IsValid(*It) && It->IsRegistered() && It->GetWorld() == W) return true; return false; }

struct FReady { struct FSec { const void* Of = nullptr; int32 Num = 0, NumI = 0; TArray<FMCPlainVertex> V; }; TArray<FSec> Secs; double Used = 0; uint64 Built = 0; }; static TMap<FObjectKey, FReady> GReady;
void MCPlain_Built(const UProceduralMeshComponent* C) { if (GMCPlain) { FReady& R = GReady.FindOrAdd(C); if (R.Secs.Num()) R.Secs.Reset(); R.Built = GFrameCounter; } else if (GReady.Num()) GReady.Reset(); }
static void Turn(const TArray<FProcMeshVertex>& V, FMCPlainVertex* O)
{
	for (const FProcMeshVertex& P : V) { O->P = FVector3f(P.Position); O->UV = FVector2f(P.UV0 + P.UV2); O->Color = (uint32)P.Color.R | (uint32)P.Color.G << 8 | (uint32)P.Color.B << 16 | (uint32)P.Color.A << 24; O->Light = (uint32)FMath::Clamp((int32)(P.UV1.X + 0.5), 0, 1000) | (uint32)FMath::Clamp((int32)(P.UV1.Y + 0.5), 0, 1000) << 16; ++O; }
}
static void Mesh(UProceduralMeshComponent* C, const FVector& Eye, FMCPlainFrame& F)
{
	FReady* Ready = GReady.Find(C); if (Ready) { Ready->Used = FPlatformTime::Seconds(); if (Ready->Built == GFrameCounter) Ready = nullptr; } // made in this very picture: perhaps in every one, then keeping it is not worth it
	const int32 Num = C->GetNumSections(); const FTransform& T = C->GetComponentTransform(); FMatrix M = T.ToMatrixWithScale(); M.SetOrigin(M.GetOrigin() - Eye); const FMatrix44f Place(M); const bool bMask = !C->bRenderInMainPass; FColor Glow; const bool bGlows = MCOutline_Of(C, Glow);
	for (int32 s = 0; s < Num; ++s)
	{
		const FProcMeshSection* S = C->GetProcMeshSection(s); if (!S || !S->bSectionVisible || !S->ProcIndexBuffer.Num() || !S->ProcVertexBuffer.Num()) continue; FMCPlainDraw D; if (!MCPlain_Look(C->GetMaterial(s), D.Look)) continue;
		const uint32 At = F.Verts.Num(); const TArray<FProcMeshVertex>& V = S->ProcVertexBuffer; F.Verts.AddUninitialized(V.Num()); FMCPlainVertex* O = &F.Verts[At];
		if (Ready) { if (Ready->Secs.Num() < Num) Ready->Secs.SetNum(Num); FReady::FSec& K = Ready->Secs[s]; if (K.Of != V.GetData() || K.Num != V.Num() || K.NumI != S->ProcIndexBuffer.Num()) { K.Of = V.GetData(); K.Num = V.Num(); K.NumI = S->ProcIndexBuffer.Num(); K.V.SetNumUninitialized(V.Num()); Turn(V, K.V.GetData()); } FMemory::Memcpy(O, K.V.GetData(), V.Num() * sizeof(FMCPlainVertex)); } else Turn(V, O);
		D.First = F.Indices.Num(); D.Num = S->ProcIndexBuffer.Num() / 3 * 3; F.Indices.AddUninitialized(D.Num); { uint32* I = &F.Indices[D.First]; const uint32* J = S->ProcIndexBuffer.GetData(); for (int32 i = 0; i < D.Num; ++i) I[i] = At + J[i]; }
		D.Place = Place; D.Order = C->TranslucencySortPriority; D.Far = (float)FVector::DistSquared(C->Bounds.Origin, Eye);
		if (bMask) { D.Look.Flags = 128; D.Look.bClear = true; D.Order = -100000; } F.Draws.Add(D); // the inside of a boat
		if (bGlows && !D.Look.bClear) { /* not the shadow on the ground */ D.Look.Flags = 64; D.Look.bClear = D.Look.bThrough = true; D.Look.Tint = FVector4f(Glow.R / 255.0f, Glow.G / 255.0f, Glow.B / 255.0f, 1.0f); D.Order = 20000; F.Draws.Add(D); }
	}
}

static void Switch(bool bOn)
{
	if (bOn == GMCPlain) return; GMCPlain = bOn; UE_LOG(LogMCUnreal, Log, TEXT("PLAIN: Performance Mode %s"), bOn ? TEXT("on") : TEXT("off")); if (!bOn) { ShowAll(); return; }
	ENQUEUE_RENDER_COMMAND(MCPlainStart)([](FRHICommandListImmediate&) { GRenderTargetPool.FreeUnusedResources(); }); // the pictures Unreal's renderer worked with
}
static void BeginDraw() { UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr; if (!V) return; if (GMCPlain && (!MCPlain_On() || !HasTerrain(V->GetWorld()))) Switch(false); if (const bool bRest = MCPlain_On(); V->bDisableWorldRendering != bRest) V->bDisableWorldRendering = bRest; } // also in the menu, whose picture is drawn by Slate: so the memory Unreal's renderer works with is never asked for. What came and went in its scene the engine works off by itself (FScene::EndFrame)
static void EndDraw()
{
	UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr; UWorld* W = V ? V->GetWorld() : nullptr; if (!GMCPlain || !W || !V->Viewport) return; ULocalPlayer* Me = W->GetFirstLocalPlayerFromController(); FSceneViewProjectionData Pd; if (!Me || !Me->GetProjectionData(V->Viewport, Pd)) return;
	const double T0 = FPlatformTime::Seconds(); TSharedPtr<FMCPlainFrame> F = MakeShared<FMCPlainFrame>(); F->Eye = Pd.ViewOrigin; F->ToClip = Pd.ViewRotationMatrix * Pd.ProjectionMatrix; F->Size = V->Viewport->GetSizeXY(); const auto Res = [](UTexture2D* T) { return T ? T->GetResource() : nullptr; }; F->Env = Res(MCEnvTexture()); F->Sky = Res(MCSkyTexture()); F->Atlas = Res(MCPlain_Atlas()); if (!F->Env) return;
	for (TObjectIterator<UMCTerrainGpuComponent> It; It; ++It) if (Shown(*It, W)) { It->Plain(*F); Hide(*It); } for (TObjectIterator<UMCModelGpuComponent> It; It; ++It) if (Shown(*It, W)) { It->Plain(*F); Hide(*It); }
	FConvexVolume Hull; GetViewFrustumBounds(Hull, FTranslationMatrix(-F->Eye) * F->ToClip, false); int32 Meshes = 0, Seen = 0;
	for (TObjectIterator<UProceduralMeshComponent> It; It; ++It) if (Shown(*It, W)) { Hide(*It); ++Meshes; if (It->GetNumSections() && Hull.IntersectBox(It->Bounds.Origin, It->Bounds.BoxExtent)) { ++Seen; Mesh(*It, F->Eye, *F); } }
	static double Next = 0.0; if (T0 >= Next) { Next = T0 + 5.0; for (auto It = GReady.CreateIterator(); It; ++It) if (T0 - It.Value().Used > 20.0 && It.Value().Used > 0) It.Value().Secs.Empty(); if (GReady.Num() > 4000) GReady.Reset(); UE_LOG(LogMCUnreal, Log, TEXT("PLAIN: %d x %d, %d of %d meshes in %d draws, %d corners, %d layers of models, gathered in %.3f ms"), F->Size.X, F->Size.Y, Seen, Meshes, F->Draws.Num(), F->Verts.Num(), F->Models.Num(), (FPlatformTime::Seconds() - T0) * 1000.0); }
	ENQUEUE_RENDER_COMMAND(MCPlainFrame)([F, Vp = V->Viewport](FRHICommandListImmediate& R) { MCPlain_Render(R, Vp->GetRenderTargetTexture(), *F); });
}

void MCPlain_Hook() { UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr; static TWeakObjectPtr<UGameViewportClient> Hooked; if (V && Hooked != V) { Hooked = V; V->OnBeginDraw().AddStatic(&BeginDraw); V->OnEndDraw().AddStatic(&EndDraw); } }
void MCPlain_Tick(UWorld* W)
{
	MCPlain_Hook(); UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr; if (!V || !W) return;
	Switch(MCPlain_On() && V->GetWorld() == W && HasTerrain(W));
}
