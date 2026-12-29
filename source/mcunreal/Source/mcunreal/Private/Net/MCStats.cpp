#include "Net/MCStats.h"

// Stats.java:12-20, registration order of BuiltInRegistries.STAT_TYPE keys
FMCStatsReg GMCStats = {
	{ TEXT("minecraft:mined"), TEXT("minecraft:crafted"), TEXT("minecraft:used"), TEXT("minecraft:broken"), TEXT("minecraft:picked_up"), TEXT("minecraft:dropped"), TEXT("minecraft:killed"), TEXT("minecraft:killed_by"), TEXT("minecraft:custom") },
	{
		{ TEXT("leave_game"), 0 },                    // Stats.java:21 StatFormatter.DEFAULT
		{ TEXT("play_time"), 3 },                     // Stats.java:22 TIME
		{ TEXT("total_world_time"), 3 },              // Stats.java:23 TIME
		{ TEXT("time_since_death"), 3 },              // Stats.java:24 TIME
		{ TEXT("time_since_rest"), 3 },               // Stats.java:25 TIME
		{ TEXT("sneak_time"), 3 },                    // Stats.java:26 TIME
		{ TEXT("walk_one_cm"), 2 },                   // Stats.java:27 DISTANCE
		{ TEXT("crouch_one_cm"), 2 },                 // Stats.java:28 DISTANCE
		{ TEXT("sprint_one_cm"), 2 },                 // Stats.java:29 DISTANCE
		{ TEXT("walk_on_water_one_cm"), 2 },          // Stats.java:30 DISTANCE
		{ TEXT("fall_one_cm"), 2 },                   // Stats.java:31 DISTANCE
		{ TEXT("climb_one_cm"), 2 },                  // Stats.java:32 DISTANCE
		{ TEXT("fly_one_cm"), 2 },                    // Stats.java:33 DISTANCE
		{ TEXT("walk_under_water_one_cm"), 2 },       // Stats.java:34 DISTANCE
		{ TEXT("minecart_one_cm"), 2 },               // Stats.java:35 DISTANCE
		{ TEXT("boat_one_cm"), 2 },                   // Stats.java:36 DISTANCE
		{ TEXT("pig_one_cm"), 2 },                    // Stats.java:37 DISTANCE
		{ TEXT("happy_ghast_one_cm"), 2 },            // Stats.java:38 DISTANCE
		{ TEXT("horse_one_cm"), 2 },                  // Stats.java:39 DISTANCE
		{ TEXT("aviate_one_cm"), 2 },                 // Stats.java:40 DISTANCE
		{ TEXT("swim_one_cm"), 2 },                   // Stats.java:41 DISTANCE
		{ TEXT("strider_one_cm"), 2 },                // Stats.java:42 DISTANCE
		{ TEXT("nautilus_one_cm"), 2 },               // Stats.java:43 DISTANCE
		{ TEXT("jump"), 0 },                          // Stats.java:44 DEFAULT
		{ TEXT("drop"), 0 },                          // Stats.java:45 DEFAULT
		{ TEXT("damage_dealt"), 1 },                  // Stats.java:46 DIVIDE_BY_TEN
		{ TEXT("damage_dealt_absorbed"), 1 },         // Stats.java:47 DIVIDE_BY_TEN
		{ TEXT("damage_dealt_resisted"), 1 },         // Stats.java:48 DIVIDE_BY_TEN
		{ TEXT("damage_taken"), 1 },                  // Stats.java:49 DIVIDE_BY_TEN
		{ TEXT("damage_blocked_by_shield"), 1 },      // Stats.java:50 DIVIDE_BY_TEN
		{ TEXT("damage_absorbed"), 1 },               // Stats.java:51 DIVIDE_BY_TEN
		{ TEXT("damage_resisted"), 1 },               // Stats.java:52 DIVIDE_BY_TEN
		{ TEXT("deaths"), 0 },                        // Stats.java:53 DEFAULT
		{ TEXT("mob_kills"), 0 },                     // Stats.java:54 DEFAULT
		{ TEXT("animals_bred"), 0 },                  // Stats.java:55 DEFAULT
		{ TEXT("player_kills"), 0 },                  // Stats.java:56 DEFAULT
		{ TEXT("fish_caught"), 0 },                   // Stats.java:57 DEFAULT
		{ TEXT("talked_to_villager"), 0 },            // Stats.java:58 DEFAULT
		{ TEXT("traded_with_villager"), 0 },          // Stats.java:59 DEFAULT
		{ TEXT("eat_cake_slice"), 0 },                // Stats.java:60 DEFAULT
		{ TEXT("fill_cauldron"), 0 },                 // Stats.java:61 DEFAULT
		{ TEXT("use_cauldron"), 0 },                  // Stats.java:62 DEFAULT
		{ TEXT("clean_armor"), 0 },                   // Stats.java:63 DEFAULT
		{ TEXT("clean_banner"), 0 },                  // Stats.java:64 DEFAULT
		{ TEXT("clean_shulker_box"), 0 },             // Stats.java:65 DEFAULT
		{ TEXT("interact_with_brewingstand"), 0 },    // Stats.java:66 DEFAULT
		{ TEXT("interact_with_beacon"), 0 },          // Stats.java:67 DEFAULT
		{ TEXT("inspect_dropper"), 0 },               // Stats.java:68 DEFAULT
		{ TEXT("inspect_hopper"), 0 },                // Stats.java:69 DEFAULT
		{ TEXT("inspect_dispenser"), 0 },             // Stats.java:70 DEFAULT
		{ TEXT("play_noteblock"), 0 },                // Stats.java:71 DEFAULT
		{ TEXT("tune_noteblock"), 0 },                // Stats.java:72 DEFAULT
		{ TEXT("pot_flower"), 0 },                    // Stats.java:73 DEFAULT
		{ TEXT("trigger_trapped_chest"), 0 },         // Stats.java:74 DEFAULT
		{ TEXT("open_enderchest"), 0 },               // Stats.java:75 DEFAULT
		{ TEXT("enchant_item"), 0 },                  // Stats.java:76 DEFAULT
		{ TEXT("play_record"), 0 },                   // Stats.java:77 DEFAULT
		{ TEXT("interact_with_furnace"), 0 },         // Stats.java:78 DEFAULT
		{ TEXT("interact_with_crafting_table"), 0 },  // Stats.java:79 DEFAULT
		{ TEXT("open_chest"), 0 },                    // Stats.java:80 DEFAULT
		{ TEXT("sleep_in_bed"), 0 },                  // Stats.java:81 DEFAULT
		{ TEXT("sleep_in_straw_bed"), 0 },            // Stats.java:82 DEFAULT
		{ TEXT("open_shulker_box"), 0 },              // Stats.java:83 DEFAULT
		{ TEXT("open_barrel"), 0 },                   // Stats.java:84 DEFAULT
		{ TEXT("interact_with_blast_furnace"), 0 },   // Stats.java:85 DEFAULT
		{ TEXT("interact_with_smoker"), 0 },          // Stats.java:86 DEFAULT
		{ TEXT("interact_with_lectern"), 0 },         // Stats.java:87 DEFAULT
		{ TEXT("interact_with_campfire"), 0 },        // Stats.java:88 DEFAULT
		{ TEXT("interact_with_cartography_table"), 0 }, // Stats.java:89 DEFAULT
		{ TEXT("interact_with_loom"), 0 },            // Stats.java:90 DEFAULT
		{ TEXT("interact_with_stonecutter"), 0 },     // Stats.java:91 DEFAULT
		{ TEXT("bell_ring"), 0 },                     // Stats.java:92 DEFAULT
		{ TEXT("raid_trigger"), 0 },                  // Stats.java:93 DEFAULT
		{ TEXT("raid_win"), 0 },                      // Stats.java:94 DEFAULT
		{ TEXT("interact_with_anvil"), 0 },           // Stats.java:95 DEFAULT
		{ TEXT("interact_with_grindstone"), 0 },      // Stats.java:96 DEFAULT
		{ TEXT("target_hit"), 0 },                    // Stats.java:97 DEFAULT
		{ TEXT("interact_with_smithing_table"), 0 },  // Stats.java:98 DEFAULT
	}
};

