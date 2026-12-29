#include "MCToolUse.h"

#include "Net/MCBuffer.h"
#include "Net/MCRegistryData.h"
#include "Player/MCBlockRules.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"

#include "Net/MCProtocol.h"
#include "Net/MCTagStore.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // Net/MCConnection.cpp

// Sound event ids (SoundEvents.java): axe :97-99, firecharge :460, flintandsteel :476,
// growing_plant_crop :550, hoe :579, honeycomb :589, shovel :995.
static const TCHAR* SndAxeStrip   = TEXT("minecraft:item.axe.strip");
static const TCHAR* SndAxeScrape  = TEXT("minecraft:item.axe.scrape");
static const TCHAR* SndAxeWaxOff  = TEXT("minecraft:item.axe.wax_off");
static const TCHAR* SndShovelFlat = TEXT("minecraft:item.shovel.flatten");
static const TCHAR* SndHoeTill    = TEXT("minecraft:item.hoe.till");
static const TCHAR* SndWaxOn      = TEXT("minecraft:item.honeycomb.wax_on");
static const TCHAR* SndCropGrow   = TEXT("minecraft:block.growing_plant.crop");

// Copper families, in HoneycombItem.WAXABLES order (HoneycombItem.java :39-55). Family base ids:
// BlockItemIds.java :821-834. copper_block is special: its weathered ids are "copper"/"exposed_copper"/
// "weathered_copper"/"oxidized_copper" (ByState, BlockItemIds.java :814-819).
static const TCHAR* CopperFamilies[] = {
	TEXT("copper_block"), TEXT("cut_copper"), TEXT("cut_copper_slab"), TEXT("cut_copper_stairs"),
	TEXT("chiseled_copper"), TEXT("copper_door"), TEXT("copper_trapdoor"), TEXT("copper_bars"),
	TEXT("copper_grate"), TEXT("copper_bulb"), TEXT("copper_chest"), TEXT("copper_golem_statue"),
	TEXT("lightning_rod"), TEXT("copper_lantern"), TEXT("copper_chain"),
};

// State names of one family; prefixes "", "exposed_", "weathered_", "oxidized_" (WeatheringCopperCollection.java :22-25).
// State index: 0 = unaffected, 1 = exposed, 2 = weathered, 3 = oxidized.
static FString CopperStateName(const TCHAR* Family, int32 State)
{
	static const TCHAR* Prefixes[] = { TEXT(""), TEXT("exposed_"), TEXT("weathered_"), TEXT("oxidized_") };
	if (Family == CopperFamilies[0] && State > 0)
		return FString::Printf(TEXT("%s%s"), Prefixes[State], TEXT("copper")); // exposed_copper etc. (BlockItemIds.java :814-816)
	return FString::Printf(TEXT("%s%s"), Prefixes[State], Family);
}

// Axe strip table, verbatim from BlockTransformers.axeStrippables (BlockTransformers.java :92-124,
// sound AXE_STRIP :122). CopyPropertiesProvider keeps the source block's state properties (:95-119).
static const TMap<FString, FString>& StripTable()
{
	static const TMap<FString, FString> M = {
		{ TEXT("oak_wood"),       TEXT("stripped_oak_wood") },
		{ TEXT("oak_log"),        TEXT("stripped_oak_log") },
		{ TEXT("dark_oak_wood"),  TEXT("stripped_dark_oak_wood") },
		{ TEXT("dark_oak_log"),   TEXT("stripped_dark_oak_log") },
		{ TEXT("pale_oak_wood"),  TEXT("stripped_pale_oak_wood") },
		{ TEXT("pale_oak_log"),   TEXT("stripped_pale_oak_log") },
		{ TEXT("poplar_wood"),    TEXT("stripped_poplar_wood") },
		{ TEXT("poplar_log"),     TEXT("stripped_poplar_log") },
		{ TEXT("acacia_wood"),    TEXT("stripped_acacia_wood") },
		{ TEXT("acacia_log"),     TEXT("stripped_acacia_log") },
		{ TEXT("cherry_wood"),    TEXT("stripped_cherry_wood") },
		{ TEXT("cherry_log"),     TEXT("stripped_cherry_log") },
		{ TEXT("birch_wood"),     TEXT("stripped_birch_wood") },
		{ TEXT("birch_log"),      TEXT("stripped_birch_log") },
		{ TEXT("jungle_wood"),    TEXT("stripped_jungle_wood") },
		{ TEXT("jungle_log"),     TEXT("stripped_jungle_log") },
		{ TEXT("spruce_wood"),    TEXT("stripped_spruce_wood") },
		{ TEXT("spruce_log"),     TEXT("stripped_spruce_log") },
		{ TEXT("warped_stem"),    TEXT("stripped_warped_stem") },
		{ TEXT("warped_hyphae"),  TEXT("stripped_warped_hyphae") },
		{ TEXT("crimson_stem"),   TEXT("stripped_crimson_stem") },
		{ TEXT("crimson_hyphae"), TEXT("stripped_crimson_hyphae") },
		{ TEXT("mangrove_wood"),  TEXT("stripped_mangrove_wood") },
		{ TEXT("mangrove_log"),   TEXT("stripped_mangrove_log") },
		{ TEXT("bamboo_block"),   TEXT("stripped_bamboo_block") },
	};
	return M;
}

