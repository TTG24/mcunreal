#include "Gui/MCGuiDraw.h"
#include "MCMat.h"
#include "MCMem.h"
#include "Entity/MCSkins.h"
#include "Gui/MCPackScreen.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCIme.h"
#include "Framework/Application/SlateApplication.h"
#include "CommonRenderResources.h"
#include "Dom/JsonObject.h"            // Q437: FJsonObject / FJsonSerializer / FJsonValue for the pack font json (same as MCServerPacks.cpp:20)
#include "Serialization/JsonReader.h"  // Q437: TJsonReader<> / TJsonReaderFactory<>
#include "Serialization/JsonSerializer.h" // Q437: FJsonSerializer::Deserialize
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Entity/MCModelDraw.h" // Q485c: MCWorldTexture_Set / MCWorldTexture_Patch mirror the unifont pages into the world textures
#include "World/MCBlockFx.h" // GuiPortalMaterial
#include "World/MCItemModels.h" // SpritePicture
#include "Framework/Application/SlateApplication.h"
#include "Net/MCPackAtlas.h" // MCPackVanilla_Picture, MCPackAtlas_Key, MCPackRes_Get
#include "Render/MCAtlasLayout.h" // the animated block sprites of chat pictures
#include "GlobalShader.h"
#include "Gui/MCItemIcon.h"
#include "Gui/MCRichText.h"   // Q308: MCArabicShape / MCShapeAndReorder = Font.bidirectionalShaping (Font.java:47-55) for Arabic/Hebrew lines; also brings TextBiDi via CoreMinimal
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PipelineStateCache.h"
#include "Player/MCOptions.h" // Q318: GMCOptions.Get for the forceUnicodeFont / japaneseGlyphVariants options
#include "RHIStaticStates.h"
#include "Render/MCGlint.h"      // Q502: MCGlint_Offsets / MCGlintScale::Item for the GUI SPECIAL glint bake
#include "Render/MCTextureUtil.h"
#include "Net/MCServerPacks.h"   // Q265: GMCServerPackTextures / MCGMCPackTextureFind (pack gui texture overrides)
#include "RenderGraphUtils.h"
#include "RendererInterface.h"
#include "Rendering/DrawElements.h"
#include "ScreenRendering.h"
#include "TextureResource.h"
#include "zlib.h" // Q437: raw deflate (inflateInit2(-15)) for the nested unihex .hex zips, same as MCServerPacks.cpp:25

bool MCPackItem_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // World/MCPackItems.cpp

// TrueType fonts of resource packs: the engine's FreeType (MCUnreal.Build.cs)
#include "ft2build.h"
#include FT_FREETYPE_H
#include FT_FONT_FORMATS_H
// TrueTypeGlyphProvider.java:92 loads the metrics with 4194312 = NO_BITMAP | BITMAP_METRICS_ONLY, :170-176 the picture with 4 = RENDER
#define MCFT_LOAD_RENDER 4
#define MCFT_LOAD_METRICS (8 | (1 << 22))

namespace
{
	struct FSprite { int32 X = 0, Y = 0, W = 0, H = 0, FW = 0, FH = 0; uint8 Kind = 0; int32 TW = 0, TH = 0, L = 0, T = 0, R = 0, B = 0; bool bStretch = false; TArray<FIntPoint> Frames; int32 Ticks = 0; int32 LX = -1, LY = -1; }; // Frames: (picture, ticks); LX, LY: the blended frame of an interpolated one
	struct FGlyph { int32 X, Y, W, H; float Scale, Ascent, Advance; float Left = 0, Bold = 1, Shadow = 1; int32 Page = -1; }; // Bold/Shadow: GlyphInfo.getBoldOffset/getShadowOffset, default 1 (GlyphInfo.java:10-16); Left: ttf bearingX/oversample (TrueTypeGlyphProvider.java:137-204, GlyphBitmap.java:32-34), 0 for bitmap/unifont; Page >= 0: unifont page texture, -1: the atlas
	struct FFont { TMap<uint32, FGlyph> G; TMap<int32, TArray<uint32>> ByWidth; bool bUni = false; }; // bUni: unifont comes after G
	int32 AW = 0, AH = 0; TMap<FString, FSprite> Sprites; UTexture2D* Atlas = nullptr; TArray<uint8> SheetPixels; bool bLoaded = false, bTried = false; // the sheet in use
	int32 OwnW = 0, OwnH = 0; TMap<FString, FSprite> OwnSprites; UTexture2D* OwnAtlas = nullptr; TArray<uint8> Pixels; FFont OwnFonts[3]; // as generated; the sheet with a pack's pictures starts with the same rows
	struct FLerpSprite { FString Id; int32 X, Y, Was = -1; }; TArray<FLerpSprite> LerpSprites; // sprites with "interpolate": their blended frame has a place of its own in the sheet

	UTexture2D* Make(const FString& Name, const TArray<uint8>& P, int32 W, int32 H, bool bLinear, bool bSmooth)
	{
		UTexture2D* T = MCCreateTextureFromBGRA(*Name, EMCVecTexPath::A_ManualMipFill, P.GetData(), W, H, false); if (!T) return nullptr;
		if (bLinear || bSmooth) { if (bLinear) T->SRGB = 0; if (bSmooth) { T->Filter = TF_Bilinear; T->AddressX = T->AddressY = TA_Clamp; } T->UpdateResource(); }
		MCMat::Drop(T); return T;
	}

	// Textures no longer used live on for some frames (Slate may still draw them), then the garbage collector takes them with their brush.
	TMap<UTexture2D*, TUniquePtr<FSlateBrush>> GuiBrushes; TArray<TPair<UTexture2D*, uint64>> GuiDying;
	void Drop(UTexture2D* T) { if (T && T != OwnAtlas) GuiDying.Emplace(T, GFrameCounter + 8); }
	struct FBigTex { UTexture2D* T = nullptr; int32 Version = 0; uint64 Frame = 0; }; TMap<int32, FBigTex> BigTex; // MCItemIcon::Big; GuiRenderer.clearUnusedOversizedItemRenderers
	void Bury() { for (auto It = BigTex.CreateIterator(); It; ++It) if (It.Value().Frame + 2 < GFrameCounter) { Drop(It.Value().T); It.RemoveCurrent(); } for (int32 i = GuiDying.Num() - 1; i >= 0; --i) if (GuiDying[i].Value < GFrameCounter) { GuiBrushes.Remove(GuiDying[i].Key); if (GuiDying[i].Key->IsRooted()) GuiDying[i].Key->RemoveFromRoot(); GuiDying.RemoveAtSwap(i); } }

