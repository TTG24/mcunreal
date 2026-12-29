#include "World/MCAmbientParticles.h"
#include "Entity/MCEyeHeight.h" // Q485b: MCEntity_TypeEyeHeight — EntityTypes eye height table
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "Player/MCActions.h" // Q450: FMCGameplayData::EntitySize (MCActions.h:25 width, height) for the conduit target particle
#include "World/MCParticleHooks.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

namespace
{
	enum EPart : uint8 { P_None, P_Candle, P_CandleCake, P_Fire, P_SoulFire, P_Beehive, P_BlastFurnace, P_Furnace, P_Smoker, P_BrewingStand, P_Brushable, P_Falling, P_BubbleColumn, P_Campfire, P_CryingObsidian,
		P_DriedGhast, P_EnchantingTable, P_EnderChest, P_EndGateway, P_EndPortal, P_EndRod, P_Leaves, P_TintedLeaves, P_AzaleaLeaves, P_CherryLeaves, P_PaleLeaves, P_PoplarLeaves, P_Firefly, P_Icicle, P_Lever, P_LightningRod,
		P_Mycelium, P_NetherPortal, P_Dripstone, P_Sulfur, P_RedstoneOre, P_RedstoneTorch, P_RedstoneWallTorch, P_Wire, P_Repeater, P_Anchor, P_SculkSensor, P_SporeBlossom, P_Torch, P_WallTorch, P_WetSponge, P_WitherRose };

	// FireBlock.bootStrap: every block with ignite odds. Wool, wool slabs, wool stairs and carpets of all colours are matched by their ending.
	const TCHAR* GFlammable = TEXT("acacia_fence acacia_fence_gate acacia_leaves acacia_log acacia_planks acacia_shelf acacia_slab acacia_stairs acacia_wood ")
		TEXT("allium azalea azalea_leaves azure_bluet bamboo bamboo_block bamboo_fence bamboo_fence_gate bamboo_mosaic ")
		TEXT("bamboo_mosaic_slab bamboo_mosaic_stairs bamboo_planks bamboo_shelf bamboo_slab bamboo_stairs bee_nest beehive big_dripleaf ")
		TEXT("big_dripleaf_stem birch_fence birch_fence_gate birch_leaves birch_log birch_planks birch_shelf birch_slab birch_stairs ")
		TEXT("birch_wood blue_orchid bookshelf bush cactus_flower cave_vines cave_vines_plant cherry_fence cherry_fence_gate ")
		TEXT("cherry_leaves cherry_log cherry_planks cherry_shelf cherry_slab cherry_stairs cherry_wood closed_eyeblossom coal_block ")
		TEXT("composter cornflower dandelion dark_oak_fence dark_oak_fence_gate dark_oak_leaves dark_oak_log dark_oak_planks dark_oak_shelf ")
		TEXT("dark_oak_slab dark_oak_stairs dark_oak_wood dead_bush dried_kelp_block fern firefly_bush flowering_azalea flowering_azalea_leaves ")
		TEXT("glow_lichen golden_dandelion hanging_roots hay_block jungle_fence jungle_fence_gate jungle_leaves jungle_log jungle_planks ")
		TEXT("jungle_shelf jungle_slab jungle_stairs jungle_wood large_fern leaf_litter lectern lilac lily_of_the_valley ")
		TEXT("mangrove_fence mangrove_fence_gate mangrove_leaves mangrove_log mangrove_planks mangrove_roots mangrove_shelf mangrove_slab mangrove_stairs ")
		TEXT("mangrove_wood oak_fence oak_fence_gate oak_leaves oak_log oak_planks oak_shelf oak_slab oak_stairs ")
		TEXT("oak_wood open_eyeblossom orange_poplar_leaves orange_tulip oxeye_daisy pale_hanging_moss pale_moss_block pale_oak_fence pale_oak_fence_gate ")
		TEXT("pale_oak_leaves pale_oak_log pale_oak_planks pale_oak_shelf pale_oak_slab pale_oak_stairs pale_oak_wood peony pink_petals ")
		TEXT("pink_tulip pitcher_plant poplar_fence poplar_fence_gate poplar_log poplar_planks poplar_shelf poplar_slab poplar_stairs ")
		TEXT("poplar_wood poppy red_poplar_leaves red_shrub red_tulip rose_bush scaffolding short_dry_grass short_grass ")
		TEXT("small_dripleaf spore_blossom spruce_fence spruce_fence_gate spruce_leaves spruce_log spruce_planks spruce_shelf spruce_slab ")
		TEXT("spruce_stairs spruce_wood straw_bed stripped_acacia_log stripped_acacia_wood stripped_bamboo_block stripped_birch_log stripped_birch_wood stripped_cherry_log ")
		TEXT("stripped_cherry_wood stripped_dark_oak_log stripped_dark_oak_wood stripped_jungle_log stripped_jungle_wood stripped_mangrove_log stripped_mangrove_wood stripped_oak_log stripped_oak_wood ")
		TEXT("stripped_pale_oak_log stripped_pale_oak_wood stripped_poplar_log stripped_poplar_wood stripped_spruce_log stripped_spruce_wood sunflower sweet_berry_bush tall_dry_grass ")
		TEXT("tall_grass target tnt torchflower vine white_tulip wildflowers wither_rose yellow_poplar_leaves ");
	// BlockBehaviour.Properties.replaceable(), without air.
	const TCHAR* GReplaceable = TEXT("water lava short_grass fern dead_bush bush red_shrub short_dry_grass tall_dry_grass seagrass tall_seagrass fire soul_fire snow vine glow_lichen resin_clump light tall_grass large_fern structure_void ")
		TEXT("bubble_column warped_roots nether_sprouts crimson_roots leaf_litter hanging_roots");

