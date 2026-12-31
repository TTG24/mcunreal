// Puts a material without lamps together in code: a little HLSL that calls Shaders/MCTerrain/MCColour.ush, and what it is given. Only the editor can do that; a release loads the finished ones (MCMat.h).
#pragma once
#if WITH_EDITOR
#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "MCMat.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

class FMCGraph
{
public:
	UMaterial* const M; UMaterialExpressionCustom* Main; const FString Name;
	FMCGraph(const FString& InName, EBlendMode Blend, bool bTwoSided, const FString& Code, ECustomMaterialOutputType Gives = CMOT_Float4) : M(NewObject<UMaterial>(GetTransientPackage(), FName(InName))), Name(InName) { M->MaterialDomain = MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = Blend; M->TwoSided = bTwoSided; M->bUseTranslucencyVertexFog = false; Main = Hlsl(Code, Gives); }
	template<typename T> T* Node() { T* E = NewObject<T>(M); M->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); return E; }
	UMaterialExpressionCustom* Hlsl(const FString& Code, ECustomMaterialOutputType Gives) { auto* C = Node<UMaterialExpressionCustom>(); C->OutputType = Gives; C->Inputs.Reset(); C->IncludeFilePaths = { TEXT("/MCTerrain/MCColour.ush") }; C->Code = FString::Printf(TEXT("// %08x\n"), Sum()) + Code; return C; }
	void Give(const TCHAR* As, UMaterialExpression* E, int32 Out = 0, UMaterialExpressionCustom* To = nullptr) { FCustomInput I; I.InputName = As; I.Input.Expression = E; I.Input.OutputIndex = Out; (To ? To : Main)->Inputs.Add(I); }
	void Number(const TCHAR* As, float Usual = 0) { auto* E = Node<UMaterialExpressionScalarParameter>(); E->ParameterName = As; E->DefaultValue = Usual; Give(As, E); }
	void Picture(const TCHAR* As, UTexture2D* T, const TCHAR* Slot = nullptr, UMaterialExpressionCustom* To = nullptr) { auto* E = Node<UMaterialExpressionTextureObjectParameter>(); E->ParameterName = Slot ? Slot : As; E->Texture = T; E->SamplerType = T->SRGB ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor; Give(As, E, 0, To); }
	void Coord(const TCHAR* As, int32 Channel, UMaterialExpressionCustom* To = nullptr) { auto* E = Node<UMaterialExpressionTextureCoordinate>(); E->CoordinateIndex = Channel; Give(As, E, 0, To); }
	void Ink() { auto* E = Node<UMaterialExpressionVertexColor>(); Give(TEXT("VC"), E); Give(TEXT("VCA"), E, 4); }
	void Place() { auto* E = Node<UMaterialExpressionWorldPosition>(); E->WorldPositionShaderOffset = WPT_CameraRelative; Give(TEXT("Rel"), E); }
	void Depth() { Give(TEXT("Depth"), Node<UMaterialExpressionPixelDepth>()); }
	void Scene(const TCHAR* As, ESceneTextureId What) { auto* S = Node<UMaterialExpressionSceneTexture>(); S->SceneTextureId = What; Give(As, Part(S, true, false)); }
	UMaterial* Done() // the four numbers of the code are the colour and how much is there
	{
		const bool bAll = Main->OutputType == CMOT_Float4; Set(MP_EmissiveColor, bAll ? Part(Main, true, true) : Main); if (bAll) { auto* A = Node<UMaterialExpressionComponentMask>(); A->Input.Expression = Main; A->R = A->G = A->B = 0; A->A = 1; Set(M->BlendMode == BLEND_Masked ? MP_OpacityMask : MP_Opacity, A); } else if (M->BlendMode != BLEND_Opaque) { auto* A = Node<UMaterialExpressionConstant>(); A->R = 1; Set(MP_Opacity, A); }
		M->PreEditChange(nullptr); FPropertyChangedEvent Changed(nullptr); M->PostEditChangeProperty(Changed); M->AddToRoot(); MCMat::Keep(M, *Name); return M;
	}
private:
	UMaterialExpression* Part(UMaterialExpression* Of, bool bRed, bool bRest) { auto* E = Node<UMaterialExpressionComponentMask>(); E->Input.Expression = Of; E->R = bRed; E->G = E->B = bRest; E->A = 0; return E; } void Set(EMaterialProperty P, UMaterialExpression* E) { if (FExpressionInput* I = M->GetExpressionInputForProperty(P)) { I->Expression = E; I->OutputIndex = 0; } }
	static uint32 Sum() { static const uint32 S = [] { FString T; FFileHelper::LoadFileToString(T, *(FPaths::ProjectDir() / TEXT("Shaders/MCTerrain/MCColour.ush"))); return FCrc::StrCrc32(*T); }(); return S; } // the engine does not see when a file changes that a material includes: a number made of it is part of the code
};
#endif
