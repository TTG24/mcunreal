#include "Player/MCBlockRules.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
	enum { DDown, DUp, DNorth, DSouth, DWest, DEast };
	const FIntVector GRuleStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	const TCHAR* const GRuleDir[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") };

	const FString& RuleName(uint32 S) { static const FString None; const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B ? B->Name : None; }
	bool RuleIs(uint32 S, const TCHAR* Name) { return RuleName(S) == Name; }
	FString RuleProp(uint32 S, const TCHAR* Key) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); const FString* V = B ? B->Props.Find(Key) : nullptr; return V ? *V : FString(); }
	bool RuleOn(uint32 S, const TCHAR* Key) { return RuleProp(S, Key) == TEXT("true"); }
	int32 RuleNum(uint32 S, const TCHAR* Key) { return FCString::Atoi(*RuleProp(S, Key)); }
	bool RuleReplaceable(uint32 S) { return MCBlockRules::Air(S) || MCAmbientParticles::IsReplaceable(S); }
	bool RuleSurvives(const FMCRuleWorld& W, const FIntVector& P, const TCHAR* Tag) { return MCBlockRules::HasTag(W.At(P + GRuleStep[DDown]), Tag); } // VegetationBlock.canSurvive (:40-43)

	bool RuleFaceFull(const FMCVoxelShape& V, int32 Dir) // Block.isFaceFull: the face of the shape on that side covers the whole square
	{
		if (V.IsEmpty()) return false; const int32 A = Dir < 2 ? 1 : Dir < 4 ? 2 : 0, U = A == 0 ? 1 : 0, T = A == 2 ? 1 : 2; const TArray<double>& C = V.C[A]; const int32 At = Dir & 1 ? C.Num() - 2 : 0;
		if (FMath::Abs((Dir & 1 ? C.Last() : C[0]) - (Dir & 1 ? 1.0 : 0.0)) > 1.0e-7) return false; // nothing touches that side
		for (int32 E : { U, T }) if (V.C[E][0] > 1.0e-7 || V.C[E].Last() < 1.0 - 1.0e-7) return false;
		for (int32 i = 0; i + 1 < V.C[U].Num(); ++i) for (int32 j = 0; j + 1 < V.C[T].Num(); ++j) { int32 I[3]; I[A] = At; I[U] = i; I[T] = j; if (!V.IsFull(I[0], I[1], I[2])) return false; }
		return true;
	}
	bool RuleAttach(const FMCRuleWorld& W, const FIntVector& Pos, int32 Dir) // MultifaceBlock.canAttachTo (:243-254)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& S = D.State(W.At(Pos + GRuleStep[Dir])); return S.Sturdy(Dir ^ 1) || RuleFaceFull(D.Shape(S.Collision), Dir ^ 1);
	}
	bool RuleSpreads(const FMCRuleWorld& W, const FIntVector& Pos, const TCHAR* Tag) // BonemealableBlock.hasSpreadableNeighbourPos: an empty horizontal neighbour where the plant survives
	{
		for (int32 d = DNorth; d <= DEast; ++d) { const FIntVector P = Pos + GRuleStep[d]; if (MCBlockRules::Air(W.At(P)) && RuleSurvives(W, P, Tag)) return true; }
		return false;
	}
	bool RuleLichen(const FMCRuleWorld& W, const FIntVector& Pos, uint32 S) // GlowLichenBlock (:25-27), MultifaceSpreader.canSpreadInAnyDirection
	{
		const auto Into = [&](const FIntVector& P, int32 Face) // DefaultSpreaderConfig.canSpreadInto + MultifaceBlock.isValidStateForPlacement
		{
			const uint32 Old = W.At(P); const bool bSame = RuleIs(Old, TEXT("glow_lichen")); if (!MCBlockRules::Air(Old) && !bSame && !(RuleIs(Old, TEXT("water")) && RuleNum(Old, TEXT("level")) == 0)) return false;
			return !(bSame && RuleOn(Old, GRuleDir[Face])) && RuleAttach(W, P, Face);
		};
		for (int32 From = 0; From < 6; ++From) if (RuleOn(S, GRuleDir[From])) for (int32 To = 0; To < 6; ++To)
		{
			if (To >> 1 == From >> 1 || RuleOn(S, GRuleDir[To])) continue;
			if (Into(Pos, To) || Into(Pos + GRuleStep[To], From) || Into(Pos + GRuleStep[To] + GRuleStep[From], To ^ 1)) return true; // SAME_POSITION, SAME_PLANE, WRAP_AROUND
		}
		return false;
	}
	bool RulePaleCarpet(const FMCRuleWorld& W, const FIntVector& Pos, uint32 S) // MossyCarpetBlock (:258-260): createTopperWithSideChance with every side, getUpdatedState
	{
		const TCHAR* Self = TEXT("pale_moss_carpet"); if (!RuleOn(S, TEXT("bottom"))) return false;
		const FIntVector Above = Pos + GRuleStep[DUp]; const uint32 Old = W.At(Above); const bool bCarpet = RuleIs(Old, Self);
		if (bCarpet ? RuleOn(Old, TEXT("bottom")) : !RuleReplaceable(Old)) return false;
		const uint32 Over = W.At(Above + GRuleStep[DUp]); bool bAny = false, bNew = !bCarpet;
		for (int32 d = DNorth; d <= DEast; ++d)
		{
			FString Side = RuleAttach(W, Above, d) ? TEXT("low") : TEXT("none");
			if (Side == TEXT("low"))
			{
				if (RuleIs(Over, Self) && RuleProp(Over, GRuleDir[d]) != TEXT("none") && !RuleOn(Over, TEXT("bottom"))) Side = TEXT("tall");
				if (RuleProp(S, GRuleDir[d]) == TEXT("none")) Side = TEXT("none");
			}
			bAny |= Side != TEXT("none"); bNew |= bCarpet && RuleProp(Old, GRuleDir[d]) != Side;
		}
		return bAny && bNew;
	}
	bool RulePortalEmpty(uint32 S) { return MCBlockRules::Air(S) || RuleIs(S, TEXT("fire")) || RuleIs(S, TEXT("soul_fire")) || RuleIs(S, TEXT("nether_portal")); } // PortalShape.isEmpty
	bool RulePortalFrame(uint32 S) { return MCBlockRules::HasTag(S, TEXT("nether_portal_frame")); }
	bool RulePortal(const FMCRuleWorld& W, FIntVector Pos, const FIntVector& Right) // PortalShape.findAnyShape valid and without portal blocks
	{
		const auto ToEdge = [&W](const FIntVector& From, const FIntVector& Dir) // getDistanceUntilEdgeAboveFrame
		{
			for (int32 i = 0; i <= 21; ++i) { const FIntVector P = From + Dir * i; const uint32 S = W.At(P); if (!RulePortalEmpty(S)) return RulePortalFrame(S) ? i : 0; if (!RulePortalFrame(W.At(P + GRuleStep[DDown]))) return 0; }
			return 0;
		};
		for (const int32 Low = FMath::Max(W.MinY, Pos.Y - 21); Pos.Y > Low && RulePortalEmpty(W.At(Pos + GRuleStep[DDown]));) --Pos.Y;
		const int32 Edge = ToEdge(Pos, Right * -1) - 1; if (Edge < 0) return false; Pos -= Right * Edge;
		const int32 Width = ToEdge(Pos, Right); if (Width < 2 || Width > 21) return false;
		int32 H = 0; bool bOpen = true;
		for (; H < 21 && bOpen; H += bOpen)
		{
			const FIntVector Row = Pos + GRuleStep[DUp] * H; bOpen = RulePortalFrame(W.At(Row - Right)) && RulePortalFrame(W.At(Row + Right * Width));
			for (int32 i = 0; i < Width && bOpen; ++i) { const uint32 S = W.At(Row + Right * i); if (!RulePortalEmpty(S)) bOpen = false; else if (RuleIs(S, TEXT("nether_portal"))) return false; }
		}
		if (H < 3) return false;
		for (int32 i = 0; i < Width; ++i) if (!RulePortalFrame(W.At(Pos + GRuleStep[DUp] * H + Right * i))) return false; // hasTopFrame
		return true;
	}
	enum class ERulePlant : uint8 { None, Never, Always, AirAbove, AirAboveInside, AirBelow, AirBelowInside, Bamboo, Dripleaf, DripleafStem, Spread, SpreadDry, NoBerries, Age, HeadUp, HeadDown, BodyUp, BodyDown, Lichen, Moss, Propagule, Carpet, Fungus, Netherrack, Pitcher, Pickle, Seagrass, SmallDripleaf, Tall };
	struct FRulePlant { ERulePlant Kind = ERulePlant::None; int32 Max = 0; };
	FRulePlant RulePlantOf(const FString& N)
	{
		static const TMap<FString, FRulePlant> M = []
		{
			TMap<FString, FRulePlant> T; const auto Add = [&T](ERulePlant K, const TCHAR* List, int32 Max = 0) { TArray<FString> A; FString(List).ParseIntoArray(A, TEXT(" ")); for (const FString& S : A) T.Add(S, { K, Max }); };
			// AzaleaBlock, SaplingBlock and MushroomBlock ask the world generator, which only the server has: isValidBonemealTarget is false on the client
			Add(ERulePlant::Never, TEXT("azalea flowering_azalea oak_sapling spruce_sapling birch_sapling jungle_sapling acacia_sapling cherry_sapling dark_oak_sapling pale_oak_sapling poplar_sapling brown_mushroom red_mushroom"));
			Add(ERulePlant::Always, TEXT("pink_petals wildflowers short_dry_grass sunflower lilac rose_bush peony torchflower_crop")); // TorchflowerCropBlock: the highest age is 1, getMaxAge 2
			Add(ERulePlant::AirAbove, TEXT("moss_block pale_moss_block")); Add(ERulePlant::AirAboveInside, TEXT("bamboo_sapling grass_block warped_nylium crimson_nylium"));
			Add(ERulePlant::AirBelow, TEXT("mangrove_leaves")); Add(ERulePlant::AirBelowInside, TEXT("rooted_dirt")); Add(ERulePlant::Bamboo, TEXT("bamboo")); Add(ERulePlant::Dripleaf, TEXT("big_dripleaf")); Add(ERulePlant::DripleafStem, TEXT("big_dripleaf_stem"));
			Add(ERulePlant::Spread, TEXT("bush red_shrub firefly_bush")); Add(ERulePlant::SpreadDry, TEXT("tall_dry_grass")); Add(ERulePlant::NoBerries, TEXT("cave_vines cave_vines_plant"));
			Add(ERulePlant::Age, TEXT("wheat carrots potatoes melon_stem pumpkin_stem"), 7); Add(ERulePlant::Age, TEXT("beetroots sweet_berry_bush"), 3); Add(ERulePlant::Age, TEXT("cocoa"), 2); Add(ERulePlant::Age, TEXT("shelf_mushroom"), 1);
			Add(ERulePlant::HeadUp, TEXT("kelp twisting_vines")); Add(ERulePlant::HeadDown, TEXT("weeping_vines")); Add(ERulePlant::BodyUp, TEXT("kelp_plant twisting_vines_plant")); Add(ERulePlant::BodyDown, TEXT("weeping_vines_plant"));
			Add(ERulePlant::Lichen, TEXT("glow_lichen")); Add(ERulePlant::Moss, TEXT("pale_hanging_moss")); Add(ERulePlant::Propagule, TEXT("mangrove_propagule")); Add(ERulePlant::Carpet, TEXT("pale_moss_carpet"));
			Add(ERulePlant::Fungus, TEXT("warped_fungus crimson_fungus")); Add(ERulePlant::Netherrack, TEXT("netherrack")); Add(ERulePlant::Pitcher, TEXT("pitcher_crop")); Add(ERulePlant::Pickle, TEXT("sea_pickle"));
			Add(ERulePlant::Seagrass, TEXT("seagrass")); Add(ERulePlant::SmallDripleaf, TEXT("small_dripleaf")); Add(ERulePlant::Tall, TEXT("short_grass fern")); return T;
		}();
		const FRulePlant* P = M.Find(N); return P ? *P : FRulePlant();
	}
}

