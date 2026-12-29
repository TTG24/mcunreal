// The one way HUD overlays and screens describe what they draw: a list of operations in GUI pixels, in vanilla's order, painted by MCGuiDraw.cpp.
// Colours are vanilla's ARGB ints. Sprites are named as in the source ("hud/effect_background"), textures by path below assets/minecraft ("textures/gui/container/anvil.png").
#pragma once

#include "CoreMinimal.h"
#include "Input/CursorReply.h"
#include "World/MCItemModels.h" // FMCItemTints for the Item op's stack tints

struct FMCTextRun { FString Text; int32 Color = 0; bool bHasColor = false, bBold = false, bItalic = false, bUnderlined = false, bStrikethrough = false, bObfuscated = false; bool bHasShadowColor = false; int32 ShadowColor = 0; uint8 Font = 0; TSharedPtr<const struct FMCTextActs> Acts; }; // Acts: what a click or the mouse on it does (Gui/MCTextActs.h)
using FMCRichText = TArray<FMCTextRun>;
inline FMCRichText MCPlainText(const FString& S) { FMCRichText R; if (!S.IsEmpty()) { FMCTextRun T; T.Text = S; R.Add(T); } return R; }
inline FString MCTextString(const FMCRichText& R) { FString S; for (const FMCTextRun& T : R) S += T.Text; return S; }

struct FMCGuiOp
{
	enum class EKind : uint8 { Sprite, SpriteRegion, Texture, Fill, Text, Item, Blur, Quad, Panorama };
	EKind Kind = EKind::Fill;
	FString Id;                         // sprite name or texture path
	FMCRichText Text; bool bLogical = false;
	double X = 0, Y = 0, W = 0, H = 0;  // GUI pixels, before Origin and Scale
	double U = 0, V = 0, UW = 0, VH = 0, TexW = 256, TexH = 256; // SpriteRegion and Texture: source rectangle and texture size, in pixels
	int32 Color = -1;                   // ARGB
	bool bShadow = true;                // Text
	int32 ItemId = 0;                   // Item (16 x 16)
	int32 Seed = 0;
	bool bTintFoil = false; int32 TintDye = -1; bool bTintPotion = false; int32 TintPotionColor = -1; TArray<int32> TintFireworkColors; TSharedPtr<FMCPackItemState> TintPack;
	TArray<TPair<FString, int32>> TintBannerPatterns; int32 TintBaseColor = -1;
	double OX = 0, OY = 0, Scale = 1;   // final = (OX, OY) + Scale * (X, Y): pose.translate + pose.scale
	double ScaleY = 0;                  // 0 = same as Scale
	int32 Color2 = 0; bool bGradient = false; // Fill: colour at the bottom (fillGradient)
	bool bClip = false; double CX0 = 0, CY0 = 0, CX1 = 0, CY1 = 0; // Scissor rect in GUI pixels the painter cuts the quads to (enableScissor GGE:181-184)
	double QX0 = 0, QY0 = 0, QX1 = 0, QY1 = 0, QX2 = 0, QY2 = 0, QX3 = 0, QY3 = 0;
	double QU0 = 0, QV0 = 0, QU1 = 0, QV1 = 0, QU2 = 0, QV2 = 0, QU3 = 0, QV3 = 0;
};

struct FMCGuiList
{
	TArray<FMCGuiOp> Ops;
	double OX = 0, OY = 0, Scale = 1, ScaleY = 0; // current pose, copied into every operation
	bool bClip = false; double CX0 = 0, CY0 = 0, CX1 = 0, CY1 = 0; // current scissor rect (top of the stack), copied into every operation
	TArray<double> ClipStack;
	TFunction<int32(const FMCRichText&)> Width; // font.width, set by the painter

