#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

// ClientboundAwardStatsPacket.java:12-18 record(Object2IntMap<Stat<?>> stats);
// STAT_VALUES_STREAM_CODEC :13-15 = ByteBufCodecs.map(size, Stat.STREAM_CODEC, VAR_INT)
struct FMCStats
{
	TMap<TPair<int32,int32>,int32> Values; // Stat type id, value id; value id = index in the type's value registry (StatType.java:21 registry(registry.key()).map(get, getValue))

	void Read(FMCReader& R);
	int32 Get(int32 Type,int32 Id) const;
	static FString Format(const FString& CustomId,int32 Value); // StatFormatter.java:10-36
};

// Custom stat formatter kind: 0 DEFAULT, 1 DIVIDE_BY_TEN, 2 DISTANCE, 3 TIME (StatFormatter.java:10-36)
struct FMCCustomStatEntry { FString Id; int32 Formatter; };

struct FMCStatsReg
{
	TArray<FString> StatTypes;        // Stats.java:12-20 makeRegistryStatType order = STAT_TYPE registry ids
	TArray<FMCCustomStatEntry> Custom; // Stats.java:21-98 makeCustomStat order = CUSTOM_STAT registry ids
};

extern FMCStatsReg GMCStats;