FMCRuleWorld MCBlockRules::World(const ::UMCConnection& C, const ::UMCWorldManager* WM)
{
	FMCRuleWorld W; const FMCEnvironment& Env = FMCEnvironment::Get(); W.MinY = Env.MinY(); W.Height = Env.Height(); const bool bSky = Env.HasSkyLight();
	W.State = [&C](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); };
	W.SeaLevel = C.JoinGameSeaLevel; // Level.getHeight :323-335
	W.Biome = [&C](int32 X, int32 Y, int32 Z) { const FMCChunk* Ch = C.Chunks.Find(((int64)(X >> 4) << 32) | (uint32)(Z >> 4)); return Ch ? Ch->GetBiomeId(X & 15, Y, Z & 15) : -1; };
	W.Top = [&C](int32 Type, int32 X, int32 Z) { if (X < -30000000 || Z < -30000000 || X >= 30000000 || Z >= 30000000) return C.JoinGameSeaLevel + 1; const FMCChunk* Ch = C.Chunks.Find(((int64)(X >> 4) << 32) | (uint32)(Z >> 4)); return Ch ? Ch->GetHeightmap(Type, X & 15, Z & 15) : FMCEnvironment::Get().MinY(); };
	W.Clear = [&C](const FIntVector& P) { return MCPlace_Clear(C, P); };
	W.Light = [WM, bSky](int32 X, int32 Y, int32 Z) { return WM ? FMath::Max((int32)WM->GetBlockLight(X, Y, Z), bSky ? (int32)WM->GetSkyLight(X, Y, Z) : 0) : 15; }; return W;
}

