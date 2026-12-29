// MCCrypto.cpp, see MCCrypto.h.
#include "Net/MCCrypto.h"
#include "MCUnreal.h"
#include "Misc/Base64.h"

#define UI OSSL_UI // OpenSSL has a type of the same name as an Unreal namespace
THIRD_PARTY_INCLUDES_START
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
THIRD_PARTY_INCLUDES_END
#undef UI

namespace
{
	const uint8 X25519Head[12] = { 0x30, 0x2a, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x6e, 0x03, 0x21, 0x00 }; // SubjectPublicKeyInfo of an X25519 key
	void Utf(TArray<uint8>& O, const FString& S) { const FTCHARToUTF8 U(*S); O.Append((const uint8*)U.Get(), U.Length()); }
	template <typename T> void Big(TArray<uint8>& O, T V) { for (int32 i = (int32)sizeof(T) - 1; i >= 0; --i) O.Add((uint8)((uint64)V >> (i * 8))); }
	TArray<uint8> Mac(const TArray<uint8>& Key, const TArray<uint8>& Data) { TArray<uint8> R; R.SetNumZeroed(32); unsigned N = 32; HMAC(EVP_sha256(), Key.GetData(), Key.Num(), Data.GetData(), Data.Num(), R.GetData(), &N); return R; }
	TArray<uint8> Expand(const TArray<uint8>& Prk, const FString& Info, int32 Len) // HKDF expand; never more than one block here
	{
		TArray<uint8> D; Utf(D, Info); D.Add(1); TArray<uint8> R = Mac(Prk, D); R.SetNum(Len); return R;
	}
	struct FJavaRandom // java.util.Random.nextBytes
	{
		uint64 S; explicit FJavaRandom(int64 Seed) : S(((uint64)Seed ^ 0x5DEECE66DULL) & ((1ULL << 48) - 1)) {}
		int32 Next() { S = (S * 0x5DEECE66DULL + 0xBULL) & ((1ULL << 48) - 1); return (int32)(S >> 16); }
		TArray<uint8> Bytes(int32 N) { TArray<uint8> R; while (R.Num() < N) { int32 V = Next(); for (int32 k = 0; k < 4 && R.Num() < N; ++k, V >>= 8) R.Add((uint8)V); } return R; }
	};
}

void FMCSessionCrypto::Reset()
{
	if (CtxIn) EVP_CIPHER_CTX_free((EVP_CIPHER_CTX*)CtxIn); if (CtxOut) EVP_CIPHER_CTX_free((EVP_CIPHER_CTX*)CtxOut); CtxIn = CtxOut = nullptr; OwnDer.Reset(); Signature.Reset(); KeyIn.Reset(); KeyOut.Reset(); IvIn.Reset(); IvOut.Reset(); Digest.Reset();
}

bool FMCSessionCrypto::Exchange(const FString& ClientName, int32 Protocol, int64 Salt, bool bAuth, const FString& ServerName, const TArray<uint8>& ServerKeyDer)
{
	Reset(); if (ServerKeyDer.Num() != 44 || FMemory::Memcmp(ServerKeyDer.GetData(), X25519Head, 12) != 0) return false; // "Wrong curve parameters"
	EVP_PKEY* Own = nullptr; TArray<uint8> Secret; Secret.SetNumZeroed(32); uint8 Raw[32]; size_t N = 32; bool bOk = false;
	if (EVP_PKEY_CTX* C = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr)) { if (EVP_PKEY_keygen_init(C) <= 0 || EVP_PKEY_keygen(C, &Own) <= 0) Own = nullptr; EVP_PKEY_CTX_free(C); }
	EVP_PKEY* Peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, ServerKeyDer.GetData() + 12, 32);
	if (Own && Peer && EVP_PKEY_get_raw_public_key(Own, Raw, &N) > 0) if (EVP_PKEY_CTX* C = EVP_PKEY_CTX_new(Own, nullptr)) { size_t L = 32; bOk = EVP_PKEY_derive_init(C) > 0 && EVP_PKEY_derive_set_peer(C, Peer) > 0 && EVP_PKEY_derive(C, Secret.GetData(), &L) > 0 && L == 32; EVP_PKEY_CTX_free(C); }
	if (Own) EVP_PKEY_free(Own); if (Peer) EVP_PKEY_free(Peer); if (!bOk) return false; OwnDer.Append(X25519Head, 12); OwnDer.Append(Raw, 32);

	// HKDF extract: salt = the packet's salt + SessionKeyExchange.SALT
	TArray<uint8> SaltBytes; Big(SaltBytes, Salt); Big<int64>(SaltBytes, 3195254534265565831LL); Big<int64>(SaltBytes, 8302438179253405948LL); Big<int64>(SaltBytes, 6794457759077931664LL); const TArray<uint8> Prk = Mac(SaltBytes, Secret);
	const FString Auth = TEXT("a=") + ServerName + TEXT(";b=") + ClientName, Conn = Auth + FString::Printf(TEXT(";protocol=%d"), Protocol); // a = the server
	KeyIn = Expand(Prk, TEXT("a_to_b;") + Conn, 16); KeyOut = Expand(Prk, TEXT("b_to_a;") + Conn, 16); const TArray<uint8> AuthKey = Expand(Prk, TEXT("authenticate;") + Auth, 32), IntegrityKey = Expand(Prk, TEXT("verify;") + Auth, 32); FMemory::Memzero(Secret.GetData(), Secret.Num());

	TArray<uint8> D; D.Append(ServerKeyDer); D.Add(43); D.Append(OwnDer); const TArray<uint8> A = Mac(AuthKey, D); // computeKeysAuthenticationDigest: 25 bytes in base 32 (hex alphabet)
	uint32 Acc = 0; int32 Bits = 0; for (int32 i = 0; i < 25; ++i) { Acc = (Acc << 8) | A[i]; Bits += 8; while (Bits >= 5) { Bits -= 5; Digest.AppendChar(TEXT("0123456789ABCDEFGHIJKLMNOPQRSTUV")[(Acc >> Bits) & 31]); } }
	D.Reset(); Big<int32>(D, Protocol); D.Add(43); Big(D, Salt); D.Add(43); D.Add(bAuth ? 1 : 2); D.Add(43); Utf(D, ServerName); D.Add(43); D.Append(ServerKeyDer); D.Add(43); Utf(D, ClientName); D.Add(43); D.Append(OwnDer); Signature = Mac(IntegrityKey, D); // computeIntegrityDigest
	int32 Hash = 1; for (const uint8 B : Signature) Hash = (int32)((uint32)Hash * 31u + (uint32)(int32)(int8)B); FJavaRandom R(Hash); IvIn = R.Bytes(16); IvOut = R.Bytes(16); // IVGenerator.generatePair: server to client first
	return true;
}

