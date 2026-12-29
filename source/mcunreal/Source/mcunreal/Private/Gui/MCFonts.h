// MCFonts.h: letters: the fonts of the game and of resource packs, how wide a text is and where it breaks.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class UTexture2D;
struct FMCGlyph { int32 X = 0, Y = 0, W = 0, H = 0; float Scale = 1, Ascent = 0, Advance = 0, Left = 0, Bold = 1, Shadow = 1; int32 Sheet = -1; }; // Sheet: MCFonts::Sheet, -1 the sheet of the menus; W 0: nothing to see. Bold, Shadow: how far these go to the side

namespace MCFonts
{
	constexpr uint32 Picture = 0xFFFC; constexpr float PictureWide = 8; // this letter and all behind it up to the next one stand for a picture: "A|atlas|sprite" or "P|uuid|hat"
	void GiveOwn(int32 Which, TMap<uint32, FMCGlyph>&& Letters);         // from the menu sheet: 0 the usual one, 1 of the enchanting table, 2 of the illagers
	void Rebuild(); bool Stale();                                       // Stale: an option about letters changed
	int32 Find(const FString& Name);                                    // "ns:name" -> FMCTextRun::Font, 255: no such font
	const FMCGlyph* Letter(uint8 Font, uint32 C);                       // null: draw the box for missing letters, which is MissingWide wide
	const FMCGlyph* AnyLike(uint8 Font, uint32 C);                      // some letter of the same width
	const FMCGlyph* World(uint32 C, FString& Texture);                  // of the big font for all languages, for texts in the world
	UTexture2D* Sheet(int32 I); constexpr float MissingWide = 6;
	void Each(const FString& S, TFunctionRef<bool(int32 At, int32 Len, uint32 C)> Do); // false: stop
}
