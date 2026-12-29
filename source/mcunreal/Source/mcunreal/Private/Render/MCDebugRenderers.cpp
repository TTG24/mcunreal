#include "Render/MCDebugRenderers.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Net/MCDebugValues.h"
#include "Player/MCBody.h"
#include "Player/MCPhysics.h"
#include "Render/MCGizmo.h"
#include "Sound/MCSoundLoops.h"
#include "Util/MCDice.h"
#include "World/MCEnvironment.h"

namespace
{
constexpr uint32 White = 0xFFFFFFFF, Orange = 0xFFFFA500, Grey = 0xFFCCCCCC, Pink = 0xFFFE7F9C, Cyan = 0xFF00FFFF, Green = 0xFF00FF00, Yellow = 0xFFFFFF00, Red = 0xFFFF0000, Blue = 0xFF0000FF, PaleBlue = 0x4C3333FF; using ESub = EMCDebugSub; using FValue = FMCDebugValue; using FMob = FMCEntityRecord;
TArray<FString> Words(const TCHAR* All) { TArray<FString> Out; FString(All).ParseIntoArray(Out, TEXT(" ")); return Out; } FString Word(const TArray<FString>& All, int32 I, const TCHAR* Before = TEXT("")) { return All.IsValidIndex(I) ? Before + All[I] : FString(); }
const TArray<FString>& Happenings() { static const TArray<FString> All = [] { TArray<FString> A = Words(TEXT("block_activate block_attach block_change block_close block_deactivate block_destroy block_detach block_open block_place bounce container_close container_open drink eat elytra_glide entity_damage entity_die entity_dismount entity_interact entity_mount entity_place entity_action equip explode flap fluid_pickup fluid_place hit_ground instrument_play item_interact_finish item_interact_start jukebox_play jukebox_stop_play lightning_strike note_block_play prime_fuse projectile_land projectile_shoot sculk_sensor_tendrils_clicking shear shriek splash step swim teleport unequip")); for (int32 I = 1; I <= 15; ++I) A.Add(FString::Printf(TEXT("resonate_%d"), I)); return A; }(); return All; }
const TArray<FString>& PlaceKinds() { static const TArray<FString> All = Words(TEXT("armorer butcher cartographer cleric farmer fisherman fletcher leatherworker librarian mason shepherd toolsmith weaponsmith home meeting beehive bee_nest nether_portal lodestone lightning_rod test_instance")); return All; }
const TArray<FString>& GroundKinds() { static const TArray<FString> All = Words(TEXT("BLOCKED OPEN WALKABLE WALKABLE_DOOR DROP_DOWN POWDER_SNOW ON_TOP_OF_POWDER_SNOW FENCE LAVA WATER WATER_BORDER RAIL UNPASSABLE_RAIL FIRE_IN_NEIGHBOR FIRE DAMAGING_IN_NEIGHBOR DAMAGING DOOR_OPEN DOOR_WOOD_CLOSED DOOR_IRON_CLOSED BREACH LEAVES STICKY AVOID_IN_AIR DAMAGE_CAUTIOUS ON_TOP_OF_DROP_DOWN BIG_MOBS_CLOSE_TO_DANGER")); return All; }
FString NameFor(const FGuid& Id) // every creature has a name of its own
{
	static const TArray<FString> First = Words(TEXT("Slim Far River Silly Fat Thin Fish Bat Dark Oak Sly Bush Zen Bark Cry Slack Soup Grim Hook Dirt Mud Sad Hard Crook Sneak Stink Weird Fire Soot Soft Rough Cling Scar")), Second = Words(TEXT("Fox Tail Jaw Whisper Twig Root Finder Nose Brow Blade Fry Seek Wart Tooth Foot Leaf Stone Fall Face Tongue Voice Lip Mouth Snail Toe Ear Hair Beard Shirt Fist")); FMCDice Dice((int32)(Id.A ^ Id.B ^ Id.C ^ Id.D) >> 2); const int32 A = Dice.Below(First.Num()); return First[A] + Second[Dice.Below(Second.Num())];
}
FString NameOf(const FMob& E) { const FMCMetaValue* N = E.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); return N && N->Rich ? MCTextString(*N->Rich) : NameFor(E.Uuid); }
FString Place(const FIntVector& P) { return FString::Printf(TEXT("%d, %d, %d"), P.X, P.Y, P.Z); } FString LongPlace(const FIntVector& P) { return FString::Printf(TEXT("BlockPos{x=%d, y=%d, z=%d}"), P.X, P.Y, P.Z); } FString Listed(const TArray<FString>& L) { return TEXT("[") + FString::Join(L, TEXT(", ")) + TEXT("]"); }

