#include "Player/MCMobTouch.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "World/MCItemModels.h"

namespace
{
	struct FTouch // one click
	{
		const UMCConnection& C; const FMCEntityRecord& E; const FMCHudState::FSlot& S; bool bSneak; FString T, N; // the kind of mob, the held item

		FTouch(const UMCConnection& InC, const FMCEntityRecord& InE, const FMCHudState::FSlot& InS, bool bInSneak) : C(InC), E(InE), S(InS), bSneak(bInSneak), T(InE.TypeName.Replace(TEXT("minecraft:"), TEXT(""))), N(InS.ItemId > 0 && InS.Count > 0 ? MCItemModels::NameOf(InS.ItemId) : FString()) {}
		int32 Meta(int32 Key, int32 Def = 0) const { const FMCMetaValue* M = E.Metadata.Find(Key); return M ? M->IntVal : Def; }
		bool Is(const TCHAR* Tag) const { return !N.IsEmpty() && GMCTags.Has(TEXT("minecraft:item"), FString(TEXT("minecraft:")) + Tag, S.ItemId); }
		bool MobIs(const TCHAR* Tag) const { return GMCTags.Has(TEXT("minecraft:entity_type"), FString(TEXT("minecraft:")) + Tag, E.TypeNetId); }
		bool Baby() const { return Meta(MCKey::AgeableMob::DATA_BABY_ID) != 0; }
		bool Locked() const { return Meta(MCKey::AgeableMob::AGE_LOCKED) != 0; }
		bool Tame() const { return (Meta(MCKey::TamableAnimal::DATA_FLAGS_ID) & 4) != 0; }
		bool Mine() const { const FMCMetaValue* M = E.Metadata.Find(MCKey::TamableAnimal::DATA_OWNERUUID_ID); return M && M->IntVal && M->Str == C.GetProfileId().ToString(); } // isOwnedBy
		bool Hurt() const // canHealNaturally; 23 = max_health, which the server leaves out as long as it is the kind's own (createAttributes)
		{
			return E.Health() > 0.0f && E.Health() < (float)E.AttrOr(23, T == TEXT("iron_golem") ? 100.0 : T == TEXT("cat") ? 10.0 : T == TEXT("wolf") ? (Tame() ? 40.0 : 8.0) : 15.0);
		}
		bool Ridden() const { return E.Passengers.Num() > 0; }

		static FMCTouch Say(EMCTouch R, bool bTakes = false, const TCHAR* Sound = nullptr, int32 Source = 0) { FMCTouch X; X.Result = R; X.bTakesOne = bTakes; X.Sound = Sound; X.Source = Source; return X; }
		static FMCTouch Yes(bool bTakes = false) { return Say(EMCTouch::Success, bTakes); }

		bool Food() const
		{
			static const TSet<FString> Known = { TEXT("armadillo"), TEXT("axolotl"), TEXT("bee"), TEXT("camel"), TEXT("camel_husk"), TEXT("cat"), TEXT("chicken"), TEXT("cow"), TEXT("fox"), TEXT("frog"), TEXT("goat"), TEXT("happy_ghast"), TEXT("hoglin"), TEXT("ocelot"), TEXT("panda"), TEXT("pig"), TEXT("rabbit"), TEXT("sheep"), TEXT("sniffer"), TEXT("strider"), TEXT("turtle"), TEXT("wolf") };
			if (Known.Contains(T)) return Is(*(T + TEXT("_food"))); if (T == TEXT("nautilus") || T == TEXT("zombie_nautilus")) return !Tame() && !Baby() ? Is(TEXT("nautilus_taming_items")) : Is(TEXT("nautilus_food")); return false;
		}
		bool Dandelion() const { return N == TEXT("golden_dandelion") && Baby() && !MobIs(TEXT("cannot_be_age_locked")); }
		FMCTouch Animal() const
		{
			if (Food()) return Baby() && !Locked() ? Yes(true) : Say(EMCTouch::Consume); return Dandelion() ? Yes(true) : FMCTouch();
		}
		bool CanWear(int32 Slot) const
		{
			if (Slot == 7) return N == TEXT("saddle") && MobIs(TEXT("can_equip_saddle")) && Open(7);
			if (N.EndsWith(TEXT("_harness"))) return MobIs(TEXT("can_equip_harness")) && Open(6);
			if (N.EndsWith(TEXT("_nautilus_armor"))) return MobIs(TEXT("can_wear_nautilus_armor")) && Open(6);
			return N == TEXT("wolf_armor") && T == TEXT("wolf");
		}
		bool Open(int32 Slot) const // canUseSlot
		{
			if (T == TEXT("horse") || T.EndsWith(TEXT("llama")) || T == TEXT("skeleton_horse") || T == TEXT("zombie_horse")) return true;
			if (T == TEXT("donkey") || T == TEXT("mule")) return Slot != 7 || (!Baby() && Tame());                  // AbstractHorse; the tame flag has the same bit
			if (T == TEXT("nautilus") || T == TEXT("zombie_nautilus")) return !Baby() && Tame(); return !Baby();    // Pig, Strider, Camel, HappyGhast
		}

