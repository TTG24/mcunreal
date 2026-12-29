// Port of c264 EntityRenderer.extractShadow/extractShadowPiece and feature/ShadowFeatureRenderer.prepare.
// All citations are S/c264 (net/minecraft/client/renderer/...) unless prefixed m264 (common).
#include "Entity/MCEntityShadow.h"
#include "World/MCEnvironment.h"
#include "World/MCBlockRegistry.h" // GMCBlockRegistry, MCOF_INVISIBLE (render-shape check, EntityRenderer.java:323)

namespace
{
	// Lightmap.getBrightness (client/renderer/Lightmap.java:92-96): v = level/15, curved = v/(4-3v),
	// result = Mth.lerp(dimensionType.ambientLight(), curved, 1.0F). ambient_light: overworld 0,
	// nether 0.1, end 0.25 (the same values MCHud.cpp uses for the vignette).
	float MCLightBrightness(int32 Level)
	{
		const float V = Level / 15.0f;
		return FMath::Lerp(FMCEnvironment::Get().AmbientLight(), 1.0f, V / (4.0f - 3.0f * V));
	}

	// Block.isShapeFullBlock (m264 Block.java:352-354, reached from BlockBehaviour.java:331-333
	// isCollisionShapeFullBlock): the shape spans the full 0..1 cube and every grid cell is filled.
	bool MCIsFullBlock(const FMCVoxelShape& S)
	{
		if (S.IsEmpty()) return false;
		if (S.C[0][0] != 0.0 || S.C[0].Last() != 1.0) return false;
		if (S.C[1][0] != 0.0 || S.C[1].Last() != 1.0) return false;
		if (S.C[2][0] != 0.0 || S.C[2].Last() != 1.0) return false;
		const int32 NX = S.C[0].Num() - 1, NY = S.C[1].Num() - 1, NZ = S.C[2].Num() - 1;
		for (int32 X = 0; X < NX; ++X)
			for (int32 Y = 0; Y < NY; ++Y)
				for (int32 Z = 0; Z < NZ; ++Z)
					if (!S.IsFull(X, Y, Z)) return false;
		return true;
	}
}