	struct FTable // per state id
	{
		TArray<uint8> K, F; enum { Flammable = 1, Replaceable = 2, Impermeable = 4, Air = 8, Barrier = 16, Light = 32, Bookshelf = 64, Waterlogged = 128 };
		FTable()
		{
			auto Set = [](const TCHAR* L) { TArray<FString> A; FString(L).ParseIntoArray(A, TEXT(" ")); return TSet<FString>(A); }; const TSet<FString> Burn = Set(GFlammable), Repl = Set(GReplaceable);
			const TArray<FMCBlockState>& S = GMCBlockRegistry.States; K.SetNumZeroed(S.Num()); F.SetNumZeroed(S.Num());
			for (int32 i = 0; i < S.Num(); ++i)
			{
				const FString& N = S[i].Name; auto Is = [&](const TCHAR* Key, const TCHAR* V) { const FString* P = S[i].Props.Find(Key); return P && *P == V; }; auto End = [&](const TCHAR* E) { return N.EndsWith(E, ESearchCase::CaseSensitive); };
				const bool bLit = Is(TEXT("lit"), TEXT("true")), bWet = Is(TEXT("waterlogged"), TEXT("true")); uint8 X = P_None, Fl = 0;
				if (N == TEXT("air") || N == TEXT("cave_air") || N == TEXT("void_air")) Fl |= Air | Replaceable;
				if (!bWet && (Burn.Contains(N) || End(TEXT("_wool")) || End(TEXT("_carpet")) || End(TEXT("_wool_slab")) || End(TEXT("_wool_stairs"))) && N != TEXT("moss_carpet")) Fl |= Flammable;
				if (Repl.Contains(N)) Fl |= Replaceable; if (End(TEXT("_stained_glass")) || N == TEXT("glass") || N == TEXT("tinted_glass") || N == TEXT("barrier")) Fl |= Impermeable;
				if (N == TEXT("barrier")) Fl |= Barrier; if (N == TEXT("light")) Fl |= Light; if (N == TEXT("bookshelf")) Fl |= Bookshelf; if (bWet) Fl |= Waterlogged;
				if (End(TEXT("candle"))) X = bLit ? P_Candle : P_None; else if (End(TEXT("candle_cake"))) X = bLit ? P_CandleCake : P_None;
				else if (N == TEXT("fire")) X = P_Fire; else if (N == TEXT("soul_fire")) X = P_SoulFire;
				else if (N == TEXT("beehive") || N == TEXT("bee_nest")) X = Is(TEXT("honey_level"), TEXT("5")) ? P_Beehive : P_None;
				else if (N == TEXT("blast_furnace")) X = bLit ? P_BlastFurnace : P_None; else if (N == TEXT("furnace")) X = bLit ? P_Furnace : P_None; else if (N == TEXT("smoker")) X = bLit ? P_Smoker : P_None;
				else if (N == TEXT("brewing_stand")) X = P_BrewingStand; else if (N == TEXT("suspicious_sand") || N == TEXT("suspicious_gravel")) X = P_Brushable;
				else if (N == TEXT("sand") || N == TEXT("red_sand") || N == TEXT("gravel") || End(TEXT("_concrete_powder")) || N == TEXT("anvil") || End(TEXT("_anvil")) || N == TEXT("dragon_egg")) X = P_Falling;
				else if (N == TEXT("bubble_column")) X = P_BubbleColumn; else if (N == TEXT("campfire")) X = bLit ? P_Campfire : P_None; else if (N == TEXT("crying_obsidian")) X = P_CryingObsidian;
				else if (N == TEXT("dried_ghast")) X = P_DriedGhast; else if (N == TEXT("enchanting_table")) X = P_EnchantingTable; else if (N == TEXT("ender_chest")) X = P_EnderChest;
				else if (N == TEXT("end_gateway")) X = P_EndGateway; else if (N == TEXT("end_portal")) X = P_EndPortal; else if (N == TEXT("end_rod")) X = P_EndRod;
				else if (N == TEXT("azalea_leaves") || N == TEXT("flowering_azalea_leaves")) X = P_AzaleaLeaves; else if (N == TEXT("cherry_leaves")) X = P_CherryLeaves; else if (N == TEXT("pale_oak_leaves")) X = P_PaleLeaves;
				else if (End(TEXT("_poplar_leaves"))) X = P_PoplarLeaves; else if (N == TEXT("spruce_leaves")) X = P_Leaves; else if (End(TEXT("_leaves"))) X = P_TintedLeaves;
				else if (N == TEXT("firefly_bush")) X = P_Firefly; else if (N == TEXT("lever")) X = Is(TEXT("powered"), TEXT("true")) ? P_Lever : P_None; else if (End(TEXT("lightning_rod"))) X = P_LightningRod;
				else if (N == TEXT("icicle") || N == TEXT("pointed_dripstone")) X = Is(TEXT("vertical_direction"), TEXT("down")) && Is(TEXT("thickness"), TEXT("tip")) && !bWet ? (N == TEXT("icicle") ? P_Icicle : P_Dripstone) : P_None;
				else if (N == TEXT("mycelium")) X = P_Mycelium; else if (N == TEXT("nether_portal")) X = P_NetherPortal; else if (N == TEXT("potent_sulfur")) X = Is(TEXT("potent_sulfur_state"), TEXT("dry")) ? P_None : P_Sulfur;
				else if (N == TEXT("redstone_ore") || N == TEXT("deepslate_redstone_ore")) X = bLit ? P_RedstoneOre : P_None; else if (N == TEXT("redstone_torch")) X = bLit ? P_RedstoneTorch : P_None; else if (N == TEXT("redstone_wall_torch")) X = bLit ? P_RedstoneWallTorch : P_None;
				else if (N == TEXT("redstone_wire")) X = Is(TEXT("power"), TEXT("0")) ? P_None : P_Wire; else if (N == TEXT("repeater")) X = Is(TEXT("powered"), TEXT("true")) ? P_Repeater : P_None;
				else if (N == TEXT("respawn_anchor")) X = Is(TEXT("charges"), TEXT("0")) ? P_None : P_Anchor; else if (N == TEXT("sculk_sensor") || N == TEXT("calibrated_sculk_sensor")) X = Is(TEXT("sculk_sensor_phase"), TEXT("active")) ? P_SculkSensor : P_None;
				else if (N == TEXT("spore_blossom")) X = P_SporeBlossom; else if (N == TEXT("torch") || N == TEXT("soul_torch") || N == TEXT("copper_torch")) X = P_Torch; else if (End(TEXT("wall_torch"))) X = P_WallTorch;
				else if (N == TEXT("wet_sponge")) X = P_WetSponge; else if (N == TEXT("wither_rose")) X = P_WitherRose;
				K[i] = X; F[i] = Fl;
			}
		}
		uint8 Kind(uint32 S) const { return K.IsValidIndex((int32)S) ? K[S] : (uint8)P_None; } bool Has(uint32 S, uint8 M) const { return F.IsValidIndex((int32)S) && (F[S] & M); }
	};
	const FTable& Table() { static const FTable T; return T; }

	const FString& Prop(uint32 S, const TCHAR* Key) { static const FString None; const FMCBlockState* B = GMCBlockRegistry.GetState(S); const FString* V = B ? B->Props.Find(Key) : nullptr; return V ? *V : None; }
	const FString& NameOf(uint32 S) { static const FString None; const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B ? B->Name : None; }
	const FIntVector GStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; // Direction ordinals
	FIntVector Facing(uint32 S, const TCHAR* Key = TEXT("facing")) { const FString& V = Prop(S, Key); return GStep[V == TEXT("down") ? 0 : V == TEXT("up") ? 1 : V == TEXT("south") ? 3 : V == TEXT("west") ? 4 : V == TEXT("east") ? 5 : 2]; }

	struct FBounds { double Min[3] = { INFINITY, INFINITY, INFINITY }, Max[3] = { -INFINITY, -INFINITY, -INFINITY }; };
	FBounds Collision(uint32 S, int32 X, int32 Z)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& P = D.State(S); const FMCVoxelShape& V = D.Shape(P.Collision); FBounds B; if (V.IsEmpty()) return B;
		const FVector O = P.Has(MCPHYS_COLLISION_OFFSET) ? FMCPhysicsData::ShapeOffset(P, X, Z) : FVector::ZeroVector; for (int32 a = 0; a < 3; ++a) { B.Min[a] = V.C[a][0] + O[a]; B.Max[a] = V.C[a].Last() + O[a]; } return B;
	}
	bool FullBlock(uint32 S) { return (FMCModelStore::Get().State(S).Flags & FMCRenderState::CollisionFull) != 0; }
	bool OccludesSturdy(uint32 S, int32 Dir) { return FMCModelStore::Get().State(S).Occlusion[Dir] != 0 && FMCPhysicsData::Get().State(S).Sturdy(Dir); } // canOcclude() && isFaceSturdy()

	mcp::ParticleOptions Opt(const TCHAR* Name, int32 Color) { mcp::ParticleOptions O(Name); O.Color = Color; return O; }
	void Put(const mcp::ParticleOptions& O, double X, double Y, double Z, double XD = 0, double YD = 0, double ZD = 0, bool bAlways = false) { MCParticles::Add(O, FVector(X, Y, Z), FVector(XD, YD, ZD), false, bAlways); }
	#define P_TYPE(Var, Name) static const mcp::ParticleOptions Var(TEXT(Name))

	struct FTicker { uint32 State = 0; EMCSpecial Kind = EMCSpecial::None; int32 TickCount = 0; int64 EruptionTick = -1; TArray<FIntVector> Effect; };
	TMap<FIntVector, FTicker> GTickers;
}

