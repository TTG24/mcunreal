#include "World/MCParticleHooks.h"
#include "Entity/MCEyeHeight.h" // Q485b: MCEntity_TypeEyeHeight — EntityTypes eye height table
#include "Entity/MCEntityEvents.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "World/MCWorldManager.h"
#include "World/MCItemModels.h"
#include "World/MCLevelEvents.h"
#include "World/MCParticles.h"
#include "World/MCSpecialBlocks.h" // MCSpecial::Data: vault shared_data NBT (LevelEvent case 3015)
#include "World/Particles/MCFireworkExplosion.h"
#include "World/Particles/MCPart_Fireworks.h"

namespace
{
	const FString& NameOf(uint32 S) { static const FString None; const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B ? B->Name : None; }
	double OutlineTop(uint32 S) { const FMCVoxelShape& V = FMCPhysicsData::Get().Outline(S); return V.IsEmpty() ? -INFINITY : V.C[1].Last(); }

	void SpawnParticles(const FIntVector& P, int32 Count, double SpreadWidth, double SpreadHeight, bool bAllowFloating, const mcp::ParticleOptions& O) // ParticleUtils.spawnParticles
	{
		FMCWeaRandom& R = MCSound_Random();
		for (int32 i = 0; i < Count; ++i)
		{
			const double XV = R.NextGaussian() * 0.02, YV = R.NextGaussian() * 0.02, ZV = R.NextGaussian() * 0.02, S = 0.5 - SpreadWidth, X = P.X + S + R.NextDouble() * SpreadWidth * 2.0, Y = P.Y + R.NextDouble() * SpreadHeight, Z = P.Z + S + R.NextDouble() * SpreadWidth * 2.0;
			if (bAllowFloating || !MCParticles::Level().isAir(X, FMath::FloorToDouble(Y) - 1, Z)) MCParticles::Add(O, FVector(X, Y, Z), FVector(XV, YV, ZV));
		}
	}
	const mcp::ParticleOptions& Happy() { static const mcp::ParticleOptions O(TEXT("happy_villager")); return O; }
	void InBlock(UMCConnection& C, const FIntVector& P, int32 Count) { const uint32 S = C.GetBlockStateAt(P.X, P.Y, P.Z); SpawnParticles(P, Count, 0.5, MCParticles::Level().isAirState(S) ? 1.0 : OutlineTop(S), true, Happy()); } // spawnParticleInBlock

