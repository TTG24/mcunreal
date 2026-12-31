// MCStacks.h: a stack of items as it comes in a packet: how many, what, and the parts (components) that make it differ from a fresh one.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

struct FMCEquipItem;
class UMCConnection;
using FMCRegistries = TMap<FString, TArray<TPair<FString, FNbtTag>>>;

// All: the registries of the server; null = the numbers of the game itself. False: the packet cannot be read any further.
bool MCStack_Read(FMCReader& R, const FMCRegistries* All, FMCHudState::FSlot& Out);                      // also an empty one
bool MCStack_ReadPrice(FMCReader& R, const FMCRegistries* All, FMCHudState::FSlot& Out);                 // what a trader asks for: item, count, parts it must have
bool MCStack_FromPatch(const FMCRegistries* All, int32 Item, int32 Count, const TArray<uint8>& Patch, FMCHudState::FSlot& Out);
bool MCConnection_StackFromPatch(const UMCConnection* Conn, int32 Item, int32 Count, const TArray<uint8>& Patch, FMCHudState::FSlot& Out);
bool MC_ReadItemPatch(FMCReader& R, const FMCRegistries* All, FMCEquipItem* Out);                        // the parts alone; Out may be null
bool MC_RecipeSkipTemplate(FMCReader& R, int32& Item, int32& Count);
bool MCStack_SkipShape(FMCReader& R, const FString& Shape); // goes over a value of a mod (MCMods_Parts)
bool MCStack_SkipPart(FMCReader& R, int32 Id);                                                           // goes over one part, by the numbers of the game itself
