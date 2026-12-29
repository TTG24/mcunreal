#pragma once

// Minecraft Java 26.4.1 protocol constants. The version stands only here; what 26.4.1 changed: dev/results/changes-26.4.1.md.
// Sources: version.json in client-26.4.1.jar (protocol 779, data 5141); packets, blocks and registries are those of 26.4 (official reports compared),
// LoginProtocols/HandshakeProtocols/ConfigurationProtocols/GameProtocols in m264 source,
// packet ID order extracted from ProtocolInfoBuilder addPacket sequences.

#define MC_VERSION_NAME TEXT("26.4.1")

namespace MC264
{
	constexpr int32 ProtocolVersion = 779;
	constexpr int32 DataVersion = 5141;
	constexpr int32 BrandMaxLen = 256;

	// Handshake (serverbound only)
	enum EHandshakeSb : uint8
	{
		HS_CLIENT_INTENTION = 0x00,
	};

	// ClientIntent (handshake field): STATUS=1, LOGIN=2, TRANSFER=3 (m264 ClientIntent.java:11,31)
	constexpr int32 IntentLogin = 2;
	// Connection.java:256: initiateServerboundConnection(..., transfer ? ClientIntent.TRANSFER : ClientIntent.LOGIN)
	constexpr int32 IntentTransfer = 3;

	// Login state — serverbound IDs
	enum ELoginSb : uint8
	{
		LOGIN_SB_HELLO = 0x00,
		LOGIN_SB_KEY = 0x01,
		LOGIN_SB_CUSTOM_QUERY_ANSWER = 0x02,
		LOGIN_SB_LOGIN_ACKNOWLEDGED = 0x03,
		LOGIN_SB_COOKIE_RESPONSE = 0x04,
		LOGIN_SB_OPTIONS_APPLIED = 0x05,
	};

	// Login state — clientbound IDs
	enum ELoginCb : uint8
	{
		LOGIN_CB_LOGIN_DISCONNECT = 0x00,
		LOGIN_CB_KEY = 0x01,
		LOGIN_CB_LOGIN_FINISHED = 0x02,
		LOGIN_CB_SETUP_COMPRESSION = 0x03,
		LOGIN_CB_CUSTOM_QUERY = 0x04,
		LOGIN_CB_COOKIE_REQUEST = 0x05,
		LOGIN_CB_APPLY_OPTIONS = 0x06,
	};

	// Connection option flags (ConnectionOptionsPacket)
	constexpr uint8 OptFlagEncryption = 1;
	constexpr uint8 OptFlagCompression = 2;

	// Configuration state — serverbound IDs
	enum EConfigSb : uint8
	{
		CFG_SB_CLIENT_INFORMATION = 0x00,
		CFG_SB_COOKIE_RESPONSE = 0x01,
		CFG_SB_CUSTOM_PAYLOAD = 0x02,
		CFG_SB_FINISH_CONFIGURATION = 0x03,
		CFG_SB_KEEP_ALIVE = 0x04,
		CFG_SB_PONG = 0x05,
		CFG_SB_RESOURCE_PACK = 0x06,
		CFG_SB_SELECT_KNOWN_PACKS = 0x07,
		CFG_SB_CUSTOM_CLICK_ACTION = 0x08,
		CFG_SB_ACCEPT_CODE_OF_CONDUCT = 0x09,
	};

	// Configuration state — clientbound IDs
	enum EConfigCb : uint8
	{
		CFG_CB_COOKIE_REQUEST = 0x00,
		CFG_CB_CUSTOM_PAYLOAD = 0x01,
		CFG_CB_DISCONNECT = 0x02,
		CFG_CB_FINISH_CONFIGURATION = 0x03,
		CFG_CB_KEEP_ALIVE = 0x04,
		CFG_CB_PING = 0x05,
		CFG_CB_RESET_CHAT = 0x06,
		CFG_CB_REGISTRY_DATA = 0x07,
		CFG_CB_RESOURCE_PACK_POP = 0x08,
		CFG_CB_RESOURCE_PACK_PUSH = 0x09,
		CFG_CB_POST_EFFECTS = 0x0A,
		CFG_CB_STORE_COOKIE = 0x0B,
		CFG_CB_TRANSFER = 0x0C,
		CFG_CB_UPDATE_ENABLED_FEATURES = 0x0D,
		CFG_CB_UPDATE_TAGS = 0x0E,
		CFG_CB_SELECT_KNOWN_PACKS = 0x0F,
		CFG_CB_CUSTOM_REPORT_DETAILS = 0x10,
		CFG_CB_SERVER_LINKS = 0x11,
		CFG_CB_CLEAR_DIALOG = 0x12,
		CFG_CB_SHOW_DIALOG = 0x13,
		CFG_CB_CODE_OF_CONDUCT = 0x14,
		CFG_CB_COMMANDS = 0x15,
	};

