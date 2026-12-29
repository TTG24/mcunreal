// MCConnection.h: the talk with a server, from the first hello to the last word: reads every packet, keeps what it says, and sends what the player does.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCCrypto.h"
#include "UObject/NoExportTypes.h"
#include "MCTransport.h"
#include "MCBuffer.h"
#include "MCChunk.h"
#include "MCProtocol.h"
#include "MCDialog.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCHudState.h"
#include "MCConnection.generated.h"

UENUM()
enum class EMCNetState : uint8
{
	Disconnected,
	Handshake,
	Login,
	Configuration,
	Play,
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMCJoinedGame, const FString&, SpawnInfo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FOnMCTeleport, double, X, double, Y, double, Z, float, Yaw, float, Pitch);

// Plain (non-dynamic) delegates for chunk world data — FMCChunk is not a USTRUCT.
DECLARE_DELEGATE_OneParam(FMCOnChunkReceived, FMCChunk&&);
DECLARE_DELEGATE_TwoParams(FMCOnChunkForgotten, int32, int32);
DECLARE_DELEGATE_OneParam(FMCOnFarChunk, FMCChunk&&);
DECLARE_DELEGATE(FMCOnLevelDropped);
DECLARE_DELEGATE_FourParams(FMCOnBlockUpdated, int32, int32, int32, uint32);
DECLARE_DELEGATE_FourParams(FMCOnLightUpdated, int32, int32, const TArray<FMCSectionLight>&, const TArray<FMCSectionLight>&);

DECLARE_MULTICAST_DELEGATE_OneParam(FMCOnEntitySpawn, const FMCEntityRecord&);
DECLARE_DELEGATE_ThreeParams(FMCOnEntityPosition, int32, const FVector&, float); // Eid, MC pos, head yaw
DECLARE_DELEGATE_OneParam(FMCOnEntityTeleport, const FMCEntityRecord&);
DECLARE_DELEGATE_OneParam(FMCOnEntityRemove, int32);
// Typedef needed: the comma inside TMap<int32, FMCMetaValue> breaks the DECLARE_DELEGATE macro.
using FMCEntityMetaMap = TMap<int32, FMCMetaValue>;
DECLARE_DELEGATE_TwoParams(FMCOnEntityData, int32, const FMCEntityMetaMap&); // Eid, metadata
DECLARE_DELEGATE_TwoParams(FMCOnEntityHeadRot, int32, float); // Eid, target head yaw degrees

struct FMCSettle { int32 Raw = MIN_int32, Used = MIN_int32; double At = 0.0; }; int32 MCSettled(int32 Now, FMCSettle& S); // game thread: a value counts once it stood still for 600 ms
int32 MCRenderDistanceOption(); // options.renderDistance in chunks (mc.renderdistance)

UCLASS()
class UMCConnection : public UObject
{
	GENERATED_BODY()

public:
	UMCConnection();

	bool ConnectToServer(const FString& Host, uint16 Port, const FString& Username);
	void Disconnect(const FString& Reason);
	void ResolveCodeOfConduct(bool bAccepted, bool bChecked);
	void TickConnection();

	const FString& GetUsername() const { return Username; }
	FGuid GetProfileId() const { return ProfileId; }
	bool IsInPlay() const { return State == EMCNetState::Play; }
	bool IsConnected() const { return State != EMCNetState::Disconnected; }
	void DropLevel(); // clearClientLevel: sounds, particles, chunks and entities of the old level go

	// Send a play-state packet: id + body (body excludes the id varint)
	void SendPlayPacket(uint8 PacketId, const TArray<uint8>& Body);
	void SendConfigPacket(uint8 PacketId, const TArray<uint8>& Body);
	void SendLoginPacket(uint8 PacketId, const TArray<uint8>& Body);
	void SendResourcePackAction(const TArray<uint8>& PackId, int32 Action);

