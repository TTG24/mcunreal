#include "Gui/MCGuiDraw.h"
#include "CommonRenderResources.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Entity/MCModelDraw.h"
#include "Framework/Application/SlateApplication.h"
#include "GlobalShader.h"
#include "Gui/MCFonts.h"
#include "Gui/MCGuiSheet.h"
#include "Gui/MCIme.h"
#include "Gui/MCItemIcon.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCRichText.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "PipelineStateCache.h"
#include "Player/MCOptions.h"
#include "RHIStaticStates.h"
#include "Render/MCGlint.h"
#include "Render/MCTextureUtil.h"
#include "RenderGraphUtils.h"
#include "RendererInterface.h"
#include "Rendering/DrawElements.h"
#include "ScreenRendering.h"
#include "TextureResource.h"
#include "World/MCBlockFx.h"
#include "World/MCItemModels.h"

void MCWorldTexture_ReloadPacks(); void MCGuiEntity_ReloadPacks(); void MCGui_TestDump(const FMCGuiList& L, int32 GuiW, int32 GuiH);

namespace
{
// ------------------------------------------------------------ blends that Slate lacks
enum class EBlend : uint8 { Invert, Darken, Add };
struct FSpecial { FTextureResource* R; bool bSmooth; EBlend Blend; FLinearColor Color; FBox2f To, From; };

BEGIN_SHADER_PARAMETER_STRUCT(FMCGuiPassParameters, )
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

class FSpecialElement final : public ICustomSlateElement
{
public:
	TArray<FSpecial> List; float PxPerUnit = 1;
	virtual void Draw_RenderThread(FRDGBuilder& GraphBuilder, const FDrawPassInputs& In) override
	{
		FMCGuiPassParameters* P = GraphBuilder.AllocParameters<FMCGuiPassParameters>(); P->RenderTargets[0] = FRenderTargetBinding(In.OutputTexture, ERenderTargetLoadAction::ELoad); const FIntPoint Size = In.OutputTexture->Desc.Extent; const FVector2f Off(In.ElementsOffset); const float K = PxPerUnit; const TArray<FSpecial> All = List;
		GraphBuilder.AddPass(RDG_EVENT_NAME("MCGuiBlend"), P, ERDGPassFlags::Raster, [All, Size, Off, K](FRHICommandList& Cmd)
		{
			FGlobalShaderMap* Map = GetGlobalShaderMap(GMaxRHIFeatureLevel); TShaderMapRef<FScreenVS> VS(Map); TShaderMapRef<FScreenPS> PS(Map); IRendererModule* Renderer = &FModuleManager::GetModuleChecked<IRendererModule>("Renderer"); Cmd.SetViewport(0, 0, 0, Size.X, Size.Y, 1);
			for (const FSpecial& S : All)
			{
				if (!S.R || !S.R->TextureRHI) continue; FGraphicsPipelineStateInitializer I; Cmd.ApplyCachedRenderTargets(I);
				I.BlendState = S.Blend == EBlend::Invert ? TStaticBlendState<CW_RGB, BO_Add, BF_InverseDestColor, BF_InverseSourceColor>::GetRHI() : S.Blend == EBlend::Darken ? TStaticBlendState<CW_RGB, BO_Add, BF_Zero, BF_InverseSourceColor>::GetRHI() : TStaticBlendState<CW_RGB, BO_Add, BF_ConstantBlendFactor, BF_One>::GetRHI();
				I.RasterizerState = TStaticRasterizerState<>::GetRHI(); I.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI(); I.BoundShaderState.VertexDeclarationRHI = GFilterVertexDeclaration.VertexDeclarationRHI; I.BoundShaderState.VertexShaderRHI = VS.GetVertexShader(); I.BoundShaderState.PixelShaderRHI = PS.GetPixelShader(); I.PrimitiveType = PT_TriangleList;
				SetGraphicsPipelineState(Cmd, I, 0); Cmd.SetBlendFactor(S.Color); SetShaderParametersLegacyPS(Cmd, PS, S.bSmooth ? TStaticSamplerState<SF_Bilinear>::GetRHI() : TStaticSamplerState<SF_Point>::GetRHI(), S.R->TextureRHI.GetReference());
				const FVector2f At = S.To.Min * K + Off, Big = S.To.GetSize() * K, Uv = S.From.GetSize(); Renderer->DrawRectangle(Cmd, At.X, At.Y, Big.X, Big.Y, S.From.Min.X, S.From.Min.Y, Uv.X, Uv.Y, Size, FIntPoint(1, 1), VS, EDRF_Default);
			}
		});
	}
};

// ------------------------------------------------------------ rectangles
struct FRect // a place, or a part of a texture from 0 to 1
{
	double X0, Y0, X1, Y1; static FRect At(double X, double Y, double W, double H) { return { X, Y, X + W, Y + H }; } double W() const { return X1 - X0; } double H() const { return Y1 - Y0; } bool Empty() const { return X1 <= X0 || Y1 <= Y0; }
	FRect Both(const FRect& O) const { return { FMath::Max(X0, O.X0), FMath::Max(Y0, O.Y0), FMath::Min(X1, O.X1), FMath::Min(Y1, O.Y1) }; }
	FRect Part(const FRect& Of, const FRect& Cut) const { auto X = [&](double V) { return X0 + W() * (V - Of.X0) / Of.W(); }; auto Y = [&](double V) { return Y0 + H() * (V - Of.Y0) / Of.H(); }; return { X(Cut.X0), Y(Cut.Y0), X(Cut.X1), Y(Cut.Y1) }; } // what lies here where Cut lies in Of
};
const FRect Whole = { 0, 0, 1, 1 };
template<typename F> void EachTile(const FRect& To, const FRect& From, F Do) // From may reach over the edges of the picture, which then starts again
{
	for (double U = FMath::FloorToDouble(From.X0); U < From.X1; ++U) for (double V = FMath::FloorToDouble(From.Y0); V < From.Y1; ++V) { const FRect Cell = From.Both({ U, V, U + 1, V + 1 }); if (!Cell.Empty()) Do(To.Part(From, Cell), FRect{ Cell.X0 - U, Cell.Y0 - V, Cell.X1 - U, Cell.Y1 - V }); }
}
bool InPicture(const FRect& R) { constexpr double E = 1e-6; return FMath::Min(R.X0, R.X1) >= -E && FMath::Min(R.Y0, R.Y1) >= -E && FMath::Max(R.X0, R.X1) <= 1 + E && FMath::Max(R.Y0, R.Y1) <= 1 + E; }
FColor Rgba(int32 Argb) { return FColor((uint32)Argb); }

struct FBigItem { UTexture2D* T = nullptr; int32 Version = 0; uint64 Frame = 0; }; TMap<int32, FBigItem> BigItems;

// ------------------------------------------------------------ the painter
struct FPainter
{
	FSlateWindowElementList& Out; int32 Layer; float K; int32 GuiScale; double NowMs; float PxPerUnit;
	UTexture2D* Cur = nullptr; TArray<FSlateVertex> V; TArray<SlateIndex> I; TArray<FSpecial> Specials;
	double OX = 0, OY = 0, SX = 1, SY = 1, TurnC = 1, TurnS = 0; bool bClip = false; FRect Clip = Whole; // Clip: in the units of the step

