#include "World/MCAmbientParticles.h"
#include "Entity/MCEyeHeight.h"
#include "Net/MCConnection.h"
#include "Net/MCRegistryData.h"
#include "Player/MCActions.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCClimate.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCParticles.h"
#include "World/MCSpecialLife.h"
#include "World/MCWorldEvents.h"
#include "World/MCWorldManager.h"
#include "World/Motes/MCMote.h"

namespace
{
using namespace MCDice; using MCBlockFx::Step; using FMote = FMCMoteSpec; bool OneIn(int32 N) { return FMath::RandHelper(N) == 0; } FVector Any() { return FVector(Unit(), Unit(), Unit()); }
#define MOTE(Name) ([]() -> const FMote& { static const FMote M(TEXT(Name)); return M; }())
FMote Dust(int32 Color, float Size = 1) { FMote M(TEXT("dust")); M.Color = Color; M.Scale = Size; return M; } const FMote& RedDust() { static const FMote M = Dust(0xFF0000); return M; }
void Put(const FMote& M, const FVector& P, const FVector& V = FVector::ZeroVector) { MCParticles::Add(M, P, V); } void PutAlways(const FMote& M, const FVector& P, const FVector& V = FVector::ZeroVector) { MCParticles::Add(M, P, V, false, true); }

// ---- one place in the world
struct FSpot
{
	const UMCConnection& C; const UMCWorldManager* Map; FIntVector B; uint32 S; FVector O; FSpot(const UMCConnection& InC, const UMCWorldManager* M, const FIntVector& P, uint32 State) : C(InC), Map(M), B(P), S(State), O(P) {}
	uint32 At(const FIntVector& By) const { return C.GetBlockStateAt(B.X + By.X, B.Y + By.Y, B.Z + By.Z); } uint32 At(int32 X, int32 Y, int32 Z) const { return At(FIntVector(X, Y, Z)); } uint32 Beside(int32 Side) const { return At(Step(Side)); }
	static const FMCBlockState& Of(uint32 Id) { static const FMCBlockState None; const FMCBlockState* D = GMCBlockRegistry.GetState(Id); return D ? *D : None; } static const FMCPhysState& Phys(uint32 Id) { return FMCPhysicsData::Get().State(Id); } static const FMCRenderState& Look(uint32 Id) { return FMCModelStore::Get().State(Id); }
	const FString& Prop(const TCHAR* K, uint32 Id = 0) const { static const FString None; const FString* V = Of(Id ? Id : S).Props.Find(K); return V ? *V : None; } bool Is(const TCHAR* K, const TCHAR* V) const { return Prop(K) == V; } bool On(const TCHAR* K) const { return Is(K, TEXT("true")); } int32 Num(const TCHAR* K) const { return FCString::Atoi(*Prop(K)); } const FString& Name() const { return Of(S).Name; }
	int32 Side() const { const FString& F = Prop(TEXT("facing")); static const TCHAR* const Names[] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; for (int32 I = 0; I < 6; ++I) if (F == Names[I]) return I; return 2; } FVector Front() const { return FVector(Step(Side())); }
	static bool Full(uint32 Id) { return (Look(Id).Flags & FMCRenderState::CollisionFull) != 0; } static bool Source(uint32 Id, int32 Fluid = 1) { const FMCPhysState& P = Phys(Id); return P.Fluid == Fluid && P.Amount == 8 && !P.Falling; }
	FBox3d Body(const FIntVector& By) const { const uint32 Id = At(By); const FMCPhysState& P = Phys(Id); const FMCVoxelShape& V = FMCPhysicsData::Get().Shape(P.Collision); if (V.IsEmpty()) return FBox3d(FVector(1e30), FVector(-1e30)); const FVector Off = P.Has(MCPHYS_COLLISION_OFFSET) ? FMCPhysicsData::ShapeOffset(P, B.X + By.X, B.Z + By.Z) : FVector::ZeroVector; return FBox3d(FVector(V.C[0][0], V.C[1][0], V.C[2][0]) + Off, FVector(V.C[0].Last(), V.C[1].Last(), V.C[2].Last()) + Off); } // what one bumps into there
	FVector OnSide(int32 I, double Out) const { FVector P = Any(); P[MCBlockFx::AxisOf(I)] = 0.5 + (I & 1 ? Out : -Out); return O + P; } void Under(const FMote& M) const { Put(M, O + FVector(Unit(), -0.05, Unit())); } // somewhere on a side, so far from the middle; somewhere below
};

// ---- facts by state
enum EFact : uint8 { Burns = 1, GivesWay = 2, Glass = 4, Books = 8, Marker = 16 }; using FShow = void (*)(const FSpot&);
struct FTable { TArray<uint8> Facts; TArray<FShow> Shows; FTable(); bool Has(uint32 S, uint8 F) const { return Facts.IsValidIndex((int32)S) && Facts[(int32)S] & F; } }; const FTable& Table() { static const FTable T; return T; } bool Has(uint32 S, uint8 F) { return Table().Has(S, F); }

// ---- fire and smoke
void Flame(const FSpot& P, const FVector& At, const FMote& Of) { Put(MOTE("smoke"), At); Put(Of, At); }
void Wick(const FVector& At) { if (Unit() < 0.3f) Put(MOTE("smoke"), At); Put(MOTE("small_flame"), At); }
void Candle(const FSpot& P) { static const FVector Wicks[4][4] = { { { 8, 8, 8 } }, { { 6, 7, 8 }, { 10, 8, 7 } }, { { 8, 5, 10 }, { 6, 7, 8 }, { 9, 8, 7 } }, { { 7, 5, 9 }, { 10, 7, 9 }, { 6, 7, 6 }, { 9, 8, 6 } } }; const int32 N = FMath::Clamp(P.Num(TEXT("candles")), 1, 4); for (int32 I = 0; I < N; ++I) Wick(P.O + Wicks[N - 1][I] / 16); }
void CandleCake(const FSpot& P) { Wick(P.O + FVector(0.5, 1, 0.5)); }
void Fire(const FSpot& P) // from the ground, or from every side that burns
{
	const bool bSoul = P.Name() == TEXT("soul_fire"); auto Eats = [bSoul](uint32 S) { return bSoul || Has(S, Burns); }; const uint32 Ground = P.Beside(0); if (Eats(Ground) || FSpot::Phys(Ground).Sturdy(1)) { for (int32 I = 0; I < 3; ++I) Put(MOTE("large_smoke"), P.O + FVector(Unit(), Range(0.5f, 1), Unit())); return; } for (int32 Side = 1; Side < 6; ++Side) if (Eats(P.Beside(Side))) for (int32 I = 0; I < 2; ++I) Put(MOTE("large_smoke"), P.OnSide(Side, Range(0.4f, 0.5f)));
}
void Oven(const FSpot& P) { const bool bPlain = P.Name() == TEXT("furnace"); const FVector F = P.Front(), At = P.O + FVector(0.5, Unit() * (bPlain ? 6 : 9) / 16, 0.5) + F * 0.52 + FVector(F.Z, 0, F.X) * Swing(0.3f); Put(MOTE("smoke"), At); if (bPlain) Put(MOTE("flame"), At); }
void Smoker(const FSpot& P) { Put(MOTE("smoke"), P.O + FVector(0.5, 1.1, 0.5)); } void Brewing(const FSpot& P) { Put(MOTE("smoke"), P.O + FVector(Range(0.4f, 0.6f), Range(0.7f, 1), Range(0.4f, 0.6f))); }
void Campfire(const FSpot& P) { if (OneIn(5)) Put(MOTE("lava"), P.O + FVector(0.5), FVector(Unit() / 2, 5e-5, Unit() / 2)); }
void Torch(const FSpot& P) { const FString& N = P.Name(); const FVector Off = P.Prop(TEXT("facing")).IsEmpty() ? FVector(0, 0.7, 0) : FVector(0, 0.92, 0) - P.Front() * 0.27; Flame(P, P.O + FVector(0.5, 0, 0.5) + Off, N.StartsWith(TEXT("soul")) ? MOTE("soul_fire_flame") : N.StartsWith(TEXT("copper")) ? MOTE("copper_fire_flame") : MOTE("flame")); }
void EndPortal(const FSpot& P) { Put(MOTE("smoke"), P.O + FVector(Unit(), 0.8, Unit())); }
void WitherRose(const FSpot& P) { const FMCVoxelShape& V = FMCPhysicsData::Get().Outline(P.S); if (V.IsEmpty()) return; const FVector Mid = P.O + FMCPhysicsData::ShapeOffset(FSpot::Phys(P.S), P.B.X, P.B.Z) + FVector(V.C[0][0] + V.C[0].Last(), 1, V.C[2][0] + V.C[2].Last()) / 2; for (int32 I = 0; I < 3; ++I) if (Coin()) Put(MOTE("smoke"), Mid + FVector(Unit() / 5, -Unit(), Unit() / 5)); }

// ---- drops
void Drips(const FSpot& P, const FIntVector& By, const FMote& Drop, bool bThrough, bool bHive) // under the block at By, when there is room; Through: also when it has a hole, like a slab under water
{
	const uint32 S = P.At(By); if (FSpot::Phys(S).Fluid) return; const FVector O = P.O + FVector(By); const FBox3d Body = P.Body(By); if (Body.Max.Y < 1) { if (bThrough) Put(Drop, O + FVector(Unit(), 0.95, Unit())); return; } if (Has(S, Glass)) return;
	if (Body.Min.Y <= 0) { const FIntVector Next = By + Step(0); const uint32 Low = P.At(Next); if (FSpot::Phys(Low).Fluid || (P.Body(Next).Max.Y >= 1 && !(bHive && !FSpot::Full(Low)))) return; } Put(Drop, O + FVector(Range((float)Body.Min.X, (float)Body.Max.X), FMath::Max(Body.Min.Y, 0.0) - 0.05, Range((float)Body.Min.Z, (float)Body.Max.Z)));
}
void Hive(const FSpot& P) { if (Unit() >= 0.3f) Drips(P, FIntVector::ZeroValue, MOTE("dripping_honey"), false, true); }
void Liquid(const FSpot& P) { const FMCPhysState& L = FSpot::Phys(P.S); const bool bWater = L.Fluid == 1; if (bWater && (L.Falling || L.Amount == 8) && OneIn(10)) Put(MOTE("underwater"), P.O + Any()); if (OneIn(10)) Drips(P, Step(0), bWater ? MOTE("dripping_water") : MOTE("dripping_lava"), L.Sturdy(0), false); }
void Weeping(const FSpot& P) { const int32 Side = Int(0, 5); if (OneIn(5) && Side != 1 && !FSpot::Phys(P.Beside(Side)).Sturdy(Side ^ 1)) Put(MOTE("dripping_obsidian_tear"), P.OnSide(Side, 0.6)); }
void Sponge(const FSpot& P) { const int32 Side = Int(0, 5); if (Side == 1 || FSpot::Phys(P.Beside(Side)).Sturdy(Side ^ 1)) return; FVector At = P.OnSide(Side, 0.55); if (Side > 1) { At.Y = P.O.Y + Unit() * 0.8; if (!(Side & 1)) At[MCBlockFx::AxisOf(Side)] += 0.1; else At[MCBlockFx::AxisOf(Side)] += 0.05; } Put(MOTE("dripping_water"), At); }
void Dripstone(const FSpot& P) // from the tip: a little of anything by chance, and more when a pool stands over its root
{
	const float Luck = Unit(); const bool bIce = P.Name() == TEXT("icicle"); if (Luck > (bIce ? 0.02f : 0.12f)) return; const FVector Tip = P.O + FVector(0.5, 0.25, 0.5) + FMCPhysicsData::ShapeOffset(FSpot::Phys(P.S), P.B.X, P.B.Z); if (bIce) { static const uint32 Snow = MCPlace_StateOf(TEXT("snow"), {}); FMote M(TEXT("falling_dust")); M.State = Snow; return Put(M, Tip); }
	int32 Root = 1; while (Root < 11 && FSpot::Of(P.At(0, Root, 0)).Name == P.Name() && P.Prop(TEXT("vertical_direction"), P.At(0, Root, 0)) == TEXT("down")) ++Root; if (Root == 11 || FSpot::Of(P.At(0, Root, 0)).Name == P.Name()) return;
	const uint32 Pool = P.At(0, Root + 1, 0); const int32 Biome = P.Map ? P.Map->GetBiomeId(P.B.X, P.B.Y + Root + 1, P.B.Z) : -1; int32 Fluid = FSpot::Phys(Pool).Fluid; bool bFull = Fluid && FSpot::Source(Pool, Fluid); if (FSpot::Of(Pool).Name == TEXT("mud") && !FMCEnvironment::Get().FlagAt(TEXT("minecraft:gameplay/water_evaporates"), Biome)) { Fluid = 1; bFull = true; } if (Luck < 0.02f || bFull) Put(!Fluid ? FMCEnvironment::Get().DripstoneParticle(Biome) : Fluid == 2 ? MOTE("dripping_dripstone_lava") : MOTE("dripping_dripstone_water"), Tip);
}

// ---- what falls and floats
void Crumbling(const FSpot& P) { if (!OneIn(16) || !Has(P.Beside(0), GivesWay)) return; FMote M(TEXT("falling_dust")); M.State = P.S; P.Under(M); }
void Leaves(const FSpot& P)
{
	const uint32 Below = P.Beside(0); const FString& N = P.Name(); if (OneIn(15) && !(FSpot::Look(Below).Occlusion[1] && FSpot::Phys(Below).Sturdy(1)) && MCClimate::RainsOn(P.B.X, P.B.Y + 1, P.B.Z)) P.Under(MOTE("dripping_water")); if (N == TEXT("spruce_leaves") || Unit() >= (N == TEXT("cherry_leaves") ? 0.1f : N == TEXT("pale_oak_leaves") ? 0.02f : 0.01f)) return;
	if (P.Body(Step(0)).Max.Y >= 1 && (FSpot::Full(Below) || FSpot::Phys(Below).Sturdy(1))) return; if (N == TEXT("cherry_leaves") || N == TEXT("pale_oak_leaves") || N.EndsWith(TEXT("_poplar_leaves"))) return P.Under(FMote(*N)); FMote M(TEXT("tinted_leaves")); M.Color = N.EndsWith(TEXT("azalea_leaves")) ? (int32)0xFF70922D : (int32)(0xFF000000 | (uint32)MCMoteWorld::BlockTint(P.S, P.O)); P.Under(M);
}
void Fireflies(const FSpot& P) { const FMCEnvironment& Env = FMCEnvironment::Get(); const int32 Dark = (int32)(15 - Env.Float(TEXT("minecraft:gameplay/sky_light_level"))); if (!P.Map || Unit() > 0.7f || FMath::Max<int32>(P.Map->GetBlockLight(P.B.X, P.B.Y, P.B.Z), (Env.HasSkyLight() ? P.Map->GetSkyLight(P.B.X, P.B.Y, P.B.Z) : 0) - Dark) > 13) return; Put(MOTE("firefly"), P.O + FVector(Swing(5), Unit() * 5, Swing(5))); }
void Mycelium(const FSpot& P) { if (OneIn(10)) Put(MOTE("mycelium"), P.O + FVector(Unit(), 1.1, Unit())); }
void SporeBlossom(const FSpot& P) { Put(MOTE("falling_spore_blossom"), P.O + FVector(Unit(), 0.7, Unit())); for (int32 I = 0; I < 14; ++I) { const FIntVector By(Int(-10, 10), -Int(0, 9), Int(-10, 10)); if (!FSpot::Full(P.At(By))) Put(MOTE("spore_blossom_air"), P.O + FVector(By) + Any()); } }
void BubbleColumn(const FSpot& P) { static const FMote Down = [] { FMote M(TEXT("current_down")); M.Radius = 0.5f; return M; }(), Up = [] { FMote M(TEXT("bubble_column_up")); M.PopChance = 0.5f; return M; }(); if (P.On(TEXT("drag"))) return PutAlways(Down, P.O + FVector(0.5, 0.8, 0)); const FVector V(0, 0.04, 0); PutAlways(Up, P.O + FVector(0.5, 0, 0.5), V); PutAlways(Up, P.O + Any(), V); }
void DriedGhast(const FSpot& P) { if (!OneIn(6)) return; if (P.On(TEXT("waterlogged"))) Put(MOTE("happy_villager"), P.O + FVector(0.5 + Swing(1 / 3.0f), 0.9, 0.5 + Swing(1 / 3.0f)), FVector(0, Unit(), 0)); else Put(MOTE("white_smoke"), P.O + FVector(0.5), FVector(0, 0.02, 0)); }
void Sulfur(const FSpot& P) { if (FSpot::Source(P.Beside(1))) for (int32 I = 0; I < 2; ++I) PutAlways(MOTE("sulfur_bubbles"), P.O + Any() + FVector(0, 1, 0)); }

// ---- magic
void ToMiddle(const FSpot& P, int32 Axis) { const float Way = Coin() ? 1.0f : -1.0f; FVector At = Any(), V = Swing3(0.25f); At[Axis] = 0.5 + 0.25 * Way; V[Axis] = Unit() * 2 * Way; Put(MOTE("portal"), P.O + At, V); } // sparks that fly back into it
void NetherPortal(const FSpot& P) { auto More = [&P](int32 X) { return FSpot::Of(P.At(X, 0, 0)).Name == P.Name(); }; const int32 Axis = More(-1) || More(1) ? 2 : 0; for (int32 I = 0; I < 4; ++I) ToMiddle(P, Axis); }
void EndGateway(const FSpot& P) { for (int32 Side = 0; Side < 6; ++Side) { const uint32 N = P.Beside(Side); if (N != P.S && FSpot::Look(N).Occlusion[Side ^ 1] != 1) ToMiddle(P, Coin() ? 2 : 0); } }
void EnderChest(const FSpot& P) { for (int32 I = 0; I < 3; ++I) { const float X = Coin() ? 1.0f : -1.0f, Z = Coin() ? 1.0f : -1.0f; Put(MOTE("portal"), P.O + FVector(0.5 + X / 4, Unit(), 0.5 + Z / 4), FVector(Unit() * X, Swing(1 / 16.0f), Unit() * Z)); } }
void EnchantTable(const FSpot& P) // letters out of bookshelves two blocks away, through air
{
	for (int32 X = -2; X <= 2; ++X) for (int32 Z = -2; Z <= 2; ++Z) for (int32 Y = 0; Y < 2; ++Y) if (FMath::Max(FMath::Abs(X), FMath::Abs(Z)) == 2 && OneIn(16) && Has(P.At(X, Y, Z), Books) && Has(P.At(X / 2, Y, Z / 2), GivesWay)) Put(MOTE("enchant"), P.O + FVector(0.5, 2, 0.5), FVector(X + Swing(0.5f), Y - 1 - Unit(), Z + Swing(0.5f)));
}
void EndRod(const FSpot& P) { if (OneIn(5)) Put(MOTE("end_rod"), P.O + FVector(0.5) + Swing3(0.05f) + P.Front() * (0.4 - (Unit() + Unit()) * 0.4), FVector(Bell(), Bell(), Bell()) * 0.005); }
void Anchor(const FSpot& P) { Put(MOTE("reverse_portal"), P.O + FVector(0.5 + Swing(0.5f), 1, 0.5 + Swing(0.5f)), FVector(0, Unit() * 0.04, 0)); }
void SculkSensor(const FSpot& P) { const int32 Side = Int(0, 5); if (Side < 2) return; static const FMote M = [] { FMote A(TEXT("dust_color_transition")); A.Color = 0x39D6E0; A.ToColor = 0xFF0000; return A; }(); FVector At = P.OnSide(Side, 0.6); At.Y = P.O.Y + 0.25; Put(M, At, FVector(0, Unit() * 0.04, 0)); }
void LightningRod(const FSpot& P)
{
	const FMCEnvironment& Env = FMCEnvironment::Get(); if (!P.Map || Env.ThunderLevel() <= 0.9f || Int(0, 199) > Env.GetGameTime() % 200 || P.B.Y != P.Map->GetMotionHeight(P.B.X, P.B.Z) - 1) return; const int32 Axis = MCBlockFx::AxisOf(P.Side()); for (int32 I = Int(1, 2); I > 0; --I) { FVector Off = Swing3(0.125f), V = FVector::ZeroVector; Off[Axis] = Swing(0.5f); V[Axis] = Swing(1); Put(MOTE("electric_spark"), P.O + FVector(0.5) + Off, V); }
}

// ---- redstone
FVector LeverTip(const FSpot& P) { const FString& On = P.Prop(TEXT("face")); const FVector Back = -P.Front(), To = On == TEXT("ceiling") ? FVector(0, 1, 0) : On == TEXT("floor") ? FVector(0, -1, 0) : Back; return P.O + FVector(0.5) + Back * 0.1 + To * 0.2; }
void Lever(const FSpot& P) { if (Unit() < 0.25f) Put(Dust(0xFF0000, 0.5f), LeverTip(P)); }
void RedstoneOre(const FSpot& P) { for (int32 Side = 0; Side < 6; ++Side) if (!(FSpot::Look(P.Beside(Side)).Flags & FMCRenderState::SolidRender)) Put(RedDust(), P.OnSide(Side, 0.5625)); }
void RedstoneTorch(const FSpot& P) { const bool bWall = !P.Prop(TEXT("facing")).IsEmpty(); Put(RedDust(), P.O + FVector(0.5, bWall ? 0.92 : 0.7, 0.5) + Swing3(0.1f) - (bWall ? P.Front() * 0.27 : FVector::ZeroVector)); }
void Repeater(const FSpot& P) { Put(RedDust(), P.O + FVector(0.5, 0.4, 0.5) + Swing3(0.1f) + P.Front() * (Coin() ? P.Num(TEXT("delay")) * 2 - 1 : -5) / 16); } // from one of its two torches
void Wire(const FSpot& P)
{
	const float Power = P.Num(TEXT("power")) / 15.0f, Sq = Power * Power; auto Byte = [](float V) { return (int32)(FMath::Clamp(V, 0.0f, 1.0f) * 255); }; const FMote M = Dust(Byte(Power * 0.6f + 0.4f) << 16 | Byte(Sq * 0.7f - 0.5f) << 8 | Byte(Sq * 0.6f - 0.7f)); // brighter with more power
	auto Along = [&](const FVector& On, const FVector& Way, float From, float To) { if (Unit() < 0.2f * (To - From)) Put(M, P.O + FVector(0.5) + On * 0.4375 + Way * Range(From, To)); }; struct FArm { const TCHAR* Name; FVector Way; }; static const FArm Arms[] = { { TEXT("north"), { 0, 0, -1 } }, { TEXT("east"), { 1, 0, 0 } }, { TEXT("south"), { 0, 0, 1 } }, { TEXT("west"), { -1, 0, 0 } } }; static const FVector Up(0, 1, 0);
	for (const FArm& A : Arms) { const FString& Goes = P.Prop(A.Name); if (Goes == TEXT("up")) Along(A.Way, Up, -0.5f, 0.5f); Along(-Up, A.Way, 0, Goes == TEXT("none") ? 0.3f : 0.5f); }
}

// ---- which block does what: names, or endings after a star, and what else has to be so
struct FRule { const TCHAR *Names, *When; FShow Show; };
const FRule Rules[] = {
	{ TEXT("*candle"), TEXT("lit=true"), Candle }, { TEXT("*candle_cake"), TEXT("lit=true"), CandleCake }, { TEXT("fire soul_fire"), TEXT(""), Fire }, { TEXT("furnace blast_furnace"), TEXT("lit=true"), Oven }, { TEXT("smoker"), TEXT("lit=true"), Smoker }, { TEXT("brewing_stand"), TEXT(""), Brewing }, { TEXT("campfire"), TEXT("lit=true"), Campfire }, { TEXT("torch soul_torch copper_torch *wall_torch"), TEXT(""), Torch }, { TEXT("end_portal"), TEXT(""), EndPortal }, { TEXT("wither_rose"), TEXT(""), WitherRose },
	{ TEXT("beehive bee_nest"), TEXT("honey_level=5"), Hive }, { TEXT("crying_obsidian"), TEXT(""), Weeping }, { TEXT("wet_sponge"), TEXT(""), Sponge }, { TEXT("icicle pointed_dripstone"), TEXT("vertical_direction=down thickness=tip waterlogged=false"), Dripstone }, { TEXT("suspicious_sand suspicious_gravel sand red_sand gravel *_concrete_powder anvil *_anvil dragon_egg"), TEXT(""), Crumbling }, { TEXT("*_leaves"), TEXT(""), Leaves }, { TEXT("firefly_bush"), TEXT(""), Fireflies }, { TEXT("mycelium"), TEXT(""), Mycelium },
	{ TEXT("spore_blossom"), TEXT(""), SporeBlossom }, { TEXT("bubble_column"), TEXT(""), BubbleColumn }, { TEXT("dried_ghast"), TEXT(""), DriedGhast }, { TEXT("potent_sulfur"), TEXT("potent_sulfur_state!dry"), Sulfur }, { TEXT("nether_portal"), TEXT(""), NetherPortal }, { TEXT("end_gateway"), TEXT(""), EndGateway }, { TEXT("ender_chest"), TEXT(""), EnderChest }, { TEXT("enchanting_table"), TEXT(""), EnchantTable }, { TEXT("end_rod"), TEXT(""), EndRod }, { TEXT("respawn_anchor"), TEXT("charges!0"), Anchor },
	{ TEXT("sculk_sensor calibrated_sculk_sensor"), TEXT("sculk_sensor_phase=active"), SculkSensor }, { TEXT("*lightning_rod"), TEXT(""), LightningRod }, { TEXT("lever"), TEXT("powered=true"), Lever }, { TEXT("redstone_ore deepslate_redstone_ore"), TEXT("lit=true"), RedstoneOre }, { TEXT("redstone_torch redstone_wall_torch"), TEXT("lit=true"), RedstoneTorch }, { TEXT("repeater"), TEXT("powered=true"), Repeater }, { TEXT("redstone_wire"), TEXT("power!0"), Wire } };
const TCHAR* const Woods = TEXT("acacia bamboo birch cherry dark_oak jungle mangrove oak pale_oak poplar spruce"); const TCHAR* const WoodenThings = TEXT("planks slab stairs fence fence_gate shelf log wood");
const TCHAR* const BurnsToo = TEXT("allium azalea azure_bluet bamboo bamboo_block bamboo_mosaic bamboo_mosaic_slab bamboo_mosaic_stairs bee_nest beehive big_dripleaf big_dripleaf_stem blue_orchid bookshelf bush cactus_flower cave_vines cave_vines_plant closed_eyeblossom coal_block composter cornflower dandelion dead_bush dried_kelp_block fern firefly_bush flowering_azalea glow_lichen golden_dandelion hanging_roots hay_block large_fern leaf_litter lectern lilac lily_of_the_valley mangrove_roots open_eyeblossom orange_tulip oxeye_daisy "
	"pale_hanging_moss pale_moss_block peony pink_petals pink_tulip pitcher_plant poppy red_shrub red_tulip rose_bush scaffolding short_dry_grass short_grass small_dripleaf spore_blossom straw_bed stripped_bamboo_block sunflower sweet_berry_bush tall_dry_grass tall_grass target tnt torchflower vine white_tulip wildflowers wither_rose");
const TCHAR* const GivesWayToo = TEXT("air cave_air void_air water lava short_grass fern dead_bush bush red_shrub short_dry_grass tall_dry_grass seagrass tall_seagrass fire soul_fire snow vine glow_lichen resin_clump light tall_grass large_fern structure_void bubble_column warped_roots nether_sprouts crimson_roots leaf_litter hanging_roots");

FTable::FTable()
{
	auto Words = [](const TCHAR* L) { TArray<FString> A; FString(L).ParseIntoArray(A, TEXT(" ")); return A; }; TSet<FString> Burn(Words(BurnsToo)), Weak(Words(GivesWayToo)); for (const FString& W : Words(Woods)) for (const FString& T : Words(WoodenThings)) { Burn.Add(W + TEXT("_") + T); Burn.Add(TEXT("stripped_") + W + TEXT("_") + T); }
	struct FReady { TSet<FString> Names; TArray<FString> Ends, When; FShow Show; }; TArray<FReady> All; for (const FRule& R : Rules) { FReady& Q = All.AddDefaulted_GetRef(); Q.Show = R.Show; Q.When = Words(R.When); for (const FString& N : Words(R.Names)) if (N[0] == '*') Q.Ends.Add(N.Mid(1)); else Q.Names.Add(N); }
	for (const FMCBlockState& S : GMCBlockRegistry.States)
	{
		const FString& N = S.Name; auto Ends = [&N](const FString& E) { return N.EndsWith(E, ESearchCase::CaseSensitive); }; auto True = [&S](const FString& W) { FString K, V; const bool bIs = W.Split(TEXT("="), &K, &V); if (!bIs) W.Split(TEXT("!"), &K, &V); const FString* Has = S.Props.Find(K); return ((Has ? *Has : FString()) == V) == bIs; }; const FString* Wet = S.Props.Find(TEXT("waterlogged")); const bool bWet = Wet && *Wet == TEXT("true"), bSoft = Ends(TEXT("_wool")) || (Ends(TEXT("_carpet")) && N != TEXT("moss_carpet")) || Ends(TEXT("_wool_slab")) || Ends(TEXT("_wool_stairs"));
		uint8 F = 0; if (!bWet && (bSoft || Ends(TEXT("_leaves")) || Burn.Contains(N))) F |= Burns; if (Weak.Contains(N)) F |= GivesWay; if (Ends(TEXT("_stained_glass")) || N == TEXT("glass") || N == TEXT("tinted_glass") || N == TEXT("barrier")) F |= Glass; if (N == TEXT("bookshelf")) F |= Books; if (N == TEXT("barrier") || N == TEXT("light")) F |= Marker; Facts.Add(F);
		FShow Show = nullptr; for (const FReady& Q : All) if ((Q.Names.Contains(N) || Q.Ends.ContainsByPredicate(Ends)) && !(Q.Show == Torch && N == TEXT("redstone_wall_torch"))) { bool bAll = true; for (const FString& W : Q.When) bAll &= True(W); if (bAll) Show = Q.Show; break; } Shows.Add(Show);
	}
}

// ---- blocks that never rest
struct FRestless { EMCSpecial Kind = EMCSpecial::None; int32 Age = 0; int64 Began = -1; TArray<FIntVector> Frame; }; TMap<FIntVector, FRestless> Restless; // Began: the geyser; Frame: of a conduit, seen from it
void Hums(const TCHAR* Name, const FVector& At) { MCSoundManager::Play(Name, EMCSoundSource::Blocks, At, Range(0.75f, 1), Range(0.5f, 1.5f)); }
void CampSmoke(const FSpot& P, bool bFresh = false) { auto Off = [] { return Unit() / 3 * (Coin() ? 1 : -1); }; MCParticles::Add(P.On(TEXT("signal_fire")) ? MOTE("campfire_signal_smoke") : MOTE("campfire_cosy_smoke"), P.O + FVector(0.5 + Off(), Unit() + Unit(), 0.5 + Off()), FVector(0, 0.07, 0), true, true); }
void Cooking(const FSpot& P, const FNbtTag* Data)
{
	if (!P.On(TEXT("lit"))) return; if (Unit() < 0.11f) for (int32 I = Int(2, 3); I > 0; --I) CampSmoke(P); const FNbtTag* Items = Data ? Data->Find(TEXT("Items")) : nullptr; if (!Items) return; const FVector F = P.Front(); for (const TUniquePtr<FNbtTag>& One : Items->List) if (One && Unit() < 0.2f) // over every piece of food
	{
		const FNbtTag* Slot = One->Find(TEXT("Slot")); FVector Way = F; for (int32 I = Slot ? Slot->B & 3 : 0; I > 0; --I) Way = FVector(-Way.Z, 0, Way.X); const FVector At = P.O + FVector(0.5) + (FVector(-Way.Z, 0, Way.X) - Way) * 0.3125; for (int32 I = 0; I < 4; ++I) Put(MOTE("smoke"), At, FVector(0, 5e-4, 0));
	}
}
void Conduit(const FSpot& P, const FNbtTag* Data, FRestless& R, int64 Time)
{
	++R.Age; const auto* Life = static_cast<const FMCConduitLife*>(MCSpecial::Life(P.B)); if (Time % 40 == 0) { R.Frame.Reset(); if (Life && Life->Kind == EMCSpecial::Conduit && Life->Frame) for (int32 X = -2; X <= 2; ++X) for (int32 Y = -2; Y <= 2; ++Y) for (int32 Z = -2; Z <= 2; ++Z) { const FIntVector By(X, Y, Z), A(FMath::Abs(X), FMath::Abs(Y), FMath::Abs(Z)); if (A.GetMax() == 2 && ((!X && FMath::Max(A.Y, A.Z) == 2) || (!Y && FMath::Max(A.X, A.Z) == 2) || (!Z && FMath::Max(A.X, A.Y) == 2)) && MCBlockFx::Facts(P.At(By)) & MCBlockFx::ConduitFrame) R.Frame.Add(By); } }
	const double Bob = FMath::Sin((R.Age + 35) * 0.1) / 2 + 0.5; for (const FIntVector& By : R.Frame) if (OneIn(50)) Put(MOTE("nautilus"), P.O + FVector(0.5, 1.5 + (Bob * Bob + Bob) * 0.3, 0.5), FVector(By) + FVector(Swing(0.5f), Unit() - 2, Swing(0.5f))); // from the frame to its eye
	const FNbtTag* Prey = Data ? Data->Find(TEXT("Target")) : nullptr; if (!Prey || Prey->IntArray.Num() != 4) return; const FGuid Id((uint32)Prey->IntArray[0], (uint32)Prey->IntArray[1], (uint32)Prey->IntArray[2], (uint32)Prey->IntArray[3]);
	for (const auto& Pair : P.C.EntityStore.Entities) if (const FMCEntityRecord& E = Pair.Value; E.Uuid == Id && E.IsLiving()) { const FVector2f Size = FMCGameplayData::Get().EntitySize(E.TypeName); Put(MOTE("nautilus"), E.Pos + FVector(0, MCEntity_TypeEyeHeight(E.TypeName), 0), FVector(Swing(0.5f) * (3 + Size.X), Unit() * Size.Y - 1, Swing(0.5f) * (3 + Size.X))); return; } // and to what it hunts
}
void Spawner(const FSpot& P, const FNbtTag* Data) { FVector At, V; if (!MCReg_Str(Data, TEXT("SpawnData.entity.id")).IsEmpty() && MCMoteWorld::Player(P.O + FVector(0.5), MCReg_Num(Data, TEXT("RequiredPlayerRange"), 16), At, V)) Flame(P, P.O + Any(), MOTE("flame")); }
void TrialSpawner(const FSpot& P, int64 Time)
{
	const FString& Mood = P.Prop(TEXT("trial_spawner_state")); const bool bOminous = P.On(TEXT("ominous")), bActive = Mood == TEXT("active"); const FVector Mid = P.O + FVector(0.5); if (Mood.IsEmpty() || Mood == TEXT("inactive")) return; const FMote& Fire_ = bOminous ? MOTE("soul_fire_flame") : bActive ? MOTE("flame") : MOTE("small_flame");
	if (bActive) Flame(P, P.O + Any(), Fire_); else if (Mood == TEXT("cooldown")) { if (OneIn(3)) Put(MOTE("smoke"), Mid + Swing3(0.45f)); if (Time % 20 == 0) for (int32 I = Int(20, 23); I > 0; --I) Put(MOTE("smoke"), Mid + FVector(0, 0.5, 0)); } else if (Coin()) Put(Fire_, Mid + Swing3(0.45f));
	if ((bActive || Mood == TEXT("waiting_for_players")) && Unit() <= 0.02f) Hums(bOminous ? TEXT("block.trial_spawner.ambient_ominous") : TEXT("block.trial_spawner.ambient"), Mid);
}
void Vault(const FSpot& P, const FNbtTag* Data, int64 Time)
{
	const FNbtTag* Shared = Data ? Data->Find(TEXT("shared_data")) : nullptr; const FNbtTag* Near = Shared ? Shared->Find(TEXT("connected_players")) : nullptr; const bool bFull = !MCReg_Str(Shared, TEXT("display_item.id")).IsEmpty(); if (Time % 20 == 0 && Near) // a thread from its lock to everybody near
	{
		const FVector Lock = P.O + FVector(0.5, 1.75, 0.5) + P.Front() / 2; const double Far = MCReg_Num(Shared, TEXT("connected_particles_range"), 4.5); for (const TUniquePtr<FNbtTag>& Who : Near->List) if (FVector Feet; Who && Who->IntArray.Num() == 4 && MCParticlePlayer(const_cast<UMCConnection&>(P.C), Who->IntArray, Feet) && FVector::DistSquared(FVector(FMath::Floor(Feet.X), FMath::Floor(Feet.Y), FMath::Floor(Feet.Z)), P.O) <= Far * Far) for (int32 I = Int(2, 5); I > 0; --I) Put(MOTE("vault_connection"), Lock, Feet + FVector(0, 0.9, 0) - Lock + Swing3(0.5f));
	}
	if (Coin()) { const FVector At = P.O + FVector(Range(0.1f, 0.9f), Range(0.25f, 0.75f), Range(0.1f, 0.9f)); Put(MOTE("smoke"), At); if (bFull) Put(P.On(TEXT("ominous")) ? MOTE("soul_fire_flame") : MOTE("small_flame"), At); } if (bFull && Unit() <= 0.02f) Hums(TEXT("block.vault.ambient"), P.O + FVector(0.5));
}
void Geyser(const FSpot& P, FRestless& R, int64 Time) // through up to four blocks of water into the air
{
	const FString& Mood = P.Prop(TEXT("potent_sulfur_state")); const bool bErupts = Mood == TEXT("erupting"), bJet = bErupts || Mood == TEXT("continuous"); if (R.Began < 0) R.Began = Time; if (Mood.IsEmpty() || Mood == TEXT("dry") || (!bJet && Time % 20)) return; int32 Top = 1; while (Top <= 5 && FSpot::Source(P.At(0, Top, 0)) && FSpot::Of(P.At(0, Top, 0)).Name == TEXT("water")) ++Top;
	const uint32 Open = P.At(0, Top, 0); if (Top > 5 || !FMCPhysicsData::Get().Shape(FSpot::Phys(Open).Collision).IsEmpty()) return; const FVector At = P.O + FVector(0.5, Top, 0.5); if (!bJet) return Put(MOTE("noxious_gas_cloud"), At + FVector(0, 0.5, 0)); const int64 Age = Time - R.Began; if (Age % 20 == 0) { FMote M(TEXT("geyser")); M.WaterBlocks = Top - 1; Put(M, At); } if (Age % 40 == 0) MCSoundManager::Play(bErupts ? TEXT("block.potent_sulfur.geyser_eruption_active") : TEXT("block.potent_sulfur.geyser_continuous_eruption_active"), EMCSoundSource::Blocks, At + FVector(0, 0.5, 0), 1, 1);
}
}