	// SpriteContents: the "animation" and "gui" sections of a picture's .mcmeta
	bool ReadSprite(const FString* Text, FSprite& S)
	{
		S.FW = S.W; S.FH = S.H; S.TW = S.W; S.TH = S.H; bool bLerp = false; TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* A = nullptr; if (!Text || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Text), Root) || !Root) return false;
		if (Root->TryGetObjectField(TEXT("animation"), A))
		{
			int32 FW = 0, FH = 0, Time = 1; const bool bW = (*A)->TryGetNumberField(TEXT("width"), FW), bH = (*A)->TryGetNumberField(TEXT("height"), FH); if (bW && !bH) FH = S.H; else if (bH && !bW) FW = S.W; else if (!bW) FW = FH = FMath::Min(S.W, S.H); if (FW <= 0 || FH <= 0 || S.W % FW || S.H % FH) return false;
			S.FW = S.TW = FW; S.FH = S.TH = FH; (*A)->TryGetNumberField(TEXT("frametime"), Time); (*A)->TryGetBoolField(TEXT("interpolate"), bLerp); const int32 Total = S.W / FW * (S.H / FH); const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
			if ((*A)->TryGetArrayField(TEXT("frames"), L)) for (const auto& V : *L) { int32 I = -1, T = Time; const TSharedPtr<FJsonObject>* O = nullptr; if (V->TryGetObject(O)) { (*O)->TryGetNumberField(TEXT("index"), I); (*O)->TryGetNumberField(TEXT("time"), T); } else V->TryGetNumber(I); if (I >= 0 && I < Total && T > 0) S.Frames.Add(FIntPoint(I, T)); }
			else for (int32 i = 0; i < Total; ++i) S.Frames.Add(FIntPoint(i, FMath::Max(1, Time)));
			if (S.Frames.Num() < 2) { S.X += S.Frames.Num() ? S.Frames[0].X % (S.W / FW) * FW : 0; S.Y += S.Frames.Num() ? S.Frames[0].X / (S.W / FW) * FH : 0; S.Frames.Reset(); S.W = FW; S.H = FH; bLerp = false; } S.Ticks = 0; for (const FIntPoint& P : S.Frames) S.Ticks += P.Y; // one frame stands still
		}
		const TSharedPtr<FJsonObject>* G = nullptr; if (Root->TryGetObjectField(TEXT("gui"), A) && (*A)->TryGetObjectField(TEXT("scaling"), G)) // GuiSpriteScaling
		{
			FString K; (*G)->TryGetStringField(TEXT("type"), K); if (K == TEXT("tile")) S.Kind = 1; else if (K == TEXT("nine_slice")) S.Kind = 2; else return bLerp; (*G)->TryGetNumberField(TEXT("width"), S.TW); (*G)->TryGetNumberField(TEXT("height"), S.TH); (*G)->TryGetBoolField(TEXT("stretch_inner"), S.bStretch);
			const TSharedPtr<FJsonObject>* B = nullptr; if ((*G)->TryGetObjectField(TEXT("border"), B)) { (*B)->TryGetNumberField(TEXT("left"), S.L); (*B)->TryGetNumberField(TEXT("top"), S.T); (*B)->TryGetNumberField(TEXT("right"), S.R); (*B)->TryGetNumberField(TEXT("bottom"), S.B); } else { (*G)->TryGetNumberField(TEXT("border"), S.L); S.T = S.R = S.B = S.L; }
		}
		return bLerp;
	}

	struct FTexLook { bool bBlur = false, bClamp = false; };
	FTexLook TextureLook(const FString& Path) // TextureMetadataSection of a "textures/..." picture; the game's own files with one, and the two whose texture sets it in code
	{
		FTexLook L; const FString N = FPaths::GetBaseFilename(Path); if (N == TEXT("mojangstudios")) return { true, true }; if (N.StartsWith(TEXT("panorama_")) && N != TEXT("panorama_overlay")) return { true, true }; // LoadingOverlay's VanillaTextureProvider2d, CubeMapTexture
		FString Ns = TEXT("minecraft"), P = Path; Path.Split(TEXT(":"), &Ns, &P); const FString Key = TEXT("assets/") + Ns + TEXT("/") + P; const FString* M = GMCServerPackMeta.Find(Key);
		if (!M && !GMCServerPackTextures.Contains(Key)) { L.bBlur = N == TEXT("credits_vignette") || N.StartsWith(TEXT("enchanted_glint_")) || N == TEXT("nausea") || N == TEXT("pumpkinblur") || N == TEXT("vignette"); L.bClamp = N == TEXT("shadow"); return L; }
		TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* T = nullptr; if (M && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*M), Root) && Root && Root->TryGetObjectField(TEXT("texture"), T)) { (*T)->TryGetBoolField(TEXT("blur"), L.bBlur); (*T)->TryGetBoolField(TEXT("clamp"), L.bClamp); } return L;
	}

	struct FFile { UTexture2D* T = nullptr; int32 W = 0, H = 0; TArray<uint8> P; FSprite S; ~FFile() { Drop(T); } }; // S: the frames of an animated sprite
	TMap<FString, TUniquePtr<FFile>> GSmoothFileCache; // Q265: namespace-scope so MCGui_ReloadPackTextures can drop it when the pack stack changes
	TMap<FString, TUniquePtr<FFile>> GSetPictures; // MCGui_SetPicture: made by the game, a reload of the packs does not touch them
	FFile& SmoothFile(const FString& Path) // textures outside the sheet: single files, pictures made at run time
	{
		if (TUniquePtr<FFile>* F = GSetPictures.Find(FPaths::GetBaseFilename(Path))) return **F; if (TUniquePtr<FFile>* F = GSmoothFileCache.Find(Path)) return **F;
		const FString N = FPaths::GetBaseFilename(Path); TUniquePtr<FFile> F = MakeUnique<FFile>(); TArray<uint8> Png; const bool bSmooth = !Path.StartsWith(TEXT("pack:")) && TextureLook(Path).bBlur;
		if (Path.StartsWith(TEXT("pack:"))) { if (MCPack_Icon(Path.Mid(5), Png) && MCDecodePngToBGRA(Png, F->W, F->H, F->P)) F->T = Make(TEXT("pack icon"), F->P, F->W, F->H, false, false); else return SmoothFile(TEXT("textures/misc/unknown_pack.png")); } // PackSelectionScreen.loadPackIcon
		else
		{
			const FMCGPackTexture* OT = N == TEXT("mojangstudios") ? nullptr : MCGMCPackTextureFind(Path); FMCGPackTexture Own; // the logo always comes from the game's own files (VanillaTextureProvider2d)
			if (OT) { F->W = OT->W; F->H = OT->H; F->P = OT->BGRA; }
			else if (FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/gui") / N + TEXT(".png")), FILEREAD_Silent) && MCDecodePngToBGRA(Png, F->W, F->H, F->P)) {}
			else if (MCPackVanilla_Picture(TEXT("assets/minecraft/") + Path, Own)) { F->W = Own.W; F->H = Own.H; F->P = MoveTemp(Own.BGRA); } else UE_LOG(LogMCUnreal, Warning, TEXT("GUI: no texture %s"), *Path);
			if (!F->W) {} else if (N == TEXT("vignette") || N == TEXT("credits_vignette")) { TArray<uint8> Q = F->P; for (int32 i = 0; i < Q.Num(); i += 4) { Q[i + 3] = Q[i + 2]; Q[i] = Q[i + 1] = Q[i + 2] = 0; } F->T = Make(N, Q, F->W, F->H, false, bSmooth); } // grey t with ZERO, ONE_MINUS_SRC_COLOR = black with alpha t
			else F->T = Make(N, F->P, F->W, F->H, false, bSmooth);
		}
		return *GSmoothFileCache.Add(Path, MoveTemp(F));
	}

	// A player's skin for the face pictures "head:<uuid>" and "hat:<uuid>": the default skin of the id, a server pack's picture of it first.
	FFile& SkinFile(const FString& Id)
	{
		const FString Of = Id.Mid(Id.Find(TEXT(":")) + 1); FGuid Uuid; FString Skin = Of; if (!Of.Contains(TEXT("/"))) { FGuid::Parse(Of, Uuid); Skin = MCSkin_OfPlayer(Uuid).Body; } // a picture name (MCSkin_Head) or the id of a player
		const FString Key = TEXT("skin:") + Skin; if (TUniquePtr<FFile>* F = GSmoothFileCache.Find(Key)) return **F;
		TUniquePtr<FFile> F = MakeUnique<FFile>(); TArray<uint8> Png; FString Pk = Skin; const bool bPk = Pk.RemoveFromStart(TEXT("pk/")); if (bPk) if (const int32 S = Pk.Find(TEXT("/")); S >= 0) Pk[S] = TEXT(':');
		if (MCSkin_Picture(Skin, F->W, F->H, F->P) || (bPk && MCPackItem_Picture(Pk, F->W, F->H, F->P))) {}
		else if (const FMCGPackTexture* OT = MCGMCPackTextureFind(TEXT("textures/entity/") + Skin.Mid(4) + TEXT(".png"))) { F->W = OT->W; F->H = OT->H; F->P = OT->BGRA; }
		else if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Skin + TEXT(".png"))) || !MCDecodePngToBGRA(Png, F->W, F->H, F->P)) { F->W = F->H = 0; UE_LOG(LogMCUnreal, Warning, TEXT("GUI: no skin %s"), *Skin); }
		if (F->W) F->T = Make(TEXT("face"), F->P, F->W, F->H, false, false);
		return *GSmoothFileCache.Add(Key, MoveTemp(F));
	}

	// An atlas sprite picture (AtlasSprite.java): pack override textures/<Name>.png first, else Content/MCUnreal/Textures/<Name>.png, the way MCItemIcon.cpp Image (:18-28) finds the block/item sprites; Name like "block/stone".
	FFile& StripFile(const FString& Name) // the whole picture of an animated sprite, every frame (block/fire_1)
	{
		const FString Key = TEXT("strip:") + Name;
		if (TUniquePtr<FFile>* F = GSmoothFileCache.Find(Key)) return **F;
		TUniquePtr<FFile> F = MakeUnique<FFile>(); TArray<uint8> Png;
		if (const FMCGPackTexture* OT = MCGMCPackTextureFind(TEXT("textures/") + Name + TEXT(".png"))) { F->W = OT->W; F->H = OT->H; F->P = OT->BGRA; }
		else if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Name + TEXT(".png"))) || !MCDecodePngToBGRA(Png, F->W, F->H, F->P)) F->W = F->H = 0;
		if (F->W) F->T = Make(TEXT("strip"), F->P, F->W, F->H, false, false);
		return *GSmoothFileCache.Add(Key, MoveTemp(F));
	}
	FFile& AtlasSpriteFile(const FString& Name)
	{
		const FString Key = TEXT("objsprite:") + Name;
		if (TUniquePtr<FFile>* F = GSmoothFileCache.Find(Key)) return **F;
		TUniquePtr<FFile> F = MakeUnique<FFile>(); TArray<uint8> Png;
		if (const FMCGPackTexture* OT = MCGMCPackTextureFind(TEXT("textures/") + Name + TEXT(".png"))) { F->W = OT->W; F->H = OT->H; F->P = OT->BGRA; }
		else if (!MCItemModels::SpritePicture(Name, F->W, F->H, F->P) && (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Name + TEXT(".png"))) || !MCDecodePngToBGRA(Png, F->W, F->H, F->P))) { F->W = F->H = 0; UE_LOG(LogMCUnreal, Warning, TEXT("GUI: no atlas sprite %s"), *Name); }
		if (F->W) F->T = Make(TEXT("objsprite"), F->P, F->W, F->H, false, false); // NEAREST: block sprites are pixel art (SmoothFile :57 reads the block atlas so)
		return *GSmoothFileCache.Add(Key, MoveTemp(F));
	}

	// ---- ObjectContents pictures: a sprite of any atlas (AtlasIds), as AtlasGlyphProvider.sourceForSprite finds it; an unknown one is the missing picture
	FFile& ChatSprite(const FString& AtlasId, const FString& Sprite)
	{
		FString At = AtlasId; At.RemoveFromStart(TEXT("minecraft:")); const FString Key = TEXT("obj:") + At + TEXT("|") + Sprite; if (TUniquePtr<FFile>* F = GSmoothFileCache.Find(Key)) return **F;
		TUniquePtr<FFile> F = MakeUnique<FFile>(); FString Ns = TEXT("minecraft"), P = Sprite; Sprite.Split(TEXT(":"), &Ns, &P); const FString Path = MCPackAtlas_Key(At, Sprite); const FMCGPackTexture* Pk = GMCServerPackTextures.Find(Path); FMCGPackTexture Own;
		const TCHAR* Of[][2] = { { TEXT("blocks"), TEXT("block/") }, { TEXT("blocks"), TEXT("entity/conduit/") }, { TEXT("blocks"), TEXT("entity/bell/bell_body") }, { TEXT("blocks"), TEXT("entity/enchantment/enchanting_table_book") }, { TEXT("items"), TEXT("item/") }, { TEXT("items"), TEXT("trims/items/") }, { TEXT("banner_patterns"), TEXT("entity/banner/") }, { TEXT("chests"), TEXT("entity/chest/") }, { TEXT("decorated_pot"), TEXT("entity/decorated_pot/") }, { TEXT("shield_patterns"), TEXT("entity/shield/") }, { TEXT("shulker_boxes"), TEXT("entity/shulker/") }, { TEXT("gui"), TEXT("") }, { TEXT("celestials"), TEXT("") }, { TEXT("map_decorations"), TEXT("") }, { TEXT("paintings"), TEXT("") }, { TEXT("particles"), TEXT("") } };
		bool bIn = false; for (const auto& O : Of) bIn |= At == O[0] && (!*O[1] || P.StartsWith(O[1])); // the source lists of the game's own atlases; a pack's additions are pictures of the pack
		const int32 Tile = At == TEXT("blocks") ? MCAtlas().Find(Ns == TEXT("minecraft") ? P : Ns + TEXT(":") + P) : INDEX_NONE;
		if (bIn && Tile >= 0) // with the frames of the block atlas
		{
			const auto& R = MCAtlas().Rects[Tile]; const auto& A = MCAtlas().Anims[Tile]; const TArray<uint8>& Px = MCAtlasPixels(); F->W = R.W; F->H = R.H; F->P.SetNumUninitialized(F->W * F->H * 4); for (int32 y = 0; y < F->H; ++y) FMemory::Memcpy(&F->P[y * F->W * 4], &Px[(((int64)R.Y + y) * MCAtlas().W + R.X) * 4], F->W * 4);
			F->S.W = F->W; F->S.H = F->H; F->S.FW = A.FrameCount > 1 ? A.FrameW : F->W; F->S.FH = A.FrameCount > 1 ? A.FrameH : F->H; if (A.FrameCount > 1) for (int32 i = 0; i < A.FrameCount; ++i) { const auto& Q = MCAtlas().Frames[A.FramesStart + i]; const int32 T = FMath::Max<int32>(1, Q.TimeOverride ? Q.TimeOverride : A.FrameTime); F->S.Frames.Add(FIntPoint(Q.StripIndex, T)); F->S.Ticks += T; }
		}
		else
		{
			if (Pk) { F->W = Pk->W; F->H = Pk->H; F->P = Pk->BGRA; } else if (bIn && MCPackVanilla_Picture(Path, Own)) { F->W = Own.W; F->H = Own.H; F->P = MoveTemp(Own.BGRA); } else { MCPack_MissingPicture(Own); F->W = F->H = 16; F->P = MoveTemp(Own.BGRA); }
			F->S.W = F->W; F->S.H = F->H; const FString* Meta = GMCServerPackMeta.Find(Path); if (Meta) ReadSprite(Meta, F->S); else { F->S.FW = F->W; F->S.FH = F->H; if (!Pk) if (const FSprite* O = OwnSprites.Find(P); O && At == TEXT("gui")) { F->S.FW = O->FW; F->S.FH = O->FH; F->S.Frames = O->Frames; F->S.Ticks = O->Ticks; } if (!Pk && At == TEXT("particles") && F->H > F->W) F->S.FH = F->W; }
		}
		F->T = Make(TEXT("objsprite"), F->P, F->W, F->H, false, false); return *GSmoothFileCache.Add(Key, MoveTemp(F)); // NEAREST like the atlases
	}

	// ---- blend modes that Slate has no element for
	struct FRawTex { UTexture2D* T = nullptr; int32 W = 1, H = 1; bool bSmooth = false; };
	enum class EBlend : uint8 { Invert, Darken, Add };
	struct FSpecial { FTextureResource* R; bool bSmooth; EBlend Blend; FLinearColor Color; float X, Y, W, H, U0, V0, U1, V1; }; // window units

	BEGIN_SHADER_PARAMETER_STRUCT(FMCGuiPassParameters, )
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	class FSpecialElement final : public ICustomSlateElement
	{
	public:
		TArray<FSpecial> Q; float PxPerUnit = 1;
		virtual void Draw_RenderThread(FRDGBuilder& GraphBuilder, const FDrawPassInputs& In) override
		{
			FMCGuiPassParameters* P = GraphBuilder.AllocParameters<FMCGuiPassParameters>(); P->RenderTargets[0] = FRenderTargetBinding(In.OutputTexture, ERenderTargetLoadAction::ELoad);
			const FIntPoint Size = In.OutputTexture->Desc.Extent; const FVector2f Off(In.ElementsOffset); const float K = PxPerUnit; const TArray<FSpecial> List = Q; // the graph runs later than this call
			GraphBuilder.AddPass(RDG_EVENT_NAME("MCGuiBlend"), P, ERDGPassFlags::Raster, [List, Size, Off, K](FRHICommandList& RHICmdList)
			{
				FGlobalShaderMap* Map = GetGlobalShaderMap(GMaxRHIFeatureLevel); TShaderMapRef<FScreenVS> VS(Map); TShaderMapRef<FScreenPS> PS(Map); IRendererModule* RM = &FModuleManager::GetModuleChecked<IRendererModule>("Renderer");
				RHICmdList.SetViewport(0, 0, 0, (float)Size.X, (float)Size.Y, 1);
				for (const FSpecial& S : List)
				{
					if (!S.R || !S.R->TextureRHI) continue;
					FGraphicsPipelineStateInitializer I; RHICmdList.ApplyCachedRenderTargets(I);
					I.BlendState = S.Blend == EBlend::Invert ? TStaticBlendState<CW_RGB, BO_Add, BF_InverseDestColor, BF_InverseSourceColor>::GetRHI()
						: S.Blend == EBlend::Darken ? TStaticBlendState<CW_RGB, BO_Add, BF_Zero, BF_InverseSourceColor>::GetRHI() : TStaticBlendState<CW_RGB, BO_Add, BF_ConstantBlendFactor, BF_One>::GetRHI();
					I.RasterizerState = TStaticRasterizerState<>::GetRHI(); I.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
					I.BoundShaderState.VertexDeclarationRHI = GFilterVertexDeclaration.VertexDeclarationRHI; I.BoundShaderState.VertexShaderRHI = VS.GetVertexShader(); I.BoundShaderState.PixelShaderRHI = PS.GetPixelShader(); I.PrimitiveType = PT_TriangleList;
					SetGraphicsPipelineState(RHICmdList, I, 0); RHICmdList.SetBlendFactor(S.Color);
					SetShaderParametersLegacyPS(RHICmdList, PS, S.bSmooth ? TStaticSamplerState<SF_Bilinear>::GetRHI() : TStaticSamplerState<SF_Point>::GetRHI(), S.R->TextureRHI.GetReference());
					RM->DrawRectangle(RHICmdList, S.X * K + Off.X, S.Y * K + Off.Y, S.W * K, S.H * K, S.U0, S.V0, S.U1 - S.U0, S.V1 - S.V0, Size, FIntPoint(1, 1), VS, EDRF_Default);
				}
			});
		}
	};

	TMap<FString, FRawTex> GRawTexCache; // Q265: namespace-scope, cleared by MCGui_ReloadPackTextures
	FRawTex& Raw(const FString& Id) // one sprite or texture without the sRGB decode, so that blending sees the file's bytes
	{
		if (FRawTex* R = GRawTexCache.Find(Id)) return *R; FRawTex R;
		if (const FSprite* S = Sprites.Find(Id)) { TArray<uint8> P; P.SetNum(S->W * S->H * 4); for (int32 y = 0; y < S->H; ++y) FMemory::Memcpy(&P[y * S->W * 4], &SheetPixels[((S->Y + y) * AW + S->X) * 4], S->W * 4); R.W = S->W; R.H = S->H; R.T = Make(TEXT("raw"), P, R.W, R.H, true, false); } // Q269: SheetPixels carries the pack overrides
		else { FFile& F = SmoothFile(Id); if (F.W) { R.W = F.W; R.H = F.H; R.bSmooth = true; R.T = Make(TEXT("raw"), F.P, F.W, F.H, true, true); } }
		return GRawTexCache.Add(Id, R);
	}

	// The sheet with the packs' pictures in their own size and with their own .mcmeta, below the generated rows: gui sprites, effect icons and the
	// single textures of Tools/build_gui_atlas.py. Without any the generated sheet is used again.
	FString SheetId(const FString& Key) // "assets/minecraft/textures/gui/sprites/x.png" -> "x", other namespaces "ns:x"; empty = not in the sheet
	{
		FString Ns, P; if (!Key.EndsWith(TEXT(".png")) || !Key.Mid(7).Split(TEXT("/"), &Ns, &P)) return FString(); const FString Pre = Ns == TEXT("minecraft") ? FString() : Ns + TEXT(":"); if (P.StartsWith(TEXT("textures/gui/sprites/"))) return Pre + P.Mid(21).LeftChop(4); if (P.StartsWith(TEXT("textures/mob_effect/"))) return Pre + P.Mid(9).LeftChop(4);
		return Pre.IsEmpty() && OwnSprites.Contains(P) ? P : FString();
	}
	void MCGui_ApplyPackSprites()
	{
		if (!bLoaded) return; if (Atlas != OwnAtlas) Drop(Atlas); Atlas = OwnAtlas; Sprites = OwnSprites; SheetPixels = Pixels; AW = OwnW; AH = OwnH; LerpSprites.Reset(); struct FNew { FString Id; const FMCGPackTexture* T; FMCGPackTexture Own; const FString* Meta; }; TArray<TUniquePtr<FNew>> New;
		for (const auto& E : GMCServerPackTextures) if (const FString Id = SheetId(E.Key); !Id.IsEmpty() && E.Value.W > 0) { auto N = MakeUnique<FNew>(); N->Id = Id; N->T = &E.Value; N->Meta = GMCServerPackMeta.Find(E.Key); New.Add(MoveTemp(N)); }
		for (const auto& E : GMCServerPackMeta) if (const FString Id = SheetId(E.Key); !Id.IsEmpty() && !GMCServerPackTextures.Contains(E.Key)) { auto N = MakeUnique<FNew>(); N->Id = Id; if (MCPackVanilla_Picture(E.Key, N->Own)) { N->T = &N->Own; N->Meta = &E.Value; New.Add(MoveTemp(N)); } } // only the .mcmeta of a picture is new
		New.RemoveAll([](const TUniquePtr<FNew>& N) { return N->Id.StartsWith(TEXT("textures/")) && TextureLook(N->Id).bBlur ? (Sprites.Remove(N->Id), true) : false; }); if (!New.Num()) return; // blurred ones are read with their own filter (SmoothFile)
		New.Sort([](const TUniquePtr<FNew>& A, const TUniquePtr<FNew>& B) { return A->T->H != B->T->H ? A->T->H > B->T->H : A->Id < B->Id; });
		for (int32 W = OwnW; ; W *= 2)
		{
			int32 X = 0, Y = OwnH + 1, Row = 0; bool bFits = true; TMap<FString, FSprite> Put; TArray<FLerpSprite> Lerp; const auto Place = [&](int32 PW, int32 PH) { if (X + PW + 1 > W) { X = 0; Y += Row + 1; Row = 0; } const FIntPoint At(X, Y); X += PW + 1; Row = FMath::Max(Row, PH); bFits &= PW < W; return At; };
			for (const auto& N : New) { FSprite S; S.W = N->T->W; S.H = N->T->H; const FIntPoint At = Place(S.W, S.H); S.X = At.X; S.Y = At.Y; if (ReadSprite(N->Meta, S)) { const FIntPoint L = Place(S.FW, S.FH); S.LX = L.X; S.LY = L.Y; Lerp.Add({ N->Id, L.X, L.Y }); } Put.Add(N->Id, S); }
			const int32 H = Y + Row; if ((!bFits || H > W * 2) && W < 16384) continue; if (!bFits || H > 16384) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: the gui pictures of this pack do not fit in one 16384 sheet; keeping the plain ones")); return; } // tried ever wider
			AW = W; AH = (int32)FMath::RoundUpToPowerOfTwo((uint32)H); SheetPixels.Reset(); SheetPixels.SetNumZeroed((int64)AW * AH * 4); for (int32 y = 0; y < OwnH; ++y) FMemory::Memcpy(&SheetPixels[(int64)y * AW * 4], &Pixels[(int64)y * OwnW * 4], OwnW * 4);
			X = 0; Y = OwnH + 1; Row = 0; for (const auto& N : New) { const FIntPoint At = Place(N->T->W, N->T->H); FSprite& S = Put[N->Id]; for (int32 y = 0; y < N->T->H; ++y) FMemory::Memcpy(&SheetPixels[(((int64)At.Y + y) * AW + At.X) * 4], &N->T->BGRA[(int64)y * N->T->W * 4], N->T->W * 4); if (S.LX >= 0) Place(S.FW, S.FH); }
			Atlas = Make(TEXT("mcguiatlas_packs"), SheetPixels, AW, AH, false, false); if (!Atlas) { Atlas = OwnAtlas; SheetPixels = Pixels; AW = OwnW; AH = OwnH; return; } Sprites.Append(Put); LerpSprites = Lerp; UE_LOG(LogMCUnreal, Log, TEXT("PACK: gui sheet %dx%d, %d pictures"), AW, AH, New.Num()); return;
		}
	}
	int32 SpriteFrame(const FSprite& S, double NowMs, int32* Next = nullptr, double* F = nullptr) // SpriteContents.AnimationState: the picture of this tick
	{
		int32 T = (int32)FMath::Fmod(NowMs / 50.0, (double)FMath::Max(1, S.Ticks)); for (int32 i = 0; i < S.Frames.Num(); ++i) { if (T < S.Frames[i].Y) { if (Next) *Next = S.Frames[(i + 1) % S.Frames.Num()].X; if (F) *F = (double)T / S.Frames[i].Y; return S.Frames[i].X; } T -= S.Frames[i].Y; } return 0;
	}
	void TickLerpSprites(double NowMs)
	{
		for (FLerpSprite& L : LerpSprites)
		{
			const int32 Tick = (int32)(FMath::FloorToInt64(NowMs / 50.0) & MAX_int32); const FSprite* S = Sprites.Find(L.Id); if (!S || L.Was == Tick) continue; L.Was = Tick; int32 B = 0; double K = 0; const int32 A = SpriteFrame(*S, NowMs, &B, &K), Cols = FMath::Max(1, S->W / S->FW); uint8* D = new uint8[S->FW * S->FH * 4];
			const auto Px = [S, Cols](int32 F, int32 x, int32 y) { return &SheetPixels[(((int64)S->Y + F / Cols * S->FH + y) * AW + S->X + F % Cols * S->FW + x) * 4]; };
			for (int32 y = 0; y < S->FH; ++y) for (int32 x = 0; x < S->FW; ++x) { const uint8* P = Px(A, x, y), * Q = Px(B, x, y); uint8* O = &D[(y * S->FW + x) * 4]; for (int32 c = 0; c < 4; ++c) O[c] = (uint8)FMath::RoundToInt32(FMath::Lerp((double)P[c], (double)Q[c], K)); }
			Atlas->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(L.X, L.Y, 0, 0, S->FW, S->FH), S->FW * 4, 4, D, [](uint8* Q, const FUpdateTextureRegion2D* R) { delete[] Q; delete R; });
		}
	}

	// Q318: unifont (UnihexProvider.java). Tools/build_unifont.py packs the game's hex files into Content/MCUnreal/Data/unifont.bin:
	// per code point the main glyph (first provider that is not filtered out: unifont.zip, then unifont_pua.zip, FontSet.selectProviders
	// FontSet.java:91-116) and the jp glyph ({"jp": true} filter, passes only with the japaneseGlyphVariants option, FontOption.java:34-42).
	struct FUniPix { uint8 L = 0, R = 0, W = 0; uint32 Rows[16] = {}; uint8 JL = 0, JR = 0, JW = 0; uint32 JRows[16] = {}; bool bJp = false; };
	struct FUniPage { UTexture2D* T = nullptr; TArray<uint8> Px; int32 X = 0, Y = 0; bool bWorld = false, bOwn = false; }; // 1024 x 1024 pages, cells 16 px high (the card); bWorld: the page is mirrored into the world texture "unifont<index>" (Q485c); bOwn: a page of one pack font (a bitmap page has the size of its picture), nothing else goes in
	TMap<uint32, FUniPix> UniMap; TMap<uint32, FGlyph> UniBaked; TArray<FUniPage> UniPages; bool UniTried = false;

	void UniLoad()
	{
		if (UniTried) return; UniTried = true;
		TArray<uint8> B;
		if (!FFileHelper::LoadFileToArray(B, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/unifont.bin"))) || B.Num() < 8 || FMemory::Memcmp(B.GetData(), "UNIF", 4))
		{ UE_LOG(LogMCUnreal, Warning, TEXT("GUI: cannot load unifont.bin (run Tools/build_unifont.py)")); return; }
		int32 O = 4; uint32 N = 0; FMemory::Memcpy(&N, &B[O], 4); O += 4;
		for (uint32 i = 0; i < N && O + 5 <= B.Num(); ++i)
		{
			uint32 Cp = 0; FMemory::Memcpy(&Cp, &B[O], 4); O += 4;
			const uint8 Flags = B[O++]; FUniPix P;
			if (Flags & 1)
			{
				if (O + 67 > B.Num()) break;
				P.L = B[O++]; P.R = B[O++]; P.W = B[O++];
				for (int32 r = 0; r < 16; ++r) { uint32 V = 0; FMemory::Memcpy(&V, &B[O], 4); O += 4; P.Rows[r] = V; }
			}
			if (Flags & 2)
			{
				if (O + 67 > B.Num()) break;
				P.JL = B[O++]; P.JR = B[O++]; P.JW = B[O++]; P.bJp = true;
				for (int32 r = 0; r < 16; ++r) { uint32 V = 0; FMemory::Memcpy(&V, &B[O], 4); O += 4; P.JRows[r] = V; }
			}
			UniMap.Add(Cp, MoveTemp(P));
		}
	}

	const FGlyph* UniFind(uint32 C) // the unifont glyph of the code point; its picture is packed into a page texture the first time the character is used
	{
		UniLoad();
		if (const FGlyph* G = UniBaked.Find(C)) return G;
		const FUniPix* P = UniMap.Find(C); if (!P) return nullptr;
		const bool bJp = GMCOptions.Get(TEXT("japaneseGlyphVariants")) != 0.0 && P->bJp; // the jp provider passes its filter only with the option (FontSet.selectProviders FontSet.java:95-99)
		const uint8 GL = bJp ? P->JL : P->L, GR = bJp ? P->JR : P->R, GW = bJp ? P->JW : P->W;
		if (GW == 0) return nullptr; // no provider has the glyph (a jp-only entry with the option off) -> Missing
		const uint32* Rows = bJp ? P->JRows : P->Rows;
		int32 At = -1;
		for (int32 i = 0; i < UniPages.Num(); ++i)
		{
			FUniPage& Pg = UniPages[i];
			if (Pg.bOwn || Pg.Y + 16 > 1024) continue; // page full
			if (Pg.X + GW > 1024) { Pg.X = 0; Pg.Y += 16; } // the next row of 16 px cells
			if (Pg.Y + 16 <= 1024 && Pg.X + GW <= 1024) { At = i; break; }
		}
		if (At < 0)
		{
			FUniPage Q; Q.Px.SetNumZeroed(1024 * 1024 * 4);
			const FString PN = FString::Printf(TEXT("unifont%d"), UniPages.Num());
			Q.T = Make(PN, Q.Px, 1024, 1024, false, false); if (!Q.T) return nullptr;
			UniPages.Add(MoveTemp(Q)); At = UniPages.Num() - 1;
		}
		FUniPage& Pg = UniPages[At];
		const int32 CX = Pg.X, CY = Pg.Y; Pg.X += GW;
		for (int32 r = 0; r < 16; ++r) // UnihexProvider.unpackBitsToBytes (:60-72): pixel x reads bit 31 - left - x, set = white opaque, clear = transparent
		{
			const uint32 Line = Rows[r];
			uint8* Dst = &Pg.Px[((CY + r) * 1024 + CX) * 4];
			for (int32 x = 0; x < GW; ++x)
			{
				const int32 Bit = 31 - GL - x; const bool bSet = Bit >= 0 && Bit < 32 && ((Line >> Bit) & 1u) != 0; // Java skips bits outside 0..31 (UnihexProvider.java:64-68)
				Dst[x * 4] = 255; Dst[x * 4 + 1] = 255; Dst[x * 4 + 2] = 255; Dst[x * 4 + 3] = bSet ? 255 : 0;
			}
		}
		uint8* D = new uint8[GW * 16 * 4];
		for (int32 r = 0; r < 16; ++r) FMemory::Memcpy(D + r * GW * 4, &Pg.Px[((CY + r) * 1024 + CX) * 4], GW * 4); // row by row: the page is 1024 wide
		Pg.T->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(CX, CY, 0, 0, GW, 16), GW * 4, 4, D, [](uint8* Src, const FUpdateTextureRegion2D* Reg) { delete[] Src; delete Reg; });
		if (!Pg.bWorld) // Q485c: mirror the page into the world texture "unifont<page>" so world text (signs, name tags, text displays) can draw it as a mesh key
		{
			Pg.bWorld = true;
			MCWorldTexture_Set(FString::Printf(TEXT("unifont%d"), At), 1024, 1024, TArray<FColor>((const FColor*)Pg.Px.GetData(), (SIZE_T)1024 * 1024)); // first pack of the page: the whole picture, the rest is transparent
		}
		else
		{
			TArray<uint8> Row; Row.SetNumUninitialized(GW * 16 * 4); // the page rows are 1024 wide, MCWorldTexture_Patch wants GW * 4 contiguous ones
			for (int32 r = 0; r < 16; ++r) FMemory::Memcpy(&Row[r * GW * 4], &Pg.Px[((CY + r) * 1024 + CX) * 4], GW * 4);
			MCWorldTexture_Patch(FString::Printf(TEXT("unifont%d"), At), CX, CY, GW, 16, Row.GetData());
		}
		FGlyph Q; Q.X = CX; Q.Y = CY; Q.W = GW; Q.H = 16; Q.Scale = 0.5f; Q.Ascent = 7.0f; // drawn at half size, oversample 2 (UnihexProvider.java:314-316); up = 7 - bearingTop = 0 (GlyphBitmap.java:24-26,36-38)
		Q.Advance = (float)(GW / 2) + 1.0f; // width() / 2 + 1 with Java int division (UnihexProvider.java:294-296)
		Q.Bold = 0.5f; Q.Shadow = 0.5f; // GlyphInfo.getBoldOffset / getShadowOffset of the unifont glyph (UnihexProvider.java:299-306)
		Q.Page = At;
		return &UniBaked.Add(C, MoveTemp(Q));
	}

	const FGlyph Missing{ -1, 0, 5, 8, 1, 7, 6 };

	// FontManager.fontSets: every font of the game and the packs, baked for the options of now (MCGui_ApplyPackFonts). The first three always have their place.
	TArray<FFont> FontSets; TArray<FString> FontKeys; TMap<FString, int32> FontIds; bool bFontUni = false, bFontJp = false;
	bool HasGlyph(const FFont& F, uint32 C) { return F.G.Contains(C) || (F.bUni && UniMap.Contains(C)); } // computeGlyphInfo: the first provider with the character wins

	// One provider of the final list with its filter merged over the source it came through: BuilderResult.mergeFilters
	// (FontManager.java:308-310) + FontOption.Filter.merge (FontOption.java:44-48) — the REFERENCING provider's filter
	// wins per option key; bits 1/2 uniform true/false, 4/8 jp true/false (FontOption.java:27-33).
	struct FMCGPackFontView { const FMCGPackFontProv* P = nullptr; uint8 Filter = 0; };

	// The provider list of one font id in draw order: the files of the later packs first (FontManager.apply
	// FontManager.java:211-212 reverses the resource stack, loadResourceStack :234-255 walks it in pack order),
	// the providers of one file in json order; a reference expands in place to the referenced font's list
	// (UnresolvedBuilderBundle.resolve, FontManager.java:397-410). A reference that is missing, failed to load, or
	// part of a loading cycle makes the referencing font resolve empty too (BuilderResult.resolve :296-303,
	// DependencySorter.java:21-48 skips the cyclic edge, the font then has no entry in the result map); diamonds
	// expand the target twice because every bundle expands its own dependencies (DependencySorter.java:46-47).
	// Stack = the font ids currently being resolved.
	bool CollectPackFontViews(const FString& Key, TArray<FMCGPackFontView>& Out, TArray<FString>& Stack)
	{
		const TArray<FMCGPackFontProv>* L = GMCServerPackFontJson.Find(Key); if (!L) return false; // not in the result map: missing or a failed provider load dropped the font id
		if (Stack.Contains(Key)) return false; // on the resolve stack: the cycle drops the font (DependencySorter.java:31-34 + BuilderResult.resolve :299-301 warn + empty)
		Stack.Add(Key);
		int32 MaxFile = -1; for (const FMCGPackFontProv& P : *L) MaxFile = FMath::Max(MaxFile, P.File);
		for (int32 F = MaxFile; F >= 0; --F) // the later packs' files come first
			for (const FMCGPackFontProv& P : *L)
				if (P.File == F)
				{
					if (P.Kind == 2)
					{
						TArray<FMCGPackFontView> Sub;
						if (!CollectPackFontViews(P.RefId, Sub, Stack)) return false; // the reference failed: the whole referencing font drops
						for (const FMCGPackFontView& V : Sub)
							Out.Add(FMCGPackFontView{ V.P, (uint8)(((P.Filter & 3) ? (P.Filter & 3) : (V.Filter & 3)) | ((P.Filter & 12) ? (P.Filter & 12) : (V.Filter & 12))) }); // merge: this (the referring provider) wins per key
					}
					else Out.Add(FMCGPackFontView{ &P, P.Filter }); // the provider branch keeps the bundle's own filter (BuilderResult.resolve :293-294)
				}
		Stack.Remove(Key); // popped after the expansion: another reference to the same font is a diamond, not a cycle
		return true;
	}

	// One bitmap provider baked into Out (BitmapProvider.load :128-170). The picture becomes a 1024x1024 page
	// like the unifont ones; the first provider with the code point wins (FontSet.computeGlyphInfo :133-154).
	void BakePackBitmap(FFont& Out, const FMCGPackFontProv& P)
	{
		FString NS = TEXT("minecraft"), Path = P.FileId; const int32 Bar = P.FileId.Find(TEXT(":"));
		if (Bar >= 0) { NS = P.FileId.Left(Bar); Path = P.FileId.Mid(Bar + 1); }
		const FString PicKey = TEXT("assets/") + NS + TEXT("/textures/") + Path; const FMCGPackTexture* OT = GMCServerPackTextures.Find(PicKey); FMCGPackTexture Own; if (!OT && MCPackVanilla_Picture(PicKey, Own)) OT = &Own; // file withPrefix("textures/") (:129), the extension is part of the id
		if (!OT || OT->W <= 0 || OT->H <= 0 || P.Chars.Num() == 0 || P.Chars[0].Num() == 0) return; // a missing picture or empty grid drops the file (FontManager.java:148-159 safeLoad)
		const int32 GW = OT->W / P.Chars[0].Num(), GH = OT->H / P.Chars.Num(); // Java int division (:135-136)
		if (GW <= 0 || GH <= 0) return;
		const float Scale = (float)P.Height / (float)GH; // pixelScale = (float)height / glyphHeight (:137)
		FUniPage Pg; Pg.bOwn = true; Pg.T = Make(FString::Printf(TEXT("packfont%d"), UniPages.Num()), OT->BGRA, OT->W, OT->H, false, false); if (!Pg.T) return; // the picture as it is
		const int32 PageAt = UniPages.Num(); UniPages.Add(MoveTemp(Pg));
		for (int32 SY = 0; SY < P.Chars.Num(); ++SY)
		{
			int32 SlotX = 0;
			for (const uint32 C : P.Chars[SY])
			{
				const int32 XS = SlotX++; if (C == 0) continue; // linePos++ runs even for the empty slots (:144-146)
				int32 AWid = -1;
				for (int32 w = GW - 1; w >= 0; --w) // getActualGlyphWidth (:172-186): the rightmost column with a non-zero pixel
				{
					const int32 XP = XS * GW + w; bool bAny = false;
					for (int32 y = 0; y < GH && !bAny; ++y) if (OT->BGRA[((SY * GH + y) * OT->W + XP) * 4 + 3] != 0) bAny = true; // getLuminanceOrAlpha = the alpha byte for RGBA (NativeImage.java:274-285)
					if (bAny) { AWid = w + 1; break; }
				}
				if (AWid < 0) AWid = 0; // the loop ends with width = -1 and returns width + 1 = 0 (:185)
				FGlyph Q; Q.X = XS * GW; Q.Y = SY * GH; Q.W = GW; Q.H = GH; Q.Scale = Scale; Q.Ascent = (float)P.Ascent; Q.Page = PageAt; // offsetX/offsetY = slotX*glyphWidth, slotY*glyphHeight, width/height = the cell, bearingTop = ascent (:150-158, :207-219)
				Q.Advance = (float)FMath::TruncToInt(0.5f + (float)AWid * Scale) + 1.0f; // (int)(0.5 + actualGlyphWidth * pixelScale) + 1 (:157); Java (int) truncates
				if (!HasGlyph(Out, C)) Out.G.Add(C, MoveTemp(Q)); // first provider wins per code point (FontSet.computeGlyphInfo :133-154); charMap.put warns on duplicates (:161-163)
			}
		}
	}

	// One space provider baked into Out: EmptyGlyph -> GlyphInfo.simple(advance), bold/shadow offset the default 1 (SpaceProvider.java:38-52, GlyphInfo.java:10-20).
	void BakePackSpace(FFont& Out, const FMCGPackFontProv& P)
	{
		for (const TPair<int32, float>& A : P.Advances)
		{
			if (HasGlyph(Out, (uint32)A.Key)) continue; // first provider wins per code point (FontSet.computeGlyphInfo :133-154)
			FGlyph Q; Q.X = 0; Q.Y = 0; Q.W = 0; Q.H = 0; Q.Scale = 1; Q.Ascent = 0; Q.Advance = A.Value; Q.Page = -1;
			Out.G.Add((uint32)A.Key, MoveTemp(Q));
		}
	}

	// Q437: unihex + ttf pack fonts (UnihexProvider.java, TrueTypeGlyphProvider.java). The glyph data of every
	// provider is loaded in MCGui_ApplyPackFonts; a provider that fails to load drops the whole font id
	// (FontManager.java:148-159 safeLoad -> :291-294 resolve -> :161-167 only present bundles are put).

	// Java Math.round(float) = (int)floor(a + 0.5f) (Math.java round), halves toward +inf.
	int32 MCGPackJavaRound(float F) { return (int32)FMath::FloorToFloat(F + 0.5f); }

	// Ordered central-directory walk of a zip — the MCGMCZip_Load algorithm (MCServerPacks.cpp:181-244) without its
	// assets/ filter: the nested unihex zips hold bare "*.hex" entries, the font json discovery filters assets/ itself.
	bool MCGPackUniZipLoad(const TArray<uint8>& Zip, TArray<TPair<FString, TArray<uint8>>>& Out)
	{
		Out.Empty();
		int32 Eocd = -1;
		for (int32 i = Zip.Num() - 22; i >= FMath::Max(0, Zip.Num() - 22 - 65536); --i)
			if (Zip[i] == 0x50 && Zip[i + 1] == 0x4b && Zip[i + 2] == 0x05 && Zip[i + 3] == 0x06) { Eocd = i; break; } // end of central directory back-scan (:183-186)
		if (Eocd < 0) return false;
		auto U16 = [&](const uint8* P) { return (int32)((int32)P[0] | ((int32)P[1] << 8)); };
		auto U32 = [&](const uint8* P) { return (int32)((int32)P[0] | ((int32)P[1] << 8) | ((int32)P[2] << 16) | ((uint32)P[3] << 24)); };
		const int32 Count = U16(&Zip[Eocd + 10]);
		int64 O = (uint32)U32(&Zip[Eocd + 16]);
		constexpr int64 MaxEntry = 64ll << 20, MaxTotal = 1024ll << 20; // the same limits as MCGMCZip_Load (:188-189)
		int64 Total = 0;
		for (int32 N = 0; N < Count && O + 46 <= Zip.Num(); ++N)
		{
			if (!(Zip[O] == 0x50 && Zip[O + 1] == 0x4b && Zip[O + 2] == 0x01 && Zip[O + 3] == 0x02)) break; // central directory header (:192-193)
			const int32 Method = U16(&Zip[O + 10]), CompSize = U32(&Zip[O + 20]), UncompSize = U32(&Zip[O + 24]), LocalOfs = U32(&Zip[O + 42]);
			const int32 NLen = U16(&Zip[O + 28]), ELen = U16(&Zip[O + 30]), CLen = U16(&Zip[O + 32]);
			if (O + 46 + NLen > Zip.Num()) break;
			FString Name = FString(FUTF8ToTCHAR((const ANSICHAR*)(Zip.GetData() + O + 46), NLen));
			O += 46 + NLen + ELen + CLen;
			if (Name.Contains(TEXT("..")) || Name.Contains(TEXT("\\")) || Name.StartsWith(TEXT("/")) || (Name.Len() >= 2 && Name[1] == TEXT(':'))) continue; // zip-slip guard (:200)
			if (Name.EndsWith(TEXT("/"))) continue; // directory entries hold no data
			if (LocalOfs < 0 || CompSize < 0 || UncompSize < 0 || UncompSize > MaxEntry || CompSize > MaxEntry || Total + FMath::Max((int64)UncompSize, (int64)CompSize) > MaxTotal) continue;
			if ((int64)LocalOfs + 30 > Zip.Num()) continue;
			if (!(Zip[LocalOfs] == 0x50 && Zip[LocalOfs + 1] == 0x4b && Zip[LocalOfs + 2] == 0x03 && Zip[LocalOfs + 3] == 0x04)) continue;
			const int32 LLen = U16(&Zip[LocalOfs + 26]), LELen = U16(&Zip[LocalOfs + 28]);
			const int64 DataOfs = (int64)LocalOfs + 30 + LLen + LELen; // the local header name/extra lengths move the data (:207-209)
			if (DataOfs + CompSize > Zip.Num()) continue;
			const uint8* Src = Zip.GetData() + DataOfs;
			Total += FMath::Max((int64)UncompSize, (int64)CompSize);
			if (Method == 0) Out.Add(TPair<FString, TArray<uint8>>(MoveTemp(Name), TArray<uint8>(Src, CompSize))); // stored (:212-214)
			else if (Method == 8)
			{
				TArray<uint8> Raw; Raw.SetNumUninitialized(UncompSize + 64);
				z_stream S{};
				S.next_in = const_cast<Bytef*>(Src); S.avail_in = (uInt)CompSize;
				S.next_out = Raw.GetData(); S.avail_out = (uInt)Raw.Num();
				bool bOk = false;
				if (inflateInit2(&S, -15) == Z_OK) { const int R = inflate(&S, Z_FINISH); bOk = R == Z_STREAM_END; Raw.SetNum((int32)S.total_out); inflateEnd(&S); } // deflate raw (:216-227)
				if (bOk) Out.Add(TPair<FString, TArray<uint8>>(MoveTemp(Name), MoveTemp(Raw)));
			}
		}
		return true;
	}

	// UnihexProvider.decodeHex (:126-146): 0-9 and A-F only, anything else throws (lowercase fails).
	bool MCGPackUniDecodeHex(uint8 B, int32& Out)
	{
		if (B >= 48 && B <= 57) { Out = B - 48; return true; }
		if (B >= 65 && B <= 70) { Out = B - 55; return true; }
		return false;
	}

	// UnihexProvider.copyUntil (:148-161): bytes up to (not including) the delimiter; false at EOF. The byte
	// position persists in Pos across calls (the caller never rewinds it).
	bool MCGPackUniCopyUntil(const TArray<uint8>& In, int32& Pos, int32 Delim, TArray<uint8>& Out)
	{
		while (Pos < In.Num())
		{
			const uint8 B = In[Pos++];
			if (B == (uint8)Delim) return true;
			Out.Add(B);
		}
		return false;
	}

	// UnihexProvider.readFromStream (:82-120): one hex entry into Bits; a bad line throws in Java, returns false here
	// so the provider load fails and the whole font id drops (FontManager.java:148-159).
	bool MCGPackUniReadEntry(const TArray<uint8>& In, TMap<int32, FMCGPackUniGlyph>& Bits)
	{
		TArray<uint8> Buffer; int32 Pos = 0;
		while (true)
		{
			const bool bFoundColon = MCGPackUniCopyUntil(In, Pos, 58, Buffer); // copyUntil(input, buffer, ':') (:87)
			const int32 DigitCount = Buffer.Num();
			if (DigitCount == 0 && !bFoundColon) return true; // clean EOF between entries (:89-91)
			if (!bFoundColon || (DigitCount != 4 && DigitCount != 5 && DigitCount != 6)) return false; // the code point digits must be 4, 5 or 6 (:93-95)
			int32 Codepoint = 0;
			for (int32 i = 0; i < DigitCount; ++i)
			{
				int32 D = 0;
				if (!MCGPackUniDecodeHex(Buffer[i], D)) return false; // decodeHex throws (:100)
				Codepoint = (Codepoint << 4) | D;
			}
			Buffer.Empty();
			MCGPackUniCopyUntil(In, Pos, 10, Buffer); // the '\n' delimiter copy result is ignored (:104)
			const int32 DataDigits = Buffer.Num();
			FMCGPackUniGlyph G; // the switch on the data digit count (:107-115) picks the contents class
			if (DataDigits == 32)
			{
				G.BitWidth = 8; // ByteContents (:163-187)
				for (int32 i = 0; i < 16; ++i)
				{
					int32 N1 = 0, N0 = 0;
					if (!MCGPackUniDecodeHex(Buffer[i * 2], N1) || !MCGPackUniDecodeHex(Buffer[i * 2 + 1], N0)) return false;
					G.Rows[i] = (uint32)((int32)(int8)((N1 << 4) | N0) << 24); // line(i) = contents[i] << 24 (:177-179), the byte is signed
				}
			}
			else if (DataDigits == 64)
			{
				G.BitWidth = 16; // ShortContents (:447-473)
				for (int32 i = 0; i < 16; ++i)
				{
					int32 N3 = 0, N2 = 0, N1 = 0, N0 = 0;
					if (!MCGPackUniDecodeHex(Buffer[i * 4], N3) || !MCGPackUniDecodeHex(Buffer[i * 4 + 1], N2) || !MCGPackUniDecodeHex(Buffer[i * 4 + 2], N1) || !MCGPackUniDecodeHex(Buffer[i * 4 + 3], N0)) return false;
					G.Rows[i] = (uint32)((int32)(int16)((N3 << 12) | (N2 << 8) | (N1 << 4) | N0) << 16); // line(i) = contents[i] << 16 (:464-466)
				}
			}
			else if (DataDigits == 96)
			{
				G.BitWidth = 24; // IntContents.read24 (:353-371)
				for (int32 i = 0; i < 16; ++i)
				{
					int32 N5 = 0, N4 = 0, N3 = 0, N2 = 0, N1 = 0, N0 = 0;
					if (!MCGPackUniDecodeHex(Buffer[i * 6], N5) || !MCGPackUniDecodeHex(Buffer[i * 6 + 1], N4) || !MCGPackUniDecodeHex(Buffer[i * 6 + 2], N3) || !MCGPackUniDecodeHex(Buffer[i * 6 + 3], N2) || !MCGPackUniDecodeHex(Buffer[i * 6 + 4], N1) || !MCGPackUniDecodeHex(Buffer[i * 6 + 5], N0)) return false;
					const int32 V = (N5 << 20) | (N4 << 16) | (N3 << 12) | (N2 << 8) | (N1 << 4) | N0; // positive, fits in 24 bits (:360)
					G.Rows[i] = (uint32)(V << 8); // content[i] = v << 8 (:364); the local mask in the Java is dead code
				}
			}
			else if (DataDigits == 128)
			{
				G.BitWidth = 32; // IntContents.read32 (:373-393)
				for (int32 i = 0; i < 16; ++i)
				{
					int32 N7 = 0, N6 = 0, N5 = 0, N4 = 0, N3 = 0, N2 = 0, N1 = 0, N0 = 0;
					if (!MCGPackUniDecodeHex(Buffer[i * 8], N7) || !MCGPackUniDecodeHex(Buffer[i * 8 + 1], N6) || !MCGPackUniDecodeHex(Buffer[i * 8 + 2], N5) || !MCGPackUniDecodeHex(Buffer[i * 8 + 3], N4) || !MCGPackUniDecodeHex(Buffer[i * 8 + 4], N3) || !MCGPackUniDecodeHex(Buffer[i * 8 + 5], N2) || !MCGPackUniDecodeHex(Buffer[i * 8 + 6], N1) || !MCGPackUniDecodeHex(Buffer[i * 8 + 7], N0)) return false;
					const int32 V = (N7 << 28) | (N6 << 24) | (N5 << 20) | (N4 << 16) | (N3 << 12) | (N2 << 8) | (N1 << 4) | N0; // the int can be negative (:380)
					G.Rows[i] = (uint32)V; // content[i] = v (:384)
				}
			}
			else return false; // unknown data length throws (:112-114)
			Bits.Add(Codepoint, G); // CodepointMap.put: a later line wins (:116, :223)
			Buffer.Empty(); // (:118)
		}
	}

	// LineData.calculateWidth (:411-425) + Dimensions.pack/left/right (:272-282): mask 0 -> (0, bitWidth),
	// else (numberOfLeadingZeros, 32 - numberOfTrailingZeros - 1); the packed dimensions come back as SIGNED bytes.
	void MCGPackUniCalculateWidth(FMCGPackUniGlyph& G)
	{
		uint32 Mask = 0; for (int32 i = 0; i < 16; ++i) Mask |= G.Rows[i]; // mask() (:401-409) ORs the already shifted line(i)
		int32 Left = 0, Right = 0;
		if (Mask == 0) { Left = 0; Right = G.BitWidth; } // (:413-416)
		else
		{
			Left = 0; while (Left < 32 && ((Mask >> (31 - Left)) & 1u) == 0) ++Left; // Integer.numberOfLeadingZeros (:418)
			int32 Ntz = 0; while (Ntz < 32 && ((Mask >> Ntz) & 1u) == 0) ++Ntz; // Integer.numberOfTrailingZeros (:419)
			Right = 32 - Ntz - 1;
		}
		const int32 Packed = ((Left & 0xFF) << 8) | (Right & 0xFF); // Dimensions.pack (:272-274)
		G.Left = (int32)(int8)(Packed >> 8); // Dimensions.left casts to byte (:276-278)
		G.Right = (int32)(int8)Packed; // Dimensions.right casts to byte (:280-282)
	}

	// Definition.loadData (:221-258): every ".hex" entry is read in zip order (later entries win per code point),
	// then the size_overrides in json order consume their ranges with the raw dimensions, then the remaining
	// code points get the calculated width.
	bool MCGPackUniLoadData(const TArray<TPair<FString, TArray<uint8>>>& Entries, const TArray<FMCGPackUniOverride>& Overrides, TMap<int32, FMCGPackUniGlyph>& Out)
	{
		Out.Empty();
		TMap<int32, FMCGPackUniGlyph> Bits;
		for (const TPair<FString, TArray<uint8>>& E : Entries)
			if (E.Key.EndsWith(TEXT(".hex")))
				if (!MCGPackUniReadEntry(E.Value, Bits)) return false; // readFromStream threw (:224-227)
		for (const FMCGPackUniOverride& O : Overrides)
			for (int32 C = O.From; C <= O.To; ++C) // (:242-247): from..to inclusive
				if (const FMCGPackUniGlyph* G = Bits.Find(C))
				{
					FMCGPackUniGlyph Q = *G; Bits.Remove(C); // bits.remove(c) consumes the entry (:243)
					Q.Left = O.Left; Q.Right = O.Right; // the raw dimensions from the json (:245)
					Out.Add(C, MoveTemp(Q));
				}
		for (const TPair<int32, FMCGPackUniGlyph>& E : Bits)
		{
			FMCGPackUniGlyph Q = E.Value; MCGPackUniCalculateWidth(Q); // (:250-255)
			Out.Add(E.Key, MoveTemp(Q));
		}
		return true;
	}

	// One unihex provider baked into Out. The glyph data was parsed at rebuild time (MCGui_ApplyPackFonts);
	// here every code point gets a 16 px cell in a unifont-style page like UniFind (:351-384), drawn white
	// with the bit as alpha (unpackBitsToBytes :60-72, upload isColored true :338-340).
	void BakePackUnihex(FFont& Out, const FMCGPackFontProv& P)
	{
		for (const TPair<int32, FMCGPackUniGlyph>& E : P.UniGlyphs)
		{
			const uint32 C = (uint32)E.Key;
			if (HasGlyph(Out, C)) continue; // the first provider with the code point wins (FontSet.computeGlyphInfo :133-154)
			const int32 GL = E.Value.Left, GW = E.Value.Right - E.Value.Left + 1; // Glyph.width() = right - left + 1 (:286-288)
			if (GW <= 0 || GW > 1024) continue; // defensive: a broken size_overrides pair would not fit a page
			int32 At = -1;
			for (int32 i = 0; i < UniPages.Num(); ++i)
			{
				FUniPage& Pg = UniPages[i];
				if (Pg.bOwn || Pg.Y + 16 > 1024) continue; // page full
				if (Pg.X + GW > 1024) { Pg.X = 0; Pg.Y += 16; } // wrap to the next row of 16 px cells (:355)
				if (Pg.Y + 16 <= 1024 && Pg.X + GW <= 1024) { At = i; break; }
			}
			if (At < 0)
			{
				FUniPage Q; Q.Px.SetNumZeroed(1024 * 1024 * 4);
				const FString PN = FString::Printf(TEXT("packunihex%d"), UniPages.Num());
				Q.T = Make(PN, Q.Px, 1024, 1024, false, false); if (!Q.T) return;
				UniPages.Add(MoveTemp(Q)); At = UniPages.Num() - 1;
			}
			FUniPage& Pg = UniPages[At];
			const int32 CX = Pg.X, CY = Pg.Y; Pg.X += GW;
			for (int32 r = 0; r < 16; ++r) // unpackBitsToBytes (:60-72): pixel x reads bit 31 - left - x, out of range = clear
			{
				const uint32 Line = E.Value.Rows[r];
				uint8* Dst = &Pg.Px[((CY + r) * 1024 + CX) * 4];
				for (int32 x = 0; x < GW; ++x)
				{
					const int32 Bit = 31 - GL - x;
					const bool bSet = Bit >= 0 && Bit < 32 && ((Line >> Bit) & 1u) != 0;
					Dst[x * 4] = 255; Dst[x * 4 + 1] = 255; Dst[x * 4 + 2] = 255; Dst[x * 4 + 3] = bSet ? 255 : 0; // -1 uploads as white opaque, 0 as clear (same as UniFind :374)
				}
			}
			uint8* D = new uint8[GW * 16 * 4];
			for (int32 r = 0; r < 16; ++r) FMemory::Memcpy(D + r * GW * 4, &Pg.Px[((CY + r) * 1024 + CX) * 4], GW * 4); // row by row: the page is 1024 wide
			Pg.T->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(CX, CY, 0, 0, GW, 16), GW * 4, 4, D, [](uint8* Src, const FUpdateTextureRegion2D* Reg) { delete[] Src; delete Reg; });
			FGlyph Q; Q.X = CX; Q.Y = CY; Q.W = GW; Q.H = 16; Q.Scale = 0.5f; Q.Ascent = 7.0f; // getOversample 2 (:314-316), pixel height 16 (:317), bearingTop default 7 -> up = 7 - 7 = 0 (GlyphBitmap.java:24-26,36-38)
			Q.Advance = (float)(GW / 2) + 1.0f; // getAdvance = width() / 2 + 1 with Java int division (:294-296)
			Q.Bold = 0.5f; Q.Shadow = 0.5f; // getBoldOffset / getShadowOffset (:299-306)
			Q.Page = At;
			Out.G.Add(C, MoveTemp(Q));
		}
	}

	// Q437: the ttf font file bytes keyed by lowercase "ns/path", refilled by every MCGui_ApplyPackFonts rebuild;
	// the face is re-created from these bytes per bake (Java keeps the face on the provider, TrueTypeGlyphProvider.java:49-62).
	TMap<FString, TArray<uint8>> GPackTtfFonts;

	// FreeTypeUtil.getLibrary (:15-27): FT_Init_FreeType once under a lock; a function-local static is enough here.
	FT_Library MCGPackTtfLib()
	{
		static FT_Library Lib = nullptr;
		if (!Lib) { if (FT_Init_FreeType(&Lib) != 0) return nullptr; }
		return Lib;
	}

	// String.codePoints() into the skip set (TrueTypeGlyphProvider.java:38-39); the MCGPackCodepoints replica of
	// MCServerPacks.cpp:260-272 (that one is static in the other translation unit, unity build would clash).
	template<typename TPointSink> // Out is either a TSet<uint32> (the ttf skip set) or a TArray<uint32> (the ordered code point lists); both take Add
	void MCGPackSkipCodepoints(const FString& S, TPointSink& Out)
	{
		for (int32 i = 0; i < S.Len(); ++i)
		{
			uint32 C = (uint32)(uint16)S[i];
			if (C >= 0xD800 && C < 0xDC00 && i + 1 < S.Len())
			{
				const uint32 D = (uint32)(uint16)S[i + 1];
				if (D >= 0xDC00 && D < 0xE000) { C = 0x10000 + ((C - 0xD800) << 10) + (D - 0xDC00); ++i; }
			}
			Out.Add(C);
		}
	}

	// One ttf provider baked into Out (TrueTypeGlyphProvider.java). pixelsPerEm = Math.round(size * oversample)
	// (:40), FT_Set_Pixel_Sizes result ignored (:41), the transform vector = shift * oversample in 26.6 fixed
	// (TrueTypeGlyphProvider.java:42-43, FreeTypeUtil.setVector :49-53), the iteration is FT_Get_First_Char/
	// FT_Get_Next_Char with (int) casts (:48-62), skipped code points never enter the glyph map (:57-59).
	void BakePackTtf(FFont& Out, const FMCGPackFontProv& P)
	{
		const TArray<uint8>* FB = GPackTtfFonts.Find(P.TtfFile); if (!FB) return;
		FT_Library Lib = MCGPackTtfLib(); if (!Lib) return;
		FT_Face Face = nullptr;
		if (FT_New_Memory_Face(Lib, FB->GetData(), (FT_Long)FB->Num(), 0, &Face) != 0) return; // (:60-61), validated at rebuild time
		const int32 PPE = MCGPackJavaRound(P.TtfSize * P.TtfOversample);
		FT_Set_Pixel_Sizes(Face, (FT_UInt)PPE, (FT_UInt)PPE); // the FT_Error is ignored like Java (:41)
		FT_Vector Vec; Vec.x = MCGPackJavaRound(P.TtfShiftX * P.TtfOversample * 64.0f); Vec.y = MCGPackJavaRound(-P.TtfShiftY * P.TtfOversample * 64.0f); // transformX/Y (:42-43), setVector rounds x * 64 (:50-51)
		FT_Set_Transform(Face, nullptr, &Vec); // (:46-47)
		TSet<uint32> Skip; MCGPackSkipCodepoints(P.TtfSkip, Skip);
		const float Scale = 1.0f / P.TtfOversample; // GlyphBitmap: pixelWidth/Height and the bearings are divided by getOversample (GlyphBitmap.java:20-30)
		// shelf packing into dedicated pages: the cells have the font's variable height, unlike the 16 px unifont rows
		int32 PageAt = -1, CX = 0, CY = 0, ShelfH = 0;
		auto NewPage = [&]() -> bool
		{
			FUniPage Q; Q.Px.SetNumZeroed(1024 * 1024 * 4);
			const FString PN = FString::Printf(TEXT("packttf%d"), UniPages.Num());
			Q.T = Make(PN, Q.Px, 1024, 1024, false, false); if (!Q.T) return false; Q.bOwn = true;
			UniPages.Add(MoveTemp(Q)); PageAt = UniPages.Num() - 1; CX = 0; CY = 0; ShelfH = 0;
			return true;
		};
		int32 Codepoint = 0; FT_UInt Index = 0;
		Codepoint = (int32)FT_Get_First_Char(Face, &Index); // (:49)
		while (true)
		{
			const FT_UInt GIndex = Index;
			if (GIndex == 0) break; // the iteration is done (:53-55)
			if (!Skip.Contains((uint32)Codepoint) && !HasGlyph(Out, (uint32)Codepoint)) // the skip set is checked at construction (:38-39, :57-59); first provider wins per code point (FontSet.computeGlyphInfo :133-154)
			{
				if (FT_Load_Glyph(Face, GIndex, MCFT_LOAD_METRICS) == 0) // loadGlyph loads metrics with 4194312 (:89-91); an error throws in Java, the glyph is skipped here
				{
					const float SA = (float)Face->glyph->advance.x / 64.0f; // FreeTypeUtil.x (:55-57): scaledAdvance (:99)
					const int32 BL = Face->glyph->bitmap_left, BT = Face->glyph->bitmap_top, GW = (int32)Face->glyph->bitmap.width, GH = (int32)Face->glyph->bitmap.rows; // (:100-104)
					if (GW > 0 && GH > 0 && GW <= 1024 && GH <= 1024)
					{
						if (PageAt < 0 && !NewPage()) break;
						if (CX + GW > 1024) { CX = 0; CY += ShelfH; ShelfH = 0; } // the next shelf
						if (CY + GH > 1024 && !NewPage()) break;
						const int32 PX = CX, PY = CY; CX += GW; ShelfH = FMath::Max(ShelfH, GH);
						if (FT_Load_Glyph(Face, GIndex, MCFT_LOAD_RENDER) == 0 && Face->glyph->bitmap.pixel_mode == 2 && (int32)Face->glyph->bitmap.width == GW && (int32)Face->glyph->bitmap.rows == GH) // NativeImage.copyFromFont (:335-358): re-load with FT_LOAD_RENDER, GRAY only, dims must match the image
						{
							FUniPage& Pg = UniPages[PageAt];
							const uint8* Src = Face->glyph->bitmap.buffer;
							for (int32 r = 0; r < GH; ++r) // Java copies width*rows contiguous bytes (:346-348), so the row stride is the width
							{
								uint8* Dst = &Pg.Px[((PY + r) * 1024 + PX) * 4];
								const uint8* Row = Src + (int64)r * GW;
								for (int32 x = 0; x < GW; ++x) { Dst[x * 4] = 255; Dst[x * 4 + 1] = 255; Dst[x * 4 + 2] = 255; Dst[x * 4 + 3] = Row[x]; } // LUMINANCE coverage -> white with the byte as alpha (isColored false, :180)
							}
							uint8* D = new uint8[GW * GH * 4];
							for (int32 r = 0; r < GH; ++r) FMemory::Memcpy(D + r * GW * 4, &Pg.Px[((PY + r) * 1024 + PX) * 4], GW * 4);
							Pg.T->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(PX, PY, 0, 0, GW, GH), GW * 4, 4, D, [](uint8* S, const FUpdateTextureRegion2D* R) { delete[] S; delete R; });
						}
						FGlyph Q; Q.X = PX; Q.Y = PY; Q.W = GW; Q.H = GH; Q.Scale = Scale; Q.Ascent = (float)BT * Scale; Q.Left = (float)BL * Scale; Q.Advance = SA * Scale; Q.Page = PageAt; // Glyph (:145-152): bearingTop/bearingLeft/advance over the oversample; bold/shadow default 1 (GlyphInfo.java:10-16)
						Out.G.Add((uint32)Codepoint, MoveTemp(Q));
					}
					else
					{
						FGlyph Q; Q.X = 0; Q.Y = 0; Q.W = 0; Q.H = 0; Q.Scale = 1; Q.Ascent = 0; Q.Advance = SA * Scale; Q.Page = -1; // an empty bitmap -> EmptyGlyph(scaledAdvance / oversample) (:107)
						Out.G.Add((uint32)Codepoint, MoveTemp(Q));
					}
				}
			}
			Codepoint = (int32)FT_Get_Next_Char(Face, (FT_ULong)Codepoint, &Index); // (:61), the (int) cast like Java
		}
		FT_Done_Face(Face); // the face dies with the provider (:73)
	}

	// The bitmap providers of the game's own font files, from the generated glyphs. A pack with another ascii.png, accented.png or nonlatin_european.png
	// changes them: the cells follow the size of the picture and the widths are measured again (BitmapProvider.load).
	void BakeOwnFont(FFont& Out, const FFont& Own)
	{
		for (const auto& E : Own.G)
		{
			if (E.Key == 0x20 || E.Key == 0x200C || HasGlyph(Out, E.Key)) continue; FGlyph Q = E.Value; // the space provider comes first in every font
			for (const TCHAR* N : { TEXT("textures/font/ascii.png"), TEXT("textures/font/accented.png"), TEXT("textures/font/nonlatin_european.png"), TEXT("textures/font/ascii_sga.png"), TEXT("textures/font/asciillager.png") })
			{
				const FSprite* A = OwnSprites.Find(N), * B = Sprites.Find(N); if (!A || !B || Q.X < A->X || Q.X >= A->X + A->W || Q.Y < A->Y || Q.Y >= A->Y + A->H) continue; if (A->X == B->X && A->Y == B->Y) break;
				const int32 Cols = A->W / Q.W, Rows = A->H / Q.H, CX = (Q.X - A->X) / Q.W, CY = (Q.Y - A->Y) / Q.H; const float High = Q.H * Q.Scale; Q.W = B->W / Cols; Q.H = B->H / Rows; if (Q.W <= 0 || Q.H <= 0) break; Q.X = B->X + CX * Q.W; Q.Y = B->Y + CY * Q.H; Q.Scale = High / Q.H;
				int32 Wide = 0; for (int32 x = Q.W - 1; x >= 0 && !Wide; --x) for (int32 y = 0; y < Q.H; ++y) if (SheetPixels[(((int64)Q.Y + y) * AW + Q.X + x) * 4 + 3]) { Wide = x + 1; break; } Q.Advance = (float)(FMath::TruncToInt(0.5f + Wide * Q.Scale) + 1); break;
			}
			Out.G.Add(E.Key, Q);
		}
	}

	// Bake one font id: walk its provider list in draw order, honour the merged filter of each view
	// (BuilderResult.mergeFilters FontManager.java:308-310), FontOption.Filter.apply FontOption.java:34-42 with
	// the options of FontManager.getFontOptions :188-199. A cycle or a missing/dead reference drops the whole font.
	void BakePackFont(FFont& Out, const FString& Key)
	{
		TArray<FMCGPackFontView> Provs; TArray<FString> Stack;
		if (!CollectPackFontViews(Key, Provs, Stack)) return; // the font resolves empty (FontManager.java:296-303, 400-404)
		const bool bUni = GMCOptions.Get(TEXT("forceUnicodeFont")) != 0.0, bJp = GMCOptions.Get(TEXT("japaneseGlyphVariants")) != 0.0;
		for (const FMCGPackFontView& V : Provs)
		{
			const FMCGPackFontProv& P = *V.P;
			if ((V.Filter & 1) && !bUni) continue; if ((V.Filter & 2) && bUni) continue;
			if ((V.Filter & 4) && !bJp) continue; if ((V.Filter & 8) && bJp) continue;
			if (P.Kind == 0) BakePackBitmap(Out, P);
			else if (P.Kind == 1) BakePackSpace(Out, P);
			else if (P.Kind == 3) BakePackTtf(Out, P);
			else if (P.Kind == 4) BakePackUnihex(Out, P); // Kind 2 reference already expanded above
			else if (P.Kind == 5) BakeOwnFont(Out, OwnFonts[P.Ascent]);
			else if (P.Kind == 6) { UniLoad(); Out.bUni = true; }
		}
		for (const TPair<uint32, FGlyph>& E : Out.G) Out.ByWidth.FindOrAdd(FMath::CeilToInt32(E.Value.Advance)).Add(E.Key); // FontSet.java:103-114 keys every provider glyph except MISSING by ceil(advance), empty W=0 ttf glyphs included
	}

	// Q437: the full provider codec of one font json — the MCGPackParseFontJson replica of MCServerPacks.cpp:278-347
	// (that one is static in the other translation unit and drops the unihex/ttf fields at :341-342) with the
	// unihex and ttf definitions parsed completely.
	bool MCGPackJsonParseIdentifier(const FString& In, FString& OutNs, FString& OutPath) // Identifier.parse (Identifier.java:44-46,60-73), the MCGPackParseIdentifier replica of MCServerPacks.cpp:407-414
	{
		const int32 Colon = In.Find(TEXT(":"));
		if (Colon >= 0) { OutPath = In.Mid(Colon + 1); OutNs = Colon == 0 ? TEXT("minecraft") : In.Left(Colon); }
		else { OutNs = TEXT("minecraft"); OutPath = In; }
		OutNs = OutNs.ToLower(); OutPath = OutPath.ToLower(); // Identifiers are lowercase (createUntrusted, Identifier.java:40-42)
		return !OutPath.IsEmpty();
	}

	bool MCGPackJsonParseFont(const TArray<uint8>& Json, TArray<FMCGPackFontProv>& Out)
	{
		const FString Text = FString::ConstructFromPtrSize((const UTF8CHAR*)Json.GetData(), Json.Num());
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return false;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Root->TryGetArrayField(TEXT("providers"), Arr)) return false; // fieldOf("providers") is required (FontDefinitionFile, FontManager.java:368-373)
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			if (V->Type != EJson::Object) return false;
			const TSharedPtr<FJsonObject>& O = V->AsObject();
			FString Type;
			if (!O->TryGetStringField(TEXT("type"), Type)) return false; // the dispatch needs the "type" key (GlyphProviderType.byName)
			FMCGPackFontProv P;
			const TSharedPtr<FJsonValue> Fv = O->TryGetField(TEXT("filter")); // optional, ALWAYS_PASS by default (GlyphProviderDefinition.java:24)
			if (Fv.IsValid())
			{
				if (Fv->Type != EJson::Object) return false;
				const TSharedPtr<FJsonObject>& FO = Fv->AsObject();
				bool bV = false;
				if (FO->TryGetBoolField(TEXT("uniform"), bV)) P.Filter |= bV ? 1 : 2; // the filter map keys "uniform"/"jp" (FontOption.java:27-33)
				if (FO->TryGetBoolField(TEXT("jp"), bV)) P.Filter |= bV ? 4 : 8;
			}
			if (Type == TEXT("bitmap"))
			{
				P.Kind = 0;
				if (!O->TryGetStringField(TEXT("file"), P.FileId)) return false; // fieldOf("file") (BitmapProvider.java:79)
				int32 H = 8; O->TryGetNumberField(TEXT("height"), H); P.Height = H; // optionalFieldOf("height", 8) (:80)
				double Ad = 0; if (!O->TryGetNumberField(TEXT("ascent"), Ad)) return false; P.Ascent = FMath::TruncToInt(Ad); // fieldOf("ascent") (:81), Codec.INT
				const TArray<TSharedPtr<FJsonValue>>* Chars = nullptr;
				if (!O->TryGetArrayField(TEXT("chars"), Chars)) return false; // fieldOf("chars") (:82)
				int32 RowW = -1;
				for (const TSharedPtr<FJsonValue>& CV : *Chars)
				{
					if (CV->Type != EJson::String) return false;
					TArray<uint32> Row; MCGPackSkipCodepoints(CV->AsString(), Row);
					if (RowW < 0) RowW = Row.Num(); else if (Row.Num() != RowW) return false; // validateDimensions: all rows the same length (:100-107)
					P.Chars.Add(MoveTemp(Row));
				}
				if (P.Chars.Num() == 0 || RowW == 0) return false; // validateDimensions: non-empty grid (:89-97)
				if (P.Ascent > P.Height) return false; // validate: ascent <= height (:112-116)
			}
			else if (Type == TEXT("space"))
			{
				P.Kind = 1;
				const TSharedPtr<FJsonObject>* AO = nullptr;
				if (!O->TryGetObjectField(TEXT("advances"), AO)) return false; // fieldOf("advances") (SpaceProvider.java:38)
				for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*AO)->Values)
				{
					TArray<uint32> Cps; MCGPackSkipCodepoints(KV.Key, Cps);
					if (Cps.Num() != 1) return false; // the keys are single code points (ExtraCodecs.CODEPOINT, ExtraCodecs.java:230-233)
					if (KV.Value->Type != EJson::Number) return false;
					P.Advances.Add((int32)Cps[0], (float)KV.Value->AsNumber());
				}
			}
			else if (Type == TEXT("reference"))
			{
				P.Kind = 2;
				FString NS, Path;
				if (!O->TryGetStringField(TEXT("id"), P.RefId) || !MCGPackJsonParseIdentifier(P.RefId, NS, Path)) return false; // fieldOf("id") (ProviderReferenceDefinition.java:10)
				P.RefId = NS + TEXT("/") + Path; // "ns/name" lowercase, the GMCServerPackFontJson key shape
			}
			else if (Type == TEXT("unihex"))
			{
				P.Kind = 4;
				FString HexS, NS, Path;
				if (!O->TryGetStringField(TEXT("hex_file"), HexS) || !MCGPackJsonParseIdentifier(HexS, NS, Path)) return false; // fieldOf("hex_file") Identifier.CODEC (UnihexProvider.java:190-192)
				P.HexFile = NS + TEXT("/") + Path; // the resource path ResourceManager.open searches (the zip holds assets/<ns>/<path>)
				const TArray<TSharedPtr<FJsonValue>>* Ovr = nullptr;
				if (O->TryGetArrayField(TEXT("size_overrides"), Ovr)) // optionalFieldOf("size_overrides", List.of()) (:193-194)
					for (const TSharedPtr<FJsonValue>& RV : *Ovr)
					{
						if (RV->Type != EJson::Object) return false;
						const TSharedPtr<FJsonObject>& RO = RV->AsObject();
						FMCGPackUniOverride O2;
						FString FromS, ToS;
						if (!RO->TryGetStringField(TEXT("from"), FromS) || !RO->TryGetStringField(TEXT("to"), ToS)) return false; // fieldOf from/to ExtraCodecs.CODEPOINT (:431-432)
						TArray<uint32> FromCps, ToCps; MCGPackSkipCodepoints(FromS, FromCps); MCGPackSkipCodepoints(ToS, ToCps);
						if (FromCps.Num() != 1 || ToCps.Num() != 1) return false; // CODEPOINT: exactly one code point or error (ExtraCodecs.java:230-233)
						O2.From = (int32)FromCps[0]; O2.To = (int32)ToCps[0];
						const TSharedPtr<FJsonObject>* DO = nullptr;
						if (!RO->TryGetObjectField(TEXT("dimensions"), DO)) return false; // Dimensions.MAP_CODEC fieldOf dimensions (:262-263, :433)
						double L = 0, R = 0;
						if (!(*DO)->TryGetNumberField(TEXT("left"), L) || !(*DO)->TryGetNumberField(TEXT("right"), R)) return false; // fieldOf left/right Codec.INT (:262-263)
						O2.Left = FMath::TruncToInt(L); O2.Right = FMath::TruncToInt(R);
						if (O2.From >= O2.To) return false; // validate: from >= to -> DataResult.error -> the whole file fails (UnihexProvider.java:437-439)
						P.UniOverrides.Add(O2);
					}
			}
			else if (Type == TEXT("ttf"))
			{
				P.Kind = 3;
				FString FileS, NS, Path;
				if (!O->TryGetStringField(TEXT("file"), FileS) || !MCGPackJsonParseIdentifier(FileS, NS, Path)) return false; // fieldOf("file") Identifier.CODEC (TrueTypeGlyphProviderDefinition.java:27)
				P.TtfFile = NS + TEXT("/") + Path; // load opens location.withPrefix("font/") (:50-51): the resource is assets/<ns>/font/<file>
				const TSharedPtr<FJsonValue> SV = O->TryGetField(TEXT("size")); // optionalFieldOf("size", 11.0F) Codec.FLOAT (:29); TryGetField returns the value by value
				if (SV.IsValid())
				{
					if (SV->Type != EJson::Number) return false;
					P.TtfSize = (float)SV->AsNumber();
				}
				const TSharedPtr<FJsonValue> OV = O->TryGetField(TEXT("oversample")); // optionalFieldOf("oversample", 1.0F) (:30)
				if (OV.IsValid())
				{
					if (OV->Type != EJson::Number) return false;
					P.TtfOversample = (float)OV->AsNumber();
				}
				const TArray<TSharedPtr<FJsonValue>>* Sh = nullptr;
				if (O->TryGetArrayField(TEXT("shift"), Sh)) // optionalFieldOf("shift", Shift.NONE) (:31); floatRange(-512,512).listOf() + fixedSize(2) (:82-90)
				{
					if (Sh->Num() != 2) return false; // Util.fixedSize(input, 2): exactly two numbers (:86)
					for (const TSharedPtr<FJsonValue>& EV : *Sh)
					{
						if (EV->Type != EJson::Number) return false;
						if (EV->AsNumber() < -512.0 || EV->AsNumber() > 512.0) return false; // Codec.floatRange(-512.0F, 512.0F) (:84)
					}
					P.TtfShiftX = (float)(*Sh)[0]->AsNumber(); P.TtfShiftY = (float)(*Sh)[1]->AsNumber(); // the Shift record holds FLOATS (:83)
				}
				const TSharedPtr<FJsonValue> Sk = O->TryGetField(TEXT("skip")); // optionalFieldOf("skip", "") (:32)
				if (Sk.IsValid())
				{
					if (Sk->Type == EJson::String) P.TtfSkip = Sk->AsString();
					else if (Sk->Type == EJson::Array) // SKIP_LIST_CODEC = withAlternative(STRING, STRING.listOf(), join "") (:25)
						for (const TSharedPtr<FJsonValue>& KV : Sk->AsArray())
						{
							if (KV->Type != EJson::String) return false;
							P.TtfSkip += KV->AsString(); // String.join("", list) (:25)
						}
					else return false;
				}
			}
			else return false; // no such provider name (GlyphProviderType.java:9-13)
			Out.Add(MoveTemp(P));
		}
		return true;
	}

	// One unihex/ttf provider loaded at rebuild time; false -> the whole font id drops (FontManager.java:148-159
	// safeLoad -> :291-294 resolve: a bundle with an empty provider resolves empty -> absent from the result map).
	bool MCGPackLoadFontProv(FMCGPackFontProv& P)
	{
		if (P.Kind == 4) // unihex: ResourceManager.open(hexFile) searches the resource stack, later packs first (UnihexProvider.java:215-219)
		{
			const int32 Slash = P.HexFile.Find(TEXT("/"));
			TArray<uint8> File; const TArray<uint8>* Bytes = &File;
			if (!MCPackRes_Get(P.HexFile.Left(Slash) + TEXT(":") + P.HexFile.Mid(Slash + 1), File)) return false; // open throws FileNotFoundException -> safeLoad empty (:216-218)
			TArray<TPair<FString, TArray<uint8>>> One; MCGPackUniZipLoad(*Bytes, One); // hex_file is a zip of .hex files (loadData :221-231 ZipInputStream); anything else holds no entry
			return MCGPackUniLoadData(One, P.UniOverrides, P.UniGlyphs);
		}
		if (P.Kind == 3) // ttf: open(location.withPrefix("font/")) (TrueTypeGlyphProviderDefinition.java:50-51)
		{
			const int32 Slash = P.TtfFile.Find(TEXT("/"));
			TArray<uint8> File; const TArray<uint8>* Bytes = &File;
			if (!MCPackRes_Get(P.TtfFile.Left(Slash) + TEXT(":font/") + P.TtfFile.Mid(Slash + 1), File)) return false;
			FT_Library Lib = MCGPackTtfLib(); if (!Lib) return false;
			FT_Face Face = nullptr;
			if (FT_New_Memory_Face(Lib, Bytes->GetData(), (FT_Long)Bytes->Num(), 0, &Face) != 0) return false; // assertError (:60-61)
			const char* Fmt = FT_Get_Font_Format(Face);
			const bool bOk = Fmt && FMemory::Memcmp(Fmt, "TrueType", 9) == 0 && FT_Select_Charmap(Face, (FT_Encoding)0x756E6963) == 0; // the format must equal "TrueType" exactly (9 bytes include the NUL), Java equals is case-sensitive (:62-65); FT_Select_Charmap(FT_ENCODING_UNICODE) assertError (:67)
			FT_Done_Face(Face); // the validation face dies here; the bake re-creates it from the cached bytes
			if (!bOk) return false;
			GPackTtfFonts.Add(P.TtfFile, *Bytes); // the bytes are cached for the bake, keyed like TtfFile
			return true;
		}
		return true; // bitmap/space/reference have no load step here (the bitmap picture is checked at bake time)
	}

	// FontSet.getGlyph: the font of the text and nothing else; a character no provider has, or a font nobody defines, is the missing box (AllMissingGlyphProvider, missingFontSet)
	const FGlyph& Find(uint8 Font, uint32 C)
	{
		if (!FontSets.IsValidIndex(Font)) return Missing; const FFont& F = FontSets[Font]; if (const FGlyph* G = F.G.Find(C)) return *G; if (F.bUni) if (const FGlyph* U = UniFind(C)) return *U; return Missing;
	}
	// FontSet.glyphsByWidth: all characters of the font by ceil(advance), unifont's included
	const TArray<uint32>& UniByWidth(int32 W)
	{
		static TMap<int32, TArray<uint32>> M; static int32 Jp = -1; if (Jp != (int32)bFontJp) { Jp = bFontJp; M.Reset(); for (const auto& E : UniMap) if (const uint8 GW = bFontJp && E.Value.bJp ? E.Value.JW : E.Value.W) M.FindOrAdd(GW / 2 + 1).Add(E.Key); }
		static const TArray<uint32> None; const TArray<uint32>* L = M.Find(W); return L ? *L : None;
	}
	const FGlyph& RandomGlyph(uint8 Font, int32 W) // getRandomGlyph
	{
		if (!FontSets.IsValidIndex(Font)) return Missing; const FFont& F = FontSets[Font]; const TArray<uint32>* A = F.ByWidth.Find(W); const int32 NA = A ? A->Num() : 0, NB = F.bUni ? UniByWidth(W).Num() : 0; if (NA + NB == 0) return Missing;
		for (int32 Try = 0; Try < 8; ++Try) { const int32 I = FMath::RandHelper(NA + NB); if (I < NA) return Find(Font, (*A)[I]); const uint32 C = UniByWidth(W)[I - NA]; if (!F.G.Contains(C)) return Find(Font, C); } return NA ? Find(Font, (*A)[0]) : Missing; // a unifont character the font has in another shape is not in the list
	}

	template <class F> void EachChar(const FString& S, F Fn) // Fn(code point, index); false stops
	{
		for (int32 i = 0; i < S.Len(); ++i) { uint32 C = (uint32)(uint16)S[i]; const int32 At = i; if (C >= 0xD800 && C < 0xDC00 && i + 1 < S.Len()) { const uint32 D = (uint32)(uint16)S[i + 1]; if (D >= 0xDC00 && D < 0xE000) { C = 0x10000 + ((C - 0xD800) << 10) + (D - 0xDC00); ++i; } } if (!Fn(C, At)) return; }
	}
	// Like EachChar but for the object encoding of MCRichText.cpp: '\uFFFC' (ObjectContents.PLACEHOLDER, ObjectContents.java:19) keeps its picture payload, up to the next '\uFFFC' or the run end, in the length; the payload chars are not yielded. Fn(index, length, code point); false stops.
	template <class F> void EachObjChar(const FString& S, F Fn)
	{
		const int32 N = S.Len(); int32 At = 0;
		while (At < N)
		{
			const uint32 C = (uint32)(uint16)S[At]; int32 Len = 1;
			if (C == 0xFFFC) { int32 J = At + 1; while (J < N && (uint32)(uint16)S[J] != 0xFFFC) ++J; Len = J - At; }
			else if (C >= 0xD800 && C < 0xDC00 && At + 1 < N) { const uint32 D = (uint32)(uint16)S[At + 1]; if (D >= 0xDC00 && D < 0xE000) Len = 2; }
			if (!Fn(At, Len, C)) return;
			At += Len;
		}
	}

	float MC_ObjectAdv(const FMCTextRun& R) { return 8.0f + (R.bBold ? 1.0f : 0.0f); } // the object glyph is 8 wide (AtlasGlyphProvider.java, PlayerGlyphProvider.java: width 8), bold offset 1 (GlyphInfo.java:10-16)
	float Advance(const FMCTextRun& R, uint32 C) { if (C == 0xFFFC) return MC_ObjectAdv(R); const FGlyph& G = Find(R.Font, C); return G.Advance + (R.bBold ? G.Bold : 0.0f); } // glyphInfo.getAdvance(bold) = getAdvance() + getBoldOffset() (GlyphInfo.java:6-8)

	struct FPainter
	{
		FSlateWindowElementList& Out; int32 Layer; float K; int32 GuiScale; double NowMs; float PxPerUnit;
		UTexture2D* Cur = nullptr; float CW = 1, CH = 1; TArray<FSlateVertex> V; TArray<SlateIndex> I; TArray<FSpecial> Sp;
		double OX = 0, OY = 0, SX = 1, SY = 1;
		bool bClip = false; double CX0 = 0, CY0 = 0, CX1 = 0, CY1 = 0; // scissor of the op being painted, in the op's local GUI pixels (enableScissor GGE:181-184)

		static FSlateResourceHandle Handle(UTexture2D* T)
		{
			TUniquePtr<FSlateBrush>& B = GuiBrushes.FindOrAdd(T);
			if (!B) { B = MakeUnique<FSlateBrush>(); B->SetResourceObject(T); B->ImageSize = FVector2f((float)T->GetSizeX(), (float)T->GetSizeY()); } return FSlateApplication::Get().GetRenderer()->GetResourceHandle(*B);
		}
		void Flush()
		{
			if (V.Num() && Cur) FSlateDrawElement::MakeCustomVerts(Out, ++Layer, Handle(Cur), V, I, nullptr, 0, 0);
			V.Reset(); I.Reset();
			if (Sp.Num())
			{
				static TArray<TSharedPtr<FSpecialElement, ESPMode::ThreadSafe>> Ring; static int32 At = 0; if (!Ring.Num()) Ring.SetNum(32); // Slate only keeps a weak pointer
				TSharedPtr<FSpecialElement, ESPMode::ThreadSafe> E = MakeShared<FSpecialElement, ESPMode::ThreadSafe>(); E->Q = MoveTemp(Sp); E->PxPerUnit = PxPerUnit; Ring[At++ % 32] = E; FSlateDrawElement::MakeCustom(Out, ++Layer, E); Sp.Reset();
			}
		}
		void Use(UTexture2D* T) { if (T == Cur && !Sp.Num()) return; Flush(); Cur = T; CW = (float)T->GetSizeX(); CH = (float)T->GetSizeY(); }
		double TurnC = 1.0, TurnS = 0.0; // turned text: every corner goes round the origin of the pose, so the letters lean with their line
		void Vert(double X, double Y, float U, float W, FColor C) { if (TurnS != 0.0) { const double X2 = TurnC * X - TurnS * Y; Y = TurnS * X + TurnC * Y; X = X2; } FSlateVertex& Q = V.AddZeroed_GetRef(); Q.TexCoords[0] = U; Q.TexCoords[1] = W; Q.TexCoords[2] = Q.TexCoords[3] = 1; Q.MaterialTexCoords = FVector2f(U, W); Q.Position = FVector2f((float)((OX + SX * X) * K), (float)((OY + SY * Y) * K)); Q.Color = C; Q.PixelSize[0] = Q.PixelSize[1] = 1; }
		void Tri6() { const SlateIndex B = (SlateIndex)(V.Num() - 4); I.Append({ B, (SlateIndex)(B + 1), (SlateIndex)(B + 2), B, (SlateIndex)(B + 2), (SlateIndex)(B + 3) }); }
		static FColor Col(int32 A) { return FColor((uint8)(A >> 16 & 255), (uint8)(A >> 8 & 255), (uint8)(A & 255), (uint8)((uint32)A >> 24)); }
		static FColor MixC(FColor A, FColor B, double T) { return FColor((uint8)FMath::Clamp((int32)(A.R + (B.R - A.R) * T), 0, 255), (uint8)FMath::Clamp((int32)(A.G + (B.G - A.G) * T), 0, 255), (uint8)FMath::Clamp((int32)(A.B + (B.B - A.B) * T), 0, 255), A.A); } // gradient colours interpolate along the cut (fillGradient runs top to bottom)
		// scissor: cut the local quad to the op's clip rect, nothing drawn outside (ScissorStack semantics, GGE:1486-1515)
		bool Cut(double X, double Y, double W, double H, double& NX, double& NY, double& NW, double& NH) const
		{
			if (!bClip) { NX = X; NY = Y; NW = W; NH = H; return true; }
			const double AX = FMath::Max(X, CX0), BX2 = FMath::Min(X + W, CX1), AY = FMath::Max(Y, CY0), BY2 = FMath::Min(Y + H, CY1); // intersection: max of lefts/tops, min of rights/bottoms (ScreenRectangle.java:68-74)
			if (BX2 <= AX || BY2 <= AY) return false;
			NX = AX; NY = AY; NW = BX2 - AX; NH = BY2 - AY; return true;
		}
		// source rectangle in texels of the current texture
		void Quad(double X, double Y, double W, double H, double U, double Vv, double UW, double VH, FColor C, FColor C2)
		{
			if (W == 0 || H == 0) return;
			double QX = X, QY = Y, QW = W, QH = H; if (!Cut(X, Y, W, H, QX, QY, QW, QH)) return; // scissor cut; with no clip the rect is unchanged
			const float E = 1.0f / 64;
			const double EU0 = U + (UW < 0 ? -E : E), EU1 = U + UW - (UW < 0 ? -E : E), EV0 = Vv + (VH < 0 ? -E : E), EV1 = Vv + VH - (VH < 0 ? -E : E);
			const float U0 = (float)(EU0 + (EU1 - EU0) * (QX - X) / W) / CW, U1 = (float)(EU0 + (EU1 - EU0) * (QX + QW - X) / W) / CW, V0 = (float)(EV0 + (EV1 - EV0) * (QY - Y) / H) / CH, V1 = (float)(EV0 + (EV1 - EV0) * (QY + QH - Y) / H) / CH; // texture coordinates follow the cut proportionally
			Vert(QX, QY, U0, V0, C); Vert(QX + QW, QY, U1, V0, C); Vert(QX + QW, QY + QH, U1, V1, C2); Vert(QX, QY + QH, U0, V1, C2); Tri6();
		}
		void Quad(double X, double Y, double W, double H, double U, double Vv, double UW, double VH, FColor C) { Quad(X, Y, W, H, U, Vv, UW, VH, C, C); }
		void White(double X, double Y, double W, double H, FColor C, FColor C2) { Use(Atlas); static const FIntPoint P = [] { const FSprite& S = OwnSprites.FindChecked(TEXT("#white")); return FIntPoint(S.X + 1, S.Y + 1); }(); Quad(X, Y, W, H, P.X, P.Y, 2, 2, C, C2); }

		FIntPoint Frame(const FSprite& S) const
		{
			if (!S.Frames.Num()) return FIntPoint(S.X, S.Y); if (S.LX >= 0) return FIntPoint(S.LX, S.LY); const int32 F = SpriteFrame(S, NowMs);
			const int32 Cols = FMath::Max(1, S.W / S.FW); return FIntPoint(S.X + F % Cols * S.FW, S.Y + F / Cols * S.FH);
		}
		void Special(const FString& Id, EBlend B, double X, double Y, double W, double H, double U0, double V0, double U1, double V1, int32 ARGB)
		{
			FRawTex& R = Raw(Id); if (!R.T || W <= 0 || H <= 0) return; if (V.Num()) Flush();
			double SX2 = X, SY2 = Y, SW2 = W, SH2 = H, SU0 = U0, SV0 = V0, SU1 = U1, SV1 = V1;
			if (bClip) { double CXa, CYa, CWa, CHa; if (!Cut(X, Y, W, H, CXa, CYa, CWa, CHa)) return; SU0 += (U1 - U0) * (CXa - X) / W; SU1 = U0 + (U1 - U0) * (CXa + CWa - X) / W; SV0 += (V1 - V0) * (CYa - Y) / H; SV1 = V0 + (V1 - V0) * (CYa + CHa - Y) / H; SX2 = CXa; SY2 = CYa; SW2 = CWa; SH2 = CHa; } // scissor cut, uvs follow proportionally
			Sp.Add({ R.T->GetResource(), R.bSmooth, B, FLinearColor((ARGB >> 16 & 255) / 255.0f, (ARGB >> 8 & 255) / 255.0f, (ARGB & 255) / 255.0f, 1), (float)((OX + SX * SX2) * K), (float)((OY + SY * SY2) * K), (float)(SW2 * SX * K), (float)(SH2 * SY * K), (float)SU0, (float)SV0, (float)SU1, (float)SV1 });
		}

		// blitSprite(pipeline, sprite, spriteWidth, spriteHeight, u, v, x, y, w, h)
		void Region(const FSprite& S, double SW, double SH, double U, double Vv, double X, double Y, double W, double H, FColor C) { if (W <= 0 || H <= 0) return; const FIntPoint F = Frame(S); Quad(X, Y, W, H, F.X + U / SW * S.FW, F.Y + Vv / SH * S.FH, W / SW * S.FW, H / SH * S.FH, C); }
		void Stretch(const FSprite& S, double SW, double SH, double X, double Y, double W, double H, double U, double Vv, double UW, double VH, FColor C) { if (W <= 0 || H <= 0) return; const FIntPoint F = Frame(S); Quad(X, Y, W, H, F.X + U / SW * S.FW, F.Y + Vv / SH * S.FH, UW / SW * S.FW, VH / SH * S.FH, C); }
		void Tile(const FSprite& S, double X, double Y, double W, double H, double U, double Vv, double TW, double TH, double SW, double SH, FColor C)
		{
			if (W <= 0 || H <= 0 || TW <= 0 || TH <= 0) return; for (double x = 0; x < W; x += TW) for (double y = 0; y < H; y += TH) Region(S, SW, SH, U, Vv, X + x, Y + y, FMath::Min(TW, W - x), FMath::Min(TH, H - y), C);
		}
		void Inner(const FSprite& S, double X, double Y, double W, double H, double U, double Vv, double TW, double TH, FColor C) { if (S.bStretch) Stretch(S, S.TW, S.TH, X, Y, W, H, U, Vv, TW, TH, C); else Tile(S, X, Y, W, H, U, Vv, TW, TH, S.TW, S.TH, C); }
		void Sprite(const FSprite& S, double X, double Y, double W, double H, FColor C)
		{
			if (S.Kind == 0) { Stretch(S, S.FW, S.FH, X, Y, W, H, 0, 0, S.FW, S.FH, C); return; }
			if (S.Kind == 1) { Tile(S, X, Y, W, H, 0, 0, S.TW, S.TH, S.TW, S.TH, C); return; }
			const int32 w = (int32)W, h = (int32)H, L = FMath::Min(S.L, w / 2), R = FMath::Min(S.R, w / 2), T = FMath::Min(S.T, h / 2), B = FMath::Min(S.B, h / 2), NW = S.TW, NH = S.TH;
			if (w == NW && h == NH) Region(S, NW, NH, 0, 0, X, Y, W, H, C);
			else if (h == NH) { Region(S, NW, NH, 0, 0, X, Y, L, H, C); Inner(S, X + L, Y, W - R - L, H, L, 0, NW - R - L, NH, C); Region(S, NW, NH, NW - R, 0, X + W - R, Y, R, H, C); }
			else if (w == NW) { Region(S, NW, NH, 0, 0, X, Y, W, T, C); Inner(S, X, Y + T, W, H - B - T, 0, T, NW, NH - B - T, C); Region(S, NW, NH, 0, NH - B, X, Y + H - B, W, B, C); }
			else
			{
				Region(S, NW, NH, 0, 0, X, Y, L, T, C); Inner(S, X + L, Y, W - R - L, T, L, 0, NW - R - L, T, C); Region(S, NW, NH, NW - R, 0, X + W - R, Y, R, T, C);
				Region(S, NW, NH, 0, NH - B, X, Y + H - B, L, B, C); Inner(S, X + L, Y + H - B, W - R - L, B, L, NH - B, NW - R - L, B, C); Region(S, NW, NH, NW - R, NH - B, X + W - R, Y + H - B, R, B, C);
				Inner(S, X, Y + T, L, H - B - T, 0, T, L, NH - B - T, C); Inner(S, X + L, Y + T, W - R - L, H - B - T, L, T, NW - R - L, NH - B - T, C); Inner(S, X + W - R, Y + T, R, H - B - T, NW - R, T, R, NH - B - T, C);
			}
		}

		void Glyph(const FGlyph& G, double X, double Y, bool bBold, bool bItalic, FColor C)
		{
			const double Ex = bBold ? 0.1 : 0.0;
			if (G.X < 0) { for (const FVector4d& R : { FVector4d(0, 0, 5, 1), FVector4d(0, 7, 5, 1), FVector4d(0, 1, 1, 6), FVector4d(4, 1, 1, 6) }) White(X + R.X, Y + R.Y, R.Z, R.W, C, C); return; } // SpecialGlyphs.MISSING
			const double Up = 7.0 - G.Ascent, Dn = Up + G.H * G.Scale, X0 = X + G.Left, X1 = X + G.Left + G.W * G.Scale, ShT = bItalic ? 1.0 - 0.25 * Up : 0.0, ShB = bItalic ? 1.0 - 0.25 * Dn : 0.0; const float E = 1.0f / 64; // X0/X1: BakedSheetGlyph.java:113-135 x0 = x + getLeft, x1 = x + getRight (FontTexture.java:51-78); getRight = getLeft + pixelWidth/oversample (GlyphBitmap.java:34-35) = Left + W*Scale
			const float U0 = (G.X + E) / CW, U1 = (G.X + G.W - E) / CW, V0 = (G.Y + E) / CH, V1 = (G.Y + G.H - E) / CH;
			if (!bClip) { Vert(X0 + ShT - Ex, Y + Up - Ex, U0, V0, C); Vert(X1 + ShT + Ex, Y + Up - Ex, U1, V0, C); Vert(X1 + ShB + Ex, Y + Dn + Ex, U1, V1, C); Vert(X0 + ShB - Ex, Y + Dn + Ex, U0, V1, C); Tri6(); return; }
			// scissor: cut the glyph quad (bounding rect of the italic skew) and move its texture coordinates to match
			const double QX = X0 + FMath::Min(ShT, ShB) - Ex, QW = X1 - X0 + FMath::Max(ShT, ShB) - FMath::Min(ShT, ShB) + 2 * Ex, QY = Y + Up - Ex, QH = Dn - Up + 2 * Ex;
			double GX2 = QX, GY2 = QY, GW2 = QW, GH2 = QH; if (!Cut(QX, QY, QW, QH, GX2, GY2, GW2, GH2)) return;
			const float AU0 = (float)(U0 + (U1 - U0) * (GX2 - QX) / QW), BU0 = (float)(U0 + (U1 - U0) * (GX2 + GW2 - QX) / QW), AV0 = (float)(V0 + (V1 - V0) * (GY2 - QY) / QH), BV1 = (float)(V0 + (V1 - V0) * (GY2 + GH2 - QY) / QH);
			Vert(GX2, GY2, AU0, AV0, C); Vert(GX2 + GW2, GY2, BU0, AV0, C); Vert(GX2 + GW2, GY2 + GH2, BU0, BV1, C); Vert(GX2, GY2 + GH2, AU0, BV1, C); Tri6();
		}
		void Text(const FMCGuiOp& O) // Font.PreparedTextBuilder
		{
			const uint32 Base = (uint32)O.Color; if (Base >> 24 == 0) return; Use(Atlas); double X = O.X; bool bFirst = true; struct FEffect { double X0, Y0, X1, Y1; FColor C, S; double Sh; bool bSh; }; TArray<FEffect, TInlineAllocator<8>> Fx; // Sh: the glyph shadowOffset (BakedSheetGlyph.renderEffect :149-158), bSh: hasShadow = shadowColor != 0 (:217-219)
			const double Ang = O.U * UE_DOUBLE_PI / 180.0; TGuardValue<double> KeepC(TurnC, FMath::Cos(Ang)), KeepS(TurnS, O.U != 0 ? FMath::Sin(Ang) : 0.0); TGuardValue<bool> KeepClip(bClip, bClip && O.U == 0); // turned text: U carries the angle in degrees (MCGui_Splash), glyphs rotate about the op origin like PoseStack.rotate (TitleScreen.renderSplash)
			// per-run colours, computed once for the whole line (Font.PreparedTextBuilder.accept, Font.java:270-280)
			TArray<FColor> RunC, RunS; TArray<bool> RunSh;
			for (const FMCTextRun& R : O.Text)
			{
				const uint32 RGB = R.bHasColor ? (uint32)R.Color & 0xFFFFFF : Base & 0xFFFFFF; const FColor C = Col((int32)((Base & 0xFF000000) | RGB));
				// Font.getShadowColor (Font.java:345-353): a style shadow_color scales with the text alpha (as8BitChannel = Mth.floor) and is drawn even with drawShadow off;
				// else the default is the text colour scaled 0.25 keeping the text alpha only when drawShadow, otherwise the shadow is 0 (BakedSheetGlyph.java:269-271).
				FColor S; bool bRunSh = false;
				if (R.bHasShadowColor) { const float TA = (float)C.A / 255.0f, SAA = (float)((uint32)R.ShadowColor >> 24) / 255.0f; S = TA != 1.0f ? Col((int32)((FMath::FloorToInt(TA * SAA * 255.0f) << 24) | (R.ShadowColor & 0xFFFFFF))) : Col(R.ShadowColor); bRunSh = true; }
				else if (O.bShadow) { S = FColor((uint8)(C.R * 0.25f), (uint8)(C.G * 0.25f), (uint8)(C.B * 0.25f), C.A); bRunSh = true; }
				RunC.Add(C); RunS.Add(S); RunSh.Add(bRunSh);
			}
			// FormattedBidiReorder.reorder: the whole line is joined and put in the order it is drawn, each character keeps the style at its place in the written text
			struct FLineCh { uint32 C; int32 Run, At; };
			TArray<FLineCh, TInlineAllocator<128>> Line; bool bBidi = false; for (const FMCTextRun& R : O.Text) bBidi |= !O.bLogical && MCText_NeedsBidi(R.Text);
			if (!bBidi) { for (int32 r = 0; r < O.Text.Num(); ++r) EachObjChar(O.Text[r].Text, [&](int32 At, int32, uint32 C) { Line.Add({ C, r, At }); return true; }); }
			else
			{
				FString Joined; TArray<int32> Own, ObjAt; for (int32 r = 0; r < O.Text.Num(); ++r) EachObjChar(O.Text[r].Text, [&](int32 At, int32 Len, uint32) { Joined += O.Text[r].Text.Mid(At, Len); while (Own.Num() < Joined.Len()) { Own.Add(r); ObjAt.Add(At); } return true; });
				MCText_VisualOrder(Joined, [&](uint32 C, int32 At) { const int32 Q = FMath::Min(At, Own.Num() - 1); Line.Add({ C, Own[Q], ObjAt[Q] }); });
			}
			for (const FLineCh& LC : Line)
			{
				const FMCTextRun& R = O.Text[LC.Run]; const FColor C = RunC[LC.Run], S = RunS[LC.Run]; const bool bRunSh = RunSh[LC.Run];
				const double GX = X, GY = O.Y;
				if (LC.C == 0xFFFC)
				{
					// ObjectContents.PLACEHOLDER (ObjectContents.java:19): the picture rides after the char, "\uFFFCA|<atlas>|<sprite>" or "\uFFFCP|<uuid hex>|<hat>" (MCRichText.cpp).
					const int32 RN = R.Text.Len(); int32 PJ = LC.At + 1; while (PJ < RN && R.Text[PJ] != (TCHAR)0xFFFC) ++PJ;
					const FString Payload = R.Text.Mid(LC.At + 1, PJ - LC.At - 1);
					const float Adv = MC_ObjectAdv(R);
					const double OY2 = GY - 1.0; // PlainTextRenderable: width 8, height 8, ascent 8, top = y + 7 - ascent (AtlasGlyphProvider.java, PlayerGlyphProvider.java)
					auto DrawObj = [&](UTexture2D* Tex, double U, double V, double UW, double VH)
					{
						if (!Tex) return; Use(Tex);
						if (bRunSh) Quad(GX + 1, OY2 + 1, 8, 8, U, V, UW, VH, S); // BakedSheetGlyph.renderChar :85-87: the object glyph shadow when shadowColor != 0, shadowOffset 1 (GlyphInfo.java:10-16)
						Quad(GX, OY2, 8, 8, U, V, UW, VH, C); if (R.bBold) Quad(GX + 1, OY2, 8, 8, U, V, UW, VH, C); // BakedSheetGlyph.renderChar :85-110
					};
					if (Payload.StartsWith(TEXT("P|")))
					{
						// PlayerSprite: the face or the hat layer, the 8x8 quads of the 64x64 skin (PlayerGlyphProvider.java; the same uvs as the head:/hat: Texture op below).
						const FString Rest = Payload.Mid(2); int32 Bar = INDEX_NONE; Rest.FindChar(TEXT('|'), Bar);
						const FString Uuid = Bar == INDEX_NONE ? Rest : Rest.Left(Bar);
						const bool bHat = Bar != INDEX_NONE && Rest.Mid(Bar + 1) == TEXT("1");
						FFile& F = SkinFile(TEXT("head:") + Uuid); // SkinFile loads the default skin of the uuid (MCEntity_DefaultSkin, :64-73)
						if (F.T) { DrawObj(F.T, 8.0, 8.0, 8.0, 8.0); if (bHat) DrawObj(F.T, 40.0, 8.0, 8.0, 8.0); } // the face, and the hat over it
					}
					else if (Payload.StartsWith(TEXT("A|")))
					{
						// AtlasSprite: the sprite stretched to 8x8, with its animation (AtlasGlyphProvider.java)
						FString AtlasName, Sprite; if (!Payload.Mid(2).Split(TEXT("|"), &AtlasName, &Sprite)) AtlasName = Payload.Mid(2); FFile& Spr = ChatSprite(AtlasName, Sprite); const FIntPoint Fr = Frame(Spr.S); DrawObj(Spr.T, Fr.X, Fr.Y, Spr.S.FW, Spr.S.FH);
					}
					const double E0 = bFirst ? X - 1 : X; bFirst = false;
					if (R.bStrikethrough) Fx.Add({ E0, O.Y + 3.5, X + Adv, O.Y + 4.5, C, S, 1.0, bRunSh }); if (R.bUnderlined) Fx.Add({ E0, O.Y + 8, X + Adv, O.Y + 9, C, S, 1.0, bRunSh }); // Font.java:288-297: the object effect shadow offset is its shadowOffset 1 (GlyphInfo.java:14)
					X += Adv;
					continue;
				}
				const FGlyph* G = &Find(R.Font, LC.C);
				if (R.bObfuscated && LC.C != ' ') // Font.getGlyph (Font.java:86-95): codepoint != 32 -> the style's font source getRandomGlyph(random, Mth.ceil(getAdvance(false)))
				{
					const int32 TW = FMath::CeilToInt32(G->Advance);
					G = &RandomGlyph(R.Font, TW);
				}
				const float Adv = G->Advance + (R.bBold ? G->Bold : 0.0f); // glyphInfo.getAdvance(bold) (Font.java:276, GlyphInfo.java:6-8)
				if (G->W > 0)
				{
					Use(G->Page >= 0 ? UniPages[G->Page].T : Atlas); // unifont glyphs live in their own page textures; Use(Atlas) is a no-op for the bitmap font so its text looks exactly as before
					if (bRunSh) { Glyph(*G, GX + G->Shadow, GY + G->Shadow, R.bBold, R.bItalic, S); if (R.bBold) Glyph(*G, GX + G->Bold + G->Shadow, GY + G->Shadow, true, R.bItalic, S); } // BakedSheetGlyph.renderChar :85-101: the shadow copies when shadowColor != 0, offset by the glyph shadowOffset (0.5 for unifont)
					Glyph(*G, GX, GY, R.bBold, R.bItalic, C); if (R.bBold) Glyph(*G, GX + G->Bold, GY, true, R.bItalic, C); // :107-110
				}
				const double E0 = bFirst ? X - 1 : X; bFirst = false;
				if (R.bStrikethrough) Fx.Add({ E0, O.Y + 3.5, X + Adv, O.Y + 4.5, C, S, G->Shadow, bRunSh }); if (R.bUnderlined) Fx.Add({ E0, O.Y + 8, X + Adv, O.Y + 9, C, S, G->Shadow, bRunSh }); // Font.java:278,288-297: the effect shadow offset is the glyph's shadowOffset (0.5 for unifont, UnihexProvider.java:299-306)
				X += Adv;
			}
			for (const FEffect& E : Fx) { if (E.bSh) White(E.X0 + E.Sh, E.Y0 + E.Sh, E.X1 - E.X0, E.Y1 - E.Y0, E.S, E.S); White(E.X0, E.Y0, E.X1 - E.X0, E.Y1 - E.Y0, E.C, E.C); } // BakedSheetGlyph.renderEffect :149-158: the shadow copy first at shadowOffset when shadowColor != 0 (:217-219)
		}

		// Q502: the GUI SPECIAL glint (compass, recovery_compass, lodestone_compass, clock -- CuboidItemModelWrapper.java:124-126
		// hasSpecialAnimatedTexture = ItemTags.COMPASSES || Items.CLOCK). foilDecalPose is scaled 0.5 in the GUI
		// (ItemFeatureRenderer.java:18 SPECIAL_FOIL_UI_SCALE, :73-82 computeFoilDecalPose) and the texture scale is 1/128 (:20
		// SPECIAL_FOIL_TEXTURE_SCALE), so uv3 = -world.xy / 128 with world = q / 0.5 = 2q, q the raw BakedQuad position in the
		// 0..16 element space (DumpItems.java:36 dumps raw q.position(i), the compass cube spans [0,16]): world over [0,32],
		// |uv3| <= 32/128 = 0.25. The six face maps are the GItemGlintPass Sheet lambda in MCItemModels.cpp (Q502);
		// a flat GUI-facing item shows one face, so the picture is baked over the whole uv3 range and stretched over the icon.
		// Mask = the item sprite's alpha (ALPHA_CUTOUT 0.1, MCItemModels.cpp:170), colour = enchanted_glint_item.png with
		// GLINT_TEXTURING scale 8, rotateZ(pi/18), translation(-o0, o1) (TextureTransform.java:13,:35-36), (strength * glint)^2
		// (MCItemIcon.cpp:96-110), 64 x 64 like the world bake. Rows top-down, row 0 at V = 1/64 as the world pass's top row
		// (MCModelDraw.cpp:70 stores Px row H-1 at v=1). Added over the icon with EBlend::Add (ItemFeatureRenderer.java:43-55
		// SPECIAL -> itemGlintSpecial, the icon's standard DrawFoil glint is skipped for these items in Op below).
		void GuiSpecialGlint(int32 ItemId, double X, double Y, double W, double H)
		{
			if (W <= 0 || H <= 0) return;
			FString Name = MCItemModels::NameOf(ItemId); Name.RemoveFromStart(TEXT("minecraft:"));
			if (Name != TEXT("compass") && Name != TEXT("recovery_compass") && Name != TEXT("lodestone_compass") && Name != TEXT("clock")) return; // CuboidItemModelWrapper.java:124-126
			static TMap<FString, FRawTex> Cache; static TMap<FString, uint64> Stamps; const uint64 Now = GFrameCounter; // the picture scrolls with time, so it rebakes at most once per frame like the world pass (MCItemModels.cpp GItemGlintPass)
			if (!Cache.Contains(Name) || Stamps.FindRef(Name) != Now)
			{
				Stamps.Add(Name, Now);
				int32 SW = 0, SH = 0; TArray<uint8> SP; if (!MCItemModels::SpritePicture(TEXT("item/") + Name, SW, SH, SP)) return; // the item's own texture, textures/item/<name>.png, the mask source
				static TArray<uint8> GP; static int32 GW = 0, GH = 0, TG = -1; // textures/misc/enchanted_glint_item.png
				if (TG != MCPacks_Version()) { TG = MCPacks_Version(); const FFile& Gl = SmoothFile(TEXT("textures/misc/enchanted_glint_item.png")); GP = Gl.P; GW = Gl.W; GH = Gl.H; }
				const int32 TS = 64; TArray<uint8> Px; Px.SetNumUninitialized(TS * TS * 4);
				const double Strength = GMCOptions.Get(TEXT("glintStrength"));
				FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000.0), O);
				const double Cs = FMath::Cos(UE_DOUBLE_PI / 18.0), Sn = FMath::Sin(UE_DOUBLE_PI / 18.0);
				for (int32 y = 0; y < TS; ++y) for (int32 x = 0; x < TS; ++x)
				{
					const double TU = (x + 0.5) / TS / 64.0, TV = -(1.0 - (y + 0.5) / TS) / 64.0; // uv3 of the front face = (x, -y) / 128 with world = q / 0.5; q runs 0..1 (FaceBakery.java:133 divides by 16)
					uint8* D = &Px[(y * TS + x) * 4];
					const int32 MX = FMath::Clamp((int32)((x + 0.5) / TS * SW), 0, FMath::Max(0, SW - 1)), MY = FMath::Clamp((int32)((y + 0.5) / TS * SH), 0, FMath::Max(0, SH - 1)); // the picture covers the sprite once
					if (!SW || !SH || SP[(MY * SW + MX) * 4 + 3] < 26) { D[0] = D[1] = D[2] = 0; D[3] = 255; continue; } // mask: sprite alpha < ALPHA_CUTOUT 0.1 -> black, as MCItemModels.cpp:170
					if (!GW || !GH) { D[0] = D[1] = D[2] = 255; D[3] = 255; continue; }
					const double GU = TU * 8.0 * Cs - TV * 8.0 * Sn - O.O0, GV = TU * 8.0 * Sn + TV * 8.0 * Cs + O.O1; // GLINT_TEXTURING scale 8, rotateZ(pi/18), translation(-o0, o1) (TextureTransform.java:13,:35-36)
					const double FX = GU * GW - 0.5, FY = GV * GH - 0.5; const int32 IX = FMath::FloorToInt32(FX), IY = FMath::FloorToInt32(FY); const double AX = FX - IX, AY = FY - IY; // "blur": linear between texels, the picture wraps (MCItemModels.cpp:172-173)
					auto At = [](int32 X2, int32 Y2) { return &GP[((((Y2 % GH) + GH) % GH) * GW + ((X2 % GW) + GW) % GW) * 4]; }; // statics need no capture
					const uint8* P00 = At(IX, IY), * P10 = At(IX + 1, IY), * P01 = At(IX, IY + 1), * P11 = At(IX + 1, IY + 1);
					for (int32 c = 0; c < 3; ++c) { const int32 k = 2 - c; const double S = ((P00[k] * (1 - AX) + P10[k] * AX) * (1 - AY) + (P01[k] * (1 - AX) + P11[k] * AX) * AY) / 255.0; D[c] = (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(S * Strength) * 255.0), 0, 255); } // (strength * glint)^2
					D[3] = 255;
				}
				if (const FRawTex* Old = Cache.Find(Name)) Drop(Old->T); FRawTex R; R.T = Make(TEXT("raw"), MoveTemp(Px), TS, TS, true, false); R.W = TS; R.H = TS; R.bSmooth = false; Cache.Add(Name, R); // the glint picture is sampled by hand above, so the texture itself stays point-sampled
			}
			const FRawTex& R = Cache.FindChecked(Name); if (!R.T) return;
			GRawTexCache.Add(TEXT("glintgui/") + Name, R); // Special() resolves ids through Raw()'s cache (:211-217)
			Special(TEXT("glintgui/") + Name, EBlend::Add, X, Y, W, H, 0, 0, 1, 1, 0xFFFFFF);
		}

		void Op(const FMCGuiOp& O)
		{
			OX = O.OX; OY = O.OY; SX = O.Scale; SY = O.ScaleY != 0 ? O.ScaleY : O.Scale; const FColor C = Col(O.Color);
			bClip = O.bClip; CX0 = (O.CX0 - OX) / SX; CY0 = (O.CY0 - OY) / SY; CX1 = (O.CX1 - OX) / SX; CY1 = (O.CY1 - OY) / SY; // the op carries its scissor rect in screen GUI pixels (FMCGuiList::Clip), the cuts below work in local ones
			switch (O.Kind)
			{
			case FMCGuiOp::EKind::Panorama: // CubeMap.render: six smooth pictures
				if (GMCPanorama) for (int32 Face = 0; Face < 6; ++Face)
				{
					FFile& P = SmoothFile(FString::Printf(TEXT("textures/gui/title/background/panorama_%d.png"), Face)); if (!P.T) continue; Flush(); Cur = P.T;
					for (const FMCPanoVert& Q : GMCPanorama->Verts) if (Q.Face == Face) { Vert(Q.X, Q.Y, Q.U, Q.V, C); I.Add((SlateIndex)I.Num()); if (I.Num() >= 60000) { Flush(); Cur = P.T; } }
				}
				Flush(); break;
			case FMCGuiOp::EKind::Blur: // post_effect/blur.json: three box blurs of radius r in each direction = a Gaussian with variance 3 * ((2r + 1)^2 - 1) / 12, in screen pixels
			{
				Flush(); const float Sigma = FMath::Sqrt((float)(FMath::Square(2 * O.U + 1) - 1) / 4.0f); const FVector2f Size((float)(O.W * SX * K), (float)(O.H * SY * K));
				const FPaintGeometry Geo(FVector2f((float)(OX * K), (float)(OY * K)), Size, 1.0f);
				FSlateDrawElement::MakePostProcessBlur(Out, ++Layer, Geo, FVector4f((float)FMath::Clamp(FMath::RoundToInt(Sigma * 3) | 1, 3, 255), Sigma, FMath::RoundToFloat(Size.X), FMath::RoundToFloat(Size.Y)), 0);
				break;
			}
			case FMCGuiOp::EKind::Fill:
			{
				FColor FC = C, FC2 = O.bGradient ? Col(O.Color2) : C;
				if (bClip && O.bGradient) { double FX2, FY2, FW2, FH2; if (!Cut(O.X, O.Y, O.W, O.H, FX2, FY2, FW2, FH2)) break; FC = MixC(C, FC2, (FY2 - O.Y) / O.H); FC2 = MixC(C, FC2, (FY2 + FH2 - O.Y) / O.H); } // gradient: the colours interpolate at the cut edges
				White(O.X, O.Y, O.W, O.H, FC, FC2); break;
			}
			case FMCGuiOp::EKind::Text: Text(O); break;
			case FMCGuiOp::EKind::Item:
			{
				// the op's stack tints (FMCItemTints fields); null when the op carries none so the untinted cache slot is used
				FMCItemTints T; T.Dye = O.TintDye; T.bHasPotion = O.bTintPotion; T.PotionColor = O.TintPotionColor; T.FireworkColors = O.TintFireworkColors; T.BannerPatterns = O.TintBannerPatterns; T.BaseColor = O.TintBaseColor; T.Pack = O.TintPack; // Q337: banner layers + base colour, so patterned shields get their own icon
				FString GSn = MCItemModels::NameOf(O.ItemId); GSn.RemoveFromStart(TEXT("minecraft:")); const bool bSpecial = GSn == TEXT("compass") || GSn == TEXT("recovery_compass") || GSn == TEXT("lodestone_compass") || GSn == TEXT("clock"); const bool bFoilDraw = O.bTintFoil || MCItemModels::HasFoil(O.ItemId); // Q502: FoilType.SPECIAL items (CuboidItemModelWrapper.java:124-126) glint as a sheeted decal, so the icon's baked standard DrawFoil glint is skipped for them and GuiSpecialGlint draws the special one over the icon
				const FMCItemTints* Tp = O.TintDye >= 0 || O.bTintPotion || O.TintFireworkColors.Num() || O.TintBannerPatterns.Num() || O.TintBaseColor >= 0 || O.TintPack ? &T : nullptr;
				if (const FMCBigIcon* Bg = MCItemIcon::Big(O.ItemId, GuiScale, Tp, bFoilDraw, O.Seed)) // "oversized_in_gui": the whole model, out of the slot where it is bigger; only the scissor cuts it
				{
					FBigTex& G = BigTex.FindOrAdd(Bg->Key); G.Frame = GFrameCounter; const FIntRect R = Bg->Rect;
					if (G.Version != Bg->Version || !G.T)
					{
						const int32 PW = R.Width() * Bg->Scale, PH = R.Height() * Bg->Scale; TArray<uint8> Px; Px.SetNumUninitialized((int64)PW * PH * 4); for (int32 i = 0; i < Bg->Px.Num(); ++i) { const FColor& Q = Bg->Px[i]; uint8* D = &Px[(int64)i * 4]; D[0] = Q.B; D[1] = Q.G; D[2] = Q.R; D[3] = Q.A; }
						if (G.T && G.T->GetSizeX() == PW && G.T->GetSizeY() == PH) { uint8* D = new uint8[Px.Num()]; FMemory::Memcpy(D, Px.GetData(), Px.Num()); G.T->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, PW, PH), PW * 4, 4, D, [](uint8* Q, const FUpdateTextureRegion2D* Rg) { delete[] Q; delete Rg; }); }
						else { Drop(G.T); G.T = Make(TEXT("oversized_item"), Px, PW, PH, false, false); }
						G.Version = Bg->Version;
					}
					if (!G.T) break; double BX = O.X + R.Min.X, BY = O.Y + R.Min.Y, BW = R.Width(), BH = R.Height(); float U0 = 0, V0 = 0, U1 = 1, V1 = 1;
					if (bClip) { double NX, NY, NW, NH; if (!Cut(BX, BY, BW, BH, NX, NY, NW, NH)) break; U0 = (float)((NX - BX) / BW); U1 = (float)((NX + NW - BX) / BW); V0 = (float)((NY - BY) / BH); V1 = (float)((NY + NH - BY) / BH); BX = NX; BY = NY; BW = NW; BH = NH; }
					Use(G.T); Vert(BX, BY, U0, V0, FColor::White); Vert(BX + BW, BY, U1, V0, FColor::White); Vert(BX + BW, BY + BH, U1, V1, FColor::White); Vert(BX, BY + BH, U0, V1, FColor::White); Tri6(); break;
				}
				FVector4f UV; if (!MCItemIcon::Get(O.ItemId, 16 * GuiScale, UV, Tp, bSpecial ? false : bFoilDraw, O.Seed)) break; Use(MCItemIcon::Texture()); // O.Seed = GuiGraphicsExtractor.item(stack, x, y, seed) (:882-893)
				double IX = O.X, IY = O.Y, IW = 16, IH = 16; float IU0 = UV.X, IU1 = UV.Z, IV0 = UV.Y, IV1 = UV.W;
				if (bClip) { double NX2, NY2, NW2, NH2; if (!Cut(IX, IY, IW, IH, NX2, NY2, NW2, NH2)) break; IU0 += (UV.Z - UV.X) * (float)((NX2 - IX) / 16); IU1 = UV.X + (UV.Z - UV.X) * (float)((NX2 + NW2 - IX) / 16); IV0 += (UV.W - UV.Y) * (float)((NY2 - IY) / 16); IV1 = UV.Y + (UV.W - UV.Y) * (float)((NY2 + NH2 - IY) / 16); IX = NX2; IY = NY2; IW = NW2; IH = NH2; } // scissor cut, uvs follow proportionally
				Vert(IX, IY, IU0, IV0, FColor::White); Vert(IX + IW, IY, IU1, IV0, FColor::White); Vert(IX + IW, IY + IH, IU1, IV1, FColor::White); Vert(IX, IY + IH, IU0, IV1, FColor::White); Tri6();
				if (bSpecial && bFoilDraw) GuiSpecialGlint(O.ItemId, IX, IY, IW, IH); // Q502: ItemFeatureRenderer.java:43-55 SPECIAL -> itemGlintSpecial, the sheeted glint added over the item
				break;
			}
			case FMCGuiOp::EKind::Sprite: case FMCGuiOp::EKind::SpriteRegion:
			{
				const FSprite* S = Sprites.Find(O.Id); if (!S) { static TSet<FString> Said; if (!Said.Contains(O.Id)) { Said.Add(O.Id); UE_LOG(LogMCUnreal, Warning, TEXT("GUI: no sprite '%s'"), *O.Id); } break; }
				const bool bR = O.Kind == FMCGuiOp::EKind::SpriteRegion;
				if (O.Id.StartsWith(TEXT("hud/crosshair"))) { Special(O.Id, EBlend::Invert, O.X, O.Y, O.W, O.H, bR ? O.U / O.TexW : 0, bR ? O.V / O.TexH : 0, bR ? (O.U + O.UW) / O.TexW : 1, bR ? (O.V + O.VH) / O.TexH : 1, O.Color); break; } // GuiPipeline.CROSSHAIR
				Use(Atlas); if (bR) Region(*S, O.TexW, O.TexH, O.U, O.V, O.X, O.Y, O.W, O.H, C); else Sprite(*S, O.X, O.Y, O.W, O.H, C); break;
			}
			case FMCGuiOp::EKind::Texture:
			{
				if (const FSprite* S = Sprites.Find(O.Id)) // inside the atlas: repeat by hand
				{
					Use(Atlas); const double PX = S->W / O.TexW, PY = S->H / O.TexH;
					if (O.UW <= O.TexW + 1e-6 && O.VH <= O.TexH + 1e-6 && O.U >= 0 && O.V >= 0 && O.U + O.UW <= O.TexW + 1e-6 && O.V + O.VH <= O.TexH + 1e-6) Quad(O.X, O.Y, O.W, O.H, S->X + O.U * PX, S->Y + O.V * PY, O.UW * PX, O.VH * PY, C);
					else for (double u = FMath::FloorToDouble(O.U / O.TexW) * O.TexW; u < O.U + O.UW; u += O.TexW) for (double v = FMath::FloorToDouble(O.V / O.TexH) * O.TexH; v < O.V + O.VH; v += O.TexH)
					{
						const double A0 = FMath::Max(u, O.U), A1 = FMath::Min(u + O.TexW, O.U + O.UW), B0 = FMath::Max(v, O.V), B1 = FMath::Min(v + O.TexH, O.V + O.VH); if (A1 <= A0 || B1 <= B0) continue;
						Quad(O.X + (A0 - O.U) / O.UW * O.W, O.Y + (B0 - O.V) / O.VH * O.H, (A1 - A0) / O.UW * O.W, (B1 - B0) / O.VH * O.H, S->X + (A0 - u) * PX, S->Y + (B0 - v) * PY, (A1 - A0) * PX, (B1 - B0) * PY, C);
					}
					break;
				}
				double U0 = O.U / O.TexW, V0 = O.V / O.TexH, U1 = (O.U + O.UW) / O.TexW, V1 = (O.V + O.VH) / O.TexH;
				const bool bHeadF = O.Id.StartsWith(TEXT("headf:"), ESearchCase::CaseSensitive) || O.Id.StartsWith(TEXT("hatf:"), ESearchCase::CaseSensitive); // Q468: flipped head/hat ids (MCTabList.cpp:351-356)
				const bool bHead = O.Id.StartsWith(TEXT("head:"), ESearchCase::CaseSensitive) || O.Id.StartsWith(TEXT("headf:"), ESearchCase::CaseSensitive), bFace = bHead || O.Id.StartsWith(TEXT("hat:"), ESearchCase::CaseSensitive) || bHeadF;
				// PF:47-48 skinHeadV = 8 + (flip ? 8 : 0), skinHeadHeight = 8 * (flip ? -1 : 1): the flipped face draws v=16 at the
				// top down to v=8 (V0 = top convention, :1247); the unflipped one draws v=8 down to v=16.
				if (bFace) { U0 = bHead ? 8.0 / 64 : 40.0 / 64; V0 = bHeadF ? 16.0 / 64 : 8.0 / 64; U1 = U0 + 8.0 / 64; V1 = bHeadF ? 8.0 / 64 : 16.0 / 64; } // PlayerFaceExtractor: the 8x8 face or hat, stretched to the size asked for
				double DX2 = O.X, DY2 = O.Y, DW2 = O.W, DH2 = O.H;
				if (bClip) { double NX2, NY2, NW2, NH2; if (!Cut(O.X, O.Y, O.W, O.H, NX2, NY2, NW2, NH2)) break; const double OU = (NX2 - O.X) / O.W, PU = (NX2 + NW2 - O.X) / O.W, OV = (NY2 - O.Y) / O.H, QV = (NY2 + NH2 - O.Y) / O.H; const double NU0 = U0 + (U1 - U0) * OU, NU1 = U0 + (U1 - U0) * PU, NV0 = V0 + (V1 - V0) * OV, NV1 = V0 + (V1 - V0) * QV; U0 = NU0; U1 = NU1; V0 = NV0; V1 = NV1; DX2 = NX2; DY2 = NY2; DW2 = NW2; DH2 = NH2; } // scissor cut, texture coordinates follow proportionally
				if (O.Id.EndsWith(TEXT("nausea.png"))) { Special(O.Id, EBlend::Add, DX2, DY2, DW2, DH2, U0, V0, U1, V1, O.Color); break; }
				if (O.Id == TEXT("#end_portal")) // GuiPipeline.END_PORTAL: a rectangle with the portal shader, texture coordinate = place on the screen
				{
					UMaterialInterface* PM = MCBlockFx::GuiPortalMaterial(); if (!PM) break; static TMap<UMaterialInterface*, TUniquePtr<FSlateBrush>> PB; TUniquePtr<FSlateBrush>& B = PB.FindOrAdd(PM);
					if (!B) { B = MakeUnique<FSlateBrush>(); B->SetResourceObject(PM); B->ImageSize = FVector2f(256, 256); }
					Flush(); Cur = nullptr; Vert(DX2, DY2, (float)U0, (float)V0, FColor::White); Vert(DX2 + DW2, DY2, (float)U1, (float)V0, FColor::White); Vert(DX2 + DW2, DY2 + DH2, (float)U1, (float)V1, FColor::White); Vert(DX2, DY2 + DH2, (float)U0, (float)V1, FColor::White); Tri6();
					FSlateDrawElement::MakeCustomVerts(Out, ++Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*B), V, I, nullptr, 0, 0); V.Reset(); I.Reset(); break;
				}
				FFile& F = bFace ? SkinFile(O.Id) : SmoothFile(O.Id); if (!F.T) break;
				FColor K2 = C;
				if (O.Id.EndsWith(TEXT("vignette.png")))
				{
					if (C.R != C.G || C.G != C.B) // red tint near the world border: the colour goes into the texture because the blend has no factor for it
					{
						static UTexture2D* Red = nullptr; static FColor Was(1, 2, 3, 4); static TArray<uint8> P;
						if (Was != C || !Red)
						{
							Was = C; P = F.P; for (int32 i = 0; i < P.Num(); i += 4) { P[i] = (uint8)(P[i] * C.B / 255); P[i + 1] = (uint8)(P[i + 1] * C.G / 255); P[i + 2] = (uint8)(P[i + 2] * C.R / 255); }
							if (!Red) Red = Make(TEXT("vignette_border"), P, F.W, F.H, true, true);
							else { uint8* D = new uint8[P.Num()]; FMemory::Memcpy(D, P.GetData(), P.Num()); Red->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, F.W, F.H), F.W * 4, 4, D, [](uint8* Q, const FUpdateTextureRegion2D* R) { delete[] Q; delete R; }); }
						}
						if (Red) { if (V.Num()) Flush(); Sp.Add({ Red->GetResource(), true, EBlend::Darken, FLinearColor::White, (float)((OX + SX * DX2) * K), (float)((OY + SY * DY2) * K), (float)(DW2 * SX * K), (float)(DH2 * SY * K), (float)U0, (float)V0, (float)U1, (float)V1 }); }
						break;
					}
					K2 = FColor(0, 0, 0, C.R);
				}
				if (!bFace && (U0 < -1e-6 || V0 < -1e-6 || U1 > 1 + 1e-6 || V1 > 1 + 1e-6) && !TextureLook(O.Id).bClamp) // the sampler repeats
				{
					Use(F.T); for (double u = FMath::FloorToDouble(U0); u < U1; u += 1) for (double v = FMath::FloorToDouble(V0); v < V1; v += 1)
					{
						const double A0 = FMath::Max(u, U0), A1 = FMath::Min(u + 1, U1), B0 = FMath::Max(v, V0), B1 = FMath::Min(v + 1, V1); if (A1 <= A0 || B1 <= B0) continue; const double X0 = DX2 + (A0 - U0) / (U1 - U0) * DW2, X1 = DX2 + (A1 - U0) / (U1 - U0) * DW2, Y0 = DY2 + (B0 - V0) / (V1 - V0) * DH2, Y1 = DY2 + (B1 - V0) / (V1 - V0) * DH2;
						Vert(X0, Y0, (float)(A0 - u), (float)(B0 - v), K2); Vert(X1, Y0, (float)(A1 - u), (float)(B0 - v), K2); Vert(X1, Y1, (float)(A1 - u), (float)(B1 - v), K2); Vert(X0, Y1, (float)(A0 - u), (float)(B1 - v), K2); Tri6();
					}
					break;
				}
				Use(F.T); Vert(DX2, DY2, (float)U0, (float)V0, K2); Vert(DX2 + DW2, DY2, (float)U1, (float)V0, K2); Vert(DX2 + DW2, DY2 + DH2, (float)U1, (float)V1, K2); Vert(DX2, DY2 + DH2, (float)U0, (float)V1, K2); Tri6(); break;
			}
			case FMCGuiOp::EKind::Quad: // Q471: the eye overlay quads of ScreenEffectRenderer.buildQuad :172-190, corners already projected into GUI pixels
			{
				// "textures/..." ids are file textures (textures/misc/underwater.png, ScreenEffectRenderer.java:21), everything else is an atlas sprite name (block/fire_1 :60, block/<name> particles, LevelExtractor.java:436-437)
				FFile& FQ = O.Id.StartsWith(TEXT("textures/")) ? SmoothFile(O.Id) : O.Id.StartsWith(TEXT("strip:")) ? StripFile(O.Id.Mid(6)) : AtlasSpriteFile(O.Id);
				if (!FQ.T) break;
				const int32 QFrames = O.Id.StartsWith(TEXT("strip:")) ? FMath::Max(FQ.H / FMath::Max(FQ.W, 1), 1) : 1; const double QFrame = QFrames > 1 ? (double)((int32)O.U % QFrames) : 0.0; // a picture with all its frames below each other: O.U counts the frames
				const double PXs[4] = { O.QX0, O.QX1, O.QX2, O.QX3 };
				const double PYv[4] = { O.QY0, O.QY1, O.QY2, O.QY3 };
				const double PUv[4] = { O.QU0, O.QU1, O.QU2, O.QU3 };
				const double In = QFrames > 1 ? 0.004 : 0.0; const auto Row = [&](double V) { return (QFrame + (QFrames > 1 ? FMath::Clamp(V, In, 1.0 - In) : V)) / QFrames; }; // never the last row of the frame above: tiny pixels stood over the flames
				const double PVv[4] = { Row(O.QV0), Row(O.QV1), Row(O.QV2), Row(O.QV3) };
				const double QUMin = FMath::Min(FMath::Min(PUv[0], PUv[1]), FMath::Min(PUv[2], PUv[3])), QUMax = FMath::Max(FMath::Max(PUv[0], PUv[1]), FMath::Max(PUv[2], PUv[3]));
				const double QVMin = FMath::Min(FMath::Min(PVv[0], PVv[1]), FMath::Min(PVv[2], PVv[3])), QVMax = FMath::Max(FMath::Max(PVv[0], PVv[1]), FMath::Max(PVv[2], PVv[3]));
				Use(FQ.T);
				if (QUMin >= 0 && QUMax <= 1 && QVMin >= 0 && QVMax <= 1) // one full sprite: the block particle (u0..u1 = 0..1, LevelExtractor.java:437) or one fire frame (V Frame/32..(Frame+1)/32, MCEntityFlames.cpp:40)
				{
					Vert(PXs[0], PYv[0], (float)PUv[0], (float)PVv[0], C); Vert(PXs[1], PYv[1], (float)PUv[1], (float)PVv[1], C); Vert(PXs[2], PYv[2], (float)PUv[2], (float)PVv[2], C); Vert(PXs[3], PYv[3], (float)PUv[3], (float)PVv[3], C); Tri6();
				}
				else // wrap tiling by hand like the Texture atlas loop (:1230-1234): underwater spans uOff..uOff+4 = four tiles (submitWater :121-134)
				{
					// u runs linearly from corner 0's QU0 to corner 1's QU1, v from corner 0's QV0 to corner 2's QV2 (buildQuad :186-189)
					const double DUX = (PUv[1] != PUv[0]) ? (PXs[1] - PXs[0]) / (PUv[1] - PUv[0]) : 0.0;
					const double DVY = (PVv[2] != PVv[0]) ? (PYv[2] - PYv[0]) / (PVv[2] - PVv[0]) : 0.0;
					for (double tu = FMath::FloorToDouble(QUMin); tu < QUMax; tu += 1.0) for (double tv = FMath::FloorToDouble(QVMin); tv < QVMax; tv += 1.0)
					{
						const double A0 = FMath::Max(tu, QUMin), A1 = FMath::Min(tu + 1.0, QUMax), B0 = FMath::Max(tv, QVMin), B1 = FMath::Min(tv + 1.0, QVMax); if (A1 <= A0 || B1 <= B0) continue;
						const double RX0 = PXs[0] + (A0 - PUv[0]) * DUX, RX1 = PXs[0] + (A1 - PUv[0]) * DUX;
						const double RY0 = PYv[0] + (B0 - PVv[0]) * DVY, RY1 = PYv[0] + (B1 - PVv[0]) * DVY;
						Vert(RX0, RY0, (float)(A0 - tu), (float)(B0 - tv), C); Vert(RX1, RY0, (float)(A1 - tu), (float)(B0 - tv), C); Vert(RX1, RY1, (float)(A1 - tu), (float)(B1 - tv), C); Vert(RX0, RY1, (float)(A0 - tu), (float)(B1 - tv), C); Tri6();
					}
				}
				break;
			}
			}
		}
	};
}

