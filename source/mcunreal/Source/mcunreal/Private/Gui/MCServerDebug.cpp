// MCServerDebug.cpp, see MCServerDebug.h.
#include "Gui/MCServerDebug.h"
#include "MCUnreal.h"
#include "Net/MCBuffer.h"
#include "Net/MCConnection.h"
#include "Net/MCServerPacks.h"

FMCServerDebug GMCServerDebug;

bool FMCServerDebug::Fresh() const { return At > 0 && FPlatformTime::Seconds() - At < 2.0 && GMCServerPacks.ServerKey == MCOwnWorldKey(); }

void FMCServerDebug::Tick(UMCConnection& C, bool bWanted)
{
	if (bWanted == bAsked || !C.IsInPlay() || GMCServerPacks.ServerKey != MCOwnWorldKey()) return; bAsked = bWanted;
	FMCWriter W; W.WriteUtf(bWanted ? TEXT("minecraft:register") : TEXT("minecraft:unregister")); W.Data.Append((const uint8*)"mcunreal:debug", 14); C.SendPlayPacket(0x16, W.Data); // SERVERBOUND_CUSTOM_PAYLOAD, its place in GameProtocols.java:63-91
}

void FMCServerDebug::Read(UMCConnection& C, FMCReader& R) // DebugPlugin.sample
{
	if (GMCServerPacks.ServerKey != MCOwnWorldKey() || R.ReadUByte() != 1) return;
	const auto Str = [&R] { const int32 N = R.ReadUShort(); const TArray<uint8> B = R.ReadBytes(FMath::Min(N, R.Remaining())); return FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData(), B.Num()); };
	TickMs = R.ReadFloat(); bSprinting = R.ReadBool(); Chunks = R.ReadInt(); Entities = Str(); bSpawns = R.ReadBool(); Spawns.Reset(); if (bSpawns) { SpawnChunks = R.ReadInt(); const int32 N = R.ReadUByte(); for (int32 i = 0; i < N; ++i) { const FString K = Str(); const int32 V = R.ReadInt(); Spawns.Add({ K, V }); } }
	Generation.Reset(); const int32 G = R.ReadUByte(); for (int32 i = 0; i < G; ++i) { const FString K = Str(); const FString V = Str(); Generation.Add({ K, V }); }
	bChunk = R.ReadBool(); if (bChunk) { Inhabited = R.ReadLong(); for (int32& H : Heights) H = R.ReadInt(); }
	Radius = R.ReadUByte(); const int32 N = (Radius * 2 + 1) * (Radius * 2 + 1); Status = R.Remaining() >= N ? R.ReadBytes(N) : TArray<uint8>(); if (At == 0) UE_LOG(LogMCUnreal, Log, TEXT("F3SERVER: %.1f ms, %d chunks, entities %s, %d spawn counts, %d generation facts, radius %d (%d)"), TickMs, Chunks, *Entities, Spawns.Num(), Generation.Num(), Radius, Status.Num()); At = FPlatformTime::Seconds();
}

uint32 FMCServerDebug::StatusColor(uint8 S) // LevelLoadingScreen.COLORS (:36-49), 0 for none
{
	static const uint32 C[] = { 5526612, 10066329, 6250897, 8434258, 2254370, 3159410, 2213376, 13421772, 16769184, 15884384, 16777215 }; return 0xFF000000u | (S < UE_ARRAY_COUNT(C) ? C[S] : 0);
}