// Axe scrape table = WeatheringCopper.PREVIOUS_BY_BLOCK (WeatheringCopper.java :22-45): progressMapping
// unaffected->exposed->weathered->oxidized (WeatheringCopperCollection.java :157-161), inverse at :45.
// 15 families x 3 scrape steps = 45 entries. Sound AXE_SCRAPE, no consume (BlockTransformers.java :58).
static const TMap<FString, FString>& ScrapeTable()
{
	static const TMap<FString, FString> M = []() {
		TMap<FString, FString> M2;
		for (const TCHAR* F : CopperFamilies)
			for (int32 S = 1; S < 4; ++S)
				M2.Add(CopperStateName(F, S), CopperStateName(F, S - 1));
		return M2;
	}();
	return M;
}

// Honeycomb wax table = HoneycombItem.WAXABLES (HoneycombItem.java :36-59): zipUnwaxedWaxed maps each
// weathering state to the waxed state of the SAME weathering state (WeatheringCopperCollection.java :106-117),
// waxed prefixes "waxed_"/"waxed_exposed_"/"waxed_weathered_"/"waxed_oxidized_" (:22-25). 15 x 4 = 60 entries.
// withPropertiesOf keeps the old state's properties (HoneycombItem.java :96).
static const TMap<FString, FString>& WaxTable()
{
	static const TMap<FString, FString> M = []() {
		TMap<FString, FString> M2;
		static const TCHAR* WaxPrefixes[] = { TEXT("waxed_"), TEXT("waxed_exposed_"), TEXT("waxed_weathered_"), TEXT("waxed_oxidized_") };
		for (const TCHAR* F : CopperFamilies)
			for (int32 S = 0; S < 4; ++S)
			{
				const FString Unwaxed = CopperStateName(F, S);
				const FString Waxed = (F == CopperFamilies[0] && S > 0)
					? FString::Printf(TEXT("%s%s"), WaxPrefixes[S], TEXT("copper")) // waxed_exposed_copper etc. (BlockItemIds.java :814-816)
					: FString::Printf(TEXT("%s%s"), WaxPrefixes[S], F);
				M2.Add(Unwaxed, Waxed);
			}
		return M2;
	}();
	return M;
}

// Axe wax-off table = WAX_OFF_BY_BLOCK = inverse of WAXABLES (HoneycombItem.java :60), sound AXE_WAX_OFF
// (BlockTransformers.java :59). 60 entries.
static const TMap<FString, FString>& WaxOffTable()
{
	static const TMap<FString, FString> M = []() {
		TMap<FString, FString> M2;
		for (const TPair<FString, FString>& P : WaxTable())
			M2.Add(P.Value, P.Key);
		return M2;
	}();
	return M;
}

// Shovel dirt-path sources = BlockTags.TURNS_INTO_DIRT_PATH (VanillaBlockTagsProvider.java :897-898):
// grass_block, dirt, podzol, coarse_dirt, mycelium, rooted_dirt -> dirt_path (BlockTransformers.java :40-51).
static bool IsDirtPathSource(const FString& Block, const FMCToolTarget& T)
{
	if (GMCTags.Find(TEXT("minecraft:block"), TEXT("minecraft:turns_into_dirt_path"))) return MCBlockRules::HasTag(T.World->At(T.Pos), TEXT("turns_into_dirt_path")); // as the server's data packs have it
	return Block == TEXT("grass_block") || Block == TEXT("dirt") || Block == TEXT("podzol")
		|| Block == TEXT("coarse_dirt") || Block == TEXT("mycelium") || Block == TEXT("rooted_dirt");
}

