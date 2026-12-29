// MCReport.cpp, see MCReport.h.
#include "Net/MCReport.h"
#include "Net/MCProtocol.h"
#include "MCUnreal.h"
#include "Net/MCAccount.h"
#include "Entity/MCSkins.h"
#include "Gui/MCHud.h"         // GMCHud.Tab: the skin address of the reported player
#include "Gui/MCNarrator.h"    // MCNarrate_Text: a translation with its arguments
#include "Gui/MCTooltip.h"     // MCLang
#include "Async/Async.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Internationalization/Culture.h"
#include "Internationalization/FastDecimalFormat.h"
#include "Misc/Base64.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

TFunction<bool(const FGuid&)> GMCReportIsFriend;

bool FMCLoggedMessage::Same(const FMCLoggedMessage& O) const // PlayerChatMessage is a record: link, signature, body, unsigned content, filter mask
{
	return Index == O.Index && Sender == O.Sender && Session == O.Session && TimeMs == O.TimeMs && Salt == O.Salt && Signed == O.Signed && Sig == O.Sig && Seen == O.Seen && MCTextString(Content) == MCTextString(O.Content);
}

FMCRichText FMCLoggedMessage::TimeText() const
{
	const FDateTime Utc = FDateTime::FromUnixTimestamp(0) + FTimespan(TimeMs * ETimespan::TicksPerMillisecond);
	FMCTextRun R; R.Text = FText::AsTime(Utc, EDateTimeStyle::Short, FString(), FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale())).ToString(); // Util.localizedDateFormatter(FormatStyle.SHORT) in ZoneId.systemDefault
	R.bItalic = true; R.bHasColor = true; R.Color = 0xAAAAAA; return { R };
}

FMCRichText FMCLoggedMessage::Heading() const { return MCNarrate_Rich(TEXT("gui.chatSelection.heading"), { MCPlainText(Name), TimeText() }); }
FString FMCLoggedMessage::Narration() const { return bPlayer ? MCNarrate_Text(TEXT("gui.chatSelection.message.narrate"), { Name, MCTextString(Content), MCTextString(TimeText()) }) : MCTextString(Content); }

void FMCChatLog::Push(const TSharedPtr<FMCLoggedMessage>& M) { if (Buf.Num() != Cap) Buf.SetNum(Cap); Buf[Next++ % Cap] = M; }
const FMCLoggedMessage* FMCChatLog::Lookup(int32 Id) const { return Id >= Start() && Id <= End() && Id >= 0 ? Buf[Id % Cap].Get() : nullptr; }

// ---- ReportReason, ReportType, BanReason ----
namespace
{
	const TCHAR* const MCRep_Reasons[] = { TEXT("i_want_to_report_them"), TEXT("hate_speech"), TEXT("harassment_or_bullying"), TEXT("self_harm_or_suicide"), TEXT("imminent_harm"),
		TEXT("defamation_impersonation_false_information"), TEXT("alcohol_tobacco_drugs"), TEXT("child_sexual_exploitation_or_abuse"), TEXT("terrorism_or_violent_extremism"),
		TEXT("non_consensual_intimate_imagery"), TEXT("sexually_inappropriate") };
	enum { MCRep_ImminentHarm = 4, MCRep_Defamation = 5, MCRep_SexuallyInappropriate = 10 };
	FMCReportingContext GMCRepContext; bool bMCRepSetForConnection = false;
	FString MCRep_Uuid(const FGuid& G) { return G.ToString(EGuidFormats::Digits).ToLower(); } // authlib UUIDTypeAdapter
	FString MCRep_Instant(const FDateTime& T) // Instant.toString: no, three, six or nine digits
	{
		FString S = FString::Printf(TEXT("%04d-%02d-%02dT%02d:%02d:%02d"), T.GetYear(), T.GetMonth(), T.GetDay(), T.GetHour(), T.GetMinute(), T.GetSecond());
		const int64 Nano = (T.GetTicks() % ETimespan::TicksPerSecond) * 100; if (Nano == 0) return S + TEXT("Z");
		return S + (Nano % 1000000 == 0 ? FString::Printf(TEXT(".%03lldZ"), Nano / 1000000) : Nano % 1000 == 0 ? FString::Printf(TEXT(".%06lldZ"), Nano / 1000) : FString::Printf(TEXT(".%09lldZ"), Nano));
	}
	// ReportEnvironment.getClientVersion. Minecraft.checkModStatus reports every client that is not Mojang's signed jar as modified, so this one is.
	const TCHAR* const MCRep_ClientVersion = MC_VERSION_NAME TEXT(" (modded)");
}
int32 MCReport_ReasonCount() { return UE_ARRAY_COUNT(MCRep_Reasons); }
FString MCReport_ReasonTitle(int32 R) { return MCLang(*(FString(TEXT("gui.abuseReport.reason.")) + MCRep_Reasons[R])); }
FString MCReport_ReasonDescription(int32 R) { return MCLang(*(FString(TEXT("gui.abuseReport.reason.")) + MCRep_Reasons[R] + TEXT(".description"))); }
bool MCReport_ReasonFits(int32 R, EMCReportType T) { return !(T == EMCReportType::Chat ? R == MCRep_SexuallyInappropriate : T == EMCReportType::Skin && (R == MCRep_ImminentHarm || R == MCRep_Defamation)); }

