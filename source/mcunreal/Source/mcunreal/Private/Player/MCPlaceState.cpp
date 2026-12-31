#include "Player/MCPlaceState.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Algo/StableSort.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCModelRuntime.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCHud.h"
#include "Gui/MCMenuRules.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "Player/MCActions.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlock.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"

namespace
{
using namespace MCBlk;

// ---- one placement ----

struct FSite // the world with what this placement has changed so far, and where the player clicked
{
	const FMCPlaceTry& T; FMCRuleWorld World; TArray<FMCPlaced::FChange> Done; bool bSure = true; // not sure: the rest is up to the server
	int32 Item = -1, Face = Up, Ahead = North, Seen[6], Tries[6]; FIntVector Hit, Beside; FVector At; bool bInside = false, bInto = true; // Seen: the six ways, the one looked at most first; Tries: in the order to be tried; Into: the new block takes the place of the clicked one

	explicit FSite(const FMCPlaceTry& In) : T(In), World(In.World)
	{
		World.State = [this](int32 X, int32 Y, int32 Z) { const FIntVector P(X, Y, Z); for (const auto& C : Done) if (C.Pos == P) return C.State; return T.World.State(X, Y, Z); }; Ahead = WayOf(T.Yaw);
		const double Yaw = FMath::DegreesToRadians((double)T.Yaw), Pitch = FMath::DegreesToRadians((double)T.Pitch); const double Look[3] = { -FMath::Sin(Pitch), FMath::Cos(Yaw) * FMath::Cos(Pitch), -FMath::Sin(Yaw) * FMath::Cos(Pitch) }; // up, south, east
		int32 Lines[3] = { 0, 1, 2 }; Algo::StableSort(Lines, [&Look](int32 A, int32 B) { return FMath::Abs(Look[A]) > FMath::Abs(Look[B]) + 1e-9; }); for (int32 I = 0; I < 3; ++I) { Seen[I] = Lines[I] * 2 + (Look[Lines[I]] > 0); Seen[5 - I] = Back(Seen[I]); }
	}
	void Click(const FIntVector& P, int32 Side, const FVector& Where, bool bIn)
	{
		Hit = P; Face = Side; At = Where; bInside = bIn; Beside = P + Step[Side]; bInto = true; bInto = Yields(Of(P)); FMemory::Memcpy(Tries, Seen, sizeof(Seen)); if (bInto) return;
		const int32 To = Back(Side); int32 I = 5; while (I > 0 && Tries[I] != To) --I; for (; I > 0; --I) Tries[I] = Tries[I - 1]; Tries[0] = To; // first against the clicked block
	}
	FIntVector Spot() const { return bInto ? Hit : Beside; } FB Of(const FIntVector& P) const { return { World.At(P) }; } FB Of(const FIntVector& P, int32 D) const { return Of(P + Step[D]); }
	bool InHand(FB B) const { return B.Nr() == Item; } bool UpperHalf(double Y) const { return At.Y - Y > 0.5; }

	// Whether the block makes room for the one in the hand; more of the same can share a place.
	bool Yields(FB B) const
	{
		const bool bPlain = !InHand(B) && (B.Air() || MCAmbientParticles::IsReplaceable(B.Id)); const auto More = [&](const TCHAR* Count) { return bPlain || (InHand(B) && !T.bSneaking && B.Num(Count) < 4); };
		switch (B.Kind().Family)
		{
		case EF::Candle: return More(TEXT("candles")); case EF::Pickle: return More(TEXT("pickles")); case EF::Eggs: return More(TEXT("eggs")); case EF::Petals: return More(Pieces(B)); case EF::Scaffold: return InHand(B);
		case EF::Pitcher: return bPlain && !B.Is(TEXT("pitcher_crop"));
		case EF::Lichen: return !InHand(B) || Algo::AnyOf(Named, [&B](const TCHAR* D) { return B.Says(D, TEXT("false")) || !B.Key(D); });
		case EF::Snow: { const int32 L = B.Num(TEXT("layers")); return InHand(B) && L < 8 ? !bInto || Face == Up : L == 1; }
		case EF::Slab: { const FString& Has = B.Get(TEXT("type")); if (!InHand(B) || Has == TEXT("double")) return false; if (!bInto) return true; const bool bLow = Has == TEXT("bottom"); return Face == (bLow ? Up : Down) || (Face > Up && UpperHalf(Hit.Y) == bLow); }
		case EF::Vine: return Of(Spot()).Is(EF::Vine) ? Sides(B) < 5 : bPlain;
		default: return bPlain;
		}
	}
	static const TCHAR* Pieces(FB B) { return B.Key(TEXT("segment_amount")) ? TEXT("segment_amount") : TEXT("flower_amount"); }
	static int32 Sides(FB B) { int32 N = 0; for (int32 D = Up; D < 6; ++D) N += B.On(Named[D]); return N; }

	// ---- what holds a block ----
	bool Firm(const FIntVector& P, int32 Side) const { return Of(P).Firm(Side); } bool Leans(const FIntVector& P, int32 Way) const { return Firm(P + Step[Back(Way)], Way); } // against the block behind it
	static bool Sticks(FB To, int32 D) { return To.Firm(Back(D)) || To.FullSide(Back(D)); } bool Sticks(const FIntVector& P, int32 D) const { return Sticks(Of(P, D), D); }
	static bool CoversAt(const FMCVoxelShape& V, FB B, uint32 Moves, const FIntVector& P, int32 Side, FBox2d R) { if (B.Body().Has(Moves)) { const FVector O = FMCPhysicsData::ShapeOffset(B.Body(), P.X, P.Z); R = R.ShiftBy({ -O.X, -O.Z }); } return Covers(V, Side, R); }
	bool Middle(const FIntVector& P, int32 Side) const // the block at P holds something thin on that side
	{
		const FB B = Of(P); if (Side == Down && B.Tag(TEXT("unstable_bottom_center"))) return false; if (B.Body().Has(MCPHYS_COLLISION_OFFSET)) return CoversAt(B.Shape(), B, MCPHYS_COLLISION_OFFSET, P, Side, FBox2d({ 0.4375, 0.4375 }, { 0.5625, 0.5625 })); return B.HoldsThin(Side);
	}
	bool OnMiddle(const FIntVector& P) const { return Middle(P + Step[Down], Up); } bool UnderMiddle(const FIntVector& P) const { return Middle(P + Step[Up], Down); } bool OnRim(const FIntVector& P) const { return Of(P, Down).HoldsRail(); }

