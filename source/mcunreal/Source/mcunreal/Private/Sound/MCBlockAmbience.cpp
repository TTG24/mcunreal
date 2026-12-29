// The sounds of every Block.animateTick / Fluid.animateTick override, on the positions ClientLevel.animateTick picks.
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Render/MCWeather.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCParticles.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
	enum EKind : uint8 { K_None, K_Fire, K_Portal, K_Furnace, K_Smoker, K_Blast, K_Campfire, K_Candle, K_Anchor, K_Bubble, K_Heart, K_DriedGhast, K_OpenBlossom, K_Firefly, K_HangingMoss, K_Sulfur, K_Sand, K_DryGrass, K_DeadBush, K_Ice, K_IceCrystal, K_Poplar, K_Water, K_Lava };
	struct FKinds // kind per state id, worked out once from names and properties
	{
		TArray<uint8> K, Arg;
		FKinds()
		{
			const TArray<FMCBlockState>& S = GMCBlockRegistry.States; K.SetNumZeroed(S.Num()); Arg.SetNumZeroed(S.Num());
			for (int32 i = 0; i < S.Num(); ++i)
			{
				const FString& N = S[i].Name; auto Is = [&](const TCHAR* Key, const TCHAR* V) { const FString* P = S[i].Props.Find(Key); return P && *P == V; };
				const bool bLit = Is(TEXT("lit"), TEXT("true")); uint8 X = K_None;
				if (N == TEXT("fire") || N == TEXT("soul_fire")) X = K_Fire;
				else if (N == TEXT("nether_portal")) X = K_Portal;
				else if (N == TEXT("furnace")) X = bLit ? K_Furnace : K_None;
				else if (N == TEXT("smoker")) X = bLit ? K_Smoker : K_None;
				else if (N == TEXT("blast_furnace")) X = bLit ? K_Blast : K_None;
				else if (N == TEXT("campfire") || N == TEXT("soul_campfire")) X = bLit ? K_Campfire : K_None;
				else if (N.EndsWith(TEXT("candle")) || N.EndsWith(TEXT("candle_cake"))) { X = bLit ? K_Candle : K_None; const FString* C = S[i].Props.Find(TEXT("candles")); Arg[i] = C ? (uint8)FCString::Atoi(**C) : 1; }
				else if (N == TEXT("respawn_anchor")) X = Is(TEXT("charges"), TEXT("0")) ? K_None : K_Anchor;
				else if (N == TEXT("bubble_column")) { X = K_Bubble; Arg[i] = Is(TEXT("drag"), TEXT("true")); }
				else if (N == TEXT("creaking_heart")) X = Is(TEXT("creaking_heart_state"), TEXT("uprooted")) ? K_None : K_Heart;
				else if (N == TEXT("dried_ghast")) { X = K_DriedGhast; Arg[i] = Is(TEXT("waterlogged"), TEXT("true")); }
				else if (N == TEXT("open_eyeblossom")) X = K_OpenBlossom;
				else if (N == TEXT("firefly_bush")) X = K_Firefly;
				else if (N == TEXT("pale_hanging_moss")) X = K_HangingMoss;
				else if (N == TEXT("potent_sulfur")) X = Is(TEXT("potent_sulfur_state"), TEXT("dry")) ? K_None : K_Sulfur;
				else if (N == TEXT("sand") || N == TEXT("red_sand")) X = K_Sand;
				else if (N == TEXT("short_dry_grass") || N == TEXT("tall_dry_grass")) X = K_DryGrass;
				else if (N == TEXT("dead_bush")) X = K_DeadBush;
				else if (N == TEXT("ice")) X = K_Ice;
				else if (N == TEXT("ice_crystal")) X = K_IceCrystal;
				else if (N.EndsWith(TEXT("_poplar_leaves"))) X = K_Poplar;
				K[i] = X;
			}
		}
	};
	const FString& NameOf(uint32 Id) { static const FString None; const FMCBlockState* S = GMCBlockRegistry.GetState(Id); return S ? S->Name : None; }
	bool DryGround(const FString& N) { return N == TEXT("sand") || N == TEXT("red_sand") || N == TEXT("terracotta") || (N.EndsWith(TEXT("_terracotta")) && !N.EndsWith(TEXT("glazed_terracotta"))); } // #triggers_ambient_desert_dry_vegetation_block_sounds
}

