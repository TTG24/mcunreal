// Water particles 1:1 from Java (c264 client/particle): BubbleParticle, BubbleColumnUpParticle, BubblePopParticle, SulfurBubbleParticle,
// WaterCurrentDownParticle, WaterDropParticle, SplashParticle, WakeParticle, SuspendedParticle, SquidInkParticle, FreezingParticle,
// PlayerCloudParticle, CritParticle. Types from ParticleResources.java registerProviders.
#include "World/Particles/MCParticleCore.h"

using namespace mcp;

namespace
{
	// Fluids: EMPTY, WATER, LAVA; ClientLevel.getFluid: 0 empty, 1 water, 2 lava
	constexpr int32 FLUID_EMPTY = 0, FLUID_WATER = 1, FLUID_LAVA = 2;

	class BubbleParticle : public SingleQuadParticle // BubbleParticle.java:10
	{
	public:
		BubbleParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite) // :14
		{
			setSize(0.02f, 0.02f); // :15
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.2f); // :16
			xd = XA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :17
			yd = YA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :18
			zd = ZA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :19
			lifetime = (int32)(8.0 / (random.NextFloat() * 0.8 + 0.2)); // :20
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :43-45 Layer.OPAQUE
		void tick() override // :24-40
		{
			xo = x; yo = y; zo = z; // :25-27
			if (lifetime-- <= 0) remove(); // :28-30
			else
			{
				yd += 0.002; // :31 double literal
				move(xd, yd, zd); // :32
				xd *= 0.85f; yd *= 0.85f; zd *= 0.85f; // :33-35
				if (level.getFluid(x, y, z) != FLUID_WATER) remove(); // :36-38 FluidTags.WATER
			}
		}
	};

	class BubbleColumnUpParticle : public SingleQuadParticle // BubbleColumnUpParticle.java:13
	{
	public:
		BubbleColumnUpParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite, float PopC)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), PopChance(PopC) // :27, :36
		{
			gravity = -0.125f; // :28
			friction = 0.85f; // :29
			setSize(0.02f, 0.02f); // :30
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.2f); // :31
			xd = XA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :32
			yd = YA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :33
			zd = ZA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :34
			lifetime = (int32)(40.0 / (random.NextFloat() * 0.8 + 0.2)); // :35
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :52-54 Layer.OPAQUE
		void tick() override // :40-49
		{
			SingleQuadParticle::tick(); // :41 super.tick(), Particle.tick
			if (!removed && level.getFluid(x, y, z) != FLUID_WATER) // :42 FluidTags.WATER
			{
				remove(); // :43
				if (level.getRandom().NextFloat() < PopChance) // :44 the level's random
				{
					level.addAlwaysVisibleParticle(ParticleOptions(TEXT("bubble_pop")), x, y, z, 0.0, 0.0, 0.0); // :45 ParticleTypes.BUBBLE_POP
					level.playLocalSound(x, y, z, TEXT("block.bubble_column.bubble_pop"), EMCSoundSource::Blocks, 1.0f, 1.0f, false); // :46 SoundEvents.java:188
				}
			}
		}
	private:
		float PopChance; // :14 private final float popChance
	};

	class BubblePopParticle : public SingleQuadParticle // BubblePopParticle.java:7
	{
	public:
		BubblePopParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, Sprites.first()), sprites(Sprites) // :13-14
		{
			lifetime = 4; // :15
			gravity = 0.008f; // :16
			xd = XA; yd = YA; zd = ZA; // :17-19
			setSpriteFromAge(sprites); // :20
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :38-40 Layer.OPAQUE
		void tick() override // :24-35
		{
			xo = x; yo = y; zo = z; // :25-27
			if (age++ >= lifetime) remove(); // :28-30
			else
			{
				yd = yd - gravity; // :32
				move(xd, yd, zd); // :33
				setSpriteFromAge(sprites); // :34
			}
		}
	private:
		const SpriteSet& sprites; // :8 private final SpriteSet sprites
	};

	class SulfurBubbleParticle : public SingleQuadParticle // SulfurBubbleParticle.java:10
	{
	public:
		SulfurBubbleParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double ZA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, Sprite) // :23
		{
			gravity = -0.04f; // :24
			friction = 0.85f; // :25
			setSize(0.02f, 0.02f); // :26 SIZE_START
			xd = XA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :27
			zd = ZA * 0.2f + (random.NextFloat() * 2.0f - 1.0f) * 0.02f; // :28
			sizeStart = 0.02f + 0.02f * random.NextFloat(); // :29
			quadSize = sizeStart; // :30
			lifetime = MAX_int32; // :31 Integer.MAX_VALUE
			yStart = yo; // :32
			yEnd = yo + 4.0 - 1.0; // :33
			yPrev = Y; // :34
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :65-67 Layer.OPAQUE
		void tick() override // :38-58
		{
			SingleQuadParticle::tick(); // :39 super.tick()
			if (!removed && (level.getFluid(x, y, z) != FLUID_WATER || !level.isFluidSource(x, y, z))) remove(); // :40-42 isSourceOfType(Fluids.WATER)
			if (!removed && y >= yEnd) remove(); // :44-46
			if (!removed && y <= yPrev) remove(); // :48-50
			xd = xd + randomHorizontalWiggling(); // :52 two random calls inside, see below
			zd = zd + randomHorizontalWiggling(); // :53
			move(xd, 0.0, zd); // :54
			const float TravelProgress = (float)((y - yStart) / (yEnd - yStart)); // :55
			quadSize = sizeStart + TravelProgress * (0.15f - sizeStart); // :56 SIZE_END 0.15F
			yPrev = y; // :57
		}
	private:
		double randomHorizontalWiggling() // :60-62 nextFloat first, then nextBoolean
		{
			const float F = random.NextFloat();
			const bool bPositive = NextBool(random);
			return F * 0.003f * (bPositive ? 1.0f : -1.0f) * 0.5f; // HORIZONTAL_WIGGLING
		}
		double yStart, yEnd; // :15-16 private final
		float sizeStart; // :17 private final
		double yPrev; // :18
	};

	class WaterCurrentDownParticle : public SingleQuadParticle // WaterCurrentDownParticle.java:11
	{
	public:
		WaterCurrentDownParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite, float Rad)
			: SingleQuadParticle(Level, X, Y, Z, Sprite), Radius(Rad) // :16, :25
		{
			lifetime = (int32)(random.NextFloat() * 60.0f) + 30; // :17 float multiply then (int)
			hasPhysics = false; // :18
			xd = 0.0; yd = -0.05; zd = 0.0; // :19-21
			setSize(0.02f, 0.02f); // :22
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.2f); // :23
			gravity = 0.002f; // :24
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :29-31 Layer.OPAQUE
		void tick() override // :34-52
		{
			xo = x; yo = y; zo = z; // :35-37
			if (age++ >= lifetime) remove(); // :38-40
			else
			{
				xd = xd + Radius * FMath::Cos(angle); // :41 Mth.cos
				zd = zd + Radius * FMath::Sin(angle); // :42 Mth.sin
				xd *= 0.07; zd *= 0.07; // :43-44 double literals
				move(xd, yd, zd); // :45
				if (level.getFluid(x, y, z) != FLUID_WATER || onGround) remove(); // :46-48 FluidTags.WATER
				angle += 0.08f; // :50
			}
		}
	private:
		float Radius; // :12 private final float radius
		float angle = 0; // :13
	};

	class WaterDropParticle : public SingleQuadParticle // WaterDropParticle.java:10
	{
	public:
		WaterDropParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :12
		{
			xd *= 0.3f; // :13
			yd = random.NextFloat() * 0.2f + 0.1f; // :14
			zd *= 0.3f; // :15
			setSize(0.01f, 0.01f); // :16
			gravity = 0.06f; // :17
			lifetime = (int32)(8.0 / (random.NextFloat() * 0.8 + 0.2)); // :18
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :22-24 Layer.OPAQUE
		void tick() override // :27-57
		{
			xo = x; yo = y; zo = z; // :28-30
			if (lifetime-- <= 0) remove(); // :31-33
			else
			{
				yd = yd - gravity; // :35
				move(xd, yd, zd); // :36
				xd *= 0.98f; yd *= 0.98f; zd *= 0.98f; // :37-39
				if (onGround) // :40
				{
					if (random.NextFloat() < 0.5f) remove(); // :41-43
					xd *= 0.7f; zd *= 0.7f; // :45-46
				}
				const int32 BlockY = FMath::FloorToDouble(y); // :48 BlockPos.containing, pos.getY()
				const double Offset = FMath::Max(level.getCollisionTop(x, y, z), (double)level.getFluidHeight(x, y, z)); // :49-52 Math.max, -infinity when no shape
				if (Offset > 0.0 && y < BlockY + Offset) remove(); // :53-55
			}
		}
	};

	class SplashParticle : public WaterDropParticle // SplashParticle.java:8
	{
	public:
		SplashParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: WaterDropParticle(Level, X, Y, Z, Sprite) // :12
		{
			gravity = 0.04f; // :13
			if (YA == 0.0 && (XA != 0.0 || ZA != 0.0)) // :14 the ya parameter, before any change
			{
				xd = XA; yd = 0.1; zd = ZA; // :15-17
			}
		}
	};

	class WakeParticle : public SingleQuadParticle // WakeParticle.java:7
	{
	public:
		WakeParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprites.first()), sprites(Sprites) // :13-14
		{
			xd *= 0.3f; // :15
			yd = random.NextFloat() * 0.2f + 0.1f; // :16
			zd *= 0.3f; // :17
			setSize(0.01f, 0.01f); // :18
			lifetime = (int32)(8.0 / (random.NextFloat() * 0.8 + 0.2)); // :19
			setSpriteFromAge(sprites); // :20
			gravity = 0.0f; // :21
			xd = XA; yd = YA; zd = ZA; // :22-24
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :28-30 Layer.OPAQUE
		void tick() override // :33-50
		{
			xo = x; yo = y; zo = z; // :34-36
			const int32 Life = 60 - lifetime; // :37 before the decrement
			if (lifetime-- <= 0) remove(); // :38-40
			else
			{
				yd = yd - gravity; // :42
				move(xd, yd, zd); // :43
				xd *= 0.98f; yd *= 0.98f; zd *= 0.98f; // :44-46
				const float Size = Life * 0.001f; // :47
				setSize(Size, Size); // :48
				setSprite(sprites.get(Life % 4, 4)); // :49 int %, MutableSpriteSet.get
			}
		}
	private:
		const SpriteSet& sprites; // :8 private final SpriteSet sprites
	};

	class SuspendedParticle : public SingleQuadParticle // SuspendedParticle.java:11
	{
	public:
		using Particle::setSize;

		SuspendedParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y - 0.125, Z, Sprite) // :13
		{
			setSize(0.01f, 0.01f); // :14
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.2f); // :15
			lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)); // :16
			hasPhysics = false; // :17
			friction = 1.0f; // :18
			gravity = 0.0f; // :19
		}
		SuspendedParticle(ClientLevel& Level, double X, double Y, double Z, double XD, double YD, double ZD, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y - 0.125, Z, XD, YD, ZD, Sprite) // :25
		{
			setSize(0.01f, 0.01f); // :26
			quadSize = quadSize * (random.NextFloat() * 0.6f + 0.6f); // :27 0.6F here, not 0.2F
			lifetime = (int32)(16.0 / (random.NextFloat() * 0.8 + 0.2)); // :28
			hasPhysics = false; // :29
			friction = 1.0f; // :30
			gravity = 0.0f; // :31
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :35-37 Layer.OPAQUE
	};

	class SporeBlossomSuspendedParticle : public SuspendedParticle // :84-89 the anonymous subclass of SporeBlossomAirProvider
	{
	public:
		using SuspendedParticle::SuspendedParticle;
		ParticleLimit getParticleLimit() const override { return ParticleLimit::SPORE_BLOSSOM; } // :86-88
	};

	class SquidInkParticle : public SimpleAnimatedParticle // SquidInkParticle.java:9
	{
	public:
		SquidInkParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, int32 Color, const SpriteSet& Sprites)
			: SimpleAnimatedParticle(Level, X, Y, Z, Sprites, 0.0f) // :21
		{
			friction = 0.92f; // :22
			quadSize = 0.5f; // :23
			setAlpha(1.0f); // :24
			setColor(Color); // :25 ARGB.redFloat/greenFloat/blueFloat, SimpleAnimatedParticle.setColor(int)
			lifetime = (int32)(quadSize * 12.0f / (random.NextFloat() * 0.8f + 0.2f)); // :26 float arithmetic
			setSpriteFromAge(sprites); // :27
			hasPhysics = false; // :28
			xd = XA; yd = YA; zd = ZA; // :29-31
		}
		void tick() override // :35-47
		{
			SimpleAnimatedParticle::tick(); // :36 super.tick()
			if (!removed)
			{
				setSpriteFromAge(sprites); // :38
				if (age > lifetime / 2) setAlpha(1.0f - ((float)age - lifetime / 2) / lifetime); // :39-41 int lifetime / 2
				if (level.isAir(x, y, z)) yd -= 0.0074f; // :43-45 getBlockState(pos).isAir()
			}
		}
	};

	class FreezingParticle : public SingleQuadParticle // FreezingParticle.java:8
	{
	public:
		FreezingParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, XA, YA, ZA, Sprite) // :22
		{
			xd = (random.NextFloat() * 2.0f - 1.0f) * 0.01f; // :23
			yd = (random.NextFloat() * 2.0f - 1.0f) * 0.01f * 0.25f; // :24
			zd = (random.NextFloat() * 2.0f - 1.0f) * 0.01f; // :25
			gravity = 0.125f; // :27 (float scale :26 stays unused in Java)
			friction = 1.0f; // :28
			quadSize *= 0.80999994f; // :29
			const int32 BaseLifetime = (int32)(32.0 / (random.NextFloat() * 0.8 + 0.2)); // :30
			lifetime = (int32)FMath::Max((float)BaseLifetime * 0.9f, 10.0f); // :31 Math.max(float, float), (int) cast
			const float RotS = (random.NextFloat() - 0.5f) * 0.1f; // :32
			rotSpeed = RotS;
			roll = rotSpeed * 5.0f; // :33
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :37-39 Layer.OPAQUE
		void tick() override // :42-60
		{
			xo = x; yo = y; zo = z; // :43-45
			if (age++ >= lifetime) remove(); // :46-48
			else
			{
				oRoll = roll; // :49
				roll = roll + PI_F * rotSpeed * 2.0f * FMath::Exp((float)age / -8.0f); // :50 (float)Math.PI, float division then exp
				if (onGround && !landed) // :51
				{
					lifetime = age + 20; // :52 age after the increment
					landed = true; // :53
				}
				move(xd, yd, zd); // :56
				yd -= 0.003f; // :57
				yd = FMath::Max(yd, -0.14); // :58 Math.max(double, float)
			}
		}
	private:
		float rotSpeed; // :9 private final
		bool landed = false; // :10
	};

	class PlayerCloudParticle : public SingleQuadParticle // PlayerCloudParticle.java:8
	{
	public:
		PlayerCloudParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprites.first()), sprites(Sprites) // :14-16
		{
			friction = 0.96f; // :15
			xd *= 0.1f; yd *= 0.1f; zd *= 0.1f; // :18-20
			xd += XA; yd += YA; zd += ZA; // :21-23
			const float Col = 1.0f - random.NextFloat() * 0.3f; // :24 (float scale :17 unused in Java)
			rCol = Col; gCol = Col; bCol = Col; // :25-27
			quadSize *= 1.875f; // :28
			const int32 BaseLifetime = (int32)(8.0 / (random.NextFloat() * 0.8 + 0.3)); // :29 0.3 here, not 0.2
			lifetime = (int32)FMath::Max((float)BaseLifetime * 2.5f, 1.0f); // :30 Math.max(float, float)
			hasPhysics = false; // :31
			setSpriteFromAge(sprites); // :32
		}
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; } // :36-38 Layer.TRANSLUCENT
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :41-43 Math.clamp
		void tick() override // :46-60
		{
			SingleQuadParticle::tick(); // :47 super.tick()
			if (!removed)
			{
				setSpriteFromAge(sprites); // :49
				FVector PPos, PDelta;
				if (level.getNearestPlayer(x, y, z, 2.0, PPos, PDelta)) // :50 getNearestPlayer(..., 2.0, false)
				{
					const double PlayerY = PPos.Y; // :52 player.getY()
					if (y > PlayerY) // :53
					{
						y = y + (PlayerY - y) * 0.2; // :54
						yd = yd + (PDelta.Y - yd) * 0.2; // :55 getDeltaMovement().y
						setPos(x, y, z); // :56
					}
				}
			}
		}
	private:
		const SpriteSet& sprites; // :9 private final SpriteSet sprites
	};

	class CritParticle : public SingleQuadParticle // CritParticle.java:8
	{
	public:
		CritParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* Sprite)
			: SingleQuadParticle(Level, X, Y, Z, 0.0, 0.0, 0.0, Sprite) // :12
		{
			friction = 0.7f; // :13
			gravity = 0.5f; // :14
			xd *= 0.1f; yd *= 0.1f; zd *= 0.1f; // :15-17
			xd += XA * 0.4; yd += YA * 0.4; zd += ZA * 0.4; // :18-20
			const float Col = random.NextFloat() * 0.3f + 0.6f; // :21
			rCol = Col; gCol = Col; bCol = Col; // :22-24
			quadSize *= 0.75f; // :25
			lifetime = FMath::Max((int32)(6.0 / (random.NextFloat() * 0.8 + 0.6)), 1); // :26 Math.max(int, 1)
			hasPhysics = false; // :27
			tick(); // :28
		}
		float getQuadSize(float A) override { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); } // :32-34 Math.clamp
		void tick() override // :37-41
		{
			SingleQuadParticle::tick(); // :38 super.tick()
			gCol *= 0.96f; // :39
			bCol *= 0.9f; // :40
		}
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; } // :44-46 Layer.OPAQUE
	};

	// Providers, one per ParticleResources.java registerProviders line. sprites.get(random) runs where the Java argument list runs it.

	Particle* BubbleProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // BubbleParticle.java:47-67
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :65
		return new BubbleParticle(level, X, Y, Z, XA, YA, ZA, Spr); // :65
	}

	Particle* BubbleColumnUpProvider(const ParticleOptions& options, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // BubbleColumnUpParticle.java:56-77
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :74
		return new BubbleColumnUpParticle(level, X, Y, Z, XA, YA, ZA, Spr, options.PopChance); // :74 BubbleColumnUpParticleOptions.popChance
	}

	Particle* BubblePopProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // BubblePopParticle.java:42-63
	{
		return new BubblePopParticle(level, X, Y, Z, XA, YA, ZA, sprites); // :60 no random call
	}

	Particle* SulfurBubbleProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double, RandomSource& random) // SulfurBubbleParticle.java:69-90
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :87
		return new SulfurBubbleParticle(level, X, Y, Z, XA, YA, Spr); // :87 yAux is the z speed, zAux is not used
	}

	Particle* WaterCurrentDownProvider(const ParticleOptions& options, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // WaterCurrentDownParticle.java:54-75
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :72
		return new WaterCurrentDownParticle(level, X, Y, Z, Spr, options.Radius); // :72 WaterCurrentDownParticleOptions.radius
	}

	Particle* WaterDropProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // WaterDropParticle.java:59-80
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :77
		return new WaterDropParticle(level, X, Y, Z, Spr); // :77
	}

	Particle* SplashProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // SplashParticle.java:21-42
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :39
		return new SplashParticle(level, X, Y, Z, XA, YA, ZA, Spr); // :39
	}

	Particle* WakeProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // WakeParticle.java:52-73
	{
		return new WakeParticle(level, X, Y, Z, XA, YA, ZA, sprites); // :70 no random call
	}

	Particle* CrimsonSporeProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // SuspendedParticle.java:39-64
	{
		const double XG = random.NextGaussian() * 1.0E-6F; // :57 each in its own local, Java order
		const double YG = random.NextGaussian() * 1.0E-4F; // :58
		const double ZG = random.NextGaussian() * 1.0E-6F; // :59
		const TextureAtlasSprite* Spr = sprites.get(random); // :60 last constructor argument
		SuspendedParticle* P = new SuspendedParticle(level, X, Y, Z, XG, YG, ZG, Spr); // :60
		P->setColor(0.9f, 0.4f, 0.5f); // :61
		return P;
	}

	Particle* SporeBlossomAirProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // SuspendedParticle.java:66-95
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :84
		SporeBlossomSuspendedParticle* P = new SporeBlossomSuspendedParticle(level, X, Y, Z, 0.0, -0.8, 0.0, Spr); // :84-89 the anonymous subclass
		P->lifetime = randomBetweenInclusive(random, 500, 1000); // :90 Mth.randomBetweenInclusive, the provider's random
		P->gravity = 0.01f; // :91
		P->setColor(0.32f, 0.5f, 0.22f); // :92
		return P;
	}

	Particle* UnderwaterProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // SuspendedParticle.java:97-119
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :115
		SuspendedParticle* P = new SuspendedParticle(level, X, Y, Z, Spr); // :115
		P->setColor(0.4f, 0.4f, 0.7f); // :116
		return P;
	}

	Particle* WarpedSporeProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double, double, double, RandomSource& random) // SuspendedParticle.java:121-145
	{
		const float R1 = random.NextFloat(); // :139 two random calls in one expression, left to right
		const float R2 = random.NextFloat();
		const double YS = R1 * -1.9 * R2 * 0.1; // was float literals -1.9f/0.1f, Java literals are double, SuspendedParticle.java:139
		const TextureAtlasSprite* Spr = sprites.get(random); // :140 last constructor argument
		SuspendedParticle* P = new SuspendedParticle(level, X, Y, Z, 0.0, YS, 0.0, Spr); // :140
		P->setColor(0.1f, 0.1f, 0.3f); // :141
		P->setSize(0.001f, 0.001f); // :142
		return P;
	}

	Particle* SquidInkProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SquidInkParticle.java:71-92
	{
		return new SquidInkParticle(level, X, Y, Z, XA, YA, ZA, -16777216, sprites); // :89 0xFF000000 black, no random call
	}

	Particle* GlowInkProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // SquidInkParticle.java:49-69
	{
		// :67 ARGB.colorFromFloat(1.0F, 0.2F, 0.8F, 0.6F) = 255<<24 | 51<<16 | 204<<8 | 153 -> 0xFF33CC99
		return new SquidInkParticle(level, X, Y, Z, XA, YA, ZA, (int32)0xFF33CC99, sprites); // was 0x99FF33CC, SquidInkParticle.java:67 via ARGB.java:313-314,341-343
	}

	Particle* FreezingProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // FreezingParticle.java:62-83
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :80
		return new FreezingParticle(level, X, Y, Z, XA, YA, ZA, Spr); // :80
	}

	Particle* CloudProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // PlayerCloudParticle.java:62-83
	{
		return new PlayerCloudParticle(level, X, Y, Z, XA, YA, ZA, sprites); // :80 no random call
	}

	Particle* SneezeProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource&) // PlayerCloudParticle.java:84-107
	{
		PlayerCloudParticle* P = new PlayerCloudParticle(level, X, Y, Z, XA, YA, ZA, sprites); // :102
		P->setColor(0.22f, 1.0f, 0.53f); // :103
		P->setAlpha(0.4f); // :104
		return P;
	}

	Particle* CritProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // CritParticle.java:97-118
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :115
		return new CritParticle(level, X, Y, Z, XA, YA, ZA, Spr); // :115
	}

	Particle* DamageIndicatorProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // CritParticle.java:48-70
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :66
		CritParticle* P = new CritParticle(level, X, Y, Z, XA, YA + 1.0, ZA, Spr); // :66 yAux + 1.0
		P->setLifetime(20); // :67
		return P;
	}

	Particle* MagicProvider(const ParticleOptions&, const SpriteSet& sprites, ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& random) // CritParticle.java:72-95
	{
		const TextureAtlasSprite* Spr = sprites.get(random); // :90
		CritParticle* P = new CritParticle(level, X, Y, Z, XA, YA, ZA, Spr); // :90
		P->rCol *= 0.3f; // :91
		P->gCol *= 0.8f; // :92
		return P;
	}
}