bool MCBlockRules::HasTag(uint32 State, const TCHAR* Tag) // a tag holds block registry ids; the states are numbered block after block in the order of that registry (BlockIdx is another numbering)
{
	static const TArray<uint16> Ids = [] { TArray<uint16> A; const TArray<FMCBlockState>& S = GMCBlockRegistry.States; A.SetNumUninitialized(S.Num()); uint16 N = 0; for (int32 i = 0; i < S.Num(); ++i) { if (i && S[i].BlockIdx != S[i - 1].BlockIdx) ++N; A[i] = N; } return A; }();
	return Ids.IsValidIndex((int32)State) && GMCTags.Has(TEXT("minecraft:block"), FString(TEXT("minecraft:")) + Tag, Ids[State]);
}

bool MCBlockRules::Air(uint32 State) { return State == 0 || FMCPhysicsData::Get().State(State).Has(MCPHYS_AIR); }

static FBox3d RuleBounds(const FMCVoxelShape& V);
bool MCBlockRules::Solid(uint32 State)
{
	static const TArray<uint8> T = []
	{
		static const TSet<FString> On = { TEXT("cobweb"), TEXT("moving_piston"), TEXT("oak_fence"), TEXT("cake"), TEXT("iron_chain"), TEXT("turtle_egg"), TEXT("dried_ghast"), TEXT("conduit"), TEXT("bamboo_sapling"), TEXT("bamboo"), TEXT("bell"), TEXT("lantern"), TEXT("soul_lantern"), TEXT("amethyst_cluster"),
			TEXT("sculk_vein"), TEXT("icicle"), TEXT("pointed_dripstone"), TEXT("sulfur_spike"), TEXT("shulker_box") }; // Properties.forceSolidOn (Blocks.java); whole families by their endings below
		static const TSet<FString> Off = { TEXT("ladder"), TEXT("snow"), TEXT("end_rod"), TEXT("chorus_plant"), TEXT("chorus_flower"), TEXT("azalea"), TEXT("flowering_azalea"), TEXT("big_dripleaf"), TEXT("scaffolding") }; // forceSolidOff; scaffolding has no shape without a player
		static const TCHAR* const Ends[] = { TEXT("_sign"), TEXT("_pressure_plate"), TEXT("_fence_gate"), TEXT("_banner"), TEXT("copper_chain"), TEXT("copper_lantern"), TEXT("lightning_rod"), TEXT("_shulker_box"), TEXT("_wall"), TEXT("_amethyst_bud") };
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const TArray<FMCBlockState>& S = GMCBlockRegistry.States; TArray<uint8> A; A.SetNumZeroed(S.Num());
		for (int32 i = 0; i < S.Num(); ++i)
		{
			const FString& N = S[i].Name; bool b = On.Contains(N) || (N.StartsWith(TEXT("dead_")) && N.Contains(TEXT("_coral"))); for (const TCHAR* E : Ends) b |= N.EndsWith(E, ESearchCase::CaseSensitive);
			if (!b && !Off.Contains(N)) { const FMCVoxelShape& V = D.Shape(D.State(i).Collision); if (!V.IsEmpty()) { const FVector Sz = RuleBounds(V).GetSize(); const double X = Sz.X, Y = Sz.Y, Z = Sz.Z; b = (X + Y + Z) / 3.0 >= 0.7291666666666666 || Y >= 1.0; } }
			A[i] = b;
		}
		return A;
	}();
	return T.IsValidIndex((int32)State) && T[State];
}

