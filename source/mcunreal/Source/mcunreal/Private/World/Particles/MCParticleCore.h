// The client's particle classes, kept in the shape and with the names of the Java (c264 client/particle): Particle, SingleQuadParticle, SpriteSet,
// ParticleProvider and what they ask of the level. Each particle type is a small class in World/Particles/MCPart_*.cpp, ported 1:1 from its Java file.
// Minecraft axes, blocks and ticks. Game thread only.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "Render/MCWeather.h"
#include "Sound/MCSoundEngine.h"
#include "World/MCItemModels.h"

namespace mcp
{
	using RandomSource = FMCWeaRandom; // NextFloat() NextDouble() NextIntBound(n) NextGaussian() NextInt(); nextBoolean() = NextBool(R)
	inline bool NextBool(RandomSource& R) { return R.Next(1) != 0; }
	inline float randomBetween(RandomSource& R, float Min, float Max) { return R.NextFloat() * (Max - Min) + Min; }            // Mth.randomBetween
	inline int32 randomBetweenInclusive(RandomSource& R, int32 Min, int32 Max) { return R.NextIntBound(Max - Min + 1) + Min; } // Mth.randomBetweenInclusive
	inline double lerp(double A, double O, double N) { return O + A * (N - O); }      // Mth.lerp(a, old, new)
	inline float lerpf(float A, float O, float N) { return O + A * (N - O); }
	inline float clampf(float V, float Lo, float Hi) { return V < Lo ? Lo : FMath::Min(V, Hi); }
	inline float clampedLerp(float F, float A, float B) { return F < 0.0f ? A : F > 1.0f ? B : A + F * (B - A); } // Mth.clampedLerp(factor, min, max)
	inline constexpr float PI_F = 3.14159265358979f;

	// LightCoordsUtil
	inline constexpr int32 FULL_BRIGHT = 15728880, FULL_SKY = 15728640;
	inline int32 withBlock(int32 Coords, int32 Block) { return (Coords & 0xFF0000) | (Block << 4); }
	inline int32 addSmoothBlockEmission(int32 Coords, float Emission) { Emission = clampf(Emission, 0.0f, 1.0f); const int32 B = FMath::Min((Coords & 255) + (int32)(Emission * 240.0f), 240); return (B & 255) | ((Coords >> 16 & 255) << 16); }

	enum class ETexture : uint8 { Particles, Blocks, Items };
	struct TextureAtlasSprite
	{
		ETexture Atlas = ETexture::Particles; bool bTranslucent = false; // sprite.transparency().hasTranslucent()
		float U0 = 0, V0 = 0, U1 = 0, V1 = 0;                            // v runs down, as in Java
		int32 Frames = 1; float FrameV = 0;                              // animated sprites: v distance between frames
		float getU0() const { return U0; } float getU1() const { return U1; } float getV0() const { return V0; } float getV1() const { return V1; }
		float getU(float O) const { return U0 + (U1 - U0) * O; } float getV(float O) const { return V0 + (V1 - V0) * O; }
	};
	struct SpriteSet
	{
		TArray<const TextureAtlasSprite*> Sprites; // never empty: a type without sprites gets the missing sprite
		const TextureAtlasSprite* get(int32 Index, int32 Max) const { return Sprites[FMath::Clamp(Index * (Sprites.Num() - 1) / FMath::Max(Max, 1), 0, Sprites.Num() - 1)]; } // MutableSpriteSet.get(int, int)
		const TextureAtlasSprite* get(RandomSource& R) const { return Sprites[R.NextIntBound(Sprites.Num())]; }
		const TextureAtlasSprite* first() const { return Sprites[0]; }
		int32 size() const { return Sprites.Num(); }
	};