void MCAmbientParticles::Animate(UMCConnection& C, UMCWorldManager* WM, FMCWeaRandom& R, int32 X, int32 Y, int32 Z, uint32 S)
{
	const FTable& T = Table(); const FMCPhysicsData& Phys = FMCPhysicsData::Get(); const FMCEnvironment& Env = FMCEnvironment::Get();
	auto At = [&](int32 PX, int32 PY, int32 PZ) { return C.GetBlockStateAt(PX, PY, PZ); };
	auto D = [&] { return R.NextDouble(); }; auto F = [&] { return R.NextFloat(); };
	P_TYPE(Smoke, "smoke"); P_TYPE(LargeSmoke, "large_smoke"); P_TYPE(Flame, "flame"); P_TYPE(SmallFlame, "small_flame"); P_TYPE(DripWater, "dripping_water"); P_TYPE(DripLava, "dripping_lava"); P_TYPE(Portal, "portal"); P_TYPE(Honey, "dripping_honey");
	static const mcp::ParticleOptions Redstone = Opt(TEXT("dust"), 16711680);
	auto Below = [&](const mcp::ParticleOptions& O) { const double PX = X + D(); Put(O, PX, Y - 0.05, Z + D()); }; // ParticleUtils.spawnParticleBelow
	auto Lerp = [&](double A, double B) { return A + D() * (B - A); };
	auto Free = [&](uint32 B) { return T.Has(B, FTable::Replaceable); }; // FallingBlock.isFree: air, fire, liquids, replaceable
	auto Drip = [&](int32 PY, const mcp::ParticleOptions& O, bool bTopSolid, bool bHive) // trySpawnDripParticles, for the block at PY
	{
		const uint32 B = At(X, PY, Z); if (Phys.State(B).Fluid) return; const FBounds Box = Collision(B, X, Z);
		if (Box.Max[1] < 1.0) { if (bTopSolid) { const double PX = Lerp(X, X + 1); Put(O, PX, PY + 1 - 0.05, Lerp(Z, Z + 1)); } return; }
		if (T.Has(B, FTable::Impermeable)) return; double Height = PY - 0.05;
		if (Box.Min[1] > 0.0) Height = PY + Box.Min[1] - 0.05;
		else { const uint32 U = At(X, PY - 1, Z); const double Top = Collision(U, X, Z).Max[1]; if (!(Top < 1.0 || (bHive && !FullBlock(U))) || Phys.State(U).Fluid) return; }
		const double PX = Lerp(X + Box.Min[0], X + Box.Max[0]); Put(O, PX, Height, Lerp(Z + Box.Min[2], Z + Box.Max[2]));
	};

	const uint8 K = T.Kind(S);
	switch (K)
	{
	case P_Candle: case P_CandleCake:
	{
		static const FVector Of[4][4] = { { { 8, 8, 8 } }, { { 6, 7, 8 }, { 10, 8, 7 } }, { { 8, 5, 10 }, { 6, 7, 8 }, { 9, 8, 7 } }, { { 7, 5, 9 }, { 10, 7, 9 }, { 6, 7, 6 }, { 9, 8, 6 } } };
		const int32 N = K == P_Candle ? FMath::Clamp(FCString::Atoi(*Prop(S, TEXT("candles"))), 1, 4) : 1;
		for (int32 i = 0; i < N; ++i) { const FVector P = FVector(X, Y, Z) + (K == P_Candle ? Of[N - 1][i] : FVector(8, 16, 8)) * 0.0625; if (F() < 0.3f) Put(Smoke, P.X, P.Y, P.Z); Put(SmallFlame, P.X, P.Y, P.Z); }
		break;
	}
	case P_Fire: case P_SoulFire:
	{
		auto Burns = [&](uint32 B) { return K == P_SoulFire || T.Has(B, FTable::Flammable); }; const uint32 U = At(X, Y - 1, Z);
		if (Burns(U) || Phys.State(U).Sturdy(1)) { for (int32 i = 0; i < 3; ++i) { const double A = X + D(), B = Y + D() * 0.5 + 0.5; Put(LargeSmoke, A, B, Z + D()); } break; }
		if (Burns(At(X - 1, Y, Z))) for (int32 i = 0; i < 2; ++i) { const double A = X + D() * 0.1f, B = Y + D(); Put(LargeSmoke, A, B, Z + D()); }
		if (Burns(At(X + 1, Y, Z))) for (int32 i = 0; i < 2; ++i) { const double A = X + 1 - D() * 0.1f, B = Y + D(); Put(LargeSmoke, A, B, Z + D()); }
		if (Burns(At(X, Y, Z - 1))) for (int32 i = 0; i < 2; ++i) { const double A = X + D(), B = Y + D(); Put(LargeSmoke, A, B, Z + D() * 0.1f); }
		if (Burns(At(X, Y, Z + 1))) for (int32 i = 0; i < 2; ++i) { const double A = X + D(), B = Y + D(); Put(LargeSmoke, A, B, Z + 1 - D() * 0.1f); }
		if (Burns(At(X, Y + 1, Z))) for (int32 i = 0; i < 2; ++i) { const double A = X + D(), B = Y + 1 - D() * 0.1f; Put(LargeSmoke, A, B, Z + D()); }
		break;
	}
	case P_Beehive: if (!(F() < 0.3f)) Drip(Y, Honey, false, true); break;
	case P_BlastFurnace: case P_Furnace:
	{
		const FIntVector Dir = Facing(S); const double Ss = D() * 0.6 - 0.3, DX = Dir.X ? Dir.X * 0.52 : Ss, DY = D() * (K == P_Furnace ? 6.0 : 9.0) / 16.0, DZ = Dir.Z ? Dir.Z * 0.52 : Ss;
		Put(Smoke, X + 0.5 + DX, Y + DY, Z + 0.5 + DZ); if (K == P_Furnace) Put(Flame, X + 0.5 + DX, Y + DY, Z + 0.5 + DZ); break;
	}
	case P_Smoker: Put(Smoke, X + 0.5, Y + 1.1, Z + 0.5); break;
	case P_BrewingStand: { const double A = X + 0.4 + F() * 0.2, B = Y + 0.7 + F() * 0.3; Put(Smoke, A, B, Z + 0.4 + F() * 0.2); break; }
	case P_Brushable: case P_Falling: if (R.NextIntBound(16) == 0 && Free(At(X, Y - 1, Z))) { mcp::ParticleOptions O(TEXT("falling_dust")); O.State = S; Below(O); } break;
	case P_BubbleColumn:
		if (Prop(S, TEXT("drag")) == TEXT("true")) { static const mcp::ParticleOptions O = [] { mcp::ParticleOptions V(TEXT("current_down")); V.Radius = 0.5f; return V; }(); Put(O, X + 0.5, Y + 0.8, Z, 0, 0, 0, true); }
		else { static const mcp::ParticleOptions O = [] { mcp::ParticleOptions V(TEXT("bubble_column_up")); V.PopChance = 0.5f; return V; }(); Put(O, X + 0.5, Y, Z + 0.5, 0, 0.04, 0, true); const double A = X + F(), B = Y + F(); Put(O, A, B, Z + F(), 0, 0.04, 0, true); }
		break;
	case P_Campfire: if (R.NextIntBound(5) == 0) { P_TYPE(Lava, "lava"); const double A = F() / 2.0f; Put(Lava, X + 0.5, Y + 0.5, Z + 0.5, A, 5.0E-5, F() / 2.0f); } break;
	case P_CryingObsidian:
		if (R.NextIntBound(5) == 0)
		{
			const int32 Dir = R.NextIntBound(6); if (Dir == 1) break; const FIntVector St = GStep[Dir]; if (Phys.State(At(X + St.X, Y + St.Y, Z + St.Z)).Sturdy(Dir ^ 1)) break;
			P_TYPE(Tear, "dripping_obsidian_tear"); const double A = St.X == 0 ? D() : 0.5 + St.X * 0.6, B = St.Y == 0 ? D() : 0.5 + St.Y * 0.6, E = St.Z == 0 ? D() : 0.5 + St.Z * 0.6; Put(Tear, X + A, Y + B, Z + E);
		}
		break;
	case P_DriedGhast:
		if (R.NextIntBound(6) == 0)
		{
			P_TYPE(White, "white_smoke"); P_TYPE(Happy, "happy_villager");
			if (!T.Has(S, FTable::Waterlogged)) Put(White, X + 0.5, Y + 0.5, Z + 0.5, 0, 0.02, 0); else { const double A = X + 0.5 + (F() * 2.0f - 1.0f) / 3.0f, B = Z + 0.5 + (F() * 2.0f - 1.0f) / 3.0f; Put(Happy, A, Y + 0.9, B, 0, F(), 0); }
		}
		break;
	case P_EnchantingTable:
	{
		P_TYPE(Enchant, "enchant");
		for (int32 OZ = -2; OZ <= 2; ++OZ) for (int32 OY = 0; OY <= 1; ++OY) for (int32 OX = -2; OX <= 2; ++OX)
		{
			if ((FMath::Abs(OX) != 2 && FMath::Abs(OZ) != 2) || R.NextIntBound(16) != 0 || !T.Has(At(X + OX, Y + OY, Z + OZ), FTable::Bookshelf) || !Free(At(X + OX / 2, Y + OY, Z + OZ / 2))) continue;
			const double A = OX + F() - 0.5, B = OY - F() - 1.0f; Put(Enchant, X + 0.5, Y + 2.0, Z + 0.5, A, B, OZ + F() - 0.5);
		}
		break;
	}
	case P_EnderChest:
		for (int32 i = 0; i < 3; ++i) { const int32 FX = R.NextIntBound(2) * 2 - 1, FZ = R.NextIntBound(2) * 2 - 1; const double PY = Y + F(), XA = F() * FX, YA = (F() - 0.5) * 0.125; Put(Portal, X + 0.5 + 0.25 * FX, PY, Z + 0.5 + 0.25 * FZ, XA, YA, F() * FZ); }
		break;
	case P_EndGateway:
	{
		int32 Count = 0; for (int32 d = 0; d < 6; ++d) { const uint32 N = At(X + GStep[d].X, Y + GStep[d].Y, Z + GStep[d].Z); Count += N != S && FMCModelStore::Get().State(N).Occlusion[d ^ 1] != 1; }
		for (int32 i = 0; i < Count; ++i)
		{
			double PX = X + D(), PY = Y + D(), PZ = Z + D(), XA = (D() - 0.5) * 0.5, YA = (D() - 0.5) * 0.5, ZA = (D() - 0.5) * 0.5; const int32 Flip = R.NextIntBound(2) * 2 - 1;
			if (mcp::NextBool(R)) { PZ = Z + 0.5 + 0.25 * Flip; ZA = F() * 2.0f * Flip; } else { PX = X + 0.5 + 0.25 * Flip; XA = F() * 2.0f * Flip; } Put(Portal, PX, PY, PZ, XA, YA, ZA);
		}
		break;
	}
	case P_EndPortal: { const double A = X + D(); Put(Smoke, A, Y + 0.8, Z + D()); break; }
	case P_EndRod:
	{
		const FIntVector Dir = Facing(S); const double PX = X + 0.55 - F() * 0.1f, PY = Y + 0.55 - F() * 0.1f, PZ = Z + 0.55 - F() * 0.1f, A = 0.4f - (F() + F()) * 0.4f;
		if (R.NextIntBound(5) == 0) { P_TYPE(Rod, "end_rod"); const double GX = R.NextGaussian() * 0.005, GY = R.NextGaussian() * 0.005; Put(Rod, PX + Dir.X * A, PY + Dir.Y * A, PZ + Dir.Z * A, GX, GY, R.NextGaussian() * 0.005); }
		break;
	}
	case P_Leaves: case P_TintedLeaves: case P_AzaleaLeaves: case P_CherryLeaves: case P_PaleLeaves: case P_PoplarLeaves:
	{
		const uint32 U = At(X, Y - 1, Z); if (R.NextIntBound(15) == 1 && !OccludesSturdy(U, 1) && AMCWeatherActor::RainsAt(X, Y + 1, Z)) Below(DripWater);
		if (K == P_Leaves || F() >= (K == P_CherryLeaves ? 0.1f : K == P_PaleLeaves ? 0.02f : 0.01f) || (Collision(U, X, Z).Max[1] >= 1.0 && (FullBlock(U) || Phys.State(U).Sturdy(1)))) break;
		static const mcp::ParticleOptions Cherry(TEXT("cherry_leaves")), Pale(TEXT("pale_oak_leaves")), Azalea = Opt(TEXT("tinted_leaves"), -9399763);
		if (K == P_TintedLeaves) Below(Opt(TEXT("tinted_leaves"), (int32)(0xFF000000u | (uint32)MCParticles::Level().getParticleTint(S, X, Y, Z)))); else if (K == P_PoplarLeaves) Below(mcp::ParticleOptions(*NameOf(S))); else Below(K == P_CherryLeaves ? Cherry : K == P_PaleLeaves ? Pale : Azalea);
		break;
	}
	case P_Firefly:
	{
		const int32 Dark = (int32)(15.0f - Env.Float(TEXT("minecraft:gameplay/sky_light_level"))), Light = WM ? FMath::Max<int32>(WM->GetBlockLight(X, Y, Z), (Env.HasSkyLight() ? WM->GetSkyLight(X, Y, Z) : 0) - Dark) : 15;
		if (Light <= 13 && D() <= 0.7) { P_TYPE(Fly, "firefly"); const double A = X + D() * 10.0 - 5.0, B = Y + D() * 5.0; Put(Fly, A, B, Z + D() * 10.0 - 5.0); }
		break;
	}
	case P_Icicle: case P_Dripstone:
	{
		const float V = F(); if (V > (K == P_Icicle ? 0.02f : 0.12f)) break; static uint32 Snow = 0; static bool bLooked = false;
		if (!bLooked) { bLooked = true; for (int32 i = 0; i < GMCBlockRegistry.States.Num(); ++i) if (GMCBlockRegistry.States[i].Name == TEXT("snow")) { Snow = i; break; } }
		mcp::ParticleOptions O;
		if (K == P_Icicle) { O = mcp::ParticleOptions(TEXT("falling_dust")); O.State = Snow; }
		else
		{
			int32 Root = MIN_int32; for (int32 i = 1; i < 11; ++i) { const uint32 U = At(X, Y + i, Z); if (NameOf(U) != TEXT("pointed_dripstone")) { Root = Y + i; break; } if (Prop(U, TEXT("vertical_direction")) != TEXT("down")) break; }
			if (Root == MIN_int32) break; const uint32 A = At(X, Root + 1, Z); const FMCPhysState& P = Phys.State(A); const int32 Biome = WM ? WM->GetBiomeId(X, Root + 1, Z) : -1;
			int32 Fluid = P.Fluid; bool bSource = P.Fluid && P.Amount == 8 && !P.Falling; if (NameOf(A) == TEXT("mud") && !Env.FlagAt(TEXT("minecraft:gameplay/water_evaporates"), Biome)) { Fluid = 1; bSource = true; }
			if (!(V < 0.02f || bSource)) break; O = Fluid == 0 ? FMCEnvironment::Get().DripstoneParticle(Biome) : mcp::ParticleOptions(Fluid == 2 ? TEXT("dripping_dripstone_lava") : TEXT("dripping_dripstone_water"));
		}
		const FVector Of = FMCPhysicsData::ShapeOffset(Phys.State(S), X, Z); Put(O, X + 0.5 + Of.X, Y + 0.3125 - 0.0625, Z + 0.5 + Of.Z); break;
	}
	case P_Lever:
		if (F() < 0.25f)
		{
			const FString& Face = Prop(S, TEXT("face")); const FIntVector O = Facing(S) * -1, Q = Face == TEXT("ceiling") ? FIntVector(0, 1, 0) : Face == TEXT("floor") ? FIntVector(0, -1, 0) : O;
			mcp::ParticleOptions P = Redstone; P.Scale = 0.5f; Put(P, X + 0.5 + 0.1 * O.X + 0.2 * Q.X, Y + 0.5 + 0.1 * O.Y + 0.2 * Q.Y, Z + 0.5 + 0.1 * O.Z + 0.2 * Q.Z);
		}
		break;
	case P_LightningRod:
		if (Env.ThunderLevel() > 0.9f && R.NextIntBound(200) <= Env.GetGameTime() % 200 && WM && Y == WM->GetMotionHeight(X, Z) - 1)
		{
			P_TYPE(Spark, "electric_spark"); const FIntVector A = Facing(S); auto U = [&] { return D() * 2.0 - 1.0; };
			for (int32 i = 1 + R.NextIntBound(2); i > 0; --i)
			{
				const double PX = X + 0.5 + U() * (A.X ? 0.5 : 0.125), PY = Y + 0.5 + U() * (A.Y ? 0.5 : 0.125), PZ = Z + 0.5 + U() * (A.Z ? 0.5 : 0.125), VX = A.X ? U() : 0.0, VY = A.Y ? U() : 0.0; Put(Spark, PX, PY, PZ, VX, VY, A.Z ? U() : 0.0);
			}
		}
		break;
	case P_Mycelium: if (R.NextIntBound(10) == 0) { P_TYPE(Myc, "mycelium"); const double A = X + D(); Put(Myc, A, Y + 1.1, Z + D()); } break;
	case P_NetherPortal:
	{
		const bool bAlongZ = NameOf(At(X - 1, Y, Z)) != TEXT("nether_portal") && NameOf(At(X + 1, Y, Z)) != TEXT("nether_portal");
		for (int32 i = 0; i < 4; ++i)
		{
			double PX = X + D(), PY = Y + D(), PZ = Z + D(), XA = (F() - 0.5) * 0.5, YA = (F() - 0.5) * 0.5, ZA = (F() - 0.5) * 0.5; const int32 Flip = R.NextIntBound(2) * 2 - 1;
			if (bAlongZ) { PX = X + 0.5 + 0.25 * Flip; XA = F() * 2.0f * Flip; } else { PZ = Z + 0.5 + 0.25 * Flip; ZA = F() * 2.0f * Flip; } Put(Portal, PX, PY, PZ, XA, YA, ZA);
		}
		break;
	}
	case P_Sulfur:
		if (const FMCPhysState& U = Phys.State(At(X, Y + 1, Z)); U.Fluid == 1 && U.Amount == 8 && !U.Falling) { P_TYPE(Bubbles, "sulfur_bubbles"); for (int32 i = 0; i < 2; ++i) { const double A = X + F(), B = Y + 1 + F(); Put(Bubbles, A, B, Z + F(), 0, 0, 0, true); } }
		break;
	case P_RedstoneOre:
		for (int32 d = 0; d < 6; ++d)
		{
			const FIntVector N = GStep[d]; if (FMCModelStore::Get().State(At(X + N.X, Y + N.Y, Z + N.Z)).Flags & FMCRenderState::SolidRender) continue;
			const double A = N.X ? 0.5 + 0.5625 * N.X : F(), B = N.Y ? 0.5 + 0.5625 * N.Y : F(), E = N.Z ? 0.5 + 0.5625 * N.Z : F(); Put(Redstone, X + A, Y + B, Z + E);
		}
		break;
	case P_RedstoneTorch: case P_RedstoneWallTorch:
	{
		const FIntVector O = K == P_RedstoneTorch ? FIntVector::ZeroValue : Facing(S) * -1; const double A = X + 0.5 + (D() - 0.5) * 0.2 + 0.27 * O.X, B = Y + 0.7 + (D() - 0.5) * 0.2 + (K == P_RedstoneTorch ? 0.0 : 0.22);
		Put(Redstone, A, B, Z + 0.5 + (D() - 0.5) * 0.2 + 0.27 * O.Z); break;
	}
	case P_Wire:
	{
		const float P = FCString::Atoi(*Prop(S, TEXT("power"))) / 15.0f; auto B8 = [](float V) { return FMath::FloorToInt32(V * 255.0f); };
		const mcp::ParticleOptions O = Opt(TEXT("dust"), 0xFF << 24 | B8(P * 0.6f + 0.4f) << 16 | B8(FMath::Clamp(P * P * 0.7f - 0.5f, 0.0f, 1.0f)) << 8 | B8(FMath::Clamp(P * P * 0.6f - 0.7f, 0.0f, 1.0f)));
		auto Line = [&](const FIntVector& Side, const FIntVector& Along, float From, float To)
		{
			const float Span = To - From; if (F() >= 0.2f * Span) return; const float On = From + Span * F();
			Put(O, X + 0.5 + 0.4375f * Side.X + On * Along.X, Y + 0.5 + 0.4375f * Side.Y + On * Along.Y, Z + 0.5 + 0.4375f * Side.Z + On * Along.Z);
		};
		static const TCHAR* Names[4] = { TEXT("north"), TEXT("east"), TEXT("south"), TEXT("west") }; static const int32 Dirs[4] = { 2, 5, 3, 4 };
		for (int32 i = 0; i < 4; ++i) { const FString& V = Prop(S, Names[i]); const FIntVector H = GStep[Dirs[i]]; if (V == TEXT("up")) Line(H, GStep[1], -0.5f, 0.5f); Line(GStep[0], H, 0.0f, V == TEXT("up") || V == TEXT("side") ? 0.5f : 0.3f); }
		break;
	}
	case P_Repeater:
	{
		const FIntVector Dir = Facing(S); const double A = X + 0.5 + (D() - 0.5) * 0.2, B = Y + 0.4 + (D() - 0.5) * 0.2, E = Z + 0.5 + (D() - 0.5) * 0.2;
		const float Of = (mcp::NextBool(R) ? FCString::Atoi(*Prop(S, TEXT("delay"))) * 2 - 1 : -5.0f) / 16.0f; Put(Redstone, A + Of * Dir.X, B, E + Of * Dir.Z); break;
	}
	case P_Anchor: { P_TYPE(Rev, "reverse_portal"); const double A = X + 0.5 + (0.5 - D()), B = Z + 0.5 + (0.5 - D()); Put(Rev, A, Y + 1.0, B, 0, F() * 0.04, 0); break; }
	case P_SculkSensor:
	{
		const int32 d = R.NextIntBound(6); if (d < 2) break; const FIntVector N = GStep[d]; static const mcp::ParticleOptions O = [] { mcp::ParticleOptions V = Opt(TEXT("dust_color_transition"), 3790560); V.ToColor = 16711680; return V; }();
		const double A = X + 0.5 + (N.X == 0 ? 0.5 - D() : N.X * 0.6), B = Z + 0.5 + (N.Z == 0 ? 0.5 - D() : N.Z * 0.6); Put(O, A, Y + 0.25, B, 0, F() * 0.04, 0); break;
	}
	case P_SporeBlossom:
	{
		P_TYPE(Fall, "falling_spore_blossom"); P_TYPE(Spore, "spore_blossom_air"); const double A = X + D(); Put(Fall, A, Y + 0.7, Z + D());
		for (int32 i = 0; i < 14; ++i)
		{
			const int32 AX = X + R.NextIntBound(21) - 10, AY = Y - R.NextIntBound(10), AZ = Z + R.NextIntBound(21) - 10; if (FullBlock(At(AX, AY, AZ))) continue; const double PX = AX + D(), PY = AY + D(); Put(Spore, PX, PY, AZ + D());
		}
		break;
	}
	case P_Torch: case P_WallTorch:
	{
		static const mcp::ParticleOptions Soul(TEXT("soul_fire_flame")), Copper(TEXT("copper_fire_flame")); const FString& N = NameOf(S); const mcp::ParticleOptions& O = N.StartsWith(TEXT("soul_")) ? Soul : N.StartsWith(TEXT("copper_")) ? Copper : Flame;
		const FIntVector Q = K == P_Torch ? FIntVector::ZeroValue : Facing(S) * -1; const double A = X + 0.5 + 0.27 * Q.X, B = Y + (K == P_Torch ? 0.7 : 0.92), E = Z + 0.5 + 0.27 * Q.Z; Put(Smoke, A, B, E); Put(O, A, B, E); break;
	}
	case P_WetSponge:
	{
		const int32 d = R.NextIntBound(6); if (d == 1) break; const FIntVector N = GStep[d]; if (Phys.State(At(X + N.X, Y + N.Y, Z + N.Z)).Sturdy(d ^ 1)) break; double PX = X, PY = Y, PZ = Z;
		if (d == 0) { PY -= 0.05; PX += D(); PZ += D(); } else { PY += D() * 0.8; if (N.X) { PZ += D(); PX += d == 5 ? 1.1 : 0.05; } else { PX += D(); PZ += d == 3 ? 1.1 : 0.05; } } Put(DripWater, PX, PY, PZ); break;
	}
	case P_WitherRose:
	{
		const FMCVoxelShape& V = Phys.Outline(S); if (V.IsEmpty()) break; const FVector O = FMCPhysicsData::ShapeOffset(Phys.State(S), X, Z); const double CX = X + (V.C[0][0] + V.C[0].Last()) / 2 + O.X, CZ = Z + (V.C[2][0] + V.C[2].Last()) / 2 + O.Z;
		for (int32 i = 0; i < 3; ++i) if (mcp::NextBool(R)) { const double A = CX + D() / 5.0, B = Y + (0.5 - D()); Put(Smoke, A, B, CZ + D() / 5.0); }
		break;
	}
	default: break;
	}

	if (const FMCPhysState& P = Phys.State(S); P.Fluid) // the lava pop is in MCBlockAmbience, with its sound
	{
		if (P.Fluid == 1 && (P.Falling || P.Amount == 8) && R.NextIntBound(10) == 0) { P_TYPE(Under, "underwater"); const double A = X + D(), B = Y + D(); Put(Under, A, B, Z + D()); }
		if (R.NextIntBound(10) == 0) Drip(Y - 1, P.Fluid == 1 ? DripWater : DripLava, P.Sturdy(0), false);
	}
	if (T.Has(S, FTable::Barrier | FTable::Light) && C.IsInstabuild()) // getMarkerParticleTarget
	{
		if (MCHeldItemName() == (T.Has(S, FTable::Barrier) ? TEXT("barrier") : TEXT("light"))) { mcp::ParticleOptions O(TEXT("block_marker")); O.State = S; Put(O, X + 0.5, Y + 0.5, Z + 0.5); }
	}
	if (WM && !FullBlock(S)) for (const FMCEnvironment::FAmbientParticle& B : FMCEnvironment::Get().AmbientParticles(WM->GetBiomeId(X, Y, Z))) if (F() <= B.Chance) { const double A = X + D(), E = Y + D(); Put(*B.Type, A, E, Z + D()); } // ClientLevel.java:622-628
}