const TCHAR* MCReport_BanReasonKey(int32 Id)
{
	switch (Id)
	{
	case 2: return TEXT("gui.banned.reason.false_reporting");
	case 5: return TEXT("gui.banned.reason.hate_speech");
	case 16: case 25: return TEXT("gui.banned.reason.hate_terrorism_notorious_figure");
	case 17: case 19: case 23: case 31: return TEXT("gui.banned.reason.generic_violation");
	case 21: return TEXT("gui.banned.reason.harassment_or_bullying");
	case 27: return TEXT("gui.banned.reason.defamation_impersonation_false_information");
	case 28: return TEXT("gui.banned.reason.drugs");
	case 29: return TEXT("gui.banned.reason.fraud");
	case 30: return TEXT("gui.banned.reason.spam_or_advertising");
	case 32: return TEXT("gui.banned.reason.nudity_or_pornography");
	case 33: case 35: case 36: return TEXT("gui.banned.reason.sexually_inappropriate");
	case 34: return TEXT("gui.banned.reason.extreme_violence_or_gore");
	case 53: return TEXT("gui.banned.reason.imminent_harm_to_person_or_property");
	default: return nullptr;
	}
}

// ---- Report ----
// UUID.randomUUID: version 4, variant 2
FMCReport FMCReport::Make(EMCReportType Type, const FGuid& Player, const FString& Name) { FMCReport R; R.Type = Type; R.Id = FGuid::NewGuid(); R.Id.B = (R.Id.B & 0xFFFF0FFF) | 0x4000; R.Id.C = (R.Id.C & 0x3FFFFFFF) | 0x80000000; R.Created = FDateTime::UtcNow(); R.Player = Player; R.Name = Name; return R; }
void FMCReport::Toggle(int32 M) { if (Messages.Contains(M)) Messages.Remove(M); else if (Messages.Num() < MCReportLimits::MaxReported) Messages.Add(M); }
bool FMCReport::HasContent() const { return !Comments.IsEmpty() || (Type != EMCReportType::Username && Reason >= 0) || (Type == EMCReportType::Chat && Messages.Num() > 0); }
const TCHAR* FMCReport::CannotBuild() const
{
	if (Type == EMCReportType::Chat && !Messages.Num()) return TEXT("gui.chatReport.send.no_reported_messages");
	if (Type == EMCReportType::Chat && Messages.Num() > MCReportLimits::MaxReported) return TEXT("gui.chatReport.send.too_many_messages");
	if (Type != EMCReportType::Username && Reason < 0) return TEXT("gui.abuseReport.send.no_reason");
	if (Comments.Len() > MCReportLimits::MaxComments) return TEXT("gui.abuseReport.send.comment_too_long");
	return bAttested ? nullptr : TEXT("gui.abuseReport.send.not_attested");
}
bool FMCReport::UnreportableLater() const { return Type == EMCReportType::Chat || !(GMCReportIsFriend && GMCReportIsFriend(Player)); }

// ---- ReportingContext ----
FMCReportingContext& MCReport_Context() { return GMCRepContext; }
void MCReport_UpdateEnvironment(const FMCReportEnvironment& E) { if (!(GMCRepContext.Environment == E)) { GMCRepContext = FMCReportingContext(); GMCRepContext.Environment = E; } }
void MCReport_ThirdParty(const FString& Ip) { FMCReportEnvironment E; E.Kind = 1; E.Ip = Ip; bMCRepSetForConnection = true; MCReport_UpdateEnvironment(E); }
void MCReport_Local() { bMCRepSetForConnection = true; MCReport_UpdateEnvironment(FMCReportEnvironment()); }
void MCReport_Realm(int64 RealmId, int32 Slot) { FMCReportEnvironment E; E.Kind = 2; E.RealmId = RealmId; E.Slot = Slot; bMCRepSetForConnection = true; MCReport_UpdateEnvironment(E); }
void MCReport_LoginFallback(const FString& HostPort, bool bOwnWorld)
{
	if (!bMCRepSetForConnection) { FMCReportEnvironment E; if (!bOwnWorld) { E.Kind = 1; E.Ip = HostPort; } MCReport_UpdateEnvironment(E); }
	bMCRepSetForConnection = false;
}