	// Play state — selected serverbound IDs.
	// IDs = 0-based addPacket registration order in m264 GameProtocols.java (SERVERBOUND section,
	// counted programmatically: 69 entries; withBundlePacket delimiter takes id 0 and the bundle
	// packet itself takes no id). Verified 2026-12 B123 run.
	enum EPlaySb : uint8
	{
		PLAY_SB_ACCEPT_TELEPORTATION = 0x00,
		PLAY_SB_ATTACK = 0x01,
		PLAY_SB_CHAT = 0x09,
		// m264 GameProtocols.java:70 SERVERBOUND_CHAT_COMMAND (0-based addPacket order, SB template :61
		// has NO bundle entry — ACCEPT_TELEPORTATION is 0x00): 0x07 = CHAT_COMMAND, 0x09 = CHAT.
		PLAY_SB_CHAT_COMMAND = 0x07,
		PLAY_SB_CHUNK_BATCH_RECEIVED = 0x0B,
		PLAY_SB_CLIENT_COMMAND = 0x0C,
		PLAY_SB_CLIENT_TICK_END = 0x0D,
		// m264 GameProtocols.java:77 SERVERBOUND_CLIENT_INFORMATION (CommonPacketTypes) -> id = 77-63 = 14 = 0x0E.
		// Re-sent once in PLAY state right after SB FinishConfiguration so ChatVisiblity is FULL deterministically
		// (run-58: server answered chat with chat.disabled.options => player ChatVisibility==HIDDEN; the config-phase
		// send at login-ack never landed as CFG_SB_CLIENT_INFORMATION). PLAY handleClientInformation
		// (ServerGamePacketListenerImpl.java:2117-2120) -> player.updateOptions(info) overwrites visibility.
		PLAY_SB_CLIENT_INFORMATION = 0x0E,
		PLAY_SB_COMMAND_SUGGESTION = 0x0F,
		PLAY_SB_CONTAINER_BUTTON_CLICK = 0x11,
		PLAY_SB_CONTAINER_CLICK = 0x12,
		PLAY_SB_CONTAINER_CLOSE = 0x13,
		// Q244: ServerboundCookieResponsePacket (m264 GameProtocols.java:90 -> 90-69 = 21 = 0x15):
		// Utf key + nullable byte payload (bool present + VarInt len + bytes, ServerboundCookieResponsePacket.java:20-23).
		PLAY_SB_COOKIE_RESPONSE = 0x15,
		// CONT3: SB drift is identity (+0), verified against anchors BUTTON_CLICK raw 17 -> 0x11,
		// CONTAINER_CLICK 18 -> 0x12, CLOSE 19 -> 0x13, INTERACT 26 -> 0x1A, SET_CARRIED_ITEM
		// 54 -> 0x36 (GameProtocols.java SB addPacket order, python parse: 69 SB packets).
		// ServerboundContainerSlotStateChangedPacket (m264 :572-574 MultiPlayerGameMode /
		// CrafterScreen.java:1433-1438): VarInt slotId + VarInt containerId + bool newState. raw 20.
		PLAY_SB_CONTAINER_SLOT_STATE_CHANGED = 0x14,
		PLAY_SB_INTERACT = 0x1A,
		PLAY_SB_KEEP_ALIVE = 0x1C,
		PLAY_SB_MOVE_PLAYER_POS = 0x1E,
		PLAY_SB_MOVE_PLAYER_POS_ROT = 0x1F,
		PLAY_SB_MOVE_PLAYER_ROT = 0x20,
		PLAY_SB_MOVE_PLAYER_STATUS_ONLY = 0x21,
		PLAY_SB_PING_REQUEST = 0x26,
		// Q217b: ServerboundPickItemFromBlockPacket (m264 GameProtocols.java:105, order 36) and
		// ServerboundPickItemFromEntityPacket (:106, order 37): raw 36/37 -> 0x24/0x25.
		PLAY_SB_PICK_ITEM_FROM_BLOCK = 0x24,
		PLAY_SB_PICK_ITEM_FROM_ENTITY = 0x25,
		PLAY_SB_PLAYER_ACTION = 0x29,
		PLAY_SB_PLAYER_ABILITIES = 0x28, // GameProtocols.java registration order
		PLAY_SB_PLAYER_COMMAND = 0x2A,
		PLAY_SB_PLAYER_INPUT = 0x2B,
		PLAY_SB_PLAYER_LOADED = 0x2C,
		PLAY_SB_PUNCH = 0x2E,
		// CONT3: ServerboundRenameItemPacket (AnvilScreen.java onNameChanged): writeUtf name =
		// VarInt byte-length + UTF-8. raw 49 -> 0x31 (identity drift).
		PLAY_SB_RENAME_ITEM = 0x31,
		// CONT3: ServerboundSelectTradePacket (MerchantScreen.selectTrade :1715-1721): VarInt item.
		// raw 52 -> 0x34.
		PLAY_SB_SELECT_TRADE = 0x34,
		// CONT3: ServerboundSetBeaconPacket (BeaconScreen confirm :1240-1247): MobEffect
		// holderRegistry optional x2 = bool present + VarInt(registryId+1) each (BeaconMenu
		// encodeEffect; ByteBufCodecs.java:693-702). raw 53 -> 0x35.
		PLAY_SB_SET_BEACON = 0x35,
		PLAY_SB_SET_CARRIED_ITEM = 0x36,
		PLAY_SB_USE_ITEM_ON = 0x42,
		PLAY_SB_USE_ITEM = 0x43,
		PLAY_SB_CUSTOM_PAYLOAD = 0x16,
	};

