// Client-side per-tick particles of projectiles, items, vehicles, bosses and the Entity/LivingEntity base (Q50g).
// Ports level.addParticle/addAlwaysVisibleParticle from tick()/aiStep()/baseTick() in m264/net/minecraft/world/entity.
#include "Entity/MCEntityParticlesA.h"
#include "MCUltra.h"

#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCProjectileMotion.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Render/MCWeather.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCEnvironment.h"
#include "World/MCParticles.h"
#include "World/Particles/MCParticleCore.h"

namespace
{
	uint32 StateAt(UMCConnection& C, double X, double Y, double Z) { return C.GetBlockStateAt(FMath::FloorToInt32(X), FMath::FloorToInt32(Y), FMath::FloorToInt32(Z)); }

	// Entity.getRandomX/Z(spread) (:3909-3911, :3949-3951), getRandomY() (:3929-3931).
	FVector2f CurSize(0.6f, 1.8f); // box of the entity being ticked (width, height), set at the top of the Tick (game thread only)
	double RndX(FMCWeaRandom& R, double X, double Spread) { return X + CurSize.X * (2.0 * R.NextDouble() - 1.0) * Spread; } // getX(progress) = x + width * progress
	double RndZ(FMCWeaRandom& R, double Z, double Spread) { return Z + CurSize.X * (2.0 * R.NextDouble() - 1.0) * Spread; }
	double RndY(FMCWeaRandom& R, double Y) { return Y + CurSize.Y * R.NextDouble(); }

	// ColorParticleOption.create(ENTITY_EFFECT, r, g, b): floats 0..1 stored as ARGB with alpha 255.
	int32 EffectColor(float R, float G, float B) { return (int32)0xFF000000 | ((int32)(R * 255.0f) << 16) | ((int32)(G * 255.0f) << 8) | (int32)(B * 255.0f); }

	int32 MetaI(const FMCEntityRecord& E, int32 Key, int32 Def) { const FMCMetaValue* M = E.Metadata.Find(Key); return M ? M->IntVal : Def; }
	float MetaF(const FMCEntityRecord& E, int32 Key, float Def) { const FMCMetaValue* M = E.Metadata.Find(Key); return (M && M->Floats.Num() > 0) ? M->Floats[0] : Def; }

	// Vec3.yRot(a): x' = x*cos a + z*sin a; z' = z*cos a - x*sin a.
	FVector YRot(const FVector& V, float A)
	{
		const float CA = FMath::Cos(A), SA = FMath::Sin(A);
		return FVector(V.X * CA + V.Z * SA, V.Y, V.Z * CA - V.X * SA);
	}

