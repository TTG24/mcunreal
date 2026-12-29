// Blast-family particles, 1:1 from CL/particle: HugeExplosionParticle, HugeExplosionSeedParticle, SonicBoomParticle, GustParticle,
// GustSeedParticle, AttackSweepParticle, SculkChargeParticle, SculkChargePopParticle, ShriekParticle, VibrationSignalParticle,
// TrailParticle, TrialSpawnerDetectionParticle, SimpleVerticalParticle.
#include "World/Particles/MCParticleCore.h"

using namespace mcp;

namespace
{
	// ARGB.color(alpha(color), clamp((int)(red*scaleR),0,255), ...), ARGB.java:142-149; (int)float truncates
	inline int32 ScaleRGB(int32 Color, float ScaleR, float ScaleG, float ScaleB)
	{
		return ((Color >> 24 & 255) << 24) | (FMath::Clamp((int32)((Color >> 16 & 255) * ScaleR), 0, 255) << 16)
			| (FMath::Clamp((int32)((Color >> 8 & 255) * ScaleG), 0, 255) << 8) | FMath::Clamp((int32)((Color & 255) * ScaleB), 0, 255);
	}

	class HugeExplosionParticle : public SingleQuadParticle // HugeExplosionParticle.java:7
	{
	public:
		HugeExplosionParticle(ClientLevel& Level, double X, double Y, double Z, double Size, const SpriteSet& Set)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Set.first()), Sprites(Set) // :11, :18
		{
			lifetime = 6 + random.NextIntBound(4); // :12
			float Col = random.NextFloat() * 0.6f + 0.4f; // :13
			rCol = Col; gCol = Col; bCol = Col; // :14-16
			quadSize = 2.0f * (1.0f - (float)Size * 0.5f); // :17
			setSpriteFromAge(Sprites); // :19
		}
		int32 getLightCoords(float) override { return FULL_BRIGHT; } // :23-25 15728880
		void tick() override // :28-37
		{
			xo = x; yo = y; zo = z; // :29-31
			if (age++ >= lifetime) remove(); // :32-33
			else setSpriteFromAge(Sprites); // :35
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :41
		const SpriteSet& Sprites; // :8
	};

