#include "World/MCItemModels.h"
#include "Entity/MCGpuModels.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCGlint.h"
#include "Render/MCLook.h"
#include "Render/MCPlainView.h"
#include "Render/MCTextureUtil.h"
#include "Entity/MCGpuModels.h"
#include "World/MCBlockFx.h"
#include "World/MCItemForms.h"
#include "World/MCPackItems.h"
#include "World/MCPackModels.h"
#include "World/MCSpecialBlocks.h"

using namespace MCItemForms;
void MCItemShine_Animals(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Worn, FMCItemMeshes& Out); // World/MCItemShine.cpp
TMap<FString, TArray<FVector2D>>* MCItemModels::DecalUV = nullptr; static bool bPlainOne = false;        // the item of the game itself is drawn, for a definition of a pack that says so

// ---- names ----

int32 MCItemModels::IdOf(const FString& Name) { FString N = Name; N.RemoveFromStart(TEXT("minecraft:")); const int32* I = Get().Ids.Find(N); return I ? *I : -1; }
const FString& MCItemModels::NameOf(int32 Id) { static const FString None; const FData& D = Get(); return D.Items.IsValidIndex(Id) ? D.Items[Id].Name : None; }
int32 MCItemModels::ViewOf(int32 Id, const FString& Trim, int32 Dye, const TSharedPtr<FMCPackComps>& Comps)
{
	const FData& D = Get(); if (!D.Cases.Contains(Id)) return Id; int32 Found = Id; const auto Try = [&](FString V) { V.RemoveFromStart(TEXT("minecraft:")); const int32* I = D.Ids.Find(D.Items[Id].Name + TEXT("@=") + V); if (I) Found = *I; return I != nullptr; }; if ((!Trim.IsEmpty() && Try(Trim)) || (Dye >= 0 && Try(TEXT("dyed"))) || !Comps) return Found;
	static const TSet<FString> Keys = { TEXT("honey_level"), TEXT("level"), TEXT("copper_golem_pose"), TEXT("mode") }; for (const auto& P : Comps->BlockState) if (Keys.Contains(P.Key) && Try(P.Value)) break; return Found;
}
FMCItemTints MCItemModels::TintsOf(int32 Dye, bool bHasPotion, int32 PotionColor, const TArray<int32>& Fireworks, bool bFoil, const TArray<TPair<FString, int32>>& Banner, int32 BaseColor) { FMCItemTints T; T.bFoil = bFoil; T.Dye = Dye; T.bHasPotion = bHasPotion; T.PotionColor = PotionColor; T.FireworkColors = Fireworks; T.BannerPatterns = Banner; T.BaseColor = BaseColor; return T; }
bool MCItemModels::HasFoil(int32 Id) { const FHeld* H = MCItemForms::Find(Id, EMCItemContext::Gui); return H && H->Layers.ContainsByPredicate([](const FLayer& L) { return L.Foil != 0; }); }
bool MCItemModels::IsSpecialGlint(int32 Id) { const FData& D = Get(); if (!D.Items.IsValidIndex(Id)) return false; if (D.Items[Id].bUnfolds) return true; FString Item, Case; const int32* Base = D.Items[Id].Name.Split(TEXT("@"), &Item, &Case) ? D.Ids.Find(Item) : nullptr; return Base && D.Items[*Base].bUnfolds; }

static bool FromPack(int32 Id, const FMCItemTints* Tint, EMCItemContext Ctx, TArray<FMCPackItemLayer>& Out) { const bool bOwn = Tint && Tint->Pack; return !bPlainOne && (bOwn || GMCServerPackModelJson.Num()) && MCPackItem_Resolve(bOwn ? *Tint->Pack : MCPackItem_Default(Id), Tint, Ctx, Out); }
bool MCItemModels::UsesBlockLight(int32 Id, EMCItemContext C, const FMCItemTints* Tint) { if (TArray<FMCPackItemLayer> L; FromPack(Id, Tint, C, L) && L.Num()) { if (L[0].Model) return L[0].Model->bBlockLight; Id = L[0].VanillaId; } if (Tint) Id = ViewOf(Id, Tint->Trim, Tint->Dye, Tint->Comps); const FHeld* H = MCItemForms::Find(Id, C); return H && H->bBlockLight; }

// ---- drawing ----

