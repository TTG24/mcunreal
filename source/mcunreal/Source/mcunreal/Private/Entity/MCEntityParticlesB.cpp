// Client-side per-tick particles of mobs and projectiles, ported from m264/net/minecraft/world/entity.
// Minecraft axes (Y up), blocks. Random from the level random (MCSound_Random), in the Java call order.
#include "Entity/MCEntityParticlesB.h"

#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCPhysics.h"
#include "Render/MCWeather.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCParticles.h"
#include "World/Particles/MCParticleCore.h"

namespace
{
	// BlockPos.containing(x, y, z) state (C.GetBlockStateAt).
	uint32 StateAt(UMCConnection& C, double X, double Y, double Z) { return C.GetBlockStateAt(FMath::FloorToInt32(X), FMath::FloorToInt32(Y), FMath::FloorToInt32(Z)); }

	// Entity.getRandomX/Z(spread) = X + (2*nextDouble-1)*spread (Entity.java:3909-3911, 3949-3951).
	FVector2f CurSize(0.6f, 1.8f); // box of the entity being ticked (width, height), set at the top of the Tick (game thread only)
	double RndX(FMCWeaRandom& R, double X, double Spread) { return X + CurSize.X * (2.0 * R.NextDouble() - 1.0) * Spread; } // getX(progress) = x + width * progress
	double RndZ(FMCWeaRandom& R, double Z, double Spread) { return Z + CurSize.X * (2.0 * R.NextDouble() - 1.0) * Spread; }
	// Entity.getRandomY() = Y + nextDouble (Entity.java:3929-3931); getRandomY(spread) = Y + (2*nextDouble-1)*spread (:3925-3927).
	double RndY(FMCWeaRandom& R, double Y) { return Y + CurSize.Y * R.NextDouble(); }
	double EyeY(const FMCEntityRecord& E, const FVector& Pos) { return Pos.Y + MCEntity_EyeHeight(E); } // Entity.getEyeY()
	float BodyYaw(const FMCEntityRecord& E) { return E.bBodyYaw ? E.BodyYaw : E.GetRenderYaw(); } // yBodyRot
	bool InWaterOrRain(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size) // Entity.isInWaterOrRain (:1641-1648)
	{
		if (MCEntity_Fluid(E).bInWater) return true; const int32 X = FMath::FloorToInt32(Pos.X), Z = FMath::FloorToInt32(Pos.Z);
		return AMCWeatherActor::RainsAt(X, FMath::FloorToInt32(Pos.Y), Z) || AMCWeatherActor::RainsAt(X, FMath::FloorToInt32(Pos.Y + Size.Y), Z);
	}
	// Entity.getBlockStateOn (getOnPos(1.0E-5F), :1085-1102): the block below the feet, or the nearest one that carries the box when there is only air
	uint32 BlockOn(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, UMCConnection& C)
	{
		const double Y = Pos.Y - (double)1.0e-5f; const uint32 S = StateAt(C, Pos.X, Y, Pos.Z); if (!E.bOnGround) return S; const FMCPhysicsData& D = FMCPhysicsData::Get(); if (!D.Shape(D.State(S).Collision).IsEmpty()) return S;
		double Best = MAX_dbl; uint32 Out = S; const double H = Size.X * 0.5; const int32 BY = FMath::FloorToInt32(Y);
		for (int32 X = FMath::FloorToInt32(Pos.X - H); X <= FMath::FloorToInt32(Pos.X + H); ++X) for (int32 Z = FMath::FloorToInt32(Pos.Z - H); Z <= FMath::FloorToInt32(Pos.Z + H); ++Z)
		{
			const uint32 B = C.GetBlockStateAt(X, BY, Z); if (D.Shape(D.State(B).Collision).IsEmpty()) continue; const double Q = FMath::Square(X + 0.5 - Pos.X) + FMath::Square(Z + 0.5 - Pos.Z); if (Q < Best) { Best = Q; Out = B; }
		}
		return Out;
	}

	// ColorParticleOption.create(ParticleTypes.ENTITY_EFFECT, r, g, b): floats 0..1 stored as ARGB, alpha 255.
	int32 EffectColor(float R, float G, float B) { return (int32)0xFF000000 | ((int32)(R * 255.0f) << 16) | ((int32)(G * 255.0f) << 8) | (int32)(B * 255.0f); }