	// BonemealableBlock: 0 not one, 1 GROWER, 2 NEIGHBOR_SPREADER, 3 GROWER with its particles in the block below
	int32 BonemealKind(const FString& N)
	{
		static const TSet<FString> Spread = { TEXT("grass_block"), TEXT("netherrack"), TEXT("crimson_nylium"), TEXT("warped_nylium"), TEXT("moss_block"), TEXT("pale_moss_block") }, Below = { TEXT("mangrove_leaves"), TEXT("rooted_dirt") };
		static const TSet<FString> Grow = { TEXT("azalea"), TEXT("flowering_azalea"), TEXT("bamboo_sapling"), TEXT("bamboo"), TEXT("big_dripleaf"), TEXT("big_dripleaf_stem"), TEXT("bush"), TEXT("red_shrub"), TEXT("cocoa"), TEXT("wheat"), TEXT("carrots"), TEXT("potatoes"), TEXT("beetroots"),
			TEXT("torchflower_crop"), TEXT("firefly_bush"), TEXT("pink_petals"), TEXT("wildflowers"), TEXT("glow_lichen"), TEXT("kelp"), TEXT("kelp_plant"), TEXT("weeping_vines"), TEXT("weeping_vines_plant"), TEXT("twisting_vines"), TEXT("twisting_vines_plant"), TEXT("cave_vines"),
			TEXT("cave_vines_plant"), TEXT("pale_hanging_moss"), TEXT("pale_moss_carpet"), TEXT("brown_mushroom"), TEXT("red_mushroom"), TEXT("crimson_fungus"), TEXT("warped_fungus"), TEXT("pitcher_crop"), TEXT("mangrove_propagule"), TEXT("seagrass"), TEXT("sea_pickle"),
			TEXT("short_dry_grass"), TEXT("tall_dry_grass"), TEXT("small_dripleaf"), TEXT("melon_stem"), TEXT("pumpkin_stem"), TEXT("sweet_berry_bush"), TEXT("sunflower"), TEXT("lilac"), TEXT("rose_bush"), TEXT("peony"), TEXT("short_grass"), TEXT("fern") };
		return Spread.Contains(N) ? 2 : Below.Contains(N) ? 3 : Grow.Contains(N) || N.EndsWith(TEXT("_sapling")) || N.EndsWith(TEXT("shelf_mushroom")) || N.EndsWith(TEXT("shelf_fungus")) ? 1 : 0;
	}
	FVector RotX(const FVector& V, float A) { const float C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X, V.Y * C + V.Z * S, V.Z * C - V.Y * S); } // Vec3.xRot
	FVector RotY(const FVector& V, float A) { const float C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X * C + V.Z * S, V.Y, V.Z * C - V.X * S); } // Vec3.yRot
	uint32 HoneyBlockState() { static uint32 S = MIN_uint32; if (S == MIN_uint32) { for (int32 i = 0; i < GMCBlockRegistry.States.Num(); ++i) if (GMCBlockRegistry.States[i].Name == TEXT("honey_block")) { S = (uint32)i; break; } } return S; } // Blocks.HONEY_BLOCK.defaultBlockState, HoneyBlock.java:148
	// Direction step of the "facing" property, Direction.values() order DOWN UP NORTH SOUTH WEST EAST, unknown = north
	// (same mapping as MCAmbientParticles.cpp:91-92); used by the vault keyholePos (VaultBlockEntity.java:209-211).
	const FIntVector MCVaultFacingStep(uint32 S)
	{
		static const FIntVector Step[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
		const FMCBlockState* B = GMCBlockRegistry.GetState(S); const FString* V = B ? B->Props.Find(TEXT("facing")) : nullptr; const FString& F = V ? *V : FString();
		return Step[F == TEXT("down") ? 0 : F == TEXT("up") ? 1 : F == TEXT("south") ? 3 : F == TEXT("west") ? 4 : F == TEXT("east") ? 5 : 2];
	}
}

const FString& MCHeldItemName() { static const FString None; const FMCHudState::FSlot& S = MCHandItem(0); return S.Count > 0 && S.ItemId > 0 ? MCItemModels::NameOf(S.ItemId) : None; }

bool MCParticlePlayer(UMCConnection& C, const TArray<int32>& U, FVector& Feet)
{
	if (U.Num() != 4) return false; const FGuid G((uint32)U[0], (uint32)U[1], (uint32)U[2], (uint32)U[3]);
	if (G == C.GetProfileId()) { Feet = GMCPlayer.Pos; return true; }
	for (const auto& KV : C.EntityStore.Entities) if (KV.Value.Uuid == G) { Feet = KV.Value.GetRenderPos(); return true; }
	return false;
}

