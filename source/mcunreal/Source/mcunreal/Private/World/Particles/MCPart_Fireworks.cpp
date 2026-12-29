// FireworkParticles.java (FlashProvider, OverlayParticle, SparkParticle, SparkProvider, Starter) and ElderGuardianParticle.java with
// ElderGuardianParticleGroup.java's fromParticle, ported 1:1. Minecraft axes, blocks and ticks. Game thread only.
#include "World/Particles/MCPart_Fireworks.h"
#include "World/MCParticles.h"   // MCParticles::Create / AddRaw: ParticleEngine.createParticle / add
#include "Player/MCPhysics.h"    // GMCPlayer.CameraPos: the local player's eye, stand-in for gameRenderer.mainCamera().position()

using namespace mcp;

namespace
{
	// FireworkParticles.java:166-168 CREEPER_PARTICLE_COORDS
	const double CreeperCoords[12][2] = { { 0.0, 0.2 }, { 0.2, 0.2 }, { 0.2, 0.6 }, { 0.6, 0.6 }, { 0.6, 0.2 }, { 0.2, 0.2 }, { 0.2, 0.0 }, { 0.4, 0.0 }, { 0.4, -0.6 }, { 0.2, -0.6 }, { 0.2, -0.4 }, { 0.0, -0.4 } };
	// FireworkParticles.java:169-176 STAR_PARTICLE_COORDS
	const double StarCoords[6][2] = { { 0.0, 1.0 }, { 0.3455, 0.309 }, { 0.9511, 0.309 }, { 0.3795918367346939, -0.12653061224489795 }, { 0.6122448979591837, -0.8040816326530612 }, { 0.0, -0.35918367346938773 } };

	class OverlayParticle : public SingleQuadParticle // FireworkParticles.java:48-69
	{
	public:
		OverlayParticle(ClientLevel& Level, double X, double Y, double Z, const TextureAtlasSprite* Sprite) : SingleQuadParticle(Level, X, Y, Z, Sprite) // :49-50
		{
			lifetime = 4; // :51
		}
		SingleQuadParticle::Layer getLayer() const override { return SingleQuadParticle::Layer::TRANSLUCENT_LAYER; } // :55-57 Layer.TRANSLUCENT
		void extract(QuadParticleRenderState& State, const Camera& Cam, float Pt) override // :60-63
		{
			setAlpha(0.6f - ((float)age + Pt - 1.0f) * 0.25f * 0.5f); // :61
			SingleQuadParticle::extract(State, Cam, Pt); // :62 super.extract
		}
		float getQuadSize(float A) override { return 7.1f * (float)FMath::Sin((double)(((float)age + A - 1.0f) * 0.25f * PI_F)); } // :67 Mth.sin((age + a - 1) * 0.25F * (float)Math.PI)
	};

	class SparkParticle : public SimpleAnimatedParticle // FireworkParticles.java:71-137
	{
	public:
		SparkParticle(ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, const SpriteSet& Sprites)
			: SimpleAnimatedParticle(Level, X, Y, Z, Sprites, 0.1f) // :91 gravity 0.1F, friction 0.91F from the base
		{
			xd = XA; yd = YA; zd = ZA; // :92-94
			quadSize *= 0.75f; // :96
			const int32 LifeRoll = random.NextIntBound(12); // :97
			lifetime = 48 + LifeRoll; // :97
			setSpriteFromAge(sprites); // :98
		}
		void setTrail(bool bTrailOn) { trail = bTrailOn; } // :101-103
		void setTwinkle(bool bTwinkleOn) { twinkle = bTwinkleOn; } // :105-107
		void extract(QuadParticleRenderState& State, const Camera& Cam, float Pt) override // :110-114
		{
			if (!twinkle || age < lifetime / 3 || (age + lifetime) / 3 % 2 == 0) // :111 int division and modulo as in Java
			{
				SingleQuadParticle::extract(State, Cam, Pt); // :112 super.extract (SimpleAnimatedParticle does not override it)
			}
		}
		void tick() override // :117-136
		{
			SimpleAnimatedParticle::tick(); // :118 super.tick, reads the base fadeR/fadeG/fadeB/hasFade like Java
			if (trail && age < lifetime / 2 && (age + lifetime) % 2 == 0) // :119
			{
				SparkParticle* Spark = new SparkParticle(level, x, y, z, 0.0, 0.0, 0.0, sprites); // :120-122 engine is MCPart_Add below
				Spark->setAlpha(0.99f); // :123
				Spark->setColor(rCol, gCol, bCol); // :124 float overload
				Spark->age = Spark->lifetime / 2; // :125 the new spark's own lifetime
				if (hasFade) // :126 this shadow field, set only by a parent spark's tick (:127-131)
				{
					Spark->hasFade = true; // :127
					Spark->fadeR = fadeR; // :128 this shadow fields
					Spark->fadeG = fadeG; // :129
					Spark->fadeB = fadeB; // :130
				}
				Spark->twinkle = twinkle; // :133
				MCPart_Add(Spark); // :134 engine.add
			}
		}
		bool trail = false, twinkle = false; // :72-73
		float fadeR = 0, fadeG = 0, fadeB = 0; bool hasFade = false; // :75-78 shadow the base fields exactly like Java
	};