	bool Stays(FB B, const FIntVector& P) const
	{
		const FKind& K = B.Kind(); const FB Low = Of(P, Down), High = Of(P, Up); const auto Beside4 = [&](auto Is) { for (const int32 D : Round) if (Is(Of(P, D))) return true; return false; };
		switch (K.Family)
		{
		case EF::Plant: case EF::Bamboo: case EF::BambooShoot: return Low.Tag(K.Ground);
		case EF::Petals: return K.Ground.IsEmpty() ? Low.Firm(Up) : Low.Tag(K.Ground);
		case EF::PlantTall: case EF::Pitcher: if (B.Says(TEXT("half"), TEXT("upper"))) return Low.Same(B) && Low.Says(TEXT("half"), TEXT("lower")); return Low.Tag(K.Ground) && (K.Family == EF::PlantTall || World.Light(P.X, P.Y, P.Z) >= 8);
		case EF::Mushroom: case EF::Torch: case EF::Candle: return OnMiddle(P);
		case EF::Lantern: return B.On(TEXT("hanging")) ? UnderMiddle(P) : OnMiddle(P);
		case EF::Hanging: return UnderMiddle(P); case EF::Spore: return UnderMiddle(P) && !Of(P).Water();
		case EF::Plate: return OnRim(P) || OnMiddle(P); case EF::Diode: return OnRim(P);
		case EF::Banner: case EF::Sign: case EF::Cake: return Low.Solid(); case EF::Post: return Of(P, Back(B.Way())).Solid();
		case EF::Shelf: case EF::Hook: return Leans(P, B.Way()); case EF::Lever: return !B.Key(TEXT("powered")) || Leans(P, Out(B)); /* a grindstone stands anywhere */ case EF::Bell: return Out(B) == Down ? UnderMiddle(P) : Leans(P, Out(B));
		case EF::WaterLeaf: return !Of(P).Fluid() && (Low.Tag(K.Ground) || (Low.Source() && Low.FluidTag(K.Ground)));
		case EF::SeaGrass: return Low.Firm(Up) && !Low.Tag(TEXT("cannot_support_seagrass")); case EF::Pickle: return Low.TopTouched() || Low.Firm(Up);
		case EF::Cactus: if (B.Is(TEXT("cactus_flower"))) return Low.Tag(TEXT("support_override_cactus_flower")) || OnMiddle(P); return (Low.Is(TEXT("cactus")) || Low.Tag(TEXT("supports_cactus"))) && !Liquid(High) && !Beside4([](FB O) { return O.Solid() || O.Body().Fluid == 2; });
		case EF::Reed: return Low.Is(EF::Reed) || (Low.Tag(TEXT("supports_sugar_cane")) && [&] { for (const int32 D : Round) { const FB O = Of(P + Step[Down], D); if (O.Tag(TEXT("supports_sugar_cane_adjacently")) || O.FluidTag(TEXT("supports_sugar_cane_adjacently"))) return true; } return false; }());
		case EF::Carpet: return !Low.Air(); case EF::MossCarpet: return B.On(TEXT("bottom")) ? !Low.Air() : Low.Is(EF::MossCarpet) && Low.On(TEXT("bottom"));
		case EF::ChorusFlower: { if (Low.Is(EF::ChorusPlant) || Low.Tag(TEXT("supports_chorus_flower"))) return true; int32 N = 0; return Low.Air() && !Beside4([&N](FB O) { N += O.Is(EF::ChorusPlant); return !O.Is(EF::ChorusPlant) && !O.Air(); }) && N == 1; }
		case EF::ChorusPlant:
		{
			const auto Holds = [](FB O) { return O.Is(EF::ChorusPlant) || O.Tag(TEXT("supports_chorus_plant")); }; const bool bBetween = !High.Air() && !Low.Air(); // a branch reaches one block out from a stem, and not between two blocks
			for (const int32 D : Round) if (Of(P, D).Is(EF::ChorusPlant)) { if (bBetween) return false; if (Holds(Of(P + Step[D], Down))) return true; } return Holds(Low);
		}
		case EF::Cocoa: return Of(P, B.Way()).Tag(TEXT("supports_cocoa")); case EF::Door: return B.Says(TEXT("half"), TEXT("lower")) ? Low.Firm(Up) : Low.Same(B);
		case EF::Ground: return !High.Solid() || (B.Is(TEXT("farmland")) ? High.Tag(TEXT("maintains_farmland")) : High.Is(EF::Gate));
		case EF::Fire: if (Low.Firm(Up)) return true; for (int32 D = 0; D < 6; ++D) if (MCAmbientParticles::IsFlammable(Of(P, D).Id)) return true; return false;
		case EF::Shoot: case EF::ShootBody: { const int32 Way = Grows(B); const FB From = Of(P, Back(Way)); return !(K.Name.StartsWith(TEXT("kelp")) && From.Tag(TEXT("cannot_support_kelp"))) && (OnePlant(From, B) || From.Firm(Way)); }
		case EF::Moss: return Sticks(P, Up) || High.Is(EF::Moss);
		case EF::Snow: return !Low.Tag(TEXT("cannot_support_snow_layer")) && (Low.Tag(TEXT("support_override_snow_layer")) || Low.FullSide(Up) || (Low.Is(EF::Snow) && Low.Num(TEXT("layers")) == 8));
		case EF::Vine: return Sides(VineLeft(B, P)) > 0; case EF::Wire: return HoldsWire(Low);
		case EF::Ladder: case EF::Bud: return Leans(P, B.Way()); case EF::CoralFan: return Low.Firm(Up); case EF::Roots: return High.Firm(Down); case EF::Rail: return OnRim(P);
		case EF::BigLeaf: return Low.Is(EF::BigLeaf) || Low.Is(EF::LeafStem) || Low.Tag(TEXT("supports_big_dripleaf")); case EF::LeafStem: return (Low.Is(EF::LeafStem) || Low.Tag(TEXT("supports_big_dripleaf"))) && (High.Is(EF::LeafStem) || High.Is(EF::BigLeaf));
		case EF::SmallLeaf: { if (B.Says(TEXT("half"), TEXT("upper"))) return Low.Same(B) && Low.Says(TEXT("half"), TEXT("lower")); const FB Here = Of(P); return Low.Tag(TEXT("supports_small_dripleaf")) || ((Here.On(TEXT("waterlogged")) || (Here.Is(TEXT("water")) && Here.FullWater())) && Low.Tag(TEXT("supports_vegetation"))); } // on plain earth only under water
		case EF::Propagule: return B.On(TEXT("hanging")) ? High.Tag(TEXT("supports_hanging_mangrove_propagule")) : Low.Tag(TEXT("supports_mangrove_propagule"));
		case EF::Lichen: { bool bAny = false; for (int32 D = 0; D < 6; ++D) if (B.On(Named[D])) { bAny = true; if (!Sticks(P, D)) return false; } return bAny; }
		case EF::Scaffold: return FromGround(P) < 7; case EF::Spike: return SpikeHolds(B, P, SpikeTo(B, Up) ? Up : Down);
		default: return true;
		}
	}
	static bool Liquid(FB B) { return B.Is(TEXT("water")) || B.Is(TEXT("lava")) || B.Is(TEXT("bubble_column")); }
	static int32 Out(FB B) // which way a lever, a button or a bell stands off from what holds it
	{
		const FString& On = B.Get(B.Is(EF::Bell) ? TEXT("attachment") : TEXT("face")); return On == TEXT("floor") ? Up : On == TEXT("ceiling") ? Down : B.Is(EF::Bell) ? Back(B.Way()) : B.Way();
	}
	static int32 Grows(FB B) { return B.Name().StartsWith(TEXT("kelp")) || B.Name().StartsWith(TEXT("twisting")) ? Up : Down; }
	static FString Root(FB B) { FString N = B.Name(); if (B.Is(EF::ShootBody)) N.RemoveFromEnd(TEXT("_plant")); return N; } static bool OnePlant(FB A, FB B) { return (A.Is(EF::Shoot) || A.Is(EF::ShootBody)) && Root(A) == Root(B); }
	static FB Swap(FB B) { return FB::New(B.Is(EF::Shoot) ? B.Name() + TEXT("_plant") : Root(B)).With(TEXT("berries"), B.Get(TEXT("berries"))); } // the tip becomes stem, the stem tip