bool MCBlockRules::Sturdy(uint32 State, int32 Face) { return FMCPhysicsData::Get().State(State).Sturdy(FMath::Clamp(Face, 0, 5)); }

// VoxelShape.bounds: only cells that are filled count. The grid of a shape often runs from 0 to 1 whatever is in it; until 2026-12-26 its ends were taken, and repeaters, heads and sea pickles counted as full blocks.
static FBox3d RuleBounds(const FMCVoxelShape& V)
{
	FBox3d B(ForceInit); const int32 NX = V.C[0].Num() - 1, NY = V.C[1].Num() - 1, NZ = V.C[2].Num() - 1;
	for (int32 I = 0; I < NX * NY * NZ; ++I) if ((V.Bits[I >> 3] >> (I & 7)) & 1) { const int32 X = I / (NY * NZ), Y = (I / NZ) % NY, Z = I % NZ; B += FVector(V.C[0][X], V.C[1][Y], V.C[2][Z]); B += FVector(V.C[0][X + 1], V.C[1][Y + 1], V.C[2][Z + 1]); }
	return B;
}
// ---- survival (canSurvive) ----
static const FMCVoxelShape& MCRule_Support(uint32 S) // BlockState.getBlockSupportShape: the collision shape but for a few classes
{
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FString& N = RuleName(S); static const FMCVoxelShape Chorus = FMCVoxelShape::Box(0.0625, 0, 0.0625, 0.9375, 0.9375, 0.9375), GateX = FMCVoxelShape::Box(0.375, 0.3125, 0, 0.625, 1.5, 1), GateZ = FMCVoxelShape::Box(0, 0.3125, 0.375, 1, 1.5, 0.625);
	if (N.EndsWith(TEXT("_leaves"))) return D.Empty; if (N == TEXT("snow") || N.EndsWith(TEXT("_hanging_sign"))) return D.Outline(S); if (N == TEXT("chorus_flower")) return Chorus;
	if (N == TEXT("honey_block") || N == TEXT("mud") || N == TEXT("soul_sand") || N.EndsWith(TEXT("shulker_box"))) return D.Cube;
	if (N.EndsWith(TEXT("_fence_gate"))) { const FString F = RuleProp(S, TEXT("facing")); return RuleOn(S, TEXT("open")) ? D.Empty : F == TEXT("east") || F == TEXT("west") ? GateX : GateZ; }
	return D.Shape(D.State(S).Collision);
}
static bool MCRule_Holds(uint32 S, int32 Dir, bool bCenter) // isFaceSturdy with SupportType.CENTER (the middle 2 x 2) or RIGID (the outer ring of 2) for the faces up and down
{
	if (MCBlockRules::Sturdy(S, Dir)) return true; const FMCVoxelShape& V = MCRule_Support(S); if (V.IsEmpty()) return false; const TArray<double>& Y = V.C[1]; const double At = Dir == DUp ? 0.9999999 : 1.0e-7; int32 Slice = -1;
	for (int32 i = 0; i + 1 < Y.Num(); ++i) if (Y[i] <= At && At < Y[i + 1]) Slice = i; if (Slice < 0) return false; // VoxelShape.getFaceShape
	const auto Cuts = [](TArray<double> C) { C.Add(0.0); C.Add(1.0); C.Sort(); return C; }; const TArray<double> X = Cuts(V.C[0]), Z = Cuts(V.C[2]);
	const auto Cell = [](const TArray<double>& C, double P) { for (int32 i = 0; i + 1 < C.Num(); ++i) if (C[i] <= P && P < C[i + 1]) return i; return -1; };
	for (int32 i = 0; i + 1 < X.Num(); ++i) for (int32 j = 0; j + 1 < Z.Num(); ++j)
	{
		const double A = X[i], B = X[i + 1], C = Z[j], E = Z[j + 1]; if (B - A < 1.0e-7 || E - C < 1.0e-7 || V.IsFull(Cell(V.C[0], (A + B) / 2), Slice, Cell(V.C[2], (C + E) / 2))) continue;
		if (bCenter ? A < 0.5625 && B > 0.4375 && C < 0.5625 && E > 0.4375 : A < 0.125 || B > 0.875 || C < 0.125 || E > 0.875) return false; // a hole where the support is needed
	}
	return true;
}