void MCEntityShadow_Build(const FVector& EntityPos, float Radius, float Strength, double DistanceSqToCamera,
	TFunctionRef<uint32(int32, int32, int32)> GetState, TFunctionRef<int32(int32, int32, int32)> GetBrightness0to15,
	TArray<FMCShadowQuad>& Out)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	if (!D.IsLoaded()) return;

	const float R = FMath::Min(Radius, 32.0f); // MAX_SHADOW_RADIUS, EntityRenderer.java:37, applied at :286
	if (R <= 0.0f) return; // :288 shadowRadius > 0.0F (invisible/shadows-off entities carry 0, :315)
	const float Pow = (float)((1.0 - DistanceSqToCamera / 256.0) * Strength); // :290
	if (Pow <= 0.0f) return; // :291
	const int32 X0 = (int32)FMath::Floor(EntityPos.X - R), X1 = (int32)FMath::Floor(EntityPos.X + R); // Mth.floor, :292-293
	const int32 Z0 = (int32)FMath::Floor(EntityPos.Z - R), Z1 = (int32)FMath::Floor(EntityPos.Z + R); // :294-295
	const float Depth = FMath::Min(Pow / 0.5f - 1.0f, R); // :296 (SHADOW_POWER_FALLOFF_Y = 0.5F, :36)
	const int32 Y0 = (int32)FMath::Floor(EntityPos.Y - Depth), Y1 = (int32)FMath::Floor(EntityPos.Y); // :297-298

	const UMCBlockRegistry& Reg = GMCBlockRegistry;

	for (int32 Z = Z0; Z <= Z1; ++Z) // :301
		for (int32 X = X0; X <= X1; ++X) // :302
			for (int32 Y = Y0; Y <= Y1; ++Y) // :306
			{
				// extractShadowPiece (:319-338).
				const float PowerAtDepth = Pow - (float)(EntityPos.Y - Y) * 0.5f; // :320, SHADOW_POWER_FALLOFF_Y :36
				const uint32 BelowId = GetState(X, Y - 1, Z); // :321 pos.below(), :322 chunk.getBlockState(belowPos)
				// :323 belowState.getRenderShape() != RenderShape.INVISIBLE. FMCPhysState has no render shape;
				// the registry flag MCOF_INVISIBLE is exactly getRenderShape == INVISIBLE (air, liquids:
				// m264 LiquidBlock.java:122-124). Unloaded registry: the empty-shape check below covers air.
				if (Reg.bLoaded)
				{
					if (const FMCBlockState* BS = Reg.GetState(BelowId); BS && (BS->Flags & 32)) continue;
				}
				const int32 Bright = GetBrightness0to15(X, Y, Z); // :324 level.getMaxLocalRawBrightness(pos)
				if (Bright <= 3) continue; // :325 brightness > 3
				// :326 isCollisionShapeFullBlock + :327 belowState.getShape. FMCPhysState carries no separate
				// render shape; the collision shape is the block's shape here (MCBlockFx.cpp:209 idiom).
				const FMCVoxelShape& Shape = D.Shape(D.State(BelowId).Collision);
				if (Shape.IsEmpty() || !MCIsFullBlock(Shape)) continue; // :326 full block, :328 !belowShape.isEmpty()
				const float Alpha = FMath::Clamp(PowerAtDepth * 0.5f * MCLightBrightness(Bright), 0.0f, 1.0f); // :329
				const float RelX = (float)(X - EntityPos.X), RelY = (float)(Y - EntityPos.Y), RelZ = (float)(Z - EntityPos.Z); // :330-332

				// ShadowFeatureRenderer.prepare (feature/ShadowFeatureRenderer.java:31-46): quad at the shape's
				// bounds, all four corners at y01 (:34, :43-46), UVs from -xz/2/radius + 0.5 (:38-41).
				// shadow.png is clamped (shadow.png.mcmeta) and its border texels are empty; the entity material repeats, so the quad is cut to the circle's square (+-R).
				const float X01 = FMath::Max(RelX + (float)Shape.C[0][0], -R), X11 = FMath::Min(RelX + (float)Shape.C[0].Last(), R); // :32-33 aabb.minX/maxX
				const float Y01 = RelY + (float)Shape.C[1][0]; // :34 aabb.minY
				const float Z01 = FMath::Max(RelZ + (float)Shape.C[2][0], -R), Z11 = FMath::Min(RelZ + (float)Shape.C[2].Last(), R); // :35-36 aabb.minZ/maxZ
				if (X01 >= X11 || Z01 >= Z11) continue;
				const float U0 = -X01 / 2.0f / R + 0.5f, U1 = -X11 / 2.0f / R + 0.5f; // :38-39 (radius = state.shadowRadius, EntityRenderDispatcher.java:176)
				const float V0 = -Z01 / 2.0f / R + 0.5f, V1 = -Z11 / 2.0f / R + 0.5f; // :40-41

				FMCShadowQuad Q;
				Q.Alpha = Alpha; // :329 alpha; carried as ARGB.white(alpha)'s byte (:42)
				Q.P[0] = FVector(X01, Y01, Z01); Q.UV[0] = FVector2D(U0, V0); // :43
				Q.P[1] = FVector(X01, Y01, Z11); Q.UV[1] = FVector2D(U0, V1); // :44
				Q.P[2] = FVector(X11, Y01, Z11); Q.UV[2] = FVector2D(U1, V1); // :45
				Q.P[3] = FVector(X11, Y01, Z01); Q.UV[3] = FVector2D(U1, V0); // :46
				Out.Add(Q); // :333 shadowPieces.add
			}
}

