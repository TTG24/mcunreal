#include "World/MCSpecialBlocks.h"
#include "Render/MCPlainView.h"
#include "Render/MCSectionGraph.h" // FMCCullFrustum
#include "MCMat.h"
#include "Player/MCOptions.h"
#include "MCUltra.h"
#include "World/MCChunkMesher.h"
#include "Render/MCLook.h"
#include "Net/MCRegistryData.h"
#include "Entity/MCSkins.h"
#include "MCUnreal.h"
#include "Entity/MCModelDraw.h"
#include "Generated/MCFont.generated.h"
#include "ProceduralMeshComponent.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCStructureBoxes.h" // Q324: structure box + test instance gizmos (BlockEntityWithBoundingBoxRenderer / TestInstanceRenderer)
#include "World/MCModels.h"
#include "Player/MCPhysics.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCWorldManager.h"
#include "World/MCSpinningMob.h"
#include "World/MCVaultItem.h"
#include "World/MCNbtItem.h"
#include "World/MCPackItems.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h"
#include "Render/MCGlint.h" // Q316: MCGlintScale::Entity = ENTITY_GLINT_TEXTURING 0.5 (TextureTransform.java:14)
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h" // Q450: MCSoundManager::Play + EMCSoundSource for BellBlockEntity.tick :69 BELL_RESONATE
#include "World/MCParticles.h" // Q450: MCParticles::Add + mcp::ParticleOptions for showBellParticles :150
#include "Net/MCTagStore.h" // Q450: GMCTags.Has minecraft:raiders (entity.is(EntityTypeTags.RAIDERS), BellBlockEntity.java:121,157)
#include "Gui/MCGuiDraw.h" // Q480: MCGui_Split / MCGui_Width — Font.split / Font.width for the sign lines (AbstractSignRenderer.java:56-58)
#include "Gui/MCRichText.h" // Q480: MCRichText_FromNbt (component NBT -> styled runs), MCText_NeedsBidi / MCText_VisualOrder (Font.java:149-151)
#include "Gui/MCTooltip.h" // Q480: MCLang, the translatable-component resolver as MCConnection.cpp:2830
#include "Misc/SecureHash.h" // Q262 entry 2: FMD5 for the offline-profile UUID derivation
#include "Render/MCChunkActor.h" // Q323: AMCChunkActor crack state (OverlayBX..OverlayStage / RemoteCracks, MCChunkActor.h:155,158) + SpecialMesh owner
#include "Render/MCTextureUtil.h" // Q323: MCDecodePngToBGRA / MCCreateTextureFromBGRA / MCVecTexPathFromCVar for the BE crack texture
#include "Materials/Material.h" // Q323: UMaterial + MP_EmissiveColor / MP_Opacity property names (same include set as MCChunkActor.cpp:18-35)
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionConstant.h"
#include "MaterialDomain.h" // UE 5.9: EMaterialDomain moved here (MCChunkActor.cpp:32)
#include "UObject/Package.h" // GetTransientPackage() complete type (MCChunkActor.cpp:30)
#include "UObject/UnrealType.h"
#include "Engine/Texture2D.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MCUnrealPlayerController.h" // Q323: GMCameraType, 0 = first person (sign outline isOutlineVisible)
#include "Player/MCHand.h" // Q323: GMCHand.bUsing/UseItemId + FMCItemUse::Spyglass (player.isScoping, sign outline)

// Q262 entry 2: the item draw path carries no per-stack identity; the last-seen head profile skin per
// item id lives in the MCConnection.cpp side table (GMCHeadItemSkin, filled from the "profile" component).
void MCSpecial_HeadSkinOf(int32 ItemId, FString& OutSkin);

using mcm::Mth;

namespace
{
	struct FState // the client half of a block entity
	{
		TSharedPtr<FNbtTag> Nbt;
		bool bOpen = false; float Open = 0, OpenO = 0;                 // chest lid, shulker lid, book
		int32 BellTicks = -1, BellDir = 0;
		int64 BellLastRing = 0; TArray<int32> BellNearby; bool bBellResonating = false; int32 BellResonationTicks = 0; // Q450 BellBlockEntity.java:29-35 lastRingTimestamp / nearbyEntities / resonating / resonationTicks
		int32 PotStyle = -1; int64 PotAt = 0; // decorated pot wobble: WobbleStyle ordinal (-1 = none) and the tick it started (DecoratedPotBlockEntity.java:167-175)
		float Rot = 0, RotO = 0, RotT = 0, Flip = 0, FlipO = 0, FlipT = 0, FlipA = 0; int32 Time = 0;
		int32 Frame = 0, Ticks = 0; float Turn = 0; bool bActive = false; // conduit: frame blocks, age, rotation
		int32 Anim = 0;                                               // powered dragon and piglin heads
		EMCSpecial Kind = EMCSpecial::None; uint32 State = 0;         // set every Draw from the chunk's block list
		FMCSpinningMobSpin Spin; FMCVaultClient Vault;                // spawner display-mob spin (:211), vault item spin (VaultClientData.java:19-20)
	};
	TMap<FIntVector, FState> GStates;
	TSet<FIntVector> GTables, GPowered, GConduits, GSpinners; // blocks that animate by themselves
	TMap<FIntPoint, int32> GChunkVersion; int32 GTicks = 0; // by chunk: bumped when anything changes outside a remesh (one number for all chunks until 2026-12-28: every message about one sign built the special blocks of all chunks again)
	FRandomStream GRandom(1234);

	EMCSpecial KindOfName(const FString& N)
	{
		if (N == TEXT("chest") || N.EndsWith(TEXT("_chest"))) return EMCSpecial::Chest;
		if (N == TEXT("shulker_box") || N.EndsWith(TEXT("_shulker_box"))) return EMCSpecial::Shulker;
		if (N.EndsWith(TEXT("_skull")) || N.EndsWith(TEXT("_head"))) return N == TEXT("piston_head") ? EMCSpecial::None : EMCSpecial::Skull;
		if (N.EndsWith(TEXT("_banner"))) return EMCSpecial::Banner;
		if (N == TEXT("decorated_pot")) return EMCSpecial::Pot; if (N == TEXT("bell")) return EMCSpecial::Bell; if (N == TEXT("enchanting_table")) return EMCSpecial::EnchantTable;
		if (N == TEXT("lectern")) return EMCSpecial::Lectern; if (N == TEXT("conduit")) return EMCSpecial::Conduit;
		if (N.EndsWith(TEXT("copper_golem_statue"))) return EMCSpecial::Statue; if (N.EndsWith(TEXT("_sign"))) return EMCSpecial::Sign;
		if (N == TEXT("campfire") || N == TEXT("soul_campfire")) return EMCSpecial::Campfire; if (N.EndsWith(TEXT("_shelf"))) return EMCSpecial::Shelf;
		if (N == TEXT("spawner")) return EMCSpecial::Spawner; if (N == TEXT("trial_spawner")) return EMCSpecial::TrialSpawner; if (N == TEXT("vault")) return EMCSpecial::Vault; // SpawnerRenderer / TrialSpawnerRenderer / VaultRenderer
		if (N == TEXT("suspicious_sand") || N == TEXT("suspicious_gravel")) return EMCSpecial::Brushable; // BrushableBlockRenderer.java:20
		if (N == TEXT("potent_sulfur")) return EMCSpecial::Ticker; // only ticks
		if (N == TEXT("beacon")) return EMCSpecial::Beacon; if (N == TEXT("end_portal")) return EMCSpecial::EndPortal; if (N == TEXT("end_gateway")) return EMCSpecial::Gateway;
		if (N == TEXT("structure_block")) return EMCSpecial::Structure; if (N == TEXT("test_instance_block")) return EMCSpecial::TestInstance; // Q324: BlockEntityWithBoundingBoxRenderer.java:27 / TestInstanceRenderer.java:29
		return N.EndsWith(TEXT("_wall_skull")) || N.EndsWith(TEXT("_wall_head")) ? EMCSpecial::Skull : EMCSpecial::None;
	}

