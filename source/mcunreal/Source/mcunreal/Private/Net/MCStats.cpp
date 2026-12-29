#include "Net/MCStats.h"

const TArray<FString>& FMCStats::General()
{
	static const TArray<FString> All = [] { TArray<FString> A; FString(TEXT("leave_game play_time total_world_time time_since_death time_since_rest sneak_time walk_one_cm crouch_one_cm sprint_one_cm walk_on_water_one_cm fall_one_cm climb_one_cm fly_one_cm walk_under_water_one_cm minecart_one_cm boat_one_cm pig_one_cm happy_ghast_one_cm horse_one_cm aviate_one_cm swim_one_cm strider_one_cm nautilus_one_cm jump drop damage_dealt damage_dealt_absorbed damage_dealt_resisted damage_taken damage_blocked_by_shield damage_absorbed damage_resisted deaths mob_kills animals_bred player_kills fish_caught talked_to_villager traded_with_villager eat_cake_slice fill_cauldron use_cauldron clean_armor clean_banner clean_shulker_box "
		"interact_with_brewingstand interact_with_beacon inspect_dropper inspect_hopper inspect_dispenser play_noteblock tune_noteblock pot_flower trigger_trapped_chest open_enderchest enchant_item play_record interact_with_furnace interact_with_crafting_table open_chest sleep_in_bed sleep_in_straw_bed open_shulker_box open_barrel interact_with_blast_furnace interact_with_smoker interact_with_lectern interact_with_campfire interact_with_cartography_table interact_with_loom interact_with_stonecutter bell_ring raid_trigger raid_win interact_with_anvil interact_with_grindstone target_hit interact_with_smithing_table")).ParseIntoArray(A, TEXT(" ")); return A; }();
	return All;
}
void FMCStats::Read(FMCReader& R) { constexpr int32 Lists = 9; for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { const int32 List = R.ReadVarInt(), Id = R.ReadVarInt(), Value = R.ReadVarInt(); if (List >= 0 && List < Lists) Values.Add(TPair<int32, int32>(List, Id), Value); } }
FString FMCStats::Format(const FString& Name, int32 Value)
{
	struct FUnit { double Holds; const TCHAR* Sign; }; auto Largest = [](double V, std::initializer_list<FUnit> Units) { for (const FUnit& U : Units) if (V / U.Holds > 0.5) return FString::Printf(TEXT("%.2f %s"), V / U.Holds, U.Sign); return FString(); }; // the largest unit of which there is more than half
	if (Name.EndsWith(TEXT("_one_cm"))) { const FString S = Largest(Value, { { 100000, TEXT("km") }, { 100, TEXT("m") } }); return S.IsEmpty() ? FString::Printf(TEXT("%d cm"), Value) : S; } if (Name.StartsWith(TEXT("damage_"))) return FString::Printf(TEXT("%.2f"), Value * 0.1); // counted in tenths
	if (Name.StartsWith(TEXT("time_")) || Name.EndsWith(TEXT("_time"))) { constexpr double Minute = 1200, Hour = 60 * Minute, Day = 24 * Hour; FString S = Largest(Value, { { 365 * Day, TEXT("y") }, { Day, TEXT("d") }, { Hour, TEXT("h") }, { Minute, TEXT("min") } }); return S.IsEmpty() ? FString::SanitizeFloat(Value / 20.0) + TEXT(" s") : S; }
	FString S = FString::FromInt(FMath::Abs(Value)); for (int32 I = S.Len() - 3; I > 0; I -= 3) S.InsertAt(I, TEXT(",")); return Value < 0 ? TEXT("-") + S : S;
}