	// Entity.getViewVector: MC yaw 0 = +Z, clockwise positive.
	FVector ViewVector(float Yaw, float Pitch)
	{
		const float YR = FMath::DegreesToRadians(Yaw), PR = FMath::DegreesToRadians(Pitch);
		return FVector(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	}

	const mcp::ParticleOptions& DragonBreath() { static const mcp::ParticleOptions O(TEXT("dragon_breath")); return O; } // PowerParticleOption.create(DRAGON_BREATH, 1.0F): Power defaults to 1.0

	// Entity.spawnSprintParticle (:1768-1786), from baseTick :547-549 when canSpawnSprintParticle (= the bSprintFlag parameter, :1764-1765).
	void SpawnSprintParticle(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, UMCConnection& C, FMCWeaRandom& R)
	{
		const uint32 BlockState = StateAt(C, Pos.X, Pos.Y - 0.2, Pos.Z); // getOnPosLegacy() = getOnPos(0.2F) (:1073-1075, :1085)
		if (MCParticles::Level().isInvisibleShape(BlockState)) return; // renderShape != INVISIBLE (:1771)
		const double SX = Pos.X + (R.NextDouble() - 0.5) * (double)Size.X; // :1774
		const double SZ = Pos.Z + (R.NextDouble() - 0.5) * (double)Size.X; // :1775
		// The clamps at :1776-1782 are no-ops here: blockPosition() floors equal the getOnPosLegacy floors in X/Z.
		mcp::ParticleOptions O; O.Type = mcp::TypeId(TEXT("block")); O.State = BlockState; // BlockParticleOption (:1784)
		MCParticles::Add(O, FVector(SX, Pos.Y + 0.1, SZ), FVector(E.Delta.X * -4.0, 1.5, E.Delta.Z * -4.0)); // :1784
	}

	// Entity.doWaterSplashEffect (:1724-1753), reached from updateFluidInteraction (:1705-1716) via onEnterFluid (:1718-1722) on water entry.
	void WaterSplash(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, double SurfaceY, FMCWeaRandom& R)
	{
		// getControllingPassenger: its movement counts, and a passenger has none on the client (Entity.rideTick :2425 sets it to zero every tick)
		bool bDriven = false; if (E.Passengers.Num()) { const FString& T = E.TypeName; const bool bBoat = T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")); const FMCEntityRecord* First = MCSound_Connection() ? MCSound_Connection()->EntityStore.Find(E.Passengers[0]) : nullptr;
			const bool bPlayer = MCSound_Connection() && E.Passengers[0] == MCSound_Connection()->EntityStore.PlayerEid; bDriven = bBoat ? bPlayer || (First && First->IsLiving()) : E.IsLiving() && !E.Equip[7].IsEmpty() && (bPlayer || (First && First->TypeName.EndsWith(TEXT("player")))); }
		const FVector Mov = bDriven ? FVector::ZeroVector : E.Delta;
		R.NextFloat(); R.NextFloat(); // sound pitch 1.0F + (nextFloat - nextFloat) * 0.4F (:1730/:1732), consumed on both branches
		const float Width = Size.X; // :1735
		const double YT = SurfaceY; // :1736-1738
		for (int32 I = 0; (float)I < 1.0F + Width * 20.0F; I++) // :1740 int i vs float bound
		{
			const double XO = (R.NextDouble() * 2.0 - 1.0) * Width; // :1741
			const double ZO = (R.NextDouble() * 2.0 - 1.0) * Width; // :1742
			MCParticles::Add(TEXT("bubble"), FVector(Pos.X + XO, YT, Pos.Z + ZO), FVector(Mov.X, Mov.Y - R.NextDouble() * 0.2, Mov.Z)); // :1743
		}
		for (int32 I = 0; (float)I < 1.0F + Width * 20.0F; I++) // :1746
		{
			const double XO = (R.NextDouble() * 2.0 - 1.0) * Width; // :1747
			const double ZO = (R.NextDouble() * 2.0 - 1.0) * Width; // :1748
			MCParticles::Add(TEXT("splash"), FVector(Pos.X + XO, YT, Pos.Z + ZO), Mov); // :1749
		}
	}

	// Entity.baseTick :533-555: sprint particle (:547-549) + fluid entry (:554). bSplash=false: AreaEffectCloud overrides doWaterSplashEffect empty (:120-121).
	void EntityBase(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R, bool bSplash = true)
	{
		if (bSprintFlag) SpawnSprintParticle(E, Pos, Size, C, R);
		if (bSplash && bInWater && !St.bWasInWater && St.bSeen) WaterSplash(E, Pos, Size, SurfaceY, R); // :1707 firstTick guard
		St.bWasInWater = bInWater;
	}

	// AbstractArrow.tick :171-270, shared by arrow and spectral_arrow. Returns true when super.tick() (:268) ran (flying branch).
	bool AbstractArrowFlow(const FMCEntityRecord& E, const FVector& PosO, bool bInWater, FMCEntityParticlesA& St)
	{
		const int32 Flags = MetaI(E, MCKey::AbstractArrow::ID_FLAGS, 0);
		if (MetaI(E, MCKey::AbstractArrow::IN_GROUND, 0) != 0 && (Flags & 2) == 0) // isInGround && physicsEnabled (:200); isNoPhysics = flags & 2 (:710-712)
		{
			St.InGroundTime++; // :209
			return false; // no super.tick() in this branch (:200-216)
		}
		St.InGroundTime = 0; // :218
		if (bInWater) for (int32 I = 0; I < 4; I++) MCParticles::Add(TEXT("bubble"), FVector(PosO.X - E.Delta.X * 0.25, PosO.Y - E.Delta.Y * 0.25, PosO.Z - E.Delta.Z * 0.25), E.Delta); // :220-223 addBubbleParticles at the pre-move position; Projectile.java:208-218
		if ((Flags & 1) != 0) for (int32 I = 0; I < 4; I++) MCParticles::Add(TEXT("crit"), FVector(PosO.X + E.Delta.X * I / 4.0, PosO.Y + E.Delta.Y * I / 4.0, PosO.Z + E.Delta.Z * I / 4.0), FVector(-E.Delta.X, -E.Delta.Y + 0.2, -E.Delta.Z)); // :225-238 isCritArrow = flags & 1 (:688-691)
		return true;
	}

	// Arrow.makeParticle (:92-102) via the Arrow.tick client branch (:78-85): ENTITY_EFFECT(colorValue) at getRandomX(0.5)/getRandomY()/getRandomZ(0.5).
	void ArrowClient(const FMCEntityRecord& E, const FVector& Pos, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		const int32 Color = MetaI(E, MCKey::Arrow::ID_EFFECT_COLOR, -1); // ID_EFFECT_COLOR default -1 (:72)
		if (Color == -1) return; // :94
		int32 Count = 0;
		if (MetaI(E, MCKey::AbstractArrow::IN_GROUND, 0) != 0) { if (St.InGroundTime % 5 == 0) Count = 1; } // :79-82
		else Count = 2; // :83-84 makeParticle(2) every tick while flying
		mcp::ParticleOptions O(TEXT("entity_effect")); O.Color = Color | (int32)0xFF000000; // ColorParticleOption.create(ENTITY_EFFECT, colorValue) :98
		for (int32 I = 0; I < Count; I++) MCParticles::Add(O, FVector(RndX(R, Pos.X, 0.5), RndY(R, Pos.Y), RndZ(R, Pos.Z, 0.5)), FVector::ZeroVector);
	}

	void TickArrow(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		if (AbstractArrowFlow(E, PosO, bInWater, St)) EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :268 only in the flying branch
		ArrowClient(E, Pos, St, R); // Arrow.tick :77 super.tick() first, then the client particles :78-85
	}

	void TickSpectralArrow(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		if (AbstractArrowFlow(E, PosO, bInWater, St)) EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R);
		// SpectralArrow.tick :36-41: client && !isInGround -> spell particle at the post-move position
		if (MetaI(E, MCKey::AbstractArrow::IN_GROUND, 0) == 0) MCParticles::Add(mcp::ParticleOptions(TEXT("effect")), Pos, FVector::ZeroVector); // SpellParticleOption.create(EFFECT, -1, 1.0F) :39 - the option defaults
	}

