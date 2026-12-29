#include "Entity/MCNameTagMesh.h"
#include "Gui/MCTitles.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCModelDraw.h"
#include "Generated/MCFont.generated.h"
#include "Gui/MCFonts.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRichText.h"

namespace
{
struct FLetter { FString Sheet = TEXT("mcfont"); float U0 = 0, V0 = 0, U1 = 0, V1 = 0, Left = 0, Top = 0, Wide = 0, High = 0, Next = 6, Bold = 1, Shadow = 1; }; // one letter, from whichever font has it; Next: where the following one starts, Bold: how much further when bold
FLetter FromFont(const MCGFont::FCGFontGlyph& G) { FLetter L; L.U0 = G.U0; L.V0 = G.V0; L.U1 = G.U1; L.V1 = G.V1; L.Top = G.Top; L.Wide = G.W; L.High = G.H; L.Next = G.Advance; L.Shadow = MCGFont::GFontShadowOffset; return L; }
const TMultiMap<int32, uint16>& ByWidth() { static const TMultiMap<int32, uint16> All = [] { TMultiMap<int32, uint16> M; for (uint32 I = 0; I < MCGFont::GFontGlyphCount; ++I) if (MCGFont::GFontGlyphs[I].Kind != MCGFont::FONT_GLYPH_MISSING) M.Add(MCGFont::GFontGlyphs[I].Advance, MCGFont::GFontGlyphs[I].Cp); return M; }(); return All; }
FLetter LetterOf(uint32 C, bool bScrambled)
{
	if (C == MCFonts::Picture) { FLetter L; L.Next = MCFonts::PictureWide; return L; } const MCGFont::FCGFontGlyph* G = C < 0x10000 ? MCGFont::GFontFindGlyph((uint16)C) : nullptr; FMCWorldGlyph U; if (!G && MCGui_WorldGlyph(C, U)) { FLetter L; L.Sheet = U.Tex; L.U0 = U.U0; L.V0 = U.V0; L.U1 = U.U1; L.V1 = U.V1; L.Left = U.Left; L.Top = 7 - U.Ascent; L.Wide = U.W * U.Scale; L.High = U.H * U.Scale; L.Next = U.Advance; L.Bold = U.Bold; L.Shadow = U.Shadow; return L; }
	if (bScrambled && C != ' ') { TArray<uint16> Same; ByWidth().MultiFind(G ? (int32)G->Advance : 6, Same); if (Same.Num()) G = MCGFont::GFontFindGlyph(Same[FMath::RandHelper(Same.Num())]); } return G ? FromFont(*G) : FLetter(); // another one as wide, a new one every time
}
FColor Rgba(uint32 C) { return FColor((uint8)(C >> 16), (uint8)(C >> 8), (uint8)C, (uint8)(C >> 24)); }
const FBox2D Blank(FVector2D(234 / 512.0, 104 / 1024.0), FVector2D(238 / 512.0, 108 / 1024.0)); // a white spot of the font's sheet
struct FWriter // rectangles in the pose, one mesh for each sheet of letters
{
	const FMCPose& Pose; const FVector2D& Light; FVector N; TMap<FString, FMCModelMesh> Sheets; FWriter(const FMCPose& P, const FVector2D& L) : Pose(P), Light(L), N(P.Normal(0, 0, 1)) {}
	void Quad(const FString& Sheet, float X0, float Y0, float X1, float Y1, float LeanTop, float LeanBottom, double Z, const FBox2D& Uv, const FColor& C) { const FVector P[4] = { Pose.Point(X0 + LeanTop, Y0, Z), Pose.Point(X0 + LeanBottom, Y1, Z), Pose.Point(X1 + LeanBottom, Y1, Z), Pose.Point(X1 + LeanTop, Y0, Z) }; const FVector2D T[4] = { Uv.Min, { Uv.Min.X, Uv.Max.Y }, Uv.Max, { Uv.Max.X, Uv.Min.Y } }; MCVis_Quad(Sheets.FindOrAdd(Sheet), P, T, N, C, Light, false); }
	void Bar(float X0, float Y0, float X1, float Y1, double Z, const FColor& C) { Quad(TEXT("mcfont"), X0, Y0, X1, Y1, 0, 0, Z, Blank, C); }
	void Give(EMCWordsIn In, FMCItemMeshes& Out)
	{
		const TCHAR* Kind = In == EMCWordsIn::Solid ? TEXT("") : In == EMCWordsIn::Through ? TEXT("|s") : TEXT("|a"); for (auto& S : Sheets)
		{
			FMCModelMesh &M = Out.FindOrAdd(S.Key + Kind), &A = S.Value; if (In == EMCWordsIn::Soft) for (int32 I = 0, E = A.T.Num(); I + 2 < E; I += 3) { const int32 P = A.T[I], Q = A.T[I + 1], O = A.T[I + 2]; A.T.Append({ P, O, Q }); } // also from behind
			const int32 B = M.P.Num(); for (const int32 I : A.T) M.T.Add(B + I); M.P.Append(A.P); M.N.Append(A.N); M.UV.Append(A.UV); M.L.Append(A.L); M.C.Append(A.C);
		}
	}
};
constexpr double PaperAt = -0.01, HaloAt = -0.5, ShadeAt = 0, WordsAt = 0.03, LinesAt = 0.01; // depth, in pixels
}