	void Send(FSlateResourceHandle H) { if (V.Num()) FSlateDrawElement::MakeCustomVerts(Out, ++Layer, H, V, I, nullptr, 0, 0); V.Reset(); I.Reset(); }
	void Flush()
	{
		if (V.Num() && Cur) Send(MCGuiSheet::Handle(Cur)); V.Reset(); I.Reset(); if (!Specials.Num()) return;
		static TArray<TSharedPtr<FSpecialElement, ESPMode::ThreadSafe>> Alive; static int32 Next = 0; Alive.SetNum(32); TSharedPtr<FSpecialElement, ESPMode::ThreadSafe> E = MakeShared<FSpecialElement, ESPMode::ThreadSafe>(); E->List = MoveTemp(Specials); E->PxPerUnit = PxPerUnit; Alive[Next++ % Alive.Num()] = E; FSlateDrawElement::MakeCustom(Out, ++Layer, E); Specials.Reset(); // Slate keeps no hold on it
	}
	void Use(UTexture2D* T) { if (T == Cur && !Specials.Num()) return; Flush(); Cur = T; }

	void Vert(double X, double Y, double U, double W, FColor C)
	{
		if (TurnS != 0) { const double X2 = TurnC * X - TurnS * Y; Y = TurnS * X + TurnC * Y; X = X2; } FSlateVertex& Q = V.AddZeroed_GetRef(); Q.TexCoords[0] = (float)U; Q.TexCoords[1] = (float)W; Q.TexCoords[2] = Q.TexCoords[3] = 1; Q.MaterialTexCoords = FVector2f((float)U, (float)W); Q.Position = FVector2f((float)((OX + SX * X) * K), (float)((OY + SY * Y) * K)); Q.Color = C; Q.PixelSize[0] = Q.PixelSize[1] = 1;
	}
	void Close() { const SlateIndex B = (SlateIndex)(V.Num() - 4); for (const int32 N : { 0, 1, 2, 0, 2, 3 }) I.Add((SlateIndex)(B + N)); } // the last four corners are a rectangle
	void Four(const FRect& To, const FRect& Uv, FColor Top, FColor Bottom) { Vert(To.X0, To.Y0, Uv.X0, Uv.Y0, Top); Vert(To.X1, To.Y0, Uv.X1, Uv.Y0, Top); Vert(To.X1, To.Y1, Uv.X1, Uv.Y1, Bottom); Vert(To.X0, To.Y1, Uv.X0, Uv.Y1, Bottom); Close(); }
	bool Trim(FRect& To, FRect& Uv) const { if (To.W() == 0 || To.H() == 0) return false; if (!bClip) return true; const FRect In = To.Both(Clip); if (In.Empty()) return false; Uv = Uv.Part(To, In); To = In; return true; }
	void Put(FRect To, FRect Uv, FColor Top, FColor Bottom)
	{
		const FRect Was = To; if (!Trim(To, Uv)) return; if (Top == Bottom || !bClip) return Four(To, Uv, Top, Bottom); auto Mix = [&](double Y) { const double T = (Y - Was.Y0) / Was.H(); auto One = [T](uint8 A, uint8 B) { return (uint8)(A + (B - A) * T); }; return FColor(One(Top.R, Bottom.R), One(Top.G, Bottom.G), One(Top.B, Bottom.B), Top.A); }; Four(To, Uv, Mix(To.Y0), Mix(To.Y1));
	}
	void Put(const FRect& To, const FRect& Uv, FColor C) { Put(To, Uv, C, C); }
	void Pixels(const FRect& To, FRect Px, FColor C) { Pixels(To, Px, C, C); }
	void Pixels(const FRect& To, FRect Px, FColor C, FColor C2) // Px: a part of the texture in its pixels, a hair smaller so that no neighbour shows
	{
		constexpr double Hair = 1.0 / 64; const double W = Cur->GetSizeX(), H = Cur->GetSizeY(), Dx = Px.W() < 0 ? -Hair : Hair, Dy = Px.H() < 0 ? -Hair : Hair; Put(To, { (Px.X0 + Dx) / W, (Px.Y0 + Dy) / H, (Px.X1 - Dx) / W, (Px.Y1 - Dy) / H }, C, C2);
	}
	void White(const FRect& To, FColor C, FColor C2) { Use(MCGuiSheet::Texture()); static const FMCSprite* S = MCGuiSheet::Own(TEXT("#white")); if (S) Pixels(To, FRect::At(S->X + 1, S->Y + 1, 2, 2), C, C2); }
	void Blend(const FMCPicture& P, EBlend How, FRect To, FRect Uv, FLinearColor C)
	{
		if (!P.T || !Trim(To, Uv)) return; if (V.Num()) Flush(); auto Place = [this](double X, double Y) { return FVector2f((float)((OX + SX * X) * K), (float)((OY + SY * Y) * K)); }; Specials.Add({ P.T->GetResource(), P.T->Filter == TF_Bilinear, How, C, FBox2f(Place(To.X0, To.Y0), Place(To.X1, To.Y1)), FBox2f(FVector2f((float)Uv.X0, (float)Uv.Y0), FVector2f((float)Uv.X1, (float)Uv.Y1)) });
	}