	// Entity.getViewVector(0): MC yaw 0 = +Z, clockwise positive.
	FVector ViewVector(float Yaw, float Pitch)
	{
		const float YR = FMath::DegreesToRadians(Yaw), PR = FMath::DegreesToRadians(Pitch);
		return FVector(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	}

	// Mob.ambientSoundTime and friends live in the record; nothing shared here beyond the state struct.

	void TickBlaze(const FVector& Pos, const FVector2f& Size, FMCWeaRandom& R) // Blaze.java:105-107 aiStep, both sides
	{
		for (int32 i = 0; i < 2; i++) MCParticles::Add(TEXT("large_smoke"), FVector(RndX(R, Pos.X, 0.5), RndY(R, Pos.Y), RndZ(R, Pos.Z, 0.5)), FVector::ZeroVector);
	}

	void TickEnderman(const FVector& Pos, FMCWeaRandom& R) // Enderman.java:218-231 aiStep, client side
	{
		for (int32 i = 0; i < 2; i++)
		{
			const FVector P(RndX(R, Pos.X, 0.5), RndY(R, Pos.Y) - 0.25, RndZ(R, Pos.Z, 0.5)); // getRandomY() - 0.25
			MCParticles::Add(TEXT("portal"), P, FVector((R.NextDouble() - 0.5) * 2.0, -R.NextDouble(), (R.NextDouble() - 0.5) * 2.0));
		}
	}

	void TickEndermite(const FVector& Pos, FMCWeaRandom& R) // Endermite.java:107-119 aiStep, client side
	{
		for (int32 i = 0; i < 2; i++)
		{
			const FVector P(RndX(R, Pos.X, 0.5), RndY(R, Pos.Y), RndZ(R, Pos.Z, 0.5));
			MCParticles::Add(TEXT("portal"), P, FVector((R.NextDouble() - 0.5) * 2.0, -R.NextDouble(), (R.NextDouble() - 0.5) * 2.0));
		}
	}

	void TickGuardian(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, bool bInWater, UMCConnection& C, FMCEntityParticlesB& St, FMCWeaRandom& R) // Guardian.java:182-253 aiStep, client side
	{
		if (!bInWater) R.NextFloat(); // :204-205
		const FMCMetaValue* Moving = E.Metadata.Find(MCKey::Guardian::DATA_ID_MOVING);
		if (Moving && Moving->IntVal != 0 && bInWater)
		{
			const FVector View = ViewVector(E.bHasOld ? E.HeadYawO : E.HeadYaw, E.bHasOld ? E.PitchO : E.Pitch); // getViewVector(0.0F): the head as it was before this tick
			for (int32 i = 0; i < 2; i++) MCParticles::Add(TEXT("bubble"), FVector(RndX(R, Pos.X, 0.5) - View.X * 1.5, RndY(R, Pos.Y) - View.Y * 1.5, RndZ(R, Pos.Z, 0.5) - View.Z * 1.5), FVector::ZeroVector); // :212-227
		}

		const FMCMetaValue* Target = E.Metadata.Find(MCKey::Guardian::DATA_ID_ATTACK_TARGET);
		if (Target && Target->IntVal != 0)
		{
			const float Duration = E.TypeName.EndsWith(TEXT("elder_guardian")) ? 60.0f : 80.0f; if (St.GuardAttackTime < Duration) St.GuardAttackTime++; // clientSideAttackTime++ (:230-232), getAttackDuration()
			const bool bOwn = Target->IntVal == C.EntityStore.PlayerEid; const FMCEntityRecord* T = bOwn ? nullptr : C.EntityStore.Find(Target->IntVal); // the own player is not in the store
			if (bOwn || T)
			{
				const FVector TP = bOwn ? GMCPlayer.Pos : T->GetRenderPos(); const double TH = bOwn ? GMCPlayer.Bounds().Max.Y - GMCPlayer.Bounds().Min.Y : (double)MCEntity_Box(*T).Y, Eye = EyeY(E, Pos);
				double dx = TP.X - Pos.X, dy = TP.Y + TH * 0.5 - Eye, dz = TP.Z - Pos.Z; // attackTarget.getY(0.5) - getEyeY() (:239-241)
				const double dd = FMath::Sqrt(dx * dx + dy * dy + dz * dz);
				if (dd > 0.0) { dx /= dd; dy /= dd; dz /= dd; }
				const double at = St.GuardAttackTime / Duration; // getAttackAnimationScale(0) (:285-287)
				double dist = R.NextDouble(); // :246
				while (dist < dd)
				{
					dist += 1.8 - at + R.NextDouble() * (1.7 - at); // :248-250
					MCParticles::Add(TEXT("bubble"), FVector(Pos.X + dx * dist, Eye + dy * dist, Pos.Z + dz * dist), FVector::ZeroVector);
				}
			}
		}
	}

	void TickPhantom(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, FMCEntityParticlesB& St) // Phantom.java:112-126 tick, client side
	{
		const float Offset = (float)(E.Eid * 3); // getUniqueFlapTickOffset = getId() * 3 (:105-107)
		const float Anim = FMath::Cos((Offset + St.TickCount) * 7.448451F * (float)(UE_DOUBLE_PI / 180.0) + (float)UE_DOUBLE_PI);
		const float Width = Size.X * 1.48F; // getBbWidth() * 1.48F (:120)
		const float C = FMath::Cos(FMath::DegreesToRadians(E.GetRenderYaw())) * Width;
		const float S = FMath::Sin(FMath::DegreesToRadians(E.GetRenderYaw())) * Width;
		const float H = (0.3F + Anim * 0.45F) * Size.Y * 2.5F; // (:123)
		MCParticles::Add(TEXT("mycelium"), FVector(Pos.X + C, Pos.Y + H, Pos.Z + S), FVector::ZeroVector); // :124
		MCParticles::Add(TEXT("mycelium"), FVector(Pos.X - C, Pos.Y + H, Pos.Z - S), FVector::ZeroVector); // :125
	}

	// AbstractCubeMob.java:120-146 tick (slime, magma_cube, sulfur_cube), both sides: landing ring.
	void TickCubeMob(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, const TCHAR* Particle, FMCEntityParticlesB& St, FMCWeaRandom& R)
	{
		const bool bOnGround = E.bOnGround;
		if (bOnGround && !St.bCubeWasOnGround)
		{
			const float CubeSize = Size.X * 2.0F; // getDimensions(pose).width() * 2.0F (:125)
			const float Radius = CubeSize / 2.0F;
			const int32 Count = (int32)(CubeSize * 16.0F); // :128
			mcp::ParticleOptions O(Particle); // getParticleType(): slime = item_slime, magma_cube = flame, sulfur_cube = sulfur_cube_goo
			for (int32 i = 0; i < Count; i++)
			{
				const float Dir = R.NextFloat() * (float)(UE_DOUBLE_PI * 2);
				const float D = R.NextFloat() * 0.5F + 0.5F;
				const float Xd = FMath::Sin(Dir) * Radius * D, Zd = FMath::Cos(Dir) * Radius * D; // (:129-132)
				MCParticles::Add(O, FVector(Pos.X + Xd, Pos.Y, Pos.Z + Zd), FVector::ZeroVector); // :135
			}
		}
		St.bCubeWasOnGround = bOnGround; // :145
	}

	void TickIllusioner(const FMCEntityRecord& E, const FVector& Pos, FMCEntityParticlesB& St, FMCWeaRandom& R) // Illusioner.java:93-117 aiStep, client side
	{
		const FMCMetaValue* Flags = E.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID); const bool bInvisible = Flags && (Flags->IntVal & 32) != 0; // isInvisible(): shared flag 5
		if (!bInvisible) return;
		if (!E.Illusions) E.Illusions = MakeShared<FMCIllusions>();
		FMCIllusions& Il = *E.Illusions; Il.Ticks = FMath::Max(Il.Ticks - 1, 0); // :96-99
		if (E.HurtTime == 1 || St.TickCount % 1200 == 0) // :101
		{
			Il.Ticks = 3; // :102
			for (int32 i = 0; i < 4; i++) // :106-111
			{
				Il.Offsets[0][i] = Il.Offsets[1][i];
				const double IX = (-6.0f + R.NextIntBound(13)) * 0.5, IY = FMath::Max(0, (int32)R.NextIntBound(6) - 4), IZ = (-6.0f + R.NextIntBound(13)) * 0.5;
				Il.Offsets[1][i] = FVector(IX, IY, IZ);
			}
			for (int32 i = 0; i < 16; i++) MCParticles::Add(TEXT("cloud"), FVector(RndX(R, Pos.X, 0.5), RndY(R, Pos.Y), Pos.Z + CurSize.X * 0.5), FVector::ZeroVector); // getZ(0.5) = Z + 0.5 (:114)
			MCSoundManager::Play(TEXT("minecraft:entity.illusioner.mirror_move"), MCSoundManager::SourceOf(TEXT("illusioner")), Pos, 1.0f, 1.0f); // :117 playLocalSound
		}
		else if (E.HurtTime == 9) // :118 hurtTime == hurtDuration - 1, hurtDuration is 10
		{
			Il.Ticks = 3; for (int32 i = 0; i < 4; i++) { Il.Offsets[0][i] = Il.Offsets[1][i]; Il.Offsets[1][i] = FVector::ZeroVector; } // :119-124
		}
	}