static uint32 ColorOf(ETint Kind, int32 Nr, const FMCItemTints& T, uint32 Usual) // Nr: which of the colours of the model
{
	const auto Full = [](int32 Rgb) { return (uint32)Rgb | 0xFF000000u; };
	switch (Kind)
	{
	case ETint::Dye: return T.Dye >= 0 ? Full(T.Dye) : Usual; case ETint::DyeOver: return T.Dye >= 0 && Nr == 1 ? Full(T.Dye) : Usual; case ETint::Potion: return Full(T.PotionColor >= 0 ? T.PotionColor : 0x385DC6); case ETint::Grass: return T.Grass >= 0 ? (uint32)T.Grass : Usual;
	case ETint::Firework: { const int32 N = T.FireworkColors.Num(); if (Nr != 1 || !N) return Usual; FIntVector Sum(0); for (const int32 C : T.FireworkColors) Sum += FIntVector(C >> 16 & 255, C >> 8 & 255, C & 255); return Full(Sum.X / N << 16 | Sum.Y / N << 8 | Sum.Z / N); } // the mean of its colours
	default: return T.Cmd >= 0 ? Full(T.Cmd) : T.Team >= 0 ? (uint32)T.Team : Usual;
	}
}
struct FPainter // puts faces into the meshes, one mesh for each picture
{
	FMCItemMeshes& Out; const FMCPose Pose; const FVector2D Light; const FVector Origin; const uint8 Overlay; TArray<FVector2D>* Decal = nullptr;
	template<typename F> void Add(FMCModelMesh& M, const F& Q, const FVector& N, uint32 Tint) const
	{
		const double L = FMath::Min((FMath::Max(GMCModelLight[0] | N, 0.0) + FMath::Max(GMCModelLight[1] | N, 0.0)) * 0.6 + 0.4, 1.0), Glow = Q.Emission * 16; const auto Lit = [L](uint32 C) { return (uint8)((C & 255) * L + 0.5); }; // two lamps, and some light from everywhere
		MCGpuModels::FellFace(M, TEXT("item"), Pose, N); AddFace(M, Pose, Q.P, N, FColor(Lit(Tint >> 16), Lit(Tint >> 8), Lit(Tint), Overlay), FVector2D(FMath::Max(Light.X, Glow), FMath::Max(Light.Y, Glow)), Origin); for (int32 K = 0; K < 4; ++K) M.UV.Add(FVector2D(Q.U[K], 1 - Q.V[K]));
	}
	void Remember(const FString& Key, int32 Dir, const float* P) const { if (MCItemModels::DecalUV) for (int32 K = 0; K < 4; ++K) MCItemModels::DecalUV->FindOrAdd(Key).Add(Unfolded(FMath::Min(Dir, 5), P + K * 3) / 64); }
	FVector Out_(int32 Dir) const { const FVector N = Outward(Dir); return Pose.Normal(N.X, N.Y, N.Z); }
};

static void EmitPack(int32 Id, const FMCPackItemLayer& L, EMCItemContext Ctx, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay, const FMCItemTints* Tint)
{
	const FMCPackModel& Model = *L.Model; const int32 Way = FMath::Min((int32)Ctx, MCPackMCtxCount - 1); FLayer F; F.bTransform = true; for (int32 I = 0; I < 3; ++I) { F.R[I] = Model.R[Way][I]; F.T[I] = Model.T[Way][I]; F.S[I] = Model.S[Way][I]; } for (int32 C = 0; C < 4; ++C) for (int32 R = 0; R < 4; ++R) F.L[C * 4 + R] = L.Local.M[R][C];
	FMCPose Here = Pose; Place(F, Ctx, Here); const FPainter Paint{ Out, Here, Light, Origin, Overlay }; const bool bShines = Tint && Tint->bFoil && Ctx != EMCItemContext::Gui, bUnfolds = bShines && MCItemModels::IsSpecialGlint(Id); TArray<FUnfold> Paper;
	for (const FMCPackModel::FQuad& Q : Model.Quads)
	{
		const FString Key = PackKey(Q.Texture), Mesh = Q.bTranslucent ? Key + TEXT("|t") : Key; const FVector N = Paint.Out_(Q.Dir); Paint.Add(Out.FindOrAdd(Mesh), Q, N, L.Tints.IsValidIndex(Q.Tint) ? L.Tints[Q.Tint] : MAX_uint32); Paint.Remember(Mesh, Q.Dir, Q.P); if (!bShines) continue; if (bUnfolds) { Paper.Add({ Q.P, Q.U, Q.V, Q.Dir, &PackPicture(Key) }); continue; }
		const FString Shine = TEXT("glint/") + Key.Replace(TEXT("/"), TEXT("_")); if (!ShineOn(Shine)) ShineOver(Shine, PackPicture(Key), FBox2f({ 0, 0 }, { 1, 1 }), FIntPoint(64, 64), MCGlintScale::Item, false); FMCModelMesh& M = Out.FindOrAdd(Shine + TEXT("|g")); AddFace(M, Here, Q.P, N, FColor(255, 255, 255, Overlay), FVector2D(240, 240), Origin); for (int32 K = 0; K < 4; ++K) M.UV.Add(FVector2D(Q.U[K], 1 - Q.V[K]));
	}
	if (Paper.Num()) ShineUnfolded(FString::Printf(TEXT("pk%d_%llx"), Id, (uint64)(UPTRINT)&Model), Paper, Ctx, Here, Out, Origin, Overlay);
}

