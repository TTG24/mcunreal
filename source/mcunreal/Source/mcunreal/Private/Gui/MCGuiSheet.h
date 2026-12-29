// MCGuiSheet.h: the pictures of menus and overlays: one big sheet with the sprites of the game and the open packs, and single files that are too big or too special for it.
#pragma once
#include "CoreMinimal.h"

class UTexture2D; class FSlateResourceHandle;

struct FMCSprite // a picture on the sheet
{
	enum EFill : uint8 { Stretch, Tile, Frame }; // how it fills a bigger place; Frame: the corners stay, edges and middle repeat
	int32 X = 0, Y = 0, W = 0, H = 0, OneW = 0, OneH = 0; EFill Fill = Stretch; int32 WideAs = 0, HighAs = 0, Left = 0, Top = 0, Right = 0, Bottom = 0; bool bStretchInner = false; // OneW x OneH: a frame of its film; WideAs x HighAs: the size it is meant for
	TArray<FIntPoint> Film; int32 Ticks = 0; FIntPoint Mixed = FIntPoint(-1, -1); // which frame and for how long; Mixed: where the blend of two frames lies
	void Whole() { OneW = WideAs = W; OneH = HighAs = H; }
	bool Read(const FString* Meta); // the text beside the picture; true: its frames blend
	int32 FrameAt(double NowMs, int32* Next = nullptr, double* Part = nullptr) const; FIntPoint PlaceAt(double NowMs) const; // on the sheet, in pixels
};
struct FMCPicture // a file of its own
{
	UTexture2D* T = nullptr; int32 W = 0, H = 0; TArray<uint8> Px; FMCSprite Film; FMCPicture() = default; UE_NONCOPYABLE(FMCPicture) ~FMCPicture(); // Px: BGRA, top row first
};

namespace MCGuiSheet
{
	bool Load(); void Repack(); void Tick(double NowMs);                                    // Repack: the packs changed; Tick: once before drawing
	UTexture2D* Texture(); const FMCSprite* Find(const FString& Id); const FMCSprite* Own(const FString& Id); uint8 Alpha(int32 X, int32 Y); // Own: as the game itself has it
	const TMap<FString, FMCSprite>& AllOwn();

	UTexture2D* Make(const FString& Name, const TArray<uint8>& Bgra, int32 W, int32 H, bool bLinear = false, bool bSmooth = false);
	void Send(UTexture2D* T, int32 X, int32 Y, int32 W, int32 H, const uint8* Bgra);         // new pixels for a part of a texture; copies them
	void Drop(UTexture2D* T); FSlateResourceHandle Handle(UTexture2D* T);                   // Drop: some frames later, when nothing draws it any more

	FMCPicture& File(const FString& Path);                                                  // "textures/misc/vignette.png", "pack:NAME", or a name that Set gave
	FMCPicture& Skin(const FString& Id);                                                    // "head:UUID" or "head:player/slim/alex": the whole skin
	FMCPicture& Loose(const FString& Id);                                                   // for free corners: "textures/...", "strip:block/fire_1", "block/stone"
	FMCPicture& InText(const FString& Atlas, const FString& Sprite);                        // a sprite between letters
	const FMCPicture& Linear(const FString& Id);                                            // for the blends that Slate does not know; Id: a sprite or a file
	void Set(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px);
	void Look(const FString& Path, bool& bSmooth, bool& bClamp); void ForgetFiles(const TCHAR* Start = TEXT(""));
}