	// ---- sprites
	void Sprite(const FMCSprite& S, const FRect& To, FColor C)
	{
		const FIntPoint At = S.PlaceAt(NowMs); const double W = To.W(), H = To.H(), Px = (double)S.OneW / S.WideAs, Py = (double)S.OneH / S.HighAs; auto Piece = [&](const FRect& Place, const FRect& Of) { if (!Place.Empty()) Pixels(Place, { At.X + Of.X0 * Px, At.Y + Of.Y0 * Py, At.X + Of.X1 * Px, At.Y + Of.Y1 * Py }, C); };
		auto Fill = [&](const FRect& Place, const FRect& Of, bool bStretch) { if (Place.Empty()) return; if (bStretch) return Piece(Place, Of); if (Of.Empty()) return; for (double X = 0; X < Place.W(); X += Of.W()) for (double Y = 0; Y < Place.H(); Y += Of.H()) { const double Pw = FMath::Min(Of.W(), Place.W() - X), Ph = FMath::Min(Of.H(), Place.H() - Y); Piece(FRect::At(Place.X0 + X, Place.Y0 + Y, Pw, Ph), FRect::At(Of.X0, Of.Y0, Pw, Ph)); } };
		if (S.Fill != FMCSprite::Frame) return Fill(To, { 0, 0, (double)S.WideAs, (double)S.HighAs }, S.Fill == FMCSprite::Stretch);
		const int32 HalfW = (int32)W / 2, HalfH = (int32)H / 2, L = FMath::Min(S.Left, HalfW), R = FMath::Min(S.Right, HalfW), T = FMath::Min(S.Top, HalfH), B = FMath::Min(S.Bottom, HalfH); const double X[] = { 0, (double)L, W - R, W }, Y[] = { 0, (double)T, H - B, H }, U[] = { 0, (double)L, (double)S.WideAs - R, (double)S.WideAs }, Q[] = { 0, (double)T, (double)S.HighAs - B, (double)S.HighAs };
		for (int32 Row = 0; Row < 3; ++Row) for (int32 Col = 0; Col < 3; ++Col) Fill({ To.X0 + X[Col], To.Y0 + Y[Row], To.X0 + X[Col + 1], To.Y0 + Y[Row + 1] }, { U[Col], Q[Row], U[Col + 1], Q[Row + 1] }, S.bStretchInner || (Row != 1 && Col != 1)); // the corners fit exactly
	}
	void SpritePart(const FMCSprite& S, const FRect& To, const FRect& Uv, FColor C) { const FIntPoint At = S.PlaceAt(NowMs); Pixels(To, { At.X + Uv.X0 * S.OneW, At.Y + Uv.Y0 * S.OneH, At.X + Uv.X1 * S.OneW, At.Y + Uv.Y1 * S.OneH }, C); }