	// Play state — selected clientbound IDs.
	// IDs = 0-based addPacket registration order in m264 GameProtocols.java (CLIENTBOUND section),
	// counted programmatically; verified against packet captures in earlier runs (e.g. PLAYER_POSITION
	// = 0x4A, not 0x48 — CLIENTBOUND_PING/PONG entries accounted for).
	enum EPlayCb : uint8
	{
		PLAY_CB_ADD_ENTITY = 0x01,
		PLAY_CB_ADD_ENTITY_MOTION = 0x02, // ClientboundAddEntityMotionPacket.java:185-192 (VarInt id + Vec3.LP)
		PLAY_CB_ANIMATE = 0x03,
		PLAY_CB_BLOCK_CHANGED_ACK = 0x05,
		PLAY_CB_BLOCK_DESTRUCTION = 0x06,
		PLAY_CB_BLOCK_ENTITY_DATA = 0x07,
		PLAY_CB_BLOCK_EVENT = 0x08,
		PLAY_CB_BLOCK_UPDATE = 0x09,
		PLAY_CB_BOSS_EVENT = 0x0A,
		// HUD packets, id = GameProtocols.java line - 141 like the rest; read in Gui/MCHud.cpp.
		PLAY_CB_CLEAR_TITLES = 0x0F, PLAY_CB_COMMAND_SUGGESTIONS = 0x10, PLAY_CB_COOLDOWN = 0x17, PLAY_CB_INITIALIZE_BORDER = 0x2D,
		PLAY_CB_PLAYER_INFO_REMOVE = 0x47, PLAY_CB_PLAYER_INFO_UPDATE = 0x48, PLAY_CB_RESET_SCORE = 0x51, PLAY_CB_SET_ACTION_BAR_TEXT = 0x5A,
		PLAY_CB_SET_BORDER_CENTER = 0x5B, PLAY_CB_SET_BORDER_LERP_SIZE = 0x5C, PLAY_CB_SET_BORDER_SIZE = 0x5D, PLAY_CB_SET_BORDER_WARNING_DELAY = 0x5E,
		PLAY_CB_SET_BORDER_WARNING_DISTANCE = 0x5F, PLAY_CB_SET_DISPLAY_OBJECTIVE = 0x65, PLAY_CB_SET_OBJECTIVE = 0x6D, PLAY_CB_SET_PLAYER_TEAM = 0x70,
		// ClientboundSetCameraPacket.java:11-27: VarInt cameraId only. GameProtocols.java:237 -> 237-141 = 96 = 0x60.
		PLAY_CB_SET_CAMERA = 0x60,
		PLAY_CB_SET_SCORE = 0x71, PLAY_CB_SET_SUBTITLE_TEXT = 0x73, PLAY_CB_SET_TITLE_TEXT = 0x75, PLAY_CB_SET_TITLES_ANIMATION = 0x76,
		// ClientboundSetSimulationDistancePacket: single VarInt. GameProtocols.java:255 -> 255-141 = 114 = 0x72 (anchors: set_score :254 -> 0x71, set_subtitle :256 -> 0x73).
		PLAY_CB_SET_SIMULATION_DISTANCE = 0x72,
		PLAY_CB_TAB_LIST = 0x7E, PLAY_CB_WAYPOINT = 0x8E,
		PLAY_CB_CHUNK_BATCH_FINISHED = 0x0C,
		PLAY_CB_CHUNK_BATCH_START = 0x0D,
		PLAY_CB_CHUNKS_BIOMES = 0x0E,
		// Container ids: GameProtocols.java play-CB addPacket order + 1 (bundle consumes 0):
		// 18 addPackets precede container_set_content → 0x13; set_data 0x14; set_slot 0x15.
		// Cross-checked: set_equipment/set_experience/set_health/set_held_slot at counts
		// 104/105/106/107 → 0x69/0x6A/0x6B/0x6C (matches the P5H-verified values).
		PLAY_CB_CONTAINER_CLOSE = 0x12, // ClientboundContainerClosePacket: containerId VarInt
		PLAY_CB_CONTAINER_SET_CONTENT = 0x13, // ClientboundContainerSetContentPacket: containerId VarInt, stateId VarInt, VarInt count + OPTIONAL(ItemStack) slots, OPTIONAL carried
		PLAY_CB_CONTAINER_SET_DATA = 0x14,    // ClientboundContainerSetDataPacket: containerId VarInt, id Short, value Short
		PLAY_CB_CONTAINER_SET_SLOT = 0x15,    // ClientboundContainerSetSlotPacket: containerId VarInt, stateId VarInt, slot Short, OPTIONAL(ItemStack)
		// Chat ids (P6M): GameProtocols.java CLIENTBOUND addPacket order, id = line - 141
		// (bundle delimiter consumes 0x00). Anchors re-verified: add_entity :142 -> 0x01,
		// damage_event :167 -> 0x1A, disconnect :174 -> 0x21, entity_event :176 -> 0x23,
		// player_abilities :211 -> 0x42, set_time :257 -> 0x74, sound :263 -> 0x78.
		// ClientboundCustomChatCompletionsPacket.java:17-24: VarInt action + VarInt count +
		// ChatCompletionProvider holder entries — ignored (no tab-completion UI).
		PLAY_CB_CUSTOM_CHAT_COMPLETIONS = 0x18, // GameProtocols.java:165
		// Q244: common packets registered in the play phase (GameProtocols.java addPacket order, id = line - 141):
		PLAY_CB_COOKIE_REQUEST = 0x16,  // CookiePacketTypes.CLIENTBOUND_COOKIE_REQUEST :163 -> 22
		PLAY_CB_CUSTOM_PAYLOAD = 0x19,  // CommonPacketTypes.CLIENTBOUND_CUSTOM_PAYLOAD :166 -> 25
		PLAY_CB_STORE_COOKIE = 0x7B,    // CommonPacketTypes.CLIENTBOUND_STORE_COOKIE :264 -> 123
		PLAY_CB_TRANSFER = 0x85,        // CommonPacketTypes.CLIENTBOUND_TRANSFER :274 -> 133
		// ClientboundDamageEventPacket.java:33-48: VarInt entityId, DamageType.STREAM_CODEC
		// (registry VarInt), VarInt sourceCauseId+1, VarInt sourceDirectId+1, OPTIONAL(bool +
		// 3 doubles sourcePosition). Wire id: GameProtocols.java play-CB addPacket order,
		// id = line - 141 (anchors: add_entity :142 -> 0x01, level_event :189 -> 0x30,
		// set_health :248 -> 0x6B, sound :261 -> 0x78, teleport_entity :270 -> 0x81).
		// damage_event registered at GameProtocols.java:167 -> 167-141 = 26 = 0x1A.
		PLAY_CB_DAMAGE_EVENT = 0x1A,
		// ClientboundDeleteChatPacket.java:75-78: MessageSignature.Packed = VarInt id+1
		// (0 => full 256-byte signature follows); removes the chat line from history.
		PLAY_CB_DELETE_CHAT = 0x20, // GameProtocols.java:173
		PLAY_CB_DISCONNECT = 0x21,
		// ClientboundDisguisedChatPacket.java:44-51: Component message (TRUSTED NBT) +
		// ChatType.Bound (ChatType.java:73-81): holder VarInt registry id + name Component
		// (NBT) + Optional<Component> targetName (TRUSTED_OPTIONAL = bool + NBT root tag).
		PLAY_CB_DISGUISED_CHAT = 0x22, // GameProtocols.java:175
		// ClientboundEntityEventPacket.java:24-31: FIXED 4-byte int entityId (readInt, NOT
		// VarInt) + byte eventId. GameProtocols.java:176 -> 0x23.
		PLAY_CB_ENTITY_EVENT = 0x23,
		PLAY_CB_ENTITY_POSITION_SYNC = 0x24,
		// ClientboundAddTransientBlockPacket.java:23-26: BlockPos packed long + Block state registry VarInt. GameProtocols.java:179 -> 179-141 = 38 = 0x26.
		PLAY_CB_ADD_TRANSIENT_BLOCK = 0x26,
		PLAY_CB_GAME_EVENT = 0x28,
		// ClientboundHurtAnimationPacket.java:19-22: VarInt id + float yaw (getHurtDir).
		// Client effect: LivingEntity.animateHurt (LivingEntity.java:1894-1898) sets
		// hurtDuration = hurtTime = 10 (red flash); yaw unused for non-vehicles.
		// GameProtocols.java:185 -> 0x2C.
		PLAY_CB_HURT_ANIMATION = 0x2C,
		PLAY_CB_FORGET_LEVEL_CHUNK = 0x27,
		PLAY_CB_KEEP_ALIVE = 0x2E,
		PLAY_CB_LEVEL_CHUNK_WITH_LIGHT = 0x2F,
		// ClientboundLevelEventPacket.java:26-33 — type Int, pos packed BlockPos, data Int,
		// globalEvent bool. Wire id: GameProtocols.java play-CB addPacket order, id = 1-based ordinal
		// (anchors: block_update 9th -> 0x09, level_chunk_with_light 47th -> 0x2F, open_screen 61st ->
		// 0x3D, set_health 107th -> 0x6B — all P5-verified). level_event is the 48th addPacket -> 0x30.
		PLAY_CB_LEVEL_EVENT = 0x30,
		PLAY_CB_LEVEL_PARTICLES = 0x31, // GameProtocols.java: between level_event and light_update
		// ClientboundLightUpdatePacket.java:14-22: VAR_INT chunkX + VAR_INT chunkZ +
		// ClientboundLightUpdatePacketData (4 BitSets + skyUpdates list + blockUpdates list,
		// ClientboundLightUpdatePacketData.java:23-34). Wire id: GameProtocols.java play-CB
		// addPacket order (1-based, anchors above): light_update is the 50th addPacket -> 0x32
		// (between level_event 48th -> 0x30 and login 51st -> 0x33). Verified live: 28x
		// "RXCB 0x32 (~2059/4110 bytes remain)" in agentWORLD.log 01:57:38+ were dropped by
		// default:break before this case existed — block light from setblock/torch never reached
		// the mesher (WORLD GW5).
		PLAY_CB_LIGHT_UPDATE = 0x32,
		PLAY_CB_LOGIN = 0x33,
		PLAY_CB_MOVE_ENTITY_POS = 0x37, // ClientboundMoveEntityPacket.java Pos variant (:140-183): id, VarInt props, VecDelta
		PLAY_CB_MOVE_ENTITY_POS_ROT = 0x38, // ClientboundMoveEntityPacket.java PosRot variant (:185-235): + byte yRot, byte xRot
		PLAY_CB_MOVE_MINECART_ALONG_TRACK = 0x39, // GameProtocols.java:198 -> 198-141 = 57 = 0x39. ClientboundMoveMinecartPacket.java:14-21: VarInt id + VarInt count + NewMinecartBehavior.MinecartStep list (:555-569: Vec3 pos 3d + Vec3 movement 3d + byte yRot + byte xRot (ROTATION_BYTE, ByteBufCodecs.java:85) + float weight)
		PLAY_CB_MOVE_ENTITY_ROT = 0x3A, // ClientboundMoveEntityPacket.java Rot variant (:300-332): id, bool onGround, byte yRot, byte xRot
		PLAY_CB_MOVE_VEHICLE = 0x3B, // GameProtocols.java:200 -> 200-141 = 59 = 0x3B. ClientboundMoveVehiclePacket.java:10-16: Vec3 pos (3 doubles) + float yRot + float xRot (PositionAndRotation.java:10-18)
		// ClientboundOpenScreenPacket (m264 ClientboundOpenScreenPacket.java:14-22): containerId VarInt
		// (ByteBufCodecs.CONTAINER_ID = VarInt, FriendlyByteBuf.java:544-557), type = registry(MENU)
		// VarInt id (ByteBufCodecs.java:665-673 -> RegistryEntryStreamCodec :801-814), title =
		// ComponentSerialization.TRUSTED_STREAM (NBT). Wire id: GameProtocols.java play-CB addPacket
		// order + 1 (bundle consumes 0): open_screen is the 60th addPacket -> 0x3D. Anchors:
		// set_chunk_cache_center 0x61 / set_default_spawn_position 0x64 / set_entity_data 0x66 all
		// match the P5H-verified values.
		// CONT3: ClientboundMerchantOffersPacket (m264 MerchantScreen.java:1690-1695 consumer):
		// containerId VarInt + MerchantOffers.STREAM_CODEC (VarInt count + MerchantOffer*,
		// MerchantOffers.java:20-21) + villagerLevel VarInt + villagerXp VarInt + showProgress bool
		// + canRestock bool. MerchantOffer wire (MerchantOffer.java:237-248): ItemCost A,
		// ItemStack result, OPTIONAL ItemCost B, bool isOutOfStock, int uses, int maxUses, int xp,
		// int specialPriceDiff, float priceMultiplier BE, int demand. CB drift uniform +1
		// (bundle delimiter consumes raw 0), verified across anchors set_content 18->0x13 ...
		// open_screen 60->0x3D, set_experience 105->0x6A: merchant_offers raw 53 -> 0x36.
		PLAY_CB_MERCHANT_OFFERS = 0x36,
		PLAY_CB_OPEN_SCREEN = 0x3D,
		// ClientboundPlayerChatPacket.java:28-46 (signed player chat): globalIndex VarInt,
		// sender UUID(16B), index VarInt, OPTIONAL<MessageSignature> (bool + 256B,
		// MessageSignature.java:19-33), SignedMessageBody.Packed (SignedMessageBody.java:46-56:
		// stringUtf8(256) content + long timeStamp + long salt + LastSeenMessages.Packed
		// (VarInt count; per entry VarInt id+1, 0 => full 256B follows, MessageSignature.java:84-92)),
		// TRUSTED_OPTIONAL<Component> unsignedContent (bool + NBT root tag), FilterMask
		// (VarInt type: 0 pass / 1 fully / 2 partially + BitSet = VarInt len + bytes,
		// FilterMask.java:130-138), ChatType.Bound. Display: unsignedContent if present,
		// else body content JSON string. GameProtocols.java:208 -> id = line-141 = 67 = 0x43
		// (anchor: DISGUISED_CHAT line 175 observed on wire as 0x22, SYSTEM_CHAT line 266 as
		// 0x7D; run-53 logged the chat echo as RXCB 0x43, 70 bytes, confirming).
		PLAY_CB_PLAYER_CHAT = 0x43,
		PLAY_CB_PLAYER_LOOK_AT = 0x49, // GameProtocols.java:214 -> 214-141 = 73 = 0x49. ClientboundPlayerLookAtPacket.java:13-71: byte fromAnchor (EntityAnchorArgument ordinal: FEET=0, EYES=1) + double x/y/z + bool atEntity + optional (VarInt entity + byte toAnchor)
		PLAY_CB_PLAYER_ABILITIES = 0x42,
		PLAY_CB_PLAYER_POSITION = 0x4A,
		PLAY_CB_PLAYER_ROTATION = 0x4B,
		PLAY_CB_UPDATE_ATTRIBUTES = 0x87,
		PLAY_CB_REMOVE_ENTITIES = 0x4F, // ClientboundRemoveEntitiesPacket.java:243-247: VarInt count + VarInt ids
		// TASK-LANG2 item 4: ClientboundRemoveMobEffectPacket — VarInt entityId + VarInt effect id.
		// GameProtocols.java addPacket ordinal: 0x4F+1 = 0x50 (between REMOVE_ENTITIES and RESPAWN).
		PLAY_CB_REMOVE_MOB_EFFECT = 0x50,
		PLAY_CB_RESPAWN = 0x55,
		PLAY_CB_ROTATE_HEAD = 0x56, // ClientboundRotateHeadPacket.java:77-80: id, byte yHeadRot (packDegrees)
		PLAY_CB_SECTION_BLOCKS_UPDATE = 0x57,
		PLAY_CB_SET_CHUNK_CACHE_CENTER = 0x61,
		PLAY_CB_SET_CHUNK_CACHE_RADIUS = 0x62,
		PLAY_CB_SET_CURSOR_ITEM = 0x63,      // ClientboundSetCursorItemPacket.java:10-12: OPTIONAL(ItemStack). GameProtocols.java:240 -> 240-141 = 99 = 0x63
		PLAY_CB_SET_PLAYER_INVENTORY = 0x6F, // ClientboundSetPlayerInventoryPacket.java:11-17: VarInt slot + OPTIONAL(ItemStack). GameProtocols.java:252 -> 252-141 = 111 = 0x6F
		PLAY_CB_SET_DEFAULT_SPAWN_POSITION = 0x64,
		PLAY_CB_SET_ENTITY_DATA = 0x66, // ClientboundSetEntityDataPacket.java:17-43: id + metadata frame (byte key 255 terminator)
		PLAY_CB_SET_ENTITY_LINK = 0x67, // ClientboundSetEntityLinkPacket.java:195-198: fixed int sourceId, int destId
		PLAY_CB_SET_ENTITY_MOTION = 0x68, // ClientboundSetEntityMotionPacket.java:114-121: id + Vec3.LP
		PLAY_CB_SET_EQUIPMENT = 0x69, // ClientboundSetEquipmentPacket.java: id + VarInt slots + item stacks
		PLAY_CB_SET_EXPERIENCE = 0x6A,
		PLAY_CB_SET_HEALTH = 0x6B, // ClientboundSetHealthPacket.java: float health + VarInt food + float saturation
		// 26.4 rename: ClientboundSetCarriedItemPacket removed -> ClientboundSetHeldSlotPacket
		// (record, single VarInt slot; ClientPacketListener.java:668-674). P5H hotbar selection.
		PLAY_CB_SET_HELD_SLOT = 0x6C,
		PLAY_CB_SET_PASSENGERS = 0x6E, // ClientboundSetPassengersPacket.java:248-251: VarInt vehicle + VarIntIntArray
		PLAY_CB_SET_TIME = 0x74,
		// ClientboundSystemChatPacket.java:11-18: Component (TRUSTED_STREAM_CODEC =
		// ComponentSerialization.java:36-44 -> unnamed NBT root tag, FMCNbt_ReadTag format)
		// + BOOL overlay. GameProtocols.java:266 -> 266-141 = 125 = 0x7D. Confirmed live in
		// P4F (RXCB 0x7D on server join).
		PLAY_CB_SYSTEM_CHAT = 0x7D,
		// ClientboundSoundPacket.java:47-56 — holder VarInt (SoundEvent.STREAM_CODEC =
		// ByteBufCodecs.holder(SOUND_EVENT, DIRECT_STREAM_CODEC), SoundEvent.java:29: id 0 = inline
		// Identifier + optional range float, else registry id-1), source enum VarInt, x/y/z Int
		// (÷8.0, :33-36 LOCATION_ACCURACY), volume/pitch Float, seed Long. Wire id: GameProtocols.java
		// play-CB addPacket order, id = 1-based ordinal (set_time 116th -> 0x74 anchor); sound is the
		// 120th addPacket -> 0x78.
		PLAY_CB_EXPLODE = 0x25,
		PLAY_CB_SOUND_ENTITY = 0x77,
		PLAY_CB_SOUND = 0x78,
		PLAY_CB_STOP_SOUND = 0x7A,
		// ClientboundTakeItemEntityPacket.java:14-24: VAR_INT itemId, VAR_INT playerId,
		// VAR_INT amount. GameProtocols.java:269 -> 269-141 = 128 = 0x80.
		PLAY_CB_SWING_ANIMATION = 0x7C, // GameProtocols.java:265
		PLAY_CB_TAKE_ITEM_ENTITY = 0x80,
		PLAY_CB_TELEPORT_ENTITY = 0x81, // ClientboundTeleportEntityPacket.java:147-159: id, pos, delta, rots, INT relatives, bool onGround
		// ClientboundTickingStatePacket.java:9-25: float tickRate + bool isFrozen. GameProtocols.java:272 -> 0x83.
		PLAY_CB_TICKING_STATE = 0x83,
		// ClientboundTickingStepPacket.java:9-24: VarInt tickSteps. GameProtocols.java:273 -> 0x84.
		PLAY_CB_TICKING_STEP = 0x84,
		// TASK-LANG2 item 4: ClientboundUpdateMobEffectPacket — VarInt entityId + VarInt effect id
		// + VarInt amplifier + VarInt duration + byte flags (bit0 AMBIENT, bit1 VISIBLE, bit2 SHOW_ICON,
		// bit3 BLEND). GameProtocols.java ordinal 0x88 (last play-CB addPacket entry).
		PLAY_CB_UPDATE_MOB_EFFECT = 0x88,
	};