	class Starter : public NoRenderParticle // FireworkParticles.java:165-389
	{
	public:
		Starter(ClientLevel& Level, double X, double Y, double Z, double XDrift, double YDrift, double ZDrift, const TArray<FMCFireworkExplosion>& ExplosionList, bool bPlaySound)
			: NoRenderParticle(Level, X, Y, Z) // :195
		{
			xd = XDrift; yd = YDrift; zd = ZDrift; // :196-198
			PlaySound = bPlaySound; // :200 FireworkRocketEntity.java:269 passes !isSilent(); the card's signature has no playSound, so true
			check(!ExplosionList.IsEmpty()); // :201-203 throw when empty; ClientLevel.createFireworks only reaches here with a non-empty list
			Explosions = ExplosionList; // :205
			lifetime = Explosions.Num() * 2 - 1; // :206
			for (const FMCFireworkExplosion& Explosion : Explosions) // :208-214
			{
				if (Explosion.bTwinkle)
				{
					TwinkleDelay = true; // :210
					lifetime += 15; // :211
					break; // :212
				}
			}
		}
		void tick() override // :218-285
		{
			if (Life == 0 && PlaySound) // :219
			{
				const bool FarEffect = IsFarAwayFromCamera(); // :220
				bool LargeExplosion = false; // :221
				if (Explosions.Num() >= 3) // :222-223
				{
					LargeExplosion = true;
				}
				else
				{
					for (const FMCFireworkExplosion& Explosion : Explosions) // :225-230
					{
						if (Explosion.Shape == 1) // Shape.LARGE_BALL, FireworkExplosion.java:124
						{
							LargeExplosion = true;
							break;
						}
					}
				}
				const TCHAR* Sound; // :233-238 SoundEvents.java:462-469
				if (LargeExplosion)
				{
					Sound = FarEffect ? TEXT("entity.firework_rocket.large_blast_far") : TEXT("entity.firework_rocket.large_blast");
				}
				else
				{
					Sound = FarEffect ? TEXT("entity.firework_rocket.blast_far") : TEXT("entity.firework_rocket.blast");
				}
				const float Pitch = 0.95f + random.NextFloat() * 0.1f; // :240
				level.playLocalSound(x, y, z, Sound, EMCSoundSource::Ambient, 20.0f, Pitch, true); // :240 SoundSource.AMBIENT, volume 20, distanceDelay true
			}
			if (Life % 2 == 0 && Life / 2 < Explosions.Num()) // :243
			{
				const int32 EIndex = Life / 2; // :244
				const FMCFireworkExplosion& Explosion = Explosions[EIndex]; // :245
				const bool Trail = Explosion.bTrail; // :246
				const bool Twinkle = Explosion.bTwinkle; // :247
				TArray<int32> Colors = Explosion.Colors; // :248 IntList
				TArray<int32> FadeColors = Explosion.FadeColors; // :249
				if (Colors.IsEmpty()) // :250-252
				{
					Colors = { 1973019 }; // FireworkExplosion.DEFAULT_COLOR_TINTS.black(), ColorCollection.java:15-17 (the 16th tint)
				}
				switch (Explosion.Shape) // :254-269 shape ids FireworkExplosion.java:122-126
				{
				case 0: // SMALL_BALL
					CreateParticleBall(0.25, 2, Colors, FadeColors, Trail, Twinkle); // :256
					break;
				case 1: // LARGE_BALL
					CreateParticleBall(0.5, 4, Colors, FadeColors, Trail, Twinkle); // :259
					break;
				case 2: // STAR
					CreateParticleShape(0.5, &StarCoords[0][0], 6, Colors, FadeColors, Trail, Twinkle, false); // :262
					break;
				case 3: // CREEPER
					CreateParticleShape(0.5, &CreeperCoords[0][0], 12, Colors, FadeColors, Trail, Twinkle, true); // :265
					break;
				case 4: // BURST
					CreateParticleBurst(Colors, FadeColors, Trail, Twinkle); // :268
					break;
				}
				const int32 Color = Colors[0]; // :271 colors.getInt(0)
				ParticleOptions FlashOptions(TEXT("flash")); // :272 ColorParticleOption.create(ParticleTypes.FLASH, color)
				FlashOptions.Color = Color;
				MCParticles::Create(FlashOptions, FVector(x, y, z), FVector::ZeroVector); // :272 engine.createParticle(..., x, y, z, 0, 0, 0)
			}
			++Life; // :275
			if (Life > lifetime) // :276
			{
				if (TwinkleDelay && PlaySound) // :277-281
				{
					const bool FarEffect = IsFarAwayFromCamera(); // :278
					const TCHAR* Sound = FarEffect ? TEXT("entity.firework_rocket.twinkle_far") : TEXT("entity.firework_rocket.twinkle"); // :279
					const float Pitch = 0.9f + random.NextFloat() * 0.15f; // :280
					level.playLocalSound(x, y, z, Sound, EMCSoundSource::Ambient, 20.0f, Pitch, true); // :280
				}
				remove(); // :283
			}
		}
		bool IsFarAwayFromCamera() const { return FVector::DistSquared(GMCPlayer.CameraPos(0.0f), FVector(x, y, z)) >= 256.0; } // :287-290 mainCamera().position().distanceToSqr >= 256.0
		void CreateParticle(double X, double Y, double Z, double XA, double YA, double ZA, const TArray<int32>& RgbColors, const TArray<int32>& FadeColors, bool bTrail, bool bTwinkle) // :292-312
		{
			static const ParticleOptions FireworkOptions(TEXT("firework")); // :304 ParticleTypes.FIREWORK
			auto* Spark = (SparkParticle*)MCParticles::Create(FireworkOptions, FVector(X, Y, Z), FVector(XA, YA, ZA)); // :304 engine.createParticle, cast as in Java
			if (!Spark) return;
			Spark->setTrail(bTrail); // :305
			Spark->setTwinkle(bTwinkle); // :306
			Spark->setAlpha(0.99f); // :307
			const int32 ColorRoll = random.NextIntBound(RgbColors.Num()); // :308 Util.getRandom Util.java:741-743
			Spark->setColor(RgbColors[ColorRoll]); // :308
			if (!FadeColors.IsEmpty()) // :309-311
			{
				const int32 FadeRoll = random.NextIntBound(FadeColors.Num()); // :310 Util.getRandom
				Spark->setFadeColor(FadeColors[FadeRoll]); // :310
			}
		}
		void CreateParticleBall(double BaseSpeed, int32 Steps, const TArray<int32>& RgbColors, const TArray<int32>& FadeColors, bool bTrail, bool bTwinkle) // :314-335
		{
			const double XX = x, YY = y, ZZ = z; // :317-319 snapshots
			for (int32 YStep = -Steps; YStep <= Steps; ++YStep) // :321
			{
				for (int32 XStep = -Steps; XStep <= Steps; ++XStep) // :322
				{
					for (int32 ZStep = -Steps; ZStep <= Steps; ++ZStep) // :323
					{
						const double RX1 = random.NextDouble(), RX2 = random.NextDouble(); // :324 two nextDouble, left to right
						const double XA = XStep + (RX1 - RX2) * 0.5;
						const double RY1 = random.NextDouble(), RY2 = random.NextDouble(); // :325
						const double YA = YStep + (RY1 - RY2) * 0.5;
						const double RZ1 = random.NextDouble(), RZ2 = random.NextDouble(); // :326
						const double ZA = ZStep + (RZ1 - RZ2) * 0.5;
						const double Gauss = random.NextGaussian(); // :327
						const double Len = FMath::Sqrt(XA * XA + YA * YA + ZA * ZA) / BaseSpeed + Gauss * 0.05; // :327
						CreateParticle(XX, YY, ZZ, XA / Len, YA / Len, ZA / Len, RgbColors, FadeColors, bTrail, bTwinkle); // :328
						if (YStep != -Steps && YStep != Steps && XStep != -Steps && XStep != Steps) // :329-331
						{
							ZStep += Steps * 2 - 1;
						}
					}
				}
			}
		}
		void CreateParticleShape(double BaseSpeed, const double* Coords, int32 CoordCount, const TArray<int32>& RgbColors, const TArray<int32>& FadeColors, bool bTrail, bool bTwinkle, bool bFlat) // :337-376
		{
			const double SX = Coords[0], SY = Coords[1]; // :346-347 coords[0][0], coords[0][1]
			CreateParticle(x, y, z, SX * BaseSpeed, SY * BaseSpeed, 0.0, RgbColors, FadeColors, bTrail, bTwinkle); // :348
			const float BaseAngle = random.NextFloat() * PI_F; // :349 nextFloat() * (float)Math.PI
			const double AngleMod = bFlat ? 0.034 : 0.34; // :350
			for (int32 AngleStep = 0; AngleStep < 3; ++AngleStep) // :352
			{
				const double Angle = (double)BaseAngle + (double)((float)AngleStep * PI_F) * AngleMod; // :353 angleStep * (float)Math.PI is float, then * angleMod is double
				double Ox = SX, Oy = SY; // :354-355
				for (int32 C = 1; C < CoordCount; ++C) // :357 coords.length
				{
					const double TX = Coords[C * 2], TY = Coords[C * 2 + 1]; // :358-359
					for (double SubStep = 0.25; SubStep <= 1.0; SubStep += 0.25) // :361
					{
						double XA = lerp(SubStep, Ox, TX) * BaseSpeed; // :362 Mth.lerp(subStep, ox, tx) * baseSpeed
						const double YA = lerp(SubStep, Oy, TY) * BaseSpeed; // :363
						double ZA = XA * FMath::Sin(Angle); // :364 xa * Math.sin(angle)
						XA *= FMath::Cos(Angle); // :365 xa *= Math.cos(angle)
						for (double Flip = -1.0; Flip <= 1.0; Flip += 2.0) // :367-369
						{
							CreateParticle(x, y, z, XA * Flip, YA, ZA * Flip, RgbColors, FadeColors, bTrail, bTwinkle); // :368
						}
					}
					Ox = TX; Oy = TY; // :372-373
				}
			}
		}
		void CreateParticleBurst(const TArray<int32>& RgbColors, const TArray<int32>& FadeColors, bool bTrail, bool bTwinkle) // :378-388
		{
			const double BaseOffX = random.NextGaussian() * 0.05; // :379
			const double BaseOffZ = random.NextGaussian() * 0.05; // :380
			for (int32 I = 0; I < 70; ++I) // :382
			{
				const double GX = random.NextGaussian(); // :383
				const double XA = xd * 0.5 + GX * 0.15 + BaseOffX;
				const double GZ = random.NextGaussian(); // :384
				const double ZA = zd * 0.5 + GZ * 0.15 + BaseOffZ;
				const double GY = random.NextDouble(); // :385 nextDouble, not nextGaussian
				const double YA = yd * 0.5 + GY * 0.5;
				CreateParticle(x, y, z, XA, YA, ZA, RgbColors, FadeColors, bTrail, bTwinkle); // :386
			}
		}
		bool PlaySound = false; // :177
		int32 Life = 0; // :178
		TArray<FMCFireworkExplosion> Explosions; // :180 (engine :179 is MCParticles::Create / MCPart_Add)
		bool TwinkleDelay = false; // :181
	};

