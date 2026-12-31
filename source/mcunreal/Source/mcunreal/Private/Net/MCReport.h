// What a report about a player holds, and how it is sent.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"

enum class EMCMessageSource : uint8 { SystemClient, Player, SystemServer };

struct FMCLoggedMessage
{
	bool bPlayer = false;
	FGuid Sender; FString Name;                   // profile
	int32 Index = 0; FGuid Session;
	int64 TimeMs = 0, Salt = 0;
	TArray<TArray<uint8>> Seen;
	FString Signed; TArray<uint8> Sig;
	uint8 Trust = 0;
	FMCRichText Content;
	bool CanReport(const FGuid& Id) const { return bPlayer && Sig.Num() > 0 && Sender == Id; }
	bool Same(const FMCLoggedMessage& O) const;
	bool IsDescendantOf(const FMCLoggedMessage& O) const { return Index > O.Index && Sender == O.Sender && Session == O.Session; }
	FMCRichText TimeText() const;                 // the short time of this computer's region, grey and italic
	FMCRichText Heading() const;
	FString Narration() const;
};

struct FMCChatLog
{
	void Push(const TSharedPtr<FMCLoggedMessage>& M);
	const FMCLoggedMessage* Lookup(int32 Id) const;
	int32 Start() const { return FMath::Max(Next - Cap, 0); }
	int32 End() const { return Next - 1; }
	void Clear() { Buf.Reset(); Next = 0; }
private:
	static constexpr int32 Cap = 1024;
	TArray<TSharedPtr<FMCLoggedMessage>> Buf; int32 Next = 0;
};

namespace MCReportLimits { constexpr int32 MaxComments = 1000, MaxReported = 4, MaxEvidence = 40, Leading = 9, Trailing = 0; }

enum class EMCReportType : uint8 { Chat, Skin, Username };
int32 MCReport_ReasonCount();
FString MCReport_ReasonTitle(int32 Reason);
FString MCReport_ReasonDescription(int32 Reason);
bool MCReport_ReasonFits(int32 Reason, EMCReportType Type);
const TCHAR* MCReport_BanReasonKey(int32 Id);

struct FMCReport // Report with its Builder
{
	EMCReportType Type = EMCReportType::Chat;
	FGuid Id; FDateTime Created; FGuid Player;
	FString Name;
	FString Comments; int32 Reason = -1; bool bAttested = false;
	TSet<int32> Messages;
	static FMCReport Make(EMCReportType Type, const FGuid& Player, const FString& Name);
	void Toggle(int32 MessageId);
	bool HasContent() const;
	const TCHAR* CannotBuild() const;
	bool UnreportableLater() const;
};

struct FMCReportEnvironment // null, or Realm(id, slot)
{
	uint8 Kind = 0; FString Ip; int64 RealmId = 0; int32 Slot = 0;
	bool operator==(const FMCReportEnvironment& O) const { return Kind == O.Kind && Ip == O.Ip && RealmId == O.RealmId && Slot == O.Slot; }
};

struct FMCReportingContext { FMCReportEnvironment Environment; FMCChatLog Log; TOptional<FMCReport> Draft; bool HasDraftFor(const FGuid& Id) const { return Draft.IsSet() && Draft->Player == Id; } };
FMCReportingContext& MCReport_Context();
void MCReport_UpdateEnvironment(const FMCReportEnvironment& E);
void MCReport_ThirdParty(const FString& Ip);
void MCReport_Local();
void MCReport_Realm(int64 RealmId, int32 Slot);
void MCReport_LoginFallback(const FString& HostPort, bool bOwnWorld); // at login: only when none of the three above ran for this connection
extern TFunction<bool(const FGuid&)> GMCReportIsFriend;

// which messages before a reported one belong to it.
struct FMCReportCollector
{
	explicit FMCReportCollector(int32 InLeading) : Leading(InLeading) {}
	void Track(const FMCLoggedMessage& M);
	bool Accept(const FMCLoggedMessage& M);
	bool IsActive() const { return Active.Num() > 0; }
	static void CollectAll(const FMCChatLog& Log, const TSet<int32>& Roots, TFunctionRef<void(int32, const FMCLoggedMessage&)> Handler);
private:
	struct FOne { TArray<TArray<uint8>> Seen; FMCLoggedMessage Last; bool bChain = true; int32 Count = 0; };
	TArray<FOne> Active; int32 Leading;
};

bool MCReport_Enabled();
FString MCReport_Json(const FMCReport& R);        // the body of the request, from the current context
struct FMCReportCall; // a running request
TSharedPtr<FMCReportCall> MCReport_Send(const FMCReport& R, TFunction<void(const FString& Error)> Done);
void MCReport_Cancel(TSharedPtr<FMCReportCall>& Call);