	// ---- power ----
	int32 Strength(FB B) const // what the block gives by itself
	{
		if (!(B.Kind().Flags & GivesPower)) return 0; if (B.Is(TEXT("redstone_block"))) return 15; if (B.Key(TEXT("power"))) return B.Num(TEXT("power")); return B.On(B.Key(TEXT("lit")) && B.Name().EndsWith(TEXT("torch")) ? TEXT("lit") : TEXT("powered")) ? 15 : 0;
	}
	int32 Gives(FB B, const FIntVector& P, int32 D) // to the block that lies the other way from D
	{
		if (!(B.Kind().Flags & GivesPower)) return 0; if (B.Is(TEXT("comparator")) || B.Is(TEXT("jukebox"))) { bSure &= !B.On(TEXT("powered")) && !B.On(TEXT("has_record")); return 0; } // how much only the server knows
		if (B.Is(EF::Wire)) return D == Up || (D != Down && !WireJoined(P, B).Says(Named[Back(D)], TEXT("none"))) ? Strength(B) : 0;
		if (B.Is(TEXT("repeater")) || B.Is(TEXT("observer"))) return B.Way() == D ? Strength(B) : 0; if (B.Is(TEXT("redstone_torch"))) return D == Up ? 0 : Strength(B); if (B.Is(TEXT("redstone_wall_torch")) || B.Is(TEXT("calibrated_sculk_sensor"))) return B.Way() == D ? 0 : Strength(B); return Strength(B);
	}
	int32 GivesThrough(FB B, const FIntVector& P, int32 D) // and through a solid block
	{
		const FString& N = B.Name(); if (B.Is(EF::Wire) || B.Is(EF::Diode) || N == TEXT("observer")) return Gives(B, P, D); if (B.Is(EF::Lever) && B.Key(TEXT("powered"))) return Out(B) == D ? Strength(B) : 0; if (B.Is(EF::Hook) || N.EndsWith(TEXT("lightning_rod"))) return B.Way() == D ? Strength(B) : 0;
		if (N.StartsWith(TEXT("redstone_")) && N.EndsWith(TEXT("torch"))) return D == Down ? Strength(B) : 0; return D == Up && (B.Is(EF::Plate) || N == TEXT("lectern") || N == TEXT("detector_rail") || N.EndsWith(TEXT("sculk_sensor"))) ? Gives(B, P, D) : 0;
	}
	bool Powered(const FIntVector& P)
	{
		for (int32 D = 0; D < 6; ++D) { const FIntVector Q = P + Step[D]; const FB B = Of(Q); if (Gives(B, Q, D) > 0) return true; if (B.CarriesPower()) for (int32 E = 0; E < 6; ++E) if (GivesThrough(Of(Q, E), Q + Step[E], E) > 0) return true; } return false;
	}
	FB Lit(FB B, const FIntVector& P, const TCHAR* Also = nullptr) { const bool bOn = Powered(P); B = B.With(TEXT("powered"), bOn); return Also ? B.With(Also, bOn) : B; }

	static bool HoldsWire(FB B) { return B.Firm(Up) || B.Is(TEXT("hopper")); }
	static bool WireLikes(FB B, int32 D) { if (B.Is(EF::Wire)) return true; if (D < 0) return false; if (B.Is(TEXT("repeater"))) return Line(B.Way()) == Line(D); if (B.Is(TEXT("observer"))) return B.Way() == D; return (B.Kind().Flags & GivesPower) != 0; } // D -1: from above or below
	const TCHAR* WireTo(const FIntVector& P, int32 D) const
	{
		const FIntVector Q = P + Step[D]; const FB B = Of(Q), Over = Of(P, Up); if (!Over.CarriesPower() && (B.Is(EF::Trapdoor) || HoldsWire(B)) && WireLikes(Of(Q, Up), -1)) return B.Firm(Back(D)) ? TEXT("up") : TEXT("side");
		return WireLikes(B, D) || (!B.CarriesPower() && WireLikes(Of(Q, Down), -1)) ? TEXT("side") : TEXT("none");
	}
	static bool Runs(FB Wire, int32 D) { return !Wire.Says(Named[D], TEXT("none")); }
	FB WireJoined(const FIntVector& P, FB Was) const // a dot stays a dot; otherwise a wire that goes one way only goes on straight, and one that goes nowhere is a cross
	{
		FB B = FB{ Was.Kind().Fresh }.With(TEXT("power"), Was.Get(TEXT("power"))); int32 To = 0, Before = 0; for (int32 I = 0; I < 4; ++I) { B = B.With(Named[Round[I]], WireTo(P, Round[I])); To |= Runs(B, Round[I]) << I; Before |= Runs(Was, Round[I]) << I; } if (!To && !Before) return B;
		const bool bAlong = To & 5, bAcross = To & 10; for (int32 I = 0; I < 4; ++I) if (!(To >> I & 1) && !(I & 1 ? bAlong : bAcross)) B = B.With(Named[Round[I]], TEXT("side")); return B;
	}

	// ---- what joins its neighbours ----
	static bool GateBeside(FB B, int32 D) { return B.Is(EF::Gate) && Line(B.Way()) != Line(D); }
	static bool Joins(FB Me, FB B, int32 D) // B lies at D
	{
		const bool bFirm = !(B.Kind().Flags & Loose) && B.Firm(Back(D)), bWall = B.Tag(TEXT("walls")); if (bFirm) return true; if (Me.Is(EF::Fence)) return GateBeside(B, D) || (B.Tag(TEXT("fences")) && B.Tag(TEXT("wooden_fences")) == Me.Tag(TEXT("wooden_fences"))); return bWall || B.Is(EF::Bars) || (Me.Is(EF::Wall) && GateBeside(B, D));
	}
	FB WallUnder(FB B, const FIntVector& P, FB Over, const bool (&Joined)[6]) const // its arms are tall where the block above covers them; the post stands where the arms do not run straight through
	{
		const bool bSeen = Over.Tag(TEXT("wall_side_shape_override")); const FMCVoxelShape& V = bSeen ? FMCPhysicsData::Get().Outline(Over.Id) : Over.Shape(); const uint32 Moves = bSeen ? MCPHYS_OUTLINE_OFFSET : MCPHYS_COLLISION_OFFSET; const FIntVector Q = P + Step[Up]; constexpr double A = 0.4375, Z = 0.5625;
		const FBox2d Arm[6] = { {}, {}, FBox2d({ A, 0 }, { Z, Z }), FBox2d({ A, A }, { Z, 1 }), FBox2d({ 0, A }, { Z, Z }), FBox2d({ A, A }, { 1, Z }) }; int32 Tall[6] = {}; for (const int32 D : Round) { Tall[D] = !Joined[D] ? 0 : CoversAt(V, Over, Moves, Q, Down, Arm[D]) ? 2 : 1; static const TCHAR* const How[] = { TEXT("none"), TEXT("low"), TEXT("tall") }; B = B.With(Named[D], How[Tall[D]]); }
		const bool bNs = Tall[North] && Tall[South], bWe = Tall[West] && Tall[East], bEven = !Tall[North] == !Tall[South] && !Tall[West] == !Tall[East] && (bNs || bWe), bHidden = (Tall[North] == 2 && Tall[South] == 2) || (Tall[West] == 2 && Tall[East] == 2);
		return B.With(TEXT("up"), (Over.Is(EF::Wall) && Over.On(TEXT("up"))) || !bEven || (!bHidden && (Over.Tag(TEXT("wall_post_override")) || CoversAt(V, Over, Moves, Q, Down, FBox2d({ A, A }, { Z, Z })))));
	}
	FString Corner(FB B, const FIntVector& P) const // stairs: the one behind turns it outwards, the one in front inwards, unless its own line goes on there
	{
		const int32 F = B.Way(); const FString& Half = B.Get(TEXT("half")); const auto Stair = [&](int32 D) { const FB O = Of(P, D); return O.Is(EF::Stairs) && O.Get(TEXT("half")) == Half ? O.Way() : -1; };
		for (const bool bOuter : { true, false }) { const int32 O = Stair(bOuter ? F : Back(F)); if (O < 0 || Line(O) == Line(F) || Stair(bOuter ? Back(O) : O) == F) continue; return FString(bOuter ? TEXT("outer_") : TEXT("inner_")) + (O == LeftOf(F) ? TEXT("left") : TEXT("right")); } return TEXT("straight");
	}
	static bool ChestPair(FB Me, FB O) { return Me.Is(EF::CopperChest) ? O.Tag(TEXT("copper_chests")) && O.Key(TEXT("type")) : O.Same(Me); } static bool Single(FB B) { return B.Says(TEXT("type"), TEXT("single")); }
	static int32 Partner(FB Chest) { return Chest.Says(TEXT("type"), TEXT("left")) ? RightOf(Chest.Way()) : LeftOf(Chest.Way()); }
	int32 FreeChest(FB Me, const FIntVector& P, int32 D) const { const FB O = Of(P, D); return ChestPair(Me, O) && Single(O) ? O.Way() : -1; }
	FB Younger(FB Chest, const FIntVector& P) const // a pair of copper chests is as old as the younger one, and waxed only when both are
	{
		const FB O = Of(P, Partner(Chest)); if (Single(Chest) || !O.Is(EF::CopperChest)) return Chest; const auto Age = [](FB B) { const FString& N = B.Name(); return N.Contains(TEXT("oxidized")) ? 3 : N.Contains(TEXT("weathered")) ? 2 : N.Contains(TEXT("exposed")) ? 1 : 0; };
		FString N = Age(Chest) <= Age(O) ? Chest.Name() : O.Name(); if (!Chest.Name().StartsWith(TEXT("waxed_")) || !O.Name().StartsWith(TEXT("waxed_"))) N.RemoveFromStart(TEXT("waxed_")); return FB::New(N).Like(Chest);
	}
	bool HingeRight(const FIntVector& P) const // away from the side with more wall, or towards the half of the block that was clicked
	{
		const int32 L = LeftOf(Ahead), R = RightOf(Ahead); int32 Wall = 0; for (int32 Y = 0; Y < 2; ++Y) { const FIntVector Q = P + Step[Up] * Y; Wall += Of(Q, R).Fills() - Of(Q, L).Fills(); }
		const auto Door = [&](int32 D) { const FB O = Of(P, D); return O.Is(EF::Door) && O.Says(TEXT("half"), TEXT("lower")); }; const bool bL = Door(L), bR = Door(R); if ((bL && !bR) || Wall > 0) return true; if ((bR && !bL) || Wall < 0) return false;
		const FVector In = At - FVector(P); const double Along = Line(Ahead) == 2 ? In.Z : In.X; return Ahead == North || Ahead == East ? Along > 0.5 : Along < 0.5;
	}