void FMCSessionCrypto::EnableInbound() { if (KeyIn.Num() != 16 || CtxIn) return; EVP_CIPHER_CTX* C = EVP_CIPHER_CTX_new(); EVP_DecryptInit_ex(C, EVP_aes_128_cfb8(), nullptr, KeyIn.GetData(), IvIn.GetData()); CtxIn = C; }
void FMCSessionCrypto::EnableOutbound() { if (KeyOut.Num() != 16 || CtxOut) return; EVP_CIPHER_CTX* C = EVP_CIPHER_CTX_new(); EVP_EncryptInit_ex(C, EVP_aes_128_cfb8(), nullptr, KeyOut.GetData(), IvOut.GetData()); CtxOut = C; }
void FMCSessionCrypto::Decrypt(uint8* Data, int32 Num) { int L = 0; if (CtxIn && Num > 0) EVP_DecryptUpdate((EVP_CIPHER_CTX*)CtxIn, Data, &L, Data, Num); }
void FMCSessionCrypto::Encrypt(uint8* Data, int32 Num) { int L = 0; if (CtxOut && Num > 0) EVP_EncryptUpdate((EVP_CIPHER_CTX*)CtxOut, Data, &L, Data, Num); }

bool MCCrypto_VerifyRsa(const TArray<uint8>& PublicDer, const TArray<uint8>& Data, const TArray<uint8>& Signature, bool bSha256)
{
	const uint8* P = PublicDer.GetData(); EVP_PKEY* K = d2i_PUBKEY(nullptr, &P, PublicDer.Num()); if (!K) return false; EVP_MD_CTX* C = EVP_MD_CTX_new();
	const bool b = EVP_DigestVerifyInit(C, nullptr, bSha256 ? EVP_sha256() : EVP_sha1(), nullptr, K) > 0 && EVP_DigestVerify(C, Signature.GetData(), Signature.Num(), Data.GetData(), Data.Num()) == 1; EVP_MD_CTX_free(C); EVP_PKEY_free(K); return b;
}

bool MCCrypto_SignSha256Rsa(const FString& PrivatePem, const TArray<uint8>& Data, TArray<uint8>& Out) // the pem text holds a PKCS8 key whatever its header says (SigningCryptoUtils)
{
	FString B; bool bIn = false; TArray<FString> L; PrivatePem.ParseIntoArrayLines(L); for (const FString& S : L) { if (S.StartsWith(TEXT("-----"))) { bIn = !bIn; continue; } if (bIn) B += S.TrimStartAndEnd(); }
	TArray<uint8> Der; if (!FBase64::Decode(B, Der)) return false; const uint8* P = Der.GetData(); EVP_PKEY* K = d2i_AutoPrivateKey(nullptr, &P, Der.Num()); FMemory::Memzero(Der.GetData(), Der.Num()); if (!K) return false;
	EVP_MD_CTX* C = EVP_MD_CTX_new(); size_t N = 0; bool b = EVP_DigestSignInit(C, nullptr, EVP_sha256(), nullptr, K) > 0 && EVP_DigestSign(C, nullptr, &N, Data.GetData(), Data.Num()) > 0; if (b) { Out.SetNumUninitialized((int32)N); b = EVP_DigestSign(C, Out.GetData(), &N, Data.GetData(), Data.Num()) > 0; Out.SetNum((int32)N); }
	EVP_MD_CTX_free(C); EVP_PKEY_free(K); return b;
}
