// SpellParticle.java, SuspendedTownParticle.java, HeartParticle.java, NoteParticle.java, GlowParticle.java, FlyTowardsPositionParticle.java,
// FlyStraightTowardsParticle.java, PortalParticle.java, ReversePortalParticle.java, EndRodParticle.java, TotemParticle.java, DragonBreathParticle.java, 1:1.
#include "World/Particles/MCParticleCore.h"
#include "Player/MCHand.h"
#include "Player/MCUnrealPlayerController.h"

using namespace mcp;

namespace
{
	// Mth.lerpInt (Mth.java:531-533): p0 + floor(alpha * (p1 - p0))
	inline int32 LerpInt(float A, int32 P0, int32 P1) { return P0 + FMath::FloorToInt(A * (P1 - P0)); }
	// ARGB.srgbLerp (ARGB.java:251-257), per channel lerpInt, then ARGB.color (ARGB.java:70-72)
	inline int32 ArgbSrgbLerp(float A, int32 P0, int32 P1)
	{
		const int32 CA = LerpInt(A, (int32)((uint32)P0 >> 24), (int32)((uint32)P1 >> 24)); // alpha(color) = color >>> 24 (:54-56)
		const int32 CR = LerpInt(A, P0 >> 16 & 255, P1 >> 16 & 255); // red (:58-60)
		const int32 CG = LerpInt(A, P0 >> 8 & 255, P1 >> 8 & 255); // green (:62-64)
		const int32 CB = LerpInt(A, P0 & 255, P1 & 255); // blue (:66-68)
		return (CA & 255) << 24 | (CR & 255) << 16 | (CG & 255) << 8 | CB & 255; // color(a, red, green, blue)
	}

	// SpellParticle.java SpellParticle.java:13
	mcp::RandomSource& SpellRandom() { static mcp::RandomSource R; return R; }

	// SpellParticle.java:62-69 isCloseToScopingPlayer: player != null && eyePosition.distanceToSqr(x, y, z) <= 9.0 &&
	// options.getCameraType().isFirstPerson() && player.isScoping(). The core exposes no local-player global, so the nearest
	// player within 3.0 stands in for the local player; the eye height is Avatar.DEFAULT_EYE_HEIGHT = 1.62F (Avatar.java:16).
	bool IsCloseToScopingPlayer(ClientLevel& Level, double X, double Y, double Z)
	{
		FVector Pos, Delta;
		if (!Level.getNearestPlayer(X, Y, Z, 3.0, Pos, Delta)) return false; // distanceToSqr <= 9.0 means within 3.0
		const FVector Eye = Pos + FVector(0.0, 1.62, 0.0); // Entity.getEyePosition (Entity.java:2038-2043)
		if (FVector::DistSquared(Eye, FVector(X, Y, Z)) > 9.0) return false; // :66
		if (GMCameraType != 0) return false; // :67 isFirstPerson(), CameraType 0 (MCUnrealPlayerController.h:121-123)
		return GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; // :68 isScoping(), as MCHud.cpp:357
	}