	// Raw send helpers used by higher layers
	void SendMovePlayerPosRot(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround);
	void SendMovePlayerPos(double X, double Y, double Z, bool bOnGround);
	void SendMovePlayerRot(float Yaw, float Pitch, bool bOnGround);
	void SendMovePlayerStatusOnly(bool bOnGround, bool bHorizontalCollision);
	// Player physics (Player/MCPhysics): the controller ticks movement and sends in the same step.
	bool bExternalMoveTick = false;
	bool bClientHorizontalCollision = false;
	enum EPlayerCommand : uint8 { CMD_STOP_SLEEPING, CMD_START_SPRINTING, CMD_STOP_SPRINTING, CMD_START_RIDING_JUMP, CMD_STOP_RIDING_JUMP, CMD_OPEN_INVENTORY, CMD_START_FALL_FLYING };
	void ReadSpawnInfo(class FMCReader& R);
	void SendPlayerCommand(EPlayerCommand Action, int32 Data = 0); // Data: the riding jump strength 0..100
	void SendPlayerInput(uint8 Packed);
	void SendPlayerAbilities(bool bFlying);
	void SendPlayerAction(uint8 Action, int32 PosX, int32 PosY, int32 PosZ, int8 Face, int32 Sequence);
	void SendUseItemsOn(int32 PosX, int32 PosY, int32 PosZ, int8 Face, uint8 Hand,
		float CursorX, float CursorY, float CursorZ, bool bInside, bool bWorldBorderHit, int32 Sequence);
	void SendSetCarriedItem(int16 SlotId);
	void SendContainerClick(int32 ContainerId, int32 StateId, int32 SlotNum, int8 ButtonNum,
		int32 ContainerInput, const TArray<TPair<int32, FMCHudState::FSlot>>& ChangedSlots,
		const FMCHudState::FSlot& Carried);
	void SendContainerClose(int32 ContainerId);
	void SendSetCreativeModeSlot(int16 SlotNum, const FMCHudState::FSlot& Stack);
	void SendContainerButtonClick(int32 ContainerId, int32 ButtonId);
	void SendContainerSlotStateChanged(int32 SlotId, int32 ContainerId, bool bEnabled);
	void SendRenameItem(const FString& Name);
	void SendSelectTrade(int32 TradeIndex);
	void SendSetBeacon(int32 PrimaryEncoded, int32 SecondaryEncoded);
	void SendPunch(); // ServerboundPunchPacket 0x2E — empty unit packet (26.4 replaced swing)
	void SendAttack(int32 Eid);
	void SendInteract(int32 Eid, uint8 Hand, double RelX, double RelY, double RelZ, bool bShift);
	void SendUseItem(uint8 Hand, int32 Sequence, float YRot, float XPitch);
	void SendChat(const FString& Message);
	void SendChatCommand(const FString& Command, bool bUnattended = false);
	void SendEditBook(int32 Slot, const TArray<FString>& Pages, bool bHasTitle, const FString& Title);
	void SendSignUpdate(int32 PosX, int32 PosY, int32 PosZ, bool bFront, const TArray<FString>& Lines);
	void SendSeenAdvancements(const FString& Tab, bool bClosed);
	void SendPlayerLoaded();
	void SendPingRequest(int64 Time);
	void SendClientCommand(int32 ActionOrdinal);
	void SendChunkBatchReceived(float DesiredChunksPerTick);
	void SendAcceptTeleportation(int32 TeleportId, double X, double Y, double Z, float Yaw, float Pitch);

	void SetClientTransform(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround);
	// One 20Hz game tick of position/rotation sending. Returns true if any packet was sent.
	bool TickSendPosition();
	int32 BeginPredictedAction();
	void SendPausePing(); // an empty tick for the paused own world: resets its read timeout
	int32 PortalCooldown = 0;
	void SetPlayerFromPacket(const FVector& Change, const FVector& ChangeDelta, float YRot, float XRot, int32 Relatives);
	void MoveOwnPlayer(const FVector& To);
	bool RidesOn(int32 Eid) const;
	bool bRegistriesNew = false;           // registry packets since the environment last read them
	int32 RemovedPlayerVehicleId = -1;
	void RetainKnownServerState(const FIntVector& P, uint32 State);
	bool UpdateKnownServerState(const FIntVector& P, uint32 State);
	void EndPredictionsUpTo(int32 Sequence);
	void ApplyServerBlock(int32 X, int32 Y, int32 Z, uint32 State);
	// Block state id at world block (X,Y,Z) via chunk lookup; 0 (air) if chunk unloaded.
	uint32 GetBlockStateAt(int32 X, int32 Y, int32 Z) const;
	bool IsInstabuild() const { return bInstabuild; } // PLAYER_ABILITIES bit3
	int32 PermLevel = 0;
	bool IsGameMaster() const { return PermLevel >= 2; }
	int32 DebugQueryTransactionId = -1;
	TFunction<void(const FNbtTag*)> DebugQueryCallback;
	void QueryEntityTag(int32 Eid, TFunction<void(const FNbtTag*)> Callback);
	void QueryBlockEntityTag(int32 X, int32 Y, int32 Z, TFunction<void(const FNbtTag*)> Callback);
	void TickDebugSubscription();
	// Debug: hex-dump the next N outbound frames (log "TXDUMP i (n bytes): ...").
	void StartFrameDump(int32 Count) { FrameDumpRemaining = Count; }

	UPROPERTY(BlueprintAssignable)
	FOnMCJoinedGame OnJoinedGame;

	UPROPERTY(BlueprintAssignable)
	FOnMCTeleport OnTeleport;

