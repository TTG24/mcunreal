// MCAccount.cpp, see MCAccount.h.
#include "Net/MCAccount.h"
#include "Async/Async.h"
#include "Misc/Base64.h"
#include "Net/MCCrypto.h"
#include "MCUnreal.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include <dpapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#pragma comment(lib, "crypt32.lib")

namespace { FMCAccount GAccount; bool bRead = false; }

void MCAccount_Reload()
{
	bRead = true; GAccount = FMCAccount(); TArray<uint8> Sealed; FString File; if (!FParse::Value(FCommandLine::Get(), TEXT("-mcaccount="), File)) File = FPaths::ProjectSavedDir() / TEXT("account.dat"); if (!FFileHelper::LoadFileToArray(Sealed, *File, FILEREAD_Silent) || !Sealed.Num()) return;
	DATA_BLOB In{ (DWORD)Sealed.Num(), Sealed.GetData() }, Out{}; if (!CryptUnprotectData(&In, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &Out)) { UE_LOG(LogMCUnreal, Warning, TEXT("ACCOUNT: the account file cannot be opened by this Windows user; sign in again")); return; }
	const FString Text = FString::ConstructFromPtrSize((const UTF8CHAR*)Out.pbData, (int32)Out.cbData); SecureZeroMemory(Out.pbData, Out.cbData); LocalFree(Out.pbData);
	TSharedPtr<FJsonObject> R; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), R) || !R) return; FMCAccount A; FString Id; double Exp = 0; R->TryGetStringField(TEXT("name"), A.Name); R->TryGetStringField(TEXT("accessToken"), A.AccessToken); R->TryGetStringField(TEXT("id"), Id); R->TryGetNumberField(TEXT("expires"), Exp);
	A.Expires = FDateTime::FromUnixTimestamp((int64)Exp); if (A.Name.IsEmpty() || A.Name.Len() > 16 || !FGuid::Parse(Id, A.Id)) return; GAccount = A; UE_LOG(LogMCUnreal, Log, TEXT("ACCOUNT: signed in as %s%s"), *A.Name, A.Expires < FDateTime::UtcNow() ? TEXT(" (expired, run signin.bat)") : TEXT("")); // never the token
}

const FMCAccount& MCAccount() { if (!bRead) MCAccount_Reload(); return GAccount; }

#if __has_include("Net/MCTestDoor.h")
#include "Net/MCTestDoor.h"
static FString MCAccount_Host(const TCHAR* Arg, const TCHAR* Real) { const FString H = MCTestDoor_Host(Arg); return H.IsEmpty() ? FString(Real) : H; }
bool MCOwner_NameIsFree() { return MCTestDoor_Open(); }
#else
static FString MCAccount_Host(const TCHAR*, const TCHAR* Real) { return Real; }
bool MCOwner_NameIsFree() { return false; }
#endif
FString MCAccount_SessionHost() { return MCAccount_Host(TEXT("-mcsessionhost="), TEXT("https://sessionserver.mojang.com")); }
FString MCAccount_NamesHost() { return MCAccount_Host(TEXT("-mcserviceshost="), TEXT("https://api.mojang.com")); }
FString MCAccount_ServicesHost() { return MCAccount_Host(TEXT("-mcserviceshost="), TEXT("https://api.minecraftservices.com")); }

void MCAccount_JoinServer(const FString& ServerId, TFunction<void(const FString&)> Done)
{
	const FMCAccount& A = MCAccount(); if (!A.IsValid()) { Done(TEXT("disconnect.loginFailedInfo.invalidSession")); return; }
	const TSharedRef<FJsonObject> B = MakeShared<FJsonObject>(); B->SetStringField(TEXT("accessToken"), A.AccessToken); B->SetStringField(TEXT("selectedProfile"), A.Id.ToString(EGuidFormats::Digits).ToLower()); B->SetStringField(TEXT("serverId"), ServerId);
	FString Body; FJsonSerializer::Serialize(B, TJsonWriterFactory<>::Create(&Body)); const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(MCAccount_SessionHost() + TEXT("/session/minecraft/join")); Q->SetVerb(TEXT("POST")); Q->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8")); Q->SetTimeout(15.0f); Q->SetContentAsString(Body);
	Q->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr, FHttpResponsePtr R, bool bOk)
	{
		FString Key; const int32 Code = R ? R->GetResponseCode() : 0; if (!bOk || !R || Code >= 500 || Code == 429) Key = TEXT("disconnect.loginFailedInfo.serversUnavailable");
		else if (Code >= 300) { TSharedPtr<FJsonObject> J; FString E; if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(R->GetContentAsString()), J) && J) J->TryGetStringField(TEXT("error"), E); Key = E == TEXT("InsufficientPrivilegesException") ? TEXT("disconnect.loginFailedInfo.insufficientPrivileges") : E == TEXT("UserBannedException") || E == TEXT("ForcedUsernameChangeException") ? TEXT("disconnect.loginFailedInfo.userBanned") : TEXT("disconnect.loginFailedInfo.invalidSession"); }
		UE_LOG(LogMCUnreal, Log, TEXT("ACCOUNT: join answer %d %s"), Code, *Key); if (IsInGameThread()) Done(Key); else AsyncTask(ENamedThreads::GameThread, [Done, Key] { Done(Key); });
	});
	Q->ProcessRequest();
}