	// Every ParticleOptions record in one: only the fields of the type are set (see the reader in MCParticleCore.cpp).
	struct ParticleOptions
	{
		int32 Type = -1;                  // registry id, TypeId("smoke")
		uint32 State = 0;                 // block, block_marker, falling_dust, dust_pillar, block_crumble
		int32 ItemId = 0;                 // item
		int32 Color = -1, ToColor = -1;   // ARGB / RGB int: dust, dust_color_transition, entity_effect, tinted_leaves, flash, effect, instant_effect, trail
		float Scale = 1.0f, Power = 1.0f; // dust scale; effect, instant_effect, dragon_breath power
		float Roll = 0, Radius = 0, PopChance = 0, BaseScale = 0; // sculk_charge; current_down; bubble_column_up; geyser_base/geyser_poof float
		int32 Delay = 0, Duration = 0, WaterBlocks = 0;           // shriek; vibration arrival ticks and trail duration; geyser family
		FVector Target = FVector::ZeroVector; int32 TargetEntity = 0; float TargetYOffset = 0; // vibration (entity id when not 0), trail
		ParticleOptions() {}
		explicit ParticleOptions(const TCHAR* Name);
		float red() const { return (Color >> 16 & 255) / 255.0f; } float green() const { return (Color >> 8 & 255) / 255.0f; } float blue() const { return (Color & 255) / 255.0f; } float alpha() const { return (Color >> 24 & 255) / 255.0f; }
	};
	int32 TypeId(const FString& Name); // "smoke" or "minecraft:smoke"; -1 unknown
	int32 TypeCount();

	struct AABB
	{
		double minX = 0, minY = 0, minZ = 0, maxX = 0, maxY = 0, maxZ = 0;
		AABB move(double X, double Y, double Z) const { return { minX + X, minY + Y, minZ + Z, maxX + X, maxY + Y, maxZ + Z }; }
	};

	struct ClientLevel // positions are world doubles; the block is BlockPos.containing(x, y, z)
	{
		class UWorld* World = nullptr;
		uint32 getBlockState(double X, double Y, double Z) const;
		bool isAir(double X, double Y, double Z) const;
		int32 getFluid(double X, double Y, double Z) const;          // getFluidState: 0 empty, 1 water (FluidTags.WATER), 2 lava (FluidTags.LAVA)
		bool isFluidSource(double X, double Y, double Z) const;      // isSource()
		float getFluidHeight(double X, double Y, double Z) const;    // getFluidState(pos).getHeight(level, pos), 0..1 above the block's floor
		double getCollisionTop(double X, double Y, double Z) const;  // getCollisionShape(level, pos).max(Axis.Y, x - pos.x, z - pos.z); -infinity when nothing is there
		bool hasChunkAt(double X, double Z) const;
		int32 getLightCoords(double X, double Y, double Z) const;    // LightCoordsUtil.getLightCoords(level, pos)
		FVector collide(const FVector& Move, const AABB& B) const;   // Entity.collideBoundingBox without entities
		void playLocalSound(double X, double Y, double Z, const TCHAR* Sound, EMCSoundSource Source, float Volume, float Pitch, bool bDistanceDelay) const;
		bool getNearestPlayer(double X, double Y, double Z, double Dist, FVector& Pos, FVector& Delta) const; // its position() and getDeltaMovement()
		bool getEntityPosition(int32 Id, FVector& Pos) const;
		void addParticle(const ParticleOptions& Options, double X, double Y, double Z, double XD, double YD, double ZD);
		void addAlwaysVisibleParticle(const ParticleOptions& Options, double X, double Y, double Z, double XD, double YD, double ZD);
		RandomSource& getRandom() const;                             // the level's own random
		// block looks (Data/mcparticlelooks.bin)
		const TextureAtlasSprite* getParticleSprite(uint32 State) const;       // getParticleMaterial(state).sprite()
		bool shouldSpawnTerrainParticles(uint32 State) const; bool isInvisibleShape(uint32 State) const; bool isMovingPiston(uint32 State) const; bool isAirState(uint32 State) const; bool isBlock(uint32 State, const TCHAR* Name) const;
		bool hasParticleTint(uint32 State) const;                              // getTintSource(state, 0) != null
		int32 getParticleTint(uint32 State, double X, double Y, double Z) const; // colorAsTerrainParticle, 0xRRGGBB
		int32 getDustColor(uint32 State, double X, double Y, double Z) const;  // FallingBlock.getDustColor, tint source or map colour as in FallingDustParticle.Provider
		const TextureAtlasSprite* getItemSprite(int32 ItemId, RandomSource& R) const; // pickParticleMaterial of the item's GROUND state, or the missing sprite
	};

	struct Camera { FVector Position = FVector::ZeroVector; FQuat Rotation = FQuat::Identity; }; // Minecraft axes
	// Quaternionf: rotationY(a).rotateX(b) = rotationY(a) * rotationX(b)
	inline FQuat rotationX(double A) { return FQuat(FMath::Sin(A * 0.5), 0, 0, FMath::Cos(A * 0.5)); }
	inline FQuat rotationY(double A) { return FQuat(0, FMath::Sin(A * 0.5), 0, FMath::Cos(A * 0.5)); }
	inline FQuat rotationZ(double A) { return FQuat(0, 0, FMath::Sin(A * 0.5), FMath::Cos(A * 0.5)); }

