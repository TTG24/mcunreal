// MCGameRulePackets.cpp — game rule packet bodies (see MCGameRulePackets.h for the Java sources).
#include "Net/MCGameRulePackets.h"
#include "MCUnreal.h" // LogMCUnreal

bool MCGameRules_Read(FMCReader& R, TMap<FString,FString>& Out)
{
	const int32 Count = R.ReadVarInt();
	if (Count < 0) return false; // desync guard: a negative count is never valid here
	for (int32 I = 0; I < Count; ++I)
	{
		if (R.Eof()) return false;
		const FString Key = R.ReadUtf();
		if (R.Eof()) return false;
		const FString Value = R.ReadUtf();
		const int32 Colon = Key.Find(TEXT(":"));
		Out.Add(Colon != INDEX_NONE ? Key.RightChop(Colon + 1) : Key, Value);
	}
	return true;
}

// BuiltInRegistries.GAME_RULE in the order of its ids (registries.json of the official 26.4.1 server, --reports).
static const TCHAR* const GMCGameRuleIds[] = {
	TEXT("advance_time"), TEXT("advance_weather"), TEXT("allow_entering_nether_using_portals"), TEXT("block_drops"), TEXT("block_explosion_drop_decay"), TEXT("command_blocks_work"),
	TEXT("command_block_output"), TEXT("drowning_damage"), TEXT("elytra_movement_check"), TEXT("ender_pearls_vanish_on_death"), TEXT("entity_drops"), TEXT("fall_damage"), TEXT("fire_damage"),
	TEXT("fire_spread_radius_around_player"), TEXT("forgive_dead_players"), TEXT("freeze_damage"), TEXT("global_sound_events"), TEXT("immediate_respawn"), TEXT("keep_inventory"),
	TEXT("lava_source_conversion"), TEXT("limited_crafting"), TEXT("locator_bar"), TEXT("log_admin_commands"), TEXT("max_block_modifications"), TEXT("max_command_forks"),
	TEXT("max_command_sequence_length"), TEXT("max_entity_cramming"), TEXT("max_minecart_speed"), TEXT("max_snow_accumulation_height"), TEXT("mob_drops"), TEXT("mob_explosion_drop_decay"),
	TEXT("mob_griefing"), TEXT("natural_health_regeneration"), TEXT("player_movement_check"), TEXT("players_nether_portal_creative_delay"), TEXT("players_nether_portal_default_delay"),
	TEXT("players_sleeping_percentage"), TEXT("projectiles_can_break_blocks"), TEXT("pvp"), TEXT("raids"), TEXT("random_tick_speed"), TEXT("reduced_debug_info"), TEXT("respawn_radius"),
	TEXT("send_command_feedback"), TEXT("show_advancement_messages"), TEXT("show_death_messages"), TEXT("spawner_blocks_work"), TEXT("spawn_mobs"), TEXT("spawn_monsters"),
	TEXT("spawn_patrols"), TEXT("spawn_phantoms"), TEXT("spawn_wandering_traders"), TEXT("spawn_wardens"), TEXT("spectators_generate_chunks"), TEXT("spread_vines"), TEXT("tnt_explodes"),
	TEXT("tnt_explosion_drop_decay"), TEXT("universal_anger"), TEXT("water_source_conversion")
};

void MCGameRules_Write(FMCWriter& W, const TMap<FString,FString>& Changed)
{
	TArray<TPair<int32, FString>> Send;
	for (const TPair<FString,FString>& Pair : Changed)
	{
		FString Key = Pair.Key; Key.RemoveFromStart(TEXT("minecraft:")); int32 Id = 0; while (Id < UE_ARRAY_COUNT(GMCGameRuleIds) && Key != GMCGameRuleIds[Id]) ++Id;
		if (Id < UE_ARRAY_COUNT(GMCGameRuleIds) && Pair.Value.Len() <= 64 && Send.Num() < 256) Send.Emplace(Id, Pair.Value); else UE_LOG(LogMCUnreal, Warning, TEXT("GAMERULE: %s = %s cannot be sent"), *Pair.Key, *Pair.Value);
	}
	W.WriteVarInt(Send.Num()); for (const TPair<int32, FString>& E : Send) { W.WriteVarInt(E.Key); W.WriteUtf(E.Value, 64); }
}

void MCGameRules_Request(FMCWriter& W)
{
	W.WriteVarInt(2);
}