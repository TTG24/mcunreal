// DripParticle.java 1:1: dripping_*, falling_* (not falling_dust) and landing_* particles: lava, water, honey, nectar, spore blossom, obsidian tear, dripstone.
#include "World/Particles/MCParticleCore.h"

using namespace mcp;

namespace
{
	// Fluids: EMPTY, WATER, LAVA; ClientLevel.getFluid: 0 empty, 1 water, 2 lava
	constexpr int32 FLUID_EMPTY = 0, FLUID_WATER = 1, FLUID_LAVA = 2;

	class DripParticle : public SingleQuadParticle // DripParticle.java:19
	{
	public:
		DripParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), fluidType(FluidT) // :23-28 Java field `type`
		{
			setSize(0.01f, 0.01f); // :25
			gravity = 0.06f; // :26
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :35-37
		int32 getLightCoords(float A) override { return isGlowing ? withBlock(SingleQuadParticle::getLightCoords(A), 15) : SingleQuadParticle::getLightCoords(A); } // :40-42
		void tick() override // :45-67
		{
			xo = x; yo = y; zo = z; // :46-48
			preMoveUpdate(); // :49
			if (!removed)
			{
				yd = yd - gravity; // :51
				move(xd, yd, zd); // :52
				postMoveUpdate(); // :53
				if (!removed)
				{
					xd *= 0.98f; yd *= 0.98f; zd *= 0.98f; // :55-57
					if (fluidType != FLUID_EMPTY) // :58 Fluids.EMPTY
					{
						const double BlockY = FMath::FloorToDouble(y); // :59 BlockPos.containing, pos.getY()
						if (level.getFluid(x, y, z) == fluidType && y < BlockY + level.getFluidHeight(x, y, z)) remove(); // :60-63 fluidState.is(type) && y < pos.getY() + getHeight
					}
				}
			}
		}
		int32 fluidType; // :20 private final Fluid type; public here so the providers can set isGlowing
		bool isGlowing = false; // :21 protected boolean isGlowing
	protected:
		virtual void preMoveUpdate() { if (lifetime-- <= 0) remove(); } // :69-73
		virtual void postMoveUpdate() {} // :75-76
	};

	class FallingParticle : public DripParticle // :291-302
	{
	public:
		using DripParticle::DripParticle; // :292-294, no extra fields
	protected:
		void postMoveUpdate() override { if (onGround) remove(); } // :297-301
	};