	FMCGuiOp& Add(FMCGuiOp::EKind K, double X, double Y, double W, double H, int32 ARGB) { FMCGuiOp& O = Ops.AddDefaulted_GetRef(); O.Kind = K; O.X = X; O.Y = Y; O.W = W; O.H = H; O.Color = ARGB; O.OX = OX; O.OY = OY; O.Scale = Scale; O.ScaleY = ScaleY; O.bClip = bClip; O.CX0 = CX0; O.CY0 = CY0; O.CX1 = CX1; O.CY1 = CY1; return O; } // pose and scissor copied into every operation
	void Clip(double X0, double Y0, double X1, double Y1)
	{
		const double PSX = Scale, PSY = ScaleY != 0 ? ScaleY : Scale;
		double TX0 = OX + PSX * X0, TY0 = OY + PSY * Y0, TX1 = OX + PSX * X1, TY1 = OY + PSY * Y1;
		if (bClip) { TX0 = FMath::Max(TX0, CX0); TY0 = FMath::Max(TY0, CY0); TX1 = FMath::Min(TX1, CX1); TY1 = FMath::Min(TY1, CY1); }
		if (TX1 <= TX0 || TY1 <= TY0) { TX0 = 0; TY0 = 0; TX1 = 0; TY1 = 0; }
		ClipStack.Add(TX0); ClipStack.Add(TY0); ClipStack.Add(TX1); ClipStack.Add(TY1);
		bClip = true; CX0 = TX0; CY0 = TY0; CX1 = TX1; CY1 = TY1;
	}
	void Unclip()
	{
		if (ClipStack.Num() >= 4) ClipStack.RemoveAt(ClipStack.Num() - 4, 4); // the clip that ends; Java throws on underflow, here it just means no clip
		const int32 N = ClipStack.Num(); bClip = N >= 4;
		if (bClip) { CX0 = ClipStack[N - 4]; CY0 = ClipStack[N - 3]; CX1 = ClipStack[N - 2]; CY1 = ClipStack[N - 1]; } // back to the one around it
	}
	void Sprite(const FString& Id, double X, double Y, double W, double H, int32 ARGB = -1) { Add(FMCGuiOp::EKind::Sprite, X, Y, W, H, ARGB).Id = Id; } // blitSprite(pipeline, id, x, y, w, h, colour): nine-slice and tile as the sprite's mcmeta says
	void SpriteRegion(const FString& Id, double SpriteW, double SpriteH, double U, double V, double X, double Y, double W, double H, int32 ARGB = -1) { FMCGuiOp& O = Add(FMCGuiOp::EKind::SpriteRegion, X, Y, W, H, ARGB); O.Id = Id; O.U = U; O.V = V; O.UW = W; O.VH = H; O.TexW = SpriteW; O.TexH = SpriteH; } // blitSprite(pipeline, id, sw, sh, u, v, x, y, w, h)
	void Texture(const FString& Path, double X, double Y, double U, double V, double W, double H, double TexW = 256, double TexH = 256, int32 ARGB = -1) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Texture, X, Y, W, H, ARGB); O.Id = Path; O.U = U; O.V = V; O.UW = W; O.VH = H; O.TexW = TexW; O.TexH = TexH; } // blit(pipeline, path, x, y, u, v, w, h, tw, th)
	void Quad(const FString& Id, double X0, double Y0, double U0, double V0, double X1, double Y1, double U1, double V1, double X2, double Y2, double U2, double V2, double X3, double Y3, double U3, double V3, int32 ARGB = -1)
	{
		const double BX0 = FMath::Min(FMath::Min(X0, X1), FMath::Min(X2, X3)), BX1 = FMath::Max(FMath::Max(X0, X1), FMath::Max(X2, X3));
		const double BY0 = FMath::Min(FMath::Min(Y0, Y1), FMath::Min(Y2, Y3)), BY1 = FMath::Max(FMath::Max(Y0, Y1), FMath::Max(Y2, Y3));
		FMCGuiOp& O = Add(FMCGuiOp::EKind::Quad, BX0, BY0, BX1 - BX0, BY1 - BY0, ARGB);
		O.Id = Id; O.QX0 = X0; O.QY0 = Y0; O.QX1 = X1; O.QY1 = Y1; O.QX2 = X2; O.QY2 = Y2; O.QX3 = X3; O.QY3 = Y3;
		O.QU0 = U0; O.QV0 = V0; O.QU1 = U1; O.QV1 = V1; O.QU2 = U2; O.QV2 = V2; O.QU3 = U3; O.QV3 = V3;
	}
	void Fill(double X0, double Y0, double X1, double Y1, int32 ARGB) { Add(FMCGuiOp::EKind::Fill, X0, Y0, X1 - X0, Y1 - Y0, ARGB); }
	void Gradient(double X0, double Y0, double X1, double Y1, int32 Top, int32 Bottom) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Fill, X0, Y0, X1 - X0, Y1 - Y0, Top); O.Color2 = Bottom; O.bGradient = true; }
	static inline int32 MenuBlur = 5;
	void Blur(double W, double H) { if (MenuBlur >= 1) Add(FMCGuiOp::EKind::Blur, 0, 0, W, H, -1).U = MenuBlur; } // graphics.blurBeforeThisStratum: everything drawn so far, the world included
	void MenuBackground(double W, double H, bool bInWorld = true) { Blur(W, H); Texture(bInWorld ? TEXT("textures/gui/inworld_menu_background.png") : TEXT("textures/gui/menu_background.png"), 0, 0, 0, 0, W, H, 32, 32); }
	void InGameBackground(double W, double H) { Gradient(0, 0, W, H, -1072689136, -804253680); }
	FMCGuiOp& String(const FMCRichText& T, double X, double Y, int32 ARGB, bool bShadow = true) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Text, X, Y, 0, 0, ARGB); O.Text = T; O.bShadow = bShadow; return O; } // graphics.text(font, text, x, y, colour, shadow)
	void Centered(const FMCRichText& T, double CX, double Y, int32 ARGB) { String(T, CX - WidthOf(T) / 2, Y, ARGB); }
	void Item(int32 Id, double X, double Y) { Add(FMCGuiOp::EKind::Item, X, Y, 16, 16, -1).ItemId = Id; }
	void Item(int32 Id, double X, double Y, const FMCItemTints& T, int32 Seed = 0) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Item, X, Y, 16, 16, -1); O.ItemId = Id; O.Seed = Seed; O.bTintFoil = T.bFoil; O.TintDye = T.Dye; O.bTintPotion = T.bHasPotion; O.TintPotionColor = T.PotionColor; O.TintFireworkColors = T.FireworkColors; O.TintBannerPatterns = T.BannerPatterns; O.TintBaseColor = T.BaseColor; O.TintPack = T.Pack; }
	// pose.translate(P) scale(SX, SY) translate(-P) on top of nothing else; Restore() after
	void Pivot(double PX, double PY, double SX, double SY) { OX = PX - SX * PX; OY = PY - SY * PY; Scale = SX; ScaleY = SY; }
	void Restore() { OX = OY = 0; Scale = 1; ScaleY = 0; }
	int32 WidthOf(const FMCRichText& T) const { return Width ? Width(T) : 0; }
};