	// ---- texts
	void Glyph(const FMCGlyph* G, double X, double Y, bool bBold, bool bSlant, FColor C)
	{
		if (!G) { for (const FRect& R : { FRect::At(X, Y, 5, 1), FRect::At(X, Y + 7, 5, 1), FRect::At(X, Y + 1, 1, 6), FRect::At(X + 4, Y + 1, 1, 6) }) White(R, C, C); return; } if (G->W <= 0) return; Use(G->Sheet >= 0 ? MCFonts::Sheet(G->Sheet) : MCGuiSheet::Texture());
		constexpr double Hair = 1.0 / 64; const double Fat = bBold ? 0.1 : 0, Top = 7 - G->Ascent, Low = Top + G->H * G->Scale, Lt = bSlant ? 1 - 0.25 * Top : 0, Lb = bSlant ? 1 - 0.25 * Low : 0, X0 = X + G->Left - Fat, X1 = X + G->Left + G->W * G->Scale + Fat, Y0 = Y + Top - Fat, Y1 = Y + Low + Fat, W = Cur->GetSizeX(), H = Cur->GetSizeY(); // Lt, Lb: how far it leans at the top and at the bottom
		const FRect Uv = { (G->X + Hair) / W, (G->Y + Hair) / H, (G->X + G->W - Hair) / W, (G->Y + G->H - Hair) / H }; FRect To = { X0, Y0, X1, Y1 }, In = Uv; if (!bSlant) { if (Trim(To, In)) Four(To, In, C, C); return; }
		if (!Trim(To, In)) return; const double Lean = (Lb - Lt) / (Y1 - Y0), A = Lt + Lean * (To.Y0 - Y0), B = Lt + Lean * (To.Y1 - Y0); Vert(To.X0 + A, To.Y0, In.X0, In.Y0, C); Vert(To.X1 + A, To.Y0, In.X1, In.Y0, C); Vert(To.X1 + B, To.Y1, In.X1, In.Y1, C); Vert(To.X0 + B, To.Y1, In.X0, In.Y1, C); Close();
	}
	void PictureInText(const FString& What, double X, double Y, bool bBold, FColor C, const FColor* Shade) // MCFonts::Picture
	{
		auto Put8 = [&](UTexture2D* T, const FRect& Px) { if (!T) return; Use(T); const FRect To = FRect::At(X, Y - 1, 8, 8); if (Shade) Pixels(FRect::At(X + 1, Y, 8, 8), Px, *Shade); Pixels(To, Px, C); if (bBold) Pixels(FRect::At(X + 1, Y - 1, 8, 8), Px, C); };
		TArray<FString> Part; What.ParseIntoArray(Part, TEXT("|"), false); if (Part.Num() < 2) return; const FString Second = Part.Num() > 2 ? Part[2] : FString();
		if (Part[0] == TEXT("P")) { UTexture2D* T = MCGuiSheet::Skin(TEXT("head:") + Part[1]).T; Put8(T, FRect::At(8, 8, 8, 8)); if (Second == TEXT("1")) Put8(T, FRect::At(40, 8, 8, 8)); } else if (Part[0] == TEXT("A")) { const FMCPicture& P = MCGuiSheet::InText(Part[1], Second); const FIntPoint At = P.Film.PlaceAt(NowMs); Put8(P.T, FRect::At(At.X, At.Y, P.Film.OneW, P.Film.OneH)); }
	}
	void Text(const FMCGuiOp& O)
	{
		const uint32 Base = (uint32)O.Color; if (!(Base >> 24)) return; struct FInk { FColor Front, Shade; bool bShade; }; TArray<FInk, TInlineAllocator<16>> Inks; bool bMixed = false; const double Turn = FMath::DegreesToRadians(O.U); TGuardValue<double> KeepC(TurnC, FMath::Cos(Turn)), KeepS(TurnS, O.U ? FMath::Sin(Turn) : 0); TGuardValue<bool> KeepClip(bClip, bClip && !O.U);
		for (const FMCTextRun& R : O.Text)
		{
			FInk K1; K1.Front = Rgba((int32)((Base & 0xFF000000) | ((R.bHasColor ? (uint32)R.Color : Base) & 0xFFFFFF))); const FColor F = K1.Front; K1.bShade = R.bHasShadowColor || O.bShadow; K1.Shade = FColor((uint8)(F.R / 4), (uint8)(F.G / 4), (uint8)(F.B / 4), F.A); if (R.bHasShadowColor) { K1.Shade = Rgba(R.ShadowColor); K1.Shade.A = (uint8)(K1.Shade.A * F.A / 255); } Inks.Add(K1); bMixed |= !O.bLogical && MCText_NeedsBidi(R.Text);
		}
		struct FOne { uint32 C; int32 Run, At, Len; }; TArray<FOne, TInlineAllocator<128>> Line; for (int32 R = 0; R < O.Text.Num(); ++R) MCFonts::Each(O.Text[R].Text, [&](int32 At, int32 Len, uint32 C) { Line.Add({ C, R, At, Len }); return true; });
		if (bMixed) // some of it runs from right to left
		{
			FString All; TArray<int32> Owner; for (int32 N = 0; N < Line.Num(); ++N) { All += O.Text[Line[N].Run].Text.Mid(Line[N].At, Line[N].Len); while (Owner.Num() < All.Len()) Owner.Add(N); } const TArray<FOne, TInlineAllocator<128>> Was = Line; Line.Reset(); MCText_VisualOrder(All, [&](uint32 C, int32 At) { FOne L = Was[Owner[FMath::Min(At, Owner.Num() - 1)]]; L.C = C; Line.Add(L); }); // the letter may be another shape of itself
		}
		struct FStroke { FRect To; int32 Run; double Off; }; TArray<FStroke, TInlineAllocator<8>> Strokes; double X = O.X; bool bFirst = true;
		for (const FOne& L : Line)
		{
			const FMCTextRun& R = O.Text[L.Run]; const FInk& Ink = Inks[L.Run]; double Wide, Off = 1;
			if (L.C == MCFonts::Picture) { PictureInText(R.Text.Mid(L.At + 1, L.Len - 1), X, O.Y, R.bBold, Ink.Front, Ink.bShade ? &Ink.Shade : nullptr); Wide = MCFonts::PictureWide + R.bBold; }
			else
			{
				const FMCGlyph* G = R.bObfuscated && L.C != ' ' ? MCFonts::AnyLike(R.Font, L.C) : MCFonts::Letter(R.Font, L.C); const double Fat = G ? G->Bold : 1; if (G) Off = G->Shadow; Wide = (G ? G->Advance : MCFonts::MissingWide) + (R.bBold ? Fat : 0);
				auto Both = [&](double By, FColor C) { Glyph(G, X + By, O.Y + By, R.bBold, R.bItalic, C); if (R.bBold) Glyph(G, X + By + Fat, O.Y + By, true, R.bItalic, C); }; if (Ink.bShade) Both(Off, Ink.Shade); Both(0, Ink.Front);
			}
			const double From = X - bFirst; bFirst = false; X += Wide; if (R.bStrikethrough) Strokes.Add({ { From, O.Y + 3.5, X, O.Y + 4.5 }, L.Run, Off }); if (R.bUnderlined) Strokes.Add({ { From, O.Y + 8, X, O.Y + 9 }, L.Run, Off });
		}
		for (const FStroke& S : Strokes) { const FInk& Ink = Inks[S.Run]; if (Ink.bShade) White({ S.To.X0 + S.Off, S.To.Y0 + S.Off, S.To.X1 + S.Off, S.To.Y1 + S.Off }, Ink.Shade, Ink.Shade); White(S.To, Ink.Front, Ink.Front); }
	}

