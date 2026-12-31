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
	if (const FMCPackTexture* T = MCPack_Texture(Ns + TEXT(":textures/") + Path + TEXT(".png"))) { W = T->W; H = T->H; Px = T->BGRA; bPack = true; return true; }
	bPack = false; if (Ns != TEXT("minecraft")) return false; FString File = Path; if (File.RemoveFromStart(TEXT("trims/entity/"))) File = TEXT("trims/base/") + File; else File = TEXT("trims/") + File; TArray<uint8> Png;
	return FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob") / File + TEXT(".png")), FILEREAD_Silent) && MCDecodePngToBGRA(Png, W, H, Px);
}
static bool MCArmor_Paletted(const FString& Base, const FString& Palette, int32& W, int32& H, TArray<uint8>& Px)
{
	bool bPack = false; if (!MCArmor_Picture(Base, W, H, Px, bPack) || Px.Num() < W * H * 4) return false; FString Key = TEXT("minecraft:trim_base");
	if (bPack) // without one the colours stay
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

static void Split(const FString& Id, FString& Space, FString& Path) { if (!Id.Split(TEXT(":"), &Space, &Path)) { Space = TEXT("minecraft"); Path = Id; } }
static bool Overrides(const FJsonObject& Pack, const FString& Material, const FString& Pattern, FString& Picture, FString& Colors) // the first rule for this material and pattern; it may leave the colours away
{
	const TArray<TSharedPtr<FJsonValue>>* Rules; if (!Pack.TryGetArrayField(TEXT("trim_overrides"), Rules)) return false; for (const TSharedPtr<FJsonValue>& V : *Rules)
	{
		const TSharedPtr<FJsonObject> *R, *When; if (!V || !V->TryGetObject(R) || !(*R)->TryGetObjectField(TEXT("when"), When)) continue; const auto Fits = [When](const TCHAR* Key, const FString& Is) { FString Want; return !(*When)->TryGetStringField(Key, Want) || Full(Want) == Full(Is); }; if (!Fits(TEXT("material"), Material) || !Fits(TEXT("pattern"), Pattern)) continue; (*R)->TryGetStringField(TEXT("texture"), Picture); if (!(*R)->TryGetStringField(TEXT("palette"), Colors)) Colors.Reset(); return true;
	}
	return false;
}
FString MCArmor_TrimTexture(const FString& Asset, const FString& LayerType, const FString& Material, const FString& Pattern, const TArray<FMCArmorLayer>& Layers)
{
	const FNbtTag *M = MCReg_Find(TEXT("trim_material"), Material), *P = MCReg_Find(TEXT("trim_pattern"), Pattern); FString Picture = MCReg_Str(P, TEXT("asset_id")), Colors = MCReg_Str(M, TEXT("palette_id")), Space, Path; if (Picture.IsEmpty()) Picture = Pattern; if (Colors.IsEmpty()) { Split(Material, Space, Path); Colors = Space + TEXT(":trim/") + Path; } const bool bOnLayers = MCReg_Num(P, TEXT("decal"), 0) != 0; // only where the armour itself is
	static const TSet<FString> Metals = { TEXT("copper"), TEXT("diamond"), TEXT("gold"), TEXT("iron"), TEXT("netherite") }; if (const FJsonObject* Pack = FromPack(Asset)) Overrides(*Pack, Material, Pattern, Picture, Colors); else if (Material == Asset && Metals.Contains(Asset)) Colors = TEXT("minecraft:trim/") + Asset + TEXT("_darker"); // gold on gold would not be seen
	Split(Picture, Space, Path); const FString Base = Space + TEXT(":trims/entity/") + LayerType / Path; if (!Colors.IsEmpty()) Colors = Full(Colors); else if (!bOnLayers) return TEXT("@") + Base; FString Usual = Colors;
	if (!bOnLayers && Space == TEXT("minecraft") && Usual.RemoveFromStart(TEXT("minecraft:trim/"))) // the game's own come ready made, unless a pack changes one of the three pictures they are made of
	{
		bool bPacked = false; for (const FString& Id : { Base, Colors.Replace(TEXT(":"), TEXT(":palettes/")), FString(TEXT("minecraft:palettes/trim_base")) }) bPacked |= MCPack_Texture(Id.Replace(TEXT(":"), TEXT(":textures/")) + TEXT(".png")) != nullptr; const FString Ready = TEXT("trims") / LayerType / Path + TEXT("_") + Usual; if (!bPacked && MCMob_TextureExists(Ready)) return Ready;
	}
	static TMap<FString, FString> Made; static int32 Of = -1; if (Of != MCPacks_Version()) { Of = MCPacks_Version(); Made.Reset(); } FString Key = Base + TEXT("|") + Colors; if (bOnLayers) for (const FMCArmorLayer& L : Layers) Key += TEXT("|") + L.Texture; if (const FString* Had = Made.Find(Key)) return *Had;
	int32 W = 0, H = 0; TArray<uint8> Px; bool bMoves = false; const bool bRead = Colors.IsEmpty() ? MCArmor_Picture(Base, W, H, Px, bMoves) : MCArmor_Paletted(Base, Colors, W, H, Px); if (!bRead || Px.Num() < W * H * 4) return Made.Add(Key, TEXT("@") + Base); // shows that it is missing
	if (bOnLayers)
	{
		TBitArray<> There(false, W * H); for (const FMCArmorLayer& L : Layers) { int32 Lw = 0, Lh = 0; TArray<uint8> Lp; if (L.Tint.A && MCWorldTexture_Pixels(TEXT("mob/") + L.Texture, Lw, Lh, Lp) && Lp.Num() >= Lw * Lh * 4) for (int32 I = 0; I < W * H; ++I) if (Lp[(I / W * Lh / H * Lw + I % W * Lw / W) * 4 + 3] >= 26) There[I] = true; } for (int32 I = 0; I < W * H; ++I) if (!There[I]) Px[I * 4 + 3] = 0;
	}
	const FString Name = FString::Printf(TEXT("trims/made/%08x_%dx%d"), FCrc::StrCrc32(*Key), W, H); TArray<FColor> C; C.SetNumUninitialized(W * H); FMemory::Memcpy(C.GetData(), Px.GetData(), W * H * 4); MCWorldTexture_Set(TEXT("mob/") + Name, W, H, C); MCItemModels::SetPicture(TEXT("mob/") + Name, W, H, Px); return Made.Add(Key, Name);
}

FString MCArmor_AssetOfItem(const FString& Item)
{
	static const TMap<FString, FString> Own = { { TEXT("turtle_helmet"), TEXT("turtle_scute") }, { TEXT("wolf_armor"), TEXT("armadillo_scute") }, { TEXT("elytra"), TEXT("elytra") }, { TEXT("saddle"), TEXT("saddle") } }; if (const FString* A = Own.Find(Item)) return *A;
	for (const TCHAR* const End : { TEXT("_helmet"), TEXT("_chestplate"), TEXT("_leggings"), TEXT("_boots"), TEXT("_horse_armor"), TEXT("_nautilus_armor") }) if (FString Of = Item; Of.RemoveFromEnd(End)) return Of == TEXT("golden") ? TEXT("gold") : Of; return FString();
}