struct FView
{
	FMCGizmoDraw& G; const FMCEntityStore& Store; FIntVector Cam; float Partial; int64 Time;
	template<typename F> void Mobs(ESub S, F Do) const { if (const FMCDebugValueMaps* M = GMCDebugValues.Get(S)) for (const auto& V : M->Entities) if (const FMob* E = Store.Find(V.Key)) Do(*E, V.Value); } template<typename F> void Blocks(ESub S, F Do) const { if (const FMCDebugValueMaps* M = GMCDebugValues.Get(S)) for (const auto& V : M->Blocks) Do(V.Key, V.Value); } template<typename F> void Chunks(ESub S, F Do) const { if (const FMCDebugValueMaps* M = GMCDebugValues.Get(S)) for (const auto& V : M->Chunks) Do(V.Value); }
	bool Knows(ESub S, const FIntVector& P) const { const FMCDebugValueMaps* M = GMCDebugValues.Get(S); return M && M->Blocks.Contains(P); } bool Near(const FIntVector& P, double Far) const { return FVector::DistSquared(FVector(Cam), FVector(P)) < Far * Far; } bool Close(const FMob& E) const { return FVector::DistSquared(GMCPlayer.Pos, E.GetRenderPos()) < 30 * 30; }
	void Cube(const FIntVector& P, double Pad, uint32 Ink) const { G.Fill(FVector(P) - FVector(Pad), FVector(P) + FVector(1 + Pad), Ink); } void Around(const FVector& Mid, const FVector& Size, uint32 Ink) const { G.Fill(Mid - Size / 2, Mid + Size / 2, Ink); }
	void Over(const FIntVector& P, int32 Row, const FString& S, uint32 Ink) const { G.Text(S, FVector(P) + FVector(0.5, 1.3 + Row * 0.2, 0.5), Ink, 0.32f, true); } void Over(const FMob& E, int32 Row, const FString& S, uint32 Ink, float Size = 0.32f) const { const FVector P = E.GetRenderPos(); G.Text(S, FVector(FMath::FloorToDouble(P.X) + 0.5, P.Y + 2.4 + Row * 0.25, FMath::FloorToDouble(P.Z) + 0.5), Ink, Size, true, 0.5f); }
};
using FNames = TMap<FIntVector, TArray<FString>>;

