// MCCrypto.h: the login encryption of 26.4 (m264 util/crypto): X25519 key exchange, HKDF-SHA256, AES-128-CFB8 streams; and the RSA signatures of accounts.
#pragma once

#include "CoreMinimal.h"

class FMCSessionCrypto // SessionKeyExchange (client = side B) + SessionKeys + StreamCryptoUtils
{
public:
	~FMCSessionCrypto() { Reset(); }
	bool Exchange(const FString& ClientName, int32 Protocol, int64 Salt, bool bAuth, const FString& ServerName, const TArray<uint8>& ServerKeyDer);
	const TArray<uint8>& PublicKeyDer() const { return OwnDer; }       // ServerboundKeyPacket.clientKey
	const TArray<uint8>& Integrity() const { return Signature; }       // .signature, 32 bytes
	const FString& AuthDigest() const { return Digest; }                // the server id of joinServer
	void EnableInbound(); void EnableOutbound(); void Reset();
	void Decrypt(uint8* Data, int32 Num); void Encrypt(uint8* Data, int32 Num); // nothing before Enable
private:
	TArray<uint8> OwnDer, Signature, KeyIn, KeyOut, IvIn, IvOut; FString Digest; void* CtxIn = nullptr; void* CtxOut = nullptr;
};

bool MCCrypto_VerifyRsa(const TArray<uint8>& PublicDer, const TArray<uint8>& Data, const TArray<uint8>& Signature, bool bSha256); // SHA1withRSA: textures and profile keys, SHA256withRSA: chat
bool MCCrypto_SignSha256Rsa(const FString& PrivatePem, const TArray<uint8>& Data, TArray<uint8>& Out);                  // chat messages (SHA256withRSA)