// Hoe farmland sources = BlockTags.TURNS_INTO_FARMLAND (VanillaBlockTagsProvider.java :899):
// grass_block, dirt_path, dirt -> farmland (BlockTransformers.java :65-67).
static bool IsFarmlandSource(const FString& Block, const FMCToolTarget& T)
{
	if (GMCTags.Find(TEXT("minecraft:block"), TEXT("minecraft:turns_into_farmland"))) return MCBlockRules::HasTag(T.World->At(T.Pos), TEXT("turns_into_farmland"));
	return Block == TEXT("grass_block") || Block == TEXT("dirt_path") || Block == TEXT("dirt");
}

// CampfireBlock.canLight (CampfireBlock.java :323-325) / CandleBlock.canLight (CandleBlock.java :156-158):
// unlit and not waterlogged. CandleCakeBlock.canLight (CandleCakeBlock.java :148-150): unlit only.
// Campfire ids BlockItemIds.java :747-748, candle :768, candle_cake BlockIds.java :116.
static bool CanLight(const FString& Block, const TMap<FString, FString>& Props)
{
	if (Block == TEXT("campfire") || Block == TEXT("soul_campfire") || Block == TEXT("candle") || Block.EndsWith(TEXT("_candle"))) // CAMPFIRES, CANDLES
		return Props.FindRef(TEXT("lit")) != TEXT("true") && Props.FindRef(TEXT("waterlogged")) != TEXT("true");
	if (Block == TEXT("candle_cake") || Block.EndsWith(TEXT("_candle_cake"))) // CANDLE_CAKES
		return Props.FindRef(TEXT("lit")) != TEXT("true");
	return false;
}

// GrowingPlantHeadBlock subclasses targeted by shears (ShearsItem.java :66): the four direct subclasses in
// this snapshot (CropBlock/StemBlock no longer extend it). MAX_AGE = 25 (GrowingPlantHeadBlock.java :20);
// ids BlockItemIds.java :258-261, :795.
static bool IsShearsPlantHead(const FString& Block)
{
	return Block == TEXT("kelp") || Block == TEXT("cave_vines") || Block == TEXT("twisting_vines") || Block == TEXT("weeping_vines");
}

// Axe: transform order strip -> scrape -> wax-off (BlockTransformers.java :53-62); transformBlock returns
// SUCCESS on the first provided state (BlockTransformer.java :47-118) -> InteractionResult.SUCCESS -> swing
// (Minecraft.java :1868-1872, InteractionResult.java :11-13). The client plays the sound and the particles, but
// only the server sets the new block (:96-98), so NewBlock stays empty for every transformer.
static FMCToolUse AxeUse(const FString& Block)
{
	FMCToolUse R;
	if (const FString* N = StripTable().Find(Block))
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.Sound = SndAxeStrip;
	}
	else if (const FString* Scr = ScrapeTable().Find(Block))
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.LevelEvent = 3005; // TransformParticle.SCRAPE
		R.bChestHalf = true;
		R.Sound = SndAxeScrape;
	}
	else if (const FString* Wax = WaxOffTable().Find(Block))
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.LevelEvent = 3004; // TransformParticle.WAX_OFF
		R.bChestHalf = true;
		R.Sound = SndAxeWaxOff;
	}
	return R; // miss -> default FAIL/PASS (bSuccess false)
}

// Shovel: the block's useItemOn runs before the item's useOn (ServerPlayerGameMode.java :410 vs :430), so
// the campfire douse (ItemTags.DOUSES_CAMPFIRES = SHOVELS, VanillaItemTagsProvider.java :676, :232-239)
// is checked first.
static FMCToolUse ShovelUse(const FString& Block, const TMap<FString, FString>& Props, const FMCToolTarget& T, int32 Face, bool bAirAbove, bool bUseBlock, bool bUseItem)
{
	FMCToolUse R;
	// Douse a lit campfire: LIT=false, 1 durability (CampfireBlock.java :97-105); the particles are MCAmbientParticles::BlockUse,
	// levelEvent 1009 comes from the server. bUseBlock: not sneaking (MultiPlayerGameMode.performUseItemOn).
	if (bUseBlock && (Block == TEXT("campfire") || Block == TEXT("soul_campfire")) && Props.FindRef(TEXT("lit")) == TEXT("true"))
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.KeepProps.Add(TEXT("lit"), TEXT("false"));
		return R;
	}
	// SHOVEL transformer: TURNS_INTO_DIRT_PATH + air above, DOWN face disallowed (BlockTransformers.java :40-51).
	if (bUseItem && IsDirtPathSource(Block, T) && Face != MC264::DIR_DOWN && bAirAbove)
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.Sound = SndShovelFlat;
	}
	return R;
}