	// ---- what grows and leans ----
	bool VineHolds(const FIntVector& P, int32 D) const { if (D == Down) return false; if (Sticks(P, D)) return true; const FB Over = Of(P, Up); return D != Up && Over.Is(EF::Vine) && Over.On(Named[D]); }
	FB VineLeft(FB B, const FIntVector& P) const { for (int32 D = Up; D < 6; ++D) if (B.On(Named[D]) && !(D == Up ? Sticks(Of(P, Up), Down) : VineHolds(P, D))) B = B.With(Named[D], false); return B; }
	FB MossSides(FB B, const FIntVector& P, bool bNew) const
	{
		const bool bBase = B.On(TEXT("bottom")); const FB Over = Of(P, Up), Low = Of(P, Down);
		for (const int32 D : Round)
		{
			const TCHAR* K = Named[D]; FString Now = !Sticks(P, D) ? FString(TEXT("none")) : bNew || bBase ? FString(TEXT("low")) : B.Get(K);
			if (Now == TEXT("low") && Over.Is(EF::MossCarpet) && !Over.Says(K, TEXT("none")) && !Over.On(TEXT("bottom"))) Now = TEXT("tall"); if (Now != TEXT("none") && !bBase && Low.Is(EF::MossCarpet) && Low.Says(K, TEXT("none")) && (bNew || !B.Says(K, TEXT("tall")))) Now = TEXT("none"); B = B.With(K, Now);
		}
		return B;
	}
	static bool SpikeTo(FB B, int32 Tip) { return B.Is(EF::Spike) && B.Says(TEXT("vertical_direction"), Named[Tip]); }
	bool SpikeHolds(FB B, const FIntVector& P, int32 Tip) const { const FB From = Of(P, Back(Tip)); return From.Firm(Tip) || (SpikeTo(From, Tip) && From.Same(B)); }
	const TCHAR* Thickness(FB B, const FIntVector& P, int32 Tip, bool bMeets) const // two tips meet; behind a tip it gets thicker
	{
		const FB Next = Of(P, Tip); const FString& Is = Next.Get(TEXT("thickness")); if (SpikeTo(Next, Back(Tip)) && Next.Same(B)) return bMeets || Is == TEXT("tip_merge") ? TEXT("tip_merge") : TEXT("tip"); if (!SpikeTo(Next, Tip)) return TEXT("tip");
		return Is.StartsWith(TEXT("tip")) ? TEXT("frustum") : SpikeTo(Of(P, Back(Tip)), Tip) ? TEXT("middle") : TEXT("base");
	}
	int32 FromGround(const FIntVector& P) const { const FB Low = Of(P, Down); if (!Low.Is(EF::Scaffold) && Low.Firm(Up)) return 0; int32 N = Low.Is(EF::Scaffold) ? Low.Num(TEXT("distance")) : 7; for (const int32 D : Round) if (const FB O = Of(P, D); O.Is(EF::Scaffold)) N = FMath::Min(N, O.Num(TEXT("distance")) + 1); return N; } // scaffolding reaches six blocks out
	bool Wetted(const FIntVector& P) const { for (int32 D = 0; D < 6; ++D) if (const FB O = Of(P, D); O.Water() && !O.Firm(Back(D)) && (D != Down || Of(P).Water())) return true; return false; }
	FB Chorus(FB B, const FIntVector& P) const { for (int32 D = 0; D < 6; ++D) B = B.With(Named[D], ChorusJoins(B, Of(P, D), D)); return B; } static bool ChorusJoins(FB B, FB O, int32 D) { return O.Same(B) || O.Is(EF::ChorusFlower) || (D == Down && O.Tag(TEXT("supports_chorus_plant"))); }
	static bool ThreadJoins(FB O, int32 D) { return O.Is(EF::Thread) || (O.Is(EF::Hook) && O.Way() == Back(D)); }
	FB Tune(FB B, const FIntVector& P) const { const uint8 Over = Of(P, Up).Kind().Sound, Low = Of(P, Down).Kind().Sound; const auto Head = [](uint8 S) { return S >= 13 && S <= 19; }; return B.With(TEXT("instrument"), Sounds[Head(Over) ? Over : Head(Low) ? 0 : Low]); }
	FB HeartIn(FB B, const FIntVector& P) const // alive between two pale logs that lie the same way
	{
		const FString& Axis = B.Get(TEXT("axis")); const int32 L = Axis == TEXT("y") ? 0 : Axis == TEXT("z") ? 1 : 2; for (int32 D = L * 2; D < L * 2 + 2; ++D) { const FB O = Of(P, D); if (!O.Tag(TEXT("pale_oak_logs")) || (O.Key(TEXT("axis")) && O.Get(TEXT("axis")) != Axis)) return B; } return B.With(TEXT("creaking_heart_state"), T.bCreakingActive ? TEXT("awake") : TEXT("dormant"));
	}
	FB Geyser(FB B, const FIntVector& P) const
	{
		const TCHAR* K = TEXT("potent_sulfur_state"); const FB Over = Of(P, Up), Low = Of(P, Down); if (!Over.Water() || !Over.Source()) return B.With(K, TEXT("dry")); const bool bCalm = !Low.Fluid() || Low.Source(); if (bCalm && Low.Tag(TEXT("causes_continuous_geyser_eruptions"))) return B.With(K, TEXT("continuous"));
		if (!bCalm || !Low.Tag(TEXT("causes_periodic_geyser_eruptions"))) return B.With(K, TEXT("wet")); return B.Says(K, TEXT("erupting")) ? B : B.With(K, TEXT("dormant"));
	}
	bool FromStore(const FIntVector& P) const { const FB O = Of(P, Up); return O.Tag(TEXT("jukebox_containers")) && (!(O.Is(EF::Chest) || O.Is(EF::CopperChest)) || Single(O)); }
	bool Between(FB Sign, const FIntVector& P) const { for (const int32 D : { RightOf(Sign.Way()), LeftOf(Sign.Way()) }) { const FB O = Of(P, D); if (O.Tag(TEXT("wall_hanging_signs")) ? Line(O.Way()) == Line(Sign.Way()) : O.Firm(Back(D))) return true; } return false; }