bool MCBlockRules::Survives(const FMCRuleWorld& W, uint32 S, const FIntVector& Pos)
{
	const FString& N = RuleName(S); const FIntVector Up = Pos + GRuleStep[DUp], Down = Pos + GRuleStep[DDown]; const uint32 Below = W.At(Down);
	const auto DirOf = [S](const TCHAR* Key) { const FString V = RuleProp(S, Key); for (int32 d = 0; d < 6; ++d) if (V == GRuleDir[d]) return d; return (int32)DNorth; };
	const auto Behind = [&](const TCHAR* Key) { const int32 d = DirOf(Key); return Sturdy(W.At(Pos + GRuleStep[d ^ 1]), d); }; // the block at the back has a full face towards this one
	const auto Center = [&](uint32 B, int32 Dir) { return !(Dir == DDown && HasTag(B, TEXT("unstable_bottom_center"))) && MCRule_Holds(B, Dir, true); }; // Block.canSupportCenter
	if (N == TEXT("ladder") || N.EndsWith(TEXT("amethyst_bud")) || N == TEXT("amethyst_cluster") || N.EndsWith(TEXT("ice_crystal")) || N.EndsWith(TEXT("_coral_wall_fan"))) return Behind(TEXT("facing")); // LadderBlock, AbstractCrystalClusterBlock, BaseCoralWallFanBlock
	if (N.EndsWith(TEXT("_coral")) || N.EndsWith(TEXT("_coral_fan"))) return Sturdy(Below, DUp);   // BaseCoralPlantTypeBlock
	if (N == TEXT("rail") || N.EndsWith(TEXT("_rail"))) return MCRule_Holds(Below, DUp, false);    // BaseRailBlock
	if (N == TEXT("big_dripleaf")) return RuleIs(Below, TEXT("big_dripleaf")) || RuleIs(Below, TEXT("big_dripleaf_stem")) || HasTag(Below, TEXT("supports_big_dripleaf"));
	if (N == TEXT("big_dripleaf_stem")) return (RuleIs(Below, TEXT("big_dripleaf_stem")) || HasTag(Below, TEXT("supports_big_dripleaf"))) && (RuleIs(W.At(Up), TEXT("big_dripleaf_stem")) || RuleIs(W.At(Up), TEXT("big_dripleaf")));
	if (N == TEXT("small_dripleaf")) // DoublePlantBlock for the upper half; the lower one on dirt only below water, and its own is just that water
	{
		if (RuleProp(S, TEXT("half")) == TEXT("upper")) return RuleIs(Below, TEXT("small_dripleaf")) && RuleProp(Below, TEXT("half")) == TEXT("lower");
		const uint32 Own = W.At(Pos); const bool bWet = RuleOn(Own, TEXT("waterlogged")) || FullWater(W, Pos); return HasTag(Below, TEXT("supports_small_dripleaf")) || (bWet && HasTag(Below, TEXT("supports_vegetation")));
	}
	if (N == TEXT("candle") || N.EndsWith(TEXT("_candle"))) return Center(Below, DUp);
	if (N == TEXT("hanging_roots")) return Sturdy(W.At(Up), DDown);
	if (N.EndsWith(TEXT("lantern")) && !RuleProp(S, TEXT("hanging")).IsEmpty()) return RuleOn(S, TEXT("hanging")) ? Center(W.At(Up), DDown) : Center(Below, DUp);
	if (N == TEXT("mangrove_propagule")) return RuleOn(S, TEXT("hanging")) ? HasTag(W.At(Up), TEXT("supports_hanging_mangrove_propagule")) : HasTag(Below, TEXT("supports_mangrove_propagule"));
	if (N == TEXT("glow_lichen") || N == TEXT("sculk_vein") || N == TEXT("resin_clump")) { bool bAny = false; for (int32 d = 0; d < 6; ++d) if (RuleOn(S, GRuleDir[d])) { if (!RuleAttach(W, Pos, d)) return false; bAny = true; } return bAny; } // MultifaceBlock
	if (N == TEXT("scaffolding")) // getDistance < 7
	{
		int32 Far = 7; if (RuleIs(Below, TEXT("scaffolding"))) Far = RuleNum(Below, TEXT("distance")); else if (Sturdy(Below, DUp)) return true;
		for (int32 d = DNorth; d <= DEast; ++d) { const uint32 B = W.At(Pos + GRuleStep[d]); if (RuleIs(B, TEXT("scaffolding"))) Far = FMath::Min(Far, RuleNum(B, TEXT("distance")) + 1); } return Far < 7;
	}
	if (N == TEXT("sea_pickle")) { if (Sturdy(Below, DUp)) return true; const FMCVoxelShape& V = FMCPhysicsData::Get().Shape(FMCPhysicsData::Get().State(Below).Collision); if (V.IsEmpty()) return false; const FBox3d B = RuleBounds(V); return B.Min.Y <= 0.9999999 && B.Max.Y > 0.9999999; }
	if (!RuleProp(S, TEXT("vertical_direction")).IsEmpty() && !RuleProp(S, TEXT("thickness")).IsEmpty()) // SpeleothemBlock (TIP_DIRECTION)
	{
		const int32 Tip = DirOf(TEXT("vertical_direction")); const uint32 B = W.At(Pos + GRuleStep[Tip ^ 1]); return Sturdy(B, Tip) || (RuleName(B) == N && RuleProp(B, TEXT("vertical_direction")) == GRuleDir[Tip]);
	}
	if (N.EndsWith(TEXT("_wall_hanging_sign"))) return true; if (N.EndsWith(TEXT("_hanging_sign"))) return MCRule_Holds(W.At(Up), DDown, true);
	if (N.EndsWith(TEXT("_wall_sign"))) return Solid(W.At(Pos + GRuleStep[DirOf(TEXT("facing")) ^ 1])); if (N.EndsWith(TEXT("_sign"))) return Solid(Below);
	return true;
}

