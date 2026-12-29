#include "Algo/AnyOf.h"
#include "Entity/MCEntityTrails.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCStackFacts.h"
#include "Net/MCConnection.h"
#include "Net/MCRegistryData.h"
#include "Player/MCActions.h"
#include "Player/MCBlockRules.h"
#include "Player/MCDoer.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "Player/MCStackParts.h"
#include "Player/MCUnrealPlayerController.h"
#include "World/MCClimate.h"
#include "Sound/MCSoundManager.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"
#include "World/MCWorldManager.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

FMCDoer::FMCDoer(AMCUnrealPlayerController& P) : Player(P), C(*P.Connection), Act(P.Act), Eye(P.McX, P.McY + GMCPlayer.EyeHeight(), P.McZ), Way(MCAim_Way(P.McYaw, P.McPitch)), bFree(P.Connection->IsInstabuild()), bAdventure(P.Connection->JoinGameGameType == MC264::GT_ADVENTURE) {}
UMCWorldManager* FMCDoer::World() const { UWorld* W = Player.GetWorld(); return W ? W->GetSubsystem<UMCWorldManager>() : nullptr; }
FMCHudState::FSlot& FMCDoer::Stack(int32 Hand) { return GMCHudState.Inventory[Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; }
FString FMCDoer::Item(int32 Hand) { const FStack& S = MCHandItem(Hand); return S.ItemId > 0 ? MCItemModels::NameOf(S.ItemId) : FString(); }
bool FMCDoer::Sneaks() const { return GMCPlayer.bCrouching && (MCHandItem(0).ItemId > 0 || MCHandItem(1).ItemId > 0); }
void FMCDoer::TakeOne(int32 Hand) const { FStack& S = Stack(Hand); if (!bFree && S.Count > 0 && --S.Count <= 0) S = FStack(); }
void FMCDoer::Swing(int32 Hand) const { const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(Hand)); GMCHand.Swing(Hand, U.InteractSwing, U.InteractTicks); }
bool FMCDoer::Finish(int32 Hand, EMCUsed Did) const { if (Did == EMCUsed::Pass || Did == EMCUsed::Fail) return false; if (Did == EMCUsed::Swing) Swing(Hand); GMCHand.ItemUsed(Hand); return true; }
bool FMCDoer::Hits(FMCBlockHit& H) const { return MCRaycastBlocks(C, Eye, Way, (float)GMCPlayer.AttrBlockRange, H); }

// ---- the inventory as it will be ----
static FMCHudState::FSlot Make(const TCHAR* Name) { FMCHudState::FSlot S; S.ItemId = MCItemModels::IdOf(Name); S.Count = 1; return S; }
void FMCDoer::Receive(FStack New) const // onto stacks of the same kind first, the hotbar before the rest
{
	auto Slot = [](int32 I) -> FStack& { return GMCHudState.Inventory[I < 9 ? 36 + I : I]; }; const bool bWorn = New.MaxDamage > 0 && New.Damage > 0; const int32 Most = bWorn ? 1 : MCItem_MaxStack(New.ItemId);
	for (int32 I = 0; I < 36 && New.Count > 0 && Most > 1; ++I) if (FStack& S = Slot(I); S.Count > 0 && S.ItemId == New.ItemId && S.Ext == New.Ext) { const int32 N = FMath::Clamp(Most - S.Count, 0, New.Count); S.Count += N; New.Count -= N; } for (int32 I = 0; I < 36 && New.Count > 0; ++I) if (FStack& S = Slot(I); S.Count <= 0) { S = New; New.Count = 0; }
}
void FMCDoer::Turn(int32 Hand, const FStack& Into) const // one of the stack becomes another thing
{
	if (bFree) { for (const FStack& S : GMCHudState.Inventory) if (S.Count > 0 && S.ItemId == Into.ItemId && S.Ext == Into.Ext) return; Receive(Into); return; } FStack& S = Stack(Hand); if (S.Count > 1) { --S.Count; Receive(Into); } else S = Into;
}
EMCUsed FMCDoer::PutOn(int32 Hand) const // armour changes places with what is worn
{
	const FStack& S = MCHandItem(Hand); const FString Name = Item(Hand); const FMCStackParts& Parts = MCStackParts_Of(S.Ext.Patch); int32 Where = Parts.bSwaps ? Parts.WornAt : -1;
	if (Parts.WornAt < 0) { static const TPair<const TCHAR*, int32> Ends[] = { { TEXT("_helmet"), 4 }, { TEXT("_chestplate"), 3 }, { TEXT("elytra"), 3 }, { TEXT("_leggings"), 2 }, { TEXT("_boots"), 1 } }; for (const auto& E : Ends) if (Name.EndsWith(E.Key)) Where = E.Value; } if (Where < 1 || Where > 5) return EMCUsed::Pass;
	FStack &Worn = GMCHudState.Inventory[Where == 5 ? 45 : 9 - Where], &Held = Stack(Hand); const FStack Old = Worn; if ((!bFree && MCStackParts_Of(Old.Ext.Patch).bCursed) || (Old.ItemId == Held.ItemId && Old.Ext == Held.Ext)) return EMCUsed::Fail; Worn = Held; Worn.Count = 1; TakeOne(Hand); if (Old.Count > 0) { if (Held.Count <= 0 || (bFree && Held.Count == 1)) Held = Old; else Receive(Old); } return EMCUsed::Swing;
}

