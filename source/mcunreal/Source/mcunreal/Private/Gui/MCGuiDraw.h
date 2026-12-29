// Paints an FMCGuiList: sprites with nine-slice/tile scaling and animation (GuiGraphicsExtractor.java), styled text (Font.java), item pictures, and the three GUI blend modes Slate lacks
// (inverted crosshair, vignette, additive nausea). Atlas: Tools/build_gui_atlas.py.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class FSlateWindowElementList;

struct FMCGuiScale { int32 S = 1, GuiW = 0, GuiH = 0, FbW = 0, FbH = 0; float PerPx = 1; }; // PerPx = window units per GUI pixel
FVector2D MCGui_WindowSize(const class FSlateWindowElementList& Out); // the pixels of the window as it is now; Out.GetWindowSize() keeps the size the window was made with
FMCGuiScale MCGui_Scale(const FVector2D& Framebuffer, const FVector2D& Window); // Window.java calculateScale, option mc.gui.scale
int32 MCGui_MaxScale(); // Window.calculateScale(0, ...): the largest scale that fits the window of the last MCGui_Scale
int32 MCGui_ScaleNow(); // the scale the last MCGui_Scale chose
extern FVector2D GMCTestMousePx; // only set by mc.test.mouse
bool MCGui_MousePx(FVector2D& P); // the mouse in window pixels; also left of and above the window while a button is held, as a captured mouse goes on there. false: not over the window
bool MCGui_MouseNow(double& X, double& Y); // the mouse in GUI pixels right now (MouseHandler.getScaledXPos); mc.inv.cursorx/y win when set; false: outside the window
bool MCGui_MouseIn(double X0, double Y0, double X1, double Y1); // AbstractWidget.isMouseOver for a list that is asked without the mouse (the wheel only turns the child under it, ContainerEventHandler.java:79-81)
void MCGui_SetPicture(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px); // a picture made at run time, drawn with Texture(Name, ...)

bool MCGui_Load();
int32 MCGui_Width(const FMCRichText& T);                        // Font.width: ceil of the advances
float MCGui_WidthF(const FMCRichText& T);
void MCGui_Split(const FMCRichText& T, int32 MaxWidth, TArray<FMCRichText>& Lines); // Font.split (StringSplitter.splitLines)
void MCGui_SplitLine(const FMCRichText& Line, int32 MaxWidth, TArray<FMCRichText>& Lines); // the same for one line of a longer text whose lines the caller splits one by one: an empty line stays a line, as in the joined text that Java splits
FMCRichText MCGui_Head(const FMCRichText& T, int32 MaxWidth);   // Font.substrByWidth
FIntPoint MCGui_SpriteSize(const FString& Id);
void MCGui_VanillaRects(TMap<FString, FIntRect>& Out);          // the generated sheet mcguiatlas.png: sprite or "textures/..." name -> its whole picture
FMCGuiList MCGui_List();                                        // an empty list that can measure text
void MCGui_Splash(FMCGuiList& L, const FMCRichText& T, double X, double Y, double Angle, double Scale, int32 ARGB, bool bCentre = true); // text turned about (X, Y) by Angle rad, letters and all (SplashRenderer.java:26-36); bCentre: at (-width / 2, -8), else at (0, 0)
int32 MCGui_Paint(const FMCGuiList& L, const FMCGuiScale& S, FSlateWindowElementList& Out, int32 Layer); // returns the last layer used
void MCGui_ReloadPackTextures(); // Q265: drop the gui file/raw texture caches so the next draw picks up GMCServerPackTextures overrides (pop restores the originals by rebuilding)

// Q485c: one unifont glyph for world text (signs, name tags, text displays), the GUI font atlas shared with the world.
// Geometry mirrors the GUI FGlyph of the same code point (MCGuiDraw.cpp:285-329): the cell is GWx16 px in a 1024x1024 page,
// drawn at Scale 0.5 (oversample 2, UnihexProvider.java:314-316), top = 7 - Ascent like the GUI Glyph (:1101).
struct FMCWorldGlyph
{
	FString Tex;                          // world texture key "unifont<page>" (MCModelDraw.cpp MCWorldTexture_Set mirrors the GUI page into it)
	float U0 = 0, V0 = 0, U1 = 0, V1 = 0; // cell uvs in the page, V top-down like FCGFontGlyph
	float Left = 0;                       // bearingX, 0 for unifont (MCGuiDraw.cpp:45 FGlyph.Left)
	float Scale = 0.5F, Ascent = 7.0F, Advance = 0; // UnihexProvider.java:314-316 oversample; :294-296 advance = width/2 + 1 (Java int division)
	float Bold = 0.5F, Shadow = 0.5F;     // getBoldOffset/getShadowOffset (UnihexProvider.java:299-306)
	uint32 W = 0, H = 16;                 // cell px: W = bitWidth (UnihexProvider.java:319-321), 16 rows (:323-325)
};
bool MCGui_WorldGlyph(uint32 Cp, FMCWorldGlyph& Out); // the unifont glyph of Cp (UniFind MCGuiDraw.cpp); false when no provider has it -> the missing box