namespace MCAmbientParticles
{
bool IsReplaceable(uint32 S) { return Has(S, GivesWay); } bool IsFlammable(uint32 S) { return Has(S, Burns); } void Clear() { Restless.Empty(); }
void Animate(UMCConnection& C, UMCWorldManager* Map, int32 X, int32 Y, int32 Z, uint32 S)
{
	const FSpot P(C, Map, FIntVector(X, Y, Z), S); const FTable& T = Table(); if (T.Shows.IsValidIndex((int32)S) && T.Shows[(int32)S]) T.Shows[(int32)S](P); if (FSpot::Phys(S).Fluid) Liquid(P); if (T.Has(S, Marker) && C.IsInstabuild() && MCHeldItemName() == P.Name()) { FMote M(TEXT("block_marker")); M.State = S; Put(M, P.O + FVector(0.5)); } // only builders see them, with the same block in the hand
	if (Map && !FSpot::Full(S)) for (const FMCEnvironment::FAmbientParticle& A : FMCEnvironment::Get().AmbientParticles(Map->GetBiomeId(X, Y, Z))) if (Unit() <= A.Chance) Put(*A.Type, P.O + Any()); // ash and spores of the biome
}
void ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks)
{
	static const TSet<EMCSpecial> Kinds = { EMCSpecial::Ticker, EMCSpecial::Spawner, EMCSpecial::TrialSpawner, EMCSpecial::Vault, EMCSpecial::Campfire, EMCSpecial::Conduit }; TSet<FIntVector> Now; for (const FMCSpecialBlock& B : Blocks) if (Kinds.Contains(B.Kind)) { const FIntVector At(B.X, B.Y, B.Z); Now.Add(At); Restless.FindOrAdd(At).Kind = B.Kind; } for (auto It = Restless.CreateIterator(); It; ++It) if (It.Key().X >> 4 == CX && It.Key().Z >> 4 == CZ && !Now.Contains(It.Key())) It.RemoveCurrent();
}
void Tick(UMCConnection& C, UMCWorldManager* Map)
{
	const int64 Time = FMCEnvironment::Get().GetGameTime(); for (auto& Pair : Restless)
	{
		const FIntVector& At = Pair.Key; FRestless& R = Pair.Value; if (FMath::Max(FMath::Abs(At.X - GMCPlayer.Pos.X), FMath::Abs(At.Z - GMCPlayer.Pos.Z)) > 512) continue; const FSpot P(C, Map, At, C.GetBlockStateAt(At.X, At.Y, At.Z)); const FNbtTag* Data = MCSpecial::Data(At); if (MCSpecial_KindOf(P.S) != R.Kind) continue;
		switch (R.Kind) { case EMCSpecial::Campfire: Cooking(P, Data); break; case EMCSpecial::Conduit: Conduit(P, Data, R, Time); break; case EMCSpecial::Spawner: Spawner(P, Data); break; case EMCSpecial::TrialSpawner: TrialSpawner(P, Time); break; case EMCSpecial::Vault: Vault(P, Data, Time); break; default: Geyser(P, R, Time); }
	}
}
void BlockEvent(int32 X, int32 Y, int32 Z)
{
	const UMCConnection* C = MCSound_Connection(); const FIntVector At(X, Y, Z); if (FRestless* R = Restless.Find(At)) R->Began = -1; if (!C) return; const FSpot P(*C, nullptr, At, C->GetBlockStateAt(X, Y, Z)); if (P.Name() != TEXT("note_block")) return; static const TSet<FString> Heads = { TEXT("zombie"), TEXT("skeleton"), TEXT("creeper"), TEXT("dragon"), TEXT("wither_skeleton"), TEXT("piglin"), TEXT("custom_head") }; if (!Heads.Contains(P.Prop(TEXT("instrument")))) Put(MOTE("note"), P.O + FVector(0.5, 1.2, 0.5), FVector(P.Num(TEXT("note")) / 24.0, 0, 0)); // heads have no notes
}
void BlockUse(int32 X, int32 Y, int32 Z, uint32 State)
{
	const UMCConnection* C = MCSound_Connection(); if (!C) return; const FSpot P(*C, nullptr, FIntVector(X, Y, Z), State); const FString& N = P.Name(); if (N == TEXT("lever")) { if (!P.On(TEXT("powered"))) Put(RedDust(), LeverTip(P)); } else if (N.EndsWith(TEXT("redstone_ore"))) RedstoneOre(P);
	else if (N.EndsWith(TEXT("campfire")) && P.On(TEXT("lit"))) for (int32 I = 0; I < 20; ++I) { CampSmoke(P); auto Off = [] { return Unit() / 4 * (Coin() ? 1 : -1); }; Put(MOTE("smoke"), P.O + FVector(0.5 + Off(), 0.4, 0.5 + Off()), FVector(0, 0.005, 0)); }
}
}
