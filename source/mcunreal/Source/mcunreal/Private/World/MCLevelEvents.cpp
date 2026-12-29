// Port of c264/net/minecraft/client/renderer/LevelEventHandler.java: levelEvent switch (:87-588, every case),
// globalLevelEvent (:67-85) and helpers singleBlockTeleportationParticles (:590-601), shootParticles (:603-619),
// playJukeboxSong (:621-630), stopJukeboxSongAndNotifyNearby (:639-642), notifyNearbyEntities (:644-648),
// potionSplashParticles (:650-677). Also m264/net/minecraft/util/ParticleUtils.java, ClientLevel.java:1062-1160,
// ComposterBlock.java:64-87, PointedDripstoneBlock.java:109-115 / SpeleothemBlock.java:466-478, BoneMealItem.java:143-157,
// TrialSpawner.java:294-339 + FlameParticle (:365-383), VaultBlockEntity.java:121-142,201-207, BlockUtil.java:174-179,
// MultifaceBlock.java:79-89, Mth.java, Direction.java. Sound ids: m264/net/minecraft/sounds/SoundEvents.java.
// Particle ids: m264/net/minecraft/core/particles/ParticleTypes.java. Random calls are issued in exact source order:
// NextDouble = random.nextFloat()/nextDouble() ([0,1), cast to float where the source math is float),
// NextGaussian = random.nextGaussian(). Positions/velocities are Minecraft block coordinates (1.0 = 1 block).
#include "World/MCLevelEvents.h"
#include "Net/MCRegistryData.h"
#include "Generated/MCSoundMap.generated.h"
#include "Net/MCConnection.h"      // UMCConnection::GetBlockStateAt: block state at pos (cases 3006/3007)
#include "Player/MCPhysics.h"      // FMCPhysicsData::State/Shape: collision shape (case 3006, LevelEventHandler.java:451)
#include "Sound/MCSoundLoops.h"    // MCSound_Connection, MCSound_Random
#include "World/MCBlockRegistry.h" // GMCBlockRegistry.GetState: waterlogged prop (case 3007, LevelEventHandler.java:479)
#include <cstring>
#include <cmath>

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp

namespace
{
	// Direction.values() order DOWN UP NORTH SOUTH WEST EAST; data3d == ordinal (Direction.java:32-37).
	// Axis field: 0=X 1=Y 2=Z (Direction.java:412-414, Axis.VALUES order).
	struct FMCDirDef { int8 SX, SY, SZ; uint8 Axis; };
	const FMCDirDef GMCDirs[6] = { {0,-1,0,1}, {0,1,0,1}, {0,0,-1,2}, {0,0,1,2}, {-1,0,0,0}, {1,0,0,0} };

	// Jukebox song registry id -> sound event; ids 0-22 follow bootstrap registration order (JukeboxSongs.java:60-83),
	// sound = minecraft:music_disc.<name> (SoundEvents.java:704-726).

	FVector MCCenter(const FIntVector& P) { return FVector(P.X + 0.5, P.Y + 0.5, P.Z + 0.5); } // Vec3.atCenterOf, e.g. LevelEventHandler.java:74

	// Mth.nextDouble(random, min, max), Mth.java:144-146.
	double MCNextD(TFunctionRef<double()> R, double Min, double Max) { return Min >= Max ? Min : R() * (Max - Min) + Min; }

	// UniformInt.of(min,max).sample(random) = Mth.randomBetweenInclusive, UniformInt.java:26-28 + Mth.java:695-697
	// (nextInt(n) = (int32)(nextDouble()*n); the fixed signature carries no int supplier).
	int32 MCSampleUniform(int32 Min, int32 Max, TFunctionRef<double()> R) { return (int32)(R() * (double)(Max - Min + 1)) + Min; }

	// Mth.lerp(alpha, p0, p1), Mth.java:568-570.
	double MCLerpD(double A, double P0, double P1) { return P0 + A * (P1 - P0); }

	// BlockUtil.unpackDifferenceInPosition, BlockUtil.java:174-179.
	FIntVector MCUnpackDiff(const FIntVector& P, int32 Data, int32 XR, int32 YR, int32 ZR)
	{
		return FIntVector(P.X + ((Data >> 16 & 0xFF) - XR), P.Y + ((Data >> 8 & 0xFF) - YR), P.Z + ((Data & 0xFF) - ZR));
	}

	// (random.nextFloat() - random.nextFloat()) * 0.2F + 1.0F, e.g. LevelEventHandler.java:106; Java evaluates left to right.
	float MCVaryPitch(TFunctionRef<double()> R) { float A = (float)R(); float B = (float)R(); return (A - B) * 0.2F + 1.0F; }
	// random.nextFloat() * 0.1F + 0.9F, e.g. LevelEventHandler.java:146.
	float MCRandPitch9(TFunctionRef<double()> R) { return (float)R() * 0.1F + 0.9F; }
	// 2.6F + (A - B) * 0.8F, LevelEventHandler.java:97.
	float MCFirePitch(TFunctionRef<double()> R) { float A = (float)R(); float B = (float)R(); return 2.6F + (A - B) * 0.8F; }

	void AddSound(TArray<FMCLevelAction>& Out, const TCHAR* Name, float Vol, float Pitch, const FVector& Pos, const TCHAR* Extra = nullptr)
	{
		FMCLevelAction A; A.Kind = FMCLevelAction::EKind::Sound; A.Name = Name; A.Volume = Vol; A.Pitch = Pitch; A.Pos = Pos;
		if (Extra) A.Extra = Extra;
		Out.Add(MoveTemp(A));
	}

	void AddParticle(TArray<FMCLevelAction>& Out, const TCHAR* Name, const FVector& Pos, const FVector& Vel, const TCHAR* Extra = nullptr)
	{
		FMCLevelAction A; A.Kind = FMCLevelAction::EKind::Particle; A.Name = Name; A.Pos = Pos; A.Vel = Vel;
		if (Extra) A.Extra = Extra;
		Out.Add(MoveTemp(A));
	}

	// Block.stateById(data).isAir() gate for break events (LevelEventHandler.java:268,:355; ClientLevel.java:1063):
	// the generated table returns "air" for unknown ids, same as Block.stateById(0) = air (MCSoundMap.generated.h:40655).
	bool MCStateIsAir(int32 Data) { return std::strcmp(MCSoundMap_StateName((uint32_t)Data), "air") == 0; }

	// TrialSpawner.FlameParticle.decode, TrialSpawner.java:365-378: NORMAL(FLAME, ParticleTypes.java:72) /
	// OMINOUS(SOUL_FIRE_FLAME, ParticleTypes.java:87); Java `data <= values.length` lets data==2 index values[2]
	// out of bounds, treated as NORMAL here (server only sends 0/1).
	const TCHAR* MCFlameName(int32 Data) { return (Data >= 0 && Data <= 1) ? (Data == 0 ? TEXT("minecraft:flame") : TEXT("minecraft:soul_fire_flame")) : TEXT("minecraft:flame"); }

	// ClientLevel.addDestroyBlockEffect, ClientLevel.java:1062-1090. Block shape is unknown at event time -> assume
	// full block box (0..1): widthX/Y/Z = min(1.0, 1.0) = 1.0 (:1068-1070), count = max(2, ceil(1.0/0.25)) = 4 per axis
	// (:1071-1073), rel = (i+0.5)/count (:1078-1080), pos + rel*width with TerrainParticle vel rel-0.5 (:1081-1088).
	// shouldSpawnTerrainParticles assumed true. TerrainParticle is a client-side particle (ClientLevel.java:1088).
	void MCAddTerrainGrid(TArray<FMCLevelAction>& Out, const FIntVector& P)
	{
		for (int32 XX = 0; XX < 4; XX++)
			for (int32 YY = 0; YY < 4; YY++)
				for (int32 ZZ = 0; ZZ < 4; ZZ++)
				{
					double RelX = (XX + 0.5) / 4.0, RelY = (YY + 0.5) / 4.0, RelZ = (ZZ + 0.5) / 4.0; // :1078-1080
					AddParticle(Out, TEXT("minecraft:terrain"), FVector(P.X + RelX, P.Y + RelY, P.Z + RelZ),
						FVector(RelX - 0.5, RelY - 0.5, RelZ - 0.5)); // :1081-1088
			}
}

	// Block.isShapeFullBlock (Block.java:352-354 + loader :90-97: shape equals Shapes.block(); reached from
	// BlockBehaviour.java:331-333 isCollisionShapeFullBlock, used at LevelEventHandler.java:451): the shape spans
	// the full 0..1 cube and every grid cell is filled. Same test as MCEntityShadow.cpp:21-33, named apart (unity).
	bool MCSculkIsFullBlock(const FMCVoxelShape& S)
	{
		if (S.IsEmpty()) return false;
		if (S.C[0][0] != 0.0 || S.C[0].Last() != 1.0) return false;
		if (S.C[1][0] != 0.0 || S.C[1].Last() != 1.0) return false;
		if (S.C[2][0] != 0.0 || S.C[2].Last() != 1.0) return false;
		const int32 NX = S.C[0].Num() - 1, NY = S.C[1].Num() - 1, NZ = S.C[2].Num() - 1;
		for (int32 X = 0; X < NX; ++X)
			for (int32 Y = 0; Y < NY; ++Y)
				for (int32 Z = 0; Z < NZ; ++Z)
					if (!S.IsFull(X, Y, Z)) return false;
		return true;
	}