// ParticleResources.java registerProviders, in line order: bubble :79, bubble_column_up :80, bubble_pop :81, sulfur_bubbles :82, cloud :91,
// crit :94, current_down :95, damage_indicator :96, enchanted_hit :108, freezing :116, fishing :122, rain :144, sneeze :147, squid_ink :152,
// underwater :153, splash :154, spore_blossom_air :161, crimson_spore :163, warped_spore :164, glow_squid_ink :185.
void MCPart_RegisterWater(mcp::FRegister Reg)
{
	Reg(TEXT("bubble"), &BubbleProvider);
	Reg(TEXT("bubble_column_up"), &BubbleColumnUpProvider);
	Reg(TEXT("bubble_pop"), &BubblePopProvider);
	Reg(TEXT("sulfur_bubbles"), &SulfurBubbleProvider);
	Reg(TEXT("cloud"), &CloudProvider);
	Reg(TEXT("crit"), &CritProvider);
	Reg(TEXT("current_down"), &WaterCurrentDownProvider);
	Reg(TEXT("damage_indicator"), &DamageIndicatorProvider);
	Reg(TEXT("enchanted_hit"), &MagicProvider);
	Reg(TEXT("freezing"), &FreezingProvider);
	Reg(TEXT("fishing"), &WakeProvider);
	Reg(TEXT("rain"), &WaterDropProvider);
	Reg(TEXT("sneeze"), &SneezeProvider);
	Reg(TEXT("squid_ink"), &SquidInkProvider);
	Reg(TEXT("underwater"), &UnderwaterProvider);
	Reg(TEXT("splash"), &SplashProvider);
	Reg(TEXT("spore_blossom_air"), &SporeBlossomAirProvider);
	Reg(TEXT("crimson_spore"), &CrimsonSporeProvider);
	Reg(TEXT("warped_spore"), &WarpedSporeProvider);
	Reg(TEXT("glow_squid_ink"), &GlowInkProvider);
}