// Words in the language of the player, and the effects that are on them.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCTooltipBox.h"

FString MCLang(const TCHAR* Key); FString MCLang(const TCHAR* Key, std::initializer_list<FString> With); FString MCLang_Fill(const FString& Text, TConstArrayView<FString> With); bool MCLang_Has(const TCHAR* Key); FString MCLang_ItemName(int32 ItemId); // the key itself if nobody knows it; With: what stands for %s, %1$s ...; Has: English knows it
struct FMCLanguageRow { FString Code, Name, Region; bool bRightToLeft = false; }; const TArray<FMCLanguageRow>& MCLang_All(); void MCLang_Select(const FString& Code); void MCLang_PacksChanged(); // the packs have to be read again after another choice; packs may bring or take away the chosen one
FString MCLang_Code(); FString MCLang_Selected(); bool MCLang_RightToLeft(); // the one that is on, the one that was chosen

struct FMCLangEffect { int32 EffectId = -1, Amplifier = 0, Duration = 0; uint8 Flags = 0; }; extern TArray<FMCLangEffect> GMCLEffects; // Flags: 1 from a beacon, 2 has particles, 4 has an icon, 8 fades in
void MCLang_ApplyEffect(int32 EffectId, int32 Amplifier, int32 Duration, uint8 Flags); void MCLang_RemoveEffect(int32 EffectId); void MCLang_TickEffects(); // twenty times a second
