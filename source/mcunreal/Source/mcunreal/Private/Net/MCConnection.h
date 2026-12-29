#pragma once

#include "CoreMinimal.h"
#include "Net/MCCrypto.h"
#include "UObject/NoExportTypes.h"
#include "MCTransport.h"
#include "MCBuffer.h"
#include "MCChunk.h"
#include "MCProtocol.h"
#include "MCDialog.h" // Q178: FMCMCActionButton server-links list (ClientboundServerLinksPacket 0x8D)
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
// WORLD GW5: ClientboundLightUpdatePacket (0x32) — chunk coords + the parsed per-section light
// layers (padded index space, same layout as FMCChunk::SkyLight/BlockLight). Fired from the
// dispatch case; the player controller binds it to UMCWorldManager::ApplyLightUpdate.
DECLARE_DELEGATE_FourParams(FMCOnLightUpdated, int32, int32, const TArray<FMCSectionLight>&, const TArray<FMCSectionLight>&);

// Entity events (TASK-P4). Fired from HandlePlayCb entity packet cases after the store has
// been updated; the player controller binds these to spawn/update/remove AMCEntityActor.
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
	// Q189: CodeOfConductScreen onResult (CodeOfConductScreen.java:46-57); bChecked = stopShowing.selected (CCS:49).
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
	// Q252: ServerboundResourcePackPacket (m264 ServerboundResourcePackPacket.java:18-21): writeUUID(16 raw bytes)
	// + writeEnum(Action ordinal). Sent by GMCServerPacks' reportUpdate/reportFinalResult (DownloadedPackSource.java:324-349).
	void SendResourcePackAction(const TArray<uint8>& PackId, int32 Action);

	// Raw send helpers used by higher layers
	void SendMovePlayerPosRot(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround);
	void SendMovePlayerPos(double X, double Y, double Z, bool bOnGround);
	void SendMovePlayerRot(float Yaw, float Pitch, bool bOnGround);
	// ServerboundMovePlayerPacket.StatusOnly (0x21): wire = [flags byte] only
	// (m264 ServerboundMovePlayerPacket.java :228-230 writeByte(packFlags); packFlags :22-33
	// bit0 onGround, bit1 horizontalCollision). Sent by LocalPlayer.sendPosition :311-312 only when
	// neither move nor rot fired and lastOnGround/lastHorizontalCollision changed.
	void SendMovePlayerStatusOnly(bool bOnGround, bool bHorizontalCollision);
	// Player physics (Player/MCPhysics): the controller ticks movement and sends in the same step.
	bool bExternalMoveTick = false;
	bool bClientHorizontalCollision = false;
	enum EPlayerCommand : uint8 { CMD_STOP_SLEEPING, CMD_START_SPRINTING, CMD_STOP_SPRINTING, CMD_START_RIDING_JUMP, CMD_STOP_RIDING_JUMP, CMD_OPEN_INVENTORY, CMD_START_FALL_FLYING };
	void ReadSpawnInfo(class FMCReader& R);
	void SendPlayerCommand(EPlayerCommand Action, int32 Data = 0); // Data: the riding jump strength 0..100
	void SendPlayerInput(uint8 Packed);
	void SendPlayerAbilities(bool bFlying);
	// ServerboundPlayerActionPacket: Action byte + BlockPos + direction byte + VarInt sequence.
	// Sequence semantics per c264 MultiPlayerGameMode.startPrediction (:285-291): increment
	// PredictionSequence and pass the new value (server acks via BLOCK_CHANGED_ACK).
	void SendPlayerAction(uint8 Action, int32 PosX, int32 PosY, int32 PosZ, int8 Face, int32 Sequence);
	// ServerboundUseItemOnPacket (m264 layout): InteractionHand byte + BlockHitResult
	// (BlockPos 3x int, Direction byte, cursor 3x float = hitLoc - blockPos, inside bool,
	// worldBorderHit bool) + VarInt sequence.
	void SendUseItemsOn(int32 PosX, int32 PosY, int32 PosZ, int8 Face, uint8 Hand,
		float CursorX, float CursorY, float CursorZ, bool bInside, bool bWorldBorderHit, int32 Sequence);
	void SendSetCarriedItem(int16 SlotId);
	// ServerboundContainerClickPacket (0x12; m264 ServerboundContainerClickPacket.java:14-45):
	// containerId VarInt + stateId VarInt + slotNum Short BE + buttonNum byte + containerInput
	// enum VarInt + VarInt changedCount + (Short slot + HashedStack)* + HashedStack carried.
	// HashedStack = optional(ActualItem); ActualItem = VarInt itemId + VarInt count +
	// HashedPatchMap (addedCount + entries + removedCount + entries — we send two zero VarInts).
	void SendContainerClick(int32 ContainerId, int32 StateId, int32 SlotNum, int8 ButtonNum,
		int32 ContainerInput, const TArray<TPair<int32, FMCHudState::FSlot>>& ChangedSlots,
		const FMCHudState::FSlot& Carried);
	// ServerboundContainerClosePacket (0x13): containerId VarInt (m264 :14-20).
	void SendContainerClose(int32 ContainerId);
	// Q134: ServerboundSetCreativeModeSlotPacket (m264 ServerboundSetCreativeModeSlotPacket.java:10-21):
	// slotNum Short BE + ItemStack OPTIONAL_UNTRUSTED_STREAM_CODEC (MCItemHash_WriteUntrusted). Wire id = GameProtocols.java:126
	// registration order 57 -> 0x39 (SET_CARRIED_ITEM 0x36 = order 54, GameProtocols.java:123).
	void SendSetCreativeModeSlot(int16 SlotNum, const FMCHudState::FSlot& Stack);
	// --- CONT3 senders (Gui/MCScreen menu-button dispatch) ---
	// ServerboundContainerButtonClickPacket (0x11): containerId VarInt + buttonId VarInt
	// (m264 ServerboundContainerButtonClickPacket STREAM_CODEC; sent by EnchantmentScreen
	// clickMenuButton, StonecutterScreen/LoomScreen recipe buttons, CrafterScreen).
	void SendContainerButtonClick(int32 ContainerId, int32 ButtonId);
	// ServerboundContainerSlotStateChangedPacket (0x14): VarInt slotId + VarInt containerId +
	// bool newState (CrafterScreen.java:1433-1438 -> MultiPlayerGameMode.handleSlotStateChanged
	// :572-574; menu.setSlotState prediction happens locally before the send).
	void SendContainerSlotStateChanged(int32 SlotId, int32 ContainerId, bool bEnabled);
	// ServerboundRenameItemPacket (0x31): writeUtf name = VarInt byte-length + UTF-8 bytes
	// (AnvilScreen.java onNameChanged; AbstractContainerScreen EditBox onValueChange).
	void SendRenameItem(const FString& Name);
	// ServerboundSelectTradePacket (0x34): VarInt item (MerchantScreen.selectTrade :1715-1721).
	void SendSelectTrade(int32 TradeIndex);
	// ServerboundSetBeaconPacket (0x35): MobEffect.STREAM_CODEC.apply(optional) x2 =
	// bool present + VarInt(registryId+1) each (BeaconScreen confirm; encodeEffect
	// BeaconMenu.java; holderRegistry ByteBufCodecs.java:693-702). Encoded 0 = none.
	void SendSetBeacon(int32 PrimaryEncoded, int32 SecondaryEncoded);
	void SendPunch(); // ServerboundPunchPacket 0x2E — empty unit packet (26.4 replaced swing)
	// --- TASK-COMBAT senders (JOB 2/3) ---
	// ServerboundAttackPacket (SB 0x01, m264 GameProtocols.java:64): [varint entityId] ONLY
	// (ServerboundAttackPacket.java record(int entityId)). Server handleAttack
	// (ServerGamePacketListenerImpl.java:1849-1875): range gate isWithinAttackRange 3.0 (:1858),
	// damage + knockback server-side; client also sends PUNCH 0x2E (Minecraft.java:1825-1826).
	void SendAttack(int32 Eid);
	// ServerboundInteractPacket (SB 0x1A): [varint entityId][varint InteractionHand enumCodec
	// (InteractionHand.java:10-13, MAIN=0/OFF=1)][LpVec3 location = hitLoc - entity pos, relative]
	// [bool usingSecondaryAction = shift] (m264 ServerboundInteractPacket.java; c264
	// MultiPlayerGameMode.interact :450 builds loc relative; ServerGamePacketListenerImpl
	// handleInteract :1879-1895 range gate 3.0 :1887).
	void SendInteract(int32 Eid, uint8 Hand, double RelX, double RelY, double RelZ, bool bShift);
	// ServerboundUseItemPacket (SB 0x43): [varint hand][varint sequence][float yRot][float xRot]
	// (m264 ServerboundUseItemPacket.java codec order; built at c264 MultiPlayerGameMode.useItem
	// :388 packet(hand, sequence, player.getYRot(), player.getXRot()); sequence from
	// startPredicting :285-291).
	void SendUseItem(uint8 Hand, int32 Sequence, float YRot, float XPitch);
	void SendChat(const FString& Message);
	// ServerboundChatCommandPacket (SB wire 0x07, m264 GameProtocols.java:70 SERVERBOUND_CHAT_COMMAND):
	// codec = [utf command] ONLY (ServerboundChatCommandPacket.java:13-20: readUtf/writeUtf, default
	// max 32767) — no lastSeen, no signature. Server handleChatCommand (ServerGamePacketListenerImpl
	// :1566-1571) has no gates: performUnsignedChatCommand -> Commands.performCommand.
	void SendChatCommand(const FString& Command, bool bUnattended = false);
	// --- Q77 book/sign/advancements senders ---
	// ServerboundEditBookPacket (SB wire 0x18 = GameProtocols.java:93 SERVERBOUND_EDIT_BOOK
	// minus 69): [varint slot][list(100) of stringUtf8(1024) pages = varint count + per-page
	// varint byte-length + UTF-8][optional title = bool present + stringUtf8(32)]
	// (m264 ServerboundEditBookPacket.java:12-20).
	void SendEditBook(int32 Slot, const TArray<FString>& Pages, bool bHasTitle, const FString& Title);
	// ServerboundSignUpdatePacket (SB wire 0x3E = GameProtocols.java:131 minus 69):
	// [BlockPos.STREAM_CODEC = single packed BE long via writeBlockPos (FriendlyByteBuf.java:305-307,
	// BlockPos.asLong :103-107)][fixedSizeList(4) stringUtf8(384) lines = varint len + UTF-8 x4]
	// [SignTextSlot enum ordinal byte: BACK=0 FRONT=1] (m264 ServerboundSignUpdatePacket.java:12-22).
	void SendSignUpdate(int32 PosX, int32 PosY, int32 PosZ, bool bFront, const TArray<FString>& Lines);
	// ServerboundSeenAdvancementsPacket (SB wire 0x33 = GameProtocols.java:120 minus 69):
	// [byte action enum: OPENED_TAB=0 CLOSED_SCREEN=1] + writeIdentifier utf "namespace:path"
	// only when OPENED_TAB (m264 ServerboundSeenAdvancementsPacket.java:40-45). bClosed = CLOSED_SCREEN.
	void SendSeenAdvancements(const FString& Tab, bool bClosed);
	void SendPlayerLoaded();
	// ServerboundPingRequestPacket (0x26): [long time]. Server handlePingRequest
	// (ServerGamePacketListenerImpl :1839) replies ClientboundPongResponsePacket (CB wire 0x40).
	void SendPingRequest(int64 Time);
	// ServerboundClientCommandPacket (0x0C): [varint action enum ordinal]. Action 0 = PERFORM_RESPAWN
	// (m264 ServerboundClientCommandPacket.Action: PERFORM_RESPAWN, REQUEST_STATS, REQUEST_GAMERULE_VALUES).
	// Server handleClientCommand (:1929): health<=0 -> PlayerList.respawn + restartClientLoadTimerAfterRespawn
	// (waitingForRespawn=false, clientLoadedTimeoutTimer=60) -> unfreezes hasClientLoaded() movement gating.
	void SendClientCommand(int32 ActionOrdinal);
	void SendChunkBatchReceived(float DesiredChunksPerTick);
	void SendAcceptTeleportation(int32 TeleportId, double X, double Y, double Z, float Yaw, float Pitch);

	// --- Position sending, exact replica of c264 LocalPlayer.sendPosition (:305-345) ---
	// Set the authoritative client transform (MC space). Called by the controller each tick.
	void SetClientTransform(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround);
	// One 20Hz game tick of position/rotation sending. Returns true if any packet was sent.
	bool TickSendPosition();
	// Begin a client-side predicted block action: increments the sequence counter
	// (MultiPlayerGameMode.startPredicting c264 :285-291) and registers it as pending-ack.
	int32 BeginPredictedAction();
	void SendPausePing(); // an empty tick for the paused own world: resets its read timeout
	// ClientboundRespawnPacket spawn info portal cooldown: CommonPlayerSpawnInfo.portalCooldown, set via
	// LocalPlayer.setPortalCooldown (ClientPacketListener.handleRespawn :1252); FMCHud::Tick counts it down.
	int32 PortalCooldown = 0;
	// ClientPacketListener.setValuesFromPositionPacket (:752-775) for the own player.
	void SetPlayerFromPacket(const FVector& Change, const FVector& ChangeDelta, float YRot, float XRot, int32 Relatives);
	void MoveOwnPlayer(const FVector& To); // Entity.setPos of the own player outside its tick
	bool RidesOn(int32 Eid) const;         // Entity.hasIndirectPassenger(player)
	bool bRegistriesNew = false;           // registry packets since the environment last read them
	int32 RemovedPlayerVehicleId = -1;     // ClientPacketListener.java:379, -1 = empty
	// BlockStatePredictionHandler (c264 multiplayer/prediction): what the server says about the blocks a predicted action changed here.
	void RetainKnownServerState(const FIntVector& P, uint32 State);     // :28-37, called before the own change is written
	bool UpdateKnownServerState(const FIntVector& P, uint32 State);     // :39-47: the server's update waits for the end of the prediction
	void EndPredictionsUpTo(int32 Sequence);                            // :49-62
	void ApplyServerBlock(int32 X, int32 Y, int32 Z, uint32 State);     // Level.setBlock with the server's state: both copies, sound, pistons
	// Block state id at world block (X,Y,Z) via chunk lookup; 0 (air) if chunk unloaded.
	uint32 GetBlockStateAt(int32 X, int32 Y, int32 Z) const;
	bool IsInstabuild() const { return bInstabuild; } // PLAYER_ABILITIES bit3
	// Q134: client permission level 0..4 from ClientboundEntityEvent 24..28 (LocalPlayer.java:516-531
	// -> LevelBasedPermissionSet; Permissions.COMMANDS_GAMEMASTER = level >= 2, PermissionLevel.java:11-15).
	// Drives CreativeModeInventoryScreen.hasPermissions (CMIS.java:222-224) for the OP_BLOCKS tab.
	int32 PermLevel = 0;
	bool IsGameMaster() const { return PermLevel >= 2; } // canUseGameMasterBlocks permission half (Player.java:1849-1851)
	// --- Q380: DebugQueryHandler (c264/DebugQueryHandler.java:11-44) — the F3+I server tag query ---
	// transactionId starts -1 (:13); startTransaction (:30-33) stores the single callback (:14) and returns ++transactionId.
	// handleResponse (:20-28): id match && callback != null -> callback.accept(tag), callback = null, true; else false
	// (CL.java:1621-1623 then logs "Got unhandled response to tag query {}").
	int32 DebugQueryTransactionId = -1;
	TFunction<void(const FNbtTag*)> DebugQueryCallback;
	void QueryEntityTag(int32 Eid, TFunction<void(const FNbtTag*)> Callback);                   // :35-38: stores the callback, sends ServerboundEntityTagQueryPacket (SB 0x1F)
	void QueryBlockEntityTag(int32 X, int32 Y, int32 Z, TFunction<void(const FNbtTag*)> Callback); // :40-43: stores the callback, sends ServerboundBlockEntityTagQueryPacket (SB 0x02)
	// ClientDebugSubscriber.tick (c264/multiplayer/ClientDebugSubscriber.java:74-98): sends ServerboundDebugSubscriptionRequestPacket (SB 0x17)
	// when the wanted subscriptions change; the state and the received values are GMCDebugValues (Net/MCDebugValues.h).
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
	int32 JoinGamePrevType = -1; // CommonPlayerSpawnInfo.previousGameType, -1 none

	// Registry data received during configuration (registry identifier -> parsed entries)
	TMap<FString, TArray<TPair<FString, FNbtTag>>> Registries;

	// Q178: ClientboundServerLinksPacket (0x8D) -> handleServerLinks (ClientCommonPacketListenerImpl.java:241-256)
	// keeps the list; ServerLinksDialogScreen.java:23-25 turns each entry into an ActionButton
	// (Label = displayName, StaticAction(OpenUrl(link))). FMCGameScreens::ShowDialog hands it to
	// FMCDialogScreen::ServerLinks before Open.
	TArray<FMCMCActionButton> ServerLinks;
	FString BugReportLink; // the link of the known type report_bug, for the disconnect screen

	// Q244: serverBrand (ClientCommonPacketListenerImpl.java:92, set from the minecraft:brand payload :169-171),
	// kept for the F3 screen (DebugEntryTps.java:51-53 quotes it in the TPS entry).
	FString ServerBrand;
	// Q268: packet counters averaged per second like Connection.tickSecond (:374-379), exposed via the
	// getAverageSentPackets/getAverageReceivedPackets getters (:624-630) for the F3 Packets fact (DebugEntryTps.java:27-28,60).
	float GetAverageSentPackets() const { return AverageSentPackets; }
	float GetAverageReceivedPackets() const { return AverageReceivedPackets; }
	// Q244: ClientSuggestionContext.customCompletionSuggestions (ClientSuggestionContext.java:47, HashSet<String>),
	// modified by ClientboundCustomChatCompletionsPacket (modifyCustomCompletions :200-212: ADD/REMOVE/SET).
	TArray<FString> CustomChatCompletions;
	// Q306: ClientboundCustomReportDetailsPacket (play 0x8C) -> CCPLI.handleCustomReportDetails (:236-239) stores the
	// map used by the crash report's "Custom Server Details" category (CCPLI.java:371-373). Key stringUtf8(128),
	// value stringUtf8(4096), max 32 pairs (ClientboundCustomReportDetailsPacket.java:12-17).
	TArray<TPair<FString, FString>> CustomReportDetails;
	// Q306: PingDebugMonitor.onPongReceived (PingDebugMonitor.java:21-23): delayTimer.logSample(Util.getMillis() -
	// packet.time()) in ms, fed from ClientboundPongResponsePacket (play 0x40); -1 = no sample yet.
	double PingRttMs = -1;
	// Q306: ClientboundSetChunkCacheCenterPacket (play 0x61) -> level.getChunkSource().updateViewCenter(x, z)
	// (ClientPacketListener.java:2284-2287), chunk coords. P has no ChunkSource, so the center is only stored.
	int32 ChunkCacheCenterX = 0, ChunkCacheCenterZ = 0;

	// Received chunks, keyed by (chunkX<<32)|uint32(chunkZ)
	// The chunks of the world manager, the only ones there are. Until 2026-12-28 the connection had a full copy of its own (170 MB at 32 chunks), and every change was written twice. Null before there is a world.
	struct FWorldChunks
	{
		static TMap<int64, FMCChunk>* Of; // set by UMCWorldManager
		FMCChunk* Find(int64 Key) const { return Of ? Of->Find(Key) : nullptr; } bool Contains(int64 Key) const { return Of && Of->Contains(Key); } int32 Num() const { return Of ? Of->Num() : 0; } TArray<int64> Keys() const { TArray<int64> K; if (Of) Of->GetKeys(K); return K; }
	};
	FWorldChunks Chunks;

	// TEXA4 run46 wire bridge (TASK-TEXA4): MCWorldManager's tick reads the most-recent
	// decompressed play payload from here to parse the per-entity periodic 0x78 packets
	// (Paper 26.4 sends no ClientboundAddEntityPacket to this client at all — see the
	// bridge comment in MCWorldManager.cpp). Holds the decompressed frame body whenever
	// inbound compression is active (Setup compression threshold=256 on this server);
	// read-only, never written here.
	const TArray<uint8>& GetScratchCompressed() const { return ScratchCompressed; }
	bool IsPlayStateInboundCompressed() const { return bInboundCompression; }

	// P6M: read access to the replicated client transform for the F3 debug overlay
	// (Gui/MCHudWidget.cpp) — fields below stay private.
	void GetClientTransform(double& X, double& Y, double& Z, float& Yaw, float& Pitch) const
	{
		X = ClientX; Y = ClientY; Z = ClientZ; Yaw = ClientYaw; Pitch = ClientPitch;
	}

	// Q418: read access to the enabled feature flags for Gui/MCOptionsList.cpp (rotateWithMinecart)
	// — the field below stays private.
	bool HasEnabledFeature(const FString& FeatureId) const { return EnabledFeatures.Contains(FeatureId); }