// ---- cushions (CushionItem.java:33-105, Cushion.java:167-215) ----
bool MCBlockRules::CushionPlaces(const FMCRuleWorld& W, const FVector& Eye, const FIntVector& Clicked, int32 Face, const FVector& Hit)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const uint32 At = W.At(Clicked); FVector Loc = Hit;
	if (HasTag(At, TEXT("cushion_uses_collision_shape"))) // recalculateContextForSpecialCollisionShapes: the same look against the collision shape
	{
		FMCPhysWorld One; One.GetState = [&](int32 X, int32 Y, int32 Z) { return FIntVector(X, Y, Z) == Clicked ? At : 0u; };
		const FMCOutlineHit H = MCPhys_ClipOutline(One, Eye, Hit + (Hit - Eye).GetSafeNormal() * 0.001, 2); if (H.bHit) { Face = H.Face; Loc = H.Location; }
	}
	if (Face != DUp) return false; const FIntVector P = RuleReplaceable(At) ? Clicked : Clicked + GRuleStep[DUp]; // BlockPlaceContext.getClickedPos
	const double Y = Loc.Y, Thin = 0.015625, E = 1.0e-9; const FBox3d Anchor(FVector(P.X, Y - Thin, P.Z), FVector(P.X + 1.0 - E, Y, P.Z + 1.0 - E)); // the cushion is 1 x 0.25 x 1 around the middle of P at height Y
	bool bAnchor = false;
	for (int32 y = FMath::FloorToInt32(Y - Thin - 0.125); y <= FMath::FloorToInt32(Y) && !bAnchor; ++y) // hasAnchorBelow: the bounds of a block's outline reach into the thin layer below
	{
		const uint32 S = W.At(FIntVector(P.X, y, P.Z)); const FMCVoxelShape& V = D.Outline(S); if (V.IsEmpty()) continue; const FMCPhysState& St = D.State(S); FVector O(P.X, y, P.Z); if (St.Has(MCPHYS_OUTLINE_OFFSET)) O += FMCPhysicsData::ShapeOffset(St, P.X, P.Z);
		const FBox3d Bd = RuleBounds(V); const FVector Lo = O + Bd.Min, Hi = O + Bd.Max; bAnchor = Lo.X < Anchor.Max.X && Hi.X > Anchor.Min.X && Lo.Y < Anchor.Max.Y && Hi.Y > Anchor.Min.Y && Lo.Z < Anchor.Max.Z && Hi.Z > Anchor.Min.Z;
	}
	if (!bAnchor) return false;
	bool bCovered = true; for (int32 y = FMath::FloorToInt32(Y + E); y <= FMath::FloorToInt32(Y + 0.25 - E); ++y) bCovered &= D.State(W.At(FIntVector(P.X, y, P.Z))).Has(MCPHYS_SUFFOCATING); if (bCovered) return false; // isCoveredBySuffocatingBlocks
	TArray<FBox3d> Solids; TArray<double> Cut[3]; const FVector Lo(P.X, Y, P.Z), Hi(P.X + 1.0, Y + Thin, P.Z + 1.0); for (int32 a = 0; a < 3; ++a) { Cut[a].Add(Lo[a]); Cut[a].Add(Hi[a]); } // isAnchorBuried: the collision shapes together fill the layer it rests in
	for (int32 y = FMath::FloorToInt32(Y) - 1; y <= FMath::FloorToInt32(Y + Thin - E); ++y)
	{
		const uint32 S = W.At(FIntVector(P.X, y, P.Z)); const FMCPhysState& St = D.State(S); const FMCVoxelShape& V = D.Shape(St.Collision); if (V.IsEmpty()) continue; FVector O(P.X, y, P.Z); if (St.Has(MCPHYS_COLLISION_OFFSET)) O += FMCPhysicsData::ShapeOffset(St, P.X, P.Z);
		for (int32 i = 0; i + 1 < V.C[0].Num(); ++i) for (int32 j = 0; j + 1 < V.C[1].Num(); ++j) for (int32 k = 0; k + 1 < V.C[2].Num(); ++k) if (V.IsFull(i, j, k))
		{
			const FBox3d B(O + FVector(V.C[0][i], V.C[1][j], V.C[2][k]), O + FVector(V.C[0][i + 1], V.C[1][j + 1], V.C[2][k + 1])); Solids.Add(B); for (int32 a = 0; a < 3; ++a) for (const double C : { B.Min[a], B.Max[a] }) if (C > Lo[a] && C < Hi[a]) Cut[a].Add(C);
		}
	}
	for (TArray<double>& C : Cut) C.Sort();
	for (int32 i = 0; i + 1 < Cut[0].Num(); ++i) for (int32 j = 0; j + 1 < Cut[1].Num(); ++j) for (int32 k = 0; k + 1 < Cut[2].Num(); ++k)
	{
		if (Cut[0][i + 1] - Cut[0][i] < 1.0e-7 || Cut[1][j + 1] - Cut[1][j] < 1.0e-7 || Cut[2][k + 1] - Cut[2][k] < 1.0e-7) continue;
		const FVector M((Cut[0][i] + Cut[0][i + 1]) / 2, (Cut[1][j] + Cut[1][j + 1]) / 2, (Cut[2][k] + Cut[2][k + 1]) / 2); if (!Solids.ContainsByPredicate([&M](const FBox3d& B) { return B.IsInsideOrOn(M); })) return true; // a free spot
	}
	return false;
}