	const FMCBlockState& StateOf(uint32 Id) { static const FMCBlockState E; const FMCBlockState* S = GMCBlockRegistry.GetState(Id); return S ? *S : E; }
	FString Prop(const FMCBlockState& S, const TCHAR* K, const TCHAR* Def = TEXT("")) { const FString* V = S.Props.Find(K); return V ? *V : FString(Def); }
	int32 Dir6(const FString& D) { return D == TEXT("down") ? 0 : D == TEXT("up") ? 1 : D == TEXT("north") ? 2 : D == TEXT("south") ? 3 : D == TEXT("west") ? 4 : 5; }
	float YRotOf(const FString& D) { return D == TEXT("south") ? 0.0f : D == TEXT("west") ? 90.0f : D == TEXT("north") ? 180.0f : 270.0f; } // Direction.toYRot
	FIntVector StepOf(int32 D) { static const FIntVector S[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; return S[D]; }
	int32 DyeOf(const FString& N) { static const TCHAR* C[16] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") }; for (int32 i = 0; i < 16; ++i) if (N == C[i]) return i; return -1; }
	FString Bare(FString S) { S.RemoveFromStart(TEXT("minecraft:")); return S; }
	FString MCSpecialPotTexture(const FString& Sherd, const FString& Pattern) // DecoratedPotRenderer.getSideSprite: the item's PROVIDES_POTTERY_PATTERN -> DecoratedPotPattern.assetId
	{
		const FString Own = Pattern.IsEmpty() ? Sherd.Replace(TEXT("_pottery_sherd"), TEXT("")) : Bare(Pattern); FString Asset = MCReg_Str(MCReg_Find(TEXT("decorated_pot_pattern"), Own), TEXT("asset_id")), Ns, Path;
		if (Asset.IsEmpty()) return TEXT("decorated_pot/") + (Pattern.IsEmpty() ? Sherd.Replace(TEXT("_sherd"), TEXT("_pattern")) : Own + TEXT("_pottery_pattern")); if (!Asset.Split(TEXT(":"), &Ns, &Path)) Path = Asset; return (Ns.IsEmpty() || Ns == TEXT("minecraft") ? FString() : Ns + TEXT(":")) + TEXT("decorated_pot/") + Path;
	}
	float LerpO(float O, float N, float P) { return O + (N - O) * P; }

	// A layer instance shared by all blocks of a kind; its pose is reset before each use.
	mcm::ModelPart* Part(const char* Layer)
	{
		static TMap<FString, TUniquePtr<mcm::ModelPart>> M; const FString K(Layer); if (auto* P = M.Find(K)) return P->Get();
		auto It = mcm::Layers().find(Layer); if (It == mcm::Layers().end()) { UE_LOG(LogMCUnreal, Warning, TEXT("SPECIAL: no model layer %hs"), Layer); return M.Add(K, nullptr).Get(); }
		return M.Add(K, MakeUnique<mcm::ModelPart>(It->second)).Get();
	}
	void Reset(mcm::ModelPart* P) { P->resetPose(); for (auto& C : P->Children) Reset(C.get()); }

	// Q480: TextOf (the plain-text flatten) is gone with the new DrawText - the sign lines now go through
	// MCRichText_FromNbt / MCGui_Split / MCTextString (Gui/MCRichText.h, Gui/MCGuiOps.h:12).

	// Q323 CrumblingOverlay: destroy stage (0..9, -1 none) for one BE at world MC coords, read from the
	// chunk actor that owns the SpecialMesh. Java: each BE renderer submits a CrumblingOverlay built from
	// state.breakProgress while the block is being mined (ChestRenderer.java:98-103; the progress byte is
	// set in LevelExtractor.java:315-324). Local entry = AMCChunkActor OverlayBX/BY/BZ/Stage (private bare
	// ints, MCChunkActor.h:155, driven by SetDestroyOverlay :668-686); remote entries = RemoteCracks
	// (:158), folded to the max stage per position by UMCWorldManager::TickRemoteCracks (MCWorldManager.cpp:458-481).
	// Private non-UPROPERTY members are unreachable by name/reflection here, so read them by offset
	// (unity build, header layout fixed): OverlayBX..OverlayStage are 4 consecutive int32, then RemoteCracks.
	int32 MCSpecial_CrackStage(const AMCChunkActor* A, int32 WX, int32 WY, int32 WZ)
	{
		if (!A) return -1;
		const int32* O = (const int32*)((const uint8*)A + offsetof(AMCChunkActor, OverlayBX));
		if (O[0] == WX && O[1] == WY && O[2] == WZ && O[3] >= 0) return FMath::Clamp(O[3], 0, 9);
		int32 Best = -1;
		const TArray<AMCChunkActor::FMCRemoteCrack>& R = *(const TArray<AMCChunkActor::FMCRemoteCrack>*)((const uint8*)A + offsetof(AMCChunkActor, RemoteCracks));
		for (const AMCChunkActor::FMCRemoteCrack& C : R) if (C.X == WX && C.Y == WY && C.Z == WZ && C.Stage > Best) Best = C.Stage;
		return Best >= 0 ? FMath::Clamp(Best, 0, 9) : -1;
	}

	struct FBuild
	{
		TMap<FString, FMCModelMesh> Meshes; FVector2D Light; FVector Origin; double Lift = 0; // key = texture, "|t" suffix = translucent
		const AMCChunkActor* Actor = nullptr; int32 CrackStage = -1; // Q323: SpecialMesh owner + the current block's destroy stage, set per block at the DrawOne entry
		FMCModelMesh& For(const FString& Tex) { return Meshes.FindOrAdd(Tex); }
		// Q323: while the BE is mined the same triangles also go into "mcdestroy": white vertex color and
		// FULL_BRIGHT light (SubmitNodeCollection.java:361-374, as MCAppendCrackCube MCChunkActor.cpp:624),
		// UV U remapped to the stage-N tile of the 160x16 mcdestroy.png strip (tile n at U in
		// [n/10,(n+1)/10], MCChunkActor.cpp:588,623), Lift + 0.00625 = the vanilla 0.1 model-unit cube
		// inflation (MCChunkActor.cpp:581-586) so the cracks win the depth test against the BE surface.
		void Add(const mcm::ModelPart* P, const FMCPose& Ps, const FString& Tex, const FColor& Tint = FColor::White) { if (!P) return; FMCModelMesh& M = For(Tex); MCModel_Emit(*P, Ps, Tint, 255, Lift, M, Origin); while (M.L.Num() < M.P.Num()) M.L.Add(Light); if (CrackStage >= 0 && CrackStage <= 9) { FMCModelMesh& D = For(TEXT("mcdestroy")); const int32 V = D.P.Num(); MCModel_Emit(*P, Ps, FColor::White, 255, Lift + 0.00625, D, Origin); while (D.L.Num() < D.P.Num()) D.L.Add(FVector2D(240, 240)); MCModel_CrackUV(D, V, CrackStage); } }
	};

	// bOutline = state.drawOutline (AbstractSignRenderer.java:69, set per block pos in extractRenderState :110
	// from isOutlineVisible :86-95). Outline color rules, submitSignText :63-75: glowing black dye -> always
	// BLACK_TEXT_OUTLINE_COLOR -988212 (:26,:67); glowing otherwise -> DARK_TEXT_COLORS (:31 ARGB.scaleRGB
	// 0.4F of BRIGHT) when drawOutline, else 0; non-glowing -> 0 (:74). The 8 neighbours at +-1 glyph unit
	// are Font.prepare8xTextOutline (Font.java:60-76, glyph shadowOffset default 1.0, GlyphInfo.java); Java
	// draws the main text with POLYGON_OFFSET (:81), here the outline sits 0.5 glyph units behind (z -0.5).
	void DrawText(FBuild& B, FMCPose Ps, const FNbtTag* Side, int32 LineHeight, int32 MaxWidth, bool bOutline) // AbstractSignRenderer.submitSignText
	{
		const FNbtTag* Msg = Side ? Side->Find(TEXT("messages")) : nullptr; if (!Msg) return;
		static const int32 Bright[16] = { -1, -38881, -65281, -6635315, -256, -4194560, -38476, -8355712, -2894893, -16711681, -6283024, -16776961, -7650029, -16711936, -65536, -16777216 };
		const FNbtTag* Col = Side->Find(TEXT("color")); const FNbtTag* Glow = Side->Find(TEXT("has_glowing_text")); const bool bGlow = Glow && Glow->B != 0;
		const int32 Dye = Col ? FMath::Max(0, DyeOf(Col->Str)) : 15; const int32 C = Bright[Dye]; const float K = bGlow ? 1.0f : 0.4f; // signText.getColor(), default black (SignText.java:33); DARK_TEXT_COLORS = scaleRGB(0.4)
		const int32 Base = ((int32)255 << 24) | ((int32)(((C >> 16) & 255) * K) << 16) | ((int32)(((C >> 8) & 255) * K) << 8) | (int32)((C & 255) * K); // the line colour as ARGB: a run's own colour replaces its RGB only (Font.java:335-343 getTextColor)
		B.Meshes.Reserve(B.Meshes.Num() + 24); // M must not move when a unifont page key is added below
		FMCModelMesh& M = B.For(TEXT("mcfont"));
		bool bOut = false; FColor OutTint; // :63-70 outlineColor; DARK entry = ARGB.scaleRGB(BRIGHT, 0.4F) per channel, alpha kept (:31)
		if (bGlow)
		{
			const int32 Oc = Dye == 15 ? -988212 : (bOutline ? ((int32)((C >> 16 & 255) * 0.4f) << 16) | ((int32)((C >> 8 & 255) * 0.4f) << 8) | (int32)((C & 255) * 0.4f) : 0);
			if (Oc != 0) { bOut = true; OutTint = FColor((uint8)((Oc >> 16) & 255), (uint8)((Oc >> 8) & 255), (uint8)(Oc & 255), 255); }
		}
		const FVector2D Light = bGlow ? FVector2D(240, 240) : B.Light; // glowing text is full bright (AbstractSignRenderer.java:79 lightVal 15728880)
		const FVector2D BU0(234.0 / 512.0, 104.0 / 1024.0), BU1(238.0 / 512.0, 108.0 / 1024.0); // the mcfont white 4x4 texel for effect quads (as MCNameTagMesh.cpp:52-54)
		auto ToCol = [](int32 A) { return FColor((uint8)(A >> 16), (uint8)(A >> 8), (uint8)A, (uint8)(A >> 24)); };
		auto Quad = [&](float AX, float AY, float BX, float BY, float CX, float CY, float DX, float DY, float Z, float U0, float V0, float U1, float V1, const FColor& T) // corners TL, BL, BR, TR; v flipped like the atlas
		{
			const int32 V = M.P.Num();
			for (const FVector& P : { Ps.Point(AX, AY, Z), Ps.Point(BX, BY, Z), Ps.Point(CX, CY, Z), Ps.Point(DX, DY, Z) }) { M.P.Add(FVector(P.X, P.Z, P.Y) * 100.0 + B.Origin); M.N.Add(FVector::UpVector); M.C.Add(T); M.L.Add(Light); }
			M.UV.Append({ FVector2D(U0, 1 - V0), FVector2D(U0, 1 - V1), FVector2D(U1, 1 - V1), FVector2D(U1, 1 - V0) }); M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		};
		for (int32 i = 0; i < 4 && i < Msg->List.Num(); ++i)
		{
			// AbstractSignRenderer.java:56-58: the component is parsed with its styles, font.split(input, maxTextLineWidth) and only the first chunk is kept (empty -> EMPTY)
			FMCRichText Rich = MCRichText_FromNbt(*Msg->List[i], [](const FString& Key, const FString& Fallback) { const FString S = MCLang(*Key); return S == Key && !Fallback.IsEmpty() ? Fallback : S; }); // resolver as MCConnection.cpp:2830
			TArray<FMCRichText> Lines; MCGui_Split(Rich, MaxWidth, Lines);
			if (Lines.IsEmpty() || Lines[0].IsEmpty()) continue;
			const FMCRichText& Line = Lines[0];
			const float Y = (float)(i * LineHeight - 4 * LineHeight / 2); // y = i * textLineHeight - signMidpoint, signMidpoint = 4 * textLineHeight / 2 (:54-55)
			bool bPlain = true; // Q480 gaps_font.txt entry 1: the chunk rebuild stays cheap - an unformatted line of bitmap glyphs keeps the present flat path
			for (const FMCTextRun& R : Line) if (R.bHasColor || R.bBold || R.bItalic || R.bUnderlined || R.bStrikethrough || R.bObfuscated || R.bHasShadowColor || MCText_NeedsBidi(R.Text)) { bPlain = false; break; }
			if (bPlain) for (const TCHAR Ch : MCTextString(Line)) { const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch); if (!G || (G->Kind != MCGFont::FONT_GLYPH_BITMAP && G->Kind != MCGFont::FONT_GLYPH_SPACE)) { bPlain = false; break; } } // gaps_font.txt entry 3: a code point without a glyph is not plain either - the rich path draws its 5x8 box
			if (bPlain)
			{
				FString S = MCTextString(Line); while (S.Len() && (int32)MCGFont::GFontWidth(*S) > MaxWidth) S.LeftChopInline(1);
				float X = (float)(-(int32)MCGFont::GFontWidth(*S) / 2);
				for (const TCHAR Ch : S)
				{
					const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch); if (!G) { X += 6; continue; } // Font.java:121-131: a missing glyph advances 6
					if (G->Kind == MCGFont::FONT_GLYPH_BITMAP)
					{
						if (bOut) for (int32 XO = -1; XO <= 1; ++XO) for (int32 YO = -1; YO <= 1; ++YO) if (XO != 0 || YO != 0) Quad(X + XO * MCGFont::GFontShadowOffset, Y + G->Top + YO * MCGFont::GFontShadowOffset, X + XO * MCGFont::GFontShadowOffset, Y + G->Top + G->H + YO * MCGFont::GFontShadowOffset, X + G->W + XO * MCGFont::GFontShadowOffset, Y + G->Top + G->H + YO * MCGFont::GFontShadowOffset, X + G->W + XO * MCGFont::GFontShadowOffset, Y + G->Top + YO * MCGFont::GFontShadowOffset, -0.5f, G->U0, G->V0, G->U1, G->V1, OutTint); // Font.prepare8xTextOutline :57-80: 8 neighbours at the glyph shadowOffset
						Quad(X, Y + G->Top, X, Y + G->Top + G->H, X + G->W, Y + G->Top + G->H, X + G->W, Y + G->Top, 0.0f, G->U0, G->V0, G->U1, G->V1, ToCol(Base));
					}
					X += G->Advance;
				}
				continue;
			}
			// Q480 rich path: Font.PreparedTextBuilder.accept per character (Font.java:270-302), glyph geometry as MCDisplayVisual.cpp:127-202 / MCNameTagMesh.cpp:86-101
			struct FSignCh { uint32 Cp; int32 Run; }; // one TCHAR with the style run it belongs to
			TArray<FSignCh> Chs; bool bBidi = false;
			for (const FMCTextRun& R : Line) bBidi |= MCText_NeedsBidi(R.Text);
			if (!bBidi) { for (int32 r = 0; r < Line.Num(); ++r) for (const TCHAR Ch : Line[r].Text) Chs.Add({ (uint32)(uint16)Ch, r }); }
			else
			{
				// Font.java:149-151: split the runs and Language.getVisualOrder the line (ArabicShaping + Bidi); the MCGuiDraw.cpp:1127-1132 pattern
				FString Joined; TArray<int32> Own;
				for (int32 r = 0; r < Line.Num(); ++r) for (const TCHAR Ch : Line[r].Text) { Joined.AppendChar(Ch); Own.Add(r); }
				MCText_VisualOrder(Joined, [&](uint32 C, int32 At) { Chs.Add({ C, Own[FMath::Min(At, Own.Num() - 1)] }); }); // each char keeps the style at its place in the written text
			}
			const float X0 = (float)((-MCGui_Width(Line)) / 2); // x1 = -font.width(actualLine) / 2, Java int division (AbstractSignRenderer.java:56-58); Font.width = Mth.ceil (Font.java:121-131)
			struct FG { float X; const MCGFont::FCGFontGlyph* G; FMCWorldGlyph UG; bool bUni; int32 C, SC; bool bBold, bItalic, bDraw, bBox; }; // Q485c: UG/bUni = unifont glyph when mcfont has none
			struct FE { float X0, Y0, X1, Y1; int32 C, SC; }; // strikethrough / underline quads in font px
			TArray<FG> Gs; TArray<FE> Fx;
			float X = X0; bool bFirst = true;
			for (const FSignCh& LC : Chs)
			{
				const FMCTextRun& R = Line[LC.Run];
				const int32 CRun = R.bHasColor ? ((Base & (int32)0xFF000000) | (R.Color & 0xFFFFFF)) : Base; // getTextColor (Font.java:335-343): the style colour replaces the RGB, the line alpha is kept; the dye colour only where text has none of its own
				const int32 SC = R.bHasShadowColor ? R.ShadowColor : 0; // getShadowColor (Font.java:345-353): a style shadow_color counts even though the sign passes dropShadow = false (:81); text alpha is 1 so it is returned as-is
				const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)LC.Cp);
				FMCWorldGlyph UG; const bool bUni = !G && MCGui_WorldGlyph(LC.Cp, UG); // Q485c: unifont fallback like the GUI Find (MCGuiDraw.cpp:977-989), the GUI font is the world font here
				bool bDraw = true, bBox = !bUni && (!G || G->Kind == MCGFont::FONT_GLYPH_MISSING); // gaps_font.txt entry 3: a missing glyph draws the 5x8 box, it is not skipped; unifont chars have a real glyph
				if (R.bObfuscated && LC.Cp != 32u && !bUni) // Font.java:86-95: a random glyph of the same ceil advance, space (32) excluded; a fixed pick per rebuild is enough here; unifont keeps its own glyph (the mcfont candidate list has no unifont widths)
				{
					const int32 Target = G ? (int32)G->Advance : 6;
					TArray<uint16> Cand;
					for (uint32 j = 0; j < MCGFont::GFontGlyphCount; ++j)
						if (MCGFont::GFontGlyphs[j].Advance == Target && MCGFont::GFontGlyphs[j].Kind != MCGFont::FONT_GLYPH_MISSING) Cand.Add(MCGFont::GFontGlyphs[j].Cp);
					if (Cand.Num() == 0) bDraw = false; // FontSet.java:160-163: no candidate -> nothing drawn, the advance stays
					else { G = MCGFont::GFontFindGlyph(Cand[FMath::RandHelper(Cand.Num())]); bBox = G->Kind == MCGFont::FONT_GLYPH_MISSING; }
				}
				const float Adv = bUni ? UG.Advance + (R.bBold ? UG.Bold : 0.0F) : (G ? (float)G->Advance : 6.0F) + (R.bBold ? 1.0F : 0.0F); // Font.java:276; GlyphInfo.getAdvance(bold); unifont advance width/2+1 + boldOffset 0.5 (UnihexProvider.java:294-296,304-306)
				const float E0 = bFirst ? X - 1.0F : X; bFirst = false; // effectX0 (Font.java:277-278): the effect of a leading glyph starts 1px left
				Gs.Add({ X, G, UG, bUni, CRun, SC, R.bBold, R.bItalic, bDraw, bBox });
				if (R.bStrikethrough) Fx.Add({ E0, Y + 3.5F, X + Adv, Y + 4.5F, CRun, SC }); // Font.java:288-292
				if (R.bUnderlined) Fx.Add({ E0, Y + 8.0F, X + Adv, Y + 9.0F, CRun, SC });    // Font.java:294-298
				X += Adv; // Font.java:300
			}
			auto UniQuad = [&](FMCModelMesh& UM, float AX, float AY, float BX, float BY, float CX, float CY, float DX, float DY, float Z, const FMCWorldGlyph& UG, const FColor& T) // Q485c: like Quad (:162-167) but into the unifont page mesh, same v flip
			{
				const int32 V = UM.P.Num();
				for (const FVector& P : { Ps.Point(AX, AY, Z), Ps.Point(BX, BY, Z), Ps.Point(CX, CY, Z), Ps.Point(DX, DY, Z) }) { UM.P.Add(FVector(P.X, P.Z, P.Y) * 100.0 + B.Origin); UM.N.Add(FVector::UpVector); UM.C.Add(T); UM.L.Add(Light); }
				UM.UV.Append({ FVector2D(UG.U0, 1 - UG.V0), FVector2D(UG.U0, 1 - UG.V1), FVector2D(UG.U1, 1 - UG.V1), FVector2D(UG.U1, 1 - UG.V0) }); UM.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
			};
			auto Glyph = [&](float GX, float GY, float Z, const FG& g, bool Bold, const FColor& Col)
			{
				const float Ex = Bold ? 0.1F : 0.0F; // extraThickness (BakedSheetGlyph.java:137-139)
				if (g.bUni) // Q485c: unifont glyph in the mirrored GUI page mesh "unifont<page>", GUI Glyph metrics (MCGuiDraw.cpp:1097-1109) at Scale 0.5 (UnihexProvider.java:314-316)
				{
					const FMCWorldGlyph& UG = g.UG; if (UG.W == 0) return;
					const float Up = 7.0F - UG.Ascent, Dn = Up + (float)UG.H * UG.Scale, GX1 = GX + UG.Left + (float)UG.W * UG.Scale; // top = 7 - ascent (MCGuiDraw.cpp:1101), bottom/right = * scale (:1102)
					const float ShT = g.bItalic ? 1.0F - 0.25F * Up : 0.0F, ShB = g.bItalic ? 1.0F - 0.25F * Dn : 0.0F; // the italic shear (:1104-1105)
					FMCModelMesh& UM = B.For(UG.Tex); // the sign text is opaque, the page mesh needs no suffix
					if (bOut) for (int32 XO = -1; XO <= 1; ++XO) for (int32 YO = -1; YO <= 1; ++YO) if (XO != 0 || YO != 0) // Font.prepare8xTextOutline (:57-80): 8 outline copies at the glyph shadowOffset, unifont 0.5 (UnihexProvider.java:299-301)
					{
						const float OX = XO * UG.Shadow, OY = YO * UG.Shadow;
						UniQuad(UM, GX + ShT - Ex + OX, GY + Up - Ex + OY, GX + ShB - Ex + OX, GY + Dn + Ex + OY, GX1 + ShB + Ex + OX, GY + Dn + Ex + OY, GX1 + ShT + Ex + OX, GY + Up - Ex + OY, -0.5f, UG, OutTint);
					}
					UniQuad(UM, GX + ShT - Ex, GY + Up - Ex, GX + ShB - Ex, GY + Dn + Ex, GX1 + ShB + Ex, GY + Dn + Ex, GX1 + ShT + Ex, GY + Up - Ex, Z, UG, Col);
					return;
				}
				if (g.bBox) // AllMissingGlyphProvider.java:26-28: the 5x8 SpecialGlyphs.MISSING box, baked in mcfont.png at (146,130) (MCFont.generated.h:141)
				{
					const float U0 = 0.28515625f, V0 = 0.126953125f, U1 = 0.294921875f, V1 = 0.134765625f;
					if (bOut) for (int32 XO = -1; XO <= 1; ++XO) for (int32 YO = -1; YO <= 1; ++YO) if (XO != 0 || YO != 0) Quad(GX + XO, GY + YO, GX + XO, GY + 8 + YO, GX + 5 + XO, GY + 8 + YO, GX + 5 + XO, GY + YO, -0.5f, U0, V0, U1, V1, OutTint);
					Quad(GX, GY, GX, GY + 8, GX + 5, GY + 8, GX + 5, GY, Z, U0, V0, U1, V1, Col);
					return;
				}
				const MCGFont::FCGFontGlyph* G = g.G; if (!G || G->W == 0) return; // the space glyph has no pixels (MCNameTagMesh.cpp:88)
				const float Up = (float)G->Top, Dn = Up + (float)G->H, GX1 = GX + (float)G->W; // y0 = y + top, y1 = y0 + height (BakedSheetGlyph.java:126-127)
				const float ShT = g.bItalic ? 1.0F - 0.25F * Up : 0.0F, ShB = g.bItalic ? 1.0F - 0.25F * Dn : 0.0F; // the italic shear (:128-129, :141-147)
				if (bOut) for (int32 XO = -1; XO <= 1; ++XO) for (int32 YO = -1; YO <= 1; ++YO) if (XO != 0 || YO != 0) // Font.prepare8xTextOutline (:57-80): 8 outline copies at the glyph shadowOffset
				{
					const float OX = XO * MCGFont::GFontShadowOffset, OY = YO * MCGFont::GFontShadowOffset;
					Quad(GX + ShT - Ex + OX, GY + Up - Ex + OY, GX + ShB - Ex + OX, GY + Dn + Ex + OY, GX1 + ShB + Ex + OX, GY + Dn + Ex + OY, GX1 + ShT + Ex + OX, GY + Up - Ex + OY, -0.5f, G->U0, G->V0, G->U1, G->V1, OutTint);
				}
				Quad(GX + ShT - Ex, GY + Up - Ex, GX + ShB - Ex, GY + Dn + Ex, GX1 + ShB + Ex, GY + Dn + Ex, GX1 + ShT + Ex, GY + Up - Ex, Z, G->U0, G->V0, G->U1, G->V1, Col);
			};
			for (const FG& g : Gs)
			{
				if (!g.bDraw) continue;
				const float Z = g.SC != 0 ? 0.03F : 0.0F; // depth (MCDisplayVisual.cpp:185, BakedSheetGlyph.renderChar :102-107)
				const float SO = g.bUni ? g.UG.Shadow : (float)MCGFont::GFontShadowOffset, BO = g.bUni ? g.UG.Bold : 1.0F; // Q485c: shadow/bold offset per font: unifont 0.5 (UnihexProvider.java:299-306), mcfont 1.0 (GlyphInfo.java:10-16)
				if (g.SC != 0) // hasShadow = shadowColor != 0 (BakedSheetGlyph.java:269-271); gaps_font.txt entry 8
				{
					Glyph(g.X + SO, Y + SO, 0.0F, g, g.bBold, ToCol(g.SC));                   // shadow copy at +shadowOffset (GlyphInfo.java:14-16)
					if (g.bBold) Glyph(g.X + BO + SO, Y + SO, 0.001F, g, true, ToCol(g.SC)); // bold shadow copy, zFighter (BakedSheetGlyph.java:132-135)
				}
				Glyph(g.X, Y, Z, g, g.bBold, ToCol(g.C));
				if (g.bBold) Glyph(g.X + BO, Y, Z + 0.001F, g, true, ToCol(g.C)); // the bold second copy (BakedSheetGlyph.renderChar :107-110)
			}
			auto Eff = [&](const FE& E, float Off, float Z, const FColor& Col) // buildEffect (BakedSheetGlyph.java:161-174): a white texel quad
			{
				Quad(E.X0 + Off, E.Y0 + Off, E.X0 + Off, E.Y1 + Off, E.X1 + Off, E.Y1 + Off, E.X1 + Off, E.Y0 + Off, Z, BU0.X, BU0.Y, BU1.X, BU1.Y, Col);
			};
			for (const FE& E : Fx) // Font.java:314-322 visit: the effects are submitted after all glyphs
			{
				float Z = 0.01F; // effect depth (Font.java:290, :296)
				if (E.SC != 0) { Eff(E, 1.0F, Z, ToCol(E.SC)); Z += 0.03F; } // the shadow copy (BakedSheetGlyph.renderEffect :153-156)
				Eff(E, 0.0F, Z, ToCol(E.C));
			}
		}
	}

	FVector2D LightAt(const UMCWorldManager& W, int32 X, int32 Y, int32 Z) { return FVector2D(W.GetBlockLight(X, Y, Z) * 16, FMCEnvironment::Get().HasSkyLight() ? W.GetSkyLight(X, Y, Z) * 16 : 0); }

	bool Xmas() { const FDateTime D = FDateTime::Now(); return D.GetMonth() == 12 && D.GetDay() >= 24 && D.GetDay() <= 26; } // SpecialDates.isExtendedChristmas

	void Book(FBuild& B, const FMCPose& P, float Time, float F1, float F2, float Open) // BookModel
	{
		mcm::ModelPart* R = Part("book#main"); if (!R) return; Reset(R); const float O = (Mth::sin(Time * 0.02f) * 0.1f + 1.25f) * Open, S = Mth::sin(O);
		R->getChild("left_lid")->yRot = UE_PI + O; R->getChild("right_lid")->yRot = -O; auto Pg = [&](const char* N, float A) { mcm::ModelPart* Q = R->getChild(N); Q->yRot = A; Q->x = S; };
		Pg("left_pages", O); Pg("right_pages", -O); Pg("flip_page1", O - O * 2 * F1); Pg("flip_page2", O - O * 2 * F2);
		B.Add(R, P, TEXT("mob/enchantment/enchanting_table_book"));
	}

	// Q262 entry 2: copy of UMCConnection::DeriveOfflineProfileId (MCConnection.cpp:484, private static
	// member, unreachable from this file): Java UUID.nameUUIDFromBytes(("OfflinePlayer:" + name)) = MD5
	// with the v3 version and IETF variant bits set.
	FGuid MCSpecial_OfflineProfileId(const FString& Name)
	{
		const FString Input = FString::Printf(TEXT("OfflinePlayer:%s"), *Name);
		const FString Hex = FMD5::HashAnsiString(*Input);
		uint8 Md5[16];
		for (int32 i = 0; i < 16; ++i) Md5[i] = (uint8)FParse::HexNumber(*Hex.Mid(i * 2, 2)); // hex, Atoi reads decimal
		uint64 Most = 0, Least = 0;
		for (int32 i = 0; i < 8; ++i) Most = (Most << 8) | Md5[i];
		for (int32 i = 8; i < 16; ++i) Least = (Least << 8) | Md5[i];
		Most = (Most & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000003000ULL; // version 3
		Least = (Least & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL; // IETF variant: clears bits 62-63, sets bit 63
		FGuid G;
		G.A = (uint32)(Most >> 32); G.B = (uint32)(Most & 0xFFFFFFFFULL);
		G.C = (uint32)(Least >> 32); G.D = (uint32)(Least & 0xFFFFFFFFULL);
		return G;
	}

	// Q262 entry 2: the skull block entity's "profile" tag (SkullBlockEntity.java:38 storeNullable; the
	// ResolvableProfile CODEC is withAlternative(FULL_CODEC, PLAYER_NAME), so the tag is a plain name
	// string or a compound) folded to a default skin like PlayerSkinRenderCache.java:41-48 +
	// DefaultPlayerSkin.java:40-42. Empty = no profile tag -> the caller keeps the per-type default.
	FString PlayerHeadSkin(const FNbtTag* Nbt)
	{
		const FNbtTag* Pr = Nbt ? Nbt->Find(TEXT("profile")) : nullptr;
		if (!Pr) return FString();
		FMCProfile P; return P.Read(*Pr) ? MCSkin_Head(P) : FString();
	}

	void Skull(FBuild& B, const FMCPose& P, const FString& N, float Anim, const FString& Skin = FString()) // Skin: owner profile default skin for player heads, empty = per-type default
	{
		struct FK { const TCHAR* Key; const char *Class, *Layer; const TCHAR* Tex; }; static const FK Ks[] = { { TEXT("wither_skeleton"), "SkullModel", "wither_skeleton_skull#main", TEXT("skeleton/wither_skeleton") }, { TEXT("skeleton"), "SkullModel", "skeleton_skull#main", TEXT("skeleton/skeleton") }, { TEXT("zombie"), "SkullModel", "zombie_head#main", TEXT("zombie/zombie") },
			{ TEXT("creeper"), "SkullModel", "creeper_head#main", TEXT("creeper/creeper") }, { TEXT("dragon"), "DragonHeadModel", "dragon_skull#main", TEXT("enderdragon/dragon") }, { TEXT("piglin"), "PiglinHeadModel", "piglin_head#main", TEXT("piglin/piglin") }, { TEXT("player"), "SkullModel", "player_head#main", TEXT("player/slim/steve") } }; // SKIN_BY_TYPE player = DefaultPlayerSkin.getDefaultTexture() = DEFAULT_SKINS[6] = slim steve (SkullBlockRenderer.java:53, DefaultPlayerSkin.java:36-38)
		for (const FK& K : Ks) if (N.StartsWith(K.Key))
		{
			static TMap<FString, std::unique_ptr<mcm::Model>*> Ms; std::unique_ptr<mcm::Model>*& M = Ms.FindOrAdd(K.Key); if (!M) M = new std::unique_ptr<mcm::Model>(mcm::MakeModel(K.Class, K.Layer)); if (!*M) return;
			mcm::RenderState R; R.animationPos = Anim; (*M)->setupAnim(R); B.Add((*M)->root, P, Skin.IsEmpty() ? FString(TEXT("mob/")) + K.Tex : Skin); break;
		}
	}

	// FaceInfo.fromFacing vertices 0..3 per Direction.values() (DOWN, UP, NORTH, SOUTH, WEST, EAST), FROM(0,0,0)..TO(1,1,1) (AbstractEndPortalRenderer.java:24-37)
	static const uint8 MCSpecial_PortalFaces[6][4][3] = { { { 0, 0, 1 }, { 0, 0, 0 }, { 1, 0, 0 }, { 1, 0, 1 } }, { { 0, 1, 0 }, { 0, 1, 1 }, { 1, 1, 1 }, { 1, 1, 0 } }, { { 1, 1, 0 }, { 1, 0, 0 }, { 0, 0, 0 }, { 0, 1, 0 } }, { { 0, 1, 1 }, { 0, 0, 1 }, { 1, 0, 1 }, { 1, 1, 1 } }, { { 0, 1, 0 }, { 0, 0, 0 }, { 0, 0, 1 }, { 0, 1, 1 } }, { { 1, 1, 1 }, { 1, 0, 1 }, { 1, 0, 0 }, { 1, 1, 0 } } };

	void DrawOne(FBuild& B, const FMCSpecialBlock& S, const UMCWorldManager& W, float Pt)
	{
		const FMCBlockState& St = StateOf(S.State); const FIntVector At(S.X, S.Y, S.Z); const FState* D = GStates.Find(At); const FNbtTag* Nbt = D && D->Nbt ? D->Nbt.Get() : nullptr;
		B.Light = LightAt(W, S.X, S.Y, S.Z); B.Lift = 0; B.CrackStage = MCSpecial_CrackStage(B.Actor, S.X, S.Y, S.Z); // Q323 CrumblingOverlay: state.breakProgress while mined (ChestRenderer.java:98-103, LevelExtractor.java:315-324)
		FMCPose P; P.Translate(S.X & 15, S.Y, S.Z & 15); const FString Facing = Prop(St, TEXT("facing"), TEXT("north")); const FString& N = St.Name;
		auto Around = [&P](double Deg) { P.Translate(0.5, 0, 0.5); P.Deg(YP, Deg); P.Translate(-0.5, 0, -0.5); };
		switch (S.Kind)
		{
		case EMCSpecial::Chest:
		{
			const FString Type = Prop(St, TEXT("type"), TEXT("single")); float O = D ? LerpO(D->OpenO, D->Open, Pt) : 0.0f; Around(-YRotOf(Facing));
			if (Type != TEXT("single")) // the halves share the wider lid and the brighter light
			{
				static const int32 Cw[6] = { 0, 1, 5, 4, 2, 3 }, Ccw[6] = { 0, 1, 4, 5, 3, 2 }; const int32 F = Dir6(Facing); const FIntVector Q = At + StepOf(Type == TEXT("left") ? Cw[F] : Ccw[F]);
				if (const FState* E = GStates.Find(Q)) O = FMath::Max(O, LerpO(E->OpenO, E->Open, Pt)); const FVector2D L2 = LightAt(W, Q.X, Q.Y, Q.Z); B.Light = FVector2D(FMath::Max(B.Light.X, L2.X), FMath::Max(B.Light.Y, L2.Y));
			}
			FString T = TEXT("normal"); if (N.Contains(TEXT("copper"))) T = N.Contains(TEXT("exposed")) ? TEXT("copper_exposed") : N.Contains(TEXT("weathered")) ? TEXT("copper_weathered") : N.Contains(TEXT("oxidized")) ? TEXT("copper_oxidized") : TEXT("copper");
			else if (N == TEXT("ender_chest")) T = TEXT("ender"); else if (Xmas()) T = TEXT("christmas"); else if (N == TEXT("trapped_chest")) T = TEXT("trapped");
			mcm::ModelPart* M = Part(Type == TEXT("single") ? "chest#main" : Type == TEXT("left") ? "double_chest_left#main" : "double_chest_right#main"); if (!M) return; Reset(M);
			O = 1.0f - O; O = 1.0f - O * O * O; M->getChild("lid")->xRot = M->getChild("lock")->xRot = -(O * UE_HALF_PI);
			B.Add(M, P, TEXT("mob/chest/") + T + (Type == TEXT("single") || T == TEXT("ender") ? TEXT("") : *(TEXT("_") + Type)));
			break;
		}
		case EMCSpecial::Shulker:
		{
			P.Translate(0.5, 0.5, 0.5); P.Scale(0.9995, 0.9995, 0.9995);
			switch (Dir6(Facing)) { case 0: P.Rot(XP, UE_PI); break; case 2: P.Rot(XP, UE_HALF_PI); P.Rot(ZP, UE_PI); break; case 3: P.Rot(XP, UE_HALF_PI); break; case 4: P.Rot(XP, UE_HALF_PI); P.Rot(ZP, UE_HALF_PI); break; case 5: P.Rot(XP, UE_HALF_PI); P.Rot(ZP, -UE_HALF_PI); break; default: break; } // Direction.getRotation
			P.Scale(1, -1, -1); P.Translate(0, -1, 0);
			mcm::ModelPart* M = Part("shulker_box#main"); if (!M) return; Reset(M); const float O = D ? LerpO(D->OpenO, D->Open, Pt) : 0.0f; mcm::ModelPart* Lid = M->getChild("lid"); Lid->setPos(0, 24.0f - O * 8.0f, 0); Lid->yRot = 270.0f * O * UE_PI / 180.0f;
			B.Add(M, P, N == TEXT("shulker_box") ? FString(TEXT("mob/shulker/shulker")) : TEXT("mob/shulker/shulker_") + N.LeftChop(12));
			break;
		}
		case EMCSpecial::Skull:
		{
			if (St.Props.Contains(TEXT("facing"))) { const FIntVector F = StepOf(Dir6(Facing)); P.Translate(0.5 - F.X * 0.25, 0.25, 0.5 - F.Z * 0.25); P.Deg(YP, -(YRotOf(Facing) + 180.0)); }
			else { P.Translate(0.5, 0, 0.5); P.Deg(YP, -22.5 * FCString::Atoi(*Prop(St, TEXT("rotation"), TEXT("0")))); }
			P.Scale(-1, -1, 1);
			const FString HeadSkin = N.StartsWith(TEXT("player")) ? PlayerHeadSkin(Nbt) : FString(); // owner profile from the block entity tag, if any
			Skull(B, P, N, D && D->Anim ? D->Anim + Pt : 0.0f, HeadSkin);
			break;
		}
		case EMCSpecial::Banner:
		{
			const bool bWall = St.Props.Contains(TEXT("facing")); const float A = bWall ? YRotOf(Facing) : 22.5f * FCString::Atoi(*Prop(St, TEXT("rotation"), TEXT("0")));
			P.Translate(0.5, 0, 0.5); P.Deg(YP, -A); P.Scale(2.0 / 3.0, -2.0 / 3.0, -2.0 / 3.0);
			mcm::ModelPart *Pole = Part(bWall ? "wall_banner#main" : "standing_banner#main"), *Flag = Part(bWall ? "wall_banner#flag" : "standing_banner#flag"); if (!Pole || !Flag) return; Reset(Pole); Reset(Flag);
			const int64 T = S.X * 7 + S.Y * 9 + S.Z * 13 + FMCEnvironment::Get().GetGameTime(); const float Phase = ((float)(((T % 100) + 100) % 100) + Pt) / 100.0f;
			Flag->getChild("flag")->xRot = (-0.0125f + 0.01f * Mth::cos(UE_TWO_PI * Phase)) * UE_PI; if (MCUltra_On() && GMCOptions.Get(TEXT("ultraWind")) > 0.0) { const FMCEnvironment& Ev = FMCEnvironment::Get(); const float Tm = (float)FPlatformTime::Seconds(), Ru = S.X * 0.105f + S.Z * 0.045f - Tm * 0.95f, Gu = 0.30f + 0.70f * FMath::Square(0.5f + 0.5f * FMath::Sin(Ru)), Op = W.GetSkyLight(S.X, S.Y, S.Z) / 15.0f, Bl = 1.0f + 1.4f * Ev.RainLevel(Ev.PartialTick); mcm::ModelPart* Fl = Flag->getChild("flag"); Fl->xRot -= Op * Gu * Bl * (0.12f + 0.05f * FMath::Sin(Tm * 2.6f + S.X) + 0.03f * FMath::Sin(Tm * 5.7f + S.Z * 2.0f)); Fl->zRot = Op * Gu * Bl * 0.05f * FMath::Sin(Tm * 1.9f + S.X * 1.3f + S.Z); } // ULTRA: gusts lift the cloth, the same ones that go through the leaves
			B.Add(Pole, P, TEXT("mob/banner/banner_base")); B.Add(Flag, P, TEXT("mob/banner/banner_base"));
			const int32 Base = FMath::Max(0, DyeOf(N.EndsWith(TEXT("_wall_banner")) ? N.LeftChop(12) : N.LeftChop(7)));
			B.Lift = 0.0015; B.Add(Flag, P, TEXT("mob/banner/base"), GMCDye[Base]); /* zRot goes back with Reset */
			if (const FNbtTag* Ps = Nbt ? Nbt->Find(TEXT("patterns")) : nullptr) for (int32 i = 0; i < Ps->List.Num() && i < 16; ++i)
			{
				const FNbtTag *Id = Ps->List[i]->Find(TEXT("pattern")), *Col = Ps->List[i]->Find(TEXT("color")); if (!Id || !Col) continue; const FString Tex = MCReg_PatternTexture(Bare(Id->Type == ENbtType::Compound ? MCReg_Str(Id, TEXT("asset_id")) : Id->Str), TEXT("banner")); if (!MCReg_HasTexture(Tex)) continue;
				B.Lift += 0.0015; B.Add(Flag, P, TEXT("mob/") + Tex + (Tex.Contains(TEXT("gradient")) ? TEXT("|t") : TEXT("")), GMCDye[FMath::Max(0, DyeOf(Col->Str))]);
			}
			break;
		}
		case EMCSpecial::Pot:
		{
			P.Translate(0.5, 0.5, 0.5); P.Deg(YP, 180.0 - YRotOf(Facing)); P.Translate(-0.5, -0.5, -0.5); // DecoratedPotRenderer.java:190-192 modelTransformation
			if (D && D->PotStyle >= 0) // DecoratedPotRenderer.java:151-158: progress = (gameTime - wobbleStartedAtTick + partialTicks) / duration
			{
				const float Dur = D->PotStyle == 0 ? 7.0f : 10.0f, Prog = ((float)(FMCEnvironment::Get().GetGameTime() - D->PotAt) + Pt) / Dur; // WobbleStyle.duration :177-186
				if (Prog >= 0.0f && Prog <= 1.0f) // :163
				{
					if (D->PotStyle == 0) // POSITIVE :166-172
					{
						const float Delta = Prog * UE_TWO_PI, TiltX = 1.5f * (Mth::cos(Delta) + 0.5f) * Mth::sin(Delta / 2.0f), TiltZ = Mth::sin(Delta);
						P.Translate(0.5, 0, 0.5); P.Rot(XP, TiltX * 0.015625); P.Translate(-0.5, 0, -0.5);
						P.Translate(0.5, 0, 0.5); P.Rot(ZP, TiltZ * 0.015625); P.Translate(-0.5, 0, -0.5);
					}
					else // NEGATIVE :174-178
					{
						const float TurnAngle = Mth::sin(Prog * 3.0f * UE_PI) * 0.125f, Decay = 1.0f - Prog;
						P.Translate(0.5, 0, 0.5); P.Rot(YP, TurnAngle * Decay); P.Translate(-0.5, 0, -0.5);
					}
				}
			}
			mcm::ModelPart *Bs = Part("decorated_pot_base#main"), *Sd = Part("decorated_pot_sides#main"); if (!Bs || !Sd) return; Reset(Bs); Reset(Sd); B.Add(Bs, P, TEXT("mob/decorated_pot/decorated_pot_base"));
			const FNbtTag* Sh = Nbt ? Nbt->Find(TEXT("sherds")) : nullptr; int32 i = 0;
			for (const char* Side : { "back", "left", "right", "front" })
			{
				const FNbtTag* It = Sh ? Sh->List.IsValidIndex(i) ? Sh->List[i].Get() : Sh->Find(Side) : nullptr; ++i; FString Id; if (It) { if (It->Type == ENbtType::String) Id = It->Str; else if (const FNbtTag* X = It->Find(TEXT("id"))) Id = X->Str; }
				FString Tex = MCSpecialPotTexture(Bare(Id), MCReg_Str(It, TEXT("components.minecraft:provides_pottery_pattern"))); if (Id.IsEmpty() || !MCReg_HasTexture(Tex)) Tex = TEXT("decorated_pot/decorated_pot_side");
				B.Add(Sd->getChild(Side), P, TEXT("mob/") + Tex);
			}
			break;
		}
		case EMCSpecial::Bell:
		{
			mcm::ModelPart* M = Part("bell#main"); if (!M) return; Reset(M);
			if (D && D->BellTicks >= 0) { const float T = D->BellTicks + Pt, R = Mth::sin(T / UE_PI) / (4.0f + T / 3.0f); mcm::ModelPart* Bd = M->getChild("bell_body"); Bd->xRot = D->BellDir == 2 ? -R : D->BellDir == 3 ? R : 0; Bd->zRot = D->BellDir == 5 ? -R : D->BellDir == 4 ? R : 0; }
			B.Add(M, P, TEXT("mob/bell/bell_body"));
			break;
		}
		case EMCSpecial::EnchantTable:
		{
			const FState Z; const FState& E = D ? *D : Z; const float T = E.Time + Pt; P.Translate(0.5, 0.75, 0.5); P.Translate(0, 0.1f + Mth::sin(T * 0.1f) * 0.01f, 0);
			float Or = E.Rot - E.RotO; while (Or >= UE_PI) Or -= UE_TWO_PI; while (Or < -UE_PI) Or += UE_TWO_PI; P.Rot(YP, -(E.RotO + Or * Pt)); P.Deg(ZP, 80); const float Fl = LerpO(E.FlipO, E.Flip, Pt);
			auto Fr = [](float V) { return FMath::Clamp((V - FMath::FloorToFloat(V)) * 1.6f - 0.3f, 0.0f, 1.0f); }; Book(B, P, T, Fr(Fl + 0.25f), Fr(Fl + 0.75f), LerpO(E.OpenO, E.Open, Pt));
			break;
		}
		case EMCSpecial::Lectern:
			if (Prop(St, TEXT("has_book")) != TEXT("true")) break;
			{ static const int32 Cw[6] = { 0, 1, 5, 4, 2, 3 }; static const float Yr[6] = { 0, 0, 180, 0, 90, 270 }; P.Translate(0.5, 1.0625, 0.5); P.Deg(YP, -Yr[Cw[Dir6(Facing)]]); P.Deg(ZP, 67.5); P.Translate(0, -0.125, 0); Book(B, P, 0, 0.1f, 0.9f, 1.2f); }
			break;
		case EMCSpecial::Conduit: // ConduitRenderer
		{
			const FState Z; const FState& E = D ? *D : Z; const float Turn = (E.Turn + (E.bActive ? Pt : 0.0f)) * -0.0375f;
			if (!E.bActive) { mcm::ModelPart* M = Part("conduit#shell"); if (!M) return; Reset(M); P.Translate(0.5, 0.5, 0.5); P.Deg(YP, Turn); B.Add(M, P, TEXT("mob/conduit/base")); break; }
			mcm::ModelPart *Cage = Part("conduit#cage"), *Wind = Part("conduit#wind"), *Eye = Part("conduit#eye"); if (!Cage || !Wind || !Eye) return; Reset(Cage); Reset(Wind); Reset(Eye);
			float H = Mth::sin((E.Ticks + Pt) * 0.1f) / 2.0f + 0.5f; H = H * H + H; const int32 Phase = E.Ticks / 66 % 3; const FString Tex = Phase == 1 ? TEXT("mob/conduit/wind_vertical") : TEXT("mob/conduit/wind");
			FMCPose Q = P; Q.Translate(0.5, 0.3 + H * 0.2, 0.5); Q.RotAxis(FVector(0.5, 1, 0.5), Turn); B.Add(Cage, Q, TEXT("mob/conduit/cage"));
			const int32 First = B.For(Tex).P.Num(); Q = P; Q.Translate(0.5, 0.5, 0.5); if (Phase == 1) Q.Rot(XP, UE_HALF_PI); else if (Phase == 2) Q.Rot(ZP, UE_HALF_PI); B.Add(Wind, Q, Tex);
			Q = P; Q.Translate(0.5, 0.5, 0.5); Q.Scale(0.875, 0.875, 0.875); Q.Rot(XP, UE_PI); Q.Rot(ZP, UE_PI); B.Add(Wind, Q, Tex);
			const int32 Fr = (int32)(FMCEnvironment::Get().GetGameTime() / 3 % 22); FMCModelMesh& M = B.For(Tex); for (int32 i = First; i < M.UV.Num(); ++i) M.UV[i].Y = 1.0 - (Fr + (1.0 - M.UV[i].Y)) / 22.0; // 22 frames of 32 rows, 3 ticks each
			Q = P; Q.Translate(0.5, 0.3 + H * 0.2, 0.5); Q.Scale(0.5, 0.5, 0.5); Q.Rot(YP, UE_PI - FMath::DegreesToRadians(GMCPlayer.YRot)); Q.Rot(XP, -FMath::DegreesToRadians(GMCPlayer.XRot)); Q.Rot(ZP, UE_PI); Q.Rot(YP, UE_PI); Q.Scale(4.0 / 3.0, 4.0 / 3.0, 4.0 / 3.0);
			B.Add(Eye, Q, E.Frame >= 42 ? TEXT("mob/conduit/open_eye") : TEXT("mob/conduit/closed_eye"));
			break;
		}
		case EMCSpecial::EndPortal: case EMCSpecial::Gateway: // AbstractEndPortalRenderer
		{
			const bool bGate = S.Kind == EMCSpecial::Gateway; if (!bGate) { P.Translate(0, 0.375, 0); P.Scale(1, 0.375, 1); } FMCModelMesh& M = B.For(bGate ? TEXT("@gateway") : TEXT("@portal"));
			for (int32 d = 0; d < 6; ++d)
			{
				if (!bGate && d > 1) break; if (bGate) { const FIntVector Q = At + StepOf(d); const FMCModelStore& Ms = FMCModelStore::Get(); if (!Ms.ShouldRenderFace(Ms.State(S.State), Ms.State(W.GetStateId(Q.X, Q.Y, Q.Z)), d)) continue; }
				const int32 V = M.P.Num(); for (const auto& C : MCSpecial_PortalFaces[d]) { const FVector X = P.Point(C[0], C[1], C[2]); M.P.Add(FVector(X.X, X.Z, X.Y) * 100.0 + B.Origin); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D::ZeroVector); M.L.Add(FVector2D::ZeroVector); M.C.Add(FColor::White); } M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
			}
			break;
		}
		case EMCSpecial::Campfire: case EMCSpecial::Shelf: // CampfireRenderer, ShelfRenderer
		{
			const FNbtTag* Items = Nbt ? Nbt->Find(TEXT("Items")) : nullptr; if (!Items) break; const FNbtTag* Al = Nbt->Find(TEXT("align_items_to_bottom")); const bool bBottom = Al && Al->B != 0; const float Yr = YRotOf(Facing);
			for (const auto& It : Items->List)
			{
				FMCEquipItem Stack; if (!It || !MCNbtItem_Read(*It, Stack)) continue; const FNbtTag* Sl = It->Find(TEXT("Slot")); const int32 Slot = Sl ? Sl->B : 0, Item = Stack.ItemId; const FMCItemTints Tint = MCPackItem_Tints(Stack); FMCPose Q = P;
				if (S.Kind == EMCSpecial::Campfire) { Q.Translate(0.5, 0.44921875, 0.5); Q.Deg(YP, -FMath::Fmod(Slot * 90.0 + Yr, 360.0)); Q.Deg(XP, 90); Q.Translate(-0.3125, -0.3125, 0); Q.Scale(0.375, 0.375, 0.375); MCItemModels::Emit(Item, EMCItemContext::Fixed, Q, B.Light, B.Meshes, B.Origin, 255, &Tint); }
				else
				{
					const FBox Bx = MCItemModels::Bounds(MCItemModels::ViewOf(Item, Tint.Trim, Tint.Dye, Tint.Comps), EMCItemContext::OnShelf); double Oy = -Bx.Min.Y; if (!bBottom) Oy -= (Bx.Max.Y - Bx.Min.Y) / 2.0;
					Q.Translate(0.5, 0.5, 0.5); Q.Deg(YP, -Yr); Q.Translate((Slot - 1) * 0.3125, bBottom ? -0.25 : 0.0, -0.25); Q.Scale(0.25, 0.25, 0.25); Q.Translate(0, Oy, 0);
					// Q323: seed = HashCommon.long2int(blockPos.asLong()) (ShelfRenderer.java:47; fastutil long2int = (int)(k ^ (k >>> 32))),
					// updateForTopItem(..., seed + slot) (:53); the BlockPos packing matches MCWorldManager.cpp:469.
					const int64 K = ((int64)(S.X & 0x3FFFFFF) << 38) | ((int64)(S.Z & 0x3FFFFFF) << 12) | (int64)(S.Y & 0xFFF);
					MCItemModels::Emit(Item, EMCItemContext::OnShelf, Q, B.Light, B.Meshes, B.Origin, 255, &Tint, (int32)(K ^ (K >> 32)) + Slot);
				}
			}
			break;
		}
		case EMCSpecial::Statue:
		{
			const FString Ps = Prop(St, TEXT("copper_golem_pose"), TEXT("standing")); mcm::ModelPart* M = Part(Ps == TEXT("running") ? "copper_golem_running#main" : Ps == TEXT("sitting") ? "copper_golem_sitting#main" : Ps == TEXT("star") ? "copper_golem_star#main" : "copper_golem#main"); if (!M) return; Reset(M);
			M->y = 0; M->zRot = UE_PI; P.Translate(0.5, 0, 0.5); P.Deg(YP, -(YRotOf(Facing) + 180.0)); const FString Ox = N.Contains(TEXT("exposed")) ? TEXT("_exposed") : N.Contains(TEXT("weathered")) ? TEXT("_weathered") : N.Contains(TEXT("oxidized")) ? TEXT("_oxidized") : TEXT("");
			FString T = TEXT("copper_golem/copper_golem") + Ox; if (!MCMob_TextureExists(T)) T = TEXT("copper_golem/copper_golem"); B.Add(M, P, TEXT("mob/") + T);
			break;
		}
		case EMCSpecial::Sign:
		{
			if (!Nbt) break; const bool bHang = N.EndsWith(TEXT("hanging_sign")), bWall = St.Props.Contains(TEXT("facing")); const float A = bWall ? YRotOf(Facing) : 22.5f * FCString::Atoi(*Prop(St, TEXT("rotation"), TEXT("0")));
			// Q323: state.drawOutline = isOutlineVisible(pos) (AbstractSignRenderer.java:86-95, :110): first person while scoping -> true;
			// else the camera entity within OUTLINE_RENDER_DISTANCE = Mth.square(16) = 256 of Vec3.atCenterOf(pos) (:27,:94).
			const bool bScoping = GMCameraType == 0 && GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; // player.isScoping (Player.java:1922-1924), same check as MCHud.cpp:1247
			const FVector CamM = GMCPlayer.Pos; // already in Minecraft coordinates
			const double D2 = (CamM - FVector(S.X + 0.5, S.Y + 0.5, S.Z + 0.5)).Size(); // distanceToSqr from the camera (entity position = feet)
			const bool bOutline = bScoping || D2 * D2 < 256.0;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				FMCPose Q = P;
				if (bHang) { Q.Translate(0.5, 0.9375, 0.5); Q.Deg(YP, -A); Q.Translate(0, -0.3125, 0); if (Side) Q.Deg(YP, 180); Q.Translate(0, -0.32, 0.073); Q.Scale(0.0140625, -0.0140625, 0.0140625); }
				else { Q.Translate(0.5, 0.5, 0.5); Q.Deg(YP, -A); if (bWall) Q.Translate(0, -0.3125, -0.4375); if (Side) Q.Deg(YP, 180); Q.Translate(0, 1.0 / 3.0, 0.046666667 + 0.001); Q.Scale(0.010416667, -0.010416667, 0.010416667); }
				DrawText(B, Q, Nbt->Find(Side ? TEXT("back_text") : TEXT("front_text")), bHang ? 9 : 10, bHang ? 60 : 90, bOutline);
			}
			break;
		}
		case EMCSpecial::Spawner: case EMCSpecial::TrialSpawner: case EMCSpecial::Vault: // SpawnerRenderer.java:58-63, TrialSpawnerRenderer.java:55-60, VaultRenderer.java:56-57
		{
			if (!Nbt) break; const FVector O = B.Origin + FVector((S.X & 15) * 100.0, (S.Z & 15) * 100.0, S.Y * 100.0); // the emitters write block-corner-relative vertices: shift what they add
			TMap<FString, int32> Had; for (const auto& KV : B.Meshes) Had.Add(KV.Key, KV.Value.P.Num());
			if (S.Kind == EMCSpecial::Vault) MCVault_Emit(D ? D->Vault : FMCVaultClient(), *Nbt, Pt, B.Light, B.Meshes);
			else MCSpinningMob_Emit(*Nbt, S.Kind == EMCSpecial::TrialSpawner, D ? D->Spin.Spin : 0.0, D ? D->Spin.OSpin : 0.0, Pt, B.Light, B.Meshes);
			for (auto& KV : B.Meshes) { const int32* H = Had.Find(KV.Key); for (int32 i = H ? *H : 0; i < KV.Value.P.Num(); ++i) KV.Value.P[i] += O; }
			break;
		}
		case EMCSpecial::Brushable: // BrushableBlockRenderer.java:50-91: the brushed-out item on suspicious sand/gravel
		{
			const FNbtTag* Hit = Nbt ? Nbt->Find(TEXT("hit_direction")) : nullptr; const FNbtTag* Itm = Nbt ? Nbt->Find(TEXT("item")) : nullptr; FMCEquipItem Stack;
			const int32 DustP = FCString::Atoi(*Prop(St, TEXT("dusted"), TEXT("0"))), Item = Itm && MCNbtItem_Read(*Itm, Stack) ? Stack.ItemId : -1; // :40 dustProgress = DUSTED state property; :53 gate dustProgress > 0, hitDirection != null, item not empty (getUpdateTag stores both only when set, BrushableBlockEntity.java:192-196)
			if (DustP <= 0 || !Hit || Item < 0) break;
			const int32 Dir = FMath::Clamp((int32)Hit->B, 0, 5); // LEGACY_ID_CODEC byte = get3DDataValue: DOWN 0, UP 1, NORTH 2, SOUTH 3, WEST 4, EAST 5 (Direction.java:32-37, :45)
			const FIntVector Stp = StepOf(Dir); B.Light = LightAt(W, S.X + Stp.X, S.Y + Stp.Y, S.Z + Stp.Z); // :41-45 lightCoords from blockPos.relative(hitDirection)
			float Tx = 0.5f, Ty = 0.0f, Tz = 0.5f; const float Off = DustP / 10.0f * 0.75f; // :56, :67-69 base {0.5, 0, 0.5}; completionOffset = completionState / 10.0F * 0.75F
			switch (Dir) { case 5: Tx = 0.73f + Off; break; case 4: Tx = 0.25f - Off; break; case 1: Ty = 0.25f + Off; break; case 0: Ty = -0.23f - Off; break; case 2: Tz = 0.25f - Off; break; default: Tz = 0.73f + Off; break; } // :70-88 EAST, WEST, UP, DOWN, NORTH, SOUTH
			FMCPose Q = P; Q.Translate(0, 0.5, 0); Q.Translate(Tx, Ty, Tz); Q.Deg(YP, 75.0); Q.Deg(YP, (Dir == 4 || Dir == 5 ? 90 : 0) + 11); Q.Scale(0.5, 0.5, 0.5); // :55, :57-61: translate(0, 0.5, 0), translate(translations), rotateDegrees(Axis.YP, 75), rotateDegrees(Axis.YP, (eastWest ? 90 : 0) + 11), scale(0.5)
			const FMCItemTints Tint = MCPackItem_Tints(Stack); MCItemModels::Emit(Item, EMCItemContext::Fixed, Q, B.Light, B.Meshes, B.Origin, 255, &Tint); // :47, :62 ItemDisplayContext.FIXED
			break;
		}
		case EMCSpecial::Structure: MCStructureBoxes::DrawStructure(B.Meshes, S, Nbt, Pt); break; // Q324: white stroke box + invisible-block marks, BlockEntityWithBoundingBoxRenderer.java:85-142
		case EMCSpecial::TestInstance: MCStructureBoxes::DrawTestInstance(B.Meshes, S, Nbt, Pt); break; // Q324: beam + box + error cuboids/text, TestInstanceRenderer.java:52-69
		default: break;
		}
	}

	// Q450 bell resonation (BellBlockEntity.java). updateEntities :102-117: on the ring the client remembers the living entities
	// inside AABB(blockPos).inflate(48.0) (:106-107), but only when the bell did not ring within the last 60 ticks (:23, :104).
	void MCSpecial_BellRing(FState& S, int32 X, int32 Y, int32 Z)
	{
		S.BellResonationTicks = 0; // triggerEvent :45
		const UMCConnection* C = MCSound_Connection(); if (!C) return;
		const int64 Now = FMCEnvironment::Get().GetGameTime();
		if (Now <= S.BellLastRing + 60 && !S.BellNearby.IsEmpty()) return; // :104 getGameTime() > lastRingTimestamp + 60L || nearbyEntities == null (empty list here)
		S.BellLastRing = Now; S.BellNearby.Reset();
		for (const auto& KV : C->EntityStore.Entities)
		{
			const FMCEntityRecord& E = KV.Value;
			if (!E.IsLiving()) continue; // :107 getEntitiesOfClass(LivingEntity.class, aabb)
			if (E.Pos.X < X - 48.0 || E.Pos.X > X + 49.0 || E.Pos.Y < Y - 48.0 || E.Pos.Y > Y + 49.0 || E.Pos.Z < Z - 48.0 || E.Pos.Z > Z + 49.0) continue; // :106 AABB(blockPos).inflate(48.0)
			S.BellNearby.Add(E.Eid);
		}
	}

	// isRaiderWithinRange :156-158 (also areRaidersNearby :119-127 with its 32.0): alive, within Range of the block centre, in minecraft:raiders.
	bool MCSpecial_BellRaider(const FMCEntityRecord& E, const FIntVector& P, double Range)
	{
		if (E.Health() <= 0.0f) return false; // entity.isAlive() (:121, :157); a removed entity is gone from the store
		if (FVector::DistSquared(E.Pos, FVector(P.X + 0.5, P.Y + 0.5, P.Z + 0.5)) >= Range * Range) return false; // blockPos.closerToCenterThan(entity.position(), range)
		return GMCTags.Has(TEXT("minecraft:entity_type"), TEXT("minecraft:raiders"), E.TypeNetId); // entity.is(EntityTypeTags.RAIDERS)
	}

	// showBellParticles :133-154: ENTITY_EFFECT particles toward each raider within 48 blocks, running colour from 16700985 (+5 per particle).
	void MCSpecial_BellParticles(const FIntVector& P, const TArray<int32>& Nearby)
	{
		const UMCConnection* C = MCSound_Connection(); if (!C) return;
		int32 Color = 16700985; // :134 MutableInt(16700985); addAndGet(5) runs before the first particle (:149)
		int32 RaiderCount = 0; // :135 nearbyRaiderCount: every remembered living entity within 48 of the bell, this count has no raider filter
		TArray<const FMCEntityRecord*> Raiders;
		for (int32 Eid : Nearby) if (const FMCEntityRecord* E = C->EntityStore.Find(Eid))
		{
			if (FVector::DistSquared(E->Pos, FVector(P.X + 0.5, P.Y + 0.5, P.Z + 0.5)) < 48.0 * 48.0) ++RaiderCount; // :135 closerToCenterThan(p.position(), 48.0)
			if (MCSpecial_BellRaider(*E, P, 48.0)) Raiders.Add(E); // :137 isRaiderWithinRange(bellPos, e)
		}
		static mcp::ParticleOptions EntityEffect(TEXT("entity_effect")); // :150 ParticleTypes.ENTITY_EFFECT
		for (const FMCEntityRecord* E : Raiders)
		{
			const double DX = E->Pos.X - P.X, DZ = E->Pos.Z - P.Z, Dist = FMath::Max(FMath::Sqrt(DX * DX + DZ * DZ), 1e-9); // :141-143 distBtwn: x/z only
			const int32 Count = FMath::Clamp((RaiderCount - 21) / -2, 3, 15); // :146 Math.clamp((nearbyRaiderCount - 21) / -2, 3, 15); Java int division truncates like C++
			for (int32 i = 0; i < Count; ++i)
			{
				Color += 5; EntityEffect.Color = Color; // :149 particleColor.addAndGet(5)
				MCParticles::Add(EntityEffect, FVector(P.X + 0.5 + 1.0 / Dist * DX, P.Y + 0.5, P.Z + 0.5 + 1.0 / Dist * DZ), FVector::ZeroVector); // :144-145 x3/z3, :150 y = bellPos.getY() + 0.5F, velocity 0
			}
		}
	}

	// tick :55-80 through clientTick :82-84: once ticks >= 5 (TICKS_BEFORE_RESONATION :25) with a raider within 32 (:121) the bell
	// resonates with the BELL_RESONATE sound (:69); after MAX_RESONATION_TICKS = 40 (:24, :73) showBellParticles runs (:76, :83).
	void MCSpecial_BellTick(const FIntVector& P, FState& S)
	{
		if (S.BellTicks >= 5 && S.BellResonationTicks == 0) // :67
		{
			const UMCConnection* C = MCSound_Connection();
			if (C) for (int32 Eid : S.BellNearby) if (const FMCEntityRecord* E = C->EntityStore.Find(Eid); E && MCSpecial_BellRaider(*E, P, 32.0)) // areRaidersNearby :119-127, HEAR range 32.0 (:121)
			{ S.bBellResonating = true; break; } // :68-69; playSound(null, ...) is silent in ClientLevel.playSeededSound (:694), the server sends BELL_RESONATE
		}
		if (!S.bBellResonating) return;
		if (S.BellResonationTicks < 40) ++S.BellResonationTicks; // :73-74
		else { MCSpecial_BellParticles(P, S.BellNearby); S.bBellResonating = false; } // :76-77 onResonationEnd = showBellParticles (clientTick :83)
	}
}

