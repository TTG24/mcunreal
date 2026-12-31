// What a page or the display over the game draws: a list of steps in the big pixels of the menus (an item is 16 wide), which MCGuiDraw.cpp paints one after the other. Colours: 0xAARRGGBB.
// Sprites go by name ("widget/button"), pictures by file ("textures/gui/container/anvil.png").
#pragma once
#include "CoreMinimal.h"
#include "Containers/StaticArray.h"
#include "Input/CursorReply.h"
#include "World/MCItemModels.h"

// ---- texts: pieces that look the same
struct FMCTextRun
{
	FString Text; TSharedPtr<const struct FMCTextActs> Acts; int32 Color = 0, ShadowColor = 0; bool bHasColor = false, bHasShadowColor = false, bBold = false, bItalic = false, bUnderlined = false, bStrikethrough = false, bObfuscated = false; uint8 Font = 0; // Acts: what a click on it and the mouse over it do (MCTextActs.h)
};
using FMCRichText = TArray<FMCTextRun>;
inline FMCRichText MCPlainText(const FString& S) { FMCRichText T; if (S.Len()) T.AddDefaulted_GetRef().Text = S; return T; }
inline FString MCTextString(const FMCRichText& T) { FString All; for (const FMCTextRun& Piece : T) All += Piece.Text; return All; }

// ---- steps. A page has hundreds of them in every picture, so what few need lies outside
struct FMCGuiClip { float X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; bool Has(double X, double Y) const { return X >= X0 && Y >= Y0 && X < X1 && Y < Y1; } };
struct FMCGuiCorner { FVector2D At, Uv; };
struct FMCGuiOp
{
	enum class EKind : uint8 { Sprite, SpriteRegion, Texture, Fill, Text, Item, Blur, Quad, Panorama }; EKind Kind = EKind::Fill; bool bShadow = true, bLogical = false, bGradient = false, bClip = false; // Logical: a text whose letters stand in order already
	int32 Color = -1, Color2 = 0, ItemId = 0, Seed = 0; float X = 0, Y = 0, W = 0, H = 0; float U = 0, V = 0, UW = 0, VH = 0, TexW = 256, TexH = 256; // Color2: at the lower end of a gradient. U to VH: the part of the picture, in pixels of one that is TexW x TexH big. Of a text U is its turn in degrees, of a blur its strength
	float OX = 0, OY = 0, Scale = 1, ScaleY = 0; FMCGuiClip Clip; // where the step's own zero lies and how big its units are (ScaleY 0: as Scale); Clip: nothing outside is painted, on the page and not in the step's units
	FString Id; FMCRichText Text; TSharedPtr<const FMCItemTints> Tints; TSharedPtr<const TStaticArray<FMCGuiCorner, 4>> Corners; // Tints: how the stack differs from a plain one
};

struct FMCGuiList
{
	TArray<FMCGuiOp> Ops; double OX = 0, OY = 0, Scale = 1, ScaleY = 0; bool bClip = false; FMCGuiClip Edge; TArray<FMCGuiClip> Edges; TFunction<int32(const FMCRichText&)> Width; using EKind = FMCGuiOp::EKind; // place and clip go into every step that is added

	FMCGuiOp& Add(EKind Kind, double X, double Y, double W, double H, int32 Color)
	{
		FMCGuiOp& S = Ops.Emplace_GetRef(); S.Kind = Kind; S.Color = Color; S.X = X; S.Y = Y; S.W = W; S.H = H; S.OX = OX; S.OY = OY; S.Scale = Scale; S.ScaleY = ScaleY; S.bClip = bClip; S.Clip = Edge; return S;
	}
	FMCGuiOp& Picture(EKind Kind, const FString& Id, FBox2D To, FVector2D Uv, FVector2D Size, int32 Color) { const FVector2D Big = To.GetSize(); FMCGuiOp& S = Add(Kind, To.Min.X, To.Min.Y, Big.X, Big.Y, Color); S.Id = Id; S.U = Uv.X; S.V = Uv.Y; S.UW = Big.X; S.VH = Big.Y; S.TexW = Size.X; S.TexH = Size.Y; return S; }