bool MCParticleHooks::LevelEvent(int32 Type, const FIntVector& At, int32 Data, uint32 S)
{
	UMCConnection* C = MCSound_Connection(); if (!C) return true; const FMCPhysicsData& Phys = FMCPhysicsData::Get(); auto State = [&](const FIntVector& P) { return C->GetBlockStateAt(P.X, P.Y, P.Z); };
	switch (Type)
	{
	case 1504: // PointedDripstoneBlock.spawnDripParticle: only with a fluid above the root
	{
		if (NameOf(S) != TEXT("pointed_dripstone")) return true; auto Down = [&](uint32 B) { const FMCBlockState* X = GMCBlockRegistry.GetState(B); const FString* V = X ? X->Props.Find(TEXT("vertical_direction")) : nullptr; return V && *V == TEXT("down"); }; if (!Down(S)) return true;
		int32 Root = MIN_int32; for (int32 i = 1; i < 11; ++i) { const uint32 U = State(At + FIntVector(0, i, 0)); if (NameOf(U) != TEXT("pointed_dripstone")) { Root = At.Y + i; break; } if (!Down(U)) break; }
		if (Root == MIN_int32) return true; const uint32 A = State(FIntVector(At.X, Root + 1, At.Z)); FMCEnvironment& Env = FMCEnvironment::Get(); const UMCWorldManager* WM = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWorld() ? GEngine->GameViewport->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; const int32 Biome = WM ? WM->GetBiomeId(At.X, Root + 1, At.Z) : -1;
		const int32 Fluid = NameOf(A) == TEXT("mud") && !Env.FlagAt(TEXT("minecraft:gameplay/water_evaporates"), Biome) ? 1 : Phys.State(A).Fluid; const FVector Of = FMCPhysicsData::ShapeOffset(Phys.State(S), At.X, At.Z);
		MCParticles::Add(Fluid == 0 ? Env.DripstoneParticle(Biome) : mcp::ParticleOptions(Fluid == 2 ? TEXT("dripping_dripstone_lava") : TEXT("dripping_dripstone_water")), FVector(At.X + 0.5 + Of.X, At.Y + 0.25, At.Z + 0.5 + Of.Z));
		return true;
	}
	case 1505: // BoneMealItem.addGrowthParticles
	{
		const int32 K = BonemealKind(NameOf(S));
		if (K == 2) SpawnParticles(At + FIntVector(0, 1, 0), Data * 3, 3.0, 1.0, false, Happy()); else if (K) InBlock(*C, K == 3 ? At - FIntVector(0, 1, 0) : At, Data); else if (NameOf(S) == TEXT("water")) SpawnParticles(At, Data * 3, 3.0, 1.0, false, Happy());
		return true;
	}
	case 2001: if (Data > 0) MCParticles::DestroyBlock(At, (uint32)Data); return true;
	case 2014: case 3008: MCParticles::DestroyBlock(At, (uint32)Data); return true; // addDestroyBlockEffect, LevelEventHandler.java:355 / :500, shape aware (ClientLevel.java:1062-1093)
	case 2011: case 2012: InBlock(*C, At, Data); return true;
	case 2020: MCParticles::HitBlock(At, FMath::Clamp(Data, 0, 5), S); return true;
	case 3015: // vault activate: emitActivationParticles (VaultBlockEntity.java:121-132) emits the connection
	// particles FIRST (:124, emitConnectionParticlesForNearbyPlayers :168-182); the smoke/flame burst (:125-131)
	// and the VAULT_ACTIVATE sound (LevelEventHandler.java:528) stay in MCLevelEvent_Run -> return false. The
	// hook runs before Run and both draw MCSound_Random, so the Java random order is kept.
	{
		const FNbtTag* VD = MCSpecial::Data(At); const FNbtTag* Sh = VD ? VD->Find(TEXT("shared_data")) : nullptr; // instanceof VaultBlockEntity gate, LevelEventHandler.java:524
		const FNbtTag* Who = Sh ? Sh->Find(TEXT("connected_players")) : nullptr;
		if (!Who || !Who->List.Num()) return false; // :171-172 empty connected players -> no particles, no randoms drawn
		const FNbtTag* Rg = Sh->Find(TEXT("connected_particles_range")); const double Max = Rg ? Rg->D : 4.5; // VaultSharedData default range
		const FIntVector Fc = MCVaultFacingStep(S); const FVector Key(At.X + 0.5 + Fc.X * 0.5, At.Y + 1.75, At.Z + 0.5 + Fc.Z * 0.5); // keyholePos, :209-211
		FMCWeaRandom& R = MCSound_Random(); const mcp::ParticleOptions Link(TEXT("vault_connection")); // :163
		for (const TUniquePtr<FNbtTag>& U : Who->List)
		{
			FVector Feet; if (!U || U->IntArray.Num() != 4 || !MCParticlePlayer(*C, U->IntArray, Feet)) continue; // getPlayerByUUID, :175-177
			if (FVector::DistSquared(FVector(FMath::FloorToDouble(Feet.X), FMath::FloorToDouble(Feet.Y), FMath::FloorToDouble(Feet.Z)), FVector(At.X, At.Y, At.Z)) > Max * Max) continue; // isWithinConnectionRange :184-186 (<= range^2)
			const FVector Dir = Feet + FVector(0, 0.9, 0) - Key; // :157 flyTowards.vectorTo(player.position + bbHeight/2), 0.9 = 1.8/2 player height
			for (int32 i = 2 + R.NextIntBound(4); i > 0; --i) // Mth.nextInt(random, 2, 5) = 2 + nextInt(4), Mth.java:136-138, :158
			{
				const double A = Dir.X + (R.NextFloat() - 0.5f), B = Dir.Y + (R.NextFloat() - 0.5f); // direction.offsetRandom(random, 1.0F), Vec3.java:176-178, X then Y
				MCParticles::Add(Link, Key, FVector(A, B, Dir.Z + (R.NextFloat() - 0.5f))); // :160-165 VAULT_CONNECTION at keyholePos, vel randomDirection, Z last
			}
		}
		return false;
	}
	default: return false;
	}
}