EMCSpecial MCSpecial_KindOf(uint32 Id)
{
	static const TArray<EMCSpecial> K = [] { TArray<EMCSpecial> A; for (uint32 i = 0; i < 40000; ++i) { const FMCBlockState* S = GMCBlockRegistry.GetState(i); A.Add(S ? KindOfName(S->Name) : EMCSpecial::None); } return A; }();
	return K.IsValidIndex((int32)Id) ? K[(int32)Id] : EMCSpecial::None;
}

void MCSpecial::SetData(int32 X, int32 Y, int32 Z, FNbtTag&& Tag) { GStates.FindOrAdd(FIntVector(X, Y, Z)).Nbt = MakeShared<FNbtTag>(MoveTemp(Tag)); ++GChunkVersion.FindOrAdd(FIntPoint(X >> 4, Z >> 4)); }

void MCSpecial::BlockEvent(int32 X, int32 Y, int32 Z, int32 B0, int32 B1)
{
	if (B0 != 1) return;
	FState& S = GStates.FindOrAdd(FIntVector(X, Y, Z));
	if (const UMCConnection* C = MCSound_Connection(); C && MCSpecial_KindOf(C->GetBlockStateAt(X, Y, Z)) == EMCSpecial::Pot) // DecoratedPotBlockEntity.triggerEvent :167-175 takes event 1 for itself
	{ if (B1 >= 0 && B1 < 2) { S.PotStyle = B1; S.PotAt = FMCEnvironment::Get().GetGameTime(); } return; } // B1 = WobbleStyle ordinal, guarded by data < values().length = 2 (:177-186 POSITIVE 7, NEGATIVE 10 ticks)
	S.bOpen = B1 > 0; // chest and shulker: how many look inside
	S.BellTicks = 0; S.BellDir = B1;                                      // bell: side that was hit
	if (const UMCConnection* Cn = MCSound_Connection(); Cn && MCSpecial_KindOf(Cn->GetBlockStateAt(X, Y, Z)) == EMCSpecial::Bell) { S.Kind = EMCSpecial::Bell; MCSpecial_BellRing(S, X, Y, Z); } // Q450 BellBlockEntity.triggerEvent :42-53: updateEntities() + resonationTicks = 0
}

