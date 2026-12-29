// MCGuiDraw.h: paints a list of draw steps (Gui/MCGuiOps.h) into the window: pictures, texts, items, and three ways of blending that Slate lacks. Also how big the menus are, and where the mouse is.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class FSlateWindowElementList;

struct FMCGuiScale { int32 S = 1, GuiW = 0, GuiH = 0, FbW = 0, FbH = 0; float PerPx = 1; };                // S: pixels of the screen for one of the menus; PerPx: the same in units of the window
FMCGuiScale MCGui_Scale(const FVector2D& Framebuffer, const FVector2D& Window);
int32 MCGui_MaxScale();                                                                                    // the biggest one that fits the window
int32 MCGui_ScaleNow();
FVector2D MCGui_WindowSize(const FSlateWindowElementList& Out);                                            // in pixels, as it is now

extern FVector2D GMCTestMousePx;                                                                           // a mouse for tests (mc.test.mouse)
bool MCGui_MousePx(FVector2D& P);                                                                          // in pixels of the window; goes on outside it while a button is held. false: not over the window
bool MCGui_MouseNow(double& X, double& Y);                                                                 // in pixels of the menus
bool MCGui_MouseIn(double X0, double Y0, double X1, double Y1);

bool MCGui_Load();
FMCGuiList MCGui_List();                                                                                   // an empty list that can measure texts
int32 MCGui_Paint(const FMCGuiList& L, const FMCGuiScale& S, FSlateWindowElementList& Out, int32 Layer);   // gives back the last layer it used
void MCGui_SetPicture(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px);                    // made at run time, drawn with Texture(Name, ...)
FIntPoint MCGui_SpriteSize(const FString& Id);
void MCGui_VanillaRects(TMap<FString, FIntRect>& Out);                                                     // where the game's own pictures lie on mcguiatlas.png
void MCGui_Splash(FMCGuiList& L, const FMCRichText& T, double X, double Y, double Angle, double Scale, int32 ARGB, bool bCentre = true); // a slanted text; Angle in radians
void MCGui_ReloadPackTextures(); void MCGui_ApplyPackFonts();                                              // after the packs changed, in this order

// Gui/MCFonts.cpp
int32 MCGui_Width(const FMCRichText& T); float MCGui_WidthF(const FMCRichText& T);
void MCGui_Split(const FMCRichText& T, int32 MaxWidth, TArray<FMCRichText>& Lines);
void MCGui_SplitLine(const FMCRichText& Line, int32 MaxWidth, TArray<FMCRichText>& Lines);                 // the same, but an empty line stays one
FMCRichText MCGui_Head(const FMCRichText& T, int32 MaxWidth);                                              // as much of it as fits
int32 MCGui_PackFontResolve(const FString& Name);                                                          // "ns:font" -> FMCTextRun::Font, 255: unknown
struct FMCWorldGlyph { FString Tex; float U0 = 0, V0 = 0, U1 = 0, V1 = 0, Left = 0, Scale = 0.5f, Ascent = 7, Advance = 0, Bold = 0.5f, Shadow = 0.5f; uint32 W = 0, H = 16; }; // a letter for texts in the world; Tex: a texture of the world
bool MCGui_WorldGlyph(uint32 C, FMCWorldGlyph& Out);