static void EmitShine(int32 Id, const FHeld& H, EMCItemContext Ctx, const FMCPose& Pose, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay)
{
	const FData& D = Get(); const FItem& Item = D.Items[Id]; if (Item.bUnfolds) { for (const FLayer& L : H.Layers) if (L.Special.IsEmpty()) { FMCPose Here = Pose; Place(L, Ctx, Here); TArray<FUnfold> Paper; for (const FFace& F : D.Faces[L.Faces]) Paper.Add({ F.P, F.U, F.V, F.Dir, &Sheet() }); ShineUnfolded(FString::Printf(TEXT("%s%d"), *Item.Name, L.Faces), Paper, Ctx, Here, Out, Origin, Overlay); } return; }
	FBox2f Part(ForceInit); for (const FLayer& L : H.Layers) if (L.Special.IsEmpty()) for (const FFace& F : D.Faces[L.Faces]) for (int32 K = 0; K < 4; ++K) Part += FVector2f(F.U[K], F.V[K]); if (!Part.bIsValid) return; const FVector2f Size(FMath::Max(Part.GetSize().X, 1e-4f), FMath::Max(Part.GetSize().Y, 1e-4f)); Part.Max = Part.Min + Size; // the part of the sheet that this item uses
	const FString Name = TEXT("glint/") + Item.Name; if (!ShineOn(Name)) { const FVector2f Mid = Part.GetCenter(); ShineOver(Name, Sheet(), Part, FIntPoint(64, 64), MCGlintScale::Item, false, Moves(TEXT("mcitemsprites"), FIntPoint((int32)(Mid.X * Sheet().W), (int32)(Mid.Y * Sheet().H)))); }
	FMCModelMesh& M = Out.FindOrAdd(Name + TEXT("|g")); for (const FLayer& L : H.Layers) if (L.Special.IsEmpty()) { FMCPose Here = Pose; Place(L, Ctx, Here); for (const FFace& F : D.Faces[L.Faces]) { const FVector N = Outward(F.Dir); AddFace(M, Here, F.P, Here.Normal(N.X, N.Y, N.Z), FColor(255, 255, 255, Overlay), FVector2D(240, 240), Origin); for (int32 K = 0; K < 4; ++K) M.UV.Add(FVector2D((F.U[K] - Part.Min.X) / Size.X, 1 - (F.V[K] - Part.Min.Y) / Size.Y)); } }
}

void MCItemModels::Emit(int32 Id, EMCItemContext Ctx, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay, const FMCItemTints* Tint, int32 Seed)
{
	if (TArray<FMCPackItemLayer> Ls; FromPack(Id, Tint, Ctx, Ls)) { for (const FMCPackItemLayer& L : Ls) if (L.Model) EmitPack(Id, L, Ctx, Pose, Light, Out, Origin, Overlay, Tint); else { const TGuardValue<bool> Plain(bPlainOne, true); Emit(MCPackItem_Default(Id).ItemId == L.VanillaId ? Id : L.VanillaId, Ctx, Pose, Light, Out, Origin, Overlay, Tint, Seed); } return; }
	if (Tint) Id = ViewOf(Id, Tint->Trim, Tint->Dye, Tint->Comps); const FHeld* H = MCItemForms::Find(Id, Ctx); if (!H) return; const FData& D = Get(); const FItem& Item = D.Items[Id]; const bool bShines = Tint && Tint->bFoil && Ctx != EMCItemContext::Gui; // an icon draws its shine itself (Gui/MCItemIcon.cpp)
	for (const FLayer& L : H->Layers)
	{
		FMCPose Here = Pose; Place(L, Ctx, Here); if (!L.Special.IsEmpty()) { MCSpecial::EmitItem(L.Special, Item.Name, Here, Light, Out, Origin, Tint); if (bShines) MCSpecial::GlintItem(L.Special, Here, Out, Origin, Tint->BannerPatterns.Num() || Tint->BaseColor >= 0 ? Tint->BannerPatterns.Num() : -1); continue; }
		const FPainter Paint{ Out, Here, Light, Origin, Overlay }; const FString Keys[2] = { TEXT("mcitemsprites"), TEXT("mcitemsprites|t") }; FMCModelMesh* To = nullptr; int32 Is = -1; FVector Ns[6]; for (int32 K = 0; K < 6; ++K) Ns[K] = Paint.Out_(K);
		for (const FFace& F : D.Faces[L.Faces]) { const int32 Clear = F.bTranslucent != 0; if (Clear != Is) { Is = Clear; To = &Out.FindOrAdd(Keys[Clear]); } const uint32 Usual = L.Tints.IsValidIndex(F.Tint) ? L.Tints[F.Tint] : MAX_uint32; Paint.Add(*To, F, Ns[FMath::Min<int32>(F.Dir, 5)], Tint && F.Tint >= 0 ? ColorOf(Item.Tint, F.Tint, *Tint, Usual) : Usual); Paint.Remember(Keys[Clear], F.Dir, F.P); }
	}
	if (bShines) EmitShine(Id, *H, Ctx, Pose, Out, Origin, Overlay);
}

