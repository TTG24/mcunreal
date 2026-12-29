#include "Entity/MCBodyPose.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCHumanoidGear.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/Motes/MCMote.h"

namespace
{
struct FStand { const FString& Type; const mcm::RenderState& S; const FMCEntityRecord& R; FMCPose& P; bool bWet; int32 Int(int32 Key) const { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : 0; } };
using FStance = void (*)(const FStand&);
float Bent(float V) { return FMath::Pow(FMath::Clamp(V, 0.0f, 1.0f), 4); }

bool Trembles(const FStand& W) // from cold, or because it is about to become something else
{
	static const TSet<FString> Hardy = { TEXT("skeleton"), TEXT("stray"), TEXT("wither_skeleton"), TEXT("bogged"), TEXT("parched") }; if (W.Type == TEXT("skeleton")) return W.Int(MCKey::Skeleton::DATA_STRAY_CONVERSION_ID) != 0;
	if (W.Int(MCKey::Entity::DATA_TICKS_FROZEN) >= 140) return true; if (Hardy.Contains(W.Type)) return false; auto Rots = [&](int32 Immune) { return !W.Int(Immune) && !(W.Int(MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) && FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/piglins_zombify")) != 0; };
	static const TMap<FString, int32> Kinds = { { TEXT("zombie"), 1 }, { TEXT("husk"), 1 }, { TEXT("drowned"), 1 }, { TEXT("frostbite"), 1 }, { TEXT("zombie_villager"), 2 }, { TEXT("piglin"), 3 }, { TEXT("piglin_brute"), 3 }, { TEXT("hoglin"), 4 }, { TEXT("zoglin"), 4 }, { TEXT("strider"), 5 } };
	switch (Kinds.FindRef(W.Type)) { case 1: return W.Int(MCKey::Zombie::DATA_DROWNED_CONVERSION_ID) || W.Int(MCKey::Zombie::DATA_FROSTBITE_CONVERSION_ID); case 2: return W.Int(MCKey::ZombieVillager::DATA_CONVERTING_ID) != 0; case 3: return Rots(MCKey::AbstractPiglin::DATA_IMMUNE_TO_ZOMBIFICATION); case 4: return Rots(MCKey::Hoglin::DATA_IMMUNE_TO_ZOMBIFICATION); case 5: return W.S.isSuffocating; default: return false; }
}
void Upright(const FStand& W, float Extra = 0) // turned with its body; dying, spinning, asleep or on its head it is something else
{
	static const TSet<FString> OnBack = { TEXT("spider"), TEXT("cave_spider"), TEXT("silverfish"), TEXT("endermite") }; const float Over = OnBack.Contains(W.Type) ? 180 : 90, Yaw = W.S.bodyRot + Extra + (Trembles(W) ? FMath::Cos(FMath::FloorToFloat(W.S.ageInTicks) * 3.25f) * 0.4f * UE_PI : 0); const bool bAsleep = W.S.pose == 2;
	if (!bAsleep) W.P.Deg(YP, 180 - Yaw); if (W.S.deathTime > 0) { W.P.Deg(ZP, Over * FMath::Min(FMath::Sqrt(FMath::Max(W.S.deathTime - 1, 0.0f) * 0.08f), 1.0f)); return; }
	if (W.S.isAutoSpinAttack) { W.P.Deg(XP, -90 - W.S.xRot); W.P.Deg(YP, -75 * W.S.ageInTicks); return; }
	if (bAsleep) { static const float Bed[] = { 270, 90, 0, 180 }; const int32 D = W.S.bedOrientation; W.P.Deg(YP, D >= 2 && D < 6 ? Bed[D - 2] : Yaw); W.P.Deg(ZP, Over); W.P.Deg(YP, 270); return; }
	if (W.S.isUpsideDown) { W.P.Translate(0, (MCEntity_Box(W.R).Y + 0.1f) / W.S.scale, 0); W.P.Deg(ZP, 180); }
}

// ---- stances of single kinds ----
void Player(const FStand& W)
{
	Upright(W); const mcm::RenderState& S = W.S; if (S.isFallFlying) { if (!S.isAutoSpinAttack) W.P.Deg(XP, FMath::Min(FMath::Square(S.fallFlyingTimeInTicks / 10), 1.0f) * (-90 - S.xRot)); if (S.shouldApplyFlyingYRot) W.P.Rot(YP, S.flyingYRot); return; }
	if (S.swimAmount > 0) { W.P.Deg(XP, S.swimAmount * (W.bWet ? -90 - S.xRot : -90)); if (S.isVisuallySwimming) W.P.Translate(0, -1, 0.3); }
}
void Fish(const FStand& W, float Far, float Fast, double Up, double Back) { Upright(W); W.P.Deg(YP, 4.3f * Far * FMath::Sin(0.6f * Fast * W.S.ageInTicks)); if (!W.bWet) { W.P.Translate(Up, 0.1, Back); W.P.Deg(ZP, 90); } } // on land it lies on its side
void Squid(const FStand& W) { const double H = W.S.isBaby ? 0.25 : 0.5; W.P.Translate(0, H, 0); W.P.Deg(YP, 180 - W.S.bodyRot); W.P.Deg(XP, W.S.xBodyRot); W.P.Deg(YP, W.S.zBodyRot); W.P.Translate(0, W.S.isBaby ? -0.6 : -1.2, 0); }
void ArmorStand(const FStand& W) { W.P.Deg(YP, 180 - W.S.bodyRot); if (W.S.wiggle < 5) W.P.Deg(YP, 3 * FMath::Sin(W.S.wiggle * UE_PI / 1.5f)); }
void Cat(const FStand& W) { Upright(W); const float T = W.S.lieDownAmount; if (T <= 0) return; W.P.Translate(0.4 * T, 0.15 * T, 0.1 * T); W.P.Deg(ZP, 90 * T); if (W.S.isLyingOnTopOfSleepingPlayer) W.P.Translate(0.15 * T, 0, 0); }
void Drowned(const FStand& W) { Upright(W); if (W.S.swimAmount <= 0) return; const double Middle = MCEntity_Box(W.R).Y / 2 / W.S.scale; W.P.Translate(0, Middle, 0); W.P.Deg(XP, W.S.swimAmount * (-10 - W.S.xRot)); W.P.Translate(0, -Middle, 0); }
void Panda(const FStand& W)
{
	Upright(W); const mcm::RenderState& S = W.S; if (S.rollTime > 0 && S.rollTime < 32) // a somersault in four quarter turns of eight ticks, resting one tick after each
	{
		const float High = S.isBaby ? 0.3f : 0.8f, At[] = { 0, High + 0.2f, 2 * High, High, 0 }; const int32 Q = (int32)(S.rollTime / 8); const float T = FMath::Min(S.rollTime - Q * 8, 7.0f) / 7; W.P.Translate(0, FMath::Lerp(At[Q], At[Q + 1], T), 0); W.P.Deg(XP, -90 * (Q + T));
	}
	if (S.sitAmount > 0) { W.P.Translate(0, 0.8 * S.sitAmount, 0); W.P.Deg(XP, S.xRot + 90 * S.sitAmount); W.P.Translate(0, -S.sitAmount, 0); if (S.isScared) { W.P.Deg(YP, FMath::Cos(S.ageInTicks * 1.25f) * 0.05f * UE_PI); if (S.isBaby) W.P.Translate(0, 0.8, 0.55); } }
	if (S.lieOnBackAmount > 0) { W.P.Translate(0, (S.isBaby ? 0.5 : 1.3) * S.lieOnBackAmount, 0); W.P.Deg(XP, S.xRot + 180 * S.lieOnBackAmount); }
}
void Shulker(const FStand& W) // sits on any side of a block
{
	static const FVector2f Side[] = { { 0, 0 }, { 180, 0 }, { 90, 0 }, { 90, 180 }, { 90, -90 }, { 90, 90 } }; const FVector2f A = Side[FMath::Clamp(W.S.attachFace, 0, 5)]; Upright(W, 180); W.P.Translate(0, 0.5, 0); if (A.X) W.P.Deg(XP, A.X); if (A.Y) W.P.Deg(ZP, A.Y); W.P.Translate(0, -0.5, 0);
}
void Dragon(const FStand& W) { W.P.Deg(YP, -W.S.getHistoricalPos(7).YRot); W.P.Deg(XP, 10 * (float)(W.S.getHistoricalPos(5).Y - W.S.getHistoricalPos(10).Y)); W.P.Translate(0, 0, 1); }

const TMap<FString, FStance> Stances = { { TEXT("player"), Player }, { TEXT("mannequin"), Player }, { TEXT("squid"), Squid }, { TEXT("glow_squid"), Squid }, { TEXT("armor_stand"), ArmorStand }, { TEXT("cat"), Cat }, { TEXT("drowned"), Drowned }, { TEXT("panda"), Panda }, { TEXT("shulker"), Shulker }, { TEXT("ender_dragon"), Dragon },
	{ TEXT("cod"), [](const FStand& W) { Fish(W, 1, 1, 0.1, -0.1); } }, { TEXT("tropical_fish"), [](const FStand& W) { Fish(W, 1, 1, 0.2, 0); } }, { TEXT("salmon"), [](const FStand& W) { Fish(W, W.bWet ? 1 : 1.3f, W.bWet ? 1 : 1.7f, 0.2, 0); } }, { TEXT("pufferfish"), [](const FStand& W) { W.P.Translate(0, 0.08 * FMath::Cos(W.S.ageInTicks * 0.05f), 0); Upright(W); } },
	{ TEXT("fox"), [](const FStand& W) { Upright(W); if (W.S.isPouncing || W.S.isFaceplanted) W.P.Deg(XP, -W.S.xRot); } }, { TEXT("phantom"), [](const FStand& W) { Upright(W); W.P.Deg(XP, W.S.xRot); } }, { TEXT("iron_golem"), [](const FStand& W) { Upright(W); if (W.S.walkAnimationSpeed >= 0.01f) W.P.Deg(ZP, 6.5f * mcm::Mth::triangleWave(W.S.walkAnimationPos + 6, 13)); } } };

// ---- how large ----
void Blob(const FStand& W, bool bSquashes) { const float Flat = 1 + (bSquashes ? W.S.squish / (W.S.size * 0.5f + 1) : 0); W.P.Scale(W.S.size / Flat, W.S.size * Flat, W.S.size / Flat); } // flatter and wider, or higher and thinner
void Skinned(const FStand& W) { W.P.Scale(0.999, 0.999, 0.999); W.P.Translate(0, 0.001, 0); } // a hair smaller: its outer skin is drawn over it
const TMap<FString, FStance> Builds = {
	{ TEXT("creeper"), [](const FStand& W) { const float T = W.S.swelling, Wobble = 1 + FMath::Sin(T * 100) * T * 0.01f, Wide = (1 + 0.4f * Bent(T)) * Wobble; W.P.Scale(Wide, (1 + 0.1f * Bent(T)) / Wobble, Wide); } }, { TEXT("slime"), [](const FStand& W) { Skinned(W); Blob(W, true); } }, { TEXT("magma_cube"), [](const FStand& W) { Blob(W, true); } },
	{ TEXT("sulfur_cube"), [](const FStand& W) { Skinned(W); Blob(W, W.R.Equip[6].IsEmpty() || MCGear_IsSkull(W.R.Equip[6])); if (const float Fuse = W.S.fuseRemainingTicks; Fuse > 0 && Fuse < 10) { const float K = 1 + 0.3f * Bent(1 - Fuse / 10); W.P.Scale(K, K, K); } const double K = W.S.isBaby ? 1 : 0.5; W.P.Scale(K, K, K); W.P.Translate(0, (W.S.isBaby ? 1.24 : 0.98) - (W.S.isInvisible ? 0 : 0.0625), 0); } },
	{ TEXT("wither"), [](const FStand& W) { const double K = 2 - FMath::Max(W.S.invulnerableTicks, 0.0f) / 440; W.P.Scale(K, K, K); } }, { TEXT("phantom"), [](const FStand& W) { const double K = 1 + 0.15 * W.S.size; W.P.Scale(K, K, K); W.P.Translate(0, 1.3125, 0.1875); } }, { TEXT("player"), [](const FStand& W) { W.P.Scale(0.9375, 0.9375, 0.9375); } }, { TEXT("mannequin"), [](const FStand& W) { W.P.Scale(0.9375, 0.9375, 0.9375); } } };

const FMCBlockState* BedOf(const FMCEntityRecord& R, FIntVector& At, uint32& State)
{
	const FMCMetaValue* V = R.Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID); const UMCConnection* C = MCSound_Connection(); if (!V || !V->IntVal || !C) return nullptr; FMCReader::UnpackBlockPos(V->LongVal, At.X, At.Y, At.Z); State = C->GetBlockStateAt(At.X, At.Y, At.Z); const FMCBlockState* B = GMCBlockRegistry.GetState(State); return B && B->Name.EndsWith(TEXT("_bed")) ? B : nullptr;
}
int32 SideOf(const FString& Name) { return Name == TEXT("north") ? 2 : Name == TEXT("south") ? 3 : Name == TEXT("west") ? 4 : Name == TEXT("east") ? 5 : 0; }
FIntVector Step(int32 Side) { return Side == 2 ? FIntVector(0, 0, -1) : Side == 3 ? FIntVector(0, 0, 1) : Side == 4 ? FIntVector(-1, 0, 0) : Side == 5 ? FIntVector(1, 0, 0) : FIntVector(0); }
}

void MCBody_Pose(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R, FMCPose& P)
{
	const FStand W{ Type, S, R, P, MCEntity_Fluid(R).bInWater }; const bool bDragon = Type == TEXT("ender_dragon"); // the dragon has no size of its own and never sleeps
	if (!bDragon) { if (S.pose == 2 && S.bedOrientation >= 2) { const FVector To = FVector(Step(S.bedOrientation)) * (0.1 - S.eyeHeight); P.Translate(To.X, 0, To.Z); } P.Scale(S.scale, S.scale, S.scale); } // the head lies on the pillow
	if (const FStance* F = Stances.Find(Type)) (*F)(W); else Upright(W); P.Scale(-1, -1, 1); if (const FStance* F = Builds.Find(Type)) (*F)(W); P.Translate(0, -1.501, 0); // models stand on their head, a block and a half up
}
FVector MCBody_Offset(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord&)
{
	if (Type == TEXT("shulker")) return FVector(S.offsetX, S.offsetY, S.offsetZ); if (Type == TEXT("enderman")) return S.isCreepy ? FVector(MCDice::Bell(), 0, MCDice::Bell()) * 0.02 * S.scale : FVector::ZeroVector; return (Type == TEXT("player") || Type == TEXT("mannequin")) && S.isCrouching ? FVector(0, -S.scale / 8, 0) : FVector::ZeroVector;
}
bool MCBody_IsUpsideDown(const FString& Type, const FMCEntityRecord& R)
{
	FString Name; if (Type == TEXT("player")) { if (const FMCTabList::FEntry* E = GMCHud.Tab.Known(R.Uuid)) Name = E->Name; } else if (const FMCMetaValue* V = R.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); V && V->Rich) Name = MCTextString(*V->Rich); return Name == TEXT("Dinnerbone") || Name == TEXT("Grumm");
}
int32 MCBody_BedOrientation(const FMCEntityRecord& R) { FIntVector At; uint32 State; const FMCBlockState* B = BedOf(R, At, State); return B ? SideOf(B->Props.FindRef(TEXT("facing"))) : 0; }
bool MCBody_BedPosition(const FMCEntityRecord& R, FVector& Out)
{
	FIntVector At; uint32 State; const FMCBlockState* B = BedOf(R, At, State); if (!B) return false;
	if (B->Name == TEXT("straw_bed") && B->Props.FindRef(TEXT("part")) == TEXT("head")) // its height stands in the foot part
	{
		const FIntVector Q = At - Step(SideOf(B->Props.FindRef(TEXT("facing")))); State = MCSound_Connection()->GetBlockStateAt(Q.X, Q.Y, Q.Z); const FMCBlockState* Foot = GMCBlockRegistry.GetState(State); if (!Foot || Foot->Name != B->Name || Foot->Props.FindRef(TEXT("part")) != TEXT("foot")) return false;
	}
	const FMCVoxelShape& V = FMCPhysicsData::Get().Outline(State); if (V.IsEmpty()) return false; Out = FVector(At) + FVector(0.5, V.C[1].Last() + 0.125, 0.5); return true;
}
