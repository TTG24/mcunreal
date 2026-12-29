// MCNameTagMesh.cpp — SubmitNodeCollection.submitNameTag (c264/net/minecraft/client/renderer/SubmitNodeCollection.java:121-152),
// nameTag (:154-166) and EntityRenderer.submitNameDisplay (entity/EntityRenderer.java:121-139), with the glyph geometry of
// Font.PreparedTextBuilder (gui/Font.java:193-368) and BakedSheetGlyph (gui/font/glyphs/BakedSheetGlyph.java).
// Emission mechanics follow World/MCSpecialBlocks.cpp DrawText (:81-104); GUI styling rules from Gui/MCGuiDraw.cpp (:171-201).
#include "Entity/MCNameTagMesh.h"
#include "Gui/MCRichText.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCModelDraw.h"
#include "Generated/MCFont.generated.h"
#include "Gui/MCGuiDraw.h" // Q485c: MCGui_WorldGlyph / FMCWorldGlyph, the unifont glyphs for code points mcfont does not cover

namespace
{
	struct FMCNameTagEffect { float X0, Y0, X1, Y1; FColor C, Sh; bool bSh; }; // underline / strikethrough quad in font pixels; Sh/bSh: the style shadow_color (Font.java:345-353)

	// Font.width = Mth.ceil(splitter.stringWidth) (Font.java:121-131); per char glyph.info().getAdvance(style.isBold())
	// (Font.java:40, StringSplitter.java:50-56), getAdvance(bold) = getAdvance() + (bold ? 1 : 0) (GlyphInfo.java:6-12);
	// uncovered codepoints fall back to SpecialGlyphs.MISSING advance 6 (MCGFont.generated.h:287-296).
	// Q485c: code points mcfont does not cover take the unifont advance like the GUI does (MCGuiDraw.cpp Find :982-989,
	// UnihexProvider.java:294-296 advance = width/2 + 1, bold adds getBoldOffset 0.5 (:304-306)), so the sum is a float, ceiled like Font.width.
	int32 MCTagWidth(const FMCRichText& Text)
	{
		float W = 0;
		for (const FMCTextRun& R : Text) for (const TCHAR Ch : R.Text)
		{
			const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch);
			if (G) W += (float)G->Advance + (R.bBold ? 1.0f : 0.0f);
			else { FMCWorldGlyph UG; W += MCGui_WorldGlyph((uint32)(uint16)Ch, UG) ? UG.Advance + (R.bBold ? UG.Bold : 0.0f) : 6.0f + (R.bBold ? 1.0f : 0.0f); }
		}
		return FMath::CeilToInt(W);
	}

	// FontSet.missingGlyph after reload (FontSet.java:87): SpecialGlyphs.MISSING baked, the 5x8 edge box (SpecialGlyphs.java:14-21),
	// advance 6 (SpecialGlyphs.java:43-45 = image width + 1). INVISIBLE_MISSING_GLYPH (:31-43) is only the pre-reload placeholder.
	const MCGFont::FCGFontGlyph* MCTagMissingGlyph()
	{
		for (uint32 i = 0; i < MCGFont::GFontGlyphCount; ++i) if (MCGFont::GFontGlyphs[i].Kind == MCGFont::FONT_GLYPH_MISSING) return &MCGFont::GFontGlyphs[i];
		return nullptr;
	}

	// Font.getGlyph obfuscated branch (Font.java:86-95): codepoint != 32 -> targetWidth = Mth.ceil(getAdvance(false)),
	// glyph = glyphSource.getRandomGlyph(random, targetWidth). Candidates = glyphsByWidth (FontSet.java:103-114: provider
	// glyphs keyed by ceil advance, zero-pixel glyphs included, SpecialGlyphs.MISSING excluded); empty list -> the missing box
	// glyph (FontSet.java:160-163). The pick is random every frame in vanilla; FMath::RandHelper matches MCGuiDraw.cpp:188.
	const MCGFont::FCGFontGlyph* MCTagObfuscated(uint16 Cp, bool& bDraw)
	{
		const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph(Cp);
		const int32 Target = G ? (int32)G->Advance : 6;
		TArray<uint16> Cand;
		for (uint32 i = 0; i < MCGFont::GFontGlyphCount; ++i)
			if (MCGFont::GFontGlyphs[i].Advance == Target && MCGFont::GFontGlyphs[i].Kind != MCGFont::FONT_GLYPH_MISSING) Cand.Add(MCGFont::GFontGlyphs[i].Cp);
		bDraw = true;
		return Cand.Num() ? MCGFont::GFontFindGlyph(Cand[FMath::RandHelper(Cand.Num())]) : MCTagMissingGlyph();
	}

	// One submitted text (SubmitNodeCollection.java:136-148 -> nameTag :154-166 -> TextFeatureRenderer.Content.Text(x, y, name,
	// dropShadow = false, color, backgroundColor, outlineColor = 0), rendered by Font.PreparedTextBuilder.visit :304-329):
	// background quad first (z = -0.01), glyphs (BakedSheetGlyph.render :113-135), then the underline/strikethrough effects (z = 0.01).
	// bSolid picks the mesh key: "mcfont" opaque vs "mcfont|a" translucent, as MCVis_Part does for textures (MCVisualCtx.h:30-33).
	void MCTagSubmitText(const FMCRichText& Written, const FMCPose& Pose, const FMCNameTagLayer& L, const FVector2D& Light, bool bSolid, bool bThrough, FMCItemMeshes& Out)
	{
		const FMCRichText Text = MCText_Visual(Written);
		const FString Suf = bSolid ? TEXT("") : bThrough ? TEXT("|s") : TEXT("|a"); // "|a", "|s": vertex alpha is opacity; Q485c: the suffix the unifont page keys share
		Out.Reserve(Out.Num() + 24); // M must not move when a unifont page key is added below (at most 15 pages of one suffix)
		FMCModelMesh& M = Out.FindOrAdd(TEXT("mcfont") + Suf); const int32 T0 = M.T.Num();
		TMap<FString, int32> UniT0; // Q485c: first triangle of this submit in each unifont page mesh, for the "|a" flip at the end
		const FVector N = Pose.Normal(0, 0, 1); // font +Z after the camera rotation and the y-flip scale
		// mcfont.png white 4x4 texel at (234,104) in the 512x1024 atlas: the font BACKGROUND (SpecialGlyphs.WHITE) glyph
		// (MCDeathScreen.cpp:148-158, FontSet.java:88 whiteGlyph).
		const FVector2D BU0(234.0f / 512.0f, 104.0f / 1024.0f), BU1(238.0f / 512.0f, 108.0f / 1024.0f);
		struct FG { float X; const MCGFont::FCGFontGlyph* G; FMCWorldGlyph UG; bool bUni; FColor C, Sh; bool bBold, bItalic, bDraw, bSh; }; // Q485c: bUni -> the glyph comes from unifont (UG), drawn in its own page mesh
		TArray<FG, TInlineAllocator<64>> Gs; TArray<FMCNameTagEffect, TInlineAllocator<16>> Fx;
		float X = L.X; bool bFirst = true;
		for (const FMCTextRun& R : Text)
		{
			// getTextColor (Font.java:335-343): a style colour replaces the RGB, the layer's alpha is kept.
			const uint32 BaseRGB = ((uint32)L.Text.R << 16) | ((uint32)L.Text.G << 8) | L.Text.B;
			const uint32 RGB = R.bHasColor ? ((uint32)R.Color & 0xFFFFFFu) : BaseRGB;
			const FColor C((uint8)(RGB >> 16), (uint8)(RGB >> 8), (uint8)RGB, L.Text.A);
			// Font.getShadowColor (Font.java:345-353): a style shadow_color scales with the text alpha (as8BitChannel = Mth.floor)
			// and is drawn even with dropShadow = false; without it the nameTag shadow is 0 (SubmitNodeCollection.java:164).
			FColor Sh(0, 0, 0, 0); bool bSh = false;
			if (R.bHasShadowColor)
			{
				const uint32 SC = (uint32)R.ShadowColor; const float TA = (float)C.A / 255.0f, SAA = (float)(SC >> 24) / 255.0f;
				Sh = TA != 1.0f ? FColor((uint8)(SC >> 16), (uint8)(SC >> 8), (uint8)SC, (uint8)FMath::FloorToInt(TA * SAA * 255.0f)) : FColor((uint8)(SC >> 16), (uint8)(SC >> 8), (uint8)SC, (uint8)(SC >> 24));
				bSh = true;
			}
			for (const TCHAR Ch : R.Text)
			{
				const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch);
				FMCWorldGlyph UG; const bool bUni = !G && MCGui_WorldGlyph((uint32)(uint16)Ch, UG); // Q485c: unifont for the code points mcfont does not cover, like the GUI (MCGuiDraw.cpp Find :982-989)
				bool bDraw = G != nullptr || bUni; // DrawText precedent (MCSpecialBlocks.cpp:94): uncovered codepoints draw nothing, advance 6
				if (R.bObfuscated && Ch != TEXT(' ') && !bUni) G = MCTagObfuscated((uint16)Ch, bDraw); // Font.java:89-91, space (32) excluded; an obfuscated unifont char keeps its own glyph, the mcfont candidate list carries no unifont widths
				const float Adv = bUni ? UG.Advance + (R.bBold ? UG.Bold : 0.0f) : (G ? (float)G->Advance : 6.0f) + (R.bBold ? 1.0f : 0.0f); // accept :270-276, GlyphInfo.getAdvance(bold); unifont bold adds 0.5 (UnihexProvider.java:304-306)
				const float E0 = bFirst ? X - 1.0f : X; bFirst = false; // effectX0 = position == 0 ? x - 1 : x (Font.java:277-278)
				Gs.Add({ X, G, UG, bUni, C, Sh, R.bBold, R.bItalic, bDraw, bSh });
				if (R.bStrikethrough) Fx.Add({ E0, L.Y + 3.5f, X + Adv, L.Y + 4.5f, C, Sh, bSh }); // Font.java:288-292, the effect carries the shadow color and the glyph shadowOffset (BakedSheetGlyph.java:189-193)
				if (R.bUnderlined) Fx.Add({ E0, L.Y + 8.0f, X + Adv, L.Y + 9.0f, C, Sh, bSh }); // Font.java:294-298
				X += Adv;
			}
		}
		const float Total = X - L.X; // background right = max(x + advance) over the single line (markBackground :233-241, lineHeight 9 :33)
		// visit (:304-329): the background effect is created first at z = -0.01 with backgroundColor, only when its alpha != 0.
		if (L.Background.A != 0)
		{
			const float BX0 = L.X - 1.0f, BY0 = L.Y - 1.0f, BX1 = L.X + Total, BY1 = L.Y + 9.0f;
			const FVector Pos[4] = { Pose.Point(BX0, BY1, -0.01), Pose.Point(BX1, BY1, -0.01), Pose.Point(BX1, BY0, -0.01), Pose.Point(BX0, BY0, -0.01) };
			const FVector2D UV[4] = { { BU0.X, BU0.Y }, { BU0.X, BU1.Y }, { BU1.X, BU1.Y }, { BU1.X, BU0.Y } }; // buildEffect mapping (BakedSheetGlyph.java:161-174)
			MCVis_Quad(M, Pos, UV, N, L.Background, Light, false);
		}
		for (const FG& g : Gs)
		{
			if (!g.bDraw) continue;
			if (g.bUni) // Q485c: unifont glyph in its own mesh keyed by the page texture (UniFind mirrors it, MCGuiDraw.cpp:325-335)
			{
				if (g.UG.W == 0) continue;
				const FString UK = g.UG.Tex + Suf; FMCModelMesh& UM = Out.FindOrAdd(UK);
				if (!UniT0.Contains(UK)) UniT0.Add(UK, UM.T.Num()); // the triangles this submit adds to that page mesh
				// BakedSheetGlyph.render (:113-135) at the unifont metrics: up = 7 - ascent = 0, height = H * Scale = 8, width = W * Scale
				// (the GUI Glyph, MCGuiDraw.cpp:1101); shadow/bold offset 0.5 instead of the mcfont 1 (UnihexProvider.java:299-306).
				const float Ex = g.bBold ? 0.1f : 0.0f, Up = 7.0f - g.UG.Ascent, Dn = Up + (float)g.UG.H * g.UG.Scale;
				const float ShT = g.bItalic ? 1.0f - 0.25f * Up : 0.0f, ShB = g.bItalic ? 1.0f - 0.25f * Dn : 0.0f;
				const int32 NP = g.bBold ? 2 : 1;
				for (int32 Pass = 0; Pass < NP + (g.bSh ? NP : 0); ++Pass)
				{
					const bool bShadowPass = g.bSh && Pass < NP; // shadow copies first (renderChar :85-100)
					const float SO = bShadowPass ? g.UG.Shadow : 0.0f;
					const float Z = bShadowPass ? (Pass ? 0.001f : 0.0f) : (Pass - NP ? 0.031f : 0.03f); // renderChar :93, :102, :109
					const float X0 = g.X + SO + g.UG.Left + (Pass % NP ? g.UG.Bold : 0.0f), X1 = X0 + (float)g.UG.W * g.UG.Scale;
					const FVector Pos[4] = { Pose.Point(X0 + ShT - Ex, L.Y + SO + Up - Ex, Z), Pose.Point(X0 + ShB - Ex, L.Y + SO + Dn + Ex, Z), Pose.Point(X1 + ShB + Ex, L.Y + SO + Dn + Ex, Z), Pose.Point(X1 + ShT + Ex, L.Y + SO + Up - Ex, Z) };
					const FVector2D UV[4] = { { g.UG.U0, g.UG.V0 }, { g.UG.U0, g.UG.V1 }, { g.UG.U1, g.UG.V1 }, { g.UG.U1, g.UG.V0 } };
					MCVis_Quad(UM, Pos, UV, N, bShadowPass ? g.Sh : g.C, Light, false);
				}
				continue;
			}
			if (!g.G || g.G->W == 0) continue; // the space glyph has no pixels (W = 0, MCGFont.generated.h:46)
			// BakedSheetGlyph.render (:113-135): y0 = y + top, y1 = y0 + pixelHeight; italic shears the top/bottom edge pairs by
			// 1 - 0.25*y; bold adds extra = 0.1 thickness and renderChar (:74-111) draws a second copy at x + boldOffset = 1.
			// renderChar (:85-107): the style shadow_color copies come first at x + y + shadowOffset (z 0 / 0.001), then the
			// main glyph at depth 0.03 (flat = false, TextFeatureRenderer.java:74); dropShadow = false (SubmitNodeCollection.java:164).
			const float Ex = g.bBold ? 0.1f : 0.0f, Up = (float)g.G->Top, Dn = Up + (float)g.G->H;
			const float ShT = g.bItalic ? 1.0f - 0.25f * Up : 0.0f, ShB = g.bItalic ? 1.0f - 0.25f * Dn : 0.0f;
			const int32 NP = g.bBold ? 2 : 1;
			for (int32 Pass = 0; Pass < NP + (g.bSh ? NP : 0); ++Pass)
			{
				const bool bShadowPass = g.bSh && Pass < NP; // shadow copies first (renderChar :85-100)
				const float SO = bShadowPass ? MCGFont::GFontShadowOffset : 0.0f;
				const float Z = bShadowPass ? (Pass ? 0.001f : 0.0f) : (Pass - NP ? 0.031f : 0.03f); // renderChar :93, :102, :109
				const float X0 = g.X + SO + (Pass % NP ? 1.0f : 0.0f), X1 = X0 + (float)g.G->W;
				const FVector Pos[4] = { Pose.Point(X0 + ShT - Ex, L.Y + SO + Up - Ex, Z), Pose.Point(X0 + ShB - Ex, L.Y + SO + Dn + Ex, Z), Pose.Point(X1 + ShB + Ex, L.Y + SO + Dn + Ex, Z), Pose.Point(X1 + ShT + Ex, L.Y + SO + Up - Ex, Z) };
				const FVector2D UV[4] = { { g.G->U0, g.G->V0 }, { g.G->U0, g.G->V1 }, { g.G->U1, g.G->V1 }, { g.G->U1, g.G->V0 } };
				MCVis_Quad(M, Pos, UV, N, bShadowPass ? g.Sh : g.C, Light, false);
			}
		}
		for (const FMCNameTagEffect& E : Fx) // visit (:304-329): the effects are submitted after all glyphs
		{
			const FVector2D UV[4] = { { BU0.X, BU0.Y }, { BU0.X, BU1.Y }, { BU1.X, BU1.Y }, { BU1.X, BU0.Y } };
			if (E.bSh) // renderEffect (:152-158): the shadow copy first at shadowOffset (z = effect.depth = 0.01), then depth += 0.03
			{
				const float SO = MCGFont::GFontShadowOffset;
				const FVector Pos[4] = { Pose.Point(E.X0 + SO, E.Y1 + SO, 0.01), Pose.Point(E.X1 + SO, E.Y1 + SO, 0.01), Pose.Point(E.X1 + SO, E.Y0 + SO, 0.01), Pose.Point(E.X0 + SO, E.Y0 + SO, 0.01) };
				MCVis_Quad(M, Pos, UV, N, E.Sh, Light, false);
			}
			const float EZ = E.bSh ? 0.04f : 0.01f; // renderEffect :155: depth += 0.03 after the shadow copy
			const FVector Pos[4] = { Pose.Point(E.X0, E.Y1, EZ), Pose.Point(E.X1, E.Y1, EZ), Pose.Point(E.X1, E.Y0, EZ), Pose.Point(E.X0, E.Y0, EZ) };
			MCVis_Quad(M, Pos, UV, N, E.C, Light, false);
		}
		if (!bSolid && !bThrough) // "|a" is one-sided
		{
			const int32 N0 = M.T.Num(); for (int32 i = T0; i + 2 < N0; i += 3) { const int32 A = M.T[i], B = M.T[i + 1], D = M.T[i + 2]; M.T.Append({ A, D, B }); }
			for (const TPair<FString, int32>& U : UniT0) { FMCModelMesh& UM = Out.FindOrAdd(U.Key); for (int32 i = U.Value; i + 2 < UM.T.Num(); i += 3) { const int32 A = UM.T[i], B = UM.T[i + 1], D = UM.T[i + 2]; UM.T.Append({ A, D, B }); } } // Q485c: the unifont "|a" meshes are one-sided too
		}
	}
}