void MCParticleHooks::LevelParticle(int32 Type, const FMCLevelAction& A, const FIntVector& At, uint32 S)
{
	FString N = A.Name; N.RemoveFromStart(TEXT("minecraft:")); mcp::ParticleOptions O(*N); if (O.Type < 0) return; const FString& E = A.Extra; bool bAlways = false;
	if (N == TEXT("item")) { O.ItemId = MCItemModels::IdOf(E); if (O.ItemId <= 0) return; }
	else if (N == TEXT("dust_pillar")) { if (MCParticles::Level().isAirState(S)) return; O.State = S; }
	else if (N == TEXT("effect") || N == TEXT("instant_effect"))
	{
		TArray<FString> P; E.ParseIntoArray(P, TEXT(",")); if (P.Num() < 4) return; auto B = [&](int32 I) { return FMath::FloorToInt32(FMath::Clamp(FCString::Atof(*P[I]), 0.0f, 1.0f) * 255.0f); };
		O.Color = (int32)0xFF000000 | B(0) << 16 | B(1) << 8 | B(2); O.Power = FCString::Atof(*P[3]);
	}
	else if (N == TEXT("dragon_breath")) O.Power = FCString::Atof(*E);
	else if (N == TEXT("sculk_charge")) O.Roll = FCString::Atof(*E.RightChop(4));
	else if (N == TEXT("shriek")) O.Delay = FCString::Atoi(*E.RightChop(6));
	else if (N == TEXT("terrain")) // ClientLevel.addBreakingParticles :1141 setPower(0.2F).scale(0.6F); Extra "power=0.2,scale=0.6" from MCLevelEvents.cpp case 2019/2020
	{
		TArray<FString> P; E.ParseIntoArray(P, TEXT(","));
		for (const FString& K : P) { if (K.StartsWith(TEXT("power="))) O.Power = FCString::Atof(*K.RightChop(6)); else if (K.StartsWith(TEXT("scale="))) O.Scale = FCString::Atof(*K.RightChop(6)); }
	}
	else if (N == TEXT("explosion_emitter")) bAlways = true;
	MCParticles::Add(O, A.Pos, A.Vel, false, bAlways);
}

void MCParticleHooks::ItemParticles(const FVector& Feet, float Eye, float YRot, float XRot, int32 ItemId, int32 Count)
{
	if (ItemId <= 0) return; FMCWeaRandom& R = MCSound_Random(); mcp::ParticleOptions O(TEXT("item")); O.ItemId = ItemId; const float RX = -XRot * UE_PI / 180.0f, RY = -YRot * UE_PI / 180.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const double A = (R.NextFloat() - 0.5) * 0.1; const FVector D = RotY(RotX(FVector(A, R.NextFloat() * 0.1 + 0.1, 0), RX), RY); const double Y1 = -R.NextFloat() * 0.6 - 0.3;
		MCParticles::Add(O, Feet + FVector(0, Eye, 0) + RotY(RotX(FVector((R.NextFloat() - 0.5) * 0.3, Y1, 0.6), RX), RY), FVector(D.X, D.Y + 0.05, D.Z));
	}
}
void MCParticleHooks::OwnItemParticles(int32 ItemId, int32 Count) { ItemParticles(GMCPlayer.Pos, GMCPlayer.CamEye, GMCPlayer.YRot, GMCPlayer.XRot, ItemId, Count); }