enum class EMCCursor : uint8 { Default, IBeam, PointingHand, ResizeNS, ResizeEW, ResizeAll, NotAllowed };
inline EMCCursor GMCursorFrame = EMCCursor::Default;
inline EMCCursor GMCursorApplied = EMCCursor::Default;
inline bool GMCursorHidden = false;
inline void MCGui_RequestCursor(EMCCursor C) { GMCursorFrame = C; }

bool MCGui_AnyScreen(); // MCMainMenu.cpp: any menu, container, book, chat or death screen is open
FCursorReply MCGui_CursorReply(); // MCMainMenu.cpp: the one answer of every GUI layer, whichever of them is on top
inline EMouseCursor::Type MCGui_CursorShape(EMCCursor C)
{
	switch (C)
	{
	case EMCCursor::IBeam: return EMouseCursor::TextEditBeam;
	case EMCCursor::PointingHand: return EMouseCursor::Hand;
	case EMCCursor::ResizeNS: return EMouseCursor::ResizeUpDown;
	case EMCCursor::ResizeEW: return EMouseCursor::ResizeLeftRight;
	case EMCCursor::ResizeAll: return EMouseCursor::CardinalCross;
	case EMCCursor::NotAllowed: return EMouseCursor::SlashedCircle;
	default: return EMouseCursor::Default;
	}
}

void MCItemTrim_Draw(FMCGuiList& L, int32 ItemId, const FString& TrimMaterial, double X, double Y);
