#include "Entity/MCArmorLooks.h"
#include "Dom/JsonObject.h"
#include "Entity/MCModelDraw.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCRegistryData.h"
#include "Net/MCServerPacks.h"
#include "Render/MCTextureUtil.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCItemModels.h"

int32 MCPacks_Version();
namespace
{
constexpr int32 Leather = (int32)0xFFA06540; FColor Rgba(uint32 C) { return FColor((uint8)(C >> 16), (uint8)(C >> 8), (uint8)C, (uint8)(C >> 24)); } FString Full(const FString& Id) { return Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id; }
const FJsonObject* FromPack(const FString& Asset) // what a resource pack says about it, read once
{
	const FString* Text = GMCServerPackModelJson.Num() ? GMCServerPackModelJson.Find(TEXT("equipment|") + Full(Asset)) : nullptr; if (!Text) return nullptr; static TMap<FString, TSharedPtr<FJsonObject>> Read; TSharedPtr<FJsonObject>& J = Read.FindOrAdd(*Text); if (!J && (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Text), J) || !J)) J = MakeShared<FJsonObject>(); return J.Get();
}
bool Exists(const FString& Asset, const FString& Sort) // which of them the game has itself
{
	static const TMap<FString, FString> All = { { TEXT("humanoid"), TEXT("chainmail copper diamond gold iron leather netherite turtle_scute") }, { TEXT("humanoid_baby"), TEXT("chainmail copper diamond gold iron leather netherite turtle_scute") }, { TEXT("humanoid_leggings"), TEXT("chainmail copper diamond gold iron leather netherite") }, { TEXT("horse_body"), TEXT("copper diamond gold iron leather netherite") },
		{ TEXT("nautilus_body"), TEXT("copper diamond gold iron netherite") }, { TEXT("wolf_body"), TEXT("armadillo_scute") }, { TEXT("wings"), TEXT("elytra") } }; const FString* Names = All.Find(Sort); if (Names) return (TEXT(" ") + *Names + TEXT(" ")).Contains(TEXT(" ") + Asset + TEXT(" "));
	return Sort == TEXT("llama_body") ? Asset.EndsWith(TEXT("_carpet")) || Asset.StartsWith(TEXT("trader_llama")) : Sort == TEXT("happy_ghast_body") ? Asset.EndsWith(TEXT("_harness")) : Sort.EndsWith(TEXT("_saddle")) && Asset == TEXT("saddle");
}
}

void MCArmor_Layers(const FString& Asset, const FString& Sort, int32 Dyed, TArray<FMCArmorLayer>& Out)
{
	const int32 First = Out.Num(); auto Put = [&](const FString& Texture, int32 Tint = -1) { FMCArmorLayer& L = Out.AddDefaulted_GetRef(); L.Texture = Texture; L.Tint = Rgba((uint32)Tint); };
	if (const FJsonObject* J = FromPack(Asset))
	{
		const TSharedPtr<FJsonObject>* Sorts = nullptr; const TArray<TSharedPtr<FJsonValue>>* List = nullptr; if (!J->TryGetObjectField(TEXT("layers"), Sorts) || !(*Sorts)->TryGetArrayField(Sort, List)) return; for (const TSharedPtr<FJsonValue>& V : *List)
		{
			const TSharedPtr<FJsonObject> *One = nullptr, *Dye = nullptr; FString Name, Space, Path; if (!V->TryGetObject(One) || !(*One)->TryGetStringField(TEXT("texture"), Name)) continue; if (!Name.Split(TEXT(":"), &Space, &Path)) Path = Name; Space = Space.IsEmpty() || Space == TEXT("minecraft") ? FString() : Space + TEXT(":");
			int32 Tint = -1; if ((*One)->TryGetObjectField(TEXT("dyeable"), Dye)) { double Plain = 0; Tint = Dyed != -1 ? Dyed : (*Dye)->TryGetNumberField(TEXT("color_when_undyed"), Plain) ? (int32)(int64)Plain | (int32)0xFF000000 : 0; } Put(Space + TEXT("equipment/") + Sort + TEXT("/") + Path, Tint);
		}
		return;
	}
	if (!Exists(Asset, Sort)) return; FString Name = Asset; Name.RemoveFromEnd(TEXT("_carpet")); const FString At = TEXT("equipment/") + Sort + TEXT("/") + Name; const bool bLeather = Name == TEXT("leather"); Put(At, !bLeather ? -1 : Dyed != -1 ? Dyed : Leather); if (bLeather) Put(At + TEXT("_overlay")); // leather takes the dye and has buckles over it
	else if (Sort == TEXT("wolf_body")) Put(At + TEXT("_overlay"), Dyed != -1 ? Dyed : 0); Out[First].bPlayerTexture = Name == TEXT("elytra"); // only the cloth on a wolf's armour is dyed
}