	class ElderGuardianParticle : public MeshParticle // ElderGuardianParticle.java:13-27
	{
	public:
		ElderGuardianParticle(ClientLevel& Level, double X, double Y, double Z) : MeshParticle(Level, X, Y, Z) // :17-18
		{
			Model = mcm::MakeModel("GuardianParticleModel", "elder_guardian#main"); // :19 bakeLayer(ModelLayers.ELDER_GUARDIAN)
			gravity = 0.0f; // :20
			lifetime = 30; // :21
		}
		ParticleRenderType getGroup() const override { return ParticleRenderType::ELDER_GUARDIANS; } // :25-27
		void extractMesh(FMCItemMeshes& Out, const Camera& Cam, float Pt) override // ElderGuardianParticleGroup.java:34-48 fromParticle, :55 submit
		{
			const float AgeScale = ((float)age + Pt) / lifetime; // :37 (age + partialTickTime) / lifetime
			const float Alpha = 0.05f + 0.5f * (float)FMath::Sin((double)(AgeScale * PI_F)); // :38 0.05F + 0.5F * Mth.sin(ageScale * (float)Math.PI)
			FMCPose Pose;
			FVector Axis; float Angle = 0.0f;
			Cam.Rotation.ToAxisAndAngle(Axis, Angle); // :42 poseStack.rotate(camera.rotation())
			if (Angle != 0.0f) Pose.RotAxis(Axis, (double)Angle); // identity when the angle is 0, avoids normalizing a zero axis
			Pose.Deg(XP, (double)(60.0f - 150.0f * AgeScale)); // :43 rotateDegrees(Axis.XP, 60.0F - 150.0F * ageScale)
			Pose.Scale(0.42553192, -0.42553192, -0.42553192); // :44-45
			Pose.Translate(0.0, -0.56, 3.5); // :46
			FMCModelMesh& Mesh = Out.FindOrAdd(TEXT("mob/guardian/guardian_elder|t")); // :15 entityTranslucent(GUARDIAN_ELDER_LOCATION), translucent
			const int32 First = Mesh.P.Num();
			if (Model) MCModel_Emit(*Model->root, Pose, FColor(255, 255, 255, 255), 255, 0.0, Mesh); // :39 colorFromFloat(alpha, 1, 1, 1) white tint, :55 light 15728880, NO_OVERLAY
			const uint8 A = (uint8)FMath::FloorToInt(Alpha * 255.0f); // :39 ARGB.as8BitChannel(alpha) = Mth.floor(alpha * 255), ARGB.java:341-343
			for (int32 I = First; I < Mesh.P.Num(); ++I) // every new vertex, :55 15728880 = block 15, sky 15 = light coords (240, 240)
			{
				Mesh.L.Add(FVector2D(240, 240));
				Mesh.C[I].A = A;
			}
		}
		std::unique_ptr<mcm::Model> Model; // :14 model
	};

