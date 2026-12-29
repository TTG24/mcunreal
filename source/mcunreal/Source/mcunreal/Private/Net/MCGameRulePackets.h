// MCGameRulePackets.h — game rule packet bodies: ClientboundGameRuleValuesPacket, ServerboundSetGameRulePacket
// and the REQUEST_GAMERULE_VALUES action of ServerboundClientCommandPacket (m264 net/minecraft/network/protocol/game).
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

// Play-state packet ids, counted in m264 GameProtocols.java (withBundlePacket + addPacket in order from 0).
// Clientbound proof of the count: CLIENTBOUND_BUNDLE (withBundlePacket, GameProtocols.java:141) = index 0, so
// CLIENTBOUND_UPDATE_TAGS (GameProtocols.java:279) = index 138 = 0x8A. Serverbound proof: SERVERBOUND_CUSTOM_CLICK_ACTION
// (GameProtocols.java:137) = index 68 = 0x44.
constexpr int32 GMC_GAME_RULE_VALUES_PACKET = 0x29;  // CLIENTBOUND_GAME_RULE_VALUES = index 41 (GameProtocols.java:182)
constexpr int32 GMC_SET_GAME_RULE_PACKET = 0x3A;     // SERVERBOUND_SET_GAME_RULE = index 58 (GameProtocols.java:127)
constexpr int32 GMC_CLIENT_COMMAND_PACKET = 0x0C;    // SERVERBOUND_CLIENT_COMMAND = index 12 (GameProtocols.java:75)

// ClientboundGameRuleValuesPacket body (ClientboundGameRuleValuesPacket.java:14-18): map codec (ByteBufCodecs.java:553-578)
// = VarInt count + per entry [ResourceKey Identifier = STRING_UTF8 "namespace:path" (ResourceKey.java:25-27,
// Identifier.java:20 STRING_UTF8 of toString) + value STRING_UTF8 (max 32767, ByteBufCodecs.java:188)].
// Out keys are the path after ':' — the static table ids of Gui/MCGameRulesScreen (MCGameRulesScreen.cpp:36-90).
// False = truncated packet (count varint negative or a read hits end of buffer).
bool MCGameRules_Read(FMCReader& R, TMap<FString,FString>& Out);

// ServerboundSetGameRulePacket body (ServerboundSetGameRulePacket.java:13-16 + Entry :27-35): VarInt count +
// per entry [utf "minecraft:<id>" + utf value]. Keys already containing ':' are sent as-is.
void MCGameRules_Write(FMCWriter& W, const TMap<FString,FString>& Changed);

// ServerboundClientCommandPacket body for REQUEST_GAMERULE_VALUES (ServerboundClientCommandPacket.java:22-24 writeEnum,
// Action enum :39-43: PERFORM_RESPAWN=0, REQUEST_STATS=1, REQUEST_GAMERULE_VALUES=2). writeEnum = writeVarInt(ordinal)
// (FriendlyByteBuf.java:380-382), so the body is the single VarInt 2.
void MCGameRules_Request(FMCWriter& W);