void MCNameTag_Mesh(const FMCRichText& Name, const FMCRichText* Score, const FVector& Attach, bool bDiscrete, bool bDeadmau5, float BackgroundOpacity, const FMCVisualCtx& Ctx, FMCItemMeshes& SeeThrough, FMCItemMeshes& Normal)
{
	// camera.orientation (SubmitNodeCollection.java:134 poseStack.rotate(Quaternion)) as axis-angle for FMCPose.RotAxis,
	// which multiplies M * R(axis, angle) exactly like PoseStack.rotate (MCModelDraw.h:18).
	FQuat Q = Ctx.Camera; FVector Axis(Q.X, Q.Y, Q.Z); double AngleRad;
	if (Q.W < 0) { Axis = -Axis; AngleRad = 2.0 * FMath::Acos(FMath::Clamp((float)-Q.W, -1.0f, 1.0)); }
	else AngleRad = 2.0 * FMath::Acos(FMath::Clamp((float)Q.W, -1.0f, 1.0));
	// Sneak state from the synched pose ordinal 5 = PoseCrouching (MCEntityRender.cpp:31, DATA_POSE key). Only Avatars
	// (players, mannequins) change dimensions when crouching: Avatar.getDefaultDimensions returns the CROUCHING row
	// with height 1.5 instead of the standing 1.8 (Avatar.java:18,21,31-33,66-68), scaled by the Scale attribute
	// (LivingEntity.java:3733-3734); every other entity keeps its dimensions (LivingEntity.java:3737-3739), so only
	// Avatars lower the NAME_TAG attachment (EntityAttachment.java:9,25 AT_HEIGHT = (0, height, 0)).
	const bool bSneaking = Ctx.Int(MCKey::Entity::DATA_POSE) == 5;
	const bool bAvatar = Ctx.Type.EndsWith(TEXT("player")) || Ctx.Type.EndsWith(TEXT("mannequin"));
	const float CrouchDrop = bSneaking && bAvatar && Ctx.R ? MCNameTagCrouchDrop * Ctx.R->Scale() : 0.0F;
	// Solid pass light: LightCoordsUtil.lightCoordsWithEmission(coords, 2) (m264/net/minecraft/util/LightCoordsUtil.java:56-64):
	// max(level, 2) per channel; Ctx.Light is already level x 16 (MCVisualCtx.h:21), so emission 2 = 32.
	const FVector2D EmitLight(FMath::Max(Ctx.Light.X, 32.0), FMath::Max(Ctx.Light.Y, 32.0));
	auto Submit = [&](const FMCRichText& Text, float YStep)
	{
		TArray<FMCNameTagLayer> Layers; MCNameTag_Layers(MCTagWidth(Text), bDeadmau5, BackgroundOpacity, Layers);
		if (Layers.Num() < 2) return; // MCNameTag_Layers always fills both entries (MCNameTag.cpp:77-78); checked access anyway
		// attach = NAME_TAG fallback AT_HEIGHT (0, height, 0) (EntityAttachment.java:9,25; EntityRenderer.java:271-274),
		// lowered by the Avatar crouch drop in world space (see CrouchDrop above), + 0.5 (SubmitNodeCollection.java:133);
		// the score step is an outer-pose translate in entity space (EntityRenderer.java:131) and adds to the same Y
		// axis, so it composes here.
		FMCPose P; P.Translate(Attach.X, Attach.Y - CrouchDrop + MCNameTagAttachHeight + YStep, Attach.Z); P.RotAxis(Axis, AngleRad); P.Scale(MCNameTagScale, -MCNameTagScale, MCNameTagScale);
		if (!bDiscrete)
		{
			MCTagSubmitText(Text, P, Layers[0], EmitLight, true, false, Normal); // :144 solid pass: color -1, backgroundColor 0, NORMAL, emission light
			MCTagSubmitText(Text, P, Layers[1], Ctx.Light, false, true, SeeThrough); // :145 see-through pass: textColor, backgroundColor, SEE_THROUGH
		}
		else MCTagSubmitText(Text, P, Layers[1], Ctx.Light, false, false, Normal); // :147 discrete: single NORMAL pass with textColor/backgroundColor
	};
	if (Score) Submit(*Score, 0.0F);
	// Java submits the name only when state.nameTag != null (EntityRenderer.java:255-256,263-265); DrawNameTag passes an
	// empty Name when the name distance gate hid it while the score line still shows — submitting it would draw a 1px background quad.
	if (Name.Num() > 0) Submit(Name, Score ? MCNameTagScoreStep : 0.0F); // EntityRenderer.java:129-136: score first, then translate(0, 9*1.15*0.025, 0) for the name
}