bool MCBlockRules::FullWater(const FMCRuleWorld& W, const FIntVector& Pos) { const uint32 S = W.At(Pos); return RuleIs(S, TEXT("water")) && FMCPhysicsData::Get().State(S).Amount == 8; }

bool MCBlockRules::Bonemeal(const FMCRuleWorld& W, const FIntVector& Pos)
{
	const uint32 S = W.At(Pos); const FString& N = RuleName(S); const FRulePlant R = RulePlantOf(N); const FIntVector Up = Pos + GRuleStep[DUp], Down = Pos + GRuleStep[DDown];
	const auto Body = [&](const FIntVector& Dir) { FIntVector P = Pos; do P += Dir; while (W.At(P) != 0 && RuleName(W.At(P)) == N); const FString Head = N.LeftChop(6); return RuleName(W.At(P)) == Head ? P : FIntVector(MAX_int32); }; // BlockUtil.getTopConnectedBlock: over "<head>_plant" to the head
	const auto Grows = [&](const FIntVector& P, const TCHAR* Head) { return W.Inside(P.Y) && (FCString::Strcmp(Head, TEXT("kelp")) == 0 ? RuleIs(W.At(P), TEXT("water")) : Air(W.At(P))); }; // canGrowInto of the head block
	const auto Leaf = [&](const FIntVector& P) { const uint32 B = W.At(P); return W.Inside(P.Y) && (Air(B) || RuleIs(B, TEXT("water")) || RuleIs(B, TEXT("small_dripleaf"))); }; // BigDripleafBlock.canGrowInto (:117-120)
	switch (R.Kind)
	{
	case ERulePlant::Always: return true;
	case ERulePlant::AirAbove: return Air(W.At(Up));
	case ERulePlant::AirAboveInside: return Air(W.At(Up)) && W.Inside(Up.Y);
	case ERulePlant::AirBelow: return Air(W.At(Down));
	case ERulePlant::AirBelowInside: return Air(W.At(Down)) && W.Inside(Down.Y);
	case ERulePlant::Bamboo: // BambooStalkBlock (:148-156)
	{
		int32 Over = 0, Under = 0; while (Over < 16 && RuleIs(W.State(Pos.X, Pos.Y + Over + 1, Pos.Z), TEXT("bamboo"))) ++Over; while (Under < 16 && RuleIs(W.State(Pos.X, Pos.Y - Under - 1, Pos.Z), TEXT("bamboo"))) ++Under;
		return Over + Under + 1 < 16 && RuleNum(W.State(Pos.X, Pos.Y + Over, Pos.Z), TEXT("stage")) != 1 && W.Inside(Pos.Y + Over + 1) && Air(W.State(Pos.X, Pos.Y + Over + 1, Pos.Z));
	}
	case ERulePlant::Dripleaf: return Leaf(Up);
	case ERulePlant::DripleafStem: { FIntVector P = Up; while (RuleIs(W.At(P), TEXT("big_dripleaf_stem"))) ++P.Y; return RuleIs(W.At(P), TEXT("big_dripleaf")) && Leaf(P + GRuleStep[DUp]); }
	case ERulePlant::Spread: return RuleSpreads(W, Pos, TEXT("supports_vegetation"));
	case ERulePlant::SpreadDry: return RuleSpreads(W, Pos, TEXT("supports_dry_vegetation"));
	case ERulePlant::NoBerries: return !RuleOn(S, TEXT("berries"));
	case ERulePlant::Age: return RuleNum(S, TEXT("age")) < R.Max;
	case ERulePlant::HeadUp: return Grows(Up, *N);
	case ERulePlant::HeadDown: return Grows(Down, *N);
	case ERulePlant::BodyUp: { const FIntVector P = Body(GRuleStep[DUp]); return P.X != MAX_int32 && Grows(P + GRuleStep[DUp], *N.LeftChop(6)); }
	case ERulePlant::BodyDown: { const FIntVector P = Body(GRuleStep[DDown]); return P.X != MAX_int32 && Grows(P + GRuleStep[DDown], *N.LeftChop(6)); }
	case ERulePlant::Lichen: return RuleLichen(W, Pos, S);
	case ERulePlant::Moss: { FIntVector P = Down; while (RuleName(W.At(P)) == N) --P.Y; return Air(W.At(P)) && W.Inside(P.Y); } // HangingMossBlock (:94-113)
	case ERulePlant::Propagule: return !RuleOn(S, TEXT("hanging")) || RuleNum(S, TEXT("age")) != 4;
	case ERulePlant::Carpet: return RulePaleCarpet(W, Pos, S);
	case ERulePlant::Fungus: return RuleIs(W.At(Down), N == TEXT("warped_fungus") ? TEXT("warped_nylium") : TEXT("crimson_nylium")) && W.Inside(Up.Y);
	case ERulePlant::Netherrack: // NetherrackBlock (:20-24)
	{
		const uint32 A = W.At(Up); const FMCBlockState* B = GMCBlockRegistry.GetState(A); if (A != 0 && !(B && (B->Flags & GMCBlockModels::MCOF_SKY_DOWN))) return false;
		for (int32 x = -1; x <= 1; ++x) for (int32 y = -1; y <= 1; ++y) for (int32 z = -1; z <= 1; ++z) if (HasTag(W.State(Pos.X + x, Pos.Y + y, Pos.Z + z), TEXT("nylium"))) return true;
		return false;
	}
	case ERulePlant::Pitcher: // PitcherCropBlock (:176-197)
	{
		const auto Lower = [](uint32 B) { return RuleIs(B, TEXT("pitcher_crop")) && RuleProp(B, TEXT("half")) == TEXT("lower"); }; FIntVector P = Pos; if (!Lower(S)) { P = Down; if (!Lower(W.At(P))) return false; }
		const int32 Age = RuleNum(W.At(P), TEXT("age")); if (Age >= 4 || W.Light(P.X, P.Y, P.Z) < 8 || !W.Inside(P.Y + 1)) return false; const uint32 Over = W.State(P.X, P.Y + 1, P.Z); return Age + 1 < 3 || Air(Over) || RuleIs(Over, TEXT("pitcher_crop"));
	}
	case ERulePlant::Pickle: return RuleOn(S, TEXT("waterlogged")) && HasTag(W.At(Down), TEXT("coral_blocks"));
	case ERulePlant::Seagrass: return RuleIs(W.At(Up), TEXT("water"));
	case ERulePlant::SmallDripleaf: { const bool bLow = RuleProp(S, TEXT("half")) == TEXT("lower"); const uint32 O = W.At(bLow ? Up : Down); return RuleName(O) == N && RuleProp(O, TEXT("half")) == (bLow ? TEXT("upper") : TEXT("lower")); }
	case ERulePlant::Tall: return RuleSurvives(W, Pos, TEXT("supports_vegetation")) && Air(W.At(Up)) && W.Inside(Up.Y);
	default: return false;
	}
}