void MCBlockAmbience::Tick(UMCConnection& C, UMCWorldManager* WM, FMCWeaRandom& R)
{
	if (GMCBlockRegistry.States.Num() == 0) return;
	static const FKinds Kinds;
	const FMCPhysicsData& Phys = FMCPhysicsData::Get(); const int32 MaxY = FMCEnvironment::Get().MinY() + FMCEnvironment::Get().Height();
	auto At = [&](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); };
	auto Air = [&](uint32 S) { return Phys.State(S).Has(MCPHYS_AIR); };
	const EMCSoundSource Blocks = EMCSoundSource::Blocks, Ambient = EMCSoundSource::Ambient;
	const bool bFireflies = FMCEnvironment::Get().Float(TEXT("minecraft:audio/firefly_bush_sounds")) != 0.0f, bCreaking = FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/creaking_active")) != 0.0f; // from the timelines of the dimension
	const int32 PX = FMath::FloorToInt32(GMCPlayer.Pos.X), PY = FMath::FloorToInt32(GMCPlayer.Pos.Y), PZ = FMath::FloorToInt32(GMCPlayer.Pos.Z);

	for (int32 I = 0; I < 1334; ++I)
	{
		const int32 Range = (I & 1) ? 32 : 16;
		auto Off = [&] { const int32 A = R.NextIntBound(Range); return A - R.NextIntBound(Range); };
		const int32 X = PX + Off(), Y = PY + Off(), Z = PZ + Off();
		const uint32 S = At(X, Y, Z); MCAmbientParticles::Animate(C, WM, R, X, Y, Z, S); if (S == 0) continue;
		const FVector Corner(X, Y, Z), Mid(X + 0.5, Y + 0.5, Z + 0.5); const uint8 Arg = Kinds.Arg.IsValidIndex((int32)S) ? Kinds.Arg[S] : 0;
		auto Out = [&](const TCHAR* E, EMCSoundSource Src, const FVector& P, float V = 1.0f, float Pitch = 1.0f) { MCSoundManager::Play(E, Src, P, V, Pitch); };
		auto V1 = [&] { return 1.0f + R.NextFloat(); };
		switch (Kinds.K.IsValidIndex((int32)S) ? Kinds.K[S] : (uint8)K_None)
		{
		case K_Fire: if (R.NextIntBound(24) == 0) { const float V = V1(); Out(TEXT("block.fire.ambient"), Blocks, Mid, V, R.NextFloat() * 0.7f + 0.3f); } break;
		case K_Portal: if (R.NextIntBound(100) == 0) Out(TEXT("block.portal.ambient"), Blocks, Mid, 0.5f, R.NextFloat() * 0.4f + 0.8f); break;
		case K_Furnace: if (R.NextDouble() < 0.1) Out(TEXT("block.furnace.fire_crackle"), Blocks, FVector(X + 0.5, Y, Z + 0.5)); break;
		case K_Smoker: if (R.NextDouble() < 0.1) Out(TEXT("block.smoker.smoke"), Blocks, FVector(X + 0.5, Y, Z + 0.5)); break;
		case K_Blast: if (R.NextDouble() < 0.1) Out(TEXT("block.blastfurnace.fire_crackle"), Blocks, FVector(X + 0.5, Y, Z + 0.5)); break;
		case K_Campfire: if (R.NextIntBound(10) == 0) { const float V = 0.5f + R.NextFloat(); Out(TEXT("block.campfire.crackle"), Blocks, Mid, V, R.NextFloat() * 0.7f + 0.6f); } break;
		case K_Candle:
			{
				// AbstractCandleBlock.addParticlesAndSound :58-69 per candle offset; the smoke/flame particles are already drawn per candle in MCAmbientParticles.cpp:140-144.
				const bool bCake = NameOf(S).EndsWith(TEXT("candle_cake"));
				const int32 N = bCake ? 1 : FMath::Clamp((int32)Arg, 1, 4); // candle cake: one offset (CandleCakeBlock.java:37), candles clamped 1..4 (CandleBlock.java:36-37)
				static const FVector COff[4][4] = { { { 8, 8, 8 } }, { { 6, 7, 8 }, { 10, 8, 7 } }, { { 8, 5, 10 }, { 6, 7, 8 }, { 9, 8, 7 } }, { { 7, 5, 9 }, { 10, 7, 9 }, { 6, 7, 6 }, { 9, 8, 6 } } }; // CandleBlock.java:46-57 scale 0.0625
				for (int32 Ki = 0; Ki < N; ++Ki)
				{
					const FVector P = Corner + (bCake ? FVector(8, 16, 8) : COff[N - 1][Ki]) * 0.0625; // :54 particlePos.add(pos)
					if (R.NextFloat() < 0.17f) Out(TEXT("block.candle.ambient"), Blocks, P + FVector(0.5, 0.5, 0.5), V1(), R.NextFloat() * 0.7f + 0.3f); // :62-65 chance < 0.17, volume 1+rand, pitch rand*0.7+0.3
				}
			}
			break;
		case K_Anchor: if (R.NextIntBound(100) == 0) Out(TEXT("block.respawn_anchor.ambient"), Blocks, Mid); break;
		case K_Bubble: if (R.NextIntBound(200) == 0) { const float V = 0.2f + R.NextFloat() * 0.2f; Out(Arg ? TEXT("block.bubble_column.whirlpool_ambient") : TEXT("block.bubble_column.upwards_ambient"), Blocks, Corner, V, 0.9f + R.NextFloat() * 0.15f); } break;
		case K_Heart:
			if (bCreaking && R.NextIntBound(16) == 0)
			{
				static const FIntVector D[] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; bool bAll = true;
				for (const FIntVector& O : D) { const FString& N = NameOf(At(X + O.X, Y + O.Y, Z + O.Z)); if (!N.EndsWith(TEXT("pale_oak_log")) && !N.EndsWith(TEXT("pale_oak_wood"))) { bAll = false; break; } }
				if (bAll) Out(TEXT("block.creaking_heart.idle"), Blocks, Corner);
			}
			break;
		case K_DriedGhast:
			if (R.NextIntBound(40) == 0) { const FString& N = NameOf(At(X, Y - 1, Z)); if (Arg) Out(TEXT("block.dried_ghast.ambient_water"), Blocks, Mid); else if (N == TEXT("soul_sand") || N == TEXT("soul_soil")) Out(TEXT("block.dried_ghast.ambient"), Blocks, Mid); }
			break;
		case K_OpenBlossom: if (R.NextIntBound(700) == 0 && NameOf(At(X, Y - 1, Z)) == TEXT("pale_moss_block")) Out(TEXT("block.eyeblossom.idle"), Ambient, Corner); break;
		case K_Firefly: if (R.NextIntBound(30) == 0 && bFireflies && WM && WM->GetMotionHeight(X, Z) <= Y) Out(TEXT("block.firefly_bush.idle"), Ambient, Mid); break;
		case K_HangingMoss: if (R.NextIntBound(500) == 0) { const FString& N = NameOf(At(X, Y + 1, Z)); if (N.Contains(TEXT("pale_oak_log")) || N.Contains(TEXT("pale_oak_wood")) || N == TEXT("pale_oak_leaves")) Out(TEXT("block.pale_hanging_moss.idle"), Ambient, Corner); } break;
		case K_Sulfur: if (R.NextIntBound(10) == 0) { const FMCPhysState& P = Phys.State(At(X, Y + 1, Z)); if (P.Fluid == 1 && P.Amount == 8 && !P.Falling) Out(TEXT("block.potent_sulfur.noxious_gas"), Ambient, Corner); } break;
		case K_Sand:
			if (At(X, Y + 1, Z) == 0 && R.NextIntBound(2100) == 0) // AmbientDesertBlockSoundsPlayer: open desert on at least three sides
			{
				auto Sand = [&](uint32 Id) { const FString& N = NameOf(Id); return N == TEXT("sand") || N == TEXT("red_sand"); };
				auto Column = [&](int32 CX, int32 CZ)
				{
					int32 Top = MaxY - 1; while (Top > FMCEnvironment::Get().MinY() && At(CX, Top, CZ) == 0) --Top;
					if (FMath::Abs(Top - Y) > 5) { for (int32 K = 0; K < 10; ++K) if (At(CX, Y + 6 - K, CZ) == 0 && Sand(At(CX, Y + 5 - K, CZ))) return true; return false; }
					return At(CX, Top + 1, CZ) == 0 && Sand(At(CX, Top, CZ));
				};
				if ((int32)Column(X, Z - 8) + (int32)Column(X + 8, Z) + (int32)Column(X, Z + 8) + (int32)Column(X - 8, Z) >= 3) Out(TEXT("block.sand.idle"), Ambient, Corner);
			}
			break;
		case K_DryGrass: if (R.NextIntBound(200) == 0 && DryGround(NameOf(At(X, Y - 1, Z))) && DryGround(NameOf(At(X, Y - 2, Z)))) Out(TEXT("block.dry_grass.ambient"), Ambient, GMCPlayer.Pos); break; // playPlayerSound
		case K_DeadBush:
			if (R.NextIntBound(130) == 0)
			{
				const FString& N = NameOf(At(X, Y - 1, Z)); if ((N == TEXT("red_sand") || N == TEXT("terracotta") || (N.EndsWith(TEXT("_terracotta")) && !N.EndsWith(TEXT("glazed_terracotta")))) && R.NextIntBound(3) != 0) break;
				if (DryGround(N) && DryGround(NameOf(At(X, Y - 2, Z)))) Out(TEXT("block.deadbush.idle"), Ambient, Corner);
			}
			break;
		case K_Ice:
			if (R.NextIntBound(10000) == 0 && Phys.State(At(X, Y - 1, Z)).Special == MCSP_WATER_BLOCK && Air(At(X, Y + 1, Z)))
			{
				bool bAll = true; for (int32 D = 1; D <= 8 && bAll; ++D) bAll = NameOf(At(X, Y, Z - D)) == TEXT("ice") && NameOf(At(X + D, Y, Z)) == TEXT("ice") && NameOf(At(X, Y, Z + D)) == TEXT("ice") && NameOf(At(X - D, Y, Z)) == TEXT("ice");
				if (bAll) Out(TEXT("block.ice.ambient"), Ambient, Corner);
			}
			break;
		case K_IceCrystal: if (R.NextIntBound(250) == 0 && NameOf(At(X, Y - 1, Z)) == TEXT("packed_ice")) Out(TEXT("block.ice_crystal.ambient"), Ambient, Corner); break;
		case K_Poplar:
			if (R.NextIntBound(300) == 0)
			{
				static const FIntVector D[] = { { 0, 0, -1 }, { 1, 0, 0 }, { 0, 0, 1 }, { -1, 0, 0 } }; int32 Logs = 0, Leaves = 0;
				for (const FIntVector& O : D) { const FString& N = NameOf(At(X + O.X, Y, Z + O.Z)); if (N.EndsWith(TEXT("_log")) && !N.StartsWith(TEXT("stripped_"))) ++Logs; if (N == NameOf(S)) ++Leaves; if (Logs == 1 && Leaves == 3) { Out(TEXT("block.poplar_leaves.ambient"), Ambient, Corner); break; } }
			}
			break;
		default: break;
		}
		const FMCPhysState& F = Phys.State(S);
		if (F.Fluid == 1 && F.Amount != 8 && !F.Falling) { if (R.NextIntBound(64) == 0) { const float V = R.NextFloat() * 0.25f + 0.75f; Out(TEXT("block.water.ambient"), Ambient, Mid, V, R.NextFloat() + 0.5f); } } // WaterFluid
		else if (F.Fluid == 2 && Air(At(X, Y + 1, Z))) // LavaFluid
		{
			if (R.NextIntBound(100) == 0) { const double A = R.NextDouble(), B = R.NextDouble(); const float V = 0.2f + R.NextFloat() * 0.2f; Out(TEXT("block.lava.pop"), Ambient, FVector(X + A, Y + 1.0, Z + B), V, 0.9f + R.NextFloat() * 0.15f); static const mcp::ParticleOptions Lava(TEXT("lava")); MCParticles::Add(Lava, FVector(X + A, Y + 1.0, Z + B)); }
			if (R.NextIntBound(200) == 0) { const float V = 0.2f + R.NextFloat() * 0.2f; Out(TEXT("block.lava.ambient"), Ambient, Corner, V, 0.9f + R.NextFloat() * 0.15f); }
		}
	}
}
