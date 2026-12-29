#include "World/MCStructureBoxes.h"
#include "World/MCSpecialBlocks.h"    // FMCSpecialBlock (:15)
#include "Entity/MCModelDraw.h"       // FMCModelMesh (:8), MCWorldTextureMaterial (:33)
#include "Generated/MCFont.generated.h" // MCGFont glyphs for the billboard error text
#include "World/MCBlockRegistry.h"    // GMCBlockRegistry.GetState: names of the invisible-block marks
#include "World/MCEnvironment.h"      // FMCEnvironment::Get().GetGameTime: beam animation time
#include "Net/MCConnection.h"         // UMCConnection: GetBlockStateAt (:201), IsInstabuild (:202), IsGameMaster (:207)
#include "Sound/MCSoundLoops.h"       // MCSound_Connection() (MCSpecialBlocks.cpp:18)
#include "Player/MCPhysics.h"         // GMCPlayer: Pos (MC block units, Y = height), YRot/XRot, bSpectator, EyeHeight()
#include "Player/MCUnrealPlayerController.h" // GMCameraType (isScoping, same check as MCSpecialBlocks.cpp:416)
#include "Player/MCHand.h"            // GMCHand.bUsing/UseItemId + FMCItemUse::Spyglass (isScoping)
#include "Engine/Engine.h"            // GEngine->GameViewport->GetWorld for viewport + FOV (MCCreativeScreen.cpp:982 pattern; UEngine has no GetFirstPlayerController)
#include "Engine/World.h"             // UWorld::GetFirstPlayerController (MCEntityHitboxes.cpp:74)
#include "Engine/GameViewportClient.h"// UGameViewportClient definition for ->GetWorld (Engine.h only forward-declares it)
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

namespace MCStructureBoxes
{
	namespace
	{
		FColor MCSBX_ARGB(int32 C) { return FColor((uint8)((C >> 16) & 0xFF), (uint8)((C >> 8) & 0xFF), (uint8)(C & 0xFF), (uint8)((C >> 24) & 0xFF)); } // MCEntityHitboxes.cpp:24

		FString MCSBX_TextOf(const FNbtTag& T) // plain text of a component, copy of MCSpecialBlocks.cpp:94-101
		{
			if (T.Type == ENbtType::String) return T.Str;
			FString S; if (const FNbtTag* X = T.Find(TEXT(""))) S += MCSBX_TextOf(*X); if (const FNbtTag* X = T.Find(TEXT("text"))) S += X->Str;
			if (const FNbtTag* X = T.Find(TEXT("extra"))) for (const auto& E : X->List) S += MCSBX_TextOf(*E);
			for (const auto& E : T.List) S += MCSBX_TextOf(*E);
			return S;
		}

