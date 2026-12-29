// MCArmorLooks.cpp — armor/equipment look table + layer resolution.
// Table generated once from G:/minecraftunreal/mc264-data/client-26.4.jar assets/minecraft/equipment/*.json
// (45 files, 85 layer rows); texture path rule from EquipmentClientInfo.Layer.getTextureLocation:
// "textures/entity/equipment/<layertype>/<texture>.png" (EquipmentClientInfo.java:115-117) — the project's
// Content/MCUnreal/Textures/mob folder mirrors textures/entity (see MCEntityLooks.generated.inl "armorstand/armorstand"),
// so Texture = "equipment/<layertype>/<name>" without .png.
#include "Entity/MCArmorLooks.h"
#include "Net/MCRegistryData.h"
#include "Net/MCServerPacks.h"
#include "Entity/MCModelDraw.h"    // MCWorldTexture_Set
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCBuffer.h"          // FNbtTag
#include "Render/MCTextureUtil.h"  // MCDecodePngToBGRA
#include "World/MCItemModels.h"    // SetPicture
int32 MCPacks_Version(); // Net/MCServerPacks.cpp
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	struct FRow
	{
		const TCHAR* Asset;      // equipment asset id, e.g. "iron" (EquipmentAssets.java:12-26)
		const TCHAR* LayerType;  // lower case, EquipmentClientInfo.LayerType (EquipmentClientInfo.java:121-139)
		const TCHAR* Texture;    // under Content/MCUnreal/Textures/mob, no .png
		bool bDyeable;           // json layer had a "dyeable" object (EquipmentClientInfo.java:97)
		int32 ColorWhenUndyed;   // json "dyeable"."color_when_undyed" raw ARGB, or -1 when absent (EquipmentClientInfo.java:88)
	};

	// ARGB int -> FColor bytes (FColor is R,G,B,A).
	FColor ARGBToColor(const int32 C)
	{
		return FColor((uint8)((C >> 16) & 0xFF), (uint8)((C >> 8) & 0xFF), (uint8)(C & 0xFF), (uint8)((C >> 24) & 0xFF));
	}

	// ARGB.opaque: color | 0xFF000000 (ARGB.java:276-278), applied to color_when_undyed at EquipmentLayerRenderer.java:109.
	int32 ARBBOpaque(const int32 C) { return C | (int32)0xFF000000; }
}