// ClientboundAwardStatsPacket.java:13-15: map = VarInt count, then per entry Stat.STREAM_CODEC (Stat.java:14-15:
// registry(STAT_TYPE) VarInt id, dispatch -> StatType.streamCodec StatType.java:21: inner registry VarInt id) + VAR_INT value
void FMCStats::Read(FMCReader& R)
{
	const int32 Count = R.ReadVarInt(); // ByteBufCodecs.map collection size
	for (int32 i = 0; i < Count; ++i)
	{
		const int32 Type = R.ReadVarInt();
		const int32 Id = R.ReadVarInt();
		const int32 Val = R.ReadVarInt(); // ByteBufCodecs.VAR_INT (ClientboundAwardStatsPacket.java:14)
		if (!GMCStats.StatTypes.IsValidIndex(Type)) continue; // unknown stat type: no stat is created client-side
		Values.Add(TPair<int32,int32>(Type, Id), Val);
	}
}

int32 FMCStats::Get(int32 Type, int32 Id) const
{
	const int32* V = Values.Find(TPair<int32,int32>(Type, Id));
	return V ? *V : 0; // StatsCounter.java:12 defaultReturnValue(0)
}

// StatFormatter.java:9 DECIMAL_FORMAT = DecimalFormat("########0.00", ROOT): two decimals, no grouping
static FString MC_StatFmtDecimal(double D)
{
	return FString::Printf(TEXT("%.2f"), D);
}