void MCParticleHooks::EffectParticles(const FMCEntityRecord& E, const FVector& Pos, float W, float H)
{
	const FMCMetaValue* P = E.Metadata.Find(10); if (!P || !P->Particles || !P->Particles->Num()) return; FMCWeaRandom& R = MCSound_Random();
	const FMCMetaValue *Ambient = E.Metadata.Find(11), *Flags = E.Metadata.Find(0); const int32 Bound = Flags && (Flags->IntVal & 0x20) ? 15 : 4, Factor = Ambient && Ambient->IntVal ? 5 : 1; if (R.NextIntBound(Bound * Factor) != 0) return;
	const mcp::ParticleOptions& O = (*P->Particles)[R.NextIntBound(P->Particles->Num())]; const double X = Pos.X + W * (2.0 * R.NextDouble() - 1.0) * 0.5, Y = Pos.Y + H * R.NextDouble(); MCParticles::Add(O, FVector(X, Y, Pos.Z + W * (2.0 * R.NextDouble() - 1.0) * 0.5), FVector(1, 1, 1));
}
void MCParticleHooks::OwnTick(UMCConnection& C) { const FVector2f S = FMCGameplayData::Get().EntitySize(TEXT("minecraft:player")); if (!GMCPlayer.bSpectator) EffectParticles(C.Self, GMCPlayer.Pos, S.X, GMCPlayer.bCrouching ? 1.5f : S.Y); }