private:
	FMCTransport Transport; FMCSessionCrypto Crypto; bool bLoginWaits = false; void SendLoginKey();
	EMCNetState State = EMCNetState::Disconnected;
	FString Username;
	FGuid ProfileId;
	// Q189 code of conduct (ClientConfigurationPacketListenerImpl.java):
	FString ServerHost;               // typed address of this connection; the hash is stored per server-list entry (ServerData.java:92-98)
	uint16 ServerPort = 0;
	bool bSeenCodeOfConduct = false;  // seenCodeOfConduct (:56, duplicate check :139-143)
	bool bSeenInsecureChatWarning = false; // CCPLI.seenInsecureChatWarning (:101): a fresh listener starts false (CHPLI.java:111 transferState null), a transfer carries it over (CCPLI.java:330)
	int32 CodeOfConductHash = 0;      // String.hashCode of the received text (:145)

	// Inbound stream buffer (raw bytes not yet consumed into frames)
	TArray<uint8> InBuf;
	int32 InBufCursor = 0;
	// True while a frame varint has been consumed but its payload is not fully buffered yet.
	// The outer-tick prefix trim must not fire in this state: removing [0, InBufCursor) would
	// discard the partial payload of the pending frame and desync every subsequent varint read
	// (run-8 LANG2: BIGFRAME len=996911 at cursor=70744 > 65536 got trimmed mid-frame, next
	// varint landed mid-payload -> len=117568929 -> "frame too large" disconnect right after tp8).
	bool bAwaitingFramePayload = false;
	TArray<uint8> ScratchCompressed; // holds decompressed frame payload during dispatch

	// Compression (ConnectionOptionsPacket flags). Threshold -1 = disabled.
	int32 PendingCompressionThreshold = -1; // received via SetupCompression, applied on LoginFinished/ApplyOptions
	bool bInboundCompression = false;
	bool bOutboundCompression = false;
	int32 CompressionThreshold = -1;

	// Known packs echoed back during configuration (namespace, id, version)
	TArray<TTuple<FString, FString, FString>> KnownPacks;

	// ClientConfigurationPacketListenerImpl.enabledFeatures (CfgPLI.java:51, set by handleEnabledFeatures :90-92
	// from ClientboundUpdateEnabledFeaturesPacket): the "namespace:path" identifiers of the enabled feature flags.
	TArray<FString> EnabledFeatures;

	// Q244: serverCookies (ClientCommonPacketListenerImpl.java:97, Map<Identifier, byte[]>); stored by
	// ClientboundStoreCookiePacket (CCPLI:231-234), answered by ClientboundCookieRequestPacket (CCPLI:226-229).
	// Carried across a transfer via TransferState (CCPLI:330 -> ClientHandshakePacketListenerImpl.java:109).
	TMap<FString, TArray<uint8>> ServerCookies;
	// Q244: isTransferring (CCPLI:95, set in handleTransfer :314); HandshakeIntent = the ClientIntent of the
	// next handshake (Connection.java:256: transfer ? TRANSFER : LOGIN), consumed by SendHandshakeAndHello.
	bool bTransferring = false;
	int32 HandshakeIntent = MC264::IntentLogin;

	// Play-state client transform (authoritative position comes from server teleports + our move packets)
	int32 PendingTeleportId = -1;
	double ClientX = 0.0, ClientY = 0.0, ClientZ = 0.0;
	float ClientYaw = 0.0f, ClientPitch = 0.0f;
	bool bClientPositionValid = false;

	// Last-sent state for LocalPlayer.sendPosition replica (c264 LocalPlayer.java :305-345):
	// xLast/yLast/zLast/yRotLast/xRotLast + positionReminder; move when deltaSq > (2e-4)^2
	// or positionReminder >= 20 (:313-314); reset on send (:330).
	double XLast = 0.0, YLast = 0.0, ZLast = 0.0;
	float YRotLast = 0.0f, XRotLast = 0.0f;
	int32 PositionReminder = 0;
	bool bLastOnGround = true;
	bool bLastHorizontalCollision = false;
	// Current onGround flag from the client gravity sim (controller TickMcGame). Feeds the
	// Pos/PosRot/Rot flags byte and the StatusOnly change-detection (LocalPlayer.sendPosition :311).
	bool bClientOnGround = true;
	// Move packet counters for the 10s heartbeat log (no per-packet spam)
	int32 MoveTotalCount = 0, MovePosRotCount = 0, MovePosCount = 0, MoveRotCount = 0, MoveStatusCount = 0;
	double MoveLogTimer = 0.0;
	// Q268: Connection.java:76-79 sentPackets/receivedPackets (per-second counts) + averageSent/ReceivedPackets (EMA)
	int32 SentPackets = 0, ReceivedPackets = 0;
	float AverageSentPackets = 0, AverageReceivedPackets = 0;
	double PacketSecondAccum = 0.0; // wall-clock stand-in for Connection.tick's 20-tick cadence (:365-367)
	// Q392: BandwidthDebugMonitor (m264/network/BandwidthDebugMonitor.java): bytesReceived (:7) accumulates in the frame
	// decoder (Varint21FrameDecoder.java:56-58) and every Connection.tick (:369-371) logs getAndSet(0) to the bandwidth logger
	int64 BytesReceivedAccum = 0;
	double BandwidthTickAccum = 0.0; // wall-clock stand-in for Connection.tick's 20 Hz cadence, like PacketSecondAccum
	// 20Hz send accumulator (server expects ~20 position packets/sec; ticks run at frame rate)
	double MoveSendAccum = 0.0;
	double LastTickTime = 0.0;
	int32 FrameDumpRemaining = 0;

	// Block prediction (c264 BlockStatePredictionHandler): currentSequenceNr starts 0,
	// startPredicting() increments then the packet carries the new value (:285-291 MultiPlayerGameMode).
	int32 PredictionSequence = 0;
	struct FMCServerVerified { int32 Sequence = 0; uint32 State = 0; FVector PlayerPos = FVector::ZeroVector; }; // ServerVerifiedState (:82-105)
	TMap<FIntVector, FMCServerVerified> ServerVerifiedStates;
	int32 LastTeleportSequence = -1; // BlockStatePredictionHandler.lastTeleportSequence (:26); onTeleport sets it to currentSequenceNr (:67-69)
	bool bInstabuild = false; // ClientboundPlayerAbilitiesPacket bit3 (instabuild)
	bool bInvulnerable = false; // ClientboundPlayerAbilitiesPacket bit0 -> abilities.invulnerable (ClientPacketListener.java:1956)
	// ChunkBatchSizeCalculator.java:8-10 replica: measured chunk streaming rate replaces the fixed 50.
	double ChunkBatchAggregatedNanos = 2000000.0; // :8 aggregatedNanosPerChunk initial
	int32 ChunkBatchOldWeight = 1;                // :9 oldSamplesWeight initial
	double ChunkBatchStartNanos = 0.0;            // :10 chunkBatchStartTime = Util.getNanos()
	float ChunkBatchDesired() const { return (float)(7000000.0 / ChunkBatchAggregatedNanos); } // :26-28 getDesiredChunksPerTick

	void ProcessInBuf();
	void ProcessFrame(const uint8* FrameData, int32 FrameSize);
	void DispatchPacket(EMCNetState ForState, uint8 PacketId, FMCReader& R);

	void HandleLoginCb(uint8 Id, FMCReader& R);
	void HandleConfigCb(uint8 Id, FMCReader& R);
	void HandlePlayCb(uint8 Id, FMCReader& R);

	// Q244 common-phase packet handlers (identical codec in login/config/play):
	void HandleTransfer(FMCReader& R);                       // ClientboundTransferPacket -> reconnect with intent TRANSFER (CCPLI:313-332)
	void HandleStoreCookie(FMCReader& R);                    // ClientboundStoreCookiePacket -> ServerCookies.Put (CCPLI:231-234)
	void HandleCookieRequest(FMCReader& R, uint8 SbId);      // ClientboundCookieRequestPacket -> ServerboundCookieResponsePacket (CCPLI:226-229)
	void HandleCustomPayloadBrand(FMCReader& R);             // ClientboundCustomPayloadPacket: minecraft:brand -> ServerBrand (CCPLI:165-176)
	void ReadServerLinksBody(FMCReader& R);                  // ClientboundServerLinksPacket body (CCPLI:241-256), play 0x8D + config 0x11
	void HandleResourcePackPush(FMCReader& R);               // Q252: ClientboundResourcePackPushPacket, config 0x09 / play 0x53 -> CCPLI.handleResourcePackPush (:180-196); the feedback id follows the current phase (State)
	void HandleResourcePackPop(FMCReader& R);                // Q252: ClientboundResourcePackPopPacket, config 0x08 / play 0x52 -> CCPLI.handleResourcePackPop (:198-201)

	void SendHandshakeAndHello(const FString& Host, uint16 Port, int32 Intent);
	// Lookup or connecting failed (ConnectScreen.java:40-42, :108-114, :150-160): back to the menu with the reason.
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