void Paths(const FView& V)
{
	auto Near = [&V](const FIntVector& P) { const FVector D = (FVector(P) - V.G.Eye).GetAbs(); return D.X + D.Y + D.Z <= 80; }; V.Mobs(ESub::EntityPaths, [&](const FMob&, const FValue& D)
	{
		const TArray<FMCDebugNode>& N = D.Nodes; auto Plate = [&](const FIntVector& P, double Half, double Low, double High, uint32 Ink) { const FVector O = FVector(P) + FVector(0.5, 0, 0.5); V.G.Fill(O + FVector(-Half, Low, -Half), O + FVector(Half, High, Half), Ink); };
		for (int32 I = 1; I < N.Num(); ++I) if (Near(N[I].Pos)) V.G.Arrow(FVector(N[I - 1].Pos) + FVector(0.5), FVector(N[I].Pos) + FVector(0.5), FLinearColor(I * 0.33f / N.Num() * 360, 0.9f, 0.9f).HSVToLinearRGB().ToFColor(false).DWColor()); // from red to green
		const bool bTarget = Near(D.PathTarget); if (bTarget) V.G.Fill(FVector(D.PathTarget) + FVector(0.25), FVector(D.PathTarget) + FVector(0.75), 0x7F00FF00); for (const auto& Set : { TPair<const TArray<FMCDebugNode>*, uint32>(&D.ClosedSet, 0x7FFFCCCC), TPair<const TArray<FMCDebugNode>*, uint32>(&D.OpenSet, 0x7FCCFFFF) }) for (const FMCDebugNode& Q : *Set.Key) if (Near(Q.Pos)) Plate(Q.Pos, D.MaxNodeDistance / 2, 0.01, 0.1, Set.Value);
		for (int32 I = 0; I < N.Num(); ++I) if (const FVector Mid = FVector(N[I].Pos) + FVector(0.5, 0.25, 0.5); Near(N[I].Pos)) { const bool bNext = I == D.NextNode; if (bTarget) Plate(N[I].Pos, D.MaxNodeDistance, 0.01 * I, 0.25 + 0.01 * I, bNext ? Red : I < D.NextNode ? 0xFF808080 : Blue); V.G.Text(Word(GroundKinds(), N[I].PathType), Mid + FVector(0, 0.5, 0), White, 0.32f, true); V.G.Text(bNext ? FString::FromInt(D.StuckCountdown) : FString::Printf(TEXT("%.2f"), N[I].CostMalus), Mid, bNext ? Yellow : White, 0.32f, true); }
	});
}
void Updates(const FView& V) // boxes that shrink after a block told its neighbours something, and how often in that tick
{
	const FMCDebugValueMaps* M = GMCDebugValues.Get(ESub::NeighborUpdates); if (!M) return; const int32 Lasts = MCDebug_ExpireAfterTicks(ESub::NeighborUpdates); struct FLatest { int32 Age = MAX_int32, Count = 0; }; TMap<FIntVector, FLatest> All; for (const FValue& E : M->Events) { const int32 Age = Lasts - (int32)(E.ExpiresAt - V.Time); FLatest& L = All.FindOrAdd(E.Pos); if (Age < L.Age) L = { Age, 0 }; L.Count += Age == L.Age; }
	for (const auto& L : All) { const FVector O(L.Key), Pad(0.002 - 0.5 * L.Value.Age / Lasts); V.G.Stroke(O - Pad, O + FVector(1) + Pad, White); V.G.Text(FString::FromInt(L.Value.Count), O + FVector(0.5), White); }
}
void Wires(const FView& V) { V.Blocks(ESub::RedstoneWireOrientations, [&V](const FIntVector& P, const FValue& D) { const FVector O = FVector(P) + FVector(0.5, -0.1, 0.5); int32 I = 0; for (const int32 Side : { D.Front, D.Up, D.Side }) { static const uint32 Inks[] = { Blue, Red, Yellow }; FVector To = FVector::ZeroVector; To[Side < 2 ? 1 : Side < 4 ? 2 : 0] = (Side & 1 ? 1 : -1) * (0.5 - I * 0.1); V.G.Arrow(O, O + To, Inks[I++]); } }); }
void Structures(const FView& V) { auto Box = [&V](const FMCDebugBox& B, uint32 Ink) { V.G.Stroke(FVector(B.Min), FVector(B.Max) + FVector(1), Ink); }; V.Chunks(ESub::Structures, [&](const FValue& D) { for (const FMCDebugStructure& S : D.Structures) { Box(S.Box, White); for (const FMCDebugBox& P : S.Pieces) Box(P, P.bStart ? Green : Blue); } }); }
void Villages(const FView& V) { V.Blocks(ESub::VillageSections, [&V](const FIntVector& P, const FValue&) { V.Cube(FIntVector(P.X & ~15, P.Y & ~15, P.Z & ~15) + FIntVector(8), 0, 0x2633FF33); }); }
void Brains(const FView& V)
{
	static int32 Chosen = -1; V.Mobs(ESub::Brains, [&V](const FMob& E, const FValue& D)
	{
		if (!V.Close(E)) return; const bool bAll = E.Eid == Chosen; int32 Row = 0; auto Say = [&](const FString& S, uint32 Ink, float Size = 0.32f) { V.Over(E, Row++, S, Ink, Size); }; Say(D.Name, White, 0.48f); // the one that was looked at last tells everything
		if (bAll) { Say(FString::Printf(TEXT("%s %d xp"), *D.Profession, D.Xp), White); Say(FString::Printf(TEXT("health: %.1f / %.1f"), D.Health, D.MaxHealth), D.Health < D.MaxHealth ? Orange : White); if (!D.Inventory.IsEmpty()) Say(D.Inventory, Pink); for (const FString& S : D.Behaviors) Say(S, Cyan); for (const FString& S : D.Activities) Say(S, Green); } if (D.bWantsGolem) Say(TEXT("Wants Golem"), Orange); if (!bAll) return;
		if (D.AngerLevel != -1) Say(FString::Printf(TEXT("Anger Level: %d"), D.AngerLevel), Pink); for (const FString& S : D.Gossips) Say(S, S.StartsWith(D.Name, ESearchCase::CaseSensitive) ? White : Orange); for (int32 I = D.Memories.Num(); I-- > 0; ) Say(D.Memories[I], Grey);
	});
	if (GMCPlayer.bSpectator) return; const FVector Way = FRotator(-GMCPlayer.XRot, GMCPlayer.YRot, 0).Vector(); MCEntityPick::FHit H; if (MCEntityPick::Look(V.Store, GMCPlayer.Pos + FVector(0, GMCPlayer.EyeHeight(), 0), FVector(-Way.Y, Way.Z, Way.X), 8, H) && H.DistSqr <= 64) Chosen = H.Eid;
}
void Places(const FView& V) // beds, bells and workplaces, and who has them
{
	static const bool bBrains = MCDebug_Flag(TEXT("BRAIN")); V.Blocks(ESub::Pois, [&V](const FIntVector& P, const FValue& D)
	{
		if (!V.Near(P, 30)) return; V.Cube(P, 0.05, PaleBlue); int32 Row = 0; if (bBrains) { TArray<FString> Own, May; V.Mobs(ESub::Brains, [&](const FMob& E, const FValue& B) { if (B.PoiList.Contains(D.Pos)) Own.Add(NameFor(E.Uuid)); if (B.PotentialPois.Contains(D.Pos)) May.Add(NameFor(E.Uuid)); }); V.Over(D.Pos, Row++, Own.Num() < 4 ? TEXT("Owners: ") + Listed(Own) : FString::Printf(TEXT("%d ticket holders"), Own.Num()), Yellow); V.Over(D.Pos, Row++, May.Num() < 4 ? TEXT("Candidates: ") + Listed(May) : FString::Printf(TEXT("%d potential owners"), May.Num()), Orange); }
		V.Over(D.Pos, Row++, FString::Printf(TEXT("Free tickets: %d"), D.FreeTickets), Yellow); V.Over(D.Pos, Row, Word(PlaceKinds(), D.PoiType, TEXT("minecraft:")), White);
	});
	FNames Lost; V.Mobs(ESub::Brains, [&](const FMob&, const FValue& B) { for (const TArray<FIntVector>* L : { &B.PoiList, &B.PotentialPois }) for (const FIntVector& P : *L) if (!V.Knows(ESub::Pois, P) && V.Near(P, 30)) Lost.FindOrAdd(P).Add(B.Name); }); for (const auto& L : Lost) { V.Cube(L.Key, 0.05, PaleBlue); V.Over(L.Key, 0, Listed(L.Value), Yellow); V.Over(L.Key, 1, TEXT("Ghost POI"), Red); } // they remember a place that is no more
}
void Bees(const FView& V)
{
	const FMCDebugValueMaps* Goals = GMCDebugValues.Get(ESub::GoalSelectors); FNames Flowers, Shunned, Out, Lost; auto Maybe = [](bool b, const FIntVector& P) { return b ? TEXT("Optional[") + LongPlace(P) + TEXT("]") : FString(TEXT("Optional.empty")); };
	V.Mobs(ESub::Bees, [&](const FMob& E, const FValue& D)
	{
		const FString Name = NameOf(E); if (D.bFlower) Flowers.FindOrAdd(D.Flower).AddUnique(Name); for (const FIntVector& P : D.BlacklistedHives) Shunned.FindOrAdd(P).AddUnique(Name); if (D.bHive) { Out.FindOrAdd(D.Hive).AddUnique(Name); if (!V.Knows(ESub::BeeHives, D.Hive)) Lost.FindOrAdd(D.Hive).AddUnique(Name); } if (!V.Close(E)) return; int32 Row = 0; auto Say = [&](const FString& S, uint32 Ink, float Size = 0.32f) { V.Over(E, Row++, S, Ink, Size); };
		auto Goal = [&](const TCHAR* What, const TCHAR* None, bool b, const FIntVector& P) { Say(b ? FString::Printf(TEXT("%s%s (dist %.1f)"), What, *Place(P), FMath::RoundToDouble(FVector::DistSquared(FVector(P) + FVector(0.5), E.GetRenderPos()) * 10) / 10) : FString(None), b ? Yellow : Pink); }; const FString No = FString::JoinBy(D.BlacklistedHives, TEXT(", "), LongPlace);
		Say(FString::Printf(TEXT("DebugBeeInfo[hivePos=%s, flowerPos=%s, travelTicks=%d, blacklistedHives=[%s]]"), *Maybe(D.bHive, D.Hive), *Maybe(D.bFlower, D.Flower), D.TravelTicks, *No), White, 0.48f); Goal(TEXT("Hive: "), TEXT("No hive"), D.bHive, D.Hive); Goal(TEXT("Flower: "), TEXT("No flower"), D.bFlower, D.Flower);
		if (const FValue* G = Goals ? Goals->Entities.Find(E.Eid) : nullptr) for (const FMCDebugGoal& L : G->Goals) if (L.bRunning) Say(L.Name, Green); if (D.TravelTicks > 0) Say(FString::Printf(TEXT("Travelling: %d ticks"), D.TravelTicks), D.TravelTicks < 2400 ? Grey : Orange);
	});
	for (const auto& F : Flowers) { V.Over(F.Key, 1, Listed(F.Value), Yellow); V.Over(F.Key, 2, TEXT("Flower"), White); V.Cube(F.Key, 0.05, 0x4CCCCC00); } auto Who = [](const TArray<FString>* L) { return !L ? FString(TEXT("-")) : L->Num() > 3 ? FString::Printf(TEXT("%d bees"), L->Num()) : Listed(*L); };
	V.Blocks(ESub::BeeHives, [&](const FIntVector& P, const FValue& D) { if (!V.Near(P, 30)) return; V.Cube(P, 0.05, PaleBlue); int32 Row = 0; auto Say = [&](const FString& S, uint32 Ink) { V.Over(P, Row++, S, Ink); }; if (const TArray<FString>* L = Shunned.Find(P)) Say(TEXT("Blacklisted by ") + Who(L), Red); Say(TEXT("Out: ") + Who(Out.Find(P)), Grey); Say(!D.Occupants ? FString(TEXT("In: -")) : FString::Printf(TEXT("In: %d bee%s"), D.Occupants, D.Occupants == 1 ? TEXT("") : TEXT("s")), Yellow); Say(FString::Printf(TEXT("Honey: %d"), D.HoneyLevel), Orange); Say((D.BlockId >= 0 && D.BlockId < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GBlocks) ? MCLang(*(FString(TEXT("block.minecraft.")) + UTF8_TO_TCHAR(MCMenuRulesGen::GBlocks[D.BlockId]))) : FString()) + (D.bSedated ? TEXT(" (sedated)") : TEXT("")), White); });
	for (const auto& L : Lost) if (V.Near(L.Key, 30)) { V.Cube(L.Key, 0.05, PaleBlue); V.Over(L.Key, 0, Listed(L.Value), Yellow); V.Over(L.Key, 1, TEXT("Ghost Hive"), Red); }
}
void Raids(const FView& V) { V.Chunks(ESub::Raids, [&V](const FValue& D) { for (const FIntVector& P : D.Raids) if (V.Near(P, 160)) { V.Cube(P, 0, 0x26FF0000); V.G.Text(TEXT("Raid center"), FVector(P) + FVector(0.5, 1.3, 0.5), Red, 0.64f, true, 0); } }); }
void Goals(const FView& V) { V.Mobs(ESub::GoalSelectors, [&V](const FMob& E, const FValue& D) { const FVector P = E.GetRenderPos(); const FIntVector B = MCBody::Cell(P); if (V.Near(FIntVector(B.X, V.Cam.Y + B.Y, B.Z), 160)) for (int32 I = 0; I < D.Goals.Num(); ++I) V.G.Text(D.Goals[I].Name, FVector(B.X + 0.5, P.Y + 2 + I * 0.25, B.Z + 0.5), D.Goals[I].bRunning ? Green : Grey); }); }
void Listeners(const FView& V)
{
	TArray<TPair<FVector, int32>> All; V.Blocks(ESub::GameEventListeners, [&All](const FIntVector& P, const FValue& D) { All.Emplace(FVector(P) + FVector(0.5), D.ListenerRadius); }); V.Mobs(ESub::GameEventListeners, [&All](const FMob& E, const FValue& D) { All.Emplace(E.GetRenderPos(), D.ListenerRadius); }); constexpr uint32 Pale = 0x59FFFF00;
	for (const auto& L : All) { V.Around(L.Key, FVector(L.Value * 2), Pale); V.Around(L.Key + FVector(0, 0.5, 0), FVector(0.5, 1, 0.5), Pale); V.G.Text(TEXT("Listener Origin"), L.Key + FVector(0, 1.8, 0), White, 0.4f); V.G.Text(LongPlace(MCBody::Cell(L.Key)), L.Key + FVector(0, 1.5, 0), 0xFF95CDCF, 0.4f); }
	if (const FMCDebugValueMaps* M = GMCDebugValues.Get(ESub::GameEvents)) for (const FValue& E : M->Events) { V.Around(E.EventPos + FVector(0, 0.5, 0), FVector(0.4, 0.9, 0.4), 0x33FFFFFF); V.G.Text(Word(Happenings(), E.EventType, TEXT("minecraft:")), E.EventPos + FVector(0, 0.85, 0), 0xFF8C9151, 0.12f); }
}
void Breezes(const FView& V)
{
	V.Mobs(ESub::Breezes, [&V](const FMob& E, const FValue& D)
	{
		const bool bMe = D.AttackTarget == V.Store.PlayerEid; const FMob* Prey = !D.bAttackTarget || bMe ? nullptr : V.Store.Find(D.AttackTarget); if (D.bAttackTarget && (bMe || Prey)) { const FVector P = bMe ? FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)V.Partial) : Prey->bHasOld ? FMath::Lerp(Prey->PosO, Prey->GetRenderPos(), (double)V.Partial) : Prey->GetRenderPos(), Low = P + FVector(0, 0.01, 0); V.G.Arrow(E.GetRenderPos(), P, 0xFF64FFFF); V.G.Circle(Low, 4, Green); V.G.Circle(Low, 8, Orange); V.G.Circle(Low, 24, Red); } if (D.bJumpTarget) { V.G.Arrow(E.GetRenderPos(), FVector(D.JumpTarget) + FVector(0.5), 0xFFFF64FF); V.Cube(D.JumpTarget, 0, Red); }
	});
}
void Inside(const FView& V) { V.Blocks(ESub::EntityBlockIntersections, [&V](const FIntVector& P, const FValue& D) { V.Cube(P, 0.02, D.Color); }); }
}
void MCDebugRenderers_Draw(UWorld* W, float Partial)
{
	struct FKind { const TCHAR* Flag; void (*Draw)(const FView&); }; static const TArray<FKind> On = [] { TArray<FKind> A; if (FParse::Param(FCommandLine::Get(), TEXT("MC_DEBUG_ENABLED"))) for (const FKind& K : { FKind{ TEXT("PATHFINDING"), Paths }, FKind{ TEXT("NEIGHBORSUPDATE"), Updates }, FKind{ TEXT("EXPERIMENTAL_REDSTONEWIRE_UPDATE_ORDER"), Wires }, FKind{ TEXT("STRUCTURES"), Structures }, FKind{ TEXT("VILLAGE_SECTIONS"), Villages }, FKind{ TEXT("BRAIN"), Brains }, FKind{ TEXT("POI"), Places }, FKind{ TEXT("BEES"), Bees }, FKind{ TEXT("RAIDS"), Raids }, FKind{ TEXT("GOAL_SELECTOR"), Goals }, FKind{ TEXT("GAME_EVENT_LISTENERS"), Listeners }, FKind{ TEXT("BREEZE_MOB"), Breezes }, FKind{ TEXT("ENTITY_BLOCK_INTERSECTION"), Inside } }) if (MCDebug_Flag(K.Flag)) A.Add(K); return A; }();
	const UMCConnection* C = On.Num() && W ? MCSound_Connection() : nullptr; FMCGizmoDraw G; if (!C || !G.Begin(W)) return; const FView V{ G, C->EntityStore, MCBody::Cell(G.Eye), Partial, FMCEnvironment::Get().GetGameTime() }; for (const FKind& K : On) K.Draw(V); G.End(W, EMCGizmo::Values);
}
