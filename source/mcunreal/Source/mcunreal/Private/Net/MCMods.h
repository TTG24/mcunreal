// The player's mods. The launcher puts a mod loader (Fabric, NeoForge or Forge) into a folder and writes there how it is started; with "-mcmods=<folder>" own worlds run inside that loader, with the mods of the folder "mods" beside the worlds.
#pragma once
#include "CoreMinimal.h"

struct FMCMods { FString Loader, Version, Main; TArray<FString> Classes, Java, Extra; FString File; bool Any() const { return Loader.Len() > 0; } }; // Classes: its own jars; Java: arguments for Java; Extra: mods that the launcher brings along, like Fabric API; File: arguments that the installer of the loader has made
const FMCMods& MCMods();
FString MCMods_Folder(); TArray<FString> MCMods_Jars(); // where the mods lie; those that are there
FString MCMods_Trouble(const FString& Said); // out of what the world server has said: which mod is missing or broken, in the loader's own words; empty without mods
FString MCMods_AddressMark(); // Forge writes behind the address of a server that it is there: servers with Forge look for it, and then ask questions that only the hidden game can answer
bool MCMods_Command(const FString& Ours, const FString& Game, const FString& Ask, FString& Args); // what Java gets instead of our own start. Ours: mcownserver.jar; Game: the class path of the plain server; Ask: for our start. false: this loader cannot be started

// ---- blocks and items of mods. Their numbers come after those of the game itself; the tables about them are made once for every set of mods, by the server program inside the loader (Tools/ownserver, tables/Tables.java)
FString MCMods_Table(const TCHAR* File); // a table of Content/MCUnreal/Data, or the one made with these mods
struct FMCModItem { FString Name; int32 Stack = 64, Wear = 0, Rarity = 0; }; const TMap<int32, FMCModItem>& MCMods_Items(); int32 MCItem_Count(); int32 MCItem_Wear(int32 Item); // Count: how many kinds there are; Wear: how much it stands, 0: any

int32 MCMods_Number(const TCHAR* List, const FString& Name); // the number of a mod's thing in one of the game's lists, like "minecraft:menu"; -1: no mod here has it
struct FMCModPart { FString Name, Shape; }; const TMap<int32, FMCModPart>& MCMods_Parts(const TCHAR* List); // how mods write their values: "part" of an item, "value" of a creature; by number. Shape: in the letters of MCStacks.cpp, "!": nobody knows
struct FMCModCreature { FString Name, Like; int32 Same = 0; float Tall = 1, Wide = 0, High = 0; mutable FString Skin; mutable int32 LookedAt = -1; }; // Like: the creature of the game that it comes from; Same: so many of its values mean what they mean there; Tall: how large it is beside that one
const FMCModCreature* MCMods_Creature(int32 Type); FString MCMods_Skin(const FMCModCreature& C, const FString& Usual, bool bBaby); // the picture that the mod has for it, or Usual

// ---- what Fabric API says between a server and the game. Names, versions, lists, pages with data, packets in parts
bool MCMods_Hears(const FString& Channel, class FMCReader& R, bool bPlaying, TFunctionRef<void(const TCHAR* Channel, const TArray<uint8>& Data)> Answer, TFunctionRef<void(class FMCReader& Whole)> Joined, FString& Problem); // true: it was for us; Joined: gets a packet that came in parts; Problem: why it cannot go on
void MCMods_StartAgain(const FString& Server); bool MCMods_WantsAgain(); // a server that counts its things in another order: the launcher starts the game once more, with that order