	class SpellParticle : public SingleQuadParticle // SpellParticle.java:12
	{
	public:
		SpellParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, 0.5 - SpellRandom().NextDouble(), YA, 0.5 - SpellRandom().NextDouble(), Sprites.first()), // :20 the two static RANDOM rolls go through super as xa/za; C++ arg order is unspecified but both draws stay iid and the stream stays in sync
			  sprites(Sprites), originalAlpha(1.0f) // :24, :15 originalAlpha = 1.0F
		{
			friction = 0.96f; // :21
			gravity = -0.1f; // :22
			speedUpWhenYMotionIsBlocked = true; // :23
			yd *= 0.2f; // :25
			if (XA == 0.0 && ZA == 0.0) // :26 the constructor parameters, not the fields
			{
				xd *= 0.1f; // :27
				zd *= 0.1f; // :28
			}
			quadSize *= 0.75f; // :31
			lifetime = (int32)(8.0 / (random.NextFloat() * 0.8 + 0.2)); // :32 8.0/0.8/0.2 double literals, truncate
			hasPhysics = false; // :33
			setSpriteFromAge(sprites); // :34
			if (IsCloseToScopingPlayer(level, x, y, z)) setAlpha(0.0f); // :35-37
		}
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :40-43
		void tick() override // :45-54
		{
			SingleQuadParticle::tick(); // :47
			setSpriteFromAge(sprites); // :48
			if (IsCloseToScopingPlayer(level, x, y, z)) alpha = 0.0f; // :49-50
			else alpha = lerpf(0.05f, alpha, originalAlpha); // :52 Mth.lerp
		}
		void setAlpha(float NewAlpha) { SingleQuadParticle::setAlpha(NewAlpha); originalAlpha = NewAlpha; } // :56-60 protected override
	private:
		const SpriteSet& sprites; // :14
		float originalAlpha; // :15
	};

	Particle* SpellInstantProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SpellParticle.InstantProvider :71-94
	{
		SpellParticle* P = new SpellParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :89
		P->setColor(Options.red(), Options.green(), Options.blue()); // :90 options.getRed/Green/Blue
		P->setPower(Options.Power); // :91 options.getPower
		return P; // :92
	}

	Particle* SpellMobEffectProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SpellParticle.MobEffectProvider :96-119
	{
		SpellParticle* P = new SpellParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :114
		P->setColor(Options.red(), Options.green(), Options.blue()); // :115
		static_cast<SpellParticle*>(P)->setAlpha(Options.alpha()); // :116 options.getAlpha, the override records originalAlpha
		return P; // :117
	}

	Particle* SpellProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SpellParticle.Provider :121-141
	{
		return new SpellParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :139
	}

	Particle* SpellWitchProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // SpellParticle.WitchProvider :143-166
	{
		SpellParticle* P = new SpellParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :161
		const float RandBrightness = random.NextFloat() * 0.5f + 0.35f; // :162
		P->setColor(1.0f * RandBrightness, 0.0f * RandBrightness, 1.0f * RandBrightness); // :163
		return P; // :164
	}

	class SuspendedTownParticle : public SingleQuadParticle // SuspendedTownParticle.java:8
	{
	public:
		SuspendedTownParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, Sprite) // :12
		{
			const float Br = random.NextFloat() * 0.1f + 0.2f; // :13
			rCol = Br; // :14
			gCol = Br; // :15
			bCol = Br; // :16
			setSize(0.02f, 0.02f); // :17
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.5f); // :18
			xd *= 0.02f; // :19
			yd *= 0.02f; // :20
			zd *= 0.02f; // :21
			lifetime = (int32)(20.0 / (random.NextFloat() * 0.8 + 0.2)); // :22 20.0/0.8/0.2 double literals, truncate
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :25-28
		void move(double XA, double YA, double ZA) override // :30-34
		{
			setBoundingBox(getBoundingBox().move(XA, YA, ZA)); // :32
			setLocationFromBoundingbox(); // :33
		}
		void tick() override // :36-49, does not call the base
		{
			xo = x; // :38
			yo = y; // :39
			zo = z; // :40
			if (lifetime-- <= 0) remove(); // :41-42
			else // :43
			{
				move(xd, yd, zd); // :44
				xd *= 0.99; // :45 double *= double literal
				yd *= 0.99; // :46
				zd *= 0.99; // :47
			}
		}
	};

	Particle* SuspendedTownComposterProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // ComposterFillProvider :51-74
	{
		SuspendedTownParticle* P = new SuspendedTownParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :69
		P->setColor(1.0f, 1.0f, 1.0f); // :70
		P->setLifetime(3 + Level.getRandom().NextIntBound(5)); // :71 level.getRandom().nextInt(5)
		return P; // :72
	}

	Particle* SuspendedTownDolphinProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // DolphinSpeedProvider :76-100
	{
		SuspendedTownParticle* P = new SuspendedTownParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :94
		P->setColor(0.3f, 0.5f, 1.0f); // :95
		P->setAlpha(1.0f - random.NextFloat() * 0.7f); // :96
		P->setLifetime(P->getLifetime() / 2); // :97 int division
		return P; // :98
	}

	Particle* SuspendedTownEggCrackProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // EggCrackProvider :102-124
	{
		SuspendedTownParticle* P = new SuspendedTownParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :120
		P->setColor(1.0f, 1.0f, 1.0f); // :121
		return P; // :122
	}

	Particle* SuspendedTownHappyVillagerProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // HappyVillagerProvider :126-148
	{
		SuspendedTownParticle* P = new SuspendedTownParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :144
		P->setColor(1.0f, 1.0f, 1.0f); // :145
		return P; // :146
	}

	Particle* SuspendedTownProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // Provider :150-170
	{
		return new SuspendedTownParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :168
	}

	class HeartParticle : public SingleQuadParticle // HeartParticle.java:8
	{
	public:
		HeartParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :10
		{
			speedUpWhenYMotionIsBlocked = true; // :11
			friction = 0.86f; // :12
			xd *= 0.01f; // :13
			yd *= 0.01f; // :14
			zd *= 0.01f; // :15
			yd += 0.1; // :16 double += double literal
			quadSize *= 1.5f; // :17
			lifetime = 16; // :18
			hasPhysics = false; // :19
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :22-25
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :27-30 Math.clamp
	};

	Particle* HeartAngryVillagerProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // AngryVillagerProvider :32-54
	{
		HeartParticle* P = new HeartParticle(Level, X, Y + 0.5, Z, Sprites.get(random)); // :50 y + 0.5
		P->setColor(1.0f, 1.0f, 1.0f); // :51
		return P; // :52
	}

	Particle* HeartProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double, double, double, RandomSource& random) // Provider :56-76
	{
		return new HeartParticle(Level, X, Y, Z, Sprites.get(random)); // :74
	}

	class NoteParticle : public SingleQuadParticle // NoteParticle.java:9
	{
	public:
		NoteParticle(ClientLevel& Level, double X, double Y, double Z, double ColorAux, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :11
		{
			friction = 0.66f; // :12
			speedUpWhenYMotionIsBlocked = true; // :13
			xd *= 0.01f; // :14
			yd *= 0.01f; // :15
			zd *= 0.01f; // :16
			yd += 0.2; // :17
			rCol = FMath::Max(0.0f, FMath::Sin(((float)ColorAux + 0.0f) * (float)(PI_F * 2)) * 0.65f + 0.35f); // :18 Mth.sin
			gCol = FMath::Max(0.0f, FMath::Sin(((float)ColorAux + 0.33333334f) * (float)(PI_F * 2)) * 0.65f + 0.35f); // :19
			bCol = FMath::Max(0.0f, FMath::Sin(((float)ColorAux + 0.6666667f) * (float)(PI_F * 2)) * 0.65f + 0.35f); // :20
			quadSize *= 1.5f; // :21
			lifetime = 6; // :22
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :25-28
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :30-33
	};

	Particle* NoteProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // Provider :35-55
	{
		return new NoteParticle(Level, X, Y, Z, XA, Sprites.get(random)); // :53 color = xAux
	}

	class GlowParticle : public SingleQuadParticle // GlowParticle.java:8
	{
	public:
		GlowParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.first()), sprites(Sprites) // :14, :17
		{
			friction = 0.96f; // :15
			speedUpWhenYMotionIsBlocked = true; // :16
			quadSize *= 0.75f; // :18
			hasPhysics = false; // :19
			setSpriteFromAge(sprites); // :20
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :23-26
		int32 getLightCoords(float A) override { return addSmoothBlockEmission(SingleQuadParticle::getLightCoords(A), (age + A) / lifetime); } // :28-31
		void tick() override // :33-37
		{
			SingleQuadParticle::tick(); // :35
			setSpriteFromAge(sprites); // :36
		}
		const SpriteSet& sprites; // :9 private final SpriteSet sprites; public here for the providers
	};

	Particle* GlowElectricSparkProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // ElectricSparkProvider :39-66
	{
		GlowParticle* P = new GlowParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprites); // :58
		P->setColor(1.0f, 0.9f, 1.0f); // :59
		P->setParticleSpeed(XA * 0.25, YA * 0.25, ZA * 0.25); // :60 SPEED_FACTOR = 0.25 (:40)
		P->setLifetime(random.NextIntBound(2) + 2); // :63 random.NextIntBound(2) + 2
		return P; // :64
	}

	Particle* GlowGlowSquidProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // GlowSquidProvider :68-102
	{
		const double XOFF = 0.5 - random.NextDouble(); // :86 first of the two calls in the argument list
		const double ZOFF = 0.5 - random.NextDouble(); // :86 second
		GlowParticle* P = new GlowParticle(Level, X, Y, Z, XOFF, YA, ZOFF, Sprites); // :86
		if (NextBool(random)) P->setColor(0.6f, 1.0f, 0.8f); // :87-88
		else P->setColor(0.08f, 0.4f, 0.4f); // :89-91
		P->yd *= 0.2f; // :93
		if (XA == 0.0 && ZA == 0.0) // :94 the constructor parameter xAux
		{
			P->xd *= 0.1f; // :95
			P->zd *= 0.1f; // :96
		}
		P->setLifetime((int32)(8.0 / (random.NextDouble() * 0.8 + 0.2))); // :99 8.0/0.8/0.2 double literals, truncate
		return P; // :100
	}

	Particle* GlowScrapeProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // ScrapeProvider :104-136
	{
		GlowParticle* P = new GlowParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprites); // :123
		if (NextBool(random)) P->setColor(0.29f, 0.58f, 0.51f); // :124-125
		else P->setColor(0.43f, 0.77f, 0.62f); // :126-128
		P->setParticleSpeed(XA * 0.01, YA * 0.01, ZA * 0.01); // :130 SPEED_FACTOR = 0.01 (:105)
		P->setLifetime(random.NextIntBound(30) + 10); // :133 random.NextIntBound(30) + 10
		return P; // :134
	}

	Particle* GlowWaxOffProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // WaxOffProvider :138-165
	{
		GlowParticle* P = new GlowParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprites); // :157
		P->setColor(1.0f, 0.9f, 1.0f); // :158
		P->setParticleSpeed(XA * 0.01 / 2.0, YA * 0.01, ZA * 0.01 / 2.0); // :159 SPEED_FACTOR = 0.01 (:139)
		P->setLifetime(random.NextIntBound(30) + 10); // :162 random.NextIntBound(30) + 10
		return P; // :163
	}

	Particle* GlowWaxOnProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // WaxOnProvider :167-194
	{
		GlowParticle* P = new GlowParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprites); // :186
		P->setColor(0.91f, 0.55f, 0.08f); // :187
		P->setParticleSpeed(XA * 0.01 / 2.0, YA * 0.01, ZA * 0.01 / 2.0); // :188 SPEED_FACTOR = 0.01 (:169)
		P->setLifetime(random.NextIntBound(30) + 10); // :191 random.NextIntBound(30) + 10
		return P; // :192
	}

	class FlyTowardsPositionParticle : public SingleQuadParticle // FlyTowardsPositionParticle.java:11
	{
	public:
		FlyTowardsPositionParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, const TextureAtlasSprite* Sprite)
			: FlyTowardsPositionParticle(Level, X, Y, Z, XDA, YDA, ZDA, false, LifetimeAlpha{ 1.0f, 1.0f, 0.0f, 1.0f }, Sprite) {} // :18-22, ALWAYS_OPAQUE (Particle.java:207)
		FlyTowardsPositionParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, bool bGlowing, LifetimeAlpha LifeAlpha, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), xStart(X), yStart(Y), zStart(Z), isGlowing(bGlowing), lifetimeAlpha(LifeAlpha) // :36-38, declaration order :12-16
		{
			setAlpha(lifetimeAlpha.startAlpha); // :39
			xd = XDA; // :40
			yd = YDA; // :41
			zd = ZDA; // :42
			xo = x + xd; // :46 x is X here
			yo = y + yd; // :47
			zo = z + zd; // :48
			x = xo; // :49
			y = yo; // :50
			z = zo; // :51
			quadSize = 0.1f * (random.NextFloat() * 0.5f + 0.2f); // :52
			const float Br = random.NextFloat() * 0.6f + 0.4f; // :53
			rCol = 0.9f * Br; // :54
			gCol = 0.9f * Br; // :55
			bCol = Br; // :56
			hasPhysics = false; // :57
			lifetime = (int32)(random.NextFloat() * 10.0f) + 30; // :58 float literal, truncate
		}
		Layer getLayer() const override { return lifetimeAlpha.isOpaque() ? Layer::OPAQUE_LAYER : Layer::TRANSLUCENT_LAYER; } // :61-64
		void move(double XA, double YA, double ZA) override // :66-70
		{
			setBoundingBox(getBoundingBox().move(XA, YA, ZA)); // :68
			setLocationFromBoundingbox(); // :69
		}
		int32 getLightCoords(float A) override // :72-82
		{
			if (isGlowing) return withBlock(SingleQuadParticle::getLightCoords(A), 15); // :73-76
			float Brightness = (float)age / lifetime; // :78 float cast then division
			Brightness *= Brightness; // :79
			Brightness *= Brightness; // :80
			return addSmoothBlockEmission(SingleQuadParticle::getLightCoords(A), Brightness); // :81
		}
		void tick() override // :84-101
		{
			xo = x; // :86
			yo = y; // :87
			zo = z; // :88
			if (age++ >= lifetime) remove(); // :89-90
			else // :91
			{
				float Pos = (float)age / lifetime; // :92
				Pos = 1.0f - Pos; // :93
				float PP = 1.0f - Pos; // :94
				PP *= PP; // :95
				PP *= PP; // :96
				x = xStart + xd * Pos; // :97 double * float
				y = yStart + yd * Pos - PP * 1.2f; // :98
				z = zStart + zd * Pos; // :99
			}
		}
		void extract(QuadParticleRenderState& State, const Camera& Cam, float PartialTickTime) override // :103-107
		{
			setAlpha(lifetimeAlpha.currentAlphaForAge(age, lifetime, PartialTickTime)); // :105
			SingleQuadParticle::extract(State, Cam, PartialTickTime); // :106
		}
	private:
		double xStart; // :12
		double yStart; // :13
		double zStart; // :14
		bool isGlowing; // :15
		LifetimeAlpha lifetimeAlpha; // :16
	};

	Particle* FlyTowardsEnchantProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // EnchantProvider :109-129
	{
		return new FlyTowardsPositionParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :127
	}

	Particle* FlyTowardsNautilusProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // NautilusProvider :131-151, same body as EnchantProvider
	{
		return new FlyTowardsPositionParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :149
	}

	Particle* FlyTowardsVaultConnectionProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // VaultConnectionProvider :153-177
	{
		FlyTowardsPositionParticle* P = new FlyTowardsPositionParticle(Level, X, Y, Z, XA, YA, ZA, true, LifetimeAlpha{ 0.0f, 0.6f, 0.25f, 1.0f }, Sprites.get(random)); // :171-173
		P->scale(1.5f); // :174
		return P; // :175
	}

	class FlyStraightTowardsParticle : public SingleQuadParticle // FlyStraightTowardsParticle.java:11
	{
	public:
		FlyStraightTowardsParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, int32 StartColor, int32 EndColor, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), xStart(X), yStart(Y), zStart(Z), startColor(StartColor), endColor(EndColor) // :30-33, :46-47, declaration order :12-16
		{
			xd = XDA; // :31
			yd = YDA; // :32
			zd = ZDA; // :33
			xo = x + xd; // :37
			yo = y + yd; // :38
			zo = z + zd; // :39
			x = xo; // :40
			y = yo; // :41
			z = zo; // :42
			quadSize = 0.1f * (random.NextFloat() * 0.5f + 0.2f); // :43
			hasPhysics = false; // :44
			lifetime = (int32)(random.NextFloat() * 5.0f) + 25; // :45 float literal, truncate
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :50-53
		void move(double, double, double) override {} // :55-57 empty
		int32 getLightCoords(float A) override { return withBlock(SingleQuadParticle::getLightCoords(A), 15); } // :59-62
		void tick() override // :64-81
		{
			xo = x; // :66
			yo = y; // :67
			zo = z; // :68
			if (age++ >= lifetime) remove(); // :69-70
			else // :71
			{
				const float NormalizedAge = (float)age / lifetime; // :72
				const float PosAlpha = 1.0f - NormalizedAge; // :73
				x = xStart + xd * PosAlpha; // :74 double * float
				y = yStart + yd * PosAlpha; // :75
				z = zStart + zd * PosAlpha; // :76
				const int32 Color = ArgbSrgbLerp(NormalizedAge, startColor, endColor); // :77 ARGB.srgbLerp
				setColor((Color >> 16 & 255) / 255.0f, (Color >> 8 & 255) / 255.0f, (Color & 255) / 255.0f); // :78 ARGB.red/green/blue / 255.0F
				setAlpha((float)((uint32)Color >> 24) / 255.0f); // :79 ARGB.alpha(color) / 255.0F
			}
		}
	private:
		double xStart; // :12
		double yStart; // :13
		double zStart; // :14
		int32 startColor; // :15
		int32 endColor; // :16
	};

	Particle* FlyStraightOminousSpawnProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // OminousSpawnProvider :83-105
	{
		FlyStraightTowardsParticle* P = new FlyStraightTowardsParticle(Level, X, Y, Z, XA, YA, ZA, -12210434, -1, Sprites.get(random)); // :101 startColor -12210434, endColor -1
		P->scale(randomBetween(Level.getRandom(), 3.0f, 5.0f)); // :102 Mth.randomBetween(level.getRandom(), 3.0F, 5.0F)
		return P; // :103
	}

	class PortalParticle : public SingleQuadParticle // PortalParticle.java:9
	{
	public:
		PortalParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), xStart(X), yStart(Y), zStart(Z) // :17, :24-26 set from x/y/z below; X/Y/Z are the same values
		{
			xd = XDA; // :18
			yd = YDA; // :19
			zd = ZDA; // :20
			x = X; // :21
			y = Y; // :22
			z = Z; // :23
			xStart = x; // :24
			yStart = y; // :25
			zStart = z; // :26
			quadSize = 0.1f * (random.NextFloat() * 0.2f + 0.5f); // :27
			const float Br = random.NextFloat() * 0.6f + 0.4f; // :28
			rCol = Br * 0.9f; // :29
			gCol = Br * 0.3f; // :30
			bCol = Br; // :31
			lifetime = (int32)(random.NextFloat() * 10.0f) + 40; // :32 float literal, truncate
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :35-38
		void move(double XA, double YA, double ZA) override // :40-44
		{
			setBoundingBox(getBoundingBox().move(XA, YA, ZA)); // :42
			setLocationFromBoundingbox(); // :43
		}
		float getQuadSize(float A) override // :46-53
		{
			float S = (age + A) / lifetime; // :48 int + float / int
			S = 1.0f - S; // :49
			S *= S; // :50
			S = 1.0f - S; // :51
			return quadSize * S; // :52
		}
		int32 getLightCoords(float A) override // :55-61
		{
			float Brightness = (float)age / lifetime; // :57
			Brightness *= Brightness; // :58
			Brightness *= Brightness; // :59
			return addSmoothBlockEmission(SingleQuadParticle::getLightCoords(A), Brightness); // :60
		}
		void tick() override // :63-79
		{
			xo = x; // :65
			yo = y; // :66
			zo = z; // :67
			if (age++ >= lifetime) remove(); // :68-69
			else // :70
			{
				float Pos = (float)age / lifetime; // :71
				const float AA = Pos; // :72
				Pos = -Pos + Pos * Pos * 2.0f; // :73
				Pos = 1.0f - Pos; // :74
				x = xStart + xd * Pos; // :75 double * float
				y = yStart + yd * Pos + (1.0f - AA); // :76
				z = zStart + zd * Pos; // :77
			}
		}
	private:
		double xStart; // :10
		double yStart; // :11
		double zStart; // :12
	};

	Particle* PortalProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // Provider :81-101
	{
		return new PortalParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :99
	}

	class ReversePortalParticle : public PortalParticle // ReversePortalParticle.java:8
	{
	public:
		ReversePortalParticle(ClientLevel& Level, double X, double Y, double Z, double XDA, double YDA, double ZDA, const TextureAtlasSprite* Sprite)
			: PortalParticle(Level, X, Y, Z, XDA, YDA, ZDA, Sprite) // :12
		{
			quadSize *= 1.5f; // :13
			lifetime = (int32)(random.NextFloat() * 2.0f) + 60; // :14 float literal, truncate
		}
		float getQuadSize(float A) override { return quadSize * (1.0f - (age + A) / (lifetime * 1.5f)); } // :17-20
		void tick() override // :23-36
		{
			xo = x; // :25
			yo = y; // :26
			zo = z; // :27
			if (age++ >= lifetime) remove(); // :28-29
			else // :30
			{
				const float SpeedMultiplier = (float)age / lifetime; // :31
				x = x + xd * SpeedMultiplier; // :32 double * float
				y = y + yd * SpeedMultiplier; // :33
				z = z + zd * SpeedMultiplier; // :34
			}
		}
	};

	Particle* ReversePortalProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // ReversePortalProvider :38-58
	{
		return new ReversePortalParticle(Level, X, Y, Z, XA, YA, ZA, Sprites.get(random)); // :56
	}

	class EndRodParticle : public SimpleAnimatedParticle // EndRodParticle.java:7
	{
	public:
		EndRodParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SimpleAnimatedParticle(Level, X, Y, Z, Sprites, 0.0125f) // :11
		{
			xd = XA; // :12
			yd = YA; // :13
			zd = ZA; // :14
			quadSize *= 0.75f; // :15
			lifetime = 60 + random.NextIntBound(12); // :16 random.NextIntBound(12)
			setFadeColor(15916745); // :17
			setSpriteFromAge(sprites); // :18
		}
		void move(double XA, double YA, double ZA) override // :21-25
		{
			setBoundingBox(getBoundingBox().move(XA, YA, ZA)); // :23
			setLocationFromBoundingbox(); // :24
		}
	};

	Particle* EndRodProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // Provider :27-47
	{
		return new EndRodParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :45 the whole SpriteSet
	}

	class TotemParticle : public SimpleAnimatedParticle // TotemParticle.java:7
	{
	public:
		TotemParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SimpleAnimatedParticle(Level, X, Y, Z, Sprites, 1.25f) // :11
		{
			friction = 0.6f; // :12
			xd = XA; // :13
			yd = YA; // :14
			zd = ZA; // :15
			quadSize *= 0.75f; // :16
			lifetime = 60 + random.NextIntBound(12); // :17 random.NextIntBound(12)
			setSpriteFromAge(sprites); // :18
			if (random.NextIntBound(4) == 0) // :19 random.NextIntBound(4), first call
			{
				const float CR = 0.6f + random.NextFloat() * 0.2f; // :20 first of the three calls, Java order left to right
				const float CG = 0.6f + random.NextFloat() * 0.3f; // :20 second
				const float CB = random.NextFloat() * 0.2f; // :20 third
				setColor(CR, CG, CB); // :20
			}
			else // :21
			{
				const float CR = 0.1f + random.NextFloat() * 0.2f; // :22
				const float CG = 0.4f + random.NextFloat() * 0.3f; // :22
				const float CB = random.NextFloat() * 0.2f; // :22
				setColor(CR, CG, CB); // :22
			}
		}
	};

	Particle* TotemProvider(const ParticleOptions&, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // Provider :26-46
	{
		return new TotemParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :44 the whole SpriteSet
	}

	class DragonBreathParticle : public SingleQuadParticle // DragonBreathParticle.java:8
	{
	public:
		DragonBreathParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, Sprites.first()), hasHitGround(false), sprites(Sprites) // :23, :33, :35, declaration order :17-18
		{
			friction = 0.96f; // :24
			xd = XA; // :25
			yd = YA; // :26
			zd = ZA; // :27
			rCol = randomBetween(random, 0.7176471f, 0.8745098f); // :28 Mth.nextFloat, COLOR_MIN_RED/COLOR_MAX_RED (:11, :14)
			gCol = 0.0f; // :29 Mth.nextFloat(random, 0.0F, 0.0F): min >= max returns min
			bCol = randomBetween(random, 0.8235294f, 0.9764706f); // :30 Mth.nextFloat, COLOR_MIN_BLUE/COLOR_MAX_BLUE (:13, :16)
			quadSize *= 0.75f; // :31
			lifetime = (int32)(20.0 / (random.NextFloat() * 0.8 + 0.2)); // :32 20.0/0.8/0.2 double literals, truncate
			hasPhysics = false; // :34
			setSpriteFromAge(sprites); // :36
		}
		void tick() override // :39-69, does not call the base
		{
			xo = x; // :41
			yo = y; // :42
			zo = z; // :43
			if (age++ >= lifetime) remove(); // :44-45
			else // :46
			{
				setSpriteFromAge(sprites); // :47
				if (onGround) // :48
				{
					yd = 0.0; // :49
					hasHitGround = true; // :50
				}
				if (hasHitGround) yd += 0.002; // :53-55
				move(xd, yd, zd); // :57
				if (y == yo) // :58
				{
					xd *= 1.1; // :59 double *= double literal
					zd *= 1.1; // :60
				}
				xd = xd * friction; // :63
				zd = zd * friction; // :64
				if (hasHitGround) yd = yd * friction; // :65-67
			}
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :71-74
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :76-79 Math.clamp
	private:
		bool hasHitGround; // :17
		const SpriteSet& sprites; // :18
	};

	Particle* DragonBreathProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // Provider :81-103
	{
		DragonBreathParticle* P = new DragonBreathParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :99
		P->setPower(Options.Power); // :100 options.getPower
		return P; // :101
	}
}