// Q269: defined in Entity/MCEntityActor.cpp — drops the entity texel bake cache (unity build, same module)
void MCEntity_ReloadPackTextures();
void MCWorldTexture_ReloadPacks(); // Entity/MCModelDraw.cpp
void MCGuiEntity_ReloadPacks();
void MCSkin_GuiChanged() { for (auto It = GSmoothFileCache.CreateIterator(); It; ++It) if (It.Key().StartsWith(TEXT("skin:mob/skins/"))) It.RemoveCurrent(); MCGuiEntity_ReloadPacks(); MCItemIcon::ReloadPackTextures(); } // a skin arrived

// A picture made at run time, drawn with Texture(Name, ...); calling it again changes it. Name without folders or an extension.
void MCGui_SetPicture(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px)
{
	if (W <= 0 || Px.Num() < W * H) return;
	TUniquePtr<FFile>& F = GSetPictures.FindOrAdd(FPaths::GetBaseFilename(Name));
	if (F && F->T && F->W == W && F->H == H)
	{
		uint8* D = new uint8[W * H * 4]; FMemory::Memcpy(D, Px.GetData(), W * H * 4);
		F->T->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, W, H), W * 4, 4, D, [](uint8* Q, const FUpdateTextureRegion2D* R) { delete[] Q; delete R; });
		return;
	}
	F = MakeUnique<FFile>(); F->W = W; F->H = H; F->P.SetNumUninitialized(W * H * 4); FMemory::Memcpy(F->P.GetData(), Px.GetData(), W * H * 4);
	F->T = Make(Name, F->P, W, H, false, false);
}

