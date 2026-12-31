#include "World/MCBlock.h"
#include "Net/MCTagStore.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"

namespace MCBlk
{
extern const TCHAR* const Sounds[] = { TEXT("harp"), TEXT("basedrum"), TEXT("bass"), TEXT("snare"), TEXT("hat"), TEXT("guitar"), TEXT("bell"), TEXT("iron_xylophone"), TEXT("flute"), TEXT("cow_bell"), TEXT("pling"), TEXT("didgeridoo"), TEXT("bit"), TEXT("skeleton"), TEXT("wither_skeleton"), TEXT("zombie"), TEXT("custom_head"), TEXT("creeper"), TEXT("dragon"), TEXT("piglin"),
	TEXT("banjo"), TEXT("chime"), TEXT("xylophone"), TEXT("trumpet"), TEXT("trumpet_exposed"), TEXT("trumpet_weathered"), TEXT("trumpet_oxidized") }; // what a note block above it plays; 13 to 19: heads, which sound from above

namespace
{
const char SoundRuns[] = "a7b4ab13c10ab2a5d7b11ca31c16ae2ba4bc32a48f18aghba15c2b4a2b2ca2bac2ab12c2ab37caba11c2b12aia2cbja2b4ak5a16e11c4bab6a3c18ael8ac3b2a9bab6a2b4a4b2am3cae2b44anaoapaqarasat4ac3acaba4ba17b16e8c4a9beu16a2b6v6a32c4b12c17b30c3a5b9avbabwab17a64b16d6a15b5a5b5a5b7ae6a40ba2c2b2ca2cb11a2ca4cb4a4cb7a14c2a6c4aca2c4a2b5a15ba4b35av5a54be8axyz{xyz{2bxyz{xyz{xyz{xyz{xyz{xyz{xyz{xyz{56abv2b16a20ba4b6ab2a2bd8a"; // by the order of the blocks: a letter, and how many in a row

// Names; "*_slab" is every name with that end, but no flower pots. Later rows win over earlier ones.
const struct { EF Family; const TCHAR *Names, *Ground; } Families[] =
{
	{ EF::Plant, TEXT("*_sapling short_grass fern bush red_shrub dandelion golden_dandelion torchflower poppy blue_orchid allium azure_bluet *_tulip oxeye_daisy cornflower lily_of_the_valley open_eyeblossom closed_eyeblossom firefly_bush sweet_berry_bush"), TEXT("supports_vegetation") },
	{ EF::Plant, TEXT("dead_bush short_dry_grass tall_dry_grass"), TEXT("supports_dry_vegetation") }, { EF::Plant, TEXT("azalea flowering_azalea"), TEXT("supports_azalea") }, { EF::Plant, TEXT("wither_rose"), TEXT("supports_wither_rose") }, { EF::Plant, TEXT("nether_wart"), TEXT("supports_nether_wart") }, { EF::Plant, TEXT("warped_fungus"), TEXT("supports_warped_fungus") },
	{ EF::Plant, TEXT("crimson_fungus"), TEXT("supports_crimson_fungus") }, { EF::Plant, TEXT("warped_roots"), TEXT("supports_warped_roots") }, { EF::Plant, TEXT("crimson_roots"), TEXT("supports_crimson_roots") }, { EF::Plant, TEXT("nether_sprouts"), TEXT("supports_nether_sprouts") }, { EF::Plant, TEXT("pumpkin_stem"), TEXT("supports_pumpkin_stem") }, { EF::Plant, TEXT("melon_stem"), TEXT("supports_melon_stem") },
	{ EF::Pitcher, TEXT("wheat carrots potatoes beetroots torchflower_crop pitcher_crop"), TEXT("supports_crops") }, { EF::PlantTall, TEXT("sunflower lilac rose_bush peony tall_grass large_fern pitcher_plant"), TEXT("supports_vegetation") }, { EF::Petals, TEXT("pink_petals wildflowers"), TEXT("supports_vegetation") }, { EF::Petals, TEXT("leaf_litter"), nullptr },
	{ EF::Mushroom, TEXT("brown_mushroom red_mushroom") }, { EF::Cactus, TEXT("cactus cactus_flower") }, { EF::FruitStem, TEXT("attached_pumpkin_stem attached_melon_stem") }, { EF::SmallLeaf, TEXT("small_dripleaf") }, { EF::BigLeaf, TEXT("big_dripleaf") }, { EF::WaterLeaf, TEXT("lily_pad"), TEXT("supports_lily_pad") }, { EF::WaterLeaf, TEXT("frogspawn"), TEXT("supports_frogspawn") }, { EF::SeaGrass, TEXT("seagrass") }, { EF::Pickle, TEXT("sea_pickle") },
	{ EF::Propagule, TEXT("mangrove_propagule") }, { EF::BambooShoot, TEXT("bamboo_sapling"), TEXT("supports_bamboo") }, { EF::Bamboo, TEXT("bamboo"), TEXT("supports_bamboo") }, { EF::Shoot, TEXT("kelp weeping_vines twisting_vines cave_vines") }, { EF::ShootBody, TEXT("kelp_plant weeping_vines_plant twisting_vines_plant cave_vines_plant") }, { EF::Reed, TEXT("sugar_cane") }, { EF::ChorusFlower, TEXT("chorus_flower") }, { EF::ChorusPlant, TEXT("chorus_plant") },
	{ EF::Cocoa, TEXT("cocoa") }, { EF::Spore, TEXT("spore_blossom") }, { EF::Moss, TEXT("pale_hanging_moss") }, { EF::Vine, TEXT("vine") }, { EF::Lichen, TEXT("glow_lichen resin_clump sculk_vein") }, { EF::Carpet, TEXT("*_carpet") }, { EF::MossCarpet, TEXT("pale_moss_carpet") }, { EF::Leaves, TEXT("*_leaves") }, { EF::Fungus, TEXT("*_mushroom_block mushroom_stem") }, { EF::Snow, TEXT("snow") }, { EF::Snowy, TEXT("grass_block podzol mycelium") },
	{ EF::Ground, TEXT("farmland dirt_path") }, { EF::CoralFan, TEXT("*_coral *_coral_fan") }, { EF::Shelf, TEXT("*_coral_wall_fan wall_torch *_wall_torch shelf_mushroom") }, { EF::Hook, TEXT("tripwire_hook") }, { EF::Spike, TEXT("icicle pointed_dripstone sulfur_spike") }, { EF::Bed, TEXT("*_bed") }, { EF::Head, TEXT("*_skull *_head") }, { EF::HeadWall, TEXT("*_wall_skull *_wall_head") }, { EF::None, TEXT("piston_head") },
	{ EF::Banner, TEXT("*_banner") }, { EF::Sign, TEXT("*_sign") }, { EF::Post, TEXT("*_wall_banner *_wall_sign") }, { EF::Hanging, TEXT("*_hanging_sign") }, { EF::HangingWall, TEXT("*_wall_hanging_sign") }, { EF::Torch, TEXT("torch soul_torch copper_torch redstone_torch") }, { EF::Lantern, TEXT("lantern soul_lantern *copper_lantern") }, { EF::Candle, TEXT("candle *_candle") }, { EF::Campfire, TEXT("campfire soul_campfire") }, { EF::Fire, TEXT("fire") },
	{ EF::Plate, TEXT("*_pressure_plate") }, { EF::Rail, TEXT("rail *_rail") }, { EF::Diode, TEXT("repeater comparator") }, { EF::Lever, TEXT("lever *_button grindstone") }, { EF::Wire, TEXT("redstone_wire") }, { EF::Thread, TEXT("tripwire") }, { EF::Powered, TEXT("redstone_lamp *_shelf") }, { EF::Crafter, TEXT("crafter") }, { EF::Jigsaw, TEXT("jigsaw") }, { EF::Jukebox, TEXT("jukebox") }, { EF::Note, TEXT("note_block") }, { EF::Heart, TEXT("creaking_heart") },
	{ EF::Sulfur, TEXT("potent_sulfur") }, { EF::EndRod, TEXT("end_rod") }, { EF::Bell, TEXT("bell") }, { EF::Chest, TEXT("chest trapped_chest") }, { EF::CopperChest, TEXT("*copper_chest") }, { EF::Door, TEXT("*_door") }, { EF::Trapdoor, TEXT("*_trapdoor") }, { EF::Fence, TEXT("*_fence") }, { EF::Gate, TEXT("*_fence_gate") }, { EF::Wall, TEXT("*_wall") }, { EF::Bars, TEXT("*_pane *_bars") }, { EF::Stairs, TEXT("*_stairs") }, { EF::Slab, TEXT("*_slab") },
	{ EF::Ladder, TEXT("ladder") }, { EF::Bud, TEXT("*_bud amethyst_cluster ice_crystal") }, { EF::Roots, TEXT("hanging_roots") }, { EF::LeafStem, TEXT("big_dripleaf_stem") }, { EF::Scaffold, TEXT("scaffolding") }, { EF::Eggs, TEXT("turtle_egg") }, { EF::Cake, TEXT("cake") }, { EF::Powder, TEXT("*_concrete_powder") },
};
const struct { ETurn Turns; const TCHAR* Names; } Turning[] =
{
	{ ETurn::Back, TEXT("furnace smoker blast_furnace bee_nest beehive chiseled_bookshelf carved_pumpkin jack_o_lantern *copper_golem_statue repeater comparator dried_ghast end_portal_frame ender_chest *_glazed_terracotta lectern loom *_shelf stonecutter vault small_dripleaf big_dripleaf pink_petals wildflowers leaf_litter") },
	{ ETurn::Ahead, TEXT("calibrated_sculk_sensor campfire soul_campfire decorated_pot *_door *_fence_gate *_stairs *_bed") }, { ETurn::Side, TEXT("anvil chipped_anvil damaged_anvil") }, { ETurn::Look, TEXT("observer") }, { ETurn::LookBack, TEXT("barrel command_block repeating_command_block chain_command_block dispenser dropper piston sticky_piston") },
	{ ETurn::Face, TEXT("shulker_box *_shulker_box *lightning_rod *_bud amethyst_cluster ice_crystal end_rod") }, { ETurn::FaceBack, TEXT("hopper") },
};
const struct { uint8 Flag; const TCHAR* Names; } Flagged[] =
{
	{ NeverCarries, TEXT("*_leaves glass sticky_piston piston tnt ice glowstone *_stained_glass beacon redstone_block sea_lantern chorus_flower frosted_ice brittle_ice observer tinted_glass *copper_grate *copper_bulb") }, { Carries, TEXT("soul_sand mud") }, { Loose, TEXT("*_leaves barrier carved_pumpkin jack_o_lantern melon pumpkin shulker_box *_shulker_box") },
	{ GivesPower, TEXT("detector_rail redstone_wire lever *_pressure_plate redstone_torch redstone_wall_torch *_button jukebox repeater comparator tripwire_hook trapped_chest daylight_detector redstone_block observer lectern target sculk_sensor calibrated_sculk_sensor *lightning_rod") },
	{ Heavy, TEXT("cobweb moving_piston oak_fence cake iron_chain turtle_egg dried_ghast conduit bamboo_sapling bamboo bell lantern soul_lantern amethyst_cluster sculk_vein icicle pointed_dripstone sulfur_spike shulker_box *_shulker_box *_sign *_pressure_plate *_fence_gate *_banner *_wall *_amethyst_bud *copper_chain *copper_lantern *lightning_rod dead_tube_* dead_brain_* dead_bubble_* dead_fire_* dead_horn_*") },
	{ Frail, TEXT("ladder snow end_rod chorus_plant chorus_flower azalea flowering_azalea big_dripleaf scaffolding") },
};

FString Usual(const FString& N, const FString& Key, const TArray<FString>& Values)
{
	const auto Ends = [&N](const TCHAR* E) { return N.EndsWith(E); };
	if (Values.Contains(TEXT("false")))
	{
		const bool bSea = N.Contains(TEXT("_coral")) || N == TEXT("sea_pickle") || N == TEXT("conduit"), bBurns = Ends(TEXT("campfire")) || (N.StartsWith(TEXT("redstone_")) && Ends(TEXT("torch"))), bCap = Ends(TEXT("_mushroom_block")) || N == TEXT("mushroom_stem");
		return bCap || Key == TEXT("enabled") || Key == TEXT("drag") || Key == TEXT("tip") || (Key == TEXT("waterlogged") && bSea) || (Key == TEXT("lit") && bBurns) || (Key == TEXT("up") && Ends(TEXT("_wall"))) || (Key == TEXT("bottom") && N == TEXT("pale_moss_carpet")) ? TEXT("true") : TEXT("false");
	}
	if (Key == TEXT("facing"))
	{
		if (N == TEXT("hopper")) return TEXT("down"); if (N == TEXT("observer")) return TEXT("south");
		if (Values.Contains(TEXT("up")) && (N == TEXT("end_rod") || N == TEXT("ice_crystal") || N.StartsWith(TEXT("amethyst_")) || Ends(TEXT("shulker_box")) || Ends(TEXT("_bud")) || Ends(TEXT("lightning_rod")))) return TEXT("up");
	}
	if (Key == TEXT("level") && N == TEXT("light")) return TEXT("15"); if (Key == TEXT("distance")) return Values.Last(); if (Key == TEXT("rotation")) return Ends(TEXT("_skull")) || Ends(TEXT("_head")) ? TEXT("0") : TEXT("8");
	for (const TCHAR* W : { TEXT("y"), TEXT("lower"), TEXT("bottom"), TEXT("foot"), TEXT("none"), TEXT("tip"), TEXT("north_up"), TEXT("wall"), TEXT("load"), TEXT("north") }) if (Values.Contains(W)) return W; return Values[0];
}
}

void FKinds::Find(const TCHAR* Names, TFunctionRef<void(int32)> Do) const
{
	TArray<FString> List; FString(Names).ParseIntoArrayWS(List); for (const FString& N : List)
	{
		const bool bEnd = N[0] == '*', bStart = N.EndsWith(TEXT("*")); if (!bEnd && !bStart) { if (const int32* I = ByName.Find(N)) Do(*I); continue; } const FString Part = bEnd ? N.Mid(1) : N.LeftChop(1);
		for (int32 I = 0; I < All.Num(); ++I) if (const FString& Is = All[I].Name; bEnd ? Is.EndsWith(Part, ESearchCase::CaseSensitive) && !Is.StartsWith(TEXT("potted_")) : Is.StartsWith(Part, ESearchCase::CaseSensitive)) Do(I);
	}
}
FKinds::FKinds()
{
	const TArray<FMCBlockState>& S = GMCBlockRegistry.States; Of.SetNumUninitialized(S.Num());
	for (int32 I = 0; I < S.Num(); ++I) { if (!I || S[I].BlockIdx != S[I - 1].BlockIdx) { FKind& K = All.AddDefaulted_GetRef(); K.Name = S[I].Name; K.First = I; ByName.Add(K.Name, All.Num() - 1); } Of[I] = (uint16)(All.Num() - 1); ++All.Last().Num; }
	for (FKind& K : All) // a block's states are all combinations of what it can be: each key changes every Stride states
	{
		K.Fresh = K.First;
		for (const auto& P : S[K.First].Props)
		{
			FSetting& Q = K.Keys.AddDefaulted_GetRef(); Q.Name = P.Key; const auto At = [&](uint32 I) -> const FString& { return S[K.First + I].Props.FindChecked(P.Key); };
			Q.Values.Add(P.Value); while (Q.Stride < K.Num && At(Q.Stride) == P.Value) ++Q.Stride; for (uint32 I = Q.Stride; I < K.Num && At(I) != P.Value; I += Q.Stride) Q.Values.Add(At(I));
			K.Fresh += Q.Stride * FMath::Max(Q.Values.Find(Usual(K.Name, P.Key, Q.Values)), 0);
		}
	}
	for (const auto& F : Families) Find(F.Names, [&](int32 I) { All[I].Family = F.Family; All[I].Ground = F.Ground; }); for (const auto& T : Turning) Find(T.Names, [&](int32 I) { All[I].Turns = T.Turns; }); for (const auto& F : Flagged) Find(F.Names, [&](int32 I) { All[I].Flags |= F.Flag; });
	if (All.Num() == 1311) { int32 At = 0; for (const char* C = SoundRuns; *C;) { int32 N = 0; while (*C >= '0' && *C <= '9') N = N * 10 + *C++ - '0'; for (N = FMath::Max(N, 1); N > 0 && At < All.Num(); --N) All[At++].Sound = (uint8)(*C - 'a'); ++C; } }
}
const FKinds& FKinds::Get() { static TUniquePtr<FKinds> K; if (!K || K->Of.Num() != GMCBlockRegistry.States.Num()) { K = MakeUnique<FKinds>(); K->Weigh(); } return *K; } // first the names, then what the blocks are like, which already asks for them

// ---- shapes ----

void BoxesOf(const FMCVoxelShape& V, const FVector& At, FBoxes& Out)
{
	for (int32 X = 0; X + 1 < V.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < V.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < V.C[2].Num(); ++Z) if (V.IsFull(X, Y, Z)) Out.Add(FBox3d(FVector(V.C[0][X], V.C[1][Y], V.C[2][Z]) + At, FVector(V.C[0][X + 1], V.C[1][Y + 1], V.C[2][Z + 1]) + At));
}
FBox3d BoundsOf(const FMCVoxelShape& V) { FBoxes L; BoxesOf(V, FVector::ZeroVector, L); FBox3d B(ForceInit); for (const FBox3d& One : L) B += One; return B; }

bool Covered(const FBox3d& Room, TConstArrayView<FBox3d> By) // takes the first box out of the room; what is left around it must be covered by the others
{
	constexpr double E = 1e-6; for (int32 I = 0; I < By.Num(); ++I)
	{
		const FBox3d& B = By[I]; bool bMeets = true; for (int32 A = 0; A < 3; ++A) bMeets &= B.Min[A] < Room.Max[A] - E && B.Max[A] > Room.Min[A] + E; if (!bMeets) continue; FBox3d Rest = Room; const auto Others = By.RightChop(I + 1);
		for (int32 A = 0; A < 3; ++A)
		{
			if (Rest.Min[A] < B.Min[A] - E) { FBox3d Part = Rest; Part.Max[A] = Rest.Min[A] = B.Min[A]; if (!Covered(Part, Others)) return false; }
			if (Rest.Max[A] > B.Max[A] + E) { FBox3d Part = Rest; Part.Min[A] = Rest.Max[A] = B.Max[A]; if (!Covered(Part, Others)) return false; }
		}
		return true;
	}
	return false;
}
static bool Covers(TConstArrayView<FBox3d> Boxes, int32 Side, const FBox2d& R) // a thin layer just inside that side
{
	constexpr double Thin = 1e-4; const int32 A = Side < 2 ? 1 : Side < 4 ? 2 : 0; FBox3d Room; Room.Min[A] = Side & 1 ? 1 - Thin : 0; Room.Max[A] = Side & 1 ? 1 : Thin; const int32 U = A ? 0 : 1, W = A == 2 ? 1 : 2; Room.Min[U] = R.Min.X; Room.Max[U] = R.Max.X; Room.Min[W] = R.Min.Y; Room.Max[W] = R.Max.Y; return Covered(Room, Boxes);
}
bool Covers(const FMCVoxelShape& V, int32 Side, const FBox2d& R) { FBoxes L; BoxesOf(V, FVector::ZeroVector, L); return Covers(L, Side, R); }

void FKinds::Weigh() // the facts of every state; few shapes are shared by many states
{
	const FMCPhysicsData& D = FMCPhysicsData::Get(); static const FMCVoxelShape Chorus = FMCVoxelShape::Box(0.0625, 0, 0.0625, 0.9375, 0.9375, 0.9375), GateX = FMCVoxelShape::Box(0.375, 0.3125, 0, 0.625, 1.5, 1), GateZ = FMCVoxelShape::Box(0, 0.3125, 0.375, 1, 1.5, 0.625);
	const auto Carries = [&D](FB B) -> const FMCVoxelShape& // what other things can stand on is not always what one bumps into
	{
		const FString& N = B.Name(); switch (B.Kind().Family) { case EF::Leaves: return D.Empty; case EF::Snow: case EF::Hanging: case EF::HangingWall: return D.Outline(B.Id); case EF::ChorusFlower: return Chorus; case EF::Gate: return B.On(TEXT("open")) ? D.Empty : Line(B.Way()) == 2 ? GateX : GateZ; default: break; }
		return N == TEXT("honey_block") || N == TEXT("mud") || N == TEXT("soul_sand") || N.EndsWith(TEXT("shulker_box")) ? D.Cube : B.Shape();
	};
	const auto Look = [](const FMCVoxelShape& Body, const FMCVoxelShape& Top)
	{
		uint16 F = 0; FBoxes L, T; BoxesOf(Body, FVector::ZeroVector, L); BoxesOf(Top, FVector::ZeroVector, T); const FBox2d All({ 0, 0 }, { 1, 1 }), Mid({ 0.4375, 0.4375 }, { 0.5625, 0.5625 }); for (int32 S = 0; S < 6; ++S) if (Covers(L, S, All)) F |= FullDown << S; if (Covered(FBox3d(FVector(0), FVector(1)), L)) F |= Filled;
		if (Covers(T, Up, Mid)) F |= MiddleOver; if (Covers(T, Down, Mid)) F |= MiddleUnder; constexpr double E = 0.125; if (Covers(T, Up, FBox2d({ 0, 0 }, { E, 1 })) && Covers(T, Up, FBox2d({ 1 - E, 0 }, { 1, 1 })) && Covers(T, Up, FBox2d({ 0, 0 }, { 1, E })) && Covers(T, Up, FBox2d({ 0, 1 - E }, { 1, 1 }))) F |= Rim;
		FBox3d B(ForceInit); for (const FBox3d& One : L) { B += One; if (One.Min.Y < 1 - 1e-6 && One.Max.Y > 1 - 1e-6) F |= TopTouch; } const FVector Size = L.Num() ? B.GetSize() : FVector::ZeroVector; if (L.Num() && ((Size.X + Size.Y + Size.Z) / 3 >= 0.7291666666666666 || Size.Y >= 1)) F |= Massive; return F;
	};
	Facts.SetNumUninitialized(Of.Num()); TMap<TPair<const void*, const void*>, uint16> Seen;
	for (const FKind& K : All) for (uint32 Id = K.First; Id < K.First + K.Num; ++Id)
	{
		const FB B{ Id }; const FMCVoxelShape &Body = B.Shape(), &Top = Carries(B); uint16* Known = Seen.Find({ &Body, &Top }); uint16 F = Known ? *Known : Seen.Add({ &Body, &Top }, Look(Body, Top)); if (B.Firm(Up)) F |= MiddleOver | Rim; if (B.Firm(Down)) F |= MiddleUnder; if (K.Flags & Heavy) F |= Massive; else if (K.Flags & Frail) F &= ~Massive; if (!Id || B.Body().Has(MCPHYS_AIR)) F |= IsAir; Facts[Id] = F;
	}
}

// ---- groups ----

bool Tagged(int32 Nr, const TCHAR* Tag) // one bit for each block, until the server sends its groups again
{
	static uint32 Stamp = 0; static TMap<FString, TBitArray<>> Known; if (Stamp != GMCTags.Stamp) { Stamp = GMCTags.Stamp; Known.Reset(); } const uint32 Hash = GetTypeHash(FStringView(Tag)); TBitArray<>* B = Known.FindByHash(Hash, Tag);
	if (!B) { B = &Known.Add(Tag); B->Init(false, FKinds::Get().All.Num()); if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:block"), Tag)) for (const int32 I : *Ids) if (B->IsValidIndex(I)) (*B)[I] = true; } return B->IsValidIndex(Nr) && (*B)[Nr];
}
bool FB::GivesWay() const { return Air() || MCAmbientParticles::IsReplaceable(Id); }
bool FB::Burns() const { return MCAmbientParticles::IsFlammable(Id); }
}