// ---- buckets ----
EMCUsed FMCDoer::Scoop(int32 Hand)
{
	FIntVector At_; const int32 Fluid = MCAim_Fluid(C, Eye, Way, GMCPlayer.AttrBlockRange, At_); if (!Fluid) { FMCBlockHit H; if (!Hits(H)) return EMCUsed::Pass; At_ = FIntVector(H.PosX, H.PosY, H.PosZ); }
	const FMCClicked B = Clicked(At_); const bool bSnow = B.Name == TEXT("powder_snow"), bWet = B.On(TEXT("waterlogged")), bLiquid = Fluid && (B.Name == TEXT("water") || B.Name == TEXT("lava") || B.Name == TEXT("bubble_column")); if ((bAdventure && !MCStack_WorksOn(MCHandItem(Hand), B.State, true)) || (bWet && B.Name == TEXT("barrier") && !bFree) || !(bSnow || bWet || bLiquid)) return EMCUsed::Fail;
	const TCHAR* const What = bSnow ? TEXT("powder_snow") : Fluid == 2 ? TEXT("lava") : TEXT("water"); MCSoundManager::PlayPlayer(bSnow || Fluid == 2 ? FString(TEXT("item.bucket.fill_")) + What : FString(TEXT("item.bucket.fill"))); Turn(Hand, Make(*(FString(What) + TEXT("_bucket")))); Put(At_, bWet ? B.With(TEXT("waterlogged"), TEXT("false")) : 0);
	if (bWet && !MCBlockRules::Survives(MCBlockRules::World(C, nullptr), B.State, At_)) Break(At_); return EMCUsed::Swing;
}
EMCUsed FMCDoer::Pour(int32 Hand)
{
	FMCBlockHit H; if (!Hits(H)) return EMCUsed::Pass; const FMCClicked B = Clicked(FIntVector(H.PosX, H.PosY, H.PosZ)); if (bAdventure && !MCStack_WorksOn(MCHandItem(Hand), B.State, true)) return EMCUsed::Fail; const FString From = Item(Hand); const bool bLava = From == TEXT("lava_bucket"), bDry = From == TEXT("sulfur_cube_bucket"), bWater = !bLava && !bDry;
	enum EHolds { Never, Full, Takes }; auto Holds = [this](const FMCClicked& Q) { const FString& N = Q.Name; return N.EndsWith(TEXT("seagrass")) || N == TEXT("kelp") || N == TEXT("kelp_plant") ? Full : !Q.Props.Contains(TEXT("waterlogged")) ? Never : Q.Prop(TEXT("type")) == TEXT("double") || (N == TEXT("barrier") && !bFree) ? Full : Takes; };
	auto Room = [&](const FIntVector& Where, bool bFirst) { const FMCClicked Q = Clicked(Where); return bDry || MCBlockRules::Air(Q.State) || (!(GMCPlayer.bCrouching && bFirst) && (MCAmbientParticles::IsReplaceable(Q.State) || !MCBlockRules::Solid(Q.State) || (bWater && Holds(Q) == Takes))); };
	static const FIntVector Next[] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; const FIntVector Beside = B.At + Next[FMath::Min<int32>(H.Face, 5)]; FIntVector Where = bWater && Holds(B) != Never ? B.At : Beside; if (!Room(Where, true)) { Where = Beside; if (!Room(Where, false)) return EMCUsed::Fail; }
	const FMCEnvironment& Env = FMCEnvironment::Get(); if (!bDry && (Where.Y < Env.MinY() || Where.Y >= Env.MinY() + Env.Height())) return EMCUsed::Fail; const FVector Middle = FVector(Where) + 0.5;
	if (bWater && Env.Float(TEXT("minecraft:gameplay/water_evaporates")) != 0) MCSoundManager::Play(TEXT("block.fire.extinguish"), EMCSoundSource::Blocks, Middle, 0.5f, 2.6f + (MCSoundManager::Rand() - MCSoundManager::Rand()) * 0.8f); else if (!bDry && !(bWater && Holds(Clicked(Where)) != Never)) Put(Where, MCPlace_StateOf(bLava ? TEXT("lava") : TEXT("water"), {}));
	static const TMap<FString, const TCHAR*> Sounds = { { TEXT("lava_bucket"), TEXT("empty_lava") }, { TEXT("water_bucket"), TEXT("empty") }, { TEXT("axolotl_bucket"), TEXT("empty_axolotl") }, { TEXT("tadpole_bucket"), TEXT("empty_tadpole") }, { TEXT("sulfur_cube_bucket"), TEXT("empty_sulfur_cube") } }; const TCHAR* const* Own = Sounds.Find(From);
	MCSoundManager::Play(FString(TEXT("item.bucket.")) + (Own ? *Own : TEXT("empty_fish")), bLava || From == TEXT("water_bucket") ? EMCSoundSource::Blocks : EMCSoundSource::Neutral, Middle); if (!bFree) Turn(Hand, Make(TEXT("bucket"))); return EMCUsed::Swing;
}
EMCUsed FMCDoer::OnWater(int32 Hand) // lily pads and frogspawn lie on top
{
	FIntVector At_; FMCBlockHit H; if (MCAim_Fluid(C, Eye, Way, GMCPlayer.AttrBlockRange, At_)) { H.bHit = true; H.PosX = At_.X; H.PosY = At_.Y; H.PosZ = At_.Z; H.Face = 1; H.CursorX = H.CursorZ = 0.5f; H.CursorY = 1; } else if (!Hits(H)) return EMCUsed::Pass; ++H.PosY; return Place(H, Hand) ? EMCUsed::Swing : EMCUsed::Fail;
}