	// FireworkParticles.java:30-45 FlashProvider.createParticle; the provider signature carries the SpriteSet (ParticleResources.java:130)
	Particle* FlashProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random)
	{
		OverlayParticle* P = new OverlayParticle(Level, X, Y, Z, Sprites.get(Random)); // :41
		P->setColor(Options.red(), Options.green(), Options.blue()); // :42 ColorParticleOption.getRed/Green/Blue = ARGB channel / 255.0F, ColorParticleOption.java:32-46
		P->setAlpha(Options.alpha()); // :43 getAlpha
		return P;
	}

	// FireworkParticles.java:146-162 SparkProvider.createParticle; ParticleResources.java:121
	Particle* SparkProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random)
	{
		SparkParticle* P = new SparkParticle(Level, X, Y, Z, XA, YA, ZA, Sprites); // :157-159 Minecraft.getInstance().particleEngine is MCPart_Add
		P->setAlpha(0.99f); // :160
		return P;
	}

	// ElderGuardianParticle.java:30-42 Provider.createParticle; ParticleResources.java:107
	Particle* ElderGuardianProvider(const ParticleOptions& Options, const SpriteSet& Sprites, ClientLevel& Level, double X, double Y, double Z, double XA, double YA, double ZA, RandomSource& Random)
	{
		return new ElderGuardianParticle(Level, X, Y, Z); // :41
	}
}

