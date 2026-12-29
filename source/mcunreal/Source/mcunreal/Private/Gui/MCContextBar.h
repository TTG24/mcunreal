// MCContextBar.h — the contextual bar above the hotbar (MC 26.4 client).
// Ported from c264/net/minecraft/client/gui/contextualbar/{ContextualBar,ExperienceBar,JumpableVehicleBar,LocatorBar}.java,
// c264/net/minecraft/client/gui/Hud.java (nextContextualInfoState :1297-1311, extractHotbarAndDecorations :530-549),
// c264/net/minecraft/client/waypoints/ClientWaypointManager.java, m264/net/minecraft/world/waypoints/*.java and
// m264/net/minecraft/network/protocol/game/ClientboundTrackedWaypointPacket.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class FMCReader;

// One entity the locator bar can resolve an entity-id waypoint to (TrackedWaypoint.Vec3iWaypoint.position: level.getEntity(id)).
struct FMCContextEntity
{
	FGuid Id;                       // entity.getUUID()
	double EyeX = 0, EyeY = 0, EyeZ = 0;             // e.getEyePosition(partialTick)
	int32 BlockX = 0, BlockY = 0, BlockZ = 0;        // e.blockPosition()
};

// Per-frame HUD state the bar needs (Hud.java nextContextualInfoState :1297-1311 and the three bars).
struct FMCContextInput
{
	bool bHasExperience = false;             // gameMode.hasExperience() (Hud.java:1300)
	bool bRidingJumpable = false;            // player.jumpableVehicle() != null (Hud.java:1299)
	float JumpRidingScale = 0.f;             // player.getJumpRidingScale() (LocalPlayer.java:617-619)
	int32 JumpCooldown = 0;                  // jumpableVehicle.getJumpCooldown(), 0 when not riding (Hud.java:1293-1294 Optional.mapOrDefault)
	float XpProgress = 0.f;                  // player.experienceProgress (ExperienceBar.java:27)
	int32 XpLevel = 0;                       // player.experienceLevel (Hud.java:541)
	int32 XpDisplayStartTick = INT32_MIN;    // player.experienceDisplayStartTick (LocalPlayer.java:153)
	int32 TickCount = 0;                     // player.tickCount (Hud.java:1289)
	bool bHasCameraEntity = false;           // minecraft.getCameraEntity() != null (LocatorBar.java:39)
	FGuid CameraUuid;                        // cameraEntity.getUUID() (LocatorBar.java:46)
	double CamX = 0, CamY = 0, CamZ = 0;     // camera entity position: distanceSquared / getBlockY (TrackedWaypoint.java)
	double ViewX = 0, ViewY = 0, ViewZ = 0;  // gameRenderer.mainCamera().position(): yawAngleToCamera (TrackedWaypoint.java)
	float CamYaw = 0.f;                      // mainCamera.yaw() (LocatorBar.java:48)
	float CamPitch = 0.f;                    // mainCamera.xRot() (GameRenderer.java:793 projectHorizonToScreen)
	float Fov = 70.f;                        // mainCamera.getFov() (GameRenderer.java:802)
	float DepthFar = 512.f;                  // Camera.java:94 depthFar = max(renderDistance*4, cloudRange*16); feeds the swapped near/far projection (Projection.java:70-73)
	TArray<FMCContextEntity> Entities;       // level entities for entity-id waypoints (TrackedWaypoint.java Vec3iWaypoint.position)
};

// WaypointStyle record (c264/net/minecraft/client/resources/WaypointStyle.java:12): near/far distances + sprite list.
// Sprites hold the resolved spriteLocations ids (withPrefix "hud/locator_bar_dot/", WaypointStyle.java:29-31).
struct FMCWaypointStyle
{
	FString Key;                     // ResourceKey identifier as it arrives on the wire ("minecraft:default")
	int32 NearDistance = 128;        // WaypointStyle.DEFAULT_NEAR_DISTANCE :17
	int32 FarDistance = 332;         // WaypointStyle.DEFAULT_FAR_DISTANCE :18
	TArray<FString> Sprites;         // e.g. "hud/locator_bar_dot/default_0"
};

// One TrackedWaypoint as the client store holds it (m264/net/minecraft/world/waypoints/TrackedWaypoint.java).
struct FMCWaypoint
{
	bool bIsUuid = true;             // Either<UUID, String>: left UUID / right name (TrackedWaypoint.java:39, FriendlyByteBuf.writeEither :142-156)
	FGuid Id;                        // left: UUIDUtil.STREAM_CODEC (two big-endian longs)
	FString Name;                    // right: writeUtf
	FString Style = TEXT("minecraft/default"); // icon.style: ResourceKey.streamCodec = Identifier STRING_UTF8 (Identifier.java:20, Waypoint.java Icon.STREAM_CODEC)
	bool bHasColor = false;          // icon.color: ByteBufCodecs.optional(RGB_COLOR) (Waypoint.java Icon.STREAM_CODEC)
	int32 Color = 0;                 // RGB_COLOR decodes three bytes to ARGB.color(255, r, g, b) (ByteBufCodecs.java:259-263, ARGB.java:70-72)
	int32 Type = 1;                  // TrackedWaypoint.Type ordinal via readEnum varint: 0 EMPTY, 1 VEC3I, 2 CHUNK, 3 AZIMUTH (FriendlyByteBuf.java:375-377)
	int32 X = 0, Y = 0, Z = 0;       // VEC3I contents: three VarInts (Vec3iWaypoint)
	int32 ChunkX = 0, ChunkZ = 0;    // CHUNK contents: two VarInts (ChunkWaypoint)
	float Azimuth = 0.f;             // AZIMUTH contents: float radians (AzimuthWaypoint)
};

// ClientWaypointManager (c264/net/minecraft/client/waypoints/ClientWaypointManager.java) — the locator bar store.
struct FMCWaypoints
{
	TArray<FMCWaypoint> Waypoints;   // ConcurrentHashMap keyed by Either<UUID,String>; track = put by key (:17-19)
	TArray<FMCWaypointStyle> Styles; // optional WaypointStyleManager table override; empty -> built-in defaults + MISSING

	void Read(FMCReader& R);         // ClientboundTrackedWaypointPacket body, then apply (TRACK/UNTRACK/UPDATE)
	void Reset() { Waypoints.Reset(); }
	bool HasWaypoints() const { return Waypoints.Num() > 0; } // hasWaypoints() (ClientWaypointManager.java:29-31)
	const FMCWaypointStyle& GetStyle(const FString& Key) const; // getOrDefault(id, MISSING) (WaypointStyleManager.java:31-33)
};

// Hud.java:535-543 extractHotbarAndDecorations tail: contextual bar background, XP level text, locator render state.
void MCContextBar_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCContextInput& In, const FMCWaypoints& W);