// ---- things that are used for a while ----
EMCUsed FMCDoer::Start(int32 Hand) const { GMCHand.StartUse(Hand); return EMCUsed::Done; }
EMCUsed FMCDoer::Eat(int32 Hand)
{
	const FStack& S = MCHandItem(Hand); const FMCItemUse U = FMCItemUse::OfSlot(S); const uint8 Flags = FMCGameplayData::Get().Item(S.ItemId).Flags; const FMCStackParts& Parts = MCStackParts_Of(S.Ext.Patch); if ((Flags & FMCItemInfo::Food) && !(Flags & FMCItemInfo::AlwaysEdible) && GMCHudState.Food >= 20 && !bFree) return EMCUsed::Fail;
	if ((Parts.EatSeconds >= 0 ? (int32)(Parts.EatSeconds * 20) : U.UseTicks) > 0) return Start(Hand); const bool bDrink = U.Use == FMCItemUse::Drink; if (Parts.bCrumbs) MCEntityTrails::OwnCrumbs(S.ItemId, 16); // gone in no time
	const FString Sound = Parts.bEatSound ? Parts.EatSound : !bDrink ? TEXT("minecraft:entity.generic.eat") : Item(Hand) == TEXT("honey_bottle") ? TEXT("minecraft:item.honey_bottle.drink") : TEXT("minecraft:entity.generic.drink"); MCSoundManager::OnServerSound(Sound, 7, GMCPlayer.Pos.X, GMCPlayer.Pos.Y, GMCPlayer.Pos.Z, bDrink || FMath::RandBool() ? 0.5f : 1.0f, bDrink ? FMath::FRandRange(0.9f, 1.0f) : 1 + 0.2f * (FMath::FRand() - FMath::FRand()), FMath::Rand());
	TakeOne(Hand); return EMCUsed::Done;
}
EMCUsed FMCDoer::Horn(int32 Hand)
{
	const FStack S = MCHandItem(Hand); static const TCHAR* const Calls[] = { TEXT("ponder"), TEXT("sing"), TEXT("seek"), TEXT("feel"), TEXT("admire"), TEXT("call"), TEXT("yearn"), TEXT("dream") }; const FNbtTag* Own = MCReg_At(TEXT("instrument"), S.Ext.Instrument); const FString Name = MCEntity_RegistryName(TEXT("minecraft:instrument"), S.Ext.Instrument); int32 Call = 0; for (int32 I = 0; I < 8; ++I) if (Name.Contains(FString(Calls[I]) + TEXT("_goat_horn"))) Call = I;
	MCSoundManager::Play(Own ? MCReg_Sound(Own, TEXT("sound_event")) : FString::Printf(TEXT("item.goat_horn.sound.%d"), Call), EMCSoundSource::Records, GMCPlayer.Pos, Own ? (float)MCReg_Num(Own, TEXT("range"), 256) / 16 : 16); MCStack_Cool(S, FMath::FloorToInt32((Own ? MCReg_Num(Own, TEXT("use_duration"), 7) : 7) * 20)); return Start(Hand);
}
float MCAct_SpinStrength(const FMCHudState::FSlot& S) // of a trident that carries its owner along
{
	float Out = 0; const FMCStackFacts V = MCStackFacts_Of(S); for (const FIntPoint& E : V.Enchants) { if (const FNbtTag* Data = MCReg_At(TEXT("enchantment"), E.X)) Out = MCReg_ValueEffect(MCReg_Get(Data, TEXT("effects.minecraft:trident_spin_attack_strength")), E.Y, Out); else if (E.Y > 0 && MCEntity_RegistryName(TEXT("minecraft:enchantment"), E.X).EndsWith(TEXT("riptide"))) Out += 0.75f + 0.75f * E.Y; } return Out;
}
bool MCAct_Soaked() { const FVector P = GMCPlayer.Pos; const int32 X = FMath::FloorToInt32(P.X), Z = FMath::FloorToInt32(P.Z); return GMCPlayer.bInWater || MCClimate::RainsOn(X, FMath::FloorToInt32(P.Y), Z) || MCClimate::RainsOn(X, FMath::FloorToInt32(GMCPlayer.Bounds().Max.Y), Z); }
bool MCAct_NearlyBroken(const FMCHudState::FSlot& S) { return S.MaxDamage > 0 && S.Damage >= S.MaxDamage - 1; }

