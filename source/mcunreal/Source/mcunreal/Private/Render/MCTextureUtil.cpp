#include "Render/MCTextureUtil.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Net/MCPackAtlas.h"

static TSharedPtr<IImageWrapper> Png() { return FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG); }

bool MCDecodePngToBGRA(const TArray<uint8>& File, int32& W, int32& H, TArray<uint8>& Out)
{
	const TSharedPtr<IImageWrapper> P = Png(); TArray64<uint8> Raw; if (!P || !P->SetCompressed(File.GetData(), File.Num()) || !P->GetRaw(ERGBFormat::BGRA, 8, Raw)) { UE_LOG(LogMCUnreal, Warning, TEXT("PICTURE: not a png, %d bytes"), File.Num()); return false; } W = (int32)P->GetWidth(); H = (int32)P->GetHeight(); Out.Append(Raw.GetData(), (int32)Raw.Num()); return Out.Num() == W * H * 4;
}
bool MCEncodeBGRAtoPNG(const uint8* Px, int32 W, int32 H, TArray<uint8>& Out)
{
	const TSharedPtr<IImageWrapper> P = Png(); if (!P || !P->SetRaw(Px, (int64)W * H * 4, W, H, ERGBFormat::BGRA, 8)) return false; const TArray64<uint8> Made = P->GetCompressed(); Out.Append(Made.GetData(), (int32)Made.Num()); return Made.Num() > 0;
}
UTexture2D* MCCreateTextureFromBGRA(const TCHAR* Name, const uint8* Px, int32 W, int32 H, bool bRaw)
{
	if (!Px || W <= 0 || H <= 0) return nullptr; UTexture2D* T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8); T->SRGB = !bRaw; T->Filter = TF_Nearest; T->AddressX = T->AddressY = TA_Wrap; T->NeverStream = true;
#if WITH_EDITORONLY_DATA
	T->MipGenSettings = TMGS_NoMipmaps;
#endif
	FByteBulkData& To = T->GetPlatformData()->Mips[0].BulkData; FMemory::Memcpy(To.Lock(LOCK_READ_WRITE), Px, (int64)W * H * 4); To.Unlock(); T->AddToRoot(); T->UpdateResource(); MCPackSheets_Created(Name, T); return T;
}
UTexture2D* MCLoadSheet(const TCHAR* File, const TCHAR* Name, TFunctionRef<void(TArray<uint8>&)> Change)
{
	TArray<uint8> Bytes, Px, Turned; int32 W = 0, H = 0; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / File + TEXT(".png"); if (!FFileHelper::LoadFileToArray(Bytes, *Path) || !MCDecodePngToBGRA(Bytes, W, H, Px)) { UE_LOG(LogMCUnreal, Error, TEXT("PICTURE: cannot use %s.png"), File); return nullptr; }
	Change(Px); Turned.Reserve(Px.Num()); for (int32 Y = H - 1; Y >= 0; --Y) Turned.Append(&Px[Y * W * 4], W * 4); return MCCreateTextureFromBGRA(Name ? Name : File, Turned.GetData(), W, H, true);
}