	// GameType ids
	enum EGameType : uint8 { GT_SURVIVAL = 0, GT_CREATIVE = 1, GT_ADVENTURE = 2, GT_SPECTATOR = 3 };

	// ServerboundPlayerActionPacket.Action — enum order in m264 net/minecraft/network/protocol/game/ServerboundPlayerActionPacket.java
	// (writeEnum(Action), ordinal byte): START=0, CHANGE_DIRECTION=1, ABORT=2, STOP=3
	enum ESbPlayerAction : uint8
	{
		PA_START_DESTROY_BLOCK = 0,
		PA_CHANGE_DESTROY_DIRECTION = 1,
		PA_ABORT_DESTROY_BLOCK = 2,
		PA_STOP_DESTROY_BLOCK = 3,
	};

	// Direction 3DDataValue — m264 net/minecraft/world/level/Direction.java order
	// DOWN=0, UP=1, NORTH=2, SOUTH=3, WEST=4, EAST=5 (written via get3DDataValue() in PlayerAction/UseItemOn)
	enum EDirection : uint8
	{
		DIR_DOWN = 0,
		DIR_UP = 1,
		DIR_NORTH = 2,
		DIR_SOUTH = 3,
		DIR_WEST = 4,
		DIR_EAST = 5,
	};

	// InteractionHand — ServerboundUseItemOnPacket.java first field, writeEnum ordinal: MAIN_HAND=0, OFF_HAND=1
	enum EHand : uint8
	{
		HAND_MAIN = 0,
		HAND_OFF = 1,
	};