// Hoe: hoeDefault rule first (farmland tag, then coarse_dirt, both need air above, DOWN disallowed), then
// rooted_dirt (all faces, loot TILL_ROOTED_DIRT, drop strategy CLICKED_FACE) — order per BlockTransformers.java
// :63-81. Sound HOE_TILL for all three (:73, :77).
static FMCToolUse HoeUse(const FString& Block, const FMCToolTarget& T, int32 Face, bool bAirAbove)
{
	FMCToolUse R;
	if (IsFarmlandSource(Block, T) && Face != MC264::DIR_DOWN && bAirAbove)
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.Sound = SndHoeTill;
	}
	else if (Block == TEXT("coarse_dirt") && Face != MC264::DIR_DOWN && bAirAbove)
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.Sound = SndHoeTill;
	}
	else if (Block == TEXT("rooted_dirt"))
	{
		R.bSuccess = true;
		R.bSwing = true;
		R.Sound = SndHoeTill;
	}
	return R;
}

// ---- a transformer of a data pack (BlockTransformer.transformBlock :30-107) ----
static bool MCTool_InSet(const FNbtTag* S, uint32 State) // HolderSet of blocks: "#tag", one name or a list
{
	if (!S) return false; if (S->Type == ENbtType::List) { for (const TUniquePtr<FNbtTag>& E : S->List) if (MCTool_InSet(E.Get(), State)) return true; return false; }
	FString N = S->Str; if (N.RemoveFromStart(TEXT("#"))) { N.RemoveFromStart(TEXT("minecraft:")); return MCBlockRules::HasTag(State, *N); } N.RemoveFromStart(TEXT("minecraft:")); const FMCBlockState* B = GMCBlockRegistry.GetState(State); return B && B->Name == N;
}
static bool MCTool_IdInSet(const FNbtTag* S, const TCHAR* Registry, int32 Id, const FString& Name) // the same of a registry whose entry is known by number and full name
{
	if (!S || Id < 0) return false; if (S->Type == ENbtType::List) { for (const TUniquePtr<FNbtTag>& E : S->List) if (MCTool_IdInSet(E.Get(), Registry, Id, Name)) return true; return false; }
	FString N = S->Str; const bool bTag = N.RemoveFromStart(TEXT("#")); if (!N.Contains(TEXT(":"))) N = TEXT("minecraft:") + N; return bTag ? GMCTags.Has(Registry, N, Id) : N == Name;
}
static bool MCTool_FluidIs(uint32 State, const FNbtTag* Want) // StatePropertiesPredicate.matches of a fluid: "source" and "level" (FlowingFluid.java:35-61); what falls is a level 8 that is no source
{
	if (!Want) return true; const FMCPhysState& F = FMCPhysicsData::Get().State(State); const bool bSource = F.Fluid && F.Amount == 8 && !F.Falling;
	for (const auto& KV : Want->Compound)
	{
		const FNbtTag* V = KV.Value.Get(); if (!V || !F.Fluid) return false; int32 Now = 0; const auto Num = [&KV](const FString& T) { return KV.Key == TEXT("level") ? (T.IsNumeric() && FCString::Atoi(*T) >= 1 && FCString::Atoi(*T) <= 8 ? FCString::Atoi(*T) : -99) : T == TEXT("true") ? 1 : T == TEXT("false") ? 0 : -99; };
		if (KV.Key == TEXT("source")) Now = bSource ? 1 : 0; else if (KV.Key == TEXT("level")) Now = F.Amount; else return false;
		if (V->Type == ENbtType::String) { if (Num(V->Str) != Now) return false; continue; }
		for (const TCHAR* K : { TEXT("min"), TEXT("max") }) if (const FString T = MCReg_Str(V, K); !T.IsEmpty()) { const int32 N = Num(T); if (N == -99 || (K[1] == 'i' ? Now < N : Now > N)) return false; }
	}
	return true;
}
static int32 MCTool_Anchor(const FNbtTag* A, const FMCRuleWorld& W) // VerticalAnchor.resolveY
{
	if (!A) return 0; for (const auto& KV : A->Compound) { const int32 N = (int32)MCReg_Num(A, *KV.Key, 0.0); return KV.Key == TEXT("above_bottom") ? W.MinY + N : KV.Key == TEXT("below_top") ? W.MinY + W.Height - 1 - N : KV.Key == TEXT("relative_to_sea_level") ? W.SeaLevel + N : N; } return 0;
}
static FIntVector MCTool_Vec(const FNbtTag* O) { return !O ? FIntVector::ZeroValue : O->IntArray.Num() == 3 ? FIntVector(O->IntArray[0], O->IntArray[1], O->IntArray[2]) : O->List.Num() == 3 ? FIntVector(O->List[0]->I, O->List[1]->I, O->List[2]->I) : FIntVector::ZeroValue; }
static bool MCTool_Test(const FNbtTag* P, const FMCRuleWorld& W, const FIntVector& Origin) // BlockPredicate, all 17 types (BlockPredicateType.java)
{
	FString T = MCReg_Str(P, TEXT("type")); T.RemoveFromStart(TEXT("minecraft:")); const FIntVector Pos = Origin + MCTool_Vec(MCReg_Get(P, TEXT("offset"))); const uint32 S = W.At(Pos); const FNbtTag* Sub = MCReg_Get(P, TEXT("predicates"));
	if (T == TEXT("matching_blocks")) return MCTool_InSet(P->Find(TEXT("blocks")), S);
	if (T == TEXT("matching_block_tag")) { FString Tag = MCReg_Str(P, TEXT("tag")); Tag.RemoveFromStart(TEXT("#")); Tag.RemoveFromStart(TEXT("minecraft:")); return MCBlockRules::HasTag(S, *Tag); }
	if (T == TEXT("matching_fluids")) { const uint8 F = FMCPhysicsData::Get().State(S).Fluid; return MCTool_IdInSet(P->Find(TEXT("fluids")), TEXT("minecraft:fluid"), F, F == 0 ? TEXT("minecraft:empty") : F == 1 ? TEXT("minecraft:water") : TEXT("minecraft:lava")) && MCTool_FluidIs(S, P->Find(TEXT("state"))); }
	if (T == TEXT("all_of")) { if (Sub) for (const auto& E : Sub->List) if (!MCTool_Test(E.Get(), W, Origin)) return false; return true; }
	if (T == TEXT("any_of")) { if (Sub) for (const auto& E : Sub->List) if (MCTool_Test(E.Get(), W, Origin)) return true; return false; }
	if (T == TEXT("not")) return !MCTool_Test(MCReg_Get(P, TEXT("predicate")), W, Origin); if (T == TEXT("solid")) return MCBlockRules::Solid(S); if (T == TEXT("replaceable")) return MCBlockRules::Air(S) || MCAmbientParticles::IsReplaceable(S);
	if (T == TEXT("inside_world_bounds")) return W.Inside(Pos.Y);
	if (T == TEXT("has_sturdy_face")) { static const TCHAR* const D[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; const FString F = MCReg_Str(P, TEXT("direction")); for (int32 d = 0; d < 6; ++d) if (F == D[d]) return MCBlockRules::Sturdy(S, d); return false; }
	if (T == TEXT("matching_biomes")) { const int32 B = W.Biome ? W.Biome(Origin.X, Origin.Y, Origin.Z) : -1; return MCTool_IdInSet(P->Find(TEXT("biomes")), TEXT("minecraft:worldgen/biome"), B, MCEntity_RegistryName(TEXT("minecraft:worldgen/biome"), B)); }
	if (T == TEXT("would_survive"))
	{
		const FNbtTag* St = P->Find(TEXT("state")); if (!St) return true; TMap<FString, FString> Props; if (const FNbtTag* Pr = St->Type == ENbtType::Compound ? St->Find(TEXT("properties")) : nullptr) for (const auto& KV : Pr->Compound) if (KV.Value) Props.Add(KV.Key, KV.Value->Str);
		const uint32 X = MCPlace_StateOf(St->Type == ENbtType::String ? St->Str : MCReg_Str(St, TEXT("id")), Props); return X == MAX_uint32 || MCPlace_Survives(W, X, Pos);
	}
	if (T == TEXT("unobstructed")) return !W.Clear || W.Clear(Origin); // Java leaves the offset out (UnobstructedPredicate.java:22-24)
	if (T == TEXT("height_range")) return Origin.Y >= MCTool_Anchor(P->Find(TEXT("min_inclusive")), W) && Origin.Y <= MCTool_Anchor(P->Find(TEXT("max_inclusive")), W);
	if (T == TEXT("volume_match"))
	{
		const FIntVector Lo = MCTool_Vec(P->Find(TEXT("min"))), Hi = MCTool_Vec(P->Find(TEXT("max"))); const FNbtTag* M = P->Find(TEXT("match"));
		for (int32 x = Lo.X; x <= Hi.X; ++x) for (int32 z = Lo.Z; z <= Hi.Z; ++z) for (int32 y = Lo.Y; y <= Hi.Y; ++y) if (!MCTool_Test(M, W, Origin + FIntVector(x, y, z))) return false; return true;
	}
	if (T == TEXT("below_heightmap"))
	{
		static const TCHAR* const Maps[6] = { TEXT("WORLD_SURFACE_WG"), TEXT("WORLD_SURFACE"), TEXT("OCEAN_FLOOR_WG"), TEXT("OCEAN_FLOOR"), TEXT("MOTION_BLOCKING"), TEXT("MOTION_BLOCKING_NO_LEAVES") }; const FString H = MCReg_Str(P, TEXT("heightmap"));
		for (int32 t = 0; t < 6; ++t) if (H == Maps[t]) return !W.Top || Origin.Y < W.Top(t, Origin.X, Origin.Z); return true;
	}
	return true; // "true"
}
static bool MCTool_Provides(const FNbtTag* V, const FMCRuleWorld& W, const FIntVector& Pos, int32 Depth = 0) // BlockStateProvider.getOptionalState != null: only rules can say no
{
	if (!V || Depth > 8) return false; if (V->Type == ENbtType::String) { const FNbtTag* D = MCReg_Find(TEXT("block_state_provider"), V->Str); return !D || MCTool_Provides(D, W, Pos, Depth + 1); }
	FString T = MCReg_Str(V, TEXT("type")); T.RemoveFromStart(TEXT("minecraft:")); if (T == TEXT("random_block")) { const FNbtTag* B = V->Find(TEXT("blocks")); return B && !(B->Type == ENbtType::List && !B->List.Num()); } if (T != TEXT("rule_based")) return true;
	if (const FNbtTag* R = V->Find(TEXT("rules"))) for (const auto& E : R->List) if (E && MCTool_Test(E->Find(TEXT("if_true")), W, Pos) && MCTool_Provides(E->Find(TEXT("then")), W, Pos, Depth + 1)) return true;
	return MCTool_Provides(V->Find(TEXT("fallback")), W, Pos, Depth + 1);
}
static FMCToolUse MCTool_Transform(const FNbtTag& Data, const FMCToolTarget& T)
{
	static const TCHAR* const D[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; FMCToolUse R;
	for (const TUniquePtr<FNbtTag>& X : Data.List)
	{
		if (!X) continue; bool bNo = false; if (const FNbtTag* F = X->Find(TEXT("disallowed_faces"))) for (const auto& E : F->List) bNo |= E && E->Str == D[FMath::Clamp(T.Face, 0, 5)]; if (bNo || !MCTool_Provides(X->Find(TEXT("block_state_provider")), *T.World, T.Pos)) continue;
		R.bSuccess = R.bSwing = true; R.Sound = MCReg_Sound(X.Get(), TEXT("sound")); const FString Pt = MCReg_Str(X.Get(), TEXT("particle")); R.LevelEvent = Pt == TEXT("scrape") ? 3005 : Pt == TEXT("wax_off") ? 3004 : Pt == TEXT("wax_on") ? 3003 : 0; R.bChestHalf = MCReg_Str(X.Get(), TEXT("transform_type")) == TEXT("copper_chest"); R.Consume = MCReg_Num(X.Get(), TEXT("consume_on_use"), 1.0) != 0.0; return R;
	}
	return R;
}

FMCToolUse MCToolUse_On(const FString& ItemIn, const FString& Block, const TMap<FString, FString>& Props, const FMCToolTarget* Target)
{
	FString Item = ItemIn;
	if (Target)
	{
		const bool bAirAbove = MCBlockRules::Air(Target->World->At(Target->Pos + FIntVector(0, 1, 0))), bItem = !Target->bBlockingIntent, bShovel = Item.EndsWith(TEXT("_shovel")), bWax = Item == TEXT("honeycomb");
		const FString Own = bShovel ? TEXT("minecraft:shovel") : Item.EndsWith(TEXT("_axe")) ? TEXT("minecraft:axe") : Item.EndsWith(TEXT("_hoe")) ? TEXT("minecraft:hoe") : bWax ? TEXT("minecraft:honeycomb") : TEXT(""), Name = Target->Transformer.IsEmpty() ? Own : Target->Transformer;
		if (const FNbtTag* Data = Name.IsEmpty() ? nullptr : MCReg_Find(TEXT("block_transformer"), Name); (Data && Data->Type == ENbtType::List) || Name != Own) // a data pack's transformer, or another one on this stack
		{
			if (bShovel) if (const FMCToolUse Douse = ShovelUse(Block, Props, *Target, Target->Face, false, !Target->bSneaking, false); Douse.bSuccess) return Douse; // the block's own use comes first
			if (!bItem || Name == TEXT("-")) return FMCToolUse(); if (Data) return MCTool_Transform(*Data, *Target);
			if (Name == TEXT("minecraft:axe")) return AxeUse(Block); if (Name == TEXT("minecraft:hoe")) return HoeUse(Block, *Target, Target->Face, bAirAbove); if (Name == TEXT("minecraft:shovel")) return ShovelUse(Block, Props, *Target, Target->Face, bAirAbove, false, true);
			if (Name != TEXT("minecraft:honeycomb")) return FMCToolUse(); Item = TEXT("honeycomb");
		}
		if (Item.EndsWith(TEXT("_axe")))
			return bItem ? AxeUse(Block) : FMCToolUse(); // wooden/copper/stone/golden/iron/diamond/netherite axe (Items.java :1577-1624)
		if (Item.EndsWith(TEXT("_shovel")))
			return ShovelUse(Block, Props, *Target, Target->Face, bAirAbove, !Target->bSneaking, bItem);
		if (Item.EndsWith(TEXT("_hoe")))
			return bItem ? HoeUse(Block, *Target, Target->Face, bAirAbove) : FMCToolUse();
	}

	if (Block.EndsWith(TEXT("_sign")) && Props.Contains(TEXT("maybuild"))) // only from MCPActSignUse; oak_sign / spruce_wall_sign / oak_hanging_sign etc. (MCUnrealPlayerController.cpp :5017)
	{
		// SignBlock.useItemOn client branch (SignBlock.java :95-119): the sign BE always exists client-side for a
		// sign block (:95 instanceof always true), so the client result is :114-116 — applicator + mayBuild
		// (:96-97, Player.java :1589-1591) -> SUCCESS; else unwaxed -> CONSUME (no swing, click swallowed),
		// waxed -> SUCCESS. useWithoutItem's client CONSUME (:139-142) is unreachable: client useItemOn always
		// consumes the action, so the server's TRY_WITH_EMPTY_HAND (:112) -> useWithoutItem (:123-135) path is
		// never predicted. The caller injects the BE facts into Props: "waxed" (is_waxed, SignBlockEntity.java :99),
		// "maybuild". No local sound/levelEvent here: the server plays them with a null player (wax sound +
		// levelEvent 3003, HoneycombItem.java :103-104; DyeItem.java :20; GlowInkSacItem.java :18;
		// InkSacItem.java :18), which already reaches this client — predicting would double them.
		const bool bApplicator = Item.EndsWith(TEXT("_dye")) || Item == TEXT("glow_ink_sac") || Item == TEXT("ink_sac") || Item == TEXT("honeycomb"); // the SignApplicator implementors (SignApplicator.java :10-14)
		const bool bHasApp = bApplicator && Props.FindRef(TEXT("maybuild")) == TEXT("true"); // :96-97
		const bool bWaxed = Props.FindRef(TEXT("waxed")) == TEXT("true");
		FMCToolUse R;
		if (bHasApp)
		{
			R.bSuccess = true;
			R.bSwing = true; // :115 SUCCESS — applies (consume/NBT predicted by the caller) or, when waxed /
			                  // the faced side is empty (canApplyToSign, SignApplicator.java :12-14), the server
			                  // falls to useWithoutItem: waxed -> fail sound broadcast (:128-130), empty side -> edit screen
		}
		else if (bWaxed)
		{
			R.bSuccess = true;
			R.bSwing = true; // :115 SUCCESS on a waxed sign with no applicator (server: useWithoutItem fail sound)
		}
		else R.bSuccess = true; // :115 CONSUME: click swallowed, no swing
		return R;
	}

	if (!Target) return FMCToolUse();

	if (Item == TEXT("honeycomb"))
	{
		// HoneycombItem.useOn (HoneycombItem.java :68-93): wax if the block is in WAXABLES, shrink 1 (:79),
		// setBlock flag 11 (:80), levelEvent 3003 (:82), sound HONEYCOMB_WAX_ON (:83), SUCCESS (:91) -> swing.
		// A double chest also fires the event at the connected half and the sound again at pos (:84-89).
		FMCToolUse R;
		if (const FString* Waxed = WaxTable().Find(Block))
		{
			R.bSuccess = true;
			R.bSwing = true;
			R.NewBlock = *Waxed;
			R.Sound = SndWaxOn;
			R.LevelEvent = 3003;
			R.bChestHalf = R.bHalfSound = true;
		}
		return R;
	}

	if (Item == TEXT("flint_and_steel") || Item == TEXT("fire_charge"))
	{
		// FlintAndSteelItem.useOn (FlintAndSteelItem.java :26-61) / FireChargeItem.useOn (FireChargeItem.java :29-55):
		// light an unlit campfire/candle/candle cake in place (LIT=true, FlintAndSteelItem.java :53 / FireChargeItem.java :44), else fire at
		// pos.relative(Face) when it can stand there, else FAIL (FlintAndSteelItem.java :46, FireChargeItem.java :53). The sound comes from the
		// server (level.playSound(null, ..)). Fire charge: shrink(1) on success, on the client too (:50).
		FMCToolUse R; const FIntVector Rel = Target->Pos + FIntVector((Target->Face == 5) - (Target->Face == 4), (Target->Face == 1) - (Target->Face == 0), (Target->Face == 3) - (Target->Face == 2));
		if (CanLight(Block, Props))
			R.KeepProps.Add(TEXT("lit"), TEXT("true"));
		else if (MCBlockRules::FireFits(*Target->World, Rel, Target->bPortalDimension))
			R.RelState = MCBlockRules::Fire(*Target->World, Rel);
		else { R.bFail = true; return R; }
		R.bSuccess = true;
		R.bSwing = true;
		return R;
	}

	if (Item == TEXT("shears"))
	{
		// ShearsItem.useOn (ShearsItem.java :62-85): GrowingPlantHeadBlock below max age -> set to max-age state
		// (:66, :74-75), sound GROWING_PLANT_CROP (:73), 1 durability (:78), SUCCESS (:81) -> swing. Any other
		// block -> super.useOn -> Item has no BLOCK_TRANSFORMER -> PASS (ShearsItem.java :83, Item.java :192-196).
		FMCToolUse R;
		if (IsShearsPlantHead(Block))
		{
			const FString* Age = Props.Find(TEXT("age"));
			if (!Age || FCString::Atoi(**Age) < 25) // GrowingPlantHeadBlock.MAX_AGE = 25 (:20)
			{
				R.bSuccess = true;
				R.bSwing = true;
				R.NewBlock = Block; // same block, getMaxAgeState (ShearsItem.java :74)
				R.KeepProps.Add(TEXT("age"), TEXT("25"));
				R.Sound = SndCropGrow;
			}
		}
		return R;
	}

	if (Item == TEXT("bone_meal"))
	{
		// BoneMealItem.useOn (BoneMealItem.java :36-63): a target that can grow -> SUCCESS, or a sturdy clicked face with full water
		// in front of it -> SUCCESS. Growth, shrink and levelEvent 1505 (which is sent to everybody) are the server's.
		static const int32 D[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; const int32* S = D[FMath::Clamp(Target->Face, 0, 5)];
		FMCToolUse R; R.bSuccess = MCBlockRules::Bonemeal(*Target->World, Target->Pos) || (MCBlockRules::Sturdy(Target->World->At(Target->Pos), Target->Face) && MCBlockRules::FullWater(*Target->World, Target->Pos + FIntVector(S[0], S[1], S[2])));
		R.bSwing = R.bSuccess; return R;
	}

	if (Item == TEXT("ender_eye"))
	{
		// EnderEyeItem.useOn (EnderEyeItem.java :36-70): empty end_portal_frame only (:40-42); client-side
		// returns SUCCESS immediately (:44-46) -> swing. The eye in the frame, the shrink, levelEvent 1503 and the portal are the server's.
		FMCToolUse R;
		if (Block == TEXT("end_portal_frame") && Props.FindRef(TEXT("eye")) != TEXT("true"))
		{
			R.bSuccess = true;
			R.bSwing = true;
		}
		return R;
	}

	if (Item.EndsWith(TEXT("_spawn_egg")))
	{
		// SpawnEggItem.useOn (SpawnEggItem.java :42-49): the client returns SUCCESS at once (:48-49) -> swing;
		// the spawn and the consume are server-only (:51-83). A null/uncannable type would FAIL (:46-47) — the
		// egg's entity type is not readable here, assume spawnable. No sound, no local block change.
		FMCToolUse R;
		R.bSuccess = true;
		R.bSwing = true;
		return R;
	}

	if (Item == TEXT("map") || Item == TEXT("filled_map")) // both ids are MapItem (MCItemProps.generated.inl :1268, :1413)
	{
		// MapItem.useOn (MapItem.java :338-352): on BlockTags.BANNERS (banner / wall_banner — the project's
		// "<color>_banner" and "<color>_wall_banner", MCSpecialBlocks.cpp :302-306) the client returns SUCCESS
		// at once (:341-346 skips the saved-data toggle on the client, :348) -> swing, no consume, no local
		// block change. Server-side toggleBanner (:343) may FAIL — not predictable here.
		FMCToolUse R;
		if (Block.EndsWith(TEXT("_banner")))
		{
			R.bSuccess = true;
			R.bSwing = true;
		}
		return R; // else super.useOn (MapItem.java :350): Item.java :192-196 default PASS
	}

	return FMCToolUse(); // unknown item: Item.useOn default PASS
}