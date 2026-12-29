#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h" // FMCReader, FNbtTag

// Filled maps: ClientboundMapItemDataPacket payload applied to client-side map state.
// Wire order: mapId (VarInt), scale (byte), locked (bool), Optional<List<MapDecoration>>, Optional<MapPatch>
// (ClientboundMapItemDataPacket.java:19-31).

struct FMCMapDecoration
{
	FString Sprite; // MapDecoration.getSpriteLocation() = type assetId (MapDecoration.java:31-33)
	int8 X = 0, Y = 0, Rot = 0; // byte fields (MapDecoration.java:16-21); rot masked &15 in ctor (:28);
	// map pixels = x/2+64, y/2+64, rotation degrees = rot*360/16 (MapRenderer.java:50-51)
	bool bRenderOnFrame = false; // type.showOnItemFrame (MapDecoration.java:35-37), gate at MapRenderer.java:48
	FNbtTag Name; // optional Component name (MapDecoration.java:22), drawn as text at MapRenderer.java:66-77
	bool bHasName = false;
};

struct FMCMap
{
	uint8 Scale = 0; // packet scale byte (ClientboundMapItemDataPacket.java:23)
	bool bLocked = false; // :24
	TArray<uint8> Colors; // 128*128 packed map ids, index x + y*128 (MapItemSavedData.java:70, :449-451)
	TArray<FMCMapDecoration> Decorations; // addClientSideDecorations: clear + put "icon-"+i (:454-465)
	int32 Id = -1;
	int32 Revision = 0; // client-side change counter, bumped per received packet; not in Java

	FMCMap() { Colors.SetNumZeroed(128 * 128); } // createForClient: fresh zeroed colors (MapItemSavedData.java:147-149)
};

// Reads one ClientboundMapItemDataPacket payload and applies it to the store keyed by map id.
void MCMap_Read(FMCReader& R);

// Filled map by MapId (MapId.STREAM_CODEC = VarInt, MapId.java:19), null if unseen.
const FMCMap* MCMap_Find(int32 Id);

// Packed id -> ARGB: id = packed>>2, brightness = packed&3 (MapColor.getColorFromPackedId, MapColor.java:135-138).
uint32 MCMap_Argb(uint8 Packed);

// 128*128 FColor row-major (index x + y*128) per MapTextureManager.java:95-99.
void MCMap_Pixels(const FMCMap& M, TArray<FColor>& Out);