	// ---- how it stands ----
	FB Placed(int32 Nr)
	{
		const FKind& K = FKinds::Get().All[Nr]; FB B{ K.Fresh }; const FIntVector P = Spot(); const FB Was = Of(P), Low = Of(P, Down), Over = Of(P, Up), No = FB::None(); const bool bMore = Was.Nr() == Nr;
		if (!B.Is(TEXT("light"))) B = B.With(TEXT("waterlogged"), Was.Water() && (K.Name.Contains(TEXT("_coral")) || K.Name == TEXT("conduit") ? Was.Body().Amount == 8 : Was.Source())); static const TCHAR* const Axes[] = { TEXT("y"), TEXT("z"), TEXT("x") }; B = B.With(TEXT("axis"), Axes[Line(Face)]);
		switch (K.Turns) { case ETurn::Ahead: B = B.Facing(Ahead); break; case ETurn::Back: B = B.Facing(Back(Ahead)); break; case ETurn::Side: B = B.Facing(RightOf(Ahead)); break; case ETurn::Look: B = B.Facing(Seen[0]); break; case ETurn::LookBack: B = B.Facing(Back(Seen[0])); break; case ETurn::Face: B = B.Facing(Face); break; case ETurn::FaceBack: B = B.Facing(Face == Up ? Down : Back(Face) == Up ? Down : Back(Face)); break; default: break; }
		const auto OnWall = [&](auto Fits) { for (const int32 D : Tries) if (D > Up) if (const FB O = B.Facing(Back(D)); Fits(O, D)) return O; return FB::None(); }; const auto Count = [&](const TCHAR* Key, int32 Most) { return bMore ? Was.With(Key, FMath::Min(Was.Num(Key) + 1, Most)) : B; };
		const bool bTop = Face == Down || (Face != Up && UpperHalf(P.Y)), bRoom = World.Inside(P.Y + 1) && Yields(Over);
		switch (K.Family)
		{
		case EF::Candle: return Count(TEXT("candles"), 4); case EF::Pickle: return Count(TEXT("pickles"), 4); case EF::Eggs: return Count(TEXT("eggs"), 4); case EF::Petals: return Count(Pieces(B), 4); case EF::Snow: return Count(TEXT("layers"), 8);
		case EF::Slab: return bMore ? Was.With(TEXT("type"), TEXT("double")).With(TEXT("waterlogged"), false) : B.With(TEXT("type"), bTop ? TEXT("top") : TEXT("bottom")); case EF::Stairs: B = B.With(TEXT("half"), bTop ? TEXT("top") : TEXT("bottom")); return B.With(TEXT("shape"), Corner(B, P));

		// on walls and ceilings
		case EF::Head: return Lit(B, P).With(TEXT("rotation"), Sixteenth(T.Yaw)); case EF::HeadWall: B = Lit(B, P); return OnWall([&](FB, int32 D) { return !Yields(Of(P, D)); }); case EF::Banner: case EF::Sign: return B.With(TEXT("rotation"), Sixteenth(T.Yaw + 180));
		case EF::Ladder: if (const FB O = Of(P, Back(Face)); !bInto && O.Nr() == Nr && O.Way() == Face) return No; [[fallthrough]]; // not on the back of another one
		case EF::Post: case EF::Shelf: case EF::Hook: return OnWall([&](FB O, int32) { return Stays(O, P); }); case EF::HangingWall: return OnWall([&](FB O, int32 D) { return Line(D) != Line(Face) && Between(O, P); });
		case EF::Hanging: // on chains when it hangs under something narrow or not in line with the sign above
		{
			bool bChains = !Over.FullSide(Down) || T.bSneaking; if (!T.bSneaking && Over.Tag(TEXT("all_hanging_signs"))) { const int32 R = Over.Num(TEXT("rotation")), W = Over.Way() >= 0 ? Over.Way() : R % 4 ? -1 : Turn(South, R / 4); if (W >= 0 && Line(W) == Line(Ahead)) bChains = false; }
			return B.With(TEXT("attached"), bChains).With(TEXT("rotation"), bChains ? Sixteenth(T.Yaw + 180) : Sixteenth(FMath::RoundToFloat(T.Yaw / 90) * 90 + 180));
		}
		case EF::Lantern: for (const int32 D : Tries) if (D <= Up) if (const FB O = B.With(TEXT("hanging"), D == Up); Stays(O, P)) return O; return No;
		case EF::Lever: for (const int32 D : Tries) { const FB O = D <= Up ? B.With(TEXT("face"), D == Up ? TEXT("ceiling") : TEXT("floor")).Facing(Ahead) : B.With(TEXT("face"), TEXT("wall")).Facing(Back(D)); if (Stays(O, P)) return O; } return No;
		case EF::Bell:
		{
			const TCHAR* K2 = TEXT("attachment"); if (Face <= Up) { B = B.With(K2, Face == Up ? TEXT("floor") : TEXT("ceiling")).Facing(Ahead); return Stays(B, P) ? B : No; }
			const bool bBoth = Leans(P, Face) && Leans(P, Back(Face)); B = B.With(K2, bBoth ? TEXT("double_wall") : TEXT("single_wall")).Facing(Back(Face)); if (Stays(B, P)) return B; B = B.With(K2, Low.Firm(Up) ? TEXT("floor") : TEXT("ceiling")); return Stays(B, P) ? B : No;
		}
		case EF::Cocoa: for (const int32 D : Tries) if (D > Up && Stays(B.Facing(D), P)) return B.Facing(D); return No; case EF::EndRod: { const FB O = Of(P, Back(Face)); return O.Nr() == Nr && O.Way() == Face ? B.Facing(Back(Face)) : B; }
		case EF::Vine: case EF::Lichen: { const FB From = bMore ? Was : B; for (const int32 D : Tries) if (From.Key(Named[D]) && !From.On(Named[D]) && (K.Family == EF::Vine ? VineHolds(P, D) : Sticks(P, D))) return From.With(Named[D], true); return K.Family == EF::Vine && bMore ? From : No; }

		// joined to what is around it
		case EF::Fence: case EF::Bars: for (const int32 D : Round) B = B.With(Named[D], Joins(B, Of(P, D), D)); return B; case EF::Wall: { bool Joined[6] = {}; for (const int32 D : Round) Joined[D] = Joins(B, Of(P, D), D); return WallUnder(B, P, Over, Joined); }
		case EF::Gate: return Lit(B, P, TEXT("open")).With(TEXT("in_wall"), Of(P, LeftOf(Ahead)).Tag(TEXT("walls")) || Of(P, RightOf(Ahead)).Tag(TEXT("walls"))); case EF::Thread: for (const int32 D : Round) B = B.With(Named[D], ThreadJoins(Of(P, D), D)); return B; case EF::Fungus: for (int32 D = 0; D < 6; ++D) B = B.With(Named[D], Of(P, D).Nr() != Nr); return B;
		case EF::ChorusPlant: return Chorus(B, P); case EF::Wire: bSure = false; for (const int32 D : Round) B = B.With(Named[D], TEXT("side")); return WireJoined(P, B); case EF::Rail: bSure = false; return B.With(TEXT("shape"), Line(Ahead) == 2 ? TEXT("east_west") : TEXT("north_south"));
		case EF::Chest: case EF::CopperChest:
		{
			int32 F = Back(Ahead); const TCHAR* Half = TEXT("single"); // beside another one it joins it; sneaking only the one that was clicked
			if (!T.bSneaking) Half = FreeChest(B, P, RightOf(F)) == F ? TEXT("left") : FreeChest(B, P, LeftOf(F)) == F ? TEXT("right") : Half; else if (const int32 O = Face > Up ? FreeChest(B, P, Back(Face)) : -1; O >= 0 && Line(O) != Line(Face)) { F = O; Half = RightOf(F) == Back(Face) ? TEXT("left") : TEXT("right"); }
			B = B.Facing(F).With(TEXT("type"), Half); return K.Family == EF::Chest ? B : Younger(B, P);
		}

		// needs room
		case EF::Bed: { const FIntVector Q = P + Step[Ahead]; return Yields(Of(Q)) && (!T.InBorder || T.InBorder(Q)) ? B : No; } case EF::PlantTall: return bRoom ? B : No; case EF::SmallLeaf: bSure = false; return bRoom ? B.With(TEXT("waterlogged"), Was.Water()) : No;
		case EF::Door: { if (!bRoom) return No; const bool bOn = Powered(P) || Powered(P + Step[Up]); return B.With(TEXT("hinge"), HingeRight(P) ? TEXT("right") : TEXT("left")).With(TEXT("powered"), bOn).With(TEXT("open"), bOn); }

		// knows about power
		case EF::Powered: return Lit(B, P, TEXT("lit")); case EF::Diode: return B.With(TEXT("locked"), K.Name == TEXT("repeater") && Algo::AnyOf(TArray<int32>{ LeftOf(Ahead), RightOf(Ahead) }, [&](int32 D) { const FB O = Of(P, D); return O.Is(EF::Diode) && Gives(O, P + Step[D], D) > 0; }));
		case EF::Trapdoor: { const bool bWall = !bInto && Face > Up; B = B.Facing(bWall ? Face : Back(Ahead)).With(TEXT("half"), (bWall ? UpperHalf(P.Y) : Face != Up) ? TEXT("top") : TEXT("bottom")); return Lit(B, P, TEXT("open")); }
		case EF::Crafter: case EF::Jigsaw:
		{
			const bool bJigsaw = K.Family == EF::Jigsaw; const int32 F = bJigsaw ? Face : Back(Seen[0]), Head = F > Up ? Up : F == Up && !bJigsaw ? Ahead : Back(Ahead); B = B.With(TEXT("orientation"), FString(Named[F]) + TEXT("_") + Named[Head]); return bJigsaw ? B : B.With(TEXT("triggered"), Powered(P));
		}

		// by what is above, below or around
		case EF::Bamboo: if (Was.Fluid() || !Low.Tag(K.Ground)) return No; if (Low.Is(EF::BambooShoot)) return B; if (Low.Is(EF::Bamboo)) return B.With(TEXT("age"), FMath::Min(Low.Num(TEXT("age")), 1)); return Over.Is(EF::Bamboo) ? B.With(TEXT("age"), Over.Get(TEXT("age"))) : FB::New(TEXT("bamboo_sapling"));
		case EF::Shoot: if (K.Name == TEXT("kelp") && !Was.FullWater()) return No; if (OnePlant(Of(P, Grows(B)), B)) return Swap(B); bSure = false; return B; case EF::SeaGrass: return Was.FullWater() ? B : No; case EF::BigLeaf: return Low.Name().StartsWith(TEXT("big_dripleaf")) ? B.Facing(Low.Way()) : B;
		case EF::Spike: { int32 Tip = T.Pitch < 0 ? Down : Up; if (!SpikeHolds(B, P, Tip) && !SpikeHolds(B, P, Tip = Back(Tip))) return No; B = B.With(TEXT("vertical_direction"), Named[Tip]); return B.With(TEXT("thickness"), Thickness(B, P, Tip, !T.bSneaking)).With(TEXT("attached"), Of(P, Back(Tip)).Nr() != Nr); }
		case EF::Leaves: { int32 Far = 7; for (int32 D = 0; D < 6; ++D) { const FB O = Of(P, D); Far = FMath::Min(Far, O.Tag(TEXT("prevents_nearby_leaf_decay")) ? 1 : O.Is(EF::Leaves) ? O.Num(TEXT("distance")) + 1 : 7); } return B.With(TEXT("persistent"), true).With(TEXT("distance"), Far); }
		case EF::Scaffold: { const int32 Far = FromGround(P); return B.With(TEXT("distance"), Far).With(TEXT("bottom"), Far > 0 && !Low.Is(EF::Scaffold)); } case EF::MossCarpet: bSure = false; return MossSides(B, P, true); case EF::Propagule: return B.With(TEXT("age"), 4); case EF::Snowy: return B.With(TEXT("snowy"), Over.Tag(TEXT("snow")));
		case EF::Campfire: return B.With(TEXT("signal_fire"), Low.Is(TEXT("hay_block"))).With(TEXT("lit"), !(Was.Water() && Was.Source())); case EF::Powder: return Was.Water() || Wetted(P) ? FB::New(K.Name.LeftChop(7)) : B; case EF::Ground: return Stays(B, P) ? B : FB::New(TEXT("dirt"));
		case EF::Jukebox: return B.With(TEXT("playlist_mode"), FromStore(P)); case EF::Note: return Tune(B, P); case EF::Sulfur: return Geyser(B, P); case EF::Heart: bSure = false; return HeartIn(B, P);
		default: return B;
		}
	}

