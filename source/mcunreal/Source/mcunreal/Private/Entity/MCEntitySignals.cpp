#include "Entity/MCEntitySignals.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityTrails.h"
#include "Entity/MCEyeHeight.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCParticles.h"
using namespace MCDice;

namespace
{
using V3 = FVector;
struct FWho // whose moment it is
{
	UMCConnection& C; FMCEntityRecord& E; bool bMe; FString Type; V3 P, V; float W, H, Eye;
	int32 Int(int32 Key, int32 Def = 0) const { const FMCMetaValue* X = E.Metadata.Find(Key); return X ? X->IntVal : Def; }
	V3 Near(float Wide) const { return P + V3(Swing(W * Wide), Range(0, H), Swing(W * Wide)); } // Wide 0.5: within its box
	int32 Thrown() const { const FMCMetaValue* X = E.Metadata.Find(8); return X && X->SerializerId == 7 && X->Stack() ? X->Item->ItemId : 0; } // the item a snowball or a rocket is made of
};
TSet<FString> Words(const TCHAR* List) { TArray<FString> W; FString(List).ParseIntoArray(W, TEXT(" ")); return TSet<FString>(W); }
void Put(const TCHAR* Kind, const V3& P, const V3& V = V3::ZeroVector) { MCParticles::Add(FMCMoteSpec(Kind), P, V); }
V3 Bells(float S) { return V3(Bell(), Bell(), Bell()) * S; }
void Items(const FWho& W, int32 ItemId, int32 N, TFunctionRef<V3()> V) { if (ItemId <= 0) return; FMCMoteSpec S(TEXT("item")); S.ItemId = ItemId; while (N-- > 0) MCParticles::Add(S, W.P, V()); }
void Crumbled(const FWho& W, const TCHAR* Block, int32 N) { FMCMoteSpec S(TEXT("block")); static TMap<FString, int32> Known; int32* K = Known.Find(Block); if (!K) K = &Known.Add(Block, GMCBlockRegistry.States.IndexOfByPredicate([&](const FMCBlockState& X) { return X.Name == Block; })); if (*K < 0) return; S.State = *K; while (N-- > 0) MCParticles::Add(S, W.P); }
void Poof(const FWho& W) { for (int32 I = 0; I < 20; ++I) { const V3 V = Bells(0.02f); Put(TEXT("poof"), W.Near(1) - V * 10, V); } }

// Feelings: something rises around it.
struct FFeeling { uint8 Signal; const TCHAR* Kind; int32 Count; float Up, Speed; const TCHAR* Who; };
const FFeeling Feelings[] = {
	{ 12, TEXT("heart"), 5, 1, 0.02f, TEXT("villager") }, { 13, TEXT("angry_villager"), 5, 1, 0.02f, TEXT("villager") }, { 14, TEXT("happy_villager"), 5, 1, 0.02f, TEXT("villager") }, { 42, TEXT("splash"), 5, 1, 0.02f, TEXT("villager") }, { 18, TEXT("heart"), 3, 0.5f, 0.02f, TEXT("allay") }, { 38, TEXT("happy_villager"), 7, 0.2f, 0.01f, TEXT("dolphin") },
	{ 41, TEXT("heart"), 7, 0.5f, 0.02f, TEXT("ocelot") }, { 40, TEXT("smoke"), 7, 0.5f, 0.02f, TEXT("ocelot") }, { 7, TEXT("heart"), 7, 0.5f, 0.02f, TEXT("wolf cat parrot horse donkey mule skeleton_horse zombie_horse llama trader_llama camel") }, { 6, TEXT("smoke"), 7, 0.5f, 0.02f, TEXT("wolf cat parrot horse donkey mule skeleton_horse zombie_horse llama trader_llama camel") },
	{ 18, TEXT("heart"), 7, 0.5f, 0.02f, TEXT("cow mooshroom sheep pig chicken wolf cat parrot ocelot rabbit fox goat armadillo hoglin horse donkey mule skeleton_horse zombie_horse llama trader_llama camel panda polar_bear strider frog axolotl happy_ghast") } };
bool Feels(const FWho& W, uint8 Signal)
{
	static const TArray<TSet<FString>> Who = [] { TArray<TSet<FString>> A; for (const FFeeling& F : Feelings) A.Add(Words(F.Who)); return A; }();
	for (int32 I = 0; I < UE_ARRAY_COUNT(Feelings); ++I) if (const FFeeling& F = Feelings[I]; F.Signal == Signal && Who[I].Contains(W.Type)) { for (int32 N = F.Count; N > 0; --N) Put(F.Kind, W.Near(1) + V3(0, F.Up, 0), Bells(F.Speed)); return true; } return false;
}

TMap<int32, int64> SpearHits;
void SpearHit(const FWho& W)
{
	const int64 Now = FMCEnvironment::Get().GetGameTime(); int64* Last = SpearHits.Find(W.E.Eid); if (Last && Now - *Last <= 10 && Now >= *Last) return; SpearHits.Add(W.E.Eid, Now); const int32 Item = W.bMe ? (GMCHand.bUsing ? GMCHand.UseItemId : 0) : W.E.Equip[0].ItemId;
	if (Item > 0 && (FMCItemUse::Of(Item).Flags & FMCItemUse::Kinetic)) MCSoundManager::Play(MCItemModels::NameOf(Item) == TEXT("wooden_spear") ? TEXT("item.spear_wood.hit") : TEXT("item.spear.hit"), MCSoundManager::SourceOf(W.Type), W.P, 1, 1);
}
void Reeled(const FWho& W) // someone fishes and I hang on the hook
{
	if (W.Int(MCKey::FishingHook::DATA_HOOKED_ENTITY) - 1 != W.C.JoinGamePlayerId) return; const bool bMine = W.E.ObjectData == W.C.JoinGamePlayerId; const FMCEntityRecord* Angler = bMine ? nullptr : W.C.EntityStore.Find(W.E.ObjectData); if (bMine || Angler) GMCPlayer.Delta += ((bMine ? GMCPlayer.Pos : Angler->Pos) - W.E.Pos) * 0.1;
}
void Roar(const FWho& W) // a ravager blows everything around it away
{
	const V3 Mid = W.P + V3(0, W.H / 2, 0); for (int32 I = 0; I < 40; ++I) Put(TEXT("poof"), Mid, Bells(0.2f)); const V3 Reach(W.W / 2 + 4, W.H / 2 + 4, W.W / 2 + 4); if (GMCPlayer.bDead || !GMCPlayer.Bounds().Intersect(FBox3d(Mid - Reach, Mid + Reach))) return;
	const V3 Away = (GMCPlayer.Pos - W.P) * V3(1, 0, 1); GMCPlayer.Delta += Away * 4 / FMath::Max(Away.SizeSquared(), 0.001) + V3(0, 0.2, 0);
}
void Seen(const FWho& W, uint8 Signal)
{
	const bool bSnowball = W.Type == TEXT("snowball") || W.Type == TEXT("ice_ball"), bEgg = W.Type == TEXT("egg"); if (Feels(W, Signal)) return;
	switch (Signal)
	{
	case 0: if (const int32 Tip = W.Int(MCKey::Arrow::ID_EFFECT_COLOR, -1); W.Type == TEXT("arrow") && Tip != -1 && Tip) { FMCMoteSpec S(TEXT("entity_effect")); S.Color = Tip | 255 << 24; for (int32 I = 0; I < 20; ++I) MCParticles::Add(S, W.Near(0.5f)); } break;
	case 1: if (W.Type == TEXT("rabbit")) { FMCMoteSpec S(TEXT("block")); S.State = MCMoteWorld::State(W.P - V3(0, 0.2, 0)); if (!MCMoteWorld::Unseen(S.State)) MCParticles::Add(S, W.P + V3(Swing(W.W / 2), 0.1, Swing(W.W / 2)), V3(-4 * W.V.X, 1.5, -4 * W.V.Z)); } break;
	case 2: if (W.E.IsLiving() || W.bMe) SpearHit(W); break;
	case 3: if (bSnowball || bEgg) Items(W, W.Thrown() ? W.Thrown() : MCItemModels::IdOf(bEgg ? TEXT("egg") : *W.Type), 8, [&] { return bEgg ? Swing3(0.04f) : V3::ZeroVector; }); break;
	case 15: if (W.Type == TEXT("witch")) for (int32 N = Int(10, 44); N > 0; --N) Put(TEXT("witch"), W.P + V3(0, W.H + 0.5, 0) + Bells(0.13f)); break;
	case 17: if (W.Type == TEXT("firework_rocket")) { const FMCMetaValue* X = W.E.Metadata.Find(8); MCParticles::Firework(W.P, W.V, X && X->Item && X->Item->Fireworks ? *X->Item->Fireworks : TArray<FMCFireworkExplosion>()); } break;
	case 31: if (W.Type == TEXT("fishing_bobber")) Reeled(W); break;
	case 35: { static const FMCMoteSpec Totem(TEXT("totem_of_undying")); MCParticles::Emitter(W.E.Eid, Totem, 30); break; }
	case 45: // a fox chews
		if (W.Type == TEXT("fox")) { const FQuat Look = FQuat(FVector::YAxisVector, -FMath::DegreesToRadians(W.E.GetRenderYaw())) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(W.E.GetRenderPitch())); FWho Snout = W; Snout.P += Look.RotateVector(V3(0, 0, 0.5)) * V3(1, 0, 1); Items(Snout, W.E.Equip[0].ItemId, 8, [&] { return Look.RotateVector(V3(Swing(0.05f), Range(0.1f, 0.2f), 0)) + V3(0, 0.05, 0); }); } break;
	case 46: for (int32 I = 0; I < 128; ++I) Put(TEXT("portal"), FMath::Lerp(W.P, W.bMe ? W.P : W.E.Pos, I / 127.0) + V3(Swing(W.W), Unit() * W.H, Swing(W.W)), Swing3(0.1f)); break; // it teleported
	case 53: Crumbled(W, TEXT("honey_block"), 5); break;
	case 54: Crumbled(W, TEXT("honey_block"), 10); break;
	case 55: Swap(W.E.Equip[0], W.E.Equip[1]); break; // changes hands
	case 20: if (W.bMe || W.Type == TEXT("armor_stand") || !W.E.IsLiving()) break; Poof(W); break;
	case 60: Poof(W); break;
	case 67: for (int32 I = 0; I < 8; ++I) Put(TEXT("bubble"), W.P + V3(Peak(1), W.Eye + Peak(1), Peak(1)), W.V); break; // it drowns
	case 69: if (W.Type == TEXT("ravager")) Roar(W); break;
	case 22: case 23: if (W.bMe) GMCHud.bReducedDebug = Signal == 22; break;
	default: break;
	}
}
void Heard(const FWho& W, uint8 Signal) // the server itself sends most sounds; these few it leaves to us
{
	auto Say = [&](const TCHAR* Name, float Volume = 1, float Pitch = 1, float Up = 0) { MCSoundManager::Play(Name, MCSoundManager::SourceOf(W.Type), W.P + V3(0, Up, 0), Volume, Pitch); };
	switch (Signal)
	{
	case 3: if (W.bMe) Say(TEXT("entity.player.death"), 1, 1 + Peak(0.2f)); break;
	case 4: if (W.Type == TEXT("evoker_fangs")) Say(TEXT("entity.evoker_fangs.attack"), 1, Range(0.85f, 1.05f)); break;
	case 16: if (W.Type == TEXT("zombie_villager")) Say(TEXT("entity.zombie_villager.cure"), Range(1, 2), Range(0.3f, 1), W.Eye); break;
	case 32: if (W.Type == TEXT("armor_stand")) Say(TEXT("entity.armor_stand.hit"), 0.3f); break;
	case 35: Say(TEXT("item.totem.use")); break;
	case 64: if (W.Type == TEXT("armadillo")) Say(TEXT("entity.armadillo.peek")); break;
	default: break;
	}
}
int32 BrokenSlot(uint8 Signal) { switch (Signal) { case 47: return 0; case 48: return 1; case 49: return 5; case 50: return 4; case 51: return 3; case 52: return 2; case 65: return 6; case 68: return 7; default: return -1; } } // main hand, off hand, helmet to boots, body, saddle
}