float MCWords_Width(const FMCRichText& Text) { float W = 0; for (const FMCTextRun& R : Text) MCFonts::Each(R.Text, [&](int32, int32, uint32 C) { const FLetter L = LetterOf(C, false); W += L.Next + (R.bBold ? L.Bold : 0); return true; }); return FMath::CeilToFloat(W); }
void MCWords_Paper(const FBox2D& Area, const FMCPose& Pose, const FMCWordsLook& Look, const FVector2D& Light, FMCItemMeshes& Out) { if (!Look.Paper.A) return; FWriter W(Pose, Light); W.Bar((float)Area.Min.X, (float)Area.Min.Y, (float)Area.Max.X, (float)Area.Max.Y, PaperAt, Look.Paper); W.Give(Look.In, Out); }
void MCWords_Draw(const FMCRichText& Text, const FMCPose& Pose, float X, float Y, const FMCWordsLook& Look, const FVector2D& Light, FMCItemMeshes& Out)
{
	FWriter W(Pose, Light); if (Look.Paper.A) W.Bar(X - 1, Y - 1, X + MCWords_Width(Text), Y + 9, PaperAt, Look.Paper); float At = X; for (const FMCTextRun& R : MCText_Visual(Text))
	{
		FColor C = Look.Ink; if (R.bHasColor) { C = Rgba((uint32)R.Color); C.A = Look.Ink.A; } FColor Dark((uint8)(C.R / 4), (uint8)(C.G / 4), (uint8)(C.B / 4), C.A); const bool bShade = R.bHasShadowColor || Look.bShade; if (R.bHasShadowColor) { Dark = Rgba((uint32)R.ShadowColor); Dark.A = (uint8)(Dark.A * C.A / 255); } const double Front = bShade ? WordsAt : 0; const float Began = At;
		MCFonts::Each(R.Text, [&](int32, int32, uint32 Ch)
		{
			const FLetter L = LetterOf(Ch, R.bObfuscated); const float Fat = R.bBold ? 0.1f : 0, Top = L.Top, Low = Top + L.High, LeanTop = R.bItalic ? 1 - Top / 4 : 0, LeanBottom = R.bItalic ? 1 - Low / 4 : 0; const FBox2D Uv(FVector2D(L.U0, L.V0), FVector2D(L.U1, L.V1)); // slanted by a quarter
			auto Put = [&](float Dx, float Dy, double Z, const FColor& Ink) { for (int32 Twice = 0; Twice <= (int32)R.bBold; ++Twice) { const float X0 = At + Dx + L.Left + Twice * L.Bold; W.Quad(L.Sheet, X0 - Fat, Y + Dy + Top - Fat, X0 + L.Wide + Fat, Y + Dy + Low + Fat, LeanTop, LeanBottom, Z + Twice * 0.001, Uv, Ink); } };
			if (L.Wide > 0) { if (Look.Halo.A) for (int32 I = 0; I < 9; ++I) if (I != 4) Put((I % 3 - 1) * L.Shadow, (I / 3 - 1) * L.Shadow, HaloAt, Look.Halo); if (bShade) Put(L.Shadow, L.Shadow, ShadeAt, Dark); Put(0, 0, Front, C); } At += L.Next + (R.bBold ? L.Bold : 0); return true;
		});
		for (const float Line : { 3.5f, 8.0f }) if (Line < 5 ? R.bStrikethrough : R.bUnderlined) { const float X0 = Began == X ? Began - 1 : Began, D = MCGFont::GFontShadowOffset; if (bShade) W.Bar(X0 + D, Y + Line + D, At + D, Y + Line + 1 + D, LinesAt, Dark); W.Bar(X0, Y + Line, At, Y + Line + 1, Front + LinesAt, C); }
	}
	W.Give(Look.In, Out);
}

void MCNameTag_Mesh(const FMCRichText& Name, const FMCRichText* Below, const FVector& Over, bool bSneaks, bool bEars, const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	constexpr int32 Crouching = 5; constexpr double Pixel = 0.025, Above = 0.5, Lines = 9 * 1.15, Duck = 0.3; const float Paper = ((uint32)MCTextBackgroundArgb(0.25f) >> 24) / 255.0f; const bool bLow = Ctx.Int(MCKey::Entity::DATA_POSE) == Crouching && (Ctx.Type == TEXT("player") || Ctx.Type == TEXT("mannequin")); const FVector2D Bright(FMath::Max(Ctx.Light.X, 32.0), FMath::Max(Ctx.Light.Y, 32.0)); // never quite dark
	auto Line = [&](const FMCRichText& Text, double Up) // white and solid where one sees it, and pale through walls; whoever sneaks is not seen through walls
	{
		FMCPose P; P.Translate(Over.X, Over.Y + Above + Up * Pixel - (bLow ? Duck * Ctx.R->Scale() : 0), Over.Z); P.Turn(Ctx.Camera); P.Scale(Pixel, -Pixel, Pixel); const float X = -MCWords_Width(Text) / 2, Y = bEars ? -10.0f : 0; FMCWordsLook Look; if (!bSneaks) MCWords_Draw(Text, P, X, Y, Look, Bright, Out);
		Look.Ink.A = (uint8)(FMath::Max((Paper + 0.75f) / 2, 0.5f) * 255); Look.Paper.A = (uint8)(Paper * 255); Look.In = bSneaks ? EMCWordsIn::Soft : EMCWordsIn::Through; MCWords_Draw(Text, P, X, Y, Look, Ctx.Light, Out);
	};
	if (Below) Line(*Below, 0); if (Name.Num()) Line(Name, Below ? Lines : 0);
}