void MCSpecial::ForgetChunk(int32 CX, int32 CZ) { for (auto It = GStates.CreateIterator(); It; ++It) if ((It.Key().X >> 4) == CX && (It.Key().Z >> 4) == CZ) { GTables.Remove(It.Key()); GPowered.Remove(It.Key()); GConduits.Remove(It.Key()); GSpinners.Remove(It.Key()); It.RemoveCurrent(); } }

void MCSpecial::EmitItem(const FString& R, const FString& N, const FMCPose& P, const FVector2D& Light, TMap<FString, FMCModelMesh>& Out, const FVector& Origin)
{
	if (!MCModels_Load()) return; FBuild B; B.Light = Light; B.Origin = Origin; auto Has = [&](const TCHAR* T) { return R.StartsWith(T); }; auto Put = [&](const char* L, const TCHAR* Tex) { if (mcm::ModelPart* M = Part(L)) { Reset(M); B.Add(M, P, Tex); } };
	auto Rust = [&] { return N.Contains(TEXT("exposed")) ? TEXT("_exposed") : N.Contains(TEXT("weathered")) ? TEXT("_weathered") : N.Contains(TEXT("oxidized")) ? TEXT("_oxidized") : TEXT(""); };
	if (Has(TEXT("Chest"))) Put("chest#main", *(FString(TEXT("mob/chest/")) + (N.Contains(TEXT("copper")) ? FString(TEXT("copper")) + Rust() : FString(N == TEXT("ender_chest") ? TEXT("ender") : Xmas() ? TEXT("christmas") : N == TEXT("trapped_chest") ? TEXT("trapped") : TEXT("normal")))));
	else if (Has(TEXT("ShulkerBox"))) Put("shulker_box#main", N == TEXT("shulker_box") ? TEXT("mob/shulker/shulker") : *(TEXT("mob/shulker/shulker_") + N.LeftChop(12)));
	else if (Has(TEXT("Skull")) || Has(TEXT("PlayerHead")))
	{
		FString HeadSkin; if (N.StartsWith(TEXT("player"))) MCSpecial_HeadSkinOf(MCItemModels::IdOf(N), HeadSkin); // the stack's PROFILE component, folded and stored per item id in MCConnection.cpp (PlayerHeadSpecialRenderer.java:47-50)
		Skull(B, P, N, 0.0f, HeadSkin);
	}
	else if (Has(TEXT("Conduit"))) Put("conduit#shell", TEXT("mob/conduit/base"));
	else if (Has(TEXT("CopperGolemStatue"))) { if (mcm::ModelPart* M = Part(N.EndsWith(TEXT("@=running")) ? "copper_golem_running#main" : N.EndsWith(TEXT("@=sitting")) ? "copper_golem_sitting#main" : N.EndsWith(TEXT("@=star")) ? "copper_golem_star#main" : "copper_golem#main")) { Reset(M); M->y = 0; M->zRot = UE_PI; B.Add(M, P, FString(TEXT("mob/copper_golem/copper_golem")) + Rust()); } }
	else if (Has(TEXT("DecoratedPot"))) { Put("decorated_pot_base#main", TEXT("mob/decorated_pot/decorated_pot_base")); 
		TArray<TPair<FString, int32>> Deco; int32 NoBase = -1; MCSpecial::ItemBannerData(MCItemModels::IdOf(N), Deco, NoBase); // POT_DECORATIONS as "pot/<side>/<item>" (MCConnection.cpp)
		if (mcm::ModelPart* Sides = Part("decorated_pot_sides#main"))
		{
			Reset(Sides);
			for (const char* Side : { "back", "left", "right", "front" }) // DecoratedPotSpecialRenderer.java:35-36, DecoratedPotRenderer.java:207-214
			{
				const FString Key = FString::Printf(TEXT("pot/%s/"), ANSI_TO_TCHAR(Side)); FString Tex;
				for (const auto& E : Deco) if (E.Key.StartsWith(Key)) Tex = MCSpecialPotTexture(E.Key.Mid(Key.Len()), FString());
				if (Tex.IsEmpty() || !MCReg_HasTexture(Tex)) Tex = TEXT("decorated_pot/decorated_pot_side"); B.Add(Sides->getChild(Side), P, TEXT("mob/") + Tex);
			}
		}
	}
	else if (Has(TEXT("Trident"))) Put("trident#main", TEXT("mob/trident/trident"));
	else if (Has(TEXT("Shield")))
	{
		TArray<TPair<FString, int32>> Pats; int32 BaseC = -1; MCSpecial::ItemBannerData(MCItemModels::IdOf(N), Pats, BaseC); // the stack's BANNER_PATTERNS + BASE_COLOR components, per item id in MCConnection.cpp (ShieldSpecialRenderer.java:49-53)
		if (Pats.IsEmpty() && BaseC < 0) Put("shield#main", TEXT("mob/shield/shield_base_nopattern")); // :53-54 hasPatterns = layers non-empty || BASE_COLOR present, else SHIELD_BASE_NO_PATTERN
		else if (mcm::ModelPart* M = Part("shield#main"))
		{
			Reset(M); B.Add(M, P, TEXT("mob/shield/shield_base")); // :54 SHIELD_BASE plate
			B.Lift += 0.0015; B.Add(M, P, TEXT("mob/shield/base"), GMCDye[FMath::Clamp(BaseC >= 0 ? BaseC : 0, 0, 15)]); // :71-82 submitPatterns layer 0 = SHIELD_PATTERN_BASE tinted requireNonNullElse(baseColor, DyeColor.WHITE) (:81)
			for (int32 i = 0; i < Pats.Num() && i < 16; ++i) { const FString Tex = MCReg_PatternTexture(Bare(Pats[i].Key), TEXT("shield")); if (!MCReg_HasTexture(Tex)) continue; B.Lift += 0.0015; B.Add(M, P, TEXT("mob/") + Tex + (Tex.Contains(TEXT("gradient")) ? TEXT("|t") : TEXT("")), GMCDye[FMath::Clamp(Pats[i].Value, 0, 15)]); } // BannerRenderer.java:215-218 up to 16 pattern layers over the plate, layer.color() pick tint (:233)
		}
	}
	else if (Has(TEXT("Banner")))
	{
		Put("standing_banner#main", TEXT("mob/banner/banner_base")); if (mcm::ModelPart* F = Part("standing_banner#flag")) { Reset(F); F->getChild("flag")->xRot = -0.0025f * UE_PI; B.Add(F, P, TEXT("mob/banner/banner_base")); B.Lift = 0.0015; B.Add(F, P, TEXT("mob/banner/base"), GMCDye[FMath::Max(0, DyeOf(N.LeftChop(7)))]); // base colour from the item name: BannerSpecialRenderer.java:23,60-63 unbaked "color" field, not the BASE_COLOR component
			TArray<TPair<FString, int32>> Pats; int32 BaseC = -1; MCSpecial::ItemBannerData(MCItemModels::IdOf(N), Pats, BaseC); // the stack's BANNER_PATTERNS component (BannerSpecialRenderer.java:29-31 extractArgument), per item id in MCConnection.cpp
			for (int32 i = 0; i < Pats.Num() && i < 16; ++i) { const FString Tex = MCReg_PatternTexture(Bare(Pats[i].Key), TEXT("banner")); if (!MCReg_HasTexture(Tex)) continue; B.Lift += 0.0015; B.Add(F, P, TEXT("mob/") + Tex + (Tex.Contains(TEXT("gradient")) ? TEXT("|t") : TEXT("")), GMCDye[FMath::Clamp(Pats[i].Value, 0, 15)]); } // placed-banner loop above (:307-311); BannerRenderer.java:215-218 max 16 layers, layer.color() pick tint (:233)
		}
	}
	else if (Has(TEXT("Bell"))) Put("bell#main", TEXT("mob/bell/bell_body")); // BellSpecialRenderer.java:14,32: BellModel State(0.0F, null) = no shake (BellModel.java:40-58), texture BELL_TEXTURE = bell/bell_body (BellRenderer.java:19); no 26.4 items json uses it, defensive
	else if (Has(TEXT("Book"))) Book(B, P, 0.0f, 0.0f, 0.0f, 0.0f); // BookSpecialRenderer.java:66: State(open_angle*PI/180, page1, page2); the only built-in use passes (0,0,0) (BuiltInBlockModels.java:309) and the dump carries no fields, so a closed book; texture = EnchantTableRenderer.BOOK_TEXTURE (BookSpecialRenderer.java:36)
	else if (Has(TEXT("EndCube"))) // EndCubeSpecialRenderer.java:31 -> AbstractEndPortalRenderer.submitSpecial :79-80: all 6 faces of the plain 0..1 cube, portal effect (no items json uses it, defensive)
	{
		FMCModelMesh& M = B.For(TEXT("@portal"));
		for (int32 d = 0; d < 6; ++d)
		{
			const int32 V = M.P.Num(); for (const auto& C : MCSpecial_PortalFaces[d]) { const FVector X = P.Point(C[0], C[1], C[2]); M.P.Add(FVector(X.X, X.Z, X.Y) * 100.0 + B.Origin); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D::ZeroVector); M.L.Add(B.Light); M.C.Add(FColor::White); } M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		}
	}
	else { static TSet<FString> Told; if (!Told.Contains(R)) { Told.Add(R); UE_LOG(LogMCUnreal, Warning, TEXT("ITEMS: no renderer for %s"), *R); } }
	for (auto& KV : B.Meshes) { FMCModelMesh& O = Out.FindOrAdd(KV.Key); const FMCModelMesh& M = KV.Value; const int32 V = O.P.Num(); O.P.Append(M.P); O.N.Append(M.N); O.UV.Append(M.UV); O.L.Append(M.L); O.C.Append(M.C); for (int32 T : M.T) O.T.Add(T + V); }
}

