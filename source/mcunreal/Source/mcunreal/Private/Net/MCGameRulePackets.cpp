#include "Net/MCGameRulePackets.h"
#include "MCUnreal.h"

static const TArray<FString>& Rules() // in the order of the game's numbers
{
	static const TArray<FString> All = [] { TArray<FString> L; FString(TEXT("advance_time advance_weather allow_entering_nether_using_portals block_drops block_explosion_drop_decay command_blocks_work command_block_output drowning_damage elytra_movement_check ender_pearls_vanish_on_death entity_drops fall_damage fire_damage fire_spread_radius_around_player forgive_dead_players freeze_damage global_sound_events immediate_respawn keep_inventory lava_source_conversion limited_crafting locator_bar log_admin_commands max_block_modifications max_command_forks max_command_sequence_length max_entity_cramming max_minecart_speed max_snow_accumulation_height ")
		TEXT("mob_drops mob_explosion_drop_decay mob_griefing natural_health_regeneration player_movement_check players_nether_portal_creative_delay players_nether_portal_default_delay players_sleeping_percentage projectiles_can_break_blocks pvp raids random_tick_speed reduced_debug_info respawn_radius send_command_feedback show_advancement_messages show_death_messages spawner_blocks_work spawn_mobs spawn_monsters spawn_patrols spawn_phantoms spawn_wandering_traders spawn_wardens spectators_generate_chunks spread_vines tnt_explodes tnt_explosion_drop_decay universal_anger water_source_conversion")).ParseIntoArray(L, TEXT(" ")); return L; }(); return All;
}
bool MCGameRules_Read(FMCReader& R, TMap<FString, FString>& Out) { int32 N = R.ReadVarInt(); const bool bOk = N >= 0; for (; N > 0 && !R.Eof(); --N) { FString Name = R.ReadUtf(); if (int32 At; Name.FindChar(':', At)) Name.RightChopInline(At + 1); if (R.Eof()) break; Out.Add(MoveTemp(Name), R.ReadUtf()); } return bOk && N <= 0; }
void MCGameRules_Write(FMCWriter& W, const TMap<FString, FString>& Changed)
{
	constexpr int32 Longest = 64, Most = 256; TArray<TPair<int32, FString>> Send; for (const auto& C : Changed) { FString Name = C.Key; Name.RemoveFromStart(TEXT("minecraft:")); const int32 Id = Rules().Find(Name); if (Id >= 0 && C.Value.Len() <= Longest && Send.Num() < Most) Send.Emplace(Id, C.Value); else UE_LOG(LogMCUnreal, Warning, TEXT("GAMERULE: %s = %s cannot be sent"), *C.Key, *C.Value); } W.WriteVarInt(Send.Num()); for (const auto& S : Send) { W.WriteVarInt(S.Key); W.WriteUtf(S.Value, Longest); }
}
void MCGameRules_Request(FMCWriter& W) { constexpr int32 AsksForRules = 2; W.WriteVarInt(AsksForRules); }