// StatFormatter.java:10 DEFAULT = NumberFormat.getIntegerInstance(Locale.US): integer with ',' grouping
static FString MC_StatFmtDefault(int32 V)
{
	const bool bNeg = V < 0;
	FString S = LexToString((int64)(bNeg ? -(int64)V : (int64)V));
	FString Out = S.Len() > 3 ? S.Right(3) : S;
	for (int32 I = S.Len() - 3; I > 0; I -= 3)
		Out = FString::Printf(TEXT("%s,%s"), *S.Mid(I - 3, FMath::Min(3, I)), *Out);
	return bNeg ? TEXT("-") + Out : Out;
}

// Java Double.toString for the bare double concatenations in StatFormatter TIME (e.g. "12.0 s", "4.5 s")
static FString MC_StatJavaDouble(double D)
{
	FString S = FString::SanitizeFloat(D);
	return S.Contains(TEXT(".")) ? S : S + TEXT(".0");
}

// Stat.java:43-45 format(value)
FString FMCStats::Format(const FString& CustomId, int32 Value)
{
	int32 Kind = 0; // DEFAULT for an id outside the vanilla table
	for (const FMCCustomStatEntry& E : GMCStats.Custom) if (E.Id == CustomId) { Kind = E.Formatter; break; }
	switch (Kind)
	{
	case 1: // DIVIDE_BY_TEN, StatFormatter.java:11
		return MC_StatFmtDecimal(Value * 0.1);
	case 2: // DISTANCE, StatFormatter.java:12-20
	{
		const double Meters = Value / 100.0;
		const double Kilometers = Meters / 1000.0;
		if (Kilometers > 0.5) return MC_StatFmtDecimal(Kilometers) + TEXT(" km");
		return Meters > 0.5 ? MC_StatFmtDecimal(Meters) + TEXT(" m") : LexToString(Value) + TEXT(" cm");
	}
	case 3: // TIME, StatFormatter.java:21-36
	{
		const double Seconds = Value / 20.0;
		const double Minutes = Seconds / 60.0;
		const double Hours = Minutes / 60.0;
		const double Days = Hours / 24.0;
		const double Years = Days / 365.0;
		if (Years > 0.5) return MC_StatFmtDecimal(Years) + TEXT(" y");
		if (Days > 0.5) return MC_StatFmtDecimal(Days) + TEXT(" d");
		if (Hours > 0.5) return MC_StatFmtDecimal(Hours) + TEXT(" h");
		return Minutes > 0.5 ? MC_StatFmtDecimal(Minutes) + TEXT(" min") : MC_StatJavaDouble(Seconds) + TEXT(" s");
	}
	default:
		return MC_StatFmtDefault(Value);
	}
}