	// ---- items
	void Item(const FMCGuiOp& O)
	{
		FMCItemTints Tint; Tint.Dye = O.TintDye; Tint.bHasPotion = O.bTintPotion; Tint.PotionColor = O.TintPotionColor; Tint.FireworkColors = O.TintFireworkColors; Tint.BannerPatterns = O.TintBannerPatterns; Tint.BaseColor = O.TintBaseColor; Tint.Pack = O.TintPack; const FMCItemTints* T = O.TintDye >= 0 || O.bTintPotion || O.TintFireworkColors.Num() || O.TintBannerPatterns.Num() || O.TintBaseColor >= 0 || O.TintPack ? &Tint : nullptr;
		const FString Name = MCItemModels::NameOf(O.ItemId); const bool bFoil = O.bTintFoil || MCItemModels::HasFoil(O.ItemId), bNeedle = Name.EndsWith(TEXT("compass")) || Name == TEXT("clock"); // Needle: its shine moves in its own way
		if (const FMCBigIcon* Big = MCItemIcon::Big(O.ItemId, GuiScale, T, bFoil, O.Seed)) // reaches out of its slot
		{
			FBigItem& B = BigItems.FindOrAdd(Big->Key); B.Frame = GFrameCounter; const int32 W = Big->Rect.Width() * Big->Scale, H = Big->Rect.Height() * Big->Scale; if (B.Version != Big->Version || !B.T) { B.Version = Big->Version; const uint8* Px = (const uint8*)Big->Px.GetData(); if (B.T && B.T->GetSizeX() == W && B.T->GetSizeY() == H) MCGuiSheet::Send(B.T, 0, 0, W, H, Px); else { MCGuiSheet::Drop(B.T); B.T = MCGuiSheet::Make(TEXT("big item"), TArray<uint8>(Px, W * H * 4), W, H); } }
			if (B.T) { Use(B.T); Put(FRect::At(O.X + Big->Rect.Min.X, O.Y + Big->Rect.Min.Y, Big->Rect.Width(), Big->Rect.Height()), Whole, FColor::White); } return;
		}
		FVector4f Uv; if (!MCItemIcon::Get(O.ItemId, 16 * GuiScale, Uv, T, bFoil && !bNeedle, O.Seed)) return; Use(MCItemIcon::Texture()); Put(FRect::At(O.X, O.Y, 16, 16), { Uv.X, Uv.Y, Uv.Z, Uv.W }, FColor::White); if (bFoil && bNeedle) if (const FMCPicture* P = Shine(Name)) Blend(*P, EBlend::Add, FRect::At(O.X, O.Y, 16, 16), Whole, FLinearColor::White);
	}
	static const FMCPicture* Shine(const FString& Name) // the glint over a compass or a clock: made anew every frame, 64 x 64
	{
		constexpr int32 Size = 64; static TMap<FString, TUniquePtr<FMCPicture>> All; static TMap<FString, uint64> Made; TUniquePtr<FMCPicture>& P = All.FindOrAdd(Name); uint64& When = Made.FindOrAdd(Name); if (P && When == GFrameCounter) return P.Get(); When = GFrameCounter;
		int32 W = 0, H = 0; TArray<uint8> Shape; const FMCPicture& Glint = MCGuiSheet::File(TEXT("textures/misc/enchanted_glint_item.png")); if (!MCItemModels::SpritePicture(TEXT("item/") + Name, W, H, Shape) || !W || !H || !Glint.W || Glint.Px.Num() < Glint.W * Glint.H * 4) return nullptr;
		FMCGlintState Off; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000), Off); const double Strong = GMCOptions.Get(TEXT("glintStrength")), C = FMath::Cos(UE_DOUBLE_PI / 18), S = FMath::Sin(UE_DOUBLE_PI / 18), Zoom = MCGlintScale::Item / 64.0; TArray<uint8> Px; Px.SetNumZeroed(Size * Size * 4);
		auto Sample = [&Glint](double U, double V, int32 Channel) { const double X = U * Glint.W - 0.5, Y = V * Glint.H - 0.5; const int32 X0 = FMath::FloorToInt32(X), Y0 = FMath::FloorToInt32(Y); auto At = [&](int32 A, int32 B) { A = FMath::Modulo(A, Glint.W); B = FMath::Modulo(B, Glint.H); return (double)Glint.Px[(B * Glint.W + A) * 4 + Channel] / 255; }; return FMath::BiLerp(At(X0, Y0), At(X0 + 1, Y0), At(X0, Y0 + 1), At(X0 + 1, Y0 + 1), X - X0, Y - Y0); };
		for (int32 Y = 0; Y < Size; ++Y) for (int32 X = 0; X < Size; ++X) { uint8* D = &Px[(Y * Size + X) * 4]; D[3] = 255; if (Shape[(Y * H / Size * W + X * W / Size) * 4 + 3] < 26) continue; const double A = (X + 0.5) / Size * Zoom, B = ((Y + 0.5) / Size - 1) * Zoom, U = A * C - B * S - Off.O0, V = A * S + B * C + Off.O1; for (int32 N = 0; N < 3; ++N) D[N] = (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Square(Sample(U, V, N) * Strong) * 255), 0, 255); }
		if (P && P->T) MCGuiSheet::Send(P->T, 0, 0, Size, Size, Px.GetData()); else { P = MakeUnique<FMCPicture>(); P->W = P->H = Size; P->T = MCGuiSheet::Make(TEXT("shine"), Px, Size, Size, true); } return P.Get();
	}

	// ---- files
	void Texture(const FMCGuiOp& O)
	{
		const FColor C = Rgba(O.Color); const FRect To = FRect::At(O.X, O.Y, O.W, O.H); FRect Uv = { O.U / O.TexW, O.V / O.TexH, (O.U + O.UW) / O.TexW, (O.V + O.VH) / O.TexH };
		if (const FMCSprite* S = MCGuiSheet::Find(O.Id)) { Use(MCGuiSheet::Texture()); auto One = [&](const FRect& Place, const FRect& Of) { Pixels(Place, { S->X + Of.X0 * S->W, S->Y + Of.Y0 * S->H, S->X + Of.X1 * S->W, S->Y + Of.Y1 * S->H }, C); }; if (InPicture(Uv)) One(To, Uv); else EachTile(To, Uv, One); return; }
		struct FFace { const TCHAR* Start; double U; bool bTurned; }; static const FFace Faces[] = { { TEXT("head:"), 8, false }, { TEXT("hat:"), 40, false }, { TEXT("headf:"), 8, true }, { TEXT("hatf:"), 40, true } }; // Turned: upside down
		for (const FFace& F : Faces) if (O.Id.StartsWith(F.Start, ESearchCase::CaseSensitive)) { UTexture2D* T = MCGuiSheet::Skin(O.Id).T; if (!T) return; Use(T); return Put(To, { F.U / 64, (F.bTurned ? 16 : 8) / 64.0, (F.U + 8) / 64, (F.bTurned ? 8 : 16) / 64.0 }, C); }
		if (O.Id.EndsWith(TEXT("nausea.png"))) return Blend(MCGuiSheet::Linear(O.Id), EBlend::Add, To, Uv, FLinearColor(C.R / 255.0f, C.G / 255.0f, C.B / 255.0f)); if (O.Id == TEXT("#end_portal")) return Portal(To, Uv);
		const FMCPicture& P = MCGuiSheet::File(O.Id); if (!P.T) return; const bool bVignette = O.Id.EndsWith(TEXT("vignette.png")); if (bVignette && (C.R != C.G || C.G != C.B)) return Tinted(P, To, Uv, C); const FColor Ink = bVignette ? FColor(0, 0, 0, C.R) : C;
		Use(P.T); bool bSmooth, bClamp = true; if (!InPicture(Uv)) MCGuiSheet::Look(O.Id, bSmooth, bClamp); if (bClamp) Put(To, Uv, Ink); else EachTile(To, Uv, [&](const FRect& Place, const FRect& Of) { Put(Place, Of, Ink); });
	}
	void Portal(const FRect& To, const FRect& Uv) // the stars of the end, by the material of the world
	{
		UMaterialInterface* M = MCBlockFx::GuiPortalMaterial(); if (!M) return; static TMap<UMaterialInterface*, TUniquePtr<FSlateBrush>> Brushes; TUniquePtr<FSlateBrush>& B = Brushes.FindOrAdd(M); if (!B) { B = MakeUnique<FSlateBrush>(); B->SetResourceObject(M); B->ImageSize = FVector2f(256, 256); } Flush(); Cur = nullptr; Put(To, Uv, FColor::White); Send(FSlateApplication::Get().GetRenderer()->GetResourceHandle(*B));
	}
	void Tinted(const FMCPicture& P, const FRect& To, const FRect& Uv, FColor C) // the red edge near the world border: it takes colours away
	{
		static TUniquePtr<FMCPicture> Edge; static FColor Was; if (!Edge || Was != C) { Was = C; TArray<uint8> Px = P.Px; for (int32 N = 0; N < Px.Num(); N += 4) { Px[N] = (uint8)(Px[N] * C.B / 255); Px[N + 1] = (uint8)(Px[N + 1] * C.G / 255); Px[N + 2] = (uint8)(Px[N + 2] * C.R / 255); } if (Edge && Edge->W == P.W && Edge->H == P.H) MCGuiSheet::Send(Edge->T, 0, 0, P.W, P.H, Px.GetData()); else { Edge = MakeUnique<FMCPicture>(); Edge->W = P.W; Edge->H = P.H; Edge->T = MCGuiSheet::Make(TEXT("edge"), Px, P.W, P.H, true, true); } } Blend(*Edge, EBlend::Darken, To, Uv, FLinearColor::White);
	}
	void Corners(const FMCGuiOp& O) // a picture over four free corners: fire, water and blocks before the eyes
	{
		const FMCPicture& P = MCGuiSheet::Loose(O.Id); if (!P.T) return; const FColor C = Rgba(O.Color); const int32 Frames = O.Id.StartsWith(TEXT("strip:")) ? FMath::Max(P.H / FMath::Max(P.W, 1), 1) : 1; const double This = Frames > 1 ? (int32)O.U % Frames : 0; auto Row = [&](double Y) { return Frames > 1 ? (This + FMath::Clamp(Y, 0.004, 0.996)) / Frames : Y; }; Use(P.T); // the frames of a strip lie one below the other
		const FRect Uv = { O.QU0, Row(O.QV0), O.QU2, Row(O.QV2) }; if (InPicture(Uv) && InPicture({ O.QU1, Row(O.QV1), O.QU3, Row(O.QV3) })) { Vert(O.QX0, O.QY0, O.QU0, Row(O.QV0), C); Vert(O.QX1, O.QY1, O.QU1, Row(O.QV1), C); Vert(O.QX2, O.QY2, O.QU2, Row(O.QV2), C); Vert(O.QX3, O.QY3, O.QU3, Row(O.QV3), C); return Close(); }
		FRect To = { O.QX0, O.QY0, O.QX2, O.QY2 }, Of = Uv; if (Of.X1 < Of.X0) { Swap(Of.X0, Of.X1); Swap(To.X0, To.X1); } if (Of.Y1 < Of.Y0) { Swap(Of.Y0, Of.Y1); Swap(To.Y0, To.Y1); } if (!Of.Empty()) EachTile(To, Of, [&](const FRect& Place, const FRect& Cell) { Four(Place, Cell, C, C); }); // it repeats: such ones stand upright
	}
	void Sky(FColor C) // the turning picture behind the title
	{
		if (GMCPanorama) for (int32 Face = 0; Face < 6; ++Face) if (UTexture2D* T = MCGuiSheet::File(FString::Printf(TEXT("textures/gui/title/background/panorama_%d.png"), Face)).T) { Flush(); Cur = T; for (const FMCPanoVert& Q : GMCPanorama->Verts) if (Q.Face == Face) { Vert(Q.X, Q.Y, Q.U, Q.V, C); I.Add((SlateIndex)I.Num()); if (I.Num() >= 60000) { Flush(); Cur = T; } } } Flush();
	}
	void Blur(const FMCGuiOp& O) { Flush(); const float Sigma = FMath::Sqrt((FMath::Square(2 * (float)O.U + 1) - 1) / 4); const FVector2f Size((float)(O.W * SX * K), (float)(O.H * SY * K)); FSlateDrawElement::MakePostProcessBlur(Out, ++Layer, FPaintGeometry(FVector2f((float)(OX * K), (float)(OY * K)), Size, 1), FVector4f((float)FMath::Clamp(FMath::RoundToInt(Sigma * 3) | 1, 3, 255), Sigma, FMath::RoundToFloat(Size.X), FMath::RoundToFloat(Size.Y)), 0); }

	void Do(const FMCGuiOp& O)
	{
		OX = O.OX; OY = O.OY; SX = O.Scale; SY = O.ScaleY != 0 ? O.ScaleY : O.Scale; bClip = O.bClip; Clip = { (O.CX0 - OX) / SX, (O.CY0 - OY) / SY, (O.CX1 - OX) / SX, (O.CY1 - OY) / SY }; const FColor C = Rgba(O.Color); const FRect To = FRect::At(O.X, O.Y, O.W, O.H); using E = FMCGuiOp::EKind;
		switch (O.Kind)
		{
		case E::Panorama: return Sky(C); case E::Blur: return Blur(O); case E::Fill: return White(To, C, O.bGradient ? Rgba(O.Color2) : C); case E::Text: return Text(O); case E::Item: return Item(O); case E::Texture: return Texture(O); case E::Quad: return Corners(O);
		case E::Sprite: case E::SpriteRegion:
			const FMCSprite* S = MCGuiSheet::Find(O.Id); if (!S) { static TSet<FString> Told; bool bHad; Told.Add(O.Id, &bHad); if (!bHad) UE_LOG(LogMCUnreal, Warning, TEXT("GUI: no sprite '%s'"), *O.Id); return; }
			const FRect Uv = O.Kind == E::Sprite ? Whole : FRect{ O.U / O.TexW, O.V / O.TexH, (O.U + O.UW) / O.TexW, (O.V + O.VH) / O.TexH }; if (O.Id.StartsWith(TEXT("hud/crosshair"))) return Blend(MCGuiSheet::Linear(O.Id), EBlend::Invert, To, Uv, FLinearColor::White);
			Use(MCGuiSheet::Texture()); if (O.Kind == E::Sprite) Sprite(*S, To, C); else if (!To.Empty()) SpritePart(*S, To, Uv, C); return;
		}
	}
};
}