void MCSpecial::GlintItem(const FString& R, const FMCPose& P, FMCItemMeshes& Out, const FVector& Origin, int32 PatternLayers)
{
	// Q316: the held shield/trident glint. Of every *SpecialRenderer only these two use hasFoil in their bodies:
	// TridentSpecialRenderer.java:32-37 hasFoil -> entitySolidGlint(TridentModel.TEXTURE) (RenderTypes.java:163-176:
	// enchanted_glint_item, scale 0.5 ENTITY_GLINT_TEXTURING TextureTransform.java:14); ShieldSpecialRenderer.java:55-66
	// hasFoil && !hasPatterns -> entitySolidGlint(SHIELD_BASE_NO_PATTERN), with patterns patternedShieldGlint over all layers with SHIELD_BASE (:84-87,
	// the same glint texture and scale). The other special renderers only declare the parameter.
	if (!MCModels_Load()) return;
	auto Put = [&](const char* L, const TCHAR* Tex, double Lift = 0.0) { if (mcm::ModelPart* M = Part(L)) { Reset(M); MCItemModels::GlintModel(*M, P, Tex, 255, Lift, Out, MCGlintScale::Entity, false, Origin); } }; // EmitItem above draws with overlay 255, lift 0 (FBuild::Add)
	if (R.StartsWith(TEXT("Trident"))) Put("trident#main", TEXT("mob/trident/trident"));
	else if (R.StartsWith(TEXT("Shield"))) { if (PatternLayers < 0) Put("shield#main", TEXT("mob/shield/shield_base_nopattern")); else Put("shield#main", TEXT("mob/shield/shield_base"), 0.0015 * (FMath::Min(PatternLayers, 16) + 2)); } // over the last layer of EmitItem
}

