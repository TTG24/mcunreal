#include "World/MCWorldEvents.h"
#include "Entity/MCEyeHeight.h"
#include "Net/MCConnection.h"
#include "Net/MCRegistryData.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "Player/MCHand.h"
#include "World/MCParticles.h"
#include "World/MCSpecialBlocks.h"
#include "World/MCWorldManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
using namespace MCDice;

namespace
{
using V3 = FVector;
constexpr EMCSoundSource Blocks = EMCSoundSource::Blocks, Hostile = EMCSoundSource::Hostile, Neutral = EMCSoundSource::Neutral;

// ---- what is heard ----
struct FPitch { float Mid, Off; bool bPeak; float Roll() const { return Mid + (bPeak ? Peak(Off) : Swing(Off)); } }; // Peak: mostly close to the middle
constexpr FPitch Plain{ 1, 0, false }, Around{ 1, 0.2f, true }, Lower{ 0.95f, 0.05f, false }, Hiss{ 2.6f, 0.8f, true };
struct FHeard { const TCHAR* Name; float Volume = 1; FPitch Pitch = Plain; EMCSoundSource Source = Blocks; bool bLate = false; }; // bLate: takes its time from far away
const FHeard* Sound(int32 Event)
{
	static const TMap<int32, FHeard> Of = {
		{ 1000, { TEXT("block.dispenser.dispense") } }, { 1001, { TEXT("block.dispenser.fail"), 1, { 1.2f, 0, false } } }, { 1009, { TEXT("block.fire.extinguish"), 0.5f, Hiss } }, { 1029, { TEXT("block.anvil.destroy"), 1, Lower } }, { 1030, { TEXT("block.anvil.use"), 1, Lower } }, { 1031, { TEXT("block.anvil.land"), 0.3f, Lower } },
		{ 1033, { TEXT("block.chorus_flower.grow") } }, { 1034, { TEXT("block.chorus_flower.death") } }, { 1035, { TEXT("block.brewing_stand.brew") } }, { 1042, { TEXT("block.grindstone.use"), 1, Lower } }, { 1043, { TEXT("item.book.page_turn"), 1, Lower } }, { 1044, { TEXT("block.smithing_table.use"), 1, Lower } },
		{ 1045, { TEXT("block.pointed_dripstone.land"), 2, Lower } }, { 1046, { TEXT("block.pointed_dripstone.drip_lava_into_cauldron"), 2, Lower } }, { 1047, { TEXT("block.pointed_dripstone.drip_water_into_cauldron"), 2, Lower } }, { 1049, { TEXT("block.crafter.craft") } }, { 1050, { TEXT("block.crafter.fail") } }, { 1052, { TEXT("block.sulfur_spike.land"), 2, Lower } }, { 1055, { TEXT("block.icicle.land"), 2, Lower } },
		{ 1015, { TEXT("entity.ghast.warn"), 10, Around, Hostile } }, { 1016, { TEXT("entity.ghast.shoot"), 10, Around, Hostile } }, { 1017, { TEXT("entity.ender_dragon.shoot"), 10, Around, Hostile } }, { 1018, { TEXT("entity.blaze.shoot"), 2, Around, Hostile } }, { 1022, { TEXT("entity.wither.break_block"), 2, Around, Hostile } }, { 1024, { TEXT("entity.wither.shoot"), 2, Around, Hostile } },
		{ 1019, { TEXT("entity.zombie.attack_wooden_door"), 2, Around, Hostile } }, { 1020, { TEXT("entity.zombie.attack_iron_door"), 2, Around, Hostile } }, { 1021, { TEXT("entity.zombie.break_wooden_door"), 2, Around, Hostile } }, { 1026, { TEXT("entity.zombie.infect"), 2, Around, Hostile } }, { 1027, { TEXT("entity.zombie_villager.converted"), 2, Around, Hostile } },
		{ 1025, { TEXT("entity.bat.takeoff"), 0.05f, Around, Neutral } }, { 1039, { TEXT("entity.phantom.bite"), 0.3f, Lower, Hostile } }, { 1040, { TEXT("entity.zombie.converted_to_drowned"), 2, Around, Hostile } }, { 1041, { TEXT("entity.husk.converted_to_zombie"), 2, Around, Hostile } }, { 1048, { TEXT("entity.skeleton.converted_to_stray"), 2, Around, Hostile } },
		{ 1056, { TEXT("entity.zombie.converted_to_frostbite"), 2, Lower, Hostile } }, { 1057, { TEXT("entity.frostbite.converted_to_zombie"), 2, Lower, Hostile } }, { 1058, { TEXT("entity.drowned.converted_to_zombie"), 2, Around, Hostile } }, { 1053, { TEXT("entity.splash_potion.break"), 1, Lower, Neutral } }, { 1054, { TEXT("entity.splash_potion.break"), 1, Lower, Neutral } },
		{ 1501, { TEXT("block.lava.extinguish"), 0.5f, Hiss } }, { 1502, { TEXT("block.redstone_torch.burnout"), 0.5f, Hiss } }, { 1503, { TEXT("block.end_portal_frame.fill") } }, { 1505, { TEXT("item.bone_meal.use") } }, { 3000, { TEXT("block.end_gateway.spawn"), 10, { 0.7f, 0.14f, true } } }, { 3001, { TEXT("entity.ender_dragon.growl"), 64, { 0.95f, 0.15f, false }, Hostile } },
		{ 3012, { TEXT("block.trial_spawner.spawn_mob"), 1, Around, Blocks, true } }, { 3013, { TEXT("block.trial_spawner.detect_player"), 1, Around, Blocks, true } }, { 3014, { TEXT("block.trial_spawner.eject_item"), 1, Around, Blocks, true } }, { 3015, { TEXT("block.vault.activate"), 1, Around, Blocks, true } }, { 3016, { TEXT("block.vault.deactivate"), 1, Around, Blocks, true } },
		{ 3018, { TEXT("block.cobweb.place"), 1, Around, Blocks, true } }, { 3019, { TEXT("block.trial_spawner.detect_player"), 1, Around, Blocks, true } }, { 3021, { TEXT("block.trial_spawner.spawn_item"), 1, Around, Blocks, true } } };
	return Of.Find(Event);
}

// ---- what is seen ----
void Put(const TCHAR* Kind, const V3& P, const V3& V = V3::ZeroVector) { MCParticles::Add(FMCMoteSpec(Kind), P, V); }
V3 Bells(float S) { return V3(Bell(), Bell(), Bell()) * S; }
V3 Within(const V3& Lo, const V3& Hi) { return V3(Range(Lo.X, Hi.X), Range(Lo.Y, Hi.Y), Range(Lo.Z, Hi.Z)); }
struct FBlock // a block and its six sides
{
	FIntVector At; V3 Mid; explicit FBlock(const FIntVector& P) : At(P), Mid(V3(P) + 0.5) {}
	V3 In(float Lo, float Hi) const { return V3(At) + Within(V3(Lo), V3(Hi)); } V3 In(const V3& Lo, const V3& Hi) const { return V3(At) + Within(Lo, Hi); } // a place inside, in parts of the block
	static V3 Way(int32 Side) { const V3 W[] = { V3(0, -1, 0), V3(0, 1, 0), V3(0, 0, -1), V3(0, 0, 1), V3(-1, 0, 0), V3(1, 0, 0) }; return W[FMath::Clamp(Side, 0, 5)]; }
	void OnSide(const FMCMoteSpec& Kind, int32 Side, int32 N, float Off, float Speed) const { const V3 W = Way(Side), Flat = V3::OneVector - W.GetAbs(); while (N-- > 0) MCParticles::Add(Kind, Mid + W * Off + Swing3(0.5f) * Flat, Swing3(Speed) * Flat); }
	void OnAllSides(const TCHAR* Kind, int32 Few, int32 Many) const { for (int32 S = 0; S < 6; ++S) OnSide(FMCMoteSpec(Kind), S, Int(Few, Many), 0.55f, 0.5f); }
};
const TCHAR* Fire(int32 Data) { return Data == 1 ? TEXT("soul_fire_flame") : TEXT("flame"); }
void Flames(const FBlock& B, const TCHAR* Flame, float Lo, float Hi) { for (int32 I = 0; I < 20; ++I) { const V3 P = B.In(Lo, Hi); Put(TEXT("smoke"), P); Put(Flame, P); } } // smoke and fire around it
void Out(const FBlock& B, int32 Side, const TCHAR* Kind) { const V3 W = FBlock::Way(Side); for (int32 I = 0; I < 10; ++I) Put(Kind, B.Mid + W * 0.61 + Swing3(0.25f) * V3(W.Z, W.Y, W.X), W * Range(0.01f, 0.21f) + Bells(0.01f)); } // out of a dispenser
void Splash(const FBlock& B, int32 Color, const TCHAR* Kind) // the ring of a bursting potion
{
	const V3 P = B.Mid - V3(0, 0.5, 0); FMCMoteSpec Glass(TEXT("item")); Glass.ItemId = MCItemModels::IdOf(TEXT("splash_potion")); for (int32 I = 0; I < 8; ++I) MCParticles::Add(Glass, P, V3(Bell() * 0.15f, Unit() * 0.2f, Bell() * 0.15f));
	for (int32 I = 0; I < 100; ++I)
	{
		const float Far = Unit() * 4, A = Unit() * UE_TWO_PI, Shade = Range(0.75f, 1); const V3 V(FMath::Cos(A) * Far, Range(0.01f, 0.51f), FMath::Sin(A) * Far); FMCMoteSpec S(Kind); S.Power = Far;
		S.Color = 255 << 24 | (int32)((Color >> 16 & 255) * Shade) << 16 | (int32)((Color >> 8 & 255) * Shade) << 8 | (int32)((Color & 255) * Shade); MCParticles::Add(S, P + V3(V.X * 0.1, 0.3, V.Z * 0.1), V);
	}
}
void Teleport(const FBlock& B, int32 Data, const FIntVector& Middle, float Wide, float High, bool bCentred) // a trail between two places; where to is packed into the number
{
	const V3 To = V3(FIntVector(Data >> 16 & 255, Data >> 8 & 255, Data & 255) - Middle); for (int32 I = 0; I < 128; ++I) Put(TEXT("portal"), V3(B.At) + To * (1 - Unit()) + (bCentred ? V3(0.5, -0.5, 0.5) : V3::ZeroVector) + V3(Swing(Wide), Unit() * High, Swing(Wide)), Swing3(0.1f));
}
void Growth(const FBlock& B, int32 N, float Wide, float High, bool bOnlyOnGround) { const float H = Wide / 2; while (N-- > 0) { const V3 P = B.In(V3(0.5f - H, 0, 0.5f - H), V3(0.5f + H, High, 0.5f + H)); if (!bOnlyOnGround || !MCMoteWorld::IsAir(P - V3(0, 1, 0))) Put(TEXT("happy_villager"), P, Bells(0.02f)); } }

UMCConnection* Server() { return MCSound_Connection(); }
uint32 StateAt(const FIntVector& P) { const UMCConnection* C = Server(); return C ? C->GetBlockStateAt(P.X, P.Y, P.Z) : 0; }
FString NameOf(uint32 S) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B ? B->Name : FString(); }
FString PropOf(uint32 S, const TCHAR* Key) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); const FString* V = B ? B->Props.Find(Key) : nullptr; return V ? *V : FString(); }
int32 SideOf(const FString& Name) { static const TCHAR* Names[] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; for (int32 I = 0; I < 6; ++I) if (Name == Names[I]) return I; return 2; }