	Particle* HugeExplosionProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double, double, RandomSource&) // HugeExplosionParticle.Provider :44-64
	{
		return new HugeExplosionParticle(Level, X, Y, Z, XA, Set); // :62 xAux is the size
	}

	class SonicBoomParticle : public HugeExplosionParticle // SonicBoomParticle.java:7
	{
	public:
		SonicBoomParticle(ClientLevel& Level, double X, double Y, double Z, double Size, const SpriteSet& Set)
			: HugeExplosionParticle(Level, X, Y, Z, Size, Set) // :9
		{
			lifetime = 16; // :10
			quadSize = 1.5f; // :11
			setSpriteFromAge(Set); // :12
		}
	};

	Particle* SonicBoomProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double, double, RandomSource&) // SonicBoomParticle.Provider :15-35
	{
		return new SonicBoomParticle(Level, X, Y, Z, XA, Set); // :33
	}

	class HugeExplosionSeedParticle : public NoRenderParticle // HugeExplosionSeedParticle.java:8
	{
	public:
		HugeExplosionSeedParticle(ClientLevel& Level, double X, double Y, double Z)
			: NoRenderParticle(Level, X, Y, Z, 0.0, 0.0, 0.0) // :10
		{
			lifetime = 8; // :11
		}
		void tick() override // :15-27
		{
			for (int32 i = 0; i < 6; i++) // :16
			{
				double AX1 = random.NextDouble(), AX2 = random.NextDouble(); // :17 two nextDouble, left to right
				double AY1 = random.NextDouble(), AY2 = random.NextDouble(); // :18
				double AZ1 = random.NextDouble(), AZ2 = random.NextDouble(); // :19
				ParticleOptions ExplosionP(TEXT("explosion")); // :20 ParticleTypes.EXPLOSION
				level.addParticle(ExplosionP, x + (AX1 - AX2) * 4.0, y + (AY1 - AY2) * 4.0, z + (AZ1 - AZ2) * 4.0, (float)age / lifetime, 0.0, 0.0); // :20
			}
			age++; // :23
			if (age == lifetime) remove(); // :24-26
		}
	};

	Particle* HugeExplosionSeedProvider(const ParticleOptions&, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // HugeExplosionSeedParticle.Provider :29-43
	{
		return new HugeExplosionSeedParticle(Level, X, Y, Z); // :41
	}

	class GustParticle : public SingleQuadParticle // GustParticle.java:7
	{
	public:
		GustParticle(ClientLevel& Level, double X, double Y, double Z, const SpriteSet& Set)
			: SingleQuadParticle(Level, X, Y, Z, Set.first()), Sprites(Set) // :11, :12
		{
			setSpriteFromAge(Sprites); // :13
			lifetime = 12 + random.NextIntBound(4); // :14
			quadSize = 1.0f; // :15
			setSize(1.0f, 1.0f); // :16
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :21
		int32 getLightCoords(float) override { return FULL_BRIGHT; } // :25-27 15728880
		void tick() override // :30-36
		{
			if (age++ >= lifetime) remove(); // :31-32
			else setSpriteFromAge(Sprites); // :34
		}
		const SpriteSet& Sprites; // :8
	};

	Particle* GustProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // GustParticle.Provider :38-58
	{
		return new GustParticle(Level, X, Y, Z, Set); // :56
	}

	Particle* SmallGustProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // GustParticle.SmallProvider :60-82
	{
		Particle* P = new GustParticle(Level, X, Y, Z, Set); // :78
		P->scale(0.15f); // :79
		return P;
	}

	class GustSeedParticle : public NoRenderParticle // GustSeedParticle.java:8
	{
	public:
		GustSeedParticle(ClientLevel& Level, double X, double Y, double Z, double ScaleArg, int32 LifetimeArg, int32 DelayArg)
			: NoRenderParticle(Level, X, Y, Z, 0.0, 0.0, 0.0), Scale(ScaleArg), TickDelayInBetween(DelayArg) // :15, :16-18
		{
			lifetime = LifetimeArg; // :17
		}
		void tick() override // :22-35
		{
			if (age % (TickDelayInBetween + 1) == 0) // :23
			{
				ParticleOptions GustP(TEXT("gust")); // :28 ParticleTypes.GUST
				for (int32 i = 0; i < 3; i++) // :24
				{
					double AX1 = random.NextDouble(), AX2 = random.NextDouble(); // :25 two nextDouble, left to right
					double AY1 = random.NextDouble(), AY2 = random.NextDouble(); // :26
					double AZ1 = random.NextDouble(), AZ2 = random.NextDouble(); // :27
					level.addParticle(GustP, x + (AX1 - AX2) * Scale, y + (AY1 - AY2) * Scale, z + (AZ1 - AZ2) * Scale, (float)age / lifetime, 0.0, 0.0); // :28
				}
			}
			if (age++ == lifetime) remove(); // :32-34
		}
		double Scale;  // :9
		int32 TickDelayInBetween; // :10
	};

	Particle* GustSeedLargeProvider(const ParticleOptions&, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // GustSeedParticle.Provider :37-61, ParticleResources.java:119 Provider(3.0, 7, 0)
	{
		return new GustSeedParticle(Level, X, Y, Z, 3.0, 7, 0); // :59
	}

	Particle* GustSeedSmallProvider(const ParticleOptions&, const SpriteSet&, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource&) // GustSeedParticle.Provider, ParticleResources.java:120 Provider(1.0, 3, 2)
	{
		return new GustSeedParticle(Level, X, Y, Z, 1.0, 3, 2); // :59
	}

	class AttackSweepParticle : public SingleQuadParticle // AttackSweepParticle.java:7
	{
	public:
		AttackSweepParticle(ClientLevel& Level, double X, double Y, double Z, double Size, const SpriteSet& Set)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Set.first()), Sprites(Set) // :11, :17
		{
			lifetime = 4; // :13
			float Col = random.NextFloat() * 0.6f + 0.4f; // :14
			rCol = Col; gCol = Col; bCol = Col; // :15-17
			quadSize = 1.0f - (float)Size * 0.5f; // :18
			setSpriteFromAge(Sprites); // :19
		}
		int32 getLightCoords(float) override { return FULL_BRIGHT; } // :23-25 15728880
		void tick() override // :28-37
		{
			xo = x; yo = y; zo = z; // :29-31
			if (age++ >= lifetime) remove(); // :32-33
			else setSpriteFromAge(Sprites); // :35
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :41
		const SpriteSet& Sprites; // :8
	};

	Particle* AttackSweepProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double, double, RandomSource&) // AttackSweepParticle.Provider :44-64
	{
		return new AttackSweepParticle(Level, X, Y, Z, XA, Set); // :62 xAux is the size
	}

	class SculkChargeParticle : public SingleQuadParticle // SculkChargeParticle.java:8
	{
	public:
		SculkChargeParticle(ClientLevel& Level, double X, double Y, double Z, double XVel, double YVel, double ZVel, const SpriteSet& Set)
			: SingleQuadParticle(Level, X, Y, Z, XVel, YVel, ZVel, Set.first()), Sprites(Set) // :14, :16
		{
			friction = 0.96f; // :15
			scale(1.5f); // :17
			hasPhysics = false; // :18
			setSpriteFromAge(Sprites); // :19
		}
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :23-25
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :28-30
		void tick() override // :33-36
		{
			SingleQuadParticle::tick(); // :34 super.tick()
			setSpriteFromAge(Sprites); // :35
		}
		const SpriteSet& Sprites; // :9
	};

	Particle* SculkChargeProvider(const ParticleOptions& Options, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random) // SculkChargeParticle.Provider :38-58
	{
		SculkChargeParticle* P = new SculkChargeParticle(Level, X, Y, Z, XA, YA, ZA, Set); // :50
		P->setAlpha(1.0f); // :51
		P->setParticleSpeed(XA, YA, ZA); // :52
		P->oRoll = Options.Roll; P->roll = Options.Roll; // :53-54 options.roll()
		P->setLifetime(Random.NextIntBound(12) + 8); // :55
		return P;
	}

	class SculkChargePopParticle : public SingleQuadParticle // SculkChargePopParticle.java:8
	{
	public:
		SculkChargePopParticle(ClientLevel& Level, double X, double Y, double Z, double XVel, double YVel, double ZVel, const SpriteSet& Set)
			: SingleQuadParticle(Level, X, Y, Z, XVel, YVel, ZVel, Set.first()), Sprites(Set) // :14, :16
		{
			friction = 0.96f; // :15
			scale(1.0f); // :17
			hasPhysics = false; // :18
			setSpriteFromAge(Sprites); // :19
		}
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :23-25
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :28-30
		void tick() override // :33-36
		{
			SingleQuadParticle::tick(); // :34 super.tick()
			setSpriteFromAge(Sprites); // :35
		}
		const SpriteSet& Sprites; // :9
	};

	Particle* SculkChargePopProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random) // SculkChargePopParticle.Provider :38-56
	{
		SculkChargePopParticle* P = new SculkChargePopParticle(Level, X, Y, Z, XA, YA, ZA, Set); // :50
		P->setAlpha(1.0f); // :51
		P->setParticleSpeed(XA, YA, ZA); // :52
		P->setLifetime(Random.NextIntBound(4) + 6); // :53
		return P;
	}

	class ShriekParticle : public SingleQuadParticle // ShriekParticle.java:12
	{
	public:
		ShriekParticle(ClientLevel& Level, double X, double Y, double Z, int32 DelayIn, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :17
		{
			quadSize = 0.85f; // :18
			Delay = DelayIn; // :19
			lifetime = 30; // :20
			gravity = 0.0f; // :21
			xd = 0.0; // :22
			yd = 0.1; // :23
			zd = 0.0; // :24
		}
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 0.75f, 0.0f, 1.0f); } // :28-30 Math.clamp
		void extract(QuadParticleRenderState& State, const Camera& Cam, float partialTickTime) override // :33-42
		{
			if (Delay <= 0) // :34
			{
				alpha = 1.0f - clampf((float)(age + partialTickTime) / lifetime, 0.0f, 1.0f); // :35
				FQuat Rotation = rotationX(-1.0472f); // :36-38 MAGICAL_X_ROT (:13), rotationX(-1.0472F)
				extractRotatedQuad(State, Cam, Rotation, partialTickTime); // :38
				Rotation = rotationY((double)(-PI_F)) * rotationX(1.0472f); // :39 rotationYXZ((float)-Math.PI, 1.0472F, 0.0F), y-x-z order, rotationZ(0) is identity
				extractRotatedQuad(State, Cam, Rotation, partialTickTime); // :40
			}
		}
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :45-47
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :50-52
		void tick() override // :55-61
		{
			if (Delay > 0) Delay--; // :56-57
			else SingleQuadParticle::tick(); // :59 super.tick()
		}
		int32 Delay; // :14
	};

	Particle* ShriekProvider(const ParticleOptions& Options, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& Random) // ShriekParticle.Provider :63-85
	{
		ShriekParticle* P = new ShriekParticle(Level, X, Y, Z, Options.Delay, Set.get(Random)); // :81 options.getDelay(), sprite.get(random)
		P->setAlpha(1.0f); // :82
		return P;
	}

	class VibrationSignalParticle : public SingleQuadParticle // VibrationSignalParticle.java:16
	{
	public:
		bool GetTargetPosition(ClientLevel& Level, FVector& Dest) const // PositionSource.getPosition(level), VibrationSignalParticle.java:36
		{
			if (Options.TargetEntity != 0) // entity PositionSource
			{
				FVector Pos;
				if (!Level.getEntityPosition(Options.TargetEntity, Pos)) return false;
				Dest = Pos + FVector(0.0, (double)Options.TargetYOffset, 0.0); // entity position + yOffset
				return true;
			}
			Dest = Options.Target;
			return true;
		}
		VibrationSignalParticle(ClientLevel& Level, double X, double Y, double Z, const ParticleOptions& VibOptions, int32 ArrivalInTicks, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite), Options(VibOptions) // :32, :34
		{
			quadSize = 0.3f; // :33
			lifetime = ArrivalInTicks; // :35
			FVector Dest;
			if (GetTargetPosition(Level, Dest)) // :36-37 position.isPresent()
			{
				double DX = X - Dest.X; // :39
				double DY = Y - Dest.Y; // :40
				double DZ = Z - Dest.Z; // :41
				rotO = rot = (float)FMath::Atan2(DX, DZ); // :42 Mth.atan2
				pitchO = pitch = (float)FMath::Atan2(DY, FMath::Sqrt(DX * DX + DZ * DZ)); // :43
			}
		}
		void extract(QuadParticleRenderState& State, const Camera& Cam, float partialTickTime) override // :48-57
		{
			float randomSway = FMath::Sin(((float)age + partialTickTime - (float)(PI_F * 2.0)) * 0.05f) * 2.0f; // :49 Mth.sin
			float LerpRot = lerpf(partialTickTime, rotO, rot); // :50 Mth.lerp(float, rotO, rot)
			float LerpPitch = lerpf(partialTickTime, pitchO, pitch) + (float)(PI_F / 2.0); // :51 +(float)(Math.PI/2)
			FQuat Rotation = rotationY((double)LerpRot) * rotationX((double)-LerpPitch) * rotationY((double)randomSway); // :53 rotationY(a).rotateX(b).rotateY(c)
			extractRotatedQuad(State, Cam, Rotation, partialTickTime); // :54
			Rotation = rotationY((double)(-PI_F + LerpRot)) * rotationX((double)LerpPitch) * rotationY((double)randomSway); // :55
			extractRotatedQuad(State, Cam, Rotation, partialTickTime); // :56
		}
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :60-62
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :65-67
		void tick() override // :70-96
		{
			xo = x; yo = y; zo = z; // :71-73
			if (age++ >= lifetime) remove(); // :74-75
			else
			{
				FVector Dest;
				if (!GetTargetPosition(level, Dest)) remove(); // :77-80 position.isEmpty()
				else
				{
					int32 ticksRemaining = lifetime - age; // :81
					double Alpha = 1.0 / ticksRemaining; // :82
					x = lerp(Alpha, x, Dest.X); // :84 Mth.lerp(double)
					y = lerp(Alpha, y, Dest.Y); // :85
					z = lerp(Alpha, z, Dest.Z); // :86
					double DX = x - Dest.X; // :87
					double DY = y - Dest.Y; // :88
					double DZ = z - Dest.Z; // :89
					rotO = rot; // :90
					rot = (float)FMath::Atan2(DX, DZ); // :91
					pitchO = pitch; // :92
					pitch = (float)FMath::Atan2(DY, FMath::Sqrt(DX * DX + DZ * DZ)); // :93
				}
			}
		}
		ParticleOptions Options; // :17 target (PositionSource), kept and asked again each time
		float rot = 0, rotO = 0, pitch = 0, pitchO = 0; // :18-21
	};

	Particle* VibrationProvider(const ParticleOptions& Options, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& Random) // VibrationSignalParticle.Provider :98-122
	{
		VibrationSignalParticle* P = new VibrationSignalParticle(Level, X, Y, Z, Options, Options.Duration, Set.get(Random)); // :116-118 options.getArrivalInTicks()
		P->setAlpha(1.0f); // :119
		return P;
	}

	class TrailParticle : public SingleQuadParticle // TrailParticle.java:11
	{
	public:
		TrailParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, FVector TrailTarget, int32 Color, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, Sprite), Target(TrailTarget) // :26, :32
		{
			float SR = 0.875f + random.NextFloat() * 0.25f; // :27 first nextFloat, arguments left to right
			float SG = 0.875f + random.NextFloat() * 0.25f; // :27
			float SB = 0.875f + random.NextFloat() * 0.25f; // :27
			int32 Col = ScaleRGB(Color, SR, SG, SB); // :27 ARGB.scaleRGB
			rCol = (Col >> 16 & 255) / 255.0f; // :28 ARGB.red(color) / 255.0F
			gCol = (Col >> 8 & 255) / 255.0f; // :29 ARGB.green
			bCol = (Col & 255) / 255.0f; // :30 ARGB.blue
			quadSize = 0.26f; // :31
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :36-38
		void tick() override // :41-54
		{
			xo = x; yo = y; zo = z; // :42-44
			if (age++ >= lifetime) remove(); // :45-46
			else
			{
				int32 ticksRemaining = lifetime - age; // :48
				double Alpha = 1.0 / ticksRemaining; // :49
				x = lerp(Alpha, x, Target.X); // :50 Mth.lerp(double)
				y = lerp(Alpha, y, Target.Y); // :51
				z = lerp(Alpha, z, Target.Z); // :52
			}
		}
		int32 getLightCoords(float) override { return FULL_BRIGHT; } // :57-59 15728880
		FVector Target; // :12
	};

	Particle* TrailProvider(const ParticleOptions& Options, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random) // TrailParticle.Provider :61-83
	{
		TrailParticle* P = new TrailParticle(Level, X, Y, Z, XA, YA, ZA, Options.Target, Options.Color, Set.get(Random)); // :79 options.target(), options.color()
		P->setLifetime(Options.Duration); // :80 options.duration()
		return P;
	}

	class TrialSpawnerDetectionParticle : public SingleQuadParticle // TrialSpawnerDetectionParticle.java:9
	{
	public:
		TrialSpawnerDetectionParticle(ClientLevel& Level, double X, double Y, double Z, double XVel, double YVel, double ZVel, float Scale, const SpriteSet& Set)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Set.first()), Sprites(Set) // :24, :25
		{
			friction = 0.96f; // :26
			gravity = -0.1f; // :27
			speedUpWhenYMotionIsBlocked = true; // :28
			xd *= 0.0; // :29
			yd *= 0.9; // :30
			zd *= 0.0; // :31
			xd += XVel; // :32
			yd += YVel; // :33
			zd += ZVel; // :34
			quadSize *= 0.75f * Scale; // :35
			lifetime = (int32)(8.0f / randomBetween(random, 0.5f, 1.0f) * Scale); // :36 Mth.randomBetween, (int) truncates
			lifetime = FMath::Max(lifetime, 1); // :37 Math.max(this.lifetime, 1)
			setSpriteFromAge(Sprites); // :38
			hasPhysics = true; // :39
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :43-45
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :48-50
		FacingCameraMode getFacingCameraMode() const override { return FacingCameraMode::LOOKAT_Y; } // :53-55
		void tick() override // :58-61
		{
			SingleQuadParticle::tick(); // :59 super.tick()
			setSpriteFromAge(Sprites); // :60
		}
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :64-66 Math.clamp
		const SpriteSet& Sprites; // :10
	};

	Particle* TrialSpawnerDetectionProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // TrialSpawnerDetectionParticle.Provider :68-88
	{
		return new TrialSpawnerDetectionParticle(Level, X, Y, Z, XA, YA, ZA, 1.5f, Set); // :86
	}

	class SimpleVerticalParticle : public SingleQuadParticle // SimpleVerticalParticle.java:8
	{
	public:
		SimpleVerticalParticle(ClientLevel& Level, double X, double Y, double Z, double XVel, double YVel, double ZVel, const TextureAtlasSprite* Sprite, bool Upwards)
			: SingleQuadParticle(Level, X, Y, Z, XVel, YVel, ZVel, Sprite) // :20
		{
			xd = XVel; // :21
			zd = ZVel; // :22
			yd = YVel; // :23
			gravity = 0.0f; // :24
			yd += Upwards ? 0.03 : -0.03; // :25
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.5f); // :26
			lifetime = 8; // :27
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :31-33
	};

	Particle* PauseMobGrowthProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random) // SimpleVerticalParticle.PauseMobGrowthProvider :35-49
	{
		return new SimpleVerticalParticle(Level, X, Y, Z, XA, YA, ZA, Set.get(Random), false); // :47
	}

	Particle* ResetMobGrowthProvider(const ParticleOptions&, const SpriteSet& Set, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random) // SimpleVerticalParticle.ResetMobGrowthProvider :51-65
	{
		return new SimpleVerticalParticle(Level, X, Y, Z, XA, YA, ZA, Set.get(Random), true); // :63
	}
}