const FNbtTag* MCSpecial::Data(const FIntVector& At) { const FState* S = GStates.Find(At); return S && S->Nbt ? S->Nbt.Get() : nullptr; }

namespace
{
	// Q323 CrumblingOverlay material + texture for the "mcdestroy" BE crack section. Replicates
	// AMCChunkActor::GetDestroyTexture/GetDestroyMaterial (MCChunkActor.cpp:169-260, private members):
	// unlit BLEND_Modulate (= vanilla crumbling RenderPipelines.java:863-889 DST_COLOR/SRC_COLOR),
	// Emissive = pow(Tex.rgb, 2.2), Opacity = 1, sRGB hardware decode (bEotf=false).
	UTexture2D* MCBE_CrackTexture()
	{
		static UTexture2D* T = nullptr; if (T) return IsValid(T) ? T : (T = nullptr);
		if (UTexture2D* Found = FindObject<UTexture2D>(nullptr, TEXT("mcdestroy"))) return T = Found; // the chunk actor's runtime copy if it was built first
		const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("MCUnreal/Textures/mcdestroy.png"));
		TArray<uint8> Png; if (!FFileHelper::LoadFileToArray(Png, *Path)) return nullptr;
		int32 W = 0, H = 0; TArray<uint8> BGRA; if (!MCDecodePngToBGRA(Png, W, H, BGRA)) return nullptr;
		TArray<uint8> Flipped; Flipped.SetNumUninitialized(W * H * 4); const int64 RowBytes = (int64)W * 4; // row flip, MCLoadBlockAtlas convention (MCChunkActor.cpp:186-191)
		for (int32 r = 0; r < H; ++r) FMemory::Memcpy(Flipped.GetData() + (int64)r * RowBytes, BGRA.GetData() + (int64)(H - 1 - r) * RowBytes, (size_t)RowBytes);
		return T = MCCreateTextureFromBGRA(TEXT("mcbecracks"), MCVecTexPathFromCVar(), Flipped.GetData(), W, H, /*bEotf=*/false, &Png); // unique name: the chunk actor lazily builds its own "mcdestroy"
	}
	UMaterialInterface* MCBE_CrackMaterial()
	{
		static UMaterialInterface* M = nullptr; if (M) return IsValid(M) ? M : (M = nullptr);
#if WITH_EDITOR
		UTexture2D* Tex = MCBE_CrackTexture(); if (!Tex) return nullptr;
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_BECrackMat")));
		Mat->MaterialDomain = MD_Surface; Mat->SetShadingModel(MSM_Unlit); Mat->TwoSided = true; Mat->BlendMode = BLEND_Modulate; Mat->TranslucencyPass = MTP_BeforeDOF; /* into the picture itself: after it, with the smoothing of FABULOUS and ULTRA (TSR), the engine leaves this blend out and no cracks were seen */
		UMaterialExpressionTextureSampleParameter2D* TexS = NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat);
		TexS->ParameterName = TEXT("DestroyTex"); TexS->Texture = Tex; TexS->SamplerType = Tex->SRGB ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor;
		UMaterialExpressionCustom* Pw = NewObject<UMaterialExpressionCustom>(Mat); Pw->OutputType = CMOT_Float3; Pw->Inputs[0].InputName = TEXT("T"); Pw->Inputs[0].Input.Expression = TexS; Pw->Inputs[0].Input.OutputIndex = 5;
		Pw->Code = Tex->SRGB ? TEXT("return T.a < 0.1 ? float3(1, 1, 1) : T.rgb * 4.5948;") : TEXT("return T.a < 0.1 ? float3(1, 1, 1) : pow(T.rgb * 2.0, 2.2);"); // as in MCChunkActor.cpp: twice the picture, nothing below alpha 0.1
		UMaterialExpressionConstant* Opq = NewObject<UMaterialExpressionConstant>(Mat); Opq->R = 1.0f;
		UMaterialEditorOnlyData* EO = Mat->GetEditorOnlyData(); EO->ExpressionCollection.AddExpression(TexS); EO->ExpressionCollection.AddExpression(Pw); EO->ExpressionCollection.AddExpression(Opq);
		if (FExpressionInput* Em = Mat->GetExpressionInputForProperty(MP_EmissiveColor)) { Em->Expression = static_cast<UMaterialExpression*>(Pw); Em->OutputIndex = 0; }
		if (FExpressionInput* Op = Mat->GetExpressionInputForProperty(MP_Opacity)) { Op->Expression = static_cast<UMaterialExpression*>(Opq); Op->OutputIndex = 0; }
		Mat->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); Mat->PostEditChangeProperty(Ev);
		Mat->AddToRoot(); MCMat::Keep(Mat, TEXT("MC_BECrackMat")); return M = Mat;