void BoneMeal(const FBlock& B, int32 N, uint32 State) // most plants glitter themselves; some spread to the ground around, some grow something below
{
	static const TSet<FString> Spread = { TEXT("grass_block"), TEXT("netherrack"), TEXT("crimson_nylium"), TEXT("warped_nylium"), TEXT("moss_block"), TEXT("pale_moss_block") }, Beneath = { TEXT("mangrove_leaves"), TEXT("rooted_dirt") };
	static const TSet<FString> Itself = [] { TSet<FString> S; TArray<FString> W; FString(TEXT("azalea flowering_azalea bamboo_sapling bamboo big_dripleaf big_dripleaf_stem bush red_shrub cocoa wheat carrots potatoes beetroots torchflower_crop firefly_bush pink_petals wildflowers glow_lichen kelp kelp_plant weeping_vines "
		"weeping_vines_plant twisting_vines twisting_vines_plant cave_vines cave_vines_plant pale_hanging_moss pale_moss_carpet brown_mushroom red_mushroom crimson_fungus warped_fungus pitcher_crop mangrove_propagule seagrass sea_pickle short_dry_grass tall_dry_grass small_dripleaf melon_stem pumpkin_stem sweet_berry_bush "
		"sunflower lilac rose_bush peony short_grass fern")).ParseIntoArray(W, TEXT(" ")); S.Append(W); return S; }();
	const FString Name = NameOf(State); auto Glitter = [N](const FIntVector& P) { const uint32 S = StateAt(P); const FMCVoxelShape& V = FMCPhysicsData::Get().Outline(S); if (S && V.IsEmpty()) return; Growth(FBlock(P), N, 1, S ? (float)V.C[1].Last() : 1.0f, false); };
	if (Spread.Contains(Name)) Growth(FBlock(B.At + FIntVector(0, 1, 0)), N * 3, 6, 1, true); else if (Name == TEXT("water")) Growth(B, N * 3, 6, 1, true); else if (Beneath.Contains(Name)) Glitter(B.At - FIntVector(0, 1, 0));
	else if (Itself.Contains(Name) || Name.EndsWith(TEXT("_sapling")) || Name.EndsWith(TEXT("shelf_mushroom")) || Name.EndsWith(TEXT("shelf_fungus"))) Glitter(B.At);
}
void Dripstone(const FBlock& B, uint32 State) // a drop at the tip: of whatever stands above the ceiling the stalactite hangs from
{
	auto Hangs = [](uint32 S) { return NameOf(S) == TEXT("pointed_dripstone") && PropOf(S, TEXT("vertical_direction")) == TEXT("down"); }; if (!Hangs(State)) return;
	FIntVector P = B.At; int32 Long = 0; while (Long < 11 && Hangs(StateAt(P))) { ++P.Y; ++Long; } if (Long == 11 || NameOf(StateAt(P)) == TEXT("pointed_dripstone")) return; ++P.Y;
	const uint32 Above = StateAt(P); const UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; const UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; const int32 Biome = WM ? WM->GetBiomeId(P.X, P.Y, P.Z) : -1; FMCEnvironment& Env = FMCEnvironment::Get();
	const FMCPhysicsData& D = FMCPhysicsData::Get(); int32 Fluid = D.State(Above).Fluid; if (NameOf(Above) == TEXT("mud") && !Env.FlagAt(TEXT("minecraft:gameplay/water_evaporates"), Biome)) Fluid = 1;
	MCParticles::Add(Fluid == 0 ? Env.DripstoneParticle(Biome) : FMCMoteSpec(Fluid == 2 ? TEXT("dripping_dripstone_lava") : TEXT("dripping_dripstone_water")), B.Mid - V3(0, 0.25, 0) + FMCPhysicsData::ShapeOffset(D.State(State), B.At.X, B.At.Z));
}
void Sculk(const FBlock& B, int32 Data)
{
	const int32 Charge = Data >> 6, Sides = Data & 63; static const FMCMoteSpec Lying(TEXT("sculk_charge")); auto Say = [&](float Volume, float Pitch) { MCSoundManager::Play(TEXT("block.sculk.charge"), Blocks, B.Mid, Volume, Pitch); };
	if (Charge) // the charge moves on: over all sides of a block, or inside on those that are covered
	{
		if (Unit() < 0.3f + 0.1f * Charge) Say(0.15f + 0.02f * Charge * Charge * Unit(), 0.4f + 0.3f * Charge * Unit());
		for (int32 S = 0; S < 6; ++S) if (!Sides || (Sides >> S & 1)) { FMCMoteSpec K = Lying; K.Roll = S == (Sides ? 1 : 0) ? UE_PI : 0; B.OnSide(K, S, Int(0, Charge), Sides ? 0.35f : S < 2 ? 0.65f : 0.57f, 0.005f); }
		return;
	}
	Say(1, 1); const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCVoxelShape& V = D.Shape(D.State(StateAt(B.At)).Collision); bool bWhole = !V.IsEmpty(); // it bursts, more widely around a whole block
	for (int32 A = 0; bWhole && A < 3; ++A) bWhole = V.C[A][0] == 0 && V.C[A].Last() == 1; if (bWhole) for (int32 X = 0; X + 1 < V.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < V.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < V.C[2].Num(); ++Z) bWhole &= V.IsFull(X, Y, Z);
	for (int32 N = bWhole ? 40 : 20; N > 0; --N) { const V3 W = Swing3(1); Put(TEXT("sculk_charge_pop"), B.Mid + W * (bWhole ? 0.45 : 0.25), W * 0.07); }
}
void VaultLinks(const FBlock& B, uint32 State) // from the keyhole to every player it knows
{
	const FNbtTag* Data = MCSpecial::Data(B.At); const FNbtTag* Shared = Data ? Data->Find(TEXT("shared_data")) : nullptr; const FNbtTag* Known = Shared ? Shared->Find(TEXT("connected_players")) : nullptr; UMCConnection* C = Server(); if (!Known || !C) return;
	const FNbtTag* Reach = Shared->Find(TEXT("connected_particles_range")); const double Far = Reach ? Reach->D : 4.5; const V3 W = FBlock::Way(SideOf(PropOf(State, TEXT("facing")))), Key = B.Mid + V3(W.X / 2, 1.25, W.Z / 2);
	for (const TUniquePtr<FNbtTag>& Who : Known->List) if (V3 Feet; Who && MCParticlePlayer(*C, Who->IntArray, Feet) && FVector::Dist(V3(FMath::Floor(Feet.X), FMath::Floor(Feet.Y), FMath::Floor(Feet.Z)), V3(B.At)) <= Far) for (int32 N = Int(2, 5); N > 0; --N) Put(TEXT("vault_connection"), Key, Feet + V3(0, 0.9, 0) - Key + Swing3(0.5f));
}
void Dust(const FBlock& B, int32 N) // the ground jumps where a mace strikes: a heap in the middle and a ring
{
	FMCMoteSpec S(TEXT("dust_pillar")); S.State = StateAt(B.At); if (MCMoteWorld::IsAir(S.State)) return; auto Up = [&](float X, float Z, float Speed) { MCParticles::Add(S, B.Mid + V3(X + Bell() / 2, 0.5, Z + Bell() / 2), Bells(Speed)); };
	for (int32 I = 0; I < FMath::CeilToInt32(N / 3.0f); ++I) Up(0, 0, 0.2f); for (int32 I = 0; I < FMath::CeilToInt32(N / 1.5f); ++I) Up(3.5f * FMath::Cos((float)I), 3.5f * FMath::Sin((float)I), 0.05f);
}
void Seen(int32 Event, const FBlock& B, int32 Data, uint32 State)
{
	auto Times = [](int32 N, TFunctionRef<void()> Do) { while (N-- > 0) Do(); }; const V3 Top0(0, 1.2f, 0), Top1(1, 1.2f, 1);
	switch (Event)
	{
	case 1500: MCSoundManager::Play(Data > 0 ? TEXT("block.composter.fill_success") : TEXT("block.composter.fill"), Blocks, B.Mid, 1, 1); Times(10, [&] { Put(TEXT("composter"), B.In(V3(0.19f, 1, 0.19f), V3(0.81f, 1.03f, 0.81f)), Bells(0.02f)); }); break;
	case 1501: Times(8, [&] { Put(TEXT("large_smoke"), B.In(Top0, Top1)); }); break;
	case 1502: Times(5, [&] { Put(TEXT("smoke"), B.In(0.2f, 0.8f)); }); break;
	case 1503: Times(16, [&] { Put(TEXT("smoke"), B.In(V3(0.3125f, 0.8125f, 0.3125f), V3(0.6875f, 0.8125f, 0.6875f))); }); break;
	case 1504: Dripstone(B, State); break;
	case 1505: BoneMeal(B, Data, State); break;
	case 2000: Out(B, Data, TEXT("smoke")); break;
	case 2010: Out(B, Data, TEXT("white_smoke")); break;
	case 2002: Splash(B, Data, TEXT("effect")); break;
	case 2007: Splash(B, Data, TEXT("instant_effect")); break;
	case 2003: // an ender eye bursts
	{
		FMCMoteSpec Eye(TEXT("item")); Eye.ItemId = MCItemModels::IdOf(TEXT("ender_eye")); const V3 P = B.Mid - V3(0, 0.5, 0); Times(8, [&] { MCParticles::Add(Eye, P, V3(Bell() * 0.15f, Unit() * 0.2f, Bell() * 0.15f)); });
		for (int32 I = 0; I < 40; ++I) { const V3 W(FMath::Cos(I * UE_PI / 20), 0, FMath::Sin(I * UE_PI / 20)); for (const float Speed : { -5.0f, -7.0f }) Put(TEXT("portal"), P + W * 5 - V3(0, 0.4, 0), W * Speed); } break;
	}
	case 2004: Flames(B, TEXT("flame"), -0.5f, 1.5f); break;
	case 3011: case 3012: case 3021: Flames(B, Fire(Data), -0.5f, 1.5f); break;
	case 2006: // the dragon's breath hits the ground
		Times(200, [&] { FMCMoteSpec S(TEXT("dragon_breath")); S.Power = Unit() * 4; const float A = Unit() * UE_TWO_PI; const V3 V(FMath::Cos(A) * S.Power, Range(0.01f, 0.51f), FMath::Sin(A) * S.Power); MCParticles::Add(S, V3(B.At) + V3(V.X * 0.1, 0.3, V.Z * 0.1), V); });
		if (Data == 1) MCSoundManager::Play(TEXT("entity.dragon_fireball.explode"), Hostile, B.Mid, 1, Lower.Roll()); break;
	case 2008: Put(TEXT("explosion"), B.Mid); break;
	case 2009: Times(8, [&] { Put(TEXT("cloud"), B.In(Top0, Top1)); }); break;
	case 2011: case 2012: { const FMCVoxelShape& V = FMCPhysicsData::Get().Outline(State); if (!State || !V.IsEmpty()) Growth(B, Data, 1, State ? (float)V.C[1].Last() : 1.0f, false); break; }
	case 2013: Dust(B, Data); break;
	case 2014: MCParticles::DestroyBlock(B.At, (uint32)Data); break;
	case 2015: Teleport(B, Data, FIntVector(16, 8, 16), 0.5f, 1, true); break;
	case 2016: Teleport(B, Data, FIntVector(8), 0.5f, 1, true); break;
	case 2017: Teleport(B, Data, FIntVector(127), 0.5f, 1, true); break;
	case 2018: Teleport(B, Data, FIntVector(127), 0.6f, 2.9f, false); break; // an enderman
	case 3000: MCParticles::Add(FMCMoteSpec(TEXT("explosion_emitter")), B.Mid, V3::ZeroVector, false, true); break;
	case 3002: // a lightning rod: along its axis, otherwise all around
		if (Data < 0 || Data > 2) { B.OnAllSides(TEXT("electric_spark"), 3, 5); break; }
		Times(Int(10, 19), [&] { V3 Off = Swing3(0.125f), V = V3::ZeroVector; Off[Data] *= 4; V[Data] = Swing(1); Put(TEXT("electric_spark"), B.Mid + Off, V); }); break;
	case 3003: B.OnAllSides(TEXT("wax_on"), 3, 5); break;
	case 3004: B.OnAllSides(TEXT("wax_off"), 3, 5); break;
	case 3005: B.OnAllSides(TEXT("scrape"), 3, 5); break;
	case 3006: Sculk(B, Data); break;
	case 3007: for (int32 I = 0; I < 10; ++I) { FMCMoteSpec S(TEXT("shriek")); S.Delay = I * 5; MCParticles::Add(S, B.Mid); } if (PropOf(State, TEXT("waterlogged")) != TEXT("true")) MCSoundManager::Play(TEXT("block.sculk_shrieker.shriek"), Blocks, B.Mid, 2, Range(0.6f, 1)); break;
	case 3008: { MCParticles::DestroyBlock(B.At, (uint32)Data); FString Sand = NameOf((uint32)Data); if (Sand.RemoveFromStart(TEXT("suspicious_"))) MCSoundManager::Play(TEXT("item.brush.brushing.") + Sand, EMCSoundSource::Players, B.Mid, 1, 1); break; }
	case 3009: B.OnAllSides(TEXT("egg_crack"), 3, 6); break;
	case 3015: VaultLinks(B, State); Times(20, [&] { const V3 P = B.In(V3(0.1f, 0.25f, 0.1f), V3(0.9f, 0.75f, 0.9f)); Put(TEXT("smoke"), P); Put(Data ? TEXT("soul_fire_flame") : TEXT("small_flame"), P); }); break;
	case 3016: Times(20, [&] { Put(Data ? TEXT("soul_fire_flame") : TEXT("small_flame"), B.In(0.4f, 0.6f), Bells(0.02f)); }); break;
	case 3014: case 3017: Times(20, [&] { const V3 P = B.In(0.4f, 0.6f), V = Bells(0.02f); Put(TEXT("small_flame"), P, V * V3(1, 1, 0.25)); Put(TEXT("smoke"), P, V); }); break;
	case 3018: Times(10, [&] { Put(TEXT("poof"), B.In(0, 1), Bells(0.02f)); }); break;
	case 3013: case 3019: case 3020: // a trial spawner sees players; 3020: it turns ominous
		Times(Event == 3020 ? 30 : 30 + 5 * FMath::Min(Data, 10), [&] { Put(Event == 3013 ? TEXT("trial_spawner_detection") : TEXT("trial_spawner_detection_ominous"), B.In(V3(-0.15f, 0.1f, -0.15f), V3(1.15f, 0.9f, 1.15f))); });
		if (Event == 3020) { MCSoundManager::Play(TEXT("block.trial_spawner.ominous_activate"), Blocks, B.Mid, Data ? 1 : 0.3f, Around.Roll(), true); Times(20, [&] { const V3 P = B.In(-0.5f, 1.5f), V = Bells(0.02f); Put(TEXT("trial_omen"), P, V); Put(TEXT("soul_fire_flame"), P, V); }); } break;
	default: break;
	}
}
}

