// MCSignedChat.cpp, see MCSignedChat.h.
#include "Net/MCSignedChat.h"
#include "MCUnreal.h"
#include "Net/MCAccount.h"
#include "Net/MCBuffer.h"
#include "Net/MCConnection.h"
#include "Net/MCCrypto.h"
#include "Net/MCReport.h"
#include "Net/MCServerPacks.h" // GMCServerPacks.ServerKey
#include "Gui/MCMainMenu.h"    // MCOwnWorldKey
#include "Gui/MCQuickPlay.h"

FMCSignedChat GMCSignedChat;

namespace
{
	FMCAccountKeys GKeys; // AccountProfileKeyPairManager.keyPair
	int64 NowMs() { return (int64)(FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds(); }
	TArray<uint8> Payload(const FGuid& Sender, const FGuid& Session, int32 Index, int64 Salt, int64 TimeMs, const FString& Text, const TArray<TArray<uint8>>& Seen) // PlayerChatMessage.updateSignature
	{
		FMCWriter W; W.WriteInt(1); W.WriteUUID(Sender); W.WriteUUID(Session); W.WriteInt(Index); W.WriteLong(Salt); W.WriteLong(FMath::FloorToInt64(TimeMs / 1000.0)); const FTCHARToUTF8 U(*Text); W.WriteInt(U.Length()); W.Data.Append((const uint8*)U.Get(), U.Length()); W.WriteInt(Seen.Num()); for (const TArray<uint8>& S : Seen) W.Data.Append(S);
		return MoveTemp(W.Data);
	}
	int64 NewSalt() { const FGuid G = FGuid::NewGuid(); return ((int64)G.A << 32) | G.D; }
}

void FMCSignedChat::Login(UMCConnection& C, bool bOnline, bool bServerEnforces)
{
	for (FSeen& S : Tracked) S = FSeen(); Tail = Offset = Link = 0; LastTracked.Reset(); Session.Invalidate(); Conn = &C; Profile = C.GetProfileId(); ++Epoch; bOnlineMode = bOnline; NextTry = 0;
	Checked.Reset(); MCReport_LoginFallback(GMCServerPacks.ServerKey, GMCServerPacks.ServerKey == MCOwnWorldKey()); MCQuickPlayLog_Login(C.JoinGameGameType); // ClientPacketListener.handleLogin (:513)
	bEnforced = bServerEnforces && MCAccount_HasServiceKeys(); if (bOnline) Prepare();
}

void FMCSignedChat::Prepare() // prepareKeyPair: at most once an hour (MINIMUM_PROFILE_KEY_REFRESH_INTERVAL)
{
	NextTry = FPlatformTime::Seconds() + 3600.0; if (!MCAccount().IsValid() || MCAccount().Id != Profile) return; if (GKeys.IsValid() && NowMs() < GKeys.RefreshMs) { StartSession(); return; }
	const int32 E = Epoch; MCAccount_FetchKeys([this, E](const FMCAccountKeys& K) { if (K.IsValid()) GKeys = K; if (E == Epoch && GKeys.IsValid()) StartSession(); });
}

void FMCSignedChat::StartSession() // setKeyPair: ServerboundChatSessionUpdatePacket
{
	UMCConnection* C = Conn.Get(); if (!C || !C->IsInPlay()) return;
	FMCChatKey Own; Own.Expires = GKeys.ExpiresMs; Own.Key = GKeys.PublicDer; Own.LastSig = GKeys.Signature; // the server's own check, done here first: with a key that does not fit it kicks, without one only the chat is unsigned
	if (MCAccount_HasServiceKeys() && !Accept(Own, Profile)) { UE_LOG(LogMCUnreal, Warning, TEXT("CHAT: the key's signature does not fit, no signed chat")); GKeys = FMCAccountKeys(); Session.Invalidate(); return; }
	Session = FGuid::NewGuid(); Link = 0; FMCWriter W; W.WriteUUID(Session); W.WriteLong(GKeys.ExpiresMs); W.WriteVarInt(GKeys.PublicDer.Num()); W.Data.Append(GKeys.PublicDer); W.WriteVarInt(GKeys.Signature.Num()); W.Data.Append(GKeys.Signature); C->SendPlayPacket(0x0A, W.Data);
	UE_LOG(LogMCUnreal, Log, TEXT("CHAT: signed chat session started"));
}

void FMCSignedChat::Tick(UMCConnection& C) { if (Session.IsValid() && Conn.Get() == &C && FPlatformTime::Seconds() > NextTry && NowMs() > GKeys.RefreshMs) Prepare(); }

void FMCSignedChat::Processed(const TArray<uint8>& Sig, bool bShown) // LastSeenMessagesTracker.addPending
{
	if (Sig.Num() != 256 || Sig == LastTracked) return; LastTracked = Sig; FSeen& S = Tracked[Tail]; Tail = (Tail + 1) % 20; ++Offset; S.bUsed = bShown; S.Sig = bShown ? Sig : TArray<uint8>();
	if (Offset > 64) if (UMCConnection* C = Conn.Get(); C && C->IsInPlay()) { FMCWriter W; W.WriteVarInt(Offset); Offset = 0; C->SendPlayPacket(0x06, W.Data); } // sendChatAcknowledgement
}

FMCSignedChat::FUpdate FMCSignedChat::Generate() // generateAndApplyUpdate
{
	FUpdate U; U.Offset = Offset; Offset = 0; int32 Sum = 1;
	for (int32 i = 0; i < 20; ++i) if (const FSeen& S = Tracked[(Tail + i) % 20]; S.bUsed) { U.Bits[i / 8] |= 1 << (i % 8); int32 H = 1; for (const uint8 B : S.Sig) H = (int32)((uint32)H * 31u + (uint32)(int32)(int8)B); Sum = (int32)((uint32)Sum * 31u + (uint32)H); U.Sigs.Add(S.Sig); }
	U.Checksum = (uint8)Sum; if (U.Checksum == 0) U.Checksum = 1; return U;
}
void FMCSignedChat::WriteUpdate(FMCWriter& W, const FUpdate& U) { W.WriteVarInt(U.Offset); W.Data.Append(U.Bits, 3); W.WriteByte(U.Checksum); }

TArray<uint8> FMCSignedChat::Sign(const FString& Text, int64 TimeMs, int64 Salt, const FUpdate& U) // SignedMessageChain.encoder; empty without a session
{
	TArray<uint8> Out; if (!Session.IsValid() || !GKeys.IsValid()) return Out; if (!MCCrypto_SignSha256Rsa(GKeys.PrivatePem, Payload(Profile, Session, Link, Salt, TimeMs, Text, U.Sigs), Out) || Out.Num() != 256) { Out.Reset(); return Out; } ++Link; return Out;
}

void FMCSignedChat::WriteChat(FMCWriter& W, const FString& Text)
{
	const int64 T = NowMs(), Salt = NewSalt(); const FUpdate U = Generate(); const TArray<uint8> S = Sign(Text, T, Salt, U); W.WriteUtf(Text, 256); W.WriteLong(T); W.WriteLong(Salt); W.WriteBool(S.Num() == 256); W.Data.Append(S); WriteUpdate(W, U);
}

void FMCSignedChat::WriteCommand(FMCWriter& W, const FString& Command, const TArray<TPair<FString, FString>>& Args)
{
	const int64 T = NowMs(), Salt = NewSalt(); const FUpdate U = Generate(); FMCWriter A; int32 N = 0; for (const TPair<FString, FString>& P : Args) if (const TArray<uint8> S = Sign(P.Value, T, Salt, U); S.Num() == 256 && N < 8) { ++N; A.WriteUtf(P.Key, 16); A.Data.Append(S); }
	W.WriteUtf(Command, 32767); W.WriteLong(T); W.WriteLong(Salt); W.WriteVarInt(N); W.Data.Append(A.Data); WriteUpdate(W, U);
}

bool FMCSignedChat::Accept(FMCChatKey& K, const FGuid& Player) const // ProfilePublicKey.createValidated
{
	if (!MCAccount_HasServiceKeys()) return false; FMCWriter W; W.WriteUUID(Player); W.WriteLong(K.Expires); W.Data.Append(K.Key); return MCAccount_CheckService(true, W.Data, K.LastSig); // LastSig carries the key's signature until here
}

bool FMCSignedChat::Verify(FMCChatKey& K, const FGuid& Sender, int32 Index, int64 Salt, int64 TimeMs, const FString& Text, const TArray<TArray<uint8>>& Seen, const TArray<uint8>& Sig) const
{
	const bool bSame = K.LastIndex == Index && K.LastSig == Sig;
	K.bChain = K.bChain && K.Expires + 8LL * 3600000 >= NowMs() && Sig.Num() == 256 && MCCrypto_VerifyRsa(K.Key, Payload(Sender, K.Session, Index, Salt, TimeMs, Text, Seen), Sig, true) && (bSame || Index > K.LastIndex);
	if (K.bChain) { K.LastIndex = Index; K.LastSig = Sig; }
	Checked.Reset(); if (K.bChain) { FMCLoggedMessage M; M.bPlayer = true; M.Sender = Sender; M.Index = Index; M.Session = K.Session; M.TimeMs = TimeMs; M.Salt = Salt; M.Seen = Seen; M.Signed = Text; M.Sig = Sig; Checked = MakeShared<FMCLoggedMessage>(MoveTemp(M)); }
	return K.bChain;
}
