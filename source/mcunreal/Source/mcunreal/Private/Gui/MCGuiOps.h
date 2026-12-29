// The one way HUD overlays and screens describe what they draw: a list of operations in GUI pixels, in vanilla's order, painted by MCGuiDraw.cpp.
// Colours are vanilla's ARGB ints. Sprites are named as in the source ("hud/effect_background"), textures by path below assets/minecraft ("textures/gui/container/anvil.png").
#pragma once

#include "CoreMinimal.h"
#include "Input/CursorReply.h" // EMouseCursor::Type and FCursorReply for the Q455 cursor mapping
#include "World/MCItemModels.h" // FMCItemTints for the Item op's stack tints

struct FMCTextRun { FString Text; int32 Color = 0; bool bHasColor = false, bBold = false, bItalic = false, bUnderlined = false, bStrikethrough = false, bObfuscated = false; bool bHasShadowColor = false; int32 ShadowColor = 0; uint8 Font = 0; }; // Color = RGB of the style; ShadowColor = ARGB of the style's shadow_color (Style.java:19,601), bHasShadowColor false = the default shadow; Font 0 default, 1 alt (enchanting table), 2 illageralt
using FMCRichText = TArray<FMCTextRun>;
inline FMCRichText MCPlainText(const FString& S) { FMCRichText R; if (!S.IsEmpty()) { FMCTextRun T; T.Text = S; R.Add(T); } return R; }
inline FString MCTextString(const FMCRichText& R) { FString S; for (const FMCTextRun& T : R) S += T.Text; return S; }

struct FMCGuiOp
{
	enum class EKind : uint8 { Sprite, SpriteRegion, Texture, Fill, Text, Item, Blur, Quad, Panorama }; // Quad added by Q471: four free corners, ScreenEffectRenderer.buildQuad's eye overlays
	EKind Kind = EKind::Fill;
	FString Id;                         // sprite name or texture path
	FMCRichText Text; bool bLogical = false; // text of an edit box: drawn in the written order (Font.isBidirectional is false for left-to-right languages)
	double X = 0, Y = 0, W = 0, H = 0;  // GUI pixels, before Origin and Scale
	double U = 0, V = 0, UW = 0, VH = 0, TexW = 256, TexH = 256; // SpriteRegion and Texture: source rectangle and texture size, in pixels
	int32 Color = -1;                   // ARGB
	bool bShadow = true;                // Text
	int32 ItemId = 0;                   // Item (16 x 16)
	int32 Seed = 0;                     // Item: GuiGraphicsExtractor.item(..., seed) — slot.x + slot.y * imageWidth (SlotWidget.java:87,127), hotbar 1..10 (Hud.java:574-587), else 0 (GuiGraphicsExtractor.java:879)
	bool bTintFoil = false; int32 TintDye = -1; bool bTintPotion = false; int32 TintPotionColor = -1; TArray<int32> TintFireworkColors; TSharedPtr<FMCPackItemState> TintPack; // Item: the stack's tint inputs (FMCItemTints fields; Dye.java:19, Potion.java:25-26, Firework.java:26-48)
	TArray<TPair<FString, int32>> TintBannerPatterns; int32 TintBaseColor = -1; // Item: the stack's BANNER_PATTERNS / BASE_COLOR (BannerPatternLayers.java:88-89, DataComponents.java:326-328), Q337
	double OX = 0, OY = 0, Scale = 1;   // final = (OX, OY) + Scale * (X, Y): pose.translate + pose.scale
	double ScaleY = 0;                  // 0 = same as Scale
	int32 Color2 = 0; bool bGradient = false; // Fill: colour at the bottom (fillGradient)
	bool bClip = false; double CX0 = 0, CY0 = 0, CX1 = 0, CY1 = 0; // Scissor rect in GUI pixels the painter cuts the quads to (enableScissor GGE:181-184)
	// Q471 Quad: the four corners in GUI pixels (already projected), vertex order (x0,y0), (x1,y0), (x1,y1), (x0,y1) = ScreenEffectRenderer.buildQuad :186-189
	double QX0 = 0, QY0 = 0, QX1 = 0, QY1 = 0, QX2 = 0, QY2 = 0, QX3 = 0, QY3 = 0;
	// Q471 Quad: one UV per corner, matching the corner order; 1.0 = one full texture, values outside 0..1 tile by wrap (underwater.png spans uOff..uOff+4, ScreenEffectRenderer.submitWater :121-134)
	double QU0 = 0, QV0 = 0, QU1 = 0, QV1 = 0, QU2 = 0, QV2 = 0, QU3 = 0, QV3 = 0;
};