// ------------------------------------------------------------ what others call
bool MCGui_Load() { return MCGuiSheet::Load(); }
FMCGuiList MCGui_List() { if (MCGuiSheet::Load() && MCFonts::Stale()) MCFonts::Rebuild(); FMCGuiList L; L.Width = &MCGui_Width; return L; }
int32 MCGui_Paint(const FMCGuiList& L, const FMCGuiScale& S, FSlateWindowElementList& Out, int32 Layer)
{
	MCGui_TestDump(L, S.GuiW, S.GuiH); if (!MCGui_Load()) return Layer; const double NowMs = FPlatformTime::Seconds() * 1000; for (auto It = BigItems.CreateIterator(); It; ++It) if (It.Value().Frame + 2 < GFrameCounter) { MCGuiSheet::Drop(It.Value().T); It.RemoveCurrent(); }
	MCGuiSheet::Tick(NowMs); FPainter P{ Out, Layer, S.PerPx, S.S, NowMs, S.S / S.PerPx }; for (const FMCGuiOp& O : L.Ops) P.Do(O); FMCGuiList Ime = MCGui_List(); MCIme_Overlay(Ime, L, S.GuiW, S.GuiH, S.PerPx * FSlateApplication::Get().GetApplicationScale()); for (const FMCGuiOp& O : Ime.Ops) P.Do(O); P.Flush(); return P.Layer;
}
void MCGui_SetPicture(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px) { MCGuiSheet::Set(Name, W, H, Px); }
FIntPoint MCGui_SpriteSize(const FString& Id) { const FMCSprite* S = MCGuiSheet::Find(Id); return S ? FIntPoint(S->OneW, S->OneH) : FIntPoint::ZeroValue; }
void MCGui_VanillaRects(TMap<FString, FIntRect>& Out) { MCGui_Load(); for (const auto& S : MCGuiSheet::AllOwn()) Out.Add(S.Key, FIntRect(S.Value.X, S.Value.Y, S.Value.X + S.Value.W, S.Value.Y + S.Value.H)); }
void MCGui_Splash(FMCGuiList& L, const FMCRichText& T, double X, double Y, double Angle, double Scale, int32 ARGB, bool bCentre)
{
	TGuardValue<double> KeepX(L.OX, X), KeepY(L.OY, Y), KeepS(L.Scale, Scale), KeepH(L.ScaleY, 0); L.String(T, bCentre ? -(L.WidthOf(T) / 2) : 0, bCentre ? -8 : 0, ARGB).U = FMath::RadiansToDegrees(Angle);
}
void MCGui_ReloadPackTextures() { MCGuiSheet::ForgetFiles(); MCGuiSheet::Repack(); MCWorldTexture_ReloadPacks(); MCGuiEntity_ReloadPacks(); }
void MCGui_ApplyPackFonts() { MCFonts::Rebuild(); }
int32 MCGui_PackFontResolve(const FString& Name) { return MCFonts::Find(Name); }
void MCSkin_GuiChanged() { MCGuiSheet::ForgetFiles(TEXT("skin:mob/skins/")); MCGuiEntity_ReloadPacks(); MCItemIcon::ReloadPackTextures(); }

