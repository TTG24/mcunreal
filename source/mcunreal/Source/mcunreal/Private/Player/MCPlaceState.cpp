#include "Player/MCPlaceState.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCModelRuntime.h"
#include "Gui/MCHud.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCMenuRules.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "Player/MCActions.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"

namespace
{
	enum : int32 { PDown, PUp, PNorth, PSouth, PWest, PEast };
	constexpr uint32 PNone = MAX_uint32; // getStateForPlacement == null
	const FIntVector GPlStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	const TCHAR* const GPlDir[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") };
	const int32 GPlHor[4] = { PNorth, PEast, PSouth, PWest }; // Direction.Plane.HORIZONTAL
	int32 PlCw(int32 D) { static const int32 T[6] = { PDown, PUp, PEast, PWest, PNorth, PSouth }; return T[D]; }
	int32 PlCcw(int32 D) { static const int32 T[6] = { PDown, PUp, PWest, PEast, PSouth, PNorth }; return T[D]; }
	int32 PlAxis(int32 D) { return D >> 1; } // 0 y, 1 z, 2 x

	// ---- the blocks: which class, which properties, the default state ----
	enum class EPl : uint8 { Plain, Bed, Crystal, WallSkull, BambooSapling, Bamboo, Banner, WallOnSolid, CoralPlant, WallSturdy, Fire, Plate, Rail, Torch, Bell, BigDripleaf, Cactus, CactusFlower, Cake, Campfire, Candle, Carpet,
		HangingSign, WallHangingSign, Chest, CopperChest, ChorusFlower, ChorusPlant, Cocoa, Powder, Conduit, Crafter, Heart, Crop, Diode, Door, DoublePlant, EndRod, FaceAttached, Grindstone, Farmland, Path, Fence, Gate, Segment, Frogspawn,
		LilyPad, GrowHead, GrowBody, HangingMoss, HugeMushroom, Speleothem, Bars, Jigsaw, Jukebox, Ladder, Lantern, Leaves, Propagule, MossyCarpet, Multiface, Mushroom, Note, PitcherCrop, Potent, Powered, Wire, Scaffolding, SeaPickle, Seagrass,
		Slab, SmallDripleaf, Snow, Snowy, SporeBlossom, Stairs, SugarCane, Trapdoor, Tripwire, TurtleEgg, Vine, Wall, Veg, AttachedStem, Sign, Skull, PistonHead };
	enum class EPlFace : uint8 { Keep, Hor, HorOpp, HorCw, Look, LookOpp, Click, ClickOpp }; // what "facing" becomes: getHorizontalDirection, getNearestLookingDirection, getClickedFace
	enum : uint8 { PF_NeverConducts = 1, PF_Conducts = 2, PF_Signal = 4, PF_NoAttach = 8 }; // isRedstoneConductor when it is not the full shape, isSignalSource, Block.isExceptionForConnection

	struct FPlProp { FString Key; uint32 Stride = 1; TArray<FString> Values; };
	struct FPlBlock { FString Name, Tag; uint32 First = 0, Num = 0, Def = 0; EPl Kind = EPl::Plain; EPlFace Face = EPlFace::Keep; uint8 Flags = 0, Instrument = 0; TArray<FPlProp> Props; };
	const TCHAR* const GPlInstruments[] = { TEXT("harp"), TEXT("basedrum"), TEXT("bass"), TEXT("snare"), TEXT("hat"), TEXT("guitar"), TEXT("bell"), TEXT("iron_xylophone"), TEXT("flute"), TEXT("cow_bell"), TEXT("pling"), TEXT("didgeridoo"), TEXT("bit"),
		TEXT("skeleton"), TEXT("wither_skeleton"), TEXT("zombie"), TEXT("custom_head"), TEXT("creeper"), TEXT("dragon"), TEXT("piglin"), TEXT("banjo"), TEXT("chime"), TEXT("xylophone"), TEXT("trumpet"), TEXT("trumpet_exposed"), TEXT("trumpet_weathered"), TEXT("trumpet_oxidized") };
	bool PlHeadSound(uint8 I) { return I >= 13 && I <= 19; } // NoteBlockInstrument.worksAboveNoteBlock: the mob heads

	struct FPlTable
	{
		TArray<FPlBlock> Blocks; TArray<uint16> Of; TMap<FString, int32> ByName;

		static FString DefaultOf(const FString& N, const FString& Key, const TArray<FString>& V) // the values that Java's constructors register as default
		{
			if (V.Contains(TEXT("false")))
			{
				const bool bHuge = N.EndsWith(TEXT("_mushroom_block")) || N == TEXT("mushroom_stem");
				const bool bOn = bHuge || (Key == TEXT("waterlogged") && (N.Contains(TEXT("_coral")) || N == TEXT("sea_pickle") || N == TEXT("conduit"))) || (Key == TEXT("lit") && (N.StartsWith(TEXT("redstone_")) && N.EndsWith(TEXT("torch")) || N.EndsWith(TEXT("campfire"))))
					|| (Key == TEXT("up") && N.EndsWith(TEXT("_wall"))) || Key == TEXT("enabled") || Key == TEXT("drag") || Key == TEXT("tip") || (Key == TEXT("bottom") && N == TEXT("pale_moss_carpet"));
				return bOn ? TEXT("true") : TEXT("false");
			}
			if (Key == TEXT("facing") && V.Contains(TEXT("up")))
			{
				if (N == TEXT("observer")) return TEXT("south"); if (N == TEXT("end_rod") || N.EndsWith(TEXT("shulker_box")) || N.StartsWith(TEXT("amethyst_")) || N.EndsWith(TEXT("_bud")) || N == TEXT("ice_crystal") || N.EndsWith(TEXT("lightning_rod"))) return TEXT("up");
			}
			if (Key == TEXT("facing") && N == TEXT("hopper")) return TEXT("down"); if (Key == TEXT("level") && N == TEXT("light")) return TEXT("15"); if (Key == TEXT("distance")) return V.Last(); if (Key == TEXT("rotation")) return N.EndsWith(TEXT("_skull")) || N.EndsWith(TEXT("_head")) ? TEXT("0") : TEXT("8");
			for (const TCHAR* W : { TEXT("y"), TEXT("lower"), TEXT("bottom"), TEXT("foot"), TEXT("none"), TEXT("tip"), TEXT("north_up"), TEXT("wall"), TEXT("load"), TEXT("north") }) if (V.Contains(W)) return W;
			return V[0];
		}
		void Build()
		{
			const TArray<FMCBlockState>& S = GMCBlockRegistry.States; Of.SetNumUninitialized(S.Num());
			for (int32 i = 0; i < S.Num(); ++i)
			{
				if (!i || S[i].BlockIdx != S[i - 1].BlockIdx) { FPlBlock& B = Blocks.AddDefaulted_GetRef(); B.Name = S[i].Name; B.First = i; ByName.Add(B.Name, Blocks.Num() - 1); }
				Of[i] = uint16(Blocks.Num() - 1); ++Blocks.Last().Num;
			}
			for (FPlBlock& B : Blocks) // the states of a block are all combinations of its properties, the last one running fastest
			{
				B.Def = B.First;
				for (const TPair<FString, FString>& P : S[B.First].Props)
				{
					FPlProp& Q = B.Props.AddDefaulted_GetRef(); Q.Key = P.Key;
					for (uint32 i = 0; i < B.Num; i += Q.Stride) { const FString& V = S[B.First + i].Props.FindChecked(P.Key); if (Q.Values.Contains(V)) { if (Q.Values.Num() > 1) break; continue; } if (Q.Values.Num() == 1) Q.Stride = i; Q.Values.Add(V); }
					B.Def += Q.Stride * FMath::Max(0, Q.Values.IndexOfByKey(DefaultOf(B.Name, P.Key, Q.Values)));
				}
			}
			Classes();
			// BlockState.instrument(), a letter per block in the order of the registry ("a" harp, "b" basedrum ... as GPlInstruments), with the number of blocks before it; only good for the registry it was made from
			static const char* const Runs = "a7b4ab13c10ab2a5d7b11ca31c16ae2ba4bc32a48f18aghba15c2b4a2b2ca2bac2ab12c2ab37caba11c2b12aia2cbja2b4ak5a16e11c4bab6a3c18ael8ac3b2a9bab6a2b4a4b2am3cae2b44anaoapaqarasat4ac3acaba4ba17b16e8c4a9beu16a2b6v6a32c4b12c17b30c3a5b9avbabwab17a64b16d6a15b5a5b5a5b7ae6a40ba2c2b2ca2cb11a2ca4cb4a4cb7a14c2a6c4aca2c4a2b5a15ba4b35av5a54be8axyz{xyz{2bxyz{xyz{xyz{xyz{xyz{xyz{xyz{xyz{56abv2b16a20ba4b6ab2a2bd8a";
			if (Blocks.Num() == 1311) { int32 At = 0, N = 0; for (const char* C = Runs; *C; ++C) if (*C >= '0' && *C <= '9') N = N * 10 + (*C - '0'); else { for (N = FMath::Max(N, 1); N > 0 && At < Blocks.Num(); --N) Blocks[At++].Instrument = uint8(*C - 'a'); N = 0; } }
		}
		void Classes() // the Java class of each block, by its name
		{
			const auto Each = [this](const TCHAR* Names, TFunctionRef<void(FPlBlock&)> F) { TArray<FString> A; FString(Names).ParseIntoArray(A, TEXT(" ")); for (const FString& N : A) if (N[0] == '*') { for (FPlBlock& B : Blocks) if (B.Name.EndsWith(N.Mid(1), ESearchCase::CaseSensitive) && !B.Name.StartsWith(TEXT("potted_"))) F(B); } else if (const int32* I = ByName.Find(N)) F(Blocks[*I]); }; // "*_slab" = every name with that ending
			const auto Kind = [&](EPl K, const TCHAR* Names, const TCHAR* Tag = TEXT("")) { Each(Names, [&](FPlBlock& B) { B.Kind = K; B.Tag = Tag; }); };
			const auto Face = [&](EPlFace F, const TCHAR* Names) { Each(Names, [&](FPlBlock& B) { B.Face = F; }); };
			const auto Flag = [&](uint8 F, const TCHAR* Names) { Each(Names, [&](FPlBlock& B) { B.Flags |= F; }); };
			// later lines win over earlier ones
			Kind(EPl::Veg, TEXT("*_sapling short_grass fern bush red_shrub dandelion golden_dandelion torchflower poppy blue_orchid allium azure_bluet *_tulip oxeye_daisy cornflower lily_of_the_valley open_eyeblossom closed_eyeblossom firefly_bush sweet_berry_bush"), TEXT("supports_vegetation"));
			Kind(EPl::Veg, TEXT("dead_bush short_dry_grass tall_dry_grass"), TEXT("supports_dry_vegetation")); Kind(EPl::Veg, TEXT("azalea flowering_azalea"), TEXT("supports_azalea")); Kind(EPl::Veg, TEXT("wither_rose"), TEXT("supports_wither_rose")); Kind(EPl::Veg, TEXT("nether_wart"), TEXT("supports_nether_wart"));
			Kind(EPl::Veg, TEXT("warped_fungus"), TEXT("supports_warped_fungus")); Kind(EPl::Veg, TEXT("crimson_fungus"), TEXT("supports_crimson_fungus")); Kind(EPl::Veg, TEXT("warped_roots"), TEXT("supports_warped_roots")); Kind(EPl::Veg, TEXT("crimson_roots"), TEXT("supports_crimson_roots"));
			Kind(EPl::Veg, TEXT("nether_sprouts"), TEXT("supports_nether_sprouts")); Kind(EPl::Veg, TEXT("pumpkin_stem"), TEXT("supports_pumpkin_stem")); Kind(EPl::Veg, TEXT("melon_stem"), TEXT("supports_melon_stem"));
			Kind(EPl::Crop, TEXT("wheat carrots potatoes beetroots torchflower_crop")); Kind(EPl::PitcherCrop, TEXT("pitcher_crop")); Kind(EPl::Mushroom, TEXT("brown_mushroom red_mushroom")); Kind(EPl::CactusFlower, TEXT("cactus_flower")); Kind(EPl::AttachedStem, TEXT("attached_pumpkin_stem attached_melon_stem"));
			Kind(EPl::DoublePlant, TEXT("sunflower lilac rose_bush peony tall_grass large_fern pitcher_plant"), TEXT("supports_vegetation")); Kind(EPl::SmallDripleaf, TEXT("small_dripleaf")); Kind(EPl::LilyPad, TEXT("lily_pad")); Kind(EPl::Frogspawn, TEXT("frogspawn")); Kind(EPl::Seagrass, TEXT("seagrass"));
			Kind(EPl::SeaPickle, TEXT("sea_pickle")); Kind(EPl::Segment, TEXT("pink_petals wildflowers"), TEXT("supports_vegetation")); Kind(EPl::Segment, TEXT("leaf_litter")); Kind(EPl::Propagule, TEXT("mangrove_propagule")); Kind(EPl::BambooSapling, TEXT("bamboo_sapling")); Kind(EPl::Bamboo, TEXT("bamboo"));
			Kind(EPl::GrowHead, TEXT("kelp weeping_vines twisting_vines cave_vines")); Kind(EPl::GrowBody, TEXT("kelp_plant weeping_vines_plant twisting_vines_plant cave_vines_plant")); Kind(EPl::BigDripleaf, TEXT("big_dripleaf")); Kind(EPl::SugarCane, TEXT("sugar_cane")); Kind(EPl::Cactus, TEXT("cactus"));
			Kind(EPl::ChorusFlower, TEXT("chorus_flower")); Kind(EPl::ChorusPlant, TEXT("chorus_plant")); Kind(EPl::Cocoa, TEXT("cocoa")); Kind(EPl::SporeBlossom, TEXT("spore_blossom")); Kind(EPl::HangingMoss, TEXT("pale_hanging_moss")); Kind(EPl::Vine, TEXT("vine")); Kind(EPl::Multiface, TEXT("glow_lichen resin_clump sculk_vein"));
			Kind(EPl::Carpet, TEXT("*_carpet")); Kind(EPl::MossyCarpet, TEXT("pale_moss_carpet")); Kind(EPl::Leaves, TEXT("*_leaves")); Kind(EPl::HugeMushroom, TEXT("*_mushroom_block mushroom_stem")); Kind(EPl::Snow, TEXT("snow")); Kind(EPl::Snowy, TEXT("grass_block podzol mycelium")); Kind(EPl::Farmland, TEXT("farmland")); Kind(EPl::Path, TEXT("dirt_path"));
			Kind(EPl::CoralPlant, TEXT("*_coral *_coral_fan")); Kind(EPl::WallSturdy, TEXT("*_coral_wall_fan wall_torch *_wall_torch shelf_mushroom tripwire_hook")); Kind(EPl::Conduit, TEXT("conduit")); Kind(EPl::Crystal, TEXT("*_bud amethyst_cluster ice_crystal")); Kind(EPl::Speleothem, TEXT("icicle pointed_dripstone sulfur_spike"));
			Kind(EPl::Bed, TEXT("*_bed")); Kind(EPl::Skull, TEXT("*_skull *_head")); Kind(EPl::WallSkull, TEXT("*_wall_skull *_wall_head")); Kind(EPl::PistonHead, TEXT("piston_head")); Kind(EPl::Banner, TEXT("*_banner")); Kind(EPl::Sign, TEXT("*_sign")); Kind(EPl::WallOnSolid, TEXT("*_wall_banner *_wall_sign"));
			Kind(EPl::HangingSign, TEXT("*_hanging_sign")); Kind(EPl::WallHangingSign, TEXT("*_wall_hanging_sign")); Kind(EPl::Torch, TEXT("torch soul_torch copper_torch redstone_torch")); Kind(EPl::Lantern, TEXT("lantern soul_lantern *copper_lantern")); Kind(EPl::Candle, TEXT("candle *_candle")); Kind(EPl::Campfire, TEXT("campfire soul_campfire"));
			Kind(EPl::Fire, TEXT("fire")); Kind(EPl::Plate, TEXT("*_pressure_plate")); Kind(EPl::Rail, TEXT("rail *_rail")); Kind(EPl::Diode, TEXT("repeater comparator")); Kind(EPl::FaceAttached, TEXT("lever *_button")); Kind(EPl::Grindstone, TEXT("grindstone")); Kind(EPl::Wire, TEXT("redstone_wire")); Kind(EPl::Tripwire, TEXT("tripwire"));
			Kind(EPl::Powered, TEXT("redstone_lamp *_shelf")); Kind(EPl::Crafter, TEXT("crafter")); Kind(EPl::Jigsaw, TEXT("jigsaw")); Kind(EPl::Jukebox, TEXT("jukebox")); Kind(EPl::Note, TEXT("note_block")); Kind(EPl::Heart, TEXT("creaking_heart")); Kind(EPl::Potent, TEXT("potent_sulfur")); Kind(EPl::EndRod, TEXT("end_rod")); Kind(EPl::Bell, TEXT("bell"));
			Kind(EPl::Chest, TEXT("chest trapped_chest")); Kind(EPl::CopperChest, TEXT("*copper_chest")); Kind(EPl::Door, TEXT("*_door")); Kind(EPl::Trapdoor, TEXT("*_trapdoor")); Kind(EPl::Fence, TEXT("*_fence")); Kind(EPl::Gate, TEXT("*_fence_gate")); Kind(EPl::Wall, TEXT("*_wall")); Kind(EPl::Bars, TEXT("*_pane *_bars")); Kind(EPl::Stairs, TEXT("*_stairs"));
			Kind(EPl::Slab, TEXT("*_slab")); Kind(EPl::Ladder, TEXT("ladder")); Kind(EPl::Scaffolding, TEXT("scaffolding")); Kind(EPl::TurtleEgg, TEXT("turtle_egg")); Kind(EPl::Cake, TEXT("cake")); Kind(EPl::Powder, TEXT("*_concrete_powder"));
			Face(EPlFace::HorOpp, TEXT("furnace smoker blast_furnace bee_nest beehive chiseled_bookshelf carved_pumpkin jack_o_lantern *copper_golem_statue repeater comparator dried_ghast end_portal_frame ender_chest *_glazed_terracotta lectern loom *_shelf stonecutter vault small_dripleaf big_dripleaf pink_petals wildflowers leaf_litter"));
			Face(EPlFace::Hor, TEXT("calibrated_sculk_sensor campfire soul_campfire decorated_pot *_door *_fence_gate *_stairs *_bed")); Face(EPlFace::HorCw, TEXT("anvil chipped_anvil damaged_anvil")); Face(EPlFace::Look, TEXT("observer")); Face(EPlFace::LookOpp, TEXT("barrel command_block repeating_command_block chain_command_block dispenser dropper piston sticky_piston"));
			Face(EPlFace::Click, TEXT("shulker_box *_shulker_box *lightning_rod *_bud amethyst_cluster ice_crystal end_rod")); Face(EPlFace::ClickOpp, TEXT("hopper"));
			Flag(PF_NeverConducts, TEXT("*_leaves glass sticky_piston piston tnt ice glowstone *_stained_glass beacon redstone_block sea_lantern chorus_flower frosted_ice brittle_ice observer tinted_glass *copper_grate *copper_bulb")); Flag(PF_Conducts, TEXT("soul_sand mud")); // Properties.isRedstoneConductor in Blocks.java
			Flag(PF_Signal, TEXT("detector_rail redstone_wire lever *_pressure_plate redstone_torch redstone_wall_torch *_button jukebox repeater comparator tripwire_hook trapped_chest daylight_detector redstone_block observer lectern target sculk_sensor calibrated_sculk_sensor *lightning_rod"));
			Flag(PF_NoAttach, TEXT("*_leaves barrier carved_pumpkin jack_o_lantern melon pumpkin shulker_box *_shulker_box"));
		}
	};
	const FPlTable& PlTable() { static FPlTable T; if (!T.Blocks.Num() && GMCBlockRegistry.States.Num()) T.Build(); return T; }

	int32 PlIdx(uint32 S) { const FPlTable& T = PlTable(); return T.Of.IsValidIndex((int32)S) ? T.Of[S] : 0; }
	const FPlBlock& PlB(uint32 S) { return PlTable().Blocks[PlIdx(S)]; }
	EPl PlKind(uint32 S) { return PlB(S).Kind; }
	bool PlIs(uint32 S, const TCHAR* Name) { return PlB(S).Name == Name; }
	uint32 PlDef(const TCHAR* Name) { const int32* I = PlTable().ByName.Find(Name); return I ? PlTable().Blocks[*I].Def : 0; }
	const FPlProp* PlProp(const FPlBlock& B, const TCHAR* Key) { return B.Props.FindByPredicate([Key](const FPlProp& P) { return P.Key == Key; }); }
	bool PlHas(uint32 S, const TCHAR* Key) { return PlProp(PlB(S), Key) != nullptr; }
	const FString& PlGet(uint32 S, const TCHAR* Key) { static const FString None; const FPlBlock& B = PlB(S); const FPlProp* P = PlProp(B, Key); return P ? P->Values[(S - B.First) / P->Stride % P->Values.Num()] : None; }
	uint32 PlSet(uint32 S, const TCHAR* Key, const TCHAR* V) // trySetValue
	{
		const FPlBlock& B = PlB(S); const FPlProp* P = PlProp(B, Key); if (!P) return S; const int32 I = P->Values.IndexOfByPredicate([V](const FString& X) { return X == V; });
		return I < 0 ? S : S + (I - int32((S - B.First) / P->Stride % P->Values.Num())) * (int32)P->Stride;
	}
	bool PlOn(uint32 S, const TCHAR* Key) { return PlGet(S, Key) == TEXT("true"); }
	int32 PlNum(uint32 S, const TCHAR* Key) { return FCString::Atoi(*PlGet(S, Key)); }
	int32 PlFacing(uint32 S) { const FString& V = PlGet(S, TEXT("facing")); for (int32 d = 0; d < 6; ++d) if (V == GPlDir[d]) return d; return -1; }
	uint32 PlSetOn(uint32 S, const TCHAR* Key, bool b) { return PlSet(S, Key, b ? TEXT("true") : TEXT("false")); }
	uint32 PlSetNum(uint32 S, const TCHAR* Key, int32 N) { return PlSet(S, Key, *FString::FromInt(N)); }
	uint32 PlTurn(uint32 S, int32 D) { return PlSet(S, TEXT("facing"), GPlDir[D]); }
	uint32 PlLike(uint32 To, uint32 From) { for (const FPlProp& P : PlB(From).Props) To = PlSet(To, *P.Key, *PlGet(From, *P.Key)); return To; } // Block.withPropertiesOf
	bool PlTag(uint32 S, const TCHAR* Tag) { return MCBlockRules::HasTag(S, Tag); }
	bool PlFence(uint32 S, uint32 Self) { return PlTag(S, TEXT("fences")) && PlTag(S, TEXT("wooden_fences")) == PlTag(Self, TEXT("wooden_fences")); } // FenceBlock.isSameFence
	const TCHAR* PlSegment(uint32 S) { return PlHas(S, TEXT("segment_amount")) ? TEXT("segment_amount") : TEXT("flower_amount"); }
	int32 PlWeather(const FString& N) { return N.Contains(TEXT("exposed")) ? 1 : N.Contains(TEXT("weathered")) ? 2 : N.Contains(TEXT("oxidized")) ? 3 : 0; }

	const FMCPhysState& PlPhys(uint32 S) { return FMCPhysicsData::Get().State(S); }
	const FMCVoxelShape& PlShape(uint32 S) { return FMCPhysicsData::Get().Shape(PlPhys(S).Collision); }
	bool PlWater(uint32 S) { return PlPhys(S).Fluid == 1; }                                                            // FluidTags.WATER, flowing too
	bool PlSource(uint32 S) { const FMCPhysState& P = PlPhys(S); return P.Fluid && P.Amount == 8 && !P.Falling; }        // FluidState.isSource
	bool PlFluidTag(uint32 S, const TCHAR* Tag) { return PlPhys(S).Fluid && GMCTags.Has(TEXT("minecraft:fluid"), FString(TEXT("minecraft:")) + Tag, PlPhys(S).Fluid); } // the registry holds empty, water, lava
	bool PlCovers(const FMCVoxelShape& V, int32 Dir, double U0, double T0, double U1, double T1) // VoxelShape.getFaceShape(Dir) covers a rectangle of that side
	{
		if (V.IsEmpty()) return false; const int32 A = Dir < 2 ? 1 : Dir < 4 ? 2 : 0; const TArray<double> &CA = V.C[A], &CU = V.C[A == 0 ? 1 : 0], &CT = V.C[A == 2 ? 1 : 2]; const double At = Dir & 1 ? 0.9999999 : 1.0e-7, E = 1.0e-7;
		int32 Cut = -1; for (int32 i = 0; i + 1 < CA.Num(); ++i) if (CA[i] <= At && At < CA[i + 1]) Cut = i;
		if (Cut < 0 || CU[0] > U0 + E || CU.Last() < U1 - E || CT[0] > T0 + E || CT.Last() < T1 - E) return false;
		for (int32 i = 0; i + 1 < CU.Num(); ++i) for (int32 j = 0; j + 1 < CT.Num(); ++j)
		{
			if (CU[i] > U1 - E || CU[i + 1] < U0 + E || CT[j] > T1 - E || CT[j + 1] < T0 + E) continue;
			int32 I[3]; I[A] = Cut; I[A == 0 ? 1 : 0] = i; I[A == 2 ? 1 : 2] = j; if (!V.IsFull(I[0], I[1], I[2])) return false;
		}
		return true;
	}
	bool PlFaceFull(uint32 S, int32 Dir) { return PlCovers(PlShape(S), Dir, 0, 0, 1, 1); } // Block.isFaceFull of the collision shape
	bool PlFullCube(uint32 S) // isCollisionShapeFullBlock
	{
		const FMCVoxelShape& V = PlShape(S); if (V.IsEmpty()) return false; for (const TArray<double>& C : V.C) if (FMath::Abs(C[0]) > 1.0e-7 || FMath::Abs(C.Last() - 1.0) > 1.0e-7) return false;
		for (int32 i = 0; i + 1 < V.C[0].Num(); ++i) for (int32 j = 0; j + 1 < V.C[1].Num(); ++j) for (int32 k = 0; k + 1 < V.C[2].Num(); ++k) if (!V.IsFull(i, j, k)) return false; return true;
	}
	bool PlConducts(uint32 S) { const uint8 F = PlB(S).Flags; return !(F & PF_NeverConducts) && ((F & PF_Conducts) || PlFullCube(S)); } // isRedstoneConductor

	bool PlTouchesTop(uint32 S) // !getCollisionShape.getFaceShape(UP).isEmpty()
	{
		const FMCVoxelShape& V = PlShape(S); if (V.IsEmpty()) return false; const TArray<double>& Y = V.C[1]; int32 Cut = -1; for (int32 i = 0; i + 1 < Y.Num(); ++i) if (Y[i] <= 0.9999999 && 0.9999999 < Y[i + 1]) Cut = i;
		for (int32 i = 0; Cut >= 0 && i + 1 < V.C[0].Num(); ++i) for (int32 k = 0; k + 1 < V.C[2].Num(); ++k) if (V.IsFull(i, Cut, k)) return true; return false;
	}
	bool PlSolid(uint32 S) // BlockState.isSolid. MCBlockRules::Solid takes the grid of a shape for its bounds, which says yes for these blocks although their shapes are small
	{
		const EPl K = PlKind(S); return K != EPl::Diode && K != EPl::Skull && K != EPl::WallSkull && K != EPl::SeaPickle && K != EPl::Scaffolding && !PlIs(S, TEXT("heavy_core")) && MCBlockRules::Solid(S);
	}

	struct FPlSim // the level with what this placement changed so far
	{
		const FMCPlaceTry& T; FMCRuleWorld W; TArray<FMCPlaced::FChange> Done; bool bCertain = true; int32 Steps = 0;
		int32 ItemBlock = -1; FIntVector Hit, Rel; int32 Face = PUp; FVector Loc; bool bInside = false, bReplace = true; int32 Near[6], Look[6], Hor = PNorth; // BlockPlaceContext

		explicit FPlSim(const FMCPlaceTry& In) : T(In), W(In.World)
		{
			W.State = [this](int32 X, int32 Y, int32 Z) { const FIntVector P(X, Y, Z); for (const FMCPlaced::FChange& C : Done) if (C.Pos == P) return C.State; return T.World.State(X, Y, Z); };
			// Direction.orderedByNearest (:86-115)
			using M = mcm::Mth; const float Rad = (float)(UE_DOUBLE_PI / 180.0), XR = T.Pitch * Rad, YR = -T.Yaw * Rad, PS = M::sin(XR), PC = M::cos(XR), YS = M::sin(YR), YC = M::cos(YR);
			const float XYaw = FMath::Abs(YS), YMag = FMath::Abs(PS), ZYaw = FMath::Abs(YC), XMag = XYaw * PC, ZMag = ZYaw * PC; const int32 X = YS > 0.0f ? PEast : PWest, Y = PS < 0.0f ? PUp : PDown, Z = YC > 0.0f ? PSouth : PNorth;
			const auto Order = [this](int32 A, int32 B, int32 C) { const int32 O[6] = { A, B, C, C ^ 1, B ^ 1, A ^ 1 }; for (int32 i = 0; i < 6; ++i) Near[i] = O[i]; };
			if (XYaw > ZYaw) { if (YMag > XMag) Order(Y, X, Z); else if (ZMag > YMag) Order(X, Z, Y); else Order(X, Y, Z); } else if (YMag > ZMag) Order(Y, Z, X); else if (XMag > YMag) Order(Z, X, Y); else Order(Z, Y, X);
			Hor = FromYaw(T.Yaw); // Player.getDirection
		}
		static int32 FromYaw(float Yaw) { static const int32 D[4] = { PSouth, PWest, PNorth, PEast }; return D[FMath::FloorToInt32(Yaw / 90.0 + 0.5) & 3]; } // Direction.fromYRot
		static int32 Segment16(float Deg) { return FMath::FloorToInt32((double)(Deg * (16.0f / 360.0f)) + 0.5) & 15; }                                      // RotationSegment.convertToSegment
		void Context(const FIntVector& Pos, int32 InFace, const FVector& At, bool bIn)
		{
			Hit = Pos; Face = InFace; Loc = At; bInside = bIn; Rel = Pos + GPlStep[Face]; bReplace = true; bReplace = CanReplace(W.At(Hit));
			for (int32 i = 0; i < 6; ++i) Look[i] = Near[i]; if (bReplace) return; // getNearestLookingDirections (:75-94): the clicked block first
			int32 I = 0; while (Look[I] != (Face ^ 1)) ++I; for (; I > 0; --I) Look[I] = Look[I - 1]; Look[0] = Face ^ 1;
		}
		FIntVector Pos() const { return bReplace ? Hit : Rel; } // getClickedPos
		uint32 At(const FIntVector& P) const { return W.At(P); }
		uint32 At(const FIntVector& P, int32 D) const { return W.At(P + GPlStep[D]); }
		bool IsItem(uint32 S) const { return PlIdx(S) == ItemBlock; } // the item in the hand is the one of this block
		bool Upper(double Y) const { return Loc.Y - Y > 0.5; }
		bool Sturdy(const FIntVector& P, int32 D) const { return MCBlockRules::Sturdy(At(P), D); }             // isFaceSturdy
		bool Behind(const FIntVector& P, int32 Facing) const { return Sturdy(P + GPlStep[Facing ^ 1], Facing); } // the block at the back has a full side
		static bool CoversAt(const FMCVoxelShape& V, uint32 S, uint32 Flag, const FIntVector& P, int32 Dir, double U0, double T0, double U1, double T1) // the same of the block at P, whose shape may stand aside (bamboo, dripstone: BlockState.getOffset)
		{
			const FVector O = PlPhys(S).Has(Flag) ? FMCPhysicsData::ShapeOffset(PlPhys(S), P.X, P.Z) : FVector::ZeroVector; return PlCovers(V, Dir, U0 - O.X, T0 - O.Z, U1 - O.X, T1 - O.Z); // Dir up or down
		}
		bool Center(const FIntVector& P, int32 Dir, const TCHAR* Other) const // canSupportCenter of the block at P; MCBlockRules knows it through a block that needs it, but not the offset
		{
			const uint32 S = At(P); if (PlPhys(S).Has(MCPHYS_COLLISION_OFFSET) && !(Dir == PDown && PlTag(S, TEXT("unstable_bottom_center")))) return CoversAt(PlShape(S), S, MCPHYS_COLLISION_OFFSET, P, Dir, 0.4375, 0.4375, 0.5625, 0.5625);
			return MCBlockRules::Survives(W, PlSetOn(PlDef(Other), TEXT("hanging"), Dir == PDown), P + GPlStep[Dir]);
		}
		bool CenterBelow(const FIntVector& P) const { return Center(P + GPlStep[PDown], PUp, TEXT("candle")); }
		bool CenterAbove(const FIntVector& P) const { return Center(P + GPlStep[PUp], PDown, TEXT("lantern")); }
		bool RigidBelow(const FIntVector& P) const { static const uint32 S = PlDef(TEXT("rail")); return MCBlockRules::Survives(W, S, P); }                                    // canSupportRigidBlock(below)
		static bool AttachTo(uint32 S, int32 D) { return MCBlockRules::Sturdy(S, D ^ 1) || PlFaceFull(S, D ^ 1); }                                                                // MultifaceBlock.canAttachTo; S lies at D
		bool Attach(const FIntVector& P, int32 D) const { return AttachTo(At(P, D), D); }

		bool CanReplace(uint32 S) const // BlockState.canBeReplaced(context)
		{
			const auto Base = [&] { return (MCBlockRules::Air(S) || MCAmbientParticles::IsReplaceable(S)) && !IsItem(S); }; const auto More = [&](const TCHAR* Key) { return !T.bSneaking && IsItem(S) && PlNum(S, Key) < 4; };
			switch (PlKind(S))
			{
			case EPl::Candle: return More(TEXT("candles")) || Base();
			case EPl::SeaPickle: return More(TEXT("pickles")) || Base();
			case EPl::TurtleEgg: return More(TEXT("eggs")) || Base();
			case EPl::Segment: return More(PlSegment(S)) || Base();
			case EPl::Multiface: { if (!IsItem(S)) return true; for (const TCHAR* D : GPlDir) if (!PlOn(S, D)) return true; return false; }
			case EPl::Scaffolding: return IsItem(S);
			case EPl::PitcherCrop: return false;
			case EPl::Snow: { const int32 L = PlNum(S, TEXT("layers")); return !IsItem(S) || L >= 8 ? L == 1 : !bReplace || Face == PUp; } // SnowLayerBlock (:114-121)
			case EPl::Slab: // SlabBlock (:76-90)
			{
				const FString& Ty = PlGet(S, TEXT("type")); if (Ty == TEXT("double") || !IsItem(S)) return false; if (!bReplace) return true; const bool bUp = Upper(Pos().Y);
				return Ty == TEXT("bottom") ? Face == PUp || (bUp && Face > PUp) : Face == PDown || (!bUp && Face > PUp);
			}
			case EPl::Vine: { const uint32 C = At(Pos()); return PlKind(C) == EPl::Vine ? VineFaces(C) < 5 : Base(); } // whatever is in the hand (VineBlock :274-277)
			default: return Base();
			}
		}

		// ---- redstone as the client sees it (SignalGetter) ----
		int32 Own(uint32 S) // getOwnSignal
		{
			const FPlBlock& B = PlB(S); if (!(B.Flags & PF_Signal)) return 0; if (B.Name == TEXT("redstone_block")) return 15; if (B.Name.StartsWith(TEXT("redstone_")) && B.Name.EndsWith(TEXT("torch"))) return PlOn(S, TEXT("lit")) ? 15 : 0;
			if (B.Name == TEXT("comparator") || B.Name == TEXT("jukebox")) { if (PlOn(S, TEXT("powered")) || PlOn(S, TEXT("has_record"))) bCertain = false; return 0; } // the strength is in the block entity, which only the server fills
			return PlHas(S, TEXT("power")) ? PlNum(S, TEXT("power")) : PlOn(S, TEXT("powered")) ? 15 : 0;
		}
		int32 Signal(uint32 S, const FIntVector& P, int32 D)
		{
			const FPlBlock& B = PlB(S); if (!(B.Flags & PF_Signal)) return 0;
			if (B.Kind == EPl::Wire) { const int32 N = D == PDown ? 0 : Own(S); return N == 0 || D == PUp || PlGet(WireState(S, P), GPlDir[D ^ 1]) != TEXT("none") ? N : 0; }
			if (B.Kind == EPl::Diode || B.Name == TEXT("observer")) return PlFacing(S) == D ? Own(S) : 0;
			if (B.Name == TEXT("redstone_torch")) return D != PUp ? Own(S) : 0;
			if (B.Name == TEXT("redstone_wall_torch") || B.Name == TEXT("calibrated_sculk_sensor")) return PlFacing(S) != D ? Own(S) : 0;
			return Own(S);
		}
		int32 Direct(uint32 S, const FIntVector& P, int32 D)
		{
			const FPlBlock& B = PlB(S); if (!(B.Flags & PF_Signal)) return 0; const FString& N = B.Name;
			if (B.Kind == EPl::Wire || B.Kind == EPl::Diode || N == TEXT("observer")) return Signal(S, P, D);
			if (B.Kind == EPl::FaceAttached) return PlOn(S, TEXT("powered")) && Connected(S) == D ? 15 : 0;
			if (N == TEXT("tripwire_hook") || N.EndsWith(TEXT("lightning_rod"))) return PlFacing(S) == D ? Own(S) : 0;
			if (N == TEXT("redstone_torch") || N == TEXT("redstone_wall_torch")) return D == PDown ? Signal(S, P, D) : 0;
			return D == PUp && (B.Kind == EPl::Plate || N == TEXT("lectern") || N == TEXT("detector_rail") || N.EndsWith(TEXT("sculk_sensor"))) ? Signal(S, P, D) : 0;
		}
		int32 SignalAt(const FIntVector& P, int32 D) { const uint32 S = At(P); int32 N = Signal(S, P, D); if (PlConducts(S)) for (int32 d = 0; d < 6; ++d) N = FMath::Max(N, Direct(At(P, d), P + GPlStep[d], d)); return N; }
		bool Powered(const FIntVector& P) { for (int32 d = 0; d < 6; ++d) if (SignalAt(P + GPlStep[d], d) > 0) return true; return false; } // hasNeighborSignal
		static bool WireLikes(uint32 S, int32 D) // shouldRedstoneWireConnectTo; D -1 = null
		{
			const FPlBlock& B = PlB(S); if (B.Kind == EPl::Wire) return true; if (B.Name == TEXT("repeater")) return D >= 0 && PlAxis(PlFacing(S)) == PlAxis(D); if (B.Name == TEXT("observer")) return D == PlFacing(S); return D >= 0 && (B.Flags & PF_Signal);
		}
		bool WireStands(uint32 Below) const { return MCBlockRules::Sturdy(Below, PUp) || PlIs(Below, TEXT("hopper")); }
		const TCHAR* WireSide(const FIntVector& P, int32 D) const // getConnectingSide (:227-245)
		{
			const FIntVector R = P + GPlStep[D]; const uint32 S = At(R);
			if (!PlConducts(At(P, PUp)) && (PlKind(S) == EPl::Trapdoor || WireStands(S)) && WireLikes(At(R, PUp), -1)) return MCBlockRules::Sturdy(S, D ^ 1) ? TEXT("up") : TEXT("side");
			return !WireLikes(S, D) && (PlConducts(S) || !WireLikes(At(R, PDown), -1)) ? TEXT("none") : TEXT("side");
		}
		static bool WireHas(uint32 S, int32 D) { return PlGet(S, GPlDir[D]) != TEXT("none"); }
		uint32 WireState(uint32 S, const FIntVector& P) const // getConnectionState (:114-144)
		{
			const auto Dot = [](uint32 X) { for (int32 d : GPlHor) if (WireHas(X, d)) return false; return true; };
			const bool bWasDot = Dot(S); S = PlSet(PlB(S).Def, TEXT("power"), *PlGet(S, TEXT("power"))); for (int32 d : GPlHor) S = PlSet(S, GPlDir[d], WireSide(P, d)); if (bWasDot && Dot(S)) return S;
			const bool N = WireHas(S, PNorth), So = WireHas(S, PSouth), E = WireHas(S, PEast), We = WireHas(S, PWest);
			if (!N && !So) { if (!We) S = PlSet(S, TEXT("west"), TEXT("side")); if (!E) S = PlSet(S, TEXT("east"), TEXT("side")); }
			if (!E && !We) { if (!N) S = PlSet(S, TEXT("north"), TEXT("side")); if (!So) S = PlSet(S, TEXT("south"), TEXT("side")); }
			return S;
		}

		// ---- what the blocks look at around them ----
		static int32 Connected(uint32 S) // getConnectedDirection of FaceAttachedHorizontalDirectionalBlock and BellBlock
		{
			if (PlKind(S) == EPl::Bell) { const FString& A = PlGet(S, TEXT("attachment")); return A == TEXT("floor") ? PUp : A == TEXT("ceiling") ? PDown : PlFacing(S) ^ 1; }
			const FString& F = PlGet(S, TEXT("face")); return F == TEXT("floor") ? PUp : F == TEXT("ceiling") ? PDown : PlFacing(S);
		}
		static bool GateFits(uint32 S, int32 D) { return PlKind(S) == EPl::Gate && PlAxis(PlFacing(S)) == PlAxis(PlCw(D)); } // FenceGateBlock.connectsToDirection
		static bool Solid(uint32 S, int32 D) { return !(PlB(S).Flags & PF_NoAttach) && MCBlockRules::Sturdy(S, D); }          // !isExceptionForConnection && faceSolid
		static bool Joins(uint32 Self, uint32 S, int32 D) // connectsTo / attachsTo of fences, panes and walls; S lies at D
		{
			const int32 O = D ^ 1; switch (PlKind(Self))
			{
			case EPl::Fence: return Solid(S, O) || PlFence(S, Self) || GateFits(S, O);
			case EPl::Bars: return Solid(S, O) || PlKind(S) == EPl::Bars || PlTag(S, TEXT("walls"));
			default: return PlTag(S, TEXT("walls")) || Solid(S, O) || PlKind(S) == EPl::Bars || GateFits(S, O);
			}
		}
		uint32 WallState(uint32 S, const FIntVector& P, uint32 Top, const bool (&Side)[6]) const // WallBlock.updateShape (:186-229)
		{
			const bool bLook = PlTag(Top, TEXT("wall_side_shape_override")); const FMCVoxelShape& V = bLook ? FMCPhysicsData::Get().Outline(Top) : PlShape(Top); const uint32 Fl = bLook ? MCPHYS_OUTLINE_OFFSET : MCPHYS_COLLISION_OFFSET; const double A = 0.4375, B = 0.5625; const double Test[6][4] = { {}, {}, { A, 0, B, B }, { A, A, B, 1 }, { 0, A, B, B }, { A, A, 1, B } };
			int32 Is[6] = {}; for (int32 d : GPlHor) { Is[d] = !Side[d] ? 0 : CoversAt(V, Top, Fl, P + GPlStep[PUp], PDown, Test[d][0], Test[d][1], Test[d][2], Test[d][3]) ? 2 : 1; S = PlSet(S, GPlDir[d], Is[d] == 0 ? TEXT("none") : Is[d] == 1 ? TEXT("low") : TEXT("tall")); }
			bool bPost = PlKind(Top) == EPl::Wall && PlOn(Top, TEXT("up")); // shouldRaisePost
			if (!bPost) bPost = (!Is[PNorth] && !Is[PSouth] && !Is[PWest] && !Is[PEast]) || !Is[PNorth] != !Is[PSouth] || !Is[PWest] != !Is[PEast];
			if (!bPost) bPost = !((Is[PNorth] == 2 && Is[PSouth] == 2) || (Is[PEast] == 2 && Is[PWest] == 2)) && (PlTag(Top, TEXT("wall_post_override")) || CoversAt(V, Top, Fl, P + GPlStep[PUp], PDown, A, A, B, B));
			return PlSetOn(S, TEXT("up"), bPost);
		}
		const TCHAR* StairShape(uint32 S, const FIntVector& P) const // StairBlock.getStairsShape (:121-148)
		{
			const int32 F = PlFacing(S); const FString& Half = PlGet(S, TEXT("half"));
			const auto Free = [&](int32 D) { const uint32 N = At(P, D); return PlKind(N) != EPl::Stairs || PlFacing(N) != F || PlGet(N, TEXT("half")) != Half; };
			for (const bool bBehind : { true, false })
			{
				const uint32 N = At(P, bBehind ? F : F ^ 1); if (PlKind(N) != EPl::Stairs || PlGet(N, TEXT("half")) != Half) continue; const int32 O = PlFacing(N);
				if (PlAxis(O) != PlAxis(F) && Free(bBehind ? O ^ 1 : O)) return O == PlCcw(F) ? (bBehind ? TEXT("outer_left") : TEXT("inner_left")) : (bBehind ? TEXT("outer_right") : TEXT("inner_right"));
			}
			return TEXT("straight");
		}
		static bool ChestJoins(uint32 Self, uint32 S) { return PlKind(Self) == EPl::CopperChest ? PlTag(S, TEXT("copper_chests")) && PlHas(S, TEXT("type")) : PlIdx(S) == PlIdx(Self); } // chestCanConnectTo
		static int32 ChestSide(uint32 S) { return PlGet(S, TEXT("type")) == TEXT("left") ? PlCw(PlFacing(S)) : PlCcw(PlFacing(S)); }                                                        // ChestBlock.getConnectedDirection
		int32 Partner(uint32 Self, const FIntVector& P, int32 D) const { const uint32 S = At(P, D); return ChestJoins(Self, S) && PlGet(S, TEXT("type")) == TEXT("single") ? PlFacing(S) : -1; } // candidatePartnerFacing
		uint32 LeastOxidized(uint32 S, const FIntVector& P) const // CopperChestBlock (:59-78)
		{
			const uint32 O = At(P, ChestSide(S)); if (PlGet(S, TEXT("type")) == TEXT("single") || PlKind(O) != EPl::CopperChest) return S; const auto Waxed = [](uint32 X) { return PlB(X).Name.StartsWith(TEXT("waxed_")); };
			const auto Bare = [&](uint32 X) { return Waxed(X) ? PlLike(PlDef(*PlB(X).Name.Mid(6)), X) : X; }; uint32 A = S, B = O; if (Waxed(S) != Waxed(O)) { A = Bare(S); B = Bare(O); }
			return PlLike(PlB(PlWeather(PlB(S).Name) <= PlWeather(PlB(O).Name) ? A : B).Def, A);
		}
		uint32 NoteState(uint32 S, const FIntVector& P) const { const uint8 A = PlB(At(P, PUp)).Instrument, B = PlB(At(P, PDown)).Instrument; return PlSet(S, TEXT("instrument"), GPlInstruments[PlHeadSound(A) ? A : PlHeadSound(B) ? 0 : B]); } // NoteBlock.setInstrument
		bool TouchesWater(const FIntVector& P) const // ConcretePowderBlock.touchesLiquid (:43-60)
		{
			for (int32 d = 0; d < 6; ++d) { if (d == PDown && !PlWater(At(P))) continue; const uint32 S = At(P, d); if (PlWater(S) && !MCBlockRules::Sturdy(S, d ^ 1)) return true; }
			return false;
		}
		int32 ScaffoldDistance(const FIntVector& P) const // ScaffoldingBlock.getDistance
		{
			const uint32 B = At(P, PDown); int32 N = 7; if (PlKind(B) == EPl::Scaffolding) N = PlNum(B, TEXT("distance")); else if (MCBlockRules::Sturdy(B, PUp)) return 0;
			for (int32 d : GPlHor) { const uint32 S = At(P, d); if (PlKind(S) == EPl::Scaffolding) { N = FMath::Min(N, PlNum(S, TEXT("distance")) + 1); if (N == 1) break; } } return N;
		}
		static bool Spike(uint32 S, int32 Tip) { return PlTag(S, TEXT("speleothems")) && PlKind(S) == EPl::Speleothem && PlGet(S, TEXT("vertical_direction")) == GPlDir[Tip]; } // isSpeleothemWithDirection
		bool SpikeFits(uint32 Self, const FIntVector& P, int32 Tip) const { const uint32 B = At(P, Tip ^ 1); return MCBlockRules::Sturdy(B, Tip) || (Spike(B, Tip) && PlIdx(B) == PlIdx(Self)); }
		const TCHAR* SpikeThickness(uint32 Self, const FIntVector& P, int32 Tip, bool bMerge) const // calculateSpeleothemThickness (:157-175)
		{
			const uint32 F = At(P, Tip); const FString& Th = PlGet(F, TEXT("thickness")); if (Spike(F, Tip ^ 1) && PlIdx(F) == PlIdx(Self)) return !bMerge && Th != TEXT("tip_merge") ? TEXT("tip") : TEXT("tip_merge");
			if (!Spike(F, Tip)) return TEXT("tip"); if (Th == TEXT("tip") || Th == TEXT("tip_merge")) return TEXT("frustum"); return Spike(At(P, Tip ^ 1), Tip) ? TEXT("middle") : TEXT("base");
		}
		static int32 VineFaces(uint32 S) { int32 N = 0; for (int32 d = PUp; d < 6; ++d) N += PlOn(S, GPlDir[d]); return N; }
		bool VineHolds(const FIntVector& P, int32 D) const { if (D == PDown) return false; if (Attach(P, D)) return true; if (D == PUp) return false; const uint32 A = At(P, PUp); return PlKind(A) == EPl::Vine && PlOn(A, GPlDir[D]); } // canSupportAtFace
		uint32 VineState(uint32 S, const FIntVector& P) const // getUpdatedState (:125-150)
		{
			if (PlOn(S, TEXT("up"))) S = PlSetOn(S, TEXT("up"), AttachTo(At(P, PUp), PDown)); // isAcceptableNeighbour(.., DOWN): asks the top side of the block above
			for (int32 d : GPlHor) if (PlOn(S, GPlDir[d])) S = PlSetOn(S, GPlDir[d], VineHolds(P, d)); return S;
		}
		static bool MossFaces(uint32 S) { if (PlOn(S, TEXT("bottom"))) return true; for (int32 d : GPlHor) if (PlGet(S, GPlDir[d]) != TEXT("none")) return true; return false; }
		uint32 MossState(uint32 S, const FIntVector& P, bool bSides) const // MossyCarpetBlock.getUpdatedState (:118-150)
		{
			const bool bBase = PlOn(S, TEXT("bottom")); bSides |= bBase; const uint32 A = At(P, PUp), B = At(P, PDown);
			for (int32 d : GPlHor)
			{
				const TCHAR* K = GPlDir[d]; FString Side = !Attach(P, d) ? FString(TEXT("none")) : bSides ? FString(TEXT("low")) : PlGet(S, K);
				if (Side == TEXT("low"))
				{
					if (PlKind(A) == EPl::MossyCarpet && PlGet(A, K) != TEXT("none") && !PlOn(A, TEXT("bottom"))) Side = TEXT("tall");
					if (!bBase && PlKind(B) == EPl::MossyCarpet && PlGet(B, K) == TEXT("none")) Side = TEXT("none");
				}
				S = PlSet(S, K, *Side);
			}
			return S;
		}
		uint32 HeartState(uint32 S, const FIntVector& P) // CreakingHeartBlock.updateState (:102-110)
		{
			const FString& Ax = PlGet(S, TEXT("axis")); const int32 A = Ax == TEXT("y") ? 0 : Ax == TEXT("z") ? 1 : 2;
			for (int32 d = A * 2; d < A * 2 + 2; ++d) { const uint32 N = At(P, d); if (!PlTag(N, TEXT("pale_oak_logs")) || (PlHas(N, TEXT("axis")) && PlGet(N, TEXT("axis")) != Ax)) return S; }
			return PlSet(S, TEXT("creaking_heart_state"), T.bCreakingActive ? TEXT("awake") : TEXT("dormant"));
		}
		uint32 PotentState(uint32 S, const FIntVector& P) const // PotentSulfurBlock.validBlockState (:68-88)
		{
			const TCHAR* K = TEXT("potent_sulfur_state"); const uint32 A = At(P, PUp), B = At(P, PDown); if (!PlWater(A) || !PlSource(A)) return PlSet(S, K, TEXT("dry")); const bool bStill = !PlPhys(B).Fluid || PlSource(B);
			if (bStill && PlTag(B, TEXT("causes_continuous_geyser_eruptions"))) return PlSet(S, K, TEXT("continuous"));
			if (bStill && PlTag(B, TEXT("causes_periodic_geyser_eruptions"))) return PlGet(S, K) == TEXT("erupting") ? S : PlSet(S, K, TEXT("dormant")); return PlSet(S, K, TEXT("wet"));
		}
		bool Playlist(const FIntVector& P) const { const uint32 A = At(P, PUp); return PlTag(A, TEXT("jukebox_containers")) && (!(PlKind(A) == EPl::Chest || PlKind(A) == EPl::CopperChest) || PlGet(A, TEXT("type")) == TEXT("single")); } // JukeboxBlockEntity.isInPlaylistMode
		uint32 ChorusState(uint32 S, const FIntVector& P) const { for (int32 d = 0; d < 6; ++d) { const uint32 N = At(P, d); S = PlSetOn(S, GPlDir[d], PlIdx(N) == PlIdx(S) || PlKind(N) == EPl::ChorusFlower || (d == PDown && PlTag(N, TEXT("supports_chorus_plant")))); } return S; }
		static bool WireJoins(uint32 N, int32 D) { return PlIs(N, TEXT("tripwire_hook")) ? PlFacing(N) == (D ^ 1) : PlKind(N) == EPl::Tripwire; } // TripWireBlock.shouldConnectTo
		static int32 Growth(uint32 S) { const FString& N = PlB(S).Name; return N.StartsWith(TEXT("kelp")) || N.StartsWith(TEXT("twisting")) ? PUp : PDown; }
		static bool SamePlant(uint32 A, uint32 B) { const FString &N = PlB(A).Name, &M = PlB(B).Name; return N == M || N + TEXT("_plant") == M || M + TEXT("_plant") == N; } // head and body of one GrowingPlantBlock
		static uint32 PlantBody(uint32 Head) { return PlSet(PlDef(*(PlB(Head).Name + TEXT("_plant"))), TEXT("berries"), *PlGet(Head, TEXT("berries"))); }

		bool Survives(uint32 S, const FIntVector& P) const // BlockState.canSurvive
		{
			const uint32 B = At(P, PDown); const FPlBlock& K = PlB(S);
			switch (K.Kind)
			{
			case EPl::Veg: return PlTag(B, *K.Tag);
			case EPl::Segment: return K.Tag.IsEmpty() ? MCBlockRules::Sturdy(B, PUp) : PlTag(B, *K.Tag);
			case EPl::Crop: return W.Light(P.X, P.Y, P.Z) >= 8 && PlTag(B, TEXT("supports_crops"));
			case EPl::DoublePlant: case EPl::PitcherCrop:
				if (PlGet(S, TEXT("half")) == TEXT("upper")) return PlIdx(B) == PlIdx(S) && PlGet(B, TEXT("half")) == TEXT("lower");
				return K.Kind == EPl::DoublePlant ? PlTag(B, *K.Tag) : W.Light(P.X, P.Y, P.Z) >= 8 && PlTag(B, TEXT("supports_crops"));
			case EPl::Mushroom: case EPl::Torch: case EPl::Candle: return CenterBelow(P);
			case EPl::Lantern: return PlOn(S, TEXT("hanging")) ? CenterAbove(P) : CenterBelow(P);
			case EPl::HangingSign: return CenterAbove(P);
			case EPl::CactusFlower: return PlTag(B, TEXT("support_override_cactus_flower")) || CenterBelow(P);
			case EPl::LilyPad: return !PlPhys(At(P)).Fluid && ((PlSource(B) && PlFluidTag(B, TEXT("supports_lily_pad"))) || PlTag(B, TEXT("supports_lily_pad")));
			case EPl::Frogspawn: return !PlPhys(At(P)).Fluid && ((PlSource(B) && PlFluidTag(B, TEXT("supports_frogspawn"))) || PlTag(B, TEXT("supports_frogspawn")));
			case EPl::Seagrass: return MCBlockRules::Sturdy(B, PUp) && !PlTag(B, TEXT("cannot_support_seagrass"));
			case EPl::SeaPickle: return PlTouchesTop(B) || MCBlockRules::Sturdy(B, PUp);
			case EPl::BambooSapling: case EPl::Bamboo: return PlTag(B, TEXT("supports_bamboo"));
			case EPl::Banner: case EPl::Sign: case EPl::Cake: return PlSolid(B);
			case EPl::WallOnSolid: return PlSolid(At(P, PlFacing(S) ^ 1));
			case EPl::WallSturdy: return Behind(P, PlFacing(S));
			case EPl::Plate: return RigidBelow(P) || CenterBelow(P);
			case EPl::Diode: return RigidBelow(P);
			case EPl::Bell: { const int32 D = Connected(S) ^ 1; return D == PUp ? CenterAbove(P) : Behind(P, D ^ 1); }
			case EPl::FaceAttached: return Behind(P, Connected(S));
			case EPl::Cactus: for (int32 d : GPlHor) { const uint32 N = At(P, d); if (PlSolid(N) || PlPhys(N).Fluid == 2) return false; } return (PlKind(B) == EPl::Cactus || PlTag(B, TEXT("supports_cactus"))) && !Liquid(At(P, PUp));
			case EPl::Carpet: return !MCBlockRules::Air(B);
			case EPl::MossyCarpet: return PlOn(S, TEXT("bottom")) ? !MCBlockRules::Air(B) : PlKind(B) == EPl::MossyCarpet && PlOn(B, TEXT("bottom"));
			case EPl::ChorusFlower:
			{
				if (PlKind(B) == EPl::ChorusPlant || PlTag(B, TEXT("supports_chorus_flower"))) return true; if (!MCBlockRules::Air(B)) return false;
				int32 N = 0; for (int32 d : GPlHor) { const uint32 O = At(P, d); if (PlKind(O) == EPl::ChorusPlant) ++N; else if (!MCBlockRules::Air(O)) return false; } return N == 1;
			}
			case EPl::ChorusPlant:
			{
				const bool bBoth = !MCBlockRules::Air(At(P, PUp)) && !MCBlockRules::Air(B); const auto Holds = [](uint32 X) { return PlKind(X) == EPl::ChorusPlant || PlTag(X, TEXT("supports_chorus_plant")); };
				for (int32 d : GPlHor) if (PlKind(At(P, d)) == EPl::ChorusPlant) { if (bBoth) return false; if (Holds(At(P + GPlStep[d], PDown))) return true; } return Holds(B);
			}
			case EPl::Cocoa: return PlTag(At(P, PlFacing(S)), TEXT("supports_cocoa"));
			case EPl::Door: return PlGet(S, TEXT("half")) == TEXT("lower") ? MCBlockRules::Sturdy(B, PUp) : PlIdx(B) == PlIdx(S);
			case EPl::Farmland: { const uint32 A = At(P, PUp); return !PlSolid(A) || PlTag(A, TEXT("maintains_farmland")); }
			case EPl::Path: { const uint32 A = At(P, PUp); return !PlSolid(A) || PlKind(A) == EPl::Gate; }
			case EPl::Fire: { if (MCBlockRules::Sturdy(B, PUp)) return true; for (int32 d = 0; d < 6; ++d) if (MCAmbientParticles::IsFlammable(At(P, d))) return true; return false; }
			case EPl::GrowHead: case EPl::GrowBody: { const int32 G = Growth(S); const uint32 O = At(P, G ^ 1); return !(K.Name.StartsWith(TEXT("kelp")) && PlTag(O, TEXT("cannot_support_kelp"))) && (SamePlant(O, S) || MCBlockRules::Sturdy(O, G)); }
			case EPl::HangingMoss: return Attach(P, PUp) || PlKind(At(P, PUp)) == EPl::HangingMoss;
			case EPl::Snow: return !PlTag(B, TEXT("cannot_support_snow_layer")) && (PlTag(B, TEXT("support_override_snow_layer")) || PlFaceFull(B, PUp) || (PlKind(B) == EPl::Snow && PlNum(B, TEXT("layers")) == 8));
			case EPl::SporeBlossom: return CenterAbove(P) && !PlWater(At(P));
			case EPl::SugarCane:
				if (PlKind(B) == EPl::SugarCane) return true; if (PlTag(B, TEXT("supports_sugar_cane"))) for (int32 d : GPlHor) { const uint32 N = At(P + GPlStep[PDown], d); if (PlFluidTag(N, TEXT("supports_sugar_cane_adjacently")) || PlTag(N, TEXT("supports_sugar_cane_adjacently"))) return true; } return false;
			case EPl::Vine: return VineFaces(VineState(S, P)) > 0;
			case EPl::Wire: return WireStands(B);
			default: return MCBlockRules::Survives(W, S, P); // the blocks that can hold water, and all that always can
			}
		}
		static bool Liquid(uint32 S) { const FString& N = PlB(S).Name; return N == TEXT("water") || N == TEXT("lava") || N == TEXT("bubble_column"); } // BlockState.liquid()

		// Block.getStateForPlacement of the item's block, or of the wall block of the same item
		uint32 StateFor(int32 Block)
		{
			const FPlBlock& B = PlTable().Blocks[Block]; uint32 S = B.Def; const FIntVector P = Pos(); const uint32 Was = At(P), Below = At(P, PDown), Above = At(P, PUp); const bool bWet = PlWater(Was) && PlSource(Was), bSame = PlIdx(Was) == Block;
			if (B.Name != TEXT("light")) S = PlSetOn(S, TEXT("waterlogged"), B.Name.Contains(TEXT("_coral")) || B.Kind == EPl::Conduit ? PlWater(Was) && PlPhys(Was).Amount == 8 : bWet); // corals: isFull, falling water too
			if (PlHas(S, TEXT("axis"))) { static const TCHAR* const Ax[] = { TEXT("y"), TEXT("z"), TEXT("x") }; S = PlSet(S, TEXT("axis"), Ax[PlAxis(Face)]); } // RotatedPillarBlock
			switch (B.Face)
			{
			case EPlFace::Hor: S = PlTurn(S, Hor); break; case EPlFace::HorOpp: S = PlTurn(S, Hor ^ 1); break; case EPlFace::HorCw: S = PlTurn(S, PlCw(Hor)); break;
			case EPlFace::Look: S = PlTurn(S, Near[0]); break; case EPlFace::LookOpp: S = PlTurn(S, Near[0] ^ 1); break; case EPlFace::Click: S = PlTurn(S, Face); break; case EPlFace::ClickOpp: S = PlTurn(S, Face < 2 ? PDown : Face ^ 1); break; default: break;
			}
			const auto OnWall = [&](TFunctionRef<bool(uint32, int32)> Fits) { for (int32 d : Look) if (d >= PNorth) { const uint32 X = PlTurn(S, d ^ 1); if (Fits(X, d)) return X; } return PNone; }; // the loop over getNearestLookingDirections that wall blocks share
			const auto Joined = [&] { for (int32 d : GPlHor) S = PlSetOn(S, GPlDir[d], Joins(S, At(P, d), d)); return S; };
			const auto More = [&](const TCHAR* Key) { return PlSetNum(Was, Key, FMath::Min(4, PlNum(Was, Key) + 1)); };
			const auto TopHalf = [&] { return Face == PDown || (Face != PUp && Upper(P.Y)); };
			switch (B.Kind)
			{
			case EPl::Bed: { const FIntVector O = P + GPlStep[Hor]; return CanReplace(At(O)) && (!T.InBorder || T.InBorder(O)) ? S : PNone; }
			case EPl::Skull: return PlSetNum(PlSetOn(S, TEXT("powered"), Powered(P)), TEXT("rotation"), Segment16(T.Yaw));
			case EPl::WallSkull: S = PlSetOn(S, TEXT("powered"), Powered(P)); return OnWall([&](uint32, int32 d) { return !CanReplace(At(P, d)); });
			case EPl::Banner: case EPl::Sign: return PlSetNum(S, TEXT("rotation"), Segment16(T.Yaw + 180.0f));
			case EPl::WallOnSolid: case EPl::WallSturdy: return OnWall([&](uint32 X, int32) { return Survives(X, P); });
			case EPl::Ladder: if (!bReplace) { const uint32 O = At(P, Face ^ 1); if (PlIdx(O) == Block && PlFacing(O) == Face) return PNone; } return OnWall([&](uint32 X, int32) { return Survives(X, P); });
			case EPl::WallHangingSign: return OnWall([&](uint32 X, int32 d) { return PlAxis(d) != PlAxis(Face) && HangsBetween(X, P); });
			case EPl::HangingSign: // CeilingHangingSignBlock (:86-115)
			{
				const int32 D = FromYaw(T.Yaw); bool bMiddle = !PlFaceFull(Above, PDown) || T.bSneaking;
				if (PlTag(Above, TEXT("all_hanging_signs")) && !T.bSneaking)
				{
					if (PlFacing(Above) >= 0) { if (PlAxis(PlFacing(Above)) == PlAxis(D)) bMiddle = false; }
					else if (const int32 R = PlNum(Above, TEXT("rotation")); R % 4 == 0 && PlAxis(GPlHor[R / 4]) == PlAxis(D)) bMiddle = false;
				}
				static const int32 Seg[6] = { 0, 0, 8, 0, 4, 12 }; return PlSetNum(PlSetOn(S, TEXT("attached"), bMiddle), TEXT("rotation"), bMiddle ? Segment16(T.Yaw + 180.0f) : Seg[D ^ 1]);
			}
			case EPl::Bamboo: // BambooStalkBlock (:76-96)
				if (PlPhys(Was).Fluid || !PlTag(Below, TEXT("supports_bamboo"))) return PNone; if (PlKind(Below) == EPl::BambooSapling) return S;
				if (PlKind(Below) == EPl::Bamboo) return PlSetNum(S, TEXT("age"), PlNum(Below, TEXT("age")) > 0 ? 1 : 0); return PlKind(Above) == EPl::Bamboo ? PlSet(S, TEXT("age"), *PlGet(Above, TEXT("age"))) : PlDef(TEXT("bamboo_sapling"));
			case EPl::Rail: bCertain = false; return PlSet(S, TEXT("shape"), PlAxis(Hor) == 2 ? TEXT("east_west") : TEXT("north_south")); // corners and slopes come from the server (BaseRailBlock.onPlace)
			case EPl::Bell: // BellBlock (:162-196)
			{
				if (Face < 2) { S = PlTurn(PlSet(S, TEXT("attachment"), Face == PDown ? TEXT("ceiling") : TEXT("floor")), Hor); return Survives(S, P) ? S : PNone; }
				const bool bTwo = Sturdy(P + GPlStep[Face], Face ^ 1) && Sturdy(P + GPlStep[Face ^ 1], Face); S = PlTurn(PlSet(S, TEXT("attachment"), bTwo ? TEXT("double_wall") : TEXT("single_wall")), Face ^ 1); if (Survives(S, P)) return S;
				S = PlSet(S, TEXT("attachment"), MCBlockRules::Sturdy(Below, PUp) ? TEXT("floor") : TEXT("ceiling")); return Survives(S, P) ? S : PNone;
			}
			case EPl::BigDripleaf: return PlIs(Below, TEXT("big_dripleaf")) || PlIs(Below, TEXT("big_dripleaf_stem")) ? PlTurn(S, PlFacing(Below)) : S;
			case EPl::Campfire: return PlSetOn(PlSetOn(S, TEXT("signal_fire"), PlIs(Below, TEXT("hay_block"))), TEXT("lit"), !bWet);
			case EPl::Candle: return bSame ? More(TEXT("candles")) : S;
			case EPl::SeaPickle: return bSame ? More(TEXT("pickles")) : S;
			case EPl::TurtleEgg: return bSame ? More(TEXT("eggs")) : S;
			case EPl::Segment: return bSame ? More(PlSegment(S)) : S;
			case EPl::Snow: return bSame ? PlSetNum(Was, TEXT("layers"), FMath::Min(8, PlNum(Was, TEXT("layers")) + 1)) : S;
			case EPl::Chest: case EPl::CopperChest: // ChestBlock (:203-222)
			{
				int32 F = Hor ^ 1; const TCHAR* Ty = TEXT("single");
				if (Face >= PNorth && T.bSneaking) { const int32 O = Partner(S, P, Face ^ 1); if (O >= 0 && PlAxis(O) != PlAxis(Face)) { F = O; Ty = PlCcw(F) == (Face ^ 1) ? TEXT("right") : TEXT("left"); } }
				if (!T.bSneaking) Ty = Partner(S, P, PlCw(F)) == F ? TEXT("left") : Partner(S, P, PlCcw(F)) == F ? TEXT("right") : TEXT("single");
				S = PlSet(PlTurn(S, F), TEXT("type"), Ty); return B.Kind == EPl::Chest ? S : LeastOxidized(S, P);
			}
			case EPl::ChorusPlant: return ChorusState(S, P);
			case EPl::Cocoa: for (int32 d : Look) if (d >= PNorth && Survives(PlTurn(S, d), P)) return PlTurn(S, d); return PNone;
			case EPl::Powder: return PlWater(Was) || TouchesWater(P) ? PlDef(*B.Name.LeftChop(7)) : S;
			case EPl::Crafter: case EPl::Jigsaw: // FrontAndTop
			{
				const int32 F = B.Kind == EPl::Jigsaw ? Face : Near[0] ^ 1, Top = F > PUp ? PUp : F == PDown || B.Kind == EPl::Jigsaw ? Hor ^ 1 : Hor; S = PlSet(S, TEXT("orientation"), *(FString(GPlDir[F]) + TEXT("_") + GPlDir[Top]));
				return B.Kind == EPl::Crafter ? PlSetOn(S, TEXT("triggered"), Powered(P)) : S;
			}
			case EPl::Heart: bCertain = false; return HeartState(S, P);
			case EPl::Diode: return PlSetOn(S, TEXT("locked"), B.Name == TEXT("repeater") && (Locks(P, PlCw(Hor)) || Locks(P, PlCcw(Hor)))); // DiodeBlock.getAlternateSignal: only other diodes
			case EPl::Door:
			{
				if (!W.Inside(P.Y + 1) || !CanReplace(Above)) return PNone; const bool bOn = Powered(P) || Powered(P + GPlStep[PUp]); return PlSetOn(PlSetOn(PlSet(S, TEXT("hinge"), HingeRight(P) ? TEXT("right") : TEXT("left")), TEXT("powered"), bOn), TEXT("open"), bOn);
			}
			case EPl::DoublePlant: return W.Inside(P.Y + 1) && CanReplace(Above) ? S : PNone;
			case EPl::SmallDripleaf: bCertain = false; return W.Inside(P.Y + 1) && CanReplace(Above) ? PlSetOn(S, TEXT("waterlogged"), PlWater(Was)) : PNone; // the upper half comes from the server (:57-65)
			case EPl::EndRod: { const uint32 O = At(P, Face ^ 1); return PlIdx(O) == Block && PlFacing(O) == Face ? PlTurn(S, Face ^ 1) : S; }
			case EPl::FaceAttached: case EPl::Grindstone:
				for (int32 d : Look) { const uint32 X = d < 2 ? PlTurn(PlSet(S, TEXT("face"), d == PUp ? TEXT("ceiling") : TEXT("floor")), Hor) : PlTurn(PlSet(S, TEXT("face"), TEXT("wall")), d ^ 1); if (Survives(X, P)) return X; } return PNone;
			case EPl::Farmland: case EPl::Path: return Survives(S, P) ? S : PlDef(TEXT("dirt"));
			case EPl::Fence: case EPl::Bars: return Joined();
			case EPl::Wall: { bool Side[6] = {}; for (int32 d : GPlHor) Side[d] = Joins(S, At(P, d), d); return WallState(S, P, Above, Side); }
			case EPl::Gate: { const bool bOn = Powered(P); return PlSetOn(PlSetOn(PlSetOn(S, TEXT("open"), bOn), TEXT("powered"), bOn), TEXT("in_wall"), PlTag(At(P, PlCw(Hor)), TEXT("walls")) || PlTag(At(P, PlCcw(Hor)), TEXT("walls"))); }
			case EPl::GrowHead: // GrowingPlantBlock (:31-36), KelpBlock (:66-69); the age of the head is random
				if (B.Name == TEXT("kelp") && !(PlWater(Was) && PlPhys(Was).Amount == 8)) return PNone; if (SamePlant(At(P, Growth(S)), S)) return PlDef(*(B.Name + TEXT("_plant"))); bCertain = false; return S;
			case EPl::HugeMushroom: for (int32 d = 0; d < 6; ++d) S = PlSetOn(S, GPlDir[d], PlIdx(At(P, d)) != Block); return S;
			case EPl::Speleothem: // SpeleothemBlock (:125-140), IcicleBlock
			{
				int32 Tip = T.Pitch < 0.0f ? PDown : PUp; if (!SpikeFits(S, P, Tip)) { Tip ^= 1; if (!SpikeFits(S, P, Tip)) return PNone; }
				S = PlSet(PlSet(S, TEXT("vertical_direction"), GPlDir[Tip]), TEXT("thickness"), SpikeThickness(S, P, Tip, !T.bSneaking)); return PlSetOn(S, TEXT("attached"), PlIdx(At(P, Tip ^ 1)) != Block);
			}
			case EPl::Jukebox: return PlSetOn(S, TEXT("playlist_mode"), Playlist(P));
			case EPl::Lantern: for (int32 d : Look) if (d < 2) { const uint32 X = PlSetOn(S, TEXT("hanging"), d == PUp); if (Survives(X, P)) return X; } return PNone;
			case EPl::Leaves: { int32 N = 7; for (int32 d = 0; d < 6; ++d) { const uint32 O = At(P, d); N = FMath::Min(N, PlTag(O, TEXT("prevents_nearby_leaf_decay")) ? 1 : PlKind(O) == EPl::Leaves ? PlNum(O, TEXT("distance")) + 1 : 7); } return PlSetNum(PlSetOn(S, TEXT("persistent"), true), TEXT("distance"), N); }
			case EPl::Propagule: return PlSetNum(S, TEXT("age"), 4);
			case EPl::MossyCarpet: bCertain = false; return MossState(S, P, true); // the second block on top has random sides (:170-178)
			case EPl::Multiface: { const uint32 X = bSame ? Was : S; for (int32 d : Look) if (!(bSame && PlOn(Was, GPlDir[d])) && Attach(P, d)) return PlSetOn(X, GPlDir[d], true); return PNone; }
			case EPl::Note: return NoteState(S, P);
			case EPl::Potent: return PotentState(S, P);
			case EPl::Powered: { const bool bOn = Powered(P); return PlSetOn(PlSetOn(S, TEXT("lit"), bOn), TEXT("powered"), bOn); }
			case EPl::Wire: bCertain = false; for (int32 d : GPlHor) S = PlSet(S, GPlDir[d], TEXT("side")); return WireState(S, P); // from the cross; the power comes from the server (onPlace)
			case EPl::Scaffolding: { const int32 N = ScaffoldDistance(P); return PlSetOn(PlSetNum(S, TEXT("distance"), N), TEXT("bottom"), N > 0 && PlKind(Below) != EPl::Scaffolding); }
			case EPl::Seagrass: return PlWater(Was) && PlPhys(Was).Amount == 8 ? S : PNone;
			case EPl::Slab: return bSame ? PlSetOn(PlSet(Was, TEXT("type"), TEXT("double")), TEXT("waterlogged"), false) : PlSet(S, TEXT("type"), TopHalf() ? TEXT("top") : TEXT("bottom"));
			case EPl::Stairs: S = PlSet(S, TEXT("half"), TopHalf() ? TEXT("top") : TEXT("bottom")); return PlSet(S, TEXT("shape"), StairShape(S, P));
			case EPl::Snowy: return PlSetOn(S, TEXT("snowy"), PlTag(Above, TEXT("snow")));
			case EPl::Trapdoor: // TrapDoorBlock (:147-162)
			{
				if (!bReplace && Face >= PNorth) S = PlSet(PlTurn(S, Face), TEXT("half"), Upper(P.Y) ? TEXT("top") : TEXT("bottom")); else S = PlSet(PlTurn(S, Hor ^ 1), TEXT("half"), Face == PUp ? TEXT("bottom") : TEXT("top"));
				const bool bOn = Powered(P); return PlSetOn(PlSetOn(S, TEXT("open"), bOn), TEXT("powered"), bOn);
			}
			case EPl::Tripwire: for (int32 d : GPlHor) S = PlSetOn(S, GPlDir[d], WireJoins(At(P, d), d)); return S;
			case EPl::Vine: { const bool bVine = bSame; const uint32 X = bVine ? Was : S; for (int32 d : Look) if (d != PDown && !(bVine && PlOn(Was, GPlDir[d])) && VineHolds(P, d)) return PlSetOn(X, GPlDir[d], true); return bVine ? X : PNone; }
			default: return S;
			}
		}
		bool Locks(const FIntVector& P, int32 D) { const uint32 S = At(P, D); return PlKind(S) == EPl::Diode && Signal(S, P + GPlStep[D], D) > 0; }
		bool HangsBetween(uint32 S, const FIntVector& P) const // WallHangingSignBlock.canPlace (:93-97)
		{
			for (int32 d : { PlCw(PlFacing(S)), PlCcw(PlFacing(S)) }) { const uint32 O = At(P, d); if (PlTag(O, TEXT("wall_hanging_signs")) ? PlAxis(PlFacing(O)) == PlAxis(PlFacing(S)) : MCBlockRules::Sturdy(O, d ^ 1)) return true; } return false;
		}
		bool HingeRight(const FIntVector& P) const // DoorBlock.getHinge (:156-193)
		{
			const int32 L = PlCcw(Hor), R = PlCw(Hor); const FIntVector A = P + GPlStep[PUp]; const int32 N = PlFullCube(At(P, R)) + PlFullCube(At(A, R)) - PlFullCube(At(P, L)) - PlFullCube(At(A, L));
			const auto IsDoor = [](uint32 S) { return PlKind(S) == EPl::Door && PlGet(S, TEXT("half")) == TEXT("lower"); }; const bool bL = IsDoor(At(P, L)), bR = IsDoor(At(P, R)); if ((bL && !bR) || N > 0) return true; if ((bR && !bL) || N < 0) return false;
			const FIntVector& D = GPlStep[Hor]; const double X = Loc.X - P.X, Z = Loc.Z - P.Z; return (D.X < 0 && Z < 0.5) || (D.X > 0 && Z > 0.5) || (D.Z < 0 && X > 0.5) || (D.Z > 0 && X < 0.5);
		}

		// BlockState.updateShape: the state after its neighbour at D (at P + D) became N. Air is left out everywhere: the client never destroys a block by itself (Block.updateOrDestroy :220-237).
		uint32 Update(uint32 S, const FIntVector& P, int32 D, uint32 N)
		{
			switch (PlKind(S))
			{
			case EPl::Bed: { const int32 F = PlFacing(S); return D == (PlGet(S, TEXT("part")) == TEXT("foot") ? F : F ^ 1) && PlIdx(N) == PlIdx(S) && PlGet(N, TEXT("part")) != PlGet(S, TEXT("part")) ? PlSet(S, TEXT("occupied"), *PlGet(N, TEXT("occupied"))) : S; }
			case EPl::BambooSapling: return D == PUp && PlKind(N) == EPl::Bamboo && Survives(S, P) ? PlDef(TEXT("bamboo")) : S;
			case EPl::Bamboo: return D == PUp && PlKind(N) == EPl::Bamboo && PlNum(N, TEXT("age")) > PlNum(S, TEXT("age")) ? PlSetNum(S, TEXT("age"), 1) : S;
			case EPl::Bell: // BellBlock (:210-239)
			{
				const FString& A = PlGet(S, TEXT("attachment")); const int32 C = Connected(S) ^ 1, F = PlFacing(S); if ((C == D && A != TEXT("double_wall") && !Survives(S, P)) || PlAxis(D) != PlAxis(F)) return S;
				if (A == TEXT("double_wall") && !MCBlockRules::Sturdy(N, D)) return PlTurn(PlSet(S, TEXT("attachment"), TEXT("single_wall")), D ^ 1);
				return A == TEXT("single_wall") && (C ^ 1) == D && MCBlockRules::Sturdy(N, F) ? PlSet(S, TEXT("attachment"), TEXT("double_wall")) : S;
			}
			case EPl::BigDripleaf: return D == PUp && PlIdx(N) == PlIdx(S) ? PlLike(PlDef(TEXT("big_dripleaf_stem")), S) : S;
			case EPl::Campfire: return D == PDown ? PlSetOn(S, TEXT("signal_fire"), PlIs(N, TEXT("hay_block"))) : S;
			case EPl::Chest: case EPl::CopperChest: // ChestBlock (:151-178), CopperChestBlock (:81-100)
			{
				const bool bJoin = ChestJoins(S, N); uint32 X = S;
				if (bJoin && D >= PNorth) { const FString& Ty = PlGet(N, TEXT("type")); if (PlGet(S, TEXT("type")) == TEXT("single") && Ty != TEXT("single") && PlFacing(S) == PlFacing(N) && ChestSide(N) == (D ^ 1)) X = PlSet(S, TEXT("type"), Ty == TEXT("left") ? TEXT("right") : TEXT("left")); }
				else if (ChestSide(S) == D) X = PlSet(S, TEXT("type"), TEXT("single"));
				return bJoin && PlKind(S) == EPl::CopperChest && PlGet(X, TEXT("type")) != TEXT("single") && ChestSide(X) == D ? PlLike(PlB(N).Def, X) : X;
			}
			case EPl::ChorusPlant: return Survives(S, P) ? PlSetOn(S, GPlDir[D], PlIdx(N) == PlIdx(S) || PlKind(N) == EPl::ChorusFlower || (D == PDown && PlTag(N, TEXT("supports_chorus_plant")))) : S;
			case EPl::Powder: return TouchesWater(P) ? PlDef(*PlB(S).Name.LeftChop(7)) : S;
			case EPl::Door: { const FString& H = PlGet(S, TEXT("half")); return D == (H == TEXT("lower") ? PUp : PDown) && PlKind(N) == EPl::Door && PlGet(N, TEXT("half")) != H ? PlSet(N, TEXT("half"), *H) : S; }
			case EPl::Fence: case EPl::Bars: return D >= PNorth ? PlSetOn(S, GPlDir[D], Joins(S, N, D)) : S;
			case EPl::Wall: { if (D == PDown) return S; bool Side[6] = {}; for (int32 d : GPlHor) Side[d] = d == D ? Joins(S, N, D) : WireHas(S, d); return WallState(S, P, D == PUp ? N : At(P, PUp), Side); }
			case EPl::Gate: return PlAxis(D) == PlAxis(PlCw(PlFacing(S))) ? PlSetOn(S, TEXT("in_wall"), PlTag(N, TEXT("walls")) || PlTag(At(P, D ^ 1), TEXT("walls"))) : S;
			case EPl::Fire: { if (!Survives(S, P)) return S; const uint32 X = MCBlockRules::Fire(W, P); return PlKind(X) == EPl::Fire ? PlSet(X, TEXT("age"), *PlGet(S, TEXT("age"))) : X; }
			case EPl::GrowHead: // GrowingPlantHeadBlock (:72-102)
			{
				const int32 G = Growth(S); if (D == (G ^ 1) && Survives(S, P) && SamePlant(At(P, G), S)) return PlantBody(S); return D == G && SamePlant(N, S) ? PlantBody(S) : S;
			}
			case EPl::GrowBody: if (D != Growth(S) || SamePlant(N, S)) return S; bCertain = false; return PlSet(PlDef(*PlB(S).Name.LeftChop(6)), TEXT("berries"), *PlGet(S, TEXT("berries")));
			case EPl::HangingMoss: return PlSetOn(S, TEXT("tip"), PlKind(At(P, PDown)) != EPl::HangingMoss);
			case EPl::HugeMushroom: return PlIdx(N) == PlIdx(S) ? PlSetOn(S, GPlDir[D], false) : S;
			case EPl::Jukebox: return PlSetOn(S, TEXT("playlist_mode"), Playlist(P));
			case EPl::MossyCarpet: { if (!Survives(S, P)) return S; const uint32 X = MossState(S, P, false); return MossFaces(X) ? X : S; }
			case EPl::Multiface: { if (!PlOn(S, GPlDir[D]) || AttachTo(N, D)) return S; const uint32 X = PlSetOn(S, GPlDir[D], false); for (const TCHAR* K : GPlDir) if (PlOn(X, K)) return X; return S; }
			case EPl::Note: return D < 2 ? NoteState(S, P) : S;
			case EPl::Potent: return PotentState(S, P);
			case EPl::Wire: // RedstoneWireBlock (:160-184)
			{
				if (D == PDown) return S; if (D == PUp) return WireState(S, P); const TCHAR* Side = WireSide(P, D); bool bCross = true; for (int32 d : GPlHor) bCross &= WireHas(S, d);
				if (WireHas(S, D) == (FCString::Strcmp(Side, TEXT("none")) != 0) && !bCross) return PlSet(S, GPlDir[D], Side);
				for (int32 d : GPlHor) S = PlSet(S, GPlDir[d], d == D ? Side : TEXT("side")); return WireState(S, P);
			}
			case EPl::Snowy: return D == PUp ? PlSetOn(S, TEXT("snowy"), PlTag(N, TEXT("snow"))) : S;
			case EPl::Speleothem: // SpeleothemBlock (:86-122)
			{
				if (D > PUp) return S; const int32 Tip = PlGet(S, TEXT("vertical_direction")) == TEXT("up") ? PUp : PDown; return D == (Tip ^ 1) && !SpikeFits(S, P, Tip) ? S : PlSet(S, TEXT("thickness"), SpikeThickness(S, P, Tip, PlGet(S, TEXT("thickness")) == TEXT("tip_merge")));
			}
			case EPl::Stairs: return D >= PNorth ? PlSet(S, TEXT("shape"), StairShape(S, P)) : S;
			case EPl::Tripwire: return D >= PNorth ? PlSetOn(S, GPlDir[D], WireJoins(N, D)) : S;
			case EPl::Vine: { if (D == PDown) return S; const uint32 X = VineState(S, P); return VineFaces(X) ? X : S; }
			case EPl::AttachedStem: { const FString Fruit = PlB(S).Name.Mid(9).LeftChop(5); return D == PlFacing(S) && !PlIs(N, *Fruit) ? PlSetNum(PlDef(*(Fruit + TEXT("_stem"))), TEXT("age"), 7) : S; }
			default: return S;
			}
		}
		void NeighbourChanged(const FIntVector& P, int32 D, uint32 N, int32 Flags, int32 Limit) // NeighborUpdater.executeShapeUpdate
		{
			if (++Steps > 20000 || Limit <= 0) return; const uint32 S = At(P), X = Update(S, P, D, N); if (X != S) SetBlock(P, X, Flags, Limit);
		}
		void Indirect(uint32 S, const FIntVector& P, int32 Flags, int32 Limit) // RedstoneWireBlock.updateIndirectNeighbourShapes (:198-221): wire one up or down beside it
		{
			if (PlKind(S) != EPl::Wire) return;
			for (int32 d : GPlHor) if (WireHas(S, d) && PlKind(At(P, d)) != EPl::Wire) for (int32 v : { PDown, PUp }) { const FIntVector Q = P + GPlStep[d] + GPlStep[v]; if (PlKind(At(Q)) == EPl::Wire) NeighbourChanged(Q, d ^ 1, At(Q, d ^ 1), Flags, Limit); }
		}
		bool SetBlock(const FIntVector& P, uint32 S, int32 Flags, int32 Limit = 512) // Level.setBlock on the client
		{
			if (!W.Inside(P.Y)) return false; const uint32 Old = At(P); if (Old == S) return false;
			if (FMCPlaced::FChange* C = Done.FindByPredicate([&P](const FMCPlaced::FChange& X) { return X.Pos == P; })) C->State = S; else Done.Add({ P, S, Old });
			if ((Flags & 16) || Limit <= 0) return true; Indirect(Old, P, Flags, Limit - 1);
			for (int32 d : { PWest, PEast, PNorth, PSouth, PDown, PUp }) NeighbourChanged(P + GPlStep[d], d ^ 1, S, Flags, Limit - 1); // UPDATE_SHAPE_ORDER
			Indirect(S, P, Flags, Limit - 1); return true;
		}
		void Hook(const FIntVector& P, uint32 S) // TripWireHookBlock.calculateState (:101-187) when the hook is placed
		{
			const int32 D = PlFacing(S); bool bOn = true, bPower = false; int32 End = 0; uint32 Wires[42] = {};
			for (int32 i = 1; i < 42; ++i)
			{
				const uint32 X = At(P + GPlStep[D] * i); if (PlIs(X, TEXT("tripwire_hook"))) { if (PlFacing(X) == (D ^ 1)) End = i; break; }
				if (PlKind(X) != EPl::Tripwire) { bOn = false; continue; } bPower |= !PlOn(X, TEXT("disarmed")) && PlOn(X, TEXT("powered")); Wires[i] = X;
			}
			bOn &= End > 1; bPower &= bOn; const uint32 X = PlSetOn(PlSetOn(PlB(S).Def, TEXT("attached"), bOn), TEXT("powered"), bPower);
			if (End > 0) SetBlock(P + GPlStep[D] * End, PlTurn(X, D ^ 1), 3); SetBlock(P, PlTurn(X, D), 3);
			if (PlOn(S, TEXT("attached")) != bOn) for (int32 i = 1; i < End; ++i) if (Wires[i]) { const FIntVector Q = P + GPlStep[D] * i; if (PlKind(At(Q)) == EPl::Tripwire || PlIs(At(Q), TEXT("tripwire_hook"))) SetBlock(Q, PlSetOn(Wires[i], TEXT("attached"), bOn), 3); }
		}
		void PlacedBy(const FIntVector& P, uint32 S) // Block.setPlacedBy, the client's part
		{
			const FIntVector A = P + GPlStep[PUp];
			switch (PlKind(S))
			{
			case EPl::Bed: SetBlock(P + GPlStep[PlFacing(S)], PlSet(S, TEXT("part"), TEXT("head")), 3); break;
			case EPl::Door: SetBlock(A, PlSet(S, TEXT("half"), TEXT("upper")), 3); break;
			case EPl::DoublePlant: SetBlock(A, PlSetOn(PlSet(PlB(S).Def, TEXT("half"), TEXT("upper")), TEXT("waterlogged"), PlWater(At(A))), 3); break;
			default: if (PlIs(S, TEXT("tripwire_hook"))) Hook(P, S); break;
			}
		}
	};

	const FString& PlItemBlock(const FString& Item) // Items.java: the items whose block has another name
	{
		static const TMap<FString, FString> M = { { TEXT("redstone"), TEXT("redstone_wire") }, { TEXT("string"), TEXT("tripwire") }, { TEXT("wheat_seeds"), TEXT("wheat") }, { TEXT("powder_snow_bucket"), TEXT("powder_snow") }, { TEXT("cocoa_beans"), TEXT("cocoa") },
			{ TEXT("pumpkin_seeds"), TEXT("pumpkin_stem") }, { TEXT("melon_seeds"), TEXT("melon_stem") }, { TEXT("carrot"), TEXT("carrots") }, { TEXT("potato"), TEXT("potatoes") }, { TEXT("torchflower_seeds"), TEXT("torchflower_crop") }, { TEXT("pitcher_pod"), TEXT("pitcher_crop") },
			{ TEXT("beetroot_seeds"), TEXT("beetroots") }, { TEXT("sweet_berries"), TEXT("sweet_berry_bush") }, { TEXT("glow_berries"), TEXT("cave_vines") } };
		const FString* B = M.Find(Item); return B ? *B : Item;
	}
	FString PlWallOf(const FPlBlock& B) // StandingAndWallBlockItem.wallBlock; empty = an item with one block
	{
		const FString& N = B.Name; int32 Cut = INDEX_NONE; switch (B.Kind)
		{
		case EPl::Torch: case EPl::Sign: case EPl::Banner: case EPl::Skull: N.FindLastChar('_', Cut); return Cut < 0 ? TEXT("wall_") + N : N.Left(Cut) + TEXT("_wall") + N.Mid(Cut);
		case EPl::HangingSign: return N.LeftChop(13) + TEXT("_wall_hanging_sign");
		case EPl::CoralPlant: return N.EndsWith(TEXT("_fan")) ? N.LeftChop(4) + TEXT("_wall_fan") : FString();
		default: return FString();
		}
	}
	bool PlGameMaster(const FString& N) { return N.EndsWith(TEXT("command_block")) || N == TEXT("structure_block") || N == TEXT("jigsaw") || N == TEXT("test_block") || N == TEXT("test_instance_block"); } // GameMasterBlockItem
	bool PlTwoHigh(const FPlBlock& B) { return B.Kind == EPl::Door || B.Kind == EPl::SmallDripleaf || (B.Kind == EPl::DoublePlant && B.Name != TEXT("pitcher_plant")); }                         // DoubleHighBlockItem
}

void MCPlace_Warm() { PlTable(); }
bool MCPlace_OnFluid(const FString& Item) { return Item == TEXT("lily_pad") || Item == TEXT("frogspawn"); }

bool MCPlace_Compute(const FMCPlaceTry& T, FMCPlaced& Out) // BlockItem.place (:56-103)
{
	Out = FMCPlaced(); const FPlTable& Tab = PlTable(); const int32* Block = Tab.ByName.Find(PlItemBlock(T.Item)); if (!Block || !Tab.Blocks.Num()) return false; const FPlBlock& B = Tab.Blocks[*Block];
	FPlSim L(T); L.ItemBlock = *Block; L.Context(T.Clicked, FMath::Clamp(T.Face, 0, 5), T.At, T.bInside); if (!L.bReplace && !L.CanReplace(L.At(L.Rel))) return false; // canPlace
	if (B.Kind == EPl::Scaffolding) // ScaffoldingBlockItem.updatePlacementContext (:20-64): along or up an existing one
	{
		FIntVector P = L.Pos(); if (PlKind(L.At(P)) != EPl::Scaffolding) { if (L.ScaffoldDistance(P) == 7) return false; }
		else
		{
			const int32 D = T.bSneaking ? (L.bInside ? L.Face ^ 1 : L.Face) : L.Face == PUp ? L.Hor : PUp; bool bFound = false; P += GPlStep[D];
			for (int32 Far = 0; Far < 7 && L.W.Inside(P.Y);) { const uint32 S = L.At(P); if (PlKind(S) != EPl::Scaffolding) { bFound = L.CanReplace(S); break; } P += GPlStep[D]; if (D >= PNorth) ++Far; }
			if (!bFound) return false; L.Context(P, D, FVector(P.X + 0.5 + GPlStep[D].X * 0.5, P.Y + 0.5 + GPlStep[D].Y * 0.5, P.Z + 0.5 + GPlStep[D].Z * 0.5), false); // BlockPlaceContext.at
		}
	}
	if (PlGameMaster(B.Name) && !T.bGameMaster) return false;
	const FIntVector P = L.Pos(); uint32 S = PNone; const FString Wall = PlWallOf(B);
	if (Wall.IsEmpty()) { S = L.StateFor(*Block); if (S == PNone || (B.Kind != EPl::Scaffolding && !L.Survives(S, P))) return false; }
	else // StandingAndWallBlockItem.getPlacementState (:28-45), HangingSignItem
	{
		const int32 To = B.Kind == EPl::HangingSign ? PUp : PDown; const int32* WallBlock = Tab.ByName.Find(Wall); const uint32 OnWall = WallBlock ? L.StateFor(*WallBlock) : PNone;
		for (int32 i = 0; i < 6 && S == PNone; ++i) { const int32 D = L.Look[i]; if (D == (To ^ 1)) continue; const uint32 X = D == To ? L.StateFor(*Block) : OnWall; if (X != PNone && L.Survives(X, P) && (PlKind(X) != EPl::WallHangingSign || L.HangsBetween(X, P))) S = X; }
		if (S == PNone) return false;
	}
	if (T.Free && !T.Free(S, P)) return false;
	if (PlTwoHigh(B)) { const FIntVector A = P + GPlStep[PUp]; L.SetBlock(A, PlWater(L.At(A)) ? PlDef(TEXT("water")) : 0u, 27); } // DoubleHighBlockItem.placeBlock
	if (!L.SetBlock(P, S, 11)) return false;
	uint32 Now = L.At(P);
	if (PlIdx(Now) == PlIdx(S))
	{
		uint32 X = Now; for (const TPair<FString, FString>& V : T.StateTag) X = PlSet(X, *V.Key, *V.Value); if (X != Now) { L.SetBlock(P, X, 2); Now = X; } // updateBlockStateFromTag
		L.PlacedBy(P, Now); Now = L.At(P);
	}
	Out.Pos = P; Out.State = Now; Out.bCertain = L.bCertain;
	Out.Blocks.Add({ P, Now, T.World.At(P) }); for (const FMCPlaced::FChange& C : L.Done) if (C.Pos != P && C.State != C.Old) Out.Blocks.Add(C);
	return true;
}

static bool MCPl_NobodyIn(const UMCConnection& C, const FIntVector& P, TFunctionRef<bool(const FBox3d&)> Meets) // EntityGetter.isUnobstructed (:33-48): Meets says whether a body touches the shape
{
	if (!GMCPlayer.bSpectator && Meets(GMCPlayer.Bounds())) return false;
	for (const TPair<int32, FMCEntityRecord>& KV : C.EntityStore.Entities)
	{
		const FMCEntityRecord& E = KV.Value; const FVector At = E.GetRenderPos(); if (FMath::Abs(At.X - P.X) > 16.0 || FMath::Abs(At.Y - P.Y) > 16.0 || FMath::Abs(At.Z - P.Z) > 16.0) continue; FString Ty = E.TypeName; Ty.RemoveFromStart(TEXT("minecraft:"));
		if (!E.IsLiving() && !Ty.EndsWith(TEXT("_boat")) && !Ty.EndsWith(TEXT("_raft")) && !Ty.EndsWith(TEXT("minecart")) && Ty != TEXT("end_crystal") && Ty != TEXT("falling_block") && Ty != TEXT("tnt")) continue; // Entity.blocksBuilding
		if (Ty == TEXT("armor_stand")) if (const FMCMetaValue* F = E.Metadata.Find(MCKey::ArmorStand::DATA_CLIENT_FLAGS); F && (F->IntVal & 16)) continue; // ArmorStand.java:631: not a marker
		FVector Lo, Hi; if (!MCEntity_WorldBox(E, Lo, Hi)) { const FVector2f Sz = MCEntity_Box(E); Lo = FVector(At.X - Sz.X * 0.5, At.Y, At.Z - Sz.X * 0.5); Hi = FVector(At.X + Sz.X * 0.5, At.Y + Sz.Y, At.Z + Sz.X * 0.5); }
		if (Meets(FBox3d(Lo, Hi))) return false;
	}
	return true;
}
bool MCPlace_Clear(const UMCConnection& C, const FIntVector& P)
{
	const FVector Lo(P.X + 1.0e-7, P.Y + 1.0e-7, P.Z + 1.0e-7), Hi(P.X + 1 - 1.0e-7, P.Y + 1 - 1.0e-7, P.Z + 1 - 1.0e-7);
	return MCPl_NobodyIn(C, P, [&](const FBox3d& B) { return B.Min.X < Hi.X && B.Max.X > Lo.X && B.Min.Y < Hi.Y && B.Max.Y > Lo.Y && B.Min.Z < Hi.Z && B.Max.Z > Lo.Z; });
}
bool MCPlace_Survives(const FMCRuleWorld& W, uint32 State, const FIntVector& Pos) { if (!PlTable().Blocks.Num()) return true; FMCPlaceTry T; T.World = W; return FPlSim(T).Survives(State, Pos); }
bool MCPlace_Replaces(uint32 State) { FMCPlaceTry T; T.World.State = [](int32, int32, int32) { return 0u; }; return FPlSim(T).CanReplace(State); }
uint32 MCPlace_StateOf(const FString& Name, const TMap<FString, FString>& Props)
{
	const FPlTable& T = PlTable(); const int32* I = T.ByName.Find(Name.StartsWith(TEXT("minecraft:")) ? Name.Mid(10) : Name); if (!I) return MAX_uint32;
	uint32 S = T.Blocks[*I].Def; for (const TPair<FString, FString>& P : Props) S = PlSet(S, *P.Key, *P.Value); return S;
}

bool MCPlace_Predict(const UMCConnection& C, const UMCWorldManager* WM, const FMCBlockHit& Hit, const FString& Item, int32 Hand, FMCPlaced& Out)
{
	FMCPlaceTry T; T.World = MCBlockRules::World(C, WM); T.Clicked = FIntVector(Hit.PosX, Hit.PosY, Hit.PosZ); T.Face = Hit.Face; T.At = FVector((double)Hit.PosX + Hit.CursorX, (double)Hit.PosY + Hit.CursorY, (double)Hit.PosZ + Hit.CursorZ); T.bInside = Hit.bInside;
	T.Item = Item; T.Yaw = GMCPlayer.YRot; T.Pitch = GMCPlayer.XRot; T.bSneaking = GMCPlayer.bCrouching; T.bGameMaster = C.IsInstabuild() && C.IsGameMaster(); // Player.canUseGameMasterBlocks
	T.bCreakingActive = FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/creaking_active")) > 0.0f; T.InBorder = [](const FIntVector& P) { return MCAct_WithinBorder(P.X, P.Y, P.Z); };
	static const int32 Comp = [] { for (int32 i = 0; i < (int32)MCItemIcons::GCompTypeCount; ++i) if (FCStringAnsi::Strcmp(MCItemIcons::GCompTypes[i].Name, "block_state") == 0) return i; return -1; }(); TArray<uint8> Bytes; bool bGone = false;
	if (const TArray<uint8>& Patch = MCHandItem(Hand).Ext.Patch; Patch.Num() && Comp >= 0 && MCMenu_PatchValue(Patch, Comp, Bytes, bGone) && !bGone) { FMCReader R(Bytes.GetData(), Bytes.Num()); for (int32 n = R.ReadVarInt(); n > 0 && n < 64; --n) { const FString K = R.ReadUtf(); T.StateTag.Add(K, R.ReadUtf()); } } // BlockItemStateProperties.STREAM_CODEC
	T.Free = [&C](uint32 State, const FIntVector& P) // CollisionGetter.isUnobstructed
	{
		const FString& N = PlB(State).Name; if (N == TEXT("scaffolding") || N == TEXT("powder_snow") || PlShape(State).IsEmpty()) return true; // no shape for CollisionContext.placementContext
		return MCPl_NobodyIn(C, P, [&](const FBox3d& B) { const FBox3d In(B.Min + 1.0e-7, B.Max - 1.0e-7); return In.Min.X < In.Max.X && In.Min.Y < In.Max.Y && In.Min.Z < In.Max.Z && MCAct_CollidesWithState(State, P, In); });
	};
	return MCPlace_Compute(T, Out);
}