	// SpellcasterIllager.java:81-113 tick, client side while casting. IllagerSpell colors (:122-128).
	void TickSpellcaster(const FMCEntityRecord& E, const FVector& Pos, FMCEntityParticlesB& St)
	{
		const FMCMetaValue* Spell = E.Metadata.Find(MCKey::SpellcasterIllager::DATA_SPELL_CASTING_ID);
		if (!Spell || Spell->IntVal <= 0) return; // isCastingSpell() on the client (:59-61)
		static const float Colors[6][3] = { {0,0,0}, {0.7f,0.7f,0.8f}, {0.4f,0.3f,0.35f}, {0.7f,0.5f,0.2f}, {0.3f,0.3f,0.8f}, {0.1f,0.1f,0.2f} };
		const int32 Id = FMath::Clamp(Spell->IntVal, 0, 5); // byId, out of bounds = NONE (:139-141)
		const float Red = Colors[Id][0], Green = Colors[Id][1], Blue = Colors[Id][2];
		const float BodyAngle = FMath::DegreesToRadians(BodyYaw(E)) + FMath::Cos(St.TickCount * 0.6662F) * 0.25F; // :88
		const float Cos = FMath::Cos(BodyAngle), Sin = FMath::Sin(BodyAngle);
		const double HandDistance = 0.6 * E.Scale(), HandHeight = 1.8 * E.Scale(); // :91-92
		const int32 Col = EffectColor(Red, Green, Blue);
		mcp::ParticleOptions O(TEXT("entity_effect")); O.Color = Col;
		MCParticles::Add(O, FVector(Pos.X + Cos * HandDistance, Pos.Y + HandHeight, Pos.Z + Sin * HandDistance), FVector::ZeroVector); // :93-102
		MCParticles::Add(O, FVector(Pos.X - Cos * HandDistance, Pos.Y + HandHeight, Pos.Z - Sin * HandDistance), FVector::ZeroVector); // :103-112
	}