EMCUsed FMCDoer::InAir(int32 Hand)
{
	using E = EMCUsed; const FStack S = MCHandItem(Hand); if (S.ItemId <= 0) return E::Pass; C.SendUseItem((uint8)Hand, C.BeginPredictedAction(), Player.McYaw, Player.McPitch); if (MCStack_Cools(S)) return E::Pass; const FString N = Item(Hand);
	auto Has = [this](const TCHAR* End) { return bFree || Algo::AnyOf(GMCHudState.Inventory, [End](const FStack& A) { return A.Count > 0 && MCItemModels::NameOf(A.ItemId).EndsWith(End); }); };
	switch (FMCItemUse::OfSlot(S).Use)
	{
	case FMCItemUse::Eat: case FMCItemUse::Drink: return Eat(Hand);
	case FMCItemUse::Bow: return Has(TEXT("arrow")) ? Start(Hand) : E::Fail;
	case FMCItemUse::Crossbow: return S.Ext.Charged ? E::Done : Has(TEXT("arrow")) || Item(1) == TEXT("firework_rocket") ? Start(Hand) : E::Fail;
	case FMCItemUse::Trident: return MCAct_NearlyBroken(S) || (MCAct_SpinStrength(S) > 0 && !MCAct_Soaked()) ? E::Fail : Start(Hand);
	case FMCItemUse::TootHorn: return Horn(Hand);
	case FMCItemUse::Spyglass: MCSoundManager::PlayPlayer(TEXT("item.spyglass.use")); return Start(Hand);
	case FMCItemUse::Spear: MCSoundManager::PlayPlayer(N == TEXT("wooden_spear") ? TEXT("item.spear_wood.use") : TEXT("item.spear.use")); return Start(Hand);
	case FMCItemUse::Block: return Start(Hand);
	case FMCItemUse::Bundle: Start(Hand); return E::Swing;
	default: break;
	}
	static const TSet<FString> Thrown = { TEXT("egg"), TEXT("blue_egg"), TEXT("brown_egg"), TEXT("snowball"), TEXT("ice_ball"), TEXT("ender_pearl"), TEXT("experience_bottle"), TEXT("splash_potion"), TEXT("lingering_potion"), TEXT("wind_charge") }, Opened = { TEXT("fishing_rod"), TEXT("writable_book"), TEXT("written_book"), TEXT("knowledge_book"), TEXT("map") };
	if (Thrown.Contains(N)) { TakeOne(Hand); return E::Swing; } if (Opened.Contains(N)) { if (N == TEXT("writable_book")) GMCHud.Book.Write(Hand); return E::Swing; } if (N == TEXT("ender_eye")) return E::Server; if (N == TEXT("firework_rocket")) return GMCPlayer.bFallFlying ? E::Swing : E::Pass;
	if (N == TEXT("bucket")) return Scoop(Hand); if (N.EndsWith(TEXT("_bucket")) && N != TEXT("milk_bucket") && N != TEXT("powder_snow_bucket")) return Pour(Hand); if (MCPlace_OnFluid(N)) return OnWater(Hand); FIntVector Wet; FMCBlockHit H;
	if (N == TEXT("glass_bottle")) { if (MCAim_Fluid(C, Eye, Way, GMCPlayer.AttrBlockRange, Wet) != 1) return E::Pass; MCSoundManager::Play(TEXT("item.bottle.fill"), EMCSoundSource::Neutral, GMCPlayer.Pos); FStack Water = Make(TEXT("potion")); Water.Ext.bHasPotion = true; Water.Ext.PotionId = 0; Water.Ext.PotionColor = -1; Turn(Hand, Water); return E::Swing; }
	if (N.EndsWith(TEXT("_boat")) || N.EndsWith(TEXT("_raft"))) return Hits(H) || MCAim_Fluid(C, Eye, Way, GMCPlayer.AttrBlockRange, Wet) ? E::Swing : E::Pass; return PutOn(Hand);
}
void MCAct_AfterUse(const FMCHudState::FSlot& Before)
{
	if (Before.ItemId <= 0) return; const FString& N = MCItemModels::NameOf(Before.ItemId); const FMCStackParts& Parts = MCStackParts_Of(Before.Ext.Patch); const bool bNone = Before.Ext.Pack && Before.Ext.Pack->Gone.Contains(TEXT("use_cooldown"));
	MCStack_Cool(Before, (int32)(20 * (Parts.CooldownSeconds >= 0 ? Parts.CooldownSeconds : bNone ? 0 : N == TEXT("ender_pearl") || N == TEXT("chorus_fruit") ? 1 : N == TEXT("wind_charge") ? 0.5f : 0)));
}