void MCParticleHooks::EntityEvent(UMCConnection& C, int32 Eid, uint8 Event)
{
	const bool bOwn = Eid == C.JoinGamePlayerId; const FMCEntityRecord* E = bOwn ? &C.Self : C.EntityStore.Find(Eid); if (!E) return; const FString Type = bOwn ? FString(TEXT("player")) : MCSound_Type(E->TypeName);
	const FVector Pos = bOwn ? GMCPlayer.Pos : E->GetRenderPos(), Delta = bOwn ? GMCPlayer.Delta : E->Delta; const FVector2f Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + Type); const float Eye = bOwn ? (float)GMCPlayer.CamEye : Type == TEXT("player") ? 1.62f : MCEntity_TypeEyeHeight(Type); // getEyeHeight (Entity.java:3588); Q485b MCEyeHeight.cpp table replaces Size.Y * 0.85f
	const float YRot = bOwn ? GMCPlayer.YRot : E->GetRenderYaw(), XRot = bOwn ? GMCPlayer.XRot : E->GetRenderPitch();
	if (Event == 35) { static const mcp::ParticleOptions Totem(TEXT("totem_of_undying")); MCParticles::Emitter(Eid, Totem, 30); return; }
	if ((Event >= 47 && Event <= 52) || Event == 65 || Event == 68) // breakItem
	{
		static const int32 Slot[6] = { 0, 1, 5, 4, 3, 2 }; const int32 S = Event == 65 ? 6 : Event == 68 ? 7 : Slot[Event - 47]; const int32 Item = bOwn && S < 2 ? MCHandItem(S).ItemId : E->Equip[S].ItemId;
		ItemParticles(Pos, Eye, YRot, XRot, Item, 5); return;
	}
	const FMCMetaValue* Thrown = E->Metadata.Find(8); const int32 ThrownItem = Thrown && Thrown->SerializerId == 7 && Thrown->ItemCount > 0 ? Thrown->ItemId : 0;
	if (Event == 17 && Type == TEXT("firework_rocket")) // Level.createFireworks
	{
		FMCWeaRandom& R = MCSound_Random(); const TArray<FMCFireworkExplosion>* X = Thrown && Thrown->Fireworks ? Thrown->Fireworks.Get() : nullptr;
		if (X && X->Num()) { MCPart_CreateFireworks(MCParticles::Level(), Pos.X, Pos.Y, Pos.Z, Delta.X, Delta.Y, Delta.Z, *X, [](mcp::Particle* P) { MCParticles::AddRaw(P); }); return; }
		static const mcp::ParticleOptions Poof(TEXT("poof")); for (int32 i = R.NextIntBound(3) + 2; i > 0; --i) { const double A = R.NextGaussian() * 0.05; MCParticles::Add(Poof, Pos, FVector(A, 0.005, R.NextGaussian() * 0.05)); }
		return;
	}
	if (Type == TEXT("wandering_trader") && (Event == 12 || Event == 13 || Event == 14 || Event == 42)) return; // WanderingTrader.java:51 has no handleEntityEvent override: only Villager.java:691-702 handles 12/13/14/42, the trader falls through Mob/LivingEntity/Entity and nothing happens
	TArray<FMCEntityAction> Out; MCEntityEvent_Run(Type, Event, Pos, Size.X, Size.Y, Eye, [] { return MCSound_Random().NextDouble(); }, [] { return MCSound_Random().NextGaussian(); }, Out);
	for (const FMCEntityAction& A : Out)
	{
		if (A.Kind != FMCEntityAction::EKind::Particle) continue; FString N = A.Name; N.RemoveFromStart(TEXT("minecraft:")); mcp::ParticleOptions O(*N); if (O.Type < 0) continue;
		if (N == TEXT("item"))
		{
			O.ItemId = ThrownItem > 0 ? ThrownItem : Type == TEXT("snowball") ? MCItemModels::IdOf(TEXT("snowball")) : Type == TEXT("egg") ? MCItemModels::IdOf(TEXT("egg")) : E->Equip[0].ItemId; if (O.ItemId <= 0) return;
			if (Type == TEXT("fox")) // the direction and place follow the look
			{
				const FVector D = RotY(RotX(FVector(A.Vel.X, A.Vel.Y - 0.05, 0), -XRot * UE_PI / 180.0f), -YRot * UE_PI / 180.0f), L = RotY(RotX(FVector(0, 0, 1), -XRot * UE_PI / 180.0f), -YRot * UE_PI / 180.0f);
				MCParticles::Add(O, FVector(Pos.X + L.X / 2.0, Pos.Y, Pos.Z + L.Z / 2.0), FVector(D.X, D.Y + 0.05, D.Z)); continue;
			}
		}
		else if (N == TEXT("entity_effect")) // Arrow: the colour of its potion, none for a plain arrow
		{
			const FMCMetaValue* Col = nullptr; for (const auto& KV : E->Metadata) if (KV.Value.SerializerId == 1 && KV.Key >= 8) Col = &KV.Value; if (!Col || Col->IntVal == -1 || Col->IntVal == 0) return; O.Color = Col->IntVal | (int32)0xFF000000;
		}
		else if (N == TEXT("block")) // event 1 sprint: block below, vel (move.x*-4, 1.5, move.z*-4) (Entity.java:1784); 53/54 honey slide/jump: honey block state, vel 0 (HoneyBlock.java:146-153)
		{
			if (Event == 1) { const uint32 On = C.GetBlockStateAt(FMath::FloorToInt32(Pos.X), FMath::FloorToInt32(Pos.Y - 0.2), FMath::FloorToInt32(Pos.Z)); if (MCParticles::Level().isInvisibleShape(On)) continue; O.State = On; MCParticles::Add(O, A.Pos, FVector(Delta.X * -4.0, 1.5, Delta.Z * -4.0)); continue; }
			const uint32 Honey = HoneyBlockState(); if (Honey != MIN_uint32) O.State = Honey; MCParticles::Add(O, A.Pos, FVector::ZeroVector); continue;
		}
		else if (N == TEXT("bubble")) // makeDrownParticles event 67: the only bubble source, vel = getDeltaMovement (LivingEntity.java:2178)
		{
			MCParticles::Add(O, A.Pos, FVector(Delta.X, Delta.Y, Delta.Z)); continue;
		}
		MCParticles::Add(O, A.Pos, A.Vel);
	}
}