float MCEntityShadow_Radius(const FString& TypeName, bool bBaby, float Scale)
{
	// Scale = LivingEntity.getScale() * getAgeScale() (LivingEntityRenderer.getShadowRadius); three renderers shrink babies further.
	FString N = TypeName;
	if (N.StartsWith(TEXT("minecraft:"))) N = N.RightChop(10);

	// Cube mobs: AbstractCubeMobRenderer.getShadowRadius = state.size * 0.25F (:15-17); Scale carries the size.
	if (N == TEXT("slime") || N == TEXT("magma_cube") || N == TEXT("sulfur_cube")) return Scale * 0.25f;

	static const TMap<FString, float> R = {
		// Living entities, via LivingEntityRenderer's shadow constructor parameter (LivingEntityRenderer.java:48-53).
		{ TEXT("allay"), 0.4f },            // AllayRenderer.java:16
		{ TEXT("armadillo"), 0.4f },        // ArmadilloRenderer.java:16
		{ TEXT("armor_stand"), 0.0f },      // ArmorStandRenderer.java:28
		{ TEXT("axolotl"), 0.5f },          // AxolotlRenderer.java:31
		{ TEXT("bat"), 0.25f },             // BatRenderer.java:13
		{ TEXT("bee"), 0.4f },              // BeeRenderer.java:22
		{ TEXT("blaze"), 0.5f },            // BlazeRenderer.java:14
		{ TEXT("bogged"), 0.5f },           // AbstractSkeletonRenderer.java:20
		{ TEXT("breeze"), 0.5f },           // BreezeRenderer.java:15
		{ TEXT("camel"), 0.7f },            // CamelRenderer.java:21
		{ TEXT("camel_husk"), 0.7f },       // CamelHuskRenderer.java:15
		{ TEXT("cat"), 0.4f },              // CatRenderer.java:18
		{ TEXT("cave_spider"), 0.56f },     // CaveSpiderRenderer.java:13
		{ TEXT("chicken"), 0.3f },          // ChickenRenderer.java:26
		{ TEXT("cod"), 0.3f },              // CodRenderer.java:16
		{ TEXT("copper_golem"), 0.5f },     // CopperGolemRenderer.java:29
		{ TEXT("cow"), 0.7f },              // CowRenderer.java:22
		{ TEXT("creaking"), 0.6f },         // CreakingRenderer.java:16
		{ TEXT("creeper"), 0.5f },          // CreeperRenderer.java:16
		{ TEXT("dolphin"), 0.7f },          // DolphinRenderer.java:16
		{ TEXT("donkey"), 0.75f },          // AbstractHorseRenderer.java:11
		{ TEXT("drowned"), 0.5f },          // AbstractZombieRenderer.java:16
		{ TEXT("elder_guardian"), 1.2f },   // ElderGuardianRenderer.java:11
		{ TEXT("enderman"), 0.5f },         // EndermanRenderer.java:23
		{ TEXT("endermite"), 0.3f },        // EndermiteRenderer.java:13
		{ TEXT("evoker"), 0.5f },           // EvokerRenderer.java:16
		{ TEXT("fox"), 0.4f },              // FoxRenderer.java:43
		{ TEXT("frog"), 0.3f },             // FrogRenderer.java:12
		{ TEXT("frostbite"), 0.5f },        // AbstractZombieRenderer.java:16
		{ TEXT("ghast"), 1.5f },            // GhastRenderer.java:14
		{ TEXT("giant"), 3.0f },            // GiantMobRenderer.java:16 (0.5F * scale, scale 6.0 at EntityRenderers.java:96)
		{ TEXT("glow_squid"), 0.7f },       // SquidRenderer.java:16
		{ TEXT("goat"), 0.7f },             // GoatRenderer.java:15
		{ TEXT("guardian"), 0.5f },         // GuardianRenderer.java:32
		{ TEXT("happy_ghast"), 2.0f },      // HappyGhastRenderer.java:21
		{ TEXT("hoglin"), 0.7f },           // HoglinRenderer.java:13
		{ TEXT("horse"), 0.75f },           // AbstractHorseRenderer.java:11
		{ TEXT("husk"), 0.5f },             // AbstractZombieRenderer.java:16
		{ TEXT("illusioner"), 0.5f },       // IllusionerRenderer.java:21
		{ TEXT("iron_golem"), 0.7f },       // IronGolemRenderer.java:22
		{ TEXT("llama"), 0.7f },            // LlamaRenderer.java:41
		{ TEXT("mooshroom"), 0.7f },        // MushroomCowRenderer.java:40
		{ TEXT("nautilus"), 0.7f },         // NautilusRenderer.java:19
		{ TEXT("ocelot"), 0.4f },           // OcelotRenderer.java:16
		{ TEXT("panda"), 0.9f },            // PandaRenderer.java:57
		{ TEXT("parched"), 0.5f },          // AbstractSkeletonRenderer.java:20
		{ TEXT("parrot"), 0.3f },           // ParrotRenderer.java:19
		{ TEXT("phantom"), 0.75f },         // PhantomRenderer.java:16
		{ TEXT("pig"), 0.7f },              // PigRenderer.java:27
		{ TEXT("piglin"), 0.5f },           // PiglinRenderer.java:28
		{ TEXT("piglin_brute"), 0.5f },     // PiglinRenderer.java:28
		{ TEXT("pillager"), 0.5f },         // PillagerRenderer.java:14
		{ TEXT("polar_bear"), 0.9f },       // PolarBearRenderer.java:14
		{ TEXT("player"), 0.5f },           // player/AvatarRenderer.java:46
		{ TEXT("mannequin"), 0.5f },        // player/AvatarRenderer.java:46 (ClientMannequin uses the same renderer, EntityRenderDispatcher.java:95)
		{ TEXT("rabbit"), 0.3f },           // RabbitRenderer.java:55
		{ TEXT("ravager"), 1.1f },          // RavagerRenderer.java:13
		{ TEXT("salmon"), 0.4f },           // SalmonRenderer.java:21
		{ TEXT("sheep"), 0.7f },            // SheepRenderer.java:17
		{ TEXT("shulker"), 0.0f },          // ShulkerRenderer.java:26
		{ TEXT("silverfish"), 0.3f },       // SilverfishRenderer.java:13
		{ TEXT("skeleton"), 0.5f },         // AbstractSkeletonRenderer.java:20
		{ TEXT("skeleton_horse"), 0.75f },  // AbstractHorseRenderer.java:11
		{ TEXT("sniffer"), 1.1f },          // SnifferRenderer.java:15
		{ TEXT("snow_golem"), 0.5f },       // SnowGolemRenderer.java:19
		{ TEXT("spider"), 0.8f },           // SpiderRenderer.java:19
		{ TEXT("squid"), 0.7f },            // SquidRenderer.java:16
		{ TEXT("stray"), 0.5f },            // AbstractSkeletonRenderer.java:20
		{ TEXT("strider"), 0.5f },          // StriderRenderer.java:22
		{ TEXT("tadpole"), 0.14f },         // TadpoleRenderer.java:13
		{ TEXT("trader_llama"), 0.7f },     // LlamaRenderer.java:41
		{ TEXT("tropical_fish"), 0.15f },   // TropicalFishRenderer.java:28
		{ TEXT("turtle"), 0.7f },           // TurtleRenderer.java:16
		{ TEXT("vex"), 0.3f },              // VexRenderer.java:17
		{ TEXT("villager"), 0.5f },         // VillagerRenderer.java:20
		{ TEXT("vindicator"), 0.5f },       // VindicatorRenderer.java:16
		{ TEXT("wandering_trader"), 0.5f }, // WanderingTraderRenderer.java:16
		{ TEXT("warden"), 0.9f },           // WardenRenderer.java:20
		{ TEXT("witch"), 0.5f },            // WitchRenderer.java:17
		{ TEXT("wither"), 1.0f },           // WitherBossRenderer.java:18
		{ TEXT("wither_skeleton"), 0.5f },  // AbstractSkeletonRenderer.java:20
		{ TEXT("wolf"), 0.5f },             // WolfRenderer.java:16
		{ TEXT("zoglin"), 0.7f },           // ZoglinRenderer.java:13
		{ TEXT("zombie"), 0.5f },           // AbstractZombieRenderer.java:16
		{ TEXT("zombie_horse"), 0.75f },    // AbstractHorseRenderer.java:11
		{ TEXT("zombie_nautilus"), 0.7f },  // ZombieNautilusRenderer.java:27
		{ TEXT("zombie_villager"), 0.5f },  // ZombieVillagerRenderer.java:21
		{ TEXT("zombified_piglin"), 0.5f }, // ZombifiedPiglinRenderer.java:27
		// Non-living renderers assigning this.shadowRadius directly.
		{ TEXT("acacia_boat"), 0.8f },         // AbstractBoatRenderer.java:21 (same for every boat/raft below)
		{ TEXT("acacia_chest_boat"), 0.8f },
		{ TEXT("bamboo_raft"), 0.8f },         // RaftRenderer extends AbstractBoatRenderer
		{ TEXT("bamboo_chest_raft"), 0.8f },
		{ TEXT("birch_boat"), 0.8f },
		{ TEXT("birch_chest_boat"), 0.8f },
		{ TEXT("cherry_boat"), 0.8f },
		{ TEXT("cherry_chest_boat"), 0.8f },
		{ TEXT("dark_oak_boat"), 0.8f },
		{ TEXT("dark_oak_chest_boat"), 0.8f },
		{ TEXT("jungle_boat"), 0.8f },
		{ TEXT("jungle_chest_boat"), 0.8f },
		{ TEXT("mangrove_boat"), 0.8f },
		{ TEXT("mangrove_chest_boat"), 0.8f },
		{ TEXT("oak_boat"), 0.8f },
		{ TEXT("oak_chest_boat"), 0.8f },
		{ TEXT("pale_oak_boat"), 0.8f },
		{ TEXT("pale_oak_chest_boat"), 0.8f },
		{ TEXT("poplar_boat"), 0.8f },
		{ TEXT("poplar_chest_boat"), 0.8f },
		{ TEXT("spruce_boat"), 0.8f },
		{ TEXT("spruce_chest_boat"), 0.8f },
		{ TEXT("chest_minecart"), 0.7f },        // AbstractMinecartRenderer.java:32 (same for every minecart below)
		{ TEXT("command_block_minecart"), 0.7f },
		{ TEXT("furnace_minecart"), 0.7f },
		{ TEXT("hopper_minecart"), 0.7f },
		{ TEXT("minecart"), 0.7f },
		{ TEXT("spawner_minecart"), 0.7f },
		{ TEXT("tnt_minecart"), 0.7f },          // TntMinecartRenderer extends AbstractMinecartRenderer
		{ TEXT("end_crystal"), 0.5f },           // EndCrystalRenderer.java:23
		{ TEXT("ender_dragon"), 0.5f },          // EnderDragonRenderer.java:41
		{ TEXT("experience_orb"), 0.15f },       // ExperienceOrbRenderer.java:22 (shadowStrength 0.75F at :23)
		{ TEXT("falling_block"), 0.5f },         // FallingBlockRenderer.java:17
		{ TEXT("item"), 0.15f },                 // ItemEntityRenderer.java:27 (shadowStrength 0.75F at :28)
		{ TEXT("tnt"), 0.5f },                   // TntRenderer.java:18
		// Display entities read the radius from render state instead (DisplayRenderer.java:76); no fixed value.
	};
	if (N == TEXT("pufferfish")) return 0.1f + 0.1f * Scale; // PufferfishRenderer.java:37-39 getShadowRadius: Scale carries the puff state
	const float* V = R.Find(N);
	if (bBaby) Scale *= N == TEXT("strider") || N == TEXT("villager") ? 0.5f : N == TEXT("turtle") ? 0.83f : 1.0f; // StriderRenderer, VillagerRenderer, TurtleRenderer getShadowRadius
	return V ? *V * Scale : 0.0f; // unset field = 0 (EntityRenderer.java:41), no shadow at :288
}