static void MCAccount_Send(const FString& Url, const TCHAR* Verb, bool bToken, TFunction<void(int32, TSharedPtr<FJsonObject>)> Done)
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(Url); Q->SetVerb(Verb); Q->SetTimeout(10.0f); if (FCString::Strcmp(Verb, TEXT("GET")) == 0) Q->SetHeader(TEXT("Accept"), TEXT("application/json")); if (bToken) Q->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + MCAccount().AccessToken); if (FCString::Strcmp(Verb, TEXT("POST")) == 0) { Q->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8")); Q->SetContentAsString(FString()); }
	Q->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr, FHttpResponsePtr R, bool bOk) { TSharedPtr<FJsonObject> J; const int32 Code = bOk && R ? R->GetResponseCode() : 0; if (Code == 200) FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(R->GetContentAsString()), J); if (IsInGameThread()) Done(Code, J); else AsyncTask(ENamedThreads::GameThread, [Done, Code, J] { Done(Code, J); }); });
	Q->ProcessRequest();
}

// ---- nobody plays without owning the game ----
static bool GOwner = false, bOwnerAsked = false;
bool MCOwner_Ok() { return GOwner || MCOwner_NameIsFree(); }
static void MCOwner_No(const TCHAR* Why) // says why and ends the game. Not a page of the game: there is no way on from here
{
	UE_LOG(LogMCUnreal, Warning, TEXT("OWNER: no. %s"), Why); GOwner = false; if (!FParse::Param(FCommandLine::Get(), TEXT("unattended"))) FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, Why, TEXT("MCUnreal")); FPlatformMisc::RequestExitWithStatus(false, 0);
}
void MCOwner_Ask()
{
	if (bOwnerAsked || MCOwner_NameIsFree()) return; bOwnerAsked = true; if (!MCAccount().IsValid() || MCAccount().Expires < FDateTime::UtcNow()) { MCOwner_No(TEXT("Please start MCUnreal with its launcher and sign in there. You need a Microsoft account that owns Minecraft: Java Edition.")); return; }
	static const TCHAR* const NoNet = TEXT("MCUnreal could not ask Mojang whether your account owns Minecraft: Java Edition. It needs the internet for this at every start. Please try again in a moment.");
	MCAccount_Send(MCAccount_ServicesHost() + TEXT("/entitlements/license?requestId=") + FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower), TEXT("GET"), true, [](int32 Code, TSharedPtr<FJsonObject> J)
	{
		if (Code == 401 || Code == 403) { MCOwner_No(TEXT("Your sign-in is no longer good. Please start the launcher and sign in again.")); return; } const TArray<TSharedPtr<FJsonValue>>* Items = nullptr; if (Code != 200 || !J || !J->TryGetArrayField(TEXT("items"), Items)) { MCOwner_No(NoNet); return; }
		bool bOwns = false; for (const TSharedPtr<FJsonValue>& V : *Items) { const TSharedPtr<FJsonObject>* O = nullptr; FString N; bOwns |= V && V->TryGetObject(O) && (*O)->TryGetStringField(TEXT("name"), N) && (N == TEXT("game_minecraft") || N == TEXT("product_minecraft")); }
		if (!bOwns) { MCOwner_No(TEXT("This account does not own Minecraft: Java Edition, so MCUnreal cannot be played with it.")); return; }
		MCAccount_Send(MCAccount_ServicesHost() + TEXT("/minecraft/profile"), TEXT("GET"), true, [](int32 Code2, TSharedPtr<FJsonObject> P)
		{
			FString Id, Name; FGuid G; if (Code2 == 404) { MCOwner_No(TEXT("This account has no Minecraft player name yet. Choose one on minecraft.net first.")); return; }
			if (Code2 != 200 || !P || !P->TryGetStringField(TEXT("id"), Id) || !P->TryGetStringField(TEXT("name"), Name) || !FGuid::Parse(Id, G) || Name.IsEmpty() || Name.Len() > 16) { MCOwner_No(NoNet); return; }
			if (G != MCAccount().Id) { MCOwner_No(TEXT("The sign-in belongs to another player. Please start the launcher and sign in again.")); return; }
			GAccount.Name = Name; if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.username"))) V->Set(*Name, ECVF_SetByConsole); GOwner = true; UE_LOG(LogMCUnreal, Log, TEXT("OWNER: yes")); // the name Mojang gives, whatever the file or the command line say
		});
	});
}

