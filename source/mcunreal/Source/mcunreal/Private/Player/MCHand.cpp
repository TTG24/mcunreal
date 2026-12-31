#include "Player/MCHand.h"
#include "Net/MCMods.h"
#include "Entity/MCEntityTrails.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHud.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCItemData.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"

FMCHand GMCHand;
using FStack = FMCHudState::FSlot;
namespace
{
int32 LostBy = 0; // which compass is asked: every one that is lost points somewhere else
float Round(float V) { return V - FMath::FloorToFloat(V); } // into 0 to 1
float Turned(float V) { return Round(V + 0.5f) - 0.5f; }     // the shorter way round
float ChargeTicks(const FStack& S) { return (float)FMath::FloorToInt32(FMath::Max(0.0f, S.Ext.CrossbowTime) * 20); }
int32 Marks(float V, int32 Count) { return FMath::Clamp(FMath::FloorToInt32(V * Count + 0.5f), 0, Count); }
}

// ------------------------------------------------------------ items
const FMCItemUse& FMCItemUse::Of(int32 Id)
{
	static const TArray<FMCItemUse> All = []
	{
		auto Read = [](const FString& Path) { TArray<FMCItemUse> A; TArray<uint8> B; if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 8 || FMemory::Memcmp(B.GetData(), "MCH1", 4)) { UE_LOG(LogMCUnreal, Error, TEXT("HAND: cannot load %s"), *Path); return A; }
		int32 At = 4; auto Get = [&](auto&... V) { ([&] { check(At + (int32)sizeof V <= B.Num()); FMemory::Memcpy(&V, &B[At], sizeof V); At += sizeof V; }(), ...); }; int32 N; Get(N); A.SetNum(N); for (FMCItemUse& I : A) { Get(I.Use, I.UseTicks, I.AttackSwing, I.AttackTicks, I.InteractSwing, I.InteractTicks, I.SwapScale, I.AttackSpeed, I.MinCharge, I.Flags); if (I.Flags & Kinetic) Get(I.ContactCooldown, I.Delay, I.MaxTicks[0], I.MaxTicks[1], I.MaxTicks[2], I.ForwardMovement); } return A; };
		TArray<FMCItemUse> Game = Read(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcitemuse.bin")); if (MCMods_Items().Num()) { const TArray<FMCItemUse> More = Read(MCMods_Table(TEXT("mcitemuse.bin"))); for (int32 I = Game.Num(); I < More.Num(); ++I) Game.Add(More[I]); } return Game; // the server does not know how the game's own ones look, only those of mods are taken from it
	}();
	static const FMCItemUse Nothing; return All.IsValidIndex(Id) ? All[Id] : Nothing;
}
const FStack& MCHandItem(int32 Hand) { constexpr int32 OffHand = 45, Hotbar = 36; static const FStack Empty; const FStack& S = GMCHudState.Inventory[Hand ? OffHand : Hotbar + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; return S.Count > 0 && S.ItemId > 0 ? S : Empty; }
bool MCItemBundle_Draw(FMCGuiList& L, const FStack& S, double X, double Y)
{
	const FString& Name = MCItemModels::NameOf(S.ItemId); const auto& In = S.Ext.BundleItems; const int32 I = S.Ext.BundleSelected; if (!Name.EndsWith(TEXT("bundle")) || !In.IsValidIndex(I) || In[I].ItemId <= 0) return false; auto Half = [&](const TCHAR* Which) { L.Texture(Name + Which, X, Y, 0, 0, 16, 16, 16, 16); }; Half(TEXT("_open_back.png")); L.Item(In[I].ItemId, X, Y); Half(TEXT("_open_front.png")); return true;
}
int32 MCItemViewId(const FStack& S, bool bUsing, int32 Used, int32 Hand)
{
	const FString& Name = MCItemModels::NameOf(S.ItemId); static TMap<int32, int32> First; const int32* Had = First.Find(S.ItemId); const int32 Views = Had ? *Had : First.Add(S.ItemId, MCItemModels::IdOf(Name + TEXT("@0"))); if (Views < 0) return MCItemModels::ViewOf(S.ItemId, S.Ext.TrimMaterial, S.Ext.Dye, S.Ext.Pack); auto Stage = [](float V, float Mid, float Full) { return V >= Full ? 2 : V >= Mid; }; // Views: the first of its pictures; their order is that of the sheet
	if (Name == TEXT("bow")) { static const int32 Drawn[] = { 2, 0, 1 }; return Views + (bUsing ? Drawn[Stage(Used / 20.0f, 0.65f, 0.9f)] : 3); } if (Name == TEXT("crossbow")) { static const int32 Drawn[] = { 4, 2, 3 }; return Views + (S.Ext.Charged ? S.Ext.Charged - 1 : bUsing ? Drawn[Stage(Used / ChargeTicks(S), 0.58f, 1)] : 5); }
	if (Name == TEXT("brush")) { static const int32 Bent[] = { 3, 0, 1, 2 }; return Views + Bent[bUsing ? FMath::Max(0, 200 - Used) % 10 * 2 / 5 : 0]; } if (Name == TEXT("spyglass")) return S.ItemId; if (Name == TEXT("trident")) return bUsing ? Views + 1 : S.ItemId; if (Name == TEXT("shield") || Name == TEXT("goat_horn")) return Views + !bUsing; if (Name == TEXT("elytra")) return Views + !(S.MaxDamage > 0 && S.Damage >= S.MaxDamage - 1);
	if (Name == TEXT("fishing_rod")) { const int32 Casts = MCItemModels::NameOf(MCHandItem(0).ItemId) != Name; const FStack& Rod = MCHandItem(Casts); const bool bThis = Hand >= 0 ? Hand == Casts : S.ItemId == Rod.ItemId && S.Count == Rod.Count && S.Damage == Rod.Damage && S.Ext == Rod.Ext; return Views + !(GMCHand.bFishing && bThis); }
	if (Name == TEXT("clock")) return Views + (GMCHand.bDaytime ? 0 : 65) + Marks(GMCHand.Clock(), 64); if (!Name.EndsWith(TEXT("compass"))) return Views;
	const UMCConnection* C = MCSound_Connection(); LostBy = Hand < 0 || !C ? 0 : C->JoinGamePlayerId + 3 + ((Hand == 0) == (GMCHud.MainArm != 0)); if (Name == TEXT("recovery_compass")) return Views + Marks(GMCHand.CompassTo(GMCHand.Recovery), 32); const bool bStone = S.Ext.bLodestone; return Views + (bStone ? 0 : 33) + Marks(GMCHand.CompassTo(bStone ? FMCHand::FTarget{ S.Ext.bLodestoneTarget, S.Ext.LodestoneDim, S.Ext.Lodestone } : GMCHand.Spawn), 32);
}
double MCFov_ModifyDeathOrFluid(double Fov, bool bDead, bool bInFluid, float Partial, double Scale) // the picture closes in on the dead, and a little under water
{
	if (bDead) { const double Since = FMath::Min(GMCHud.DeathTime + Partial, 20.0f); Fov /= 1 + Scale * 2 * Since / (Since + 500); } return bInFluid ? Fov * (1 - Scale / 7) : Fov;
}

// ------------------------------------------------------------ using
void FMCHand::StartUse(int32 Hand) { const FStack& S = MCHandItem(Hand); if (S.ItemId <= 0 || bUsing) return; bUsing = true; UseHand = Hand; UseItemId = S.ItemId; UseRemaining = UseTotal = FMCItemUse::OfSlot(S).UseTicks; }
void FMCHand::ConsumeSound() const
{
	const bool bDrinks = FMCItemUse::OfSlot(MCHandItem(UseHand)).Use == FMCItemUse::Drink; const FVector& P = GMCPlayer.Pos; auto Say = [&P](const TCHAR* What, float Volume, float Pitch) { MCSoundManager::OnServerSound(What, 7, P.X, P.Y, P.Z, Volume, Pitch, FMath::Rand()); };
	if (bDrinks) return Say(MCItemModels::NameOf(UseItemId) == TEXT("honey_bottle") ? TEXT("minecraft:item.honey_bottle.drink") : TEXT("minecraft:entity.generic.drink"), 0.5f, FMath::FRandRange(0.9f, 1.0f)); MCEntityTrails::OwnCrumbs(UseItemId, UseRemaining > 0 ? 5 : 16); Say(TEXT("minecraft:entity.generic.eat"), FMath::RandBool() ? 0.5f : 1, 1 + 0.2f * (FMath::FRand() - FMath::FRand()));
}
void FMCHand::CompleteUse()
{
	if (!bUsing) return; const FStack Held = MCHandItem(UseHand); const uint8 Use = FMCItemUse::OfSlot(Held).Use; const bool bDrinks = Use == FMCItemUse::Drink; if (Use == FMCItemUse::Spyglass) MCSoundManager::PlayPlayer(TEXT("item.spyglass.stop_using")); if (bDrinks || Use == FMCItemUse::Eat) { ConsumeSound(); MCAct_AfterUse(Held); }
	if (FMCGameplayData::Get().Item(UseItemId).Flags & FMCItemInfo::Food) { MCSoundManager::PlayPlayer(bDrinks ? TEXT("item.honey_bottle.drink") : TEXT("entity.generic.eat"), 1, 1 + 0.4f * (FMath::FRand() - FMath::FRand())); MCSoundManager::PlayPlayer(TEXT("entity.player.burp"), 0.5f, FMath::FRandRange(0.9f, 1.0f)); } StopUse();
}
void FMCHand::ActivateTotem()
{
	const int32 Id = MCItemModels::IdOf(TEXT("totem_of_undying")); Totem.Item = FStack(); Totem.Item.ItemId = Id; for (const int32 Hand : { 1, 0 }) if (MCHandItem(Hand).ItemId == Id) Totem.Item = MCHandItem(Hand); Totem.Ticks = 40; Totem.OffX = FMath::FRandRange(-1.0f, 1.0f); Totem.OffY = FMath::FRandRange(-1.0f, 1.0f);
}

// ------------------------------------------------------------ swinging and waiting
float FMCHand::AttackStrength(float Ahead) const { return (float)FMath::Clamp((AttackTicker + Ahead) * GMCPlayer.AttrAttackSpeed / 20.0, 0.0, 1.0); }
bool FMCHand::Swing(int32 Hand, int32 Type, int32 Ticks)
{
	const int32 Quick = FMath::Max(GMCPlayer.Haste, GMCPlayer.ConduitPower); Ticks += Quick >= 0 ? -1 - Quick : GMCPlayer.MiningFatigue >= 0 ? 2 + 2 * GMCPlayer.MiningFatigue : 0; if (SwingHand >= 0 && SwingTicks > 0 && SwingTicks <= SwingLasts / 2) return false;
	if (Hand != SwingHand || Type != SwingType || Ticks != SwingLasts) Swung = SwungWas = 0; SwingHand = SwingHandLast = Hand; SwingType = Type; SwingLasts = Ticks; SwingTicks = 0; ++SwingSerial; return true;
}
void FMCHand::Tick(float XRot, float YRot, bool bBusy)
{
	const bool bRuns = GMCPace.RunsNormally(); if (bRuns && Totem.Ticks > 0 && !--Totem.Ticks) Totem.Item = FStack(); SwungWas = Swung; if (SwingHand >= 0 && SwingLasts > 0) Swung = FMath::Min((float)SwingTicks / SwingLasts, 1.0f); if (SwingHand >= 0 && SwingTicks++ > SwingLasts) SwingHand = -1; if (SwingHand < 0) Swung = 0;
	++SwapTicker; ++AttackTicker; if (const int32 Id = MCHandItem(0).ItemId; Id != LastMain) { ResetAttackStrength(); LastMain = Id; }
	for (int32 I = 0; I < 2; ++I) // a hand with something else in it goes down, changes it there and comes up; the main hand as fast as it could strike
	{
		constexpr float Most = 0.4f; FHeld& H = Hands[I]; const FStack &Now = MCHandItem(I), &Was = H.Item; H.HighWas = H.High; const bool bSame = (Was.ItemId == Now.ItemId && Was.CustomName == Now.CustomName && Was.Ext == Now.Ext && Now.Count <= Was.Count) || !(FMCItemUse::Of(Now.ItemId).Flags & FMCItemUse::SwapAnimation); if (bSame) H.Item = Now;
		const float Ready = I ? 1 : (float)FMath::Cube(FMath::Clamp((SwapTicker + 1) * GMCPlayer.AttrAttackSpeed / 20.0, 0.0, 1.0)); H.High = bBusy ? FMath::Clamp(H.High - Most, 0.0f, 1.0f) : H.High + FMath::Clamp((bSame ? Ready : 0) - H.High, -Most, Most); if (H.High < 0.1f) H.Item = Now;
	}
	const FMCEnvironment& Env = FMCEnvironment::Get(); bDaytime = Env.LevelId() == TEXT("minecraft:overworld"); if (bRuns) { North.Pull(0.75f - YRot / 360, 0.8f); Lost[0].Pull(FMath::FRand(), 0.8f); } Sun.Pull(Env.Float(TEXT("sun_angle")) / 360, 0.9f); Lost[1].Pull(FMath::FRand(), 0.9f);
	if (!bFollows || FMath::Abs(YRot - LagY.Is) > 3600) { bFollows = true; LagX.Is = XRot; LagY.Is = YRot; } LagX.Follow(XRot); LagY.Follow(YRot);
}

// ------------------------------------------------------------ needles
void FMCHand::FNeedle::Pull(float To, float Keeps) { Speed = (Speed + Turned(To - At) * 0.1f) * Keeps; At = Round(At + Speed); }
float FMCHand::CompassTo(const FTarget& T) const
{
	const FVector Way = FVector(T.Pos) + FVector(0.5) - GMCPlayer.Pos; if (!T.bSet || T.Dim != Dim || Way.SizeSquared() < 1e-5) return Round(Lost[0].At + (int32)((uint32)LostBy * 1327217883u) / 2147483648.0f); const float Angle = (float)(FMath::Atan2(Way.Z, Way.X) / UE_DOUBLE_TWO_PI); return Round(Angle + (GMCPace.RunsNormally() ? North.At : 0.75f - GMCPlayer.YRot / 360)); // while time stands still it does not swing
}