// ---- ChatReportContextBuilder ----
void FMCReportCollector::Track(const FMCLoggedMessage& M) { FOne& O = Active.AddDefaulted_GetRef(); for (const TArray<uint8>& S : M.Seen) O.Seen.AddUnique(S); O.Last = M; }
bool FMCReportCollector::Accept(const FMCLoggedMessage& M)
{
	bool bAny = false;
	for (int32 i = 0; i < Active.Num();)
	{
		FOne& O = Active[i]; bool bSelected = false;
		if (!M.Same(O.Last))
		{
			bSelected = M.Sig.Num() && O.Seen.Remove(M.Sig) > 0;
			if (O.bChain && O.Last.Sender == M.Sender) { if (O.Last.IsDescendantOf(M)) { bSelected = true; O.Last = M; } else O.bChain = false; }
			if (bSelected) ++O.Count;
		}
		bAny |= bSelected;
		if (bSelected && (O.Count >= Leading || (!O.bChain && !O.Seen.Num()))) Active.RemoveAt(i); else ++i;
	}
	return bAny;
}
void FMCReportCollector::CollectAll(const FMCChatLog& Log, const TSet<int32>& Roots, TFunctionRef<void(int32, const FMCLoggedMessage&)> Handler)
{
	if (!Roots.Num()) return; TSet<int32> Left = Roots; FMCReportCollector C(MCReportLimits::Leading); int32 Id = MIN_int32; for (const int32 R : Roots) Id = FMath::Max(Id, R);
	for (; Id >= Log.Start() && (C.IsActive() || Left.Num()); --Id)
		if (const FMCLoggedMessage* M = Log.Lookup(Id); M && M->bPlayer) { const bool bContext = C.Accept(*M); if (Left.Remove(Id)) { C.Track(*M); Handler(Id, *M); } else if (bContext) Handler(Id, *M); }
}

// ---- AbuseReportSender ----
bool MCReport_Enabled() { return MCAccount().IsValid(); } // UserApiService.canSendReports: false for UserApiService.OFFLINE

static FString MCRep_SkinUrl(const FGuid& Player) // SkinReport.build: the address of a downloaded skin, none for a default one
{
	if (!MCSkin_OfPlayer(Player).Body.StartsWith(TEXT("mob/skins/"))) return FString();
	const FMCTabList::FEntry* E = GMCHud.Tab.Find(Player); if (!E) E = GMCHud.Tab.Seen.Find(Player); FString Text; if (!E || !FBase64::Decode(E->SkinTexture, Text)) return FString();
	TSharedPtr<FJsonObject> J; const TSharedPtr<FJsonObject>* T = nullptr, *S = nullptr; FString Url;
	if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) && J && J->TryGetObjectField(TEXT("textures"), T) && (*T)->TryGetObjectField(TEXT("SKIN"), S)) (*S)->TryGetStringField(TEXT("url"), Url);
	return Url;
}