	void Sprite(const FString& Id, double X, double Y, double W, double H, int32 Color = -1) { Add(EKind::Sprite, X, Y, W, H, Color).Id = Id; } // stretched, repeated or framed, as the sprite wants it
	void SpriteRegion(const FString& Id, double AllW, double AllH, double U, double V, double X, double Y, double W, double H, int32 Color = -1) { Picture(EKind::SpriteRegion, Id, FBox2D({ X, Y }, { X + W, Y + H }), { U, V }, { AllW, AllH }, Color); }
	void Texture(const FString& File, double X, double Y, double U, double V, double W, double H, double AllW = 256, double AllH = 256, int32 Color = -1) { Picture(EKind::Texture, File, FBox2D({ X, Y }, { X + W, Y + H }), { U, V }, { AllW, AllH }, Color); }
	void Quad(const FString& Id, const TStaticArray<FMCGuiCorner, 4>& C, int32 Color = -1) { FBox2D Box(ForceInit); for (const FMCGuiCorner& K : C) Box += K.At; const FVector2D Big = Box.GetSize(); FMCGuiOp& S = Add(EKind::Quad, Box.Min.X, Box.Min.Y, Big.X, Big.Y, Color); S.Id = Id; S.Corners = MakeShared<TStaticArray<FMCGuiCorner, 4>>(C); } // over four free corners
	void Fill(double X0, double Y0, double X1, double Y1, int32 Color) { Add(EKind::Fill, X0, Y0, X1 - X0, Y1 - Y0, Color); }
	void Gradient(double X0, double Y0, double X1, double Y1, int32 Top, int32 Bottom) { FMCGuiOp& S = Add(EKind::Fill, X0, Y0, X1 - X0, Y1 - Y0, Top); S.bGradient = true; S.Color2 = Bottom; }
	FMCGuiOp& String(const FMCRichText& T, double X, double Y, int32 Color, bool bShadow = true) { FMCGuiOp& S = Add(EKind::Text, X, Y, 0, 0, Color); S.bShadow = bShadow; S.Text = T; return S; }
	int32 WidthOf(const FMCRichText& T) const { return Width ? Width(T) : 0; } void Centered(const FMCRichText& T, double Middle, double Y, int32 Color) { String(T, Middle - WidthOf(T) / 2, Y, Color); }
	void Item(int32 Id, double X, double Y) { Add(EKind::Item, X, Y, 16, 16, -1).ItemId = Id; }
	void Item(int32 Id, double X, double Y, const FMCItemTints& T, int32 Seed = 0) { FMCGuiOp& S = Add(EKind::Item, X, Y, 16, 16, -1); S.ItemId = Id; S.Seed = Seed; if (T.bFoil || T.Own()) S.Tints = MakeShared<FMCItemTints>(T); }

	static inline int32 MenuBlur = 5; // the option; 0: none
	void Blur(double W, double H) { if (MenuBlur > 0) Add(EKind::Blur, 0, 0, W, H, -1).U = MenuBlur; } // everything painted before, the world too
	void MenuBackground(double W, double H, bool bInWorld = true) { static const FString Files[] = { TEXT("textures/gui/menu_background.png"), TEXT("textures/gui/inworld_menu_background.png") }; Blur(W, H); Texture(Files[bInWorld], 0, 0, 0, 0, W, H, 32, 32); }
	void InGameBackground(double W, double H) { Gradient(0, 0, W, H, 0xC0101010, 0xD0101010); }

	void Clip(double X0, double Y0, double X1, double Y1) // until Unclip nothing outside shows, and nothing outside of the clip before
	{
		const double High = ScaleY != 0 ? ScaleY : Scale; FMCGuiClip C{ (float)(OX + X0 * Scale), (float)(OY + Y0 * High), (float)(OX + X1 * Scale), (float)(OY + Y1 * High) }; if (bClip) C = { FMath::Max(C.X0, Edge.X0), FMath::Max(C.Y0, Edge.Y0), FMath::Min(C.X1, Edge.X1), FMath::Min(C.Y1, Edge.Y1) }; if (C.X1 <= C.X0 || C.Y1 <= C.Y0) C = {}; Edges.Add(Edge = C); bClip = true;
	}
	void Unclip() { if (Edges.Num()) Edges.Pop(EAllowShrinking::No); bClip = Edges.Num() > 0; if (bClip) Edge = Edges.Last(); }
	void Pivot(double X, double Y, double Sx, double Sy) { Scale = Sx; ScaleY = Sy; OX = X * (1 - Sx); OY = Y * (1 - Sy); } void Restore() { Scale = 1; OX = OY = ScaleY = 0; } // bigger or smaller round a point that stays where it is
};
void MCItemTrim_Draw(FMCGuiList& L, int32 ItemId, const FString& Metal, double X, double Y);

// ---- the pointer: a page asks for a shape while it draws
enum class EMCCursor : uint8 { Default, IBeam, PointingHand, ResizeNS, ResizeEW, ResizeAll, NotAllowed }; inline EMCCursor GMCursorFrame = EMCCursor::Default, GMCursorApplied = EMCCursor::Default; inline bool GMCursorHidden = false; // Frame: asked for in this picture
inline void MCGui_RequestCursor(EMCCursor C) { GMCursorFrame = C; }
inline EMouseCursor::Type MCGui_CursorShape(EMCCursor C) { using namespace EMouseCursor; static constexpr Type Own[] = { EMouseCursor::Default, TextEditBeam, Hand, ResizeUpDown, ResizeLeftRight, CardinalCross, SlashedCircle }; return Own[(uint8)C]; }
bool MCGui_AnyScreen(); FCursorReply MCGui_CursorReply(); // MCMainMenu.cpp: a page of any kind is open; what every layer answers when it is asked for the pointer