// Q437: one size_overrides entry of a unihex provider (UnihexProvider.java:428-440): codepoint range from/to plus dimensions {left, right}
struct FMCGPackUniOverride { int32 From = 0, To = 0, Left = 0, Right = 0; };
// Q437: one parsed unihex glyph: the 16 32-bit rows already shifted like Java's line(i) (line(i) = contents[i] << 24/16/8/0), bitWidth
// (UnihexProvider.java:163-187,353-393,447-473) and the FINAL dimensions Left/Right: the raw size_overrides dims (UnihexProvider.java:245)
// or, for the remaining code points, Dimensions.left/right of calculateWidth as signed bytes (UnihexProvider.java:250-255,276-282,411-425)
struct FMCGPackUniGlyph { uint32 Rows[16]; int32 BitWidth = 8; int32 Left = 0, Right = 0; };
// Q381: server pack fonts (FontManager.java:62 lists assets/<ns>/font/*.json; :234-255 loadResourceStack). One provider entry of one such file.
struct FMCGPackFontProv
{
	uint8 Kind = 0;                // 0 bitmap, 1 space, 2 reference, 3 ttf, 4 unihex (GlyphProviderType.java:9-13); 5 the generated glyphs of the game's own font number Ascent, 6 unifont
	int32 File = 0;                // index of the font file within this font id in Packs order; later packs' files come first in the draw order (FontManager.apply FontManager.java:211-212)
	FString FileId;                // bitmap "file", an Identifier withPrefix("textures/") (BitmapProvider.java:79,129)
	int32 Height = 8, Ascent = 0;  // bitmap "height" optionalFieldOf 8 and required "ascent" (BitmapProvider.java:80-81)
	TArray<TArray<uint32>> Chars;  // bitmap "chars": the codepoint grid, rows of equal length (BitmapProvider.java:82,88-110)
	TMap<int32, float> Advances;   // space "advances": codepoint -> advance (SpaceProvider.java:38-52)
	FString RefId;                 // reference "id" as lowercase "ns/name" (ProviderReferenceDefinition.java:10)
	uint8 Filter = 0;              // optional "filter" (GlyphProviderDefinition.java:24, default ALWAYS_PASS): 1 uniform=true, 2 uniform=false, 4 jp=true, 8 jp=false (FontOption.java:25-42)
	FString HexFile;               // unihex required "hex_file" Identifier (UnihexProvider.java:190-192)
	TArray<FMCGPackUniOverride> UniOverrides; // unihex optional "size_overrides" list, in json order (UnihexProvider.java:193-194)
	TMap<int32, FMCGPackUniGlyph> UniGlyphs;  // parsed hex file data: codepoint -> 16 shifted rows + bitWidth (UnihexProvider.java:221-258)
	FString TtfFile;               // ttf required "file" Identifier (TrueTypeGlyphProviderDefinition.java:27)
	float TtfSize = 11.0f, TtfOversample = 1.0f; // ttf optional "size"/"oversample" optionalFieldOf 11.0F/1.0F (TrueTypeGlyphProviderDefinition.java:29-30)
	float TtfShiftX = 0, TtfShiftY = 0; // ttf optional "shift" pair of FLOATS in [-512,512], default (0.0F,0.0F) (TrueTypeGlyphProviderDefinition.java:31,82-90)
	FString TtfSkip;               // ttf optional "skip": a string or a list of strings joined with "" (TrueTypeGlyphProviderDefinition.java:32,25), default ""
};
extern TMap<FString, TArray<FMCGPackFontProv>> GMCServerPackFontJson; // key "ns/name" lowercase; the arrays keep Packs order, providers of one file in json order
int32 MCGui_PackFontResolve(const FString& StyleValue); // the style value "font" (Identifier, FontDescription.java) -> FMCTextRun.Font: 0 default, 1 alt, 2 illageralt, then the other fonts of the game and the packs; 255 = unknown
void MCGui_ApplyPackFonts(); // make all fonts again from the open packs, after MCGui_ReloadPackTextures
