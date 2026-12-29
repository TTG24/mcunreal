// MCMat.cpp: see MCMat.h.
#include "MCMat.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#if WITH_EDITOR
#include "Materials/MaterialExpressionTextureBase.h"
#include "UObject/SavePackage.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogMCMat, Log, All);

namespace
{
	TMap<FName, UTexture* (*)()>& Slots() { static TMap<FName, UTexture* (*)()> M; return M; }
	int32 GKept = 0, GWrong = 0;
}

MCMat::FSlot::FSlot(const TCHAR* Name, UTexture* (*Get)()) { Slots().Add(FName(Name), Get); }
bool MCMat::Baking() { static const bool b = FParse::Param(FCommandLine::Get(), TEXT("mcbake")); return b; }

UMaterial* MCMat::Baked(const TCHAR* Name)
{
	static TMap<FString, UMaterial*> Have; if (UMaterial** M = Have.Find(Name)) return *M;
	UMaterial* M = LoadObject<UMaterial>(nullptr, *FString::Printf(TEXT("/Game/MCBaked/%s.%s"), Name, Name)); if (M) M->AddToRoot(); else UE_LOG(LogMCMat, Error, TEXT("MCMAT: the material %s is missing"), Name); Have.Add(Name, M); return M;
}

UMaterialInstanceDynamic* MCMat::Use(UMaterialInterface* Base, UObject* Outer, FName Name)
{
	if (!Base) return nullptr; UMaterialInstanceDynamic* I = UMaterialInstanceDynamic::Create(Base, Outer ? Outer : (UObject*)GetTransientPackage(), Name);
	TArray<FMaterialParameterInfo> Infos; TArray<FGuid> Ids; Base->GetAllTextureParameterInfo(Infos, Ids); for (const FMaterialParameterInfo& P : Infos) if (auto* Get = Slots().Find(P.Name)) if (UTexture* T = (*Get)()) I->SetTextureParameterValueByInfo(P, T); return I;
}

void MCMat::Drop(UTexture2D* T) { if (T && T->GetPlatformData()) for (FTexture2DMipMap& M : T->GetPlatformData()->Mips) if (M.BulkData.IsBulkDataLoaded()) M.BulkData.RemoveBulkData(); }

#if WITH_EDITOR
// The project settings of the engine ask for these two of the particle system Niagara, which this game leaves out; the cooker counts the message about it as an error and stops the packaging.
static TAutoConsoleVariable<int32> CVarSimX(TEXT("fx.GPUSimulationTextureSizeX"), 1024, TEXT("only for the cooker")), CVarSimY(TEXT("fx.GPUSimulationTextureSizeY"), 1024, TEXT("only for the cooker"));

int32 MCMat::Kept(int32* Wrong) { if (Wrong) *Wrong = GWrong; return GKept; }

static bool KeepSave(UPackage* P, UObject* O)
{
	P->MarkPackageDirty(); FSavePackageArgs A; A.TopLevelFlags = RF_Public | RF_Standalone; return UPackage::SavePackage(P, O, *FPackageName::LongPackageNameToFilename(P->GetName(), FPackageName::GetAssetPackageExtension()), A);
}

// what stands in a slot until the game fills it: one white pixel, of the sort the sampler type asks for
static UTexture2D* KeepBlank(EMaterialSamplerType Type)
{
	static TMap<int32, UTexture2D*> Have; if (UTexture2D** T = Have.Find(Type)) return *T; const bool bGray = Type == SAMPLERTYPE_LinearGrayscale, bColour = Type == SAMPLERTYPE_Color; const FString Name = bGray ? TEXT("BlankGray") : bColour ? TEXT("BlankColour") : TEXT("Blank");
	UPackage* P = CreatePackage(*(TEXT("/Game/MCBaked/") + Name)); UTexture2D* T = NewObject<UTexture2D>(P, *Name, RF_Public | RF_Standalone); const uint8 White[4] = { 255, 255, 255, 255 }; T->Source.Init(1, 1, 1, 1, bGray ? TSF_G8 : TSF_BGRA8, White);
	T->SRGB = bColour; T->CompressionSettings = bGray ? TC_Grayscale : bColour ? TC_Default : TC_VectorDisplacementmap; T->MipGenSettings = TMGS_NoMipmaps; T->NeverStream = true; T->Filter = TF_Nearest; T->AddToRoot(); T->PostEditChange(); if (!KeepSave(P, T)) ++GWrong; Have.Add(Type, T); return T;
}

void MCMat::Keep(UMaterial* M, const TCHAR* Name)
{
	if (!M || !Baking()) return; static TSet<FString> Done; if (Done.Contains(Name)) return; Done.Add(Name);
	UPackage* P = CreatePackage(*(FString(TEXT("/Game/MCBaked/")) + Name)); UMaterial* C = DuplicateObject<UMaterial>(M, P, Name); C->ClearFlags(RF_Transient); C->SetFlags(RF_Public | RF_Standalone); C->AddToRoot();
	for (UMaterialExpression* E : C->GetExpressions()) if (auto* T = Cast<UMaterialExpressionTextureBase>(E))
	{
		if (!T->HasAParameterName()) { UE_LOG(LogMCMat, Error, TEXT("MCMAT: %s holds a texture that is not a parameter"), Name); ++GWrong; } T->Texture = KeepBlank(T->SamplerType);
	}
	C->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); C->PostEditChangeProperty(Ev); if (KeepSave(P, C)) ++GKept; else { ++GWrong; UE_LOG(LogMCMat, Error, TEXT("MCMAT: %s could not be saved"), Name); }
}
#endif
