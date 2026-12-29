#include "Entity/MCMobStateB.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"

namespace
{
enum class EMob : uint8 { None, Bee, Parrot, Turtle, Panda, Bear, Goat, Frog, Tadpole, Axolotl, Armadillo };
EMob MobOf(const FString& Type)
{
	static const TMap<FString, EMob> All = { { TEXT("bee"), EMob::Bee }, { TEXT("parrot"), EMob::Parrot }, { TEXT("turtle"), EMob::Turtle }, { TEXT("panda"), EMob::Panda }, { TEXT("polar_bear"), EMob::Bear }, { TEXT("goat"), EMob::Goat }, { TEXT("frog"), EMob::Frog }, { TEXT("tadpole"), EMob::Tadpole }, { TEXT("axolotl"), EMob::Axolotl }, { TEXT("armadillo"), EMob::Armadillo } }; return All.FindRef(Type);
}
enum EAxolotl { Swims, Walks, WalksBelow, FloatsStill, LiesBelow, LiesOnLand, PlaysDead }; // the young ones play whole movements, the grown ones mix four shares
enum EArmadillo { RollsUp, Peeks, Unrolls };
}

bool FMCMobStateB::Handles(const FString& Type) { return MobOf(Type) != EMob::None; }
void FMCMobStateB::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	++Ticks; auto Int = [&R](int32 Key, int32 Otherwise = 0) { return MCMob_Int(R, Key, Otherwise); }; const bool bWalks = WalkSpeed > 1e-5f;
	switch (MobOf(Type))
	{
	case EMob::Bee: Flags = Int(MCKey::Bee::DATA_FLAGS_ID); T[0].By(Flags & 2 ? 0.2f : -0.24f); bGround = bOnGround && Moved.SizeSquared() < 1e-7; bA = MCMob_Long(R, MCKey::Bee::DATA_ANGER_END_TIME) > FMath::Max<int64>(0, FMCEnvironment::Get().GetGameTime()); break; // rolls over while it stings
	case EMob::Parrot: // T: how far the wings have beaten, how wide
		T[1].By(!bOnGround && !R.Vehicle ? 1.2f : -0.3f); if (!bOnGround) Beat = FMath::Max(Beat, 1.0f); Beat *= 0.9f; T[0].To(T[0].Now + 2 * Beat); bGround = bOnGround; bA = MCParrot_IsParty(R.Eid); Flags = Int(MCKey::TamableAnimal::DATA_FLAGS_ID); Variant = Int(MCKey::Parrot::DATA_VARIANT_ID); break;
	case EMob::Turtle: bGround = bOnGround && !MCEntity_Fluid(R).bInWater; bA = Int(MCKey::Turtle::LAYING_EGG) != 0; bB = Int(MCKey::Turtle::HAS_EGG) != 0; break;
	case EMob::Panda:
	{
		constexpr int32 Brown = 4, Weak = 5; const int32 Gene = FMath::Clamp(Int(MCKey::Panda::MAIN_GENE_ID), 0, 6); Variant = (Gene == Brown || Gene == Weak) && Gene != Int(MCKey::Panda::HIDDEN_GENE_ID) ? 0 : Gene; // these two show only when both genes are the same
		Flags = Int(MCKey::Panda::DATA_ID_FLAGS); T[0].By(Flags & 8 ? 0.15f : -0.19f); T[1].By(Flags & 16 ? 0.15f : -0.19f); Count = Flags & 4 ? Count + 1 : 0; State = Int(MCKey::Panda::SNEEZE_COUNTER); bA = Int(MCKey::Panda::UNHAPPY_COUNTER) > 0; bB = Int(MCKey::Panda::EAT_COUNTER) > 0; bGround = !R.Equip[0].IsEmpty(); break; // bGround: holds something
	}
	case EMob::Bear: T[0].By(Int(MCKey::PolarBear::DATA_STANDING_ID) ? 1 : -1, 0, 6); break;
	case EMob::Goat: for (const uint8 E : R.Events) if (E == 58 || E == 59) bGround = E == 58; Count = FMath::Clamp(Count + (bGround ? 1 : -2), 0, 20); bA = Int(MCKey::Goat::DATA_HAS_LEFT_HORN, 1) != 0; bB = Int(MCKey::Goat::DATA_HAS_RIGHT_HORN, 1) != 0; break; // bGround: lowers its head to ram
	case EMob::Frog: { const int32 Pose = Int(MCKey::Entity::DATA_POSE); bWet = MCEntity_Fluid(R).bInWater; Moves.Play(Pose == 6 ? 0 : Pose == 8 ? 1 : Pose == 9 ? 2 : -1, Ticks); MCMob_Run(Floats, bWet && !bWalks, Ticks); break; } // leaps, croaks, shoots out its tongue
	case EMob::Axolotl:
	{
		const bool bBaby = Int(MCKey::AgeableMob::DATA_BABY_ID) != 0, bDead = Int(MCKey::Axolotl::DATA_PLAYING_DEAD) != 0, bMoves = bWalks || R.Pitch != Pitch || R.Yaw != Yaw; Pitch = R.Pitch; Yaw = R.Yaw; bWet = MCEntity_Fluid(R).bInWater; Variant = Int(MCKey::Axolotl::DATA_VARIANT); T[3].By(bMoves ? 1 : -1, 0, 10);
		if (bBaby) Moves.Play(bDead ? PlaysDead : bMoves ? (bWet && !bOnGround ? Swims : !bWet && bOnGround ? Walks : WalksBelow) : !bWet ? LiesOnLand : bOnGround ? LiesBelow : FloatsStill, Ticks); else { T[0].By(bDead ? 1 : -1, 0, 10); T[1].By(!bDead && bWet ? 1 : -1, 0, 10); T[2].By(!bDead && !bWet && bOnGround ? 1 : -1, 0, 10); } break;
	}
	case EMob::Armadillo: // 0 walks about, 1 rolls up, 2 stays in its shell and peeks out when told to, 3 unrolls; Count: ticks since then
	{
		const int32 Now = Int(MCKey::Armadillo::ARMADILLO_STATE); Count = Now == State ? Count + 1 : 1; State = Now; bB |= R.Events.Contains((uint8)64); if (State != 2) Moves.Play(State == 1 ? RollsUp : State == 0 ? -1 : Unrolls, Ticks); else { if (bB) { Moves.Play(-1, Ticks); bB = false; } Moves.Play(Peeks, Count == 1 ? Ticks - 50 : Ticks); if (Count == 1) Moves.Clock[Peeks].Start = Ticks - 50; }
		bA = State == 1 ? Count > 5 : State == 2 || (State == 3 && Count < 26); break;
	}
	default: break;
	}
}
void FMCMobStateB::Extract(const FString& Type, float Partial, float, mcm::RenderState& S) const
{
	auto At = [&](int32 I) { return T[I].At(Partial); }; auto Share = [&](int32 I) { return mcm::Ease::inOutSine(At(I) / 10); };
	switch (MobOf(Type))
	{
	case EMob::Bee: S.rollAmount = At(0); S.hasStinger = !(Flags & 4); S.hasNectar = (Flags & 8) != 0; S.isOnGround = bGround; S.isAngry = bA; break;
	case EMob::Parrot: S.variant = Variant; S.flapAngle = (FMath::Sin(At(0)) + 1) * At(1); S.pose = bA ? 3 : Flags & 1 ? 2 : bGround ? 1 : 0; break; // dances, sits, stands, flies
	case EMob::Turtle: S.isOnLand = bGround; S.isLayingEgg = bA; S.hasEgg = bB && !S.isBaby; break;
	case EMob::Panda: S.variant = Variant; S.sitAmount = At(0); S.lieOnBackAmount = At(1); S.rollAmount = 0; S.rollTime = Count > 0 ? Count + Partial : 0; S.isSitting = (Flags & 8) != 0; S.isSneezing = (Flags & 2) != 0; S.sneezeTime = State; S.isUnhappy = bA; S.isEating = bB; S.isHoldingItem = bGround; S.isScared = Variant == 2 && FMCEnvironment::Get().ThunderLevel() > 0.9f; break; // the worried one hides from thunder
	case EMob::Bear: S.standScale = At(0) / 6; break;
	case EMob::Goat: S.hasLeftHorn = bA; S.hasRightHorn = bB; S.rammingXHeadRot = FMath::DegreesToRadians(Count / 20.0f * (S.isBaby ? 52.5f : 30)); break;
	case EMob::Frog: S.isSwimming = bWet; S.jumpAnimationState = Moves.Clock[0]; S.croakAnimationState = Moves.Clock[1]; S.tongueAnimationState = Moves.Clock[2]; S.swimIdleAnimationState = Floats; break;
	case EMob::Axolotl:
		S.variant = Variant; S.playingDeadFactor = Share(0); S.inWaterFactor = Share(1); S.onGroundFactor = Share(2); S.movingFactor = Share(3); S.swimAnimation = Moves.Clock[Swims]; S.walkAnimationState = Moves.Clock[Walks]; S.walkUnderWaterAnimationState = Moves.Clock[WalksBelow];
		S.idleUnderWaterAnimationState = Moves.Clock[FloatsStill]; S.idleUnderWaterOnGroundAnimationState = Moves.Clock[LiesBelow]; S.idleOnGroundAnimationState = Moves.Clock[LiesOnLand]; S.playDeadAnimationState = Moves.Clock[PlaysDead]; break;
	case EMob::Armadillo: S.isHidingInShell = bA; S.rollUpAnimationState = Moves.Clock[RollsUp]; S.peekAnimationState = Moves.Clock[Peeks]; S.rollOutAnimationState = Moves.Clock[Unrolls]; break;
	default: break;
	}
}