// Q330: armour trim overlay over a 16x16 slot icon. generateTrimmableItem (ItemModelGenerators.java:283-316) adds a
// second layer trims/items/<slot>_trim_<palette> (prefixes :56-59,:85-87; palette = the trim material's name,
// TrimMaterials.java:49-65), and trimPaletteReplacements (:822-844, used at :293-294) swaps the palette for the
// _darker one when the armour's own material is copper, iron, diamond, golden (-> gold) or netherite AND the trim
// material is that same material; turtle helmet, leather and chainmail are Map.of() and never darken. wolf_armor is
// generateTwoLayerDyedItem (:894), not trimmable, and ends in no slot suffix. TrimMaterial = FSlot.Ext.TrimMaterial,
// the trim_material holder's registry name cached at packet parse (MCConnection.cpp:2330-2336); empty = no TRIM.
void MCItemTrim_Draw(FMCGuiList& L, int32 ItemId, const FString& TrimMaterial, double X, double Y)
{
	if (TrimMaterial.IsEmpty() || ItemId < 0) return;
	const FString Name = MCItemModels::NameOf(ItemId).Replace(TEXT("minecraft:"), TEXT("")); // "iron_helmet" etc.
	FString Slot; // trims/items/<slot>_trim prefix (ItemModelGenerators.java:56-59)
	if (Name.EndsWith(TEXT("_helmet"))) Slot = TEXT("helmet");
	else if (Name.EndsWith(TEXT("_chestplate"))) Slot = TEXT("chestplate");
	else if (Name.EndsWith(TEXT("_leggings"))) Slot = TEXT("leggings");
	else if (Name.EndsWith(TEXT("_boots"))) Slot = TEXT("boots");
	else return; // not an armour piece
	FString ArmourMat; // the armour material with a palette replacement (:822-844); empty = Map.of(), never darker
	if (Name.StartsWith(TEXT("leather_")) || Name.StartsWith(TEXT("chainmail_")) || Name.StartsWith(TEXT("turtle_"))) ArmourMat = FString();
	else if (Name.StartsWith(TEXT("copper_"))) ArmourMat = TEXT("copper");
	else if (Name.StartsWith(TEXT("iron_"))) ArmourMat = TEXT("iron");
	else if (Name.StartsWith(TEXT("diamond_"))) ArmourMat = TEXT("diamond");
	else if (Name.StartsWith(TEXT("golden_"))) ArmourMat = TEXT("gold"); // golden armour -> Palette.GOLD (:834-836)
	else if (Name.StartsWith(TEXT("netherite_"))) ArmourMat = TEXT("netherite");
	else return; // not a trimmable armour set (:822-844)
	FString Asset = Slot + TEXT("_trim_") + TrimMaterial; // trimOverlayTexture (:294)
	if (!ArmourMat.IsEmpty() && TrimMaterial == ArmourMat) Asset += TEXT("_darker"); // trimPaletteReplacements (:293)
	static TMap<FString, FString> Made; static int32 Of = -1; if (Of != MCPacks_Version()) { Of = MCPacks_Version(); Made.Reset(); } // made once per asset until the packs change
	if (!Made.Contains(Asset))
	{
		FString& Pic = Made.Add(Asset);
		TArray<uint8> Png, B; int32 W = 0, H = 0; const FMCGPackTexture* Pk = MCGMCPackTextureFind(TEXT("textures/entity/trims/items/") + Asset + TEXT(".png")); if (Pk) { W = Pk->W; H = Pk->H; B = Pk->BGRA; } // recoloured by MCPackAtlas_Apply
		if (Pk || (FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob/trims/items") / Asset + TEXT(".png"))) && MCDecodePngToBGRA(Png, W, H, B)))
		{
			TArray<FColor> Px; Px.SetNumUninitialized(W * H);
			for (int32 i = 0; i < W * H; ++i) Px[i] = FColor(B[i * 4 + 2], B[i * 4 + 1], B[i * 4], B[i * 4 + 3]); // BGRA -> RGBA
			Pic = TEXT("mctrims_") + Asset; MCGui_SetPicture(Pic, W, H, Px);
		}
	}
	if (Made[Asset].IsEmpty()) return; // no recoloured picture for this material
	L.Texture(Made[Asset], X, Y, 0, 0, 16, 16, 16, 16); // the overlay layer over the icon at the same 16x16 (:294-316)
}

// The packs changed: files and raw textures are read again when they are drawn next, the sheet is laid out again.
void MCGui_ReloadPackTextures()
{
	GSmoothFileCache.Empty(); for (const auto& R : GRawTexCache) if (!R.Key.StartsWith(TEXT("glintgui/"))) Drop(R.Value.T); GRawTexCache.Empty();
	MCGui_ApplyPackSprites();
	MCWorldTexture_ReloadPacks(); MCGuiEntity_ReloadPacks();
	MCEntity_ReloadPackTextures();    // Q269: the entity bakes rebuild with the textures/entity/** overrides
}

// FontManager.prepare + apply: the font files of all packs over the game's own, every provider loaded, every font baked. Also when an option of the fonts changes.
void MCGui_ApplyPackFonts()
{ MC_MEM("Gui");
	for (const FUniPage& P : UniPages) Drop(P.T); UniPages.Empty(); UniBaked.Empty(); GPackTtfFonts.Empty(); FontSets.Reset(); FontKeys.Reset(); FontIds.Reset(); GMCServerPackFontJson.Empty();
	bFontUni = GMCOptions.Get(TEXT("forceUnicodeFont")) != 0.0; bFontJp = GMCOptions.Get(TEXT("japaneseGlyphVariants")) != 0.0; const FMCPackStack& Stack = MCPacks_Open();
	{ // assets/minecraft/font/*.json of the 26.4 jar; kind 5 = the generated glyphs of a font (Ascent says which), 6 = unifont.zip with unifont_jp.hex and unifont_pua
		const auto Own = [&Stack](const TCHAR* Key, std::initializer_list<FMCGPackFontProv> L) { if (!MCPackRes_Hidden(Stack, FString(TEXT("assets/minecraft/font/")) + (Key + 10) + TEXT(".json"))) GMCServerPackFontJson.Add(Key, TArray<FMCGPackFontProv>(L)); };
		const auto Ref = [](const TCHAR* Id, uint8 Filter = 0) { FMCGPackFontProv P; P.Kind = 2; P.RefId = Id; P.Filter = Filter; return P; }; const auto Kind = [](uint8 K, int32 Which) { FMCGPackFontProv P; P.Kind = K; P.Ascent = Which; return P; }; FMCGPackFontProv Space; Space.Kind = 1; Space.Advances.Add(0x20, 4.0f); Space.Advances.Add(0x200C, 0.0f);
		const TCHAR* Sp = TEXT("minecraft/include/space"), * Un = TEXT("minecraft/include/unifont"); Own(TEXT("minecraft/default"), { Ref(Sp), Ref(TEXT("minecraft/include/default"), 2), Ref(Un) }); Own(TEXT("minecraft/alt"), { Ref(Sp), Kind(5, 1) }); Own(TEXT("minecraft/illageralt"), { Ref(Sp), Kind(5, 2) });
		Own(TEXT("minecraft/uniform"), { Ref(Sp), Ref(Un) }); Own(Sp, { Space }); Own(TEXT("minecraft/include/default"), { Kind(5, 0) }); Own(Un, { Kind(6, 0) });
	}
	for (const auto& Pack : Stack) for (const auto& E : Pack->Files)
	{
		FString Ns, Rest; if (!E.Key.EndsWith(TEXT(".json")) || !E.Key.Mid(7).Split(TEXT("/"), &Ns, &Rest) || !Rest.StartsWith(TEXT("font/"))) continue; const FString Id = Ns + TEXT("/") + Rest.Mid(5).LeftChop(5); TArray<FMCGPackFontProv> Provs;
		if (!MCGPackJsonParseFont(E.Value, Provs)) { UE_LOG(LogMCUnreal, Warning, TEXT("GUI: Unable to load font '%s' in resourcepack: '%s'"), *Id, *Pack->Name); continue; } // FontManager.java:249-251
		TArray<FMCGPackFontProv>& Slot = GMCServerPackFontJson.FindOrAdd(Id); const int32 FileNo = Slot.Num() ? Slot.Last().File + 1 : 0; for (FMCGPackFontProv& Q : Provs) Q.File = FileNo; Slot.Append(MoveTemp(Provs)); // one file per pack; the higher packs' files come first in the draw order (FontManager.java:211-212)
	}
	TSet<FString> Dead; for (auto& FE : GMCServerPackFontJson) for (FMCGPackFontProv& P : FE.Value) if (!MCGPackLoadFontProv(P)) { UE_LOG(LogMCUnreal, Warning, TEXT("GUI: Failed to load builder (%s), rejecting"), *FE.Key); Dead.Add(FE.Key); break; } // the whole bundle resolves empty (FontManager.java:291-294)
	for (const FString& D : Dead) GMCServerPackFontJson.Remove(D); // absent from the result map: references to it drop too (CollectPackFontViews)
	FontKeys = { TEXT("minecraft/default"), TEXT("minecraft/alt"), TEXT("minecraft/illageralt") }; TArray<FString> Keys; GMCServerPackFontJson.GetKeys(Keys); Keys.Sort([](const FString& A, const FString& B) { return A < B; }); for (const FString& K : Keys) if (FontKeys.Num() < 254) FontKeys.AddUnique(K);
	FontSets.SetNum(FontKeys.Num()); for (int32 i = 0; i < FontKeys.Num(); ++i) { if (GMCServerPackFontJson.Contains(FontKeys[i])) FontIds.Add(FontKeys[i], i); BakePackFont(FontSets[i], FontKeys[i]); }
}

// The style value "font" is an Identifier (FontDescription.Resource); 255 = no such font, every character is the missing box (FontManager.getFontSetRaw)
int32 MCGui_PackFontResolve(const FString& V)
{ MC_MEM("Gui");
	MCGui_Load(); FString NS = TEXT("minecraft"), P = V; if (const int32 Bar = V.Find(TEXT(":")); Bar >= 0) { if (Bar > 0) NS = V.Left(Bar); P = V.Mid(Bar + 1); } const int32* Id = FontIds.Find(NS + TEXT("/") + P); return Id ? *Id : 255;
}

bool MCGui_Load()
{ MC_MEM("Gui");
	if (bTried) return bLoaded; bTried = true; TArray<uint8> B, Png; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal"); int32 W = 0, H = 0;
	if (!FFileHelper::LoadFileToArray(B, *(Dir / TEXT("Data/mcguiatlas.bin"))) || B.Num() < 16 || FMemory::Memcmp(B.GetData(), "MCG1", 4) || !FFileHelper::LoadFileToArray(Png, *(Dir / TEXT("Textures/mcguiatlas.png"))) || !MCDecodePngToBGRA(Png, W, H, Pixels))
	{ UE_LOG(LogMCUnreal, Error, TEXT("GUI: cannot load the GUI atlas (run Tools/build_gui_atlas.py)")); return false; }
	int32 O = 4; auto U32 = [&] { uint32 V; FMemory::Memcpy(&V, &B[O], 4); O += 4; return (int32)V; }; auto U16 = [&] { uint16 V; FMemory::Memcpy(&V, &B[O], 2); O += 2; return (int32)V; }; auto F32 = [&] { float V; FMemory::Memcpy(&V, &B[O], 4); O += 4; return V; };
	auto Str = [&] { const int32 N = B[O++]; FString V(FUTF8ToTCHAR((const ANSICHAR*)&B[O], N)); O += N; return V; };
	AW = OwnW = U32(); AH = OwnH = U32(); check(AW == W && AH == H);
	for (int32 N = U32(); N > 0; --N)
	{
		const FString Id = Str(); FSprite& S = OwnSprites.Add(Id); S.X = U16(); S.Y = U16(); S.W = S.FW = U16(); S.H = S.FH = U16(); S.Kind = B[O++]; S.TW = U16(); S.TH = U16(); S.L = U16(); S.T = U16(); S.R = U16(); S.B = U16(); S.bStretch = U16() != 0;
		if (const int32 F = U16()) { S.FW = U16(); S.FH = U16(); for (int32 i = 0; i < F; ++i) { const int32 A = U16(), T = U16(); S.Frames.Add(FIntPoint(A, T)); S.Ticks += T; } }
	}
	for (int32 N = U32(), i = 0; i < N; ++i)
	{
		Str(); for (int32 G = U32(); G > 0; --G) { const uint32 C = (uint32)U32(); FGlyph Q; Q.X = U16(); Q.Y = U16(); Q.W = U16(); Q.H = U16(); Q.Scale = F32(); Q.Ascent = F32(); Q.Advance = F32(); if (i < 3) OwnFonts[i].G.Add(C, Q); }
	}
	Sprites = OwnSprites; SheetPixels = Pixels; Atlas = OwnAtlas = Make(TEXT("mcguiatlas"), SheetPixels, AW, AH, false, false); bLoaded = Atlas != nullptr;
	if (bLoaded) { MCGui_ApplyPackSprites(); MCGui_ApplyPackFonts(); } // packs already open count right away
	UE_LOG(LogMCUnreal, Log, TEXT("GUI: %d sprites, %d glyphs"), Sprites.Num(), OwnFonts[0].G.Num()); return bLoaded;
}

bool MCGui_WorldGlyph(uint32 Cp, FMCWorldGlyph& Out) // Q485c: the unifont glyph of Cp for world text; UniFind bakes the cell into its page the first time it is used (MCGuiDraw.cpp:286)
{
	const FGlyph* G = UniFind(Cp); if (!G || G->Page < 0) return false; // unifont pages only; the mcfont glyphs come from GFontFindGlyph
	Out.Tex = FString::Printf(TEXT("unifont%d"), G->Page);
	Out.U0 = (float)G->X / 1024.0f; Out.V0 = (float)G->Y / 1024.0f; // page is 1024 x 1024, V top-down like the GUI Glyph (:1103)
	Out.U1 = (float)(G->X + G->W) / 1024.0f; Out.V1 = (float)(G->Y + G->H) / 1024.0f;
	Out.Left = G->Left; Out.Scale = G->Scale; Out.Ascent = G->Ascent; Out.Advance = G->Advance; // UnihexProvider.java:294-296,314-316
	Out.Bold = G->Bold; Out.Shadow = G->Shadow; Out.W = (uint32)G->W; Out.H = (uint32)G->H; // bold/shadow offset 0.5 (UnihexProvider.java:299-306)
	return true;
}

float MCGui_WidthF(const FMCRichText& T) { float W = 0; for (const FMCTextRun& R : T) EachObjChar(R.Text, [&](int32, int32, uint32 C) { W += Advance(R, C); return true; }); return W; }
int32 MCGui_Width(const FMCRichText& T) { return FMath::CeilToInt32(MCGui_WidthF(T)); }
FIntPoint MCGui_SpriteSize(const FString& Id) { const FSprite* S = Sprites.Find(Id); return S ? FIntPoint(S->FW, S->FH) : FIntPoint::ZeroValue; }
void MCGui_VanillaRects(TMap<FString, FIntRect>& Out) { MCGui_Load(); for (const auto& E : OwnSprites) Out.Add(E.Key, FIntRect(E.Value.X, E.Value.Y, E.Value.X + E.Value.W, E.Value.Y + E.Value.H)); }
FMCGuiList MCGui_List()
{
	MCGui_Load(); if (bLoaded && ((GMCOptions.Get(TEXT("forceUnicodeFont")) != 0.0) != bFontUni || (GMCOptions.Get(TEXT("japaneseGlyphVariants")) != 0.0) != bFontJp)) MCGui_ApplyPackFonts(); // FontManager.updateOptions
	FMCGuiList L; L.Width = &MCGui_Width; return L; }

void MCGui_Splash(FMCGuiList& L, const FMCRichText& T, double X, double Y, double Angle, double Scale, int32 ARGB, bool bCentre)
{
	const double PX = L.OX, PY = L.OY, PS = L.Scale, PSY = L.ScaleY; // SplashRenderer.java:26-36: translate(X, Y) rotate scale, the text at (-width / 2, -8)
	L.OX = X; L.OY = Y; L.Scale = Scale; L.ScaleY = 0;
	FMCGuiOp& O = L.String(T, bCentre ? -(L.WidthOf(T) / 2) : 0, bCentre ? -8 : 0, ARGB); O.U = Angle * 180.0 / UE_DOUBLE_PI; // Text op: U carries the angle in degrees
	L.OX = PX; L.OY = PY; L.Scale = PS; L.ScaleY = PSY;
}

FMCRichText MCGui_Head(const FMCRichText& T, int32 MaxWidth)
{
	FMCRichText O; float W = 0; for (const FMCTextRun& R : T) { int32 End = R.Text.Len(); bool bFull = false; EachObjChar(R.Text, [&](int32 At, int32, uint32 C) { W += Advance(R, C); if (W > MaxWidth) { End = At; bFull = true; return false; } return true; }); if (End > 0) { FMCTextRun N = R; N.Text.LeftInline(End); O.Add(N); } if (bFull) break; } return O; // a '\uFFFC' keeps its payload: End is the index of the char that did not fit, so a kept placeholder carries its picture whole
}

void MCGui_Split(const FMCRichText& T, int32 MaxWidth, TArray<FMCRichText>& Lines) // StringSplitter.splitLines: break at the last space that fits, else at the character; a line break ends the line
{
	const float MW = FMath::Max((float)MaxWidth, 1.0f); // LineBreakFinder constructor StringSplitter.java:369-371: maxWidth = Math.max(maxWidth, 1.0F)
	struct FCh { uint32 C; int32 Run, At, Len; }; TArray<FCh> S; for (int32 r = 0; r < T.Num(); ++r) EachObjChar(T[r].Text, [&](int32 At, int32 Len, uint32 C) { S.Add({ C, r, At, Len }); return true; }); // a '\uFFFC' char carries its payload in Len, so a cut never splits a picture from it
	auto Emit = [&](int32 A, int32 B) { FMCRichText L; for (int32 i = A; i < B; ++i) { if (!L.Num() || S[i].Run != S[i - 1].Run || i == A) { FMCTextRun N = T[S[i].Run]; N.Text.Reset(); L.Add(N); } L.Last().Text += T[S[i].Run].Text.Mid(S[i].At, S[i].Len); } Lines.Add(MoveTemp(L)); };
	int32 Start = 0; bool bEndsWithBreak = false;
	while (Start < S.Num())
	{
		float W = 0; int32 Space = -1, i = Start; bool bNonEmpty = false, bDone = false;
		for (; i < S.Num(); ++i)
		{
			if (S[i].C == '\n') { Emit(Start, i); Start = i + 1; bDone = true; bEndsWithBreak = Start >= S.Num(); break; }
			if (S[i].C == ' ') Space = i; const float A = Advance(T[S[i].Run], S[i].C); W += A;
			if (bNonEmpty && W > MW) { if (Space >= 0) { Emit(Start, Space); Start = Space + 1; } else { Emit(Start, i); Start = i; } bDone = true; bEndsWithBreak = false; break; } // width > maxWidth (StringSplitter.java:395)
			bNonEmpty |= A != 0;
		}
		if (!bDone) { Emit(Start, S.Num()); return; }
	}
	if (bEndsWithBreak) Lines.AddDefaulted(); // an empty text has no line at all (StringSplitter.splitLines :196-240)
}
void MCGui_SplitLine(const FMCRichText& Line, int32 MaxWidth, TArray<FMCRichText>& Lines) { MCGui_Split(Line, MaxWidth, Lines); if (!Lines.Num()) Lines.AddDefaulted(); }

static int32 GGuiScaleNow = 2; static float GGuiPerPxNow = 1.0f;
int32 MCGui_ScaleNow() { return GGuiScaleNow; }
static int32 GGuiFbW = 0, GGuiFbH = 0;
int32 MCGui_MaxScale() { int32 S = 1; while (S < GGuiFbW && S < GGuiFbH && GGuiFbW / (S + 1) >= 320 && GGuiFbH / (S + 1) >= 240) ++S; return S; }
FVector2D MCGui_WindowSize(const FSlateWindowElementList& Out)
{
	FVector2D V(0, 0); if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(V); // what the mouse positions refer to as well
	if (V.X < 1.0 || V.Y < 1.0) V = Out.GetPaintWindow() ? FVector2D(Out.GetPaintWindow()->GetSizeInScreen()) : FVector2D(Out.GetWindowSize());
	return V;
}
FMCGuiScale MCGui_Scale(const FVector2D& Fb, const FVector2D& Win)
{
	static const IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.gui.scale")); const int32 Max = CV ? CV->GetInt() : 0; FMCGuiScale R; R.FbW = FMath::RoundToInt32(Fb.X); R.FbH = FMath::RoundToInt32(Fb.Y);
	if (R.FbW < 1 || R.FbH < 1) { R.FbW = FMath::Max(1, GGuiFbW); R.FbH = FMath::Max(1, GGuiFbH); } // a minimised window has no size: the screens keep the last one
	GGuiFbW = R.FbW; GGuiFbH = R.FbH;
	while (R.S != Max && R.S < R.FbW && R.S < R.FbH && R.FbW / (R.S + 1) >= 320 && R.FbH / (R.S + 1) >= 240) ++R.S;
	if (R.S % 2 != 0 && GMCOptions.Get(TEXT("forceUnicodeFont")) != 0.0) ++R.S; // enforceUnicode (Window.java:641-643, Minecraft.resizeGui :1537)
	R.GuiW = FMath::CeilToInt32((float)R.FbW / R.S); R.GuiH = FMath::CeilToInt32((float)R.FbH / R.S); R.PerPx = R.S * (Win.X > 0 ? (float)(Win.X / Fb.X) : 1.0f); GGuiScaleNow = R.S; GGuiPerPxNow = R.PerPx; return R;
}
bool MCGui_MouseNow(double& X, double& Y)
{
	static IConsoleVariable* const TestX = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursorx")); static IConsoleVariable* const TestY = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursory"));
	if (TestX && TestY && TestX->GetFloat() >= 0.f && TestY->GetFloat() >= 0.f) { X = TestX->GetFloat(); Y = TestY->GetFloat(); return true; }
	FVector2D M; if (!MCGui_MousePx(M)) return false;
	X = M.X / GGuiPerPxNow; Y = M.Y / GGuiPerPxNow; return true;
}
FVector2D GMCTestMousePx(-1e9, -1e9); // where mc.test.mouse was last: the window of a test is not on the screen, and Windows would tell the place of the user's own mouse
bool MCGui_MousePx(FVector2D& P)
{
	if (GMCTestMousePx.X > -1e8) { P = GMCTestMousePx; return true; }
	if (!GEngine || !GEngine->GameViewport) return false; if (GEngine->GameViewport->GetMousePosition(P)) return true; // it knows no place left of or above the window
	if (!GEngine->GameViewport->Viewport || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetPressedMouseButtons().Num()) return false;
	FIntPoint At; GEngine->GameViewport->Viewport->GetMousePos(At); P = FVector2D(At); return true;
}
bool MCGui_MouseIn(double X0, double Y0, double X1, double Y1) { double X, Y; return MCGui_MouseNow(X, Y) && X >= X0 && Y >= Y0 && X < X1 && Y < Y1; }

void MCGui_TestDump(const FMCGuiList& L, int32 GuiW, int32 GuiH); // Gui/MCGuiTest.cpp: mc.test.ui
int32 MCGui_Paint(const FMCGuiList& L, const FMCGuiScale& S, FSlateWindowElementList& Out, int32 Layer)
{
	MCGui_TestDump(L, (int32)S.GuiW, (int32)S.GuiH);
	if (!MCGui_Load()) return Layer; Bury(); if (LerpSprites.Num()) TickLerpSprites(FPlatformTime::Seconds() * 1000.0); FPainter P{ Out, Layer, S.PerPx, S.S, FPlatformTime::Seconds() * 1000.0, S.S / S.PerPx }; for (const FMCGuiOp& O : L.Ops) P.Op(O); FMCGuiList Ime = MCGui_List(); MCIme_Overlay(Ime, L, S.GuiW, S.GuiH, (double)S.PerPx * FSlateApplication::Get().GetApplicationScale()); for (const FMCGuiOp& O : Ime.Ops) P.Op(O); P.Flush(); return P.Layer;
}