	// ServerboundPunchPacket (0x2E) replaced ServerboundSwingPacket in 26.4 — empty unit packet.
}

// TickRateManager replica (m264 TickRateManager.java:7-66). State lives in Net/MCConnection.cpp,
// driven by TICKING_STATE / TICKING_STEP (ClientPacketListener.java:652-667), consumed by the
// controller's 20Hz entity tick (ClientLevel.tickEntities :467-473, Minecraft.java:1902-1906).
struct FMCTickRateManager
{
	float TickRate = 20.0f;       // :9 tickrate = 20.0F (nanosecondsPerTick :10 unused — the client ticks at engine rate)
	int32 FrozenTicksToRun = 0;   // :11 frozenTicksToRun = 0
	bool bRunGameElements = true; // :12 runGameElements = true
	bool bFrozen = false;         // :13 isFrozen = false

	void SetTickRate(float Rate) { TickRate = Rate < 1.0f ? 1.0f : Rate; } // setTickRate (:15-18): Math.max(rate, MIN_TICKRATE 1.0F :8)
	void SetFrozen(bool State) { bFrozen = State; }                        // setFrozen (:48-50)
	void SetFrozenTicksToRun(int32 Timeout) { FrozenTicksToRun = Timeout; } // setFrozenTicksToRun (:40-42)
	bool RunsNormally() const { return bRunGameElements; }                  // runsNormally (:32-34)
	bool IsSteppingForward() const { return FrozenTicksToRun > 0; }         // isSteppingForward (:36-38)

	// tick (:56-61): runGameElements = !isFrozen || frozenTicksToRun > 0, then decrement.
	void Tick()
	{
		bRunGameElements = !bFrozen || FrozenTicksToRun > 0;
		if (FrozenTicksToRun > 0) FrozenTicksToRun--;
	}

	// isEntityFrozen (:63-65): frozen world + not a Player + no player passengers. RideChain = the
	// entity ids the local player rides (indirect passengers, Entity.java:3683-3685).
	bool IsEntityFrozen(int32 Eid, int32 PlayerEid, const int32* RideChain, int32 ChainNum) const
	{
		if (RunsNormally() || Eid == PlayerEid) return false;
		for (int32 i = 0; i < ChainNum; ++i) if (RideChain[i] == Eid) return false;
		return true;
	}
};
extern FMCTickRateManager GMC264TickRateManager;