	enum class ParticleRenderType : uint8 { SINGLE_QUADS, ITEM_PICKUP, ELDER_GUARDIANS, NO_RENDER, Num };
	enum class ParticleLimit : uint8 { NONE, SPORE_BLOSSOM, Num }; // SPORE_BLOSSOM: 1000

	struct LifetimeAlpha
	{
		float startAlpha = 1, endAlpha = 1, startAtNormalizedAge = 0, endAtNormalizedAge = 1;
		bool isOpaque() const { return startAlpha >= 1.0f && endAlpha >= 1.0f; }
		float currentAlphaForAge(int32 Age, int32 Lifetime, float Pt) const { if (FMath::Abs(endAlpha - startAlpha) < 1.0e-5f) return startAlpha; return clampedLerp(((Age + Pt) / Lifetime - startAtNormalizedAge) / (endAtNormalizedAge - startAtNormalizedAge), startAlpha, endAlpha); }
	};

	class Particle
	{
	public:
		Particle(ClientLevel& level, double x, double y, double z);
		Particle(ClientLevel& level, double x, double y, double z, double xa, double ya, double za);
		virtual ~Particle() {}
		Particle* setPower(float power) { xd *= power; yd = (yd - 0.1f) * power + 0.1f; zd *= power; return this; }
		void setParticleSpeed(double X, double Y, double Z) { xd = X; yd = Y; zd = Z; }
		virtual Particle* scale(float S) { setSize(0.2f * S, 0.2f * S); return this; }
		void setLifetime(int32 L) { lifetime = L; } int32 getLifetime() const { return lifetime; }
		virtual void tick();
		virtual ParticleRenderType getGroup() const = 0;
		virtual ParticleLimit getParticleLimit() const { return ParticleLimit::NONE; }
		void remove() { removed = true; } bool isAlive() const { return !removed; }
		void setPos(double X, double Y, double Z);
		virtual void move(double xa, double ya, double za);
		virtual int32 getLightCoords(float a);
		const AABB& getBoundingBox() const { return bb; } void setBoundingBox(const AABB& B) { bb = B; }

		ClientLevel& level;
		double xo = 0, yo = 0, zo = 0, x = 0, y = 0, z = 0, xd = 0, yd = 0, zd = 0;
		bool onGround = false, hasPhysics = true, removed = false;
		float bbWidth = 0.6f, bbHeight = 1.8f;
		RandomSource random; // its own, seeded at construction
		int32 age = 0, lifetime = 0;
		float gravity = 0, friction = 0.98f;
		bool speedUpWhenYMotionIsBlocked = false;
	protected:
		void setSize(float w, float h);
		void setLocationFromBoundingbox() { x = (bb.minX + bb.maxX) / 2.0; y = bb.minY; z = (bb.minZ + bb.maxZ) / 2.0; }
	private:
		AABB bb; bool stoppedByCollision = false;
	};

	struct QuadParticleRenderState; // collects the quads of a frame

	class SingleQuadParticle : public Particle
	{
	public:
		enum class Layer : uint8 { OPAQUE_LAYER, TRANSLUCENT_LAYER, BY_SPRITE }; // the atlas always comes from the sprite: OPAQUE*, TRANSLUCENT*, Layer.bySprite(sprite)
		enum class FacingCameraMode : uint8 { LOOKAT_XYZ, LOOKAT_Y };
		enum class UvFlip : uint8 { NONE, HORIZONTAL, VERTICAL, BOTH };
		static UvFlip randomUvFlip(RandomSource& R) { return (UvFlip)R.NextIntBound(4); }
		static UvFlip randomHorizontalUvFlip(RandomSource& R) { return NextBool(R) ? UvFlip::HORIZONTAL : UvFlip::NONE; }