void MCAmbientParticles::ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks)
{
	TSet<FIntVector> Now;
	for (const FMCSpecialBlock& B : Blocks) if (B.Kind == EMCSpecial::Ticker || B.Kind == EMCSpecial::Spawner || B.Kind == EMCSpecial::TrialSpawner || B.Kind == EMCSpecial::Vault || B.Kind == EMCSpecial::Campfire || B.Kind == EMCSpecial::Conduit)
	{
		const FIntVector P(B.X, B.Y, B.Z); Now.Add(P); FTicker& T = GTickers.FindOrAdd(P); T.State = B.State; T.Kind = B.Kind;
	}
	for (auto It = GTickers.CreateIterator(); It; ++It) if ((It.Key().X >> 4) == CX && (It.Key().Z >> 4) == CZ && !Now.Contains(It.Key())) It.RemoveCurrent();
}
void MCAmbientParticles::ForgetChunk(int32 CX, int32 CZ) { ChunkMeshed(CX, CZ, {}); }
void MCAmbientParticles::Clear() { GTickers.Empty(); }

void MCAmbientParticles::Tick(UMCConnection& C, UMCWorldManager* WM)
{
	FMCWeaRandom& R = MCSound_Random(); const int64 Time = FMCEnvironment::Get().GetGameTime(); const FMCPhysicsData& Phys = FMCPhysicsData::Get(); auto At = [&](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); };
	auto D = [&] { return R.NextDouble(); }; auto F = [&] { return R.NextFloat(); }; auto Range = [&](double A, double B) { return A + D() * (B - A); };
	P_TYPE(Smoke, "smoke"); P_TYPE(Flame, "flame"); P_TYPE(SmallFlame, "small_flame"); P_TYPE(SoulFlame, "soul_fire_flame");
	auto Water = [&](const FMCPhysState& P) { return P.Fluid == 1 && P.Amount == 8 && !P.Falling; };
	for (auto& KV : GTickers)
	{
		const int32 X = KV.Key.X, Y = KV.Key.Y, Z = KV.Key.Z; FTicker& T = KV.Value; if (FMath::Abs(X - GMCPlayer.Pos.X) > 512 || FMath::Abs(Z - GMCPlayer.Pos.Z) > 512) continue;
		const uint32 S = At(X, Y, Z); const FString& N = NameOf(S); const FNbtTag* Data = MCSpecial::Data(KV.Key); const FVector Mid(X + 0.5, Y + 0.5, Z + 0.5);
		if (T.Kind == EMCSpecial::Campfire) // CampfireBlockEntity.particleTick
		{
			if (Prop(S, TEXT("lit")) != TEXT("true")) continue;
			if (F() < 0.11f) for (int32 i = 0; i < R.NextIntBound(2) + 2; ++i)
			{
				static const mcp::ParticleOptions Signal(TEXT("campfire_signal_smoke")), Cosy(TEXT("campfire_cosy_smoke")); auto Sp = [&] { const double A = D() / 3.0; return A * (mcp::NextBool(R) ? 1 : -1); };
				const double A = X + 0.5 + Sp(), B = Y + D() + D(); MCParticles::Add(Prop(S, TEXT("signal_fire")) == TEXT("true") ? Signal : Cosy, FVector(A, B, Z + 0.5 + Sp()), FVector(0, 0.07, 0), true, true);
			}
			const FNbtTag* Items = Data ? Data->Find(TEXT("Items")) : nullptr; if (!Items) continue;
			static const FIntVector Horiz[4] = { { 0, 0, 1 }, { -1, 0, 0 }, { 0, 0, -1 }, { 1, 0, 0 } }; const FIntVector Fc = Facing(S); int32 Rot = 0; for (int32 i = 0; i < 4; ++i) if (Horiz[i] == Fc) Rot = i;
			for (const TUniquePtr<FNbtTag>& I : Items->List) if (I && F() < 0.2f)
			{
				const FNbtTag* Sl = I->Find(TEXT("Slot")); const int32 Slot = Sl ? Sl->B : 0; const FIntVector A = Horiz[(Slot + Rot) & 3], Cw = Horiz[(Slot + Rot + 1) & 3];
				for (int32 i = 0; i < 4; ++i) Put(Smoke, X + 0.5 - A.X * 0.3125f + Cw.X * 0.3125f, Y + 0.5, Z + 0.5 - A.Z * 0.3125f + Cw.Z * 0.3125f, 0, 5.0E-4, 0);
			}
		}
		else if (T.Kind == EMCSpecial::Conduit)
		{
			++T.TickCount;
			if (Time % 40 == 0)
			{
				T.Effect.Reset(); bool bAll = true; for (int32 a = -1; a <= 1 && bAll; ++a) for (int32 b = -1; b <= 1 && bAll; ++b) for (int32 c = -1; c <= 1 && bAll; ++c) bAll = Phys.State(At(X + a, Y + b, Z + c)).Fluid == 1;
				if (bAll) for (int32 a = -2; a <= 2; ++a) for (int32 b = -2; b <= 2; ++b) for (int32 c = -2; c <= 2; ++c)
				{
					const int32 A = FMath::Abs(a), B = FMath::Abs(b), E = FMath::Abs(c); if ((A > 1 || B > 1 || E > 1) && ((a == 0 && (B == 2 || E == 2)) || (b == 0 && (A == 2 || E == 2)) || (c == 0 && (A == 2 || B == 2))))
						if (MCBlockFx::Facts(At(X + a, Y + b, Z + c)) & MCBlockFx::ConduitFrame) T.Effect.Add({ a, b, c });
				}
			}
			P_TYPE(Nautilus, "nautilus"); double H = FMath::Sin((T.TickCount + 35) * 0.1f) / 2.0f + 0.5f; H = (H * H + H) * 0.3f;
			for (const FIntVector& O : T.Effect) if (R.NextIntBound(50) == 0) { const double A = -0.5f + F() + O.X, B = -2.0f + F() + O.Y; Put(Nautilus, X + 0.5, Y + 1.5 + H, Z + 0.5, A, B, -0.5f + F() + O.Z); }
			if (const FNbtTag* Tg = Data ? Data->Find(TEXT("Target")) : nullptr; Tg && Tg->IntArray.Num() == 4) // Q450 ConduitBlockEntity.java:56 loadAdditional: EntityReference.read(input, "Target"), the UUID as four ints (UUIDUtil.java:62-70)
			{
				const FGuid G((uint32)Tg->IntArray[0], (uint32)Tg->IntArray[1], (uint32)Tg->IntArray[2], (uint32)Tg->IntArray[3]);
				for (const auto& KR : C.EntityStore.Entities) if (KR.Value.Uuid == G && KR.Value.IsLiving()) // clientTick :83 EntityReference.getLivingEntity :110-112 resolves the reference against the level
				{
					const FVector2f Sz = FMCGameplayData::Get().EntitySize(KR.Value.TypeName); // getBbWidth / getBbHeight (:238-240); MCActions.h:25 = width, height
					Put(Nautilus, KR.Value.Pos.X, KR.Value.Pos.Y + MCEntity_TypeEyeHeight(KR.Value.TypeName), KR.Value.Pos.Z, (-0.5f + F()) * (3.0f + Sz.X), -1.0f + F() * Sz.Y, (-0.5f + F()) * (3.0f + Sz.X)); // :236-242 one NAUTILUS at getEyeY (Entity.getEyeHeight, Entity.java:3588; Q485b MCEyeHeight.cpp table replaces Sz.Y * 0.85) with the random velocity
					break;
				}
			}
		}
		else if (N == TEXT("spawner")) // BaseSpawner.clientTick
		{
			const FNbtTag *Sp = Data ? Data->Find(TEXT("SpawnData")) : nullptr, *E = Sp ? Sp->Find(TEXT("entity")) : nullptr, *Rg = Data ? Data->Find(TEXT("RequiredPlayerRange")) : nullptr; if (!E || !E->Find(TEXT("id"))) continue;
			FVector P, V; if (!MCParticles::Level().getNearestPlayer(Mid.X, Mid.Y, Mid.Z, Rg ? Rg->S : 16, P, V)) continue; const double A = X + D(), B = Y + D(), E2 = Z + D(); Put(Smoke, A, B, E2); Put(Flame, A, B, E2);
		}
		else if (N == TEXT("trial_spawner")) // TrialSpawner.tickClient
		{
			const FString& St = Prop(S, TEXT("trial_spawner_state")); const bool bOminous = Prop(S, TEXT("ominous")) == TEXT("true"); if (St.IsEmpty() || St == TEXT("inactive")) continue;
			auto Off = [&](float O) { const double A = (F() - 0.5f) * O, B = (F() - 0.5f) * O; return Mid + FVector(A, B, (F() - 0.5f) * O); }; auto PutV = [&](const mcp::ParticleOptions& O, const FVector& P) { Put(O, P.X, P.Y, P.Z); };
			if (St == TEXT("active")) { const FVector P = Off(1.0f); PutV(Smoke, P); PutV(bOminous ? SoulFlame : Flame, P); }
			else if (St == TEXT("cooldown")) { const FVector P = Off(0.9f); if (R.NextIntBound(3) == 0) PutV(Smoke, P); if (Time % 20 == 0) for (int32 i = R.NextIntBound(4) + 20; i > 0; --i) PutV(Smoke, Mid + FVector(0, 0.5, 0)); }
			else if (R.NextIntBound(2) == 0) PutV(bOminous ? SoulFlame : SmallFlame, Off(0.9f));
			if ((St == TEXT("active") || St == TEXT("waiting_for_players")) && F() <= 0.02f) { const float V = F() * 0.25f + 0.75f; MCSoundManager::Play(bOminous ? TEXT("block.trial_spawner.ambient_ominous") : TEXT("block.trial_spawner.ambient"), EMCSoundSource::Blocks, Mid, V, F() + 0.5f); }
		}
		else if (N == TEXT("vault")) // VaultBlockEntity.Client.tick
		{
			const FNbtTag *Sh = Data ? Data->Find(TEXT("shared_data")) : nullptr, *Item = Sh ? Sh->Find(TEXT("display_item")) : nullptr, *Who = Sh ? Sh->Find(TEXT("connected_players")) : nullptr, *Rg = Sh ? Sh->Find(TEXT("connected_particles_range")) : nullptr;
			const bool bActive = Item && Item->Find(TEXT("id"));
			if (Time % 20 == 0 && Who && Who->List.Num())
			{
				P_TYPE(Link, "vault_connection"); const FIntVector Fc = Facing(S); const FVector Key(X + 0.5 + Fc.X * 0.5, Y + 1.75, Z + 0.5 + Fc.Z * 0.5); const double Max = Rg ? Rg->D : 4.5;
				for (const TUniquePtr<FNbtTag>& U : Who->List) if (FVector Feet; U && U->IntArray.Num() == 4 && MCParticlePlayer(C, U->IntArray, Feet))
				{
					if (FVector::DistSquared(FVector(FMath::FloorToDouble(Feet.X), FMath::FloorToDouble(Feet.Y), FMath::FloorToDouble(Feet.Z)), FVector(X, Y, Z)) > Max * Max) continue; const FVector Dir = Feet + FVector(0, 0.9, 0) - Key;
					for (int32 i = 2 + R.NextIntBound(4); i > 0; --i) { const double A = Dir.X + (F() - 0.5f), B = Dir.Y + (F() - 0.5f); Put(Link, Key.X, Key.Y, Key.Z, A, B, Dir.Z + (F() - 0.5f)); }
				}
			}
			if (F() <= 0.5f) { const double A = X + Range(0.1, 0.9), B = Y + Range(0.25, 0.75), E = Z + Range(0.1, 0.9); Put(Smoke, A, B, E); if (bActive) Put(Prop(S, TEXT("ominous")) == TEXT("true") ? SoulFlame : SmallFlame, A, B, E); }
			if (bActive && F() <= 0.02f) { const float V = F() * 0.25f + 0.75f; MCSoundManager::Play(TEXT("block.vault.ambient"), EMCSoundSource::Blocks, Mid, V, F() + 0.5f); }
		}
		else if (N == TEXT("potent_sulfur")) // PotentSulfurBlockEntity's client tickers
		{
			if (T.EruptionTick < 0) T.EruptionTick = Time; const FString& St = Prop(S, TEXT("potent_sulfur_state")); const bool bPlume = St == TEXT("erupting") || St == TEXT("continuous"); if (St.IsEmpty() || St == TEXT("dry") || (!bPlume && Time % 20 != 0)) continue;
			int32 Source = MIN_int32;
			for (int32 PY = Y + 1; PY <= Y + 5; ++PY)
			{
				const uint32 B = At(X, PY, Z); const bool bWater = NameOf(B) == TEXT("water"), bPass = Table().Has(B, FTable::Air) || bWater || Phys.Shape(Phys.State(B).Collision).IsEmpty();
				if (!Water(Phys.State(B)) || !bPass) { if (bPass) Source = PY; break; }
			}
			if (Source == MIN_int32) continue; const int64 Age = Time - T.EruptionTick;
			if (!bPlume) { P_TYPE(Gas, "noxious_gas_cloud"); Put(Gas, X + 0.5, Source + 0.5, Z + 0.5); continue; }
			if (Age % 20 == 0) { mcp::ParticleOptions O(TEXT("geyser")); O.WaterBlocks = Source - Y - 1; Put(O, X + 0.5, Source, Z + 0.5); }
			if (Age % 40 == 0) MCSoundManager::Play(St == TEXT("erupting") ? TEXT("block.potent_sulfur.geyser_eruption_active") : TEXT("block.potent_sulfur.geyser_continuous_eruption_active"), EMCSoundSource::Blocks, FVector(X + 0.5, Source + 0.5, Z + 0.5), 1.0f, 1.0f);
		}
	}
}

