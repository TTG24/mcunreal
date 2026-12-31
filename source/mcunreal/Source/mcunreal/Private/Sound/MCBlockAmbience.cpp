// MCBlockAmbience.cpp: the sounds that blocks make by themselves. Many times in every tick a place near the player is picked by chance; what lies there may be heard, and shows its smoke or drops.
#include "Sound/MCSoundLoops.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundManager.h"
#include "Util/MCDice.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlock.h"
#include "World/MCEnvironment.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

using namespace MCBlk;

namespace
{
enum EFrom : uint8 { Corner, Middle, Floor, Ear }; // Ear: right where the player is
struct FPlace { UMCConnection& C; UMCWorldManager* WM; FMCDice& Dice; const FIntVector P; const FB B; FB At(int32 X, int32 Y, int32 Z) const { return { C.GetBlockStateAt(P.X + X, P.Y + Y, P.Z + Z) }; } FB To(int32 D) const { return At(Step[D].X, Step[D].Y, Step[D].Z); } };
struct FSpan { float Low, High; float Pick(FMCDice& R) const { return Low == High ? Low : FMath::Lerp(Low, High, R.Unit()); } };
struct FSounds { const TCHAR* Names; bool (*State)(FB); int32 OneIn; const TCHAR* Event; EMCSoundSource Group; EFrom From; FSpan Loud, High; bool (*Here)(const FPlace&); }; // State: which states of the block; Here: what must be around it

bool Lit(FB B) { return B.On(TEXT("lit")); }
bool Sand(FB B) { return B.Is(TEXT("sand")) || B.Is(TEXT("red_sand")); } bool Clay(FB B) { const FString& N = B.Name(); return N.EndsWith(TEXT("terracotta")) && !N.EndsWith(TEXT("glazed_terracotta")); } bool Dry(FB B) { return Sand(B) || Clay(B); }
bool PaleWood(FB B) { const FString& N = B.Name(); return N.EndsWith(TEXT("pale_oak_log")) || N.EndsWith(TEXT("pale_oak_wood")); }

bool Desert(const FPlace& S) // open sand that goes on for eight blocks to three sides at least
{
	if (S.To(Up).Id) return false; const int32 Low = FMCEnvironment::Get().MinY(), High = Low + FMCEnvironment::Get().Height(); int32 Open = 0; for (const int32 D : Round)
	{
		const int32 X = Step[D].X * 8, Z = Step[D].Z * 8; const auto Lies = [&](int32 Y) { return Sand(S.At(X, Y, Z)) && !S.At(X, Y + 1, Z).Id; }; int32 Top = High - 1 - S.P.Y; while (Top > Low - S.P.Y && !S.At(X, Top, Z).Id) --Top;
		if (FMath::Abs(Top) <= 5) Open += Lies(Top); else for (int32 Y = 5; Y > -5; --Y) if (Lies(Y)) { ++Open; break; }
	}
	return Open >= 3;
}
bool WideIce(const FPlace& S) { if (S.To(Down).Body().Special != MCSP_WATER_BLOCK || !S.To(Up).Air()) return false; for (int32 N = 1; N <= 8; ++N) for (const int32 D : Round) if (!S.At(Step[D].X * N, 0, Step[D].Z * N).Same(S.B)) return false; return true; }
bool Crown(const FPlace& S) { int32 Logs = 0, Leaves = 0; for (const int32 D : Round) { const FB O = S.To(D); Logs += O.Name().EndsWith(TEXT("_log")) && !O.Name().StartsWith(TEXT("stripped_")); Leaves += O.Same(S.B); } return Logs == 1 && Leaves == 3; } // beside the stem of a poplar

constexpr EMCSoundSource Blocks = EMCSoundSource::Blocks, Ambient = EMCSoundSource::Ambient; const FSpan Even{ 1, 1 }, Loud{ 1, 2 };
const FSounds All[] =
{
	{ TEXT("fire soul_fire"), nullptr, 24, TEXT("block.fire.ambient"), Blocks, Middle, Loud, { 0.3f, 1 }, nullptr }, { TEXT("campfire soul_campfire"), Lit, 10, TEXT("block.campfire.crackle"), Blocks, Middle, { 0.5f, 1.5f }, { 0.6f, 1.3f }, nullptr },
	{ TEXT("furnace"), Lit, 10, TEXT("block.furnace.fire_crackle"), Blocks, Floor, Even, Even, nullptr }, { TEXT("smoker"), Lit, 10, TEXT("block.smoker.smoke"), Blocks, Floor, Even, Even, nullptr }, { TEXT("blast_furnace"), Lit, 10, TEXT("block.blastfurnace.fire_crackle"), Blocks, Floor, Even, Even, nullptr },
	{ TEXT("nether_portal"), nullptr, 100, TEXT("block.portal.ambient"), Blocks, Middle, { 0.5f, 0.5f }, { 0.8f, 1.2f }, nullptr }, { TEXT("respawn_anchor"), [](FB B) { return B.Num(TEXT("charges")) > 0; }, 100, TEXT("block.respawn_anchor.ambient"), Blocks, Middle, Even, Even, nullptr },
	{ TEXT("bubble_column"), [](FB B) { return B.On(TEXT("drag")); }, 200, TEXT("block.bubble_column.whirlpool_ambient"), Blocks, Corner, { 0.2f, 0.4f }, { 0.9f, 1.05f }, nullptr }, { TEXT("bubble_column"), [](FB B) { return !B.On(TEXT("drag")); }, 200, TEXT("block.bubble_column.upwards_ambient"), Blocks, Corner, { 0.2f, 0.4f }, { 0.9f, 1.05f }, nullptr },
	{ TEXT("creaking_heart"), [](FB B) { return !B.Says(TEXT("creaking_heart_state"), TEXT("uprooted")); }, 16, TEXT("block.creaking_heart.idle"), Blocks, Corner, Even, Even, [](const FPlace& S) { if (FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/creaking_active")) == 0) return false; for (int32 D = 0; D < 6; ++D) if (!PaleWood(S.To(D))) return false; return true; } },
	{ TEXT("dried_ghast"), [](FB B) { return B.On(TEXT("waterlogged")); }, 40, TEXT("block.dried_ghast.ambient_water"), Blocks, Middle, Even, Even, nullptr }, { TEXT("dried_ghast"), [](FB B) { return !B.On(TEXT("waterlogged")); }, 40, TEXT("block.dried_ghast.ambient"), Blocks, Middle, Even, Even, [](const FPlace& S) { const FB O = S.To(Down); return O.Is(TEXT("soul_sand")) || O.Is(TEXT("soul_soil")); } },
	{ TEXT("open_eyeblossom"), nullptr, 700, TEXT("block.eyeblossom.idle"), Ambient, Corner, Even, Even, [](const FPlace& S) { return S.To(Down).Is(TEXT("pale_moss_block")); } }, { TEXT("pale_hanging_moss"), nullptr, 500, TEXT("block.pale_hanging_moss.idle"), Ambient, Corner, Even, Even, [](const FPlace& S) { const FB O = S.To(Up); return PaleWood(O) || O.Is(TEXT("pale_oak_leaves")); } },
	{ TEXT("firefly_bush"), nullptr, 30, TEXT("block.firefly_bush.idle"), Ambient, Middle, Even, Even, [](const FPlace& S) { return FMCEnvironment::Get().Float(TEXT("minecraft:audio/firefly_bush_sounds")) != 0 && S.WM && S.WM->GetMotionHeight(S.P.X, S.P.Z) <= S.P.Y; } },
	{ TEXT("potent_sulfur"), [](FB B) { return !B.Says(TEXT("potent_sulfur_state"), TEXT("dry")); }, 10, TEXT("block.potent_sulfur.noxious_gas"), Ambient, Corner, Even, Even, [](const FPlace& S) { const FB O = S.To(Up); return O.Water() && O.Source(); } },
	{ TEXT("sand red_sand"), nullptr, 2100, TEXT("block.sand.idle"), Ambient, Corner, Even, Even, Desert }, { TEXT("short_dry_grass tall_dry_grass"), nullptr, 200, TEXT("block.dry_grass.ambient"), Ambient, Ear, Even, Even, [](const FPlace& S) { return Dry(S.To(Down)) && Dry(S.At(0, -2, 0)); } },
	{ TEXT("dead_bush"), nullptr, 130, TEXT("block.deadbush.idle"), Ambient, Corner, Even, Even, [](const FPlace& S) { const FB O = S.To(Down); return Dry(O) && Dry(S.At(0, -2, 0)) && (O.Is(TEXT("sand")) || S.Dice.Below(3) == 0); } }, // the badlands are quieter
	{ TEXT("ice"), nullptr, 10000, TEXT("block.ice.ambient"), Ambient, Corner, Even, Even, WideIce }, { TEXT("ice_crystal"), nullptr, 250, TEXT("block.ice_crystal.ambient"), Ambient, Corner, Even, Even, [](const FPlace& S) { return S.To(Down).Is(TEXT("packed_ice")); } }, { TEXT("*_poplar_leaves"), nullptr, 300, TEXT("block.poplar_leaves.ambient"), Ambient, Corner, Even, Even, Crown },
	{ TEXT("water"), [](FB B) { return B.Body().Amount != 8 && !B.Body().Falling; }, 64, TEXT("block.water.ambient"), Ambient, Middle, { 0.75f, 1 }, { 0.5f, 1.5f }, nullptr }, { TEXT("lava"), nullptr, 200, TEXT("block.lava.ambient"), Ambient, Corner, { 0.2f, 0.4f }, { 0.9f, 1.05f }, [](const FPlace& S) { return S.To(Up).Air(); } },
};
static_assert(UE_ARRAY_COUNT(All) <= 30); constexpr uint32 Candles = 1u << 30, Lava = 1u << 31;

struct FHeard // which rows count for a state, one bit each
{
	TArray<uint32> Bits; FHeard()
	{
		const FKinds& K = FKinds::Get(); Bits.SetNumZeroed(K.Of.Num()); const auto Mark = [&](const FKind& Of, uint32 Bit, bool (*State)(FB)) { for (uint32 I = Of.First; I < Of.First + Of.Num; ++I) if (!State || State({ I })) Bits[I] |= Bit; };
		for (int32 I = 0; I < UE_ARRAY_COUNT(All); ++I) K.Find(All[I].Names, [&](int32 Nr) { Mark(K.All[Nr], 1u << I, All[I].State); });
		for (const FKind& Of : K.All) if (Of.Name.EndsWith(TEXT("candle")) || Of.Name.EndsWith(TEXT("candle_cake"))) Mark(Of, Candles, Lit); else if (Of.Name == TEXT("lava")) Mark(Of, Lava, nullptr);
	}
};

void Flames(const FPlace& S) // every candle crackles by itself
{
	static const FVector Wicks[4][4] = { { { 8, 8, 8 } }, { { 6, 7, 8 }, { 10, 8, 7 } }, { { 8, 5, 10 }, { 6, 7, 8 }, { 9, 8, 7 } }, { { 7, 5, 9 }, { 10, 7, 9 }, { 6, 7, 6 }, { 9, 8, 6 } } }; const int32 Num = FMath::Clamp(S.B.Num(TEXT("candles")), 0, 4); // 0: the one on a cake
	for (int32 I = 0; I < FMath::Max(Num, 1); ++I) if (S.Dice.Unit() < 0.17f) { const float V = Loud.Pick(S.Dice); MCSoundManager::Play(TEXT("block.candle.ambient"), Blocks, FVector(S.P) + 0.5 + (Num ? Wicks[Num - 1][I] : FVector(8, 16, 8)) / 16, V, FSpan{ 0.3f, 1 }.Pick(S.Dice)); }
}
void Pops(const FPlace& S) { const FVector At = FVector(S.P) + FVector(S.Dice.Fine(), 1, S.Dice.Fine()); const float V = FSpan{ 0.2f, 0.4f }.Pick(S.Dice); MCSoundManager::Play(TEXT("block.lava.pop"), Ambient, At, V, FSpan{ 0.9f, 1.05f }.Pick(S.Dice)); static const FMCMoteSpec Spark(TEXT("lava")); MCParticles::Add(Spark, At); }
}

void MCBlockAmbience::Tick(UMCConnection& C, UMCWorldManager* WM, FMCDice& Dice)
{
	if (!FKinds::Get().Of.Num()) return; static const FHeard Heard; const FIntVector Eye(FMath::FloorToInt32(GMCPlayer.Pos.X), FMath::FloorToInt32(GMCPlayer.Pos.Y), FMath::FloorToInt32(GMCPlayer.Pos.Z));
	const FMCChunk* Near[5][5]; const int32 CX = (Eye.X >> 4) - 2, CZ = (Eye.Z >> 4) - 2; for (int32 X = 0; X < 5; ++X) for (int32 Z = 0; Z < 5; ++Z) Near[X][Z] = C.Chunks.Find(((int64)(CX + X) << 32) | (uint32)(CZ + Z)); // looked up once for all places
	for (int32 N = 0; N < 1334; ++N) // half of them within 16 blocks, half within 32, more of them close by
	{
		const int32 Far = N & 1 ? 32 : 16; const auto Off = [&] { const int32 A = Dice.Below(Far); return A - Dice.Below(Far); }; const int32 X = Eye.X + Off(), Y = Eye.Y + Off(), Z = Eye.Z + Off(); const FMCChunk* Ch = Near[(X >> 4) - CX][(Z >> 4) - CZ]; const uint32 State = Ch ? Ch->GetBlockStateId(X & 15, Y, Z & 15) : 0;
		MCAmbientParticles::Animate(C, WM, X, Y, Z, State); uint32 Bits = Heard.Bits.IsValidIndex((int32)State) ? Heard.Bits[State] : 0; if (!Bits) continue; const FPlace S{ C, WM, Dice, { X, Y, Z }, { State } }; if (Bits & Candles) Flames(S); if (Bits & Lava && Dice.Below(100) == 0 && S.To(Up).Air()) Pops(S);
		for (Bits &= ~(Candles | Lava); Bits; Bits &= Bits - 1)
		{
			const FSounds& W = All[FMath::CountTrailingZeros(Bits)]; if (Dice.Below(W.OneIn) || (W.Here && !W.Here(S))) continue; const FVector O(S.P); const float V = W.Loud.Pick(Dice);
			MCSoundManager::Play(W.Event, W.Group, W.From == Ear ? GMCPlayer.Pos : W.From == Corner ? O : O + FVector(0.5, W.From == Middle ? 0.5 : 0, 0.5), V, W.High.Pick(Dice));
		}
	}
}