// ParticleResources.java bootstrap: effect :106, instant_effect :133, entity_effect :111, infested :124, witch :155, raid_omen :198,
// trial_omen :199, composter :92, dolphin :98, happy_villager :131, mycelium :139, egg_crack :192, heart :132, angry_villager :76,
// note :141, glow :186, wax_on :187, wax_off :188, electric_spark :189, scrape :190, enchant :109, nautilus :140,
// vault_connection :196, ominous_spawning :200, portal :143, reverse_portal :168, end_rod :110, totem_of_undying :151, dragon_breath :97.
void MCPart_RegisterMagic(mcp::FRegister Reg)
{
	Reg(TEXT("effect"), &SpellInstantProvider);
	Reg(TEXT("instant_effect"), &SpellInstantProvider); // :133 the same provider as effect
	Reg(TEXT("entity_effect"), &SpellMobEffectProvider);
	Reg(TEXT("infested"), &SpellProvider);
	Reg(TEXT("witch"), &SpellWitchProvider);
	Reg(TEXT("raid_omen"), &SpellProvider); // :198 the same provider as infested
	Reg(TEXT("trial_omen"), &SpellProvider); // :199 the same provider as infested
	Reg(TEXT("composter"), &SuspendedTownComposterProvider);
	Reg(TEXT("dolphin"), &SuspendedTownDolphinProvider);
	Reg(TEXT("happy_villager"), &SuspendedTownHappyVillagerProvider);
	Reg(TEXT("mycelium"), &SuspendedTownProvider);
	Reg(TEXT("egg_crack"), &SuspendedTownEggCrackProvider);
	Reg(TEXT("heart"), &HeartProvider);
	Reg(TEXT("angry_villager"), &HeartAngryVillagerProvider);
	Reg(TEXT("note"), &NoteProvider);
	Reg(TEXT("glow"), &GlowGlowSquidProvider);
	Reg(TEXT("wax_on"), &GlowWaxOnProvider);
	Reg(TEXT("wax_off"), &GlowWaxOffProvider);
	Reg(TEXT("electric_spark"), &GlowElectricSparkProvider);
	Reg(TEXT("scrape"), &GlowScrapeProvider);
	Reg(TEXT("enchant"), &FlyTowardsEnchantProvider);
	Reg(TEXT("nautilus"), &FlyTowardsNautilusProvider);
	Reg(TEXT("vault_connection"), &FlyTowardsVaultConnectionProvider);
	Reg(TEXT("ominous_spawning"), &FlyStraightOminousSpawnProvider);
	Reg(TEXT("portal"), &PortalProvider);
	Reg(TEXT("reverse_portal"), &ReversePortalProvider);
	Reg(TEXT("end_rod"), &EndRodProvider);
	Reg(TEXT("totem_of_undying"), &TotemProvider);
	Reg(TEXT("dragon_breath"), &DragonBreathProvider);
}