struct FMCGuiList
{
	TArray<FMCGuiOp> Ops;
	double OX = 0, OY = 0, Scale = 1, ScaleY = 0; // current pose, copied into every operation
	bool bClip = false; double CX0 = 0, CY0 = 0, CX1 = 0, CY1 = 0; // current scissor rect (top of the stack), copied into every operation
	TArray<double> ClipStack; // pushed clips, four doubles (X0, Y0, X1, Y1) each (ScissorStack.stack GGE:1488)
	TFunction<int32(const FMCRichText&)> Width; // font.width, set by the painter

	FMCGuiOp& Add(FMCGuiOp::EKind K, double X, double Y, double W, double H, int32 ARGB) { FMCGuiOp& O = Ops.AddDefaulted_GetRef(); O.Kind = K; O.X = X; O.Y = Y; O.W = W; O.H = H; O.Color = ARGB; O.OX = OX; O.OY = OY; O.Scale = Scale; O.ScaleY = ScaleY; O.bClip = bClip; O.CX0 = CX0; O.CY0 = CY0; O.CX1 = CX1; O.CY1 = CY1; return O; } // pose and scissor copied into every operation
	// enableScissor (GGE:181-184): rectangle transformed by the pose, then pushed intersected with the stack top (ScissorStack.push GGE:1494-1498)
	void Clip(double X0, double Y0, double X1, double Y1)
	{
		const double PSX = Scale, PSY = ScaleY != 0 ? ScaleY : Scale; // transformAxisAligned maps both corners through the pose (ScreenRectangle.java:104-108); ScaleY 0 = same as Scale as in the painter
		double TX0 = OX + PSX * X0, TY0 = OY + PSY * Y0, TX1 = OX + PSX * X1, TY1 = OY + PSY * Y1;
		if (bClip) { TX0 = FMath::Max(TX0, CX0); TY0 = FMath::Max(TY0, CY0); TX1 = FMath::Min(TX1, CX1); TY1 = FMath::Min(TY1, CY1); } // intersection: max of lefts/tops, min of rights/bottoms (ScreenRectangle.java:68-74)
		if (TX1 <= TX0 || TY1 <= TY0) { TX0 = 0; TY0 = 0; TX1 = 0; TY1 = 0; } // no intersection -> ScreenRectangle.empty() = (0,0,0,0) (ScreenRectangle.java:9,73)
		ClipStack.Add(TX0); ClipStack.Add(TY0); ClipStack.Add(TX1); ClipStack.Add(TY1);
		bClip = true; CX0 = TX0; CY0 = TY0; CX1 = TX1; CY1 = TY1;
	}
	void Unclip() // disableScissor pops the stack (GGE:186-188; ScissorStack.pop GGE:1500-1506)
	{
		if (ClipStack.Num() >= 4) ClipStack.RemoveAt(ClipStack.Num() - 4, 4); // the clip that ends; Java throws on underflow, here it just means no clip
		const int32 N = ClipStack.Num(); bClip = N >= 4; // empty stack: peek is null and containsPoint is true (ScissorStack.peek/containsPoint GGE:1508-1514)
		if (bClip) { CX0 = ClipStack[N - 4]; CY0 = ClipStack[N - 3]; CX1 = ClipStack[N - 2]; CY1 = ClipStack[N - 1]; } // back to the one around it
	}
	void Sprite(const FString& Id, double X, double Y, double W, double H, int32 ARGB = -1) { Add(FMCGuiOp::EKind::Sprite, X, Y, W, H, ARGB).Id = Id; } // blitSprite(pipeline, id, x, y, w, h, colour): nine-slice and tile as the sprite's mcmeta says
	void SpriteRegion(const FString& Id, double SpriteW, double SpriteH, double U, double V, double X, double Y, double W, double H, int32 ARGB = -1) { FMCGuiOp& O = Add(FMCGuiOp::EKind::SpriteRegion, X, Y, W, H, ARGB); O.Id = Id; O.U = U; O.V = V; O.UW = W; O.VH = H; O.TexW = SpriteW; O.TexH = SpriteH; } // blitSprite(pipeline, id, sw, sh, u, v, x, y, w, h)
	void Texture(const FString& Path, double X, double Y, double U, double V, double W, double H, double TexW = 256, double TexH = 256, int32 ARGB = -1) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Texture, X, Y, W, H, ARGB); O.Id = Path; O.U = U; O.V = V; O.UW = W; O.VH = H; O.TexW = TexW; O.TexH = TexH; } // blit(pipeline, path, x, y, u, v, w, h, tw, th)
	// Q471: buildQuad through the hud projection — corners already on screen; U0..V3 per corner (0..1 = one sprite, larger tiles by wrap)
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
	static inline int32 MenuBlur = 5; // Options.menuBackgroundBlurriness (0..10)
	void Blur(double W, double H) { if (MenuBlur >= 1) Add(FMCGuiOp::EKind::Blur, 0, 0, W, H, -1).U = MenuBlur; } // graphics.blurBeforeThisStratum: everything drawn so far, the world included
	// Screen.extractBackground of a screen that is not an in-game one (Screen.java:446-456, 480-500): blur + menu background
	void MenuBackground(double W, double H, bool bInWorld = true) { Blur(W, H); Texture(bInWorld ? TEXT("textures/gui/inworld_menu_background.png") : TEXT("textures/gui/menu_background.png"), 0, 0, 0, 0, W, H, 32, 32); }
	void InGameBackground(double W, double H) { Gradient(0, 0, W, H, -1072689136, -804253680); } // Screen.extractTransparentBackground (:502-504)
	FMCGuiOp& String(const FMCRichText& T, double X, double Y, int32 ARGB, bool bShadow = true) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Text, X, Y, 0, 0, ARGB); O.Text = T; O.bShadow = bShadow; return O; } // graphics.text(font, text, x, y, colour, shadow)
	void Centered(const FMCRichText& T, double CX, double Y, int32 ARGB) { String(T, CX - WidthOf(T) / 2, Y, ARGB); }
	void Item(int32 Id, double X, double Y) { Add(FMCGuiOp::EKind::Item, X, Y, 16, 16, -1).ItemId = Id; }
	void Item(int32 Id, double X, double Y, const FMCItemTints& T, int32 Seed = 0) { FMCGuiOp& O = Add(FMCGuiOp::EKind::Item, X, Y, 16, 16, -1); O.ItemId = Id; O.Seed = Seed; O.bTintFoil = T.bFoil; O.TintDye = T.Dye; O.bTintPotion = T.bHasPotion; O.TintPotionColor = T.PotionColor; O.TintFireworkColors = T.FireworkColors; O.TintBannerPatterns = T.BannerPatterns; O.TintBaseColor = T.BaseColor; O.TintPack = T.Pack; } // the stack's tints (CuboidItemModelWrapper.java:87-91); Q337 banner layers + base colour too; Seed = GuiGraphicsExtractor.item(stack, x, y, seed) (:882-884)
	// pose.translate(P) scale(SX, SY) translate(-P) on top of nothing else; Restore() after
	void Pivot(double PX, double PY, double SX, double SY) { OX = PX - SX * PX; OY = PY - SY * PY; Scale = SX; ScaleY = SY; }
	void Restore() { OX = OY = 0; Scale = 1; ScaleY = 0; }
	int32 WidthOf(const FMCRichText& T) const { return Width ? Width(T) : 0; }
};