	// ParticleUtils.spawnParticlesOnBlockFace + spawnParticleOnFace, ParticleUtils.java:25-39,66-81: count sampled once
	// (:34); per particle the speed supplier fires 3 randoms first (:37 -> getRandomSpeedRanges :41-43), then position
	// random per axis only where the face step is 0 (:74-76); base speed = speed component where step==0 else 0 (:77-79).
	void MCSpawnOnFace(TArray<FMCLevelAction>& Out, const TCHAR* PtcName, const TCHAR* Extra, const FIntVector& P, int32 Dir,
		int32 RepMin, int32 RepMax, double StepFactor, double SpeedLo, double SpeedHi, TFunctionRef<double()> R)
	{
		const FMCDirDef& D = GMCDirs[Dir]; // Direction.values() order
		FVector C = MCCenter(P);           // Vec3.atCenterOf, ParticleUtils.java:69
		int32 Count = MCSampleUniform(RepMin, RepMax, R); // :34
		for (int32 i = 0; i < Count; i++)
		{
			double SVx = MCNextD(R, SpeedLo, SpeedHi), SVy = MCNextD(R, SpeedLo, SpeedHi), SVz = MCNextD(R, SpeedLo, SpeedHi); // :37,:41-43
			double XP = C.X + (D.SX == 0 ? MCNextD(R, -0.5, 0.5) : D.SX * StepFactor); // :74
			double YP = C.Y + (D.SY == 0 ? MCNextD(R, -0.5, 0.5) : D.SY * StepFactor); // :75
			double ZP = C.Z + (D.SZ == 0 ? MCNextD(R, -0.5, 0.5) : D.SZ * StepFactor); // :76
			FVector Vel(D.SX == 0 ? SVx : 0.0, D.SY == 0 ? SVy : 0.0, D.SZ == 0 ? SVz : 0.0); // :77-79
			AddParticle(Out, PtcName, FVector(XP, YP, ZP), Vel, Extra); // :80
		}
	}

	// ParticleUtils.spawnParticlesOnBlockFaces, ParticleUtils.java:17-23: all 6 faces in Direction.values() order,
	// stepFactor 0.55, speed ranges (-0.5, 0.5) (:21,:41-43).
	void MCSpawnOnFacesAll(TArray<FMCLevelAction>& Out, const TCHAR* PtcName, const TCHAR* Extra, const FIntVector& P,
		int32 RepMin, int32 RepMax, TFunctionRef<double()> R)
	{
		for (int32 Dir = 0; Dir < 6; Dir++)
			MCSpawnOnFace(Out, PtcName, Extra, P, Dir, RepMin, RepMax, 0.55, -0.5, 0.5, R);
	}

	// TrialSpawner.addSpawnParticles, TrialSpawner.java:294-302: 20x per-i order xP (:296), yP (:297), zP (:298) =
	// pos+0.5+(nextDouble-0.5)*2; SMOKE (:299, ParticleTypes.java:114) + flame particle (:300) at that pos, vel 0.
	void MCAddSpawnParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, TFunctionRef<double()> R, const TCHAR* FlameName)
	{
		for (int32 i = 0; i < 20; i++)
		{
			double XP = P.X + 0.5 + (R() - 0.5) * 2.0; // :296
			double YP = P.Y + 0.5 + (R() - 0.5) * 2.0; // :297
			double ZP = P.Z + 0.5 + (R() - 0.5) * 2.0; // :298
			FVector Pos(XP, YP, ZP);
			AddParticle(Out, TEXT("minecraft:smoke"), Pos, FVector::ZeroVector);  // :299
			AddParticle(Out, FlameName, Pos, FVector::ZeroVector);                // :300
		}
	}

	// TrialSpawner.addBecomeOminousParticles, TrialSpawner.java:304-315: 20x per-i order xP (:306), yP (:307), zP (:308),
	// then xa,ya,za = nextGaussian*0.02 (:309-311); TRIAL_OMEN (:312, ParticleTypes.java:174) + SOUL_FIRE_FLAME (:314,
	// ParticleTypes.java:87) at pos, vel (xa,ya,za).
	void MCAddBecomeOminousParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, TFunctionRef<double()> R, TFunctionRef<double()> G)
	{
		for (int32 i = 0; i < 20; i++)
		{
			double XP = P.X + 0.5 + (R() - 0.5) * 2.0; // :306
			double YP = P.Y + 0.5 + (R() - 0.5) * 2.0; // :307
			double ZP = P.Z + 0.5 + (R() - 0.5) * 2.0; // :308
			double XA = G() * 0.02, YA = G() * 0.02, ZA = G() * 0.02; // :309-311
			FVector Vel(XA, YA, ZA), Pos(XP, YP, ZP);
			AddParticle(Out, TEXT("minecraft:trial_omen"), Pos, Vel);        // :312
			AddParticle(Out, TEXT("minecraft:soul_fire_flame"), Pos, Vel);    // :314
		}
	}

	// TrialSpawner.addDetectPlayerParticles, TrialSpawner.java:317-326: count = 30 + min(data,10)*5 (:318); per-i order
	// spreadX random (:319), spreadZ random (:320), yP random (:322); particle at (xP,yP,zP) vel 0 (:324).
	void MCAddDetectPlayerParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, int32 Data, TFunctionRef<double()> R, const TCHAR* PtcName)
	{
		int32 Count = 30 + FMath::Min(Data, 10) * 5; // :318
		for (int32 i = 0; i < Count; i++)
		{
			double SpreadX = (2.0F * (float)R() - 1.0F) * 0.65; // :319
			double SpreadZ = (2.0F * (float)R() - 1.0F) * 0.65; // :320
			double XP = P.X + 0.5 + SpreadX;                    // :321
			double YP = P.Y + 0.1 + (float)R() * 0.8;           // :322
			double ZP = P.Z + 0.5 + SpreadZ;                    // :323
			AddParticle(Out, PtcName, FVector(XP, YP, ZP), FVector::ZeroVector); // :324
		}
	}

	// TrialSpawner.addEjectItemParticles, TrialSpawner.java:328-339: 20x per-i order xp (:330), yp (:331), zp (:332) =
	// pos+0.4+nextDouble*0.2, then xa,ya,za gaussians (:333-335); SMALL_FLAME vel (xa,ya,za*0.25) (:336,
	// ParticleTypes.java:149) then SMOKE vel (xa,ya,za) (:337, ParticleTypes.java:114).
	void MCAddEjectItemParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, TFunctionRef<double()> R, TFunctionRef<double()> G)
	{
		for (int32 i = 0; i < 20; i++)
		{
			double XP = P.X + 0.4 + R() * 0.2; // :330
			double YP = P.Y + 0.4 + R() * 0.2; // :331
			double ZP = P.Z + 0.4 + R() * 0.2; // :332
			double XA = G() * 0.02, YA = G() * 0.02, ZA = G() * 0.02; // :333-335
			FVector Pos(XP, YP, ZP);
			AddParticle(Out, TEXT("minecraft:small_flame"), Pos, FVector(XA, YA, ZA * 0.25)); // :336
			AddParticle(Out, TEXT("minecraft:smoke"), Pos, FVector(XA, YA, ZA));              // :337
		}
	}

	// LevelEventHandler.shootParticles, LevelEventHandler.java:603-619. Direction.from3DDataValue(data) =
	// BY_3D_DATA[abs(data%6)], BY_3D_DATA sorted by data3d == values() order (Direction.java:60,291-293).
	// Per-i random order: pow (:610), x (:611), y (:612), z (:613), then 3 gaussians for velocity (:614-616).
	void MCShootParticles(TArray<FMCLevelAction>& Out, int32 Data, const FIntVector& P, TFunctionRef<double()> R, TFunctionRef<double()> G, const TCHAR* PtcName)
	{
		const FMCDirDef& D = GMCDirs[abs(Data % 6)];
		double NX = D.SX, NY = D.SY, NZ = D.SZ; // direction.getStepX/Y/Z, :605-607
		for (int32 i = 0; i < 10; i++)
		{
			double Pow = R() * 0.2 + 0.01; // :610
			double XP = P.X + NX * 0.6 + 0.5 + NX * 0.01 + (R() - 0.5) * NZ * 0.5; // :611
			double YP = P.Y + NY * 0.6 + 0.5 + NY * 0.01 + (R() - 0.5) * NY * 0.5; // :612
			double ZP = P.Z + NZ * 0.6 + 0.5 + NZ * 0.01 + (R() - 0.5) * NX * 0.5; // :613
			FVector Vel(NX * Pow + G() * 0.01, NY * Pow + G() * 0.01, NZ * Pow + G() * 0.01); // :614-616
			AddParticle(Out, PtcName, FVector(XP, YP, ZP), Vel); // :617
		}
	}

	// LevelEventHandler.singleBlockTeleportationParticles, LevelEventHandler.java:590-601. Per-i random order:
	// randomDistance (:592), velocityX/Y/Z = (nextFloat-0.5F)*0.2F (:593-595), x (:596), y (:597), z (:598).
	void MCSingleBlockTeleportParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, const FIntVector& To, TFunctionRef<double()> R)
	{
		for (int32 i = 0; i < 128; i++)
		{
			double RD = R();                                        // :592
			float VX = ((float)R() - 0.5F) * 0.2F;                  // :593
			float VY = ((float)R() - 0.5F) * 0.2F;                  // :594
			float VZ = ((float)R() - 0.5F) * 0.2F;                  // :595
			double XP = MCLerpD(RD, To.X, P.X) + (R() - 0.5) + 0.5; // :596
			double YP = MCLerpD(RD, To.Y, P.Y) + R() - 0.5;         // :597
			double ZP = MCLerpD(RD, To.Z, P.Z) + (R() - 0.5) + 0.5; // :598
			AddParticle(Out, TEXT("minecraft:portal"), FVector(XP, YP, ZP), FVector(VX, VY, VZ)); // :599 (ParticleTypes.java:112)
		}
	}

	// LevelEventHandler.potionSplashParticles, LevelEventHandler.java:650-677. particlePos = Vec3.atBottomCenterOf (:651).
	// 8 ITEM (SPLASH_POTION) shards, per-i order gauss (:657), nextDouble*0.2 (:657), gauss (:657). Then 100 spell
	// particles, per-i order: dist (:666), angle (:667), velocityY (:669), brightness (:671).
	void MCPotionSplashParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, int32 Data, TFunctionRef<double()> R, TFunctionRef<double()> G, const TCHAR* PtcName)
	{
		FVector PP(P.X + 0.5, P.Y, P.Z + 0.5); // Vec3.atBottomCenterOf, :651
		for (int32 i = 0; i < 8; i++) // :654-659 (ItemParticleOption :652, ParticleTypes.java:96)
			AddParticle(Out, TEXT("minecraft:item"), PP, FVector(G() * 0.15, R() * 0.2, G() * 0.15), TEXT("minecraft:splash_potion"));
		float Red = (float)((Data >> 16 & 0xFF) / 255.0F), Green = (float)((Data >> 8 & 0xFF) / 255.0F), Blue = (float)((Data & 0xFF) / 255.0F); // :661-663
		for (int32 i = 0; i < 100; i++)
		{
			double Dist = R() * 4.0;                     // :666
			double Angle = R() * PI * 2.0;               // :667
			double VX = cos(Angle) * Dist;               // :668
			double VY = 0.01 + R() * 0.5;                // :669
			double VZ = sin(Angle) * Dist;               // :670
			float Bright = 0.75F + (float)R() * 0.25F;   // :671
			// SpellParticleOption(type, red*bright, green*bright, blue*bright, dist), :672-674 -> Extra = color,dist.
			FString Extra = FString::Printf(TEXT("%.4f,%.4f,%.4f,%.2f"), Red * Bright, Green * Bright, Blue * Bright, (float)Dist);
			AddParticle(Out, PtcName, FVector(PP.X + VX * 0.1, PP.Y + 0.3, PP.Z + VZ * 0.1), FVector(VX, VY, VZ), *Extra); // :675
		}
	}

	// ParticleUtils.spawnParticles, ParticleUtils.java:97-120. Per-i random order: 3 gaussians *0.02 (:109-111),
	// then x (:113), y (:114), z (:115). allowFloating=false checks the block below (:116); world unknown -> assume
	// the particle spawns.
	void MCSpawnParticles(TArray<FMCLevelAction>& Out, const FIntVector& P, int32 Count, double SpreadWidth, double SpreadHeight,
		bool bAllowFloating, TFunctionRef<double()> R, TFunctionRef<double()> G, const TCHAR* PtcName)
	{
		for (int32 i = 0; i < Count; i++)
		{
			double XVel = G() * 0.02, YVel = G() * 0.02, ZVel = G() * 0.02; // :109-111
			double SpreadStart = 0.5 - SpreadWidth;                         // :112
			double XP = P.X + SpreadStart + R() * SpreadWidth * 2.0;        // :113
			double YP = P.Y + R() * SpreadHeight;                           // :114
			double ZP = P.Z + SpreadStart + R() * SpreadWidth * 2.0;        // :115
			AddParticle(Out, PtcName, FVector(XP, YP, ZP), FVector(XVel, YVel, ZVel)); // :116-117
		}
	}
}