	// ---- how it takes a change beside it ----
	FB Changed(FB B, const FIntVector& P, int32 D, FB N) // N lies at D
	{
		const FKind& K = B.Kind();
		switch (K.Family)
		{
		case EF::Stairs: return D > Up ? B.With(TEXT("shape"), Corner(B, P)) : B; case EF::Fence: case EF::Bars: return D > Up ? B.With(Named[D], Joins(B, N, D)) : B; case EF::Thread: return D > Up ? B.With(Named[D], ThreadJoins(N, D)) : B;
		case EF::Wall: { if (D == Down) return B; bool Joined[6] = {}; for (const int32 E : Round) Joined[E] = E == D ? Joins(B, N, D) : !B.Says(Named[E], TEXT("none")); return WallUnder(B, P, D == Up ? N : Of(P, Up), Joined); } case EF::Gate: return D > Up && Line(D) != Line(B.Way()) ? B.With(TEXT("in_wall"), N.Tag(TEXT("walls")) || Of(P, Back(D)).Tag(TEXT("walls"))) : B;
		case EF::Wire: // a wire that grew out of a cross forgets the arms that were only drawn
		{
			if (D == Down) return B; if (D == Up) return WireJoined(P, B); const TCHAR* To = WireTo(P, D); const bool bCross = Algo::AllOf(Round, [&B](int32 E) { return Runs(B, E); }), bNow = FCString::Strcmp(To, TEXT("none")) != 0;
			if (Runs(B, D) == bNow && !bCross) return B.With(Named[D], To); for (const int32 E : Round) B = B.With(Named[E], E == D ? To : TEXT("side")); return WireJoined(P, B);
		}
		case EF::Chest: case EF::CopperChest:
		{
			const bool bPair = ChestPair(B, N) && D > Up; FB O = B; if (!bPair) return Partner(B) == D ? B.With(TEXT("type"), TEXT("single")) : B;
			if (Single(B) && !Single(N) && N.Way() == B.Way() && Partner(N) == Back(D)) O = B.With(TEXT("type"), N.Says(TEXT("type"), TEXT("left")) ? TEXT("right") : TEXT("left")); return K.Family == EF::CopperChest && !Single(O) && Partner(O) == D ? FB{ N.Kind().Fresh }.Like(O) : O;
		}
		case EF::Bed: { const bool bFoot = B.Says(TEXT("part"), TEXT("foot")); return D == (bFoot ? B.Way() : Back(B.Way())) && N.Same(B) && N.Says(TEXT("part"), TEXT("foot")) != bFoot ? B.With(TEXT("occupied"), N.Get(TEXT("occupied"))) : B; }
		case EF::Door: { const bool bLow = B.Says(TEXT("half"), TEXT("lower")); return D == (bLow ? Up : Down) && N.Is(EF::Door) && N.Says(TEXT("half"), TEXT("lower")) != bLow ? N.With(TEXT("half"), B.Get(TEXT("half"))) : B; }
		case EF::Bell:
		{
			const TCHAR* K2 = TEXT("attachment"); const bool bBoth = B.Says(K2, TEXT("double_wall")), bOne = B.Says(K2, TEXT("single_wall")); if (Line(D) != Line(B.Way())) return B;
			if (bBoth && !N.Firm(D)) return B.With(K2, TEXT("single_wall")).Facing(Back(D)); return bOne && D == Out(B) && N.Firm(Back(D)) && Stays(B, P) ? B.With(K2, TEXT("double_wall")) : B;
		}
		case EF::Vine: { const FB O = D == Down ? B : VineLeft(B, P); return Sides(O) ? O : B; } case EF::Lichen: { if (!B.On(Named[D]) || Sticks(N, D)) return B; const FB O = B.With(Named[D], false); return Algo::AnyOf(Named, [&O](const TCHAR* E) { return O.On(E); }) ? O : B; } // the last side falls off, which is the server's part
		case EF::MossCarpet: { const FB O = MossSides(B, P, false); return Stays(B, P) && (O.On(TEXT("bottom")) || Algo::AnyOf(Round, [&O](int32 E) { return !O.Says(Named[E], TEXT("none")); })) ? O : B; } case EF::ChorusPlant: return Stays(B, P) ? B.With(Named[D], ChorusJoins(B, N, D)) : B; case EF::Fungus: return N.Same(B) ? B.With(Named[D], false) : B;
		case EF::BambooShoot: return D == Up && N.Is(EF::Bamboo) && Stays(B, P) ? FB::New(TEXT("bamboo")) : B; case EF::Bamboo: return D == Up && N.Is(EF::Bamboo) && N.Num(TEXT("age")) > B.Num(TEXT("age")) ? B.With(TEXT("age"), 1) : B; case EF::BigLeaf: return D == Up && N.Same(B) ? FB::New(TEXT("big_dripleaf_stem")).Like(B) : B;
		case EF::Shoot: { const int32 G = Grows(B); return Line(D) == 0 && OnePlant(Of(P, G), B) && (D == G || Stays(B, P)) ? Swap(B) : B; } case EF::ShootBody: if (D != Grows(B) || OnePlant(N, B)) return B; bSure = false; return Swap(B); case EF::Moss: return B.With(TEXT("tip"), !Of(P, Down).Is(EF::Moss));
		case EF::Spike: { const int32 Tip = SpikeTo(B, Up) ? Up : Down; return D > Up || (D == Back(Tip) && !SpikeHolds(B, P, Tip)) ? B : B.With(TEXT("thickness"), Thickness(B, P, Tip, B.Says(TEXT("thickness"), TEXT("tip_merge")))); } case EF::FruitStem: { const FString Fruit = K.Name.Mid(9).LeftChop(5); return D == B.Way() && N.Name() != Fruit ? FB::New(Fruit + TEXT("_stem")).With(TEXT("age"), 7) : B; }
		case EF::Fire: { if (!Stays(B, P)) return B; const FB O{ MCBlockRules::Fire(World, P) }; return O.Is(EF::Fire) ? O.With(TEXT("age"), B.Get(TEXT("age"))) : O; } case EF::Powder: return Wetted(P) ? FB::New(K.Name.LeftChop(7)) : B; case EF::Campfire: return D == Down ? B.With(TEXT("signal_fire"), N.Is(TEXT("hay_block"))) : B;
		case EF::Snowy: return D == Up ? B.With(TEXT("snowy"), N.Tag(TEXT("snow"))) : B; case EF::Note: return D <= Up ? Tune(B, P) : B; case EF::Jukebox: return B.With(TEXT("playlist_mode"), FromStore(P)); case EF::Sulfur: return Geyser(B, P);
		default: return B;
		}
	}
	bool Put(const FIntVector& Where, FB B, bool bTell = true) // and then whatever changes because of it, from the inside out
	{
		TArray<FIntVector> Next; const auto Set = [&](const FIntVector& P, FB Now) { const uint32 Old = Of(P).Id; if (Old == Now.Id) return false; if (auto* C = Done.FindByPredicate([&P](const FMCPlaced::FChange& X) { return X.Pos == P; })) C->State = Now.Id; else Done.Add({ P, Now.Id, Old }); if (bTell) Next.Add(P); return true; };
		if (!World.Inside(Where.Y) || !Set(Where, B)) return false; const auto Tell = [&](const FIntVector& P, int32 From) { if (!World.Inside(P.Y)) return; const FB Was = Of(P); Set(P, Changed(Was, P, From, Of(P, From))); };
		for (int32 I = 0; I < Next.Num() && I < 2048; ++I)
		{
			const FIntVector P = Next[I]; for (const int32 D : { West, East, North, South, Down, Up }) Tell(P + Step[D], Back(D));
			if (Of(P).Is(EF::Wire)) for (const int32 D : Round) if (!Of(P, D).Is(EF::Wire)) for (const int32 V : { Down, Up }) if (const FIntVector Q = P + Step[D] + Step[V]; Of(Q).Is(EF::Wire)) Tell(Q, Back(D)); // wires join over an edge
		}
		return true;
	}