	// AbstractHurtingProjectile.tick :71-107: applyInertia (:74, bubbles when in water at the pre-move position), super.tick (:97), createParticleTrail (:106 at the post-move position).
	void TickHurting(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R, const TCHAR* Trail)
	{
		if (bInWater) for (int32 I = 0; I < 4; I++) MCParticles::Add(TEXT("bubble"), FVector(PosO.X - E.Delta.X * 0.25, PosO.Y - E.Delta.Y * 0.25, PosO.Z - E.Delta.Z * 0.25), E.Delta); // :126-127 -> Projectile.addBubbleParticles :208-218
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :97
		if (Trail) MCParticles::Add(FString(Trail), FVector(Pos.X, Pos.Y + 0.5, Pos.Z), FVector::ZeroVector); // createParticleTrail :136-142
	}

	void TickFirework(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :114
		St.Life++; // :171
		MCParticles::Add(TEXT("firework"), Pos, FVector(R.NextGaussian() * 0.05, -E.Delta.Y * 0.5, R.NextGaussian() * 0.05)); // :172-182; life % 2 < 2 is always true
	}

	void TickLlamaSpit(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		if (!St.bSeen) for (int32 I = 0; I < 7; I++) { const double K = 0.4 + 0.1 * I; MCParticles::Add(TEXT("spit"), Pos, FVector(E.Delta.X * K, E.Delta.Y, E.Delta.Z * K)); } // recreateFromPacket spawn burst (:94-104)
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // Projectile.tick :137-146 -> Entity.tick -> baseTick
	}

	void TickShulkerBullet(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :190
		MCParticles::Add(TEXT("end_rod"), FVector(Pos.X - E.Delta.X, Pos.Y - E.Delta.Y + 0.15, Pos.Z - E.Delta.Z), FVector::ZeroVector); // :223-224 getX() after setPos(pos + movement) :212
	}

	void TickEvokerFangs(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :72
		for (const uint8 Ev : E.Events) if (Ev == 4) St.bFangsStarted = true; // handleEntityEvent :122-128
		if (!St.bFangsStarted) return; // :74
		St.LifeTicks--; // :75, init 22 (:28)
		if (St.LifeTicks == 14) // :76
			for (int32 I = 0; I < 12; I++)
			{
				const double X = Pos.X + (R.NextDouble() * 2.0 - 1.0) * Size.X * 0.5; // :78
				const double Y = Pos.Y + 0.05 + R.NextDouble(); // :79
				const double Z = Pos.Z + (R.NextDouble() * 2.0 - 1.0) * Size.X * 0.5; // :80
				const double XD = (R.NextDouble() * 2.0 - 1.0) * 0.3; // :81
				const double YD = 0.3 + R.NextDouble() * 0.3; // :82
				const double ZD = (R.NextDouble() * 2.0 - 1.0) * 0.3; // :83
				MCParticles::Add(TEXT("crit"), FVector(X, Y + 1.0, Z), FVector(XD, YD, ZD)); // :84
			}
	}

