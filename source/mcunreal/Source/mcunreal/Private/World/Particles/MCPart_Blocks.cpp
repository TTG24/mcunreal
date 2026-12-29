// TerrainParticle.java, BlockMarker.java, FallingDustParticle.java, BreakingItemParticle.java, DustParticleBase.java, DustParticle.java,
// DustColorTransitionParticle.java, FallingParticle.java, FallingLeavesParticle.java, FireflyParticle.java, 1:1.
#include "MCUltra.h"
#include "Player/MCOptions.h"
#include "World/Particles/MCParticleCore.h"

using namespace mcp;

namespace
{
	// BlockPos.containing(x, y, z): floor of each coordinate.
	inline FVector DPos(double X, double Y, double Z) { return FVector(FMath::FloorToDouble(X), FMath::FloorToDouble(Y), FMath::FloorToDouble(Z)); }

	// ULTRA: bits of blocks and food are small cubes that tumble while they fly and come to lie flat. Way, bounce and how long they stay are Java's; only the picture differs
	class SolidBit : public SingleQuadParticle
	{
	public:
		using SingleQuadParticle::SingleQuadParticle;
		static bool Wanted() { return MCUltra_On() && GMCOptions.Get(TEXT("ultraParticles")) > 0.0; }
		void tick() override { SingleQuadParticle::tick(); TurnO = Turn; if (onGround) Turn *= 0.30f; else Turn += Speed; }
		void extract(QuadParticleRenderState& State, const Camera& Cam, float Pt) override
		{
			if (!Wanted()) { SingleQuadParticle::extract(State, Cam, Pt); return; }
			const float Was = quadSize; quadSize *= 0.72f * FMath::Clamp(((float)(lifetime - age) + 1.0f - Pt) / 4.0f, 0.02f, 1.0f); /* gets small in its last moments, as a piece that just went away left a shade behind in DLSS */ const float H = getQuadSize(Pt); const FQuat Q = FQuat(FVector(0, 1, 0), Yaw) * FQuat(Axis, (double)FMath::Lerp(TurnO, Turn, Pt)); const FVector C((xo + (x - xo) * Pt) - Cam.Position.X, (yo + (y - yo) * Pt) - Cam.Position.Y + H, (zo + (z - zo) * Pt) - Cam.Position.Z);
			static const FQuat Face[6] = { FQuat::Identity, FQuat(FVector(0, 1, 0), UE_DOUBLE_PI), FQuat(FVector(0, 1, 0), UE_DOUBLE_HALF_PI), FQuat(FVector(0, 1, 0), -UE_DOUBLE_HALF_PI), FQuat(FVector(1, 0, 0), UE_DOUBLE_HALF_PI), FQuat(FVector(1, 0, 0), -UE_DOUBLE_HALF_PI) };
			for (const FQuat& F : Face) { const FQuat R = Q * F; const FVector N = R.RotateVector(FVector(0, 0, H)); /* always all six: the smoothing finds a bit again by its number of corners */ extractRotatedQuad(State, R, (float)(C.X + N.X), (float)(C.Y + N.Y), (float)(C.Z + N.Z), Pt); } quadSize = Was;
		}
	private:
		FVector Axis = FVector(FMath::FRandRange(-1.0, 1.0), 0.0, FMath::FRandRange(-1.0, 1.0)).GetSafeNormal(1e-6, FVector(1, 0, 0)); double Yaw = FMath::FRandRange(0.0, 6.28); float Speed = FMath::FRandRange(0.35f, 0.9f) * (FMath::RandBool() ? 1.0f : -1.0f), Turn = FMath::FRandRange(0.0f, 1.5f), TurnO = Turn;
	};