// ---- sizes ----

static FBox Around(const FMCItemMeshes& Meshes) { FBox B(ForceInit); for (const auto& M : Meshes) if (!M.Key.StartsWith(TEXT("glint/"))) for (const FVector& P : M.Value.P) B += FVector(P.X, P.Z, P.Y) / 100; return B.IsValid ? B : FBox(FVector::ZeroVector, FVector::ZeroVector); }
static TMap<int32, FBox> Sizes; void MCItemForms_ForgetBounds() { Sizes.Reset(); }
FBox MCItemModels::GuiBounds(int32 Id, const FMCItemTints* Tint) { FMCItemMeshes M; Emit(Id, EMCItemContext::Gui, FMCPose(), FVector2D::ZeroVector, M, FVector::ZeroVector, 255, Tint); return Around(M); }
FBox MCItemModels::Bounds(int32 Id, EMCItemContext C) { const int32 Key = Id * 16 + (int32)C; if (const FBox* B = Sizes.Find(Key)) return *B; FMCItemMeshes M; Emit(Id, C, FMCPose(), FVector2D::ZeroVector, M); return Sizes.Add(Key, Around(M)); }

// ---- to the card ----

int32 MCItemModels::Upload(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Meshes, int32 Sections, int32 First, const FVector* GpuAt)
{
	const auto Shines = [](const FString& Key) { return Key.StartsWith(TEXT("glint/")); }; FMCItemMeshes Animals; MCItemShine_Animals(Mesh, Meshes, Animals); int32 Sec = First; const auto Section = [&](const FMCModelMesh& M, UMaterialInterface* Mat) { Mesh->CreateMeshSection(Sec, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Sec++, Mat); };
	const bool bInside = GpuAt && MCLook_On(); TSet<uint32> Foil; if (bInside && GMCOptions.Get(TEXT("glintStrength")) > 0) for (const FMCItemMeshes* Set : { &Meshes, (const FMCItemMeshes*)&Animals }) for (const auto& P : *Set) if (Shines(P.Key)) for (int32 T = 0; T + 2 < P.Value.T.Num(); T += 3) Foil.Add(MCGpuModels::QuadKey(P.Value, P.Value.T[T], P.Value.T[T + 2])); // with a realistic look the shine is part of the surface; as a second skin over it, placed by the processor over what the card places, it flickered
	for (const auto& P : Meshes)
	{
		const FMCModelMesh& M = P.Value; if (!M.P.Num() || (bInside && Shines(P.Key))) continue; FString Tex = P.Key; const bool bGlint = Tex.RemoveFromEnd(TEXT("|g")), bBoth = Tex.RemoveFromEnd(TEXT("|s")), bFades = Tex.RemoveFromEnd(TEXT("|a")) || bBoth || bGlint, bClear = Tex.RemoveFromEnd(TEXT("|t")) || bFades, bPortal = Tex[0] == '@';
		UMaterialInterface* Mat = bPortal ? MCBlockFx::PortalMaterial(Tex == TEXT("@gateway")) : MCWorldTextureMaterial(Tex, bClear, bFades, bBoth, bGlint); if (!Mat) continue; if (GpuAt && !bPortal && (!bClear || Tex == TEXT("misc/shadow"))) MCGpuModels::Mesh(M, Mat, *GpuAt, 0, true, Foil.Num() ? &Foil : nullptr); else Section(M, MCLook_For(Mat, true));
	}
	if (!bInside) for (const auto& P : Animals) if (P.Value.P.Num()) if (UMaterialInterface* Mat = MCWorldTextureMaterial(P.Key.LeftChop(2), true, true, false, true)) Section(P.Value, Mat); for (int32 I = Sec; I < Sections; ++I) Mesh->ClearMeshSection(I); if (Sec || Sections) MCPlain_Built(Mesh); return Sec;
}
