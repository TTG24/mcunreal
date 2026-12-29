// MCDisplayVisual.cpp — Display.java client state (tick :152-183, onSyncedDataUpdated :116-137, interpolators :486-509,
// :606-611, :736-748, :1030-1034) and the three DisplayRenderer submitInner passes (c264 DisplayRenderer.java:160-168 blocks,
// :193-204 items, :239-286 text). Glyph geometry follows MCNameTagMesh.cpp:58-101 (Font.PreparedTextBuilder).
#include "Entity/MCDisplayVisual.h"
#include "Gui/MCRichText.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCModelDraw.h"
#include "Gui/MCGuiDraw.h" // Q485c: MCGui_WorldGlyph / FMCWorldGlyph, the unifont glyphs for code points mcfont does not cover
#include "Gui/MCGuiOps.h"
#include "World/MCBlockEmit.h"
#include "World/MCPackItems.h"
#include "World/MCItemModels.h"
#include "Generated/MCFont.generated.h"

namespace
{
	// Mth.lerp (Mth.java:540-542): p0 + alpha * (p1 - p0)
	float MCDisp_Lerp(float Alpha, float P0, float P1) { return P0 + Alpha * (P1 - P0); }

	// Mth.lerpInt (Mth.java:531-533): p0 + Mth.floor(alpha * (p1 - p0)); Mth.floor rounds towards -inf, it does not truncate
	int32 MCDisp_LerpInt(float Alpha, int32 P0, int32 P1) { return P0 + FMath::FloorToInt(Alpha * (float)(P1 - P0)); }

	// ARGB.srgbLerp (ARGB.java:251-257): per-channel Mth.lerpInt on alpha/red/green/blue, packed by ARGB.color (:70-72)
	int32 MCDisp_SrgbLerp(float Alpha, int32 P0, int32 P1)
	{
		const int32 A = MCDisp_LerpInt(Alpha, (int32)((uint32)P0 >> 24), (int32)((uint32)P1 >> 24));
		const int32 R = MCDisp_LerpInt(Alpha, (P0 >> 16) & 0xFF, (P1 >> 16) & 0xFF);
		const int32 G = MCDisp_LerpInt(Alpha, (P0 >> 8) & 0xFF, (P1 >> 8) & 0xFF);
		const int32 B = MCDisp_LerpInt(Alpha, P0 & 0xFF, P1 & 0xFF);
		return ((A & 0xFF) << 24) | ((R & 0xFF) << 16) | ((G & 0xFF) << 8) | (B & 0xFF);
	}

	// Quaternion slerp as used by Transformation.slerp (Display.java:1032); joml slerp: negate B when the dot is negative,
	// near-parallel fallback to lerp + normalise.
	FVector4 MCDisp_Slerp(const FVector4& A, const FVector4& B, float T)
	{
		FVector4 Bb = B; float D = A.X * B.X + A.Y * B.Y + A.Z * B.Z + A.W * B.W;
		if (D < 0.0F) { Bb = -B; D = -D; }
		if (D > 0.9995F) return FMath::Lerp(A, Bb, T).GetSafeNormal();
		const float T0 = FMath::Acos(FMath::Clamp(D, -1.0F, 1.0F)), S0 = FMath::Sin(T0);
		if (FMath::Abs(S0) < 1e-6F) return FMath::Lerp(A, Bb, T).GetSafeNormal();
		return (A * FMath::Sin(T0 - T0 * T) + Bb * FMath::Sin(T0 * T)) / S0;
	}

	// TransformationInterpolator.get (Display.java:1030-1034): progress >= 1 -> current
	// joml Transformation.slerp lerps translation and scale, slerps the two rotations.
	void MCDisp_TransGet(const FVector& TP, const FVector& TC, const FVector4& LP, const FVector4& LC, const FVector& SP, const FVector& SC,
		const FVector4& RP, const FVector4& RC, float Progress, FVector& OT, FVector4& OL, FVector& OS, FVector4& OR)
	{
		if (Progress >= 1.0F) { OT = TC; OL = LC; OS = SC; OR = RC; return; }
		OT = FVector(MCDisp_Lerp(Progress, TP.X, TC.X), MCDisp_Lerp(Progress, TP.Y, TC.Y), MCDisp_Lerp(Progress, TP.Z, TC.Z));
		OL = MCDisp_Slerp(LP, LC, Progress);
		OS = FVector(MCDisp_Lerp(Progress, SP.X, SC.X), MCDisp_Lerp(Progress, SP.Y, SC.Y), MCDisp_Lerp(Progress, SP.Z, SC.Z));
		OR = MCDisp_Slerp(RP, RC, Progress);
	}

	// Apply a synched QUATERNION (wire order x,y,z,w, EntityDataSerializers.java:143) to the pose as axis-angle,
	// the same conversion MCNameTagMesh.cpp:116-118 uses for the camera quaternion.
	void MCDisp_RotQuat(FMCPose& P, const FVector4& Q)
	{
		FVector4 Qn = Q.GetSafeNormal(); if (Qn.W < 0.0F) Qn = -Qn;
		const float S = FMath::Sqrt(FMath::Max(0.0F, 1.0F - Qn.W * Qn.W)); // sin(angle/2)
		if (S < 1e-6F) return; // identity
		P.RotAxis(FVector(Qn.X / S, Qn.Y / S, Qn.Z / S), 2.0 * FMath::Acos(FMath::Clamp((float)Qn.W, -1.0F, 1.0F)));
	}