void MCLevelEvent_Run(int32 Type, const FIntVector& Pos, int32 Data, TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, TArray<FMCLevelAction>& Out)
{
	FVector Center = MCCenter(Pos); // playLocalSound(pos, ...) plays at Vec3.atCenterOf(pos)
	switch (Type)
	{
	case 1000: // DISPENSER_DISPENSE vol 1 pitch 1, LevelEventHandler.java:90-92 (SoundEvents.java:362)
		AddSound(Out, TEXT("minecraft:block.dispenser.dispense"), 1.0F, 1.0F, Center);
		break;
	case 1001: // DISPENSER_FAIL vol 1 pitch 1.2, :93-95 (SoundEvents.java:363)
		AddSound(Out, TEXT("minecraft:block.dispenser.fail"), 1.0F, 1.2F, Center);
		break;
	case 1009: // FIRE_EXTINGUISH vol 0.5 pitch 2.6F+(A-B)*0.8F, :96-98 (SoundEvents.java:471)
		AddSound(Out, TEXT("minecraft:block.fire.extinguish"), 0.5F, MCFirePitch(NextDouble), Center);
		break;
	case 1010: // Jukebox song: registry JukeboxSong.get(data), :99-101; data out of range -> Optional.empty -> no action.
		// Vanilla first stops any song playing at pos and notifies nearby entities (playJukeboxSong :621-630,
		// notifyNearbyEntities :644-648); the playingJukeboxSongs map is client state the action struct cannot carry.
		if (const FString Song = MCEntity_RegistryName(TEXT("minecraft:jukebox_song"), Data).Replace(TEXT("minecraft:"), TEXT("")); !Song.IsEmpty()) // in the order the server synced
		{
			FMCLevelAction A; A.Kind = FMCLevelAction::EKind::Jukebox; A.Name = MCReg_Sound(MCReg_At(TEXT("jukebox_song"), Data), TEXT("sound_event")); if (A.Name.IsEmpty()) A.Name = TEXT("minecraft:music_disc.") + Song; A.State = Data; A.Pos = Center;
			Out.Add(MoveTemp(A));
		}
		break;
	case 1011: // stopJukeboxSongAndNotifyNearby(pos), :102-104 (:639-642): stop the song at pos, notify entities (:644-648).
		{
			FMCLevelAction A; A.Kind = FMCLevelAction::EKind::JukeboxStop; A.Pos = Center;
			Out.Add(MoveTemp(A));
		}
		break;
	case 1015: // GHAST_WARN HOSTILE vol 10 vary pitch, :105-107 (SoundEvents.java:514)
		AddSound(Out, TEXT("minecraft:entity.ghast.warn"), 10.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1016: // GHAST_SHOOT HOSTILE vol 10 vary pitch, :108-110 (SoundEvents.java:513)
		AddSound(Out, TEXT("minecraft:entity.ghast.shoot"), 10.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1017: // ENDER_DRAGON_SHOOT HOSTILE vol 10 vary pitch, :111-113 (SoundEvents.java:425)
		AddSound(Out, TEXT("minecraft:entity.ender_dragon.shoot"), 10.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1018: // BLAZE_SHOOT HOSTILE vol 2 vary pitch, :114-116 (SoundEvents.java:154)
		AddSound(Out, TEXT("minecraft:entity.blaze.shoot"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1019: // ZOMBIE_ATTACK_WOODEN_DOOR HOSTILE vol 2 vary pitch, :117-120 (SoundEvents.java:1264)
		AddSound(Out, TEXT("minecraft:entity.zombie.attack_wooden_door"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1020: // ZOMBIE_ATTACK_IRON_DOOR HOSTILE vol 2 vary pitch, :121-124 (SoundEvents.java:1265)
		AddSound(Out, TEXT("minecraft:entity.zombie.attack_iron_door"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1021: // ZOMBIE_BREAK_WOODEN_DOOR HOSTILE vol 2 vary pitch, :125-128 (SoundEvents.java:1266)
		AddSound(Out, TEXT("minecraft:entity.zombie.break_wooden_door"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1022: // WITHER_BREAK_BLOCK HOSTILE vol 2 vary pitch, :129-131 (SoundEvents.java:1224)
		AddSound(Out, TEXT("minecraft:entity.wither.break_block"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1024: // WITHER_SHOOT HOSTILE vol 2 vary pitch, :132-134 (SoundEvents.java:1227)
		AddSound(Out, TEXT("minecraft:entity.wither.shoot"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1025: // BAT_TAKEOFF NEUTRAL vol 0.05 vary pitch, :135-137 (SoundEvents.java:132)
		AddSound(Out, TEXT("minecraft:entity.bat.takeoff"), 0.05F, MCVaryPitch(NextDouble), Center, TEXT("src=neutral"));
		break;
	case 1026: // ZOMBIE_INFECT HOSTILE vol 2 vary pitch, :138-140 (SoundEvents.java:1276)
		AddSound(Out, TEXT("minecraft:entity.zombie.infect"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1027: // ZOMBIE_VILLAGER_CONVERTED HOSTILE vol 2 vary pitch, :141-144 (SoundEvents.java:1296)
		AddSound(Out, TEXT("minecraft:entity.zombie_villager.converted"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1029: // ANVIL_DESTROY vol 1 pitch R*0.1+0.9, :145-147 (SoundEvents.java:60)
		AddSound(Out, TEXT("minecraft:block.anvil.destroy"), 1.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1030: // ANVIL_USE vol 1, :148-150 (SoundEvents.java:62)
		AddSound(Out, TEXT("minecraft:block.anvil.use"), 1.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1031: // ANVIL_LAND vol 0.3, :151-153 (SoundEvents.java:61)
		AddSound(Out, TEXT("minecraft:block.anvil.land"), 0.3F, MCRandPitch9(NextDouble), Center);
		break;
	case 1032: // PORTAL_TRAVEL: SimpleSoundInstance.forLocalAmbience, pitch R*0.4F+0.8F, vol 0.25F, :154-156
		// (SoundEvents.java:942). Local ambience is not positioned at the block; Pos kept as the event center.
		AddSound(Out, TEXT("minecraft:block.portal.travel"), 0.25F, (float)NextDouble() * 0.4F + 0.8F, Center, TEXT("local_ambience"));
		break;
	case 1033: // CHORUS_FLOWER_GROW vol 1 pitch 1, :157-159 (SoundEvents.java:276)
		AddSound(Out, TEXT("minecraft:block.chorus_flower.grow"), 1.0F, 1.0F, Center);
		break;
	case 1034: // CHORUS_FLOWER_DEATH vol 1 pitch 1, :160-162 (SoundEvents.java:275)
		AddSound(Out, TEXT("minecraft:block.chorus_flower.death"), 1.0F, 1.0F, Center);
		break;
	case 1035: // BREWING_STAND_BREW vol 1 pitch 1, :163-165 (SoundEvents.java:182)
		AddSound(Out, TEXT("minecraft:block.brewing_stand.brew"), 1.0F, 1.0F, Center);
		break;
	case 1039: // PHANTOM_BITE HOSTILE vol 0.3 pitch R*0.1+0.9, :166-168 (SoundEvents.java:877)
		AddSound(Out, TEXT("minecraft:entity.phantom.bite"), 0.3F, MCRandPitch9(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1040: // ZOMBIE_CONVERTED_TO_DROWNED HOSTILE vol 2 vary pitch, :169-172 (SoundEvents.java:1267)
		AddSound(Out, TEXT("minecraft:entity.zombie.converted_to_drowned"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1041: // HUSK_CONVERTED_TO_ZOMBIE HOSTILE vol 2 vary pitch, :173-176 (SoundEvents.java:622)
		AddSound(Out, TEXT("minecraft:entity.husk.converted_to_zombie"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1042: // GRINDSTONE_USE vol 1 pitch R*0.1+0.9, :177-179 (SoundEvents.java:549)
		AddSound(Out, TEXT("minecraft:block.grindstone.use"), 1.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1043: // BOOK_PAGE_TURN vol 1, :180-182 (SoundEvents.java:163)
		AddSound(Out, TEXT("minecraft:item.book.page_turn"), 1.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1044: // SMITHING_TABLE_USE vol 1, :183-185 (SoundEvents.java:1051)
		AddSound(Out, TEXT("minecraft:block.smithing_table.use"), 1.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1045: // POINTED_DRIPSTONE_LAND vol 2, :186-188 (SoundEvents.java:388)
		AddSound(Out, TEXT("minecraft:block.pointed_dripstone.land"), 2.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1046: // POINTED_DRIPSTONE_DRIP_LAVA_INTO_CAULDRON vol 2, :189-191 (SoundEvents.java:391)
		AddSound(Out, TEXT("minecraft:block.pointed_dripstone.drip_lava_into_cauldron"), 2.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1047: // POINTED_DRIPSTONE_DRIP_WATER_INTO_CAULDRON vol 2, :192-194 (SoundEvents.java:392)
		AddSound(Out, TEXT("minecraft:block.pointed_dripstone.drip_water_into_cauldron"), 2.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1048: // SKELETON_CONVERTED_TO_STRAY HOSTILE vol 2 vary pitch, :195-198 (SoundEvents.java:1013)
		AddSound(Out, TEXT("minecraft:entity.skeleton.converted_to_stray"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1049: // CRAFTER_CRAFT vol 1 pitch 1, :199-201 (SoundEvents.java:325)
		AddSound(Out, TEXT("minecraft:block.crafter.craft"), 1.0F, 1.0F, Center);
		break;
	case 1050: // CRAFTER_FAIL vol 1 pitch 1, :202-204 (SoundEvents.java:326)
		AddSound(Out, TEXT("minecraft:block.crafter.fail"), 1.0F, 1.0F, Center);
		break;
	case 1052: // SULFUR_SPIKE_LAND vol 2, :205-207 (SoundEvents.java:1095)
		AddSound(Out, TEXT("minecraft:block.sulfur_spike.land"), 2.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1053: // SPLASH_POTION_BREAK NEUTRAL vol 1 pitch R*0.1+0.9, :208-211 (SoundEvents.java:1078)
	case 1054:
		AddSound(Out, TEXT("minecraft:entity.splash_potion.break"), 1.0F, MCRandPitch9(NextDouble), Center, TEXT("src=neutral"));
		break;
	case 1055: // ICICLE_LAND vol 2, :212-214 (SoundEvents.java:1358)
		AddSound(Out, TEXT("minecraft:block.icicle.land"), 2.0F, MCRandPitch9(NextDouble), Center);
		break;
	case 1056: // ZOMBIE_CONVERTED_TO_FROSTBITE HOSTILE vol 2, :215-217 (SoundEvents.java:1362)
		AddSound(Out, TEXT("minecraft:entity.zombie.converted_to_frostbite"), 2.0F, MCRandPitch9(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1057: // FROSTBITE_CONVERTED_TO_ZOMBIE HOSTILE vol 2, :218-220 (SoundEvents.java:1363)
		AddSound(Out, TEXT("minecraft:entity.frostbite.converted_to_zombie"), 2.0F, MCRandPitch9(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1058: // DROWNED_CONVERTED_TO_ZOMBIE HOSTILE vol 2 vary pitch, :221-224 (SoundEvents.java:397)
		AddSound(Out, TEXT("minecraft:entity.drowned.converted_to_zombie"), 2.0F, MCVaryPitch(NextDouble), Center, TEXT("src=hostile"));
		break;
	case 1500: // ComposterBlock.handleFill(level, pos, data > 0), :225-227; ComposterBlock.java:64-87. Sound :66
		// (SoundEvents.java:284-285). centerHeight = shape.max(Y) + 0.03125 = 1.03125: SHAPES join column(12,
		// clamp(1+level*2,2,16), 16) and Block.column(sizeXZ, minY, maxY) (Block.java:178-186) -> max Y always 16/16
		// = 1.0 (ComposterBlock.java:53-54,:67). 10 COMPOSTER particles (:70-84, ParticleTypes.java:91), per-i order:
		// xa,ya,za gaussians (:74-76), then x (:79), y (:80), z (:81) nextFloats; sideOffset 0.1875 / width 0.625 (:68-69).
		{
			const double CenterHeight = 1.03125; // :67
			AddSound(Out, Data > 0 ? TEXT("minecraft:block.composter.fill_success") : TEXT("minecraft:block.composter.fill"), 1.0F, 1.0F, Center); // :66
			for (int32 i = 0; i < 10; i++)
			{
				double XA = NextGaussian() * 0.02, YA = NextGaussian() * 0.02, ZA = NextGaussian() * 0.02; // :74-76
				double XP = Pos.X + 0.1875 + 0.625 * (float)NextDouble();                            // :79
				double YP = Pos.Y + CenterHeight + (float)NextDouble() * (1.0 - CenterHeight);       // :80
				double ZP = Pos.Z + 0.1875 + 0.625 * (float)NextDouble();                            // :81
				AddParticle(Out, TEXT("minecraft:composter"), FVector(XP, YP, ZP), FVector(XA, YA, ZA)); // :77-83
			}
		}
		break;
	case 1501: // LAVA_EXTINGUISH vol 0.5 pitch 2.6F+(A-B)*0.8F (:228-229, SoundEvents.java:652), then 8 LARGE_SMOKE
		// at (pos.x+nextDouble, pos.y+1.2, pos.z+nextDouble) vel 0 (:231-233, ParticleTypes.java:107). Per-i order: x, z.
		{
			AddSound(Out, TEXT("minecraft:block.lava.extinguish"), 0.5F, MCFirePitch(NextDouble), Center);
			for (int32 i = 0; i < 8; i++)
				AddParticle(Out, TEXT("minecraft:large_smoke"), FVector(Pos.X + NextDouble(), Pos.Y + 1.2, Pos.Z + NextDouble()), FVector::ZeroVector);
		}
		break;
	case 1502: // REDSTONE_TORCH_BURNOUT vol 0.5 (:236-237, SoundEvents.java:965), then 5 SMOKE per-i order x (:240),
		// y (:241), z (:242) = pos + nextDouble*0.6 + 0.2 (:239-244, ParticleTypes.java:114).
		{
			AddSound(Out, TEXT("minecraft:block.redstone_torch.burnout"), 0.5F, MCFirePitch(NextDouble), Center);
			for (int32 i = 0; i < 5; i++)
			{
				double XP = Pos.X + NextDouble() * 0.6 + 0.2; // :240
				double YP = Pos.Y + NextDouble() * 0.6 + 0.2; // :241
				double ZP = Pos.Z + NextDouble() * 0.6 + 0.2; // :242
				AddParticle(Out, TEXT("minecraft:smoke"), FVector(XP, YP, ZP), FVector::ZeroVector); // :243
			}
		}
		break;
	case 1503: // END_PORTAL_FRAME_FILL sound 1,1 (:246-247, SoundEvents.java:440), then 16 SMOKE per-i order x random
		// (:250), then z random (:252): x = pos.x + (5.0+nextDouble*6.0)/16.0, y = pos.y + 0.8125 (:249-254).
		{
			AddSound(Out, TEXT("minecraft:block.end_portal_frame.fill"), 1.0F, 1.0F, Center);
			for (int32 i = 0; i < 16; i++)
			{
				double XP = Pos.X + (5.0 + NextDouble() * 6.0) / 16.0; // :250
				double ZP = Pos.Z + (5.0 + NextDouble() * 6.0) / 16.0; // :252
				AddParticle(Out, TEXT("minecraft:smoke"), FVector(XP, Pos.Y + 0.8125, ZP), FVector::ZeroVector); // :251,:253
			}
		}
		break;
	case 1504: // PointedDripstoneBlock.spawnDripParticle(level, pos, state), :256-258; PointedDripstoneBlock.java:109-115
		// fires only when a fluid sits above the stalactite (getFluidAboveStalactite) -> assume water present. Drip
		// particle from that fluid (SpeleothemBlock.java:466-478): lava -> DRIPPING_DRIPSTONE_LAVA (:151), else WATER
		// (:153); empty fluid -> env default DRIPPING_DRIPSTONE_WATER (EnvironmentAttributes.java:99-100) -> assume water.
		// Instance method (SpeleothemBlock.java:466-478): state offset assumed 0 (tip DOWN); x = pos.x+0.5 (:472),
		// y = pos.y + STALACTITE_DRIP_START_PIXEL - 0.0625 = pos.y + 5/16 - 1/16 = pos.y + 0.25 (:473,:53,:57),
		// z = pos.z+0.5 (:474), vel 0 (:475).
		AddParticle(Out, TEXT("minecraft:dripping_dripstone_water"), FVector(Pos.X + 0.5, Pos.Y + 0.25, Pos.Z + 0.5), FVector::ZeroVector);
		break;
	case 1505: // BoneMealItem.addGrowthParticles(level, pos, data), :259-260; BoneMealItem.java:143-157. Block at pos
		// unknown: NEIGHBOR_SPREADER -> spawnParticles(count*3, 3.0, 1.0, false, HAPPY_VILLAGER) (:150-151), GROWER ->
		// spawnParticleInBlock (:153), water -> spawnParticles(count*3, 3.0, 1.0, false, HAPPY_VILLAGER) (:154-155).
		// Assume the generic spawnParticles path. Then BONE_MEAL_USE sound 1,1 (:261, SoundEvents.java:162) AFTER the
		// particles. ParticleUtils.java:108-118: per-i 3 gaussians then x,y,z; HAPPY_VILLAGER ParticleTypes.java:90.
		{
			MCSpawnParticles(Out, Pos, Data * 3, 3.0, 1.0, false, NextDouble, NextGaussian, TEXT("minecraft:happy_villager"));
			AddSound(Out, TEXT("minecraft:item.bone_meal.use"), 1.0F, 1.0F, Center);
		}
		break;
	case 2000: // shootParticles(data, pos, SMOKE), :263-265 (ParticleTypes.java:114)
		MCShootParticles(Out, Data, Pos, NextDouble, NextGaussian, TEXT("minecraft:smoke"));
		break;
	case 2001: // block break: Block.stateById(data), air -> nothing (:266-275). The break sound (set.volume+1)/2,
		// pitch set.pitch*0.8 (:269-274) is already played by MCSoundManager::OnLevelEvent (MCSoundManager.cpp:211-220)
		// -> not emitted here. addDestroyBlockEffect (:277, ClientLevel.java:1062-1090) -> terrain grid, full-block
		// shape assumed (MCAddTerrainGrid).
		if (!MCStateIsAir(Data))
			MCAddTerrainGrid(Out, Pos);
		break;
	case 2002: // potionSplashParticles(EFFECT, pos, data, random), :279-281 (ParticleTypes.java:51)
		MCPotionSplashParticles(Out, Pos, Data, NextDouble, NextGaussian, TEXT("minecraft:effect"));
		break;
	case 2003: // ender eye teleport effect, :282-298: x=pos.x+0.5, y=pos.y, z=pos.z+0.5 (:283-285); 8 ITEM (ENDER_EYE)
		// shards vel (gauss*0.15, nextDouble*0.2, gauss*0.15) (:286,:288-290, ParticleTypes.java:96); then 40 angle
		// steps 0..2PI by PI/20 (:292) with 2 PORTAL particles each at radius 5, vel *-5 and *-7 (:293-297,
		// ParticleTypes.java:112); no randoms in the loop.
		{
			double X = Pos.X + 0.5, Y = Pos.Y, Z = Pos.Z + 0.5; // :283-285
			for (int32 i = 0; i < 8; i++)
				AddParticle(Out, TEXT("minecraft:item"), FVector(X, Y, Z),
					FVector(NextGaussian() * 0.15, NextDouble() * 0.2, NextGaussian() * 0.15), TEXT("minecraft:ender_eye")); // :288-290
			for (double Angle = 0.0; Angle < PI * 2.0; Angle += PI / 20.0) // :292
			{
				AddParticle(Out, TEXT("minecraft:portal"), FVector(X + cos(Angle) * 5.0, Y - 0.4, Z + sin(Angle) * 5.0),
					FVector(cos(Angle) * -5.0, 0.0, sin(Angle) * -5.0)); // :293-294
				AddParticle(Out, TEXT("minecraft:portal"), FVector(X + cos(Angle) * 5.0, Y - 0.4, Z + sin(Angle) * 5.0),
					FVector(cos(Angle) * -7.0, 0.0, sin(Angle) * -7.0)); // :295-296
			}
		}
		break;
	case 2004: // wolf/taming smoke+flame, :299-307: 20x per-i order x (:301), y (:302), z (:303) = pos+0.5+(nextDouble-0.5)*2;
		// SMOKE (:304) + FLAME (:305, ParticleTypes.java:72) at that pos, vel 0.
		for (int32 i = 0; i < 20; i++)
		{
			double XP = Pos.X + 0.5 + (NextDouble() - 0.5) * 2.0; // :301
			double YP = Pos.Y + 0.5 + (NextDouble() - 0.5) * 2.0; // :302
			double ZP = Pos.Z + 0.5 + (NextDouble() - 0.5) * 2.0; // :303
			FVector P(XP, YP, ZP);
			AddParticle(Out, TEXT("minecraft:smoke"), P, FVector::ZeroVector); // :304
			AddParticle(Out, TEXT("minecraft:flame"), P, FVector::ZeroVector); // :305
		}
		break;
	case 2006: // dragon fireball breath, :308-330: 200x per-i order dist (:310), angle (:311), velocityY (:313);
		// velocityX = Mth.cos(angle)*dist, velocityZ = Mth.sin(angle)*dist (Mth.cos/sin take double, return float,
		// Mth.java:56-61); DRAGON_BREATH PowerParticleOption carries dist (:317, ParticleTypes.java:37-38) -> Extra = dist.
		// Position (pos.x+vx*0.1, pos.y+0.3, pos.z+vz*0.1) (:318-320), vel (vx,vy,vz) (:321-323). Then data==1 ->
		// DRAGON_FIREBALL_EXPLODE sound vol 1 pitch R*0.1+0.9 (:327-329, SoundEvents.java:421).
		{
			for (int32 i = 0; i < 200; i++)
			{
				float Dist = (float)NextDouble() * 4.0F;               // :310
				float Angle = (float)NextDouble() * (float)(PI * 2.0); // :311
				float VX = cosf((double)Angle) * Dist;                 // :312 (Mth.cos)
				double VY = 0.01 + NextDouble() * 0.5;                // :313 (double math in source)
				float VZ = sinf((double)Angle) * Dist;                 // :314 (Mth.sin)
				FString Extra = FString::Printf(TEXT("%.2f"), Dist);   // PowerParticleOption dist (:317)
				AddParticle(Out, TEXT("minecraft:dragon_breath"),
					FVector(Pos.X + (double)VX * 0.1, Pos.Y + 0.3, Pos.Z + (double)VZ * 0.1),
					FVector(VX, VY, VZ), *Extra);                       // :315-324
			}
			if (Data == 1)
				AddSound(Out, TEXT("minecraft:entity.dragon_fireball.explode"), 1.0F, (float)NextDouble() * 0.1F + 0.9F, Center, TEXT("src=hostile")); // :327-329
		}
		break;
	case 2007: // potionSplashParticles(INSTANT_EFFECT, pos, data, random), :331-333 (ParticleTypes.java:93-94)
		MCPotionSplashParticles(Out, Pos, Data, NextDouble, NextGaussian, TEXT("minecraft:instant_effect"));
		break;
	case 2008: // EXPLOSION at block center vel 0, :334-336 (ParticleTypes.java:60)
		AddParticle(Out, TEXT("minecraft:explosion"), Center, FVector::ZeroVector);
		break;
	case 2009: // 8 CLOUD at (pos.x+nextDouble, pos.y+1.2, pos.z+nextDouble) vel 0, :337-341 (ParticleTypes.java:33);
		// per-i order: x random then z random (:339).
		for (int32 i = 0; i < 8; i++)
			AddParticle(Out, TEXT("minecraft:cloud"), FVector(Pos.X + NextDouble(), Pos.Y + 1.2, Pos.Z + NextDouble()), FVector::ZeroVector);
		break;
	case 2010: // shootParticles(data, pos, WHITE_SMOKE), :342-344 (ParticleTypes.java:115)
		MCShootParticles(Out, Data, Pos, NextDouble, NextGaussian, TEXT("minecraft:white_smoke"));
		break;
	case 2011: // ParticleUtils.spawnParticleInBlock(pos, data, HAPPY_VILLAGER), :345-347 (ParticleUtils.java:90-95).
	case 2012: // spreadWidth 0.5 (:91); spreadHeight = shape.max(Y) (:93) -> assume full block 1.0; spawnParticles with
		// allowFloating true (:94,:116). Per-i: 3 gaussians (:109-111), x = pos.x + 0 + nextDouble*1.0 (:112-113),
		// y = pos.y + nextDouble*spreadHeight (:114), z (:115). HAPPY_VILLAGER ParticleTypes.java:90.
		MCSpawnParticles(Out, Pos, Data, 0.5, 1.0, true, NextDouble, NextGaussian, TEXT("minecraft:happy_villager"));
		break;
	case 2013: // ParticleUtils.spawnSmashAttackParticles(pos, data), :351-353 (ParticleUtils.java:122-145). center =
		// block center + (0,0.5,0) (:123). DUST_PILLAR block particle (:124, ParticleTypes.java:169-171) -> Extra
		// dust_pillar. Loop1 i < count/3.0F (:126): per-i gaussian order x (:127), z (:129), xd (:130), yd (:131),
		// zd (:132) = g*0.2F; y = center.y (:128). Loop2 i < count/1.5F (:136): x = center.x + 3.5*cos(i) + g/2 (:137),
		// z = center.z + 3.5*sin(i) + g/2 (:139), xd/yd/zd = g*0.05F (:140-142).
		{
			FVector C(Pos.X + 0.5, Pos.Y + 0.5, Pos.Z + 0.5); // :123
			for (int32 i = 0; (double)i < Data / 3.0; i++)
			{
				double X = C.X + NextGaussian() / 2.0; // :127
				double Z = C.Z + NextGaussian() / 2.0; // :129
				double XD = NextGaussian() * 0.2, YD = NextGaussian() * 0.2, ZD = NextGaussian() * 0.2; // :130-132 (0.2F)
				AddParticle(Out, TEXT("minecraft:dust_pillar"), FVector(X, C.Y, Z), FVector(XD, YD, ZD), TEXT("dust_pillar")); // :133
			}
			for (int32 i = 0; (double)i < Data / 1.5; i++)
			{
				double X = C.X + 3.5 * cos((double)i) + NextGaussian() / 2.0; // :137
				double Z = C.Z + 3.5 * sin((double)i) + NextGaussian() / 2.0; // :139
				double XD = NextGaussian() * 0.05, YD = NextGaussian() * 0.05, ZD = NextGaussian() * 0.05; // :140-142 (0.05F)
				AddParticle(Out, TEXT("minecraft:dust_pillar"), FVector(X, C.Y, Z), FVector(XD, YD, ZD), TEXT("dust_pillar")); // :143
			}
		}
		break;
	case 2014: // addDestroyBlockEffect(pos, Block.stateById(data)), :354-356: no sound; the shape-aware terrain
		// particles (air -> nothing) come from MCParticleHooks::LevelEvent case 2014 -> MCParticles::DestroyBlock
		// (ClientLevel.java:1062-1093), which returns true so Run-side particles here would be stripped anyway.
		break;
	case 2015: // ender chest: unpackDifferenceInPosition(pos, data, 16, 8, 16), :357-361 (BlockUtil.java:174-179)
		MCSingleBlockTeleportParticles(Out, Pos, MCUnpackDiff(Pos, Data, 16, 8, 16), NextDouble);
		break;
	case 2016: // shulker: unpack (8, 8, 8), :362-366
		MCSingleBlockTeleportParticles(Out, Pos, MCUnpackDiff(Pos, Data, 8, 8, 8), NextDouble);
		break;
	case 2017: // single block teleport: unpack (127, 127, 127), :367-371
		MCSingleBlockTeleportParticles(Out, Pos, MCUnpackDiff(Pos, Data, 127, 127, 127), NextDouble);
		break;
	case 2018: // enderman teleport, :372-388: bbWidth = ENDERMAN.getWidth() = 0.6F, bbHeight = getHeight() = 2.9F
		// (:373-374, EntityTypes.java:361-365); toPos = unpack(pos, data, 127,127,127) (:375). 128x per-i order:
		// randomDistance (:378), velocityX/Y/Z = (nextFloat-0.5F)*0.2F (:379-381), x = lerp(rd,to.x,pos.x) +
		// (nextDouble-0.5)*bbWidth*2 (:382), y = lerp(...) + nextDouble*bbHeight (:383), z (:384); PORTAL vel
		// (vx,vy,vz) (:385).
		{
			const float BbWidth = 0.6F, BbHeight = 2.9F; // :373-374
			FIntVector To = MCUnpackDiff(Pos, Data, 127, 127, 127); // :375
			for (int32 i = 0; i < 128; i++)
			{
				double RD = NextDouble();                                          // :378
				float VX = ((float)NextDouble() - 0.5F) * 0.2F;                    // :379
				float VY = ((float)NextDouble() - 0.5F) * 0.2F;                    // :380
				float VZ = ((float)NextDouble() - 0.5F) * 0.2F;                    // :381
				double XP = MCLerpD(RD, To.X, Pos.X) + (NextDouble() - 0.5) * BbWidth * 2.0; // :382
				double YP = MCLerpD(RD, To.Y, Pos.Y) + NextDouble() * BbHeight;              // :383
				double ZP = MCLerpD(RD, To.Z, Pos.Z) + (NextDouble() - 0.5) * BbWidth * 2.0; // :384
				AddParticle(Out, TEXT("minecraft:portal"), FVector(XP, YP, ZP), FVector(VX, VY, VZ)); // :385
			}
		}
		break;
	case 2019: // block-damage particles; 2020 = same + mining hit sound (:389-394).
	case 2020: // addBreakingBlockEffects(pos, Direction.values()[clamp(data,0,5)], playSound = type==2020)
		// (:391-393; Math.clamp :392; from3DDataValue not used here, ordinal indexes values() directly).
		// ClientLevel.java:1095-1106: state at pos assumed non-air; the 2020 hit sound (set.volume+1)/8, pitch*0.5
		// (:1143-1160) is already played by MCSoundManager::OnLevelEvent (MCSoundManager.cpp:221-238) -> not emitted
		// here. renderShape != INVISIBLE && shouldSpawnTerrainParticles (:1104) assumed true -> addBreakingParticles
		// (:1108-1141): full-block bounds (0..1) assumed -> xp = px + R*(1-0-0.2) + 0.1 (:1114), yp (:1115), zp (:1116)
		// in x,y,z order, then the face direction overrides yp/zp/xp (:1118-1138); TerrainParticle vel 0,
		// setPower(0.2F).scale(0.6F) (:1140-1141) -> Extra.
		{
			const FMCDirDef& D = GMCDirs[FMath::Clamp(Data, 0, 5)]; // :391-392
			double XP = Pos.X + NextDouble() * 0.8 + 0.1;           // :1114 (shape min 0, max 1 assumed)
			double YP = Pos.Y + NextDouble() * 0.8 + 0.1;           // :1115
			double ZP = Pos.Z + NextDouble() * 0.8 + 0.1;           // :1116
			if (D.SY == -1) YP = Pos.Y - 0.1;                       // DOWN (:1118-1120)
			if (D.SY == 1) YP = Pos.Y + 1.1;                        // UP (:1122-1124)
			if (D.SZ == -1) ZP = Pos.Z - 0.1;                       // NORTH (:1126-1128)
			if (D.SZ == 1) ZP = Pos.Z + 1.1;                        // SOUTH (:1130-1132)
			if (D.SX == -1) XP = Pos.X - 0.1;                       // WEST (:1134-1136)
			if (D.SX == 1) XP = Pos.X + 1.1;                        // EAST (:1138-1140)
			AddParticle(Out, TEXT("minecraft:terrain"), FVector(XP, YP, ZP), FVector::ZeroVector, TEXT("power=0.2,scale=0.6")); // :1140-1141
		}
		break;
	case 3000: // END_GATEWAY_SPAWN: EXPLOSION_EMITTER always visible at block center (:395-396, ParticleTypes.java:59)
		// -> Extra always_visible; then sound vol 10 pitch (1.0F+(A-B)*0.2F)*0.7F (:397-398, SoundEvents.java:439).
		AddParticle(Out, TEXT("minecraft:explosion_emitter"), Center, FVector::ZeroVector, TEXT("always_visible"));
		{
			float A = (float)NextDouble(), B = (float)NextDouble(); // :398 (left to right)
			AddSound(Out, TEXT("minecraft:block.end_gateway.spawn"), 10.0F, (1.0F + (A - B) * 0.2F) * 0.7F, Center);
		}
		break;
	case 3001: // ENDER_DRAGON_GROWL HOSTILE vol 64 pitch 0.8F+R*0.3F, :400-402 (SoundEvents.java:423)
		AddSound(Out, TEXT("minecraft:entity.ender_dragon.growl"), 64.0F, 0.8F + (float)NextDouble() * 0.3F, Center, TEXT("src=hostile"));
		break;
	case 3002: // electric spark: data 0..2 -> spawnParticlesAlongAxis(Axis.VALUES[data], pos, 0.125, ELECTRIC_SPARK,
		// UniformInt(10,19)) (:403-405, ParticleTypes.java:159; Axis.VALUES order X,Y,Z Direction.java:412-414);
		// else spawnParticlesOnBlockFaces(ELECTRIC_SPARK, 3-5) (:407). ParticleUtils.java:45-64: count sampled once
		// (:53); per-i order x (:56), y (:57), z (:58) = center + nextDouble(-1,1)*(stepAxis?0.5:radius), then base
		// speeds nextDouble(-1,1) only on the axis component else 0 (:59-61).
		if (Data >= 0 && Data < 3) // Axis.VALUES.length = 3 (:404)
		{
			FVector C = MCCenter(Pos); // :48
			bool bStepX = Data == 0, bStepY = Data == 1, bStepZ = Data == 2; // :49-51
			int32 Count = MCSampleUniform(10, 19, NextDouble); // :53 + UniformInt.of(10,19) (:405)
			for (int32 i = 0; i < Count; i++)
			{
				double XP = C.X + MCNextD(NextDouble, -1.0, 1.0) * (bStepX ? 0.5 : 0.125); // :56
				double YP = C.Y + MCNextD(NextDouble, -1.0, 1.0) * (bStepY ? 0.5 : 0.125); // :57
				double ZP = C.Z + MCNextD(NextDouble, -1.0, 1.0) * (bStepZ ? 0.5 : 0.125); // :58
				double XSpd = bStepX ? MCNextD(NextDouble, -1.0, 1.0) : 0.0; // :59
				double YSpd = bStepY ? MCNextD(NextDouble, -1.0, 1.0) : 0.0; // :60
				double ZSpd = bStepZ ? MCNextD(NextDouble, -1.0, 1.0) : 0.0; // :61
				AddParticle(Out, TEXT("minecraft:electric_spark"), FVector(XP, YP, ZP), FVector(XSpd, YSpd, ZSpd)); // :62
			}
		}
		else
			MCSpawnOnFacesAll(Out, TEXT("minecraft:electric_spark"), nullptr, Pos, 3, 5, NextDouble); // :407
		break;
	case 3003: // WAX_ON on all faces, 3-5 per face, :410-412 (ParticleTypes.java:157)
		MCSpawnOnFacesAll(Out, TEXT("minecraft:wax_on"), nullptr, Pos, 3, 5, NextDouble);
		break;
	case 3004: // WAX_OFF on all faces, 3-5 per face, :413-415 (ParticleTypes.java:158)
		MCSpawnOnFacesAll(Out, TEXT("minecraft:wax_off"), nullptr, Pos, 3, 5, NextDouble);
		break;
	case 3005: // SCRAPE on all faces, 3-5 per face, :416-418 (ParticleTypes.java:160)
		MCSpawnOnFacesAll(Out, TEXT("minecraft:scrape"), nullptr, Pos, 3, 5, NextDouble);
		break;
	case 3006: // sculk charge, :419-472. count = data >> 6 (:420). count > 0 (:421): optional charge sound if
		// nextFloat < 0.3F + count*0.1F (:422), volume = 0.15F + 0.02F*count*count*R, pitch = 0.4F + 0.3F*count*R
		// (:423-425, SoundEvents.java:976); particleData = data & 63 as byte (:428); repetition = UniformInt(0,count)
		// sampled per face (:429, ParticleUtils.java:34); per-particle speed supplier = 3x nextDouble(-0.005,0.005)
		// (:430-433). particleData == 0 (:434): all 6 faces, rotation DOWN?PI:0 (:436), factor axis==Y?0.65:0.57
		// (:437-440); else MultifaceBlock.unpack bits in Direction.values() order (MultifaceBlock.java:79-89),
		// rotation UP?PI:0 (:444), factor 0.35 (:445-446). SculkChargeParticleOptions(rotation) (:439,:446,
		// ParticleTypes.java:83-84) -> Extra rot. count <= 0 (:449): charge sound 1,1 (:450); isSolid =
		// isCollisionShapeFullBlock of the world block at pos (:451) -> 40/20 particles, spread 0.45F/0.25F (:452-453); per-i order
		// vx (:457), vy (:458), vz (:459) = 2.0F*R-1.0F, pos = center + v*spread (:463-465), SCULK_CHARGE_POP vel
		// v*0.07F (:466-468, ParticleTypes.java:86).
		{
			int32 Count = Data >> 6; // :420
			if (Count > 0)
			{
				if ((float)NextDouble() < 0.3F + Count * 0.1F) // :422
				{
					float Volume = 0.15F + 0.02F * Count * Count * (float)NextDouble(); // :423
					float Pitch = 0.4F + 0.3F * Count * (float)NextDouble();             // :424
					AddSound(Out, TEXT("minecraft:block.sculk.charge"), Volume, Pitch, Center); // :425
				}
				int32 ParticleData = Data & 63; // (byte)(data & 63), :428
				if (ParticleData == 0) // :434
				{
					for (int32 Dir = 0; Dir < 6; Dir++) // Direction.values() order, :435
					{
						float Rotation = Dir == 0 ? (float)PI : 0.0F;          // DOWN ? PI : 0, :436
						double Factor = GMCDirs[Dir].Axis == 1 ? 0.65 : 0.57;  // axis Y ? 0.65 : 0.57, :437
						FString Extra = FString::Printf(TEXT("rot=%.4f"), Rotation); // SculkChargeParticleOptions, :439
						MCSpawnOnFace(Out, TEXT("minecraft:sculk_charge"), *Extra, Pos, Dir, 0, Count, Factor, -0.005, 0.005, NextDouble); // :438-440
					}
				}
				else // :442: MultifaceBlock.unpack(particleData), MultifaceBlock.java:79-89 (EnumSet iterates in
					 // Direction.values() order); faces with bit (1<<ordinal) set
				{
					for (int32 Dir = 0; Dir < 6; Dir++)
						if ((ParticleData & (1 << Dir)) > 0)
						{
							float Rotation = Dir == 1 ? (float)PI : 0.0F; // UP ? PI : 0, :444
							FString Extra = FString::Printf(TEXT("rot=%.4f"), Rotation); // :446
							MCSpawnOnFace(Out, TEXT("minecraft:sculk_charge"), *Extra, Pos, Dir, 0, Count, 0.35, -0.005, 0.005, NextDouble); // :445-446
						}
				}
			}
			else
			{
				AddSound(Out, TEXT("minecraft:block.sculk.charge"), 1.0F, 1.0F, Center); // :450
				// :451: the world block state at pos, isCollisionShapeFullBlock -> MCSculkIsFullBlock of its
				// collision shape; no connection / physics not loaded -> fall back to the old full-block guess.
				bool bSolid = true;
				if (UMCConnection* CN = MCSound_Connection())
				{
					const FMCPhysicsData& PD = FMCPhysicsData::Get();
					if (PD.IsLoaded())
						bSolid = MCSculkIsFullBlock(PD.Shape(PD.State(CN->GetBlockStateAt(Pos.X, Pos.Y, Pos.Z)).Collision));
				}
				const int32 ParticleCount = bSolid ? 40 : 20;     // particleCount, :452
				const float Spread = bSolid ? 0.45F : 0.25F;      // spread, :453 (speed 0.07F, :454)
				for (int32 i = 0; i < ParticleCount; i++)
				{
					float VX = 2.0F * (float)NextDouble() - 1.0F; // :457
					float VY = 2.0F * (float)NextDouble() - 1.0F; // :458
					float VZ = 2.0F * (float)NextDouble() - 1.0F; // :459
					AddParticle(Out, TEXT("minecraft:sculk_charge_pop"),
						FVector(Pos.X + 0.5 + VX * Spread, Pos.Y + 0.5 + VY * Spread, Pos.Z + 0.5 + VZ * Spread), // :463-465
						FVector(VX * 0.07F, VY * 0.07F, VZ * 0.07F)); // :466-468
				}
			}
		}
		break;
	case 3007: // sculk shrieker, :473-493: 10 SHRIEK particles with delay i*5 (ShriekParticleOption(i*5), :475,
		// ParticleTypes.java:161-162) at (pos.x+0.5, pos.y+TOP_Y, pos.z+0.5); TOP_Y = SHAPE_COLLISION.max(Y) = 8/16
		// = 0.5 (SculkShriekerBlock.java:36-37), always. Waterlogged (:478-479, getValueOrElse default false):
		// waterlogged -> no sound; else SCULK_SHRIEKER_SHRIEK vol 2.0 pitch 0.6F+R*0.4F at (pos.x+0.5, pos.y+0.5,
		// pos.z+0.5) (:481-491, SoundEvents.java:980), the pitch random drawn inside the gate only (:489).
		{
			for (int32 i = 0; i < 10; i++)
			{
				FString Extra = FString::Printf(TEXT("delay=%d"), i * 5); // ShriekParticleOption(i*5), :475
				AddParticle(Out, TEXT("minecraft:shriek"), FVector(Pos.X + 0.5, Pos.Y + 0.5, Pos.Z + 0.5), FVector::ZeroVector, *Extra);
			}
			bool bWaterlogged = false; // getBlockState(pos), :478; no connection -> not waterlogged
			if (UMCConnection* CN = MCSound_Connection())
			{
				const FMCBlockState* S = GMCBlockRegistry.GetState(CN->GetBlockStateAt(Pos.X, Pos.Y, Pos.Z));
				const FString* V = S ? S->Props.Find(TEXT("waterlogged")) : nullptr;
				bWaterlogged = V && *V == TEXT("true"); // missing prop = false (getValueOrElse default, :479)
			}
			if (!bWaterlogged)
				AddSound(Out, TEXT("minecraft:block.sculk_shrieker.shriek"), 2.0F, 0.6F + (float)NextDouble() * 0.4F, Center); // :481-491
		}
		break;
	case 3008: // brush: Block.stateById(data) (:495); BrushableBlock -> brushCompletedSound PLAYERS vol 1 pitch 1
		// (:496-498). Only suspicious_sand / suspicious_gravel are BrushableBlock (Blocks.java:361-363,381-383);
		// sounds item.brush.brushing.sand / item.brush.brushing.gravel (SoundEvents.java:184-185). Then
		// addDestroyBlockEffect(pos, Block.stateById(data)) (:500): shape-aware terrain particles (air -> nothing)
		// come from MCParticleHooks::LevelEvent case 3008 -> MCParticles::DestroyBlock (ClientLevel.java:1062-1093).
		{
			const char* StateName = MCSoundMap_StateName((uint32_t)Data); // Block.stateById(data) name (:495)
			if (std::strcmp(StateName, "suspicious_sand") == 0)
				AddSound(Out, TEXT("minecraft:item.brush.brushing.sand"), 1.0F, 1.0F, Center, TEXT("src=players"));
			else if (std::strcmp(StateName, "suspicious_gravel") == 0)
				AddSound(Out, TEXT("minecraft:item.brush.brushing.gravel"), 1.0F, 1.0F, Center, TEXT("src=players"));
		}
		break;
	case 3009: // EGG_CRACK on all faces, 3-6 per face, :502-504 (ParticleTypes.java:164)
		MCSpawnOnFacesAll(Out, TEXT("minecraft:egg_crack"), nullptr, Pos, 3, 6, NextDouble);
		break;
	case 3011: // trial spawner mob spawn: addSpawnParticles with FlameParticle.decode(data), no sound, :505-507
		MCAddSpawnParticles(Out, Pos, NextDouble, MCFlameName(Data));
		break;
	case 3012: // TRIAL_SPAWNER_SPAWN_MOB sound vol 1 vary pitch (:508-510, SoundEvents.java:564), then spawn particles
		// (:511).
		AddSound(Out, TEXT("minecraft:block.trial_spawner.spawn_mob"), 1.0F, MCVaryPitch(NextDouble), Center);
		MCAddSpawnParticles(Out, Pos, NextDouble, MCFlameName(Data));
		break;
	case 3013: // TRIAL_SPAWNER_DETECT_PLAYER sound (:513-515, SoundEvents.java:568), then detect particles with data
		// (:516, ParticleTypes.java:166).
		AddSound(Out, TEXT("minecraft:block.trial_spawner.detect_player"), 1.0F, MCVaryPitch(NextDouble), Center);
		MCAddDetectPlayerParticles(Out, Pos, Data, NextDouble, TEXT("minecraft:trial_spawner_detection"));
		break;
	case 3014: // TRIAL_SPAWNER_EJECT_ITEM sound (:518-520, SoundEvents.java:574), then eject particles (:521).
		AddSound(Out, TEXT("minecraft:block.trial_spawner.eject_item"), 1.0F, MCVaryPitch(NextDouble), Center);
		MCAddEjectItemParticles(Out, Pos, NextDouble, NextGaussian);
		break;
	case 3015: // vault activate: requires a VaultBlockEntity at pos (:523-524) -> assume present. flameParticle =
		// data==0 ? SMALL_FLAME : SOUL_FIRE_FLAME (:526, ParticleTypes.java:149,87). emitActivationParticles
		// (VaultBlockEntity.java:121-132): the emitConnectionParticlesForNearbyPlayers burst (:124, :168-182) is
		// emitted first by MCParticleHooks::LevelEvent case 3015 (before Run, same MCSound_Random order); here
		// 20x particlePos = pos lower corner + (nextDouble(0.1,0.9), nextDouble(0.25,0.75),
		// nextDouble(0.1,0.9)) (:126-129, randomPosInsideCage :205-207); SMOKE (:127-128) + flame (:129) vel 0.
		// Then VAULT_ACTIVATE sound vol 1 vary pitch (:528, SoundEvents.java:1141) AFTER the particles.
		{
			const TCHAR* Flame = Data == 0 ? TEXT("minecraft:small_flame") : TEXT("minecraft:soul_fire_flame"); // :526
			for (int32 i = 0; i < 20; i++)
			{
				double XP = Pos.X + MCNextD(NextDouble, 0.1, 0.9);   // :126 + :206
				double YP = Pos.Y + MCNextD(NextDouble, 0.25, 0.75); // :206 (y range differs)
				double ZP = Pos.Z + MCNextD(NextDouble, 0.1, 0.9);   // :207
				FVector P(XP, YP, ZP);
				AddParticle(Out, TEXT("minecraft:smoke"), P, FVector::ZeroVector); // :127-128
				AddParticle(Out, Flame, P, FVector::ZeroVector);                   // :129
			}
			AddSound(Out, TEXT("minecraft:block.vault.activate"), 1.0F, MCVaryPitch(NextDouble), Center); // :528
		}
		break;
	case 3016: // vault deactivate: emitDeactivationParticles (VaultBlockEntity.java:134-142): 20x particlePos = lower
		// corner + nextDouble(0.4,0.6) per axis (:135, randomPosCenterOfCage :201-203), dir = 3 gaussians*0.02 (:135),
		// flame particle at pos vel dir (:136-137). flameParticle = data==0 ? SMALL_FLAME : SOUL_FIRE_FLAME (:532).
		// Then VAULT_DEACTIVATE sound vol 1 vary pitch (:533, SoundEvents.java:1144).
		{
			const TCHAR* Flame = Data == 0 ? TEXT("minecraft:small_flame") : TEXT("minecraft:soul_fire_flame"); // :532
			for (int32 i = 0; i < 20; i++)
			{
				double XP = Pos.X + MCNextD(NextDouble, 0.4, 0.6); // :135 + :202
				double YP = Pos.Y + MCNextD(NextDouble, 0.4, 0.6); // :202
				double ZP = Pos.Z + MCNextD(NextDouble, 0.4, 0.6); // :203
				double XA = NextGaussian() * 0.02, YA = NextGaussian() * 0.02, ZA = NextGaussian() * 0.02; // :135
				AddParticle(Out, Flame, FVector(XP, YP, ZP), FVector(XA, YA, ZA)); // :136-137
			}
			AddSound(Out, TEXT("minecraft:block.vault.deactivate"), 1.0F, MCVaryPitch(NextDouble), Center); // :533
		}
		break;
	case 3017: // trial spawner eject item particles only, no sound, :535-537
		MCAddEjectItemParticles(Out, Pos, NextDouble, NextGaussian);
		break;
	case 3018: // cobweb dissolve: 10 POOF particles, per-i order vx,vy,vz gaussians*0.02 (:540-542), then x (:546),
		// y (:547), z (:548) = pos + nextDouble, vel (vx,vy,vz) (:543-552, ParticleTypes.java:111). Then COBWEB
		// place sound "block.cobweb.place" (BlockSoundCollection.createIds -> "block."+name+".place",
		// BlockSoundCollection.java:17-25, BlockSoundSets.java:128, SoundEvents.java:1474) vol 1 vary pitch (:555-563)
		// AFTER the particles.
		{
			for (int32 i = 0; i < 10; i++)
			{
				double XVel = NextGaussian() * 0.02, YVel = NextGaussian() * 0.02, ZVel = NextGaussian() * 0.02; // :540-542
				double XP = Pos.X + NextDouble(), YP = Pos.Y + NextDouble(), ZP = Pos.Z + NextDouble(); // :546-548
				AddParticle(Out, TEXT("minecraft:poof"), FVector(XP, YP, ZP), FVector(XVel, YVel, ZVel)); // :543-552
			}
			AddSound(Out, TEXT("minecraft:block.cobweb.place"), 1.0F, MCVaryPitch(NextDouble), Center); // :555-563
		}
		break;
	case 3019: // ominous variant: TRIAL_SPAWNER_DETECT_PLAYER sound (:565-567, SoundEvents.java:568), then detect
		// particles with data, ominous name (:568, ParticleTypes.java:167).
		AddSound(Out, TEXT("minecraft:block.trial_spawner.detect_player"), 1.0F, MCVaryPitch(NextDouble), Center);
		MCAddDetectPlayerParticles(Out, Pos, Data, NextDouble, TEXT("minecraft:trial_spawner_detection_ominous"));
		break;
	case 3020: // ominous trial spawner activate: TRIAL_SPAWNER_OMINOUS_ACTIVATE sound vol data==0?0.3F:1.0F vary pitch
		// (:570-579, SoundEvents.java:569); then detect particles with data 0 (:580, ominous name); then
		// addBecomeOminousParticles (:581).
		AddSound(Out, TEXT("minecraft:block.trial_spawner.ominous_activate"), Data == 0 ? 0.3F : 1.0F, MCVaryPitch(NextDouble), Center);
		MCAddDetectPlayerParticles(Out, Pos, 0, NextDouble, TEXT("minecraft:trial_spawner_detection_ominous")); // :580 passes 0
		MCAddBecomeOminousParticles(Out, Pos, NextDouble, NextGaussian); // :581
		break;
	case 3021: // TRIAL_SPAWNER_SPAWN_ITEM sound vol 1 vary pitch (:583-585, SoundEvents.java:566), then spawn particles
		// with FlameParticle.decode(data) (:586).
		AddSound(Out, TEXT("minecraft:block.trial_spawner.spawn_item"), 1.0F, MCVaryPitch(NextDouble), Center);
		MCAddSpawnParticles(Out, Pos, NextDouble, MCFlameName(Data));
		break;
	default:
		break; // no other cases exist in the switch (LevelEventHandler.java:89-587)
	}
}

void MCLevelEvent_GlobalRun(int32 Type, const FIntVector& Pos, TArray<FMCLevelAction>& Out)
{
	// globalLevelEvent only has 1023/1028/1038 (LevelEventHandler.java:67-85); the data parameter is unused (:67).
	// Vanilla places the sound at camera.position + normalize(blockCenter - camera.position)*2.0 (:72-75); the camera
	// is not in the signature, so Pos = event block center and the consumer offsets it 2.0 from the camera toward Pos.
	// All three are SoundSource.HOSTILE (:77,:79,:81).
	FVector Center = MCCenter(Pos); // Vec3.atCenterOf(pos), :74
	FMCLevelAction A; A.Pos = Center; A.Pitch = 1.0F; A.Kind = FMCLevelAction::EKind::GlobalSound; A.Extra = TEXT("src=hostile");
	switch (Type)
	{
	case 1023: // WITHER_SPAWN vol 1.0 (:76-77, SoundEvents.java:1232)
		A.Name = TEXT("minecraft:entity.wither.spawn"); A.Volume = 1.0F;
		Out.Add(A);
		break;
	case 1038: // END_PORTAL_SPAWN vol 1.0 (:78-79, SoundEvents.java:441)
		A.Name = TEXT("minecraft:block.end_portal.spawn"); A.Volume = 1.0F;
		Out.Add(A);
		break;
	case 1028: // ENDER_DRAGON_DEATH vol 5.0 (:80-81, SoundEvents.java:420)
		A.Name = TEXT("minecraft:entity.ender_dragon.death"); A.Volume = 5.0F;
		Out.Add(A);
		break;
	default:
		break;
	}
}