	class DripHangParticle : public DripParticle // :100-132
	{
	public:
		DripHangParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const ParticleOptions& FallOpt, const TextureAtlasSprite* Sprite)
			: DripParticle(Level, X, Y, Z, FluidT, Sprite), FallingP(FallOpt) // :103-116
		{
			gravity *= 0.02f; // :114
			lifetime = 40; // :115
		}
	protected:
		void preMoveUpdate() override // :119-124
		{
			if (lifetime-- <= 0)
			{
				remove(); // :121
				level.addParticle(FallingP, x, y, z, xd, yd, zd); // :122
			}
		}
		void postMoveUpdate() override { xd *= 0.02; yd *= 0.02; zd *= 0.02; } // :127-131
	private:
		ParticleOptions FallingP; // :101 fallingParticle
	};

	class CoolingDripHangParticle : public DripHangParticle // :78-98
	{
	public:
		CoolingDripHangParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const ParticleOptions& FallOpt, const TextureAtlasSprite* Sprite)
			: DripHangParticle(Level, X, Y, Z, FluidT, FallOpt, Sprite) {} // :79-89
	protected:
		void preMoveUpdate() override // :92-97
		{
			rCol = 1.0f; // :93
			gCol = 16.0f / (40 - lifetime + 16); // :94 float division, lifetime before the decrement
			bCol = 4.0f / (40 - lifetime + 8); // :95
			DripHangParticle::preMoveUpdate(); // :96
		}
	};

	class DripLandParticle : public DripParticle // :134-139
	{
	public:
		DripLandParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const TextureAtlasSprite* Sprite)
			: DripParticle(Level, X, Y, Z, FluidT, Sprite) // :135-138
		{
			lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)); // :137
		}
	};

	class FallAndLandParticle : public FallingParticle // :265-289
	{
	public:
		FallAndLandParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const ParticleOptions& LandOpt, const TextureAtlasSprite* Sprite)
			: FallingParticle(Level, X, Y, Z, FluidT, Sprite), LandP(LandOpt) // :268-280
		{
			lifetime = (int32)(64.0 / (random.NextFloat() * 0.8 + 0.2)); // :278
		}
	protected:
		void postMoveUpdate() override // :283-288
		{
			if (onGround)
			{
				remove(); // :285
				level.addParticle(LandP, x, y, z, 0.0, 0.0, 0.0); // :286
			}
		}
		ParticleOptions LandP; // :266 protected final landParticle
	};

	class DripstoneFallAndLandParticle : public FallAndLandParticle // :141-164
	{
	public:
		DripstoneFallAndLandParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const ParticleOptions& LandOpt, const TextureAtlasSprite* Sprite)
			: FallAndLandParticle(Level, X, Y, Z, FluidT, LandOpt, Sprite) {} // :142-152
	protected:
		void postMoveUpdate() override // :155-163, does not call the base
		{
			if (onGround)
			{
				remove(); // :157
				level.addParticle(LandP, x, y, z, 0.0, 0.0, 0.0); // :158
				const TCHAR* Sound = fluidType == FLUID_LAVA ? TEXT("block.pointed_dripstone.drip_lava") : TEXT("block.pointed_dripstone.drip_water"); // :159 SoundEvents.java:389-390
				float Vol = randomBetween(random, 0.3f, 1.0f); // :160 Mth.randomBetween, after the addParticle
				level.playLocalSound(x, y, z, Sound, EMCSoundSource::Blocks, Vol, 1.0f, false); // :161
			}
		}
	};

	class HoneyFallAndLandParticle : public FallAndLandParticle // :304-326
	{
	public:
		HoneyFallAndLandParticle(ClientLevel& Level, double X, double Y, double Z, int32 FluidT, const ParticleOptions& LandOpt, const TextureAtlasSprite* Sprite)
			: FallAndLandParticle(Level, X, Y, Z, FluidT, LandOpt, Sprite) {} // :305-315
	protected:
		void postMoveUpdate() override // :318-325, does not call the base
		{
			if (onGround)
			{
				remove(); // :320
				level.addParticle(LandP, x, y, z, 0.0, 0.0, 0.0); // :321
				float Vol = randomBetween(random, 0.3f, 1.0f); // :322 Mth.randomBetween
				level.playLocalSound(x, y, z, TEXT("block.beehive.drip"), EMCSoundSource::Blocks, Vol, 1.0f, false); // :323 SoundEvents.java:143 BEEHIVE_DRIP
			}
		}
	};

	// Providers, DripParticle.java:166-661. sprites.get(random) runs before the constructor's own random calls.

	Particle* DripstoneLavaFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :173-188
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :184 first random call
		DripParticle* P = new DripstoneFallAndLandParticle(level, X, Y, Z, FLUID_LAVA, ParticleOptions(TEXT("landing_lava")), Spr); // :184 ParticleTypes.LANDING_LAVA
		P->isGlowing = true; // :185
		P->setColor(1.0f, 0.2857143f, 0.083333336f); // :186
		return P;
	}

	Particle* DripstoneLavaHangProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :198-215
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :210
		CoolingDripHangParticle* P = new CoolingDripHangParticle(level, X, Y, Z, FLUID_LAVA, ParticleOptions(TEXT("falling_dripstone_lava")), Spr); // :209-211 ParticleTypes.FALLING_DRIPSTONE_LAVA
		P->isGlowing = true; // :212
		return P;
	}

	Particle* DripstoneWaterFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :224-239
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :235
		DripParticle* P = new DripstoneFallAndLandParticle(level, X, Y, Z, FLUID_WATER, ParticleOptions(TEXT("splash")), Spr); // :235 ParticleTypes.SPLASH
		P->setColor(0.2f, 0.3f, 1.0f); // :236
		return P;
	}

	Particle* DripstoneWaterHangProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :248-263
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :259
		DripParticle* P = new DripHangParticle(level, X, Y, Z, FLUID_WATER, ParticleOptions(TEXT("falling_dripstone_water")), Spr); // :259 ParticleTypes.FALLING_DRIPSTONE_WATER
		P->setColor(0.2f, 0.3f, 1.0f); // :260
		return P;
	}

	Particle* HoneyFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :335-351
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :346
		DripParticle* P = new HoneyFallAndLandParticle(level, X, Y, Z, FLUID_EMPTY, ParticleOptions(TEXT("landing_honey")), Spr); // :346 ParticleTypes.LANDING_HONEY
		P->gravity = 0.01f; // :347
		P->setColor(0.582f, 0.448f, 0.082f); // :348
		return P;
	}

	Particle* HoneyHangProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :360-379
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :372
		DripParticle* P = new DripHangParticle(level, X, Y, Z, FLUID_EMPTY, ParticleOptions(TEXT("falling_honey")), Spr); // :371-373 ParticleTypes.FALLING_HONEY
		P->gravity *= 0.01f; // :374
		P->lifetime = 100; // :375
		P->setColor(0.622f, 0.508f, 0.082f); // :376
		return P;
	}

	Particle* HoneyLandProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :388-404
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :399
		DripParticle* P = new DripLandParticle(level, X, Y, Z, FLUID_EMPTY, Spr); // :399, constructor rolls its own random
		P->lifetime = (int32)(128.0 / (random.NextFloat() * 0.8 + 0.2)); // :400 the provider's random overwrites it
		P->setColor(0.522f, 0.408f, 0.082f); // :401
		return P;
	}

	Particle* LavaFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :413-429
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :424
		DripParticle* P = new FallAndLandParticle(level, X, Y, Z, FLUID_LAVA, ParticleOptions(TEXT("landing_lava")), Spr); // :424 ParticleTypes.LANDING_LAVA
		P->isGlowing = true; // :425
		P->setColor(1.0f, 0.2857143f, 0.083333336f); // :426
		return P;
	}

	Particle* LavaHangProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :438-455
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :450
		CoolingDripHangParticle* P = new CoolingDripHangParticle(level, X, Y, Z, FLUID_LAVA, ParticleOptions(TEXT("falling_lava")), Spr); // :449-451 ParticleTypes.FALLING_LAVA
		P->isGlowing = true; // :452
		return P;
	}

	Particle* LavaLandProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :464-480
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :475
		DripParticle* P = new DripLandParticle(level, X, Y, Z, FLUID_LAVA, Spr); // :475
		P->isGlowing = true; // :476
		P->setColor(1.0f, 0.2857143f, 0.083333336f); // :477
		return P;
	}

	Particle* NectarFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :489-506
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :500
		DripParticle* P = new FallingParticle(level, X, Y, Z, FLUID_EMPTY, Spr); // :500
		P->lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)); // :501 the provider's random
		P->gravity = 0.007f; // :502
		P->setColor(0.92f, 0.782f, 0.72f); // :503
		return P;
	}

	Particle* ObsidianTearFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :515-532
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :526
		DripParticle* P = new FallAndLandParticle(level, X, Y, Z, FLUID_EMPTY, ParticleOptions(TEXT("landing_obsidian_tear")), Spr); // :526 ParticleTypes.LANDING_OBSIDIAN_TEAR
		P->isGlowing = true; // :527
		P->gravity = 0.01f; // :528
		P->setColor(0.51171875f, 0.03125f, 0.890625f); // :529
		return P;
	}

	Particle* ObsidianTearHangProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :541-561
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :553
		DripParticle* P = new DripHangParticle(level, X, Y, Z, FLUID_EMPTY, ParticleOptions(TEXT("falling_obsidian_tear")), Spr); // :552-554 ParticleTypes.FALLING_OBSIDIAN_TEAR
		P->isGlowing = true; // :555
		P->gravity *= 0.01f; // :556
		P->lifetime = 100; // :557
		P->setColor(0.51171875f, 0.03125f, 0.890625f); // :558
		return P;
	}

	Particle* ObsidianTearLandProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :570-587
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :581
		DripParticle* P = new DripLandParticle(level, X, Y, Z, FLUID_EMPTY, Spr); // :581
		P->isGlowing = true; // :582
		P->lifetime = (int32)(28.0 / (random.NextFloat() * 0.8 + 0.2)); // :583 the provider's random overwrites the constructor's
		P->setColor(0.51171875f, 0.03125f, 0.890625f); // :584
		return P;
	}

	Particle* SporeBlossomFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :596-613
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :607 the provider's random
		DripParticle* P = new FallingParticle(level, X, Y, Z, FLUID_EMPTY, Spr); // :607
		P->lifetime = (int32)(64.0f / randomBetween(P->random, 0.1f, 0.9f)); // :608 Mth.randomBetween on the particle's own random, float division
		P->gravity = 0.005f; // :609
		P->setColor(0.32f, 0.5f, 0.22f); // :610
		return P;
	}

	Particle* WaterFallProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :622-637
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :633
		DripParticle* P = new FallAndLandParticle(level, X, Y, Z, FLUID_WATER, ParticleOptions(TEXT("splash")), Spr); // :633 ParticleTypes.SPLASH
		P->setColor(0.2f, 0.3f, 1.0f); // :634
		return P;
	}

	Particle* WaterHangProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // :646-661
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :657
		DripParticle* P = new DripHangParticle(level, X, Y, Z, FLUID_WATER, ParticleOptions(TEXT("falling_water")), Spr); // :657 ParticleTypes.FALLING_WATER
		P->setColor(0.2f, 0.3f, 1.0f); // :658
		return P;
	}
}