bool MCAmbientParticles::IsReplaceable(uint32 S) { return Table().Has(S, FTable::Replaceable); }
bool MCAmbientParticles::IsFlammable(uint32 S) { return Table().Has(S, FTable::Flammable); }

void MCAmbientParticles::BlockEvent(int32 X, int32 Y, int32 Z)
{
	if (FTicker* T = GTickers.Find(FIntVector(X, Y, Z))) T->EruptionTick = -1; // -1: the next tick takes the game time
	const UMCConnection* Conn = MCSound_Connection(); if (!Conn) return;
	const uint32 S = Conn->GetBlockStateAt(X, Y, Z);
	if (NameOf(S) != TEXT("note_block")) return; // the note particle is NoteBlock.triggerEvent, NoteBlock.java :142-167 (block event id 0 from playNote :97)
	// isTunable = Type.BASE_BLOCK, NoteBlockInstrument.java :9-28,:56-58; mob heads and custom_head spawn no note particle (:145-151)
	static const TSet<FString> Tunable = { TEXT("harp"), TEXT("basedrum"), TEXT("snare"), TEXT("hat"), TEXT("bass"), TEXT("flute"), TEXT("bell"), TEXT("guitar"), TEXT("chime"), TEXT("xylophone"), TEXT("iron_xylophone"), TEXT("cow_bell"), TEXT("didgeridoo"), TEXT("bit"), TEXT("banjo"), TEXT("pling"), TEXT("trumpet"), TEXT("trumpet_exposed"), TEXT("trumpet_oxidized"), TEXT("trumpet_weathered") };
	if (!Tunable.Contains(Prop(S, TEXT("instrument")))) return;
	const double Note = FCString::Atoi(*Prop(S, TEXT("note"))) / 24.0; // note / 24.0, NoteBlock.java :148; the note particle's colour is its X velocity (MCPart_Magic.cpp NoteProvider)
	Put(mcp::ParticleOptions(TEXT("note")), X + 0.5, Y + 1.2, Z + 0.5, Note, 0, 0); // ParticleTypes.NOTE at pos + 0.5, 1.2, 0.5, :148
}

