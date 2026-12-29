#include "Render/MCOutline.h"
#include "MCMat.h"
#include "Components/PostProcessComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"

namespace
{
	constexpr int32 GFirst = 128, GSlots = 64;
	int32 GColors[GSlots], GUsed = 0; uint64 GSeen = 0; UTexture2D* GPalette = nullptr;

	void Upload()
	{
		TArray<FColor> Px; Px.Init(FColor::White, GSlots); for (int32 i = 0; i < GUsed; ++i) Px[i] = FColor((GColors[i] >> 16) & 255, (GColors[i] >> 8) & 255, GColors[i] & 255, 255);
		if (!GPalette)
		{
			GPalette = UTexture2D::CreateTransient(GSlots, 1, PF_B8G8R8A8); GPalette->SRGB = false; GPalette->CompressionSettings = TC_VectorDisplacementmap; GPalette->Filter = TF_Nearest; GPalette->NeverStream = true; GPalette->AddToRoot();
			FMemory::Memcpy(GPalette->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Px.GetData(), GSlots * 4); GPalette->GetPlatformData()->Mips[0].BulkData.Unlock(); GPalette->UpdateResource(); return;
		}
		uint8* Buf = (uint8*)FMemory::Malloc(GSlots * 4); FMemory::Memcpy(Buf, Px.GetData(), GSlots * 4); FUpdateTextureRegion2D* Reg = new FUpdateTextureRegion2D(0, 0, 0, 0, GSlots, 1);
		GPalette->UpdateTextureRegions(0, 1, Reg, GSlots * 4, 4, Buf, [](uint8* B, const FUpdateTextureRegion2D* R) { FMemory::Free(B); delete R; });
	}

	UTexture* PaletteSlot() { return GPalette; }
	MCMat::FSlot GSlot(TEXT("OutlinePalette"), &PaletteSlot);

	UMaterialInterface* Material()
	{
		static UMaterialInterface* Made = nullptr; if (Made) return Made; UMaterial* M = nullptr;
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth"))) V->Set(3, ECVF_SetByCode); // with stencil
#if WITH_EDITOR
		M = NewObject<UMaterial>(GetTransientPackage(), TEXT("MC_EntityOutline")); M->MaterialDomain = MD_PostProcess; M->BlendableLocation = BL_SceneColorAfterTonemapping; M->SetShadingModel(MSM_Unlit);
		auto Node = [&](auto* E) { M->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); return E; };
		auto* Scene = Node(NewObject<UMaterialExpressionSceneTexture>(M)); Scene->SceneTextureId = PPI_PostProcessInput0;
		auto* Sten = Node(NewObject<UMaterialExpressionSceneTexture>(M)); Sten->SceneTextureId = PPI_CustomStencil; // makes the stencil readable in the code below
		auto* Pal = Node(NewObject<UMaterialExpressionTextureObjectParameter>(M)); Pal->ParameterName = TEXT("OutlinePalette"); Pal->Texture = GPalette; Pal->SamplerType = SAMPLERTYPE_LinearColor;
		auto* C = Node(NewObject<UMaterialExpressionCustom>(M)); C->OutputType = CMOT_Float3; C->Inputs.Reset();
		auto In = [&](const TCHAR* Name, UMaterialExpression* E) { FCustomInput I; I.InputName = Name; I.Input.Expression = E; C->Inputs.Add(I); };
		In(TEXT("Scene"), Scene); In(TEXT("Sten"), Sten); In(TEXT("Pal"), Pal);
		// A 7 x 7 window of the outline target; sobel on the inner 5 x 5; the blur taps -1.5, 0.5 (bilinear, half of two pixels each) and 2 at half weight give 0.5 on all five pixels.
		C->Code = TEXT(
			"float2 UV0 = GetDefaultSceneTextureUV(Parameters, 25), Px = GetSceneTextureViewSize(25).zw; float4 T[49]; float Any = 0;\n"
			"[loop] for (int i = 0; i < 49; ++i) { float2 O = float2(i % 7 - 3, i / 7 - 3); int S = (int)(SceneTextureLookup(ClampSceneTextureUV(UV0 + O * Px, 25), 25, false).r + 0.5);\n"
			"	bool G = S >= 128 && S < 192; T[i] = G ? float4(Pal.Load(int3(S - 128, 0, 0)).rgb, 1) : float4(0, 0, 0, 0); Any += T[i].a; }\n"
			"if (Any == 0) return Scene.rgb;\n"
			"float4 Out = 0;\n"
			"[loop] for (int y = 1; y < 6; ++y) { float4 Row = 0;\n"
			"	[loop] for (int x = 1; x < 6; ++x) { int k = y * 7 + x; float4 c = T[k], l = T[k - 1], r = T[k + 1], u = T[k - 7], d = T[k + 7];\n"
			"		float Total = saturate(abs(c.a - l.a) + abs(c.a - r.a) + abs(c.a - u.a) + abs(c.a - d.a)); Row += float4((c.rgb * c.a + l.rgb * l.a + r.rgb * r.a + u.rgb * u.a + d.rgb * d.a) * 0.2, Total) * 0.5; }\n"
			"	Out += saturate(float4(Row.rgb / 2.5, Row.a)) * 0.5; }\n"
			"Out = saturate(float4(Out.rgb / 2.5, Out.a)); return lerp(Scene.rgb, Out.rgb, Out.a);");
		if (FExpressionInput* I = M->GetExpressionInputForProperty(MP_EmissiveColor)) { I->Expression = C; I->OutputIndex = 0; }
		M->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); M->PostEditChangeProperty(Ev); M->AddToRoot(); MCMat::Keep(M, TEXT("MC_EntityOutline"));
