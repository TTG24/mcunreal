// MCTooltip.h: words in the language of the player, and the box with words beside the mouse.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCTooltipBox.h"

class UTexture2D;

FString MCLang(const TCHAR* Key);
FString MCLang(const TCHAR* Key, std::initializer_list<FString> With); // puts them where %s, %1$s... stand
bool MCLang_Has(const TCHAR* Key); // English has this key
struct FMCLanguageRow { FString Code, Name, Region; bool bRightToLeft = false; };
const TArray<FMCLanguageRow>& MCLang_All(); FString MCLang_Code(); bool MCLang_RightToLeft();
FString MCLang_Selected();
void MCLang_PacksChanged(); // onResourceManagerReload: the packs may bring or take away the chosen language
void MCLang_Select(const FString& Code); // then FMCGMCServerPacks::ApplyPackTextures or ApplyPackSounds

FString MCLang_ItemName(int32 ItemId);

// --- Job 3: mob effect state ---
struct FMCLangEffect
{
	int32 EffectId = -1;
	int32 Amplifier = 0;
	int32 Duration = 0;
	uint8 Flags = 0;     // bit0 AMBIENT, bit1 VISIBLE, bit2 SHOW_ICON, bit3 BLEND
};
extern TArray<FMCLangEffect> GMCLEffects;

// Pure parsers. Off = read cursor (consumed on success). Returns false on truncation.
// 0x88: VarInt entityId + VarInt effect holder id + VarInt amplifier + VarInt duration + byte flags.
bool MCLang_ParseUpdateMobEffect(const uint8* Data, int32 Len, int32& Off,
	int32& OutEntityId, int32& OutEffectId, int32& OutAmplifier, int32& OutDuration, uint8& OutFlags);
// 0x50: VarInt entityId + VarInt effect holder id.
bool MCLang_ParseRemoveMobEffect(const uint8* Data, int32 Len, int32& Off,
	int32& OutEntityId, int32& OutEffectId);

// Apply (upsert by effect id) / remove. Used by parser callers and the mc.lang.effects cvar.
void MCLang_ApplyEffect(int32 EffectId, int32 Amplifier, int32 Duration, uint8 Flags);
void MCLang_RemoveEffect(int32 EffectId);

// 20 Hz tick (called from UMCHudWidget::NativeTick): duration--, expiry removal,
// and mc.lang.effects / mc.lang.customname cvar change polling.
void MCLang_TickEffects();

UTexture2D* MCLang_GetAtlas();