	void TickWarden(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, UMCConnection& C, FMCEntityParticlesB& St, FMCWeaRandom& R) // Warden.java:255-282 tick, client side
	{
		const FMCMetaValue* Pose = E.Metadata.Find(MCKey::Entity::DATA_POSE);
		const int32 P = Pose ? Pose->IntVal : 0;
		if (P != St.LastPose) { St.LastPose = P; St.PoseStartTick = St.TickCount; } // AnimationState.start (:346-360)
		if (P != 13 && P != 14) return; // EMERGING / DIGGING (:274-280)
		// clientDiggingParticles (:330-343): AnimationState.getTimeInMillis = (tick - startTick) * 50 (AnimationState.java:43-46) < 4500.
		if ((float)((St.TickCount - St.PoseStartTick) * 50) >= 4500.0F) return;
		const uint32 Below = BlockOn(E, Pos, Size, C); // getBlockStateOn()
		if (Below == 0 || MCParticles::Level().isInvisibleShape(Below)) return; // RenderShape.INVISIBLE
		mcp::ParticleOptions O(TEXT("block")); O.State = Below;
		for (int32 i = 0; i < 30; i++)
		{
			const double XX = Pos.X + mcp::randomBetween(R, -0.7F, 0.7F), ZZ = Pos.Z + mcp::randomBetween(R, -0.7F, 0.7F); // Mth.randomBetween (:336-338)
			MCParticles::Add(O, FVector(XX, Pos.Y, ZZ), FVector::ZeroVector);
		}
	}

	void TickGlowSquid(const FVector& Pos, FMCWeaRandom& R) // GlowSquid.java:83-91 aiStep, both sides
	{
		MCParticles::Add(TEXT("glow"), FVector(RndX(R, Pos.X, 0.6), RndY(R, Pos.Y), RndZ(R, Pos.Z, 0.6)), FVector::ZeroVector); // :90
	}

	void TickBee(const FMCEntityRecord& E, const FVector& Pos, FMCWeaRandom& R) // Bee.java:252-264 tick, both sides
	{
		const FMCMetaValue* Flags = E.Metadata.Find(MCKey::Bee::DATA_FLAGS_ID);
		// hasNectar() = flag bit 8; cropsGrownSincePollination is not synced in Java either, so the client always sees 0 (:255).
		if (!Flags || (Flags->IntVal & 8) == 0) return;
		if (R.NextFloat() >= 0.05F) return; // :255
		for (int32 i = 0; i < R.NextIntBound(2) + 1; i++) // the bound is drawn again before every round (:256)
		{
			// spawnFluidParticle (:266-270): Mth.lerp(level.getRandom().nextDouble(), x1, x2) per axis, y = getY(0.5) = Y + 0.5.
			const double TX = (Pos.X - 0.3) + R.NextDouble() * 0.6;
			const double TZ = (Pos.Z - 0.3) + R.NextDouble() * 0.6;
			MCParticles::Add(TEXT("falling_nectar"), FVector(TX, Pos.Y + CurSize.Y * 0.5, TZ), FVector::ZeroVector);
		}
	}