#else
		if (UMaterialInstanceDynamic* I = MCMat::Use(MCMat::Baked(TEXT("MC_BECrackMat")))) { I->SetTextureParameterValue(TEXT("DestroyTex"), MCBE_CrackTexture()); I->AddToRoot(); M = I; } return M;
#endif
	}

	void TickConduit(const FIntVector& P, FState& S, const UMCWorldManager& W) // ConduitBlockEntity.clientTick
	{
		++S.Ticks;
		if (FMCEnvironment::Get().GetGameTime() % 40 == 0)
		{
			S.Frame = 0; S.bActive = true; const FMCModelStore& M = FMCModelStore::Get();
			for (int32 x = -1; x <= 1 && S.bActive; ++x) for (int32 y = -1; y <= 1 && S.bActive; ++y) for (int32 z = -1; z <= 1 && S.bActive; ++z) S.bActive = M.State(W.GetStateId(P.X + x, P.Y + y, P.Z + z)).Fluid == 1;
			if (S.bActive) for (int32 x = -2; x <= 2; ++x) for (int32 y = -2; y <= 2; ++y) for (int32 z = -2; z <= 2; ++z)
			{
				const int32 ax = FMath::Abs(x), ay = FMath::Abs(y), az = FMath::Abs(z); if (ax < 2 && ay < 2 && az < 2) continue;
				if ((x == 0 && (ay == 2 || az == 2)) || (y == 0 && (ax == 2 || az == 2)) || (z == 0 && (ax == 2 || ay == 2))) S.Frame += (MCBlockFx::Facts(W.GetStateId(P.X + x, P.Y + y, P.Z + z)) & MCBlockFx::ConduitFrame) != 0;
			}
			S.bActive = S.bActive && S.Frame >= 16;
		}
		if (S.bActive) S.Turn += 1.0f;
	}
}

