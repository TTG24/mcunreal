// MCReport.h: what the client remembers of the chat and how a player is reported to Mojang (26.4).
// CL = c264/net/minecraft/client: multiplayer/chat/ChatLog, LoggedChatEvent, LoggedChatMessage, ChatTrustLevel, GuiMessageSource and
// multiplayer/chat/report/ReportingContext, ReportEnvironment, Report, ChatReport, NameReport, SkinReport, ReportReason, ReportType, BanReason,
// ChatReportContextBuilder, AbuseReportSender. The request body is authlib 13.0.85 services/request/AbuseReportRequest + minecraft/report/*.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"

enum class EMCMessageSource : uint8 { SystemClient, Player, SystemServer }; // GuiMessageSource

struct FMCLoggedMessage // LoggedChatMessage.Player (bPlayer) with its PlayerChatMessage, or LoggedChatMessage.System
{
	bool bPlayer = false;
	FGuid Sender; FString Name;                   // profile
	int32 Index = 0; FGuid Session;               // SignedMessageLink; an unsigned message has index 0 and the nil session (SignedMessageLink.unsigned)
	int64 TimeMs = 0, Salt = 0;                   // SignedMessageBody
	TArray<TArray<uint8>> Seen;                   // SignedMessageBody.lastSeen
	FString Signed; TArray<uint8> Sig;            // SignedMessageBody.content; signature, empty = none
	uint8 Trust = 0;                              // ChatTrustLevel: 0 SECURE, 1 MODIFIED, 2 NOT_SECURE
	FMCRichText Content;                          // toContentComponent (LoggedChatMessage.java Player and System)
	bool CanReport(const FGuid& Id) const { return bPlayer && Sig.Num() > 0 && Sender == Id; } // hasSignatureFrom
	bool Same(const FMCLoggedMessage& O) const;   // PlayerChatMessage.equals
	bool IsDescendantOf(const FMCLoggedMessage& O) const { return Index > O.Index && Sender == O.Sender && Session == O.Session; } // SignedMessageLink.isDescendantOf
	FMCRichText TimeText() const;                 // getTimeComponent: the short time of this computer's region, grey and italic
	FMCRichText Heading() const;                  // toHeadingComponent
	FString Narration() const;                    // toNarrationComponent
};

struct FMCChatLog // ChatLog: a ring buffer
{
	void Push(const TSharedPtr<FMCLoggedMessage>& M);
	const FMCLoggedMessage* Lookup(int32 Id) const;
	int32 Start() const { return FMath::Max(Next - Cap, 0); }
	int32 End() const { return Next - 1; }
	void Clear() { Buf.Reset(); Next = 0; }
private:
	static constexpr int32 Cap = 1024;            // ReportingContext.LOG_CAPACITY
	TArray<TSharedPtr<FMCLoggedMessage>> Buf; int32 Next = 0;
};

namespace MCReportLimits { constexpr int32 MaxComments = 1000, MaxReported = 4, MaxEvidence = 40, Leading = 9, Trailing = 0; } // AbuseReportLimits.DEFAULTS

enum class EMCReportType : uint8 { Chat, Skin, Username }; // ReportType
int32 MCReport_ReasonCount();                              // ReportReason.values()
FString MCReport_ReasonTitle(int32 Reason);
FString MCReport_ReasonDescription(int32 Reason);
bool MCReport_ReasonFits(int32 Reason, EMCReportType Type); // !getIncompatibleCategories(type).contains(reason)
const TCHAR* MCReport_BanReasonKey(int32 Id);              // BanReason.byId(id).title() as a language key, null = none

struct FMCReport // Report with its Builder; ChatReport, SkinReport and NameReport
{
	EMCReportType Type = EMCReportType::Chat;
	FGuid Id; FDateTime Created; FGuid Player;    // reportId, createdAt, reportedProfileId
	FString Name;                                 // NameReport.reportedName
	FString Comments; int32 Reason = -1; bool bAttested = false;
	TSet<int32> Messages;                         // ChatReport.reportedMessages, ids of the chat log
	static FMCReport Make(EMCReportType Type, const FGuid& Player, const FString& Name);
	void Toggle(int32 MessageId);                 // toggleReported
	bool HasContent() const;
	const TCHAR* CannotBuild() const;             // checkBuildable: the language key of CannotBuildReason, null = can be sent
	bool UnreportableLater() const;               // isUnreportableLater
};

struct FMCReportEnvironment // ReportEnvironment.Server: null, ThirdParty(ip) or Realm(id, slot)
{
	uint8 Kind = 0; FString Ip; int64 RealmId = 0; int32 Slot = 0;
	bool operator==(const FMCReportEnvironment& O) const { return Kind == O.Kind && Ip == O.Ip && RealmId == O.RealmId && Slot == O.Slot; }
};

struct FMCReportingContext { FMCReportEnvironment Environment; FMCChatLog Log; TOptional<FMCReport> Draft; bool HasDraftFor(const FGuid& Id) const { return Draft.IsSet() && Draft->Player == Id; } };
FMCReportingContext& MCReport_Context();                      // Minecraft.getReportingContext
void MCReport_UpdateEnvironment(const FMCReportEnvironment& E); // Minecraft.updateReportEnvironment: another environment starts a new log without a draft
void MCReport_ThirdParty(const FString& Ip);                  // ReportEnvironment.thirdParty, ConnectScreen.startConnecting (:84)
void MCReport_Local();                                        // ReportEnvironment.local, Minecraft.doWorldLoad (:2168)
void MCReport_Realm(int64 RealmId, int32 Slot);               // ReportEnvironment.realm, RealmsConnect
void MCReport_LoginFallback(const FString& HostPort, bool bOwnWorld); // at login: only when none of the three above ran for this connection
extern TFunction<bool(const FGuid&)> GMCReportIsFriend;       // PlayerSocialManager.isFriend; unset = the friends list is not known, nobody is a friend

// ChatReportContextBuilder: which messages before a reported one belong to it.
struct FMCReportCollector
{
	explicit FMCReportCollector(int32 InLeading) : Leading(InLeading) {}
	void Track(const FMCLoggedMessage& M);        // trackContext
	bool Accept(const FMCLoggedMessage& M);       // acceptContext
	bool IsActive() const { return Active.Num() > 0; }
	static void CollectAll(const FMCChatLog& Log, const TSet<int32>& Roots, TFunctionRef<void(int32, const FMCLoggedMessage&)> Handler); // collectAllContext with the default limits
private:
	struct FOne { TArray<TArray<uint8>> Seen; FMCLoggedMessage Last; bool bChain = true; int32 Count = 0; };
	TArray<FOne> Active; int32 Leading;
};

bool MCReport_Enabled();                          // AbuseReportSender.isEnabled: signed in to a Minecraft account
FString MCReport_Json(const FMCReport& R);        // the body of the request, from the current context
struct FMCReportCall; // a running request
// AbuseReportSender.send. Done runs on the game thread with the error text, empty = sent; never after MCReport_Cancel.
TSharedPtr<FMCReportCall> MCReport_Send(const FMCReport& R, TFunction<void(const FString& Error)> Done);
void MCReport_Cancel(TSharedPtr<FMCReportCall>& Call);