void MCPart_RegisterBlasts(mcp::FRegister Reg)
{
	Reg(TEXT("explosion"), &HugeExplosionProvider); // ParticleResources.java:113
	Reg(TEXT("explosion_emitter"), &HugeExplosionSeedProvider); // :112
	Reg(TEXT("sonic_boom"), &SonicBoomProvider); // :114
	Reg(TEXT("gust"), &GustProvider); // :117
	Reg(TEXT("small_gust"), &SmallGustProvider); // :118
	Reg(TEXT("gust_emitter_large"), &GustSeedLargeProvider); // :119 Provider(3.0, 7, 0)
	Reg(TEXT("gust_emitter_small"), &GustSeedSmallProvider); // :120 Provider(1.0, 3, 2)
	Reg(TEXT("sweep_attack"), &AttackSweepProvider); // :150
	Reg(TEXT("sculk_charge"), &SculkChargeProvider); // :126
	Reg(TEXT("sculk_charge_pop"), &SculkChargePopProvider); // :127
	Reg(TEXT("shriek"), &ShriekProvider); // :191
	Reg(TEXT("vibration"), &VibrationProvider); // :181
	Reg(TEXT("trail"), &TrailProvider); // :182
	Reg(TEXT("pause_mob_growth"), &PauseMobGrowthProvider); // :183
	Reg(TEXT("reset_mob_growth"), &ResetMobGrowthProvider); // :184
	Reg(TEXT("trial_spawner_detection"), &TrialSpawnerDetectionProvider); // :194
	Reg(TEXT("trial_spawner_detection_ominous"), &TrialSpawnerDetectionProvider); // :195 the same provider
}