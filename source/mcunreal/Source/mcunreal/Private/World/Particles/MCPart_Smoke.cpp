// SmokeParticle.java and friends, 1:1: smoke, large_smoke, white_smoke, ash, white_ash, dust_plume, noxious_gas, noxious_gas_cloud,
// geyser family, campfire smoke, flame family, soul, lava, poof, spit, snowflake.
#include "World/Particles/MCParticleCore.h"

using namespace mcp;

namespace
{
	// ARGB.red/green/blue(12235202) / 255.0F, the COLOR_RGB24 of WhiteSmokeParticle.java:9, WhiteAshParticle.java:9, DustPlumeParticle.java:9
	inline float AshR() { return (12235202 >> 16 & 255) / 255.0f; }
	inline float AshG() { return (12235202 >> 8 & 255) / 255.0f; }
	inline float AshB() { return (12235202 & 255) / 255.0f; }

	class SmokeParticle : public BaseAshSmokeParticle // SmokeParticle.java:7
	{
	public:
		SmokeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, 0.1f, 0.1f, 0.1f, XA, YA, ZA, Scale, Sprites, 0.3f, 8, -0.1f, true) {} // :19
	};

	Particle* SmokeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SmokeParticle.Provider :29-41
	{
		return new SmokeParticle(Level, X, Y, Z, XA, YA, ZA, 1.0f, Sprites); // :40
	}

	class LargeSmokeParticle : public SmokeParticle // LargeSmokeParticle.java:7
	{
	public:
		LargeSmokeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SmokeParticle(Level, X, Y, Z, XA, YA, ZA, 2.5f, Sprites) {} // :11
	};

	Particle* LargeSmokeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // LargeSmokeParticle.Provider :21-33
	{
		return new LargeSmokeParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :32
	}

	class WhiteSmokeParticle : public BaseAshSmokeParticle // WhiteSmokeParticle.java:7
	{
	public:
		WhiteSmokeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, 0.1f, 0.1f, 0.1f, XA, YA, ZA, Scale, Sprites, 0.3f, 8, -0.1f, true) // :21
		{
			rCol = 0.7294118f; // :22
			gCol = 0.69411767f; // :23
			bCol = 0.7607843f; // :24
		}
	};

	Particle* WhiteSmokeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // WhiteSmokeParticle.Provider :34-46
	{
		return new WhiteSmokeParticle(Level, X, Y, Z, XA, YA, ZA, 1.0f, Sprites); // :45
	}

	class AshParticle : public BaseAshSmokeParticle // AshParticle.java:7
	{
	public:
		AshParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, 0.1f, -0.1f, 0.1f, XA, YA, ZA, Scale, Sprites, 0.5f, 20, 0.1f, false) {} // :19
	};

	Particle* AshProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // AshParticle.Provider :29-41
	{
		return new AshParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, 1.0f, Sprites); // :40 zero velocity, xAux ignored
	}

	class WhiteAshParticle : public BaseAshSmokeParticle // WhiteAshParticle.java:8
	{
	public:
		WhiteAshParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, 0.1f, -0.1f, 0.1f, XA, YA, ZA, Scale, Sprites, 0.0f, 20, 0.0125f, false) // :22
		{
			rCol = AshR(); // :23 ARGB.red(12235202) / 255.0F
			gCol = AshG(); // :24
			bCol = AshB(); // :25
		}
	};

	Particle* WhiteAshProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // WhiteAshParticle.Provider :35-50
	{
		const float RD1 = 2.0f * random.NextFloat() - 1.0f; // :46 randomDirection, first call
		const float RD2 = 2.0f * random.NextFloat() - 1.0f; // :46 randomDirection, second call
		const double XA = RD1 * -1.9 * RD2 * 0.1; // was float literals -1.9f/0.1f, Java literals are double, WhiteAshParticle.java:46
		const float F1 = random.NextFloat(); // :47 first call
		const float F2 = random.NextFloat(); // :47 second call
		const double YA = F1 * -0.5 * F2 * 0.1 * 5.0; // was float literals -0.5f/0.1f/5.0f, Java literals are double, WhiteAshParticle.java:47
		const float RD3 = 2.0f * random.NextFloat() - 1.0f; // :48
		const float RD4 = 2.0f * random.NextFloat() - 1.0f; // :48
		const double ZA = RD3 * -1.9 * RD4 * 0.1; // was float literals -1.9f/0.1f, Java literals are double, WhiteAshParticle.java:48
		return new WhiteAshParticle(Level, X, Y, Z, XA, YA, ZA, 1.0f, Sprites); // :49
	}

	class DustPlumeParticle : public BaseAshSmokeParticle // DustPlumeParticle.java:8
	{
	public:
		DustPlumeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, 0.7f, 0.6f, 0.7f, XA, YA + 0.15f, ZA, Scale, Sprites, 0.5f, 7, 0.5f, false) // :22 ya + 0.15F promotes to double
		{
			const float ColorShift = random.NextFloat() * 0.2f; // :23
			rCol = AshR() - ColorShift; // :24
			gCol = AshG() - ColorShift; // :25
			bCol = AshB() - ColorShift; // :26
		}
		void tick() override // :29-34
		{
			gravity = 0.88f * gravity; // :31
			friction = 0.92f * friction; // :32
			BaseAshSmokeParticle::tick(); // :33
		}
	};

	Particle* DustPlumeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // DustPlumeParticle.Provider :43-55
	{
		return new DustPlumeParticle(Level, X, Y, Z, XA, YA, ZA, 1.0f, Sprites); // :54
	}

	class NoxiousGasParticle : public BaseAshSmokeParticle // NoxiousGasParticle.java:7
	{
	public:
		NoxiousGasParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, 0.1f, 0.1f, 0.1f, XA, YA, ZA, Scale, Sprites, 0.3f, 5, -0.02f, true) // :21
		{
			rCol = 1.0f; // :22
			gCol = 1.0f; // :23
			bCol = 1.0f; // :24
			lifetime = (int32)(6.0 / (random.NextFloat() * 0.5 + 0.5) * Scale); // :25 0.5/0.5 are double literals, double arithmetic then truncate
			fadeOutStartingPoint = lifetime / 2.0f; // :26 int / float
		}
		void tick() override // :29-36
		{
			BaseAshSmokeParticle::tick(); // :30
			if (age > fadeOutStartingPoint) // :32 int > float
			{
				const float FramesSinceFadeOutStart = age - fadeOutStartingPoint; // :33 int - float
				setAlpha((lifetime - FramesSinceFadeOutStart) / lifetime); // :34 float / int
			}
		}
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :38-41
	private:
		float fadeOutStartingPoint; // :8
	};

	Particle* NoxiousGasProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // NoxiousGasParticle.Provider :50-62
	{
		return new NoxiousGasParticle(Level, X, Y, Z, XA, YA, ZA, 3.0f, Sprites); // :61
	}

	// NoxiousGasCloudParticle.java:13. canBeReachedByNoxiousGas: PotentSulfurBlockEntity.java:228-251.
	class NoxiousGasCloudParticle : public NoRenderParticle
	{
	public:
		NoxiousGasCloudParticle(ClientLevel& Level, double X, double Y, double Z) : NoRenderParticle(Level, X, Y, Z) // :16-19
		{
			lifetime = 20; // :18 PARTICLE_TICKS is 2 but lifetime is 20
		}
		void tick() override // :21-31
		{
			NoRenderParticle::tick(); // :22
			if (age % 2 == 0) // :24
			{
				const int32 SX = FMath::FloorToInt(x), SY = FMath::FloorToInt(y), SZ = FMath::FloorToInt(z); // :25 BlockPos.containing(x, y, z)
				// :33-38 pickRandomParticleSpawnPoint, level.getRandom()
				RandomSource& LR = level.getRandom(); // :34
				const float HX = LR.NextFloat() - 0.5f; // :35 first call
				const float HZ = LR.NextFloat() - 0.5f; // :35 second call
				const double Len = FMath::Sqrt((double)HX * HX + (double)HZ * HZ); // :35 normalize: sqrt(x*x + y*y + z*z), y is 0
				const FVector Dir = Len < (double)1.0E-5f ? FVector::ZeroVector : FVector(HX / Len, 0.0, HZ / Len); // :89 Vec3.java: dist < 1.0E-5F ? ZERO : scaled
				const float Distance = LR.NextFloat() * 3.0f; // :36 third call
				const FVector Pos = FVector(SX + 0.5, SY + 0.5, SZ + 0.5) + Dir * (double)Distance - FVector(0.0, 0.25, 0.0); // :37 atCenterOf.add(scale).subtract
				if (CanBeReachedByNoxiousGas(level, SX, SY, SZ, Pos)) // :27-29
				level.addAlwaysVisibleParticle(ParticleOptions(TEXT("noxious_gas")), Pos.X, Pos.Y, Pos.Z, 0.0, 0.0, 0.0); // :28, :40-42 spawnNoxiousGasParticle: NOXIOUS_GAS, 0, 0, 0
			}
		}
	private:
		// PotentSulfurBlockEntity.java:228-242 canBeReachedByNoxiousGas
		static bool CanBeReachedByNoxiousGas(ClientLevel& Level, int32 SX, int32 SY, int32 SZ, const FVector& Pos)
		{
			const uint32 State = Level.getBlockState(Pos.X, Pos.Y, Pos.Z); // :229 blockPos = BlockPos.containing(pos), :231 getBlockState(blockPos)
			// :203-205 isGeyserPassableBlock: !isAir && !is(Blocks.WATER) ? collisionShape.isEmpty : true. getCollisionTop is -INFINITY when the shape is empty.
			const bool bPassable = Level.isAirState(State) || Level.isBlock(State, TEXT("water")) || Level.getCollisionTop(Pos.X, Pos.Y, Pos.Z) == -INFINITY;
			if (!bPassable) return false; // :231-233
			const double DX = Pos.X - (SX + 0.5), DY = Pos.Y - (SY + 0.5), DZ = Pos.Z - (SZ + 0.5); // :235 Vec3.atCenterOf(sourceBlock)
			if (DX * DX + DY * DY + DZ * DZ > 9.0) return false; // :235-237 distanceToSqr > 9.0
			const FVector BelowSource(SX + 0.5, SY - 0.5, SZ + 0.5); // :239 atCenterOf(sourceBlock.below())
			const FVector BelowPos(Pos.X, Pos.Y - 1.0, Pos.Z); // :240 pos.with(Axis.Y, pos.y - 1.0)
			if (!(Level.getFluid(BelowPos.X, BelowPos.Y, BelowPos.Z) == 1 && Level.isFluidSource(BelowPos.X, BelowPos.Y, BelowPos.Z))) return false; // :241, :244-246 isWater: source of WATER
			return !HaveLineOfSight(Level, BelowSource, BelowPos); // :241, :248-251 haveLineOfSight: clip a->b, hitType != BLOCK
		}
		// :248-251 level.clip(ClipContext(a, b, COLLIDER, NONE)) != BLOCK: sampled with the column-top proxy of ClientLevel.getCollisionTop
		static bool HaveLineOfSight(ClientLevel& Level, const FVector& A, const FVector& B)
		{
			for (int32 I = 1; I < 16; ++I)
			{
				const double T = (double)I / 16.0;
				const FVector P(FMath::Lerp(A.X, B.X, T), FMath::Lerp(A.Y, B.Y, T), FMath::Lerp(A.Z, B.Z, T));
				if (P.Y <= Level.getCollisionTop(FMath::FloorToDouble(P.X) + 0.5, FMath::FloorToDouble(P.Y) + 0.5, FMath::FloorToDouble(P.Z) + 0.5)) return true; // inside a colliding block
			}
			return false;
		}
	};

	Particle* NoxiousGasCloudProvider(const ParticleOptions&, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // NoxiousGasCloudParticle.Provider :44-58
	{
		return new NoxiousGasCloudParticle(Level, X, Y, Z); // :56
	}

	class GeyserBaseParticle : public BaseAshSmokeParticle // GeyserBaseParticle.java:7
	{
	public:
		// :16-27: burstImpulse = burstImpulseBase + 0.25F * waterBlocks; size = 3.0F + 0.125F * waterBlocks; no random calls, so inlined
		GeyserBaseParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, int32 WaterBlocks, float BurstImpulseBase, const SpriteSet& Sprites)
			: BaseAshSmokeParticle(Level, X, Y, Z, BurstImpulseBase + 0.25f * WaterBlocks, BurstImpulseBase + 0.25f * WaterBlocks, BurstImpulseBase + 0.25f * WaterBlocks, XA, YA, ZA, 3.0f + 0.125f * WaterBlocks, Sprites, 0.0f, 0, 0.0f, true) // :28-30
		{
			friction = 0.725f; // :31 FRICTION
			rCol = 1.0f; // :32
			gCol = 1.0f; // :33
			bCol = 1.0f; // :34
			yd = FMath::Abs(yd);
			const float LifetimeFactor = 0.8f + 0.2f * Level.getRandom().NextFloat(); // :36 level.getRandom, not the particle's random
			lifetime = (int32)(25.0f * LifetimeFactor); // :37 MAX_LIFETIME
		}
	};

	Particle* GeyserBaseProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // GeyserBaseParticle.Provider :47-62
	{
		const double RX = X + (random.NextFloat() - 0.5f) * 0.5f; // :58 RANDOM_SPAWN_SPREAD
		const double RY = Y + (random.NextFloat() - 0.5f) * 0.5f + 0.2f; // :59 SPAWN_OFFSET_Y
		const double RZ = Z + (random.NextFloat() - 0.5f) * 0.5f; // :60
		return new GeyserBaseParticle(Level, RX, RY, RZ, XA, YA, ZA, Options.WaterBlocks, Options.BaseScale, Sprites); // :61 burstImpulseBase comes from the geyser_base/geyser_poof options
	}

	class GeyserPlumeParticle : public SingleQuadParticle // GeyserPlumeParticle.java:8
	{
	public:
		GeyserPlumeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const ParticleOptions& Options, const SpriteSet& SpriteSetArg)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, SpriteSetArg.first()), sprites(SpriteSetArg) // :40
		{
			const int32 PlumeHeight = 5 * FMath::Max(1, Options.WaterBlocks); // :41
			hasPhysics = true; // :42
			speedUpWhenYMotionIsBlocked = true; // :43
			lifetime = PlumeHeight * 5; // :44
			yd = 0.0; // :45
			startY = Y; // :46
			maxY = startY + PlumeHeight - 1.0; // :47
			horizontalSprayX = (Level.getRandom().NextFloat() - 0.5f) * 0.2f; // :48 INITIAL_SPRAY_SPREAD, level random
			horizontalSprayZ = (Level.getRandom().NextFloat() - 0.5f) * 0.2f; // :49
			friction = 1.0f; // :50 NO_FRICTION
			initialPropulsion = (Options.WaterBlocks == 1 ? 1.5f : 1.0f) * PlumeHeight * 1.45f; // :51 float chain
			gravity = -initialPropulsion; // :52
			const float InitiallyRandomizedSize = quadSize * 0.75f; // :53
			minSize = InitiallyRandomizedSize * (2.0f + PlumeHeight / 8.0f); // :54 MIN_SCALE_FACTOR
			maxSize = InitiallyRandomizedSize * (3.0f + PlumeHeight / 8.0f); // :55 MAX_SCALE_FACTOR
			quadSize = minSize; // :56
			setSpriteFromAge(sprites); // :58
		}
		void tick() override // :61-77
		{
			SingleQuadParticle::tick(); // :62
			if (!done && (yd < 0.0 || y > maxY || y == yo)) // :64
			{
				lifetime = FMath::Min(lifetime, age + 5); // :65 REMAINING_FRAMES_AFTER_REACHING_MAX_HEIGHT
				friction = 0.0f; // :66 MAX_FRICTION
				done = true; // :67
			}
			const double YProgressLinear = FMath::Clamp((y - startY) / (maxY - startY), 0.0, 1.0); // :70 Math.clamp
			const double YProgressExponential = FMath::Pow(YProgressLinear, 3.0); // :71 Math.pow, GRAVITY_EXPONENT
			gravity = initialPropulsion * (float)YProgressExponential * 0.12f; // :72 float chain, GRADUAL_GRAVITY_FACTOR
			xd = YProgressLinear * horizontalSprayX; // :73 double * float
			zd = YProgressLinear * horizontalSprayZ; // :74
			setSpriteFromAge(sprites); // :75
			quadSize = minSize + (float)(YProgressLinear * (maxSize - minSize)); // :76
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :79-82
	private:
		const SpriteSet& sprites; // :19
		double startY; // :20
		double maxY; // :21
		float initialPropulsion; // :22
		float horizontalSprayX; // :23
		float horizontalSprayZ; // :24
		float minSize; // :25
		float maxSize; // :26
		bool done; // :27
	};

	Particle* GeyserPlumeProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // GeyserPlumeParticle.Provider :91-106
	{
		const double RX = X + (random.NextFloat() - 0.5f) * 0.2f; // :102 INITIAL_SPRAY_SPREAD
		const double RY = Y + random.NextFloat(); // :103
		const double RZ = Z + (random.NextFloat() - 0.5f) * 0.2f; // :104
		return new GeyserPlumeParticle(Level, RX, RY, RZ, XA, YA, ZA, Options, Sprites); // :105
	}

	class GeyserEruptionParticle : public NoRenderParticle // GeyserEruptionParticle.java:10
	{
	public:
		GeyserEruptionParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const ParticleOptions& Options)
			: NoRenderParticle(Level, X, Y, Z), waterBlocks(Options.WaterBlocks), xa(XA), ya(YA), za(ZA) // :35-39, init list in declaration order
		{
			lifetime = 20; // :40
			plumeParticle = ParticleOptions(TEXT("geyser_plume")); plumeParticle.WaterBlocks = waterBlocks; // :41
			baseParticle = ParticleOptions(TEXT("geyser_base")); baseParticle.WaterBlocks = waterBlocks; baseParticle.BaseScale = 1.5f; // :42 BASE_BURST_IMPULSE
			poofParticle = ParticleOptions(TEXT("geyser_poof")); poofParticle.WaterBlocks = waterBlocks; poofParticle.BaseScale = 2.0f; // :43 POOF_BURST_IMPULSE
		}
		void tick() override // :46-64
		{
			NoRenderParticle::tick(); // :48
			if (age % 2 == 0) // :49 BASE_PARTICLE_FREQUENCY
				for (int32 I = 0; I < 2; ++I) level.addParticle(baseParticle, x, y, z, xa, ya, za); // :50-53 BASE_PARTICLE_AMOUNT
			for (int32 I = 0; I < waterBlocks + 2; ++I) level.addParticle(plumeParticle, x, y, z, xa, ya, za); // :55-57
			if (age % 10 == 0) // :59 POOF_PARTICLE_FREQUENCY
				for (int32 I = 0; I < 20; ++I) level.addParticle(poofParticle, x, y, z, xa, ya, za); // :60-63 POOF_PARTICLE_AMOUNT
		}
	private:
		int32 waterBlocks; // :17
		double xa; // :18
		double ya; // :19
		double za; // :20
		ParticleOptions plumeParticle; // :21
		ParticleOptions baseParticle; // :22
		ParticleOptions poofParticle; // :23
	};

	Particle* GeyserEruptionProvider(const ParticleOptions& Options, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // GeyserEruptionParticle.Provider :67-79
	{
		return new GeyserEruptionParticle(Level, X, Y, Z, XA, YA, ZA, Options); // :78
	}

	class CampfireSmokeParticle : public SingleQuadParticle // CampfireSmokeParticle.java:8
	{
	public:
		CampfireSmokeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, bool bSignalFire, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite) // :20
		{
			scale(3.0f); // :21
			setSize(0.25f, 0.25f); // :22
			lifetime = bSignalFire ? random.NextIntBound(50) + 280 : random.NextIntBound(50) + 80; // :23-28 random.NextIntBound(50)
			gravity = 3.0e-6f; // :29 3.0E-6F
			xd = XA; // :30
			yd = YA + random.NextFloat() / 500.0f; // :31 float / float, then double + float
			zd = ZA; // :32
		}
		void tick() override // :35-51, does not call the base
		{
			xo = x; yo = y; zo = z; // :37-39
			if (age++ < lifetime && !(alpha <= 0.0f)) // :40 age++ before the compare, as in Java
			{
				const float D1 = random.NextFloat(); // :41 first call
				const bool B1 = NextBool(random); // :41 second call
				xd = xd + D1 / 5000.0f * (B1 ? 1 : -1); // :41
				const float D2 = random.NextFloat(); // :42 third call
				const bool B2 = NextBool(random); // :42 fourth call
				zd = zd + D2 / 5000.0f * (B2 ? 1 : -1); // :42
				yd = yd - gravity; // :43
				move(xd, yd, zd); // :44
				if (age >= lifetime - 60 && alpha > 0.01f) alpha -= 0.015f; // :45-47
			}
			else remove(); // :48-50
		}
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :53-56
	};

	Particle* CampfireCosyProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // CampfireSmokeParticle.CosyProvider :65-79
	{
		CampfireSmokeParticle* P = new CampfireSmokeParticle(Level, X, Y, Z, XA, YA, ZA, false, Sprites.get(random)); // :76 sprites.get(random) is the constructor argument
		P->setAlpha(0.9f); // :77
		return P; // :78
	}

	Particle* CampfireSignalProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // CampfireSmokeParticle.SignalProvider :89-103
	{
		CampfireSmokeParticle* P = new CampfireSmokeParticle(Level, X, Y, Z, XA, YA, ZA, true, Sprites.get(random)); // :100
		P->setAlpha(0.95f); // :101
		return P; // :102
	}

	class FlameParticle : public RisingParticle // FlameParticle.java:9
	{
	public:
		FlameParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, const TextureAtlasSprite* Sprite)
			: RisingParticle(Level, X, Y, Z, XDA, YDA, ZDA, Sprite) {} // :13
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :16-19
		void move(double XA, double YA, double ZA) override // :21-25
		{
			setBoundingBox(getBoundingBox().move(XA, YA, ZA)); // :23
			setLocationFromBoundingbox(); // :24
		}
		float getQuadSize(float A) override // :27-31
		{
			const float S = (age + A) / lifetime; // :29 int + float / int
			return quadSize * (1.0f - S * S * 0.5f); // :30
		}
		int32 getLightCoords(float A) override { return addSmoothBlockEmission(SingleQuadParticle::getLightCoords(A), (age + A) / lifetime); } // :33-36
	};

	Particle* FlameProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // FlameParticle.Provider :45-57
	{
		return new FlameParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :56
	}

	Particle* SmallFlameProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // FlameParticle.SmallFlameProvider :67-81
	{
		FlameParticle* P = new FlameParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :78
		P->scale(0.5f); // :79
		return P; // :80
	}

	class EmissiveRisingParticle : public RisingParticle // EmissiveRisingParticle.java:8
	{
	public:
		EmissiveRisingParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, const SpriteSet& SpriteSetArg)
			: RisingParticle(Level, X, Y, Z, XDA, YDA, ZDA, SpriteSetArg.first()), sprites(SpriteSetArg) // :15-16
		{
			scale(1.5f); // :17
			setSpriteFromAge(sprites); // :18
		}
		int32 getLightCoords(float A) override { return isGlowing ? withBlock(SingleQuadParticle::getLightCoords(A), 15) : SingleQuadParticle::getLightCoords(A); } // :21-24
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :26-29
		void tick() override // :31-35
		{
			RisingParticle::tick(); // :33
			setSpriteFromAge(sprites); // :34
		}
		const SpriteSet& sprites; // :9 private final SpriteSet sprites; public here for the providers
		bool isGlowing = false; // :10 protected boolean isGlowing, false by default in Java
	};

	Particle* EmissiveProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // EmissiveRisingParticle.EmissiveProvider :44-59
	{
		EmissiveRisingParticle* P = new EmissiveRisingParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :55 the whole SpriteSet, no sprite picked
		P->setAlpha(1.0f); // :56
		P->isGlowing = true; // :57
		return P; // :58
	}

	Particle* EmissiveRisingProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // EmissiveRisingParticle.Provider :69-83
	{
		EmissiveRisingParticle* P = new EmissiveRisingParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :80
		P->setAlpha(1.0f); // :81
		return P; // :82
	}

	class LavaParticle : public SingleQuadParticle // LavaParticle.java:10
	{
	public:
		LavaParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :12
		{
			gravity = 0.75f; // :13
			friction = 0.999f; // :14
			xd *= 0.8f; // :15 double *= float
			yd *= 0.8f; // :16
			zd *= 0.8f; // :17
			yd = random.NextFloat() * 0.4f + 0.05f; // :18 first random call
			const float QS = random.NextFloat(); // :19 second call
			quadSize = quadSize * (QS * 2.0f + 0.2f); // :19
			lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)); // :20 third call, 0.8/0.2 double literals, truncate
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :23-26
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :28-31
		float getQuadSize(float A) override // :33-37
		{
			const float S = (age + A) / lifetime; // :35
			return quadSize * (1.0f - S * S); // :36
		}
		void tick() override // :39-48
		{
			SingleQuadParticle::tick(); // :40
			if (!removed) // :42
			{
				const float Odds = (float)age / lifetime; // :43 float cast then division
				if (random.NextFloat() > Odds) level.addParticle(ParticleOptions(TEXT("smoke")), x, y, z, xd, yd, zd); // :44-46 ParticleTypes.SMOKE
			}
		}
	};

	Particle* LavaProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // LavaParticle.Provider :57-69
	{
		return new LavaParticle(Level, X, Y, Z, Sprites.get(random)); // :68
	}

	class ExplodeParticle : public SingleQuadParticle // ExplodeParticle.java:7
	{
	public:
		ExplodeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& SpriteSetArg)
			: SingleQuadParticle(Level, X, Y, Z, SpriteSetArg.first()), sprites(SpriteSetArg) // :13-16
		{
			gravity = -0.1f; // :14
			friction = 0.9f; // :15
			xd = XA + (random.NextFloat() * 2.0f - 1.0f) * 0.05f; // :17 one call per statement
			yd = YA + (random.NextFloat() * 2.0f - 1.0f) * 0.05f; // :18
			zd = ZA + (random.NextFloat() * 2.0f - 1.0f) * 0.05f; // :19
			const float Col = random.NextFloat() * 0.3f + 0.7f; // :20
			rCol = Col; // :21
			gCol = Col; // :22
			bCol = Col; // :23
			const float QA = random.NextFloat(); // :24 first of the two calls, Java order left to right
			const float QB = random.NextFloat(); // :24 second
			quadSize = 0.1f * (QA * QB * 6.0f + 1.0f); // :24
			lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)) + 2; // :25 0.8/0.2 double literals
			setSpriteFromAge(sprites); // :26
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :29-32
		void tick() override // :34-38
		{
			SingleQuadParticle::tick(); // :36
			setSpriteFromAge(sprites); // :37
		}
	private:
		const SpriteSet& sprites; // :8
	};

	Particle* ExplodeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // ExplodeParticle.Provider :47-59
	{
		return new ExplodeParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :58
	}

	class SpitParticle : public ExplodeParticle // SpitParticle.java:7
	{
	public:
		SpitParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: ExplodeParticle(Level, X, Y, Z, XA, YA, ZA, Sprites) // :11
		{
			gravity = 0.5f; // :12
		}
	};

	Particle* SpitProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SpitParticle.Provider :22-34
	{
		return new SpitParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :33
	}

	class SnowflakeParticle : public SingleQuadParticle // SnowflakeParticle.java:7
	{
	public:
		SnowflakeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& SpriteSetArg)
			: SingleQuadParticle(Level, X, Y, Z, SpriteSetArg.first()), sprites(SpriteSetArg) // :13-16
		{
			gravity = 0.225f; // :14
			friction = 1.0f; // :15
			xd = XA + (random.NextFloat() * 2.0f - 1.0f) * 0.05f; // :17
			yd = YA + (random.NextFloat() * 2.0f - 1.0f) * 0.05f; // :18
			zd = ZA + (random.NextFloat() * 2.0f - 1.0f) * 0.05f; // :19
			const float QA = random.NextFloat(); // :20 first of the two calls
			const float QB = random.NextFloat(); // :20 second
			quadSize = 0.1f * (QA * QB * 1.0f + 1.0f); // :20
			lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)) + 2; // :21 0.8/0.2 double literals
			setSpriteFromAge(sprites); // :22
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :25-28
		void tick() override // :30-37
		{
			SingleQuadParticle::tick(); // :32
			setSpriteFromAge(sprites); // :33
			xd *= 0.95f; // :34 double *= float
			yd *= 0.9f; // :35
			zd *= 0.95f; // :36
		}
	private:
		const SpriteSet& sprites; // :8
	};

	Particle* SnowflakeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SnowflakeParticle.Provider :46-60
	{
		SnowflakeParticle* P = new SnowflakeParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :57
		P->setColor(0.923f, 0.964f, 0.999f); // :58
		return P; // :59
	}
}

