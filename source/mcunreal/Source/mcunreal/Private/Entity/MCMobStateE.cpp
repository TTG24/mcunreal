#include "Entity/MCMobStateE.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "World/MCEnvironment.h"

bool FMCMobStateE::Handles(const FString& Type)
{
	return Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned") || Type == TEXT("zombie_villager") || Type == TEXT("zombified_piglin")
		|| Type == TEXT("piglin") || Type == TEXT("piglin_brute") || Type == TEXT("hoglin") || Type == TEXT("zoglin") || Type == TEXT("skeleton")
		|| Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("bogged") || Type == TEXT("parched") || Type == TEXT("creeper")
		|| Type == TEXT("spider") || Type == TEXT("cave_spider") || Type == TEXT("silverfish") || Type == TEXT("endermite") || Type == TEXT("enderman");
}

void FMCMobStateE::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	(void)bOnGround; (void)Moved; (void)WalkSpeed; // none of these twenty types has a movement counter outside FMCLivingVisual::Tick
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	if (Type == TEXT("hoglin") || Type == TEXT("zoglin")) // the only client-side counter of the set
	{
		for (uint8 E : R.Events) if (E == 4) AttackAnim = 10; // Hoglin.java:228-235, Zoglin.java:269-276 handleEntityEvent; broadcast by doHurtTarget (Hoglin.java:106-107, Zoglin.java:181-182), ATTACK_ANIMATION_DURATION 10 (HoglinBase.java:12)
		if (AttackAnim > 0) --AttackAnim; // Hoglin.java:162-165, Zoglin.java:260-263 aiStep decrements before super.aiStep
	}
	bFrozen = MetaI(MCKey::Entity::DATA_TICKS_FROZEN) >= 140; // Entity.isFullyFrozen: synced DATA_TICKS_FROZEN (default 0, Entity.java:328) >= getTicksRequiredToFreeze 140 (Entity.java:2926-2932)
	if (Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned"))
		bConverting = MetaI(MCKey::Zombie::DATA_DROWNED_CONVERSION_ID) != 0 || MetaI(MCKey::Zombie::DATA_FROSTBITE_CONVERSION_ID) != 0; // Zombie.java:179-185 the two ConversionTrackers read their synced bools (ConversionTracker.java:74-76)
	else if (Type == TEXT("zombie_villager"))
		bConverting = MetaI(MCKey::ZombieVillager::DATA_CONVERTING_ID) != 0; // ZombieVillager.java:195-197 isConverting is the synced bool
	else if (Type == TEXT("piglin") || Type == TEXT("piglin_brute"))
		bConverting = MetaI(MCKey::AbstractPiglin::DATA_IMMUNE_TO_ZOMBIFICATION) == 0 && (MetaI(MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) == 0
			&& FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/piglins_zombify")) != 0.0f; // AbstractPiglin.java:103-107: !isImmuneToZombification (synced key 16, AbstractPiglin.java:26-28) && !isNoAi (MOB flag 1, Mob.java:1334-1336) && PIGLINS_ZOMBIFY, true in the overworld only
	else if (Type == TEXT("hoglin"))
		bConverting = MetaI(MCKey::Hoglin::DATA_IMMUNE_TO_ZOMBIFICATION) == 0 && (MetaI(MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) == 0
			&& FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/piglins_zombify")) != 0.0f; // Hoglin.java:295-299, same three terms as AbstractPiglin (Hoglin immune key 18, default false Hoglin.java:268)
	else if (Type == TEXT("skeleton") || Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("bogged") || Type == TEXT("parched"))
		bShaking = Type == TEXT("skeleton") ? MetaI(MCKey::Skeleton::DATA_STRAY_CONVERSION_ID) != 0 : bFrozen; // Skeleton.java:43-45 isShaking is the stray-conversion bool; AbstractSkeleton.java:205-207 the rest is isFullyFrozen
	if (Type == TEXT("bogged"))
		bSheared = MetaI(MCKey::Bogged::DATA_SHEARED) != 0; // Bogged.java:32, :62-64 isSheared is the synced bool, read by BoggedRenderer.java:27-30
}

void FMCMobStateE::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)Partial; (void)AgeInTicks; // every field here is a plain copy: the renderers assign them without lerping (AbstractZombieRenderer.java:26-27, AbstractHoglinRenderer.java:23)
	S.isFullyFrozen = bFrozen; // LivingEntityRenderer.java:275: state.isFullyFrozen = entity.isFullyFrozen(), every living entity
	if (Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned"))
		S.isConverting = bConverting; // AbstractZombieRenderer.java:24-28: isUnderWaterConverting || isFreezingConverting
	else if (Type == TEXT("zombie_villager"))
		S.isConverting = bConverting; // ZombieVillagerRenderer.java:51-56: entity.isConverting()
	else if (Type == TEXT("piglin") || Type == TEXT("piglin_brute"))
		S.isConverting = bConverting; // PiglinRenderer.java:52: entity.isConverting() (AbstractPiglin.java:103-107)
	else if (Type == TEXT("hoglin"))
		S.isConverting = bConverting; // HoglinRenderer.java:20-23: entity.isConverting() (Hoglin.java:295-299)
	if (Type == TEXT("hoglin") || Type == TEXT("zoglin"))
		S.attackAnimationRemainingTicks = AttackAnim; // AbstractHoglinRenderer.java:21-24: plain copy of getAttackAnimationRemainingTicks (Hoglin.java:238-240, Zoglin.java:279-281)
	if (Type == TEXT("skeleton") || Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("bogged") || Type == TEXT("parched"))
		S.isShaking = bShaking; // AbstractSkeletonRenderer.java:24-29: state.isShaking = entity.isShaking()
	if (Type == TEXT("bogged"))
		S.isSheared = bSheared; // BoggedRenderer.java:27-30: state.isSheared = entity.isSheared()
	// Renderer fields with no mcm::RenderState counterpart: zombie_villager villagerData (ZombieVillagerRenderer.java:54, no villager data field on the
	// state) and enderman carriedBlock (EndermanRenderer.java:51-56, a BlockDisplayContext; the state only carries the carriedBlockEmpty bool).
	// The rest add nothing: zombified_piglin only isAggressive (ZombifiedPiglinRenderer.java:48-51, common MCEntityRender.cpp:141), creeper
	// swelling/isPowered (CreeperRenderer.java:44-48, common :144), spider/cave_spider just super (SpiderRenderer.java:37-39, the DATA_FLAGS_ID
	// climb bit Spider.java:125-127 feeds AI only), silverfish/endermite have no extractRenderState, enderman isCreepy (common :147).
}