FString MCReport_Json(const FMCReport& R)
{
	FString Out; const auto W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out); const FMCReportEnvironment& Env = GMCRepContext.Environment;
	W->WriteObjectStart(); W->WriteValue(TEXT("version"), 1); W->WriteValue(TEXT("id"), MCRep_Uuid(R.Id));
	W->WriteObjectStart(TEXT("report")); W->WriteValue(TEXT("opinionComments"), R.Comments); // AbuseReport; a field that is null is left out
	if (R.Type != EMCReportType::Username && R.Reason >= 0) W->WriteValue(TEXT("reason"), FString(MCRep_Reasons[R.Reason]).ToUpper()); // ReportReason.backendName
	if (R.Type == EMCReportType::Chat) // ChatReport.Builder.buildEvidence: the oldest first
	{
		struct FOne { const FMCLoggedMessage* M; bool bReported; }; TArray<FOne> All; FMCReportCollector::CollectAll(GMCRepContext.Log, R.Messages, [&](int32 Id, const FMCLoggedMessage& M) { All.Add({ &M, R.Messages.Contains(Id) }); });
		W->WriteObjectStart(TEXT("evidence")); W->WriteArrayStart(TEXT("messages"));
		for (int32 i = All.Num() - 1; i >= 0; --i)
		{
			const FMCLoggedMessage& M = *All[i].M; W->WriteObjectStart(); W->WriteValue(TEXT("index"), M.Index); W->WriteValue(TEXT("profileId"), MCRep_Uuid(M.Sender)); W->WriteValue(TEXT("sessionId"), MCRep_Uuid(M.Session));
			W->WriteValue(TEXT("timestamp"), MCRep_Instant(FDateTime::FromUnixTimestamp(0) + FTimespan(M.TimeMs * ETimespan::TicksPerMillisecond))); W->WriteValue(TEXT("salt"), M.Salt);
			W->WriteArrayStart(TEXT("lastSeen")); for (const TArray<uint8>& S : M.Seen) W->WriteValue(FBase64::Encode(S)); W->WriteArrayEnd();
			W->WriteValue(TEXT("message"), M.Signed); if (M.Sig.Num()) W->WriteValue(TEXT("signature"), FBase64::Encode(M.Sig)); W->WriteValue(TEXT("messageReported"), All[i].bReported); W->WriteObjectEnd();
		}
		W->WriteArrayEnd(); W->WriteObjectEnd();
	}
	if (R.Type == EMCReportType::Skin) if (const FString Url = MCRep_SkinUrl(R.Player); !Url.IsEmpty()) W->WriteValue(TEXT("skinUrl"), Url);
	W->WriteObjectStart(TEXT("reportedEntity")); W->WriteValue(TEXT("profileId"), MCRep_Uuid(R.Player)); W->WriteObjectEnd();
	W->WriteValue(TEXT("createdTime"), MCRep_Instant(R.Created)); W->WriteObjectEnd();
	W->WriteObjectStart(TEXT("clientInfo")); W->WriteValue(TEXT("clientVersion"), FString(MCRep_ClientVersion)); W->WriteValue(TEXT("locale"), FPlatformMisc::GetDefaultLocale()); W->WriteObjectEnd(); // Locale.getDefault().toLanguageTag()
	if (Env.Kind == 1) { W->WriteObjectStart(TEXT("thirdPartyServerInfo")); W->WriteValue(TEXT("address"), Env.Ip); W->WriteObjectEnd(); }
	if (Env.Kind == 2) { W->WriteObjectStart(TEXT("realmInfo")); W->WriteValue(TEXT("realmId"), LexToString(Env.RealmId)); W->WriteValue(TEXT("slotId"), Env.Slot); W->WriteObjectEnd(); }
	W->WriteValue(TEXT("reportType"), FString(R.Type == EMCReportType::Chat ? TEXT("CHAT") : R.Type == EMCReportType::Skin ? TEXT("SKIN") : TEXT("USERNAME")));
	W->WriteObjectEnd(); W->Close(); return Out;
}

struct FMCReportCall { TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request; bool bCancelled = false; };

// UserApiService.reportAbuse -> MinecraftClient.post. authlib 13 asks a discovery service for the address; the path below is the one that authlib 6.0.54 has written
// into it (YggdrasilUserApiService.routeReport, "/player/report"), on the same host as the other requests of MCAccount.cpp.
TSharedPtr<FMCReportCall> MCReport_Send(const FMCReport& R, TFunction<void(const FString&)> Done)
{
	if (!MCReport_Enabled() || R.CannotBuild()) return nullptr; // the Send button is inactive then
	const TSharedPtr<FMCReportCall> Call = MakeShared<FMCReportCall>(); const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Call->Request = Q;
	Q->SetURL(MCAccount_ServicesHost() + TEXT("/player/report")); Q->SetVerb(TEXT("POST")); Q->SetTimeout(10.0f); // connect and read 5 s each
	Q->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8")); Q->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + MCAccount().AccessToken); Q->SetHeader(TEXT("X-Client-Version"), MCRep_ClientVersion); Q->SetContentAsString(MCReport_Json(R));
	Q->OnProcessRequestComplete().BindLambda([Call, Done](FHttpRequestPtr, FHttpResponsePtr A, bool bOk)
	{
		FString Error; const int32 Code = A ? A->GetResponseCode() : 0;
		if (!bOk || Code == 0) Error = MCLang(TEXT("gui.abuseReport.send.service_unavailable"));
		else if (Code >= 400) // MinecraftClientHttpException.getErrorMessage: errorMessage, else error, else the number
		{
			FString Text; TSharedPtr<FJsonObject> J; if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(A->GetContentAsString()), J) && J && (!J->TryGetStringField(TEXT("errorMessage"), Text) || Text.IsEmpty())) J->TryGetStringField(TEXT("error"), Text);
			Error = MCNarrate_Text(TEXT("gui.abuseReport.send.error_message"), { Text.IsEmpty() ? FString::Printf(TEXT("Status: %d"), Code) : Text });
		}
		const auto Finish = [Call, Done, Error, Code] { Call->Request.Reset(); if (Call->bCancelled) return; UE_LOG(LogMCUnreal, Log, TEXT("REPORT: answer %d"), Code); Done(Error); };
		if (IsInGameThread()) Finish(); else AsyncTask(ENamedThreads::GameThread, Finish);
	});
	Q->ProcessRequest(); return Call;
}
void MCReport_Cancel(TSharedPtr<FMCReportCall>& Call) { if (Call) { Call->bCancelled = true; if (const TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Q = Call->Request) Q->CancelRequest(); Call.Reset(); } }