	// Chunk world events (bound by the world manager via the player controller)
	FMCOnChunkReceived OnChunkReceived;
	FMCOnChunkForgotten OnChunkForgotten;
	FMCOnFarChunk OnFarChunk; FMCOnLevelDropped OnLevelDropped; // beyond the server's distance (World/MCFarChunks.cpp)
	FMCOnBlockUpdated OnBlockUpdated;
	FMCOnLightUpdated OnLightUpdated;

	// Entity events (bound by the player controller)
	FMCOnEntitySpawn OnEntitySpawn;
	FMCOnEntityPosition OnEntityPosition;
	FMCOnEntityTeleport OnEntityTeleport;
	FMCOnEntityRemove OnEntityRemove;
	FMCOnEntityData OnEntityData;
	FMCOnEntityHeadRot OnEntityHeadRot;

	// Entity store: eid -> record (interpolation state + synched metadata), updated in
	// HandlePlayCb entity cases; TickSendPosition's 20Hz loop drives TickInterpolation via
	// the controller (see MCUnrealPlayerController::TickMcGame).
	FMCEntityStore EntityStore;
	FMCEntityRecord Self; // the own player: synched data, equipment, swings and events (position in GMCPlayer)

	// JoinGame data (filled on PLAY_CB_LOGIN)
	FString JoinGameSpawnDimension;
	int32 JoinGamePlayerId = 0;
	FVector JoinGameSpawnPos = FVector::ZeroVector;
	uint8 JoinGameGameType = MC264::GT_SURVIVAL;
	int32 JoinGameChunkRadius = 0;
	int32 JoinGameSimulationDistance = 0;
	int32 JoinGameSeaLevel = 0;
	int32 JoinGamePrevType = -1;

	// Registry data received during configuration (registry identifier -> parsed entries)
	TMap<FString, TArray<TPair<FString, FNbtTag>>> Registries;

	TArray<FMCDialogButton> ServerLinks;
	FString BugReportLink; // the link of the known type report_bug, for the disconnect screen

	FString ServerBrand;
	float GetAverageSentPackets() const { return AverageSentPackets; }
	float GetAverageReceivedPackets() const { return AverageReceivedPackets; }
	TArray<FString> CustomChatCompletions;
	TArray<TPair<FString, FString>> CustomReportDetails;
	double PingRttMs = -1;
	int32 ChunkCacheCenterX = 0, ChunkCacheCenterZ = 0;

	// Received chunks, keyed by (chunkX<<32)|uint32(chunkZ)
	// The chunks of the world manager, the only ones there are. Until 2026-12-28 the connection had a full copy of its own (170 MB at 32 chunks), and every change was written twice. Null before there is a world.
	struct FWorldChunks
	{
		static TMap<int64, FMCChunk>* Of; // set by UMCWorldManager
		FMCChunk* Find(int64 Key) const { return Of ? Of->Find(Key) : nullptr; } bool Contains(int64 Key) const { return Of && Of->Contains(Key); } int32 Num() const { return Of ? Of->Num() : 0; } TArray<int64> Keys() const { TArray<int64> K; if (Of) Of->GetKeys(K); return K; }
	};
	FWorldChunks Chunks;

	const TArray<uint8>& GetScratchCompressed() const { return ScratchCompressed; }
	bool IsPlayStateInboundCompressed() const { return bInboundCompression; }

	void GetClientTransform(double& X, double& Y, double& Z, float& Yaw, float& Pitch) const
	{
		X = ClientX; Y = ClientY; Z = ClientZ; Yaw = ClientYaw; Pitch = ClientPitch;
	}

	bool HasEnabledFeature(const FString& FeatureId) const { return EnabledFeatures.Contains(FeatureId); }

private:
	FMCTransport Transport; FMCSessionCrypto Crypto; bool bLoginWaits = false; void SendLoginKey();
	EMCNetState State = EMCNetState::Disconnected;
	FString Username;
	FGuid ProfileId;
	FString ServerHost;
	uint16 ServerPort = 0;
	bool bSeenCodeOfConduct = false;
	bool bSeenInsecureChatWarning = false;
	int32 CodeOfConductHash = 0;

	// Inbound stream buffer (raw bytes not yet consumed into frames)
	TArray<uint8> InBuf;
	int32 InBufCursor = 0;
	bool bAwaitingFramePayload = false;
	TArray<uint8> ScratchCompressed; // holds decompressed frame payload during dispatch

	// Compression (ConnectionOptionsPacket flags). Threshold -1 = disabled.
	int32 PendingCompressionThreshold = -1; // received via SetupCompression, applied on LoginFinished/ApplyOptions
	bool bInboundCompression = false;
	bool bOutboundCompression = false;
	int32 CompressionThreshold = -1;

	// Known packs echoed back during configuration (namespace, id, version)
	TArray<TTuple<FString, FString, FString>> KnownPacks;

	TArray<FString> EnabledFeatures;