	// Edge test for onSyncedDataUpdated: both keys absent = no update (the server only sends values differing from the
	// define() defaults), otherwise compare the wire payload.
	bool MCDisp_Same(const FMCMetaValue* A, const FMCMetaValue* B)
	{
		if (!A || !B) return A == B;
		if (A->SerializerId != B->SerializerId || A->IntVal != B->IntVal || A->LongVal != B->LongVal || A->Floats != B->Floats
			|| A->Str != B->Str || A->ItemId != B->ItemId || A->ItemCount != B->ItemCount) return false;
		if (!A->Rich || !B->Rich) return (A->Rich == B->Rich);
		return MCTextString(*A->Rich) == MCTextString(*B->Rich);
	}

	// Font.split at lineWidth: Display.java:977-987 cacheDisplay -> TextDisplayRenderer.java:225-237 splitLines.
	// StringSplitter.LineBreakFinder port (StringSplitter.java:358-433) + split loop (:212-237): width accumulates per char
	// (spaces count too, :389-394); a space records lastSpace; once the width exceeds max(maxWidth, 1) (:370) after a
	// non-zero-width char (:395-396): split at lastSpace skipping the space (:219-221), else at the current char; \n forces
	// a split and is skipped (:218-221). The remainder after the loop is the last line (:231-234).
	void MCDisp_SplitLines(const FMCRichText& Text, int32 MaxW, TArray<FMCRichText>& Out)
	{
		TArray<const FMCTextRun*> Runs; TArray<TCHAR> Chars;
		for (const FMCTextRun& R : Text) for (TCHAR C : R.Text) { Runs.Add(&R); Chars.Add(C); }
		const float Max = (float)FMath::Max(MaxW, 1);
		// Font.width per char = glyph.info().getAdvance(style.isBold()) (Font.java:40, GlyphInfo.java:6-12), MISSING advance 6;
		// Q485c: code points mcfont does not cover take the unifont advance like the GUI (MCGuiDraw.cpp Find :982-989,
		// UnihexProvider.java:294-296 advance = width/2 + 1, bold adds getBoldOffset 0.5 (:304-306))
		auto AdvOf = [](const FMCTextRun* R, TCHAR C)
		{
			const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)C);
			if (G) return (float)((int32)G->Advance + (R->bBold ? 1 : 0));
			FMCWorldGlyph UG;
			if (MCGui_WorldGlyph((uint32)(uint16)C, UG)) return UG.Advance + (R->bBold ? UG.Bold : 0.0f);
			return 6.0f + (R->bBold ? 1.0f : 0.0f);
		};
		auto Cut = [&](int32 A, int32 B, FMCRichText& L)
		{
			const FMCTextRun* Last = nullptr;
			for (int32 i = A; i < B; ++i)
			{
				if (Runs[i] == Last) L.Last().Text.AppendChar(Chars[i]);
				else { FMCTextRun T = *Runs[i]; T.Text = FString(1, &Chars[i]); L.Add(MoveTemp(T)); Last = Runs[i]; }
			}
		};
		int32 Start = 0; bool bForceNewLine = false;
		while (Start < Chars.Num())
		{
			FMCRichText Line; float W = 0.0F; int32 LastSpace = -1; bool bHad = false, bBroke = false;
			for (int32 i = Start; i < Chars.Num(); ++i)
			{
				const TCHAR C = Chars[i]; const float A = AdvOf(Runs[i], C);
				if (C == TEXT('\n')) { Cut(Start, i, Line); Start = i + 1; bBroke = true; bForceNewLine = true; break; } // :387-388
				W += A;
				if (C == TEXT(' ')) LastSpace = i; // :389-391, fallthrough :392-394 so the space width counts
				const bool bOver = bHad && W > Max; // :395: hadNonZeroWidthChar && width > maxWidth
				if (A != 0.0F) bHad = true;         // :396
				if (bOver)
				{
					if (LastSpace != -1) { Cut(Start, LastSpace, Line); Start = LastSpace + 1; } // :399 split at lastSpace, skip the space (:219-221)
					else { Cut(Start, i, Line); Start = i; }                                     // :399 split at the current char
					bForceNewLine = false; // :220 forceNewLine = isNewLine
					bBroke = true; break;
				}
			}
			if (!bBroke) { Cut(Start, Chars.Num(), Line); Start = Chars.Num(); bForceNewLine = false; } // :231-234 remainder = last line
			Out.Add(Line);
		}
		if (Start >= Chars.Num() && bForceNewLine) Out.Add(FMCRichText()); // :235-236 empty remainder after '\n' still emits a line
	}

	// One submitted line (DisplayRenderer.java:283 submitText -> SubmitNodeCollection.java:184-197 -> TextFeatureRenderer
	// renderText :41-55 -> Font.PreparedTextBuilder.accept :270-302 + BakedSheetGlyph.renderChar :74-111). Glyph geometry
	// follows MCNameTagMesh.cpp:58-101; the display additions are the drop shadow (flag 1) and the z depths, flat = false
	// (TextFeatureRenderer.java:74): shadow copy at +1/+1 z = 0 (:87), bold shadow z = 0.001 (:88-100), main z = 0.03 with
	// shadow else 0 (:102-107), bold main z = main + 0.001 (:108-110).
	void MCDisp_Line(const FMCRichText& Written, const FMCPose& P, float X0, float Y, int32 Color, bool bShadow, const FVector2D& Light, FMCItemMeshes& Out, bool bSeeThrough)
	{
		const FMCRichText Line = MCText_Visual(Written); const uint32 Alpha = ((uint32)Color >> 24) & 0xFFu;
		const bool bSolid = !bSeeThrough && Alpha == 255; // canRenderAsSolid (SubmitNodeCollection.java:176-181, :217): the per-line backgroundColor is 0 (:283)
		const FString Suf = bSolid ? TEXT("") : bSeeThrough ? TEXT("|s") : TEXT("|a"); // the mesh key suffix per solidity (MCNameTagMesh.cpp MCTagSubmitText)
		Out.Reserve(Out.Num() + 24); // M must not move when a unifont page key is added below (at most 15 pages of one suffix)
		FMCModelMesh& M = Out.FindOrAdd(TEXT("mcfont") + Suf);
		const int32 T0 = M.T.Num();
		TMap<FString, int32> UniT0; // Q485c: first triangle of this submit in each unifont page mesh, for the one-sided flip at the end
		const FVector N = P.Normal(0, 0, 1);
		const FVector2D BU0(234.0 / 512.0, 104.0 / 1024.0), BU1(238.0 / 512.0, 108.0 / 1024.0); // mcfont white texel (MCNameTagMesh.cpp:52-54)
		auto ToColor = [](int32 C) { return FColor((uint8)(C >> 16), (uint8)(C >> 8), (uint8)C, (uint8)(C >> 24)); };
		// ARGB.scaleRGB(C, 0.25F) (ARGB.java:138-149): alpha kept, channels (int)(c * 0.25F) truncation clamped 0..255
		auto ScaleQ = [](int32 C) { return (int32)((((C >> 24) & 0xFF) << 24) | (FMath::Clamp((int)(((C >> 16) & 0xFF) * 0.25F), 0, 255) << 16) | (FMath::Clamp((int)(((C >> 8) & 0xFF) * 0.25F), 0, 255) << 8) | FMath::Clamp((int)((C & 0xFF) * 0.25F), 0, 255)); };
		struct FG { float X; const MCGFont::FCGFontGlyph* G; FMCWorldGlyph UG; bool bUni; int32 C, SC; bool bBold, bItalic, bDraw; }; // Q485c: UG/bUni = unifont glyph when mcfont has none
		struct FE { float X0, Y0, X1, Y1; int32 C, SC; }; // underline / strikethrough in font px
		TArray<FG, TInlineAllocator<64>> Gs; TArray<FE, TInlineAllocator<16>> Fx;
		float X = X0; bool bFirst = true;
		for (const FMCTextRun& R : Line)
		{
			const int32 C = R.bHasColor ? ((Color & (int32)0xFF000000) | (R.Color & 0xFFFFFF)) : Color; // getTextColor (Font.java:335-343): style colour replaces the RGB, alpha kept
			const int32 SC = bShadow ? ScaleQ(C) : 0; // getShadowColor (Font.java:345-354); the style shadow-colour branch needs a Style field FMCTextRun has not
			for (const TCHAR Ch : R.Text)
			{
				const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch);
				FMCWorldGlyph UG; const bool bUni = !G && MCGui_WorldGlyph((uint32)(uint16)Ch, UG); // Q485c: unifont fallback like the GUI Find (MCGuiDraw.cpp:977-989)
				bool bDraw = G != nullptr || bUni;
				if (R.bObfuscated && Ch != TEXT(' ') && !bUni) // Font.java:89-91: random glyph of the same ceil advance, space (32) excluded; unifont keeps its own glyph (the mcfont candidate list has no unifont widths)
				{
					const int32 Target = G ? (int32)G->Advance : 6; // Mth.ceil(getAdvance(false)) (Font.java:90), MISSING advance 6
					TArray<uint16> Cand;
					for (uint32 i = 0; i < MCGFont::GFontGlyphCount; ++i)
						if (MCGFont::GFontGlyphs[i].Advance == Target && MCGFont::GFontGlyphs[i].Kind != MCGFont::FONT_GLYPH_MISSING) Cand.Add(MCGFont::GFontGlyphs[i].Cp);
					if (Cand.Num() == 0) { bDraw = false; G = nullptr; } // FontSet.java:160-163: no candidate -> missingGlyph (SpecialGlyphs.MISSING, advance 6); nothing drawn per MCNameTagMesh.cpp:39
					else G = MCGFont::GFontFindGlyph(Cand[FMath::RandHelper(Cand.Num())]);
				}
				const float Adv = bUni ? UG.Advance + (R.bBold ? UG.Bold : 0.0F) : (G ? (float)G->Advance : 6.0F) + (R.bBold ? 1.0F : 0.0F); // Font.java:276 getAdvance(bold); unifont advance width/2+1 + boldOffset 0.5 (UnihexProvider.java:294-296,304-306)
				const float E0 = bFirst ? X - 1.0F : X; bFirst = false; // effectX0 (Font.java:277-278), per submitted line
				Gs.Add({ X, G, UG, bUni, C, SC, R.bBold, R.bItalic, bDraw });
				if (R.bStrikethrough) Fx.Add({ E0, Y + 3.5F, X + Adv, Y + 4.5F, C, SC }); // Font.java:288-292
				if (R.bUnderlined) Fx.Add({ E0, Y + 8.0F, X + Adv, Y + 9.0F, C, SC });    // Font.java:294-298
				X += Adv; // Font.java:300
			}
		}
		auto GlyphQuad = [&](float GX, float GY, float Z, const MCGFont::FCGFontGlyph* G, const FColor& Col, bool Bold, bool Italic)
		{
			const float Ex = Bold ? 0.1F : 0.0F, Up = (float)G->Top, Dn = Up + (float)G->H; // extraThickness (BakedSheetGlyph.java:137-139), y0 = y + up, y1 = y0 + height (:126-127)
			const float ShT = Italic ? 1.0F - 0.25F * Up : 0.0F, ShB = Italic ? 1.0F - 0.25F * Dn : 0.0F; // shearTop/Bottom (:128-129, :141-147)
			const float X1 = GX + (float)G->W;
			const FVector Pos[4] = { P.Point(GX + ShT - Ex, GY + Up - Ex, Z), P.Point(GX + ShB - Ex, GY + Dn + Ex, Z), P.Point(X1 + ShB + Ex, GY + Dn + Ex, Z), P.Point(X1 + ShT + Ex, GY + Up - Ex, Z) };
			const FVector2D UV[4] = { { G->U0, G->V0 }, { G->U0, G->V1 }, { G->U1, G->V1 }, { G->U1, G->V0 } };
			MCVis_Quad(M, Pos, UV, N, Col, Light, false);
		};
		auto UniQuad = [&](float GX, float GY, float Z, const FMCWorldGlyph& UG, const FColor& Col, bool Bold, bool Italic, FMCModelMesh& UM) // Q485c: GUI Glyph metrics for unifont (MCGuiDraw.cpp:1097-1109) at Scale 0.5 (UnihexProvider.java:314-316)
		{
			const float Ex = Bold ? 0.1F : 0.0F, Up = 7.0F - UG.Ascent, Dn = Up + (float)UG.H * UG.Scale; // top = 7 - ascent (MCGuiDraw.cpp:1101), bottom = top + h * scale (:1102)
			const float ShT = Italic ? 1.0F - 0.25F * Up : 0.0F, ShB = Italic ? 1.0F - 0.25F * Dn : 0.0F; // shearTop/Bottom (:1104-1105)
			const float X0 = GX + UG.Left, X1 = X0 + (float)UG.W * UG.Scale; // right = left + width * scale (:1102)
			const FVector Pos[4] = { P.Point(X0 + ShT - Ex, GY + Up - Ex, Z), P.Point(X0 + ShB - Ex, GY + Dn + Ex, Z), P.Point(X1 + ShB + Ex, GY + Dn + Ex, Z), P.Point(X1 + ShT + Ex, GY + Up - Ex, Z) };
			const FVector2D UV[4] = { { UG.U0, UG.V0 }, { UG.U0, UG.V1 }, { UG.U1, UG.V1 }, { UG.U1, UG.V0 } }; // cell uvs, V top-down like G->U0..V1 (:1103)
			MCVis_Quad(UM, Pos, UV, N, Col, Light, false);
		};
		for (const FG& g : Gs)
		{
			if (!g.bDraw) continue;
			if (g.bUni) // Q485c: unifont glyph in its own page mesh, same pass order as the mcfont path
			{
				if (g.UG.W == 0) continue;
				const FString UK = g.UG.Tex + Suf; FMCModelMesh& UM = Out.FindOrAdd(UK);
				if (!UniT0.Contains(UK)) UniT0.Add(UK, UM.T.Num()); // first triangle of this submit in the page mesh
				const FColor CC = ToColor(g.C), SCc = ToColor(g.SC);
				if (g.SC != 0)
				{
					UniQuad(g.X + g.UG.Shadow, Y + g.UG.Shadow, 0.0F, g.UG, SCc, g.bBold, g.bItalic, UM);              // shadowOffset 0.5 (UnihexProvider.java:299-301)
					if (g.bBold) UniQuad(g.X + g.UG.Bold + g.UG.Shadow, Y + g.UG.Shadow, 0.001F, g.UG, SCc, true, g.bItalic, UM);
				}
				const float Z = g.SC != 0 ? 0.03F : 0.0F;
				UniQuad(g.X, Y, Z, g.UG, CC, g.bBold, g.bItalic, UM);
				if (g.bBold) UniQuad(g.X + g.UG.Bold, Y, Z + 0.001F, g.UG, CC, true, g.bItalic, UM); // boldOffset 0.5 (UnihexProvider.java:304-306)
				continue;
			}
			if (!g.G || g.G->W == 0) continue; // the space glyph has no pixels (MCNameTagMesh.cpp:88)
			const FColor CC = ToColor(g.C), SCc = ToColor(g.SC);
			if (g.SC != 0) // hasShadow = shadowColor != 0 (BakedSheetGlyph.java:269-271)
			{
				GlyphQuad(g.X + 1.0F, Y + 1.0F, 0.0F, g.G, SCc, g.bBold, g.bItalic);             // shadowOffset 1.0 (GlyphInfo.java:14-16), z = 0 (renderChar :87)
				if (g.bBold) GlyphQuad(g.X + 2.0F, Y + 1.0F, 0.001F, g.G, SCc, true, g.bItalic); // boldOffset + shadowOffset, zFighter, forced bold (:88-100)
			}
			const float Z = g.SC != 0 ? 0.03F : 0.0F; // depth (:102-105)
			GlyphQuad(g.X, Y, Z, g.G, CC, g.bBold, g.bItalic);                            // :107
			if (g.bBold) GlyphQuad(g.X + 1.0F, Y, Z + 0.001F, g.G, CC, true, g.bItalic); // :108-110 boldOffset 1.0 (GlyphInfo.java:10-12)
		}
		auto EffQuad = [&](const FE& E, float Off, float Z, const FColor& Col) // buildEffect (BakedSheetGlyph.java:161-174)
		{
			const FVector Pos[4] = { P.Point(E.X0 + Off, E.Y1 + Off, Z), P.Point(E.X1 + Off, E.Y1 + Off, Z), P.Point(E.X1 + Off, E.Y0 + Off, Z), P.Point(E.X0 + Off, E.Y0 + Off, Z) };
			const FVector2D UV[4] = { { BU0.X, BU0.Y }, { BU0.X, BU1.Y }, { BU1.X, BU1.Y }, { BU1.X, BU0.Y } };
			MCVis_Quad(M, Pos, UV, N, Col, Light, false);
		};
		for (const FE& E : Fx) // visit (Font.java:314-322): the effects are submitted after all glyphs
		{
			float Z = 0.01F; // effect.depth (Font.java:290, :296)
			if (E.SC != 0) { EffQuad(E, 1.0F, Z, ToColor(E.SC)); Z += 0.03F; } // renderEffect shadow copy (:153-156)
			EffQuad(E, 0.0F, Z, ToColor(E.C));                                 // :158
		}
		if (!bSolid && !bSeeThrough)
		{
			const int32 N0 = M.T.Num(); for (int32 i = T0; i + 2 < N0; i += 3) { const int32 A = M.T[i], B = M.T[i + 1], D = M.T[i + 2]; M.T.Append({ A, D, B }); } // "|a" is one-sided (MCNameTagMesh.cpp:108)
			for (const TPair<FString, int32>& U : UniT0) { FMCModelMesh& UM = Out.FindOrAdd(U.Key); for (int32 i = U.Value; i + 2 < UM.T.Num(); i += 3) { const int32 A = UM.T[i], B = UM.T[i + 1], D = UM.T[i + 2]; UM.T.Append({ A, D, B }); } } // Q485c: the unifont page meshes flip the same way
		}
	}
}