// Instant.parse + toEpochMilli: Mojang sends up to nine decimals and Java cuts them off after the third. FDateTime::ParseIso8601 rounds up instead: one millisecond too many in half of all cases,
// then the signature of the key does not fit and the server kicks with "Invalid signature for profile public key" (seen by the user on 2026-12-28)
static bool MCAccount_Time(FString S, FDateTime& Out)
{
	int32 Dot; if (S.FindChar(TEXT('.'), Dot)) { int32 End = Dot + 1; while (End < S.Len() && FChar::IsDigit(S[End])) ++End; if (End > Dot + 4) S.RemoveAt(Dot + 4, End - Dot - 4); }
	return FDateTime::ParseIso8601(*S, Out);
}

void MCAccount_FetchKeys(TFunction<void(const FMCAccountKeys&)> Done)
{
	if (!MCAccount().IsValid()) { Done(FMCAccountKeys()); return; }
	MCAccount_Send(MCAccount_ServicesHost() + TEXT("/player/certificates"), TEXT("POST"), true, [Done](int32 Code, TSharedPtr<FJsonObject> J)
	{
		FMCAccountKeys K; const TSharedPtr<FJsonObject>* P = nullptr; FString Pub, Sig, Exp, Ref; if (J && J->TryGetObjectField(TEXT("keyPair"), P)) { (*P)->TryGetStringField(TEXT("privateKey"), K.PrivatePem); (*P)->TryGetStringField(TEXT("publicKey"), Pub); J->TryGetStringField(TEXT("publicKeySignatureV2"), Sig); J->TryGetStringField(TEXT("expiresAt"), Exp); J->TryGetStringField(TEXT("refreshedAfter"), Ref); }
		FString B; TArray<FString> L; Pub.ParseIntoArrayLines(L); for (const FString& S : L) if (!S.StartsWith(TEXT("-----"))) B += S.TrimStartAndEnd(); FDateTime E, F; const auto Ms = [](const FDateTime& T) { return (int64)(T - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds(); };
		if (!FBase64::Decode(B, K.PublicDer) || !FBase64::Decode(Sig, K.Signature) || !MCAccount_Time(Exp, E) || !MCAccount_Time(Ref, F)) K = FMCAccountKeys(); else { K.ExpiresMs = Ms(E); K.RefreshMs = Ms(F); }
		UE_LOG(LogMCUnreal, Log, TEXT("ACCOUNT: chat key answer %d, %s"), Code, K.IsValid() ? TEXT("usable") : TEXT("none")); Done(K);
	});
}

static TArray<TArray<uint8>> GServiceKeys[2]; // profilePropertyKeys, playerCertificateKeys
bool MCAccount_HasServiceKeys() { return GServiceKeys[1].Num() > 0; }
void MCAccount_FetchServiceKeys(TFunction<void()> Done)
{
	if (MCAccount_HasServiceKeys()) { Done(); return; }
	MCAccount_Send(MCAccount_ServicesHost() + TEXT("/publickeys"), TEXT("GET"), false, [Done](int32 Code, TSharedPtr<FJsonObject> J)
	{
		const TCHAR* Names[2] = { TEXT("profilePropertyKeys"), TEXT("playerCertificateKeys") };
		if (J) for (int32 i = 0; i < 2; ++i) { const TArray<TSharedPtr<FJsonValue>>* A = nullptr; GServiceKeys[i].Reset(); if (J->TryGetArrayField(Names[i], A)) for (const TSharedPtr<FJsonValue>& V : *A) { const TSharedPtr<FJsonObject>* O = nullptr; FString S; TArray<uint8> D; if (V && V->TryGetObject(O) && (*O)->TryGetStringField(TEXT("publicKey"), S) && FBase64::Decode(S, D)) GServiceKeys[i].Add(MoveTemp(D)); } }
		UE_LOG(LogMCUnreal, Log, TEXT("ACCOUNT: public keys answer %d, %d + %d keys"), Code, GServiceKeys[0].Num(), GServiceKeys[1].Num()); Done();
	});
}
bool MCAccount_CheckService(bool bPlayerKey, const TArray<uint8>& Data, const TArray<uint8>& Signature) { for (const TArray<uint8>& K : GServiceKeys[bPlayerKey ? 1 : 0]) if (MCCrypto_VerifyRsa(K, Data, Signature, false)) return true; return false; }