	void TickWolf(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, const FVector2f& Size, UMCConnection& C, FMCEntityParticlesB& St, FMCWeaRandom& R) // Wolf.java:309-368
	{
		// handleEntityEvent (:521-532): 8 starts the shaking, 56 ends it; the server alone decides (aiStep :310-316)
		for (const uint8 Ev : E.Events) { if (Ev == 8) { St.bWolfShaking = true; St.WolfShakeAnim = 0; St.WolfShakeAnimO = 0; } else if (Ev == 56) { St.bWolfShaking = false; St.WolfShakeAnim = 0; St.WolfShakeAnimO = 0; } }
		if (E.Health() <= 0.0f) return; // tick :326 isAlive
		if (InWaterOrRain(E, Pos, Size)) St.bWolfWet = true; // :334-335
		else if ((St.bWolfWet || St.bWolfShaking) && St.bWolfShaking) // :340
		{
			// shakeAnim == 0 plays WOLF_SHAKE (:341-344), sounds are handled elsewhere.
			St.WolfShakeAnimO = St.WolfShakeAnim; // :346
			St.WolfShakeAnim += 0.05F; // :347
			if (St.WolfShakeAnimO >= 2.0F) { St.bWolfWet = false; St.bWolfShaking = false; St.WolfShakeAnimO = 0; St.WolfShakeAnim = 0; } // :348-353
			if (St.WolfShakeAnim > 0.4F) // :355
			{
				const int32 ShakeCount = (int32)(FMath::Sin((St.WolfShakeAnim - 0.4F) * (float)UE_DOUBLE_PI) * 7.0F); // :357
				const FVector Move = E.Delta; // getDeltaMovement (:358)
				for (int32 i = 0; i < ShakeCount; i++)
				{
					const float XO = (R.NextFloat() * 2.0F - 1.0F) * Size.X * 0.5F; // getBbWidth() * 0.5F (:361)
					const float ZO = (R.NextFloat() * 2.0F - 1.0F) * Size.X * 0.5F; // (:362)
					MCParticles::Add(TEXT("splash"), FVector(Pos.X + XO, Pos.Y + 0.8F, Pos.Z + ZO), Move); // :363
				}
			}
		}
	}

	void TickDolphin(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, UMCConnection& C, FMCWeaRandom& R) // Dolphin.java:235-285 tick, client side
	{
		if (!MCEntity_Fluid(E).bInWater) return; // isInWater (:256); the moisture/wallowing logic above is server-only
		const FVector DM = E.Delta;
		if (DM.SizeSquared() <= 0.03) return; // getDeltaMovement().lengthSqr() > 0.03 (:256)
		const FVector View = ViewVector(E.bHasOld ? E.HeadYawO : E.HeadYaw, E.bHasOld ? E.PitchO : E.Pitch); // getViewVector(0.0F) (:257): the head as it was before this tick
		const float CC = FMath::Cos(FMath::DegreesToRadians(E.GetRenderYaw())) * 0.3F; // :258
		const float SS = FMath::Sin(FMath::DegreesToRadians(E.GetRenderYaw())) * 0.3F; // :259
		const float Mult = 1.2F - R.NextFloat() * 0.7F; // :260, consumed once before the loop
		for (int32 i = 0; i < 2; i++) // :262-283
		{
			MCParticles::Add(TEXT("dolphin"), FVector(Pos.X - View.X * Mult + CC, Pos.Y - View.Y, Pos.Z - View.Z * Mult + SS), FVector::ZeroVector);
			MCParticles::Add(TEXT("dolphin"), FVector(Pos.X - View.X * Mult - CC, Pos.Y - View.Y, Pos.Z - View.Z * Mult - SS), FVector::ZeroVector);
		}
	}