	class TerrainParticle : public SolidBit // TerrainParticle.java:13
	{
	public:
		// :25-54, pos folded into block coordinates
		TerrainParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, uint32 State, int32 BX, int32 BY, int32 BZ)
			: SolidBit(Level, X, Y, Z, XA, YA, ZA, Level.getParticleSprite(State)), blockX(BX), blockY(BY), blockZ(BZ) // :36 getParticleMaterial(state).sprite()
		{
			gravity = 1.0f; // :38
			rCol = 0.6f; // :39
			gCol = 0.6f; // :40
			bCol = 0.6f; // :41
			if (Level.hasParticleTint(State)) // :42-48 getTintSource(blockState, 0) != null
			{
				const int32 Col = Level.getParticleTint(State, (double)blockX, (double)blockY, (double)blockZ); // :44 colorAsTerrainParticle(blockState, level, pos)
				rCol *= (Col >> 16 & 255) / 255.0f; // :45
				gCol *= (Col >> 8 & 255) / 255.0f; // :46
				bCol *= (Col & 255) / 255.0f; // :47
			}
			quadSize /= 2.0f; // :50
			uo = random.NextFloat() * 3.0f; // :51 first random call
			vo = random.NextFloat() * 3.0f; // :52 second
			layer = Layer::BY_SPRITE; // :53
		}
		Layer getLayer() const override { return layer; } // :56-59
		float getU0() override { return sprite->getU((uo + 1.0f) / 4.0f); } // :62-64
		float getU1() override { return sprite->getU(uo / 4.0f); } // :66-69
		float getV0() override { return sprite->getV(vo / 4.0f); } // :71-74
		float getV1() override { return sprite->getV((vo + 1.0f) / 4.0f); } // :76-79
	private:
		int32 blockX, blockY, blockZ; // :15 BlockPos pos
		float uo, vo; // :16-17
		Layer layer; // :14
	};

	// :81-95 createTerrainParticle
	Particle* CreateTerrainParticle(const ParticleOptions& Options, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA)
	{
		const uint32 State = Options.State; // :91
		return !Level.isAirState(State) && !Level.isMovingPiston(State) && Level.shouldSpawnTerrainParticles(State) // :92
			? new TerrainParticle(Level, X, Y, Z, XA, YA, ZA, State, (int32)FMath::FloorToDouble(X), (int32)FMath::FloorToDouble(Y), (int32)FMath::FloorToDouble(Z)) // :93 BlockPos.containing(x, y, z)
			: nullptr; // :94
	}

	Particle* TerrainBlockProvider(const ParticleOptions& Options, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // TerrainParticle.Provider :141-155
	{
		return CreateTerrainParticle(Options, Level, X, Y, Z, XA, YA, ZA); // :153
	}

	Particle* TerrainDustPillarProvider(const ParticleOptions& Options, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // TerrainParticle.DustPillarProvider :119-139
	{
		Particle* P = CreateTerrainParticle(Options, Level, X, Y, Z, XA, YA, ZA); // :131
		if (P)
		{
			const double G1 = random.NextGaussian() / 30.0; // :133 first call
			const double GY = YA + random.NextGaussian() / 2.0; // :133 second call
			const double G2 = random.NextGaussian() / 30.0; // :133 third call
			P->setParticleSpeed(G1, GY, G2); // :133
			P->setLifetime(random.NextIntBound(20) + 20); // :134 random.NextIntBound(20) + 20
		}
		return P; // :137
	}

	Particle* TerrainCrumblingProvider(const ParticleOptions& Options, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // TerrainParticle.CrumblingProvider :97-117
	{
		Particle* P = CreateTerrainParticle(Options, Level, X, Y, Z, XA, YA, ZA); // :109
		if (P)
		{
			P->setParticleSpeed(0.0, 0.0, 0.0); // :111
			P->setLifetime(random.NextIntBound(10) + 1); // :112 random.NextIntBound(10) + 1
		}
		return P; // :115
	}

	class BlockMarker : public SingleQuadParticle // BlockMarker.java:9
	{
	public:
		BlockMarker(ClientLevel& Level, double X, double Y, double Z, uint32 State)
			: SingleQuadParticle(Level, X, Y, Z, Level.getParticleSprite(State)) // :13 getParticleMaterial(state).sprite()
		{
			gravity = 0.0f; // :14
			lifetime = 80; // :15
			hasPhysics = false; // :16
			layer = Layer::BY_SPRITE; // :17
		}
		Layer getLayer() const override { return layer; } // :20-23
		float getQuadSize(float) override { return 0.5f; } // :25-28
	private:
		Layer layer; // :10
	};

	Particle* BlockMarkerProvider(const ParticleOptions& Options, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // BlockMarker.Provider :30-44
	{
		return new BlockMarker(Level, X, Y, Z, Options.State); // :42 option.getState()
	}

	class FallingDustParticle : public SingleQuadParticle // FallingDustParticle.java:14
	{
	public:
		FallingDustParticle(ClientLevel& Level, double X, double Y, double Z, float R, float G, float B, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, Sprites.first()), sprites(Sprites) // :21
		{
			rCol = R; // :23
			gCol = G; // :24
			bCol = B; // :25
			quadSize *= 0.67499995f;
			const int32 BaseLifetime = (int32)(32.0 / (random.NextFloat() * 0.8 + 0.2)); // :28 truncate, 0.8/0.2 double literals
			lifetime = (int32)FMath::Max((float)BaseLifetime * 0.9f, 1.0f); // :29 Math.max(baseLifetime * 0.9F, 1.0F)
			setSpriteFromAge(sprites); // :30
			rotSpeed = (random.NextFloat() - 0.5f) * 0.1f; // :31 second call
			roll = random.NextFloat() * 6.2831855f; // :32 third call, (float)(Math.PI * 2)
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :35-38
		float getQuadSize(float A) override { return quadSize * FMath::Clamp((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :40-43
		void tick() override // :45-64
		{
			xo = x; // :47
			yo = y; // :48
			zo = z; // :49
			if (age++ >= lifetime) // :50 age++ before the compare
				remove(); // :51
			else
			{
				setSpriteFromAge(sprites); // :53
				oRoll = roll; // :54
				roll = roll + PI_F * rotSpeed * 2.0f; // :55 (float)Math.PI * rotSpeed * 2.0F
				if (onGround) oRoll = roll = 0.0f; // :56-58
				move(xd, yd, zd); // :60
				yd -= 0.003f; // :61 double -= float
				yd = FMath::Max(yd, (double)-0.14f); // :62 Math.max(yd, -0.14F), both promote to double
			}
		}
	private:
		float rotSpeed; // :15
		const SpriteSet& sprites; // :16
	};

	Particle* FallingDustProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // FallingDustParticle.Provider :66-107
	{
		const uint32 State = Options.State; // :84
		if (!Level.isAirState(State) && Level.isInvisibleShape(State)) return nullptr; // :85-87 !isAir && getRenderShape() == RenderShape.INVISIBLE
		const FVector BPos = DPos(X, Y, Z); // :89 BlockPos.containing(x, y, z)
		const int32 Tint = Level.getDustColor(State, BPos.X, BPos.Y, BPos.Z); // :90-100 FallingBlock.getDustColor, tint source or map colour
		const float R = (Tint >> 16 & 255) / 255.0f; // :102
		const float G = (Tint >> 8 & 255) / 255.0f; // :103
		const float B = (Tint & 255) / 255.0f; // :104
		return new FallingDustParticle(Level, X, Y, Z, R, G, B, Sprites); // :105
	}

	class DustParticleBase : public SingleQuadParticle // DustParticleBase.java:6
	{
	public:
		DustParticleBase(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.first()), sprites(Sprites) // :20
		{
			friction = 0.96f; // :21
			speedUpWhenYMotionIsBlocked = true; // :22
			xd *= 0.1f; // :24 double *= float
			yd *= 0.1f; // :25
			zd *= 0.1f; // :26
			quadSize = quadSize * (0.75f * Scale); // :27 options.getScale()
			const int32 BaseLifetime = (int32)(8.0 / (random.NextDouble() * 0.8 + 0.2)); // :28 truncate, 0.8/0.2 double literals
			lifetime = (int32)FMath::Max((float)BaseLifetime * Scale, 1.0f); // :29 Math.max(baseLifetime * options.getScale(), 1.0F)
			setSpriteFromAge(sprites); // :30
		}
		float RandomizeColor(float Color, float BaseFactor) { return (random.NextFloat() * 0.2f + 0.8f) * Color * BaseFactor; } // :33-35
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :37-40
		float getQuadSize(float A) override { return quadSize * FMath::Clamp((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :42-45
		void tick() override // :47-51
		{
			Particle::tick(); // :49 super.tick(), SingleQuadParticle does not override tick
			setSpriteFromAge(sprites); // :50
		}
		const SpriteSet& sprites; // :7
	};

	class DustParticle : public DustParticleBase // DustParticle.java:8
	{
	public:
		DustParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const ParticleOptions& Options, const SpriteSet& Sprites)
			: DustParticleBase(Level, X, Y, Z, XA, YA, ZA, Scale, Sprites) // :20
		{
			const float BaseFactor = random.NextFloat() * 0.4f + 0.6f; // :21
			rCol = RandomizeColor(Options.red(), BaseFactor); // :23 randomizeColor(color.x(), baseFactor)
			gCol = RandomizeColor(Options.green(), BaseFactor); // :24
			bCol = RandomizeColor(Options.blue(), BaseFactor); // :25
		}
	};

	Particle* DustProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // DustParticle.Provider :28-48
	{
		return new DustParticle(Level, X, Y, Z, XA, YA, ZA, Options.Scale, Options, Sprites); // :46 options.getScale() goes to the base
	}

	class DustColorTransitionParticle : public DustParticleBase // DustColorTransitionParticle.java:10
	{
	public:
		DustColorTransitionParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, float Scale, const ParticleOptions& Options, const SpriteSet& Sprites)
			: DustParticleBase(Level, X, Y, Z, XA, YA, ZA, Scale, Sprites) // :25
		{
			const float BaseFactor = random.NextFloat() * 0.4f + 0.6f; // :26
			fromColor = RandomizeColor(FVector(Options.red(), Options.green(), Options.blue()), BaseFactor); // :27 randomizeColor(options.getFromColor(), baseFactor), x y z in order
			toColor = RandomizeColor(FVector((Options.ToColor >> 16 & 255) / 255.0f, (Options.ToColor >> 8 & 255) / 255.0f, (Options.ToColor & 255) / 255.0f), BaseFactor); // :28 getToColor, /255.0F before randomizeColor
		}
		void extract(QuadParticleRenderState& State, const Camera& Cam, float PartialTickTime) override // :43-47
		{
			LerpColors(PartialTickTime); // :45
			SingleQuadParticle::extract(State, Cam, PartialTickTime); // :46
		}
	private:
		using DustParticleBase::RandomizeColor; // the FVector overload below would hide the base (float, float) one
		// :31-34 randomizeColor(Vector3f, baseFactor): x, y, z each randomized, arguments left to right
		FVector RandomizeColor(const FVector& Color, float BaseFactor)
		{
			return FVector(RandomizeColor((float)Color.X, BaseFactor), RandomizeColor((float)Color.Y, BaseFactor), RandomizeColor((float)Color.Z, BaseFactor));
		}
		void LerpColors(float PartialTickTime) // :35-41
		{
			const float A = (age + PartialTickTime) / (lifetime + 1.0f); // :36 float
			const float FX = (float)fromColor.X, FY = (float)fromColor.Y, FZ = (float)fromColor.Z; // Vector3f components
			rCol = FX + ((float)toColor.X - FX) * A; // :37 Vector3f.lerp(to, a), float arithmetic
			gCol = FY + ((float)toColor.Y - FY) * A; // :38-40
			bCol = FZ + ((float)toColor.Z - FZ) * A;
		}
		FVector fromColor, toColor; // :11-12
	};

	Particle* DustColorTransitionProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // DustColorTransitionParticle.Provider :49-69
	{
		return new DustColorTransitionParticle(Level, X, Y, Z, XA, YA, ZA, Options.Scale, Options, Sprites); // :67
	}

	class FallingParticle : public SingleQuadParticle // FallingParticle.java:6
	{
	public:
		// :10-11 field initializers run before the constructor body, in declaration order: two nextBoolean calls first
		FallingParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite, float FallAcceleration, float SideAcceleration, bool bSwirl, bool bFlowAway, float Scale, float StartVelocity)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), rotSpeed((float)FMath::DegreesToRadians(NextBool(random) ? -30.0 : 30.0)), spinAcceleration((float)FMath::DegreesToRadians(NextBool(random) ? -5.0 : 5.0)), windBig(SideAcceleration), swirl(bSwirl), flowAway(bFlowAway) // :33-35
		{
			lifetime = 300; // :36 INITIAL_LIFETIME
			gravity = FallAcceleration * 1.2f * 0.0025f; // :37 float chain
			const float Size = Scale * (NextBool(random) ? 0.05f : 0.075f); // :38 third nextBoolean
			quadSize = Size; // :39
			setSize(Size, Size); // :40
			friction = 1.0f; // :41
			yd = -StartVelocity; // :42
			const float ParticleRandom = random.NextFloat(); // :43
			xaFlowScale = FMath::Cos(FMath::DegreesToRadians((double)(ParticleRandom * 60.0f))) * windBig; // :44 Math.cos(Math.toRadians(particleRandom * 60.0F)) * windBig
			zaFlowScale = FMath::Sin(FMath::DegreesToRadians((double)(ParticleRandom * 60.0f))) * windBig; // :45
			swirlPeriod = FMath::DegreesToRadians((double)(1000.0f + ParticleRandom * 3000.0f)); // :46 Math.toRadians(1000.0F + particleRandom * 3000.0F)
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :49-52
		void tick() override // :54-96
		{
			xo = x; // :56
			yo = y; // :57
			zo = z; // :58
			if (lifetime-- <= 0) remove(); // :59-61 lifetime-- before the compare
			if (!removed)
			{
				const float AliveTicks = (float)(300 - lifetime); // :64 int arithmetic then cast
				const float RelativeAge = FMath::Min(AliveTicks / 300.0f, 1.0f); // :65
				double dXA = 0.0; // :66
				double dZA = 0.0; // :67
				if (flowAway)
				{
					dXA += xaFlowScale * FMath::Pow((double)RelativeAge, 1.25); // :69 Math.pow(relativeAge, 1.25)
					dZA += zaFlowScale * FMath::Pow((double)RelativeAge, 1.25); // :70
				}
				if (swirl)
				{
					dXA += (double)RelativeAge * FMath::Cos((double)RelativeAge * swirlPeriod) * windBig; // :74
					dZA += (double)RelativeAge * FMath::Sin((double)RelativeAge * swirlPeriod) * windBig; // :75
				}
				xd += dXA * 0.0025f; // :78 double * float, ACCELERATION_SCALE
				zd += dZA * 0.0025f; // :79
				yd = yd - gravity; // :80 double - float
				rotSpeed = rotSpeed + spinAcceleration / 20.0f; // :81
				oRoll = roll; // :82
				roll = roll + rotSpeed / 20.0f; // :83
				move(xd, yd, zd); // :84
				if (onGround || (lifetime < 299 && (xd == 0.0 || zd == 0.0))) remove(); // :85-87
				if (!removed)
				{
					xd = xd * friction; // :90 double * float
					yd = yd * friction; // :91
					zd = zd * friction; // :92
					age++; // :93
				}
			}
		}
	private:
		float rotSpeed; // :10
		const float spinAcceleration; // :11
		const float windBig; // :12
		const bool swirl; // :13
		const bool flowAway; // :14
		double xaFlowScale, zaFlowScale; // :15-16
		double swirlPeriod; // :17
	};

	class FallingLeavesParticle : public FallingParticle // FallingLeavesParticle.java:9
	{
	public:
		FallingLeavesParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite, float FallAcceleration, float SideAcceleration, bool bSwirl, bool bFlowAway, float Scale, float StartVelocity)
			: FallingParticle(Level, X, Y, Z, Sprite, FallAcceleration, SideAcceleration, bSwirl, bFlowAway, Scale, StartVelocity) {} // :23
	};

	Particle* CherryLeavesProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // FallingLeavesParticle.CherryProvider :26-46
	{
		return new FallingLeavesParticle(Level, X, Y, Z, Sprites.get(random), 0.25f, 2.0f, false, true, 1.0f, 0.0f); // :44 sprites.get(random)
	}

	Particle* PaleOakLeavesProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // FallingLeavesParticle.PaleOakProvider :48-68
	{
		return new FallingLeavesParticle(Level, X, Y, Z, Sprites.get(random), 0.07f, 10.0f, true, false, 2.0f, 0.021f); // :66
	}

	Particle* PoplarLeavesProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // FallingLeavesParticle.PoplarProvider :70-90, also red/orange/yellow poplar (ParticleResources.java:175-177)
	{
		return new FallingLeavesParticle(Level, X, Y, Z, Sprites.get(random), 0.07f, 10.0f, true, false, 2.0f, 0.021f); // :88
	}

	Particle* TintedLeavesProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // FallingLeavesParticle.TintedLeavesProvider :92-114
	{
		FallingLeavesParticle* P = new FallingLeavesParticle(Level, X, Y, Z, Sprites.get(random), 0.07f, 10.0f, true, false, 2.0f, 0.021f); // :110
		P->setColor(Options.red(), Options.green(), Options.blue()); // :111 options.getRed/Green/Blue()
		return P; // :112
	}

	class BreakingItemParticle : public SolidBit // BreakingItemParticle.java:17
	{
	public:
		BreakingItemParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite)
			: SolidBit(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :34-35
		{
			gravity = 1.0f; // :36
			quadSize /= 2.0f; // :37
			uo = random.NextFloat() * 3.0f; // :38 first random call
			vo = random.NextFloat() * 3.0f; // :39 second
			layer = Layer::BY_SPRITE; // :40
		}
		BreakingItemParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: BreakingItemParticle(Level, X, Y, Z, Sprite) // :25 this(level, x, y, z, sprite)
		{
			xd *= 0.1f; // :26 double *= float
			yd *= 0.1f; // :27
			zd *= 0.1f; // :28
			xd += XA; // :29
			yd += YA; // :30
			zd += ZA; // :31
		}
		float getU0() override { return sprite->getU((uo + 1.0f) / 4.0f); } // :43-46
		float getU1() override { return sprite->getU(uo / 4.0f); } // :48-51
		float getV0() override { return sprite->getV(vo / 4.0f); } // :53-56
		float getV1() override { return sprite->getV((vo + 1.0f) / 4.0f); } // :58-61
		Layer getLayer() const override { return layer; } // :63-66
	private:
		float uo, vo; // :18-19
		Layer layer; // :20
	};

	// ItemParticleProvider.getSprite :87-91: pickParticleMaterial(random) of the GROUND state, or the missing sprite = ClientLevel.getItemSprite.
	Particle* BreakingItemProvider(const ParticleOptions& Options, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // BreakingItemParticle.Provider :94-108
	{
		return new BreakingItemParticle(Level, X, Y, Z, XA, YA, ZA, Level.getItemSprite(Options.ItemId, random)); // :106 options.getItem()
	}

	Particle* ItemSlimeProvider(const ParticleOptions&, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // BreakingItemParticle.SlimeProvider :110-124
	{
		return new BreakingItemParticle(Level, X, Y, Z, Level.getItemSprite(MCItemModels::IdOf(TEXT("slime_ball")), random)); // :122 Items.SLIME_BALL
	}

	Particle* ItemCobwebProvider(const ParticleOptions&, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // BreakingItemParticle.CobwebProvider :68-82
	{
		return new BreakingItemParticle(Level, X, Y, Z, Level.getItemSprite(MCItemModels::IdOf(TEXT("cobweb")), random)); // :80 Items.COBWEB
	}

	Particle* SulfurCubeGooProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // BreakingItemParticle.SulfurCubeProvider :126-146
	{
		return new BreakingItemParticle(Level, X, Y, Z, Sprites.first()); // :144
	}

	class FireflyParticle : public SingleQuadParticle // FireflyParticle.java:9
	{
	public:
		FireflyParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, Sprite) // :20
		{
			speedUpWhenYMotionIsBlocked = true; // :21
			friction = 0.96f; // :22
			quadSize *= 0.75f; // :23
			yd *= 0.8f; // :24 double *= float
			xd *= 0.8f; // :25
			zd *= 0.8f; // :26
		}
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :29-32
		int32 getLightCoords(float A) override { return (int32)(255.0f * GetFadeAmount(GetLifetimeProgress(age + A), 0.1f, 0.3f)); } // :34-37 truncate
		void tick() override // :39-50
		{
			Particle::tick(); // :41 super.tick()
			if (!level.isAirState(level.getBlockState(x, y, z))) // :42 BlockPos.containing(x, y, z), !isAir
				remove(); // :43
			else
			{
				setAlpha(GetFadeAmount(GetLifetimeProgress((float)age), 0.3f, 0.5f)); // :45
				const float RV = random.NextFloat(); // :46 first call
				if (RV > 0.95f || age == 1) // :46
				{
					const float S1 = random.NextFloat(); // :47 first of the three setParticleSpeed calls
					const float S2 = random.NextFloat(); // :47 second
					const float S3 = random.NextFloat(); // :47 third
					setParticleSpeed(-0.05f + 0.1f * S1, -0.05f + 0.1f * S2, -0.05f + 0.1f * S3); // :47
				}
			}
		}
	private:
		float GetLifetimeProgress(float CurrentAge) { return FMath::Clamp(CurrentAge / lifetime, 0.0f, 1.0f); } // :52-54
		// :56-62 getFadeAmount(lifetimeProgress, fadeInTime, fadeOutTime)
		static float GetFadeAmount(float LifetimeProgress, float FadeInTime, float FadeOutTime)
		{
			if (LifetimeProgress >= 1.0f - FadeInTime) return (1.0f - LifetimeProgress) / FadeInTime; // :57-58
			return LifetimeProgress <= FadeOutTime ? LifetimeProgress / FadeOutTime : 1.0f; // :60
		}
	};

	Particle* FireflyProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double YA, double, RandomSource& random) // FireflyParticle.FireflyProvider :64-90, xAux and zAux unused (:82-84)
	{
		const double RXD = random.NextDouble(); // :83 first call, 0.5 - random.NextDouble() for xa
		const bool B1 = NextBool(random); // :83 second call, random.nextBoolean() picks yAux
		const double RZD = random.NextDouble(); // :83 third call, for za
		const TextureAtlasSprite* SP = Sprites.get(random); // :83 fourth call, sprite.get(random)
		FireflyParticle* P = new FireflyParticle(Level, X, Y, Z, 0.5 - RXD, B1 ? YA : -YA, 0.5 - RZD, SP); // :82-84
		P->setLifetime(randomBetweenInclusive(random, 200, 300)); // :85 random.nextIntBetweenInclusive(200, 300)
		P->scale(1.5f); // :86
		P->setAlpha(0.0f); // :87
		return P; // :88
	}
}

// ParticleResources.java bootstrap: block_marker :77, block :78, dust :104, dust_color_transition :105, falling_dust :115, item :134,
// item_slime :135, item_cobweb :136, cherry_leaves :173, pale_oak_leaves :174, red_poplar_leaves :175, orange_poplar_leaves :176,
// yellow_poplar_leaves :177, tinted_leaves :178, dust_pillar :197, block_crumble :201, firefly :202, sulfur_cube_goo :203.
void MCPart_RegisterBlocks(mcp::FRegister Reg)
{
	Reg(TEXT("block"), &TerrainBlockProvider);
	Reg(TEXT("block_marker"), &BlockMarkerProvider);
	Reg(TEXT("dust_pillar"), &TerrainDustPillarProvider);
	Reg(TEXT("block_crumble"), &TerrainCrumblingProvider);
	Reg(TEXT("falling_dust"), &FallingDustProvider);
	Reg(TEXT("item"), &BreakingItemProvider);
	Reg(TEXT("item_slime"), &ItemSlimeProvider);
	Reg(TEXT("item_cobweb"), &ItemCobwebProvider);
	Reg(TEXT("sulfur_cube_goo"), &SulfurCubeGooProvider);
	Reg(TEXT("dust"), &DustProvider);
	Reg(TEXT("dust_color_transition"), &DustColorTransitionProvider);
	Reg(TEXT("cherry_leaves"), &CherryLeavesProvider);
	Reg(TEXT("pale_oak_leaves"), &PaleOakLeavesProvider);
	Reg(TEXT("red_poplar_leaves"), &PoplarLeavesProvider); // :175 PoplarProvider
	Reg(TEXT("orange_poplar_leaves"), &PoplarLeavesProvider); // :176
	Reg(TEXT("yellow_poplar_leaves"), &PoplarLeavesProvider); // :177
	Reg(TEXT("tinted_leaves"), &TintedLeavesProvider);
	Reg(TEXT("firefly"), &FireflyProvider);
}

// TerrainParticle.java:19-23, the constructor without pos: BlockPos.containing(x, y, z).
Particle* MCPart_Terrain(mcp::ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, uint32 State, int32 BX, int32 BY, int32 BZ)
{
	return new TerrainParticle(Level, X, Y, Z, XA, YA, ZA, State, BX, BY, BZ);
}