uint32 MCBlockRules::Fire(const FMCRuleWorld& W, const FIntVector& Pos)
{
	const uint32 Below = W.At(Pos + GRuleStep[DDown]); const bool bSoul = HasTag(Below, TEXT("soul_fire_base_blocks")), bFloor = MCAmbientParticles::IsFlammable(Below) || FMCPhysicsData::Get().State(Below).Sturdy(DUp); const TArray<FMCBlockState>& All = GMCBlockRegistry.States;
	static uint32 First[2] = { 0, 0 }; if (!First[0]) for (int32 i = 0; i < All.Num(); ++i) { if (!First[0] && All[i].Name == TEXT("fire")) First[0] = i; if (!First[1] && All[i].Name == TEXT("soul_fire")) First[1] = i; }
	if (bSoul) return First[1];
	bool Side[6] = {}; if (!bFloor) for (int32 d = DUp; d <= DEast; ++d) Side[d] = MCAmbientParticles::IsFlammable(W.At(Pos + GRuleStep[d])); // FireBlock.getStateForPlacement (:101-118): the sides that burn; "down" has no property
	for (int32 i = First[0]; All.IsValidIndex(i) && All[i].Name == TEXT("fire"); ++i)
	{
		bool bFit = All[i].Props.FindRef(TEXT("age")) == TEXT("0"); for (int32 d = DUp; d <= DEast && bFit; ++d) bFit = (All[i].Props.FindRef(GRuleDir[d]) == TEXT("true")) == Side[d]; if (bFit) return i;
	}
	return First[0];
}

bool MCBlockRules::FireFits(const FMCRuleWorld& W, const FIntVector& Pos, bool bPortalDimension)
{
	if (!Air(W.At(Pos))) return false;
	if (W.Inside(Pos.Y) && FMath::Abs(Pos.X) < 30000000 && FMath::Abs(Pos.Z) < 30000000) // isInValidBounds, then canSurvive of fire or soul fire
	{
		const uint32 Below = W.At(Pos + GRuleStep[DDown]); if (HasTag(Below, TEXT("soul_fire_base_blocks")) || FMCPhysicsData::Get().State(Below).Sturdy(DUp)) return true;
		for (const FIntVector& D : GRuleStep) if (MCAmbientParticles::IsFlammable(W.At(Pos + D))) return true;
	}
	if (!bPortalDimension) return false;
	for (const FIntVector& D : GRuleStep) if (RulePortalFrame(W.At(Pos + D))) return RulePortal(W, Pos, GRuleStep[DWest]) || RulePortal(W, Pos, GRuleStep[DSouth]); // isPortal: an empty frame on either axis
	return false;
}