static bool MCArmor_Picture(const FString& Id, int32& W, int32& H, TArray<uint8>& Px, bool& bPack)
{
	FString Ns = TEXT("minecraft"), Path; if (!Id.Split(TEXT(":"), &Ns, &Path)) Path = Id;
	if (const FMCGPackTexture* T = MCGMCPackTextureFind(Ns + TEXT(":textures/") + Path + TEXT(".png"))) { W = T->W; H = T->H; Px = T->BGRA; bPack = true; return true; }
	bPack = false; if (Ns != TEXT("minecraft")) return false; FString File = Path; if (File.RemoveFromStart(TEXT("trims/entity/"))) File = TEXT("trims/base/") + File; else File = TEXT("trims/") + File; TArray<uint8> Png;
	return FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob") / File + TEXT(".png")), FILEREAD_Silent) && MCDecodePngToBGRA(Png, W, H, Px);
}
static bool MCArmor_Paletted(const FString& Base, const FString& Palette, int32& W, int32& H, TArray<uint8>& Px)
{
	bool bPack = false; if (!MCArmor_Picture(Base, W, H, Px, bPack) || Px.Num() < W * H * 4) return false; FString Key = TEXT("minecraft:trim_base");
	if (bPack) // PaletteMetadataSection of the picture's own .mcmeta; without one the colours stay
	{
		FString Ns = TEXT("minecraft"), Path; if (!Base.Split(TEXT(":"), &Ns, &Path)) Path = Base; const FString* Meta = GMCServerPackMeta.Find(TEXT("assets/") + Ns + TEXT("/textures/") + Path + TEXT(".png"));
		TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* Pal = nullptr; if (!Meta || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Meta), Root) || !Root || !Root->TryGetObjectField(TEXT("palette"), Pal) || !(*Pal)->TryGetStringField(TEXT("base_palette"), Key)) return true;
	}
	const auto Load = [](const FString& Id, TArray<uint8>& Out) { FString Ns = TEXT("minecraft"), Path; if (!Id.Split(TEXT(":"), &Ns, &Path)) Path = Id; int32 A = 0, B = 0; bool bP = false; return MCArmor_Picture(Ns + TEXT(":palettes/") + Path, A, B, Out, bP); };
	TArray<uint8> From, To; if (!Load(Key, From) || !Load(Palette, To) || From.Num() != To.Num()) { UE_LOG(LogMCUnreal, Warning, TEXT("TRIM: no palette mapping from %s to %s"), *Key, *Palette); return true; }
	TMap<uint32, uint32> Map; for (int32 i = 0; i + 3 < From.Num(); i += 4) if (From[i + 3]) Map.Add(From[i] | From[i + 1] << 8 | From[i + 2] << 16, To[i] | To[i + 1] << 8 | To[i + 2] << 16 | (uint32)To[i + 3] << 24);
	for (int32 i = 0; i + 3 < Px.Num(); i += 4) if (Px[i + 3]) if (const uint32* T = Map.Find(Px[i] | Px[i + 1] << 8 | Px[i + 2] << 16)) { Px[i] = (uint8)*T; Px[i + 1] = (uint8)(*T >> 8); Px[i + 2] = (uint8)(*T >> 16); Px[i + 3] = (uint8)(Px[i + 3] * (*T >> 24) / 255); }
	return true;
}