	void TickBreeze(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, UMCConnection& C, FMCEntityParticlesB& St, FMCWeaRandom& R) // Breeze.java:121-180 tick, both sides
	{
		const FMCMetaValue* PoseMeta = E.Metadata.Find(MCKey::Entity::DATA_POSE);
		const int32 Pose = PoseMeta ? PoseMeta->IntVal : 0; // getPose() (:123)
		if (Pose != St.LastPose) { St.LastPose = Pose; St.PoseStartTick = St.TickCount; } // AnimationState.startIfStopped (:96-109)
		// getInBlockState().isAir() ? getBlockStateOn() (:159, 173)
		const uint32 InBlock = StateAt(C, Pos.X, Pos.Y, Pos.Z);
		const uint32 Ground = InBlock != 0 ? InBlock : BlockOn(E, Pos, Size, C); const bool bShows = E.Vehicle == 0 && Ground != 0 && !MCParticles::Level().isInvisibleShape(Ground); // emitGroundParticles :169-174
		mcp::ParticleOptions O(TEXT("block")); O.State = Ground;
		if (Pose == 0 || Pose == 16 || Pose == 17) // STANDING / SHOOTING / INHALING (:124-128)
		{
			St.BreezeTrailTick = 0; // resetJumpTrail (:152-155)
			const int32 Amount = 1 + R.NextIntBound(1); // 1 + getRandom().nextInt(1) (:128)
			if (bShows)
				for (int32 i = 0; i < Amount; i++) MCParticles::Add(O, Pos, FVector::ZeroVector); // boundingBox center x/z, position().y (:171-176)
		}
		else if (Pose == 15) // SLIDING (:130-131): emitGroundParticles(20)
		{
			if (bShows)
				for (int32 i = 0; i < 20; i++) MCParticles::Add(O, Pos, FVector::ZeroVector);
		}
		else if (Pose == 6 && ++St.BreezeTrailTick <= 5) // LONG_JUMPING (:133-135) -> emitJumpTrailParticles (:157-166)
		{
			const FVector Centered = Pos + E.Delta + FVector(0.0, (double)0.1f, 0.0); // position().add(movement).add(0, 0.1, 0) (:160-161)
			for (int32 i = 0; i < 3; i++) MCParticles::Add(O, Centered, FVector::ZeroVector); // :163-165
		}
	}

	void TickPanda(const FMCEntityRecord& E, const FVector& Pos, const FVector& PosO, const FVector2f& Size, FMCEntityParticlesB& St, FMCWeaRandom& R) // Panda.java:337-441, 503-514 tick, both sides
	{
		const FMCMetaValue* Flags = E.Metadata.Find(MCKey::Panda::DATA_ID_FLAGS);
		const int32 FlagVal = Flags ? Flags->IntVal : 0;
		if ((FlagVal & 2) != 0) // isSneezing() = flag bit 2 (:88, 128-130); tick (:366-374) runs on the client too
		{
			const FMCMetaValue* SC = E.Metadata.Find(MCKey::Panda::SNEEZE_COUNTER);
			if ((SC ? SC->IntVal : 0) + 1 > 20) // setSneezeCounter(getSneezeCounter() + 1) then > 20 (:367-368); the synced counter drives it
			{
				// afterSneeze (:503-514): SNEEZE in front of the head, velocity = horizontal deltaMovement.
				const float BR = FMath::DegreesToRadians(BodyYaw(E)); // yBodyRot (:508, 510)
				const FVector DM = E.Delta;
				MCParticles::Add(TEXT("sneeze"), FVector(Pos.X - (Size.X + 1.0F) * 0.5F * FMath::Sin(BR), EyeY(E, Pos) - 0.1F, Pos.Z + (Size.X + 1.0F) * 0.5F * FMath::Cos(BR)), FVector(DM.X, 0.0, DM.Z));
			}
		}

		const FMCMetaValue* EC = E.Metadata.Find(MCKey::Panda::EAT_COUNTER);
		const int32 Eat = EC ? EC->IntVal : 0;
		if (Eat > 0 && Eat % 5 == 0) // isEating() = EAT_COUNTER > 0 (:148-150); addEatingParticles (:423-441) from handleEating (:403-404)
		{
			R.NextIntBound(2); R.NextFloat(); R.NextFloat(); // playSound(PANDA_EAT) randoms (:425), consumed before the particles
			if (!E.Equip[0].IsEmpty()) // heldItem.isEmpty() (:426-427): the main-hand item is synced in the record
			{
				mcp::ParticleOptions O(TEXT("item")); O.ItemId = E.Equip[0].ItemId; // ItemParticleOption (:428)
				for (int32 i = 0; i < 6; i++)
				{
					float Vx = (R.NextFloat() - 0.5F) * 0.1F, Vy = R.NextFloat() * 0.1F + 0.1F, Vz = (R.NextFloat() - 0.5F) * 0.1F; // :431
					// .xRot(-getXRot() * pi/180) then .yRot(-getYRot() * pi/180) (Vec3.java:236-252)
					const float XA = -E.Pitch * (float)(UE_DOUBLE_PI / 180.0), YA = -E.Yaw * (float)(UE_DOUBLE_PI / 180.0);
					const float XC = FMath::Cos(XA), XS = FMath::Sin(XA);
					const float Ty = Vy * XC + Vz * XS, Tz = Vz * XC - Vy * XS; Vy = Ty; Vz = Tz;
					const float YC = FMath::Cos(YA), YS = FMath::Sin(YA);
					const float Tx = Vx * YC + Vz * YS; Vz = Vz * YC - Vx * YS; Vx = Tx;
					float Px = (R.NextFloat() - 0.5F) * 0.8F, Py = -R.NextFloat() * 0.6F - 0.3F, Pz = 1.0F + (R.NextFloat() - 0.5F) * 0.4F; // :434
					const float PA = -BodyYaw(E) * (float)(UE_DOUBLE_PI / 180.0), PC = FMath::Cos(PA), PS = FMath::Sin(PA); // .yRot(-yBodyRot * pi/180) (:435)
					const float Tpx = Px * PC + Pz * PS; Pz = Pz * PC - Px * PS; Px = Tpx;
					MCParticles::Add(O, FVector(Pos.X + Px, EyeY(E, Pos) + 1.0F + Py, Pos.Z + Pz), FVector(Vx, Vy + 0.05F, Vz)); // getEyeY() + 1.0 (:436-437)
				}
			}
		}
	}