#else
		M = MCMat::Baked(TEXT("MC_EntityOutline"));
#endif
		Made = MCMat::Use(M); if (Made) Made->AddToRoot(); return Made;
	}
}

void MCOutline_Set(UPrimitiveComponent* Mesh, bool bGlowing, int32 Rgb)
{
	if (!Mesh) return;
	if (!bGlowing) { if (Mesh->bRenderCustomDepth && Mesh->CustomDepthStencilValue >= GFirst) { Mesh->SetRenderCustomDepth(false); Mesh->SetCustomDepthStencilValue(0); } return; }
	Rgb &= 0xFFFFFF; int32 Slot = 0; while (Slot < GUsed && GColors[Slot] != Rgb) ++Slot;
	if (Slot == GUsed) { if (GUsed == GSlots) { Slot = GSlots - 1; GColors[Slot] = Rgb; } else GColors[GUsed++] = Rgb; Upload(); }
	if (Mesh->CustomDepthStencilValue != GFirst + Slot) Mesh->SetCustomDepthStencilValue(GFirst + Slot);
	if (!Mesh->bRenderCustomDepth) Mesh->SetRenderCustomDepth(true);
	GSeen = GFrameCounter;
}

bool MCOutline_Of(const UPrimitiveComponent* M, FColor& C) { const int32 S = M->CustomDepthStencilValue - GFirst; if (!M->bRenderCustomDepth || S < 0 || S >= GUsed) return false; C = FColor((GColors[S] >> 16) & 255, (GColors[S] >> 8) & 255, GColors[S] & 255); return true; }
bool MCOutline_Active() { return GUsed > 0 && GFrameCounter - GSeen <= 2; }

void MCOutline_Frame(APlayerController* PC)
{
	if (!PC) return;
	static TWeakObjectPtr<UPostProcessComponent> Pass; const bool bOn = GUsed > 0 && GFrameCounter - GSeen <= 2;
	if (UPostProcessComponent* P = Pass.Get()) { if (P->bEnabled != bOn) P->bEnabled = bOn; if (P->GetWorld() == PC->GetWorld()) return; }
	if (!GPalette) Upload();
	UMaterialInterface* M = Material(); if (!M || !bOn) return; // the shader compiles in the first frames, long before anything glows
	// an actor of its own: a component of a hidden actor (every controller is one) is skipped by UPostProcessComponent::GetProperties
	UPostProcessComponent* P = NewObject<UPostProcessComponent>(PC->GetWorld()->SpawnActor<AActor>()); P->bUnbound = true; P->bEnabled = true; P->Settings.AddBlendable(M, 1.0f); P->RegisterComponent(); Pass = P;
}