// Q455: mouse pointer shape over widgets. Java: GuiGraphicsExtractor.java:105 pendingCursor starts at DEFAULT each frame,
// :153-155 requestCursor keeps the LAST request of the frame, :157-159 applyCursor -> Window.selectCursor
// (Window.java:753-758: the allowCursorChanges option off answers DEFAULT for everything); Gui.java:252 applies it at
// the end of the Gui render. Each root widget resets GMCursorFrame when its GUI list starts and publishes the result.
enum class EMCCursor : uint8 { Default, IBeam, PointingHand, ResizeNS, ResizeEW, ResizeAll, NotAllowed };
inline EMCCursor GMCursorFrame = EMCCursor::Default;   // GuiGraphicsExtractor.java:105 pendingCursor, the frame being drawn
inline EMCCursor GMCursorApplied = EMCCursor::Default; // the finished frame's cursor, what the cursor query reads (Gui.java:252)
inline bool GMCursorHidden = false;                    // MouseHandler.java:260-271: keyboard was the last input -> hidden over an open screen until the mouse moves
inline void MCGui_RequestCursor(EMCCursor C) { GMCursorFrame = C; } // requestCursor (GuiGraphicsExtractor.java:153-155): last request of the frame wins

// The Java CursorTypes to UE EMouseCursor mapping (CursorTypes.java: ARROW->Default, IBEAM->TextEditBeam,
// POINTING_HAND->Hand, RESIZE_NS->ResizeUpDown, RESIZE_EW->ResizeLeftRight, RESIZE_ALL->CardinalCross, NOT_ALLOWED->SlashedCircle).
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

// Q330: the armour trim overlay (second layer trims/items/<slot>_trim_<palette>[_darker] of
// ItemModelGenerators.generateTrimmableItem :283-316) over a 16x16 slot icon at (X, Y);
// TrimMaterial = FSlot.Ext.TrimMaterial (trim_material registry name, empty = no TRIM component).
void MCItemTrim_Draw(FMCGuiList& L, int32 ItemId, const FString& TrimMaterial, double X, double Y);