void MCAmbientParticles::BlockUse(int32 X, int32 Y, int32 Z, uint32 S)
{
	const FString& Name = NameOf(S);
	FMCWeaRandom& R = MCSound_Random(); auto D = [&] { return R.NextDouble(); }; auto F = [&] { return R.NextFloat(); };
	if (Name == TEXT("lever")) // LeverBlock.useWithoutItem :65-69: the client cycles POWERED and bursts dust when it lands on
	{
		if (Prop(S, TEXT("powered")) == TEXT("true")) return; // cycle(POWERED) lands on false then: no particle (:66-69)
		const FIntVector Opp = Facing(S) * -1; const FString& Face = Prop(S, TEXT("face")); // makeParticle :101-108
		const FIntVector Con = Face == TEXT("ceiling") ? FIntVector(0, 1, 0) : Face == TEXT("floor") ? FIntVector(0, -1, 0) : Opp; // getConnectedDirection(state).getOpposite(), FaceAttachedHorizontalDirectionalBlock.java :69-75
		mcp::ParticleOptions Dust = Opt(TEXT("dust"), 16711680); Dust.Scale = 1.0f; // DustParticleOptions(ColorHelper.RED, scale), LeverBlock.java :107
		Put(Dust, X + 0.5 + 0.1 * Opp.X + 0.2 * Con.X, Y + 0.5 + 0.1 * Opp.Y + 0.2 * Con.Y, Z + 0.5 + 0.1 * Opp.Z + 0.2 * Con.Z); // :104-106
	}
	else if (Name == TEXT("redstone_ore") || Name == TEXT("deepslate_redstone_ore")) // useItemOn client branch :56-57 and stepOn :38-44 both reach spawnParticles
	{
		const UMCConnection* Conn = MCSound_Connection(); if (!Conn) return;
		for (int32 d = 0; d < 6; ++d) // spawnParticles :93-107, Direction.values() order (GStep matches Direction ordinals)
		{
			const FIntVector Step = GStep[d]; if (FMCModelStore::Get().State(Conn->GetBlockStateAt(X + Step.X, Y + Step.Y, Z + Step.Z)).Flags & FMCRenderState::SolidRender) continue; // !isSolidRender, :99
			const double Ax = Step.X ? 0.5 + 0.5625 * Step.X : F(), By = Step.Y ? 0.5 + 0.5625 * Step.Y : F(), Cz = Step.Z ? 0.5 + 0.5625 * Step.Z : F(); // nextFloat for the non-axis coords, :101-103
			Put(Opt(TEXT("dust"), 16711680), X + Ax, Y + By, Z + Cz); // DustParticleOptions.REDSTONE, vel 0, :104
		}
	}
	else if ((Name == TEXT("campfire") || Name == TEXT("soul_campfire")) && Prop(S, TEXT("lit")) == TEXT("true")) // CampfireBlock.useItemOn :97-102 with a DOUSES_CAMPFIRES item -> douse :187-195
	{
		const bool bSignal = Prop(S, TEXT("signal_fire")) == TEXT("true"); // douse passes state.getValue(SIGNAL_FIRE), :190
		static const mcp::ParticleOptions Signal(TEXT("campfire_signal_smoke")), Cosy(TEXT("campfire_cosy_smoke")); // makeParticles :231
		P_TYPE(CampSmoke, "smoke");
		for (int32 i = 0; i < 20; ++i) // douse :189-191: 20x makeParticles(level, pos, signalFire, true)
		{
			const double Ax = D(), ASign = mcp::NextBool(R) ? 1 : -1, Yy = D() + D(), Az = D(), ZSign = mcp::NextBool(R) ? 1 : -1; // random order of makeParticles :235-237
			MCParticles::Add(bSignal ? Signal : Cosy, FVector(X + 0.5 + Ax / 3.0 * ASign, Y + Yy, Z + 0.5 + Az / 3.0 * ZSign), FVector(0, 0.07, 0), true, true); // addAlwaysVisibleParticle, :232-241
			const double Bx = D(), BSign = mcp::NextBool(R) ? 1 : -1, Cx = D(), CSign = mcp::NextBool(R) ? 1 : -1; // :245,:247
			Put(CampSmoke, X + 0.5 + Bx / 4.0 * BSign, Y + 0.4, Z + 0.5 + Cx / 4.0 * CSign, 0, 0.005, 0); // SMOKE when smoking, :242-251
		}
	}
}