	// Vec3.yRot(a) (Vec3.java:245-252): x' = x*cos(a) + z*sin(a), z' = z*cos(a) - x*sin(a).
	FVector YRotVec(const FVector& V, float A)
	{
		const float C = FMath::Cos(A), S = FMath::Sin(A);
		return FVector(V.X * C + V.Z * S, V.Y, V.Z * C - V.X * S);
	}

	void TickSniffer(const FMCEntityRecord& E, const FVector& Pos, UMCConnection& C, FMCEntityParticlesB& St) // Sniffer.java:362-372 tick + 297-320 emitDiggingParticles
	{
		const FMCMetaValue* StateMeta = E.Metadata.Find(MCKey::Sniffer::DATA_STATE);
		const int32 State = StateMeta ? StateMeta->IntVal : 0;
		if (State != St.LastPose) { St.LastPose = State; St.PoseStartTick = St.TickCount; } // onSyncedDataUpdated -> diggingAnimationState.startIfStopped (:172-199)
		if (State != 5) return; // State.DIGGING (:463-470)
		const double Ms = (St.TickCount - St.PoseStartTick) * 50.0; // AnimationState.getTimeInMillis (AnimationState.java:43-46)
		if (Ms <= 1700.0 || Ms >= 6000.0) return; // :298
		// getHeadBlock (:143-150): position + getForward() * 2.25, y + 0.2. getForward = the look of the body, pitch included.
		const FVector Fwd = ViewVector(E.GetRenderYaw(), E.GetRenderPitch()) * 2.25;
		const int32 HX = FMath::FloorToInt32(Pos.X + Fwd.X), HY = FMath::FloorToInt32(Pos.Y + (double)0.2f), HZ = FMath::FloorToInt32(Pos.Z + Fwd.Z);
		const uint32 Below = C.GetBlockStateAt(HX, HY - 1, HZ); // getBlockState(head.below()) (:301)
		if (Below == 0 || MCParticles::Level().isInvisibleShape(Below)) return; // getRenderShape() != INVISIBLE (:302)
		mcp::ParticleOptions O(TEXT("block")); O.State = Below;
		for (int32 i = 0; i < 30; i++) MCParticles::Add(O, FVector(HX + 0.5, HY + 0.5 - 0.65, HZ + 0.5), FVector::ZeroVector); // Vec3.atCenterOf(head) + (0, -0.65, 0) (:304-305)
	}

