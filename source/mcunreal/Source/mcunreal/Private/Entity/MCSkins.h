// The pictures on players: skin, cape and wings, loaded once and kept.
#pragma once

#include "CoreMinimal.h"

class FMCReader; struct FNbtTag;

struct FMCSkin { FString Body, Cape, Elytra; bool bSlim = false; }; // PlayerSkin; picture names below Textures: "mob/player/slim/alex", "mob/skins/<hash>", "pk/<namespace>/<path>"; Cape and Elytra may be empty

struct FMCProfile
{
	FString Name; FGuid Id; bool bName = false, bId = false, bFull = false; FString Textures, Signature; // the "textures" property
	FString Body, Cape, Elytra; int32 Model = -1;                                                       // PlayerSkin.Patch, model 0 wide, 1 slim
	bool Dynamic() const { return !bFull && !bProperties && bName != bId; } bool bProperties = false;
	FGuid ProfileId() const;
	void Read(FMCReader& R); bool Read(const FNbtTag& T);                                               // the stream codec; the block entity and component form
};

FMCSkin MCSkin_OfPlayer(const FGuid& Id);                     // a player of the tab list: the default skin until the real one is here
void MCSkin_SetMine(const FString& Textures, const FString& Signature); // the own profile, asked for once at the start
bool MCSkin_Mine(FString& Textures, FString& Signature);      // false while it is not here
FMCSkin MCSkin_OfProfile(const FMCProfile& P);                // heads and mannequins, the same
FString MCSkin_Head(const FMCProfile& P);                     // a picture name for a head that stays the same when the real skin arrives
FString MCSkin_ProfileName(const FMCProfile& P);
bool MCSkin_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // of "mob/skins/..."; false when the name is another
FString MCEntity_DefaultSkin(const FGuid& Uuid);              // "player/slim/alex"
void MCSkin_Tick();                                           // once a client tick