	// ---- what comes with it ----
	void Pull(const FIntVector& P, FB Hook) // a tripwire hook looks for another one along the thread, up to 40 blocks away
	{
		const int32 D = Hook.Way(); bool bWhole = true, bPulled = false; int32 End = 0; TArray<int32> Threads; for (int32 I = 1; I < 42; ++I) { const FB O = Of(P + Step[D] * I); if (O.Is(EF::Hook)) { if (O.Way() == Back(D)) End = I; break; } if (!O.Is(EF::Thread)) { bWhole = false; continue; } bPulled |= !O.On(TEXT("disarmed")) && O.On(TEXT("powered")); Threads.Add(I); }
		bWhole &= End > 1; const FB Set = FB{ Hook.Kind().Fresh }.With(TEXT("attached"), bWhole).With(TEXT("powered"), bWhole && bPulled); if (End) Put(P + Step[D] * End, Set.Facing(Back(D))); Put(P, Set.Facing(D));
		if (Hook.On(TEXT("attached")) != bWhole) for (const int32 I : Threads) if (const FIntVector Q = P + Step[D] * I; I < End && Of(Q).Is(EF::Thread)) Put(Q, Of(Q).With(TEXT("attached"), bWhole));
	}
	void Complete(const FIntVector& P, FB B)
	{
		const FIntVector Q = P + Step[Up]; switch (B.Kind().Family) { case EF::Bed: Put(P + Step[B.Way()], B.With(TEXT("part"), TEXT("head"))); break; case EF::Door: Put(Q, B.With(TEXT("half"), TEXT("upper"))); break; case EF::PlantTall: Put(Q, FB{ B.Kind().Fresh }.With(TEXT("half"), TEXT("upper")).With(TEXT("waterlogged"), Of(Q).Water())); break; case EF::Hook: Pull(P, B); break; default: break; }
	}
};

int32 BlockOf(const FString& Item) // the items that are called differently from the block they become
{
	static const TMap<FString, FString> Other = { { TEXT("redstone"), TEXT("redstone_wire") }, { TEXT("string"), TEXT("tripwire") }, { TEXT("wheat_seeds"), TEXT("wheat") }, { TEXT("powder_snow_bucket"), TEXT("powder_snow") }, { TEXT("cocoa_beans"), TEXT("cocoa") }, { TEXT("pumpkin_seeds"), TEXT("pumpkin_stem") }, { TEXT("melon_seeds"), TEXT("melon_stem") }, { TEXT("carrot"), TEXT("carrots") },
		{ TEXT("potato"), TEXT("potatoes") }, { TEXT("torchflower_seeds"), TEXT("torchflower_crop") }, { TEXT("pitcher_pod"), TEXT("pitcher_crop") }, { TEXT("beetroot_seeds"), TEXT("beetroots") }, { TEXT("sweet_berries"), TEXT("sweet_berry_bush") }, { TEXT("glow_berries"), TEXT("cave_vines") } };
	const FString* Name = Other.Find(Item); const int32* I = FKinds::Get().ByName.Find(Name ? *Name : Item); return I ? *I : -1;
}
int32 OnTheWall(const FKind& K) // the other block that the same item becomes on a wall
{
	FString N = K.Name; switch (K.Family) { case EF::Torch: case EF::Sign: case EF::Banner: case EF::Head: { int32 At; if (!N.FindLastChar('_', At)) At = 0; N = At ? N.Left(At) + TEXT("_wall") + N.Mid(At) : TEXT("wall_") + N; break; } case EF::Hanging: N = N.LeftChop(12) + TEXT("wall_hanging_sign"); break; case EF::CoralFan: if (!N.RemoveFromEnd(TEXT("fan"))) return -1; N += TEXT("wall_fan"); break; default: return -1; }
	const int32* I = FKinds::Get().ByName.Find(N); return I ? *I : -1;
}
bool ForOperators(const FString& N) { return N.EndsWith(TEXT("command_block")) || N == TEXT("structure_block") || N == TEXT("jigsaw") || N == TEXT("test_block") || N == TEXT("test_instance_block"); }

bool AlongScaffold(FSite& W) // on scaffolding it goes on at the end: upwards from the side, ahead from the top, sneaking the way that was clicked
{
	FIntVector P = W.Spot(); if (!W.Of(P).Is(EF::Scaffold)) return W.FromGround(P) < 7; const int32 D = W.T.bSneaking ? (W.bInside ? Back(W.Face) : W.Face) : W.Face == Up ? W.Ahead : Up;
	for (int32 Out = 0; Out < 7; Out += D > Up) { P += Step[D]; if (!W.World.Inside(P.Y)) return false; if (W.Of(P).Is(EF::Scaffold)) continue; if (!W.Yields(W.Of(P))) return false; W.Click(P, D, FVector(P) + 0.5 + FVector(Step[D]) * 0.5, false); return true; } return false;
}
}

