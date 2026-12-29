// How creatures hold their arms: by what is in the hands, by what they are doing with it, and by what kind they are.
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntitySignals.h"
#include "Entity/MCMobTraits.h"
#include "Entity/MCSpearAnim.h"
#include "Net/MCTagStore.h"
#include "Player/MCActions.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"

namespace
{
enum EArm { Hangs, Holds, Blocks, DrawsBow, Throws, LoadsCrossbow, AimsCrossbow, LooksThrough, Blows, Brushes, Stabs }; bool NeedsBoth(int32 P) { return P == DrawsBow || P == LoadsCrossbow || P == AimsCrossbow; }
bool IsItem(const FMCEquipItem& I, const TCHAR* Name) { return !I.IsEmpty() && MCItemModels::NameOf(I.ItemId) == Name; } bool IsSpear(const FMCEquipItem& I) { return !I.IsEmpty() && MCSpear_Of(MCItemModels::NameOf(I.ItemId)); } bool IsWeapon(const FMCEquipItem& I) { return !I.IsEmpty() && FMCGameplayData::Get().Item(I.ItemId).Flags & FMCItemInfo::HasTool; }
int32 WhileUsed(int32 Item)
{
	switch (FMCItemUse::Of(Item).Use) { case FMCItemUse::Block: return Blocks; case FMCItemUse::Bow: return DrawsBow; case FMCItemUse::Spear: return Stabs; case FMCItemUse::Trident: return Throws; case FMCItemUse::Crossbow: return LoadsCrossbow; case FMCItemUse::Spyglass: return LooksThrough; case FMCItemUse::TootHorn: return Blows; case FMCItemUse::Brush: return Brushes; default: return Holds; }
}
}

int32 FMCLivingVisual::ArmOf(const mcm::RenderState& S, int32 Hand) const // of a player's hand
{
	const FMCEquipItem& I = Rec.Equip[Hand]; if (I.IsEmpty()) return Hangs; if (!bSwings && I.Charged > 0 && IsItem(I, TEXT("crossbow"))) return AimsCrossbow; if (S.isUsingItem && S.useItemHand == Hand && Used > 0) return WhileUsed(I.ItemId); return IsSpear(I) || (bSwings && SwingKind == mcm::SwingAnimationType::STAB && SwingHand == Hand) ? Stabs : Holds;
}

void FMCLivingVisual::ShowArms(float Pt, mcm::RenderState& S) const
{
	using namespace MCTrait; const int32 Does = Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS); const FMCEquipItem &Main = Rec.Equip[0], &Off = Rec.Equip[1]; const bool bUsesNow = (Does & 1) != 0; const float UsedFor = bUsesNow ? Used + Pt : 0; S.mainHandEmpty = S.rightHandEmpty = S.leftHandEmpty = true;
	if (Is(Dressed))
	{
		S.wornHeadAnimationPos = Rec.Vehicle && Rec.VehicleWalkPos >= 0 ? Rec.VehicleWalkPos : S.walkAnimationPos; S.isPassenger = Rec.Vehicle != 0; S.isVisuallySwimming = bSwims; if (!Is(Trader)) // the server tells the hand of a player only when it is the left one
		{
			S.mainArm = Is(Person) ? Int(MCKey::Avatar::DATA_PLAYER_MAIN_HAND, 1) != 0 : Is(Stand) || !(Int(MCKey::Mob::DATA_MOB_FLAGS_ID) & 2); S.mainHandEmpty = Main.IsEmpty(); S.rightHandEmpty = Rec.Equip[1 - S.mainArm].IsEmpty(); S.leftHandEmpty = Rec.Equip[S.mainArm].IsEmpty();
		}
	}
	auto Arm = [&S](int32 I) -> int32& { return I ? S.rightArmPose : S.leftArmPose; }; // 0: left, 1: right
	if (Is(Armed))
	{
		S.isUsingItem = bUsesNow; S.useItemHand = Does >> 1 & 1; S.ticksUsingItem = UsedFor; S.maxCrossbowChargeDuration = 25; S.ticksSinceKineticHitFeedback = MCEntitySignals::SinceSpearHit(Rec.Eid, Pt); S.speedValue = S.isFallFlying ? FMath::Max(1.0f, FMath::Cube((float)Rec.Delta.SizeSquared() / 0.2f)) : 1;
		for (int32 I = 0; I < 2; ++I) if (const FMCEquipItem& H = Is(OneWeapon) || I == S.mainArm ? Main : Off; !H.IsEmpty()) MCSpearAnim::ThirdPersonHandSway(I, MCSpear_Of(MCItemModels::NameOf(H.ItemId)), S, S.spearSway[I]);
	}
	if (Is(Person)) { const int32 P = ArmOf(S, 0); Arm(S.mainArm) = P; Arm(1 - S.mainArm) = !NeedsBoth(P) ? ArmOf(S, 1) : Off.IsEmpty() ? Hangs : Holds; }
	else if (Is(Armed) && !Is(Stand))
	{
		for (int32 Hand = 0; Hand < 2; ++Hand) Arm(Hand ? 1 - S.mainArm : S.mainArm) = IsSpear(Rec.Equip[Hand]) || (bSwings && SwingKind == mcm::SwingAnimationType::STAB && SwingHand == Hand) ? Stabs : Hangs;
		if (Is(Archer)) { S.isHoldingBow = IsItem(Main, TEXT("bow")); if (S.isAggressive && S.isHoldingBow) Arm(S.mainArm) = DrawsBow; } else if (Type == TEXT("drowned") && S.isAggressive && IsItem(Main, TEXT("trident"))) Arm(S.mainArm) = Throws;
		else if (Type.StartsWith(TEXT("piglin")))
		{
			enum { Strikes, Aims, Loads, Admires, Dances, Rests }; const bool bFights = S.isAggressive && IsWeapon(Main); S.isBrute = Type == TEXT("piglin_brute"); S.maxCrossbowChageDuration = 25; if (S.isBrute) S.armPose = bFights ? Strikes : Rests;
			else S.armPose = Int(MCKey::Piglin::DATA_IS_DANCING) ? Dances : !Off.IsEmpty() && GMCTags.Has(TEXT("minecraft:item"), TEXT("minecraft:piglin_loved"), Off.ItemId) ? Admires : bFights ? Strikes : Int(MCKey::Piglin::DATA_IS_CHARGING_CROSSBOW) ? Loads : IsItem(Main, TEXT("crossbow")) && Main.Charged > 0 ? Aims : Rests;
		}
	}
	else if (Is(Raider))
	{
		enum { Folded, Strikes, Casts, Shoots, Aims, Loads, Cheers, Rests }; const TCHAR First = Type[0]; const bool bCheers = (First == 'v' || First == 'e') && Int(MCKey::Raider::IS_CELEBRATING), bFights = S.isAggressive; S.ticksUsingItem = UsedFor; S.isCastingSpell = (First == 'e' || First == 'i') && Int(MCKey::SpellcasterIllager::DATA_SPELL_CASTING_ID) > 0;
		if (First == 'p') S.armPose = Int(MCKey::Pillager::IS_CHARGING_CROSSBOW) ? Loads : IsItem(Main, TEXT("crossbow")) || IsItem(Off, TEXT("crossbow")) ? Aims : bFights ? Strikes : Rests; else S.armPose = S.isCastingSpell ? Casts : bFights && First != 'e' ? (First == 'v' ? Strikes : Shoots) : bCheers ? Cheers : Folded; // pillager, vindicator, evoker, illusioner
		S.maxCrossbowChargeDuration = First == 'p' && S.armPose == Loads ? 25 : 0;
	}
}