	void TickEnderPearl(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // Projectile.tick -> baseTick
		// ThrownEnderpearl.onHit (:86-94): every client tick whose movement meets a block or an entity, until the server removes the pearl
		if (MCProjectileMotion_Hit(E.Eid)) for (int32 I = 0; I < 32; I++) MCParticles::Add(TEXT("portal"), FVector(Pos.X, Pos.Y + R.NextDouble() * 2.0, Pos.Z), FVector(R.NextGaussian(), 0.0, R.NextGaussian())); // :89-94
	}

	void TickEyeOfEnder(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :89
		const FVector Origin = PosO + E.Delta * 0.75; // :96 newPosition - delta.scale(0.25) with newPosition = pre-move position() (:90) + delta; PosO = pre-move (moved by MCProjectileMotion before this tick)
		if (bInWater) for (int32 I = 0; I < 4; I++) MCParticles::Add(TEXT("bubble"), Origin, E.Delta); // :116-119
		else { const double DX = R.NextDouble() * 0.6 - 0.3; const double DZ = R.NextDouble() * 0.6 - 0.3; MCParticles::Add(TEXT("portal"), FVector(Origin.X + DX, Origin.Y - 0.5, Origin.Z + DZ), E.Delta); } // :121-130 x drawn before z (:124 then :126)
	}