	TMap<FString, TArray<uint8>> ServerCookies;
	bool bTransferring = false;
	int32 HandshakeIntent = MC264::IntentLogin;

	// Play-state client transform (authoritative position comes from server teleports + our move packets)
	int32 PendingTeleportId = -1;
	double ClientX = 0.0, ClientY = 0.0, ClientZ = 0.0;
	float ClientYaw = 0.0f, ClientPitch = 0.0f;
	bool bClientPositionValid = false;

	double XLast = 0.0, YLast = 0.0, ZLast = 0.0;
	float YRotLast = 0.0f, XRotLast = 0.0f;
	int32 PositionReminder = 0;
	bool bLastOnGround = true;
	bool bLastHorizontalCollision = false;
	bool bClientOnGround = true;
	// Move packet counters for the 10s heartbeat log (no per-packet spam)
	int32 MoveTotalCount = 0, MovePosRotCount = 0, MovePosCount = 0, MoveRotCount = 0, MoveStatusCount = 0;
	double MoveLogTimer = 0.0;
	int32 SentPackets = 0, ReceivedPackets = 0;
	float AverageSentPackets = 0, AverageReceivedPackets = 0;
	double PacketSecondAccum = 0.0;
	int64 BytesReceivedAccum = 0;
	double BandwidthTickAccum = 0.0;
	// 20Hz send accumulator (server expects ~20 position packets/sec; ticks run at frame rate)
	double MoveSendAccum = 0.0;
	double LastTickTime = 0.0;
	int32 FrameDumpRemaining = 0;

	int32 PredictionSequence = 0;
	struct FMCServerVerified { int32 Sequence = 0; uint32 State = 0; FVector PlayerPos = FVector::ZeroVector; };
	TMap<FIntVector, FMCServerVerified> ServerVerifiedStates;
	int32 LastTeleportSequence = -1;
	bool bInstabuild = false; // ClientboundPlayerAbilitiesPacket bit3 (instabuild)
	bool bInvulnerable = false;
	double ChunkBatchAggregatedNanos = 2000000.0; // :8 aggregatedNanosPerChunk initial
	int32 ChunkBatchOldWeight = 1;                // :9 oldSamplesWeight initial
	double ChunkBatchStartNanos = 0.0;
	float ChunkBatchDesired() const { return (float)(7000000.0 / ChunkBatchAggregatedNanos); }

	void ProcessInBuf();
	void ProcessFrame(const uint8* FrameData, int32 FrameSize);
	void DispatchPacket(EMCNetState ForState, uint8 PacketId, FMCReader& R);

	void HandleLoginCb(uint8 Id, FMCReader& R);
	void HandleConfigCb(uint8 Id, FMCReader& R);
	void HandlePlayCb(uint8 Id, FMCReader& R);

	void HandleTransfer(FMCReader& R);                       // ClientboundTransferPacket -> reconnect with intent TRANSFER (CCPLI:313-332)
	void HandleStoreCookie(FMCReader& R);                    // ClientboundStoreCookiePacket -> ServerCookies.Put (CCPLI:231-234)
	void HandleCookieRequest(FMCReader& R, uint8 SbId);      // ClientboundCookieRequestPacket -> ServerboundCookieResponsePacket (CCPLI:226-229)
	void HandleCustomPayloadBrand(FMCReader& R);             // ClientboundCustomPayloadPacket: minecraft:brand -> ServerBrand (CCPLI:165-176)
	void ReadServerLinksBody(FMCReader& R);                  // ClientboundServerLinksPacket body (CCPLI:241-256), play 0x8D + config 0x11
	void HandleResourcePackPush(FMCReader& R);
	void HandleResourcePackPop(FMCReader& R);

	void SendHandshakeAndHello(const FString& Host, uint16 Port, int32 Intent);
	void OnConnectFailed(const FString& Message, const FString& Host);
	int32 ConnectAttempt = 0;  // counts attempts, so that an old one that finishes late is dropped
	bool bConnecting = false; // lookup and connect run in the background
	void OnLoginFinished(FMCReader& R);
	void ApplyConnectionOptions(uint8 Options, bool bIn, bool bOut);
	void OnConfigurationFinished();
	void OnJoinGame(FMCReader& R);
	void SendClientInformation(uint8 PacketId);
	void SendBrandAndModList();
	void EchoKnownPacks();

	// Framing: [VarInt frameLen][frame payload]; frame payload = [VarInt dataLen][zlib(payload)|raw payload] when compressed
	void SendFramed(TArray<uint8>&& FramePayload);
	TArray<uint8> CompressPayload(const uint8* Data, int32 Size) const;
	bool DecompressPayload(const uint8* Data, int32 Size, int32 UncompressedLen, TArray<uint8>& Out) const;

	static FGuid DeriveOfflineProfileId(const FString& Name);
};