void MCPart_CreateFireworks(mcp::ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, const TArray<FMCFireworkExplosion>& Explosions, TFunctionRef<void(mcp::Particle*)> AddToEngine) // ClientLevel.java:757-774 createFireworks
{
	if (Explosions.IsEmpty()) // :767
	{
		static const ParticleOptions Poof(TEXT("poof")); // :769 ParticleTypes.POOF
		RandomSource& Random = level.getRandom(); // :768-769 this.random, the level's own
		for (int32 I = 0; I < Random.NextIntBound(3) + 2; ++I) // :768 random.NextIntBound(3) + 2, rolled every iteration as in Java
		{
			const double VX = Random.NextGaussian() * 0.05; // :769 first nextGaussian
			const double VZ = Random.NextGaussian() * 0.05; // :769 second nextGaussian, left to right
			level.addParticle(Poof, X, Y, Z, VX, 0.005, VZ); // :769
		}
	}
	else // :771-773
	{
		AddToEngine(new Starter(level, X, Y, Z, XA, YA, ZA, Explosions, true)); // FireworkRocketEntity.java:269
	}
}

void MCPart_RegisterFireworks(mcp::FRegister Reg) // ParticleResources.java:107, 121, 130
{
	Reg(TEXT("elder_guardian"), ElderGuardianProvider); // :107 new ElderGuardianParticle.Provider()
	Reg(TEXT("firework"), SparkProvider);
	Reg(TEXT("flash"), FlashProvider);
}