	// AreaEffectCloud.tick :148-155 (super.tick() first) -> clientTick :157-191.
	void TickAreaEffectCloud(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R, false); // doWaterSplashEffect is overridden empty (:120-121)
		const bool bWaiting = MetaI(E, MCKey::AreaEffectCloud::DATA_WAITING, 0) != 0; // DATA_WAITING default false (:73)
		const float Radius = MetaF(E, MCKey::AreaEffectCloud::DATA_RADIUS, 3.0F); // DATA_RADIUS default 3.0F (:72)
		if (bWaiting && !mcp::NextBool(R)) return; // :160 nextBoolean is consumed only while waiting
		static const mcp::ParticleOptions DefaultParticle(TEXT("entity_effect")); // DEFAULT_PARTICLE = ColorParticleOption.create(ENTITY_EFFECT, -1) (:47)
		const FMCMetaValue* PM = E.Metadata.Find(MCKey::AreaEffectCloud::DATA_PARTICLE);
		mcp::ParticleOptions Particle = (PM && PM->Particles.IsValid() && PM->Particles->Num() > 0) ? (*PM->Particles)[0] : DefaultParticle; // :161 getParticle()
		int32 Count; float PR;
		if (bWaiting) { Count = 2; PR = 0.2F; } // :164-166
		else { Count = (int32)FMath::CeilToFloat((float)mcp::PI_F * Radius * Radius); PR = Radius; } // :168-169 float math, Mth.ceil
		for (int32 I = 0; I < Count; I++)
		{
			const float Angle = R.NextFloat() * (mcp::PI_F * 2.0F); // :173
			const float Dist = FMath::Sqrt(R.NextFloat()) * PR; // :174
			const FVector P(Pos.X + FMath::Cos(Angle) * Dist, Pos.Y, Pos.Z + FMath::Sin(Angle) * Dist); // :175-177
			if (Particle.Type == mcp::TypeId(TEXT("entity_effect"))) // :178
			{
				if (bWaiting && mcp::NextBool(R)) MCParticles::Add(DefaultParticle, P, FVector::ZeroVector, false, true); // :179-180
				else MCParticles::Add(Particle, P, FVector::ZeroVector, false, true); // :182 addAlwaysVisibleParticle
			}
			else if (bWaiting) MCParticles::Add(Particle, P, FVector::ZeroVector, false, true); // :184-185
			else MCParticles::Add(Particle, P, FVector((0.5 - R.NextDouble()) * 0.15, 0.01, (0.5 - R.NextDouble()) * 0.15), false, true); // :187
		}
	}

	// PrimedTnt.tick :99-124: no super.tick() (:100 goes to handlePortal etc.); fuse = getFuse() - 1 (:109-110, synced key 8).
	void TickTnt(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bInWater, double SurfaceY, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		const int32 Fuse = MetaI(E, MCKey::PrimedTnt::DATA_FUSE_ID, St.TntFuse) - 1; // :109-110; server fuse not synced per tick, track locally
		St.TntFuse = Fuse;
		if (Fuse <= 0) return; // :111-115 explode/discard, no particles
		if (bInWater && !St.bWasInWater && St.bSeen) WaterSplash(E, Pos, Size, SurfaceY, R); // updateFluidInteraction :117 -> onEnterFluid :1718-1722
		St.bWasInWater = bInWater;
		MCParticles::Add(TEXT("smoke"), FVector(Pos.X, Pos.Y + 0.5, Pos.Z), FVector::ZeroVector); // :118-119 client side
	}

	void TickFurnaceMinecart(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :51
		if (MetaI(E, MCKey::MinecartFurnace::DATA_ID_FUEL, 0) != 0 && R.NextIntBound(4) == 0) MCParticles::Add(TEXT("large_smoke"), FVector(Pos.X, Pos.Y + 0.8, Pos.Z), FVector::ZeroVector); // :64-66 both sides; hasFuel synced, default false (:46)
	}

	void TickTntMinecart(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // super.tick() :50
		for (const uint8 Ev : E.Events) if (Ev == 70) St.TntFuse = 80; // handleEntityEvent :139-141 -> primeFuse :149
		if (St.TntFuse > 0) { St.TntFuse--; MCParticles::Add(TEXT("smoke"), FVector(Pos.X, Pos.Y + 0.5, Pos.Z), FVector::ZeroVector); } // :51-53 both sides
	}

	// AbstractBoat.tick (:229-300): super.tick(), then the blocks inside its box twice (applyEffectsFromBlocks at :247 and :248). Every bubble column
	// with nothing above it calls onAboveBubbleColumn (BubbleColumnBlock.java:46-58).
	void TickBoat(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, bool bUnderWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); if (bUnderWater) return; // :165
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const double M = 1.0e-5, H = Size.X * 0.5;
		for (int32 X = FMath::FloorToInt32(Pos.X - H + M); X <= FMath::FloorToInt32(Pos.X + H - M); ++X) for (int32 Y = FMath::FloorToInt32(Pos.Y + M); Y <= FMath::FloorToInt32(Pos.Y + Size.Y - M); ++Y) for (int32 Z = FMath::FloorToInt32(Pos.Z - H + M); Z <= FMath::FloorToInt32(Pos.Z + H - M); ++Z)
		{
			const uint8 K = D.State(C.GetBlockStateAt(X, Y, Z)).Special; if (K != MCSP_BUBBLE_UP && K != MCSP_BUBBLE_DOWN) continue; const FMCPhysState& Over = D.State(C.GetBlockStateAt(X, Y + 1, Z)); if (Over.Fluid || !D.Shape(Over.Collision).IsEmpty()) continue;
			for (int32 i = 0; i < 2; ++i) if (R.NextIntBound(100) == 0) // :165
			{
				MCSoundManager::Play(TEXT("entity.generic.splash"), EMCSoundSource::Neutral, Pos, 1.0f, 0.8f + 0.4f * R.NextFloat()); // :166-167 getSwimSplashSound
				const double PX = Pos.X + R.NextFloat(), PZ = Pos.Z + R.NextFloat(); MCParticles::Add(TEXT("splash"), FVector(PX, Pos.Y + 0.7, PZ), FVector::ZeroVector); // :168-169
			}
		}
	}

	// getHeadLookVector (:769-793). LANDING and TAKEOFF look at the podium: the egg's height above MOTION_BLOCKING_NO_LEAVES at fightOrigin, which stays 0, 0 on the client.
	FVector DragonLook(const FMCEntityRecord& E, const FVector& Pos, int32 Phase, bool bSitting, UMCConnection& C)
	{
		float Pitch = E.GetRenderPitch(); if (Phase == 3 || Phase == 4)
		{
			const FMCChunk* Ch = C.Chunks.Find(0); int32 Egg = Ch ? Ch->GetHeightmap(5, 0, 0) : INDEX_NONE; if (Egg == INDEX_NONE) Egg = FMCEnvironment::Get().MinY(); // Level.getHeight (:1090-1105)
			const float Dist = FMath::Max((float)FMath::Sqrt(FVector::DistSquared(Pos, FVector(0.5, Egg + 0.5, 0.5))) / 4.0f, 1.0f); Pitch = -(6.0f / Dist) * 1.5f * 5.0f;
		}
		else if (bSitting) Pitch = -45.0f;
		return ViewVector(E.GetRenderYaw(), Pitch).GetSafeNormal(); // .normalize() at DragonLandingPhase.java:22 / DragonSittingFlamingPhase.java:31
	}

	void TickDragon(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // LivingEntity.baseTick :422 super.baseTick()
		const int32 Phase = MetaI(E, MCKey::EnderDragon::DATA_PHASE, 10); // default HOVERING (:143)
		if (Phase != St.LastPhase) { St.DragonPhaseTime = 0; St.LastPhase = Phase; } // phase begin() resets the client counters (DragonDeathPhase.java:49-52, DragonSittingFlamingPhase.java:93-96)
		const bool bSitting = Phase == 5 || Phase == 6 || Phase == 7 || Phase == 10; // phase.isSitting(): the sitting phases and HOVERING (DragonHoverPhase.java:23-25)
		const FVector* Parts = MCEntityPick::DragonAt(E.Eid); const FVector Head = Parts ? Parts[0] : Pos; // the part still stands where the last tick left it: aiStep calls doClientTick (:238) before tickPart (:277)
		// LivingEntity.baseTick :476-478 tickDeath -> EnderDragon.tickDeath :498-509
		if (E.Health() <= 0.0F) St.DragonDeathTime++; // tickDeath runs only while isDeadOrDying
		if (St.DragonDeathTime >= 180 && St.DragonDeathTime <= 200)
		{
			const float XO = (R.NextFloat() - 0.5F) * 8.0F, YO = (R.NextFloat() - 0.5F) * 4.0F, ZO = (R.NextFloat() - 0.5F) * 8.0F; // :505-507
			if (!MCUltra_On()) MCParticles::Add(TEXT("explosion_emitter"), FVector(Pos.X + XO, Pos.Y + 2.0 + YO, Pos.Z + ZO), FVector::ZeroVector); // :508; ULTRA has a show of its own (Render/MCUltraFx.cpp)
		}
		// LivingEntity.tick :2791 aiStep -> EnderDragon.aiStep :147-239
		if (!bSitting && MetaI(E, MCKey::Entity::DATA_SILENT, 0) == 0) // :151 !isSilent() && !phase.isSitting()
		{
			St.GrowlTime--;
			if (St.GrowlTime < 0) { R.NextFloat(); St.GrowlTime = 200 + R.NextIntBound(200); } // :154 sound pitch, :156 reset
		}
		if (E.Health() <= 0.0F) // :168 isDeadOrDying
		{
			const float XO = (R.NextFloat() - 0.5F) * 8.0F, YO = (R.NextFloat() - 0.5F) * 4.0F, ZO = (R.NextFloat() - 0.5F) * 8.0F; // :169-171
			if (!MCUltra_On()) MCParticles::Add(TEXT("explosion"), FVector(Pos.X + XO, Pos.Y + 2.0 + YO, Pos.Z + ZO), FVector::ZeroVector); // :172
		}
		else if (Phase == 3 || Phase == 5 || Phase == 9) // :238 phaseManager.getCurrentPhase().doClientTick(); other phases emit no client particles
		{
			if (Phase == 9) // DragonDeathPhase.doClientTick :21-30
			{
				if (St.DragonPhaseTime % 10 == 0) // :22 time++ post-increment: the old value is tested, begin() sets time = 0 (:51)
				{
					const float XO = (R.NextFloat() - 0.5F) * 8.0F, YO = (R.NextFloat() - 0.5F) * 4.0F, ZO = (R.NextFloat() - 0.5F) * 8.0F; // :23-25
					MCParticles::Add(TEXT("explosion_emitter"), FVector(Pos.X + XO, Pos.Y + 2.0 + YO, Pos.Z + ZO), FVector::ZeroVector); // :26-28
				}
				St.DragonPhaseTime++; // :22 time++
			}
			else if (Phase == 3) // DragonLandingPhase.doClientTick :21-47
			{
				FVector Look = YRot(DragonLook(E, Pos, Phase, bSitting, C), -mcp::PI_F / 4.0F); // :22-23
				const FVector PP(Head.X, Head.Y + 0.5, Head.Z); // head.getX/getY(0.5)/getZ() :24-26
				for (int32 I = 0; I < 8; I++)
				{
					const FVector P(PP.X + R.NextGaussian() / 2.0, PP.Y + R.NextGaussian() / 2.0, PP.Z + R.NextGaussian() / 2.0); // :30-32
					MCParticles::Add(DragonBreath(), P, FVector(-Look.X * 0.08F + E.Delta.X, -Look.Y * 0.3F + E.Delta.Y, -Look.Z * 0.08F + E.Delta.Z)); // :34-44 PowerParticleOption(DRAGON_BREATH, 1.0F) + getDeltaMovement
					Look = YRot(Look, mcp::PI_F / 16.0F); // :45
				}
			}
			else // Phase == 5: DragonSittingFlamingPhase.doClientTick :28-51
			{
				St.DragonPhaseTime++; // :29 flameTicks++, begin() sets it to 0 (:93-96)
				if (St.DragonPhaseTime % 2 == 0 && St.DragonPhaseTime < 10) // :30
				{
					FVector Look = YRot(DragonLook(E, Pos, Phase, bSitting, C), -mcp::PI_F / 4.0F); // :31-32
					const FVector PP(Head.X, Head.Y + 0.5, Head.Z); // :33-35
					for (int32 I = 0; I < 8; I++)
					{
						const FVector P(PP.X + R.NextGaussian() / 2.0, PP.Y + R.NextGaussian() / 2.0, PP.Z + R.NextGaussian() / 2.0); // :38-40
						for (int32 J = 0; J < 6; J++) MCParticles::Add(DragonBreath(), P, FVector(-Look.X * 0.08F * J, -Look.Y * 0.6F, -Look.Z * 0.08F * J)); // :42-46
						Look = YRot(Look, mcp::PI_F / 16.0F); // :48
					}
				}
			}
		}
		MCEntityPick::DragonTick(E, bSitting); // flight history and parts, :190 and :252-310
	}

	void TickWither(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // LivingEntity.baseTick :422; no tickDeath particles
		const bool bPowered = E.Health() <= (float)E.AttrOr(23, 300.0) / 2.0F; const float Scale = E.Scale(), Body = E.bBodyYaw ? E.BodyYaw : E.Yaw; // :210 isPowered = health <= maxHealth / 2.0F (:535-537)
		for (int32 I = 0; I < 3; I++)
		{
			// getHeadX/Y/Z (:373-396)
			double HX = Pos.X, HZ = Pos.Z;
			const double HY = Pos.Y + (I <= 0 ? 3.0f : 2.2f) * Scale; // :383-386
			if (I > 0)
			{
				const double HA = (Body + 180.0 * (I - 1)) * (UE_DOUBLE_PI / 180.0); // :378
				HX = Pos.X + FMath::Cos(HA) * 1.3 * Scale; // :380
				HZ = Pos.Z + FMath::Sin(HA) * 1.3 * Scale; // :395
			}
			MCParticles::Add(TEXT("smoke"), FVector(HX + R.NextGaussian() * 0.3f * Scale, HY + R.NextGaussian() * 0.3f * Scale, HZ + R.NextGaussian() * 0.3f * Scale), FVector::ZeroVector); // :216-226 radius 0.3F * getScale()
			if (bPowered && R.NextIntBound(4) == 0) // :227 nextInt(4) consumed only when powered
			{
				mcp::ParticleOptions O(TEXT("entity_effect")); O.Color = EffectColor(0.7F, 0.7F, 0.5F); // :230
				MCParticles::Add(O, FVector(HX + R.NextGaussian() * 0.3f * Scale, HY + R.NextGaussian() * 0.3f * Scale, HZ + R.NextGaussian() * 0.3f * Scale), FVector::ZeroVector); // :231-234
			}
		}
		if (MetaI(E, MCKey::WitherBoss::DATA_ID_INV, 0) > 0) // :241 getInvulnerableTicks() > 0
		{
			const float Height = 3.3F * Scale; // :242
			for (int32 I = 0; I < 3; I++)
			{
				mcp::ParticleOptions O(TEXT("entity_effect")); O.Color = EffectColor(0.7F, 0.7F, 0.9F); // :247
				MCParticles::Add(O, FVector(Pos.X + R.NextGaussian(), Pos.Y + R.NextFloat() * Height, Pos.Z + R.NextGaussian()), FVector::ZeroVector); // :248-250
			}
		}
	}

	void TickOminous(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bSprintFlag, bool bInWater, double SurfaceY, UMCConnection& C, FMCEntityParticlesA& St, FMCWeaRandom& R)
	{
		EntityBase(E, Pos, Size, bSprintFlag, bInWater, SurfaceY, C, St, R); // OminousItemSpawner.tick :51 super.tick()
		if (FMCEnvironment::Get().GetGameTime() % 5 == 0) // tickClient :70-74
		{
			const int32 Count = mcp::randomBetweenInclusive(R, 1, 3); // addParticles :172 nextIntBetweenInclusive(1, 3)
			for (int32 I = 0; I < Count; I++)
			{
				const FVector FlyFrom(Pos.X + 0.4 * (R.NextGaussian() - R.NextGaussian()), Pos.Y + 0.4 * (R.NextGaussian() - R.NextGaussian()), Pos.Z + 0.4 * (R.NextGaussian() - R.NextGaussian())); // :176-180
				MCParticles::Add(TEXT("ominous_spawning"), Pos, FlyFrom - Pos); // :181-183 vectorTo = flyFrom - position, emitted at the spawner position
			}
		}
	}

	// LivingEntity.tickEffects client branch (:843-855): one particle per random gate, own player handled by MCParticleHooks::OwnTick.
	void EffectParticles(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, FMCWeaRandom& R)
	{
		const FMCMetaValue* P = E.Metadata.Find(MCKey::LivingEntity::DATA_EFFECT_PARTICLES); // key 10 (MCEntityKeys.generated.h:64)
		if (!P || !P->Particles.IsValid() || P->Particles->Num() == 0) return; // :848 particles.isEmpty()
		const FMCMetaValue* Flags = E.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID); // :850 isInvisible = shared flags bit5 0x20 (Entity.java:2838-2839, :2878-2880)
		const FMCMetaValue* Ambient = E.Metadata.Find(MCKey::LivingEntity::DATA_EFFECT_AMBIENCE_ID); // key 11
		const int32 Bound = Flags && (Flags->IntVal & 0x20) ? 15 : 4, Factor = Ambient && Ambient->IntVal ? 5 : 1; // :850-851
		if (R.NextIntBound(Bound * Factor) != 0) return; // :852 random.nextInt(bound * ambientFactor) == 0
		const mcp::ParticleOptions& O = (*P->Particles)[R.NextIntBound(P->Particles->Num())]; // :853 Util.getRandom(particles, random) = list.get(nextInt(size))
		const double X = Pos.X + Size.X * (2.0 * R.NextDouble() - 1.0) * 0.5; // :853 getRandomX(0.5) = x + width * (nextDouble * 2 - 1) * 0.5 (Entity.java:3949-3951)
		const double Y = Pos.Y + Size.Y * R.NextDouble(); // getRandomY() = y + height * nextDouble (Entity.java:3929-3931)
		const double Z = Pos.Z + Size.X * (2.0 * R.NextDouble() - 1.0) * 0.5; // getRandomZ(0.5) (Entity.java:3909-3911)
		MCParticles::Add(O, FVector(X, Y, Z), FVector(1.0, 1.0, 1.0)); // :853 velocity 1.0, 1.0, 1.0
	}
}