		// Gizmo state in mesh-local UE units. MC point (x, y-up, z) -> mesh-local
		// (x*100 - (S.X>>4)*1600, z*100 - (S.Z>>4)*1600, y*100): DrawOne translates by
		// (S.X & 15, S.Y, S.Z & 15) (MCSpecialBlocks.cpp:258) and the chunk actor sits at
		// ((S.X>>4)*1600, (S.Z>>4)*1600, 0) (MCWorldManager.cpp:267-268). GMCPlayer.Pos is in MC
		// block units (feet), Y = height (MCPhysics.cpp:819 gravity 0.08 blocks/tick; MCHud.cpp:1081
		// eye vs block-unit ranges); camera UE = (Pos.X*100, Pos.Z*100, (Pos.Y+EyeHeight())*100)
		// (MCUnrealPlayerController.cpp:3464, :3478-3484), minus the chunk origin.
		struct FMCSBXGiz
		{
			TMap<FString, FMCModelMesh>& Maps; FMCModelMesh& M; FVector Cam, Fwd; double Half = 0, OrgX = 0, OrgZ = 0;
			FMCSBXGiz(TMap<FString, FMCModelMesh>& Maps_, const FMCSpecialBlock& S, const TCHAR* Tex) : Maps(Maps_), M((Maps_.FindOrAdd(TEXT("mcfont")), Maps_.FindOrAdd(TEXT("mob/end_portal/end_gateway_beam|a")), Maps_.FindOrAdd(Tex))) // all three keys first: a later new key would move the meshes in memory under M
			{
				OrgX = (double)((S.X >> 4) * 1600); OrgZ = (double)((S.Z >> 4) * 1600);
				Cam = FVector(GMCPlayer.Pos.X * 100.0 - OrgX, GMCPlayer.Pos.Z * 100.0 - OrgZ, (GMCPlayer.Pos.Y + GMCPlayer.EyeHeight()) * 100.0);
				const float YR = FMath::DegreesToRadians(GMCPlayer.YRot), PR = FMath::DegreesToRadians(GMCPlayer.XRot); // view vector in (mcX, mcY-up, mcZ) (MCEntityHitboxes.cpp:39-43) -> mesh (fx, fz, fy)
				Fwd = FVector(-FMath::Sin(YR) * FMath::Cos(PR), FMath::Cos(YR) * FMath::Cos(PR), -FMath::Sin(PR));
				int32 Vw = 1280, Vh = 720; double Fov = 70.0; // fallbacks as MCEntityHitboxes.cpp:77-78
				UWorld* W = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr; // MCCreativeScreen.cpp:982; UWorld::GetFirstPlayerController per MCEntityHitboxes.cpp:74
				if (W) if (const APlayerController* PC = W->GetFirstPlayerController()) { int32 W2 = 0, H2 = 0; PC->GetViewportSize(W2, H2); if (W2 > 0) Vw = W2; if (PC->PlayerCameraManager) Fov = PC->PlayerCameraManager->GetFOVAngle(); Vh = H2; }
				(void)Vh;
				Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / Vw * FMath::Tan(FMath::DegreesToRadians(Fov * 0.5)); // MCEntityHitboxes.cpp:78
			}
			FVector Ue(const FVector& P) const { return (Loc(P) - Cam) * (255.0 / 256.0); } // MCEntityHitboxes.cpp:80
			FVector Loc(const FVector& P) const { return FVector(P.X * 100.0 - OrgX, P.Z * 100.0 - OrgZ, P.Y * 100.0); } // mesh-local of an MC point
			void Line(FVector A, FVector B, int32 Col) // copy of MCEntityHitboxes.cpp:81-90 (Gizmo line width 3.0, Gizmos.java:56)
			{
				A = Ue(A); B = Ue(B); double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
				if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
				const FVector Sd = FVector::CrossProduct(B - A, A).GetSafeNormal(); const int32 V = M.P.Num();
				M.P.Append({ A + Sd * (Half * Da) + Cam, A - Sd * (Half * Da) + Cam, B - Sd * (Half * Db) + Cam, B + Sd * (Half * Db) + Cam });
				M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
				const FColor C = MCSBX_ARGB(Col);
				for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(C); }
			}
			void Cuboid(FVector Lo, FVector Hi, int32 Col, bool bCorner = false) // bCorner: coloredCornerStroke, the three edges at the lowest corner red, green and blue (CuboidGizmo.java:28-30); Gizmos.cuboid stroke: the 12 box edges (MCEntityHitboxes.cpp:91-96)
			{
				const FVector P[8] = { { Lo.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Lo.X, Hi.Y, Lo.Z }, { Lo.X, Lo.Y, Hi.Z }, { Hi.X, Lo.Y, Hi.Z }, { Hi.X, Hi.Y, Hi.Z }, { Lo.X, Hi.Y, Hi.Z } };
				static const int32 Edges[12][2] = { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
				const auto Times = [Col](int32 M) { uint32 R = 0; for (int32 Sh = 0; Sh < 32; Sh += 8) R |= (((uint32)Col >> Sh & 255) * ((uint32)M >> Sh & 255) / 255) << Sh; return (int32)R; }; // ARGB.multiply
				for (int32 i = 0; i < 12; ++i) Line(P[Edges[i][0]], P[Edges[i][1]], !bCorner ? Col : i == 0 ? Times(-34953) : i == 3 ? Times(-8913033) : i == 8 ? Times(-8947713) : Col);
			}
			void Fill(const FVector& Lo, const FVector& Hi, const FColor& Col) // GizmoStyle.fill: all 6 faces, both windings so the face shows from either side
			{
				auto Quad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D)
				{
					const FVector a = Ue(A) + Cam, b = Ue(B) + Cam, c = Ue(C) + Cam, d = Ue(D) + Cam; const int32 V = M.P.Num();
					M.P.Append({ a, b, c, d }); M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
					for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(Col); }
				};
				Quad({ Lo.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Lo.X, Hi.Y, Lo.Z });
				Quad({ Lo.X, Lo.Y, Hi.Z }, { Hi.X, Lo.Y, Hi.Z }, { Hi.X, Hi.Y, Hi.Z }, { Lo.X, Hi.Y, Hi.Z });
				Quad({ Lo.X, Lo.Y, Lo.Z }, { Lo.X, Hi.Y, Lo.Z }, { Lo.X, Hi.Y, Hi.Z }, { Lo.X, Lo.Y, Hi.Z });
				Quad({ Hi.X, Lo.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Hi.X, Hi.Y, Hi.Z }, { Hi.X, Lo.Y, Hi.Z });
				Quad({ Lo.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Lo.Z }, { Hi.X, Lo.Y, Hi.Z }, { Lo.X, Lo.Y, Hi.Z });
				Quad({ Lo.X, Hi.Y, Lo.Z }, { Hi.X, Hi.Y, Lo.Z }, { Hi.X, Hi.Y, Hi.Z }, { Lo.X, Hi.Y, Hi.Z });
			}
			void Text(const FString& Str, const FVector& Anchor) // Gizmos.billboardText (Gizmos.java:105-107) + Font.drawInBatch with scale 0.16/16 = 0.01 blocks per font pixel, whiteAndCentered (centered, glyphs hang below the anchor)
			{
				FMCModelMesh& T = Maps.FindOrAdd(TEXT("mcfont")); // same section as the sign text (MCSpecialBlocks.cpp:147)
				float X = -(float)MCGFont::GFontWidth(*Str) / 2.0f; // fontX = -width/2 (whiteAndCentered)
				const FVector A = Loc(Anchor), Up(0, 0, 1); // mesh z = MC y (up)
				const FVector R0 = FVector::CrossProduct(Up, Fwd).GetSafeNormal(), U0 = FVector::CrossProduct(Fwd, R0); // screen right and up: Unreal is left-handed, so right = up x forward
				const FColor White(255, 255, 255, 255);
				for (const TCHAR Ch : Str)
				{
					const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)Ch); if (!G) { X += 6; continue; } // MCSpecialBlocks.cpp:160
					if (G->Kind == MCGFont::FONT_GLYPH_BITMAP)
					{
						const float X1 = X + (float)G->W, Y0 = (float)G->Top, Y1 = Y0 + (float)G->H; // font coords, y down from the anchor; glyph quads as MCSpecialBlocks.cpp:163-171
						const int32 V = T.P.Num();
						T.P.Append({ A + R0 * (1.0f * X) + U0 * (-1.0f * Y0), A + R0 * (1.0f * X) + U0 * (-1.0f * Y1), A + R0 * (1.0f * X1) + U0 * (-1.0f * Y1), A + R0 * (1.0f * X1) + U0 * (-1.0f * Y0) }); // 0.01 blocks = 1 cm per font pixel
						for (int32 k = 0; k < 4; ++k) { T.N.Add(FVector::UpVector); T.C.Add(White); T.L.Add(FVector2D(240, 240)); } // gizmo white light 0xF0F0F0
						T.UV.Append({ FVector2D(G->U0, 1 - G->V0), FVector2D(G->U0, 1 - G->V1), FVector2D(G->U1, 1 - G->V1), FVector2D(G->U1, 1 - G->V0) });
						T.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
					}
					X += G->Advance;
				}
			}
		};

		// Beacon beam, copy of MCBlockFx.cpp:277-293 (BeaconRenderer.submitBeaconBeam). The Far uv2 array
		// is baked into UV0 here: SpecialMesh sections carry a single UV channel (MCSpecialBlocks.cpp:640),
		// and V = UV + Far gives exactly {1-V1, 1-V2, 1-V2, 1-V1} per side.
		void MCSBX_BeamPart(FMCModelMesh& O, const FVector& Base, double Cs, double Sn, uint32 Argb, uint8 Alpha, double Y0, double Y1, const double (&C)[4][2], double V1, double V2)
		{
			static const int32 Side[4][2] = { { 0, 1 }, { 3, 2 }, { 1, 3 }, { 2, 0 } }; const FColor Col((uint8)(Argb >> 16), (uint8)(Argb >> 8), (uint8)Argb, Alpha);
			for (const auto& S : Side)
			{
				const int32 V = O.P.Num(); auto Pt = [&](int32 k, double Y) { const double X = C[k][0], Z = C[k][1]; return FVector(X * Cs + Z * Sn, Z * Cs - X * Sn, Y) * 100.0 + Base; };
				O.P.Append({ Pt(S[0], Y1), Pt(S[0], Y0), Pt(S[1], Y0), Pt(S[1], Y1) }); O.UV.Append({ { 1, (float)(1 - V1) }, { 1, (float)(1 - V2) }, { 0, (float)(1 - V2) }, { 0, (float)(1 - V1) } });
				for (int32 k = 0; k < 4; ++k) { O.N.Add(FVector::UpVector); O.C.Add(Col); O.L.Add(FVector2D(1000, 1000)); } O.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
			}
		}
		void MCSBX_Beam(FMCModelMesh& Solid, FMCModelMesh& Glow, const FVector& At, double Scale, double Time, int32 Start, int32 Height, uint32 Color, double R, double G)
		{
			const double Scroll = Height < 0 ? Time : -Time, X = Scroll * 0.2 - FMath::FloorToDouble(Scroll * 0.1), Off = X - FMath::FloorToDouble(X), V2 = -1.0 + Off, A = FMath::DegreesToRadians(Time * 2.25 - 45.0); const FVector C = At + FVector(50, 50, 0);
			MCSBX_BeamPart(Solid, C, FMath::Cos(A), FMath::Sin(A), Color, 255, Start, Start + Height, { { 0, R }, { R, 0 }, { -R, 0 }, { 0, -R } }, Height * Scale * (0.5 / R) + V2, V2);
			MCSBX_BeamPart(Glow, C, 1, 0, Color, 32, Start, Start + Height, { { -G, -G }, { G, -G }, { -G, G }, { G, G } }, Height * Scale + V2, V2);
		}

		FString MCSBX_NameOf(uint32 Id) { const FMCBlockState* S = GMCBlockRegistry.GetState(Id); return S ? S->Name : FString(); } // StateOf pattern, MCSpecialBlocks.cpp:76
	}

	void DrawStructure(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& S, const FNbtTag* Nbt, float Pt)
	{
		(void)Pt; // the structure box is static
		// Nbt reads identical to Gui/MCStructureScreens.cpp:150-179 (StructureBlockEntity.loadAdditional :104-128).
		FIntVector Off(0, 1, 0); // DEFAULT_POS (SBE:47), clamped -48..48 (SBE:109-111)
		int32 SzX = 0, SzY = 0, SzZ = 0; // DEFAULT_SIZE zero (SBE:48), clamped 0..48 (SBE:113-115)
		FString Rot = TEXT("NONE"), Mir = TEXT("NONE"), Mode = TEXT("DATA"); // LEGACY_CODEC uppercase names, defaults NONE/NONE/DATA (SBE:117-119)
		bool bShowAir = false, bShowBox = true; // showair default false (SBE:123), showboundingbox default true (SBE:124)
		if (Nbt)
		{
			Off.X = FMath::Clamp(Nbt->GetInt(TEXT("posX"), 0), -48, 48); Off.Y = FMath::Clamp(Nbt->GetInt(TEXT("posY"), 1), -48, 48); Off.Z = FMath::Clamp(Nbt->GetInt(TEXT("posZ"), 0), -48, 48);
			SzX = FMath::Clamp(Nbt->GetInt(TEXT("sizeX"), 0), 0, 48); SzY = FMath::Clamp(Nbt->GetInt(TEXT("sizeY"), 0), 0, 48); SzZ = FMath::Clamp(Nbt->GetInt(TEXT("sizeZ"), 0), 0, 48);
			if (const FNbtTag* T = Nbt->Find(TEXT("rotation"))) if (T->Type == ENbtType::String) Rot = T->Str;
			if (const FNbtTag* T = Nbt->Find(TEXT("mirror"))) if (T->Type == ENbtType::String) Mir = T->Str;
			if (const FNbtTag* T = Nbt->Find(TEXT("mode"))) if (T->Type == ENbtType::String) Mode = T->Str;
			if (const FNbtTag* T = Nbt->Find(TEXT("showair"))) bShowAir = T->B != 0;
			if (const FNbtTag* T = Nbt->Find(TEXT("showboundingbox"))) bShowBox = T->B != 0;
		}
		// renderMode (StructureBlockEntity.java:468-476): 0 NONE, 1 BOX, 2 BOX_AND_INVISIBLE_BLOCKS
		int32 EM = 0;
		if (Mode == TEXT("SAVE") || Mode == TEXT("LOAD")) EM = (Mode == TEXT("SAVE") && bShowAir) ? 2 : ((Mode != TEXT("SAVE") && !bShowBox) ? 0 : 1);
		if (EM == 0) return;
		// getRenderableBox (SBE:479-533): corners in structure-offset space, origin = structurePos.
		const int32 XO = Off.X, ZO = Off.Z, Y0 = Off.Y, Y1 = Y0 + SzY; // :482-485
		int32 XDiff = SzX, ZDiff = SzZ;
		if (Mir == TEXT("LEFT_RIGHT")) { XDiff = SzX; ZDiff = -SzZ; } // :489-491
		else if (Mir == TEXT("FRONT_BACK")) { XDiff = -SzX; ZDiff = SzZ; } // :493-495
		int32 X0 = XO, Z0 = ZO, X1 = XO + XDiff, Z1 = ZO + ZDiff;
		if (Rot == TEXT("CLOCKWISE_90")) { X0 = ZDiff < 0 ? XO : XO + 1; Z0 = XDiff < 0 ? ZO + 1 : ZO; X1 = X0 - ZDiff; Z1 = Z0 + XDiff; } // :507-511
		else if (Rot == TEXT("CLOCKWISE_180")) { X0 = XDiff < 0 ? XO : XO + 1; Z0 = ZDiff < 0 ? ZO : ZO + 1; X1 = X0 - XDiff; Z1 = Z0 - ZDiff; } // :513-517
		else if (Rot == TEXT("COUNTERCLOCKWISE_90")) { X0 = ZDiff < 0 ? XO + 1 : XO; Z0 = XDiff < 0 ? ZO : ZO + 1; X1 = X0 + ZDiff; Z1 = Z0 - XDiff; } // :519-523
		else { X0 = XDiff < 0 ? XO + 1 : XO; Z0 = ZDiff < 0 ? ZO + 1 : ZO; X1 = X0 + XDiff; Z1 = Z0 + ZDiff; } // :524-528
		// RenderableBox.fromCorners (BoundingBoxRenderable.java:18-23): min per axis, size = max - min
		const int32 Lx = FMath::Min(X0, X1), Ly = FMath::Min(Y0, Y1), Lz = FMath::Min(Z0, Z1);
		const int32 Bx = FMath::Abs(X1 - X0), By = FMath::Abs(Y1 - Y0), Bz = FMath::Abs(Z1 - Z0);
		// isVisible = canUseGameMasterBlocks() || isSpectator() (BlockEntityWithBoundingBoxRenderer.java:48)
		UMCConnection* Conn = MCSound_Connection();
		if (!GMCPlayer.bSpectator && !(Conn && Conn->IsInstabuild() && Conn->IsGameMaster())) return;
		if (Bx < 1 || By < 1 || Bz < 1) return; // submit :94
		FMCSBXGiz G(Meshes, S, TEXT("mob/beacon/beacon_beam|a")); // hitbox material (MCEntityHitboxes.cpp:188) via the |a suffix (MCSpecialBlocks.cpp:638)
		// White stroke cuboid startingPos..startingPos+size (BEWBR:95-102); colorFromFloat(1.0, 0.9, 0.9, 0.9)
		// takes ALPHA first (ARGB.java:313-315) = 0xFFE5E5E5 = -1710619. startingPos = blockPos.offset(localPos) (:51-54).
		const FVector SP(S.X + Lx, S.Y + Ly, S.Z + Lz);
		G.Cuboid(SP, SP + FVector((double)Bx, (double)By, (double)Bz), -1710619, true);
		if (EM != 2) return;
		// Invisible-block marks (BEWBR:56-77 extract, :109-142 render). GetBlockStateAt returns 0 for air/unloaded.
		for (int32 x = 0; x < Bx; ++x) for (int32 y = 0; y < By; ++y) for (int32 z = 0; z < Bz; ++z)
		{
			const uint32 Id = Conn ? Conn->GetBlockStateAt(SP.X + x, SP.Y + y, SP.Z + z) : 0;
			const FString N = Id ? MCSBX_NameOf(Id) : TEXT("air"); int32 Col; float Scale;
			if (N == TEXT("air")) { Col = -8421377; Scale = 0.05f; } // colorFromFloat(1.0, 0.5, 0.5, 1.0) = 0xFF7F7FFF (BEWBR:128-129), AIR scale 0.05 (:120)
			else if (N == TEXT("structure_void")) { Col = -16449; Scale = 0.0f; } // 0xFFFFBFBF (:130-131)
			else if (N == TEXT("barrier")) { Col = -65536; Scale = 0.0f; } // (:132-133)
			else if (N == TEXT("light")) { Col = -256; Scale = 0.0f; } // (:134-135)
			else continue; // no mark for other blocks (:62-74 leaves the entry null)
			const FVector A(SP.X + x + 0.45 - Scale, SP.Y + y + 0.45 - Scale, SP.Z + z + 0.45 - Scale), B(SP.X + x + 0.55 + Scale, SP.Y + y + 0.55 + Scale, SP.Z + z + 0.55 + Scale); // :121-126
			G.Cuboid(A, B, Col);
		}
	}

	void DrawTestInstance(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& S, const FNbtTag* Nbt, float Pt)
	{
		// Nbt: TestInstanceBlockEntity.loadAdditional (TIBE:159-163) + Data.CODEC (:418-428); defaults from
		// the default data (:67): status cleared, size zero, rotation none, no error message. Padding is the
		// test holder's, default 0 with an empty holder (TIBE:330-332).
		FString Status = TEXT("cleared"), Rot = TEXT("none"), ErrText; int32 Sz[3] = { 0, 0, 0 };
		const FNbtTag* Data = Nbt ? Nbt->Find(TEXT("data")) : nullptr;
		if (Data)
		{
			if (const FNbtTag* T = Data->Find(TEXT("rotation"))) if (T->Type == ENbtType::String) Rot = T->Str; // Rotation.CODEC = StringRepresentable.fromEnum: lowercase ids "none"/"clockwise_90"/"180"/"counterclockwise_90" (Rotation.java:17-22, :118-121)
			if (const FNbtTag* T = Data->Find(TEXT("size"))) // Vec3i; same read as Gui/MCTestBlockScreens.cpp:176-185
			{
				if (T->Type == ENbtType::IntArray) for (int32 i = 0; i < 3 && i < T->IntArray.Num(); ++i) Sz[i] = T->IntArray[i];
				else for (int32 i = 0; i < 3 && i < T->List.Num(); ++i) if (T->List[i] && T->List[i]->Type == ENbtType::Int) Sz[i] = T->List[i]->I;
			}
			if (const FNbtTag* T = Data->Find(TEXT("status"))) if (T->Type == ENbtType::String) Status = T->Str; // Status.CODEC = lowercase string "cleared"/"running"/"finished" (TIBE:471-476)
			if (const FNbtTag* T = Data->Find(TEXT("error_message"))) ErrText = MCSBX_TextOf(*T); // optional Component (TIBE:427)
		}
		// getRotation (TIBE:121-123): empty test holder -> NONE.getRotated(data.rotation) returns data.rotation (Rotation.java:80)
		const bool bSwitched = Rot == TEXT("clockwise_90") || Rot == TEXT("counterclockwise_90");
		const int32 TSz[3] = { bSwitched ? Sz[2] : Sz[0], Sz[1], bSwitched ? Sz[0] : Sz[2] }; // getTransformedSize (TIBE:205-212)
		FMCSBXGiz G(Meshes, S, TEXT("mob/beacon/beacon_beam|a"));
		// renderMode is always BOX (TIBE:174-176); box localPos = STRUCTURE_OFFSET (0,1,1) + padding (TIBE:61, :188-192),
		// white stroke cuboid when every axis >= 1 (BEWBR:94-102), color 0xFFE5E5E5 = -1710619. The box goes
		// through BEWBR.submit, so it needs the same visibility as the structure box (BEWBR:48, :88).
		const FVector SP(S.X, S.Y + 1, S.Z + 1);
		UMCConnection* Conn = MCSound_Connection();
		if (GMCPlayer.bSpectator || (Conn && Conn->IsInstabuild() && Conn->IsGameMaster()))
			if (TSz[0] >= 1 && TSz[1] >= 1 && TSz[2] >= 1) G.Cuboid(SP, SP + FVector((double)TSz[0], (double)TSz[1], (double)TSz[2]), -1710619, true);
		// Beam (getBeamSections TIBE:195-203): cleared -> none (BEAM_CLEARED empty :56-57); running -> gray
		// 0xFF808080 (:58); finished -> green 0xFF00FF00 without an error, red 0xFFFF0000 with one (empty test
		// holder -> required, :199-202). Single section: start 0, height 2048 (BeaconRenderer.java:55, :65).
		int32 Col = 0;
		if (Status == TEXT("running")) Col = 0xFF808080;
		else if (Status == TEXT("finished")) Col = ErrText.IsEmpty() ? 0xFF00FF00 : 0xFFFF0000;
		if (Col)
		{
			const bool bScoping = GMCameraType == 0 && GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; // player.isScoping, MCSpecialBlocks.cpp:416
			const FVector CamUE(GMCPlayer.Pos.X * 100.0, GMCPlayer.Pos.Z * 100.0, (GMCPlayer.Pos.Y + GMCPlayer.EyeHeight()) * 100.0);
			const double Rs = bScoping ? 1.0 : FMath::Max(1.0, FVector::DistXY(FVector((S.X + 0.5) * 100.0, (S.Z + 0.5) * 100.0, 0), CamUE) / 9600.0); // beamRadiusScale (BeaconRenderer.java:49-51), threshold 96 blocks (:25)
			const double Time = (double)(((FMCEnvironment::Get().GetGameTime() % 40) + 40) % 40) + Pt; // animationTime (BeaconRenderer.java:47), MCBlockFx.cpp:471
			FMCModelMesh& Solid = Meshes.FindOrAdd(TEXT("mob/beacon/beacon_beam|a")), & Glow = Meshes.FindOrAdd(TEXT("mob/end_portal/end_gateway_beam|a")); // materials MCBlockFx.cpp:489
			MCSBX_Beam(Solid, Glow, FVector((S.X & 15) * 100.0, (S.Z & 15) * 100.0, S.Y * 100.0), 1.0, Time, 0, 2048, (uint32)Col, 0.2 * Rs, 0.25 * Rs); // scale 1.0, radii 0.2/0.25 * beamRadiusScale (BeaconRenderer.java:82)
		}
		// Error markers (TIBE:162 "errors", ErrorMarker record :460-469; TestInstanceRenderer.java:52-69):
		// red FILLED cuboid of AABB(pos).inflate(0.02) (:64), colorFromFloat(0.375, 1.0, 0.0, 0.0) = alpha
		// floor(0.375*255) = 95, 0x5FFF0000 (:65, ARGB.java:313-315), plus centered billboard text at
		// pos + (0.5, 1.2, 0.5) with scale 0.16 (0.16/16 = 0.01 blocks per font pixel) (:68).
		if (Nbt) if (const FNbtTag* E = Nbt->Find(TEXT("errors"))) for (const auto& T : E->List)
		{
			if (!T || T->Type != ENbtType::Compound) continue;
			int32 PC3[3] = { 0, 0, 0 }; const FNbtTag* P = T->Find(TEXT("pos")); // BlockPos.CODEC -> int array (same read as size above)
			if (P)
			{
				if (P->Type == ENbtType::IntArray) for (int32 i = 0; i < 3 && i < P->IntArray.Num(); ++i) PC3[i] = P->IntArray[i];
				else for (int32 i = 0; i < 3 && i < P->List.Num(); ++i) if (P->List[i] && P->List[i]->Type == ENbtType::Int) PC3[i] = P->List[i]->I;
			}
			const FIntVector Pos(PC3[0], PC3[1], PC3[2]);
			G.Fill(FVector(Pos.X - 0.02, Pos.Y - 0.02, Pos.Z - 0.02), FVector(Pos.X + 1.02, Pos.Y + 1.02, Pos.Z + 1.02), MCSBX_ARGB(0x5FFF0000));
			if (const FNbtTag* Tx = T->Find(TEXT("text"))) G.Text(MCSBX_TextOf(*Tx), FVector(Pos.X + 0.5, Pos.Y + 1.2, Pos.Z + 0.5));
		}
	}
}