// ParticleResources.java bootstrap: smoke :145, large_smoke :137, white_smoke :146, ash :162, white_ash :169, dust_plume :193,
// noxious_gas :83, noxious_gas_cloud :84, geyser :85, geyser_base :86, geyser_poof :87, geyser_plume :88, campfire_cosy_smoke :89,
// campfire_signal_smoke :90, flame :123, copper_fire_flame :93, soul_fire_flame :129, small_flame :170, sculk_soul :125, soul :128,
// lava :138, poof :142, spit :149, snowflake :148.
void MCPart_RegisterSmoke(mcp::FRegister Reg)
{
	Reg(TEXT("smoke"), &SmokeProvider);
	Reg(TEXT("large_smoke"), &LargeSmokeProvider);
	Reg(TEXT("white_smoke"), &WhiteSmokeProvider);
	Reg(TEXT("ash"), &AshProvider);
	Reg(TEXT("white_ash"), &WhiteAshProvider);
	Reg(TEXT("dust_plume"), &DustPlumeProvider);
	Reg(TEXT("noxious_gas"), &NoxiousGasProvider);
	Reg(TEXT("noxious_gas_cloud"), &NoxiousGasCloudProvider);
	Reg(TEXT("geyser"), &GeyserEruptionProvider);
	Reg(TEXT("geyser_base"), &GeyserBaseProvider);
	Reg(TEXT("geyser_poof"), &GeyserBaseProvider); // :87 the same provider as geyser_base
	Reg(TEXT("geyser_plume"), &GeyserPlumeProvider);
	Reg(TEXT("campfire_cosy_smoke"), &CampfireCosyProvider);
	Reg(TEXT("campfire_signal_smoke"), &CampfireSignalProvider);
	Reg(TEXT("flame"), &FlameProvider);
	Reg(TEXT("copper_fire_flame"), &FlameProvider); // :93 the same provider as flame
	Reg(TEXT("soul_fire_flame"), &FlameProvider); // :129 the same provider as flame
	Reg(TEXT("small_flame"), &SmallFlameProvider);
	Reg(TEXT("sculk_soul"), &EmissiveProvider);
	Reg(TEXT("soul"), &EmissiveRisingProvider);
	Reg(TEXT("lava"), &LavaProvider);
	Reg(TEXT("poof"), &ExplodeProvider);
	Reg(TEXT("spit"), &SpitProvider);
	Reg(TEXT("snowflake"), &SnowflakeProvider);
}