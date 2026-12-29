// MCPackAtlas.h: what the client's ResourceManager gives its listeners, for resource packs: the stack of open packs, the picture lists of the
// atlases (assets/<ns>/atlases/*.json: SpriteSourceList and its five sources), recoloured trims, and the baked picture sheets of this project
// (particles, sky, rain, cracks) with the packs' pictures drawn in.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCServerPacks.h"

class UTexture2D;

struct FMCPackLanguage { FString Code, Name, Region; bool bRightToLeft = false; }; // LanguageMetadataSection: pack.mcmeta "language"
struct FMCPackFiles // one open pack. Files: "assets/..." with the overlays for this version already laid over
{
	FString Name; TMap<FString, TArray<uint8>> Files; TArray<TPair<FString, FString>> Filter; TArray<FMCPackLanguage> Languages;
	bool bMeta = false, bFits = false; // pack.mcmeta can be read (Pack.readPackMetadata), and names this version
};
using FMCPackStack = TArray<TSharedPtr<const FMCPackFiles>>; // lowest first

const FMCPackStack& MCPacks_Open();      // the packs whose files are in use now (game thread)
TArray<FMCPackLanguage> MCPacks_Languages(); // languages the packs define, the lowest pack's definition first (LanguageManager.extractLanguages)
int32 MCPacks_Version();                 // counts every finished reload; caches of pack files compare it
// ResourceManager.getResource("minecraft:texts/splashes.txt"): the highest pack's file. False = no pack has it, the game's own counts.
bool MCPackRes_Get(const FString& Id, TArray<uint8>& Out);
// getResourceStack: every pack's version of the file, lowest pack first.
TArray<TArray<uint8>> MCPackRes_Stack(const FString& Id);
// The same as a file on disk, for code that reads files: a copy of the pack's file below Saved/PackFiles, else Own.
FString MCPackRes_File(const FString& Id, const FString& Own);
bool MCPackRes_Hidden(const FMCPackStack& Stack, const FString& Key); // some pack's "filter" section hides the game's own "assets/<ns>/<path>"

// The game's own pictures by their path in the client jar, cut out of the sheets of this project. Init on the game thread first.
void MCPackVanilla_Init();
bool MCPackVanilla_Picture(const FString& Key, FMCGPackTexture& Out); // Key "assets/minecraft/textures/block/stone.png"

// Works on the pictures of the packs (Textures, Meta: keys "assets/<ns>/textures/<path>.png") the way AtlasManager, PalettedTextureManager and the
// "filter" sections do: afterwards every sprite whose picture is another one than the file of its name has that picture under the name's key. Any thread.
void MCPackAtlas_Apply(const FMCPackStack& Stack, TMap<FString, FMCGPackTexture>& Textures, TMap<FString, FString>& Meta);
FString MCPackAtlas_Key(const FString& Atlas, const FString& Sprite); // where the project looks for a sprite: ("gui", "minecraft:hud/heart/full") -> "assets/minecraft/textures/gui/sprites/hud/heart/full.png"
void MCPack_MissingPicture(FMCGPackTexture& Out); // MissingTextureAtlasSprite

// Sheets made by MCCreateTextureFromBGRA under a known name ("mcdestroy", "mcbecracks", "mcwea_*"): Created puts the pictures of the packs in, Refill does it again after a reload.
void MCPackSheets_Created(const TCHAR* Tag, UTexture2D* Tex);
void MCPackSheets_Refill();
bool MCPackRes_ColorMaps(TArray<uint8>& Maps); // colormap/grass, foliage and dry_foliage of the packs over 3 * 65536 RGB pixels
bool MCPackRes_Clouds(int32& W, int32& H, TArray<bool>& Cells); // environment/clouds.png of a pack: which cells hold a cloud (CloudRenderer.prepare)