FString MCArmor_TrimTexture(const FString& Asset, const FString& LayerType, const FString& Material, const FString& Pattern, const TArray<FMCArmorLayer>& Layers)
{
	
	const FNbtTag *M = MCReg_Find(TEXT("trim_material"), Material), *Pt = MCReg_Find(TEXT("trim_pattern"), Pattern);
	FString Texture = MCReg_Str(Pt, TEXT("asset_id")), Palette = MCReg_Str(M, TEXT("palette_id")); if (Texture.IsEmpty()) Texture = Pattern; if (Palette.IsEmpty()) { FString Ns = TEXT("minecraft"), Path; if (!Material.Split(TEXT(":"), &Ns, &Path)) Path = Material; Palette = Ns + TEXT(":trim/") + Path; }
	bool bPalette = true; const FJsonObject* Json = FromPack(Asset);
	if (Json)
	{
		const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (Json->TryGetArrayField(TEXT("trim_overrides"), L)) for (const TSharedPtr<FJsonValue>& V : *L)
		{
			const TSharedPtr<FJsonObject> *O = nullptr, *When = nullptr; FString Is; if (!V || !V->TryGetObject(O) || !(*O)->TryGetObjectField(TEXT("when"), When)) continue;
			if (((*When)->TryGetStringField(TEXT("material"), Is) && Full(Is) != Full(Material)) || ((*When)->TryGetStringField(TEXT("pattern"), Is) && Full(Is) != Full(Pattern))) continue;
			(*O)->TryGetStringField(TEXT("texture"), Texture); bPalette = (*O)->TryGetStringField(TEXT("palette"), Palette); break;
		}
	}
	else if (Material == Asset && (Asset == TEXT("copper") || Asset == TEXT("diamond") || Asset == TEXT("gold") || Asset == TEXT("iron") || Asset == TEXT("netherite"))) Palette = TEXT("minecraft:trim/") + Asset + TEXT("_darker");
	FString Ns = TEXT("minecraft"), Path; if (!Texture.Split(TEXT(":"), &Ns, &Path)) Path = Texture; const FString Base = Ns + TEXT(":trims/entity/") + LayerType + TEXT("/") + Path; Palette = Full(Palette); const bool bDecal = MCReg_Num(Pt, TEXT("decal"), 0) != 0;
	if (!bPalette && !bDecal) return TEXT("@") + Base; // createTextureWithNoPalette
	const auto Packed = [](const FString& Id) { return MCGMCPackTextureFind(Id.Replace(TEXT(":"), TEXT(":textures/")) + TEXT(".png")) != nullptr; }; const FString PalPicture = Palette.Replace(TEXT(":"), TEXT(":palettes/"));
	if (!bDecal && Ns == TEXT("minecraft") && Palette.StartsWith(TEXT("minecraft:trim/")) && !Packed(Base) && !Packed(PalPicture) && !Packed(TEXT("minecraft:palettes/trim_base")))
	{
		const FString Ready = TEXT("trims/") + LayerType + TEXT("/") + Path + TEXT("_") + Palette.Mid(15); if (MCMob_TextureExists(Ready)) return Ready;
	}
	static TMap<FString, FString> Made; static int32 Version = -1; if (Version != MCPacks_Version()) { Version = MCPacks_Version(); Made.Reset(); }
	FString Key = Base + TEXT("|") + (bPalette ? Palette : FString()); if (bDecal) for (const FMCArmorLayer& L : Layers) Key += TEXT("|") + L.Texture; if (const FString* F = Made.Find(Key)) return *F;
	int32 W = 0, H = 0; TArray<uint8> Px; bool bP = false; if (!(bPalette ? MCArmor_Paletted(Base, Palette, W, H, Px) : MCArmor_Picture(Base, W, H, Px, bP)) || Px.Num() < W * H * 4) return Made.Add(Key, TEXT("@") + Base); // the missing picture
	if (bDecal) // drawn at equal depth: only where a layer of the armour has drawn
	{
		TArray<uint8> Shown; Shown.Init(0, W * H);
		for (const FMCArmorLayer& L : Layers) { int32 LW = 0, LH = 0; TArray<uint8> LP; if (L.Tint.A == 0 || !MCWorldTexture_Pixels(TEXT("mob/") + L.Texture, LW, LH, LP) || LP.Num() < LW * LH * 4) continue; for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x) if (LP[((y * LH / H) * LW + x * LW / W) * 4 + 3] >= 26) Shown[y * W + x] = 1; }
		for (int32 i = 0; i < W * H; ++i) if (!Shown[i]) Px[i * 4 + 3] = 0;
	}
	const FString Name = FString::Printf(TEXT("trims/made/%08x_%dx%d"), FCrc::StrCrc32(*Key), W, H); TArray<FColor> C; C.SetNumUninitialized(W * H); for (int32 i = 0; i < W * H; ++i) C[i] = FColor(Px[i * 4 + 2], Px[i * 4 + 1], Px[i * 4], Px[i * 4 + 3]);
	MCWorldTexture_Set(TEXT("mob/") + Name, W, H, C); MCItemModels::SetPicture(TEXT("mob/") + Name, W, H, Px); return Made.Add(Key, Name);
}

FString MCArmor_AssetOfItem(const FString& Item)
{
	static const TMap<FString, FString> Own = { { TEXT("turtle_helmet"), TEXT("turtle_scute") }, { TEXT("wolf_armor"), TEXT("armadillo_scute") }, { TEXT("elytra"), TEXT("elytra") }, { TEXT("saddle"), TEXT("saddle") } }; if (const FString* A = Own.Find(Item)) return *A;
	for (const TCHAR* const End : { TEXT("_helmet"), TEXT("_chestplate"), TEXT("_leggings"), TEXT("_boots"), TEXT("_horse_armor"), TEXT("_nautilus_armor") }) if (FString Of = Item; Of.RemoveFromEnd(End)) return Of == TEXT("golden") ? TEXT("gold") : Of; return FString();
}