bool FMCDisplayVisual::Handles(const FString& Type)
{
	return Type == TEXT("block_display") || Type == TEXT("item_display") || Type == TEXT("text_display"); // Display.java:542, :643, :789 subclasses
}

void FMCDisplayVisual::Tick(const FMCEntityRecord& R)
{
	++TickCount; // the entity tickCount Display.java:163 uses for interpolationStartClientTick, 20 Hz
	// onSyncedDataUpdated (Display.java:116-137) by edge: a key absent in both frames never fired (define() default not sent),
	// a key appearing or changing fires.
	auto Changed = [&R, this](int32 Key) { return !MCDisp_Same(R.Metadata.Find(Key), PrevMeta.Find(Key)); };
	if (Changed(MCKey::Display::DATA_TRANSFORMATION_INTERPOLATION_START_DELTA_TICKS_ID)) bUpdateStartTick = true;           // :122-124
	if (Changed(MCKey::Display::DATA_TRANSFORMATION_INTERPOLATION_DURATION_ID)) bUpdateInterpolationDuration = true;         // :130-132
	bool bRender = false;
	// RENDER_STATE_IDS (Display.java:68-77) -> updateRenderState (:134-136)
	for (const int32 Key : { MCKey::Display::DATA_TRANSLATION_ID, MCKey::Display::DATA_SCALE_ID, MCKey::Display::DATA_LEFT_ROTATION_ID,
		MCKey::Display::DATA_RIGHT_ROTATION_ID, MCKey::Display::DATA_BILLBOARD_RENDER_CONSTRAINTS_ID, MCKey::Display::DATA_BRIGHTNESS_OVERRIDE_ID,
		MCKey::Display::DATA_SHADOW_RADIUS_ID, MCKey::Display::DATA_SHADOW_STRENGTH_ID }) if (Changed(Key)) { bRender = true; break; }
	// Subclass keys also set updateRenderState: BlockDisplay 23 (:562-564), ItemDisplay 23/24 (:667-669), TextDisplay
	// TEXT_RENDER_STATE_IDS 23-27 (:785-787, :808-810). Each display type only ever receives its own subset, so watching
	// all five here is equivalent.
	if (Changed(23) || Changed(24) || Changed(25) || Changed(26) || Changed(27)) bRender = true;
	bUpdateRenderState = bUpdateRenderState || bRender;
	PrevMeta = R.Metadata; // snapshot for the next tick's edge test
	if (bUpdateStartTick)
	{
		bUpdateStartTick = false; // :161
		const FMCMetaValue* V = R.Metadata.Find(MCKey::Display::DATA_TRANSFORMATION_INTERPOLATION_START_DELTA_TICKS_ID);
		InterpolationStartClientTick = TickCount + (V ? V->IntVal : 0); // :162-163 tickCount + getTransformationInterpolationDelay(), default 0
	}
	if (bUpdateInterpolationDuration)
	{
		bUpdateInterpolationDuration = false; // :167
		const FMCMetaValue* V = R.Metadata.Find(MCKey::Display::DATA_TRANSFORMATION_INTERPOLATION_DURATION_ID);
		InterpolationDuration = V ? V->IntVal : 0; // :168 getTransformationInterpolationDuration(), default 0 (:78)
	}
	if (!bUpdateRenderState) return;
	bUpdateRenderState = false; // :172
	const bool bShouldInterpolate = InterpolationDuration != 0; // :173
	auto Vec3 = [&R](int32 Key, const FVector& Def) { const FMCMetaValue* V = R.Metadata.Find(Key); return V && V->Floats.Num() == 3 ? FVector(V->Floats[0], V->Floats[1], V->Floats[2]) : Def; };
	auto Quat = [&R](int32 Key) { const FMCMetaValue* V = R.Metadata.Find(Key); return V && V->Floats.Num() == 4 ? FVector4(V->Floats[0], V->Floats[1], V->Floats[2], V->Floats[3]) : FVector4(0, 0, 0, 1); }; // wire order x,y,z,w (EntityDataSerializers.java:143)
	if (bShouldInterpolate && bHasRenderState)
	{
		// createInterpolatedRenderState (Display.java:497-509): current = previous interpolator at lastProgress (:175, :180)
		FVector4 LL, RR; FVector SS;
		MCDisp_TransGet(TransPrev, TransCur, LeftPrev, LeftCur, ScalePrev, ScaleCur, RightPrev, RightCur, LastProgress, TransPrev, LL, SS, RR); // :498
		LeftPrev = LL; ScalePrev = SS; RightPrev = RR;
		ShadowRadiusPrev = MCDisp_Lerp(LastProgress, ShadowRadiusPrev, ShadowRadiusCur);     // :499, :505 LinearFloatInterpolator
		ShadowStrengthPrev = MCDisp_Lerp(LastProgress, ShadowStrengthPrev, ShadowStrengthCur); // :500, :506
	}
	// Fresh values from the current synched data: createTransformation (:144-150), shadow (:491-493), constants when fresh (:486-495)
	TransCur = Vec3(MCKey::Display::DATA_TRANSLATION_ID, FVector::ZeroVector);   // key 11, default (0,0,0) (:56)
	LeftCur = Quat(MCKey::Display::DATA_LEFT_ROTATION_ID);                       // key 13, identity
	ScaleCur = Vec3(MCKey::Display::DATA_SCALE_ID, FVector::OneVector);          // key 12, default (1,1,1) (:57)
	RightCur = Quat(MCKey::Display::DATA_RIGHT_ROTATION_ID);                     // key 14, identity
	const FMCMetaValue* VR = R.Metadata.Find(MCKey::Display::DATA_SHADOW_RADIUS_ID); ShadowRadiusCur = VR && VR->Floats.Num() ? VR->Floats[0] : 0.0F;   // key 18, default 0 (:81)
	const FMCMetaValue* VS = R.Metadata.Find(MCKey::Display::DATA_SHADOW_STRENGTH_ID); ShadowStrengthCur = VS && VS->Floats.Num() ? VS->Floats[0] : 1.0F; // key 19, default 1 (:82)
	if (!bShouldInterpolate || !bHasRenderState) // createFreshRenderState: constant interpolators, prev = cur = fresh (:486-495)
	{ TransPrev = TransCur; LeftPrev = LeftCur; ScalePrev = ScaleCur; RightPrev = RightCur; ShadowRadiusPrev = ShadowRadiusCur; ShadowStrengthPrev = ShadowStrengthCur; }
	bHasRenderState = true;
	// TextDisplay.updateRenderSubState (Display.java:940-949): same pattern for the text interpolators
	const FMCMetaValue* VO = R.Metadata.Find(MCKey::Display_TextDisplay::DATA_TEXT_OPACITY_ID); const int32 FreshOpacity = VO ? VO->IntVal : -1; // key 26 BYTE, default -1 (:801)
	const FMCMetaValue* VB = R.Metadata.Find(MCKey::Display_TextDisplay::DATA_BACKGROUND_COLOR_ID); const int32 FreshBg = VB ? VB->IntVal : 1073741824; // key 25 INT, default 1073741824 (:800)
	if (bShouldInterpolate && bHasTextState)
	{
		TextOpacityPrev = MCDisp_LerpInt(LastProgress, TextOpacityPrev, TextOpacityCur); // :967 previous.textOpacity.get, LinearIntInterpolator (:743-748)
		BackgroundPrev = MCDisp_SrgbLerp(LastProgress, BackgroundPrev, BackgroundCur);   // :966 ColorInterpolator.get = ARGB.srgbLerp (:606-611)
	}
	else { TextOpacityPrev = FreshOpacity; BackgroundPrev = FreshBg; } // createFreshTextRenderState: constants (:955-963)
	TextOpacityCur = FreshOpacity; BackgroundCur = FreshBg;
	bHasTextState = true;
}

void FMCDisplayVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	if (!bHasRenderState) return; // renderState == null: nothing submitted (DisplayRenderer.java:86)
	// calculateInterpolationProgress (Display.java:438-449): duration <= 0 returns 1.0F WITHOUT storing lastProgress
	float Progress = 1.0F;
	if (InterpolationDuration > 0)
	{
		const float Ticks = (float)(TickCount - InterpolationStartClientTick) + Ctx.Partial; // :444-445 tickCount - start, + partialTicks
		Progress = FMath::Clamp(Ticks / (float)InterpolationDuration, 0.0F, 1.0F); // Mth.inverseLerp(Ticks, 0, duration) (Mth.java:338-340), clamp :446
		LastProgress = Progress; // :447
	}
	// Camera rotations (DisplayRenderer.java:136-138): camera.xRot()/yRot() in degrees. Camera.setRotation (Camera.java:350-355):
	// rotation = rotationYXZ(PI - yRot*rad, -xRot*rad, 0), FORWARDS = (0,0,-1) -> forward = (-cos x sin y, -sin x, cos x cos y),
	// hence x = asin(-F.Y), y = atan2(-F.X, F.Z). F = X.Camera (MCEntityActor.cpp:483) applied to (0,0,1).
	const FVector F = Ctx.Camera.RotateVector(FVector(0, 0, -1)); // with (0, 0, 1), the way back, every text that turns to the player showed its back (until 1.0.1)
	const float CamYRot = FMath::RadiansToDegrees(FMath::Atan2(-F.X, F.Z));
	const float CamXRot = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-F.Y, -1.0F, 1.0F)));
	// calculateOrientation (DisplayRenderer.java:98-108): rotationYXZ(yaw, pitch, 0) = Ry(yaw) * Rx(pitch); transformYRot(c) = c - 180
	// (:110-112), transformXRot(c) = -c (:114-116). poseStack.rotate(q) multiplies M by q on the right = FMCPose Deg(YP) then Deg(XP).
	FMCPose P;
	switch (Ctx.Int(MCKey::Display::DATA_BILLBOARD_RENDER_CONSTRAINTS_ID)) // key 15 BYTE, default FIXED (Display.java:60, :201)
	{
	case 1: P.Deg(YP, 180.0 - CamYRot); P.Deg(XP, Ctx.XRot); break;  // VERTICAL (:102, :513): yaw = -(camYRot - 180)
	case 2: P.Deg(YP, -Ctx.YRot); P.Deg(XP, -CamXRot); break;         // HORIZONTAL (:101, :514): pitch = transformXRot = -camXRot
	case 3: P.Deg(YP, 180.0 - CamYRot); P.Deg(XP, -CamXRot); break;   // CENTER (:103-105, :515)
	default: P.Deg(YP, -Ctx.YRot); P.Deg(XP, Ctx.XRot); break;        // FIXED (:100, :512); BY_ID out of bounds -> ZERO = FIXED (:518-519)
	}
	// submit (:91-92): mulPose(transformation.get(progress)); Transformation = translation * leftRotation * scale * rightRotation (:144-150)
	FVector T, S; FVector4 LQ, RQ;
	MCDisp_TransGet(TransPrev, TransCur, LeftPrev, LeftCur, ScalePrev, ScaleCur, RightPrev, RightCur, Progress, T, LQ, S, RQ);
	P.Translate(T.X, T.Y, T.Z);
	MCDisp_RotQuat(P, LQ);
	P.Scale(S.X, S.Y, S.Z);
	MCDisp_RotQuat(P, RQ);
	// state.lightCoords (:93): brightness override (DisplayRenderer.java:64-72), LightCoordsUtil.block = packed >> 4 & 15,
	// sky = packed >> 20 & 15, levels x 16 (MCVisualCtx.h:21). Key 16 INT, default -1 (Display.java:64).
	FVector2D Light = Ctx.Light;
	const int32 Bright = Ctx.Int(MCKey::Display::DATA_BRIGHTNESS_OVERRIDE_ID, -1);
	if (Bright != -1) Light = FVector2D((float)(((Bright >> 4) & 15) * 16), (float)(((Bright >> 20) & 15) * 16));
	// Glow colour override (key 22 INT, default -1, Display.java:66): EntityRenderer.java:240-242 outlineColor = appearsGlowing ?
	// ARGB.opaque(getTeamColor()) : 0; getTeamColor (Display.java:481-484) returns the override when != -1. Actor-side glow, comment per card.
	// Shadows evaluated per frame (DisplayRenderer.java:74-82): interpolator .get(progress), LinearFloat = Mth.lerp (Display.java:736-741)
	ShadowRadius = MCDisp_Lerp(Progress, ShadowRadiusPrev, ShadowRadiusCur);
	ShadowStrength = MCDisp_Lerp(Progress, ShadowStrengthPrev, ShadowStrengthCur);
	if (Ctx.Type == TEXT("block_display"))
	{
		// BlockDisplayRenderer.submitInner (DisplayRenderer.java:160-168): blockModel.submit(pose, lightCoords, NO_OVERLAY, outlineColor)
		MCBlock_Emit((uint32)Ctx.Int(MCKey::Display_BlockDisplay::DATA_BLOCK_STATE_ID), P, Light, Out, 255); // key 23, default air (Display.java:556)
		return;
	}
	if (Ctx.Type == TEXT("item_display"))
	{
		// ItemDisplayRenderer.submitInner (DisplayRenderer.java:193-204)
		const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(MCKey::Display_ItemDisplay::DATA_ITEM_STACK_ID) : nullptr; // key 23, default empty (Display.java:660)
		if (V && V->ItemCount > 0) // :200 !state.item.isEmpty()
		{
			FMCPose IP = P;
			IP.Deg(YP, 180.0); // :201 poseStack.rotate(Axis.YP, PI)
			const FMCItemTints DT = MCPackItem_With(MCItemModels::TintsOf(V->Dye, V->bHasPotion, V->PotionColor, V->FireworkExplosion, V->bFoil, V->BannerPatterns, V->BaseColor), *V); // the stack's own colours, glint and model
			MCItemModels::Emit(V->ItemId, (EMCItemContext)FMath::Clamp(Ctx.Int(MCKey::Display_ItemDisplay::DATA_ITEM_DISPLAY_ID), 0, 9), IP, Light, Out, FVector::ZeroVector, 255, &DT); // :202 item.submit; ItemDisplayContext ids 0-9 (Display.java:661, :664-670)
		}
		return;
	}
	// TextDisplayRenderer.submitInner (DisplayRenderer.java:239-286)
	if (!bHasTextState) return; // hasSubState (:86): textRenderState == null until the first update edge (Display.java:942-946)
	const int32 Flags = Ctx.Int(MCKey::Display_TextDisplay::DATA_STYLE_FLAGS_ID); // key 27 BYTE, default 0 (Display.java:802)
	const bool bSeeThrough = (Flags & 2) != 0; // :248 FLAG_SEE_THROUGH (:774)
	const bool bDefaultBg = (Flags & 4) != 0;  // :250 FLAG_USE_DEFAULT_BACKGROUND (:775)
	const bool bShadow = (Flags & 1) != 0;     // :251 FLAG_SHADOW (:772)
	const int32 Align = (Flags & 8) != 0 ? 0 : ((Flags & 16) != 0 ? 2 : 1); // getAlign (Display.java:989-995): ALIGN_LEFT 8 (:776), ALIGN_RIGHT 16 (:776), else CENTER
	const int32 Opacity = (int8)MCDisp_LerpInt(Progress, TextOpacityPrev, TextOpacityCur); // :253 (byte) cast, LinearIntInterpolator (Display.java:743-748, :971)
	int32 BgColor;
	if (bDefaultBg) BgColor = ((int)(0.25F * 255.0F)) << 24; // :255-257: getBackgroundOpacity default 0.25 (OptionsRenderState.java:33-34), (int) truncation -> 63
	else BgColor = MCDisp_SrgbLerp(Progress, BackgroundPrev, BackgroundCur); // :259 ColorInterpolator = ARGB.srgbLerp (Display.java:606-611, :972)
	// cacheDisplay (Display.java:977-987) -> splitLines (DisplayRenderer.java:225-237): font.split at lineWidth (key 24, default 200,
	// Display.java:799); width = maxLineWidth = max of the per-line advance sums (font.width, Font.java:121-131)
	const FMCMetaValue* TV = Ctx.R ? Ctx.R->Metadata.Find(MCKey::Display_TextDisplay::DATA_TEXT_ID) : nullptr; // key 23 COMPONENT, default empty (Display.java:795)
	TArray<FMCRichText> Lines;
	if (TV && TV->Rich) MCDisp_SplitLines(*TV->Rich, Ctx.Int(MCKey::Display_TextDisplay::DATA_LINE_WIDTH_ID, 200), Lines);
	TArray<int32> LineW; int32 Width = 0;
	for (const FMCRichText& Line : Lines)
	{
		float W = 0;
		for (const FMCTextRun& R : Line) for (TCHAR C : R.Text)
		{
			const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)C);
			if (G) W += (float)G->Advance + (R.bBold ? 1.0F : 0.0F);
			else { FMCWorldGlyph UG; W += MCGui_WorldGlyph((uint32)(uint16)C, UG) ? UG.Advance + (R.bBold ? UG.Bold : 0.0F) : 6.0F + (R.bBold ? 1.0F : 0.0F); } // Q485c: unifont advance + boldOffset 0.5 (UnihexProvider.java:294-296,304-306), must match MCDisp_SplitLines AdvOf
		}
		const int32 WI = FMath::CeilToInt(W); // Font.width = Mth.ceil of the advance sum (Font.java:121-131)
		LineW.Add(WI); Width = FMath::Max(Width, WI); // :231-232
	}
	const int32 Height = Lines.Num() * 10 - 1; // :267-270 lineSpacing 1, lineHeight = 9 + 1, height = lines * lineHeight - 1
	P.Deg(YP, 180.0);                                            // :264 pose.rotate(PI, 0, 1, 0)
	P.Scale(-0.025, -0.025, -0.025);                              // :265
	P.Translate(1.0 - (double)Width / 2.0, -(double)Height, 0.0); // :271 1.0F - width / 2.0F, -height; division by 2 is exact in float and double alike
	{ // the text pipelines cull (RenderPipeline.java:388 default true): from behind there is no text and no background. Right x down of a text points away from whoever can read it
		const FVector O0 = P.Point(0, 0, 0); if ((FVector::CrossProduct(P.Point(1, 0, 0) - O0, P.Point(0, 1, 0) - O0) | (Ctx.CameraPos - Ctx.At - O0)) >= 0.0) return;
	}
	if (BgColor != 0) // :272-274 submitTextBackground(pose, -1, -1, width, height, backgroundColor, mode, light)
	{
		// StandaloneBackground (SubmitNodeCollection.java:210) is not Content.Text so never solid (:176-181): seeThrough or texts list
		FMCModelMesh& M = Out.FindOrAdd(bSeeThrough ? TEXT("mcfont|s") : TEXT("mcfont|a"));
		const int32 T0 = M.T.Num();
		const FVector N = P.Normal(0, 0, 1);
		const FVector2D BU0(234.0 / 512.0, 104.0 / 1024.0), BU1(238.0 / 512.0, 108.0 / 1024.0); // mcfont white texel (MCNameTagMesh.cpp:52-54)
		const FVector Pos[4] = { P.Point(-1.0, (double)Height, -0.01), P.Point((double)Width, (double)Height, -0.01), P.Point((double)Width, -1.0, -0.01), P.Point(-1.0, -1.0, -0.01) }; // buildEffect vertex order (BakedSheetGlyph.java:161-174), prepareBackground z = -0.01 (Font.java:82-84)
		const FVector2D UV[4] = { { BU0.X, BU0.Y }, { BU0.X, BU1.Y }, { BU1.X, BU1.Y }, { BU1.X, BU0.Y } };
		const FColor BC((uint8)(BgColor >> 16), (uint8)(BgColor >> 8), (uint8)BgColor, (uint8)(BgColor >> 24));
		MCVis_Quad(M, Pos, UV, N, BC, Light, false);
		if (!bSeeThrough) { const int32 N0 = M.T.Num(); for (int32 i = T0; i + 2 < N0; i += 3) { const int32 A = M.T[i], B = M.T[i + 1], D = M.T[i + 2]; M.T.Append({ A, D, B }); } } // "|a" is one-sided (MCNameTagMesh.cpp:108)
	}
	float Y = 0.0F; // :262
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		float Offset;
		if (Align == 0) Offset = 0.0F;                               // :278 LEFT
		else if (Align == 2) Offset = (float)(Width - LineW[i]);     // :279 RIGHT: width - line.width()
		else Offset = (float)Width / 2.0F - (float)LineW[i] / 2.0F;  // :280 CENTER
		const int32 TextColor = (int)(((uint32)Opacity << 24) | 16777215u); // :283 textOpacity << 24 | 16777215, the byte sign-extends to int
		MCDisp_Line(Lines[i], P, Offset, Y, TextColor, bShadow, Light, Out, bSeeThrough); // :283 submitText(pose, offset, y, line, shadow, mode, light, color, 0, 0)
		Y += 10.0F; // :284 y += lineHeight
	}
}