		SingleQuadParticle(ClientLevel& level, double x, double y, double z, const TextureAtlasSprite* sprite);
		SingleQuadParticle(ClientLevel& level, double x, double y, double z, double xa, double ya, double za, const TextureAtlasSprite* sprite);
		virtual FacingCameraMode getFacingCameraMode() const { return FacingCameraMode::LOOKAT_XYZ; }
		virtual void extract(QuadParticleRenderState& state, const Camera& camera, float partialTickTime);
		virtual float getQuadSize(float) { return quadSize; }
		Particle* scale(float S) override { quadSize *= S; return Particle::scale(S); }
		ParticleRenderType getGroup() const override { return ParticleRenderType::SINGLE_QUADS; }
		void setSpriteFromAge(const SpriteSet& sprites) { if (!removed) setSprite(sprites.get(age, lifetime)); }
		void setSprite(const TextureAtlasSprite* icon) { sprite = icon; }
		virtual float getU0() { return flipU() ? sprite->getU1() : sprite->getU0(); }
		virtual float getU1() { return flipU() ? sprite->getU0() : sprite->getU1(); }
		virtual float getV0() { return flipV() ? sprite->getV1() : sprite->getV0(); }
		virtual float getV1() { return flipV() ? sprite->getV0() : sprite->getV1(); }
		virtual Layer getLayer() const = 0;
		void setColor(float r, float g, float b) { rCol = r; gCol = g; bCol = b; }
		void setAlpha(float a) { alpha = a; }

		float quadSize = 0, rCol = 1, gCol = 1, bCol = 1, alpha = 1, roll = 0, oRoll = 0;
		const TextureAtlasSprite* sprite; UvFlip uvFlip = UvFlip::NONE;
	protected:
		void extractRotatedQuad(QuadParticleRenderState& state, const Camera& camera, const FQuat& rotation, float partialTickTime);
		void extractRotatedQuad(QuadParticleRenderState& state, const FQuat& rotation, float x, float y, float z, float partialTickTime); // x, y, z relative to the camera
	private:
		bool flipU() const { return uvFlip == UvFlip::HORIZONTAL || uvFlip == UvFlip::BOTH; } bool flipV() const { return uvFlip == UvFlip::VERTICAL || uvFlip == UvFlip::BOTH; }
	};

	class NoRenderParticle : public Particle
	{
	public:
		using Particle::Particle;
		ParticleRenderType getGroup() const override { return ParticleRenderType::NO_RENDER; }
	};

	// A particle drawn as its own mesh (item pickup, elder guardian): vertices relative to the camera position.
	class MeshParticle : public Particle
	{
	public:
		using Particle::Particle;
		virtual void extractMesh(FMCItemMeshes& Out, const Camera& camera, float partialTickTime) = 0;
	};

	// Base classes that several files share.
	class RisingParticle : public SingleQuadParticle // RisingParticle.java
	{
	public:
		RisingParticle(ClientLevel& level, double x, double y, double z, double xd, double yd, double zd, const TextureAtlasSprite* sprite);
	};
	class BaseAshSmokeParticle : public SingleQuadParticle // BaseAshSmokeParticle.java
	{
	public:
		BaseAshSmokeParticle(ClientLevel& level, double x, double y, double z, float dirX, float dirY, float dirZ, double xa, double ya, double za, float scale, const SpriteSet& sprites, float colorRandom, int32 maxLifetime, float gravity, bool hasPhysics);
		Layer getLayer() const override { return Layer::OPAQUE_LAYER; }
		float getQuadSize(float a) override;
		void tick() override;
		const SpriteSet& sprites;
	};
	class SimpleAnimatedParticle : public SingleQuadParticle // SimpleAnimatedParticle.java
	{
	public:
		SimpleAnimatedParticle(ClientLevel& level, double x, double y, double z, const SpriteSet& sprites, float gravity);
		void setColor(int32 rgb); void setFadeColor(int32 rgb); using SingleQuadParticle::setColor;
		Layer getLayer() const override { return Layer::TRANSLUCENT_LAYER; }
		void tick() override;
		int32 getLightCoords(float) override { return FULL_BRIGHT; }
		const SpriteSet& sprites; float fadeR = 0, fadeG = 0, fadeB = 0; bool hasFade = false;
	};

	// ParticleProvider.createParticle.
	using ParticleProvider = Particle* (*)(const ParticleOptions& options, const SpriteSet& sprites, ClientLevel& level, double x, double y, double z, double xAux, double yAux, double zAux, RandomSource& random);
	using FRegister = TFunctionRef<void(const TCHAR* Type, ParticleProvider Provider)>; // Type "smoke", from ParticleResources.java registerProviders
}