void MCEntitySignals::Happen(UMCConnection& C, int32 Eid, uint8 Signal)
{
	const bool bMe = Eid == C.JoinGamePlayerId; FMCEntityRecord* E = bMe ? &C.Self : C.EntityStore.Find(Eid); V3 At, Speed; bool bSilent = false; if (!E || !MCSound_Entity(Eid, At, Speed, bSilent)) return; const FString Type = bMe ? FString(TEXT("player")) : MCSound_Type(E->TypeName);
	if (Signal == 21 && Type.EndsWith(TEXT("guardian"))) { MCSoundLoops::GuardianAttack(Eid); return; } if (Signal == 63 && Type == TEXT("sniffer")) { MCSoundLoops::SnifferDig(Eid); return; }
	const FVector2f Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + Type); FWho W{ C, *E, bMe, Type, bMe ? GMCPlayer.Pos : E->GetRenderPos(), bMe ? GMCPlayer.Delta : E->Delta, Size.X, Size.Y, bMe ? (float)GMCPlayer.CamEye : MCEntity_TypeEyeHeight(Type) };
	if (const int32 Slot = BrokenSlot(Signal); Slot >= 0)
	{
		const int32 Item = bMe && Slot < 2 ? MCHandItem(Slot).ItemId : E->Equip[Slot].ItemId; MCEntityTrails::Crumbs(W.P, W.Eye, bMe ? GMCPlayer.YRot : E->GetRenderYaw(), bMe ? GMCPlayer.XRot : E->GetRenderPitch(), Item, 5); if (bSilent) return;
		MCSoundManager::Play(Slot < 2 && FMCItemUse::Of(Item).Use == FMCItemUse::Block ? TEXT("item.shield.break") : Slot == 6 && Type == TEXT("wolf") ? TEXT("item.wolf_armor.break") : TEXT("entity.item.break"), MCSoundManager::SourceOf(Type), W.P, 0.8f, Range(0.8f, 1.2f)); return;
	}
	Seen(W, Signal); if (!bSilent) Heard(W, Signal);
}
float MCEntitySignals::SinceSpearHit(int32 Eid, float Partial) { const int64* Last = SpearHits.Find(Eid); return Last ? (float)(FMCEnvironment::Get().GetGameTime() - *Last) + Partial : 0; }