void MCItemTrim_Draw(FMCGuiList& L, int32 ItemId, const FString& Metal, double X, double Y) // the ornament on a piece of armour in a slot
{
	FString Name = MCItemModels::NameOf(ItemId), Stuff, Piece; if (Metal.IsEmpty() || !Name.Split(TEXT("_"), &Stuff, &Piece) || (Piece != TEXT("helmet") && Piece != TEXT("chestplate") && Piece != TEXT("leggings") && Piece != TEXT("boots"))) return; if (Stuff == TEXT("golden")) Stuff = TEXT("gold");
	const FString Id = Piece + TEXT("_trim_") + Metal + (Stuff == Metal ? TEXT("_darker") : TEXT("")); static TSet<FString> Known, Made; static int32 Packs = -1; if (Packs != MCPacks_Version()) { Packs = MCPacks_Version(); Known.Reset(); Made.Reset(); } const FString Pic = TEXT("mctrims_") + Id; bool bKnown; Known.Add(Id, &bKnown); // metal on the same metal is darker
	if (!bKnown) { FMCGPackTexture P; TArray<uint8> Png; if (const FMCGPackTexture* Of = MCGMCPackTextureFind(TEXT("textures/entity/trims/items/") + Id + TEXT(".png"))) P = *Of; else if (FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob/trims/items") / Id + TEXT(".png")), FILEREAD_Silent)) MCDecodePngToBGRA(Png, P.W, P.H, P.BGRA); if (P.W > 0) { MCGui_SetPicture(Pic, P.W, P.H, TArray<FColor>((const FColor*)P.BGRA.GetData(), P.W * P.H)); Made.Add(Id); } }
	if (Made.Contains(Id)) L.Texture(Pic, X, Y, 0, 0, 16, 16, 16, 16);
}

// ------------------------------------------------------------ size and mouse
namespace { FIntPoint LastWindow(0, 0); int32 LastScale = 2; float LastPerPx = 1; int32 Biggest(FIntPoint Window) { return FMath::Max(1, FMath::Min(Window.X / 320, Window.Y / 240)); } } // a menu is at least 320 x 240
int32 MCGui_ScaleNow() { return LastScale; }
int32 MCGui_MaxScale() { return Biggest(LastWindow); }
FVector2D MCGui_WindowSize(const FSlateWindowElementList& Out)
{
	FVector2D Size(0, 0); if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(Size); if (Size.X >= 1 && Size.Y >= 1) return Size; const SWindow* W = Out.GetPaintWindow(); return W ? FVector2D(W->GetSizeInScreen()) : FVector2D(Out.GetWindowSize());
}
FMCGuiScale MCGui_Scale(const FVector2D& Framebuffer, const FVector2D& Window)
{
	static const IConsoleVariable* Wanted = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.gui.scale")); FIntPoint Size(FMath::RoundToInt32(Framebuffer.X), FMath::RoundToInt32(Framebuffer.Y)); if (Size.GetMin() < 1) Size = LastWindow.ComponentMax(FIntPoint(1, 1)); LastWindow = Size;
	FMCGuiScale R; R.FbW = Size.X; R.FbH = Size.Y; const int32 Want = Wanted ? Wanted->GetInt() : 0; R.S = Biggest(Size); if (Want > 0) R.S = FMath::Min(R.S, Want); if (R.S % 2 && GMCOptions.Get(TEXT("forceUnicodeFont")) != 0) ++R.S; // the big font has half pixels
	R.GuiW = FMath::DivideAndRoundUp(Size.X, R.S); R.GuiH = FMath::DivideAndRoundUp(Size.Y, R.S); R.PerPx = R.S * (Window.X > 0 ? (float)(Window.X / Framebuffer.X) : 1.0f); LastScale = R.S; LastPerPx = R.PerPx; return R;
}
FVector2D GMCTestMousePx(-1e9, -1e9);
bool MCGui_MousePx(FVector2D& P)
{
	if (GMCTestMousePx.X > -1e8) { P = GMCTestMousePx; return true; } UGameViewportClient* V = GEngine ? GEngine->GameViewport : nullptr; if (!V) return false; if (V->GetMousePosition(P)) return true; if (!V->Viewport || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetPressedMouseButtons().Num()) return false; FIntPoint At; V->Viewport->GetMousePos(At); P = FVector2D(At); return true;
}
bool MCGui_MouseNow(double& X, double& Y)
{
	static const IConsoleVariable *Tx = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursorx")), *Ty = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursory")); if (Tx && Ty && Tx->GetFloat() >= 0 && Ty->GetFloat() >= 0) { X = Tx->GetFloat(); Y = Ty->GetFloat(); return true; } FVector2D M; if (!MCGui_MousePx(M)) return false; X = M.X / LastPerPx; Y = M.Y / LastPerPx; return true;
}
bool MCGui_MouseIn(double X0, double Y0, double X1, double Y1) { double X, Y; return MCGui_MouseNow(X, Y) && X >= X0 && Y >= Y0 && X < X1 && Y < Y1; }
