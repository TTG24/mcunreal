// MCRegistryData.h: what a server's data packs say about the entries of the synced registries (enchantments, paintings, mob variants, songs ...; RegistryDataLoader.SYNCHRONIZED_REGISTRIES).
// An entry comes with its data only when it is not from a pack that both sides know (MCConnection.cpp EchoKnownPacks); without data the built-in tables of this client hold, which are the core pack.
// Every place with such a table asks here first. Game thread only.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h" // FMCRichText

struct FNbtTag;
class FMCReader;

void MCReg_Sync(const TMap<FString, TArray<TPair<FString, FNbtTag>>>& All); // after the configuration phase
int32 MCReg_Version();                                                      // counts up with every sync: what is made from entries is made again
const FNbtTag* MCReg_Find(const TCHAR* Registry, const FString& Id);        // "painting_variant", "mypack:big" or "kebab"; null: no data came, the built-in one
const FNbtTag* MCReg_At(const TCHAR* Registry, int32 NetId);                // by its number on the wire

// Holders written in place (ByteBufCodecs.holder, wire number 0): an armour trim, instrument, song, painting or banner pattern that belongs to no registry. Its data is kept like an entry of the registry
// under a number of -2 and below and a name that no pack can have, so every place that takes a number (MCEntity_RegistryName, MCReg_At) or a name (MCReg_Find) finds it. Same content, same number.
int32 MCReg_ReadHolder(const TCHAR* Registry, FMCReader& R);                // "trim_material", "trim_pattern", "instrument", "jukebox_song", "painting_variant", "banner_pattern"; the registry's number, or the one described above
int32 MCReg_Direct(const TCHAR* Registry, FNbtTag&& Data);                  // the same from data that is there already (an item in NBT); -1: too many
FString MCReg_DirectName(const TCHAR* Registry, int32 Id);                  // empty: no such number
FString MCReg_HolderName(const TCHAR* Registry, FMCReader& R);              // MCReg_ReadHolder's name, without "minecraft:"

const FNbtTag* MCReg_Get(const FNbtTag* T, const TCHAR* Path);              // "description", "effects.minecraft:attributes": dots between compounds
FString MCReg_Str(const FNbtTag* T, const TCHAR* Path);                     // empty when it is no string
double MCReg_Num(const FNbtTag* T, const TCHAR* Path, double Def);          // any number, booleans as 0 and 1
FMCRichText MCReg_Text(const FNbtTag* T, const TCHAR* Path);                // a component
FString MCReg_Sound(const FNbtTag* T, const TCHAR* Path);                   // a sound event: its name, or the one written in place {sound_id}
float MCReg_Level(const FNbtTag* Value, int32 Level);                       // LevelBasedValue.calculate
float MCReg_ValueEffect(const FNbtTag* Effect, int32 Level, float In);      // EnchantmentValueEffect.process

FString MCReg_EntityTexture(const FString& Asset);                          // ClientAsset.ResourceTexture "ns:entity/pig/x" -> the name below Textures/mob that MCMob_Material takes; other places with a leading @ (MCPackWorldTexture)
bool MCReg_HasTexture(const FString& MobTexture);                           // it is in the game's own files or in a pack
FString MCReg_PatternKey(const FString& Pattern);                           // BannerPattern.translationKey, without the colour
FMCRichText MCReg_EnchantName(int32 NetId, int32 Level);                    // Enchantment.getFullname
int32 MCReg_EnchantMax(const FString& Name);                                // getMaxLevel; 0: unknown
FString MCReg_PatternTexture(const FString& Pattern, const TCHAR* Kind);    // banner pattern -> "banner/<asset>" or "shield/<asset>" (Sheets.getBannerSprite), "ns:banner/<asset>" for a pattern of another namespace