void MCWorldEvents::Happen(int32 Event, const FIntVector& At, int32 Data, uint32 State)
{
	switch (Event)
	{
	case 1010: MCSoundManager::StartJukebox(At, Data); return;
	case 1011: MCSoundManager::EndJukebox(At); return;
	case 1032: MCSoundManager::PlayInHead(TEXT("block.portal.travel"), 0.25f, Range(0.8f, 1.2f)); return;
	case 2001: if (Data > 0) { MCSoundManager::BlockBreak(At, (uint32)Data); MCParticles::DestroyBlock(At, (uint32)Data); } return;
	case 2020: MCSoundManager::BlockHit(At, State); MCParticles::HitBlock(At, FMath::Clamp(Data, 0, 5), State); return;
	}
	const FBlock B(At); if (const FHeard* S = Sound(Event)) MCSoundManager::Play(S->Name, S->Source, B.Mid, S->Volume, S->Pitch.Roll(), S->bLate); Seen(Event, B, Data, State);
}
void MCWorldEvents::HappenEverywhere(int32 Event, const FIntVector& At)
{
	static const TMap<int32, TPair<const TCHAR*, float>> Of = { { 1023, { TEXT("entity.wither.spawn"), 1.0f } }, { 1028, { TEXT("entity.ender_dragon.death"), 5.0f } }, { 1038, { TEXT("block.end_portal.spawn"), 1.0f } } };
	if (const auto* S = Of.Find(Event)) MCSoundManager::PlayFromAfar(S->Key, Hostile, V3(At) + 0.5, S->Value);
}

// the player in sight with this id (four numbers): where are its feet?
bool MCParticlePlayer(UMCConnection& C, const TArray<int32>& Id, FVector& Feet)
{
	if (Id.Num() != 4) return false; const FGuid G(Id[0], Id[1], Id[2], Id[3]); if (G == C.GetProfileId()) { Feet = GMCPlayer.Pos; return true; } for (const auto& E : C.EntityStore.Entities) if (E.Value.Uuid == G) { Feet = E.Value.GetRenderPos(); return true; } return false;
}
const FString& MCHeldItemName() { static const FString None; const FMCHudState::FSlot& S = MCHandItem(0); return S.Count > 0 && S.ItemId > 0 ? MCItemModels::NameOf(S.ItemId) : None; }