UMaterialInterface* MCSpecial_CrackMaterial() { return MCBE_CrackMaterial(); }

void MCSpecial::Tick(const FVector& Player, const UMCWorldManager* World)
{
	++GTicks;
	if (World) for (const FIntVector& T : GConduits) TickConduit(T, GStates.FindOrAdd(T), *World);
	for (const FIntVector& T : GTables) GStates.FindOrAdd(T); for (const FIntVector& T : GPowered) ++GStates.FindOrAdd(T).Anim;
	for (const FIntVector& T : GSpinners) if (FState* S = GStates.Find(T)) // spawner, trial spawner and vault client ticks
	{
		const FNbtTag* Nbt = S->Nbt ? S->Nbt.Get() : nullptr;
		if (S->Kind == EMCSpecial::Vault) { static const FNbtTag Empty; MCVault_Tick(S->Vault, Nbt ? *Nbt : Empty); } // VaultClientData.java:19-20
		else
		{
			const bool bTrial = S->Kind == EMCSpecial::TrialSpawner;
			double Speed = -1.0; if (bTrial) { const FString Ts = Prop(StateOf(S->State), TEXT("trial_spawner_state")); Speed = Ts == TEXT("active") ? 1000.0 : Ts == TEXT("waiting_for_players") ? 200.0 : -1.0; } // TrialSpawnerState.java:33-39 spinningMobSpeed
			int64 Next = 0; if (bTrial && Nbt) if (const FNbtTag* N = Nbt->Find(TEXT("next_mob_spawns_at"))) Next = N->L; // TrialSpawnerStateData.java:43, :315 LONG, default 0
			bool bHas = false; // SpawnData -> entity -> id non-empty, else getOrCreateDisplayEntity is null (BaseSpawner.java:236-249)
			if (Nbt) { const FNbtTag* SD = Nbt->Find(bTrial ? TEXT("spawn_data") : TEXT("SpawnData")); const FNbtTag* E = SD ? SD->Find(TEXT("entity")) : nullptr; const FNbtTag* Id = E ? E->Find(TEXT("id")) : nullptr; bHas = Id && !Id->Str.IsEmpty(); }
			double Range = 16.0; if (Nbt) if (const FNbtTag* R = Nbt->Find(TEXT("RequiredPlayerRange"))) Range = R->S; // BaseSpawner.java:219 short, default 16
			const bool bNear = FVector::DistSquared(Player, FVector(T.X + 0.5, T.Y + 0.5, T.Z + 0.5)) < Range * Range; // isNearPlayer (BaseSpawner.java:71-73)
			MCSpinningMob_Tick(S->Spin, bTrial, bNear, bHas, FMCEnvironment::Get().GetGameTime(), Next, Speed);
		}
	}
	for (auto& KV : GStates)
	{
		FState& S = KV.Value; S.OpenO = S.Open; if (S.BellTicks >= 0 && ++S.BellTicks >= 50) S.BellTicks = -1;
		if (S.Kind == EMCSpecial::Bell) MCSpecial_BellTick(KV.Key, S); // Q450 BellBlockEntity.clientTick :82-84 -> tick :55-80
		if (S.PotStyle >= 0 && FMCEnvironment::Get().GetGameTime() - S.PotAt > (S.PotStyle == 0 ? 7 : 10)) S.PotStyle = -1; // the wobble lasts WobbleStyle.duration ticks (DecoratedPotBlockEntity.java:177-186)
		if (!GTables.Contains(KV.Key)) { S.Open = FMath::Clamp(S.Open + (S.bOpen ? 0.1f : -0.1f), 0.0f, 1.0f); continue; }
		// EnchantingTableBlockEntity.bookAnimationTick
		const FVector C(KV.Key.X + 0.5, KV.Key.Y + 0.5, KV.Key.Z + 0.5); S.RotO = S.Rot; auto Wrap = [](float& A) { while (A >= UE_PI) A -= UE_TWO_PI; while (A < -UE_PI) A += UE_TWO_PI; };
		if (FVector::DistSquared(Player, C) < 9.0) { S.RotT = (float)FMath::Atan2(Player.Z - C.Z, Player.X - C.X); S.Open += 0.1f; if (S.Open < 0.5f || GRandom.RandRange(0, 39) == 0) { const float Old = S.FlipT; do S.FlipT += GRandom.RandRange(0, 3) - GRandom.RandRange(0, 3); while (Old == S.FlipT); } }
		else { S.RotT += 0.02f; S.Open -= 0.1f; }
		Wrap(S.Rot); Wrap(S.RotT); float Dl = S.RotT - S.Rot; Wrap(Dl); S.Rot += Dl * 0.4f; S.Open = FMath::Clamp(S.Open, 0.0f, 1.0f); ++S.Time; S.FlipO = S.Flip; S.FlipA += (FMath::Clamp((S.FlipT - S.Flip) * 0.4f, -0.2f, 0.2f) - S.FlipA) * 0.9f; S.Flip += S.FlipA;
	}
}

static TAutoConsoleVariable<int32> CVarAllAnew(TEXT("mc.test.specials.anew"), 0, TEXT("Test: 1 builds all special blocks of a chunk anew as soon as one of them moves, as until 1.0.2"));
void MCSpecial::Draw(UProceduralMeshComponent* Mesh, TFunctionRef<UProceduralMeshComponent*()> MovingMesh, const TArray<FMCSpecialBlock>& Blocks, int32 CX, int32 CZ, const UMCWorldManager& World, float Pt, bool& bDirty, int32& Sections, int32& MovingSections, const FVector& Eye, const FMCCullFrustum* Cull)
{
	struct FKept { int32 Version = -1, Tick = -1; uint32 Hash = 0; TArray<int32> Moving; double Next = 0; }; static TMap<const void*, FKept> Seen; FKept& K = Seen.FindOrAdd(Mesh);
	const AMCChunkActor* Actor = Cast<AMCChunkActor>(Mesh->GetOwner()); // Q323: SpecialMesh is a UPROPERTY component of AMCChunkActor (MCChunkActor.cpp:347); its private crack state drives the CrumblingOverlay
	const int32 Version = GChunkVersion.FindRef(FIntPoint(CX, CZ)); bool bStill = bDirty || K.Version != Version; if (!bStill && K.Tick == GTicks && !K.Moving.Num()) return;
	if (bStill || K.Tick != GTicks) // who moves can only change with a tick
	{
		TArray<int32> Now; uint32 Hash = 17; const auto State = [](const FIntVector& At) { return GStates.Find(At); };
		for (int32 i = 0; i < Blocks.Num(); ++i)
		{
			const FMCSpecialBlock& S = Blocks[i]; const FIntVector At(S.X, S.Y, S.Z); bool bMoving = MCSpecial_CrackStage(Actor, S.X, S.Y, S.Z) >= 0; // Q323: the crack stage advances every tick while a BE is mined, so rebuild like the animated BEs below
			if (S.Kind == EMCSpecial::EnchantTable) { GTables.Add(At); bMoving = true; }
			else if (S.Kind == EMCSpecial::Banner) bMoving = true;
			else if (S.Kind == EMCSpecial::Conduit) { GConduits.Add(At); const FState* D = State(At); bMoving |= D && D->bActive; }
			else if (S.Kind == EMCSpecial::Spawner || S.Kind == EMCSpecial::TrialSpawner || S.Kind == EMCSpecial::Vault) { GSpinners.Add(At); FState& Z = GStates.FindOrAdd(At); Z.Kind = S.Kind; Z.State = S.State; bMoving = true; } // spawners and vaults spin every frame, like the enchanting table book
			else if (S.Kind == EMCSpecial::Skull) { static TMap<uint32, int8> Known; int8* N = Known.Find(S.State); if (!N) N = &Known.Add(S.State, StateOf(S.State).Name.Contains(TEXT("n_")) ? (Prop(StateOf(S.State), TEXT("powered")) == TEXT("true") ? 2 : 1) : 0); if (*N == 2) { GPowered.Add(At); bMoving = true; } else if (*N == 1) GPowered.Remove(At); }
			else if (S.Kind == EMCSpecial::TestInstance || S.Kind == EMCSpecial::Structure) bMoving = true; // the lines keep their width on the screen, so they follow the camera // Q324: the beam scroll/rotation advances with animationTime every frame (BeaconRenderer.java:47)
			if (const FState* D = State(At)) bMoving |= D->Open != D->OpenO || D->BellTicks >= 0 || D->PotStyle >= 0 || D->bOpen != (D->Open > 0.0f);
			if (S.Kind == EMCSpecial::Chest) for (int32 d = 2; d < 6; ++d) if (const FState* D = State(At + StepOf(d))) bMoving |= D->Open != D->OpenO; // the other half may live in the next chunk
			if (bMoving) { Now.Add(i); Hash = HashCombineFast(Hash, (uint32)i); }
		}
		bStill |= Hash != K.Hash; K.Hash = Hash; K.Moving = MoveTemp(Now); K.Tick = GTicks; // one that has come to rest goes back to the others
	}
	if (K.Moving.Num() && CVarAllAnew.GetValueOnGameThread()) bStill = true;
	if (!bStill && !K.Moving.Num()) return;
	if (!MCModels_Load()) return;
	const auto Build = [&](UProceduralMeshComponent* Mesh, const TArray<int32>& Which, int32& Sections)
	{
	FBuild B; B.Origin = FVector::ZeroVector; B.Actor = Actor;
	TMap<FString, TArray<FVector2D>> Hang; // the writing of hanging signs goes along with its board: 2 + blocks below the fixing, length
	for (const int32 Index : Which)
	{
		const FMCSpecialBlock& S = Blocks[Index];
		int32 Hd = 0, Ht = 0; if (S.Kind != EMCSpecial::Sign || !MCHang_At(S.State, [&](int32 n) { return World.GetStateId(S.X, S.Y + n, S.Z); }, Hd, Ht)) { DrawOne(B, S, World, Pt); continue; }
		TMap<FString, int32> Had; for (const auto& KV : B.Meshes) Had.Add(KV.Key, KV.Value.P.Num()); DrawOne(B, S, World, Pt);
		for (const auto& KV : B.Meshes) { const int32* H = Had.Find(KV.Key); const int32 From = H ? *H : 0; if (From >= KV.Value.P.Num()) continue; TArray<FVector2D>& To = Hang.FindOrAdd(KV.Key); To.SetNumZeroed(KV.Value.P.Num()); for (int32 i = From; i < To.Num(); ++i) To[i] = FVector2D(2.0 + FMath::Max(0.0, Hd + 1 - (KV.Value.P[i].Z / 100.0 - S.Y)), Ht); }
	}
	int32 Sec = 0;
	for (auto& KV : B.Meshes)
	{
		FMCModelMesh& M = KV.Value; if (!M.P.Num()) continue; FString Tex = KV.Key; const bool bG = Tex.RemoveFromEnd(TEXT("|g")), bS = Tex.RemoveFromEnd(TEXT("|s")), bA = Tex.RemoveFromEnd(TEXT("|a")) || bS || bG, bT = Tex.RemoveFromEnd(TEXT("|t")) || bA; // a mob in a spawner brings all kinds (as MCItemModels::Upload)
		UMaterialInterface* Mat = Tex == TEXT("mcdestroy") ? MCBE_CrackMaterial() : Tex[0] == TEXT('@') ? MCBlockFx::PortalMaterial(Tex == TEXT("@gateway")) : MCWorldTextureMaterial(Tex, bT, bA, bS, bG); if (!Mat) continue; // Q323: the BE crack section draws with the replicated MC_DestroyMat
		TArray<FVector2D>* Hg = Hang.Find(KV.Key); if (Hg) Hg->SetNumZeroed(M.P.Num()); Mesh->CreateMeshSection(Sec, M.P, M.T, M.N, M.UV, M.L, {}, Hg ? *Hg : TArray<FVector2D>(), M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Sec++, MCLook_For(Mat, true));
	}
	for (int32 i = Sec; i < Sections; ++i) Mesh->ClearMeshSection(i);
	Sections = Sec; MCPlain_Built(Mesh);
	};
	if (bStill) { bDirty = false; K.Version = Version; TArray<int32> Rest; Rest.Reserve(Blocks.Num()); for (int32 i = 0, m = 0; i < Blocks.Num(); ++i) if (m < K.Moving.Num() && K.Moving[m] == i) ++m; else Rest.Add(i); Build(Mesh, Rest, Sections); }
	if (!K.Moving.Num()) { if (MovingSections) { MovingMesh()->ClearAllMeshSections(); MovingSections = 0; } return; }
	// Near ones in every picture, and only those in sight. From 16 blocks on the slow swing of a banner needs fewer steps, down to 20 a second at the edge; then all of them, so that none is missing when one turns round.
	double Away2 = 1e30; for (const int32 i : K.Moving) Away2 = FMath::Min(Away2, FVector::DistSquared(Eye, FVector(Blocks[i].X + 0.5, Blocks[i].Y + 0.5, Blocks[i].Z + 0.5))); const double Away = FMath::Sqrt(Away2), Time = FPlatformTime::Seconds(); if (Away > 16.0 && !bStill && Time < K.Next) return;
	K.Next = Time + FMath::Min(0.05, (Away - 16.0) * 0.0009); TArray<int32> In; if (Away > 16.0 || !Cull) In = K.Moving; else for (const int32 i : K.Moving) { const FMCSpecialBlock& S = Blocks[i]; if (S.Kind == EMCSpecial::TestInstance || S.Kind == EMCSpecial::Structure || Cull->IsVisible(FVector(S.X - 1.0, S.Y - 2.0, S.Z - 1.0), FVector(S.X + 2.0, S.Y + 3.0, S.Z + 2.0))) In.Add(i); }
	if (In.Num() || MovingSections) Build(MovingMesh(), In, MovingSections);
}