static const FRow GArmorRows[] =
{
	{ TEXT("armadillo_scute"), TEXT("wolf_body"), TEXT("equipment/wolf_body/armadillo_scute"), false, -1 },
	{ TEXT("armadillo_scute"), TEXT("wolf_body"), TEXT("equipment/wolf_body/armadillo_scute_overlay"), true, -1 },
	{ TEXT("black_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/black"), false, -1 },
	{ TEXT("black_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/black_harness"), false, -1 },
	{ TEXT("blue_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/blue"), false, -1 },
	{ TEXT("blue_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/blue_harness"), false, -1 },
	{ TEXT("brown_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/brown"), false, -1 },
	{ TEXT("brown_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/brown_harness"), false, -1 },
	{ TEXT("chainmail"), TEXT("humanoid"), TEXT("equipment/humanoid/chainmail"), false, -1 },
	{ TEXT("chainmail"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/chainmail"), false, -1 },
	{ TEXT("chainmail"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/chainmail"), false, -1 },
	{ TEXT("copper"), TEXT("horse_body"), TEXT("equipment/horse_body/copper"), false, -1 },
	{ TEXT("copper"), TEXT("humanoid"), TEXT("equipment/humanoid/copper"), false, -1 },
	{ TEXT("copper"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/copper"), false, -1 },
	{ TEXT("copper"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/copper"), false, -1 },
	{ TEXT("copper"), TEXT("nautilus_body"), TEXT("equipment/nautilus_body/copper"), false, -1 },
	{ TEXT("cyan_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/cyan"), false, -1 },
	{ TEXT("cyan_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/cyan_harness"), false, -1 },
	{ TEXT("diamond"), TEXT("horse_body"), TEXT("equipment/horse_body/diamond"), false, -1 },
	{ TEXT("diamond"), TEXT("humanoid"), TEXT("equipment/humanoid/diamond"), false, -1 },
	{ TEXT("diamond"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/diamond"), false, -1 },
	{ TEXT("diamond"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/diamond"), false, -1 },
	{ TEXT("diamond"), TEXT("nautilus_body"), TEXT("equipment/nautilus_body/diamond"), false, -1 },
	{ TEXT("elytra"), TEXT("wings"), TEXT("equipment/wings/elytra"), false, -1 },
	{ TEXT("gold"), TEXT("horse_body"), TEXT("equipment/horse_body/gold"), false, -1 },
	{ TEXT("gold"), TEXT("humanoid"), TEXT("equipment/humanoid/gold"), false, -1 },
	{ TEXT("gold"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/gold"), false, -1 },
	{ TEXT("gold"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/gold"), false, -1 },
	{ TEXT("gold"), TEXT("nautilus_body"), TEXT("equipment/nautilus_body/gold"), false, -1 },
	{ TEXT("gray_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/gray"), false, -1 },
	{ TEXT("gray_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/gray_harness"), false, -1 },
	{ TEXT("green_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/green"), false, -1 },
	{ TEXT("green_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/green_harness"), false, -1 },
	{ TEXT("iron"), TEXT("horse_body"), TEXT("equipment/horse_body/iron"), false, -1 },
	{ TEXT("iron"), TEXT("humanoid"), TEXT("equipment/humanoid/iron"), false, -1 },
	{ TEXT("iron"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/iron"), false, -1 },
	{ TEXT("iron"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/iron"), false, -1 },
	{ TEXT("iron"), TEXT("nautilus_body"), TEXT("equipment/nautilus_body/iron"), false, -1 },
	{ TEXT("leather"), TEXT("horse_body"), TEXT("equipment/horse_body/leather"), true, -6265536 },
	{ TEXT("leather"), TEXT("horse_body"), TEXT("equipment/horse_body/leather_overlay"), false, -1 },
	{ TEXT("leather"), TEXT("humanoid"), TEXT("equipment/humanoid/leather"), true, -6265536 },
	{ TEXT("leather"), TEXT("humanoid"), TEXT("equipment/humanoid/leather_overlay"), false, -1 },
	{ TEXT("leather"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/leather"), true, -6265536 },
	{ TEXT("leather"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/leather_overlay"), false, -1 },
	{ TEXT("leather"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/leather"), true, -6265536 },
	{ TEXT("leather"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/leather_overlay"), false, -1 },
	{ TEXT("light_blue_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/light_blue"), false, -1 },
	{ TEXT("light_blue_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/light_blue_harness"), false, -1 },
	{ TEXT("light_gray_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/light_gray"), false, -1 },
	{ TEXT("light_gray_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/light_gray_harness"), false, -1 },
	{ TEXT("lime_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/lime"), false, -1 },
	{ TEXT("lime_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/lime_harness"), false, -1 },
	{ TEXT("magenta_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/magenta"), false, -1 },
	{ TEXT("magenta_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/magenta_harness"), false, -1 },
	{ TEXT("netherite"), TEXT("horse_body"), TEXT("equipment/horse_body/netherite"), false, -1 },
	{ TEXT("netherite"), TEXT("humanoid"), TEXT("equipment/humanoid/netherite"), false, -1 },
	{ TEXT("netherite"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/netherite"), false, -1 },
	{ TEXT("netherite"), TEXT("humanoid_leggings"), TEXT("equipment/humanoid_leggings/netherite"), false, -1 },
	{ TEXT("netherite"), TEXT("nautilus_body"), TEXT("equipment/nautilus_body/netherite"), false, -1 },
	{ TEXT("orange_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/orange"), false, -1 },
	{ TEXT("orange_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/orange_harness"), false, -1 },
	{ TEXT("pink_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/pink"), false, -1 },
	{ TEXT("pink_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/pink_harness"), false, -1 },
	{ TEXT("purple_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/purple"), false, -1 },
	{ TEXT("purple_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/purple_harness"), false, -1 },
	{ TEXT("red_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/red"), false, -1 },
	{ TEXT("red_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/red_harness"), false, -1 },
	{ TEXT("saddle"), TEXT("camel_husk_saddle"), TEXT("equipment/camel_husk_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("camel_saddle"), TEXT("equipment/camel_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("donkey_saddle"), TEXT("equipment/donkey_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("horse_saddle"), TEXT("equipment/horse_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("mule_saddle"), TEXT("equipment/mule_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("nautilus_saddle"), TEXT("equipment/nautilus_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("pig_saddle"), TEXT("equipment/pig_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("skeleton_horse_saddle"), TEXT("equipment/skeleton_horse_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("strider_saddle"), TEXT("equipment/strider_saddle/saddle"), false, -1 },
	{ TEXT("saddle"), TEXT("zombie_horse_saddle"), TEXT("equipment/zombie_horse_saddle/saddle"), false, -1 },
	{ TEXT("trader_llama"), TEXT("llama_body"), TEXT("equipment/llama_body/trader_llama"), false, -1 },
	{ TEXT("trader_llama_baby"), TEXT("llama_body"), TEXT("equipment/llama_body/trader_llama_baby"), false, -1 },
	{ TEXT("turtle_scute"), TEXT("humanoid"), TEXT("equipment/humanoid/turtle_scute"), false, -1 },
	{ TEXT("turtle_scute"), TEXT("humanoid_baby"), TEXT("equipment/humanoid_baby/turtle_scute"), false, -1 },
	{ TEXT("white_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/white"), false, -1 },
	{ TEXT("white_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/white_harness"), false, -1 },
	{ TEXT("yellow_carpet"), TEXT("llama_body"), TEXT("equipment/llama_body/yellow"), false, -1 },
	{ TEXT("yellow_harness"), TEXT("happy_ghast_body"), TEXT("equipment/happy_ghast_body/yellow_harness"), false, -1 },
};

void MCArmor_Layers(const FString& EquipmentAsset, const FString& LayerType, int32 DyedColor, TArray<FMCArmorLayer>& Out)
{
	const FString Full = EquipmentAsset.Contains(TEXT(":")) ? EquipmentAsset : TEXT("minecraft:") + EquipmentAsset;
	if (const FString* T = GMCServerPackModelJson.Num() ? GMCServerPackModelJson.Find(TEXT("equipment|") + Full) : nullptr) // a pack's equipment/<name>.json
	{
		static TMap<FString, TSharedPtr<FJsonObject>> Parsed; TSharedPtr<FJsonObject>& Root = Parsed.FindOrAdd(*T); // by its text, so a new pack is read anew
		if (!Root) { const TSharedRef<TJsonReader<>> Rd = TJsonReaderFactory<>::Create(*T); if (!FJsonSerializer::Deserialize(Rd, Root) || !Root) Root = MakeShared<FJsonObject>(); }
		const TSharedPtr<FJsonObject>* Ls = nullptr; const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (!Root->TryGetObjectField(TEXT("layers"), Ls) || !(*Ls)->TryGetArrayField(LayerType, A)) return;
		for (const TSharedPtr<FJsonValue>& V : *A)
		{
			const TSharedPtr<FJsonObject>* O = nullptr; const TSharedPtr<FJsonObject>* D = nullptr; FString Tx; if (!V->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("texture"), Tx)) continue;
			int32 C = -1; if ((*O)->TryGetObjectField(TEXT("dyeable"), D)) { double U = 0; C = DyedColor != -1 ? DyedColor : (*D)->TryGetNumberField(TEXT("color_when_undyed"), U) ? ARBBOpaque((int32)(int64)U) : 0; }
			FString Ns, Path = Tx; if (Tx.Split(TEXT(":"), &Ns, &Path) && Ns != TEXT("minecraft") && !Ns.IsEmpty()) Ns += TEXT(":"); else Ns.Reset(); // the picture of its own namespace (MCPackWorldTexture)
			FMCArmorLayer L; L.Texture = Ns + TEXT("equipment/") + LayerType + TEXT("/") + Path; L.Tint = ARGBToColor(C); Out.Add(L);
		}
		return;
	}
	for (const FRow& R : GArmorRows)
	{
		if (FString(R.Asset) != EquipmentAsset || FString(R.LayerType) != LayerType) continue;

		FMCArmorLayer L;
		L.Texture = R.Texture; L.bPlayerTexture = FString(R.Asset) == TEXT("elytra");

		// getColorForLayer, EquipmentLayerRenderer.java:106-114. MC's dyeColor is DyedItemColor.getOrDefault(stack, 0)
		// (:73) where 0 means no dye; here DyedColor == -1 means the same.
		if (R.bDyeable)
		{
			// :109 colorWhenUndyed = dyeable.colorWhenUndyed().map(ARGB::opaque).orElse(0)
			const int32 Undyed = R.ColorWhenUndyed != -1 ? ARBBOpaque(R.ColorWhenUndyed) : 0;
			// :110 return dyeColor != 0 ? dyeColor : colorWhenUndyed
			const int32 C = DyedColor != -1 ? DyedColor : Undyed;
			L.Tint = ARGBToColor(C); // C == 0 (e.g. undyed armadillo_scute_overlay) -> A == 0, MC skips the layer (:82)
		}
		else
		{
			L.Tint = ARGBToColor(-1); // :112 non-dyeable layers draw with color -1 (opaque white)
		}

		// Every equipment layer submits with RenderTypes.armorCutoutNoCull / ...Glint (:86) — no translucent blend.
		L.bTranslucent = false;
		Out.Add(L);
	}
}

// A picture below textures/: a pack's, else the game's own (the trims and their palettes are in Textures/mob/trims, tools/trims_build.py). bPack: it came from a pack
static bool MCArmor_Picture(const FString& Id, int32& W, int32& H, TArray<uint8>& Px, bool& bPack)
{
	FString Ns = TEXT("minecraft"), Path; if (!Id.Split(TEXT(":"), &Ns, &Path)) Path = Id;
	if (const FMCGPackTexture* T = MCGMCPackTextureFind(Ns + TEXT(":textures/") + Path + TEXT(".png"))) { W = T->W; H = T->H; Px = T->BGRA; bPack = true; return true; }
	bPack = false; if (Ns != TEXT("minecraft")) return false; FString File = Path; if (File.RemoveFromStart(TEXT("trims/entity/"))) File = TEXT("trims/base/") + File; else File = TEXT("trims/") + File; TArray<uint8> Png;
	return FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob") / File + TEXT(".png")), FILEREAD_Silent) && MCDecodePngToBGRA(Png, W, H, Px);
}
// PalettedTextureManager.prepareSlot + PaletteMapping: the base picture with every colour of its base palette replaced by the one of the material's palette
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
	const auto Full = [](const FString& Id) { return Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id; };
	const FNbtTag *M = MCReg_Find(TEXT("trim_material"), Material), *Pt = MCReg_Find(TEXT("trim_pattern"), Pattern);
	FString Texture = MCReg_Str(Pt, TEXT("asset_id")), Palette = MCReg_Str(M, TEXT("palette_id")); if (Texture.IsEmpty()) Texture = Pattern; if (Palette.IsEmpty()) { FString Ns = TEXT("minecraft"), Path; if (!Material.Split(TEXT(":"), &Ns, &Path)) Path = Material; Palette = Ns + TEXT(":trim/") + Path; }
	bool bPalette = true; const FString* Json = GMCServerPackModelJson.Num() ? GMCServerPackModelJson.Find(TEXT("equipment|") + Full(Asset)) : nullptr;
	if (Json) // EquipmentClientInfo.trimOverrides (:120-130): the first whose predicate holds; without a palette of its own the texture is shown as it is
	{
		static TMap<FString, TSharedPtr<FJsonObject>> Parsed; TSharedPtr<FJsonObject>& Root = Parsed.FindOrAdd(*Json); if (!Root && (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Json), Root) || !Root)) Root = MakeShared<FJsonObject>();
		const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (Root->TryGetArrayField(TEXT("trim_overrides"), L)) for (const TSharedPtr<FJsonValue>& V : *L)
		{
			const TSharedPtr<FJsonObject> *O = nullptr, *When = nullptr; FString Is; if (!V || !V->TryGetObject(O) || !(*O)->TryGetObjectField(TEXT("when"), When)) continue;
			if (((*When)->TryGetStringField(TEXT("material"), Is) && Full(Is) != Full(Material)) || ((*When)->TryGetStringField(TEXT("pattern"), Is) && Full(Is) != Full(Pattern))) continue;
			(*O)->TryGetStringField(TEXT("texture"), Texture); bPalette = (*O)->TryGetStringField(TEXT("palette"), Palette); break;
		}
	}
	// the game's own armour files: replaceTrimPalette(own material -> "_darker") (EquipmentClientInfo.java:72-76)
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

bool MCArmor_UsesInnerModel(const FString& Slot)
{
	// HumanoidArmorLayer.usesInnerModel: slot == EquipmentSlot.LEGS (HumanoidArmorLayer.java:87-89);
	// LEGS serializes as "legs" (EquipmentSlot.java:14).
	return Slot.Equals(TEXT("legs"), ESearchCase::IgnoreCase);
}

FString MCArmor_AssetOfItem(const FString& ItemName)
{
	// Humanoid armour pieces: <item material>_<piece> registered with humanoidArmor(ArmorMaterials.X, ...)
	// (Items.java:1637-1695); the material maps to the equipment asset in ArmorMaterials.java:12-42.
	// Note the golden pieces use ArmorMaterials.GOLD -> asset "gold" (Items.java:1679-1684).
	static const TCHAR* ItemMats[] = { TEXT("leather"), TEXT("copper"), TEXT("chainmail"), TEXT("iron"), TEXT("golden"), TEXT("diamond"), TEXT("netherite") };
	static const TCHAR* Assets[]   = { TEXT("leather"), TEXT("copper"), TEXT("chainmail"), TEXT("iron"), TEXT("gold"),   TEXT("diamond"), TEXT("netherite") };
	static const TCHAR* Pieces[]   = { TEXT("helmet"), TEXT("chestplate"), TEXT("leggings"), TEXT("boots") };
	for (int32 i = 0; i < 7; ++i)
		for (int32 j = 0; j < 4; ++j)
			if (ItemName == FString(ItemMats[i]) + TEXT("_") + Pieces[j]) return Assets[i];

	if (ItemName == TEXT("turtle_helmet")) return TEXT("turtle_scute");   // Items.java:1545 humanoidArmor(ArmorMaterials.TURTLE_SCUTE, HELMET)
	if (ItemName == TEXT("wolf_armor"))    return TEXT("armadillo_scute"); // Items.java:1549 wolfArmor(ArmorMaterials.ARMADILLO_SCUTE)
	if (ItemName == TEXT("elytra"))        return TEXT("elytra");          // Items.java:1497,1504 setAsset(EquipmentAssets.ELYTRA)
	if (ItemName == TEXT("saddle"))        return TEXT("saddle");          // Items.java:1472 Equippable::saddle -> EquipmentAssets.SADDLE (Equippable.java:102)

	// Horse armor: Items.java:2337-2344 horseArmor(ArmorMaterials.X) — same material -> asset mapping.
	static const TCHAR* HorseMats[] = { TEXT("leather"), TEXT("copper"), TEXT("iron"), TEXT("golden"), TEXT("diamond"), TEXT("netherite") };
	static const TCHAR* HorseAssets[] = { TEXT("leather"), TEXT("copper"), TEXT("iron"), TEXT("gold"), TEXT("diamond"), TEXT("netherite") };
	for (int32 i = 0; i < 6; ++i)
		if (ItemName == FString(HorseMats[i]) + TEXT("_horse_armor")) return HorseAssets[i];

	// Nautilus armor: Items.java:2561-2563 nautilusArmor(ArmorMaterials.X).
	static const TCHAR* NauMats[] = { TEXT("iron"), TEXT("golden"), TEXT("diamond") };
	static const TCHAR* NauAssets[] = { TEXT("iron"), TEXT("gold"), TEXT("diamond") };
	for (int32 i = 0; i < 3; ++i)
		if (ItemName == FString(NauMats[i]) + TEXT("_nautilus_armor")) return NauAssets[i];

	return FString(); // not armour
}