// ParticleResources.java registerProviders: dripping_lava :99, falling_lava :100, landing_lava :101, dripping_water :102, falling_water :103,
// dripping_honey :156, falling_honey :157, landing_honey :158, falling_nectar :159, falling_spore_blossom :160,
// dripping_obsidian_tear :165, falling_obsidian_tear :166, landing_obsidian_tear :167, dripping_dripstone_water :171, falling_dripstone_water :172,
// dripping_dripstone_lava :179, falling_dripstone_lava :180.
void MCPart_RegisterDrips(mcp::FRegister Reg)
{
	Reg(TEXT("dripping_lava"), &LavaHangProvider);
	Reg(TEXT("falling_lava"), &LavaFallProvider);
	Reg(TEXT("landing_lava"), &LavaLandProvider);
	Reg(TEXT("dripping_water"), &WaterHangProvider);
	Reg(TEXT("falling_water"), &WaterFallProvider);
	Reg(TEXT("dripping_honey"), &HoneyHangProvider);
	Reg(TEXT("falling_honey"), &HoneyFallProvider);
	Reg(TEXT("landing_honey"), &HoneyLandProvider);
	Reg(TEXT("falling_nectar"), &NectarFallProvider);
	Reg(TEXT("falling_spore_blossom"), &SporeBlossomFallProvider);
	Reg(TEXT("dripping_obsidian_tear"), &ObsidianTearHangProvider);
	Reg(TEXT("falling_obsidian_tear"), &ObsidianTearFallProvider);
	Reg(TEXT("landing_obsidian_tear"), &ObsidianTearLandProvider);
	Reg(TEXT("dripping_dripstone_water"), &DripstoneWaterHangProvider);
	Reg(TEXT("falling_dripstone_water"), &DripstoneWaterFallProvider);
	Reg(TEXT("dripping_dripstone_lava"), &DripstoneLavaHangProvider);
	Reg(TEXT("falling_dripstone_lava"), &DripstoneLavaFallProvider);
}