	// Ravager.java:165-194 aiStep both sides: stunnedTick countdown -> stunEffect; roar/stun come from entity events 39/69
	// (handleEntityEvent :255-267 sets stunnedTick = 40 / fires addRoarParticleEffects :269-278).
	void TickRavager(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size, FMCEntityParticlesB& St, FMCWeaRandom& R)
	{
		for (uint8 Ev : E.Events) // peek; the renderer may consume the same bytes
		{
			if (Ev == 39 && St.RavagerStunTick <= 0) St.RavagerStunTick = 40; // :259-260
			if (Ev == 69) // :261-263 -> addRoarParticleEffects (:269-278): 40 POOF at the bounding box center
			{
				const FVector Center(Pos.X, Pos.Y + Size.Y * 0.5, Pos.Z); // getBoundingBox().getCenter() (:270)
				for (int32 i = 0; i < 40; i++) MCParticles::Add(TEXT("poof"), Center, FVector(R.NextGaussian() * 0.2, R.NextGaussian() * 0.2, R.NextGaussian() * 0.2)); // :272-276
			}
		}
		if (St.RavagerStunTick > 0) // :176-183
		{
			St.RavagerStunTick--; // :177
			if (R.NextIntBound(6) == 0) // stunEffect (:187-193): random.nextInt(6) == 0
			{
				const float YR = FMath::DegreesToRadians(BodyYaw(E)); // :189, :191
				const double HX = Pos.X - Size.X * FMath::Sin(YR) + (R.NextDouble() * 0.6 - 0.3);
				const double HY = Pos.Y + Size.Y - 0.3; // getY() + getBbHeight() - 0.3 (:190)
				const double HZ = Pos.Z + Size.X * FMath::Cos(YR) + (R.NextDouble() * 0.6 - 0.3);
				mcp::ParticleOptions O(TEXT("entity_effect")); O.Color = EffectColor(0.49803922f, 0.5137255f, 0.57254905f); // ColorParticleOption (:192)
				MCParticles::Add(O, FVector(HX, HY, HZ), FVector::ZeroVector);
			}
		}
	}

}

void MCEntityParticlesB_Tick(const FMCEntityRecord& E, const FString& Type, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, UMCConnection& C, FMCEntityParticlesB& St)
{
	FMCWeaRandom& R = MCSound_Random();
	St.TickCount++; CurSize = Size; // projectiles, vehicles, bosses, clouds and the base particles are in MCEntityParticlesA.cpp; fishing particles come as packets

	if (Type == TEXT("blaze")) TickBlaze(Pos, Size, R);
	else if (Type == TEXT("enderman")) TickEnderman(Pos, R);
	else if (Type == TEXT("endermite")) TickEndermite(Pos, R);
	else if (Type == TEXT("guardian") || Type == TEXT("elder_guardian")) TickGuardian(E, Pos, Size, MCEntity_Fluid(E).bInWater, C, St, R);
	else if (Type == TEXT("phantom")) TickPhantom(E, Pos, Size, St);
	else if (Type == TEXT("slime")) TickCubeMob(E, Pos, Size, TEXT("item_slime"), St, R);
	else if (Type == TEXT("magma_cube")) TickCubeMob(E, Pos, Size, TEXT("flame"), St, R);
	else if (Type == TEXT("sulfur_cube")) TickCubeMob(E, Pos, Size, TEXT("sulfur_cube_goo"), St, R);
	else if (Type == TEXT("evoker")) TickSpellcaster(E, Pos, St);
	else if (Type == TEXT("warden")) TickWarden(E, Pos, Size, C, St, R);
	else if (Type == TEXT("glow_squid")) TickGlowSquid(Pos, R);
	else if (Type == TEXT("bee")) TickBee(E, Pos, R);
	else if (Type == TEXT("wolf")) TickWolf(E, Pos, PosO, Size, C, St, R);
	else if (Type == TEXT("dolphin")) TickDolphin(E, Pos, PosO, C, R);
	else if (Type == TEXT("breeze")) TickBreeze(E, Pos, Size, C, St, R);
	else if (Type == TEXT("panda")) TickPanda(E, Pos, PosO, Size, St, R);
	else if (Type == TEXT("sniffer")) TickSniffer(E, Pos, C, St);
	else if (Type == TEXT("ravager")) TickRavager(E, Pos, Size, St, R);
	if (Type == TEXT("illusioner")) { TickIllusioner(E, Pos, St, R); TickSpellcaster(E, Pos, St); } // aiStep clouds (:93-117) + tick spell particles (SpellcasterIllager.java:81-113)
	// No tick particles: silverfish, strider, turtle, cat (no addParticle in their files); creaking (tearDown
	// :287-316 is server-only, particles reach the client via broadcast packets); squid (spawnInk :193-203 is
	// server hurtServer, flee bubbles :293-295 are the server-only goal tick, both broadcast); fox (event 45
	// burst :287-301 is handleEntityEvent); witch (event 15 burst :177-194 is handleEntityEvent);
	// item_entity and experience_orb have no addParticle; interaction has none.
}