void MCPlace_Warm() { if (GMCBlockRegistry.States.Num()) FKinds::Get(); }
bool MCPlace_OnFluid(const FString& Item) { return Item == TEXT("lily_pad") || Item == TEXT("frogspawn"); }

bool MCPlace_Compute(const FMCPlaceTry& T, FMCPlaced& Out)
{
	Out = FMCPlaced(); if (!GMCBlockRegistry.States.Num()) return false; const int32 Nr = BlockOf(T.Item); if (Nr < 0) return false; const FKind& K = FKinds::Get().All[Nr]; if (ForOperators(K.Name) && !T.bGameMaster) return false;
	FSite W(T); W.Item = Nr; W.Click(T.Clicked, FMath::Clamp(T.Face, 0, 5), T.At, T.bInside); if (!W.bInto && !W.Yields(W.Of(W.Beside))) return false; if (K.Family == EF::Scaffold && !AlongScaffold(W)) return false;

	const FIntVector P = W.Spot(); FB B = FB::None(); const int32 Wall = OnTheWall(K); const auto Fits = [&](FB O) { return O && (O.Is(EF::Scaffold) || W.Stays(O, P)); };
	if (Wall < 0) { if (const FB O = W.Placed(Nr); Fits(O)) B = O; }
	else for (const int32 D : W.Tries) // whichever way is looked at first and holds it: the floor (a hanging sign: the ceiling) or a wall
	{
		const int32 Base = K.Family == EF::Hanging ? Up : Down; if (D == Back(Base)) continue; const FB O = W.Placed(D == Base ? Nr : Wall); if (Fits(O) && (!O.Is(EF::HangingWall) || W.Between(O, P))) { B = O; break; }
	}
	if (!B || (T.Free && !T.Free(B.Id, P))) return false;

	if (B.TwoHigh()) { const FIntVector Q = P + Step[Up]; W.Put(Q, W.Of(Q).Water() ? FB::New(TEXT("water")) : FB(), false); } if (!W.Put(P, B)) return false;
	if (FB Now = W.Of(P); Now.Same(B)) { FB Set = Now; for (const auto& V : T.StateTag) Set = Set.With(*V.Key, V.Value); W.Put(P, Set); W.Complete(P, Set); }
	Out.Pos = P; Out.State = W.Of(P).Id; Out.bCertain = W.bSure; Out.Blocks.Add({ P, Out.State, T.World.At(P) }); for (const auto& C : W.Done) if (C.Pos != P && C.State != C.Old) Out.Blocks.Add(C); return true;
}

bool MCPlace_Survives(const FMCRuleWorld& World, uint32 State, const FIntVector& P) { if (!GMCBlockRegistry.States.Num()) return true; FMCPlaceTry T; T.World = World; return FSite(T).Stays({ State }, P); }
bool MCPlace_Replaces(uint32 State) { FMCPlaceTry T; T.World.State = [](int32, int32, int32) { return 0u; }; return FSite(T).Yields({ State }); }
uint32 MCPlace_StateOf(const FString& Name, const TMap<FString, FString>& Props) { FString N = Name; N.RemoveFromStart(TEXT("minecraft:")); const int32* I = FKinds::Get().ByName.Find(N); if (!I) return MAX_uint32; FB B{ FKinds::Get().All[*I].Fresh }; for (const auto& P : Props) B = B.With(*P.Key, P.Value); return B.Id; }

// ---- with the world as it is now ----

static bool NobodyIn(const UMCConnection& C, const FIntVector& P, TFunctionRef<bool(const FBox3d&)> Meets) // creatures and things that are in the way of a block; items, arrows and the like are not
{
	if (!GMCPlayer.bSpectator && Meets(GMCPlayer.Bounds())) return false;
	for (const auto& Pair : C.EntityStore.Entities)
	{
		const FMCEntityRecord& E = Pair.Value; const FVector At = E.GetRenderPos(); if ((At - FVector(P)).GetAbsMax() > 16) continue; FString N = E.TypeName; N.RemoveFromStart(TEXT("minecraft:"));
		if (!E.IsLiving() && !N.EndsWith(TEXT("_boat")) && !N.EndsWith(TEXT("_raft")) && !N.EndsWith(TEXT("minecart")) && N != TEXT("end_crystal") && N != TEXT("falling_block") && N != TEXT("tnt")) continue; if (N == TEXT("armor_stand")) if (const FMCMetaValue* F = E.Metadata.Find(MCKey::ArmorStand::DATA_CLIENT_FLAGS); F && F->IntVal & 16) continue; // one that is only a marker
		FVector Lo, Hi; if (!MCEntity_WorldBox(E, Lo, Hi)) { const FVector2f Size = MCEntity_Box(E); const FVector Half(Size.X / 2, 0, Size.X / 2); Lo = At - Half; Hi = At + Half + FVector(0, Size.Y, 0); } if (Meets(FBox3d(Lo, Hi))) return false;
	}
	return true;
}
bool MCPlace_Clear(const UMCConnection& C, const FIntVector& P) { const FBox3d Place = FBox3d(FVector(P), FVector(P) + 1).ExpandBy(-1e-7); return NobodyIn(C, P, [&Place](const FBox3d& B) { return B.Intersect(Place); }); }

bool MCPlace_Predict(const UMCConnection& C, const UMCWorldManager* WM, const FMCBlockHit& Hit, const FString& Item, int32 Hand, FMCPlaced& Out)
{
	FMCPlaceTry T; T.World = MCBlockRules::World(C, WM); T.Clicked = FIntVector(Hit.PosX, Hit.PosY, Hit.PosZ); T.Face = Hit.Face; T.At = FVector(T.Clicked) + FVector(Hit.CursorX, Hit.CursorY, Hit.CursorZ); T.bInside = Hit.bInside; T.Item = Item; T.Yaw = GMCPlayer.YRot; T.Pitch = GMCPlayer.XRot;
	T.bSneaking = GMCPlayer.bCrouching; T.bGameMaster = C.IsInstabuild() && C.IsGameMaster(); T.bCreakingActive = FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/creaking_active")) > 0; T.InBorder = [](const FIntVector& P) { return MCAct_WithinBorder(P.X, P.Y, P.Z); };
	static const int32 Kept = MCMenu_CompId(TEXT("block_state")); TArray<uint8> Bytes; bool bGone = false; const TArray<uint8>& Patch = MCHandItem(Hand).Ext.Patch; // a stack can say how its block stands
	if (Patch.Num() && Kept >= 0 && MCMenu_PatchValue(Patch, Kept, Bytes, bGone) && !bGone) { FMCReader R(Bytes); for (int32 N = R.ReadCount(2); N > 0; --N) { FString K = R.ReadUtf(); T.StateTag.Add(MoveTemp(K), R.ReadUtf()); } }
	T.Free = [&C](uint32 State, const FIntVector& P)
	{
		const FB B{ State }; if (B.Is(EF::Scaffold) || B.Is(TEXT("powder_snow")) || B.Shape().IsEmpty()) return true; return NobodyIn(C, P, [&](const FBox3d& Body) { const FBox3d In = Body.ExpandBy(-1e-7); return In.Min.X < In.Max.X && In.Min.Y < In.Max.Y && In.Min.Z < In.Max.Z && MCAct_CollidesWithState(State, P, In); });
	};
	return MCPlace_Compute(T, Out);
}