		FMCTouch Mob(int32 Hand) const
		{
			const bool bShears = N == TEXT("shears");
			if (T == TEXT("sulfur_cube"))
			{
				if (Baby()) return Is(TEXT("sulfur_cube_food")) && !Locked() ? Yes(true) : Dandelion() ? Yes(true) : FMCTouch();
				if (Meta(MCKey::SulfurCube::MAX_FUSE, -1) >= 0) return FMCTouch(); if (bShears && !E.Equip[6].IsEmpty()) return Yes();
				if (Is(TEXT("sulfur_cube_swallowable"))) return !E.Equip[6].IsEmpty() && E.Equip[6].ItemId == S.ItemId ? FMCTouch() : Say(EMCTouch::Server, true); return N == TEXT("bucket") ? Yes() : FMCTouch();
			}
			if (T == TEXT("armadillo")) { if (N == TEXT("brush") && !Baby()) return Yes(); return Meta(MCKey::Armadillo::ARMADILLO_STATE) != 0 ? FMCTouch() : Animal(); }
			if (T == TEXT("axolotl")) { if (N == TEXT("water_bucket")) return Yes(); return Animal(); }
			if (T == TEXT("cod") || T == TEXT("salmon") || T == TEXT("pufferfish") || T == TEXT("tropical_fish")) return N == TEXT("water_bucket") ? Yes() : FMCTouch();
			if (T == TEXT("tadpole")) { const bool bLocked = Meta(MCKey::Tadpole::AGE_LOCKED) != 0; if (Is(TEXT("frog_food")) && !bLocked) return Yes(true); return N == TEXT("golden_dandelion") && !MobIs(TEXT("cannot_be_age_locked")) ? Yes(true) : N == TEXT("water_bucket") ? Yes() : FMCTouch(); }
			if (T == TEXT("bee")) { if ((N == TEXT("wither_rose") || N.EndsWith(TEXT("eyeblossom"))) && Food()) return Yes(true); return Animal(); } // the flowers with a getBeeInteractionEffect
			if (T == TEXT("camel") || T == TEXT("camel_husk"))
			{
				if (bSneak && !Baby()) return Yes(); if (const FMCTouch W = Wear(); W.Result != EMCTouch::Pass) return W; if (Food()) return Say(EMCTouch::Server); return E.Passengers.Num() < 2 && !Baby() ? Say(EMCTouch::Consume) : Dandelion() ? Yes(true) : FMCTouch();
			}
			if (T == TEXT("dolphin")) { if (Is(TEXT("fishes"))) return Yes(true); return Dandelion() ? Yes(true) : FMCTouch(); }
			if (T == TEXT("cat"))
			{
				if (Tame() && Mine())
				{
					if (Is(TEXT("cat_collar_dyes"))) { if (Dye() >= 0 && Dye() != Meta(MCKey::Cat::DATA_COLLAR_COLOR, 14)) return Yes(); } else if (Food() && Hurt()) return Yes(); // collar: red at first
					const FMCTouch A = Animal(); return A.Result == EMCTouch::Pass ? Yes() : A; // it sits down or stands up
				}
				if (!Tame() && Food()) return Yes(); return Animal();
			}
			if (T == TEXT("ocelot")) { if (!Meta(MCKey::Ocelot::DATA_TRUSTING) && Food() && FVector::DistSquared(E.GetRenderPos(), GMCPlayer.Pos) < 9.0) return Yes(true); return Animal(); } // its goals run on the server only: temptGoal is null here
			if (T == TEXT("goat") && N == TEXT("bucket") && !Baby()) return Say(EMCTouch::Success, false, Meta(MCKey::Goat::DATA_IS_SCREAMING_GOAT) ? TEXT("entity.goat.screaming.milk") : TEXT("entity.goat.milk"));
			if (T == TEXT("iron_golem")) return N == TEXT("iron_ingot") && Hurt() ? Yes(true) : FMCTouch();
			if (T == TEXT("snow_golem")) return bShears && (Meta(MCKey::SnowGolem::DATA_PUMPKIN_ID, 16) & 16) != 0 ? Yes() : FMCTouch();
			if (T == TEXT("bogged")) return bShears && !Meta(MCKey::Bogged::DATA_SHEARED) ? Yes() : FMCTouch();
			if (T == TEXT("happy_ghast")) { if (Baby()) return Animal(); if (const FMCTouch W = Wear(); W.Result != EMCTouch::Pass) return W; return !E.Equip[6].IsEmpty() && !bSneak ? Yes() : Animal(); }
			if (T == TEXT("nautilus") || T == TEXT("zombie_nautilus"))
			{
				if (Baby()) return Animal(); if (Tame() && bSneak) return Yes(); if (!N.IsEmpty()) { if (Food() && Hurt()) return Yes(true); if (const FMCTouch W = Wear(); W.Result != EMCTouch::Pass) return W; } return Tame() && !bSneak && !Food() ? Yes() : Animal();
			}
			if (T == TEXT("panda"))
			{
				if (Meta(MCKey::Panda::DATA_ID_FLAGS) & 16) return Yes(); if (Food()) return Baby() && !Locked() ? Say(EMCTouch::Server, true) : FMCTouch(); return Dandelion() ? Yes(true) : FMCTouch();
			}
			if (T == TEXT("parrot"))
			{
				if (!Tame() && Is(TEXT("parrot_food"))) return Yes(true); if (Is(TEXT("parrot_poisonous_food"))) return Yes(true); return E.bOnGround && Tame() && Mine() ? Yes() : Dandelion() ? Yes(true) : FMCTouch();
			}
			if (T == TEXT("pig") || T == TEXT("strider"))
			{
				if (!Food() && !E.Equip[7].IsEmpty() && !Ridden() && !bSneak) return Yes(); const FMCTouch A = Animal(); return A.Result == EMCTouch::Pass ? Wear() : A;
			}
			if (T == TEXT("wolf"))
			{
				if (!Tame()) return Animal(); if (Food() && Hurt()) return Yes(true); // a bone for a wild one: only the server says yes, and it swings the arm
				if (Is(TEXT("wolf_collar_dyes")) && Mine()) { if (Dye() >= 0 && Dye() != Meta(MCKey::Wolf::DATA_COLLAR_COLOR, 14)) return Say(EMCTouch::Success, true, TEXT("item.dye.use"), 1); }
				else if (Mine())
				{
					if (CanWear(6) && E.Equip[6].IsEmpty() && !Baby()) return Yes(true);
					if ((Meta(MCKey::TamableAnimal::DATA_FLAGS_ID) & 1) && !E.Equip[6].IsEmpty() && E.Equip[6].Damage > 0 && Is(TEXT("repairs_wolf_armor"))) return Yes(true);
				}
				const FMCTouch A = Animal(); return A.Result == EMCTouch::Pass && Mine() ? Yes() : A; // sits down or stands up
			}
			if (T == TEXT("creeper")) return Is(TEXT("creeper_igniters")) ? Say(EMCTouch::Success, false, N == TEXT("fire_charge") ? TEXT("item.firecharge.use") : TEXT("item.flintandsteel.use"), 2) : FMCTouch();
			if (T == TEXT("piglin")) return N == TEXT("gold_ingot") && !Meta(MCKey::Piglin::DATA_BABY_ID) && E.Equip[1].IsEmpty() ? Yes() : FMCTouch(); // canAdmire: BARTERING_ITEM, and it admires nothing yet (it would hold it in the other hand)
			if (T == TEXT("zombie_villager")) return N == TEXT("golden_apple") ? Say(EMCTouch::Consume) : FMCTouch(); // the effect that decides is not known here
			if (T == TEXT("cushion")) return bSneak || Ridden() ? FMCTouch() : Say(EMCTouch::Consume); if (T == TEXT("leash_knot")) return Yes(); if (T == TEXT("interaction")) return Meta(MCKey::Interaction::DATA_RESPONSE_ID) ? Yes() : Say(EMCTouch::Consume);
			static const TSet<FString> Rest = { TEXT("chicken"), TEXT("fox"), TEXT("frog"), TEXT("hoglin"), TEXT("rabbit"), TEXT("sniffer"), TEXT("turtle"), TEXT("polar_bear"), TEXT("squid"), TEXT("glow_squid") }; return Rest.Contains(T) ? Animal() : FMCTouch(); // nothing of their own; all other mobs pass
		}
		int32 Dye() const // DataComponents.DYE: the number of the colour
		{
			static const TCHAR* const Names[16] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
			FString D = N; if (!D.RemoveFromEnd(TEXT("_dye"))) return -1; for (int32 i = 0; i < 16; ++i) if (D == Names[i]) return i; return -1;
		}
		FMCTouch Wear() const
		{
			if (N == TEXT("saddle")) return CanWear(7) && E.Equip[7].IsEmpty() ? Yes() : FMCTouch(); if (N.EndsWith(TEXT("_harness")) || N.EndsWith(TEXT("_nautilus_armor"))) return CanWear(6) && E.Equip[6].IsEmpty() ? Yes() : FMCTouch(); return FMCTouch();
		}
		bool Named() const { return N == TEXT("name_tag") && !S.CustomName.IsEmpty(); }
	bool Boat() const { return T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")); }
	FMCTouch Cart() const { return T == TEXT("minecart") ? (bSneak || Ridden() ? FMCTouch() : Say(EMCTouch::Consume)) : T.StartsWith(TEXT("tnt")) || T.StartsWith(TEXT("spawner")) || (T.StartsWith(TEXT("command")) && !C.IsGameMaster()) ? FMCTouch() : Yes(); }
	FMCTouch Horse() const // and donkeys, mules, llamas and the undead ones
	{
		const bool bTamed = (Meta(MCKey::AbstractHorse::DATA_ID_FLAGS) & 2) != 0, bLlama = T.EndsWith(TEXT("llama")), bUndead = T == TEXT("zombie_horse") || T == TEXT("skeleton_horse"), bEats = Is(bLlama ? TEXT("llama_food") : T == TEXT("zombie_horse") ? TEXT("zombie_horse_food") : TEXT("horse_food")); if (T == TEXT("skeleton_horse") && !bTamed) return FMCTouch();
		if (!N.IsEmpty() && !Ridden() && !(bSneak && bTamed && !Baby()) && (!Baby() || bUndead || N == TEXT("golden_dandelion")))
		{
			if (bEats) return Say(EMCTouch::Server); if (!bTamed) return Yes(); if (N == TEXT("chest") && (bLlama || T == TEXT("donkey") || T == TEXT("mule")) && !Meta(MCKey::AbstractChestedHorse::DATA_ID_CHEST)) return Yes();
		}
		if (bEats) return Baby() && !bUndead && !Locked() ? Yes() : Say(EMCTouch::Consume); if (Baby()) return N == TEXT("golden_dandelion") ? Yes() : FMCTouch(); return Ridden() ? FMCTouch() : Yes();
	}
	FMCTouch Farm() const // sheep, cows and mooshrooms
	{
		const bool bGrown = !Baby(); if (T == TEXT("sheep")) { if (N == TEXT("shears")) return Say(EMCTouch::Consume); const int32 Wool = Meta(MCKey::Sheep::DATA_WOOL_ID); if (Dye() >= 0 && !(Wool & 16)) return Dye() == (Wool & 15) ? Say(EMCTouch::Consume) : Say(EMCTouch::Success, false, TEXT("item.dye.use"), 1); return Animal(); }
		if (T == TEXT("mooshroom") && bGrown && (N == TEXT("bowl") || N == TEXT("shears") || (Is(TEXT("small_flowers")) && Meta(MCKey::MushroomCow::DATA_TYPE) == 1))) return Yes(); return bGrown && N == TEXT("bucket") ? Say(EMCTouch::Success, false, TEXT("entity.cow.milk")) : Animal();
	}
	FMCTouch Helper(int32 Hand) const // allays and copper golems take and give things
	{
		const bool bHolds = !E.Equip[0].IsEmpty(), bBare = N.IsEmpty(); if (T == TEXT("copper_golem")) return (bBare && bHolds) || (N == TEXT("shears") && E.Equip[7].ItemId > 0 && MCItemModels::NameOf(E.Equip[7].ItemId) == TEXT("poppy")) ? Yes() : FMCTouch();
		return (N == TEXT("amethyst_shard") && Meta(MCKey::Allay::DATA_DANCING) && Meta(MCKey::Allay::DATA_CAN_DUPLICATE, 1)) || (bBare ? bHolds && Hand == 0 : !bHolds) ? Yes() : FMCTouch();
	}
	FMCTouch Any(int32 Hand) const
	{
		const bool bCart = T.EndsWith(TEXT("minecart")), bFrame = T.EndsWith(TEXT("item_frame")), bStand = T == TEXT("armor_stand"), bAlive = !Boat() && !bCart && !bFrame && !bStand; if (T == TEXT("player") || (bAlive && E.IsLiving() && E.Health() <= 0)) return FMCTouch(); if ((bAlive || bStand) && Named()) return Yes();
		if (bAlive || Boat()) { if (E.LeashHolder && (N == TEXT("shears") || E.LeashHolder == C.JoinGamePlayerId)) return Yes(); if (const FMCTouch X = First(); X.Result != EMCTouch::Pass) return X; }
		if (Boat()) return !bSneak || T.Contains(TEXT("chest")) ? Yes() : FMCTouch(); if (bCart) return Cart(); if (bStand) return Say(EMCTouch::Server); if (bFrame) { const FMCMetaValue* In = E.Metadata.Find(MCKey::ItemFrame::DATA_ITEM); return !N.IsEmpty() || (In && In->ItemCount > 0) ? Yes() : FMCTouch(); }
		if (T == TEXT("villager")) return Yes(); if (T == TEXT("wandering_trader")) return !Baby() ? Say(EMCTouch::Server) : N == TEXT("golden_dandelion") ? Yes() : FMCTouch(); const FMCTouch X = T.EndsWith(TEXT("horse")) || T.EndsWith(TEXT("llama")) || T == TEXT("donkey") || T == TEXT("mule") ? Horse() : T == TEXT("sheep") || T == TEXT("cow") || T == TEXT("mooshroom") ? Farm() : T == TEXT("allay") || T == TEXT("copper_golem") ? Helper(Hand) : Mob(Hand);
		return X.Result == EMCTouch::Pass && E.IsLiving() ? Wear() : X;
	}
	FMCTouch First() const // spawn eggs, shears and leads work on every kind
	{
		const bool bBoat = Boat(); if (!bBoat && N.EndsWith(TEXT("_spawn_egg"))) return Say(EMCTouch::Server); // a young one of it, or not: the server knows
		if (N == TEXT("shears") && !bBoat && !bSneak && !Ridden() && T != TEXT("wandering_trader") && T != TEXT("villager") && (T != TEXT("wolf") || Mine())) // canShearEquipment, attemptToShearEquipment: everything the Equippable of which can be sheared
		{
			const auto Off = [](const FMCEquipItem& I) { if (I.IsEmpty()) return false; const FString& W = MCItemModels::NameOf(I.ItemId); return W == TEXT("saddle") || W == TEXT("wolf_armor") || W.EndsWith(TEXT("_harness")) || W.EndsWith(TEXT("_horse_armor")) || W.EndsWith(TEXT("_nautilus_armor")) || W.EndsWith(TEXT("_carpet")); };
			if (T != TEXT("sulfur_cube") && (Off(E.Equip[6]) || Off(E.Equip[7]))) return Yes();
		}
		if (N == TEXT("lead") && E.LeashHolder != C.JoinGamePlayerId) // held by nobody, a mob or a fence: the client only stops here
		{
			const FMCEntityRecord* H = E.LeashHolder ? C.EntityStore.Find(E.LeashHolder) : nullptr; if (!H || !H->TypeName.EndsWith(TEXT("player"))) return Say(EMCTouch::Consume);
		}
		return FMCTouch();
	}
};
}
FMCTouch MCMobTouch(const UMCConnection& C, const FMCEntityRecord& E, const FMCHudState::FSlot& Held, int32 Hand, bool bSneak) { return FTouch(C, E, Held, bSneak).Any(Hand); }