void MCEntityParticlesA_Tick(const FMCEntityRecord& E, const FString& Type, const FVector&, const FVector&, const FVector2f& Size, bool bSprintFlag, UMCConnection& C, FMCEntityParticlesA& St)
{
	FMCWeaRandom& R = MCSound_Random(); CurSize = Size;
	const FVector Pos = E.GetRenderPos(), PosO = St.bLast ? St.LastPos : Pos; St.LastPos = Pos; St.bLast = true; // position() now and before this tick; while the entity follows the server, that is the point on the way, not the goal
	const FMCEntityFluid Fluid = MCEntity_Fluid(E);
	const bool bInWater = Fluid.bInWater;
	if (Type == TEXT("arrow")) TickArrow(E, Pos, PosO, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("spectral_arrow")) TickSpectralArrow(E, Pos, PosO, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("fireball") || Type == TEXT("small_fireball") || Type == TEXT("wither_skull")) TickHurting(E, Pos, PosO, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R, TEXT("smoke")); // AbstractHurtingProjectile.getTrailParticle default SMOKE (:158-160)
	else if (Type == TEXT("dragon_fireball")) TickHurting(E, Pos, PosO, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R, TEXT("dragon_breath")); // DragonFireball.java:61-63
	else if (Type == TEXT("wind_charge") || Type == TEXT("breeze_wind_charge")) TickHurting(E, Pos, PosO, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R, nullptr); // AbstractWindCharge.java:143-145 trail null
	else if (Type == TEXT("firework_rocket")) TickFirework(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("llama_spit")) TickLlamaSpit(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("shulker_bullet")) TickShulkerBullet(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("evoker_fangs")) TickEvokerFangs(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("ender_pearl")) TickEnderPearl(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("eye_of_ender")) TickEyeOfEnder(E, Pos, PosO, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("area_effect_cloud")) TickAreaEffectCloud(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("tnt")) TickTnt(E, Pos, Size, bInWater, Fluid.SurfaceY, St, R); // no super.tick() in PrimedTnt
	else if (Type == TEXT("furnace_minecart")) TickFurnaceMinecart(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("tnt_minecart")) TickTntMinecart(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type.EndsWith(TEXT("boat")) || Type.EndsWith(TEXT("raft"))) TickBoat(E, Pos, Size, bSprintFlag, bInWater, Fluid.bUnderWater, Fluid.SurfaceY, C, St, R); // AbstractBoat and subclasses
	else if (Type == TEXT("ender_dragon")) TickDragon(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("wither")) TickWither(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else if (Type == TEXT("ominous_item_spawner")) TickOminous(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R);
	else EntityBase(E, Pos, Size, bSprintFlag, bInWater, Fluid.SurfaceY, C, St, R); // every other entity: sprint particles and the splash on entering water
	if (E.IsLiving()) EffectParticles(E, Pos, Size, R); // LivingEntity.tick :499 tickEffects runs for every living entity; the own player is not in the store (MCConnection.cpp:2617-2621), MCParticleHooks::OwnTick covers it
	St.bSeen = true; // first tick done: the spawn bursts and firstTick guards above fire only once
}