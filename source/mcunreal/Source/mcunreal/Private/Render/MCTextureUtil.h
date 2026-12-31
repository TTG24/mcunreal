// Pictures: from a file into bytes and back, and onto the graphics card. Bytes lie as blue, green, red, alpha, the top row first.
#pragma once
#include "CoreMinimal.h"
#include "Render/MCBlockSheet.h"
class UTexture2D;

bool MCDecodePngToBGRA(const TArray<uint8>& Png, int32& W, int32& H, TArray<uint8>& Out); // Out is filled from its end on
bool MCEncodeBGRAtoPNG(const uint8* Px, int32 W, int32 H, TArray<uint8>& Out);
UTexture2D* MCCreateTextureFromBGRA(const TCHAR* Name, const uint8* Px, int32 W, int32 H, bool bRaw = false); // never freed, hard pixels, repeats. bRaw: a shader wants the bytes as they are; else the card turns them into light. The rows stay in the order they have
UTexture2D* MCLoadSheet(const TCHAR* File, const TCHAR* Name = nullptr, TFunctionRef<void(TArray<uint8>&)> Change = [](TArray<uint8>&) {}); // Content/MCUnreal/Textures/File.png for a material of the world: raw, the bottom row first; packs may fill it with theirs
