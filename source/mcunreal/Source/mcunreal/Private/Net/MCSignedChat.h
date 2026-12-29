// MCSignedChat.h: signed player chat (m264 network/chat): the own chat session and message chain, the last 20 messages seen, and the check of what others send.
#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class UMCConnection; class FMCWriter;

struct FMCChatKey // RemoteChatSession of a player (ClientboundPlayerInfoUpdatePacket INITIALIZE_CHAT) + SignedMessageValidator.KeyBased
{
	FGuid Session; int64 Expires = 0; TArray<uint8> Key; int32 LastIndex = -1; bool bChain = true; TArray<uint8> LastSig;
	bool Has() const { return Key.Num() > 0; }
};

struct FMCSignedChat
{
	bool bEnforced = false;                                       // ClientPacketListener.enforcesSecureChat
	mutable TSharedPtr<struct FMCLoggedMessage> Checked;          // the message Verify accepted last, for the chat log (Net/MCReport.h)
	void Login(UMCConnection& C, bool bOnline, bool bServerEnforces); // handleLogin
	void Tick(UMCConnection& C);                                  // a new key when the old one is due
	void Processed(const TArray<uint8>& Sig, bool bShown);        // markMessageAsProcessed
	void WriteChat(FMCWriter& W, const FString& Text);            // the body of ServerboundChatPacket
	void WriteCommand(FMCWriter& W, const FString& Command, const TArray<TPair<FString, FString>>& Args); // ServerboundChatCommandSignedPacket
	bool Accept(FMCChatKey& K, const FGuid& Player) const;        // chatSessionData.validate: is the key signed by Mojang for this player
	bool Verify(FMCChatKey& K, const FGuid& Sender, int32 Index, int64 Salt, int64 TimeMs, const FString& Text, const TArray<TArray<uint8>>& Seen, const TArray<uint8>& Sig) const; // updateAndValidate
private:
	struct FSeen { TArray<uint8> Sig; bool bUsed = false; };
	FSeen Tracked[20]; int32 Tail = 0, Offset = 0; TArray<uint8> LastTracked; FGuid Session, Profile; int32 Link = 0; TWeakObjectPtr<UMCConnection> Conn; int32 Epoch = 0; bool bOnlineMode = false; double NextTry = 0;
	struct FUpdate { int32 Offset = 0; uint8 Bits[3] = {}; uint8 Checksum = 1; TArray<TArray<uint8>> Sigs; };
	FUpdate Generate(); static void WriteUpdate(FMCWriter& W, const FUpdate& U); TArray<uint8> Sign(const FString& Text, int64 TimeMs, int64 Salt, const FUpdate& U); void Prepare(); void StartSession();
};
extern FMCSignedChat GMCSignedChat;
